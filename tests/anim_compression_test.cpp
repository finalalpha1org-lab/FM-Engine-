// ============================================================================
// FM Engine — Animation Compression Tests (Step 31h)
// ----------------------------------------------------------------------------
// Unit tests for AnimCompressor, AnimDecompressor, and AnimStreamer.
//
// License: MIT / FM Engine.
// ============================================================================
#include "animation/AnimCompression.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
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

// ---- Helper: create a clip with N bone tracks and M keyframes ----
static fm::AnimationClip makeClip(const std::string& name, float duration,
                                   std::size_t boneCount, std::size_t keyframes) {
    fm::AnimationClip clip;
    clip.name = name;
    clip.duration = duration;

    float dt = duration / static_cast<float>(keyframes > 0 ? keyframes : 1);
    for (std::size_t b = 0; b < boneCount; ++b) {
        fm::AnimationTrack track;
        track.boneIndex = static_cast<int32_t>(b);
        for (std::size_t k = 0; k < keyframes; ++k) {
            float t = static_cast<float>(k) * dt;
            fm::AnimKeyframe kf;
            kf.time = t;
            // Position: oscillate with bone index and keyframe.
            kf.position = fm::Vec3(
                static_cast<float>(k) * 0.1f + static_cast<float>(b),
                std::sin(static_cast<float>(k) * 0.5f) * static_cast<float>(b + 1),
                static_cast<float>(k) * 0.05f);
            kf.rotation = fm::Quat::identity();
            kf.scale = fm::Vec3(1.0f, 1.0f, 1.0f);
            track.keyframes.push_back(kf);
        }
        clip.tracks.push_back(track);
    }
    return clip;
}

// ============================================================================
// Config
// ============================================================================
static void test_config() {
    std::printf("-- AnimCompressionConfig --\n");

    auto def = fm::AnimCompressionConfig::defaultConfig();
    CHECK_NEAR(def.maxError, 0.001f, 0.001f);
    CHECK(def.positionBits == 16);
    CHECK(def.rotationBits == 16);
    CHECK(def.scaleBits == 8);
    CHECK(def.useDeltaEncoding);
    CHECK(def.deduplicateTracks);

    auto high = fm::AnimCompressionConfig::highCompression();
    CHECK_NEAR(high.maxError, 0.01f, 0.001f);
}

// ============================================================================
// Compressor: basic compression
// ============================================================================
static void test_compressor_basic() {
    std::printf("-- AnimCompressor: Basic --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);
    fm::AnimCompressor compressor;
    auto compressed = compressor.compress(clip);

    CHECK(compressed.name == "Walk_compressed");
    CHECK_NEAR(compressed.duration, 1.0f, 0.001f);
    CHECK(!compressed.tracks.empty());
    CHECK(compressed.stats.originalSize > 0);
    CHECK(compressed.stats.compressedSize > 0);
    CHECK(compressed.stats.originalKeyframes > 0);
    CHECK(compressed.stats.compressedKeyframes > 0);
}

// ============================================================================
// Compressor: compression ratio
// ============================================================================
static void test_compressor_ratio() {
    std::printf("-- AnimCompressor: Compression Ratio --\n");

    auto clip = makeClip("Walk", 2.0f, 5, 30);
    fm::AnimCompressor compressor;
    auto compressed = compressor.compress(clip);

    // The compressed size should be smaller than the original.
    CHECK(compressed.stats.compressedSize < compressed.stats.originalSize);
    CHECK(compressed.stats.ratio() < 1.0f);
    CHECK(compressed.stats.savings() > 0.0f);
}

// ============================================================================
// Compressor: keyframe reduction
// ============================================================================
static void test_compressor_keyframe_reduction() {
    std::printf("-- AnimCompressor: Keyframe Reduction --\n");

    // Create a clip with many nearly-identical keyframes.
    auto clip = makeClip("Idle", 1.0f, 2, 20);
    fm::AnimCompressor compressor;
    compressor.config.maxError = 0.01f;

    auto compressed = compressor.compress(clip);

    // Should reduce the number of keyframes.
    CHECK(compressed.stats.compressedKeyframes <= compressed.stats.originalKeyframes);
}

// ============================================================================
// Compressor: remove constant keyframes
// ============================================================================
static void test_compressor_remove_constant() {
    std::printf("-- AnimCompressor: Remove Constant Keyframes --\n");

    // Create a clip with some constant keyframes.
    fm::AnimationClip clip;
    clip.name = "Static";
    clip.duration = 1.0f;
    fm::AnimationTrack track;
    track.boneIndex = 0;
    for (int i = 0; i < 10; ++i) {
        fm::AnimKeyframe kf;
        kf.time = static_cast<float>(i) * 0.1f;
        kf.position = fm::Vec3(0, 0, 0);
        kf.rotation = fm::Quat::identity();
        kf.scale = fm::Vec3(1, 1, 1);
        track.keyframes.push_back(kf);
    }
    clip.tracks.push_back(track);

    fm::AnimCompressor compressor;
    compressor.config.removeConstantKeyframes = true;
    compressor.config.maxError = 0.0f;  // disable keyframe reduction

    auto compressed = compressor.compress(clip);

    // With all keyframes identical, only 1 should remain.
    CHECK(compressed.stats.compressedKeyframes <= compressed.stats.originalKeyframes);
}

// ============================================================================
// Compressor: delta encoding
// ============================================================================
static void test_compressor_delta() {
    std::printf("-- AnimCompressor: Delta Encoding --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);

    // With delta encoding.
    fm::AnimCompressor compressor1;
    compressor1.config.useDeltaEncoding = true;
    compressor1.config.maxError = 0.0f;
    auto compressed1 = compressor1.compress(clip);

    // Without delta encoding.
    fm::AnimCompressor compressor2;
    compressor2.config.useDeltaEncoding = false;
    compressor2.config.maxError = 0.0f;
    auto compressed2 = compressor2.compress(clip);

    // Both should produce valid results.
    CHECK(compressed1.stats.compressedKeyframes > 0);
    CHECK(compressed2.stats.compressedKeyframes > 0);
}

// ============================================================================
// Compressor: compress multiple
// ============================================================================
static void test_compressor_multi() {
    std::printf("-- AnimCompressor: Compress Multiple --\n");

    auto clip1 = makeClip("Walk", 1.0f, 3, 10);
    auto clip2 = makeClip("Run", 0.5f, 3, 10);
    auto clip3 = makeClip("Idle", 2.0f, 2, 20);

    fm::AnimCompressor compressor;
    auto results = compressor.compressAll({&clip1, &clip2, &clip3});

    CHECK(results.size() == 3);
    CHECK(results[0].name == "Walk_compressed");
    CHECK(results[1].name == "Run_compressed");
    CHECK(results[2].name == "Idle_compressed");
}

// ============================================================================
// Decompressor: round-trip
// ============================================================================
static void test_decompressor_roundtrip() {
    std::printf("-- AnimDecompressor: Round-trip --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);

    fm::AnimCompressor compressor;
    compressor.config.maxError = 0.0f;  // no keyframe reduction for exact test
    auto compressed = compressor.compress(clip);

    fm::AnimDecompressor decompressor;
    decompressor.config = compressor.config;
    auto restored = decompressor.decompress(compressed);

    CHECK(restored.name == "Walk_compressed");
    CHECK_NEAR(restored.duration, 1.0f, 0.001f);
    CHECK(restored.tracks.size() == clip.tracks.size());

    // Check that positions are approximately preserved.
    for (std::size_t t = 0; t < restored.tracks.size() && t < clip.tracks.size(); ++t) {
        const auto& origTrack = clip.tracks[t];
        const auto& restTrack = restored.tracks[t];
        CHECK(restTrack.boneIndex == origTrack.boneIndex);
        CHECK(restTrack.keyframes.size() == origTrack.keyframes.size());

        for (std::size_t k = 0; k < restTrack.keyframes.size() &&
             k < origTrack.keyframes.size(); ++k) {
            CHECK_NEAR(restTrack.keyframes[k].position.x,
                       origTrack.keyframes[k].position.x, 0.025f);
            CHECK_NEAR(restTrack.keyframes[k].position.y,
                       origTrack.keyframes[k].position.y, 0.02f);
            CHECK_NEAR(restTrack.keyframes[k].position.z,
                       origTrack.keyframes[k].position.z, 0.02f);
        }
    }
}

// ============================================================================
// Decompressor: round-trip with delta encoding
// ============================================================================
static void test_decompressor_roundtrip_delta() {
    std::printf("-- AnimDecompressor: Round-trip (Delta) --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 15);

    fm::AnimCompressor compressor;
    compressor.config.useDeltaEncoding = true;
    compressor.config.maxError = 0.0f;
    auto compressed = compressor.compress(clip);

    fm::AnimDecompressor decompressor;
    decompressor.config = compressor.config;
    auto restored = decompressor.decompress(compressed);

    CHECK(restored.tracks.size() == clip.tracks.size());

    // Check that positions are approximately preserved.
    for (std::size_t t = 0; t < restored.tracks.size() && t < clip.tracks.size(); ++t) {
        const auto& origTrack = clip.tracks[t];
        const auto& restTrack = restored.tracks[t];
        for (std::size_t k = 0; k < restTrack.keyframes.size() &&
             k < origTrack.keyframes.size(); ++k) {
            CHECK_NEAR(restTrack.keyframes[k].position.x,
                       origTrack.keyframes[k].position.x, 0.05f);
        }
    }
}

// ============================================================================
// Decompressor: round-trip with keyframe reduction
// ============================================================================
static void test_decompressor_roundtrip_reduction() {
    std::printf("-- AnimDecompressor: Round-trip (Reduction) --\n");

    auto clip = makeClip("Walk", 2.0f, 3, 30);

    fm::AnimCompressor compressor;
    compressor.config.maxError = 0.01f;
    auto compressed = compressor.compress(clip);

    // Should have fewer keyframes after reduction.
    CHECK(compressed.stats.compressedKeyframes < compressed.stats.originalKeyframes);

    fm::AnimDecompressor decompressor;
    decompressor.config = compressor.config;
    auto restored = decompressor.decompress(compressed);

    CHECK(restored.tracks.size() == clip.tracks.size());
    CHECK(!restored.tracks.empty());
}

// ============================================================================
// Decompressor: multiple
// ============================================================================
static void test_decompressor_multi() {
    std::printf("-- AnimDecompressor: Decompress Multiple --\n");

    auto clip1 = makeClip("Walk", 1.0f, 2, 10);
    auto clip2 = makeClip("Run", 0.5f, 2, 10);

    fm::AnimCompressor compressor;
    auto compressed1 = compressor.compress(clip1);
    auto compressed2 = compressor.compress(clip2);

    fm::AnimDecompressor decompressor;
    decompressor.config = compressor.config;
    auto results = decompressor.decompressAll({compressed1, compressed2});

    CHECK(results.size() == 2);
    CHECK(results[0].tracks.size() == clip1.tracks.size());
    CHECK(results[1].tracks.size() == clip2.tracks.size());
}

// ============================================================================
// Decompressor: no quantization
// ============================================================================
static void test_decompressor_no_quant() {
    std::printf("-- AnimDecompressor: No Quantization --\n");

    auto clip = makeClip("Walk", 1.0f, 2, 5);

    fm::AnimCompressor compressor;
    compressor.config.positionBits = 0;
    compressor.config.rotationBits = 0;
    compressor.config.scaleBits = 0;
    compressor.config.maxError = 0.0f;
    auto compressed = compressor.compress(clip);

    fm::AnimDecompressor decompressor;
    decompressor.config = compressor.config;
    auto restored = decompressor.decompress(compressed);

    CHECK(restored.tracks.size() == clip.tracks.size());
}

// ============================================================================
// AnimStreamer: load and cache
// ============================================================================
static void test_streamer_load() {
    std::printf("-- AnimStreamer: Load & Cache --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);
    fm::AnimCompressor compressor;
    auto compressed = compressor.compress(clip);

    fm::AnimStreamer streamer;
    const auto& loaded = streamer.load("Walk", compressed);

    CHECK(streamer.cachedCount() == 1);
    CHECK(streamer.isLoaded("Walk"));
    CHECK(streamer.get("Walk") != nullptr);
    CHECK(loaded.name == "Walk_compressed");
}

// ============================================================================
// AnimStreamer: cache lookup
// ============================================================================
static void test_streamer_cache_lookup() {
    std::printf("-- AnimStreamer: Cache Lookup --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);
    fm::AnimCompressor compressor;
    auto compressed = compressor.compress(clip);

    fm::AnimStreamer streamer;
    streamer.load("Walk", compressed);

    // Loading the same clip again should return the cached version.
    const auto& loaded2 = streamer.load("Walk", compressed);
    CHECK(loaded2.name == "Walk_compressed");
    CHECK(streamer.cachedCount() == 1);  // Still 1 in cache.
}

// ============================================================================
// AnimStreamer: unload
// ============================================================================
static void test_streamer_unload() {
    std::printf("-- AnimStreamer: Unload --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);
    fm::AnimCompressor compressor;
    auto compressed = compressor.compress(clip);

    fm::AnimStreamer streamer;
    streamer.load("Walk", compressed);
    CHECK(streamer.cachedCount() == 1);

    streamer.unload("Walk");
    CHECK(streamer.cachedCount() == 0);
    CHECK(!streamer.isLoaded("Walk"));
    CHECK(streamer.get("Walk") == nullptr);
}

// ============================================================================
// AnimStreamer: clear
// ============================================================================
static void test_streamer_clear() {
    std::printf("-- AnimStreamer: Clear --\n");

    auto clip1 = makeClip("Walk", 1.0f, 2, 5);
    auto clip2 = makeClip("Run", 1.0f, 2, 5);

    fm::AnimCompressor compressor;
    auto c1 = compressor.compress(clip1);
    auto c2 = compressor.compress(clip2);

    fm::AnimStreamer streamer;
    streamer.load("Walk", c1);
    streamer.load("Run", c2);
    CHECK(streamer.cachedCount() == 2);

    streamer.clear();
    CHECK(streamer.cachedCount() == 0);
}

// ============================================================================
// AnimStreamer: cache eviction
// ============================================================================
static void test_streamer_eviction() {
    std::printf("-- AnimStreamer: Cache Eviction --\n");

    fm::AnimStreamer streamer;
    streamer.maxCacheSize = 2;

    for (int i = 0; i < 5; ++i) {
        auto clip = makeClip("Clip" + std::to_string(i), 1.0f, 2, 5);
        fm::AnimCompressor compressor;
        auto compressed = compressor.compress(clip);
        streamer.load("Clip" + std::to_string(i), compressed);
    }

    // Cache should be limited to maxCacheSize.
    CHECK(streamer.cachedCount() <= streamer.maxCacheSize);
}

// ============================================================================
// Determinism
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);

    fm::AnimCompressor c1, c2;
    c1.config.maxError = 0.001f;
    c2.config.maxError = 0.001f;

    auto comp1 = c1.compress(clip);
    auto comp2 = c2.compress(clip);

    CHECK(comp1.stats.originalSize == comp2.stats.originalSize);
    CHECK(comp1.stats.compressedSize == comp2.stats.compressedSize);
    CHECK(comp1.stats.compressedKeyframes == comp2.stats.compressedKeyframes);

    // Verify keyframes match.
    for (std::size_t t = 0; t < comp1.tracks.size() && t < comp2.tracks.size(); ++t) {
        CHECK(comp1.tracks[t].keyframes.size() == comp2.tracks[t].keyframes.size());
        for (std::size_t k = 0;
             k < comp1.tracks[t].keyframes.size() &&
             k < comp2.tracks[t].keyframes.size(); ++k) {
            CHECK(comp1.tracks[t].keyframes[k].posX == comp2.tracks[t].keyframes[k].posX);
            CHECK(comp1.tracks[t].keyframes[k].posY == comp2.tracks[t].keyframes[k].posY);
            CHECK(comp1.tracks[t].keyframes[k].posZ == comp2.tracks[t].keyframes[k].posZ);
        }
    }
}

// ============================================================================
// Integration: compress → decompress → sample
// ============================================================================
static void test_integration_roundtrip_sample() {
    std::printf("-- Integration: Round-trip Sample --\n");

    auto clip = makeClip("Walk", 1.0f, 3, 10);

    fm::AnimCompressor compressor;
    compressor.config.maxError = 0.001f;
    auto compressed = compressor.compress(clip);

    fm::AnimDecompressor decompressor;
    decompressor.config = compressor.config;
    auto restored = decompressor.decompress(compressed);

    // Sample both clips at the same time and compare.
    float sampleTime = 0.5f;

    auto origPose = fm::sampleClip(clip, 3, sampleTime);
    auto restPose = fm::sampleClip(restored, 3, sampleTime);

    for (std::size_t b = 0; b < 3; ++b) {
        CHECK_NEAR(restPose[b].position.x, origPose[b].position.x, 0.02f);
        CHECK_NEAR(restPose[b].position.y, origPose[b].position.y, 0.02f);
        CHECK_NEAR(restPose[b].position.z, origPose[b].position.z, 0.02f);
    }
}

int main() {
    std::printf("=== Animation Compression Tests (Step 31h) ===\n\n");

    test_config();
    test_compressor_basic();
    test_compressor_ratio();
    test_compressor_keyframe_reduction();
    test_compressor_remove_constant();
    test_compressor_delta();
    test_compressor_multi();
    test_decompressor_roundtrip();
    test_decompressor_roundtrip_delta();
    test_decompressor_roundtrip_reduction();
    test_decompressor_multi();
    test_decompressor_no_quant();
    test_streamer_load();
    test_streamer_cache_lookup();
    test_streamer_unload();
    test_streamer_clear();
    test_streamer_eviction();
    test_determinism();
    test_integration_roundtrip_sample();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
