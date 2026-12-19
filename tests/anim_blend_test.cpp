// FM Engine — Animation Blending test (Step 18v)
//
// Test groups:
//   1. Overwrite — primary clip wins
//   2. Crossfade — weighted mix at 0, 0.5, 1.0
//   3. Additive — rotation/position delta layered on primary
//   4. State machine — crossfadeTo completes and promotes
//   5. Sample integration — AnimationBlender::sample produces blended pose

#include "animation/AnimationBlender.h"

#include <cmath>
#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        if (cond) {                                                         \
            ++gPass;                                                        \
        } else {                                                            \
            ++gFail;                                                        \
            std::printf("FAIL: %s\n", msg);                                 \
        }                                                                   \
    } while (0)

// Builds a clip with a single bone (index 0) that rotates from
// identity over time.
static fm::AnimationClip makeRotClip(float duration, fm::Vec3 axis,
                                     float angle) {
    fm::AnimationClip clip;
    clip.name = "rot";
    fm::AnimationTrack track;
    track.boneIndex = 0;
    fm::AnimKeyframe kf0;
    kf0.time = 0.0f;
    kf0.rotation = fm::Quat::identity();
    track.addKeyframe(kf0);
    fm::AnimKeyframe kf1;
    kf1.time = duration;
    kf1.rotation = fm::Quat::fromAxisAngle(axis, angle);
    track.addKeyframe(kf1);
    clip.tracks.push_back(track);
    clip.computeDuration();
    return clip;
}

int main() {
    using namespace fm;

    // ==================================================================
    // Group 1: Overwrite
    // ==================================================================
    {
        std::vector<BonePose> a, b;
        BonePose pa;
        pa.animated = true;
        pa.position = Vec3(1.0f, 2.0f, 3.0f);
        pa.rotation = Quat::fromAxisAngle(Vec3(0, 1, 0), 0.5f);
        pa.scale = Vec3(1.0f, 1.0f, 1.0f);
        a.push_back(pa);

        BonePose pb;
        pb.animated = true;
        pb.position = Vec3(5.0f, 5.0f, 5.0f);
        pb.rotation = Quat::fromAxisAngle(Vec3(0, 1, 0), 1.0f);
        pb.scale = Vec3(2.0f, 2.0f, 2.0f);
        b.push_back(pb);

        std::vector<BonePose> out =
            blendPoses(a, b, 1, AnimBlendMode::Overwrite, 0.5f);
        CHECK(out[0].position.x == 1.0f, "overwrite keeps primary position");
        CHECK(out[0].position.y == 2.0f, "overwrite keeps primary y");
    }

    // ==================================================================
    // Group 2: Crossfade
    // ==================================================================
    {
        std::vector<BonePose> a, b;
        BonePose pa;
        pa.animated = true;
        pa.position = Vec3(0.0f, 0.0f, 0.0f);
        pa.rotation = Quat::identity();
        pa.scale = Vec3(1.0f, 1.0f, 1.0f);
        a.push_back(pa);

        BonePose pb;
        pb.animated = true;
        pb.position = Vec3(10.0f, 0.0f, 0.0f);
        pb.rotation = Quat::fromAxisAngle(Vec3(0, 1, 0), 0.0f);
        pb.scale = Vec3(1.0f, 1.0f, 1.0f);
        b.push_back(pb);

        // weight 1.0 → primary (pos 0).
        std::vector<BonePose> o1 =
            blendPoses(a, b, 1, AnimBlendMode::Crossfade, 1.0f);
        CHECK(std::abs(o1[0].position.x - 0.0f) < 1e-4f,
              "crossfade weight 1 = primary");

        // weight 0.0 → secondary (pos 10).
        std::vector<BonePose> o0 =
            blendPoses(a, b, 1, AnimBlendMode::Crossfade, 0.0f);
        CHECK(std::abs(o0[0].position.x - 10.0f) < 1e-4f,
              "crossfade weight 0 = secondary");

        // weight 0.5 → midpoint (pos 5).
        std::vector<BonePose> o5 =
            blendPoses(a, b, 1, AnimBlendMode::Crossfade, 0.5f);
        CHECK(std::abs(o5[0].position.x - 5.0f) < 1e-4f,
              "crossfade weight 0.5 = midpoint");
    }

    // ==================================================================
    // Group 3: Additive
    // ==================================================================
    {
        std::vector<BonePose> a, b;
        BonePose pa;
        pa.animated = true;
        pa.position = Vec3(0.0f, 0.0f, 0.0f);
        pa.rotation = Quat::identity();
        pa.scale = Vec3(1.0f, 1.0f, 1.0f);
        a.push_back(pa);

        BonePose pb;
        pb.animated = true;
        pb.position = Vec3(0.0f, 2.0f, 0.0f);  // displacement +2 in y
        pb.rotation = Quat::fromAxisAngle(Vec3(0, 1, 0), 0.0f);
        pb.scale = Vec3(1.0f, 1.0f, 1.0f);
        b.push_back(pb);

        // Additive with weight 1: displacement +2 added.
        std::vector<BonePose> o =
            blendPoses(a, b, 1, AnimBlendMode::Additive, 1.0f);
        CHECK(std::abs(o[0].position.y - 2.0f) < 1e-4f,
              "additive adds displacement at weight 1");

        // Additive with weight 0.5: half displacement.
        std::vector<BonePose> o2 =
            blendPoses(a, b, 1, AnimBlendMode::Additive, 0.5f);
        CHECK(std::abs(o2[0].position.y - 1.0f) < 1e-4f,
              "additive scales displacement by weight");

        // Additive with weight 0: no change.
        std::vector<BonePose> o0 =
            blendPoses(a, b, 1, AnimBlendMode::Additive, 0.0f);
        CHECK(std::abs(o0[0].position.y - 0.0f) < 1e-4f,
              "additive weight 0 = no change");
    }

    // ==================================================================
    // Group 4: State machine — crossfade completes & promotes
    // ==================================================================
    {
        AnimationClip clipA = makeRotClip(2.0f, Vec3(0, 1, 0), 0.0f);
        AnimationClip clipB = makeRotClip(2.0f, Vec3(0, 1, 0), 0.0f);

        AnimationBlender blender;
        blender.primary = &clipA;
        blender.loop = true;

        // Start a 0.5s crossfade to B.
        blender.crossfadeTo(&clipB, 0.5f);
        CHECK(blender.transitioning, "crossfadeTo sets transitioning");
        CHECK(std::abs(blender.weight - 1.0f) < 1e-4f,
              "crossfade starts at weight 1");

        // Step halfway.
        blender.update(0.25f);
        CHECK(std::abs(blender.weight - 0.5f) < 1e-4f,
              "weight midway is 0.5");

        // Step to completion.
        blender.update(0.25f);
        CHECK(!blender.transitioning, "transition completes after duration");
        CHECK(blender.primary == &clipB, "secondary promoted to primary");
        CHECK(blender.secondary == nullptr, "secondary cleared after promote");
        CHECK(std::abs(blender.weight - 1.0f) < 1e-4f,
              "weight reset to 1 after promote");
    }

    // ==================================================================
    // Group 5: sample integration
    // ==================================================================
    {
        AnimationClip clipA = makeRotClip(2.0f, Vec3(0, 1, 0), 0.0f);
        AnimationClip clipB = makeRotClip(2.0f, Vec3(0, 1, 0), 0.0f);
        // Add a bone-1 track to B so it animates.
        AnimationTrack t;
        t.boneIndex = 1;
        AnimKeyframe k0; k0.time = 0.0f; k0.rotation = Quat::identity();
        t.addKeyframe(k0);
        AnimKeyframe k1; k1.time = 2.0f;
        k1.rotation = Quat::fromAxisAngle(Vec3(0, 1, 0), 0.5f);
        t.addKeyframe(k1);
        clipB.tracks.push_back(t);

        AnimationBlender blender;
        blender.primary = &clipA;
        blender.loop = true;
        blender.crossfadeTo(&clipB, 1.0f);

        // Sample at start (weight 1) — bone 1 should be identity.
        std::vector<BonePose> pose = blender.sample(2);
        CHECK(pose.size() == 2, "sample returns 2 bones");

        // Step the transition to weight 0 and sample — bone 1 rotated.
        blender.update(1.0f);
        std::vector<BonePose> pose2 = blender.sample(2);
        CHECK(pose2[1].animated, "blended bone 1 is animated");
    }

    std::printf("\n==== anim_blend_test: %d checks, %d failed ====\n",
                gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
