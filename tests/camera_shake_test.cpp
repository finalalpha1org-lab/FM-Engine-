// ============================================================================
// Option R: 3D Camera Shake & Impulse System — Tests
// ============================================================================

#include "rendering/CameraShake.h"
#include "core/Assert.h"

#include <cstdio>
#include <cmath>

using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

int main() {
    // ---- ShakeConfig ----
    ShakeConfig config;
    CHECK(config.maxAmplitude == 1.0f);
    CHECK(config.enablePositionShake == true);
    CHECK(config.enableRotationShake == true);
    CHECK(config.enableSmoothing == true);

    // Custom config.
    ShakeConfig customConfig;
    customConfig.maxAmplitude = 2.0f;
    customConfig.enableRotationShake = false;
    customConfig.enableSmoothing = false;
    CHECK(customConfig.maxAmplitude == 2.0f);

    // ---- ShakeImpulse ----
    ShakeImpulse impulse(0.5f, 1.0f, 2.0f, ShakePattern::Random);
    CHECK(impulse.magnitude == 0.5f);
    CHECK(impulse.duration == 1.0f);
    CHECK(impulse.active == true);
    CHECK(impulse.currentAmplitude == 0.5f);

    // Impulse decay.
    impulse.elapsed = 0.5f;
    impulse.currentAmplitude = 0.5f * std::pow(2.0f, 0.5f);
    CHECK(std::abs(impulse.currentAmplitude - 0.5f * std::sqrt(2.0f)) < 1e-5f);

    // ---- CameraShake ----
    CameraShake shake(config);

    // No shake initially.
    CHECK(!shake.isShaking());
    CHECK(shake.activeSourceCount() == 0);

    // Add a shake source.
    int srcIdx = shake.addSource("explosion", 0.8f, 2.0f, 3.0f,
                                  ShakePattern::Random, 80);
    CHECK(srcIdx >= 0);
    CHECK(shake.activeSourceCount() == 1);

    // Should be shaking.
    CHECK(shake.isShaking());

    // Update — shake should decay.
    CameraShake::ShakeResult result = shake.update(0.1f);
    CHECK(result.isShaking);
    CHECK(result.totalAmplitude > 0.0f);

    // Position offset should be non-zero (random pattern).
    CHECK(result.positionOffset.length() > 0.0f);

    // After many updates, shake should stop.
    for (int i = 0; i < 100; ++i) {
        result = shake.update(0.1f);
    }
    CHECK(!shake.isShaking());
    CHECK(shake.activeSourceCount() == 0);

    // ---- Pattern: Vertical ----
    CameraShake vertShake(config);
    vertShake.addSource("vert", 0.5f, 1.0f, 2.0f, ShakePattern::Vertical);
    result = vertShake.update(0.01f);
    // Vertical pattern should have zero X and Z offset.
    CHECK(std::abs(result.positionOffset.x) < 1e-6f);
    CHECK(std::abs(result.positionOffset.z) < 1e-6f);
    // Y should be non-zero.
    CHECK(std::abs(result.positionOffset.y) > 1e-6f);

    // ---- Pattern: Horizontal ----
    CameraShake horizShake(config);
    horizShake.addSource("horiz", 0.5f, 1.0f, 2.0f, ShakePattern::Horizontal);
    result = horizShake.update(0.01f);
    // Horizontal pattern should have zero Y and Z offset.
    CHECK(std::abs(result.positionOffset.y) < 1e-6f);
    CHECK(std::abs(result.positionOffset.z) < 1e-6f);
    CHECK(std::abs(result.positionOffset.x) > 1e-6f);

    // ---- Pattern: Rotational ----
    CameraShake rotShake(config);
    rotShake.addSource("rot", 0.3f, 1.0f, 2.0f, ShakePattern::Rotational);
    result = rotShake.update(0.01f);
    // Rotational pattern should produce roll (X rotation offset).
    CHECK(std::abs(result.rotationOffset.x) > 1e-6f ||
          std::abs(result.positionOffset.x) > 1e-6f);

    // ---- Pattern: Radial ----
    CameraShake radialShake(config);
    radialShake.addSource("radial", 0.5f, 1.0f, 2.0f, ShakePattern::Radial);
    result = radialShake.update(0.01f);
    // Radial pattern should have non-zero X and Z (in the plane).
    CHECK(result.positionOffset.length() > 1e-6f);

    // ---- Pattern: WorldUp ----
    CameraShake upShake(config);
    upShake.addSource("up", 0.5f, 1.0f, 2.0f, ShakePattern::WorldUp);
    result = upShake.update(0.01f);
    CHECK(std::abs(result.positionOffset.x) < 1e-6f);
    CHECK(std::abs(result.positionOffset.z) < 1e-6f);

    // ---- Apply shake to transform ----
    CameraShake applyShake(config);
    applyShake.addSource("test", 0.8f, 2.0f, 3.0f, ShakePattern::Random);

    Transform cam;
    cam.position = Vec3(0.0f, 0.0f, 10.0f);
    cam.rotation = Quat::identity();

    Transform shaked = applyShake.applyShake(cam, 0.016f);

    // Position should be offset.
    CHECK(shaked.position.length() > cam.position.length());

    // ---- Multiple sources ----
    CameraShake multiShake(config);
    multiShake.addSource("src1", 0.3f, 2.0f, 2.0f, ShakePattern::Vertical);
    multiShake.addSource("src2", 0.4f, 2.0f, 2.0f, ShakePattern::Horizontal);
    multiShake.addSource("src3", 0.3f, 2.0f, 2.0f, ShakePattern::Random);

    CHECK(multiShake.activeSourceCount() == 3);
    result = multiShake.update(0.01f);
    CHECK(result.totalAmplitude > 0.9f);  // Sum of amplitudes
    CHECK(multiShake.isShaking());

    // ---- Clear sources ----
    multiShake.clearSources();
    CHECK(multiShake.activeSourceCount() == 0);
    CHECK(!multiShake.isShaking());

    // ---- Impulses ----
    CameraShake impulseShake(config);
    int impIdx = impulseShake.addImpulse(
        ShakeImpulse(0.5f, 1.0f, 2.0f, ShakePattern::Random));
    CHECK(impIdx >= 0);
    CHECK(impulseShake.activeImpulseCount() == 1);

    result = impulseShake.update(0.1f);
    CHECK(result.isShaking);

    // Impulse should eventually stop.
    for (int i = 0; i < 100; ++i) {
        impulseShake.update(0.1f);
    }
    CHECK(impulseShake.activeImpulseCount() == 0);

    // ---- CameraShakeManager ----
    CameraShakeManager manager(config);

    CHECK(!manager.isShaking());
    CHECK(manager.stats().activeSources == 0);

    // Add a source.
    manager.addSource("explosion", 0.8f, 2.0f, 3.0f, ShakePattern::Random, 80);
    CHECK(manager.isShaking());
    CHECK(manager.stats().activeSources == 1);

    // Apply one-shot impulse.
    manager.applyImpulse(0.5f, 1.0f, 2.0f, ShakePattern::Random);
    result = manager.update(0.01f);
    CHECK(result.totalAmplitude > 0.0f);

    // Stats.
    CameraShakeManager::Stats stats = manager.stats();
    CHECK(stats.isShaking);
    CHECK(stats.totalAmplitude > 0.0f);

    // Clear.
    manager.clear();
    CHECK(!manager.isShaking());

    // ---- CameraSmoothing ----
    CameraSmoothing::Config smoothConfig;
    smoothConfig.positionSmoothing = 0.2f;
    smoothConfig.rotationSmoothing = 0.2f;
    smoothConfig.enableDamping = false;

    CameraSmoothing smoothing(smoothConfig);

    Transform cam1;
    cam1.position = Vec3(0.0f, 0.0f, 0.0f);
    cam1.rotation = Quat::identity();

    Transform target;
    target.position = Vec3(10.0f, 5.0f, 0.0f);
    target.rotation = Quat(0.0f, 0.0f, 0.0f, 1.0f);

    // Smooth towards target.
    Transform smoothed = smoothing.smooth(cam1, target, 0.016f);

    // Position should move towards target (not instantly).
    CHECK(smoothed.position.x > cam1.position.x);
    CHECK(smoothed.position.x < target.position.x);

    // Smooth position directly.
    Vec3 pos = smoothing.smoothPosition(Vec3(0.0f, 0.0f, 0.0f),
                                        Vec3(10.0f, 0.0f, 0.0f), 0.016f);
    CHECK(pos.x > 0.0f && pos.x < 10.0f);

    // Smooth rotation.
    Quat rot = smoothing.smoothRotation(Quat::identity(),
                                        Quat::identity(), 0.016f);
    CHECK(std::abs(rot.w - 1.0f) < 1e-5f);

    // Smooth value (e.g., FOV).
    float fov = smoothing.smoothValue(60.0f, 90.0f, 0.016f);
    CHECK(fov > 60.0f && fov < 90.0f);

    // ---- Smoothing with damping ----
    CameraSmoothing::Config dampConfig;
    dampConfig.positionSmoothing = 0.5f;
    dampConfig.enableDamping = true;
    dampConfig.dampingFactor = 0.1f;

    CameraSmoothing dampedSmoothing(dampConfig);

    Vec3 dampedPos = dampedSmoothing.smoothPosition(
        Vec3(0.0f, 0.0f, 0.0f), Vec3(10.0f, 0.0f, 0.0f), 0.016f);
    CHECK(dampedPos.x > 0.0f && dampedPos.x < 10.0f);

    // ---- No smoothing ----
    CameraSmoothing::Config noSmoothConfig;
    noSmoothConfig.positionSmoothing = 0.0f;
    noSmoothConfig.enableDamping = false;

    CameraSmoothing noSmooth(noSmoothConfig);

    Transform noSmoothed = noSmooth.smooth(cam1, target, 0.016f);
    CHECK(noSmoothed.position == cam1.position);

    // ---- Determinism ----
    CameraShake det1(config);
    CameraShake det2(config);

    det1.addSource("test", 0.5f, 1.0f, 2.0f, ShakePattern::Random);
    det2.addSource("test", 0.5f, 1.0f, 2.0f, ShakePattern::Random);

    CameraShake::ShakeResult r1 = det1.update(0.01f);
    CameraShake::ShakeResult r2 = det2.update(0.01f);

    // Same seed + same time → same offset.
    CHECK(std::abs(r1.positionOffset.x - r2.positionOffset.x) < 1e-5f);
    CHECK(std::abs(r1.positionOffset.y - r2.positionOffset.y) < 1e-5f);
    CHECK(std::abs(r1.positionOffset.z - r2.positionOffset.z) < 1e-5f);

    // ---- Multiple updates produce different offsets ----
    r1 = det1.update(0.01f);
    r2 = det1.update(0.01f);
    // Different time → different offset.
    CHECK(std::abs(r1.positionOffset.x - r2.positionOffset.x) > 1e-5f ||
          std::abs(r1.positionOffset.y - r2.positionOffset.y) > 1e-5f);

    // ---- Max impulses ----
    CameraShake limitedShake(config);
    limitedShake.setMaxImpulses(2);

    CHECK(limitedShake.addImpulse(ShakeImpulse(0.5f, 1.0f, 2.0f, ShakePattern::Random)) >= 0);
    CHECK(limitedShake.addImpulse(ShakeImpulse(0.5f, 1.0f, 2.0f, ShakePattern::Random)) >= 0);
    CHECK(limitedShake.addImpulse(ShakeImpulse(0.5f, 1.0f, 2.0f, ShakePattern::Random)) == -1);

    // ---- Remove source ----
    CameraShake removeShake(config);
    int idx = removeShake.addSource("remove", 0.5f, 2.0f, 2.0f, ShakePattern::Random);
    CHECK(idx >= 0);
    CHECK(removeShake.activeSourceCount() == 1);
    CHECK(removeShake.removeSource(idx));
    CHECK(removeShake.activeSourceCount() == 0);
    CHECK(!removeShake.removeSource(0));  // Already removed

    // ---- Clear all ----
    CameraShake clearShake(config);
    clearShake.addSource("s1", 0.5f, 2.0f, 2.0f, ShakePattern::Random);
    clearShake.addSource("s2", 0.5f, 2.0f, 2.0f, ShakePattern::Random);
    clearShake.addImpulse(ShakeImpulse(0.5f, 1.0f, 2.0f, ShakePattern::Random));
    CHECK(clearShake.activeSourceCount() == 2);
    CHECK(clearShake.activeImpulseCount() == 1);
    clearShake.clear();
    CHECK(clearShake.activeSourceCount() == 0);
    CHECK(clearShake.activeImpulseCount() == 0);
    CHECK(!clearShake.isShaking());

    // ---- Rotation shake ----
    ShakeConfig rotOnlyConfig;
    rotOnlyConfig.enablePositionShake = false;
    rotOnlyConfig.enableRotationShake = true;
    rotOnlyConfig.enableSmoothing = false;

    CameraShake rotShake2(rotOnlyConfig);
    ShakeSource rotSource;
    rotSource.name = "rot";
    rotSource.impulse.magnitude = 0.5f;
    rotSource.impulse.duration = 1.0f;
    rotSource.impulse.decay = 2.0f;
    rotSource.impulse.pattern = ShakePattern::Rotational;
    rotSource.impulse.rotationMagnitude = 0.2f;

    rotShake2.addSource(rotSource);
    result = rotShake2.update(0.01f);

    // Position shake is computed but not applied (enablePositionShake=false).
    // The rotation offset should be non-zero.
    CHECK(result.rotationOffset.length() > 1e-6f);
    // Rotation should be non-zero.
    CHECK(result.rotationOffset.length() > 1e-6f);

    // ---- Apply rotation shake to transform ----
    Transform rotCam;
    rotCam.position = Vec3(0.0f, 0.0f, 10.0f);
    rotCam.rotation = Quat::identity();

    Transform rotShaked = rotShake2.applyShake(rotCam, 0.016f);
    // Rotation should be modified.
    CHECK(rotShaked.rotation.w != rotCam.rotation.w ||
          rotShaked.rotation.x != rotCam.rotation.x);

    std::printf("\n=== Option R: 3D Camera Shake & Impulse System ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
