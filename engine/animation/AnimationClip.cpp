// ============================================================================
// FM Engine — Animation Clip sampling (implementation)
// ============================================================================

#include "animation/AnimationClip.h"

namespace fm {

std::vector<BonePose> sampleClip(const AnimationClip& clip,
                                 std::size_t boneCount, float time) {
    std::vector<BonePose> poses(boneCount);

    for (const AnimationTrack& track : clip.tracks) {
        if (track.boneIndex < 0 ||
            static_cast<std::size_t>(track.boneIndex) >= boneCount)
            continue;
        if (track.keyframes.empty())
            continue;

        const std::vector<AnimKeyframe>& kfs = track.keyframes;
        BonePose& pose = poses[track.boneIndex];
        pose.animated = true;

        // Find the keyframe interval containing `time`.
        // Before the first keyframe → clamp to the first.
        // After the last keyframe → clamp to the last.
        if (time <= kfs.front().time) {
            const AnimKeyframe& k = kfs.front();
            pose.position = k.position;
            pose.rotation = k.rotation;
            pose.scale = k.scale;
            continue;
        }
        const AnimKeyframe& last = kfs.back();
        if (time >= last.time) {
            pose.position = last.position;
            pose.rotation = last.rotation;
            pose.scale = last.scale;
            continue;
        }

        // Binary search for the interval [kfs[i].time, kfs[i+1].time].
        std::size_t lo = 0;
        std::size_t hi = kfs.size() - 1;
        while (hi - lo > 1) {
            std::size_t mid = (lo + hi) / 2;
            if (kfs[mid].time <= time)
                lo = mid;
            else
                hi = mid;
        }
        const AnimKeyframe& a = kfs[lo];
        const AnimKeyframe& b = kfs[hi];
        float span = b.time - a.time;
        float t = span > 0.0f ? (time - a.time) / span : 0.0f;

        // Linear interpolation for position and scale, slerp for
        // rotation.
        pose.position = a.position + (b.position - a.position) * t;
        pose.scale = a.scale + (b.scale - a.scale) * t;
        pose.rotation = Quat::slerp(a.rotation, b.rotation, t);
    }

    return poses;
}

} // namespace fm
