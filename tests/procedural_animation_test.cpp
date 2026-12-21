// ============================================================================
// FM Engine — Procedural Animation Tests (Step 31d)
// ----------------------------------------------------------------------------
// Unit tests for ProceduralAnimationSystem: LocomotionState, FootstepPlanner,
// ProceduralLocomotion, ProceduralBalance, ProceduralArmIK, and the
// integrated system.
//
// License: MIT / FM Engine.
// ============================================================================
#include "animation/ProceduralAnimation.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

// ============================================================================
// LocomotionState
// ============================================================================
static void test_locomotion_state() {
    std::printf("-- LocomotionState --\n");

    fm::LocomotionState state;
    CHECK(state.mode == fm::LocomotionMode::Idle);
    CHECK(state.grounded);
    CHECK(!state.isMoving());
    CHECK_NEAR(state.speed(), 0.0f, 0.001f);

    // Set velocity and check.
    state.velocity = fm::Vec3(3.0f, 0.0f, 0.0f);
    CHECK(state.isMoving());
    CHECK_NEAR(state.speed(), 3.0f, 0.001f);

    // Transition.
    state.transitionTo(fm::LocomotionMode::Run);
    CHECK(state.mode == fm::LocomotionMode::Run);

    // Default values.
    CHECK(state.strideLength > 0.0f);
    CHECK(state.armSwingAmount == 0.0f);
    CHECK(state.bodyLeanAmount == 0.0f);
}

// ============================================================================
// ProceduralLocomotion: mode computation
// ============================================================================
static void test_locomotion_modes() {
    std::printf("-- ProceduralLocomotion: Modes --\n");

    fm::ProceduralLocomotion loc;

    CHECK(loc.computeMode(fm::Vec3(0, 0, 0), true) == fm::LocomotionMode::Idle);
    CHECK(loc.computeMode(fm::Vec3(0.5f, 0, 0), true) == fm::LocomotionMode::Walk);
    CHECK(loc.computeMode(fm::Vec3(3.0f, 0, 0), true) == fm::LocomotionMode::Run);
    CHECK(loc.computeMode(fm::Vec3(6.0f, 0, 0), true) == fm::LocomotionMode::Sprint);
    CHECK(loc.computeMode(fm::Vec3(1.0f, 0, 0), false) == fm::LocomotionMode::Jump);
}

// ============================================================================
// ProceduralLocomotion: parameter generation
// ============================================================================
static void test_locomotion_params() {
    std::printf("-- ProceduralLocomotion: Parameters --\n");

    fm::ProceduralLocomotion loc;
    fm::LocomotionState state;
    state.yaw = 0.0f;
    state.grounded = true;

    // Idle: no swing, no lean.
    loc.update(state, fm::Vec3(0, 0, 0), 0.016f);
    CHECK(state.mode == fm::LocomotionMode::Idle);
    CHECK_NEAR(state.armSwingAmount, 0.0f, 0.001f);
    CHECK_NEAR(state.bodyLeanAmount, 0.0f, 0.01f);

    // Walk forward: arm swing, forward lean.
    state.velocity = fm::Vec3(0, 0, 1.0f);
    loc.update(state, state.velocity, 0.016f);
    CHECK(state.mode == fm::LocomotionMode::Walk);
    CHECK(state.armSwingAmount > 0.0f);
    CHECK(state.bodyLeanAmount > 0.0f);  // lean forward

    // Run: more swing, more lean.
    state.velocity = fm::Vec3(0, 0, 3.0f);
    loc.update(state, state.velocity, 0.016f);
    CHECK(state.mode == fm::LocomotionMode::Run);
    CHECK(state.armSwingAmount > 0.2f);
    CHECK(state.bodyLeanAmount > 0.05f);

    // Sprint: max swing, max lean.
    state.velocity = fm::Vec3(0, 0, 7.0f);
    loc.update(state, state.velocity, 0.016f);
    CHECK(state.mode == fm::LocomotionMode::Sprint);
    CHECK(state.armSwingAmount > 0.4f);

    // Strafe: sideways lean.
    state.yaw = 0.0f;  // facing +Z
    state.velocity = fm::Vec3(3.0f, 0, 0);  // moving +X (right)
    loc.update(state, state.velocity, 0.016f);
    // Strafing should produce a sideways lean.
    CHECK(state.bodyLeanAmount != 0.0f);
}

// ============================================================================
// ProceduralLocomotion: arm swing & foot lift
// ============================================================================
static void test_arm_swing_foot_lift() {
    std::printf("-- ProceduralLocomotion: Arm Swing / Foot Lift --\n");

    fm::ProceduralLocomotion loc;

    // Arm swing: sin wave with phase offset between arms.
    float leftSwing = loc.getArmSwingAngle(true, 0.0f, 0.5f);
    float rightSwing = loc.getArmSwingAngle(false, 0.0f, 0.5f);
    CHECK_NEAR(leftSwing, 0.0f, 0.001f);
    CHECK_NEAR(rightSwing, 0.0f, 0.001f);  // offset by π, also 0

    float leftSwing2 = loc.getArmSwingAngle(true, 1.5708f, 0.5f);  // π/2
    float rightSwing2 = loc.getArmSwingAngle(false, 1.5708f, 0.5f);
    CHECK_NEAR(leftSwing2, 0.5f, 0.001f);
    CHECK_NEAR(rightSwing2, -0.5f, 0.001f);

    // Foot lift: always non-negative.
    float lift1 = loc.getFootLift(true, 0.0f, 0.2f);
    CHECK_NEAR(lift1, 0.0f, 0.001f);
    float lift2 = loc.getFootLift(true, 1.5708f, 0.2f);
    CHECK_NEAR(lift2, 0.2f, 0.001f);
    float lift3 = loc.getFootLift(true, 3.14159f, 0.2f);
    CHECK_NEAR(lift3, 0.0f, 0.001f);
}

// ============================================================================
// FootstepPlanner: flat ground
// ============================================================================
static void test_footstep_flat_ground() {
    std::printf("-- FootstepPlanner: Flat Ground --\n");

    fm::FootstepPlanner planner;
    fm::LocomotionState state;
    state.position = fm::Vec3(0, 0, 0);
    state.yaw = 0.0f;

    // No ground function set: falls back to flat ground.
    planner.computeFootPlacements(state, state.position, state.yaw,
                                   fm::Vec3(0, 0, 0));

    auto left = planner.getLeftPlacement();
    auto right = planner.getRightPlacement();

    CHECK(left.isLeft);
    CHECK(!right.isLeft);
    CHECK(left.isStanding);
    CHECK(right.isStanding);
    CHECK_NEAR(left.position.y, 0.0f, 0.001f);
    CHECK_NEAR(right.position.y, 0.0f, 0.001f);
}

// ============================================================================
// FootstepPlanner: with ground height function
// ============================================================================
static void test_footstep_with_ground() {
    std::printf("-- FootstepPlanner: Ground Height --\n");

    fm::FootstepPlanner planner;
    // Ground: flat at y=0, but a bump at x=1.
    planner.setGroundHeightFunction([](float x, float z) {
        if (x > 0.8f && x < 1.2f) return 0.5f;  // bump
        return 0.0f;
    });

    fm::LocomotionState state;
    state.position = fm::Vec3(0, 0, 0);
    state.yaw = 0.0f;
    state.strideLength = 0.7f;

    planner.computeFootPlacements(state, state.position, state.yaw,
                                   fm::Vec3(0, 0, 1.0f));

    // Step phase should have advanced.
    CHECK(state.stepPhase > 0.0f);

    // Foot placements should be computed.
    auto left = planner.getLeftPlacement();
    auto right = planner.getRightPlacement();
    CHECK(left.position.y >= 0.0f);
    CHECK(right.position.y >= 0.0f);
}

// ============================================================================
// FootstepPlanner: step height computation
// ============================================================================
static void test_step_height() {
    std::printf("-- FootstepPlanner: Step Height --\n");

    fm::FootstepPlanner planner;
    planner.setGroundHeightFunction([](float x, float z) {
        if (x > 1.0f) return 0.3f;  // step up
        return 0.0f;
    });

    float stepH = planner.computeStepHeight(0.5f, 0.0f, 1.5f, 0.0f);
    CHECK_NEAR(stepH, 0.3f, 0.001f);

    // No step: same height.
    stepH = planner.computeStepHeight(0.5f, 0.0f, 0.8f, 0.0f);
    CHECK_NEAR(stepH, 0.0f, 0.001f);
}

// ============================================================================
// ProceduralBalance
// ============================================================================
static void test_balance() {
    std::printf("-- ProceduralBalance --\n");

    fm::ProceduralBalance balance;

    // Not leaning: no correction.
    auto result = balance.computeBalance(fm::Vec3(0, 0, 0),
                                          fm::Vec3(1, 0, 0),
                                          0.0f, 0.016f);
    CHECK_NEAR(result.correctiveTorque.length(), 0.0f, 0.001f);
    CHECK_NEAR(result.stability, 1.0f, 0.001f);

    // Leaning: correction opposite to lean direction.
    result = balance.computeBalance(fm::Vec3(0, 0, 0),
                                     fm::Vec3(1, 0, 0),
                                     0.5f, 0.016f);
    CHECK(result.correctiveTorque.x < 0.0f);  // opposite to lean
    CHECK(result.stability < 1.0f);

    // Blend factor.
    float blend = balance.getBlendFactor(0.5f);
    CHECK_NEAR(blend, 0.5f, 0.001f);
    blend = balance.getBlendFactor(1.0f);
    CHECK_NEAR(blend, 0.0f, 0.001f);
    blend = balance.getBlendFactor(0.0f);
    CHECK_NEAR(blend, 1.0f, 0.001f);
}

// ============================================================================
// ProceduralArmIK: poses
// ============================================================================
static void test_arm_ik_poses() {
    std::printf("-- ProceduralArmIK: Poses --\n");

    fm::ProceduralArmIK armIK;
    fm::ProceduralArmIK::ArmTarget left, right;
    fm::Vec3 charPos(0, 0, 0);
    fm::Vec3 aimDir(0, 0, 1);
    fm::Vec3 ledgePos(0, 2, 0.5f);

    // Idle pose.
    armIK.computeArmTargets(fm::ProceduralArmIK::ArmPose::Idle,
                            charPos, 0.0f, aimDir, ledgePos, left, right);
    CHECK(left.isLeft);
    CHECK(!right.isLeft);
    CHECK_NEAR(left.targetPosition.y, 1.0f, 0.01f);
    CHECK_NEAR(right.targetPosition.y, 1.0f, 0.01f);
    CHECK_NEAR(left.targetPosition.x, -0.25f, 0.01f);
    CHECK_NEAR(right.targetPosition.x, 0.25f, 0.01f);

    // Weapon hold: arms forward.
    armIK.computeArmTargets(fm::ProceduralArmIK::ArmPose::WeaponHold,
                            charPos, 0.0f, aimDir, ledgePos, left, right);
    CHECK(left.targetPosition.z > 0.3f);  // forward
    CHECK(right.targetPosition.z > 0.3f);

    // Aim: arms forward and higher.
    armIK.computeArmTargets(fm::ProceduralArmIK::ArmPose::Aim,
                            charPos, 0.0f, aimDir, ledgePos, left, right);
    CHECK(left.targetPosition.y > 1.2f);
    CHECK(right.targetPosition.y > 1.2f);

    // Ledge grab: arms reach up to ledge.
    armIK.computeArmTargets(fm::ProceduralArmIK::ArmPose::LedgeGrab,
                            charPos, 0.0f, aimDir, ledgePos, left, right);
    CHECK_NEAR(left.targetPosition.y, 2.0f, 0.01f);
    CHECK(left.targetPosition.z > 0.4f);

    // Raise: arms up high.
    armIK.computeArmTargets(fm::ProceduralArmIK::ArmPose::Raise,
                            charPos, 0.0f, aimDir, ledgePos, left, right);
    CHECK(left.targetPosition.y > 1.7f);
    CHECK(right.targetPosition.y > 1.7f);
}

// ============================================================================
// ProceduralAnimationSystem: integrated update
// ============================================================================
static void test_system_update() {
    std::printf("-- ProceduralAnimationSystem: Update --\n");

    fm::ProceduralAnimationSystem system;

    // Set up a simple ground function.
    system.footsteps().setGroundHeightFunction([](float x, float z) {
        return 0.0f;
    });

    fm::LocomotionState state;
    state.position = fm::Vec3(0, 0, 0);
    state.yaw = 0.0f;
    state.grounded = true;

    // Update with walking velocity.
    system.update(state, fm::Vec3(0, 0, 1.0f),
                  fm::Vec3(0, 0, 1), fm::Vec3(),
                  fm::ProceduralArmIK::ArmPose::Idle, 0.016f);

    CHECK(state.mode == fm::LocomotionMode::Walk);
    CHECK(state.armSwingAmount > 0.0f);

    // Foot placements should be computed.
    auto leftFoot = system.getLeftFootPlacement();
    auto rightFoot = system.getRightFootPlacement();
    CHECK(leftFoot.isLeft);
    CHECK(!rightFoot.isLeft);

    // Arm targets should be set.
    auto leftArm = system.getLeftArmTarget();
    auto rightArm = system.getRightArmTarget();
    CHECK(leftArm.isLeft);
    CHECK(!rightArm.isLeft);
    CHECK_NEAR(leftArm.targetPosition.y, 1.0f, 0.01f);

    // Balance state should be set.
    auto bal = system.getBalanceState();
    CHECK(bal.stability >= 0.0f);
    CHECK(bal.stability <= 1.0f);
}

// ============================================================================
// ProceduralAnimationSystem: weapon hold
// ============================================================================
static void test_system_weapon_hold() {
    std::printf("-- ProceduralAnimationSystem: Weapon Hold --\n");

    fm::ProceduralAnimationSystem system;
    system.footsteps().setGroundHeightFunction([](float x, float z) {
        return 0.0f;
    });

    fm::LocomotionState state;
    state.position = fm::Vec3(0, 0, 0);
    state.yaw = 0.0f;
    state.grounded = true;

    system.update(state, fm::Vec3(0, 0, 3.0f),
                  fm::Vec3(0, 0, 1), fm::Vec3(),
                  fm::ProceduralArmIK::ArmPose::WeaponHold, 0.016f);

    auto leftArm = system.getLeftArmTarget();
    auto rightArm = system.getRightArmTarget();
    CHECK(leftArm.pose == fm::ProceduralArmIK::ArmPose::WeaponHold);
    CHECK(rightArm.pose == fm::ProceduralArmIK::ArmPose::WeaponHold);
    // Arms should be forward.
    CHECK(leftArm.targetPosition.z > 0.3f);
    CHECK(rightArm.targetPosition.z > 0.3f);
}

// ============================================================================
// ProceduralAnimationSystem: sprint
// ============================================================================
static void test_system_sprint() {
    std::printf("-- ProceduralAnimationSystem: Sprint --\n");

    fm::ProceduralAnimationSystem system;
    system.footsteps().setGroundHeightFunction([](float x, float z) {
        return 0.0f;
    });

    fm::LocomotionState state;
    state.position = fm::Vec3(0, 0, 0);
    state.yaw = 0.0f;
    state.grounded = true;

    system.update(state, fm::Vec3(0, 0, 7.0f),
                  fm::Vec3(0, 0, 1), fm::Vec3(),
                  fm::ProceduralArmIK::ArmPose::WeaponHold, 0.016f);

    CHECK(state.mode == fm::LocomotionMode::Sprint);
    CHECK(state.armSwingAmount > 0.3f);
    CHECK(state.bodyLeanAmount > 0.05f);
}

// ============================================================================
// Determinism
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    fm::ProceduralAnimationSystem sys1, sys2;
    auto groundFn = [](float x, float z) { return std::sin(x) * 0.1f; };
    sys1.footsteps().setGroundHeightFunction(groundFn);
    sys2.footsteps().setGroundHeightFunction(groundFn);

    fm::LocomotionState s1, s2;
    s1.position = s2.position = fm::Vec3(0, 0, 0);
    s1.yaw = s2.yaw = 0.0f;
    s1.grounded = s2.grounded = true;

    fm::Vec3 vel(0, 0, 3.0f);
    fm::Vec3 aim(0, 0, 1);

    for (int i = 0; i < 10; ++i) {
        sys1.update(s1, vel, aim, fm::Vec3(),
                    fm::ProceduralArmIK::ArmPose::Idle, 0.016f);
        sys2.update(s2, vel, aim, fm::Vec3(),
                    fm::ProceduralArmIK::ArmPose::Idle, 0.016f);
    }

    CHECK_NEAR(s1.stepPhase, s2.stepPhase, 0.001f);
    CHECK_NEAR(s1.armSwingAmount, s2.armSwingAmount, 0.001f);
    CHECK_NEAR(s1.bodyLeanAmount, s2.bodyLeanAmount, 0.001f);

    auto l1 = sys1.getLeftFootPlacement();
    auto l2 = sys2.getLeftFootPlacement();
    CHECK_NEAR(l1.position.x, l2.position.x, 0.001f);
    CHECK_NEAR(l1.position.y, l2.position.y, 0.001f);
    CHECK_NEAR(l1.position.z, l2.position.z, 0.001f);
}

int main() {
    std::printf("=== Procedural Animation Tests (Step 31d) ===\n\n");

    test_locomotion_state();
    test_locomotion_modes();
    test_locomotion_params();
    test_arm_swing_foot_lift();
    test_footstep_flat_ground();
    test_footstep_with_ground();
    test_step_height();
    test_balance();
    test_arm_ik_poses();
    test_system_update();
    test_system_weapon_hold();
    test_system_sprint();
    test_determinism();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
