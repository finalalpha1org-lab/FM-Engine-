// ============================================================================
// FM Engine — AI Behavior Tree & Steering Behaviors (Step 28h)
// ----------------------------------------------------------------------------
// Implementation of the behavior tree engine and steering behaviors.
// ============================================================================
#include "ai/BehaviorTree.h"

#include <algorithm>
#include <cmath>

namespace fm {

namespace {
constexpr float kEpsilon = 1e-6f;
} // namespace

// --------------------------------------------------------------------------
// Composite: Sequence
// --------------------------------------------------------------------------
TreeStatus BTSequence::tick(Blackboard& bb, float dt) {
    while (currentIndex_ < children_.size()) {
        TreeStatus status = children_[currentIndex_]->tick(bb, dt);
        if (status == TreeStatus::Running)
            return TreeStatus::Running;
        if (status == TreeStatus::Failure) {
            // Reset and restart from the beginning on failure.
            for (std::size_t i = 0; i < currentIndex_; ++i)
                children_[i]->reset();
            currentIndex_ = 0;
            return TreeStatus::Failure;
        }
        // Success: advance to next child.
        ++currentIndex_;
    }
    // All children succeeded. Do not reset children here — nodes manage
    // their own internal state (e.g. Cooldown timers). The tree-level
    // reset() handles full resets.
    currentIndex_ = 0;
    return TreeStatus::Success;
}

// --------------------------------------------------------------------------
// Composite: Selector
// --------------------------------------------------------------------------
TreeStatus BTSelector::tick(Blackboard& bb, float dt) {
    while (currentIndex_ < children_.size()) {
        TreeStatus status = children_[currentIndex_]->tick(bb, dt);
        if (status == TreeStatus::Running)
            return TreeStatus::Running;
        if (status == TreeStatus::Success) {
            // Reset only the children before the current one so the next
            // tick starts fresh. Do not reset the successful child (it may
            // hold state like Cooldown timers).
            for (std::size_t i = 0; i < currentIndex_; ++i)
                children_[i]->reset();
            currentIndex_ = 0;
            return TreeStatus::Success;
        }
        // Failure: try next child.
        ++currentIndex_;
    }
    // All children failed.
    for (auto& c : children_) c->reset();
    currentIndex_ = 0;
    return TreeStatus::Failure;
}

// --------------------------------------------------------------------------
// Composite: Parallel
// --------------------------------------------------------------------------
TreeStatus BTParallel::tick(Blackboard& bb, float dt) {
    int numChildren = static_cast<int>(children_.size());
    if (numChildren == 0) return TreeStatus::Failure;

    int successCount = 0;
    int failCount = 0;

    for (auto& child : children_) {
        TreeStatus status = child->tick(bb, dt);
        if (status == TreeStatus::Success)
            ++successCount;
        else if (status == TreeStatus::Failure)
            ++failCount;
        else if (status == TreeStatus::Running) {
            // If any child is still running, and the policy requires all
            // to succeed, we must keep running.
            if (policy_ == Policy::AllSuccess || policy_ == Policy::MajoritySuccess) {
                return TreeStatus::Running;
            }
        }
    }

    switch (policy_) {
    case Policy::AllSuccess:
        return successCount == numChildren ? TreeStatus::Success
                                          : TreeStatus::Failure;
    case Policy::AllFail:
        return failCount == numChildren ? TreeStatus::Success
                                        : TreeStatus::Failure;
    case Policy::MajoritySuccess:
        return successCount >= (numChildren / 2 + 1) ? TreeStatus::Success
                                                    : TreeStatus::Failure;
    case Policy::MajorityFail:
        return failCount >= (numChildren / 2 + 1) ? TreeStatus::Success
                                                  : TreeStatus::Failure;
    }
    return TreeStatus::Failure;
}

// --------------------------------------------------------------------------
// Decorator: Inverter
// --------------------------------------------------------------------------
TreeStatus BTInverter::tick(Blackboard& bb, float dt) {
    if (!child_) return TreeStatus::Failure;
    TreeStatus status = child_->tick(bb, dt);
    switch (status) {
    case TreeStatus::Success: return TreeStatus::Failure;
    case TreeStatus::Failure: return TreeStatus::Success;
    default: return status;
    }
}

// --------------------------------------------------------------------------
// Decorator: Succeeder
// --------------------------------------------------------------------------
TreeStatus BTSucceeder::tick(Blackboard& bb, float dt) {
    if (!child_) return TreeStatus::Success;
    TreeStatus status = child_->tick(bb, dt);
    if (status == TreeStatus::Running) return TreeStatus::Running;
    return TreeStatus::Success;
}

// --------------------------------------------------------------------------
// Decorator: Failer
// --------------------------------------------------------------------------
TreeStatus BTFailer::tick(Blackboard& bb, float dt) {
    if (!child_) return TreeStatus::Failure;
    TreeStatus status = child_->tick(bb, dt);
    if (status == TreeStatus::Running) return TreeStatus::Running;
    return TreeStatus::Failure;
}

// --------------------------------------------------------------------------
// Decorator: Repeater
// --------------------------------------------------------------------------
TreeStatus BTRepeater::tick(Blackboard& bb, float dt) {
    if (!child_) return TreeStatus::Failure;
    TreeStatus status = child_->tick(bb, dt);
    if (status == TreeStatus::Running)
        return TreeStatus::Running;
    if (status == TreeStatus::Success) {
        ++repeatCount_;
        child_->reset();
        if (count_ == 0 || repeatCount_ < count_) {
            return TreeStatus::Running;
        }
        return TreeStatus::Success;
    }
    // Child failed: propagate failure.
    return TreeStatus::Failure;
}

// --------------------------------------------------------------------------
// Decorator: Cooldown
// --------------------------------------------------------------------------
TreeStatus BTCooldown::tick(Blackboard& bb, float dt) {
    if (!child_) return TreeStatus::Failure;

    if (inCooldown_) {
        cooldownTimer_ -= dt;
        if (cooldownTimer_ > 1e-6f)
            return TreeStatus::Running;
        // Cooldown expired: fall through to run the child.
        inCooldown_ = false;
        cooldownTimer_ = 0.0f;
    }

    TreeStatus status = child_->tick(bb, dt);
    if (status == TreeStatus::Running)
        return TreeStatus::Running;

    // Child finished: enter cooldown.
    inCooldown_ = true;
    cooldownTimer_ = cooldownTime_;
    return status;
}

// --------------------------------------------------------------------------
// Decorator: RateLimiter
// --------------------------------------------------------------------------
TreeStatus BTRateLimiter::tick(Blackboard& bb, float dt) {
    if (!child_) return TreeStatus::Failure;

    if (!ready_) {
        timer_ -= dt;
        if (timer_ > 1e-6f)
            return TreeStatus::Running;
        // Interval expired: fall through to run the child.
        ready_ = true;
        timer_ = 0.0f;
    }

    TreeStatus status = child_->tick(bb, dt);
    if (status == TreeStatus::Running)
        return TreeStatus::Running;

    // Child finished: start the interval.
    ready_ = false;
    timer_ = interval_;
    return status;
}

// --------------------------------------------------------------------------
// Leaf: BTAction
// --------------------------------------------------------------------------
TreeStatus BTAction::tick(Blackboard& bb, float dt) {
    if (!callback_) return TreeStatus::Failure;
    return callback_(bb, dt);
}

// --------------------------------------------------------------------------
// Leaf: BTCondition
// --------------------------------------------------------------------------
TreeStatus BTCondition::tick(Blackboard& bb, float) {
    if (!predicate_) return TreeStatus::Failure;
    return predicate_(bb) ? TreeStatus::Success : TreeStatus::Failure;
}

// --------------------------------------------------------------------------
// Leaf: BTWait
// --------------------------------------------------------------------------
TreeStatus BTWait::tick(Blackboard&, float dt) {
    timer_ += dt;
    if (timer_ >= duration_) {
        timer_ = 0.0f;
        return TreeStatus::Success;
    }
    return TreeStatus::Running;
}

// --------------------------------------------------------------------------
// Steering Behaviors
// --------------------------------------------------------------------------
namespace {
// Normalize a vector, returning zero if too small.
Vec2 safeNormalized(const Vec2& v) {
    float len = v.length();
    if (len < kEpsilon) return Vec2(0.0f, 0.0f);
    return v / len;
}

// Clamp a vector's magnitude to maxMag.
Vec2 clampMagnitude(const Vec2& v, float maxMag) {
    float len = v.length();
    if (len < kEpsilon || len <= maxMag) return v;
    return safeNormalized(v) * maxMag;
}
} // namespace

Vec2 steerSeek(const Vec2& position, const Vec2& velocity, const Vec2& target,
               const SteeringConfig& cfg) {
    Vec2 desired = target - position;
    float dist = desired.length();
    if (dist < kEpsilon) return Vec2(0.0f, 0.0f);
    desired = safeNormalized(desired) * cfg.maxSpeed;
    Vec2 steer = desired - velocity;
    return clampMagnitude(steer, cfg.maxForce);
}

Vec2 steerFlee(const Vec2& position, const Vec2& velocity, const Vec2& target,
               const SteeringConfig& cfg) {
    Vec2 desired = position - target;
    float dist = desired.length();
    if (dist < kEpsilon) return Vec2(0.0f, 0.0f);
    desired = safeNormalized(desired) * cfg.maxSpeed;
    Vec2 steer = desired - velocity;
    return clampMagnitude(steer, cfg.maxForce);
}

Vec2 steerArrive(const Vec2& position, const Vec2& velocity, const Vec2& target,
                 const SteeringConfig& cfg) {
    Vec2 desired = target - position;
    float dist = desired.length();
    if (dist < kEpsilon) return Vec2(0.0f, 0.0f);

    // Slow down within the slow radius.
    float speed = cfg.maxSpeed;
    if (dist < cfg.slowRadius) {
        speed = (cfg.maxSpeed * dist) / cfg.slowRadius;
    }
    if (dist < cfg.arrivalRadius) {
        return Vec2(0.0f, 0.0f);
    }

    desired = safeNormalized(desired) * speed;
    Vec2 steer = desired - velocity;
    return clampMagnitude(steer, cfg.maxForce);
}

Vec2 steerWander(const Vec2& position, const Vec2& velocity,
                 const SteeringConfig& cfg, float& wanderAngle) {
    // Wander: project a point ahead of the agent and add random jitter
    // to the wander angle, then steer toward that point.
    float forwardDist = cfg.wanderDistance;
    Vec2 forward = velocity.length() > kEpsilon ? safeNormalized(velocity)
                                                : Vec2(1.0f, 0.0f);
    Vec2 circleCenter = position + forward * forwardDist;

    // Randomly jitter the wander angle.
    wanderAngle += (static_cast<float>(rand()) / RAND_MAX * 2.0f - 1.0f) *
                   cfg.wanderJitter;

    Vec2 offset(std::cos(wanderAngle) * forwardDist,
                std::sin(wanderAngle) * forwardDist);
    Vec2 target = circleCenter + offset;

    return steerSeek(position, velocity, target, cfg);
}

Vec2 steerAvoid(const Vec2& position, const Vec2& velocity, const Vec2& obstacle,
                float obstacleRadius, const SteeringConfig& cfg) {
    Vec2 toObstacle = obstacle - position;
    float dist = toObstacle.length();
    float safeDist = obstacleRadius + 1.0f; // 1 unit of personal space

    if (dist > safeDist) return Vec2(0.0f, 0.0f);

    // Calculate the point on the edge of the safe radius closest to us.
    Vec2 desired;
    if (dist < kEpsilon) {
        // Agent is inside the obstacle: flee in the opposite of velocity.
        desired = -velocity;
        if (desired.lengthSq() < kEpsilon) desired = Vec2(1.0f, 0.0f);
    } else {
        // Steer away from the obstacle.
        desired = safeNormalized(toObstacle) * -cfg.maxSpeed;
    }

    Vec2 steer = desired - velocity;
    return clampMagnitude(steer, cfg.maxForce);
}

Vec2 steerSeparation(const Vec2& position,
                     const std::vector<Vec2>& neighbors,
                     float neighborRadius, const SteeringConfig& cfg) {
    Vec2 steer(0.0f, 0.0f);
    int count = 0;

    for (const Vec2& neighbor : neighbors) {
        Vec2 diff = position - neighbor;
        float dist = diff.length();
        if (dist < kEpsilon || dist > neighborRadius) continue;

        // Weight by inverse distance (closer neighbors matter more).
        float weight = 1.0f / (dist + kEpsilon);
        steer = steer + safeNormalized(diff) * weight;
        ++count;
    }

    if (count == 0) return Vec2(0.0f, 0.0f);

    // Average the steering and clamp.
    steer = steer / static_cast<float>(count);
    steer = clampMagnitude(steer, cfg.maxForce);
    return steer;
}

// --------------------------------------------------------------------------
// Behavior Tree
// --------------------------------------------------------------------------
TreeStatus BehaviorTree::tick(float dt) {
    if (!root_) return TreeStatus::Idle;

    Blackboard& bb = blackboardPtr_ ? *blackboardPtr_ : internal_;
    lastStatus_ = root_->tick(bb, dt);
    ++tickCount_;
    return lastStatus_;
}

void BehaviorTree::reset() {
    if (root_) root_->reset();
    lastStatus_ = TreeStatus::Idle;
    tickCount_ = 0;
}

} // namespace fm
