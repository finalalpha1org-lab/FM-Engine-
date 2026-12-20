// ============================================================================
// FM Engine — Animation: State Machine & Blend Trees (Step 27k)
// ----------------------------------------------------------------------------
// A parameter-driven animation state machine with blend trees.
// Builds on AnimationClip and AnimationBlender to provide:
//
//   AnimParameter    — a named parameter (float or bool) that drives
//                      transitions and blend tree weights.
//   AnimTransition   — a conditional transition between two states,
//                      with optional fade duration.
//   AnimBlendNode    — a node in a blend tree (1D or 2D) that maps
//                      parameter values to animation clips.
//   AnimBlendTree    — a blend tree that mixes multiple clips based
//                      on 1D or 2D parameters.
//   AnimState        — a state holding a clip (or blend tree) and
//                      its transitions.
//   AnimStateMachine — the FSM: holds states, parameters, and the
//                      current state; evaluates transitions and
//                      samples the active clip/blend tree.
//
// No engine systems are modified — this is a new animation-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "animation/AnimationBlender.h"
#include "animation/AnimationClip.h"

namespace fm {

// ============================================================================
// AnimParameter — a named animation parameter
// ============================================================================

// A parameter used to drive transitions and blend tree weights.
// Can hold a float value or a boolean flag.
struct AnimParameter {
    enum class Type { Float, Bool };

    std::string name;
    Type type = Type::Float;
    float floatValue = 0.0f;
    bool boolValue = false;

    AnimParameter() = default;
    AnimParameter(const std::string& n, Type t) : name(n), type(t) {}

    static AnimParameter makeFloat(const std::string& name, float value = 0.0f) {
        AnimParameter p(name, Type::Float);
        p.floatValue = value;
        return p;
    }

    static AnimParameter makeBool(const std::string& name, bool value = false) {
        AnimParameter p(name, Type::Bool);
        p.boolValue = value;
        return p;
    }

    bool isFloat() const { return type == Type::Float; }
    bool isBool() const { return type == Type::Bool; }

    float asFloat() const { return floatValue; }
    bool asBool() const { return boolValue; }

    void setFloat(float v) { floatValue = v; }
    void setBool(bool v) { boolValue = v; }
    void setValue(float v) { floatValue = v; }
    void setValue(bool v) { boolValue = v; }
};

// ============================================================================
// AnimTransition — a conditional transition between states
// ============================================================================

// A transition from one animation state to another. The condition
// is evaluated each frame; when it becomes true, the machine
// transitions to the target state with a fade duration.
struct AnimTransition {
    std::string targetState;
    float fadeDuration = 0.3f;  // crossfade duration in seconds

    // Condition: returns true when the transition should fire.
    // Takes the current parameter values.
    std::function<bool(const std::map<std::string, AnimParameter>&)> condition;

    // Optional exit condition: if provided, the transition fires when
    // this returns false (i.e., the current state exits when condition
    // becomes false). Used for looping states that end when a
    // parameter changes.
    std::function<bool(const std::map<std::string, AnimParameter>&)> exitCondition;

    bool canTransition(const std::map<std::string, AnimParameter>& params) const {
        if (condition) return condition(params);
        if (exitCondition) return !exitCondition(params);
        return false;
    }
};

// ============================================================================
// AnimBlendNode — a node in a blend tree
// ============================================================================

// A single node in a blend tree: maps a parameter value (or 2D
// coordinate) to an animation clip. The blend tree interpolates
// between nearby nodes to compute the final weighted pose.
struct AnimBlendNode {
    // For 1D blend trees: the parameter value at this node.
    float position1D = 0.0f;

    // For 2D blend trees: the (x, y) coordinate.
    float positionX = 0.0f;
    float positionY = 0.0f;

    const AnimationClip* clip = nullptr;
    float weight = 1.0f;  // base weight (multiplied by blend weight)

    AnimBlendNode() = default;

    static AnimBlendNode make1D(float pos, const AnimationClip* clip) {
        AnimBlendNode node;
        node.position1D = pos;
        node.clip = clip;
        return node;
    }

    static AnimBlendNode make2D(float x, float y, const AnimationClip* clip) {
        AnimBlendNode node;
        node.positionX = x;
        node.positionY = y;
        node.clip = clip;
        return node;
    }
};

// ============================================================================
// AnimBlendTree — a 1D or 2D blend tree
// ============================================================================

enum class AnimBlendTreeType {
    Direct,   // single clip, no blending
    Blend1D,  // blend by one parameter
    Blend2D   // blend by two parameters
};

// A blend tree that mixes multiple animation clips based on
// parameter values. For 1D trees, the parameter value is compared
// to node positions; for 2D trees, a 2D coordinate is used.
class AnimBlendTree {
public:
    AnimBlendTreeType type = AnimBlendTreeType::Direct;
    std::string parameterName;  // for 1D: the parameter name
    std::string parameterXName; // for 2D: X parameter name
    std::string parameterYName; // for 2D: Y parameter name

    // For Direct type: a single clip.
    const AnimationClip* directClip = nullptr;

    // Nodes for 1D or 2D blending.
    std::vector<AnimBlendNode> nodes;

    // Builds a Direct (single clip) blend tree.
    static AnimBlendTree makeDirect(const AnimationClip* clip) {
        AnimBlendTree tree;
        tree.type = AnimBlendTreeType::Direct;
        tree.directClip = clip;
        return tree;
    }

    // Builds a 1D blend tree from a parameter name and nodes.
    static AnimBlendTree makeBlend1D(const std::string& paramName,
                                     const std::vector<AnimBlendNode>& nodes) {
        AnimBlendTree tree;
        tree.type = AnimBlendTreeType::Blend1D;
        tree.parameterName = paramName;
        tree.nodes = nodes;
        return tree;
    }

    // Builds a 2D blend tree from parameter names and nodes.
    static AnimBlendTree makeBlend2D(const std::string& paramX,
                                     const std::string& paramY,
                                     const std::vector<AnimBlendNode>& nodes) {
        AnimBlendTree tree;
        tree.type = AnimBlendTreeType::Blend2D;
        tree.parameterXName = paramX;
        tree.parameterYName = paramY;
        tree.nodes = nodes;
        return tree;
    }

    // Samples the blend tree at the given parameter value(s),
    // returning a BlendedPose. For Direct, just samples the clip.
    // For Blend1D, finds the two nearest nodes and lerps.
    // For Blend2D, does triangle-based blending.
    BlendedPose sample(const std::map<std::string, AnimParameter>& params,
                       const std::vector<BonePose>& basePose,
                       float dt, float time, bool loop) const;

    // Samples a clip at the given time, returning bone poses.
    static BlendedPose sampleClip(const AnimationClip* clip,
                                   const std::vector<BonePose>& basePose,
                                   float time, bool loop);
};

// ============================================================================
// AnimState — an animation state
// ============================================================================

// A state in the animation state machine. Holds either a single
// clip or a blend tree, plus a list of transitions to other states.
struct AnimState {
    std::string name;

    // Either a direct clip or a blend tree.
    const AnimationClip* clip = nullptr;
    AnimBlendTree blendTree;
    bool useBlendTree = false;

    // Transitions from this state.
    std::vector<AnimTransition> transitions;

    // Loop setting for the clip.
    bool loop = true;
    float speed = 1.0f;

    // Adds a transition to this state.
    void addTransition(AnimTransition t) { transitions.push_back(std::move(t)); }

    // Samples this state, returning a BlendedPose.
    BlendedPose sample(const std::map<std::string, AnimParameter>& params,
                       const std::vector<BonePose>& basePose,
                       float dt, float time) const {
        if (useBlendTree) {
            return blendTree.sample(params, basePose, dt, time, loop);
        }
        return AnimBlendTree::sampleClip(clip, basePose, time, loop);
    }
};

// ============================================================================
// AnimStateMachine — the animation FSM
// ============================================================================

// A parameter-driven animation state machine. Holds states,
// parameters, and the current state. Each frame:
//   1. Updates parameter values (from external input).
//   2. Evaluates transitions from the current state.
//   3. If a transition fires, crossfades to the target state.
//   4. Samples the current state's clip/blend tree.
class AnimStateMachine {
public:
    AnimStateMachine() = default;

    // ---- State management ----

    // Adds a state to the machine. Returns a pointer to the state.
    AnimState* addState(AnimState state);

    // Gets a state by name, or nullptr.
    AnimState* getState(const std::string& name);
    const AnimState* getState(const std::string& name) const;

    bool hasState(const std::string& name) const;

    // Sets the initial state. Must be called before updating.
    void setInitialState(const std::string& name);

    // ---- Parameters ----

    // Adds a parameter. Returns a pointer to it.
    AnimParameter* addParameter(AnimParameter param);

    // Gets a parameter by name, or nullptr.
    AnimParameter* getParameter(const std::string& name);

    // Sets a parameter value by name.
    bool setParameter(const std::string& name, float value);
    bool setParameter(const std::string& name, bool value);

    // Gets all parameters.
    const std::map<std::string, AnimParameter>& parameters() const {
        return parameters_;
    }

    // ---- Update ----

    // Advances the state machine by dt seconds. Evaluates transitions
    // and updates the current state's time. Returns the sampled pose.
    BlendedPose update(const std::vector<BonePose>& basePose, float dt);

    // Gets the current state name.
    const std::string& currentStateName() const { return currentStateName_; }

    // Gets the current state.
    AnimState* currentState();
    const AnimState* currentState() const;

    // Checks if a transition is currently in progress.
    bool isTransitioning() const { return transitioning_; }

    // Gets the transition progress [0, 1].
    float transitionProgress() const { return transitionProgress_; }

    // Gets the elapsed time in the current state.
    float stateTime() const { return stateTime_; }

    // Forces a transition to a state.
    bool forceTransition(const std::string& targetState, float fadeDuration = 0.3f);

private:
    std::map<std::string, std::unique_ptr<AnimState>> states_;
    std::map<std::string, AnimParameter> parameters_;

    std::string initialStateName_;
    std::string currentStateName_;

    bool started_ = false;
    bool transitioning_ = false;
    float transitionElapsed_ = 0.0f;
    float transitionDuration_ = 0.3f;
    float transitionProgress_ = 0.0f;

    std::string previousStateName_;  // for crossfade
    float stateTime_ = 0.0f;
    float previousStateTime_ = 0.0f;

    void startTransition(const std::string& target, float duration);
    void evaluateTransitions();
};

} // namespace fm
