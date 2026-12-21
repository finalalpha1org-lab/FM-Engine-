// ============================================================================
// FM Engine — Advanced Particle System Tests (Step 31v)
// ----------------------------------------------------------------------------
// Tests for ParticleForce, ParticleCollision, ParticleEmitter,
// ParticlePool, ParticleAtlas, and AdvancedParticleSystem.
//
// License: MIT / FM Engine.
// ============================================================================
#include "rendering/AdvancedParticleSystem.h"

#include <cmath>
#include <cstdio>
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

using fm::AdvancedParticle;
using fm::AdvancedParticleSystem;
using fm::ParticleEmitter;
using fm::ParticleForce;
using fm::ParticlePool;
using fm::ParticleAtlas;
using fm::ParticleCollision;
using fm::GravityForce;
using fm::WindForce;
using fm::TurbulenceForce;
using fm::ParticleAttractor;
using fm::DampingForce;

// ============================================================================
// ParticleForce tests
// ============================================================================
static void test_gravity_force() {
    std::printf("-- GravityForce --\n");

    GravityForce g;
    g.acceleration = fm::Vec3(0.0f, -9.81f, 0.0f);

    AdvancedParticle p;
    p.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    g.apply(p, 1.0f);
    CHECK_NEAR(p.velocity.y, -9.81f, 0.01f);
    CHECK_NEAR(p.velocity.x, 0.0f, 0.001f);

    // Multiple applications accumulate.
    g.apply(p, 1.0f);
    CHECK_NEAR(p.velocity.y, -19.62f, 0.01f);
}

static void test_wind_force() {
    std::printf("-- WindForce --\n");

    WindForce w;
    w.wind = fm::Vec3(2.0f, 0.0f, 0.0f);

    AdvancedParticle p;
    p.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    w.apply(p, 1.0f);
    CHECK_NEAR(p.velocity.x, 2.0f, 0.01f);

    // Turbulence adds perturbation.
    w.turbulence = 0.5f;
    w.update(0.5f);
    AdvancedParticle p2;
    p2.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    w.apply(p2, 1.0f);
    CHECK(p2.velocity.x >= 1.5f && p2.velocity.x <= 2.5f);
}

static void test_damping_force() {
    std::printf("-- DampingForce --\n");

    DampingForce d;
    d.damping = 0.1f;

    AdvancedParticle p;
    p.velocity = fm::Vec3(10.0f, 0.0f, 0.0f);
    d.apply(p, 1.0f);
    CHECK_NEAR(p.velocity.x, 9.0f, 0.01f);
}

static void test_attractor_force() {
    std::printf("-- AttracterForce --\n");

    ParticleAttractor a;
    a.position = fm::Vec3(0.0f, 0.0f, 0.0f);
    a.strength = 10.0f;
    a.attract = true;

    AdvancedParticle p;
    p.position = fm::Vec3(5.0f, 0.0f, 0.0f);
    p.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    a.apply(p, 1.0f);
    // Particle should be pulled toward origin.
    CHECK(p.velocity.x < 0.0f);

    // Repel mode.
    a.attract = false;
    p.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    a.apply(p, 1.0f);
    CHECK(p.velocity.x > 0.0f);
}

static void test_turbulence_force() {
    std::printf("-- TurbulenceForce --\n");

    TurbulenceForce t;
    t.amplitude = fm::Vec3(1.0f, 1.0f, 1.0f);

    AdvancedParticle p;
    p.position = fm::Vec3(1.0f, 2.0f, 3.0f);
    p.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    t.update(0.1f);
    t.apply(p, 1.0f);
    // Turbulence should have added some velocity.
    float len = std::sqrt(p.velocity.x * p.velocity.x +
                          p.velocity.y * p.velocity.y +
                          p.velocity.z * p.velocity.z);
    CHECK(len > 0.0f);
}

// ============================================================================
// ParticleCollision tests
// ============================================================================
static void test_collision_plane() {
    std::printf("-- ParticleCollision: Plane --\n");

    ParticleCollision col;
    col.shape = ParticleCollision::Shape::Plane;
    col.planeNormal = fm::Vec3(0.0f, 1.0f, 0.0f);
    col.planeDist = 0.0f;
    col.bounce = 0.5f;

    // Particle below plane should be pushed up and bounce.
    AdvancedParticle p;
    p.position = fm::Vec3(0.0f, -1.0f, 0.0f);
    p.velocity = fm::Vec3(0.0f, -2.0f, 0.0f);
    col.checkAndRespond(p);
    CHECK(p.position.y >= -0.01f);  // pushed up
    CHECK(p.velocity.y > -2.0f);   // bounced
}

static void test_collision_sphere() {
    std::printf("-- ParticleCollision: Sphere --\n");

    ParticleCollision col;
    col.shape = ParticleCollision::Shape::Sphere;
    col.sphereCenter = fm::Vec3(0.0f, 0.0f, 0.0f);
    col.sphereRadius = 2.0f;
    col.bounce = 0.5f;

    // Particle outside sphere should be pushed inward.
    AdvancedParticle p;
    p.position = fm::Vec3(3.0f, 0.0f, 0.0f);
    p.velocity = fm::Vec3(1.0f, 0.0f, 0.0f);
    col.checkAndRespond(p);
    CHECK(p.position.x < 3.0f);

    // Particle inside sphere should not be affected.
    AdvancedParticle p2;
    p2.position = fm::Vec3(1.0f, 0.0f, 0.0f);
    p2.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    col.checkAndRespond(p2);
    CHECK_NEAR(p2.position.x, 1.0f, 0.001f);
}

static void test_collision_box() {
    std::printf("-- ParticleCollision: Box --\n");

    ParticleCollision col;
    col.shape = ParticleCollision::Shape::Box;
    col.boxCenter = fm::Vec3(0.0f, 0.0f, 0.0f);
    col.boxHalf = fm::Vec3(1.0f, 1.0f, 1.0f);
    col.bounce = 0.3f;

    // Particle outside box on +X axis.
    AdvancedParticle p;
    p.position = fm::Vec3(2.0f, 0.0f, 0.0f);
    p.velocity = fm::Vec3(1.0f, 0.0f, 0.0f);
    col.checkAndRespond(p);
    CHECK(p.position.x <= 1.01f);

    // Particle inside box should not be affected.
    AdvancedParticle p2;
    p2.position = fm::Vec3(0.5f, 0.0f, 0.0f);
    p2.velocity = fm::Vec3(0.0f, 0.0f, 0.0f);
    col.checkAndRespond(p2);
    CHECK_NEAR(p2.position.x, 0.5f, 0.001f);
}

// ============================================================================
// ParticleEmitter tests
// ============================================================================
static void test_emitter_basic() {
    std::printf("-- ParticleEmitter: Basic --\n");

    ParticleEmitter em;
    em.name = "Test";
    em.spawn = ParticleEmitter::Spawn::Point;
    em.position = fm::Vec3(1.0f, 2.0f, 3.0f);
    em.baseVelocity = fm::Vec3(0.0f, 1.0f, 0.0f);
    em.lifetime = 2.0f;
    em.lifetimeJitter = 0.0f;
    em.size = 0.5f;

    AdvancedParticle p;
    em.spawnParticle(p);
    CHECK(p.alive);
    CHECK_NEAR(p.position.x, 1.0f, 0.001f);
    CHECK_NEAR(p.position.y, 2.0f, 0.001f);
    CHECK_NEAR(p.position.z, 3.0f, 0.001f);
    CHECK_NEAR(p.maxLife, 2.0f, 0.1f);
    CHECK_NEAR(p.size, 0.5f, 0.01f);
}

static void test_emitter_emission() {
    std::printf("-- ParticleEmitter: Emission --\n");

    ParticleEmitter em;
    em.emissionRate = 10.0f;
    em.emissionOverTime = 0.0f;  // infinite

    // After 0.5s at 10/s, should emit 5 particles.
    int emitted = em.updateEmission(0.5f);
    CHECK(emitted == 5);

    // After 1.0s more, should emit 10 more.
    emitted = em.updateEmission(1.0f);
    CHECK(emitted == 10);
}

static void test_emitter_burst() {
    std::printf("-- ParticleEmitter: Burst --\n");

    ParticleEmitter em;
    em.emissionRate = 0.0f;
    ParticleEmitter::Burst b1;
    b1.time = 0.5f;
    b1.count = 20;
    em.bursts.push_back(b1);

    // Before burst time: no burst.
    int emitted = em.updateEmission(0.3f);
    CHECK(emitted == 0);

    // After burst time: burst fires.
    emitted = em.updateEmission(0.3f);
    CHECK(emitted == 20);
    CHECK(em.allBurstsFired());
}

static void test_emitter_color_gradient() {
    std::printf("-- ParticleEmitter: Color Gradient --\n");

    ParticleEmitter em;
    em.colorGradient.clear();
    em.colorGradient.push_back({0.0f, fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f)});
    em.colorGradient.push_back({0.5f, fm::Vec4(0.0f, 1.0f, 0.0f, 1.0f)});
    em.colorGradient.push_back({1.0f, fm::Vec4(0.0f, 0.0f, 1.0f, 1.0f)});

    // At t=0: red.
    auto c0 = em.sampleGradient(0.0f);
    CHECK_NEAR(c0.x, 1.0f, 0.001f);

    // At t=0.5: green.
    auto c1 = em.sampleGradient(0.5f);
    CHECK_NEAR(c1.y, 1.0f, 0.001f);

    // At t=1.0: blue.
    auto c2 = em.sampleGradient(1.0f);
    CHECK_NEAR(c2.z, 1.0f, 0.001f);

    // At t=0.25: between red and green.
    auto cm = em.sampleGradient(0.25f);
    CHECK(cm.x > 0.0f && cm.x < 1.0f);
    CHECK(cm.y > 0.0f && cm.y < 1.0f);
}

static void test_emitter_spawn_shapes() {
    std::printf("-- ParticleEmitter: Spawn Shapes --\n");

    // Box spawn.
    ParticleEmitter em;
    em.spawn = ParticleEmitter::Spawn::Box;
    em.position = fm::Vec3(0.0f, 0.0f, 0.0f);
    em.boxHalf = fm::Vec3(1.0f, 1.0f, 1.0f);

    AdvancedParticle p;
    em.spawnParticle(p);
    CHECK(std::abs(p.position.x) <= 1.0f);
    CHECK(std::abs(p.position.y) <= 1.0f);
    CHECK(std::abs(p.position.z) <= 1.0f);

    // Sphere spawn.
    em.spawn = ParticleEmitter::Spawn::Sphere;
    em.sphereRadius = 2.0f;
    em.spawnParticle(p);
    float dist = std::sqrt(p.position.x * p.position.x +
                           p.position.y * p.position.y +
                           p.position.z * p.position.z);
    CHECK(dist <= 2.0f + 0.01f);

    // Cone spawn.
    em.spawn = ParticleEmitter::Spawn::Cone;
    em.coneDirection = fm::Vec3(0.0f, 1.0f, 0.0f);
    em.coneHalfAngle = 0.2f;
    em.spawnParticle(p);
    CHECK(p.position.y >= -0.01f);  // cone points up
}

// ============================================================================
// ParticlePool tests
// ============================================================================
static void test_pool_basic() {
    std::printf("-- ParticlePool: Basic --\n");

    ParticlePool pool(100);
    CHECK(pool.capacity() == 100);
    CHECK(pool.aliveCount() == 0);

    // Acquire particles.
    AdvancedParticle* p1 = pool.acquire();
    AdvancedParticle* p2 = pool.acquire();
    CHECK(p1 != nullptr);
    CHECK(p2 != nullptr);
    CHECK(p1 != p2);
    CHECK(pool.aliveCount() == 2);

    // Release.
    pool.release(p1);
    CHECK(pool.aliveCount() == 1);

    // Re-acquire should give us back the freed slot.
    AdvancedParticle* p3 = pool.acquire();
    CHECK(p3 != nullptr);
    CHECK(pool.aliveCount() == 2);

    // Release all.
    pool.releaseAll();
    CHECK(pool.aliveCount() == 0);
}

static void test_pool_exhaustion() {
    std::printf("-- ParticlePool: Exhaustion --\n");

    ParticlePool pool(5);
    std::vector<AdvancedParticle*> ptrs;
    for (int i = 0; i < 5; ++i) {
        ptrs.push_back(pool.acquire());
    }
    CHECK(ptrs[4] != nullptr);

    // Pool should be full.
    AdvancedParticle* extra = pool.acquire();
    CHECK(extra == nullptr);

    // Release one and re-acquire.
    pool.release(ptrs[2]);
    AdvancedParticle* re = pool.acquire();
    CHECK(re != nullptr);
}

// ============================================================================
// ParticleAtlas tests
// ============================================================================
static void test_atlas() {
    std::printf("-- ParticleAtlas --\n");

    ParticleAtlas atlas;
    atlas.columns = 2;
    atlas.rows = 2;

    int idx0 = atlas.addAutoRegion();
    int idx1 = atlas.addAutoRegion();
    CHECK(idx0 == 0);
    CHECK(idx1 == 1);
    CHECK(atlas.regions.size() == 2);

    const auto* r0 = atlas.getRegion(0);
    CHECK(r0 != nullptr);
    CHECK(r0->u0 < r0->u1);
    CHECK(r0->v0 > r0->v1);  // v is flipped

    CHECK(atlas.getRegion(-1) == nullptr);
    CHECK(atlas.getRegion(100) == nullptr);
}

// ============================================================================
// AdvancedParticleSystem tests
// ============================================================================
static void test_system_basic_emission() {
    std::printf("-- AdvancedParticleSystem: Basic Emission --\n");

    AdvancedParticleSystem sys;
    ParticleEmitter em;
    em.name = "Fire";
    em.emissionRate = 20.0f;
    em.lifetime = 2.0f;
    em.baseVelocity = fm::Vec3(0.0f, 3.0f, 0.0f);
    int idx = sys.addEmitter(em);
    CHECK(idx == 0);

    sys.update(0.1f);
    CHECK(sys.aliveCount() > 0);

    // Update a few more times.
    for (int i = 0; i < 10; ++i) {
        sys.update(0.1f);
    }
    CHECK(sys.totalSpawned > 0);
}

static void test_system_gravity() {
    std::printf("-- AdvancedParticleSystem: Gravity --\n");

    AdvancedParticleSystem sys;
    ParticleEmitter em;
    em.emissionRate = 5.0f;
    em.lifetime = 5.0f;
    em.baseVelocity = fm::Vec3(0.0f, 5.0f, 0.0f);
    sys.addEmitter(em);

    GravityForce* g = sys.addForce<GravityForce>();
    g->acceleration = fm::Vec3(0.0f, -10.0f, 0.0f);

    // Update several times so gravity overcomes the upward velocity.
    for (int i = 0; i < 10; ++i) {
        sys.update(0.1f);
    }
    // After emission and gravity, particles should be moving down or
    // at least not all going up.
    bool foundGoingDown = false;
    for (int i = 0; i < sys.pool.capacity(); ++i) {
        if (sys.pool.data()[i].alive && sys.pool.data()[i].velocity.y < 0.0f) {
            foundGoingDown = true;
            break;
        }
    }
    CHECK(foundGoingDown);
}

static void test_system_with_collision() {
    std::printf("-- AdvancedParticleSystem: Collision --\n");

    AdvancedParticleSystem sys;
    ParticleEmitter em;
    em.emissionRate = 10.0f;
    em.lifetime = 5.0f;
    em.baseVelocity = fm::Vec3(0.0f, -5.0f, 0.0f);
    em.spawn = ParticleEmitter::Spawn::Point;
    em.position = fm::Vec3(0.0f, 1.0f, 0.0f);
    sys.addEmitter(em);

    ParticleCollision col;
    col.shape = ParticleCollision::Shape::Plane;
    col.planeNormal = fm::Vec3(0.0f, 1.0f, 0.0f);
    col.planeDist = 0.0f;
    col.bounce = 0.3f;
    sys.addCollision(col);

    sys.update(0.5f);
    // Particles should have bounced off the plane (not below it).
    bool allAbovePlane = true;
    for (int i = 0; i < sys.pool.capacity(); ++i) {
        if (sys.pool.data()[i].alive && sys.pool.data()[i].position.y < -0.5f) {
            allAbovePlane = false;
            break;
        }
    }
    CHECK(allAbovePlane);
}

static void test_system_clear() {
    std::printf("-- AdvancedParticleSystem: Clear --\n");

    AdvancedParticleSystem sys;
    ParticleEmitter em;
    em.emissionRate = 20.0f;
    em.lifetime = 5.0f;
    sys.addEmitter(em);

    sys.update(0.5f);
    CHECK(sys.aliveCount() > 0);

    sys.clear();
    CHECK(sys.aliveCount() == 0);
    CHECK(sys.emitters[0].timeSinceStart == 0.0f);
}

static void test_system_multiple_emitters() {
    std::printf("-- AdvancedParticleSystem: Multiple Emitters --\n");

    AdvancedParticleSystem sys;

    ParticleEmitter em1;
    em1.name = "Fire";
    em1.emissionRate = 10.0f;
    em1.lifetime = 2.0f;
    em1.position = fm::Vec3(0.0f, 0.0f, 0.0f);
    sys.addEmitter(em1);

    ParticleEmitter em2;
    em2.name = "Smoke";
    em2.emissionRate = 5.0f;
    em2.lifetime = 3.0f;
    em2.position = fm::Vec3(2.0f, 0.0f, 0.0f);
    sys.addEmitter(em2);

    sys.update(1.0f);
    CHECK(sys.aliveCount() > 0);
    CHECK(sys.emitters.size() == 2);
}

static void test_system_prewarm() {
    std::printf("-- AdvancedParticleSystem: Pre-warm --\n");

    AdvancedParticleSystem sys;
    ParticleEmitter em;
    em.emissionRate = 10.0f;
    em.lifetime = 2.0f;
    em.preWarm = true;
    em.preWarmCount = 5;
    sys.addEmitter(em);

    sys.update(0.01f);
    CHECK(sys.aliveCount() >= 5);
}

static void test_system_force_types() {
    std::printf("-- AdvancedParticleSystem: Force Types --\n");

    AdvancedParticleSystem sys;
    ParticleEmitter em;
    em.emissionRate = 10.0f;
    em.lifetime = 5.0f;
    em.baseVelocity = fm::Vec3(0.0f, 2.0f, 0.0f);
    sys.addEmitter(em);

    sys.addForce<GravityForce>();
    sys.addForce<DampingForce>();
    WindForce* w = sys.addForce<WindForce>();
    w->wind = fm::Vec3(1.0f, 0.0f, 0.0f);

    sys.update(0.5f);
    CHECK(sys.aliveCount() > 0);
    CHECK(sys.forces.size() == 3);
}

static void test_system_subemitter() {
    std::printf("-- AdvancedParticleSystem: Sub-emitter --\n");

    AdvancedParticleSystem sys;

    // Main emitter.
    ParticleEmitter main;
    main.emissionRate = 10.0f;
    main.lifetime = 5.0f;
    main.baseVelocity = fm::Vec3(0.0f, 2.0f, 0.0f);
    int mainIdx = sys.addEmitter(main);

    // Sub-emitter: sparks emitted from main particles.
    ParticleEmitter sparks;
    sparks.emissionRate = 0.0f;  // no continuous emission
    sparks.lifetime = 0.5f;
    sparks.subEmitterSource = mainIdx;
    sparks.baseVelocity = fm::Vec3(1.0f, 1.0f, 0.0f);
    int sparkIdx = sys.addEmitter(sparks);

    sys.update(0.5f);
    // Sparks should have been spawned from main particles.
    CHECK(sys.totalSpawned > 0);
    CHECK(sparkIdx >= 0);
}

// ============================================================================
// Integration: fire + smoke scenario
// ============================================================================
static void test_integration_fire_smoke() {
    std::printf("-- Integration: Fire + Smoke --\n");

    AdvancedParticleSystem sys;

    // Fire emitter — orange, upward, fast.
    ParticleEmitter fire;
    fire.name = "Fire";
    fire.emissionRate = 30.0f;
    fire.lifetime = 1.5f;
    fire.baseVelocity = fm::Vec3(0.0f, 4.0f, 0.0f);
    fire.velocitySpread = fm::Vec3(0.5f, 0.5f, 0.5f);
    fire.color = fm::Vec4(1.0f, 0.4f, 0.0f, 1.0f);
    fire.size = 0.3f;
    fire.sizeShrink = 0.8f;
    fire.spawn = ParticleEmitter::Spawn::Point;
    fire.position = fm::Vec3(0.0f, 0.0f, 0.0f);
    // Color gradient: bright at start, dark at end.
    fire.colorGradient.push_back({0.0f, fm::Vec4(1.0f, 0.8f, 0.0f, 1.0f)});
    fire.colorGradient.push_back({1.0f, fm::Vec4(0.2f, 0.1f, 0.0f, 0.5f)});
    sys.addEmitter(fire);

    // Smoke emitter — gray, upward, slow.
    ParticleEmitter smoke;
    smoke.name = "Smoke";
    smoke.emissionRate = 10.0f;
    smoke.lifetime = 3.0f;
    smoke.baseVelocity = fm::Vec3(0.0f, 1.0f, 0.0f);
    smoke.velocitySpread = fm::Vec3(0.3f, 0.2f, 0.3f);
    smoke.color = fm::Vec4(0.3f, 0.3f, 0.3f, 0.5f);
    smoke.size = 0.5f;
    smoke.sizeShrink = 0.2f;
    smoke.spawn = ParticleEmitter::Spawn::Point;
    smoke.position = fm::Vec3(0.0f, 0.5f, 0.0f);
    sys.addEmitter(smoke);

    // Gravity.
    GravityForce* g = sys.addForce<GravityForce>();
    g->acceleration = fm::Vec3(0.0f, -2.0f, 0.0f);  // light gravity

    // Ground collision.
    ParticleCollision ground;
    ground.shape = ParticleCollision::Shape::Plane;
    ground.planeNormal = fm::Vec3(0.0f, 1.0f, 0.0f);
    ground.planeDist = 0.0f;
    ground.bounce = 0.0f;
    sys.addCollision(ground);

    // Run for 3 seconds.
    for (int i = 0; i < 30; ++i) {
        sys.update(0.1f);
    }

    // Should have spawned many particles.
    CHECK(sys.totalSpawned > 100);

    // No particles should be below the ground.
    bool belowGround = false;
    for (int i = 0; i < sys.pool.capacity(); ++i) {
        if (sys.pool.data()[i].alive && sys.pool.data()[i].position.y < -0.1f) {
            belowGround = true;
            break;
        }
    }
    CHECK(!belowGround);

    // Fire particles should be orange-ish.
    bool foundFire = false;
    for (int i = 0; i < sys.pool.capacity(); ++i) {
        AdvancedParticle& p = sys.pool.data()[i];
        if (p.alive && p.color.x > p.color.z && p.color.x > p.color.y) {
            foundFire = true;
            break;
        }
    }
    CHECK(foundFire);
}

int main() {
    std::printf("=== Advanced Particle System Tests (Step 31v) ===\n\n");

    test_gravity_force();
    test_wind_force();
    test_damping_force();
    test_attractor_force();
    test_turbulence_force();

    test_collision_plane();
    test_collision_sphere();
    test_collision_box();

    test_emitter_basic();
    test_emitter_emission();
    test_emitter_burst();
    test_emitter_color_gradient();
    test_emitter_spawn_shapes();

    test_pool_basic();
    test_pool_exhaustion();

    test_atlas();

    test_system_basic_emission();
    test_system_gravity();
    test_system_with_collision();
    test_system_clear();
    test_system_multiple_emitters();
    test_system_prewarm();
    test_system_force_types();
    test_system_subemitter();

    test_integration_fire_smoke();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
