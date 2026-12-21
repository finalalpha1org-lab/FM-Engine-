// ============================================================================
// Option L: GPU Compute Particle Pipeline — Tests
// ============================================================================

#include "rendering/ComputeParticlePipeline.h"
#include "core/Assert.h"

#include <cstdio>
using namespace fm;
#include <cmath>

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

int main() {
    // ---- ParticleInstancing ----
    ParticleInstancing inst(10);
    CHECK(inst.capacity() == 10);

    Vec3 pos(1.0f, 2.0f, 3.0f);
    Vec4 color(0.5f, 0.5f, 0.5f, 1.0f);
    CHECK(inst.packInstance(0, pos, color, 0.2f, 0.0f) == true);
    CHECK(inst.packInstance(1, pos, color, 0.2f, 0.0f) == true);
    CHECK(inst.instanceCount() == 0);  // Must manually set count.

    // Verify packed data.
    const auto& buf = inst.instanceBuffer();
    // Translation at offset 10-12.
    CHECK(buf[10] == 1.0f);
    CHECK(buf[11] == 2.0f);
    CHECK(buf[12] == 3.0f);
    // Color at offset 13-16.
    CHECK(buf[13] == 0.5f);
    CHECK(buf[14] == 0.5f);
    CHECK(buf[15] == 0.5f);
    CHECK(buf[16] == 1.0f);
    // Size at offset 17.
    CHECK(buf[17] == 0.2f);

    // Rotated instance.
    Vec3 pos2(0.0f, 1.0f, 0.0f);
    Vec4 color2(1.0f, 0.0f, 0.0f, 1.0f);
    inst.packInstanceRotated(2, pos2, color2, 0.3f, 0.0f);
    const auto& buf2 = inst.instanceBuffer();
    std::size_t base = 2 * 18;
    // At rotation 0, basis is identity.
    CHECK(buf2[base + 10] == 0.0f);
    CHECK(buf2[base + 11] == 1.0f);
    CHECK(buf2[base + 12] == 0.0f);
    CHECK(buf2[base + 13] == 1.0f);  // Red.
    CHECK(buf2[base + 14] == 0.0f);
    CHECK(buf2[base + 15] == 0.0f);
    CHECK(buf2[base + 16] == 1.0f);
    CHECK(buf2[base + 17] == 0.3f);

    // Rotation 90 degrees (PI/2).
    inst.packInstanceRotated(3, pos2, color2, 0.3f, 0.5f * static_cast<float>(M_PI));
    const auto& buf3 = inst.instanceBuffer();
    base = 3 * 18;
    // After 90° rotation around Y: right = (cos90, 0, sin90) = (0, 0, 1).
    CHECK(std::abs(buf3[base + 0] - 0.0f) < 1e-5f);
    CHECK(std::abs(buf3[base + 2] - 1.0f) < 1e-5f);
    // forward = (-sin90, 0, cos90) = (-1, 0, 0).
    CHECK(std::abs(buf3[base + 7] - (-1.0f)) < 1e-5f);
    CHECK(std::abs(buf3[base + 9] - 0.0f) < 1e-5f);

    // Clear.
    inst.clear();
    CHECK(inst.instanceCount() == 0);

    // ---- ParticleGPUSorter ----
    // Basic sort.
    std::vector<float> keys = {5.0f, 1.0f, 3.0f, 2.0f, 4.0f};
    std::vector<int> indices;
    ParticleGPUSorter::sort(keys, indices, 5, false);  // Ascending.
    CHECK(keys[0] == 1.0f);
    CHECK(keys[1] == 2.0f);
    CHECK(keys[2] == 3.0f);
    CHECK(keys[3] == 4.0f);
    CHECK(keys[4] == 5.0f);
    // Indices should track the original positions.
    CHECK(indices[0] == 1);
    CHECK(indices[1] == 3);
    CHECK(indices[2] == 2);
    CHECK(indices[3] == 4);
    CHECK(indices[4] == 0);

    // Descending sort.
    keys = {5.0f, 1.0f, 3.0f, 2.0f, 4.0f};
    ParticleGPUSorter::sort(keys, indices, 5, true);  // Descending.
    CHECK(keys[0] == 5.0f);
    CHECK(keys[1] == 4.0f);
    CHECK(keys[2] == 3.0f);
    CHECK(keys[3] == 2.0f);
    CHECK(keys[4] == 1.0f);

    // Depth computation.
    Vec3 camPos(0.0f, 0.0f, 10.0f);
    Vec3 camForward(0.0f, 0.0f, -1.0f);
    Vec3 p1(0.0f, 0.0f, 5.0f);   // Depth = (5-10)*(-1) = 5.
    Vec3 p2(0.0f, 0.0f, 0.0f);   // Depth = (0-10)*(-1) = 10.
    float d1 = ParticleGPUSorter::computeDepth(camPos, p1, camForward);
    float d2 = ParticleGPUSorter::computeDepth(camPos, p2, camForward);
    CHECK(std::abs(d1 - 5.0f) < 1e-5f);
    CHECK(std::abs(d2 - 10.0f) < 1e-5f);

    // Sort by depth.
    std::vector<float> positions = {
        0.0f, 0.0f, 5.0f,   // particle 0: depth 5.
        0.0f, 0.0f, 0.0f,   // particle 1: depth 10.
        0.0f, 0.0f, 8.0f,   // particle 2: depth 2.
    };
    std::vector<float> sortKeys(3);
    std::vector<int> sortIndices(3);
    int sorted = ParticleGPUSorter::sortByDepth(positions, sortKeys, sortIndices,
                                                camPos, camForward, 3, true);
    CHECK(sorted == 3);
    // Back-to-front (ascending=true): depth 10, 5, 2.
    CHECK(std::abs(sortKeys[0] - 10.0f) < 1e-5f);
    CHECK(std::abs(sortKeys[1] - 5.0f) < 1e-5f);
    CHECK(std::abs(sortKeys[2] - 2.0f) < 1e-5f);
    CHECK(sortIndices[0] == 1);
    CHECK(sortIndices[1] == 0);
    CHECK(sortIndices[2] == 2);

    // ---- ComputeParticleSystem ----
    ComputeParticleConfig cfg;
    cfg.maxParticles = 100;
    cfg.enableGravity = true;
    cfg.enableDrag = true;
    cfg.enableSorting = true;
    cfg.enableInstancing = true;
    cfg.enableBounce = true;
    cfg.bounceRestitution = 0.5f;

    ComputeParticleSystem system(cfg);
    CHECK(system.maxParticles() == 100);
    CHECK(system.activeCount() == 0);
    CHECK(system.freeCount() == 100);

    // Add a point emitter.
    ComputeEmitterConfig emitter;
    emitter.spawn = ComputeEmitterConfig::Spawn::Point;
    emitter.position = Vec3(0.0f, 10.0f, 0.0f);
    emitter.initialVelocity = Vec3(0.0f, -2.0f, 0.0f);
    emitter.velocityMagnitude = 2.0f;
    emitter.lifetime = 5.0f;
    emitter.emitRate = 200.0f;
    emitter.colorStart = Vec4(1.0f, 0.5f, 0.2f, 1.0f);
    emitter.sizeStart = 0.1f;

    int emitterIdx = system.addEmitter(emitter);
    CHECK(emitterIdx == 0);
    CHECK(system.stats().emitterCount == 1);

    // Update for 1 second — should spawn ~200 particles (capped at 100).
    system.update(1.0f, Vec3(0.0f, 5.0f, 10.0f), Vec3(0.0f, 0.0f, -1.0f));
    CHECK(system.activeCount() > 0);
    CHECK(system.activeCount() <= 100);
    CHECK(system.stats().spawnedThisFrame > 0);

    // Check particle data.
    Vec3 ppos, pvel;
    Vec4 pcolor;
    float psize, plife, page;
    bool ok = system.getParticle(0, ppos, pvel, pcolor, psize, plife, page);
    // Particle 0 may or may not be active, but at least some are.
    if (ok) {
        CHECK(ppos.y <= 10.0f);  // Fell from y=10.
        CHECK(pcolor.x == 1.0f);  // Red.
    }

    // ---- Gravity effect: particles should fall ----
    ComputeParticleConfig cfg2;
    cfg2.maxParticles = 10;
    cfg2.enableGravity = true;
    cfg2.enableDrag = false;
    cfg2.enableSorting = false;
    cfg2.enableInstancing = false;
    cfg2.enableBounce = true;
    cfg2.bounceRestitution = 0.5f;

    ComputeParticleSystem sys2(cfg2);
    ComputeEmitterConfig em2;
    em2.spawn = ComputeEmitterConfig::Spawn::Point;
    em2.position = Vec3(0.0f, 20.0f, 0.0f);
    em2.initialVelocity = Vec3(0.0f, 0.0f, 0.0f);
    em2.velocityMagnitude = 0.0f;
    em2.lifetime = 10.0f;
    em2.emitRate = 10.0f;
    sys2.addEmitter(em2);

    sys2.update(1.0f);
    float yAfter1 = 0.0f;
    for (int i = 0; i < sys2.maxParticles(); ++i) {
        if (sys2.active()[i]) {
            std::size_t base = static_cast<std::size_t>(i) * 3;
            yAfter1 = sys2.positions()[base + 1];
            break;
        }
    }
    // Semi-implicit Euler: v1 = -9.81, y1 = 20 + (-9.81)*1 = 10.19.
    CHECK(std::abs(yAfter1 - 10.19f) < 0.5f);

    // After another 1s: v2 = -19.62, y2 = 10.19 - 19.62 = -9.43 -> bounce to 0.
    sys2.update(1.0f);
    float yAfter2 = 0.0f;
    for (int i = 0; i < sys2.maxParticles(); ++i) {
        if (sys2.active()[i]) {
            std::size_t base = static_cast<std::size_t>(i) * 3;
            yAfter2 = sys2.positions()[base + 1];
            break;
        }
    }
    CHECK(yAfter2 >= 0.0f);  // Bounced, never below ground.

    // ---- Bounce ----
    ComputeParticleConfig cfg3;
    cfg3.maxParticles = 10;
    cfg3.enableGravity = true;
    cfg3.enableDrag = false;
    cfg3.enableSorting = false;
    cfg3.enableInstancing = false;
    cfg3.enableBounce = true;
    cfg3.bounceRestitution = 0.5f;

    ComputeParticleSystem sys3(cfg3);
    ComputeEmitterConfig em3;
    em3.spawn = ComputeEmitterConfig::Spawn::Point;
    em3.position = Vec3(0.0f, 10.0f, 0.0f);
    em3.initialVelocity = Vec3(0.0f, 0.0f, 0.0f);
    em3.velocityMagnitude = 0.0f;
    em3.lifetime = 30.0f;
    em3.emitRate = 10.0f;
    sys3.addEmitter(em3);

    // Run until particle bounces.
    for (int frame = 0; frame < 20; ++frame) {
        sys3.update(0.5f);
    }
    // After bouncing, particle y should be >= 0.
    bool foundActive = false;
    for (int i = 0; i < sys3.maxParticles(); ++i) {
        if (sys3.active()[i]) {
            foundActive = true;
            std::size_t base = static_cast<std::size_t>(i) * 3;
            float y = sys3.positions()[base + 1];
            CHECK(y >= -0.01f);  // Never below ground.
            break;
        }
    }
    CHECK(foundActive);

    // ---- Lifetime and death ----
    ComputeParticleConfig cfg4;
    cfg4.maxParticles = 10;
    cfg4.enableGravity = false;
    cfg4.enableDrag = false;
    cfg4.enableSorting = false;
    cfg4.enableInstancing = false;

    ComputeParticleSystem sys4(cfg4);
    ComputeEmitterConfig em4;
    em4.spawn = ComputeEmitterConfig::Spawn::Point;
    em4.position = Vec3(0.0f, 0.0f, 0.0f);
    em4.initialVelocity = Vec3(0.0f, 0.0f, 0.0f);
    em4.velocityMagnitude = 0.0f;
    em4.lifetime = 2.0f;
    em4.emitRate = 5.0f;
    sys4.addEmitter(em4);

    sys4.update(1.0f);
    CHECK(sys4.activeCount() > 0);
    sys4.update(1.0f);  // Total 2s — particles emitted at t=0 should die.
    CHECK(sys4.stats().diedThisFrame > 0);

    // ---- Reset ----
    sys4.reset();
    CHECK(sys4.activeCount() == 0);
    CHECK(sys4.freeCount() == 10);

    // ---- Sorting and instancing ----
    ComputeParticleConfig cfg5;
    cfg5.maxParticles = 100;
    cfg5.enableGravity = false;
    cfg5.enableDrag = false;
    cfg5.enableSorting = true;
    cfg5.enableInstancing = true;

    ComputeParticleSystem sys5(cfg5);
    ComputeEmitterConfig em5;
    em5.spawn = ComputeEmitterConfig::Spawn::Point;
    em5.position = Vec3(0.0f, 0.0f, 0.0f);
    em5.initialVelocity = Vec3(0.0f, 0.0f, 0.0f);
    em5.velocityMagnitude = 0.0f;
    em5.lifetime = 10.0f;
    em5.emitRate = 100.0f;
    sys5.addEmitter(em5);

    sys5.update(1.0f, Vec3(0.0f, 5.0f, 10.0f), Vec3(0.0f, 0.0f, -1.0f));
    CHECK(sys5.stats().sortCount > 0);
    CHECK(sys5.stats().instanceCount > 0);

    // ---- Emitter removal ----
    sys5.removeEmitter(0);
    CHECK(sys5.stats().emitterCount == 0);
    sys5.clearEmitters();
    CHECK(sys5.stats().emitterCount == 0);

    std::printf("\n=== Option L: GPU Compute Particle Pipeline ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
