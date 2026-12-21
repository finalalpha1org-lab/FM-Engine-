// ============================================================================
// FM Engine — AI Behavior Tree & Steering Behaviors (Step 28h)
// ----------------------------------------------------------------------------
// A standalone AI system providing:
//
//   • Behavior Tree engine: composable tree of nodes (Leaf, Composite,
//     Decorator) that tick on a per-frame update.
//   • Blackboard: shared state keyed by name for passing data between nodes.
//   • Node types:
//     - Actions: MoveTo, Wait, Attack, Succeed, Fail (built-in primitives)
//     - Conditions: IsNear, HasTarget, IsHealthy, Check (custom predicates)
//     - Composites: Sequence, Selector, Parallel (all/any success)
//     - Decorators: Inverter, Succeeder, Failer, Repeater, Cooldown,
//       RateLimiter, Timer
//   • Steering behaviors: Seek, Flee, Arrive, Wander, Avoid — 2D/3D
//     velocity-based movement with steering force computation.
//   • NavAgent integration: steering behaviors can drive a NavAgent.
//
// Ported from common AI/game-engine patterns (MIT).
// ============================================================================
#pragma once

#include "core/Math.h"
#include "navigation/Navigation.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// --------------------------------------------------------------------------
// Blackboard
// --------------------------------------------------------------------------
// Shared state for a behavior tree. Stores typed values by name.
// Nodes read and write entries on the blackboard to communicate.
class Blackboard {
public:
    void setFloat(const std::string& key, float value) { floats_[key] = value; }
    void setInt(const std::string& key, int value) { ints_[key] = value; }
    void setBool(const std::string& key, bool value) { bools_[key] = value; }
    void setString(const std::string& key, const std::string& value) {
        strings_[key] = value;
    }
    void setVec3(const std::string& key, Vec3 value) { vec3s_[key] = value; }
    void setVec2(const std::string& key, Vec2 value) { vec2s_[key] = value; }

    bool hasFloat(const std::string& key) const { return floats_.count(key) > 0; }
    bool hasInt(const std::string& key) const { return ints_.count(key) > 0; }
    bool hasBool(const std::string& key) const { return bools_.count(key) > 0; }
    bool hasString(const std::string& key) const { return strings_.count(key) > 0; }
    bool hasVec3(const std::string& key) const { return vec3s_.count(key) > 0; }
    bool hasVec2(const std::string& key) const { return vec2s_.count(key) > 0; }

    float getFloat(const std::string& key, float def = 0.0f) const {
        auto it = floats_.find(key);
        return it != floats_.end() ? it->second : def;
    }
    int getInt(const std::string& key, int def = 0) const {
        auto it = ints_.find(key);
        return it != ints_.end() ? it->second : def;
    }
    bool getBool(const std::string& key, bool def = false) const {
        auto it = bools_.find(key);
        return it != bools_.end() ? it->second : def;
    }
    std::string getString(const std::string& key,
                          const std::string& def = "") const {
        auto it = strings_.find(key);
        return it != strings_.end() ? it->second : def;
    }
    Vec3 getVec3(const std::string& key, Vec3 def = Vec3()) const {
        auto it = vec3s_.find(key);
        return it != vec3s_.end() ? it->second : def;
    }
    Vec2 getVec2(const std::string& key, Vec2 def = Vec2()) const {
        auto it = vec2s_.find(key);
        return it != vec2s_.end() ? it->second : def;
    }

    void clear() {
        floats_.clear();
        ints_.clear();
        bools_.clear();
        strings_.clear();
        vec3s_.clear();
        vec2s_.clear();
    }

    std::size_t size() const {
        return floats_.size() + ints_.size() + bools_.size() +
               strings_.size() + vec3s_.size() + vec2s_.size();
    }

private:
    std::unordered_map<std::string, float> floats_;
    std::unordered_map<std::string, int> ints_;
    std::unordered_map<std::string, bool> bools_;
    std::unordered_map<std::string, std::string> strings_;
    std::unordered_map<std::string, Vec3> vec3s_;
    std::unordered_map<std::string, Vec2> vec2s_;
};

// --------------------------------------------------------------------------
// Tree Status
// --------------------------------------------------------------------------
enum class TreeStatus {
    Idle,
    Running,
    Success,
    Failure
};

inline const char* toString(TreeStatus s) {
    switch (s) {
    case TreeStatus::Idle: return "Idle";
    case TreeStatus::Running: return "Running";
    case TreeStatus::Success: return "Success";
    case TreeStatus::Failure: return "Failure";
    }
    return "Unknown";
}

// --------------------------------------------------------------------------
// Behavior Tree Node
// --------------------------------------------------------------------------
// Base class for all behavior tree nodes. Each node has a tick() method
// that returns a TreeStatus. The tick receives the blackboard and a dt.
class BTNode {
public:
    virtual ~BTNode() = default;

    virtual TreeStatus tick(Blackboard& bb, float dt) = 0;

    // Reset the node's internal state (called on tree restart).
    virtual void reset() {}

    // Node name for debugging.
    const std::string& name() const { return name_; }
    void setName(std::string n) { name_ = std::move(n); }

protected:
    std::string name_;
};

// --------------------------------------------------------------------------
// Composite Nodes
// --------------------------------------------------------------------------

// Sequence: runs children in order. Succeeds when all succeed, fails when
// any fails (and restarts from the first child).
class BTSequence : public BTNode {
public:
    void addChild(std::shared_ptr<BTNode> child) {
        children_.push_back(std::move(child));
    }
    void reset() override {
        currentIndex_ = 0;
        for (auto& c : children_) c->reset();
    }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    std::vector<std::shared_ptr<BTNode>> children_;
    std::size_t currentIndex_ = 0;
};

// Selector: runs children in order. Succeeds when any succeeds, fails when
// all fail (and restarts from the first child).
class BTSelector : public BTNode {
public:
    void addChild(std::shared_ptr<BTNode> child) {
        children_.push_back(std::move(child));
    }
    void reset() override {
        currentIndex_ = 0;
        for (auto& c : children_) c->reset();
    }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    std::vector<std::shared_ptr<BTNode>> children_;
    std::size_t currentIndex_ = 0;
};

// Parallel: runs all children every tick. Succeeds when all succeed (or
// majority succeed for the any-success variant), fails when all fail (or
// majority fail for the any-failure variant).
class BTParallel : public BTNode {
public:
    enum class Policy { AllSuccess, AllFail, MajoritySuccess, MajorityFail };
    explicit BTParallel(Policy policy = Policy::AllSuccess) : policy_(policy) {}

    void addChild(std::shared_ptr<BTNode> child) {
        children_.push_back(std::move(child));
    }
    void reset() override {
        for (auto& c : children_) c->reset();
    }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    Policy policy_;
    std::vector<std::shared_ptr<BTNode>> children_;
};

// --------------------------------------------------------------------------
// Decorator Nodes
// --------------------------------------------------------------------------

// Inverter: inverts the child's status (Success <-> Failure, Running stays).
class BTInverter : public BTNode {
public:
    void setChild(std::shared_ptr<BTNode> child) { child_ = std::move(child); }
    void reset() override { if (child_) child_->reset(); }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    std::shared_ptr<BTNode> child_;
};

// Succeeder: forces the child's result to Success (Running stays).
class BTSucceeder : public BTNode {
public:
    void setChild(std::shared_ptr<BTNode> child) { child_ = std::move(child); }
    void reset() override { if (child_) child_->reset(); }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    std::shared_ptr<BTNode> child_;
};

// Failer: forces the child's result to Failure (Running stays).
class BTFailer : public BTNode {
public:
    void setChild(std::shared_ptr<BTNode> child) { child_ = std::move(child); }
    void reset() override { if (child_) child_->reset(); }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    std::shared_ptr<BTNode> child_;
};

// Repeater: repeats the child N times (or forever if count = 0).
class BTRepeater : public BTNode {
public:
    explicit BTRepeater(int count = 0) : count_(count) {}
    void setChild(std::shared_ptr<BTNode> child) { child_ = std::move(child); }
    void reset() override { if (child_) child_->reset(); repeatCount_ = 0; }
    TreeStatus tick(Blackboard& bb, float dt) override;

    int count() const { return count_; }
    void setCount(int c) { count_ = c; }

private:
    std::shared_ptr<BTNode> child_;
    int count_ = 0;          // 0 = infinite
    int repeatCount_ = 0;
};

// Cooldown: runs the child, then waits `cooldownTime` seconds before
// allowing it to run again.
class BTCooldown : public BTNode {
public:
    explicit BTCooldown(float cooldownTime) : cooldownTime_(cooldownTime) {}
    void setChild(std::shared_ptr<BTNode> child) { child_ = std::move(child); }
    void reset() override {
        if (child_) child_->reset();
        cooldownTimer_ = 0.0f;
        inCooldown_ = false;
    }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    std::shared_ptr<BTNode> child_;
    float cooldownTime_;
    float cooldownTimer_ = 0.0f;
    bool inCooldown_ = false;
};

// RateLimiter: only allows the child to run once per `interval` seconds.
class BTRateLimiter : public BTNode {
public:
    explicit BTRateLimiter(float interval) : interval_(interval) {}
    void setChild(std::shared_ptr<BTNode> child) { child_ = std::move(child); }
    void reset() override {
        if (child_) child_->reset();
        timer_ = 0.0f;
        ready_ = true;
    }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    std::shared_ptr<BTNode> child_;
    float interval_;
    float timer_ = 0.0f;
    bool ready_ = true;
};

// --------------------------------------------------------------------------
// Built-in Action / Condition Leaf Nodes
// --------------------------------------------------------------------------

// Action: returns Success after executing a callback. Running while the
// callback returns Running (the callback can return TreeStatus directly).
class BTAction : public BTNode {
public:
    using Callback = std::function<TreeStatus(Blackboard&, float)>;
    explicit BTAction(Callback callback) : callback_(std::move(callback)) {}
    void setCallback(Callback cb) { callback_ = std::move(cb); }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    Callback callback_;
};

// Condition: runs a predicate callback and returns Success/Failure.
class BTCondition : public BTNode {
public:
    using Predicate = std::function<bool(Blackboard&)>;
    explicit BTCondition(Predicate predicate)
        : predicate_(std::move(predicate)) {}
    void setPredicate(Predicate p) { predicate_ = std::move(p); }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    Predicate predicate_;
};

// Wait: returns Running for `duration` seconds, then Success.
class BTWait : public BTNode {
public:
    explicit BTWait(float duration) : duration_(duration) {}
    void reset() override { timer_ = 0.0f; }
    TreeStatus tick(Blackboard& bb, float dt) override;

private:
    float duration_;
    float timer_ = 0.0f;
};

// Succeed: always returns Success.
class BTSucceed : public BTNode {
public:
    TreeStatus tick(Blackboard&, float) override { return TreeStatus::Success; }
};

// Fail: always returns Failure.
class BTFail : public BTNode {
public:
    TreeStatus tick(Blackboard&, float) override { return TreeStatus::Failure; }
};

// --------------------------------------------------------------------------
// Steering Behaviors
// --------------------------------------------------------------------------
// Compute steering forces for 2D movement. These are pure math functions
// that return a steering force vector. The agent applies the force to its
// velocity.

struct SteeringConfig {
    float maxSpeed = 5.0f;
    float maxForce = 10.0f;
    float slowRadius = 1.0f;    // start slowing down within this radius
    float arrivalRadius = 0.1f; // stop within this radius
    float wanderDistance = 2.0f;
    float wanderJitter = 1.0f;
};

// Seek: steer toward a target position.
Vec2 steerSeek(const Vec2& position, const Vec2& velocity, const Vec2& target,
               const SteeringConfig& cfg);

// Flee: steer away from a target position.
Vec2 steerFlee(const Vec2& position, const Vec2& velocity, const Vec2& target,
               const SteeringConfig& cfg);

// Arrive: steer toward a target and slow down as you approach.
Vec2 steerArrive(const Vec2& position, const Vec2& velocity, const Vec2& target,
                 const SteeringConfig& cfg);

// Wander: steer in a random direction with smooth variation.
Vec2 steerWander(const Vec2& position, const Vec2& velocity,
                 const SteeringConfig& cfg, float& wanderAngle);

// Avoid: steer away from a circular obstacle.
Vec2 steerAvoid(const Vec2& position, const Vec2& velocity, const Vec2& obstacle,
                float obstacleRadius, const SteeringConfig& cfg);

// Separation: steer away from nearby neighbors (for crowd behavior).
Vec2 steerSeparation(const Vec2& position,
                     const std::vector<Vec2>& neighbors,
                     float neighborRadius, const SteeringConfig& cfg);

// --------------------------------------------------------------------------
// Behavior Tree
// --------------------------------------------------------------------------
// A complete behavior tree: holds a root node, a blackboard, and ticks the
// entire tree each update.
class BehaviorTree {
public:
    BehaviorTree() = default;
    explicit BehaviorTree(std::shared_ptr<BTNode> root)
        : root_(std::move(root)) {}

    void setRoot(std::shared_ptr<BTNode> root) {
        root_ = std::move(root);
        reset();
    }

    // Use an external blackboard. If not set, the tree's own internal
    // blackboard is used.
    void setBlackboard(Blackboard* bb) { blackboardPtr_ = bb; }
    Blackboard& blackboard() { return blackboardPtr_ ? *blackboardPtr_ : internal_; }
    const Blackboard& blackboard() const {
        return blackboardPtr_ ? *blackboardPtr_ : internal_;
    }

    TreeStatus tick(float dt);
    void reset();

    bool hasRoot() const { return root_ != nullptr; }
    const std::shared_ptr<BTNode>& root() const { return root_; }

    // Track statistics
    int tickCount() const { return tickCount_; }
    TreeStatus lastStatus() const { return lastStatus_; }

private:
    std::shared_ptr<BTNode> root_;
    Blackboard internal_;
    Blackboard* blackboardPtr_ = nullptr;
    TreeStatus lastStatus_ = TreeStatus::Idle;
    int tickCount_ = 0;
};

} // namespace fm
