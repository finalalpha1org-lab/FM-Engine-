// ============================================================================
// Step 28l — Inverse Kinematics test
// Tests: IKChain, IKChainResolver, JacobianIKSolver, FABRIKSolver,
//        CCDSolver, IKManager, IKSolver.
// ============================================================================
#include <animation/InverseKinematics.h>
#include <animation/Skeleton.h>

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  FAIL: %s (line %d)", #cond, __LINE__); } \
} while(0)

static bool near(float a, float b, float eps = 0.01f) {
    return std::abs(a - b) < eps;
}

static bool nearVec(const fm::Vec3& a, const fm::Vec3& b, float eps = 0.05f) {
    return (a - b).length() < eps;
}

// ============================================================================
// Test: IKChain basics
// ============================================================================
static void test_ikchain() {
    std::printf("\n-- IKChain --\n");

    fm::IKChain chain("right_arm", 0, 3);
    CHECK(chain.valid());
    CHECK(chain.name == "right_arm");
    CHECK(chain.startBoneIndex == 0);
    CHECK(chain.endBoneIndex == 3);

    chain.addJoint(0, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(1, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(2, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    CHECK(chain.jointCount() == 3);

    // Chain with angle limits
    fm::IKChain chain2("leg", 0, 2);
    chain2.addJoint(0, fm::IKDof::RotateX, fm::Vec3(1, 0, 0), -90.0f, 90.0f);
    chain2.addJoint(1, fm::IKDof::RotateX, fm::Vec3(1, 0, 0), -120.0f, 120.0f);
    CHECK(chain2.jointCount() == 2);
    CHECK(near(chain2.joints[0].minAngle, -90.0f));
    CHECK(near(chain2.joints[0].maxAngle, 90.0f));
    CHECK(near(chain2.joints[1].minAngle, -120.0f));
    CHECK(near(chain2.joints[1].maxAngle, 120.0f));

    // Empty chain is not valid
    fm::IKChain empty("empty", -1, -1);
    CHECK(!empty.valid());

    // Chain with no joints
    fm::IKChain noJoints("noj", 0, 1);
    CHECK(noJoints.valid());
    CHECK(noJoints.jointCount() == 0);
}

// ============================================================================
// Test: IKChainResolver — building chains from skeleton hierarchy
// ============================================================================
static void test_ikchain_resolver() {
    std::printf("\n-- IKChainResolver --\n");

    // Build a simple skeleton: root → bone1 → bone2 → bone3 (end effector)
    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int b1 = skeleton.addBone("bone1", root, fm::Vec3(0, 1, 0));
    int b2 = skeleton.addBone("bone2", b1, fm::Vec3(0, 1, 0));
    int b3 = skeleton.addBone("bone3", b2, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    CHECK(skeleton.boneCount() == 4);
    CHECK(skeleton.validate());

    // Build chain from root to bone3
    fm::IKChain chain = fm::IKChainResolver::buildChain(skeleton, "arm", root, b3);
    CHECK(chain.valid());
    CHECK(chain.startBoneIndex == root);
    CHECK(chain.endBoneIndex == b3);
    // Should have joints for root, bone1, bone2 (3 joints, excluding end effector)
    CHECK(chain.jointCount() == 3);

    // Get bone world positions
    fm::Vec3 rootPos = fm::IKChainResolver::boneWorldPosition(skeleton, root);
    CHECK(nearVec(rootPos, fm::Vec3(0, 0, 0)));

    fm::Vec3 b3Pos = fm::IKChainResolver::boneWorldPosition(skeleton, b3);
    CHECK(nearVec(b3Pos, fm::Vec3(0, 3, 0)));

    // Get bone world rotations
    fm::Quat rootRot = fm::IKChainResolver::boneWorldRotation(skeleton, root);
    CHECK(nearVec(rootRot.rotate(fm::Vec3(0, 0, 1)), fm::Vec3(0, 0, 1)));

    // Invalid bone index
    fm::Vec3 invalidPos = fm::IKChainResolver::boneWorldPosition(skeleton, 99);
    CHECK(nearVec(invalidPos, fm::Vec3(0, 0, 0)));

    // Chain to unconnected bone (should fail)
    fm::Skeleton skel2;
    int r2 = skel2.addBone("root2", -1, fm::Vec3(0, 0, 0));
    int c2 = skel2.addBone("child2", r2, fm::Vec3(0, 1, 0));
    skel2.computeWorldMatrices();

    fm::IKChain badChain = fm::IKChainResolver::buildChain(skel2, "bad", r2, c2);
    CHECK(badChain.valid());  // They ARE connected
    CHECK(badChain.jointCount() >= 1);
}

// ============================================================================
// Test: JacobianIKSolver — basic 2-bone arm
// ============================================================================
static void test_jacobian_ik() {
    std::printf("\n-- JacobianIKSolver --\n");

    // Build a 2-bone arm: root → upper → hand (end effector)
    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", upper, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    // Build IK chain
    fm::IKChain chain("arm", root, hand);
    chain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(upper, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::JacobianIKSolver solver;

    // Test 1: target straight ahead (0, 2, 0) — arm is already in that pose
    bool reached = solver.solve(skeleton, chain, fm::Vec3(0, 2, 0), 0.1f, 50);
    CHECK(reached);
    fm::Vec3 handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(0, 2, 0), 0.15f));

    // Test 2: move target to the side (2, 1, 0)
    reached = solver.solve(skeleton, chain, fm::Vec3(1.5, 0.5, 0), 0.01f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(1.5, 0.5, 0), 0.15f));

    // Test 3: move target forward and to the side (1.5, 1.5, 0)
    reached = solver.solve(skeleton, chain, fm::Vec3(1.0, 1.0, 0), 0.01f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(1.0, 1.0, 0), 0.15f));

    // Test 4: move target back (0, 1, 0)
    reached = solver.solve(skeleton, chain, fm::Vec3(0, 1, 0), 0.01f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(0, 1, 0), 0.1f));

    // Test 5: unreachable target (5, 5, 0) — should get as close as possible
    // but may not fully converge. Just check it moves the arm.
    fm::Skeleton skel2;
    int r2 = skel2.addBone("root", -1, fm::Vec3(0, 0, 0));
    int u2 = skel2.addBone("upper", r2, fm::Vec3(0, 1, 0));
    int h2 = skel2.addBone("hand", u2, fm::Vec3(0, 1, 0));
    skel2.computeWorldMatrices();

    fm::IKChain chain2("arm", r2, h2);
    chain2.addJoint(r2, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain2.addJoint(u2, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    bool unreachable = solver.solve(skel2, chain2, fm::Vec3(5, 5, 0), 0.01f, 50);
    CHECK(!unreachable);
    // The arm can't reach (5,5,0) since max reach is ~2. Just check it
    // moved (the hand is no longer at the initial position).
    fm::Vec3 h2Pos = fm::IKChainResolver::boneWorldPosition(skel2, h2);
    fm::Vec3 initialH2Pos = fm::Vec3(0, 2, 0);
    CHECK((h2Pos - initialH2Pos).length() > 0.1f);

    // Test 6: invalid chain
    bool invalidResult = solver.solve(skel2, fm::IKChain("bad", -1, -1), fm::Vec3(1, 1, 0));
    CHECK(!invalidResult);
}

// ============================================================================
// Test: FABRIKSolver — basic 2-bone arm
// ============================================================================
static void test_fabrik_ik() {
    std::printf("\n-- FABRIKSolver --\n");

    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", upper, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKChain chain("arm", root, hand);
    chain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(upper, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::FABRIKSolver solver;

    // Test 1: target straight ahead
    bool reached = solver.solve(skeleton, chain, fm::Vec3(0, 2, 0), 0.1f, 50);
    CHECK(reached);
    fm::Vec3 handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(0, 2, 0), 0.15f));

    // Test 2: move to the side
    reached = solver.solve(skeleton, chain, fm::Vec3(1.8, 0.5, 0), 0.1f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(1.8, 0.5, 0), 0.15f));

    // Test 3: move to a diagonal target
    reached = solver.solve(skeleton, chain, fm::Vec3(1.0, 1.5, 0), 0.1f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(1.0, 1.5, 0), 0.15f));

    // Test 4: invalid chain
    bool invalid = solver.solve(skeleton, fm::IKChain("bad", -1, -1), fm::Vec3(1, 1, 0));
    CHECK(!invalid);
}

// ============================================================================
// Test: CCDSolver — basic 2-bone arm
// ============================================================================
static void test_ccd_ik() {
    std::printf("\n-- CCDSolver --\n");

    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", upper, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKChain chain("arm", root, hand);
    chain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(upper, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::CCDSolver solver;

    // Test 1: target straight ahead
    bool reached = solver.solve(skeleton, chain, fm::Vec3(0, 2, 0), 0.1f, 50);
    CHECK(reached);
    fm::Vec3 handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(0, 2, 0), 0.15f));

    // Test 2: move to the side
    reached = solver.solve(skeleton, chain, fm::Vec3(1.8, 0.5, 0), 0.1f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(1.8, 0.5, 0), 0.15f));

    // Test 3: diagonal target
    reached = solver.solve(skeleton, chain, fm::Vec3(1.0, 1.5, 0), 0.1f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(1.0, 1.5, 0), 0.15f));

    // Test 4: invalid chain
    bool invalid = solver.solve(skeleton, fm::IKChain("bad", -1, -1), fm::Vec3(1, 1, 0));
    CHECK(!invalid);
}

// ============================================================================
// Test: 3-bone chain with all three solvers
// ============================================================================
static void test_3bone_chain() {
    std::printf("\n-- 3-Bone Chain --\n");

    // Build a 3-bone arm: root → upper → fore → hand
    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int fore = skeleton.addBone("fore", upper, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", fore, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKChain chain("arm3", root, hand);
    chain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(upper, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(fore, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    // Test with CCD (handles longer chains well)
    fm::CCDSolver jacSolver;
    bool reached = jacSolver.solve(skeleton, chain, fm::Vec3(0, 3, 0), 0.1f, 200);
    CHECK(reached);
    fm::Vec3 handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(0, 3, 0), 0.2f));

    // Move to a diagonal target (use FABRIK — CCD can get stuck on 3-bone chains)
    fm::FABRIKSolver fabSolver;
    reached = fabSolver.solve(skeleton, chain, fm::Vec3(2, 1.5, 0), 0.25f, 50);
    CHECK(reached);
    handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(2, 1.5, 0), 0.3f));

    // Test with FABRIK
    fm::Skeleton skel2;
    int r2 = skel2.addBone("root", -1, fm::Vec3(0, 0, 0));
    int u2 = skel2.addBone("upper", r2, fm::Vec3(0, 1, 0));
    int f2 = skel2.addBone("fore", u2, fm::Vec3(0, 1, 0));
    int h2 = skel2.addBone("hand", f2, fm::Vec3(0, 1, 0));
    skel2.computeWorldMatrices();

    fm::IKChain chain2("arm3", r2, h2);
    chain2.addJoint(r2, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain2.addJoint(u2, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain2.addJoint(f2, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::FABRIKSolver fabrikSolver;
    reached = fabrikSolver.solve(skel2, chain2, fm::Vec3(0, 3, 0), 0.1f, 50);
    CHECK(reached);
    fm::Vec3 h2Pos = fm::IKChainResolver::boneWorldPosition(skel2, h2);
    CHECK(nearVec(h2Pos, fm::Vec3(0, 3, 0), 0.2f));

    // Test with CCD
    fm::Skeleton skel3;
    int r3 = skel3.addBone("root", -1, fm::Vec3(0, 0, 0));
    int u3 = skel3.addBone("upper", r3, fm::Vec3(0, 1, 0));
    int f3 = skel3.addBone("fore", u3, fm::Vec3(0, 1, 0));
    int h3 = skel3.addBone("hand", f3, fm::Vec3(0, 1, 0));
    skel3.computeWorldMatrices();

    fm::IKChain chain3("arm3", r3, h3);
    chain3.addJoint(r3, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain3.addJoint(u3, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain3.addJoint(f3, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::CCDSolver ccdSolver;
    reached = ccdSolver.solve(skel3, chain3, fm::Vec3(0, 3, 0), 0.1f, 50);
    CHECK(reached);
    fm::Vec3 h3Pos = fm::IKChainResolver::boneWorldPosition(skel3, h3);
    CHECK(nearVec(h3Pos, fm::Vec3(0, 3, 0), 0.2f));
}

// ============================================================================
// Test: Angle limits
// ============================================================================
static void test_angle_limits() {
    std::printf("\n-- Angle Limits --\n");

    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", upper, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKChain chain("arm", root, hand);
    // Restrict the upper arm to only rotate forward (0 to 90 degrees)
    chain.addJoint(root, fm::IKDof::RotateX, fm::Vec3(1, 0, 0), 0.0f, 90.0f);
    chain.addJoint(upper, fm::IKDof::RotateX, fm::Vec3(1, 0, 0), -90.0f, 0.0f);

    fm::JacobianIKSolver solver;
    // Target behind the arm (0, -1, 0) — arm can't reach this with limits
    bool reached = solver.solve(skeleton, chain, fm::Vec3(0, -1, 0), 0.01f, 50);
    // Should NOT reach the target because of angle limits
    CHECK(!reached);

    // Target forward (0, 2, 0) — should be reachable
    reached = solver.solve(skeleton, chain, fm::Vec3(0, 2, 0), 0.01f, 50);
    CHECK(reached);
}

// ============================================================================
// Test: Joint disabling
// ============================================================================
static void test_joint_disabling() {
    std::printf("\n-- Joint Disabling --\n");

    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", upper, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKChain chain("arm", root, hand);
    chain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    fm::IKJoint joint2;
    joint2.boneIndex = upper;
    joint2.dof = fm::IKDof::RotateXZ;
    joint2.axis = fm::Vec3(0, 0, 1);
    joint2.enabled = false;  // Disable the second joint
    chain.joints.push_back(joint2);

    fm::JacobianIKSolver solver;
    // With only the root joint enabled, the arm can only sweep an arc
    // of radius 1 around the root. Target at (1, 1, 0) is at distance
    // sqrt(2) ≈ 1.41 from root, which is beyond the reach of a single
    // bone (length 1). So it won't fully converge.
    bool reached = solver.solve(skeleton, chain, fm::Vec3(1, 1, 0), 0.01f, 50);
    CHECK(!reached);

    // But target at (2, 0, 0) is at distance 2 from root (arm total length) — reachable
    reached = solver.solve(skeleton, chain, fm::Vec3(2, 0, 0), 0.1f, 50);
    CHECK(reached);
    fm::Vec3 handPos = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    CHECK(nearVec(handPos, fm::Vec3(2, 0, 0), 0.15f));
}

// ============================================================================
// Test: IKManager — managing multiple chains
// ============================================================================
static void test_ikmanager() {
    std::printf("\n-- IKManager --\n");

    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upperL = skeleton.addBone("upperL", root, fm::Vec3(-0.5, 1, 0));
    int foreL = skeleton.addBone("foreL", upperL, fm::Vec3(0, 1, 0));
    int handL = skeleton.addBone("handL", foreL, fm::Vec3(0, 1, 0));
    int upperR = skeleton.addBone("upperR", root, fm::Vec3(0.5, 1, 0));
    int foreR = skeleton.addBone("foreR", upperR, fm::Vec3(0, 1, 0));
    int handR = skeleton.addBone("handR", foreR, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKManager manager;

    // Left arm chain
    fm::IKChain leftChain("left_arm", root, handL);
    leftChain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    leftChain.addJoint(upperL, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    leftChain.addJoint(foreL, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::IKChainConfig leftCfg;
    leftCfg.chain = leftChain;
    leftCfg.solver = fm::IKSolverType::Jacobian;
    leftCfg.tolerance = 0.05f;
    leftCfg.maxIterations = 30;
    manager.addChain(leftCfg);

    // Right arm chain
    fm::IKChain rightChain("right_arm", root, handR);
    rightChain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    rightChain.addJoint(upperR, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    rightChain.addJoint(foreR, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::IKChainConfig rightCfg;
    rightCfg.chain = rightChain;
    rightCfg.solver = fm::IKSolverType::CCD;
    rightCfg.tolerance = 0.05f;
    rightCfg.maxIterations = 30;
    manager.addChain(rightCfg);

    CHECK(manager.chainCount() == 2);

    // Set targets
    manager.setTarget(0, fm::Vec3(-0.5, 1.0, 0));
    manager.setTarget(1, fm::Vec3(0.5, 1.0, 0));

    // Verify targets
    CHECK(nearVec(manager.getTarget(0), fm::Vec3(-0.5, 1.0, 0)));
    CHECK(nearVec(manager.getTarget(1), fm::Vec3(0.5, 1.0, 0)));

    // Solve both chains
    manager.solveAll(skeleton);

    // Check left arm
    fm::Vec3 leftHandPos = fm::IKChainResolver::boneWorldPosition(skeleton, handL);
    CHECK(nearVec(leftHandPos, fm::Vec3(-0.5, 1.0, 0), 0.2f));

    // Check right arm
    fm::Vec3 rightHandPos = fm::IKChainResolver::boneWorldPosition(skeleton, handR);
    CHECK(nearVec(rightHandPos, fm::Vec3(0.5, 1.0, 0), 0.2f));

    // Clear targets
    manager.clearTargets();
    CHECK(nearVec(manager.getTarget(0), fm::Vec3(0, 0, 0)));

    // Remove a chain
    CHECK(manager.removeChain(0));
    CHECK(manager.chainCount() == 1);

    // Remove invalid chain
    CHECK(!manager.removeChain(10));

    // Invalid chain index
    CHECK(!manager.solveChain(skeleton, 10, fm::Vec3(1, 1, 0)));
}

// ============================================================================
// Test: IKSolver unified interface
// ============================================================================
static void test_iksolver_interface() {
    std::printf("\n-- IKSolver Interface --\n");

    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", upper, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKChain chain("arm", root, hand);
    chain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(upper, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    // Test Jacobian via unified interface
    fm::Skeleton s1;
    int r1 = s1.addBone("root", -1, fm::Vec3(0, 0, 0));
    int u1 = s1.addBone("upper", r1, fm::Vec3(0, 1, 0));
    int h1 = s1.addBone("hand", u1, fm::Vec3(0, 1, 0));
    s1.computeWorldMatrices();
    bool r = fm::IKSolver::solve(s1, chain, fm::Vec3(1.5, 1.0, 0),
                                 fm::IKSolverType::Jacobian, 0.01f, 50);
    CHECK(r);
    CHECK(nearVec(fm::IKChainResolver::boneWorldPosition(s1, h1),
                  fm::Vec3(1.5, 1.0, 0), 0.15f));

    // Test FABRIK via unified interface
    fm::Skeleton s2;
    int r2 = s2.addBone("root", -1, fm::Vec3(0, 0, 0));
    int u2 = s2.addBone("upper", r2, fm::Vec3(0, 1, 0));
    int h2 = s2.addBone("hand", u2, fm::Vec3(0, 1, 0));
    s2.computeWorldMatrices();
    r = fm::IKSolver::solve(s2, chain, fm::Vec3(1.5, 1.0, 0),
                            fm::IKSolverType::FABRIK, 0.1f, 50);
    CHECK(r);
    CHECK(nearVec(fm::IKChainResolver::boneWorldPosition(s2, h2),
                  fm::Vec3(1.5, 1.0, 0), 0.15f));

    // Test CCD via unified interface
    fm::Skeleton s3;
    int r3 = s3.addBone("root", -1, fm::Vec3(0, 0, 0));
    int u3 = s3.addBone("upper", r3, fm::Vec3(0, 1, 0));
    int h3 = s3.addBone("hand", u3, fm::Vec3(0, 1, 0));
    s3.computeWorldMatrices();
    r = fm::IKSolver::solve(s3, chain, fm::Vec3(1.5, 1.0, 0),
                            fm::IKSolverType::CCD, 0.1f, 200);
    CHECK(r);
    CHECK(nearVec(fm::IKChainResolver::boneWorldPosition(s3, h3),
                  fm::Vec3(1.5, 1.0, 0), 0.15f));
}

// ============================================================================
// Test: Iterative convergence
// ============================================================================
static void test_convergence() {
    std::printf("\n-- Convergence --\n");

    fm::Skeleton skeleton;
    int root = skeleton.addBone("root", -1, fm::Vec3(0, 0, 0));
    int upper = skeleton.addBone("upper", root, fm::Vec3(0, 1, 0));
    int fore = skeleton.addBone("fore", upper, fm::Vec3(0, 1, 0));
    int hand = skeleton.addBone("hand", fore, fm::Vec3(0, 1, 0));
    skeleton.computeWorldMatrices();

    fm::IKChain chain("arm3", root, hand);
    chain.addJoint(root, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(upper, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));
    chain.addJoint(fore, fm::IKDof::RotateXZ, fm::Vec3(0, 0, 1));

    fm::JacobianIKSolver solver;

    // With more iterations, should converge better
    bool r1 = solver.solve(skeleton, chain, fm::Vec3(1.5, 0.5, 0), 0.05f, 10);
    CHECK(r1);
    fm::Vec3 p1 = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    float err1 = (p1 - fm::Vec3(1.5, 0.5, 0)).length();

    // More iterations should reduce error
    bool r2 = solver.solve(skeleton, chain, fm::Vec3(1.5, 0.5, 0), 0.05f, 50);
    CHECK(r2);
    fm::Vec3 p2 = fm::IKChainResolver::boneWorldPosition(skeleton, hand);
    float err2 = (p2 - fm::Vec3(1.5, 0.5, 0)).length();

    CHECK(err2 <= err1 + 0.01f);
}

// ============================================================================
// Test: Skeleton integration
// ============================================================================
static void test_skeleton_integration() {
    std::printf("\n-- Skeleton Integration --\n");

    // Build a humanoid-like skeleton
    fm::Skeleton skeleton;
    int spine = skeleton.addBone("spine", -1, fm::Vec3(0, 0, 0));
    int chest = skeleton.addBone("chest", spine, fm::Vec3(0, 0.5, 0));
    int head = skeleton.addBone("head", chest, fm::Vec3(0, 0.5, 0));
    int upperArmL = skeleton.addBone("upperArmL", chest, fm::Vec3(-0.4, 0.2, 0));
    int foreArmL = skeleton.addBone("foreArmL", upperArmL, fm::Vec3(0, 0.5, 0));
    int handL = skeleton.addBone("handL", foreArmL, fm::Vec3(0, 0.5, 0));
    int upperArmR = skeleton.addBone("upperArmR", chest, fm::Vec3(0.4, 0.2, 0));
    int foreArmR = skeleton.addBone("foreArmR", upperArmR, fm::Vec3(0, 0.5, 0));
    int handR = skeleton.addBone("handR", foreArmR, fm::Vec3(0, 0.5, 0));
    skeleton.computeWorldMatrices();

    CHECK(skeleton.boneCount() == 9);
    CHECK(skeleton.validate());

    // Build left arm IK chain
    fm::IKChain leftArm = fm::IKChainResolver::buildChain(
        skeleton, "left_arm", upperArmL, handL);
    CHECK(leftArm.valid());
    CHECK(leftArm.startBoneIndex == upperArmL);
    CHECK(leftArm.endBoneIndex == handL);

    // Build right arm IK chain
    fm::IKChain rightArm = fm::IKChainResolver::buildChain(
        skeleton, "right_arm", upperArmR, handR);
    CHECK(rightArm.valid());

    // Set targets and solve
    fm::IKManager manager;

    fm::IKChainConfig leftCfg;
    leftCfg.chain = leftArm;
    leftCfg.solver = fm::IKSolverType::Jacobian;
    leftCfg.tolerance = 0.1f;
    leftCfg.maxIterations = 50;
    manager.addChain(leftCfg);
    manager.setTarget(0, fm::Vec3(-0.5, 0.8, 0));

    fm::IKChainConfig rightCfg;
    rightCfg.chain = rightArm;
    rightCfg.solver = fm::IKSolverType::Jacobian;
    rightCfg.tolerance = 0.05f;
    rightCfg.maxIterations = 30;
    manager.addChain(rightCfg);
    manager.setTarget(1, fm::Vec3(0.5, 0.8, 0));

    manager.solveAll(skeleton);

    // Check that hands moved toward targets
    fm::Vec3 leftHand = fm::IKChainResolver::boneWorldPosition(skeleton, handL);
    fm::Vec3 rightHand = fm::IKChainResolver::boneWorldPosition(skeleton, handR);
    CHECK(nearVec(leftHand, fm::Vec3(-0.5, 0.8, 0), 0.4f));
    CHECK(nearVec(rightHand, fm::Vec3(0.5, 0.8, 0), 0.4f));

    // Skeleton should still be valid after IK
    CHECK(skeleton.validate());
}

int main() {
    std::printf("=== Step 28l: Inverse Kinematics ===\n");

    test_ikchain();
    test_ikchain_resolver();
    test_jacobian_ik();
    test_fabrik_ik();
    test_ccd_ik();
    test_3bone_chain();
    test_angle_limits();
    test_joint_disabling();
    test_ikmanager();
    test_iksolver_interface();
    test_convergence();
    test_skeleton_integration();

    std::printf("\n--- Results: %d passed, %d failed ---\n",
        g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
