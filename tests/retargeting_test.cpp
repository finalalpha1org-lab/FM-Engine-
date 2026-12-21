// ============================================================================
// FM Engine — Animation Retargeting Tests (Step 31g)
// ----------------------------------------------------------------------------
// Unit tests for BoneMapping, BoneMapBuilder, RetargetEngine, and
// RetargetAnimator.
//
// License: MIT / FM Engine.
// ============================================================================
#include "animation/Retargeting.h"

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

// ---- Helper: create a simple skeleton with N bones ----
static fm::Skeleton makeSkeleton(const std::vector<std::string>& boneNames) {
    fm::Skeleton sk;
    for (std::size_t i = 0; i < boneNames.size(); ++i) {
        fm::Vec3 pos(0.0f, static_cast<float>(i), 0.0f);
        sk.addBone(boneNames[i], i == 0 ? -1 : static_cast<int32_t>(i - 1), pos);
    }
    return sk;
}

// ---- Helper: create a simple clip for a skeleton ----
static fm::AnimationClip makeClip(const std::string& name, float duration,
                                   std::size_t boneCount) {
    fm::AnimationClip clip;
    clip.name = name;
    clip.duration = duration;
    for (std::size_t b = 0; b < boneCount; ++b) {
        fm::AnimationTrack track;
        track.boneIndex = static_cast<int32_t>(b);
        fm::AnimKeyframe kf0;
        kf0.time = 0.0f;
        kf0.position = fm::Vec3(0.0f, 0.0f, 0.0f);
        kf0.rotation = fm::Quat::identity();
        kf0.scale = fm::Vec3(1, 1, 1);
        track.keyframes.push_back(kf0);
        fm::AnimKeyframe kf1;
        kf1.time = duration;
        kf1.position = fm::Vec3(static_cast<float>(b + 1), 0.0f, 0.0f);
        kf1.rotation = fm::Quat::identity();
        kf1.scale = fm::Vec3(1, 1, 1);
        track.keyframes.push_back(kf1);
        clip.tracks.push_back(track);
    }
    return clip;
}

// ============================================================================
// BoneMapping
// ============================================================================
static void test_bone_mapping() {
    std::printf("-- BoneMapping --\n");

    fm::BoneMapping map;
    CHECK(map.count() == 0);
    CHECK(!map.hasMapping(0));
    CHECK(map.getTarget(0) == -1);

    map.addMapping(0, 2);
    map.addMapping(1, 0);
    CHECK(map.count() == 2);
    CHECK(map.hasMapping(0));
    CHECK(map.hasMapping(1));
    CHECK(!map.hasMapping(2));
    CHECK(map.getTarget(0) == 2);
    CHECK(map.getTarget(1) == 0);
    CHECK(map.getTarget(2) == -1);
}

// ============================================================================
// BoneMapBuilder: name matching
// ============================================================================
static void test_bone_map_builder_name() {
    std::printf("-- BoneMapBuilder: Name Matching --\n");

    auto src = makeSkeleton({"Root", "Spine", "Head"});
    auto tgt = makeSkeleton({"Root", "Spine", "Head"});

    fm::BoneMapBuilder builder;
    fm::BoneMapping map = builder.build(src, tgt);

    CHECK(map.count() == 3);
    CHECK(map.getTarget(0) == 0);  // Root → Root
    CHECK(map.getTarget(1) == 1);  // Spine → Spine
    CHECK(map.getTarget(2) == 2);  // Head → Head
}

// ============================================================================
// BoneMapBuilder: different bone order
// ============================================================================
static void test_bone_map_builder_reorder() {
    std::printf("-- BoneMapBuilder: Different Bone Order --\n");

    auto src = makeSkeleton({"Root", "Spine", "Head"});
    // Target has bones in different order.
    auto tgt = makeSkeleton({"Head", "Root", "Spine"});

    fm::BoneMapBuilder builder;
    fm::BoneMapping map = builder.build(src, tgt);

    // Root (src 0) → Root (tgt 1)
    CHECK(map.getTarget(0) == 1);
    // Spine (src 1) → Spine (tgt 2)
    CHECK(map.getTarget(1) == 2);
    // Head (src 2) → Head (tgt 0)
    CHECK(map.getTarget(2) == 0);
}

// ============================================================================
// BoneMapBuilder: name + index fallback
// ============================================================================
static void test_bone_map_builder_fallback() {
    std::printf("-- BoneMapBuilder: Index Fallback --\n");

    auto src = makeSkeleton({"Root", "Spine", "Extra1", "Extra2"});
    // Target has only some matching names.
    auto tgt = makeSkeleton({"Root", "Spine"});

    fm::BoneMapBuilder builder;
    fm::BoneMapping map = builder.build(src, tgt);

    // Root and Spine match by name.
    CHECK(map.getTarget(0) == 0);
    CHECK(map.getTarget(1) == 1);

    // Extra1 (src 2) has no name match → index fallback: tgt 2 doesn't exist,
    // so it should not be mapped (or mapped only if index < target count).
    // Since target only has 2 bones, src 2 and 3 can't map.
    CHECK(!map.hasMapping(2));
    CHECK(!map.hasMapping(3));
}

// ============================================================================
// BoneMapBuilder: manual overrides
// ============================================================================
static void test_bone_map_builder_override() {
    std::printf("-- BoneMapBuilder: Manual Override --\n");

    auto src = makeSkeleton({"Root", "Spine", "Head"});
    auto tgt = makeSkeleton({"Root", "Spine", "Head"});

    // Override: map src Head → tgt Spine (nonsensical but tests override).
    fm::BoneMapBuilder builder;
    fm::BoneMapping map = builder.build(src, tgt,
        {{2, 1}});  // Head → Spine

    CHECK(map.getTarget(2) == 1);  // Overridden
    CHECK(map.getTarget(0) == 0);  // Still auto-mapped
}

// ============================================================================
// RetargetEngine: initialize
// ============================================================================
static void test_retarget_engine_init() {
    std::printf("-- RetargetEngine: Initialize --\n");

    auto src = makeSkeleton({"Root", "Spine", "Head"});
    auto tgt = makeSkeleton({"Root", "Spine", "Head"});

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);

    CHECK(engine.sourceSkeleton == &src);
    CHECK(engine.targetSkeleton == &tgt);
    CHECK(engine.mappedBoneCount() == 3);
    CHECK(engine.isMapped(0));
    CHECK(engine.isMapped(1));
    CHECK(engine.isMapped(2));
}

// ============================================================================
// RetargetEngine: retarget pose (identical skeletons)
// ============================================================================
static void test_retarget_pose_identical() {
    std::printf("-- RetargetEngine: Retarget Pose (Identical Skeletons) --\n");

    auto src = makeSkeleton({"Root", "Spine", "Head"});
    auto tgt = makeSkeleton({"Root", "Spine", "Head"});

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);

    // Build a source pose.
    std::vector<fm::BonePose> srcPose(3);
    srcPose[0].position = fm::Vec3(1, 2, 3);
    srcPose[0].rotation = fm::Quat::identity();
    srcPose[0].scale = fm::Vec3(1, 1, 1);
    srcPose[0].animated = true;
    srcPose[1].position = fm::Vec3(0, 3, 0);
    srcPose[1].rotation = fm::Quat::identity();
    srcPose[1].scale = fm::Vec3(1, 1, 1);
    srcPose[1].animated = true;
    srcPose[2].position = fm::Vec3(0, 4, 0);
    srcPose[2].rotation = fm::Quat::identity();
    srcPose[2].scale = fm::Vec3(1, 1, 1);
    srcPose[2].animated = true;

    auto tgtPose = engine.retargetPose(srcPose, 3);

    CHECK(tgtPose.size() == 3);
    // With identical skeletons in world space, the result should match
    // the source pose (since bind worlds are identical).
    CHECK_NEAR(tgtPose[0].position.x, srcPose[0].position.x, 0.01f);
    CHECK_NEAR(tgtPose[0].position.y, srcPose[0].position.y, 0.01f);
    CHECK_NEAR(tgtPose[0].position.z, srcPose[0].position.z, 0.01f);
    CHECK_NEAR(tgtPose[1].position.y, srcPose[1].position.y, 0.01f);
    CHECK_NEAR(tgtPose[2].position.y, srcPose[2].position.y, 0.01f);
}

// ============================================================================
// RetargetEngine: retarget pose with different bone positions
// ============================================================================
static void test_retarget_pose_different() {
    std::printf("-- RetargetEngine: Retarget Pose (Different Skeletons) --\n");

    // Source skeleton: bones at y = 0, 1, 2
    auto src = makeSkeleton({"Root", "Spine", "Head"});

    // Target skeleton: bones at y = 0, 2, 4 (taller character)
    fm::Skeleton tgt;
    tgt.addBone("Root", -1, fm::Vec3(0, 0, 0));
    tgt.addBone("Spine", 0, fm::Vec3(0, 2, 0));
    tgt.addBone("Head", 1, fm::Vec3(0, 4, 0));

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);

    // Source pose: root at (1, 0, 0), spine at (1, 1, 0), head at (1, 2, 0)
    std::vector<fm::BonePose> srcPose(3);
    srcPose[0].position = fm::Vec3(1, 0, 0);
    srcPose[0].rotation = fm::Quat::identity();
    srcPose[0].scale = fm::Vec3(1, 1, 1);
    srcPose[0].animated = true;
    srcPose[1].position = fm::Vec3(1, 1, 0);
    srcPose[1].rotation = fm::Quat::identity();
    srcPose[1].scale = fm::Vec3(1, 1, 1);
    srcPose[1].animated = true;
    srcPose[2].position = fm::Vec3(1, 2, 0);
    srcPose[2].rotation = fm::Quat::identity();
    srcPose[2].scale = fm::Vec3(1, 1, 1);
    srcPose[2].animated = true;

    auto tgtPose = engine.retargetPose(srcPose, 3);

    CHECK(tgtPose.size() == 3);
    CHECK(tgtPose[0].animated);
    CHECK(tgtPose[1].animated);
    CHECK(tgtPose[2].animated);

    // The root bone (no parent) should preserve the world-space position.
    // Source root world = srcBind[0] * srcLocal = translation(0,0,0) * translation(1,0,0)
    //   = translation(1,0,0)
    // Target root local = inverse(tgtBind[0]) * world = inverse(translation(0,0,0)) * translation(1,0,0)
    //   = translation(1,0,0)
    CHECK_NEAR(tgtPose[0].position.x, 1.0f, 0.01f);
    CHECK_NEAR(tgtPose[0].position.y, 0.0f, 0.01f);
}

// ============================================================================
// RetargetEngine: retarget clip
// ============================================================================
static void test_retarget_clip() {
    std::printf("-- RetargetEngine: Retarget Clip --\n");

    auto src = makeSkeleton({"Root", "Spine", "Head"});
    auto tgt = makeSkeleton({"Root", "Spine", "Head"});

    auto clip = makeClip("Walk", 1.0f, 3);

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);

    auto retargeted = engine.retargetClip(clip);

    CHECK(retargeted.name == "Walk_retargeted");
    CHECK_NEAR(retargeted.duration, 1.0f, 0.001f);
    CHECK(!retargeted.tracks.empty());

    // The retargeted clip should have tracks for all 3 bones.
    CHECK(retargeted.tracks.size() >= 3);

    // Check that the first bone's keyframe has the expected position.
    bool foundBone0 = false;
    for (const auto& track : retargeted.tracks) {
        if (track.boneIndex == 0) {
            foundBone0 = true;
            CHECK(!track.keyframes.empty());
            // At t=0, position should be (0,0,0) for identical skeletons.
            CHECK_NEAR(track.keyframes.front().position.x, 0.0f, 0.01f);
            // At t=duration, position should be (1,0,0).
            CHECK_NEAR(track.keyframes.back().position.x, 1.0f, 0.01f);
        }
    }
    CHECK(foundBone0);
}

// ============================================================================
// RetargetEngine: scale option
// ============================================================================
static void test_retarget_scale() {
    std::printf("-- RetargetEngine: Scale Option --\n");

    auto src = makeSkeleton({"Root", "Spine"});
    auto tgt = makeSkeleton({"Root", "Spine"});

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);
    engine.options.scale = 2.0f;

    std::vector<fm::BonePose> srcPose(2);
    srcPose[0].position = fm::Vec3(1, 0, 0);
    srcPose[0].rotation = fm::Quat::identity();
    srcPose[0].scale = fm::Vec3(1, 1, 1);
    srcPose[0].animated = true;
    srcPose[1].position = fm::Vec3(1, 1, 0);
    srcPose[1].rotation = fm::Quat::identity();
    srcPose[1].scale = fm::Vec3(1, 1, 1);
    srcPose[1].animated = true;

    auto tgtPose = engine.retargetPose(srcPose, 2);

    // With scale=2.0, the root position should be doubled.
    CHECK_NEAR(tgtPose[0].position.x, 2.0f, 0.01f);
}

// ============================================================================
// RetargetEngine: local space mode
// ============================================================================
static void test_retarget_local_space() {
    std::printf("-- RetargetEngine: Local Space --\n");

    auto src = makeSkeleton({"Root", "Spine"});
    auto tgt = makeSkeleton({"Root", "Spine"});

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);
    engine.options.space = fm::RetargetOptions::Space::Local;

    std::vector<fm::BonePose> srcPose(2);
    srcPose[0].position = fm::Vec3(5, 0, 0);
    srcPose[0].rotation = fm::Quat::identity();
    srcPose[0].scale = fm::Vec3(1, 1, 1);
    srcPose[0].animated = true;
    srcPose[1].position = fm::Vec3(0, 3, 0);
    srcPose[1].rotation = fm::Quat::identity();
    srcPose[1].scale = fm::Vec3(1, 1, 1);
    srcPose[1].animated = true;

    auto tgtPose = engine.retargetPose(srcPose, 2);

    // In local space mode, positions are copied directly.
    CHECK_NEAR(tgtPose[0].position.x, 5.0f, 0.01f);
    CHECK_NEAR(tgtPose[1].position.y, 3.0f, 0.01f);
}

// ============================================================================
// RetargetEngine: unmapped bone handling
// ============================================================================
static void test_retarget_unmapped() {
    std::printf("-- RetargetEngine: Unmapped Bone --\n");

    auto src = makeSkeleton({"Root", "Spine", "Extra"});
    auto tgt = makeSkeleton({"Root", "Spine"});

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);

    // Source has 3 bones, target has 2.
    std::vector<fm::BonePose> srcPose(3);
    srcPose[0].position = fm::Vec3(1, 0, 0);
    srcPose[0].rotation = fm::Quat::identity();
    srcPose[0].scale = fm::Vec3(1, 1, 1);
    srcPose[0].animated = true;
    srcPose[1].position = fm::Vec3(0, 1, 0);
    srcPose[1].rotation = fm::Quat::identity();
    srcPose[1].scale = fm::Vec3(1, 1, 1);
    srcPose[1].animated = true;
    srcPose[2].position = fm::Vec3(0, 2, 0);
    srcPose[2].rotation = fm::Quat::identity();
    srcPose[2].scale = fm::Vec3(1, 1, 1);
    srcPose[2].animated = true;

    auto tgtPose = engine.retargetPose(srcPose, 2);

    CHECK(tgtPose.size() == 2);
    // Mapped bones should be animated.
    CHECK(tgtPose[0].animated);
    CHECK(tgtPose[1].animated);
}

// ============================================================================
// RetargetEngine: skip unmapped
// ============================================================================
static void test_retarget_skip_unmapped() {
    std::printf("-- RetargetEngine: Skip Unmapped --\n");

    auto src = makeSkeleton({"Root", "Spine"});
    auto tgt = makeSkeleton({"Root", "Spine"});

    fm::RetargetEngine engine;
    engine.initialize(src, tgt);
    engine.options.skipUnmapped = true;

    std::vector<fm::BonePose> srcPose(2);
    srcPose[0].position = fm::Vec3(1, 0, 0);
    srcPose[0].rotation = fm::Quat::identity();
    srcPose[0].scale = fm::Vec3(1, 1, 1);
    srcPose[0].animated = true;
    srcPose[1].position = fm::Vec3(0, 1, 0);
    srcPose[1].rotation = fm::Quat::identity();
    srcPose[1].scale = fm::Vec3(1, 1, 1);
    srcPose[1].animated = true;

    auto tgtPose = engine.retargetPose(srcPose, 2);
    CHECK(tgtPose.size() == 2);
    CHECK(tgtPose[0].animated);
    CHECK(tgtPose[1].animated);
}

// ============================================================================
// RetargetAnimator: initialize and retarget
// ============================================================================
static void test_animator_retarget() {
    std::printf("-- RetargetAnimator: Retarget --\n");

    fm::RetargetAnimator animator;
    animator.initialize(makeSkeleton({"Root", "Spine", "Head"}),
                        makeSkeleton({"Root", "Spine", "Head"}));

    CHECK(animator.mappedBoneCount() == 3);

    auto clip = makeClip("Walk", 1.0f, 3);
    auto retargeted = animator.retargetClip(clip);

    CHECK(retargeted.name == "Walk_retargeted");
    CHECK(!retargeted.tracks.empty());
}

// ============================================================================
// RetargetAnimator: retarget multiple clips
// ============================================================================
static void test_animator_retarget_multi() {
    std::printf("-- RetargetAnimator: Retarget Multiple --\n");

    fm::RetargetAnimator animator;
    animator.initialize(makeSkeleton({"Root", "Spine"}),
                        makeSkeleton({"Root", "Spine"}));

    auto clip1 = makeClip("Walk", 1.0f, 2);
    auto clip2 = makeClip("Run", 0.5f, 2);

    auto results = animator.retargetClips({&clip1, &clip2});
    CHECK(results.size() == 2);
    CHECK(results[0].name == "Walk_retargeted");
    CHECK(results[1].name == "Run_retargeted");
}

// ============================================================================
// RetargetAnimator: retarget pose
// ============================================================================
static void test_animator_retarget_pose() {
    std::printf("-- RetargetAnimator: Retarget Pose --\n");

    fm::RetargetAnimator animator;
    animator.initialize(makeSkeleton({"Root", "Spine"}),
                        makeSkeleton({"Root", "Spine"}));

    std::vector<fm::BonePose> srcPose(2);
    srcPose[0].position = fm::Vec3(3, 0, 0);
    srcPose[0].rotation = fm::Quat::identity();
    srcPose[0].scale = fm::Vec3(1, 1, 1);
    srcPose[0].animated = true;
    srcPose[1].position = fm::Vec3(0, 2, 0);
    srcPose[1].rotation = fm::Quat::identity();
    srcPose[1].scale = fm::Vec3(1, 1, 1);
    srcPose[1].animated = true;

    auto tgtPose = animator.retargetPose(srcPose, 2);
    CHECK(tgtPose.size() == 2);
    CHECK(tgtPose[0].animated);
    CHECK(tgtPose[1].animated);
}

// ============================================================================
// Determinism
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    auto src = makeSkeleton({"Root", "Spine", "Head"});
    auto tgt = makeSkeleton({"Root", "Spine", "Head"});
    auto clip = makeClip("Walk", 1.0f, 3);

    fm::RetargetEngine e1, e2;
    e1.initialize(src, tgt);
    e2.initialize(src, tgt);

    auto r1 = e1.retargetClip(clip);
    auto r2 = e2.retargetClip(clip);

    // Compare bone 0's keyframes.
    for (const auto& t1 : r1.tracks) {
        if (t1.boneIndex != 0) continue;
        for (const auto& t2 : r2.tracks) {
            if (t2.boneIndex != 0) continue;
            for (std::size_t i = 0; i < std::min(t1.keyframes.size(), t2.keyframes.size()); ++i) {
                CHECK_NEAR(t1.keyframes[i].position.x, t2.keyframes[i].position.x, 0.001f);
                CHECK_NEAR(t1.keyframes[i].position.y, t2.keyframes[i].position.y, 0.001f);
                CHECK_NEAR(t1.keyframes[i].position.z, t2.keyframes[i].position.z, 0.001f);
            }
        }
    }
}

int main() {
    std::printf("=== Animation Retargeting Tests (Step 31g) ===\n\n");

    test_bone_mapping();
    test_bone_map_builder_name();
    test_bone_map_builder_reorder();
    test_bone_map_builder_fallback();
    test_bone_map_builder_override();
    test_retarget_engine_init();
    test_retarget_pose_identical();
    test_retarget_pose_different();
    test_retarget_clip();
    test_retarget_scale();
    test_retarget_local_space();
    test_retarget_unmapped();
    test_retarget_skip_unmapped();
    test_animator_retarget();
    test_animator_retarget_multi();
    test_animator_retarget_pose();
    test_determinism();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
