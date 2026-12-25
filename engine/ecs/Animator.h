// ============================================================================
// FM Engine — Animator (Step 18k)
// ----------------------------------------------------------------------------
// The Animator component drives a skeleton with an animation clip:
//
//   - Each frame it advances the clip time (speed × dt), wrapping at
//     the clip duration when looping.
//   - The clip is sampled at the current time, producing a per-bone
//     pose; the animated bones' local transforms are written into the
//     skeleton, which then recomputes its bone world matrices (forward
//     kinematics).
//
// The skinned renderer (SkinnedRenderer.h) consumes those world
// matrices for skinning. The Animator references its skeleton through
// an entity handle (the skeleton lives as a component on another
// entity in the Scene).
// ============================================================================
#pragma once

#include "../animation/AnimationClip.h"
#include "../animation/Skeleton.h"
#include "Entity.h"

namespace fm {

// Component: plays an animation clip on a skeleton.
struct Animator {
    // Entity holding the Skeleton component (nullEntity = no skeleton).
    Entity skeletonEntity = nullEntity;

    // The animation to play. Owned by the caller (asset registry);
    // the Animator holds a non-owning reference, like pipelines.
    const AnimationClip* clip = nullptr;

    float time = 0.0f;    // current clip time (seconds)
    float speed = 1.0f;   // playback speed multiplier
    bool playing = true;
    bool loop = true;     // wrap at the clip duration
};

// Samples the clip at `time` and applies the pose to the skeleton's
// bone local transforms. Bones without a track keep their bind pose.
inline void animateSkeleton(Skeleton& skeleton, const AnimationClip& clip,
                            float time) {
    std::vector<BonePose> poses = sampleClip(clip, skeleton.boneCount(), time);
    for (std::size_t i = 0; i < skeleton.boneCount() && i < poses.size(); ++i) {
        if (!poses[i].animated)
            continue;
        Bone& bone = skeleton.bone(i);
        bone.localPosition = poses[i].position;
        bone.localRotation = poses[i].rotation;
        bone.localScale = poses[i].scale;
    }
    skeleton.computeWorldTransforms();
}

// Advances the animator by `dt` seconds and applies the resulting pose
// to the skeleton (if it has a clip and a valid skeleton). Returns
// true if the pose was applied.
inline bool updateAnimator(Animator& animator, Skeleton& skeleton,
                           const AnimationClip& clip, float dt) {
    if (!animator.playing || !animator.clip)
        return false;

    float duration = clip.effectiveDuration();
    if (duration <= 0.0f)
        return false;

    animator.time += animator.speed * dt;
    if (animator.loop) {
        // Wrap within the duration (handles negative/overshoot times).
        animator.time = std::fmod(animator.time, duration);
        if (animator.time < 0.0f)
            animator.time += duration;
    } else if (animator.time > duration) {
        animator.time = duration;
        animator.playing = false;  // finished, non-looping
    }

    animateSkeleton(skeleton, clip, animator.time);
    return true;
}

} // namespace fm
