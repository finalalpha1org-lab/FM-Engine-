// ============================================================================
// FM Engine — 3D Audio System Tests (Step 31q)
// ----------------------------------------------------------------------------
// Tests for AudioVector3, AudioListener, AudioSource, ReverbZone,
// AudioOcclusion, AudioEffect, AudioBus, and AudioSystem.
//
// License: MIT / FM Engine.
// ============================================================================
#include "audio/Audio3D.h"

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

using fm::AudioVector3;
using fm::AttenuationModel;
using fm::AudioListener;
using fm::AudioSource;
using fm::ReverbZone;
using fm::AudioOcclusion;
using fm::AudioEffect;
using fm::AudioBus;
using fm::AudioSystem;

// ============================================================================
// AudioVector3
// ============================================================================
static void test_vector3_basic() {
    std::printf("-- AudioVector3: Basic --\n");

    AudioVector3 a(1, 2, 3);
    AudioVector3 b(4, 5, 6);

    // Addition.
    AudioVector3 c = a + b;
    CHECK_NEAR(c.x, 5.0f, 0.001f);
    CHECK_NEAR(c.y, 7.0f, 0.001f);
    CHECK_NEAR(c.z, 9.0f, 0.001f);

    // Subtraction.
    AudioVector3 d = b - a;
    CHECK_NEAR(d.x, 3.0f, 0.001f);
    CHECK_NEAR(d.y, 3.0f, 0.001f);
    CHECK_NEAR(d.z, 3.0f, 0.001f);

    // Scalar multiply.
    AudioVector3 e = a * 2.0f;
    CHECK_NEAR(e.x, 2.0f, 0.001f);
    CHECK_NEAR(e.y, 4.0f, 0.001f);

    // Length.
    CHECK_NEAR(a.length(), std::sqrt(14.0f), 0.001f);

    // Distance.
    CHECK_NEAR(a.distanceTo(b), std::sqrt(27.0f), 0.001f);

    // Normalize.
    AudioVector3 f(3.0f, 0.0f, 0.0f);
    AudioVector3 n = f.normalized();
    CHECK_NEAR(n.x, 1.0f, 0.001f);
    CHECK_NEAR(n.y, 0.0f, 0.001f);

    // Zero vector normalize.
    AudioVector3 zero;
    AudioVector3 zn = zero.normalized();
    CHECK_NEAR(zn.length(), 0.0f, 0.001f);

    // Dot product.
    CHECK_NEAR(a.dot(b), 32.0f, 0.001f);  // 1*4 + 2*5 + 3*6

    // Cross product.
    AudioVector3 x(1, 0, 0);
    AudioVector3 y(0, 1, 0);
    AudioVector3 cross = x.cross(y);
    CHECK_NEAR(cross.x, 0.0f, 0.001f);
    CHECK_NEAR(cross.y, 0.0f, 0.001f);
    CHECK_NEAR(cross.z, 1.0f, 0.001f);
}

// ============================================================================
// AudioListener: attenuation
// ============================================================================
static void test_listener_attenuation() {
    std::printf("-- AudioListener: Attenuation --\n");

    // Linear model.
    float att = AudioListener::computeAttenuation(
        5.0f, AttenuationModel::Linear, 1.0f, 10.0f);
    CHECK_NEAR(att, 0.5556f, 0.01f);  // 1 - (5-1)/(10-1) = 1 - 4/9

    // At min distance — full gain.
    att = AudioListener::computeAttenuation(
        1.0f, AttenuationModel::Linear, 1.0f, 10.0f);
    CHECK_NEAR(att, 1.0f, 0.001f);

    // At max distance — zero gain.
    att = AudioListener::computeAttenuation(
        10.0f, AttenuationModel::Linear, 1.0f, 10.0f);
    CHECK_NEAR(att, 0.0f, 0.001f);

    // Inverse model.
    att = AudioListener::computeAttenuation(
        5.0f, AttenuationModel::Inverse, 0.0f, 20.0f);
    // range=20, d=5 → 20/(20+5) = 0.8
    CHECK_NEAR(att, 0.8f, 0.001f);

    // Exponential model.
    att = AudioListener::computeAttenuation(
        10.0f, AttenuationModel::Exponential, 0.0f, 20.0f, 1.0f);
    // base = 20/10 = 2, pow(2, 1) = 2
    CHECK_NEAR(att, 2.0f, 0.001f);

    // No attenuation.
    att = AudioListener::computeAttenuation(
        100.0f, AttenuationModel::None, 1.0f, 10.0f);
    CHECK_NEAR(att, 1.0f, 0.001f);
}

// ============================================================================
// AudioListener: pan
// ============================================================================
static void test_listener_pan() {
    std::printf("-- AudioListener: Pan --\n");

    AudioListener listener;
    listener.position = AudioVector3(0, 0, 0);
    listener.forward = AudioVector3(0, 0, -1);
    listener.up = AudioVector3(0, 1, 0);

    // Source directly ahead — pan 0.
    float pan = listener.computePan(AudioVector3(0, 0, -10));
    CHECK_NEAR(pan, 0.0f, 0.001f);

    // Source to the left — pan negative.
    // Right = forward × up = (0,0,-1) × (0,1,0) = (1,0,0)
    // Source at (-10, 0, 0): dir = (-1, 0, 0), dot with right (1,0,0) = -1
    pan = listener.computePan(AudioVector3(-10, 0, 0));
    CHECK_NEAR(pan, -1.0f, 0.001f);

    // Source to the right — pan positive.
    pan = listener.computePan(AudioVector3(10, 0, 0));
    CHECK_NEAR(pan, 1.0f, 0.001f);

    // Source behind — pan 0 (on the forward/back axis).
    pan = listener.computePan(AudioVector3(0, 0, 10));
    CHECK_NEAR(pan, 0.0f, 0.001f);
}

// ============================================================================
// AudioListener: doppler
// ============================================================================
static void test_listener_doppler() {
    std::printf("-- AudioListener: Doppler --\n");

    AudioListener listener;
    listener.position = AudioVector3(0, 0, 0);

    // Source stationary, listener stationary — no doppler.
    AudioVector3 sourcePos(10, 0, 0);
    AudioVector3 sourceVel(0, 0, 0);
    float doppler = listener.computeDoppler(sourcePos, sourceVel);
    CHECK_NEAR(doppler, 1.0f, 0.001f);

    // Source moving toward listener — higher frequency.
    AudioVector3 towardListener(-10, 0, 0);  // moving toward (0,0,0)
    sourceVel = AudioVector3(-10, 0, 0);
    doppler = listener.computeDoppler(sourcePos, sourceVel);
    CHECK(doppler > 1.0f);

    // Source moving away — lower frequency.
    sourceVel = AudioVector3(10, 0, 0);  // moving away
    doppler = listener.computeDoppler(sourcePos, sourceVel);
    CHECK(doppler < 1.0f);
}

// ============================================================================
// AudioSource: effective volume
// ============================================================================
static void test_source_volume() {
    std::printf("-- AudioSource: Effective Volume --\n");

    AudioListener listener;
    listener.position = AudioVector3(0, 0, 0);

    AudioSource src;
    src.id = "test";
    src.position = AudioVector3(0, 0, 5);  // 5 units ahead
    src.volume = 1.0f;
    src.minDistance = 1.0f;
    src.maxDistance = 10.0f;
    src.attenuation = AttenuationModel::Linear;
    src.playing = true;

    // Effective volume: volume * atten * (1 - occlusion) + reverb.
    // Atten at 5 = 1 - 4/9 = 0.5556
    float vol = src.getEffectiveVolume(listener);
    CHECK_NEAR(vol, 0.5556f, 0.01f);

    // Not playing — zero volume.
    src.playing = false;
    vol = src.getEffectiveVolume(listener);
    CHECK_NEAR(vol, 0.0f, 0.001f);

    // At min distance — full volume.
    src.playing = true;
    src.position = AudioVector3(0, 0, 0.5);  // within min distance
    vol = src.getEffectiveVolume(listener);
    CHECK_NEAR(vol, 1.0f, 0.001f);

    // With occlusion.
    src.position = AudioVector3(0, 0, 5);
    src.setOcclusion(0.5f);
    vol = src.getEffectiveVolume(listener);
    // 0.5556 * 0.5 = 0.2778
    CHECK_NEAR(vol, 0.2778f, 0.01f);

    // With reverb.
    src.setOcclusion(0.0f);
    src.setReverb(1.0f);
    vol = src.getEffectiveVolume(listener);
    // dry = 0.5556, wet = 0.5556 * 1.0 * 0.5 = 0.2778, total = 0.8334
    CHECK_NEAR(vol, 0.8334f, 0.01f);
}

// ============================================================================
// AudioSource: pan and doppler
// ============================================================================
static void test_source_pan_doppler() {
    std::printf("-- AudioSource: Pan & Doppler --\n");

    AudioListener listener;
    listener.position = AudioVector3(0, 0, 0);
    listener.forward = AudioVector3(0, 0, -1);
    listener.up = AudioVector3(0, 1, 0);

    AudioSource src;
    src.id = "test";
    src.position = AudioVector3(-10, 0, -10);  // left and ahead
    src.velocity = AudioVector3(-5, 0, 0);

    // Pan should be negative (left).
    float pan = src.getPan(listener);
    CHECK(pan < 0.0f);

    // Doppler should be computable.
    float doppler = src.getDoppler(listener);
    CHECK(doppler > 0.0f);
}

// ============================================================================
// ReverbZone
// ============================================================================
static void test_reverb_zone() {
    std::printf("-- ReverbZone --\n");

    ReverbZone zone;
    zone.id = "cave";
    zone.position = AudioVector3(0, 0, 0);
    zone.radius = 10.0f;
    zone.innerRadius = 2.0f;
    zone.gain = 0.8f;

    // Inside inner radius — full reverb.
    float reverb = zone.getReverbAmount(AudioVector3(0, 0, 1));
    CHECK_NEAR(reverb, 0.8f, 0.001f);

    // Outside outer radius — no reverb.
    reverb = zone.getReverbAmount(AudioVector3(0, 0, 15));
    CHECK_NEAR(reverb, 0.0f, 0.001f);

    // Between inner and outer — partial.
    reverb = zone.getReverbAmount(AudioVector3(0, 0, 6));
    CHECK(reverb > 0.0f && reverb < 0.8f);

    // Contains.
    CHECK(zone.contains(AudioVector3(0, 0, 5)));
    CHECK(!zone.contains(AudioVector3(0, 0, 15)));
}

// ============================================================================
// AudioOcclusion
// ============================================================================
static void test_occlusion() {
    std::printf("-- AudioOcclusion --\n");

    AudioOcclusion occ;

    // No occluders — no occlusion.
    float result = occ.computeOcclusion(
        AudioVector3(0, 0, 0), AudioVector3(0, 0, 10));
    CHECK_NEAR(result, 0.0f, 0.001f);

    // Add a wall between source and listener.
    AudioOcclusion::Occluder wall;
    wall.position = AudioVector3(0, 0, 5);
    wall.radius = 3.0f;
    wall.opacity = 1.0f;
    occ.addOccluder(wall);

    // Source at (0,0,0), listener at (0,0,10), wall at (0,0,5).
    // Wall is on the line, perpendicular distance = 0.
    result = occ.computeOcclusion(
        AudioVector3(0, 0, 0), AudioVector3(0, 0, 10));
    CHECK(result > 0.5f);  // should be heavily occluded

    // Source and listener at same position — no occlusion.
    result = occ.computeOcclusion(
        AudioVector3(0, 0, 0), AudioVector3(0, 0, 0));
    CHECK_NEAR(result, 0.0f, 0.001f);

    // Occluder not on the line.
    AudioOcclusion occ2;
    AudioOcclusion::Occluder far;
    far.position = AudioVector3(10, 10, 5);  // far from the line
    far.radius = 1.0f;
    far.opacity = 1.0f;
    occ2.addOccluder(far);

    result = occ2.computeOcclusion(
        AudioVector3(0, 0, 0), AudioVector3(0, 0, 10));
    CHECK_NEAR(result, 0.0f, 0.001f);
}

// ============================================================================
// AudioEffect
// ============================================================================
static void test_audio_effect() {
    std::printf("-- AudioEffect --\n");

    // Gain effect.
    AudioEffect gain;
    gain.type = AudioEffect::EffectType::Gain;
    gain.gain = 0.5f;
    CHECK_NEAR(gain.apply(1.0f), 0.5f, 0.001f);
    CHECK_NEAR(gain.apply(0.8f), 0.4f, 0.001f);

    // Low-pass filter.
    AudioEffect lp;
    lp.type = AudioEffect::EffectType::LowPass;
    lp.cutoff = 1000.0f;
    // Below cutoff — no attenuation.
    CHECK_NEAR(lp.apply(1.0f, 500.0f), 1.0f, 0.001f);
    // Above cutoff — attenuated.
    CHECK_NEAR(lp.apply(1.0f, 2000.0f), 0.5f, 0.001f);

    // High-pass filter.
    AudioEffect hp;
    hp.type = AudioEffect::EffectType::HighPass;
    hp.cutoff = 1000.0f;
    // Above cutoff — no attenuation.
    CHECK_NEAR(hp.apply(1.0f, 2000.0f), 1.0f, 0.001f);
    // Below cutoff — attenuated.
    CHECK_NEAR(hp.apply(1.0f, 500.0f), 0.5f, 0.001f);

    // Band-pass filter.
    AudioEffect bp;
    bp.type = AudioEffect::EffectType::BandPass;
    bp.bandLow = 500.0f;
    bp.bandHigh = 2000.0f;
    // In band — no attenuation.
    CHECK_NEAR(bp.apply(1.0f, 1000.0f), 1.0f, 0.001f);
    // Below band — attenuated.
    CHECK_NEAR(bp.apply(1.0f, 250.0f), 0.5f, 0.001f);
    // Above band — attenuated.
    CHECK_NEAR(bp.apply(1.0f, 4000.0f), 0.5f, 0.001f);

    // EQ.
    AudioEffect eq;
    eq.type = AudioEffect::EffectType::EQ;
    eq.bassGain = 6.0f;
    eq.midGain = 0.0f;
    eq.highGain = 0.0f;
    // Bass frequency — boosted.
    CHECK(eq.apply(1.0f, 100.0f) > 1.0f);
    // Mid frequency — unchanged.
    CHECK_NEAR(eq.apply(1.0f, 1000.0f), 1.0f, 0.001f);
}

// ============================================================================
// AudioBus
// ============================================================================
static void test_audio_bus() {
    std::printf("-- AudioBus --\n");

    AudioBus bus;
    bus.id = "music";
    bus.volume = 0.8f;

    // No effects — bus volume * input.
    float result = bus.applyEffects(1.0f);
    CHECK_NEAR(result, 0.8f, 0.001f);  // 0.8 * 1.0

    // With gain effect.
    AudioEffect gain;
    gain.type = AudioEffect::EffectType::Gain;
    gain.gain = 0.5f;
    bus.addEffect(gain);

    result = bus.applyEffects(1.0f);
    // 0.8 * 1.0 * 0.5 = 0.4
    CHECK_NEAR(result, 0.4f, 0.001f);

    // Muted.
    bus.muted = true;
    result = bus.applyEffects(1.0f);
    CHECK_NEAR(result, 0.0f, 0.001f);
}

// ============================================================================
// AudioSystem: add and compute
// ============================================================================
static void test_system_basic() {
    std::printf("-- AudioSystem: Basic --\n");

    AudioSystem system;
    system.createBus("master", "", true);

    AudioSource src;
    src.id = "voice";
    src.position = AudioVector3(0, 0, 5);
    src.volume = 1.0f;
    src.minDistance = 1.0f;
    src.maxDistance = 10.0f;
    src.attenuation = AttenuationModel::Linear;
    src.playing = true;
    system.addSource(src);

    CHECK(system.sourceCount() == 1);
    CHECK(system.playingCount() == 1);
    CHECK(system.getSource("voice") != nullptr);
    CHECK(system.getSource("nonexistent") == nullptr);

    // Compute gain.
    float gain = 0.0f, pan = 0.0f;
    system.computeGain("voice", gain, pan);
    CHECK_NEAR(gain, 0.5556f, 0.01f);  // 1.0 * 0.5556 * 1.0 * 1.0
    CHECK_NEAR(pan, 0.0f, 0.001f);  // directly ahead

    // Stop source.
    system.getSource("voice")->stop();
    system.computeGain("voice", gain, pan);
    CHECK_NEAR(gain, 0.0f, 0.001f);

    // Remove source.
    system.removeSource("voice");
    CHECK(system.sourceCount() == 0);
    CHECK(system.getSource("voice") == nullptr);
}

// ============================================================================
// AudioSystem: reverb
// ============================================================================
static void test_system_reverb() {
    std::printf("-- AudioSystem: Reverb --\n");

    AudioSystem system;
    system.createBus("master", "", true);

    ReverbZone zone;
    zone.id = "cave";
    zone.position = AudioVector3(0, 0, 0);
    zone.radius = 10.0f;
    zone.innerRadius = 0.0f;
    zone.gain = 0.6f;
    system.addReverbZone(zone);

    CHECK(system.getReverbZone("cave") != nullptr);
    CHECK(system.getReverbZone("nonexistent") == nullptr);

    // Inside zone — reverb applied (0.6 * (1 - smoothstep(0.5)) = 0.3).
    CHECK_NEAR(system.computeReverb(AudioVector3(0, 0, 5)), 0.3f, 0.01f);

    // Outside zone — no reverb.
    CHECK_NEAR(system.computeReverb(AudioVector3(0, 0, 20)), 0.0f, 0.001f);

    // Source inside zone gets reverb.
    AudioSource src;
    src.id = "echo";
    src.position = AudioVector3(0, 0, 3);
    src.volume = 1.0f;
    src.minDistance = 0.0f;
    src.maxDistance = 50.0f;
    src.attenuation = AttenuationModel::None;
    src.playing = true;
    system.addSource(src);

    system.listener.position = AudioVector3(0, 0, 0);
    float gain = 0.0f, pan = 0.0f;
    system.computeGain("echo", gain, pan);
    // dry = 1.0, wet = 1.0 * 0.4704 * 0.5 = 0.2352, total = 1.2352
    CHECK_NEAR(gain, 1.2352f, 0.01f);
}

// ============================================================================
// AudioSystem: occlusion
// ============================================================================
static void test_system_occlusion() {
    std::printf("-- AudioSystem: Occlusion --\n");

    AudioSystem system;
    system.createBus("master", "", true);

    // Add a wall occluder (partially off the line).
    AudioOcclusion::Occluder wall;
    wall.position = AudioVector3(0.5, 0, 5);
    wall.radius = 2.0f;
    wall.opacity = 0.8f;
    system.occlusion.addOccluder(wall);

    // Source behind the wall.
    AudioSource src;
    src.id = "behind_wall";
    src.position = AudioVector3(0, 0, 2);
    src.volume = 1.0f;
    src.minDistance = 0.0f;
    src.maxDistance = 50.0f;
    src.attenuation = AttenuationModel::None;
    src.playing = true;
    system.addSource(src);

    system.listener.position = AudioVector3(0, 0, 10);
    system.listener.forward = AudioVector3(0, 0, 1);
    system.listener.up = AudioVector3(0, 1, 0);

    float gain = 0.0f, pan = 0.0f;
    system.computeGain("behind_wall", gain, pan);

    // Occluded source should have lower gain than unoccluded.
    CHECK(gain < 1.0f);
    CHECK(gain > 0.0f);
}

// ============================================================================
// AudioSystem: master volume and mute
// ============================================================================
static void test_system_master() {
    std::printf("-- AudioSystem: Master Volume & Mute --\n");

    AudioSystem system;
    system.createBus("master", "", true);

    AudioSource src;
    src.id = "sound";
    src.position = AudioVector3(0, 0, 1);
    src.volume = 1.0f;
    src.minDistance = 0.0f;
    src.maxDistance = 50.0f;
    src.attenuation = AttenuationModel::None;
    src.playing = true;
    system.addSource(src);

    // Default master volume = 1.
    float gain = 0.0f, pan = 0.0f;
    system.computeGain("sound", gain, pan);
    CHECK_NEAR(gain, 1.0f, 0.001f);

    // Set master volume to 0.5.
    system.setMasterVolume(0.5f);
    system.computeGain("sound", gain, pan);
    CHECK_NEAR(gain, 0.5f, 0.001f);

    // Mute.
    system.setMuted(true);
    system.computeGain("sound", gain, pan);
    CHECK_NEAR(gain, 0.0f, 0.001f);

    // Unmute.
    system.setMuted(false);
    system.computeGain("sound", gain, pan);
    CHECK_NEAR(gain, 0.5f, 0.001f);
}

// ============================================================================
// AudioSystem: compute all gains
// ============================================================================
static void test_system_all_gains() {
    std::printf("-- AudioSystem: All Gains --\n");

    AudioSystem system;
    system.createBus("master", "", true);

    // Two sources.
    AudioSource src1;
    src1.id = "left";
    src1.position = AudioVector3(-5, 0, -5);
    src1.volume = 1.0f;
    src1.minDistance = 0.0f;
    src1.maxDistance = 50.0f;
    src1.attenuation = AttenuationModel::None;
    src1.playing = true;
    system.addSource(src1);

    AudioSource src2;
    src2.id = "right";
    src2.position = AudioVector3(5, 0, -5);
    src2.volume = 0.5f;
    src2.minDistance = 0.0f;
    src2.maxDistance = 50.0f;
    src2.attenuation = AttenuationModel::None;
    src2.playing = true;
    system.addSource(src2);

    // Non-playing source.
    AudioSource src3;
    src3.id = "stopped";
    src3.position = AudioVector3(0, 0, -5);
    src3.volume = 1.0f;
    src3.minDistance = 0.0f;
    src3.maxDistance = 50.0f;
    src3.attenuation = AttenuationModel::None;
    src3.playing = false;
    system.addSource(src3);

    system.listener.position = AudioVector3(0, 0, 0);
    system.listener.forward = AudioVector3(0, 0, -1);
    system.listener.up = AudioVector3(0, 1, 0);

    auto gains = system.computeAllGains();
    CHECK(gains.size() == 2);  // only playing sources

    // Find each source.
    bool foundLeft = false, foundRight = false;
    for (const auto& sg : gains) {
        if (sg.sourceId == "left") {
            foundLeft = true;
            CHECK(sg.gain > 0.0f);
            CHECK(sg.pan < 0.0f);  // left
        } else if (sg.sourceId == "right") {
            foundRight = true;
            CHECK(sg.gain > 0.0f && sg.gain <= 0.5f);  // volume 0.5
            CHECK(sg.pan > 0.0f);  // right
        }
    }
    CHECK(foundLeft);
    CHECK(foundRight);

    // Total mix volume.
    float total = system.getTotalMixVolume();
    CHECK(total > 0.0f);
}

// ============================================================================
// AudioSystem: update
// ============================================================================
static void test_system_update() {
    std::printf("-- AudioSystem: Update --\n");

    AudioSystem system;
    system.createBus("master", "", true);

    // Reverb zone.
    ReverbZone zone;
    zone.id = "room";
    zone.position = AudioVector3(0, 0, 0);
    zone.radius = 10.0f;
    zone.innerRadius = 0.0f;
    zone.gain = 0.4f;
    system.addReverbZone(zone);

    AudioSource src;
    src.id = "sound";
    src.position = AudioVector3(0, 0, 5);
    src.volume = 1.0f;
    src.minDistance = 0.0f;
    src.maxDistance = 50.0f;
    src.attenuation = AttenuationModel::None;
    src.playing = true;
    system.addSource(src);

    system.listener.position = AudioVector3(0, 0, 0);
    system.update();

    // After update, source should have reverb set.
    CHECK(system.getSource("sound")->reverb > 0.0f);
}

// ============================================================================
// AudioSystem: clear
// ============================================================================
static void test_system_clear() {
    std::printf("-- AudioSystem: Clear --\n");

    AudioSystem system;
    system.createBus("master", "", true);

    AudioSource src;
    src.id = "temp";
    src.position = AudioVector3(0, 0, 1);
    src.playing = true;
    system.addSource(src);

    ReverbZone zone;
    zone.id = "z";
    system.addReverbZone(zone);

    CHECK(system.sourceCount() == 1);
    CHECK(system.reverbZones.size() == 1);

    system.clear();
    CHECK(system.sourceCount() == 0);
    CHECK(system.reverbZones.empty());
}

// ============================================================================
// Integration: full audio scene
// ============================================================================
static void test_integration_scene() {
    std::printf("-- Integration: Audio Scene --\n");

    AudioSystem system;
    system.createBus("master", "", true);
    system.createBus("music", "master");
    system.createBus("sfx", "master");

    // Set up listener.
    system.setListenerPosition(AudioVector3(0, 0, 0));
    system.setListenerOrientation(AudioVector3(0, 0, -1), AudioVector3(0, 1, 0));

    // Reverb zone: a cave.
    ReverbZone cave;
    cave.id = "cave";
    cave.position = AudioVector3(0, 0, -20);
    cave.radius = 15.0f;
    cave.innerRadius = 3.0f;
    cave.gain = 0.7f;
    system.addReverbZone(cave);

    // Wall occluder between listener and far source.
    AudioOcclusion::Occluder wall;
    wall.position = AudioVector3(0, 0, -8);
    wall.radius = 3.0f;
    wall.opacity = 0.8f;
    system.occlusion.addOccluder(wall);

    // Near source (clear, no reverb).
    AudioSource nearSfx;
    nearSfx.id = "near";
    nearSfx.position = AudioVector3(0, 0, -2);
    nearSfx.volume = 1.0f;
    nearSfx.minDistance = 0.5f;
    nearSfx.maxDistance = 20.0f;
    nearSfx.attenuation = AttenuationModel::Linear;
    nearSfx.playing = true;
    system.addSource(nearSfx);

    // Far source (in cave, behind wall).
    AudioSource farSfx;
    farSfx.id = "far";
    farSfx.position = AudioVector3(0, 0, -18);
    farSfx.volume = 1.0f;
    farSfx.minDistance = 0.5f;
    farSfx.maxDistance = 30.0f;
    farSfx.attenuation = AttenuationModel::Linear;
    farSfx.playing = true;
    system.addSource(farSfx);

    // Left source.
    AudioSource leftSfx;
    leftSfx.id = "left";
    leftSfx.position = AudioVector3(-5, 0, -3);
    leftSfx.volume = 0.7f;
    leftSfx.minDistance = 0.5f;
    leftSfx.maxDistance = 20.0f;
    leftSfx.attenuation = AttenuationModel::Linear;
    leftSfx.playing = true;
    system.addSource(leftSfx);

    system.update();

    // Compute gains.
    auto gains = system.computeAllGains();
    CHECK(gains.size() == 3);

    // Near source should have high gain (close, no occlusion).
    float nearGain = 0.0f;
    for (const auto& sg : gains) {
        if (sg.sourceId == "near") nearGain = sg.gain;
    }
    CHECK(nearGain > 0.5f);

    // Far source should have lower gain (far + occluded).
    float farGain = 0.0f;
    for (const auto& sg : gains) {
        if (sg.sourceId == "far") farGain = sg.gain;
    }
    CHECK(farGain < nearGain);

    // Left source should have negative pan.
    float leftPan = 0.0f;
    for (const auto& sg : gains) {
        if (sg.sourceId == "left") leftPan = sg.pan;
    }
    CHECK(leftPan < 0.0f);

    // Total mix should be positive.
    CHECK(system.getTotalMixVolume() > 0.0f);

    // Mute should zero everything.
    system.setMuted(true);
    CHECK_NEAR(system.getTotalMixVolume(), 0.0f, 0.001f);
    system.setMuted(false);

    // Master volume at 0 should zero everything.
    system.setMasterVolume(0.0f);
    CHECK_NEAR(system.getTotalMixVolume(), 0.0f, 0.001f);
}

int main() {
    std::printf("=== 3D Audio System Tests (Step 31q) ===\n\n");

    test_vector3_basic();
    test_listener_attenuation();
    test_listener_pan();
    test_listener_doppler();
    test_source_volume();
    test_source_pan_doppler();
    test_reverb_zone();
    test_occlusion();
    test_audio_effect();
    test_audio_bus();
    test_system_basic();
    test_system_reverb();
    test_system_occlusion();
    test_system_master();
    test_system_all_gains();
    test_system_update();
    test_system_clear();
    test_integration_scene();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
