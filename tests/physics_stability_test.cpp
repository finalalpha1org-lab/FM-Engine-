// physics_stability_test.cpp — Step 25e: Physics Stability / Solver Tuning.
//
// Verifies the bounce threshold, linear damping, and reduced position
// correction bias fixes that allow bodies to settle and sleep reliably.

#include "engine/physics/Physics.h"
#include <cstdio>
#include <cmath>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; printf("  FAIL: %s\n", msg); } } while(0)

// ---- Test 1: Box settles and sleeps (the original bug) ----------------
static void test_box_settles_and_sleeps() {
    printf("Test 1: Box settles and sleeps\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider box;
    box.type = fm::Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);
    uint32_t id = world.createBody(box, fm::Vec3(0, 2, 0), 1.0f, false);

    bool slept = false;
    for (int i = 0; i < 600; ++i) {
        world.step(1.0f / 60.0f);
        fm::RigidBody* b = world.body(id);
        if (b && b->sleeping) {
            CHECK(b->position.y > 0.0f && b->position.y < 1.0f,
                  "box settles near ground (y in [0, 1])");
            CHECK(b->velocity.length() < 0.05f, "velocity below sleep threshold");
            slept = true;
            break;
        }
    }
    CHECK(slept, "box sleeps within 600 steps");
}

// ---- Test 2: Sphere settles and sleeps -------------------------------
static void test_sphere_settles_and_sleeps() {
    printf("Test 2: Sphere settles and sleeps\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider sphere;
    sphere.type = fm::Collider::Type::Sphere;
    sphere.radius = 0.5f;
    uint32_t id = world.createBody(sphere, fm::Vec3(0, 5, 0), 1.0f, false);

    bool slept = false;
    for (int i = 0; i < 600; ++i) {
        world.step(1.0f / 60.0f);
        fm::RigidBody* b = world.body(id);
        if (b && b->sleeping) {
            CHECK(b->position.y > 0.0f && b->position.y < 1.0f,
                  "sphere settles near ground");
            slept = true;
            break;
        }
    }
    CHECK(slept, "sphere sleeps within 600 steps");
}

// ---- Test 3: Stack of boxes stays stable -----------------------------
static void test_stack_stability() {
    printf("Test 3: Stack of boxes stays stable\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider box;
    box.type = fm::Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    // 5-box stack
    std::vector<uint32_t> ids;
    for (int i = 0; i < 5; ++i) {
        ids.push_back(world.createBody(box, fm::Vec3(0, 1.0f + i * 1.0f, 0), 1.0f, false));
    }

    // Let it settle
    for (int i = 0; i < 600; ++i) {
        world.step(1.0f / 60.0f);
    }

    // Check no box has fallen over or escaped
    bool stable = true;
    for (uint32_t id : ids) {
        fm::RigidBody* b = world.body(id);
        if (!b) { stable = false; break; }
        if (b->position.y < 0.0f || b->position.y > 6.0f) {
            stable = false;
            break;
        }
    }
    CHECK(stable, "all 5 boxes remain in stack range after settling");

    // Check velocities are low
    bool lowVel = true;
    for (uint32_t id : ids) {
        fm::RigidBody* b = world.body(id);
        if (b && b->velocity.length() > 0.2f) { lowVel = false; break; }
    }
    CHECK(lowVel, "all stack velocities low after settling");
}

// ---- Test 4: Bounce threshold config ---------------------------------
static void test_bounce_threshold_config() {
    printf("Test 4: Bounce threshold config\n");
    fm::PhysicsWorld world;

    CHECK(std::abs(world.bounceThreshold() - 0.5f) < 0.001f, "default bounce threshold = 0.5");
    world.setBounceThreshold(1.0f);
    CHECK(std::abs(world.bounceThreshold() - 1.0f) < 0.001f, "setBounceThreshold works");

    CHECK(std::abs(world.linearDamping() - 0.0f) < 0.001f, "default linear damping = 0");
    world.setLinearDamping(0.1f);
    CHECK(std::abs(world.linearDamping() - 0.1f) < 0.001f, "setLinearDamping works");
}

// ---- Test 5: High restitution bounce above threshold -------------------
static void test_bounce_above_threshold() {
    printf("Test 5: High restitution bounce above threshold\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider ball;
    ball.type = fm::Collider::Type::Sphere;
    ball.radius = 0.3f;
    uint32_t id = world.createBody(ball, fm::Vec3(0, 10, 0), 1.0f, false);
    fm::RigidBody* ballBody = world.body(id);
    ballBody->restitution = 0.8f;  // High restitution

    // High drop -> impact velocity well above 0.5 threshold -> should bounce
    for (int i = 0; i < 30; ++i) {
        world.step(1.0f / 60.0f);
    }

    fm::RigidBody* b = world.body(id);
    CHECK(b != nullptr, "ball exists");
    CHECK(b != nullptr && b->velocity.y < 0.0f, "ball is falling or bouncing");

    // It should bounce at least once (velocity reverses)
    bool bounced = false;
    float lastVy = 0.0f;
    for (int i = 0; i < 120; ++i) {
        world.step(1.0f / 60.0f);
        fm::RigidBody* b2 = world.body(id);
        if (b2 && b2->velocity.y > 0.0f) {
            bounced = true;
            break;
        }
    }
    CHECK(bounced, "high-restitution ball bounces above threshold");
}

// ---- Test 6: Linear damping reduces velocity --------------------------
static void test_linear_damping() {
    printf("Test 6: Linear damping reduces velocity\n");
    fm::PhysicsWorld world(fm::Vec3(0, 0, 0));  // No gravity
    world.setLinearDamping(0.1f);

    fm::Collider sphere;
    sphere.type = fm::Collider::Type::Sphere;
    sphere.radius = 0.5f;
    uint32_t id = world.createBody(sphere, fm::Vec3(0, 0, 0), 1.0f, false);

    fm::RigidBody* b = world.body(id);
    b->velocity = fm::Vec3(10, 0, 0);

    float initialSpeed = b->velocity.length();
    for (int i = 0; i < 60; ++i) {
        world.step(1.0f / 60.0f);
    }
    b = world.body(id);
    float finalSpeed = b->velocity.length();
    CHECK(finalSpeed < initialSpeed, "damping reduces velocity");
    CHECK(finalSpeed < initialSpeed * 0.5f, "damping significantly reduces velocity over 1s");
}

// ---- Test 7: No bounce below threshold (micro-bounce eliminated) -----
static void test_no_micro_bounce() {
    printf("Test 7: No micro-bounce below threshold\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider box;
    box.type = fm::Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);
    uint32_t id = world.createBody(box, fm::Vec3(0, 2, 0), 1.0f, false);
    fm::RigidBody* boxBody = world.body(id);
    boxBody->restitution = 0.5f;  // High restitution

    // Track max velocity ONLY after the body has slowed to near-rest.
    // The initial impact is high-speed (above bounce threshold) and
    // legitimately bounces; the concern is persistent micro-bounces
    // at low velocity that prevent sleeping.
    float maxVelAfterSlow = 0.0f;
    bool slowed = false;
    for (int i = 0; i < 300; ++i) {
        world.step(1.0f / 60.0f);
        fm::RigidBody* b = world.body(id);
        if (b && b->position.y < 1.5f && !slowed && b->velocity.length() < 0.5f) {
            slowed = true;
        }
        if (slowed && !b->sleeping) {
            float v = b->velocity.length();
            if (v > maxVelAfterSlow) maxVelAfterSlow = v;
        }
    }
    // After slowing, max velocity should be small (no persistent micro-bounce)
    CHECK(maxVelAfterSlow < 0.15f, "no persistent micro-bounce after settling");
}

// ---- Test 8: Sleep wake still works -----------------------------------
static void test_sleep_wake_stability() {
    printf("Test 8: Sleep/wake stability\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider box;
    box.type = fm::Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);
    uint32_t id = world.createBody(box, fm::Vec3(0, 2, 0), 1.0f, false);

    // Let it sleep
    for (int i = 0; i < 600; ++i) {
        world.step(1.0f / 60.0f);
    }

    fm::RigidBody* b = world.body(id);
    CHECK(b != nullptr && b->sleeping, "box sleeps");

    // Apply force — should wake
    if (b) b->applyForce(fm::Vec3(500, 0, 0));
    CHECK(b != nullptr && !b->sleeping, "box wakes on force");

    // Force should have been cleared on wake
    CHECK(b != nullptr && std::abs(b->force.x) < 0.001f, "force cleared on wake");
}

// ---- Test 9: Capsule settles and sleeps -----------------------------
static void test_capsule_settles_and_sleeps() {
    printf("Test 9: Capsule settles and sleeps\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider capsule;
    capsule.type = fm::Collider::Type::Capsule;
    capsule.radius = 0.3f;
    capsule.halfHeight = 0.5f;
    uint32_t id = world.createBody(capsule, fm::Vec3(0, 3, 0), 1.0f, false);

    bool slept = false;
    for (int i = 0; i < 600; ++i) {
        world.step(1.0f / 60.0f);
        fm::RigidBody* b = world.body(id);
        if (b && b->sleeping) {
            slept = true;
            break;
        }
    }
    CHECK(slept, "capsule sleeps within 600 steps");
}

// ---- Test 10: Position correction doesn't inject energy --------------
static void test_no_position_energy_injection() {
    printf("Test 10: No position correction energy injection\n");
    fm::PhysicsWorld world(fm::Vec3(0, -9.81f, 0));

    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(50, 0.5f, 50);
    world.createBody(ground, fm::Vec3(0, -0.5f, 0), 0.0f, true);

    fm::Collider box;
    box.type = fm::Collider::Type::Box;
    box.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);
    uint32_t id = world.createBody(box, fm::Vec3(0, 0.1f, 0), 1.0f, false);

    // Start with tiny penetration — position correction should push out
    // but NOT add significant velocity (bias is now 0.2, not 0.8)
    for (int i = 0; i < 10; ++i) {
        world.step(1.0f / 60.0f);
    }

    fm::RigidBody* b = world.body(id);
    CHECK(b != nullptr, "box exists after correction");
    CHECK(b != nullptr && b->position.y >= 0.0f, "box pushed above ground");
    // Velocity should not be excessively high from position correction
    CHECK(b != nullptr && b->velocity.length() < 2.0f,
          "position correction doesn't inject excessive energy");
}

int main() {
    printf("=== Step 25e: Physics Stability / Solver Tuning Tests ===\n\n");

    test_box_settles_and_sleeps();
    test_sphere_settles_and_sleeps();
    test_stack_stability();
    test_bounce_threshold_config();
    test_bounce_above_threshold();
    test_linear_damping();
    test_no_micro_bounce();
    test_sleep_wake_stability();
    test_capsule_settles_and_sleeps();
    test_no_position_energy_injection();

    printf("\n=== Results: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
