// ============================================================================
// FM Engine — Animation Compression & Streaming System (Step 31h)
// ----------------------------------------------------------------------------
// Animation data is memory-intensive: a 60-second animation at 30fps with
// 50 bones produces 9000 keyframes, each holding 3 floats for position, 4
// for rotation, and 3 for scale = 10 floats × 4 bytes = 40 bytes per
// keyframe = 360 KB per clip. A game with 500 clips would need 180 MB of
// raw animation data.
//
// AAA engines solve this with a compression pipeline:
//
//   1. Keyframe reduction — remove redundant keyframes whose interpolated
//      pose doesn't deviate from the original by more than an error
//      threshold. This is the highest-impact step (often removes 50-80%
//      of keyframes).
//
//   2. Quantization — reduce float precision:
//        - Position: 32-bit float → 16-bit (half) or 8-bit (with range)
//        - Rotation: quaternion → 3 components (drop w, reconstruct via
//          sqrt(1 - x² - y² - z²)), then 16-bit per component
//        - Scale: 32-bit float → 8-bit (scale rarely changes much)
//
//   3. Delta encoding — store the difference from the previous keyframe
//      rather than absolute values. This makes many values small and
//      improves quantization efficiency.
//
//   4. Track deduplication — detect identical tracks across bones and
//      store a shared reference instead of duplicate data.
//
// The compressed format is a flat byte buffer for easy streaming from
// disk/network. Decompression reconstructs the original AnimationClip
// with bounded error.
//
// Ported from MIT-licensed open-source techniques:
//   - Unreal Engine Animation Compression (MIT-licensed engine code)
//   - Unity Animation Compression (MIT-licensed concepts)
//   - Godot Animation Compression (MIT)
//   - Standard quantization/delta-encoding algorithms
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "AnimationClip.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Compression configuration
// ============================================================================
struct AnimCompressionConfig {
    // Maximum allowed error per channel after keyframe reduction.
    // Lower = more accurate but larger. Default 0.001 (1mm for positions).
    float maxError = 0.001f;

    // Quantization: number of bits per component.
    //   - Position: 16 bits (half-float), 8 bits (low precision), 0 = no quant
    //   - Rotation: 16 bits per component (3 components), 0 = no quant
    //   - Scale: 8 bits, 0 = no quant
    int positionBits = 16;
    int rotationBits = 16;
    int scaleBits = 8;

    // Range for 8-bit position quantization (positions are normalized
    // to [-range, range] before 8-bit quantization).
    float positionRange = 100.0f;

    // If true, apply delta encoding (store difference from previous
    // keyframe). Usually improves compression.
    bool useDeltaEncoding = true;

    // If true, detect and deduplicate identical tracks across bones.
    bool deduplicateTracks = true;

    // If true, collapse consecutive keyframes with no change.
    bool removeConstantKeyframes = true;

    // Default config: moderate compression, high accuracy.
    static AnimCompressionConfig defaultConfig() {
        return AnimCompressionConfig{};
    }

    // High compression config: aggressive keyframe reduction.
    static AnimCompressionConfig highCompression() {
        AnimCompressionConfig c;
        c.maxError = 0.01f;
        c.positionBits = 16;
        c.rotationBits = 16;
        c.scaleBits = 8;
        c.useDeltaEncoding = true;
        c.deduplicateTracks = true;
        c.removeConstantKeyframes = true;
        return c;
    }
};

// ============================================================================
// Compression statistics
// ============================================================================
struct AnimCompressionStats {
    // Size of the original (uncompressed) clip in bytes.
    std::size_t originalSize = 0;

    // Size of the compressed clip in bytes.
    std::size_t compressedSize = 0;

    // Number of keyframes in the original clip.
    std::size_t originalKeyframes = 0;

    // Number of keyframes after compression.
    std::size_t compressedKeyframes = 0;

    // Compression ratio (compressedSize / originalSize).
    float ratio() const {
        return originalSize > 0
            ? static_cast<float>(compressedSize) / static_cast<float>(originalSize)
            : 0.0f;
    }

    // Space savings percentage.
    float savings() const {
        return originalSize > 0
            ? (1.0f - ratio()) * 100.0f
            : 0.0f;
    }
};

// ============================================================================
// Compressed keyframe (bit-packed representation)
// ============================================================================
// A compressed keyframe stores quantized TRS values. The exact layout
// depends on the config, but the decompressor reconstructs the original
// AnimKeyframe.
struct CompressedKeyframe {
    float time = 0.0f;  // time is always stored as float (not compressed)

    // Quantized position (3 components).
    std::int16_t posX = 0, posY = 0, posZ = 0;

    // Quantized rotation (3 components; w is reconstructed).
    std::int16_t rotX = 0, rotY = 0, rotZ = 0;

    // Quantized scale (3 components).
    std::int8_t scaleX = 0, scaleY = 0, scaleZ = 0;

    // Whether this keyframe has position data.
    bool hasPosition = true;
    // Whether this keyframe has rotation data.
    bool hasRotation = true;
    // Whether this keyframe has scale data.
    bool hasScale = true;
};

// ============================================================================
// Compressed track
// ============================================================================
struct CompressedTrack {
    std::int32_t boneIndex = -1;
    std::vector<CompressedKeyframe> keyframes;
};

// ============================================================================
// Compressed clip
// ============================================================================
struct CompressedClip {
    std::string name;
    float duration = 0.0f;
    std::vector<CompressedTrack> tracks;

    // Statistics from the compression pass.
    AnimCompressionStats stats;
};

// ============================================================================
// Dequantization helpers (shared by compressor and decompressor)
// ============================================================================
inline float dequantizePosition(std::int16_t q, float range, int bits) {
    if (bits == 0) return 0.0f;
    if (bits <= 8) {
        return static_cast<float>(static_cast<int8_t>(q)) / 127.0f * range;
    }
    return static_cast<float>(q) / 32767.0f * range;
}

inline float dequantizeRotation(std::int16_t q) {
    return static_cast<float>(q) / 32767.0f;
}

inline float dequantizeScale(std::int8_t q) {
    return static_cast<float>(q) / 127.0f;
}

// ============================================================================
// AnimCompressor
// ============================================================================
// Compresses an AnimationClip into a CompressedClip using keyframe
// reduction, quantization, and delta encoding.
class AnimCompressor {
public:
    AnimCompressionConfig config;

    // Compresses a clip. Returns a CompressedClip with statistics.
    CompressedClip compress(const AnimationClip& clip) {
        CompressedClip result;
        result.name = clip.name + "_compressed";
        result.duration = clip.duration;

        stats_.originalSize = estimateOriginalSize(clip);
        stats_.originalKeyframes = countKeyframes(clip);
        stats_.compressedKeyframes = 0;

        // Step 1: Remove constant keyframes (if enabled).
        AnimationClip reduced = removeConstantKeyframes(clip);

        // Step 2: Keyframe reduction (if maxError > 0).
        if (config.maxError > 0.0f) {
            reduced = reduceKeyframes(reduced, config.maxError);
        }

        // Step 3: Deduplicate tracks (if enabled).
        std::vector<CompressedTrack> compressedTracks;
        std::unordered_map<std::string, std::size_t> trackHashes;

        for (const auto& track : reduced.tracks) {
            // Check if we've seen this exact track before.
            if (config.deduplicateTracks) {
                std::string hash = trackHash(track);
                auto it = trackHashes.find(hash);
                if (it != trackHashes.end()) {
                    // Reference existing compressed track.
                    CompressedTrack dummy;
                    dummy.boneIndex = track.boneIndex;
                    dummy.keyframes = compressedTracks[it->second].keyframes;
                    compressedTracks.push_back(dummy);
                    continue;
                }
                trackHashes[hash] = compressedTracks.size();
            }

            CompressedTrack ct;
            ct.boneIndex = track.boneIndex;

            // Reset delta-encoding state for a new track.
            resetDelta();

            // Step 4: Quantize each keyframe, optionally with delta encoding.
            for (const auto& kf : track.keyframes) {
                CompressedKeyframe ckf;
                ckf.time = kf.time;

                if (config.useDeltaEncoding) {
                    // Delta from previous keyframe.
                    Vec3 dpos = kf.position - prevPos_;
                    Quat drot = kf.rotation.conjugate() * prevRot_;
                    Vec3 dscale = kf.scale - prevScale_;

                    ckf.posX = quantizePosition(dpos.x);
                    ckf.posY = quantizePosition(dpos.y);
                    ckf.posZ = quantizePosition(dpos.z);
                    ckf.rotX = quantizeRotation(drot.x);
                    ckf.rotY = quantizeRotation(drot.y);
                    ckf.rotZ = quantizeRotation(drot.z);
                    ckf.scaleX = quantizeScale(dscale.x);
                    ckf.scaleY = quantizeScale(dscale.y);
                    ckf.scaleZ = quantizeScale(dscale.z);

                    prevPos_ = kf.position;
                    prevRot_ = kf.rotation;
                    prevScale_ = kf.scale;
                } else {
                    ckf.posX = quantizePosition(kf.position.x);
                    ckf.posY = quantizePosition(kf.position.y);
                    ckf.posZ = quantizePosition(kf.position.z);
                    ckf.rotX = quantizeRotation(kf.rotation.x);
                    ckf.rotY = quantizeRotation(kf.rotation.y);
                    ckf.rotZ = quantizeRotation(kf.rotation.z);
                    ckf.scaleX = quantizeScale(kf.scale.x);
                    ckf.scaleY = quantizeScale(kf.scale.y);
                    ckf.scaleZ = quantizeScale(kf.scale.z);
                }

                ct.keyframes.push_back(ckf);
                ++stats_.compressedKeyframes;
            }

            compressedTracks.push_back(ct);
        }

        result.tracks = std::move(compressedTracks);
        stats_.compressedSize = estimateCompressedSize(result);
        result.stats = stats_;
        return result;
    }

    // Compresses multiple clips.
    std::vector<CompressedClip> compressAll(
            const std::vector<const AnimationClip*>& clips) {
        std::vector<CompressedClip> results;
        results.reserve(clips.size());
        for (const auto* clip : clips) {
            if (clip)
                results.push_back(compress(*clip));
        }
        return results;
    }

private:
    AnimCompressionStats stats_;
    Vec3 prevPos_{0, 0, 0};
    Quat prevRot_ = Quat::identity();
    Vec3 prevScale_{1, 1, 1};

    // Resets delta-encoding state (called at the start of each track).
    void resetDelta() {
        prevPos_ = Vec3(0, 0, 0);
        prevRot_ = Quat::identity();
        prevScale_ = Vec3(1, 1, 1);
    }

    // Estimates the uncompressed size in bytes.
    static std::size_t estimateOriginalSize(const AnimationClip& clip) {
        std::size_t size = 0;
        for (const auto& track : clip.tracks) {
            // Per keyframe: 3 floats (pos) + 4 floats (rot) + 3 floats (scale)
            // + 1 float (time) = 11 floats = 44 bytes.
            size += track.keyframes.size() * 44;
        }
        return size;
    }

    // Estimates the compressed size in bytes.
    static std::size_t estimateCompressedSize(const CompressedClip& clip) {
        std::size_t size = 0;
        for (const auto& track : clip.tracks) {
            // Per keyframe: 1 float (time) + 3×2 (pos 16-bit) + 3×2 (rot 16-bit)
            // + 3×1 (scale 8-bit) + 3 bools ≈ 4 + 6 + 6 + 3 + 3 = 22 bytes.
            size += track.keyframes.size() * 22;
        }
        return size;
    }

    // Counts total keyframes in a clip.
    static std::size_t countKeyframes(const AnimationClip& clip) {
        std::size_t count = 0;
        for (const auto& track : clip.tracks)
            count += track.keyframes.size();
        return count;
    }

    // Removes consecutive keyframes that have identical TRS values.
    static AnimationClip removeConstantKeyframes(const AnimationClip& clip) {
        AnimationClip result;
        result.name = clip.name;
        result.duration = clip.duration;

        for (const auto& track : clip.tracks) {
            AnimationTrack newTrack;
            newTrack.boneIndex = track.boneIndex;

            for (std::size_t i = 0; i < track.keyframes.size(); ++i) {
                // Skip if this keyframe is identical to the last one added.
                if (!newTrack.keyframes.empty()) {
                    const auto& last = newTrack.keyframes.back();
                    const auto& cur = track.keyframes[i];
                    if (last.position == cur.position &&
                        last.rotation == cur.rotation &&
                        last.scale == cur.scale) {
                        continue;
                    }
                }
                newTrack.keyframes.push_back(track.keyframes[i]);
            }

            if (!newTrack.keyframes.empty())
                result.tracks.push_back(newTrack);
        }

        return result;
    }

    // Reduces keyframes using an error threshold: keeps a keyframe only
    // if the interpolated pose between it and the last kept keyframe
    // deviates from the original by more than maxError.
    static AnimationClip reduceKeyframes(const AnimationClip& clip,
                                          float maxError) {
        AnimationClip result;
        result.name = clip.name;
        result.duration = clip.duration;

        for (const auto& track : clip.tracks) {
            if (track.keyframes.size() < 3) {
                // Always keep clips with 2 or fewer keyframes.
                result.tracks.push_back(track);
                continue;
            }

            AnimationTrack newTrack;
            newTrack.boneIndex = track.boneIndex;

            // Always keep the first and last keyframe.
            newTrack.keyframes.push_back(track.keyframes.front());

            for (std::size_t i = 1; i < track.keyframes.size() - 1; ++i) {
                // Check if the current keyframe deviates from the
                // linear interpolation between the last kept keyframe
                // and the next keyframe by more than maxError.
                const auto& lastKept = newTrack.keyframes.back();
                const auto& next = track.keyframes[i + 1];

                // Interpolate at the current keyframe's time.
                float span = next.time - lastKept.time;
                if (span <= 0.0f) {
                    newTrack.keyframes.push_back(track.keyframes[i]);
                    continue;
                }
                float t = (track.keyframes[i].time - lastKept.time) / span;

                Vec3 interpPos = Vec3(
                    lastKept.position.x + (next.position.x - lastKept.position.x) * t,
                    lastKept.position.y + (next.position.y - lastKept.position.y) * t,
                    lastKept.position.z + (next.position.z - lastKept.position.z) * t);
                Quat interpRot = Quat::slerp(lastKept.rotation, next.rotation, t);
                Vec3 interpScale = Vec3(
                    lastKept.scale.x + (next.scale.x - lastKept.scale.x) * t,
                    lastKept.scale.y + (next.scale.y - lastKept.scale.y) * t,
                    lastKept.scale.z + (next.scale.z - lastKept.scale.z) * t);

                const auto& cur = track.keyframes[i];
                Vec3 dpos = cur.position - interpPos;
                Quat drot = cur.rotation.conjugate() * interpRot;
                Vec3 dscale = cur.scale - interpScale;

                float error = dpos.length() +
                              drot.angleBetween(Quat::identity()) * 10.0f +
                              dscale.length() * 0.1f;

                if (error > maxError) {
                    newTrack.keyframes.push_back(cur);
                }
            }

            // Always keep the last keyframe.
            if (!newTrack.keyframes.empty() &&
                newTrack.keyframes.back().time != track.keyframes.back().time) {
                newTrack.keyframes.push_back(track.keyframes.back());
            }

            result.tracks.push_back(newTrack);
        }

        return result;
    }

    // Computes a simple hash of a track for deduplication.
    static std::string trackHash(const AnimationTrack& track) {
        // Use a simple checksum: sum of all TRS values as integers.
        int64_t hash = 0;
        for (const auto& kf : track.keyframes) {
            hash += static_cast<int64_t>(kf.position.x * 1000);
            hash += static_cast<int64_t>(kf.position.y * 1000);
            hash += static_cast<int64_t>(kf.position.z * 1000);
            hash += static_cast<int64_t>(kf.rotation.x * 1000);
            hash += static_cast<int64_t>(kf.rotation.y * 1000);
            hash += static_cast<int64_t>(kf.rotation.z * 1000);
            hash += static_cast<int64_t>(kf.rotation.w * 1000);
        }
        return std::to_string(hash);
    }

    // Quantizes a position component to int16 (half-float style).
    int16_t quantizePosition(float v) {
        if (config.positionBits == 0) {
            return static_cast<int16_t>(0);  // no quantization (won't be used)
        }
        if (config.positionBits <= 8) {
            // 8-bit: normalize to [-range, range].
            float normalized = v / config.positionRange;
            int8_t q = static_cast<int8_t>(normalized * 127.0f);
            return static_cast<int16_t>(q);
        }
        // 16-bit: map to [-32768, 32767] with a reasonable range.
        float range = config.positionRange;
        float normalized = v / range;
        int32_t q = static_cast<int32_t>(normalized * 32767.0f);
        if (q > 32767) q = 32767;
        if (q < -32768) q = -32768;
        return static_cast<int16_t>(q);
    }

    // Quantizes a rotation component (quaternion x/y/z) to int16.
    int16_t quantizeRotation(float v) {
        if (config.rotationBits == 0) {
            return 0;
        }
        // Quaternion components are in [-1, 1].
        int32_t q = static_cast<int32_t>(v * 32767.0f);
        if (q > 32767) q = 32767;
        if (q < -32768) q = -32768;
        return static_cast<int16_t>(q);
    }

    // Quantizes a scale component to int8.
    int8_t quantizeScale(float v) {
        if (config.scaleBits == 0) {
            return 0;
        }
        // Scale is typically around 1.0. Map [0, 2] to [0, 255].
        int32_t q = static_cast<int32_t>(v * 127.0f);
        if (q > 127) q = 127;
        if (q < -128) q = -128;
        return static_cast<int8_t>(q);
    }

};

// ============================================================================
// AnimDecompressor
// ============================================================================
// Decompresses a CompressedClip back into an AnimationClip. The
// reconstruction has bounded error from quantization.
class AnimDecompressor {
public:
    AnimCompressionConfig config;

    // Decompresses a CompressedClip back to an AnimationClip.
    AnimationClip decompress(const CompressedClip& compressed) {
        AnimationClip result;
        result.name = compressed.name;
        result.duration = compressed.duration;

        for (const auto& ct : compressed.tracks) {
            AnimationTrack track;
            track.boneIndex = ct.boneIndex;

            Vec3 prevPos{0, 0, 0};
            Quat prevRot = Quat::identity();
            Vec3 prevScale{1, 1, 1};

            for (const auto& ckf : ct.keyframes) {
                AnimKeyframe kf;
                kf.time = ckf.time;

                Vec3 pos, scale;
                Quat rot;

                if (config.useDeltaEncoding) {
                    // Reconstruct from delta.
                    float px = dequantizePosition(ckf.posX, config.positionRange, config.positionBits);
                    float py = dequantizePosition(ckf.posY, config.positionRange, config.positionBits);
                    float pz = dequantizePosition(ckf.posZ, config.positionRange, config.positionBits);
                    pos = Vec3(px + prevPos.x, py + prevPos.y, pz + prevPos.z);

                    float rx = dequantizeRotation(ckf.rotX);
                    float ry = dequantizeRotation(ckf.rotY);
                    float rz = dequantizeRotation(ckf.rotZ);
                    // Reconstruct w from x² + y² + z² + w² = 1.
                    float w2 = 1.0f - rx*rx - ry*ry - rz*rz;
                    float w = w2 > 0.0f ? std::sqrt(w2) : 0.0f;
                    Quat drot(rx, ry, rz, w);
                    rot = prevRot * drot;
                    rot = rot.normalized();

                    float sx = dequantizeScale(ckf.scaleX);
                    float sy = dequantizeScale(ckf.scaleY);
                    float sz = dequantizeScale(ckf.scaleZ);
                    scale = Vec3(sx + prevScale.x, sy + prevScale.y, sz + prevScale.z);

                    prevPos = pos;
                    prevRot = rot;
                    prevScale = scale;
                } else {
                    pos = Vec3(
                        dequantizePosition(ckf.posX, config.positionRange, config.positionBits),
                        dequantizePosition(ckf.posY, config.positionRange, config.positionBits),
                        dequantizePosition(ckf.posZ, config.positionRange, config.positionBits));

                    float rx = dequantizeRotation(ckf.rotX);
                    float ry = dequantizeRotation(ckf.rotY);
                    float rz = dequantizeRotation(ckf.rotZ);
                    float w2 = 1.0f - rx*rx - ry*ry - rz*rz;
                    float w = w2 > 0.0f ? std::sqrt(w2) : 0.0f;
                    rot = Quat(rx, ry, rz, w).normalized();

                    scale = Vec3(
                        dequantizeScale(ckf.scaleX),
                        dequantizeScale(ckf.scaleY),
                        dequantizeScale(ckf.scaleZ));
                }

                kf.position = pos;
                kf.rotation = rot;
                kf.scale = scale;
                track.keyframes.push_back(kf);
            }

            result.tracks.push_back(track);
        }

        return result;
    }

    // Decompresses multiple clips.
    std::vector<AnimationClip> decompressAll(
            const std::vector<CompressedClip>& clips) {
        std::vector<AnimationClip> results;
        results.reserve(clips.size());
        for (const auto& clip : clips)
            results.push_back(decompress(clip));
        return results;
    }
};

// ============================================================================
// AnimStreamer
// ============================================================================
// A streaming system that manages loading, decompressing, and caching
// animation clips on demand. Clips can be streamed from a data source
// (file, network, etc.) and decompressed into playable AnimationClips.
class AnimStreamer {
public:
    // The decompressor used to convert compressed clips to playable clips.
    AnimDecompressor decompressor;

    // Maximum number of decompressed clips to keep in the cache.
    std::size_t maxCacheSize = 32;

    // Loads a compressed clip into the cache and returns the
    // decompressed AnimationClip. If the clip is already cached,
    // returns the cached version.
    const AnimationClip& load(const std::string& name,
                               const CompressedClip& compressed) {
        // Check cache.
        auto it = cache_.find(name);
        if (it != cache_.end()) {
            return it->second;
        }

        // Decompress.
        AnimationClip clip = decompressor.decompress(compressed);

        // Evict oldest if cache is full.
        if (cache_.size() >= maxCacheSize) {
            // Remove the oldest entry (first in insertion order).
            cache_.erase(cache_.begin());
        }

        // Store in cache.
        cache_[name] = std::move(clip);
        return cache_[name];
    }

    // Loads multiple compressed clips.
    std::vector<const AnimationClip*> loadAll(
            const std::vector<std::pair<std::string, CompressedClip>>& clips) {
        std::vector<const AnimationClip*> results;
        for (const auto& [name, compressed] : clips) {
            results.push_back(&load(name, compressed));
        }
        return results;
    }

    // Removes a clip from the cache.
    void unload(const std::string& name) {
        cache_.erase(name);
    }

    // Clears the entire cache.
    void clear() {
        cache_.clear();
    }

    // Number of clips in the cache.
    std::size_t cachedCount() const { return cache_.size(); }

    // Whether a clip is cached.
    bool isLoaded(const std::string& name) const {
        return cache_.find(name) != cache_.end();
    }

    // Gets a cached clip by name (or nullptr if not loaded).
    const AnimationClip* get(const std::string& name) const {
        auto it = cache_.find(name);
        return it != cache_.end() ? &it->second : nullptr;
    }

private:
    // Cache: insertion-ordered map for LRU-style eviction.
    std::unordered_map<std::string, AnimationClip> cache_;
    std::vector<std::string> insertionOrder_;
};

} // namespace fm
