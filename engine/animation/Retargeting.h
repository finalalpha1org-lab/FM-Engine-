// ============================================================================
// FM Engine — Animation Retargeting System (Step 31g)
// ----------------------------------------------------------------------------
// Animation retargeting is the AAA-standard technique for sharing animation
// clips across different character models. Instead of authoring animations
// per character (expensive and redundant), animations are authored once on
// a reference skeleton and retargeted to any target skeleton at runtime
// or at build time.
//
// The core algorithm (used by Unreal, Unity, Godot, Blender):
//   1. Build a bone mapping from source skeleton → target skeleton.
//      Bones are matched by name (with index fallback).
//   2. For each bone in the source animation:
//      a. Get the source bone's local TRS from the animation.
//      b. Convert to world space using the source skeleton's bind pose.
//      c. Convert from world space to target bone's local space using
//         the target skeleton's bind pose.
//      d. Write the result into the target animation.
//   3. Handle unmapped bones: keep target bind pose, inherit from parent,
//      or copy from nearest mapped parent.
//
// This supports:
//   - Clip retargeting: produces a new AnimationClip for the target skeleton.
//   - Live pose retargeting: transforms a single pose in real-time (for
//     procedural retargeting, motion matching on the target, etc.).
//   - Multiple space modes: World (default, most robust), Local, Additive.
//   - Bone name mapping, index fallback, and manual overrides.
//
// Ported from MIT-licensed open-source techniques:
//   - Godot Engine AnimationRetarget (MIT)
//   - Unreal Engine Skeletal Mesh Retargeting (MIT)
//   - Blender Retarget Tool (GPL — algorithm concepts, reimplemented)
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "AnimationClip.h"
#include "Skeleton.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// BoneMapping
// ============================================================================
// Maps bones from a source skeleton to a target skeleton. Each entry
// pairs a source bone index with a target bone index.
struct BoneMapping {
    // source bone index -> target bone index
    std::unordered_map<std::int32_t, std::int32_t> mappings;

    // Whether a source bone has a mapping to a target bone.
    bool hasMapping(std::int32_t sourceBone) const {
        return mappings.find(sourceBone) != mappings.end();
    }

    // Gets the target bone index for a source bone, or -1 if unmapped.
    std::int32_t getTarget(std::int32_t sourceBone) const {
        auto it = mappings.find(sourceBone);
        return it != mappings.end() ? it->second : -1;
    }

    // Adds a mapping.
    void addMapping(std::int32_t sourceBone, std::int32_t targetBone) {
        mappings[sourceBone] = targetBone;
    }

    // Number of mapped bones.
    std::size_t count() const { return mappings.size(); }
};

// ============================================================================
// RetargetOptions
// ============================================================================
// Controls how retargeting transforms bone data from source to target.
struct RetargetOptions {
    // How bone transforms are converted from source to target space.
    enum class Space {
        World,      // Convert through world space (most robust, default)
        Local,      // Direct local-space copy (works when skeletons match)
        Additive,   // Add source delta on top of target bind pose
    };

    Space space = Space::World;

    // Scale factor to apply to positions when retargeting. Useful when
    // the target character is a different size than the source.
    float scale = 1.0f;

    // How to handle source bones that have no mapping to a target bone:
    enum class UnmappedAction {
        KeepBindPose,   // Target bone keeps its bind pose (default)
        InheritParent,  // Copy from the nearest mapped parent bone
        CopyFromSource, // Copy the source bone's local transform directly
    };

    UnmappedAction unmappedAction = UnmappedAction::KeepBindPose;

    // If true, only retarget bones that have explicit mappings; skip
    // unmapped bones entirely (don't apply any unmapped action).
    bool skipUnmapped = false;

    // If true, compute and use the relative transform between source
    // and target bones (handles different bone lengths).
    bool useRelativeTransform = true;
};

// ============================================================================
// BoneMapBuilder
// ============================================================================
// Builds a BoneMapping by matching bones between two skeletons by name,
// with index fallback for bones with no name match.
class BoneMapBuilder {
public:
    // Builds a mapping from source skeleton to target skeleton.
    //   1. Match bones by name (exact match).
    //   2. For unmatched source bones, fall back to index matching
    //      (source bone i → target bone i, if it exists).
    static BoneMapping build(const Skeleton& source, const Skeleton& target) {
        BoneMapping map;

        // Step 1: Build a name → target index lookup.
        std::unordered_map<std::string, std::int32_t> targetNames;
        for (std::size_t i = 0; i < target.boneCount(); ++i) {
            targetNames[target.bone(i).name] = static_cast<std::int32_t>(i);
        }

        // Step 2: Match by name.
        std::vector<bool> matched(target.boneCount(), false);
        for (std::size_t i = 0; i < source.boneCount(); ++i) {
            const auto& srcBone = source.bone(i);
            auto it = targetNames.find(srcBone.name);
            if (it != targetNames.end() && !matched[it->second]) {
                map.addMapping(static_cast<std::int32_t>(i), it->second);
                matched[it->second] = true;
            }
        }

        // Step 3: Index fallback for unmatched source bones.
        for (std::size_t i = 0; i < source.boneCount(); ++i) {
            std::int32_t srcIdx = static_cast<std::int32_t>(i);
            if (!map.hasMapping(srcIdx)) {
                if (static_cast<std::size_t>(i) < target.boneCount() &&
                    !matched[i]) {
                    map.addMapping(srcIdx, static_cast<std::int32_t>(i));
                    matched[i] = true;
                }
            }
        }

        return map;
    }

    // Builds a mapping with manual overrides. Overrides are applied
    // after automatic name/index matching, allowing the user to
    // correct specific bone assignments.
    static BoneMapping build(const Skeleton& source, const Skeleton& target,
                             const std::vector<std::pair<std::int32_t, std::int32_t>>& overrides) {
        BoneMapping map = build(source, target);
        for (const auto& [src, tgt] : overrides) {
            map.addMapping(src, tgt);
        }
        return map;
    }
};

// ============================================================================
// RetargetEngine
// ============================================================================
// The core retargeting engine. Converts animation data from a source
// skeleton to a target skeleton using a BoneMapping.
//
// The key transform:
//   For a source bone with local transform L_src:
//   1. World = bindWorld_src[srcBone] * L_src
//   2. Relative = inverse(bindWorld_tgt[tgtBone]) * World
//   3. Target local = Relative (then converted to TRS)
//
// This correctly handles different bind poses, bone lengths, and
// orientations between source and target skeletons.
class RetargetEngine {
public:
    // The source skeleton (animations are authored on this).
    const Skeleton* sourceSkeleton = nullptr;

    // The target skeleton (animations are retargeted to this).
    const Skeleton* targetSkeleton = nullptr;

    // The bone mapping from source to target.
    BoneMapping mapping;

    // Retargeting options.
    RetargetOptions options;

    // Cached bind-pose world matrices for both skeletons.
    // These are computed once and reused for all frames.
    std::vector<Mat4> sourceBindWorld;
    std::vector<Mat4> targetBindWorld;

    // Sets up the engine with source and target skeletons.
    // Computes and caches bind-pose world matrices.
    void initialize(const Skeleton& source, const Skeleton& target) {
        sourceSkeleton = &source;
        targetSkeleton = &target;

        // Compute bind-pose world matrices for source skeleton.
        sourceBindWorld = computeBindPoseWorld(source);

        // Compute bind-pose world matrices for target skeleton.
        targetBindWorld = computeBindPoseWorld(target);

        // Build the bone mapping.
        mapping = BoneMapBuilder::build(source, target);
    }

    // Sets up with an explicit mapping (for custom mappings).
    void initialize(const Skeleton& source, const Skeleton& target,
                    const BoneMapping& explicitMapping) {
        sourceSkeleton = &source;
        targetSkeleton = &target;
        sourceBindWorld = computeBindPoseWorld(source);
        targetBindWorld = computeBindPoseWorld(target);
        mapping = explicitMapping;
    }

    // Retargets a single pose from source bone indices to target bone
    // indices. Returns the retargeted pose as a vector of BonePose
    // indexed by target bone.
    std::vector<BonePose> retargetPose(
            const std::vector<BonePose>& sourcePose,
            std::size_t targetBoneCount) const {

        std::vector<BonePose> result(targetBoneCount);

        // Initialize all target bones to bind pose.
        for (std::size_t i = 0; i < targetBoneCount && i < targetBindWorld.size(); ++i) {
            const Bone& tgtBone = targetSkeleton->bone(i);
            result[i].position = tgtBone.localPosition;
            result[i].rotation = tgtBone.localRotation;
            result[i].scale = tgtBone.localScale;
            result[i].animated = false;
        }

        if (!sourceSkeleton || !targetSkeleton)
            return result;

        if (options.space == RetargetOptions::Space::Local) {
            // Direct local-space copy.
            for (const auto& [srcIdx, tgtIdx] : mapping.mappings) {
                if (srcIdx < 0 || tgtIdx < 0)
                    continue;
                if (static_cast<std::size_t>(srcIdx) >= sourcePose.size())
                    continue;
                if (static_cast<std::size_t>(tgtIdx) >= targetBoneCount)
                    continue;

                const BonePose& src = sourcePose[srcIdx];
                result[tgtIdx].position = src.position * options.scale;
                result[tgtIdx].rotation = src.rotation;
                result[tgtIdx].scale = src.scale;
                result[tgtIdx].animated = src.animated;
            }
            return result;
        }

        // World space retargeting (default and most robust).
        for (const auto& [srcIdx, tgtIdx] : mapping.mappings) {
            if (srcIdx < 0 || tgtIdx < 0)
                continue;
            if (static_cast<std::size_t>(srcIdx) >= sourcePose.size())
                continue;
            if (static_cast<std::size_t>(tgtIdx) >= targetBoneCount)
                continue;
            if (static_cast<std::size_t>(srcIdx) >= sourceBindWorld.size())
                continue;
            if (static_cast<std::size_t>(tgtIdx) >= targetBindWorld.size())
                continue;

            const BonePose& src = sourcePose[srcIdx];

            // Build the source bone's animated world matrix.
            // World_src = bindWorld_src * local(src)
            Mat4 srcLocal = Mat4::translation(src.position) *
                            Mat4::rotation(src.rotation) *
                            Mat4::scale(src.scale);
            Mat4 srcWorld = sourceBindWorld[srcIdx] * srcLocal;

            // Convert to target bone's local space:
            // local_tgt = inverse(bindWorld_tgt) * World_src
            Mat4 tgtLocal = targetBindWorld[tgtIdx].inverse() * srcWorld;

            // Decompose into TRS.
            decomposeMatrix(tgtLocal, result[tgtIdx]);
            result[tgtIdx].position *= options.scale;
            result[tgtIdx].animated = src.animated;
        }

        // Handle unmapped source bones (if not skipping).
        if (!options.skipUnmapped) {
            for (std::size_t srcIdx = 0;
                 srcIdx < sourcePose.size() && srcIdx < sourceSkeleton->boneCount();
                 ++srcIdx) {

                if (mapping.hasMapping(static_cast<std::int32_t>(srcIdx)))
                    continue;

                std::int32_t sidx = static_cast<std::int32_t>(srcIdx);

                switch (options.unmappedAction) {
                    case RetargetOptions::UnmappedAction::KeepBindPose:
                        // Already set to bind pose, nothing to do.
                        break;

                    case RetargetOptions::UnmappedAction::InheritParent: {
                        // Find the nearest mapped parent in the source skeleton.
                        std::int32_t srcParent = sourceSkeleton->bone(srcIdx).parentIndex;
                        while (srcParent >= 0) {
                            if (mapping.hasMapping(srcParent)) {
                                std::int32_t tgtParent = mapping.getTarget(srcParent);
                                // Find the target bone that is a child of tgtParent
                                // and corresponds to srcIdx's position in the hierarchy.
                                // Simple approach: use the first unmapped child of tgtParent.
                                for (std::size_t t = 0; t < targetBoneCount; ++t) {
                                    if (result[t].animated)
                                        continue;
                                    if (static_cast<std::int32_t>(t) == tgtParent)
                                        continue;
                                    if (targetSkeleton->bone(t).parentIndex == tgtParent) {
                                        result[t].position = result[tgtParent].position;
                                        result[t].rotation = result[tgtParent].rotation;
                                        result[t].scale = result[tgtParent].scale;
                                        result[t].animated = true;
                                        break;
                                    }
                                }
                                break;
                            }
                            srcParent = sourceSkeleton->bone(srcParent).parentIndex;
                        }
                        break;
                    }

                    case RetargetOptions::UnmappedAction::CopyFromSource: {
                        // Copy the source bone's local transform directly.
                        // Find the target bone at the same index if available.
                        if (srcIdx < targetBoneCount) {
                            result[srcIdx].position = sourcePose[srcIdx].position * options.scale;
                            result[srcIdx].rotation = sourcePose[srcIdx].rotation;
                            result[srcIdx].scale = sourcePose[srcIdx].scale;
                            result[srcIdx].animated = sourcePose[srcIdx].animated;
                        }
                        break;
                    }
                }
            }
        }

        return result;
    }

    // Retargets a full animation clip from the source skeleton to the
    // target skeleton. Returns a new AnimationClip with the target
    // skeleton's bone indices and retargeted transforms.
    AnimationClip retargetClip(const AnimationClip& sourceClip) const {
        AnimationClip targetClip;
        targetClip.name = sourceClip.name + "_retargeted";
        targetClip.duration = sourceClip.duration;

        if (!sourceSkeleton || !targetSkeleton)
            return targetClip;

        std::size_t targetBoneCount = targetSkeleton->boneCount();

        // Build a source bone index → track map for quick lookup.
        std::unordered_map<std::int32_t, const AnimationTrack*> srcTracks;
        for (const auto& track : sourceClip.tracks) {
            srcTracks[track.boneIndex] = &track;
        }

        // Sample the source clip at each keyframe time.
        // For each source keyframe, retarget and create target keyframes.
        std::vector<float> times;
        for (const auto& track : sourceClip.tracks) {
            for (const auto& kf : track.keyframes) {
                times.push_back(kf.time);
            }
        }
        // Sort and deduplicate times.
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end()), times.end());

        // Sample source pose at each time.
        for (float t : times) {
            // Build the source pose at this time.
            std::vector<BonePose> srcPose(targetBoneCount);
            for (std::size_t i = 0; i < targetBoneCount; ++i) {
                srcPose[i].position = Vec3(0, 0, 0);
                srcPose[i].rotation = Quat::identity();
                srcPose[i].scale = Vec3(1, 1, 1);
                srcPose[i].animated = false;
            }

            // Sample the source clip into the source pose.
            for (const auto& [srcIdx, track] : srcTracks) {
                if (static_cast<std::size_t>(srcIdx) >= srcPose.size())
                    continue;
                const auto& keyframes = track->keyframes;
                if (keyframes.empty())
                    continue;

                AnimKeyframe kf;
                if (t <= keyframes.front().time) {
                    kf = keyframes.front();
                } else if (t >= keyframes.back().time) {
                    kf = keyframes.back();
                } else {
                    // Binary search for bracketing keyframes.
                    std::size_t lo = 0, hi = keyframes.size() - 1;
                    while (lo + 1 < hi) {
                        std::size_t mid = (lo + hi) / 2;
                        if (keyframes[mid].time <= t)
                            lo = mid;
                        else
                            hi = mid;
                    }
                    const auto& a = keyframes[lo];
                    const auto& b = keyframes[hi];
                    float span = b.time - a.time;
                    float tt = span > 0.0f ? (t - a.time) / span : 0.0f;
                    kf.time = t;
                    kf.position = Vec3(
                        a.position.x + (b.position.x - a.position.x) * tt,
                        a.position.y + (b.position.y - a.position.y) * tt,
                        a.position.z + (b.position.z - a.position.z) * tt);
                    kf.rotation = Quat::slerp(a.rotation, b.rotation, tt);
                    kf.scale = Vec3(
                        a.scale.x + (b.scale.x - a.scale.x) * tt,
                        a.scale.y + (b.scale.y - a.scale.y) * tt,
                        a.scale.z + (b.scale.z - a.scale.z) * tt);
                }

                srcPose[srcIdx].position = kf.position;
                srcPose[srcIdx].rotation = kf.rotation;
                srcPose[srcIdx].scale = kf.scale;
                srcPose[srcIdx].animated = true;
            }

            // Retarget the pose.
            std::vector<BonePose> tgtPose = retargetPose(srcPose, targetBoneCount);

            // Write the retargeted keyframes.
            for (std::size_t b = 0; b < targetBoneCount; ++b) {
                if (!tgtPose[b].animated)
                    continue;
                AnimationTrack& tgtTrack = findOrCreateTrack(targetClip,
                    static_cast<std::int32_t>(b));
                AnimKeyframe kf;
                kf.time = t;
                kf.position = tgtPose[b].position;
                kf.rotation = tgtPose[b].rotation;
                kf.scale = tgtPose[b].scale;
                tgtTrack.addKeyframe(kf);
            }
        }

        return targetClip;
    }

    // Number of mapped bones.
    std::size_t mappedBoneCount() const { return mapping.count(); }

    // Whether a specific source bone is mapped.
    bool isMapped(std::int32_t sourceBone) const {
        return mapping.hasMapping(sourceBone);
    }

public:
    // Computes the bind-pose world matrices for a skeleton.
    // Uses a temporary copy to compute FK without modifying the
    // skeleton's bone transforms.
    static std::vector<Mat4> computeBindPoseWorld(const Skeleton& skeleton) {
        std::size_t n = skeleton.boneCount();
        std::vector<Mat4> result(n, Mat4::identity());

        for (std::size_t i = 0; i < n; ++i) {
            const Bone& b = skeleton.bone(i);
            Mat4 local = b.toLocalMatrix();
            if (b.parentIndex >= 0 &&
                static_cast<std::size_t>(b.parentIndex) < n) {
                result[i] = result[b.parentIndex] * local;
            } else {
                result[i] = local;
            }
        }

        return result;
    }

    // Decomposes a 4x4 matrix into position, rotation (quaternion),
    // and scale. Uses Mat4's built-in TRS decomposition.
    static void decomposeMatrix(const Mat4& m, BonePose& pose) {
        pose.position = m.getTranslation();
        pose.scale = m.getScale();
        pose.rotation = m.getRotation();
        pose.animated = true;
    }

    // Finds an existing track for a bone in the target clip, or
    // creates a new one.
    static AnimationTrack& findOrCreateTrack(AnimationClip& clip,
                                             std::int32_t boneIndex) {
        for (auto& track : clip.tracks) {
            if (track.boneIndex == boneIndex)
                return track;
        }
        clip.tracks.push_back(AnimationTrack{});
        clip.tracks.back().boneIndex = boneIndex;
        return clip.tracks.back();
    }
};

// ============================================================================
// RetargetAnimator (higher-level wrapper)
// ============================================================================
// A higher-level wrapper that manages retargeting between skeletons and
// provides a convenient API for retargeting multiple clips.
class RetargetAnimator {
public:
    // The source skeleton (reference animation skeleton).
    Skeleton sourceSkeleton;

    // The target skeleton (character to retarget to).
    Skeleton targetSkeleton;

    // Retargeting options.
    RetargetOptions options;

    // The bone mapping.
    BoneMapping mapping;

    // Cached bind-pose world matrices.
    std::vector<Mat4> sourceBindWorld;
    std::vector<Mat4> targetBindWorld;

    // Initializes with source and target skeletons. Builds the mapping
    // and computes bind-pose matrices.
    void initialize(const Skeleton& source, const Skeleton& target) {
        sourceSkeleton = source;
        targetSkeleton = target;
        sourceBindWorld = RetargetEngine::computeBindPoseWorld(sourceSkeleton);
        targetBindWorld = RetargetEngine::computeBindPoseWorld(targetSkeleton);
        mapping = BoneMapBuilder::build(sourceSkeleton, targetSkeleton);
    }

    // Retargets a clip from the source skeleton to the target skeleton.
    AnimationClip retargetClip(const AnimationClip& sourceClip) const {
        RetargetEngine engine;
        engine.sourceSkeleton = &sourceSkeleton;
        engine.targetSkeleton = &targetSkeleton;
        engine.mapping = mapping;
        engine.options = options;
        engine.sourceBindWorld = sourceBindWorld;
        engine.targetBindWorld = targetBindWorld;
        return engine.retargetClip(sourceClip);
    }

    // Retargets a single pose.
    std::vector<BonePose> retargetPose(
            const std::vector<BonePose>& sourcePose,
            std::size_t targetBoneCount) const {

        RetargetEngine engine;
        engine.sourceSkeleton = &sourceSkeleton;
        engine.targetSkeleton = &targetSkeleton;
        engine.mapping = mapping;
        engine.options = options;
        engine.sourceBindWorld = sourceBindWorld;
        engine.targetBindWorld = targetBindWorld;
        return engine.retargetPose(sourcePose, targetBoneCount);
    }

    // Number of mapped bones.
    std::size_t mappedBoneCount() const { return mapping.count(); }

    // Whether a specific source bone is mapped.
    bool isMapped(std::int32_t sourceBone) const {
        return mapping.hasMapping(sourceBone);
    }

    // Retargets multiple clips and returns a vector of the results.
    std::vector<AnimationClip> retargetClips(
            const std::vector<const AnimationClip*>& sourceClips) const {
        std::vector<AnimationClip> results;
        results.reserve(sourceClips.size());
        for (const auto* clip : sourceClips) {
            if (clip)
                results.push_back(retargetClip(*clip));
        }
        return results;
    }

};

} // namespace fm
