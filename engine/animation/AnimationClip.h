// ============================================================================
// FM Engine — Animation Clips (Step 18k)
// ----------------------------------------------------------------------------
// Animation data: a clip is a set of per-bone tracks. Each track holds
// keyframes — (time, position, rotation, scale) samples — and the clip
// can be sampled at any time: keyframes are interpolated (linear for
// position/scale, spherical linear interpolation for rotation).
//
// Sampling produces a pose for every bone in the skeleton: animated
// bones get the interpolated TRS, bones without a track keep their
// bind pose. The Animator applies the pose to a Skeleton (see
// Animator.h), which then forward-kinematically updates the bone world
// matrices consumed by the skinning math (Skinning.h).
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// One keyframe sample for a bone.
struct AnimKeyframe {
    float time = 0.0f;
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat rotation = Quat::identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

// A per-bone animation track: keyframes sorted by time.
struct AnimationTrack {
    std::int32_t boneIndex = -1;
    std::vector<AnimKeyframe> keyframes;

    // Appends a keyframe, keeping the track sorted by time.
    void addKeyframe(const AnimKeyframe& kf) {
        keyframes.push_back(kf);
        std::sort(keyframes.begin(), keyframes.end(),
                  [](const AnimKeyframe& a, const AnimKeyframe& b) {
                      return a.time < b.time;
                  });
    }
};

// A complete animation: named, with a duration and per-bone tracks.
struct AnimationClip {
    std::string name;
    float duration = 0.0f;
    std::vector<AnimationTrack> tracks;

    // Total duration: the latest keyframe time across all tracks.
    // (Explicitly set durations override this.)
    void computeDuration() {
        float maxTime = 0.0f;
        for (const AnimationTrack& t : tracks)
            for (const AnimKeyframe& kf : t.keyframes)
                maxTime = std::max(maxTime, kf.time);
        duration = maxTime;
    }

    // Duration if explicitly set, otherwise the computed max keyframe
    // time.
    float effectiveDuration() const {
        return duration > 0.0f ? duration : 0.0f;
    }
};

// The pose of one bone at a sampled time.
struct BonePose {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat rotation = Quat::identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};
    bool animated = false;  // true if a track exists for this bone
};

// Samples a clip at `time`, producing a pose for every bone in
// `boneCount` bones. Time is clamped to the clip's keyframe range:
// before the first keyframe the first pose is used, after the last the
// last pose. Bones without a track get an un-animated identity pose.
std::vector<BonePose> sampleClip(const AnimationClip& clip,
                                 std::size_t boneCount, float time);

} // namespace fm
