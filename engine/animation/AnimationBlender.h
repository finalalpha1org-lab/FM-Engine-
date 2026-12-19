// ============================================================================
// FM Engine — Animation Blending (Step 18v)
// ----------------------------------------------------------------------------
// Extends the 18k Animator with blending so a character can transition
// between animations smoothly instead of snapping:
//
//   * Crossfade — blend two clips by weight. Weight 1.0 plays clip A
//     alone, 0.0 plays clip B alone, and intermediate values mix them
//     (both are sampled and their transforms are lerped / slerped).
//   * Additive — layer a clip on top of a base pose, adding its
//     rotation delta (used for asymmetric layers like a swaying arm
//     on top of a base walk).
//   * A small state machine drives weighted crossfades over a
//     transition duration, then promotes the incoming clip to primary.
//
// All blending operates on sampled BonePose vectors, so it is
// deterministic and testable headless.
// ============================================================================
#pragma once

#include "AnimationClip.h"
#include "../core/Math.h"

#include <cstddef>
#include <vector>

namespace fm {

// Blend modes for layering animations.
enum class AnimBlendMode {
    Overwrite,  // primary clip wins; no blending
    Crossfade,  // weighted mix of two clips
    Additive,   // incoming clip added on top of primary
};

// Result of a blend operation: a pose per bone.
struct BlendedPose {
    std::vector<BonePose> bones;
};

// Blends two sampled poses into one, honoring the mode and weight.
//
//   - Overwrite:    returns `primary` (weight ignored).
//   - Crossfade:    lerps positions/scales and slerps rotations by
//                   `weight` (weight = primary's contribution;
//                   1 - weight = secondary's).
//   - Additive:     adds the secondary's rotation delta to primary,
//                   and adds (secondary.position - primary.position)
//                   scaled by `weight` (displacement delta). Scale is
//                   multiplied.
//
// `boneCount` bones are produced. Bones that are un-animated in one
// pose fall back to the other pose's values.
inline std::vector<BonePose> blendPoses(
    const std::vector<BonePose>& primary,
    const std::vector<BonePose>& secondary,
    std::size_t boneCount, AnimBlendMode mode, float weight) {
    std::vector<BonePose> out;
    out.reserve(boneCount);

    for (std::size_t i = 0; i < boneCount; ++i) {
        const BonePose& a = primary.size() > i ? primary[i]
                                               : BonePose{};
        const BonePose& b = secondary.size() > i ? secondary[i]
                                                 : BonePose{};
        BonePose result;

        if (mode == AnimBlendMode::Overwrite) {
            result = a;
        } else if (mode == AnimBlendMode::Crossfade) {
            // Use whichever pose is animated; if both, blend.
            bool aAnim = a.animated;
            bool bAnim = b.animated;
            if (!aAnim && !bAnim) {
                result = a;
            } else if (!aAnim) {
                result = b;
            } else if (!bAnim) {
                result = a;
            } else {
                float w = weight < 0.0f ? 0.0f
                                 : (weight > 1.0f ? 1.0f : weight);
                // Position: linear interpolation.
                result.position = Vec3(
                    a.position.x + (b.position.x - a.position.x) * (1.0f - w),
                    a.position.y + (b.position.y - a.position.y) * (1.0f - w),
                    a.position.z + (b.position.z - a.position.z) * (1.0f - w));
                // Rotation: spherical interpolation.
                result.rotation = Quat::slerp(a.rotation, b.rotation,
                                             1.0f - w);
                // Scale: linear interpolation.
                result.scale = Vec3(
                    a.scale.x + (b.scale.x - a.scale.x) * (1.0f - w),
                    a.scale.y + (b.scale.y - a.scale.y) * (1.0f - w),
                    a.scale.z + (b.scale.z - a.scale.z) * (1.0f - w));
                result.animated = true;
            }
        } else {  // Additive
            // Rotation: add the delta (relative rotation) scaled by
            // weight: result = primary * (primary^-1 * secondary)^w.
            // For unit quaternions the inverse is the conjugate.
            Quat delta = a.rotation.conjugate() * b.rotation;
            // Quaternion power: rotate about the delta's axis by
            // weight * deltaAngle.
            Vec3 axis;
            float angle = 0.0f;
            delta.toAxisAngle(axis, angle);
            Quat powered = Quat::fromAxisAngle(axis, angle * weight);
            result.rotation = (a.rotation * powered).normalized();
            // Position: add the displacement delta scaled by weight.
            result.position = Vec3(
                a.position.x + (b.position.x - a.position.x) * weight,
                a.position.y + (b.position.y - a.position.y) * weight,
                a.position.z + (b.position.z - a.position.z) * weight);
            // Scale: multiply.
            result.scale = Vec3(
                a.scale.x * (1.0f + (b.scale.x - 1.0f) * weight),
                a.scale.y * (1.0f + (b.scale.y - 1.0f) * weight),
                a.scale.z * (1.0f + (b.scale.z - 1.0f) * weight));
            result.animated = a.animated || b.animated;
        }

        out.push_back(result);
    }
    return out;
}

// A small animation state machine that crossfades between clips.
//
//   - `primary` clip plays at `time`.
//   - Transitioning to `secondary` fades the weight from 1 → 0 over
//     `transitionDuration` seconds, then promotes secondary to
//     primary and resets the weight to 1.
//   - `addLayer` layers an additive clip on top without replacing the
//     primary.
class AnimationBlender {
public:
    const AnimationClip* primary = nullptr;
    const AnimationClip* secondary = nullptr;
    const AnimationClip* additive = nullptr;

    float primaryTime = 0.0f;
    float secondaryTime = 0.0f;
    float additiveTime = 0.0f;

    float speed = 1.0f;
    bool loop = true;

    // Blend weight: 1.0 = primary only, 0.0 = secondary only.
    float weight = 1.0f;

    // Active transition.
    bool transitioning = false;
    float transitionElapsed = 0.0f;
    float transitionDuration = 0.3f;

    // Samples all active clips and blends them into a single pose for
    // `boneCount` bones.
    std::vector<BonePose> sample(std::size_t boneCount) const {
        std::vector<BonePose> primaryPose =
            primary ? sampleClip(*primary, boneCount, primaryTime)
                    : std::vector<BonePose>(boneCount);

        if (additive) {
            std::vector<BonePose> addPose =
                sampleClip(*additive, boneCount, additiveTime);
            primaryPose = blendPoses(primaryPose, addPose, boneCount,
                                     AnimBlendMode::Additive, 1.0f);
        }

        if (secondary && transitioning) {
            std::vector<BonePose> secPose =
                sampleClip(*secondary, boneCount, secondaryTime);
            primaryPose = blendPoses(primaryPose, secPose, boneCount,
                                     AnimBlendMode::Crossfade, weight);
        }
        return primaryPose;
    }

    // Advances all clip times by `dt` and the transition state machine.
    void update(float dt) {
        if (dt <= 0.0f)
            return;
        primaryTime += speed * dt;
        if (loop && primary) {
            float dur = primary->effectiveDuration();
            if (dur > 0.0f)
                primaryTime = wrapTime(primaryTime, dur);
        }

        if (secondary) {
            secondaryTime += speed * dt;
            if (loop) {
                float dur = secondary->effectiveDuration();
                if (dur > 0.0f)
                    secondaryTime = wrapTime(secondaryTime, dur);
            }
        }

        if (additive) {
            additiveTime += speed * dt;
            if (loop) {
                float dur = additive->effectiveDuration();
                if (dur > 0.0f)
                    additiveTime = wrapTime(additiveTime, dur);
            }
        }

        if (transitioning) {
            transitionElapsed += dt;
            float t = transitionElapsed / transitionDuration;
            if (t >= 1.0f) {
                // Transition complete: promote secondary to primary.
                primary = secondary;
                primaryTime = secondaryTime;
                secondary = nullptr;
                secondaryTime = 0.0f;
                weight = 1.0f;
                transitioning = false;
                transitionElapsed = 0.0f;
            } else {
                weight = 1.0f - t;  // 1 → 0 over the transition
            }
        }
    }

    // Starts a crossfade to `clip` over `duration` seconds.
    void crossfadeTo(const AnimationClip* clip, float duration) {
        if (!clip)
            return;
        secondary = clip;
        secondaryTime = 0.0f;
        transitioning = true;
        transitionElapsed = 0.0f;
        transitionDuration = duration > 0.0f ? duration : 0.0f;
        weight = 1.0f;
    }

private:
    static float clamp01(float v) {
        if (v < 0.0f)
            return 0.0f;
        if (v > 1.0f)
            return 1.0f;
        return v;
    }

    static float wrapTime(float t, float duration) {
        t = std::fmod(t, duration);
        if (t < 0.0f)
            t += duration;
        return t;
    }
};

} // namespace fm
