// ============================================================================
// FM Engine — Animation State Machine Test (Step 27k)
// ----------------------------------------------------------------------------
// Tests AnimParameter, AnimBlendTree, AnimState, and AnimStateMachine:
// parameter management, blend tree sampling (Direct/1D/2D), state
// machine transitions, crossfading, and forced transitions.
// ============================================================================

#include "animation/AnimStateMachine.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// Helper: create a simple 1-bone animation clip.
static fm::AnimationClip makeClip(const std::string& name, float duration,
                                   float startX = 0.0f, float endX = 10.0f) {
    fm::AnimationClip clip;
    clip.name = name;
    clip.duration = duration;

    fm::AnimationTrack track;
    track.boneIndex = 0;

    // Two keyframes: start and end.
    fm::AnimKeyframe k0;
    k0.time = 0.0f;
    k0.position = fm::Vec3(startX, 0.0f, 0.0f);
    k0.rotation = fm::Quat(0.0f, 0.0f, 0.0f, 1.0f);
    k0.scale = fm::Vec3(1.0f, 1.0f, 1.0f);
    track.keyframes.push_back(k0);

    fm::AnimKeyframe k1;
    k1.time = duration;
    k1.position = fm::Vec3(endX, 0.0f, 0.0f);
    k1.rotation = fm::Quat(0.0f, 0.0f, 0.0f, 1.0f);
    k1.scale = fm::Vec3(1.0f, 1.0f, 1.0f);
    track.keyframes.push_back(k1);

    clip.tracks.push_back(track);
    return clip;
}

static fm::BonePose makeBasePose() {
    fm::BonePose pose;
    pose.position = fm::Vec3(0.0f, 0.0f, 0.0f);
    pose.rotation = fm::Quat(0.0f, 0.0f, 0.0f, 1.0f);
    pose.scale = fm::Vec3(1.0f, 1.0f, 1.0f);
    return pose;
}

// ---- AnimParameter ----

static void test_parameter_creation() {
    SECTION("AnimParameter: Creation");
    auto pf = fm::AnimParameter::makeFloat("speed", 5.0f);
    CHECK(pf.name == "speed", "Float parameter name");
    CHECK(pf.isFloat(), "Float parameter type");
    CHECK(pf.asFloat() == 5.0f, "Float parameter value");

    auto pb = fm::AnimParameter::makeBool("isGrounded", true);
    CHECK(pb.name == "isGrounded", "Bool parameter name");
    CHECK(pb.isBool(), "Bool parameter type");
    CHECK(pb.asBool() == true, "Bool parameter value");
}

static void test_parameter_set() {
    SECTION("AnimParameter: Set");
    auto p = fm::AnimParameter::makeFloat("val", 0.0f);
    p.setFloat(42.0f);
    CHECK(p.asFloat() == 42.0f, "setFloat works");

    p.setValue(99.0f);
    CHECK(p.asFloat() == 99.0f, "setValue float works");

    auto b = fm::AnimParameter::makeBool("flag", false);
    b.setBool(true);
    CHECK(b.asBool() == true, "setBool works");
    b.setValue(false);
    CHECK(b.asBool() == false, "setValue bool works");
}

// ---- AnimBlendTree ----

static void test_blend_tree_direct() {
    SECTION("AnimBlendTree: Direct");
    auto clip = makeClip("idle", 2.0f);
    auto tree = fm::AnimBlendTree::makeDirect(&clip);

    CHECK(tree.type == fm::AnimBlendTreeType::Direct, "Direct type");
    CHECK(tree.directClip == &clip, "Direct clip set");

    std::map<std::string, fm::AnimParameter> params;
    auto pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(pose.bones.size() == 1, "Direct sample produces 1 bone");
    CHECK(pose.bones[0].position.x == 0.0f, "Direct sample at t=0 → x=0");
}

static void test_blend_tree_1d() {
    SECTION("AnimBlendTree: Blend1D");
    auto clip1 = makeClip("walk", 2.0f, 0.0f, 0.0f);
    auto clip2 = makeClip("run", 2.0f, 10.0f, 10.0f);

    std::vector<fm::AnimBlendNode> nodes = {
        fm::AnimBlendNode::make1D(0.0f, &clip1),
        fm::AnimBlendNode::make1D(1.0f, &clip2),
    };

    auto tree = fm::AnimBlendTree::makeBlend1D("speed", nodes);
    CHECK(tree.type == fm::AnimBlendTreeType::Blend1D, "Blend1D type");
    CHECK(tree.parameterName == "speed", "Parameter name set");

    std::map<std::string, fm::AnimParameter> params;
    params["speed"] = fm::AnimParameter::makeFloat("speed", 0.5f);

    // At speed=0.5, both clips sampled equally → x = 5.0 (midpoint).
    auto pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(pose.bones.size() == 1, "Blend1D sample produces 1 bone");
    CHECK(std::fabs(pose.bones[0].position.x - 5.0f) < 0.1f, "Blend1D at 0.5 → x≈5.0");

    // At speed=0.0, fully clip1 → x=0.
    params["speed"].setFloat(0.0f);
    pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(std::fabs(pose.bones[0].position.x - 0.0f) < 0.1f, "Blend1D at 0.0 → x≈0");

    // At speed=1.0, fully clip2 → x=10.
    params["speed"].setFloat(1.0f);
    pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(std::fabs(pose.bones[0].position.x - 10.0f) < 0.1f, "Blend1D at 1.0 → x≈10");
}

static void test_blend_tree_1d_multi_node() {
    SECTION("AnimBlendTree: Blend1D Multi-Node");
    auto clip1 = makeClip("a", 1.0f, 0.0f, 0.0f);
    auto clip2 = makeClip("b", 1.0f, 10.0f, 10.0f);
    auto clip3 = makeClip("c", 1.0f, 20.0f, 20.0f);

    std::vector<fm::AnimBlendNode> nodes = {
        fm::AnimBlendNode::make1D(0.0f, &clip1),
        fm::AnimBlendNode::make1D(2.0f, &clip2),
        fm::AnimBlendNode::make1D(4.0f, &clip3),
    };

    auto tree = fm::AnimBlendTree::makeBlend1D("speed", nodes);

    std::map<std::string, fm::AnimParameter> params;
    params["speed"] = fm::AnimParameter::makeFloat("speed", 1.0f);

    // At speed=1.0, between node0 (x=0) and node1 (x=10), alpha=0.5 → x=5.
    auto pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(std::fabs(pose.bones[0].position.x - 5.0f) < 0.5f, "Blend1D mid between nodes 0 and 1");

    // At speed=3.0, between node1 (x=10) and node2 (x=10), alpha=0.5 → x=10.
    params["speed"].setFloat(3.0f);
    pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(std::fabs(pose.bones[0].position.x - 15.0f) < 0.5f, "Blend1D mid between nodes 1 and 2");
}

static void test_blend_tree_2d() {
    SECTION("AnimBlendTree: Blend2D");
    auto clip1 = makeClip("loc", 1.0f, 0.0f, 0.0f);
    auto clip2 = makeClip("voc", 1.0f, 10.0f, 10.0f);
    auto clip3 = makeClip("amb", 1.0f, 10.0f, 10.0f);

    std::vector<fm::AnimBlendNode> nodes = {
        fm::AnimBlendNode::make2D(0.0f, 0.0f, &clip1),
        fm::AnimBlendNode::make2D(1.0f, 0.0f, &clip2),
        fm::AnimBlendNode::make2D(0.0f, 1.0f, &clip3),
    };

    auto tree = fm::AnimBlendTree::makeBlend2D("x", "y", nodes);
    CHECK(tree.type == fm::AnimBlendTreeType::Blend2D, "Blend2D type");
    CHECK(tree.parameterXName == "x", "X parameter name");
    CHECK(tree.parameterYName == "y", "Y parameter name");

    std::map<std::string, fm::AnimParameter> params;
    params["x"] = fm::AnimParameter::makeFloat("x", 0.0f);
    params["y"] = fm::AnimParameter::makeFloat("y", 0.0f);

    // At (0,0): nearest is clip1 → x=0.
    auto pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(pose.bones.size() == 1, "Blend2D sample produces 1 bone");

    // At (1,0): nearest is clip2 → x=10.
    params["x"].setFloat(1.0f);
    pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(pose.bones[0].position.x > 5.0f, "Blend2D at (1,0) → mostly clip2");

    // At (0,1): nearest is clip3 → x=10.
    params["x"].setFloat(0.0f);
    params["y"].setFloat(1.0f);
    pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(pose.bones[0].position.x > 5.0f, "Blend2D at (0,1) → mostly clip3");
}

static void test_blend_tree_empty() {
    SECTION("AnimBlendTree: Empty");
    fm::AnimBlendTree tree;
    tree.type = fm::AnimBlendTreeType::Blend1D;

    std::map<std::string, fm::AnimParameter> params;
    auto pose = tree.sample(params, {makeBasePose()}, 0.016f, 0.0f, true);
    CHECK(pose.bones.size() == 1, "Empty tree returns base pose");
}

// ---- AnimStateMachine ----

static void test_sm_add_state() {
    SECTION("StateMachine: Add State");
    fm::AnimStateMachine sm;
    fm::AnimState state;
    state.name = "Idle";
    auto clip = makeClip("idle", 2.0f);
    state.clip = &clip;

    fm::AnimState* added = sm.addState(std::move(state));
    CHECK(added != nullptr, "addState returns pointer");
    CHECK(sm.hasState("Idle"), "State exists after add");

    auto* fetched = sm.getState("Idle");
    CHECK(fetched != nullptr, "getState finds state");
    CHECK(fetched->name == "Idle", "State name matches");
}

static void test_sm_initial_state() {
    SECTION("StateMachine: Initial State");
    fm::AnimStateMachine sm;
    fm::AnimState s1; s1.name = "Idle";
    auto clip = makeClip("idle", 2.0f);
    s1.clip = &clip;
    sm.addState(std::move(s1));

    fm::AnimState s2; s2.name = "Walk";
    s2.clip = &clip;
    sm.addState(std::move(s2));

    sm.setInitialState("Idle");
    CHECK(sm.currentStateName() == "Idle", "Initial state set");

    sm.setInitialState("Walk");
    CHECK(sm.currentStateName() == "Walk", "Initial state changed");

    // Invalid state name.
    sm.setInitialState("nonexistent");
    // Should not change current state.
    CHECK(sm.currentStateName() == "Walk", "Invalid state name doesn't change current");
}

static void test_sm_parameters() {
    SECTION("StateMachine: Parameters");
    fm::AnimStateMachine sm;

    auto* p = sm.addParameter(fm::AnimParameter::makeFloat("speed", 0.0f));
    CHECK(p != nullptr, "addParameter returns pointer");
    CHECK(sm.getParameter("speed") != nullptr, "getParameter finds parameter");

    CHECK(sm.setParameter("speed", 5.0f), "setParameter float succeeds");
    CHECK(sm.getParameter("speed")->asFloat() == 5.0f, "Parameter value updated");

    // Set bool parameter.
    sm.addParameter(fm::AnimParameter::makeBool("isGrounded", false));
    CHECK(sm.setParameter("isGrounded", true), "setParameter bool succeeds");
    CHECK(sm.getParameter("isGrounded")->asBool() == true, "Bool value updated");

    // Invalid parameter.
    CHECK(!sm.setParameter("nonexistent", 1.0f), "setParameter invalid name fails");
}

static void test_sm_update_no_transition() {
    SECTION("StateMachine: Update No Transition");
    fm::AnimStateMachine sm;
    auto clip = makeClip("idle", 2.0f);

    fm::AnimState idle;
    idle.name = "Idle";
    idle.clip = &clip;
    idle.loop = true;
    sm.addState(std::move(idle));

    sm.setInitialState("Idle");

    // Update without transitions.
    std::vector<fm::BonePose> base = {makeBasePose()};
    auto pose = sm.update(base, 0.016f);
    CHECK(pose.bones.size() == 1, "Update produces 1 bone");
    CHECK(!sm.isTransitioning(), "Not transitioning");
    CHECK(sm.stateTime() > 0.0f, "State time advances");
}

static void test_sm_transition_bool() {
    SECTION("StateMachine: Bool Transition");
    fm::AnimStateMachine sm;
    auto clip = makeClip("idle", 2.0f);

    fm::AnimState idle;
    idle.name = "Idle";
    idle.clip = &clip;
    idle.loop = true;

    fm::AnimState walk;
    walk.name = "Walk";
    walk.clip = &clip;
    walk.loop = true;

    // Transition when isGrounded becomes true.
    fm::AnimTransition t;
    t.targetState = "Walk";
    t.fadeDuration = 0.0f;
    t.condition = [](const std::map<std::string, fm::AnimParameter>& params) {
        auto it = params.find("isGrounded");
        return it != params.end() && it->second.asBool();
    };
    idle.addTransition(t);

    sm.addState(std::move(idle));
    sm.addState(std::move(walk));

    sm.addParameter(fm::AnimParameter::makeBool("isGrounded", false));
    sm.setInitialState("Idle");

    // Update with isGrounded = false: no transition.
    std::vector<fm::BonePose> base = {makeBasePose()};
    sm.update(base, 0.016f);
    CHECK(sm.currentStateName() == "Idle", "Stays in Idle when not grounded");

    // Set isGrounded = true: should transition.
    sm.setParameter("isGrounded", true);
    sm.update(base, 0.016f);
    CHECK(sm.currentStateName() == "Walk", "Transitions to Walk when grounded");
}

static void test_sm_transition_float() {
    SECTION("StateMachine: Float Transition");
    fm::AnimStateMachine sm;
    auto clip = makeClip("idle", 2.0f);

    fm::AnimState idle;
    idle.name = "Idle";
    idle.clip = &clip;
    idle.loop = true;

    fm::AnimState run;
    run.name = "Run";
    run.clip = &clip;
    run.loop = true;

    // Transition when speed > 5.0.
    fm::AnimTransition t;
    t.targetState = "Run";
    t.fadeDuration = 0.0f;
    t.condition = [](const std::map<std::string, fm::AnimParameter>& params) {
        auto it = params.find("speed");
        return it != params.end() && it->second.asFloat() > 5.0f;
    };
    idle.addTransition(t);

    sm.addState(std::move(idle));
    sm.addState(std::move(run));
    sm.addParameter(fm::AnimParameter::makeFloat("speed", 0.0f));
    sm.setInitialState("Idle");

    std::vector<fm::BonePose> base = {makeBasePose()};

    // Speed below threshold: no transition.
    sm.setParameter("speed", 3.0f);
    sm.update(base, 0.016f);
    CHECK(sm.currentStateName() == "Idle", "Stays in Idle when speed < 5");

    // Speed above threshold: transition.
    sm.setParameter("speed", 7.0f);
    sm.update(base, 0.016f);
    CHECK(sm.currentStateName() == "Run", "Transitions to Run when speed > 5");
}

static void test_sm_force_transition() {
    SECTION("StateMachine: Force Transition");
    fm::AnimStateMachine sm;
    auto clip = makeClip("idle", 2.0f);

    fm::AnimState idle; idle.name = "Idle"; idle.clip = &clip;
    fm::AnimState walk; walk.name = "Walk"; walk.clip = &clip;
    fm::AnimState run; run.name = "Run"; run.clip = &clip;

    sm.addState(std::move(idle));
    sm.addState(std::move(walk));
    sm.addState(std::move(run));
    sm.setInitialState("Idle");

    // Force transition to Walk.
    bool ok = sm.forceTransition("Walk", 0.0f);
    CHECK(ok, "forceTransition succeeds");
    CHECK(sm.currentStateName() == "Walk", "Current state is Walk");

    // Force to same state: should fail.
    ok = sm.forceTransition("Walk", 0.0f);
    CHECK(!ok, "forceTransition to same state fails");

    // Force to nonexistent: should fail.
    ok = sm.forceTransition("nonexistent", 0.0f);
    CHECK(!ok, "forceTransition to nonexistent fails");

    // Force to Run.
    ok = sm.forceTransition("Run", 0.2f);
    CHECK(ok, "forceTransition to Run succeeds");
    CHECK(sm.currentStateName() == "Run", "Current state is Run");
    CHECK(sm.isTransitioning(), "Transitioning after force with fade");
}

static void test_sm_transition_fade() {
    SECTION("StateMachine: Transition Fade");
    fm::AnimStateMachine sm;
    auto clip1 = makeClip("idle", 2.0f);
    auto clip2 = makeClip("walk", 2.0f);

    fm::AnimState idle;
    idle.name = "Idle";
    idle.clip = &clip1;
    idle.loop = true;

    fm::AnimState walk;
    walk.name = "Walk";
    walk.clip = &clip2;
    walk.loop = true;

    fm::AnimTransition t;
    t.targetState = "Walk";
    t.fadeDuration = 0.5f;
    t.condition = [](const std::map<std::string, fm::AnimParameter>&) { return true; };
    idle.addTransition(t);

    sm.addState(std::move(idle));
    sm.addState(std::move(walk));
    sm.setInitialState("Idle");

    std::vector<fm::BonePose> base = {makeBasePose()};

    // First update: condition fires, starts transition.
    sm.update(base, 0.016f);
    CHECK(sm.isTransitioning(), "Transition in progress");
    CHECK(sm.transitionProgress() < 1.0f, "Transition progress < 1.0");

    // Advance time to complete the transition.
    for (int i = 0; i < 50; ++i) {
        sm.update(base, 0.016f);
    }
    CHECK(!sm.isTransitioning(), "Transition completed after time");
    CHECK(sm.currentStateName() == "Walk", "Current state is Walk after fade");
}

static void test_sm_transition_condition_false() {
    SECTION("StateMachine: Condition Stays False");
    fm::AnimStateMachine sm;
    auto clip = makeClip("idle", 2.0f);

    fm::AnimState idle;
    idle.name = "Idle";
    idle.clip = &clip;
    idle.loop = true;

    fm::AnimState walk;
    walk.name = "Walk";
    walk.clip = &clip;
    walk.loop = true;

    fm::AnimTransition t;
    t.targetState = "Walk";
    t.fadeDuration = 0.0f;
    t.condition = [](const std::map<std::string, fm::AnimParameter>& params) {
        auto it = params.find("isGrounded");
        return it != params.end() && it->second.asBool();
    };
    idle.addTransition(t);

    sm.addState(std::move(idle));
    sm.addState(std::move(walk));
    sm.addParameter(fm::AnimParameter::makeBool("isGrounded", false));
    sm.setInitialState("Idle");

    // Update many times with condition false.
    std::vector<fm::BonePose> base = {makeBasePose()};
    for (int i = 0; i < 100; ++i) {
        sm.update(base, 0.016f);
    }
    CHECK(sm.currentStateName() == "Idle", "Stays in Idle when condition never true");
}

static void test_sm_blend_tree_state() {
    SECTION("StateMachine: Blend Tree State");
    fm::AnimStateMachine sm;
    auto clip1 = makeClip("walk", 2.0f, 0.0f, 0.0f);
    auto clip2 = makeClip("run", 2.0f, 10.0f, 10.0f);

    std::vector<fm::AnimBlendNode> nodes = {
        fm::AnimBlendNode::make1D(0.0f, &clip1),
        fm::AnimBlendNode::make1D(1.0f, &clip2),
    };

    fm::AnimState walkState;
    walkState.name = "Locomotion";
    walkState.useBlendTree = true;
    walkState.blendTree = fm::AnimBlendTree::makeBlend1D("speed", nodes);
    walkState.loop = true;

    sm.addState(std::move(walkState));
    sm.addParameter(fm::AnimParameter::makeFloat("speed", 0.0f));
    sm.setInitialState("Locomotion");

    std::vector<fm::BonePose> base = {makeBasePose()};

    // At speed=0.0 → x≈0 (clip1).
    sm.setParameter("speed", 0.0f);
    auto pose = sm.update(base, 0.016f);
    CHECK(std::fabs(pose.bones[0].position.x - 0.0f) < 0.1f, "Blend tree state at speed 0 → x≈0");

    // At speed=1.0 → x≈10 (clip2).
    sm.setParameter("speed", 1.0f);
    pose = sm.update(base, 0.016f);
    CHECK(std::fabs(pose.bones[0].position.x - 10.0f) < 0.1f, "Blend tree state at speed 1 → x≈10");

    // At speed=0.5 → x≈5 (midpoint).
    sm.setParameter("speed", 0.5f);
    pose = sm.update(base, 0.016f);
    CHECK(std::fabs(pose.bones[0].position.x - 5.0f) < 0.5f, "Blend tree state at speed 0.5 → x≈5");
}

static void test_sm_no_states() {
    SECTION("StateMachine: No States");
    fm::AnimStateMachine sm;
    std::vector<fm::BonePose> base = {makeBasePose()};
    auto pose = sm.update(base, 0.016f);
    CHECK(pose.bones.size() == 1, "No states → returns base pose");
}

static void test_sm_multiple_states_chain() {
    SECTION("StateMachine: Multiple State Chain");
    fm::AnimStateMachine sm;
    auto clip = makeClip("anim", 2.0f);

    // Idle → Walk → Run → Jump
    fm::AnimState idle; idle.name = "Idle"; idle.clip = &clip; idle.loop = true;
    fm::AnimState walk; walk.name = "Walk"; walk.clip = &clip; walk.loop = true;
    fm::AnimState run; run.name = "Run"; run.clip = &clip; run.loop = true;
    fm::AnimState jump; jump.name = "Jump"; jump.clip = &clip; jump.loop = true;

    // Add transitions manually.
    idle.transitions.clear();
    fm::AnimTransition t1; t1.targetState = "Walk"; t1.fadeDuration = 0.0f;
    t1.condition = [](const std::map<std::string, fm::AnimParameter>& p) {
        return p.at("speed").asFloat() > 0.1f;
    };
    idle.addTransition(t1);

    fm::AnimTransition t2; t2.targetState = "Run"; t2.fadeDuration = 0.0f;
    t2.condition = [](const std::map<std::string, fm::AnimParameter>& p) {
        return p.at("speed").asFloat() > 2.0f;
    };
    walk.addTransition(t2);

    fm::AnimTransition t3; t3.targetState = "Jump"; t3.fadeDuration = 0.0f;
    t3.condition = [](const std::map<std::string, fm::AnimParameter>& p) {
        return p.at("isJumping").asBool();
    };
    run.addTransition(t3);

    sm.addState(std::move(idle));
    sm.addState(std::move(walk));
    sm.addState(std::move(run));
    sm.addState(std::move(jump));
    sm.addParameter(fm::AnimParameter::makeFloat("speed", 0.0f));
    sm.addParameter(fm::AnimParameter::makeBool("isJumping", false));
    sm.setInitialState("Idle");

    std::vector<fm::BonePose> base = {makeBasePose()};

    // Idle → Walk.
    sm.setParameter("speed", 0.5f);
    sm.update(base, 0.016f);
    CHECK(sm.currentStateName() == "Walk", "Idle → Walk");

    // Walk → Run.
    sm.setParameter("speed", 3.0f);
    sm.update(base, 0.016f);
    CHECK(sm.currentStateName() == "Run", "Walk → Run");

    // Run → Jump.
    sm.setParameter("isJumping", true);
    sm.update(base, 0.016f);
    CHECK(sm.currentStateName() == "Jump", "Run → Jump");
}

int main() {
    std::printf("=== Animation State Machine Step 27k ===\n");

    test_parameter_creation();
    test_parameter_set();
    test_blend_tree_direct();
    test_blend_tree_1d();
    test_blend_tree_1d_multi_node();
    test_blend_tree_2d();
    test_blend_tree_empty();
    test_sm_add_state();
    test_sm_initial_state();
    test_sm_parameters();
    test_sm_update_no_transition();
    test_sm_transition_bool();
    test_sm_transition_float();
    test_sm_force_transition();
    test_sm_transition_fade();
    test_sm_transition_condition_false();
    test_sm_blend_tree_state();
    test_sm_no_states();
    test_sm_multiple_states_chain();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
