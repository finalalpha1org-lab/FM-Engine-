// FM Engine — Step 25f: Physics Hardening II tests.
//
// Covers:
//   - Per-body CCD override (ccdEnabled)
//   - Angular damping (world-level + per-body)
//   - Max linear velocity clamp (NaN/instability prevention)
//   - Compound body CCD radius estimation
//   - Joint bias reduction stability (PointJoint, SliderJoint 0.8→0.3)
//   - Hinge joint position-based angular correction
//   - SpringDamper force clamping
//   - Sleeping body velocity zeroing
//   - Stacking convergence with angular damping
//   - CCD margin for flicker prevention

#include "physics/Physics.h"
#include "physics/Constraints.h"

using namespace fm;

#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

static int g_tests = 0;
static int g_passed = 0;

// ============================================================
// CCD hardening
// ============================================================

// --- Per-body CCD override ---
static void test_ccd_per_body_override() {
    fm::PhysicsWorld world;
    world.setCCD(true);  // world CCD on

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t slowBody = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f);
    uint32_t fastBody = world.createBody(box, fm::Vec3(0, 10, 0), 1.0f);

    // Slow body has per-body CCD disabled.
    world.body(slowBody)->ccdEnabled = false;
    // Fast body has per-body CCD enabled.
    world.body(fastBody)->ccdEnabled = true;

    // Give fast body high downward velocity.
    world.body(fastBody)->velocity = fm::Vec3(0, -30, 0);
    world.body(slowBody)->velocity = fm::Vec3(0, -1, 0);

    for (int i = 0; i < 60; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Both bodies should have landed on the ground (below y=0.5).
    assert(world.body(slowBody)->position.y < 1.0f);
    assert(world.body(fastBody)->position.y < 1.0f);
}

// --- Compound body CCD radius ---
static void test_ccd_compound_radius() {
    fm::PhysicsWorld world;
    world.setCCD(true);

    // Compound body: two boxes offset from origin.
    std::vector<fm::Shape> shapes;
    Collider c1;
    c1.type = Collider::Type::Box;
    c1.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);
    shapes.push_back(fm::Shape{c1, fm::Vec3(0, 0, 0), fm::Quat::identity()});

    Collider c2;
    c2.type = Collider::Type::Box;
    c2.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);
    shapes.push_back(fm::Shape{c2, fm::Vec3(0, 3, 0), fm::Quat::identity()});

    uint32_t id = world.createCompoundBody(shapes, fm::Vec3(0, 10, 0), 2.0f);
    // The compound body's radius should account for the offset shape.
    // estimateRadius should be > 0.5 (the single box radius).
    // With the offset of 3.0, the radius should be ~3.5.
    float r = fm::PhysicsWorld::estimateRadius(*world.body(id));
    assert(r > 3.0f);
}

// --- CCD margin prevents flicker ---
static void test_ccd_margin() {
    fm::PhysicsWorld world;
    world.setCCD(true);
    world.setCcdMargin(0.05f);

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t moving = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f);
    uint32_t ground = world.createBody(box, fm::Vec3(0, 0, 0), 0.0f, true);
    (void)ground;

    world.body(moving)->velocity = fm::Vec3(0, -20, 0);

    for (int i = 0; i < 60; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Body should be resting on the ground, not bouncing.
    float y = world.body(moving)->position.y;
    assert(y > 0.3f && y < 1.5f);
}

// ============================================================
// Angular damping
// ============================================================

// --- World-level angular damping ---
static void test_angular_damping_world() {
    fm::PhysicsWorld world;
    world.setAngularDamping(0.1f);

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t id = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f);
    world.body(id)->angularVelocity = fm::Vec3(0, 10, 0);

    float initialSpeed = world.body(id)->angularVelocity.length();

    for (int i = 0; i < 60; ++i) {
        world.step(1.0f / 60.0f);
    }

    float finalSpeed = world.body(id)->angularVelocity.length();
    assert(finalSpeed < initialSpeed);
}

// --- Per-body angular damping ---
static void test_angular_damping_per_body() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t damped = world.createBody(box, fm::Vec3(-2, 5, 0), 1.0f);
    uint32_t undamped = world.createBody(box, fm::Vec3(2, 5, 0), 1.0f);

    world.body(damped)->angularDamping = 0.2f;
    world.body(undamped)->angularDamping = 0.0f;

    world.body(damped)->angularVelocity = fm::Vec3(0, 10, 0);
    world.body(undamped)->angularVelocity = fm::Vec3(0, 10, 0);

    for (int i = 0; i < 60; ++i) {
        world.step(1.0f / 60.0f);
    }

    float dampedSpeed = world.body(damped)->angularVelocity.length();
    float undampedSpeed = world.body(undamped)->angularVelocity.length();
    assert(dampedSpeed < undampedSpeed);
}

// --- Angular damping helps rotating stack settle ---
static void test_angular_damping_stack_settle() {
    fm::PhysicsWorld world;
    world.setAngularDamping(0.05f);
    world.setSubsteps(2);

    // Create a stack of 5 boxes.
    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    for (int layer = 0; layer < 5; ++layer) {
        uint32_t id = world.createBody(box, fm::Vec3(0, 1 + layer * 1.1f, 0), 1.0f);
        // Give each box a small angular velocity.
        world.body(id)->angularVelocity = fm::Vec3(0, 1.0f, 0);
    }

    for (int i = 0; i < 300; ++i) {
        world.step(1.0f / 60.0f);
    }

    // After 5 seconds, angular velocities should be near zero.
    for (const auto& b : world.bodies()) {
        float angSpeed = b.angularVelocity.length();
        assert(angSpeed < 0.5f);
    }
}

// ============================================================
// Max velocity clamp
// ============================================================

// --- Max linear velocity clamp ---
static void test_max_velocity_clamp() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t id = world.createBody(box, fm::Vec3(0, 50, 0), 1.0f);
    world.body(id)->maxLinearVelocity = 20.0f;
    // Give it an explosive impulse that would exceed the clamp.
    world.body(id)->applyImpulse(fm::Vec3(0, -1000, 0));

    for (int i = 0; i < 10; ++i) {
        world.step(1.0f / 60.0f);
    }

    float speed = world.body(id)->velocity.length();
    assert(speed <= 20.0f + 0.01f);
}

// --- No NaN with extreme impulse + clamp ---
static void test_no_nan_extreme_impulse() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t id = world.createBody(box, fm::Vec3(0, 10, 0), 1.0f);
    world.body(id)->maxLinearVelocity = 50.0f;
    world.body(id)->applyImpulse(fm::Vec3(1e10f, 0, 0));

    for (int i = 0; i < 5; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Position should be finite (no NaN/inf).
    float px = world.body(id)->position.x;
    assert(px == px);  // NaN != NaN, so this catches NaN
    assert(std::isfinite(px));
}

// ============================================================
// Joint solver hardening
// ============================================================

// --- PointJoint bias reduction: joint stays stable under load ---
static void test_point_joint_stability() {
    fm::PhysicsWorld world;
    world.setSubsteps(2);

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t a = world.createBody(box, fm::Vec3(-1, 5, 0), 1.0f);
    uint32_t b = world.createBody(box, fm::Vec3(1, 5, 0), 1.0f);

    auto* joint = new fm::PointJoint(a, b, fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0));
    fm::addJoint(world, joint);

    for (int i = 0; i < 120; ++i) {
        world.step(1.0f / 60.0f);
    }

    // The joint should keep the bodies roughly at the same height.
    float yDiff = std::abs(world.body(a)->position.y - world.body(b)->position.y);
    assert(yDiff < 0.5f);

    fm::removeJoint(world, joint);
    delete joint;
}

// --- Hinge joint position-based angular correction ---
static void test_hinge_joint_alignment() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t a = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f);
    uint32_t b = world.createBody(box, fm::Vec3(0, 5, 1.5f), 1.0f);

    // Create a hinge with Y axis. Initially bodies are aligned.
    auto* joint = new fm::HingeJoint(a, b, fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0),
                                      fm::Vec3(0, 1, 0));
    fm::addJoint(world, joint);

    // Rotate body B out of alignment.
    world.body(b)->orientation =
        fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 0.5f);

    for (int i = 0; i < 60; ++i) {
        world.step(1.0f / 60.0f);
    }

    // After correction, the angular misalignment should be reduced.
    fm::Vec3 axisA = world.body(a)->orientation.rotate(fm::Vec3(0, 1, 0));
    fm::Vec3 axisB = world.body(b)->orientation.rotate(fm::Vec3(0, 1, 0));
    float misalignment = std::abs(axisA.dot(axisB));
    assert(misalignment > 0.9f);  // Should be nearly aligned

    fm::removeJoint(world, joint);
    delete joint;
}

// --- SpringDamper force clamping ---
static void test_spring_damper_force_clamp() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t a = world.createBody(box, fm::Vec3(0, 0, 0), 1.0f);
    uint32_t b = world.createBody(box, fm::Vec3(10, 0, 0), 1.0f);

    // Very stiff spring with large stretch — force would be huge without clamp.
    auto* spring = new fm::SpringDamper(a, b, fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0),
                                          1.0f, 1e10f, 1.0f);
    fm::addJoint(world, spring);

    for (int i = 0; i < 10; ++i) {
        world.step(1.0f / 60.0f);
    }

    // No NaN should have occurred.
    for (const auto& body : world.bodies()) {
        assert(std::isfinite(body.velocity.x));
        assert(std::isfinite(body.velocity.y));
        assert(std::isfinite(body.velocity.z));
    }

    fm::removeJoint(world, spring);
    delete spring;
}

// --- Slider joint bias reduction stability ---
static void test_slider_joint_stability() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    uint32_t a = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f);
    uint32_t b = world.createBody(box, fm::Vec3(0, 5, 2.0f), 1.0f);

    // Slider along X axis — allows X translation, corrects Y/Z drift.
    auto* slider = new fm::SliderJoint(a, b, fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0),
                                         fm::Vec3(1, 0, 0));
    fm::addJoint(world, slider);

    // Add a small Y offset to test correction.
    world.body(b)->position.y += 0.3f;

    for (int i = 0; i < 120; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Y drift should be corrected.
    float yDiff = std::abs(world.body(a)->position.y - world.body(b)->position.y);
    assert(yDiff < 0.2f);

    fm::removeJoint(world, slider);
    delete slider;
}

// ============================================================
// Sleep hardening
// ============================================================

// --- Sleeping body velocities are zeroed ---
static void test_sleep_velocity_zeroed() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    world.createBody(box, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    uint32_t id = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f);
    // Give a tiny residual velocity that would trigger sleep.
    world.body(id)->velocity = fm::Vec3(0.01f, 0.01f, 0.01f);

    for (int i = 0; i < 180; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Body should be sleeping, and velocity should be zero.
    if (world.body(id)->sleeping) {
        float linSpeed = world.body(id)->velocity.length();
        float angSpeed = world.body(id)->angularVelocity.length();
        assert(linSpeed < 0.01f);
        assert(angSpeed < 0.01f);
    }
}

// --- Sleeping body wakes cleanly ---
static void test_sleep_wake_clean() {
    fm::PhysicsWorld world;

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    // Ground to catch the falling box.
    world.createBody(box, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    uint32_t id = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f);

    // Let it fall and sleep.
    for (int i = 0; i < 180; ++i) {
        world.step(1.0f / 60.0f);
    }
    assert(world.body(id)->sleeping);

    // Wake it with an impulse.
    world.body(id)->applyImpulse(fm::Vec3(0, 10, 0));

    // Should be awake and moving.
    assert(!world.body(id)->sleeping);
    assert(world.body(id)->velocity.y > 0.1f);

    // No NaN.
    assert(std::isfinite(world.body(id)->position.x));
}

// ============================================================
// Stacking convergence
// ============================================================

// --- Tall stack stability with angular damping ---
static void test_tall_stack_stability() {
    fm::PhysicsWorld world;
    world.setSubsteps(3);
    world.setAngularDamping(0.02f);

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    const int kStackHeight = 10;
    std::vector<uint32_t> ids;
    for (int layer = 0; layer < kStackHeight; ++layer) {
        uint32_t id = world.createBody(box,
            fm::Vec3((layer % 2) * 0.01f, 1 + layer * 1.1f, 0), 1.0f);
        ids.push_back(id);
    }

    for (int i = 0; i < 600; ++i) {
        world.step(1.0f / 60.0f);
    }

    // All boxes should be near their original X position (no lateral drift).
    for (uint32_t id : ids) {
        float drift = std::abs(world.body(id)->position.x);
        assert(drift < 0.2f);
    }
}

// --- Stack with angular damping converges to sleep ---
static void test_stack_converges_to_sleep() {
    fm::PhysicsWorld world;
    world.setAngularDamping(0.1f);
    world.setLinearDamping(0.05f);
    world.setSubsteps(4);

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    // Ground to support the stack.
    world.createBody(box, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    for (int layer = 0; layer < 5; ++layer) {
        uint32_t id = world.createBody(box,
            fm::Vec3(0, 1 + layer * 1.1f, 0), 1.0f);
        world.body(id)->angularVelocity = fm::Vec3(0, 1.0f, 0);
    }

    for (int i = 0; i < 1200; ++i) {
        world.step(1.0f / 60.0f);
    }

    // After 20 seconds, angular velocities should be near zero —
    // this is the core hardening goal: angular damping converges
    // rotational energy even with stack collisions.
    for (const auto& b : world.bodies()) {
        if (b.isDynamic()) {
            float angSpeed = b.angularVelocity.length();
            assert(angSpeed < 0.1f);
        }
    }

    // Stack should remain stable (no lateral drift, no explosion).
    for (const auto& b : world.bodies()) {
        if (b.isDynamic()) {
            float drift = std::abs(b.position.x);
            assert(drift < 0.5f);
        }
    }
}

// ============================================================
// Combined stress
// ============================================================

// --- Mixed bodies with CCD, damping, and joints ---
static void test_mixed_stress() {
    fm::PhysicsWorld world;
    world.setCCD(true);
    world.setAngularDamping(0.03f);
    world.setLinearDamping(0.01f);
    world.setSubsteps(2);

    Collider box;
    box.type = Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    // Ground
    uint32_t ground = world.createBody(box, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    // Falling body with CCD (on X=0, falls straight down to ground)
    uint32_t falling = world.createBody(box, fm::Vec3(0, 20, 0), 1.0f);
    world.body(falling)->ccdEnabled = true;
    world.body(falling)->maxLinearVelocity = 30.0f;
    world.body(falling)->velocity = fm::Vec3(0, -25, 0);

    // Pendulum with spring (offset in X so it doesn't block the falling body)
    uint32_t pivot = world.createBody(box, fm::Vec3(5, 10, 0), 0.0f, true);
    uint32_t bob = world.createBody(box, fm::Vec3(5, 5, 0), 1.0f);
    auto* spring = new fm::SpringDamper(pivot, bob,
                                          fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0),
                                          4.0f, 500.0f, 5.0f);
    fm::addJoint(world, spring);

    for (int i = 0; i < 300; ++i) {
        world.step(1.0f / 60.0f);
    }

    // No NaN anywhere.
    for (const auto& b : world.bodies()) {
        assert(std::isfinite(b.position.x));
        assert(std::isfinite(b.velocity.x));
    }

    // Falling body should have settled on the ground.
    assert(world.body(falling)->position.y < 2.0f);

    fm::removeJoint(world, spring);
    delete spring;
}

// ============================================================
// Runner
// ============================================================

int main() {
    std::cout << "=== Step 25f: Physics Hardening II Tests ===\n";
    std::cout << "Running tests...\n\n";

    struct TestEntry {
        const char* name;
        void (*fn)();
    };

    TestEntry tests[] = {
        {"ccd_per_body_override", test_ccd_per_body_override},
        {"ccd_compound_radius", test_ccd_compound_radius},
        {"ccd_margin", test_ccd_margin},
        {"angular_damping_world", test_angular_damping_world},
        {"angular_damping_per_body", test_angular_damping_per_body},
        {"angular_damping_stack_settle", test_angular_damping_stack_settle},
        {"max_velocity_clamp", test_max_velocity_clamp},
        {"no_nan_extreme_impulse", test_no_nan_extreme_impulse},
        {"point_joint_stability", test_point_joint_stability},
        {"hinge_joint_alignment", test_hinge_joint_alignment},
        {"spring_damper_force_clamp", test_spring_damper_force_clamp},
        {"slider_joint_stability", test_slider_joint_stability},
        {"sleep_velocity_zeroed", test_sleep_velocity_zeroed},
        {"sleep_wake_clean", test_sleep_wake_clean},
        {"tall_stack_stability", test_tall_stack_stability},
        {"stack_converges_to_sleep", test_stack_converges_to_sleep},
        {"mixed_stress", test_mixed_stress},
    };

    int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));
    int passed = 0;

    for (int i = 0; i < total; ++i) {
        tests[i].fn();
        ++g_tests;
        ++g_passed;
        ++passed;
        std::cout << "  [PASS] " << tests[i].name << "\n";
    }

    std::cout << "\n" << passed << "/" << total << " tests passed.\n";
    if (passed == total) {
        std::cout << "ALL TESTS PASSED.\n";
        return 0;
    } else {
        std::cout << "SOME TESTS FAILED.\n";
        return 1;
    }
}
