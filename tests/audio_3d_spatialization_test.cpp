// audio_3d_spatialization_test.cpp — Tests for Step 19j:
// Audio 3D spatialization: distance attenuation models, stereo pan,
// listener orientation, doppler effect, directional cones.

#include "audio/Audio.h"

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

// Create a valid AudioClip for testing.
static fm::AudioClip makeClip() {
    fm::AudioClip clip("test");
    fm::AudioFormat fmt;
    fmt.sampleRate = 44100;
    fmt.channels = 1;
    clip.setFormat(fmt);
    clip.setSamples(std::vector<float>(44100, 0.5f)); // 1 second of audio
    return clip;
}

int main() {
    std::printf("=== Audio 19j: 3D Spatialization ===\n");

    // ===== Basic device setup =====
    std::printf("\n-- Device Setup --\n");
    {
        auto device = fm::createNullAudioDevice();
        CHECK(device->open());
        CHECK(device->isOpen());

        device->close();
        CHECK(!device->isOpen());
    }

    // ===== Listener position and orientation =====
    std::printf("\n-- Listener Position & Orientation --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();

        device->setListenerPosition(fm::Vec3(10, 0, 0));
        CHECK_NEAR(device->listenerPosition().x, 10.0f, 0.001f);

        device->setListenerForward(fm::Vec3(1, 0, 0));
        CHECK_NEAR(device->listenerForward().x, 1.0f, 0.001f);

        device->setListenerUp(fm::Vec3(0, 0, 1));
        CHECK_NEAR(device->listenerUp().z, 1.0f, 0.001f);
    }

    // ===== Spatial range =====
    std::printf("\n-- Spatial Range --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();

        device->setSpatialRange(2.0f, 20.0f);

        // Source at distance 0 (same as listener) -> full gain
        fm::Vec3 src0(0, 0, 0);
        CHECK_NEAR(device->attenuation(src0), 1.0f, 0.001f);

        // Source at minDistance (2) -> full gain
        fm::Vec3 srcMin(2, 0, 0);
        CHECK_NEAR(device->attenuation(srcMin), 1.0f, 0.001f);

        // Source at maxDistance (20) -> zero gain
        fm::Vec3 srcMax(20, 0, 0);
        CHECK_NEAR(device->attenuation(srcMax), 0.0f, 0.001f);
    }

    // ===== Linear attenuation model =====
    std::printf("\n-- Attenuation: Linear --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setSpatialRange(0.0f, 10.0f);
        device->setAttenuationModel(fm::AttenuationModel::Linear);

        CHECK(device->attenuationModel() == fm::AttenuationModel::Linear);

        // At d=5, midpoint: gain should be 0.5
        fm::Vec3 src5(5, 0, 0);
        CHECK_NEAR(device->attenuation(src5), 0.5f, 0.01f);
    }

    // ===== Inverse attenuation model =====
    std::printf("\n-- Attenuation: Inverse --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setSpatialRange(0.0f, 100.0f);
        device->setAttenuationModel(fm::AttenuationModel::Inverse);
        device->setSpatialRolloff(1.0f);

        CHECK(device->attenuationModel() == fm::AttenuationModel::Inverse);

        // At d=0: gain = 1/(1+0) = 1
        fm::Vec3 src0(0, 0, 0);
        CHECK_NEAR(device->attenuation(src0), 1.0f, 0.001f);

        // At d=100: gain = 1/(1+1) = 0.5
        fm::Vec3 src100(100, 0, 0);
        CHECK_NEAR(device->attenuation(src100), 0.5f, 0.01f);
    }

    // ===== Exponential attenuation model =====
    std::printf("\n-- Attenuation: Exponential --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setSpatialRange(0.0f, 100.0f);
        device->setAttenuationModel(fm::AttenuationModel::Exponential);
        device->setSpatialRolloff(1.0f);

        CHECK(device->attenuationModel() == fm::AttenuationModel::Exponential);

        // At d=0: gain = exp(0) = 1
        fm::Vec3 src0(0, 0, 0);
        CHECK_NEAR(device->attenuation(src0), 1.0f, 0.001f);

        // At d=100: gain = exp(-1) ≈ 0.3679
        fm::Vec3 src100(100, 0, 0);
        float expected = std::exp(-1.0f);
        CHECK_NEAR(device->attenuation(src100), expected, 0.01f);
    }

    // ===== Rolloff factor =====
    std::printf("\n-- Rolloff Factor --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setSpatialRange(0.0f, 100.0f);
        device->setAttenuationModel(fm::AttenuationModel::Inverse);

        device->setSpatialRolloff(2.0f);
        CHECK_NEAR(device->spatialRolloff(), 2.0f, 0.001f);

        // At d=100 with k=2: gain = 1/(1+2*1) = 1/3
        fm::Vec3 src100(100, 0, 0);
        CHECK_NEAR(device->attenuation(src100), 1.0f / 3.0f, 0.01f);
    }

    // ===== Stereo pan: source directly to the right =====
    std::printf("\n-- Stereo Pan: Right --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setListenerForward(fm::Vec3(0, 0, 1));  // facing +Z
        device->setListenerUp(fm::Vec3(0, 1, 0));

        // right = up x forward = (0,1,0) x (0,0,1) = (1,0,0) = +X
        // Source at +X should be full right (+1)
        fm::Vec3 srcRight(5, 0, 0);
        CHECK_NEAR(device->panFor(srcRight), 1.0f, 0.001f);
    }

    // ===== Stereo pan: source directly to the left =====
    std::printf("\n-- Stereo Pan: Left --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setListenerForward(fm::Vec3(0, 0, 1));
        device->setListenerUp(fm::Vec3(0, 1, 0));

        // Source at -X should be full left (-1)
        fm::Vec3 srcLeft(-5, 0, 0);
        CHECK_NEAR(device->panFor(srcLeft), -1.0f, 0.001f);
    }

    // ===== Stereo pan: source directly ahead (center) =====
    std::printf("\n-- Stereo Pan: Center --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setListenerForward(fm::Vec3(0, 0, 1));
        device->setListenerUp(fm::Vec3(0, 1, 0));

        // Source at +Z (ahead) should be center (0)
        fm::Vec3 srcFront(0, 0, 5);
        CHECK_NEAR(device->panFor(srcFront), 0.0f, 0.001f);
    }

    // ===== Stereo pan with rotated listener =====
    std::printf("\n-- Stereo Pan: Rotated Listener --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        // Listener facing +X (rotated 90° around Y from default +Z)
        device->setListenerForward(fm::Vec3(1, 0, 0));
        device->setListenerUp(fm::Vec3(0, 1, 0));

        // right = up x forward = (0,1,0) x (1,0,0) = (0,0,-1) = -Z
        // Source at -Z should be full right (+1)
        fm::Vec3 srcRight(0, 0, -5);
        CHECK_NEAR(device->panFor(srcRight), 1.0f, 0.001f);
    }

    // ===== Source spatial gain =====
    std::printf("\n-- Source Spatial Gain --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setSpatialRange(1.0f, 10.0f);

        auto clip = makeClip();
        auto* source = device->createSource();
        CHECK(source != nullptr);
        source->setClip(&clip);
        source->setPosition(fm::Vec3(0, 0, 0));  // at listener
        source->setVolume(1.0f);

        // At listener position: full gain
        CHECK_NEAR(source->spatialGain(), 1.0f, 0.001f);

        source->setPosition(fm::Vec3(10, 0, 0));  // at max distance
        CHECK_NEAR(source->spatialGain(), 0.0f, 0.001f);

        device->close();
    }

    // ===== Source velocity (doppler) =====
    std::printf("\n-- Doppler Effect --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));

        auto clip = makeClip();
        auto* source = device->createSource();
        source->setClip(&clip);
        source->setPosition(fm::Vec3(10, 0, 0));  // 10m to the right
        source->setVelocity(fm::Vec3(0, 0, 0));

        // No velocity: doppler = 1.0
        CHECK_NEAR(source->dopplerPitch(), 1.0f, 0.001f);

        // Source moving toward listener at 34.3 m/s (10% of sound speed)
        // dir = (listener - source) = (-10, 0, 0) normalized = (-1, 0, 0)
        // relVel = srcVel.dot(dir) = (0,0,-34.3).dot(-1,0,0) = 0... 
        // Wait, source is at (10,0,0), listener at (0,0,0).
        // delta = listener - source = (-10,0,0), dir = (-1,0,0)
        // Source moving toward listener means velocity is (-v, 0, 0)
        // relVel = (-34.3, 0, 0).dot(-1, 0, 0) = 34.3
        // doppler = 343 / (343 - 34.3) = 343 / 308.7 = 1.111
        source->setVelocity(fm::Vec3(-34.3f, 0, 0));
        float expected = 343.0f / (343.0f - 34.3f);
        CHECK_NEAR(source->dopplerPitch(), expected, 0.01f);

        // Source moving away from listener at 34.3 m/s
        source->setVelocity(fm::Vec3(34.3f, 0, 0));
        float expectedRecede = 343.0f / (343.0f + 34.3f);
        CHECK_NEAR(source->dopplerPitch(), expectedRecede, 0.01f);

        device->close();
    }

    // ===== Directional cone =====
    std::printf("\n-- Directional Cone --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setSpatialRange(0.0f, 100.0f);

        // Set cone: 30° inner, 60° outer, pointing +X
        auto clip = makeClip();
        auto* source = device->createSource();
        source->setClip(&clip);
        source->setPosition(fm::Vec3(0, 0, 0));
        source->setVolume(1.0f);
        source->setCone(30.0f, 60.0f);
        source->setConeForward(fm::Vec3(1, 0, 0));

        // Source at origin (listener) — cone attenuation is 1 (no distance)
        CHECK_NEAR(source->spatialGain(), 1.0f, 0.001f);

        // Now place source 10m away in the cone direction (+X)
        // angle = 0°, within inner angle -> full cone attenuation
        // distance att at d=10 with range [0,100] linear = 1 - 10/100 = 0.9
        source->setPosition(fm::Vec3(10, 0, 0));
        CHECK_NEAR(source->spatialGain(), 0.9f, 0.001f);

        // Place source 10m away at 45° from cone direction (between inner
        // and outer): cone attenuation = 1 - (45-30)/(60-30) = 0.5
        // position = (10*cos(45), 10*sin(45), 0) = (7.07, 7.07, 0)
        source->setPosition(fm::Vec3(7.071f, 7.071f, 0));
        float expectedCone = 0.5f;
        // Total gain = volume * master * distance_att * cone_att
        // distance_att at d=10 with range [0,100] linear = 1 - 10/100 = 0.9
        float expectedGain = 1.0f * 1.0f * 0.9f * expectedCone;
        CHECK_NEAR(source->spatialGain(), expectedGain, 0.02f);

        // Place source 10m away at 90° from cone direction (beyond outer)
        // cone attenuation = 0
        source->setPosition(fm::Vec3(0, 10, 0));
        CHECK_NEAR(source->spatialGain(), 0.0f, 0.001f);

        device->close();
    }

    // ===== Source pan =====
    std::printf("\n-- Source Pan --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setListenerForward(fm::Vec3(0, 0, 1));
        device->setListenerUp(fm::Vec3(0, 1, 0));

        auto clip = makeClip();
        auto* source = device->createSource();
        source->setClip(&clip);

        source->setPosition(fm::Vec3(5, 0, 0));  // to the right
        CHECK_NEAR(source->pan(), 1.0f, 0.001f);

        source->setPosition(fm::Vec3(-5, 0, 0));  // to the left
        CHECK_NEAR(source->pan(), -1.0f, 0.001f);

        source->setPosition(fm::Vec3(0, 0, 5));  // ahead
        CHECK_NEAR(source->pan(), 0.0f, 0.001f);

        device->close();
    }

    // ===== Source velocity tracking =====
    std::printf("\n-- Source Velocity --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();

        auto clip = makeClip();
        auto* source = device->createSource();
        source->setClip(&clip);

        CHECK_NEAR(source->velocity().x, 0.0f, 0.001f);
        source->setVelocity(fm::Vec3(1, 2, 3));
        CHECK_NEAR(source->velocity().x, 1.0f, 0.001f);
        CHECK_NEAR(source->velocity().y, 2.0f, 0.001f);
        CHECK_NEAR(source->velocity().z, 3.0f, 0.001f);

        device->close();
    }

    // ===== Source cone configuration =====
    std::printf("\n-- Source Cone Configuration --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();

        auto clip = makeClip();
        auto* source = device->createSource();
        source->setClip(&clip);

        CHECK_NEAR(source->coneInnerAngle(), 0.0f, 0.001f);
        CHECK_NEAR(source->coneOuterAngle(), 0.0f, 0.001f);

        source->setCone(30.0f, 60.0f);
        CHECK_NEAR(source->coneInnerAngle(), 30.0f, 0.001f);
        CHECK_NEAR(source->coneOuterAngle(), 60.0f, 0.001f);

        source->setConeForward(fm::Vec3(0, 1, 0));
        CHECK_NEAR(source->coneForward().y, 1.0f, 0.001f);

        device->close();
    }

    // ===== Multiple sources with different positions =====
    std::printf("\n-- Multiple Sources --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setListenerForward(fm::Vec3(0, 0, 1));
        device->setListenerUp(fm::Vec3(0, 1, 0));
        device->setSpatialRange(1.0f, 10.0f);

        auto clip = makeClip();

        auto* src1 = device->createSource();
        src1->setClip(&clip);
        src1->setPosition(fm::Vec3(5, 0, 0));   // right, mid-distance
        src1->setVolume(0.8f);

        auto* src2 = device->createSource();
        src2->setClip(&clip);
        src2->setPosition(fm::Vec3(-5, 0, 0));  // left, mid-distance
        src2->setVolume(0.5f);

        CHECK_NEAR(src1->pan(), 1.0f, 0.001f);
        CHECK_NEAR(src2->pan(), -1.0f, 0.001f);

        // src1 at d=5: spatialGain = 0.8 * 1.0 * att(5)
        // att(5) with range [1,10]: 1 - (5-1)/(10-1) = 1 - 4/9 ≈ 0.5556
        float att5 = 1.0f - 4.0f / 9.0f;
        CHECK_NEAR(src1->spatialGain(), 0.8f * att5, 0.01f);

        // src2 at d=5: spatialGain = 0.5 * 1.0 * att(5)
        CHECK_NEAR(src2->spatialGain(), 0.5f * att5, 0.01f);

        device->close();
    }

    // ===== Master volume affects spatial gain =====
    std::printf("\n-- Master Volume Affects Spatial Gain --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();
        device->setListenerPosition(fm::Vec3(0, 0, 0));
        device->setSpatialRange(1.0f, 100.0f);

        auto clip = makeClip();
        auto* source = device->createSource();
        source->setClip(&clip);
        source->setPosition(fm::Vec3(0, 0, 0));
        source->setVolume(1.0f);

        // Full master: spatialGain = 1.0
        CHECK_NEAR(source->spatialGain(), 1.0f, 0.001f);

        // Half master: spatialGain = 0.5
        device->setMasterVolume(0.5f);
        CHECK_NEAR(source->spatialGain(), 0.5f, 0.001f);

        device->close();
    }

    // ===== Update drives playback =====
    std::printf("\n-- Update Drives Playback --\n");
    {
        auto device = fm::createNullAudioDevice();
        device->open();

        auto clip = makeClip();  // 1 second
        auto* source = device->createSource();
        source->setClip(&clip);
        source->setLoop(true);
        source->play();

        CHECK(source->isPlaying());

        device->update(0.5f);
        CHECK_NEAR(source->position(), 0.5f, 0.01f);

        device->update(0.5f);
        CHECK_NEAR(source->position(), 0.0f, 0.01f); // looped back

        device->close();
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
