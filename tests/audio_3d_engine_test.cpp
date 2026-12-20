// audio_3d_engine_test.cpp — Tests for Step 28g:
// Audio 3D Spatialization System (standalone spatializer).
// Tests: attenuation models, pan, doppler (with listener velocity),
// cone attenuation, occlusion zones, reverb zones, HRTF, smoothing,
// LOD/priority, source management.

#include "audio/Audio3D.h"

#include <cmath>
#include <cstdio>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(v1, v2, eps) \
    do { \
        float _va = (v1), _vb = (v2); \
        if (std::fabs(_va - _vb) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #v1, #v2, _va, _vb, __LINE__); } \
    } while (0)

int main() {
    std::printf("=== Step 28g: Audio 3D Spatialization ===\n");

    // ===== Default construction & config =====
    std::printf("\n-- Construction & Config --\n");
    {
        fm::Audio3DSpatializer sp;
        CHECK_NEAR(sp.config().defaultMinDistance, 1.0f, 0.001f);
        CHECK_NEAR(sp.config().defaultMaxDistance, 100.0f, 0.001f);
        CHECK(sp.config().enableHRTF == false);
        CHECK(sp.config().enableSmoothing == true);
        CHECK(sp.config().maxProcessedSources == 64);
        CHECK_NEAR(sp.config().speedOfSound, 343.0f, 0.001f);

        // Listener defaults
        CHECK_NEAR(sp.listener().position.x, 0.0f, 0.001f);
        CHECK_NEAR(sp.listener().forward.z, 1.0f, 0.001f);
        CHECK_NEAR(sp.listener().up.y, 1.0f, 0.001f);
    }

    // ===== Config override =====
    std::printf("\n-- Config Override --\n");
    {
        fm::SpatializationConfig cfg;
        cfg.defaultModel = fm::AttenuationModel::Exponential;
        cfg.defaultMinDistance = 2.0f;
        cfg.defaultMaxDistance = 50.0f;
        cfg.enableHRTF = true;
        cfg.maxProcessedSources = 10;

        fm::Audio3DSpatializer sp(cfg);
        CHECK(sp.config().defaultModel == fm::AttenuationModel::Exponential);
        CHECK_NEAR(sp.config().defaultMinDistance, 2.0f, 0.001f);
        CHECK_NEAR(sp.config().defaultMaxDistance, 50.0f, 0.001f);
        CHECK(sp.config().enableHRTF == true);
        CHECK(sp.config().maxProcessedSources == 10);
    }

    // ===== Listener orientation =====
    std::printf("\n-- Listener Orientation --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.setOrientation(fm::Vec3(1, 0, 0), fm::Vec3(0, 0, 1));
        sp.setListener(listener);

        // forward is (1,0,0), up is (0,0,1)
        CHECK_NEAR(sp.listener().forward.x, 1.0f, 0.001f);
        CHECK_NEAR(sp.listener().up.z, 1.0f, 0.001f);

        // right = up x forward = (0,0,1) x (1,0,0) = (0,1,0)
        fm::Vec3 right = sp.listener().right();
        CHECK_NEAR(right.x, 0.0f, 0.001f);
        CHECK_NEAR(right.y, 1.0f, 0.001f);
        CHECK_NEAR(right.z, 0.0f, 0.001f);
    }

    // ===== Attenuation models =====
    std::printf("\n-- Attenuation Models --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        // At listener position -> 1.0
        CHECK_NEAR(sp.attenuation(fm::Vec3(0, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Linear, 1.0f),
                   1.0f, 0.001f);

        // At min distance -> 1.0
        CHECK_NEAR(sp.attenuation(fm::Vec3(1, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Linear, 1.0f),
                   1.0f, 0.001f);

        // At max distance -> 0.0
        CHECK_NEAR(sp.attenuation(fm::Vec3(10, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Linear, 1.0f),
                   0.0f, 0.001f);

        // Midway (5 units) -> 0.5 for linear with range 1..10
        // 1 - (5-1)/(10-1) = 1 - 4/9 = 5/9 ≈ 0.5556
        CHECK_NEAR(sp.attenuation(fm::Vec3(5, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Linear, 1.0f),
                   0.5556f, 0.01f);

        // Beyond max -> 0.0
        CHECK_NEAR(sp.attenuation(fm::Vec3(20, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Linear, 1.0f),
                   0.0f, 0.001f);

        // Inverse: 1/(1+k*d), k = rolloff/maxDist = 1/10 = 0.1
        // At d=10: 1/(1+1) = 0.5
        CHECK_NEAR(sp.attenuation(fm::Vec3(10, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Inverse, 1.0f),
                   0.5f, 0.001f);

        // At d=5: 1/(1+0.5) = 1/1.5 = 0.6667
        CHECK_NEAR(sp.attenuation(fm::Vec3(5, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Inverse, 1.0f),
                   0.6667f, 0.01f);

        // Exponential: exp(-k*d), k = 1/10 = 0.1
        // At d=10: exp(-1) ≈ 0.3679
        CHECK_NEAR(sp.attenuation(fm::Vec3(10, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Exponential, 1.0f),
                   0.3679f, 0.01f);

        // At d=5: exp(-0.5) ≈ 0.6065
        CHECK_NEAR(sp.attenuation(fm::Vec3(5, 0, 0), 1.0f, 10.0f,
                                  fm::AttenuationModel::Exponential, 1.0f),
                   0.6065f, 0.01f);
    }

    // ===== Stereo pan =====
    std::printf("\n-- Stereo Pan --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        listener.setOrientation(fm::Vec3(0, 0, 1), fm::Vec3(0, 1, 0));
        // right = (0,1,0) x (0,0,1) = (1,0,0)
        sp.setListener(listener);

        // Source directly to the right -> pan = +1
        CHECK_NEAR(sp.panFor(fm::Vec3(10, 0, 0), false), 1.0f, 0.001f);

        // Source directly to the left -> pan = -1
        CHECK_NEAR(sp.panFor(fm::Vec3(-10, 0, 0), false), -1.0f, 0.001f);

        // Source directly in front -> pan = 0
        CHECK_NEAR(sp.panFor(fm::Vec3(0, 0, 10), false), 0.0f, 0.001f);

        // Source at listener -> pan = 0
        CHECK_NEAR(sp.panFor(fm::Vec3(0, 0, 0), false), 0.0f, 0.001f);

        // 45 degrees right-front: pan = sqrt(2)/2 ≈ 0.707
        CHECK_NEAR(sp.panFor(fm::Vec3(10, 0, 10), false), 0.7071f, 0.01f);
    }

    // ===== Doppler =====
    std::printf("\n-- Doppler --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        // Source approaching listener (moving toward listener at 30 m/s)
        // Source at (10,0,0), velocity (-30, 0, 0) (moving toward origin)
        // dir = (0-10, 0, 0)/10 = (-1,0,0)
        // relVel = (-30,0,0) - (0,0,0) = (-30,0,0)
        // relVelDot = (-30)*(-1) = 30 (approaching, positive)
        // doppler = 343/(343-30) = 343/313 ≈ 1.0958
        CHECK_NEAR(sp.doppler(fm::Vec3(10, 0, 0), fm::Vec3(-30, 0, 0)),
                   1.0958f, 0.01f);

        // Source receding (moving away from listener at 30 m/s)
        // Source at (10,0,0), velocity (30, 0, 0) (moving away)
        // dir = (-1,0,0)
        // relVel = (30,0,0)
        // relVelDot = 30*(-1) = -30 (receding)
        // doppler = 343/(343+30) = 343/373 ≈ 0.9196
        CHECK_NEAR(sp.doppler(fm::Vec3(10, 0, 0), fm::Vec3(30, 0, 0)),
                   0.9196f, 0.01f);

        // No velocity -> 1.0
        CHECK_NEAR(sp.doppler(fm::Vec3(10, 0, 0), fm::Vec3(0, 0, 0)),
                   1.0f, 0.001f);

        // Listener moving toward source -> doppler > 1
        // Source at (10,0,0), velocity 0
        // Listener velocity (30, 0, 0) (moving toward source)
        // dir = (-1,0,0)
        // relVel = (0,0,0) - (30,0,0) = (-30,0,0)
        // relVelDot = (-30)*(-1) = 30 (approaching)
        // doppler = 343/(343-30) = 1.0958
        fm::SpatialListener movingListener;
        movingListener.position = fm::Vec3(0, 0, 0);
        movingListener.velocity = fm::Vec3(30, 0, 0);
        sp.setListener(movingListener);
        CHECK_NEAR(sp.doppler(fm::Vec3(10, 0, 0), fm::Vec3(0, 0, 0)),
                   1.0958f, 0.01f);
    }

    // ===== Cone attenuation =====
    std::printf("\n-- Cone Attenuation --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        listener.setOrientation(fm::Vec3(0, 0, 1), fm::Vec3(0, 1, 0));
        sp.setListener(listener);

        // Cone pointing forward (0,0,1), inner=30, outer=60
        // Source directly ahead (0,0,10): angle=0 < inner=30 -> 1.0
        CHECK_NEAR(sp.coneAttenuation(fm::Vec3(0, 0, 10), fm::Vec3(0, 0, 1),
                                      30.0f, 60.0f),
                   1.0f, 0.001f);

        // Source at 45 degrees: angle=45, between 30 and 60
        // 1 - (45-30)/(60-30) = 1 - 15/30 = 0.5
        CHECK_NEAR(sp.coneAttenuation(fm::Vec3(0, 10, 10), fm::Vec3(0, 0, 1),
                                      30.0f, 60.0f),
                   0.5f, 0.001f);

        // Source at 90 degrees (behind/beside): angle=90 > outer=60 -> 0.0
        CHECK_NEAR(sp.coneAttenuation(fm::Vec3(10, 0, 0), fm::Vec3(0, 0, 1),
                                      30.0f, 60.0f),
                   0.0f, 0.001f);

        // Source at exactly outer angle (60 degrees):
        // 1 - (60-30)/(60-30) = 0.0
        // cos(60) = 0.5, dir at 60 degrees = (sin(60), 0, cos(60)) = (0.866, 0, 0.5)
        CHECK_NEAR(sp.coneAttenuation(fm::Vec3(8.66f, 0, 5.0f),
                                      fm::Vec3(0, 0, 1), 30.0f, 60.0f),
                   0.0f, 0.01f);

        // Omnidirectional (inner=0, outer=360) -> 1.0 everywhere
        CHECK_NEAR(sp.coneAttenuation(fm::Vec3(10, 0, 0), fm::Vec3(0, 0, 1),
                                      0.0f, 360.0f),
                   1.0f, 0.001f);
    }

    // ===== Source profile management =====
    std::printf("\n-- Source Profile Management --\n");
    {
        fm::Audio3DSpatializer sp;

        CHECK(!sp.hasSourceProfile(1));
        CHECK(sp.sourceProfileCount() == 0);

        fm::SpatialSourceProfile profile;
        profile.position = fm::Vec3(10, 0, 0);
        sp.addSourceProfile(1, profile);

        CHECK(sp.hasSourceProfile(1));
        CHECK(sp.sourceProfileCount() == 1);

        const auto* got = sp.getSourceProfile(1);
        CHECK(got != nullptr);
        CHECK_NEAR(got->position.x, 10.0f, 0.001f);

        // Update
        profile.position = fm::Vec3(20, 0, 0);
        sp.updateSourceProfile(1, profile);
        got = sp.getSourceProfile(1);
        CHECK_NEAR(got->position.x, 20.0f, 0.001f);

        // Multiple sources
        sp.addSourceProfile(2, profile);
        CHECK(sp.sourceProfileCount() == 2);

        // Get all IDs
        auto ids = sp.getSourceIds();
        CHECK(ids.size() == 2);

        // Remove
        CHECK(sp.removeSourceProfile(1));
        CHECK(!sp.hasSourceProfile(1));
        CHECK(sp.sourceProfileCount() == 1);

        CHECK(!sp.removeSourceProfile(999));
    }

    // ===== Full compute =====
    std::printf("\n-- Full Spatialization Compute --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        listener.setOrientation(fm::Vec3(0, 0, 1), fm::Vec3(0, 1, 0));
        sp.setListener(listener);

        fm::SpatialSourceProfile profile;
        profile.position = fm::Vec3(5, 0, 0);
        profile.minDistance = 1.0f;
        profile.maxDistance = 10.0f;
        profile.attenuationModel = fm::AttenuationModel::Linear;

        auto result = sp.compute(profile);
        CHECK(result.isActive);
        CHECK_NEAR(result.distance, 5.0f, 0.001f);
        // Linear attenuation: 1 - (5-1)/(10-1) = 5/9 ≈ 0.5556
        CHECK_NEAR(result.gain, 0.5556f, 0.01f);
        // Pan: right is (1,0,0), source at (5,0,0) -> pan = 1.0
        CHECK_NEAR(result.pan, 1.0f, 0.001f);
        // Doppler: no velocity -> 1.0
        CHECK_NEAR(result.dopplerPitch, 1.0f, 0.001f);
        // No occlusion zones -> full low-pass
        CHECK_NEAR(result.lowPassCutoff, 22050.0f, 0.001f);
        // No reverb zones -> 0 wet
        CHECK_NEAR(result.reverbWet, 0.0f, 0.001f);
    }

    // ===== Disabled source =====
    std::printf("\n-- Disabled Source --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        fm::SpatialSourceProfile profile;
        profile.position = fm::Vec3(5, 0, 0);
        profile.enabled = false;

        auto result = sp.compute(profile);
        CHECK(!result.isActive);
        CHECK_NEAR(result.gain, 0.0f, 0.001f);
    }

    // ===== Compute by ID =====
    std::printf("\n-- Compute By ID --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        fm::SpatialSourceProfile profile;
        profile.position = fm::Vec3(10, 0, 0);
        sp.addSourceProfile(42, profile);

        auto result = sp.compute(42);
        CHECK(result.isActive);
        CHECK_NEAR(result.distance, 10.0f, 0.001f);

        // Non-existent source
        auto missing = sp.compute(999);
        CHECK(!missing.isActive);
        CHECK_NEAR(missing.gain, 0.0f, 0.001f);
    }

    // ===== Occlusion zones =====
    std::printf("\n-- Occlusion Zones --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        CHECK(sp.occlusionZoneCount() == 0);

        fm::OcclusionZone zone;
        zone.name = "wall";
        zone.center = fm::Vec3(10, 0, 0);
        zone.radius = 5.0f;
        zone.attenuation = 0.8f;
        sp.addOcclusionZone(zone);

        CHECK(sp.occlusionZoneCount() == 1);

        // Source inside zone
        auto occ1 = sp.occlusionAttenuation(fm::Vec3(10, 0, 0));
        CHECK_NEAR(occ1, 0.2f, 0.001f);  // 1 - 0.8 = 0.2

        // Source outside zone (no occlusion)
        auto occ2 = sp.occlusionAttenuation(fm::Vec3(0, 0, 0));
        CHECK_NEAR(occ2, 1.0f, 0.001f);

        // Source far away (no line-of-sight through zone)
        auto occ3 = sp.occlusionAttenuation(fm::Vec3(0, 0, 50));
        CHECK_NEAR(occ3, 1.0f, 0.001f);

        // Source whose line to listener passes through zone
        // Source at (20, 0, 0), listener at (0,0,0), zone center at (10,0,0), radius 5
        // The line passes through the zone center, so full occlusion
        auto occ4 = sp.occlusionAttenuation(fm::Vec3(20, 0, 0));
        CHECK(occ4 < 1.0f);
        CHECK(occ4 > 0.0f);

        // Low-pass cutoff: source inside zone has lower cutoff
        auto lpInside = sp.lowPassCutoff(fm::Vec3(10, 0, 0), 10.0f);
        CHECK(lpInside < 22050.0f);
        CHECK(lpInside >= 500.0f);

        // Low-pass cutoff: source outside zone has max cutoff
        auto lpOutside = sp.lowPassCutoff(fm::Vec3(0, 0, 0), 0.0f);
        CHECK_NEAR(lpOutside, 22050.0f, 0.001f);

        // Remove zone
        CHECK(sp.removeOcclusionZone("wall"));
        CHECK(sp.occlusionZoneCount() == 0);
        CHECK(!sp.removeOcclusionZone("nonexistent"));
    }

    // ===== Reverb zones =====
    std::printf("\n-- Reverb Zones --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        CHECK(sp.reverbZoneCount() == 0);

        fm::ReverbZone zone;
        zone.name = "room";
        zone.center = fm::Vec3(0, 0, 10);
        zone.radius = 10.0f;
        zone.wetLevel = 0.7f;
        sp.addReverbZone(zone);

        CHECK(sp.reverbZoneCount() == 1);

        // Source inside zone -> full wet
        auto wet1 = sp.reverbWetLevel(fm::Vec3(0, 0, 10));
        CHECK_NEAR(wet1, 0.7f, 0.001f);

        // Source outside zone -> no reverb
        auto wet2 = sp.reverbWetLevel(fm::Vec3(0, 0, -20));
        CHECK_NEAR(wet2, 0.0f, 0.001f);

        // Source near zone boundary -> partial reverb
        auto wet3 = sp.reverbWetLevel(fm::Vec3(0, 0, 24));
        CHECK(wet3 < 0.7f);
        CHECK(wet3 > 0.0f);

        // Multiple zones
        fm::ReverbZone zone2;
        zone2.name = "cave";
        zone2.center = fm::Vec3(0, 0, -10);
        zone2.radius = 8.0f;
        zone2.wetLevel = 0.5f;
        sp.addReverbZone(zone2);

        CHECK(sp.reverbZoneCount() == 2);

        auto wet4 = sp.reverbWetLevel(fm::Vec3(0, 0, -10));
        CHECK_NEAR(wet4, 0.5f, 0.001f);

        // Remove
        CHECK(sp.removeReverbZone("room"));
        CHECK(sp.reverbZoneCount() == 1);
        CHECK(!sp.removeReverbZone("nonexistent"));
    }

    // ===== HRTF panning =====
    std::printf("\n-- HRTF Panning --\n");
    {
        fm::SpatializationConfig cfg;
        cfg.enableHRTF = true;
        fm::Audio3DSpatializer sp(cfg);
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        listener.setOrientation(fm::Vec3(0, 0, 1), fm::Vec3(0, 1, 0));
        sp.setListener(listener);

        // HRTF pan for source to the right
        auto panHRTF = sp.panFor(fm::Vec3(10, 0, 0), true);
        CHECK(panHRTF > 0.0f);
        CHECK(panHRTF <= 1.0f);

        // HRTF pan for source to the left
        auto panHRTFLeft = sp.panFor(fm::Vec3(-10, 0, 0), true);
        CHECK(panHRTFLeft < 0.0f);
        CHECK(panHRTFLeft >= -1.0f);

        // HRTF and non-HRTF differ for elevated sources
        // Source above: (0, 10, 0)
        auto panNormal = sp.panFor(fm::Vec3(0, 10, 0), false);
        auto panHRTFAbove = sp.panFor(fm::Vec3(0, 10, 0), true);
        // Elevation should bring HRTF pan closer to center
        CHECK_NEAR(panHRTFAbove, 0.0f, 0.001f);
        CHECK_NEAR(panNormal, 0.0f, 0.001f);  // directly above, no pan

        // HRTF disabled: useHRTF=true but global disabled
        fm::SpatializationConfig cfg2;
        cfg2.enableHRTF = false;
        fm::Audio3DSpatializer sp2(cfg2);
        sp2.setListener(listener);
        auto panNoHRTF = sp2.panFor(fm::Vec3(10, 0, 0), true);
        CHECK_NEAR(panNoHRTF, 1.0f, 0.001f);  // falls back to normal pan
    }

    // ===== Smoothing =====
    std::printf("\n-- Smoothing --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        fm::SpatialSourceProfile profile;
        profile.position = fm::Vec3(10, 0, 0);
        profile.minDistance = 1.0f;
        profile.maxDistance = 100.0f;
        sp.addSourceProfile(1, profile);

        // Disable smoothing: immediate result
        fm::SpatializationConfig cfg;
        cfg.enableSmoothing = false;
        sp.setConfig(cfg);

        auto smoothed = sp.smoothedResult(1);
        // Linear attenuation at d=10, range 1..100: 1 - 9/99 = 0.909
        CHECK_NEAR(smoothed.gain, 0.909f, 0.01f);

        // Enable smoothing
        cfg.enableSmoothing = true;
        cfg.smoothingTime = 0.1f;
        sp.setConfig(cfg);

        // First call initializes smoothed values
        sp.smoothSource(1, 0.1f);
        auto sm1 = sp.smoothedResult(1);
        CHECK_NEAR(sm1.gain, 0.909f, 0.001f);  // initialized to computed

        // Move source closer: smoothed gain should ramp up
        profile.position = fm::Vec3(2, 0, 0);
        sp.updateSourceProfile(1, profile);

        // Linear attenuation at d=2, range 1..100: 1 - 1/99 = 0.9899
        // Smoothed should be between 0.909 and 0.9899
        sp.smoothSource(1, 0.1f);
        auto sm2 = sp.smoothedResult(1);
        CHECK(sm2.gain > 0.909f);
        CHECK(sm2.gain <= 0.9899f + 0.01f);

        // After many updates, should converge to ~0.9899
        for (int i = 0; i < 100; i++)
            sp.smoothSource(1, 0.1f);
        auto sm3 = sp.smoothedResult(1);
        CHECK_NEAR(sm3.gain, 0.9899f, 0.01f);
    }

    // ===== Update =====
    std::printf("\n-- Update --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        for (int i = 0; i < 5; i++) {
            fm::SpatialSourceProfile profile;
            profile.position = fm::Vec3(i * 10.0f + 5, 0, 0);
            profile.priority = 0.5f;
            sp.addSourceProfile(i, profile);
        }

        CHECK(sp.sourceProfileCount() == 5);
        sp.update(0.016f);

        // Active sources should be limited by maxProcessedSources (64)
        CHECK(sp.activeSourceCount() <= 64);
        CHECK(sp.activeSourceCount() <= 5);
    }

    // ===== LOD / Priority =====
    std::printf("\n-- LOD / Priority --\n");
    {
        fm::SpatializationConfig cfg;
        cfg.maxProcessedSources = 3;
        fm::Audio3DSpatializer sp(cfg);
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        // Add 5 sources
        for (int i = 0; i < 5; i++) {
            fm::SpatialSourceProfile profile;
            profile.position = fm::Vec3(i * 10.0f + 5, 0, 0);
            profile.priority = 0.5f;
            sp.addSourceProfile(i, profile);
        }

        sp.update(0.016f);

        // Only 3 should be active (nearest 3)
        CHECK(sp.activeSourceCount() <= 3);

        // Sources sorted by distance: 0, 1, 2, 3, 4 (nearest first)
        auto sorted = sp.getSourcesByDistance();
        CHECK(sorted.size() == 5);
        CHECK(sorted[0] == 0);  // nearest
        CHECK(sorted[4] == 4);  // farthest

        // Should process nearest sources
        CHECK(sp.shouldProcess(0));
        CHECK(sp.shouldProcess(1));

        // Far sources may not be processed
        // (priority threshold for 5 sources with max 3 = 1 - 3/6 = 0.5)
        // priority 0.5 >= 0.5 -> might still process, but limited by count
    }

    // ===== Combined compute with occlusion + reverb =====
    std::printf("\n-- Combined Occlusion + Reverb --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        // Occlusion zone at (10, 0, 0)
        fm::OcclusionZone occ;
        occ.name = "wall";
        occ.center = fm::Vec3(10, 0, 0);
        occ.radius = 3.0f;
        occ.attenuation = 0.6f;
        sp.addOcclusionZone(occ);

        // Reverb zone at (10, 0, 0)
        fm::ReverbZone rev;
        rev.name = "room";
        rev.center = fm::Vec3(10, 0, 0);
        rev.radius = 5.0f;
        rev.wetLevel = 0.8f;
        sp.addReverbZone(rev);

        fm::SpatialSourceProfile profile;
        profile.position = fm::Vec3(10, 0, 0);
        profile.minDistance = 1.0f;
        profile.maxDistance = 100.0f;

        auto result = sp.compute(profile);
        CHECK(result.isActive);
        // Distance attenuation at d=10, range 1..100: ~0.909
        // Occlusion: 1 - 0.6 = 0.4
        // Gain = 0.909 * 0.4 = 0.364
        CHECK(result.gain > 0.0f);
        CHECK(result.gain < 0.5f);  // occluded, so low
        // Reverb: source inside zone -> 0.8
        CHECK_NEAR(result.reverbWet, 0.8f, 0.001f);
        // Low-pass: occluded -> lower
        CHECK(result.lowPassCutoff < 22050.0f);
    }

    // ===== Manually occluded source =====
    std::printf("\n-- Manually Occluded Source --\n");
    {
        fm::Audio3DSpatializer sp;
        fm::SpatialListener listener;
        listener.position = fm::Vec3(0, 0, 0);
        sp.setListener(listener);

        fm::SpatialSourceProfile profile;
        profile.position = fm::Vec3(5, 0, 0);
        profile.occluded = true;
        profile.minDistance = 1.0f;
        profile.maxDistance = 100.0f;

        auto result = sp.compute(profile);
        CHECK(result.isActive);
        // Occluded: gain = distAtten * 1.0 * 0.0 = 0
        CHECK_NEAR(result.gain, 0.0f, 0.001f);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
