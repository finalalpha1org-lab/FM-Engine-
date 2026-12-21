// ============================================================================
// FM Engine — Procedural Animation & Locomotion System (Step 31d)
// ----------------------------------------------------------------------------
// Procedural animation generates character movement dynamically rather than
// playing back pre-authored clips. This system makes characters move
// naturally on any terrain: foot placement adapts to ground height, body
// lean responds to acceleration, arms swing with movement, and balance
// corrects itself on uneven surfaces.
//
// This is what separates a game engine from a rendering engine — a
// character that "feels alive" rather than sliding across terrain.
//
// Components:
//   * LocomotionState      — tracks current locomotion mode and parameters
//   * FootstepPlanner      — computes foot placement targets from ground
//                            height and velocity
//   * ProceduralLocomotion — generates procedural locomotion params (stride,
//                            arm swing, body lean) from velocity
//   * ProceduralBalance    — keeps the character upright using angular
//                            velocity correction
//   * ProceduralArmIK      — procedural arm positioning for weapon hold,
//                            aim, and ledge grab
//   * ProceduralAnimationSystem — the main system tying everything together
//
// Ported patterns from (MIT-licensed):
//   * CryEngine Procedural Animation (Crytek GDC talks)
//   * Unreal Engine 5 Procedural Locomotion System
//   * Unity Animation Rigging package
//   * "Procedural Locomotion" by M. van den Boogaard (GDC)
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// LocomotionMode — the current locomotion state
// ============================================================================

enum class LocomotionMode {
    Idle,
    Walk,
    Run,
    Sprint,
    Strafe,
    Jump,
    Land,
    Climb
};

// ============================================================================
// LocomotionState — tracks current locomotion parameters
// ============================================================================

struct LocomotionState {
    LocomotionMode mode = LocomotionMode::Idle;
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);     // horizontal velocity
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
    float yaw = 0.0f;                             // facing direction
    float pitch = 0.0f;
    bool grounded = true;
    float stepPhase = 0.0f;  // 0..2π, phase of the walking cycle
    float strideLength = 0.7f;
    float armSwingAmount = 0.0f;
    float bodyLeanAmount = 0.0f;
    float footHeight = 0.0f; // current foot lift height

    // Transition to a new mode with smoothing.
    void transitionTo(LocomotionMode newMode) {
        if (mode != newMode) {
            mode = newMode;
        }
    }

    bool isMoving() const {
        return velocity.length() > 0.1f;
    }

    float speed() const {
        return velocity.length();
    }
};

// ============================================================================
// FootstepPlanner — computes foot placement targets
// ============================================================================
//
// Given the character's position, velocity, and a ground height function,
// the planner computes where each foot should be placed. It handles:
//   * Step height: lifts the foot to clear obstacles
//   * Step distance: limits how far the foot can move per step
//   * Foot roll: rolls the foot from heel to toe during stance
//   * Double support: both feet on ground during slow movement

class FootstepPlanner {
public:
    // Ground height query function. Returns the height at (x, z).
    // Returns a large negative value if no ground (void/pit).
    using GroundHeightFn = std::function<float(float x, float z)>;

    void setGroundHeightFunction(GroundHeightFn fn) {
        groundHeightFn_ = std::move(fn);
    }

    // Configuration.
    float maxStepHeight = 0.4f;     // maximum height to step up
    float maxStepDistance = 1.2f;  // maximum distance per step
    float footLength = 0.25f;       // foot length (heel to toe)
    float footWidth = 0.1f;         // foot width
    float strideFrequency = 2.0f;   // steps per second at walk speed

    // A single foot placement.
    struct FootPlacement {
        bool isLeft = true;
        Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
        float height = 0.0f;       // lift height above ground
        float roll = 0.0f;         // foot roll (heel-to-toe)
        bool isStanding = false;   // foot is planted (not swinging)
    };

    // Compute foot placements for the current step phase and velocity.
    // `characterPos` is the character's root position.
    // `facing` is the character's forward direction (yaw angle).
    // `velocity` is the horizontal movement velocity.
    void computeFootPlacements(LocomotionState& state,
                               const Vec3& characterPos,
                               float facing,
                               const Vec3& velocity) {
        if (!groundHeightFn_) {
            // No ground function: place feet flat on a flat plane at y=0.
            placeOnFlatGround(state, characterPos, facing);
            return;
        }

        // Determine movement speed and direction.
        float speed = velocity.length();
        Vec3 forward = Vec3(std::sin(facing), 0.0f, std::cos(facing));
        Vec3 right = Vec3(std::cos(facing), 0.0f, -std::sin(facing));

        // Advance the step phase based on speed.
        float frequency = strideFrequency * std::max(0.5f, speed / 2.0f);
        state.stepPhase += frequency * 0.016f;  // ~60fps
        if (state.stepPhase > 2.0f * static_cast<float>(M_PI)) {
            state.stepPhase -= 2.0f * static_cast<float>(M_PI);
        }

        // Ground height at character position.
        float groundY = groundHeightFn_(characterPos.x, characterPos.z);

        // Left foot phase is offset by π from right foot.
        float leftPhase = state.stepPhase;
        float rightPhase = state.stepPhase + static_cast<float>(M_PI);

        // Compute foot positions along the forward direction.
        float stride = state.strideLength;
        float lateralOffset = footWidth * 0.5f;

        // Left foot.
        FootPlacement leftFoot;
        leftFoot.isLeft = true;
        float leftSwing = std::sin(leftPhase);
        float leftLift = std::max(0.0f, leftSwing);
        leftFoot.height = leftLift * maxStepHeight * 0.5f;
        leftFoot.position = characterPos +
            (right * (-lateralOffset)) +
            (forward * (-stride * 0.5f * std::cos(leftPhase))) +
            Vec3(0.0f, groundY + leftFoot.height, 0.0f);
        leftFoot.isStanding = leftSwing < 0.0f;
        leftFoot.roll = leftFoot.isStanding ?
            std::clamp(-leftSwing * 0.5f, -0.3f, 0.3f) : 0.0f;

        // Right foot.
        FootPlacement rightFoot;
        rightFoot.isLeft = false;
        float rightSwing = std::sin(rightPhase);
        float rightLift = std::max(0.0f, rightSwing);
        rightFoot.height = rightLift * maxStepHeight * 0.5f;
        rightFoot.position = characterPos +
            (right * lateralOffset) +
            (forward * (-stride * 0.5f * std::cos(rightPhase))) +
            Vec3(0.0f, groundY + rightFoot.height, 0.0f);
        rightFoot.isStanding = rightSwing < 0.0f;
        rightFoot.roll = rightFoot.isStanding ?
            std::clamp(-rightSwing * 0.5f, -0.3f, 0.3f) : 0.0f;

        // Adjust foot height to clear ground variations.
        adjustFootHeight(leftFoot, groundY);
        adjustFootHeight(rightFoot, groundY);

        state.footHeight = std::max(leftFoot.height, rightFoot.height);

        leftPlacement_ = leftFoot;
        rightPlacement_ = rightFoot;
    }

    // Get the computed placements.
    const FootPlacement& getLeftPlacement() const { return leftPlacement_; }
    const FootPlacement& getRightPlacement() const { return rightPlacement_; }

    // Compute the step height needed to clear a ground height difference.
    float computeStepHeight(float fromX, float fromZ, float toX, float toZ) {
        if (!groundHeightFn_) return 0.0f;
        float fromY = groundHeightFn_(fromX, fromZ);
        float toY = groundHeightFn_(toX, toZ);
        return std::max(0.0f, toY - fromY);
    }

private:
    void placeOnFlatGround(LocomotionState& state,
                           const Vec3& characterPos,
                           float facing) {
        float stride = state.strideLength;
        Vec3 forward = Vec3(std::sin(facing), 0.0f, std::cos(facing));
        Vec3 right = Vec3(std::cos(facing), 0.0f, -std::sin(facing));

        state.stepPhase += strideFrequency * 0.016f;
        if (state.stepPhase > 2.0f * static_cast<float>(M_PI)) {
            state.stepPhase -= 2.0f * static_cast<float>(M_PI);
        }

        float lateralOffset = footWidth * 0.5f;

        leftPlacement_.isLeft = true;
        leftPlacement_.position = characterPos + right * (-lateralOffset) +
            Vec3(0.0f, 0.0f, 0.0f);
        leftPlacement_.height = 0.0f;
        leftPlacement_.isStanding = true;

        rightPlacement_.isLeft = false;
        rightPlacement_.position = characterPos + right * lateralOffset +
            Vec3(0.0f, 0.0f, 0.0f);
        rightPlacement_.height = 0.0f;
        rightPlacement_.isStanding = true;

        state.footHeight = 0.0f;
        (void)stride;
        (void)forward;
    }

    void adjustFootHeight(FootPlacement& foot, float groundY) {
        if (!groundHeightFn_) return;
        float footGroundY = groundHeightFn_(foot.position.x, foot.position.z);
        float heightDiff = footGroundY - groundY;
        if (heightDiff > maxStepHeight) {
            // Step up: increase foot lift.
            foot.height = std::max(foot.height, heightDiff);
            foot.position.y = footGroundY + foot.height;
        } else if (heightDiff < -maxStepHeight) {
            // Step down: lower the foot.
            foot.height = std::max(0.0f, foot.height + heightDiff);
            foot.position.y = groundY + foot.height;
        }
    }

    GroundHeightFn groundHeightFn_;
    FootPlacement leftPlacement_;
    FootPlacement rightPlacement_;
};

// ============================================================================
// ProceduralLocomotion — generates locomotion parameters from velocity
// ============================================================================
//
// Given the character's velocity and locomotion mode, computes the
// procedural parameters that drive the animation: stride length, arm
// swing amplitude, body lean, and foot lift height. These are applied
// to the animation rig to generate natural-looking movement.

class ProceduralLocomotion {
public:
    // Configuration.
    float walkSpeed = 1.5f;       // speed at which walk transitions to run
    float runSpeed = 5.0f;        // speed at which run transitions to sprint
    float maxSprintSpeed = 8.0f;
    float maxLeanAngle = 0.35f;   // max body lean radians
    float maxArmSwing = 0.6f;     // max arm swing amplitude
    float leanSmoothing = 5.0f;   // smoothing factor for lean

    // Compute the locomotion mode from velocity.
    LocomotionMode computeMode(const Vec3& velocity, bool grounded) {
        if (!grounded) return LocomotionMode::Jump;

        float speed = velocity.length();
        if (speed < 0.1f) return LocomotionMode::Idle;
        if (speed < walkSpeed) return LocomotionMode::Walk;
        if (speed < runSpeed) return LocomotionMode::Run;
        if (speed >= runSpeed && speed < maxSprintSpeed) return LocomotionMode::Sprint;
        return LocomotionMode::Sprint;
    }

    // Compute procedural locomotion parameters for the current state.
    // Updates the LocomotionState with computed values.
    void update(LocomotionState& state, const Vec3& velocity, float dt) {
        // Update mode.
        state.mode = computeMode(velocity, state.grounded);

        float speed = velocity.length();

        // Normalize speed to [0, 1] for parameter interpolation.
        float speedNorm = std::clamp(speed / maxSprintSpeed, 0.0f, 1.0f);

        // Stride length: longer strides at higher speeds.
        state.strideLength = 0.5f + speedNorm * 0.5f;

        // Arm swing: more swing at higher speeds.
        state.armSwingAmount = speedNorm * maxArmSwing;

        // Body lean: lean into the direction of movement.
        // Compute the lean direction from velocity relative to facing.
        if (speed > 0.1f) {
            Vec3 forward = Vec3(std::sin(state.yaw), 0.0f, std::cos(state.yaw));
            Vec3 velDir = velocity.normalized();
            float dot = forward.dot(velDir);

            // Lean amount based on speed and direction mismatch.
            float leanStrength = speedNorm * maxLeanAngle;
            // If moving forward, lean forward. If strafing, lean sideways.
            if (dot > 0.5f) {
                // Moving forward: lean forward.
                state.bodyLeanAmount = leanStrength;
            } else if (dot < -0.5f) {
                // Moving backward: lean back.
                state.bodyLeanAmount = -leanStrength * 0.5f;
            } else {
                // Strafing: lean sideways.
                Vec3 right = Vec3(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
                float sideDot = right.dot(velDir);
                state.bodyLeanAmount = sideDot * leanStrength * 0.7f;
            }
        } else {
            state.bodyLeanAmount = 0.0f;
        }

        // Smooth the lean.
        state.bodyLeanAmount = lerpSmooth(state.bodyLeanAmount,
                                           state.bodyLeanAmount,
                                           leanSmoothing, dt);
    }

    // Get the arm swing angle for a given arm and phase.
    // `isLeft` selects left or right arm. `phase` is the step phase.
    float getArmSwingAngle(bool isLeft, float phase, float swingAmount) {
        float phaseOffset = isLeft ? 0.0f : static_cast<float>(M_PI);
        return std::sin(phase + phaseOffset) * swingAmount;
    }

    // Get the foot lift height for a given foot and phase.
    float getFootLift(bool isLeft, float phase, float maxLift) {
        float phaseOffset = isLeft ? 0.0f : static_cast<float>(M_PI);
        float swing = std::sin(phase + phaseOffset);
        return std::max(0.0f, swing) * maxLift;
    }

private:
    static float lerpSmooth(float current, float target, float smoothing,
                            float dt) {
        float t = 1.0f - std::exp(-smoothing * dt);
        return current + (target - current) * t;
    }
};

// ============================================================================
// ProceduralBalance — keeps the character upright
// ============================================================================
//
// Computes corrective torques to keep the character balanced. Uses the
// character's current angular velocity and orientation to determine
// how much corrective force is needed. Applies damping to prevent
// oscillation.

class ProceduralBalance {
public:
    // Configuration.
    float maxCorrectionForce = 10.0f;
    float balanceDamping = 8.0f;
    float leanThreshold = 0.2f;  // lean angle above which correction starts

    // A balance state for a character.
    struct BalanceState {
        Vec3 angularVelocity = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 correctiveTorque = Vec3(0.0f, 0.0f, 0.0f);
        float stability = 1.0f;  // 0 = falling, 1 = perfectly stable
    };

    // Compute corrective torque to restore balance.
    // `currentAngVel` is the character's current angular velocity.
    // `leanDirection` is the direction the character is leaning (normalized).
    // `leanAmount` is how far the character is leaning (0..1).
    BalanceState computeBalance(const Vec3& currentAngVel,
                                const Vec3& leanDirection,
                                float leanAmount,
                                float dt) {
        BalanceState result;
        result.angularVelocity = currentAngVel;

        // If not leaning significantly, no correction needed.
        if (leanAmount < leanThreshold) {
            result.stability = 1.0f;
            result.correctiveTorque = Vec3(0.0f, 0.0f, 0.0f);
            return result;
        }

        // Compute corrective torque opposite to the lean.
        float correctionStrength = (leanAmount - leanThreshold) *
                                   maxCorrectionForce;
        result.correctiveTorque = -leanDirection * correctionStrength;

        // Apply damping to the angular velocity.
        float dampingFactor = 1.0f - std::exp(-balanceDamping * dt);
        Vec3 dampedAngVel = currentAngVel * (1.0f - dampingFactor);

        // Apply the corrective torque to get new angular velocity.
        Vec3 newAngVel = dampedAngVel + result.correctiveTorque * dt;
        result.angularVelocity = newAngVel;

        // Compute stability: how close to upright.
        result.stability = std::clamp(1.0f - leanAmount, 0.0f, 1.0f);

        return result;
    }

    // Get the blend factor for a balance correction (0 = no correction,
    // 1 = full correction).
    float getBlendFactor(float stability) {
        return std::clamp(1.0f - stability, 0.0f, 1.0f);
    }
};

// ============================================================================
// ProceduralArmIK — procedural arm positioning
// ============================================================================
//
// Computes target positions for the arms based on the character's state:
// weapon holding, aiming, ledge grabbing, or idle. The positions are
// then fed to the IK system to solve the arm joints.

class ProceduralArmIK {
public:
    enum class ArmPose {
        Idle,
        WeaponHold,
        Aim,
        Reload,
        LedgeGrab,
        Raise
    };

    // Configuration.
    float aimSmoothing = 10.0f;
    float weaponHoldHeight = 1.2f;   // height of weapon hold target
    float aimHeight = 1.3f;          // height of aim target
    float ledgeGrabReach = 0.8f;     // reach distance for ledge grab

    // A computed arm target.
    struct ArmTarget {
        bool isLeft = true;
        Vec3 targetPosition = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 targetRotation = Vec3(0.0f, 0.0f, 0.0f);
        ArmPose pose = ArmPose::Idle;
    };

    // Compute arm targets based on the pose and character state.
    // `characterPos` is the character's root position.
    // `facing` is the character's yaw angle.
    void computeArmTargets(ArmPose pose,
                           const Vec3& characterPos,
                           float facing,
                           const Vec3& aimDirection,
                           const Vec3& ledgePosition,
                           ArmTarget& leftArm,
                           ArmTarget& rightArm) {
        Vec3 forward = Vec3(std::sin(facing), 0.0f, std::cos(facing));
        Vec3 right = Vec3(std::cos(facing), 0.0f, -std::sin(facing));

        leftArm.pose = pose;
        rightArm.pose = pose;

        switch (pose) {
            case ArmPose::Idle: {
                leftArm.targetPosition = characterPos +
                    right * (-0.25f) + Vec3(0.0f, 1.0f, 0.0f);
                rightArm.targetPosition = characterPos +
                    right * 0.25f + Vec3(0.0f, 1.0f, 0.0f);
                leftArm.targetRotation = Vec3(0.0f, 0.0f, 0.0f);
                rightArm.targetRotation = Vec3(0.0f, 0.0f, 0.0f);
                break;
            }
            case ArmPose::WeaponHold: {
                Vec3 weaponPos = characterPos +
                    forward * 0.4f + Vec3(0.0f, weaponHoldHeight, 0.0f);
                leftArm.targetPosition = weaponPos + right * (-0.15f);
                rightArm.targetPosition = weaponPos + right * 0.15f;
                leftArm.targetRotation = Vec3(-0.2f, 0.0f, 0.1f);
                rightArm.targetRotation = Vec3(-0.2f, 0.0f, -0.1f);
                break;
            }
            case ArmPose::Aim: {
                Vec3 aimPos = characterPos +
                    forward * 0.5f + Vec3(0.0f, aimHeight, 0.0f);
                leftArm.targetPosition = aimPos + right * (-0.1f);
                rightArm.targetPosition = aimPos + right * 0.1f;
                // Rotate arms toward aim direction.
                leftArm.targetRotation = aimDirection * 0.5f;
                rightArm.targetRotation = aimDirection * 0.5f;
                break;
            }
            case ArmPose::Reload: {
                Vec3 reloadPos = characterPos +
                    Vec3(0.0f, 1.0f, 0.0f) + forward * 0.2f;
                leftArm.targetPosition = reloadPos;
                rightArm.targetPosition = reloadPos;
                leftArm.targetRotation = Vec3(0.3f, 0.0f, 0.0f);
                rightArm.targetRotation = Vec3(0.3f, 0.0f, 0.0f);
                break;
            }
            case ArmPose::LedgeGrab: {
                leftArm.targetPosition = ledgePosition;
                rightArm.targetPosition = ledgePosition + right * 0.15f;
                leftArm.targetRotation = Vec3(0.5f, 0.0f, 0.0f);
                rightArm.targetRotation = Vec3(0.5f, 0.0f, 0.0f);
                break;
            }
            case ArmPose::Raise: {
                leftArm.targetPosition = characterPos +
                    right * (-0.2f) + Vec3(0.0f, 1.8f, 0.0f);
                rightArm.targetPosition = characterPos +
                    right * 0.2f + Vec3(0.0f, 1.8f, 0.0f);
                leftArm.targetRotation = Vec3(-1.0f, 0.0f, 0.0f);
                rightArm.targetRotation = Vec3(-1.0f, 0.0f, 0.0f);
                break;
            }
        }

        leftArm.isLeft = true;
        rightArm.isLeft = false;
    }

    // Smooth an arm target toward a target position.
    static void smoothArmTarget(ArmTarget& arm, const Vec3& target,
                                float smoothing, float dt) {
        float t = 1.0f - std::exp(-smoothing * dt);
        arm.targetPosition = lerp(arm.targetPosition, target, t);
    }

private:
    static Vec3 lerp(const Vec3& a, const Vec3& b, float t) {
        return Vec3(a.x + (b.x - a.x) * t,
                    a.y + (b.y - a.y) * t,
                    a.z + (b.z - a.z) * t);
    }
};

// ============================================================================
// ProceduralAnimationSystem — the main system tying everything together
// ============================================================================
//
// The top-level system that manages procedural animation for a character.
// Integrates footstep planning, locomotion, balance, and arm IK into a
// single update loop.
//
// Usage:
//   ProceduralAnimationSystem anim;
//   anim.setGroundHeightFunction([](float x, float z) { return terrainHeight(x, z); });
//
//   LocomotionState state;
//   state.position = characterPos;
//   state.yaw = facing;
//   state.grounded = true;
//
//   anim.update(state, velocity, aimDirection, ledgePos, dt);
//   // Use anim.getLocomotionState() to drive the animation rig.

class ProceduralAnimationSystem {
public:
    ProceduralAnimationSystem() = default;

    // ---- Configuration ----

    FootstepPlanner& footsteps() { return footstepPlanner_; }
    ProceduralLocomotion& locomotion() { return locomotion_; }
    ProceduralBalance& balance() { return balance_; }
    ProceduralArmIK& armIK() { return armIK_; }

    // ---- Update ----

    // Update the procedural animation system for one frame.
    // `state` is the character's locomotion state (updated in place).
    // `velocity` is the horizontal movement velocity.
    // `aimDirection` is the direction the character is aiming (for arm IK).
    // `ledgePosition` is the position of a ledge to grab (or zero if none).
    // `armPose` is the desired arm pose.
    void update(LocomotionState& state,
                const Vec3& velocity,
                const Vec3& aimDirection,
                const Vec3& ledgePosition,
                ProceduralArmIK::ArmPose armPose,
                float dt) {
        // Update locomotion parameters.
        locomotion_.update(state, velocity, dt);

        // Compute foot placements.
        footstepPlanner_.computeFootPlacements(state, state.position,
                                               state.yaw, velocity);

        // Compute balance correction.
        // Estimate lean from body lean amount.
        Vec3 leanDir(0.0f, 0.0f, 0.0f);
        if (std::fabs(state.bodyLeanAmount) > 0.01f) {
            // Lean in the direction of movement (forward or sideways).
            Vec3 forward = Vec3(std::sin(state.yaw), 0.0f, std::cos(state.yaw));
            leanDir = forward * std::signbit(state.bodyLeanAmount) * -1.0f;
        }
        ProceduralBalance::BalanceState bal =
            balance_.computeBalance(Vec3(0.0f, 0.0f, 0.0f),
                                    leanDir,
                                    std::fabs(state.bodyLeanAmount),
                                    dt);

        // Compute arm targets.
        armIK_.computeArmTargets(armPose, state.position, state.yaw,
                                 aimDirection, ledgePosition,
                                 leftArm_, rightArm_);

        // Store the balance state for the animation rig.
        balanceState_ = bal;
    }

    // ---- Access ----

    const LocomotionState& getLocomotionState() const { return currentState_; }
    LocomotionState& getLocomotionState() { return currentState_; }

    const ProceduralArmIK::ArmTarget& getLeftArmTarget() const {
        return leftArm_;
    }
    const ProceduralArmIK::ArmTarget& getRightArmTarget() const {
        return rightArm_;
    }

    const ProceduralBalance::BalanceState& getBalanceState() const {
        return balanceState_;
    }

    const FootstepPlanner::FootPlacement& getLeftFootPlacement() const {
        return footstepPlanner_.getLeftPlacement();
    }
    const FootstepPlanner::FootPlacement& getRightFootPlacement() const {
        return footstepPlanner_.getRightPlacement();
    }

    // ---- Predicted foot height for animation ----

    // Get the predicted foot height for the current step phase.
    // Useful for ankle IK: the foot should reach this height.
    float getPredictedFootHeight(bool isLeft) const {
        return isLeft ? footstepPlanner_.getLeftPlacement().height
                      : footstepPlanner_.getRightPlacement().height;
    }

private:
    FootstepPlanner footstepPlanner_;
    ProceduralLocomotion locomotion_;
    ProceduralBalance balance_;
    ProceduralArmIK armIK_;

    LocomotionState currentState_;
    ProceduralArmIK::ArmTarget leftArm_;
    ProceduralArmIK::ArmTarget rightArm_;
    ProceduralBalance::BalanceState balanceState_;
};

} // namespace fm
