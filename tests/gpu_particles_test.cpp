// ============================================================================
// Step 28p — GPU Compute Particle System test
// Tests: GPUParticleConfig, GPUParticleEmitterConfig, GPUParticleSystem
//        (SoA buffers, spawning, physics update, emitter shapes, stats,
//        reset, GPU compute buffer descriptors), particleKernel.
// ============================================================================
#include <rendering/GPUParticles.h>

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

static bool near(float a, float b, float eps = 0.01f) {
    return std::abs(a - b) < eps;
}

// ============================================================================
// Test: GPUParticleConfig defaults
// ============================================================================
static void test_config() {
    std::printf("\n-- Config --\n");

    fm::GPUParticleConfig cfg;
    CHECK(cfg.maxParticles == 4096);
    CHECK(near(cfg.gravity.x, 0.0f));
    CHECK(near(cfg.gravity.y, -9.81f));
    CHECK(near(cfg.gravity.z, 0.0f));
    CHECK(near(cfg.drag, 0.02f));
    CHECK(near(cfg.timeScale, 1.0f));
    CHECK(cfg.enableGravity == true);
    CHECK(cfg.enableDrag == true);
    CHECK(cfg.enableLifetime == true);
    CHECK(cfg.workGroupSize == 256);

    // Custom config.
    fm::GPUParticleConfig custom;
    custom.maxParticles = 1024;
    custom.gravity = fm::Vec3(0.0f, -1.0f, 0.0f);
    custom.drag = 0.1f;
    custom.timeScale = 2.0f;
    custom.enableGravity = false;
    custom.enableDrag = false;
    custom.enableLifetime = false;
    custom.workGroupSize = 128;
    CHECK(custom.maxParticles == 1024);
    CHECK(near(custom.gravity.y, -1.0f));
    CHECK(near(custom.drag, 0.1f));
    CHECK(near(custom.timeScale, 2.0f));
    CHECK(custom.enableGravity == false);
    CHECK(custom.enableDrag == false);
    CHECK(custom.enableLifetime == false);
    CHECK(custom.workGroupSize == 128);
}

// ============================================================================
// Test: GPUParticleEmitterConfig defaults
// ============================================================================
static void test_emitter_config() {
    std::printf("\n-- Emitter Config --\n");

    fm::GPUParticleEmitterConfig em;
    CHECK(em.spawn == fm::GPUParticleEmitterConfig::Spawn::Point);
    CHECK(em.position == fm::Vec3(0, 0, 0));
    CHECK(em.boxHalfExtents == fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK(near(em.sphereRadius, 0.5f));
    CHECK(em.coneDirection == fm::Vec3(0, 1, 0));
    CHECK(near(em.coneHalfAngle, 0.3f));
    CHECK(em.initialVelocity == fm::Vec3(0, 1, 0));
    CHECK(near(em.velocityMagnitude, 2.0f));
    CHECK(near(em.velocityJitter, 0.2f));
    CHECK(near(em.lifetime, 2.0f));
    CHECK(near(em.lifetimeJitter, 0.1f));
    CHECK(em.color == fm::Vec4(1, 1, 1, 1));
    CHECK(near(em.size, 0.1f));
    CHECK(near(em.sizeJitter, 0.1f));
    CHECK(near(em.emitRate, 100.0f));
    CHECK(em.enabled == true);

    // Custom emitter.
    fm::GPUParticleEmitterConfig custom;
    custom.spawn = fm::GPUParticleEmitterConfig::Spawn::Box;
    custom.position = fm::Vec3(5, 10, 3);
    custom.emitRate = 500.0f;
    custom.lifetime = 5.0f;
    custom.color = fm::Vec4(1, 0, 0, 1);
    custom.enabled = false;
    CHECK(custom.spawn == fm::GPUParticleEmitterConfig::Spawn::Box);
    CHECK(custom.position == fm::Vec3(5, 10, 3));
    CHECK(near(custom.emitRate, 500.0f));
    CHECK(near(custom.lifetime, 5.0f));
    CHECK(custom.color == fm::Vec4(1, 0, 0, 1));
    CHECK(custom.enabled == false);
}

// ============================================================================
// Test: GPUParticleSystem construction and capacity
// ============================================================================
static void test_system_creation() {
    std::printf("\n-- System Creation --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 256;
    fm::GPUParticleSystem sys(cfg);

    CHECK(sys.maxParticles() == 256);
    CHECK(sys.activeCount() == 0);
    CHECK(sys.freeCount() == 256);
    CHECK(sys.config().maxParticles == 256);
    CHECK(sys.stats().totalParticles == 0);
    CHECK(sys.stats().emitterCount == 0);

    // SoA array sizes.
    CHECK(sys.positions().size() == 256 * 3);
    CHECK(sys.velocities().size() == 256 * 3);
    CHECK(sys.lives().size() == 256);
    CHECK(sys.ages().size() == 256);
    CHECK(sys.colors().size() == 256 * 4);
    CHECK(sys.sizes().size() == 256);
    CHECK(sys.active().size() == 256);
}

// ============================================================================
// Test: Spawning from point emitter
// ============================================================================
static void test_spawn_point() {
    std::printf("\n-- Spawn: Point --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 128;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.position = fm::Vec3(1, 2, 3);
    em.velocityMagnitude = 5.0f;
    em.emitRate = 10.0f;
    int eid = sys.addEmitter(em);
    CHECK(eid == 0);

    int idx = sys.spawnFromEmitter(eid, 0.5f);
    CHECK(idx == 0);
    CHECK(sys.activeCount() == 1);
    CHECK(sys.freeCount() == 127);

    fm::Vec3 pos, vel;
    float life, age;
    fm::Vec4 color;
    float size;
    CHECK(sys.getParticle(idx, pos, vel, life, age, color, size));
    CHECK(near(pos.x, 1.0f));
    CHECK(near(pos.y, 2.0f));
    CHECK(near(pos.z, 3.0f));
    // Velocity: direction (0,1,0) * magnitude 5.0
    CHECK(near(vel.x, 0.0f));
    CHECK(near(vel.y, 5.0f));
    CHECK(near(vel.z, 0.0f));
    CHECK(near(age, 0.0f));

    // Spawn more.
    int idx2 = sys.spawnFromEmitter(eid, 0.3f);
    CHECK(idx2 >= 0 && idx2 != idx);
    CHECK(sys.activeCount() == 2);

    int idx3 = sys.spawnFromEmitter(eid, 0.7f);
    CHECK(idx3 >= 0 && idx3 != idx && idx3 != idx2);
    CHECK(sys.activeCount() == 3);
}

// ============================================================================
// Test: Spawning from box emitter
// ============================================================================
static void test_spawn_box() {
    std::printf("\n-- Spawn: Box --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 64;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Box;
    em.position = fm::Vec3(0, 0, 0);
    em.boxHalfExtents = fm::Vec3(1.0f, 2.0f, 3.0f);
    int eid = sys.addEmitter(em);

    // Spawn many particles and check they're within the box.
    for (int i = 0; i < 30; ++i) {
        float rng = static_cast<float>(i) / 30.0f;
        int idx = sys.spawnFromEmitter(eid, rng);
        CHECK(idx >= 0);
    }
    CHECK(sys.activeCount() == 30);

    // All positions should be within box bounds.
    for (int i = 0; i < 30; ++i) {
        fm::Vec3 pos, vel;
        float life, age;
        fm::Vec4 color;
        float size;
        if (sys.getParticle(i, pos, vel, life, age, color, size)) {
            CHECK(pos.x >= -1.0f && pos.x <= 1.0f);
            CHECK(pos.y >= -2.0f && pos.y <= 2.0f);
            CHECK(pos.z >= -3.0f && pos.z <= 3.0f);
        }
    }
}

// ============================================================================
// Test: Spawning from sphere emitter
// ============================================================================
static void test_spawn_sphere() {
    std::printf("\n-- Spawn: Sphere --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 64;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Sphere;
    em.position = fm::Vec3(0, 0, 0);
    em.sphereRadius = 2.0f;
    int eid = sys.addEmitter(em);

    for (int i = 0; i < 20; ++i) {
        float rng = static_cast<float>(i) / 20.0f;
        int idx = sys.spawnFromEmitter(eid, rng);
        CHECK(idx >= 0);
    }

    // All positions should be at distance ~radius from center.
    for (int i = 0; i < 20; ++i) {
        fm::Vec3 pos, vel;
        float life, age;
        fm::Vec4 color;
        float size;
        if (sys.getParticle(i, pos, vel, life, age, color, size)) {
            float dist = std::sqrt(pos.x * pos.x + pos.y * pos.y + pos.z * pos.z);
            CHECK(near(dist, 2.0f, 0.05f));
        }
    }
}

// ============================================================================
// Test: Spawning from cone emitter
// ============================================================================
static void test_spawn_cone() {
    std::printf("\n-- Spawn: Cone --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 64;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Cone;
    em.position = fm::Vec3(0, 0, 0);
    em.coneDirection = fm::Vec3(0, 1, 0);
    em.coneHalfAngle = 0.2f;
    em.sphereRadius = 1.0f;
    int eid = sys.addEmitter(em);

    for (int i = 0; i < 20; ++i) {
        float rng = static_cast<float>(i) / 20.0f;
        int idx = sys.spawnFromEmitter(eid, rng);
        CHECK(idx >= 0);
    }

    // All positions should have positive Y (cone points up).
    for (int i = 0; i < 20; ++i) {
        fm::Vec3 pos, vel;
        float life, age;
        fm::Vec4 color;
        float size;
        if (sys.getParticle(i, pos, vel, life, age, color, size)) {
            CHECK(pos.y >= -0.01f);
        }
    }
}

// ============================================================================
// Test: Physics update — gravity
// ============================================================================
static void test_physics_gravity() {
    std::printf("\n-- Physics: Gravity --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 16;
    cfg.gravity = fm::Vec3(0.0f, -10.0f, 0.0f);
    cfg.enableGravity = true;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.position = fm::Vec3(0, 10, 0);
    em.velocityMagnitude = 0.0f;  // no initial velocity
    int eid = sys.addEmitter(em);
    sys.spawnFromEmitter(eid, 0.5f);

    // After 1s (Euler integration): v = 0 + (-10)*1 = -10, pos = 10 + (-10)*1 = 0.
    sys.update(1.0f);

    fm::Vec3 pos, vel;
    float life, age;
    fm::Vec4 color;
    float size;
    CHECK(sys.getParticle(0, pos, vel, life, age, color, size));
    CHECK(near(vel.y, -10.0f));
    CHECK(near(pos.y, 0.0f));

    // After 2s total: v = -10 + (-10)*1 = -20, pos = 0 + (-20)*1 = -20.
    sys.update(1.0f);
    sys.getParticle(0, pos, vel, life, age, color, size);
    CHECK(near(vel.y, -20.0f));
    CHECK(near(pos.y, -20.0f));
}

// ============================================================================
// Test: Physics update — drag
// ============================================================================
static void test_physics_drag() {
    std::printf("\n-- Physics: Drag --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 16;
    cfg.gravity = fm::Vec3(0, 0, 0);
    cfg.drag = 1.0f;  // strong drag
    cfg.enableGravity = false;
    cfg.enableDrag = true;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.position = fm::Vec3(0, 0, 0);
    em.initialVelocity = fm::Vec3(10, 0, 0);
    em.velocityMagnitude = 1.0f;
    int eid = sys.addEmitter(em);
    sys.spawnFromEmitter(eid, 0.5f);

    // With drag=1.0, dt=1.0: dragFactor = 1 - 1*1 = 0, so velocity -> 0.
    sys.update(1.0f);

    fm::Vec3 pos, vel;
    float life, age;
    fm::Vec4 color;
    float size;
    CHECK(sys.getParticle(0, pos, vel, life, age, color, size));
    CHECK(near(vel.x, 0.0f, 0.01f));
}

// ============================================================================
// Test: Physics update — lifetime and death
// ============================================================================
static void test_lifetime_death() {
    std::printf("\n-- Physics: Lifetime & Death --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 16;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = true;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.lifetime = 2.0f;
    em.velocityMagnitude = 0.0f;
    em.emitRate = 0.0f;  // no auto-spawn; manual spawn only
    int eid = sys.addEmitter(em);
    sys.spawnFromEmitter(eid, 0.5f);

    CHECK(sys.activeCount() == 1);

    // After 1.5s: still alive.
    sys.update(1.5f);
    CHECK(sys.activeCount() == 1);

    fm::Vec3 pos, vel;
    float life, age;
    fm::Vec4 color;
    float size;
    CHECK(sys.getParticle(0, pos, vel, life, age, color, size));
    CHECK(near(age, 1.5f));

    // After 0.6s more (total 2.1s): dead.
    sys.update(0.6f);
    CHECK(sys.activeCount() == 0);
    CHECK(sys.freeCount() == 16);
    CHECK(sys.stats().diedThisFrame >= 1);

    // Particle should be inactive.
    CHECK(!sys.getParticle(0, pos, vel, life, age, color, size));
}

// ============================================================================
// Test: Time scale
// ============================================================================
static void test_time_scale() {
    std::printf("\n-- Time Scale --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 16;
    cfg.gravity = fm::Vec3(0, -10.0f, 0);
    cfg.timeScale = 2.0f;
    cfg.enableGravity = true;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.position = fm::Vec3(0, 10, 0);
    em.velocityMagnitude = 0.0f;
    int eid = sys.addEmitter(em);
    sys.spawnFromEmitter(eid, 0.5f);

    // Real dt = 1.0, timeScale = 2.0, so effective dt = 2.0.
    // Euler: v = 0 + (-10)*2 = -20, pos = 10 + (-20)*2 = -30.
    sys.update(1.0f);

    fm::Vec3 pos, vel;
    float life, age;
    fm::Vec4 color;
    float size;
    CHECK(sys.getParticle(0, pos, vel, life, age, color, size));
    CHECK(near(vel.y, -20.0f));
    CHECK(near(pos.y, -30.0f));
}

// ============================================================================
// Test: Emitter rate-based spawning
// ============================================================================
static void test_emit_rate() {
    std::printf("\n-- Emit Rate --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 1024;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.emitRate = 100.0f;  // 100 particles per second
    sys.addEmitter(em);

    // After 1s with rate 100: should spawn ~100 particles.
    sys.update(1.0f);
    CHECK(sys.activeCount() >= 99);
    CHECK(sys.activeCount() <= 101);

    // After 0.5s more: ~150 total.
    sys.update(0.5f);
    CHECK(sys.activeCount() >= 149);
    CHECK(sys.activeCount() <= 151);

    // Stats.
    CHECK(sys.stats().spawnedThisFrame >= 49);
    CHECK(sys.stats().spawnedThisFrame <= 51);
}

// ============================================================================
// Test: Multiple emitters
// ============================================================================
static void test_multiple_emitters() {
    std::printf("\n-- Multiple Emitters --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 1024;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em1;
    em1.position = fm::Vec3(0, 0, 0);
    em1.emitRate = 50.0f;
    int e1 = sys.addEmitter(em1);

    fm::GPUParticleEmitterConfig em2;
    em2.position = fm::Vec3(5, 0, 0);
    em2.emitRate = 30.0f;
    int e2 = sys.addEmitter(em2);

    CHECK(e1 == 0);
    CHECK(e2 == 1);
    CHECK(sys.stats().emitterCount == 2);

    sys.update(1.0f);
    // Total: ~80 particles.
    CHECK(sys.activeCount() >= 79);
    CHECK(sys.activeCount() <= 81);

    // Remove an emitter.
    sys.removeEmitter(0);
    CHECK(sys.stats().emitterCount == 1);

    sys.update(1.0f);
    // Only emitter 2 is active: ~30 more particles.
    CHECK(sys.activeCount() >= 108);
    CHECK(sys.activeCount() <= 111);
}

// ============================================================================
// Test: Pool exhaustion and free list
// ============================================================================
static void test_pool_exhaustion() {
    std::printf("\n-- Pool Exhaustion --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 10;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.emitRate = 1000.0f;
    sys.addEmitter(em);

    // Update should not exceed pool capacity.
    sys.update(1.0f);
    CHECK(sys.activeCount() == 10);
    CHECK(sys.freeCount() == 0);

    // Further updates should not spawn more.
    sys.update(1.0f);
    CHECK(sys.activeCount() == 10);

    // Reset should free all slots.
    sys.reset();
    CHECK(sys.activeCount() == 0);
    CHECK(sys.freeCount() == 10);

    // Can spawn again after reset.
    sys.update(1.0f);
    CHECK(sys.activeCount() == 10);
}

// ============================================================================
// Test: Disabled emitter
// ============================================================================
static void test_disabled_emitter() {
    std::printf("\n-- Disabled Emitter --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 64;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.emitRate = 100.0f;
    em.enabled = false;
    int eid = sys.addEmitter(em);

    sys.update(1.0f);
    CHECK(sys.activeCount() == 0);

    // Manual spawn should also fail.
    int idx = sys.spawnFromEmitter(eid, 0.5f);
    CHECK(idx == -1);
}

// ============================================================================
// Test: getParticle for inactive/out-of-range
// ============================================================================
static void test_get_particle() {
    std::printf("\n-- Get Particle --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 8;
    fm::GPUParticleSystem sys(cfg);

    fm::Vec3 pos, vel;
    float life, age;
    fm::Vec4 color;
    float size;

    // Out of range.
    CHECK(!sys.getParticle(-1, pos, vel, life, age, color, size));
    CHECK(!sys.getParticle(8, pos, vel, life, age, color, size));

    // Inactive (index 0 is inactive by default).
    CHECK(!sys.getParticle(0, pos, vel, life, age, color, size));

    // Spawn one and verify.
    fm::GPUParticleEmitterConfig em;
    em.position = fm::Vec3(3, 4, 5);
    em.velocityMagnitude = 1.0f;
    int eid = sys.addEmitter(em);
    int idx = sys.spawnFromEmitter(eid, 0.5f);
    CHECK(idx == 0);

    CHECK(sys.getParticle(0, pos, vel, life, age, color, size));
    CHECK(near(pos.x, 3.0f));
    CHECK(near(pos.y, 4.0f));
    CHECK(near(pos.z, 5.0f));
}

// ============================================================================
// Test: Stats tracking
// ============================================================================
static void test_stats() {
    std::printf("\n-- Stats --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 128;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = true;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.emitRate = 20.0f;
    em.lifetime = 1.0f;
    sys.addEmitter(em);

    sys.update(0.5f);
    int spawned1 = sys.stats().spawnedThisFrame;
    CHECK(spawned1 >= 9);
    CHECK(spawned1 <= 11);

    int active1 = sys.activeCount();
    CHECK(active1 > 0);

    // Let particles die.
    sys.update(2.0f);
    CHECK(sys.stats().diedThisFrame >= active1);
    CHECK(sys.activeCount() == 0);

    // Dispatch count.
    CHECK(sys.stats().dispatchCount >= 2);
    CHECK(sys.stats().emitterCount == 1);
    CHECK(sys.stats().simulationTime > 0.0f);

    // Reset stats.
    sys.resetStats();
    CHECK(sys.stats().spawnedThisFrame == 0);
    CHECK(sys.stats().diedThisFrame == 0);
    CHECK(sys.stats().dispatchCount == 0);
    CHECK(sys.stats().simulationTime == 0.0f);
}

// ============================================================================
// Test: Reset
// ============================================================================
static void test_reset() {
    std::printf("\n-- Reset --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 32;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.emitRate = 100.0f;
    sys.addEmitter(em);
    sys.update(1.0f);

    CHECK(sys.activeCount() > 0);

    sys.reset();
    CHECK(sys.activeCount() == 0);
    CHECK(sys.freeCount() == 32);

    // All SoA arrays should be zeroed.
    for (float v : sys.positions()) CHECK(v == 0.0f);
    for (float v : sys.velocities()) CHECK(v == 0.0f);
    for (float v : sys.lives()) CHECK(v == 0.0f);
    for (float v : sys.ages()) CHECK(v == 0.0f);
    for (float v : sys.colors()) CHECK(v == 0.0f);
    for (float v : sys.sizes()) CHECK(v == 0.0f);
    for (int v : sys.active()) CHECK(v == 0);
}

// ============================================================================
// Test: Config update
// ============================================================================
static void test_config_update() {
    std::printf("\n-- Config Update --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 64;
    cfg.gravity = fm::Vec3(0, -5, 0);
    fm::GPUParticleSystem sys(cfg);

    CHECK(sys.config().maxParticles == 64);
    CHECK(near(sys.config().gravity.y, -5.0f));

    fm::GPUParticleConfig newCfg = cfg;
    newCfg.maxParticles = 128;
    newCfg.gravity = fm::Vec3(0, -20, 0);
    sys.setConfig(newCfg);

    CHECK(sys.config().maxParticles == 128);
    CHECK(near(sys.config().gravity.y, -20.0f));

    // Note: changing maxParticles doesn't reallocate the pool;
    // the effective capacity remains what was set at construction.
}

// ============================================================================
// Test: Compute buffer descriptors
// ============================================================================
static void test_compute_buffers() {
    std::printf("\n-- Compute Buffers --\n");

    // GPUParticleSystem::makeComputeBuffers returns descriptors matching
    // the SoA layout. We test the count and sizes.
    // Since we don't have a real RHI device, we pass nullptr for buffers
    // and verify the function returns empty.
    auto buffers = fm::GPUParticleSystem::makeComputeBuffers(
        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 100);
    CHECK(buffers.empty());

    // The function is designed to be called with real RHI buffers;
    // with nullptrs it correctly returns an empty list.
}

// ============================================================================
// Test: Deterministic spawning (same seed = same particles)
// ============================================================================
static void test_deterministic_spawning() {
    std::printf("\n-- Deterministic Spawning --\n");

    auto makeSys = []() {
        fm::GPUParticleConfig cfg;
        cfg.maxParticles = 64;
        cfg.enableGravity = false;
        cfg.enableDrag = false;
        cfg.enableLifetime = false;
        fm::GPUParticleSystem sys(cfg);
        fm::GPUParticleEmitterConfig em;
        em.spawn = fm::GPUParticleEmitterConfig::Spawn::Box;
        em.boxHalfExtents = fm::Vec3(1.0f, 1.0f, 1.0f);
        em.emitRate = 100.0f;
        sys.addEmitter(em);
        return sys;
    };

    fm::GPUParticleSystem sys1 = makeSys();
    fm::GPUParticleSystem sys2 = makeSys();

    sys1.update(0.5f);
    sys2.update(0.5f);

    CHECK(sys1.activeCount() == sys2.activeCount());

    // Positions should match (same RNG seed, same sequence).
    bool allMatch = true;
    for (int i = 0; i < sys1.activeCount() && allMatch; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (!near(sys1.positions()[i * 3 + j],
                      sys2.positions()[i * 3 + j], 0.001f)) {
                allMatch = false;
            }
        }
    }
    CHECK(allMatch);
}

// ============================================================================
// Test: Full simulation cycle
// ============================================================================
static void test_full_cycle() {
    std::printf("\n-- Full Cycle --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 512;
    cfg.gravity = fm::Vec3(0, -9.81f, 0);
    cfg.drag = 0.01f;
    cfg.enableGravity = true;
    cfg.enableDrag = true;
    cfg.enableLifetime = true;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.position = fm::Vec3(0, 20, 0);
    em.initialVelocity = fm::Vec3(0, 1, 0);
    em.velocityMagnitude = 5.0f;
    em.lifetime = 3.0f;
    em.emitRate = 50.0f;
    em.color = fm::Vec4(1, 0.5, 0, 1);
    em.size = 0.2f;
    sys.addEmitter(em);

    // Run for 5 seconds in 0.1s steps.
    float totalTime = 0.0f;
    int peakActive = 0;
    while (totalTime < 5.0f) {
        sys.update(0.1f);
        totalTime += 0.1f;
        if (sys.activeCount() > peakActive)
            peakActive = sys.activeCount();
    }

    // Emitter ran for 5s at 50/s = 250 spawns, but particles with 3s
    // lifetime die after 3s. Peak should be around 150.
    CHECK(peakActive >= 100);
    CHECK(peakActive <= 200);

    // Simulation time should be ~5.
    CHECK(near(sys.stats().simulationTime, 5.0f, 0.1f));

    // Dispatch count should be ~50.
    CHECK(sys.stats().dispatchCount >= 49);
    CHECK(sys.stats().dispatchCount <= 51);
}

// ============================================================================
// Test: Color and size from emitter
// ============================================================================
static void test_color_size() {
    std::printf("\n-- Color & Size --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 16;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.color = fm::Vec4(0.2, 0.4, 0.6, 0.8);
    em.size = 0.5f;
    em.sizeJitter = 0.0f;  // no jitter for deterministic test
    int eid = sys.addEmitter(em);

    int idx = sys.spawnFromEmitter(eid, 0.5f);
    CHECK(idx == 0);

    fm::Vec3 pos, vel;
    float life, age;
    fm::Vec4 color;
    float size;
    CHECK(sys.getParticle(0, pos, vel, life, age, color, size));
    CHECK(near(color.x, 0.2f));
    CHECK(near(color.y, 0.4f));
    CHECK(near(color.z, 0.6f));
    CHECK(near(color.w, 0.8f));
    CHECK(near(size, 0.5f));
}

// ============================================================================
// Test: Lifetime jitter
// ============================================================================
static void test_lifetime_jitter() {
    std::printf("\n-- Lifetime Jitter --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 16;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.lifetime = 2.0f;
    em.lifetimeJitter = 0.2f;
    int eid = sys.addEmitter(em);

    // Spawn several and check lifetimes are within [1.6, 2.0] range.
    for (int i = 0; i < 10; ++i) {
        float rng = static_cast<float>(i) / 10.0f;
        int idx = sys.spawnFromEmitter(eid, rng);
        CHECK(idx >= 0);

        fm::Vec3 pos, vel;
        float life, age;
        fm::Vec4 color;
        float size;
        sys.getParticle(idx, pos, vel, life, age, color, size);
        CHECK(life >= 2.0f);
        CHECK(life <= 2.4f);
    }
}

// ============================================================================
// Test: Velocity jitter
// ============================================================================
static void test_velocity_jitter() {
    std::printf("\n-- Velocity Jitter --\n");

    fm::GPUParticleConfig cfg;
    cfg.maxParticles = 16;
    cfg.enableGravity = false;
    cfg.enableDrag = false;
    cfg.enableLifetime = false;
    fm::GPUParticleSystem sys(cfg);

    fm::GPUParticleEmitterConfig em;
    em.spawn = fm::GPUParticleEmitterConfig::Spawn::Point;
    em.initialVelocity = fm::Vec3(0, 1, 0);
    em.velocityMagnitude = 10.0f;
    em.velocityJitter = 0.1f;
    int eid = sys.addEmitter(em);

    // Spawn several and check velocity magnitudes are within [9, 11].
    for (int i = 0; i < 10; ++i) {
        float rng = static_cast<float>(i) / 10.0f;
        int idx = sys.spawnFromEmitter(eid, rng);
        CHECK(idx >= 0);

        fm::Vec3 pos, vel;
        float life, age;
        fm::Vec4 color;
        float size;
        sys.getParticle(idx, pos, vel, life, age, color, size);
        float mag = std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
        CHECK(mag >= 9.0f);
        CHECK(mag <= 11.0f);
    }
}

// ============================================================================
// Main
// ============================================================================
int main() {
    std::printf("=== Step 28p: GPU Compute Particle System ===\n");

    test_config();
    test_emitter_config();
    test_system_creation();
    test_spawn_point();
    test_spawn_box();
    test_spawn_sphere();
    test_spawn_cone();
    test_physics_gravity();
    test_physics_drag();
    test_lifetime_death();
    test_time_scale();
    test_emit_rate();
    test_multiple_emitters();
    test_pool_exhaustion();
    test_disabled_emitter();
    test_get_particle();
    test_stats();
    test_reset();
    test_config_update();
    test_compute_buffers();
    test_deterministic_spawning();
    test_full_cycle();
    test_color_size();
    test_lifetime_jitter();
    test_velocity_jitter();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
