// ============================================================================
// FM Engine — 3D Constraints & Joints Test (Step 27v)
// ----------------------------------------------------------------------------
// Tests Joint, PinJoint3D, HingeJoint3D, DistanceJoint3D, and
// SpringJoint3D: attachment, detachment, pivot computation, and
// constraint solving behavior.
// ============================================================================

#include "physics/Constraints3D.h"

#include <cmath>
#include <cstdio>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;

// Helper: create two dynamic bodies and return their pointers.
static void makeTwoBodies(fm::PhysicsWorld& world, fm::RigidBody*& a,
                          fm::RigidBody*& b) {
    world.setGravity(fm::Vec3(0.0f, 0.0f, 0.0f));
    fm::Collider collider;
    collider.type = fm::Collider::Type::Sphere;
    collider.radius = 0.1f;

    uint32_t idA = world.createBody(collider, fm::Vec3(0.0f, 0.0f, 0.0f), 1.0f, false);
    uint32_t idB = world.createBody(collider, fm::Vec3(2.0f, 0.0f, 0.0f), 1.0f, false);

    a = world.body(idA);
    b = world.body(idB);
}

// ---- Joint base ----

static void test_joint_defaults() {
    SECTION("Joint: Defaults");
    fm::PinJoint3D joint;
    CHECK(joint.bodyA == nullptr, "No body A by default");
    CHECK(joint.bodyB == nullptr, "No body B by default");
    CHECK(!joint.isAttached(), "Not attached by default");
    CHECK(joint.world() == nullptr, "No world by default");
    CHECK(joint.localPivotA == fm::Vec3(0.0f, 0.0f, 0.0f), "Default pivot A");
    CHECK(joint.localPivotB == fm::Vec3(0.0f, 0.0f, 0.0f), "Default pivot B");
}

static void test_joint_attach() {
    SECTION("Joint: Attach");
    fm::PhysicsWorld world;
    fm::PinJoint3D joint;
    joint.attach(&world);

    CHECK(joint.isAttached(), "Attached after attach()");
    CHECK(joint.world() == &world, "World pointer set");
    CHECK(world.solverCount() == 1, "1 solver registered");
}

static void test_joint_detach() {
    SECTION("Joint: Detach");
    fm::PhysicsWorld world;
    fm::PinJoint3D joint;
    joint.attach(&world);
    CHECK(world.solverCount() == 1, "1 solver before detach");

    joint.detach();
    CHECK(!joint.isAttached(), "Not attached after detach");
    CHECK(joint.world() == nullptr, "World pointer cleared");
    CHECK(world.solverCount() == 0, "0 solvers after detach");
}

static void test_joint_reattach() {
    SECTION("Joint: Reattach");
    fm::PhysicsWorld world1;
    fm::PhysicsWorld world2;
    fm::PinJoint3D joint;
    joint.attach(&world1);
    CHECK(world1.solverCount() == 1, "1 solver in world1");

    joint.attach(&world2);
    CHECK(world1.solverCount() == 0, "0 solvers in world1 after reattach");
    CHECK(world2.solverCount() == 1, "1 solver in world2");
    CHECK(joint.world() == &world2, "World pointer = world2");
}

static void test_joint_destructor() {
    SECTION("Joint: Destructor Detach");
    fm::PhysicsWorld world;
    {
        fm::PinJoint3D joint;
        joint.attach(&world);
        CHECK(world.solverCount() == 1, "1 solver before scope exit");
    }
    CHECK(world.solverCount() == 0, "0 solvers after destructor");
}

// ---- UpdatePivots ----

static void test_update_pivots() {
    SECTION("Joint: Update Pivots");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    fm::PinJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.localPivotA = fm::Vec3(1.0f, 0.0f, 0.0f);
    joint.localPivotB = fm::Vec3(-1.0f, 0.0f, 0.0f);

    joint.updatePivots();

    // A is at (0,0,0) with pivot at (1,0,0) → worldPivotA = (1,0,0)
    CHECK(joint.worldPivotA == fm::Vec3(1.0f, 0.0f, 0.0f), "World pivot A correct");
    // B is at (2,0,0) with pivot at (-1,0,0) → worldPivotB = (1,0,0)
    CHECK(joint.worldPivotB == fm::Vec3(1.0f, 0.0f, 0.0f), "World pivot B correct");
}

static void test_update_pivots_rotated() {
    SECTION("Joint: Update Pivots Rotated");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    // Rotate body A by 90 degrees around Z.
    fm::Quat rot(0.0f, 0.0f, 0.0f, 1.0f);
    a->orientation = fm::Quat::fromAxisAngle(fm::Vec3(0.0f, 0.0f, 1.0f),
                                            1.5707963f);  // 90°

    fm::PinJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.localPivotA = fm::Vec3(1.0f, 0.0f, 0.0f);

    joint.updatePivots();

    // After 90° rotation around Z, (1,0,0) → (0,1,0)
    CHECK(std::fabs(joint.worldPivotA.x - 0.0f) < EPS, "Rotated pivot x = 0");
    CHECK(std::fabs(joint.worldPivotA.y - 1.0f) < EPS, "Rotated pivot y = 1");
}

// ---- PinJoint3D ----

static void test_pin_joint_aligns_bodies() {
    SECTION("PinJoint3D: Aligns Bodies");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    // Move B away.
    b->position = fm::Vec3(5.0f, 0.0f, 0.0f);

    fm::PinJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.localPivotA = fm::Vec3(0.0f, 0.0f, 0.0f);
    joint.localPivotB = fm::Vec3(0.0f, 0.0f, 0.0f);
    joint.attach(&world);

    // Run several physics steps.
    for (int i = 0; i < 100; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Bodies should have moved closer.
    float dist = (a->position - b->position).length();
    CHECK(dist < 5.0f, "Bodies moved closer after pin joint");
    CHECK(dist < 0.5f, "Bodies nearly aligned after 100 steps");
}

static void test_pin_joint_stiffness() {
    SECTION("PinJoint3D: Stiffness");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    b->position = fm::Vec3(3.0f, 0.0f, 0.0f);

    fm::PinJoint3D stiff;
    stiff.bodyA = a;
    stiff.bodyB = b;
    stiff.stiffness = 1.0f;
    stiff.attach(&world);

    fm::PinJoint3D soft;
    soft.bodyA = a;
    soft.bodyB = b;
    soft.stiffness = 0.1f;
    soft.attach(&world);

    // Run steps.
    for (int i = 0; i < 50; ++i) {
        world.step(1.0f / 60.0f);
    }

    float dist = (a->position - b->position).length();
    CHECK(dist < 3.0f, "Joints pulled bodies together");
}

// ---- DistanceJoint3D ----

static void test_distance_joint_target() {
    SECTION("DistanceJoint3D: Target Distance");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    // Set target distance to 1.5.
    b->position = fm::Vec3(3.0f, 0.0f, 0.0f);

    fm::DistanceJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.targetDistance = 1.5f;
    joint.attach(&world);

    for (int i = 0; i < 100; ++i) {
        world.step(1.0f / 60.0f);
    }

    float dist = (a->position - b->position).length();
    CHECK(dist < 3.0f, "Bodies moved closer");
    CHECK(dist > 1.0f, "Distance maintained above target");
    CHECK(dist < 2.0f, "Distance close to target");
}

// ---- SpringJoint3D ----

static void test_spring_joint_force() {
    SECTION("SpringJoint3D: Spring Force");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    b->position = fm::Vec3(3.0f, 0.0f, 0.0f);

    fm::SpringJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.restLength = 1.0f;
    joint.stiffness = 50.0f;
    joint.damping = 5.0f;
    joint.attach(&world);

    for (int i = 0; i < 100; ++i) {
        world.step(1.0f / 60.0f);
    }

    float dist = (a->position - b->position).length();
    CHECK(dist < 3.0f, "Spring pulled bodies together");
    CHECK(dist > 0.5f, "Spring maintained rest length");
}

static void test_spring_joint_rest_length() {
    SECTION("SpringJoint3D: Rest Length");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    // Start at rest length.
    b->position = fm::Vec3(2.0f, 0.0f, 0.0f);

    fm::SpringJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.restLength = 2.0f;
    joint.stiffness = 100.0f;
    joint.damping = 10.0f;
    joint.attach(&world);

    for (int i = 0; i < 50; ++i) {
        world.step(1.0f / 60.0f);
    }

    float dist = (a->position - b->position).length();
    CHECK(std::fabs(dist - 2.0f) < 1.0f, "Spring stays near rest length");
}

// ---- HingeJoint3D ----

static void test_hinge_joint_attach() {
    SECTION("HingeJoint3D: Attach");
    fm::PhysicsWorld world;
    fm::HingeJoint3D joint;
    joint.attach(&world);

    CHECK(joint.isAttached(), "Hinge attached");
    CHECK(world.solverCount() == 1, "1 solver registered");

    joint.detach();
    CHECK(!joint.isAttached(), "Hinge detached");
}

static void test_hinge_joint_limits() {
    SECTION("HingeJoint3D: Limits");
    fm::HingeJoint3D joint;
    CHECK(joint.lowerLimit == -1.0f, "Default lower limit = -1");
    CHECK(joint.upperLimit == 1.0f, "Default upper limit = 1");

    joint.lowerLimit = -0.5f;
    joint.upperLimit = 0.5f;
    CHECK(joint.lowerLimit == -0.5f, "Lower limit set");
    CHECK(joint.upperLimit == 0.5f, "Upper limit set");
}

static void test_hinge_joint_motor() {
    SECTION("HingeJoint3D: Motor");
    fm::HingeJoint3D joint;
    CHECK(joint.motorTarget == 0.0f, "Default motor target = 0");
    CHECK(joint.motorMaxForce == 0.0f, "Default motor max force = 0");

    joint.motorTarget = 5.0f;
    joint.motorMaxForce = 10.0f;
    CHECK(joint.motorTarget == 5.0f, "Motor target set");
    CHECK(joint.motorMaxForce == 10.0f, "Motor max force set");
}

static void test_hinge_joint_solve() {
    SECTION("HingeJoint3D: Solve");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    fm::HingeJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.localPivotA = fm::Vec3(0.0f, 0.0f, 0.0f);
    joint.localPivotB = fm::Vec3(0.0f, 0.0f, 0.0f);
    joint.attach(&world);

    for (int i = 0; i < 50; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Bodies should have moved closer due to pivot alignment.
    float dist = (a->position - b->position).length();
    CHECK(dist < 2.0f, "Hinge pulled bodies together");
}

// ---- Multiple joints ----

static void test_multiple_joints() {
    SECTION("Multiple Joints");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    fm::PinJoint3D pin;
    pin.bodyA = a;
    pin.bodyB = b;
    pin.attach(&world);

    fm::DistanceJoint3D dist;
    dist.bodyA = a;
    dist.bodyB = b;
    dist.targetDistance = 1.0f;
    dist.attach(&world);

    CHECK(world.solverCount() == 2, "2 solvers registered");

    for (int i = 0; i < 50; ++i) {
        world.step(1.0f / 60.0f);
    }

    pin.detach();
    CHECK(world.solverCount() == 1, "1 solver after detaching pin");

    dist.detach();
    CHECK(world.solverCount() == 0, "0 solvers after detaching all");
}

static void test_clear_solvers() {
    SECTION("Clear Solvers");
    fm::PhysicsWorld world;

    fm::PinJoint3D pin1, pin2, pin3;
    pin1.attach(&world);
    pin2.attach(&world);
    pin3.attach(&world);
    CHECK(world.solverCount() == 3, "3 solvers");

    world.clearSolvers();
    CHECK(world.solverCount() == 0, "0 solvers after clearSolvers");
}

// ---- Edge cases ----

static void test_joint_null_bodies() {
    SECTION("Joint: Null Bodies");
    fm::PhysicsWorld world;
    fm::PinJoint3D joint;
    joint.attach(&world);

    // Solve with null bodies — should not crash.
    joint.solve(world);
    CHECK(true, "Solve with null bodies does not crash");
}

static void test_joint_static_body() {
    SECTION("Joint: Static Body");
    fm::PhysicsWorld world;
    fm::RigidBody* a = nullptr; fm::RigidBody* b = nullptr;
    makeTwoBodies(world, a, b);

    // Make A static.
    a->setMode(fm::RigidBody::Mode::Static);
    a->invMass = 0.0f;

    fm::PinJoint3D joint;
    joint.bodyA = a;
    joint.bodyB = b;
    joint.attach(&world);

    for (int i = 0; i < 50; ++i) {
        world.step(1.0f / 60.0f);
    }

    // B should have moved toward A, A should not have moved.
    CHECK(a->position == fm::Vec3(0.0f, 0.0f, 0.0f), "Static body unchanged");
    CHECK((a->position - b->position).length() < 2.0f, "Dynamic body moved toward static");
}

int main() {
    std::printf("=== 3D Constraints Step 27v ===\n");

    test_joint_defaults();
    test_joint_attach();
    test_joint_detach();
    test_joint_reattach();
    test_joint_destructor();
    test_update_pivots();
    test_update_pivots_rotated();
    test_pin_joint_aligns_bodies();
    test_pin_joint_stiffness();
    test_distance_joint_target();
    test_spring_joint_force();
    test_spring_joint_rest_length();
    test_hinge_joint_attach();
    test_hinge_joint_limits();
    test_hinge_joint_motor();
    test_hinge_joint_solve();
    test_multiple_joints();
    test_clear_solvers();
    test_joint_null_bodies();
    test_joint_static_body();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
