// ============================================================================
// FM Engine — Blend Trees & Layered Animation Tests (Step 31e)
// ----------------------------------------------------------------------------
// Unit tests for AnimParameter, BoneMask, AnimationLayer, Blend1DNode,
// Blend2DNode, BlendTree, and LayeredAnimator.
//
// License: MIT / FM Engine.
// ============================================================================
#include "animation/BlendTrees.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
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

// ---- Helper: create a simple clip with one bone track ----
static fm::AnimationClip makeClip(const std::string& name, float duration, int32_t boneIdx = 0) {
    fm::AnimationClip clip;
    clip.name = name;
    clip.duration = duration;
    // Single bone track with 2 keyframes.
    fm::AnimationTrack track;
    track.boneIndex = boneIdx;
    fm::AnimKeyframe kf0;
    kf0.time = 0.0f;
    kf0.position = fm::Vec3(0, 0, 0);
    kf0.rotation = fm::Quat::identity();
    kf0.scale = fm::Vec3(1, 1, 1);
    track.keyframes.push_back(kf0);
    fm::AnimKeyframe kf1;
    kf1.time = duration;
    kf1.position = fm::Vec3(1, 0, 0);
    kf1.rotation = fm::Quat::identity();
    kf1.scale = fm::Vec3(1, 1, 1);
    track.keyframes.push_back(kf1);
    clip.tracks.push_back(track);
    return clip;
}

// ============================================================================
// AnimParameter
// ============================================================================
static void test_anim_parameter() {
    std::printf("-- AnimParameter --\n");

    fm::AnimParameter p("Speed", 5.0f, 0.0f, 10.0f);
    CHECK(p.name == "Speed");
    CHECK_NEAR(p.value, 5.0f, 0.001f);
    CHECK_NEAR(p.normalizedValue(), 0.5f, 0.001f);

    // Clamped.
    p.setValue(15.0f);
    CHECK_NEAR(p.value, 10.0f, 0.001f);
    p.setValue(-5.0f);
    CHECK_NEAR(p.value, 0.0f, 0.001f);

    // Default.
    fm::AnimParameter defaultParam;
    CHECK_NEAR(defaultParam.value, 0.0f, 0.001f);
}

// ============================================================================
// BoneMask
// ============================================================================
static void test_bone_mask() {
    std::printf("-- BoneMask --\n");

    fm::BoneMask mask;
    CHECK(mask.isAll());
    CHECK(mask.affectsBone(0));
    CHECK(mask.affectsBone(99));

    mask.setBones({0, 1, 2});
    CHECK(!mask.isAll());
    CHECK(mask.affectsBone(0));
    CHECK(mask.affectsBone(1));
    CHECK(mask.affectsBone(2));
    CHECK(!mask.affectsBone(3));
    CHECK(!mask.affectsBone(99));

    mask.addBone(5);
    CHECK(mask.affectsBone(5));

    mask.removeBone(1);
    CHECK(!mask.affectsBone(1));

    mask.setAll();
    CHECK(mask.isAll());
}

// ============================================================================
// AnimationLayer
// ============================================================================
static void test_animation_layer() {
    std::printf("-- AnimationLayer --\n");

    auto clipA = makeClip("A", 1.0f);
    auto clipB = makeClip("B", 1.0f);

    fm::AnimationLayer layer("Test");
    CHECK(layer.name == "Test");
    CHECK(layer.active);
    CHECK_NEAR(layer.weight, 1.0f, 0.001f);

    layer.clip = &clipA;
    layer.update(0.5f);
    CHECK_NEAR(layer.time, 0.5f, 0.001f);

    // Loop wrapping.
    layer.update(1.0f);
    CHECK_NEAR(layer.time, 0.5f, 0.001f);  // wrapped: 1.5 - 1.0 = 0.5

    // Transition.
    layer.transitionTo(&clipB, 0.5f);
    CHECK(layer.transitioning);
    CHECK(layer.clip == &clipB);
    CHECK(layer.previousClip == &clipA);
    CHECK_NEAR(layer.blendWeight, 0.0f, 0.001f);

    layer.update(0.25f);
    CHECK_NEAR(layer.blendWeight, 0.5f, 0.01f);

    layer.update(0.25f);
    CHECK(!layer.transitioning);
    CHECK_NEAR(layer.blendWeight, 1.0f, 0.01f);
}

// ============================================================================
// Blend1DNode
// ============================================================================
static void test_blend1d_node() {
    std::printf("-- Blend1DNode --\n");

    auto walk = makeClip("Walk", 1.0f);
    auto run = makeClip("Run", 1.0f);
    auto sprint = makeClip("Sprint", 1.0f);

    fm::Blend1DNode node;
    node.parameterName = "Speed";
    node.addClip(&walk, 0.0f);    // speed 0 = walk
    node.addClip(&run, 5.0f);     // speed 5 = run
    node.addClip(&sprint, 10.0f); // speed 10 = sprint

    CHECK(node.clipCount() == 3);

    // Below lowest: walk only.
    auto result = node.sample({{"Speed", 0.0f}});
    CHECK(result.size() == 1);
    CHECK(result[0].first == &walk);
    CHECK_NEAR(result[0].second, 1.0f, 0.001f);

    // Above highest: sprint only.
    result = node.sample({{"Speed", 15.0f}});
    CHECK(result.size() == 1);
    CHECK(result[0].first == &sprint);

    // At midpoint (2.5): 50% walk, 50% run.
    result = node.sample({{"Speed", 2.5f}});
    CHECK(result.size() == 2);
    CHECK(result[0].first == &walk);
    CHECK(result[1].first == &run);
    CHECK_NEAR(result[0].second, 0.5f, 0.01f);
    CHECK_NEAR(result[1].second, 0.5f, 0.01f);

    // At 7.5: 50% run, 50% sprint.
    result = node.sample({{"Speed", 7.5f}});
    CHECK(result.size() == 2);
    CHECK(result[0].first == &run);
    CHECK(result[1].first == &sprint);
    CHECK_NEAR(result[0].second, 0.5f, 0.01f);
    CHECK_NEAR(result[1].second, 0.5f, 0.01f);

    // Exactly at a clip position: 100% that clip.
    result = node.sample({{"Speed", 5.0f}});
    CHECK(result.size() == 2);  // technically 2 clips (run at both)
    CHECK(result[0].first == &walk);
    CHECK(result[1].first == &run);
    CHECK_NEAR(result[0].second, 0.0f, 0.01f);
    CHECK_NEAR(result[1].second, 1.0f, 0.01f);

    // Missing parameter: defaults to 0.
    result = node.sample({});
    CHECK(result.size() == 1);
    CHECK(result[0].first == &walk);
}

// ============================================================================
// Blend1DNode: single clip
// ============================================================================
static void test_blend1d_single() {
    std::printf("-- Blend1DNode: Single Clip --\n");

    auto idle = makeClip("Idle", 2.0f);
    fm::Blend1DNode node;
    node.parameterName = "Speed";
    node.addClip(&idle, 0.0f);

    auto result = node.sample({{"Speed", 0.5f}});
    CHECK(result.size() == 1);
    CHECK(result[0].first == &idle);
    CHECK_NEAR(result[0].second, 1.0f, 0.001f);
}

// ============================================================================
// Blend2DNode
// ============================================================================
static void test_blend2d_node() {
    std::printf("-- Blend2DNode --\n");

    auto forward = makeClip("Forward", 1.0f);
    auto right = makeClip("Right", 1.0f);
    auto backward = makeClip("Backward", 1.0f);
    auto left = makeClip("Left", 1.0f);

    fm::Blend2DNode node;
    node.parameterX = "Direction";
    node.parameterY = "Speed";
    node.addClip(&forward, 0.0f, 5.0f);
    node.addClip(&right, 5.0f, 5.0f);
    node.addClip(&backward, 10.0f, 5.0f);
    node.addClip(&left, 0.0f, 0.0f);

    CHECK(node.clipCount() == 4);

    // Exactly at a clip: weight 1.0.
    auto result = node.sample({{"Direction", 0.0f}, {"Speed", 5.0f}});
    CHECK(result.size() >= 1);
    // The forward clip should have the highest weight.
    float forwardWeight = 0.0f;
    for (const auto& [clip, w] : result) {
        if (clip == &forward) forwardWeight = w;
    }
    CHECK(forwardWeight > 0.9f);

    // Between two clips: both should have non-zero weight.
    result = node.sample({{"Direction", 2.5f}, {"Speed", 5.0f}});
    CHECK(result.size() == 4);

    // Sum of weights should be ~1.0.
    float sum = 0.0f;
    for (const auto& [clip, w] : result) sum += w;
    CHECK_NEAR(sum, 1.0f, 0.01f);
}

// ============================================================================
// BlendTree: sample and samplePose
// ============================================================================
static void test_blend_tree() {
    std::printf("-- BlendTree --\n");

    auto walk = makeClip("Walk", 1.0f);
    auto run = makeClip("Run", 1.0f);

    auto node = std::make_unique<fm::Blend1DNode>();
    node->parameterName = "Speed";
    node->addClip(&walk, 0.0f);
    node->addClip(&run, 5.0f);
    fm::BlendTree tree;
    tree.root = node.get();

    // Sample: returns (clip, time, weight) triples.
    auto sampled = tree.sample({{"Speed", 2.5f}}, 0.5f);
    CHECK(sampled.size() == 2);
    CHECK(sampled[0].clip == &walk);
    CHECK(sampled[1].clip == &run);
    CHECK_NEAR(sampled[0].weight, 0.5f, 0.01f);
    CHECK_NEAR(sampled[1].weight, 0.5f, 0.01f);
    CHECK_NEAR(sampled[0].time, 0.5f, 0.001f);

    // SamplePose: blends into a single pose.
    auto pose = tree.samplePose({{"Speed", 2.5f}}, 0.5f, 1);
    CHECK(pose.size() == 1);
    CHECK(pose[0].animated);

    // At speed 0: only walk.
    pose = tree.samplePose({{"Speed", 0.0f}}, 0.5f, 1);
    CHECK(pose.size() == 1);

    // Empty tree.
    fm::BlendTree emptyTree;
    pose = emptyTree.samplePose({}, 0.0f, 1);
    CHECK(pose.size() == 1);
    CHECK(!pose[0].animated);
}

// ============================================================================
// LayeredAnimator: single layer
// ============================================================================
static void test_layered_animator_single() {
    std::printf("-- LayeredAnimator: Single Layer --\n");

    auto walk = makeClip("Walk", 1.0f);

    fm::LayeredAnimator animator;
    animator.addLayer("Locomotion");
    animator.getLayer("Locomotion")->clip = &walk;

    animator.update(0.5f);
    auto pose = animator.sample(1);

    CHECK(pose.size() == 1);
    CHECK(pose[0].animated);
}

// ============================================================================
// LayeredAnimator: two layers with mask
// ============================================================================
static void test_layered_animator_two_layers() {
    std::printf("-- LayeredAnimator: Two Layers --\n");

    auto walk = makeClip("Walk", 1.0f, 0);
    auto aim = makeClip("Aim", 1.0f, 1);

    fm::LayeredAnimator animator;

    // Lower body layer: affects bone 0 only.
    animator.addLayer("Locomotion");
    auto* locLayer = animator.getLayer("Locomotion");
    locLayer->clip = &walk;
    locLayer->mask.setBones({0});

    // Upper body layer: affects bone 1 only.
    animator.addLayer("Aim");
    auto* aimLayer = animator.getLayer("Aim");
    aimLayer->clip = &aim;
    aimLayer->mask.setBones({1});

    CHECK(animator.layerCount() == 2);

    animator.update(0.25f);
    auto pose = animator.sample(2);

    CHECK(pose.size() == 2);
    // Bone 0 should be from locomotion (walk).
    CHECK(pose[0].animated);
    // Bone 1 should be from aim layer.
    CHECK(pose[1].animated);
}

// ============================================================================
// LayeredAnimator: layer with blend tree
// ============================================================================
static void test_layered_animator_blend_tree() {
    std::printf("-- LayeredAnimator: Blend Tree Layer --\n");

    auto walk = makeClip("Walk", 1.0f);
    auto run = makeClip("Run", 1.0f);

    auto node = std::make_unique<fm::Blend1DNode>();
    node->parameterName = "Speed";
    node->addClip(&walk, 0.0f);
    node->addClip(&run, 5.0f);
    fm::BlendTree tree;
    tree.root = node.get();

    fm::LayeredAnimator animator;
    animator.addLayer("Locomotion");
    animator.getLayer("Locomotion")->blendTree = &tree;

    animator.setParameter("Speed", 2.5f);
    animator.update(0.5f);

    auto pose = animator.sample(1);
    CHECK(pose.size() == 1);
    CHECK(pose[0].animated);

    // At speed 0: should match walk.
    animator.setParameter("Speed", 0.0f);
    animator.update(0.5f);
    pose = animator.sample(1);
    CHECK(pose[0].animated);
}

// ============================================================================
// LayeredAnimator: layer weight
// ============================================================================
static void test_layered_animator_weight() {
    std::printf("-- LayeredAnimator: Layer Weight --\n");

    auto clipA = makeClip("A", 1.0f);
    auto clipB = makeClip("B", 1.0f);

    fm::LayeredAnimator animator;

    // Base layer.
    animator.addLayer("Base");
    animator.getLayer("Base")->clip = &clipA;
    animator.getLayer("Base")->mask.setAll();

    // Overlay layer at 50% weight.
    animator.addLayer("Overlay");
    auto* overlay = animator.getLayer("Overlay");
    overlay->clip = &clipB;
    overlay->mask.setAll();
    overlay->weight = 0.5f;

    animator.update(0.5f);
    auto pose = animator.sample(1);

    CHECK(pose.size() == 1);
    CHECK(pose[0].animated);

    // At weight 0: only base layer.
    overlay->weight = 0.0f;
    animator.update(0.5f);
    pose = animator.sample(1);
    CHECK(pose[0].animated);

    // At weight 1: full overlay.
    overlay->weight = 1.0f;
    animator.update(0.5f);
    pose = animator.sample(1);
    CHECK(pose[0].animated);
}

// ============================================================================
// LayeredAnimator: inactive layer
// ============================================================================
static void test_layered_animator_inactive() {
    std::printf("-- LayeredAnimator: Inactive Layer --\n");

    auto clipA = makeClip("A", 1.0f);
    auto clipB = makeClip("B", 1.0f);

    fm::LayeredAnimator animator;
    animator.addLayer("Base");
    animator.getLayer("Base")->clip = &clipA;

    animator.addLayer("Overlay");
    auto* overlay = animator.getLayer("Overlay");
    overlay->clip = &clipB;
    overlay->active = false;

    animator.update(0.5f);
    auto pose = animator.sample(1);

    CHECK(pose.size() == 1);
    CHECK(pose[0].animated);
}

// ============================================================================
// LayeredAnimator: parameter management
// ============================================================================
static void test_layered_animator_params() {
    std::printf("-- LayeredAnimator: Parameters --\n");

    fm::LayeredAnimator animator;
    CHECK_NEAR(animator.getParameter("Speed"), 0.0f, 0.001f);

    animator.setParameter("Speed", 5.0f);
    CHECK_NEAR(animator.getParameter("Speed"), 5.0f, 0.001f);

    animator.setParameter("Direction", 2.0f);
    CHECK_NEAR(animator.getParameter("Direction"), 2.0f, 0.001f);

    // Bulk set.
    animator.setParameters({{"Speed", 3.0f}, {"Direction", 1.0f}});
    CHECK_NEAR(animator.getParameter("Speed"), 3.0f, 0.001f);
    CHECK_NEAR(animator.getParameter("Direction"), 1.0f, 0.001f);
}

// ============================================================================
// LayeredAnimator: layer management
// ============================================================================
static void test_layered_animator_management() {
    std::printf("-- LayeredAnimator: Layer Management --\n");

    fm::LayeredAnimator animator;
    animator.addLayer("A");
    animator.addLayer("B");
    animator.addLayer("C");
    CHECK(animator.layerCount() == 3);

    CHECK(animator.getLayer("B") != nullptr);
    CHECK(animator.getLayer("B")->name == "B");
    CHECK(animator.getLayer("Nonexistent") == nullptr);

    CHECK(animator.removeLayer("B"));
    CHECK(animator.layerCount() == 2);
    CHECK(animator.getLayer("B") == nullptr);

    CHECK(!animator.removeLayer("Nonexistent"));
}

// ============================================================================
// Determinism
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    auto walk = makeClip("Walk", 1.0f);
    auto run = makeClip("Run", 1.0f);

    fm::LayeredAnimator a1, a2;
    for (auto& a : {&a1, &a2}) {
        a->addLayer("Locomotion");
        a->getLayer("Locomotion")->clip = &walk;
        a->getLayer("Locomotion")->mask.setAll();
    }

    for (int i = 0; i < 10; ++i) {
        a1.update(0.016f);
        a2.update(0.016f);
    }

    auto p1 = a1.sample(1);
    auto p2 = a2.sample(1);

    CHECK_NEAR(p1[0].position.x, p2[0].position.x, 0.001f);
    CHECK_NEAR(p1[0].position.y, p2[0].position.y, 0.001f);
    CHECK_NEAR(p1[0].position.z, p2[0].position.z, 0.001f);
}

int main() {
    std::printf("=== Blend Trees & Layered Animation Tests (Step 31e) ===\n\n");

    test_anim_parameter();
    test_bone_mask();
    test_animation_layer();
    test_blend1d_node();
    test_blend1d_single();
    test_blend2d_node();
    test_blend_tree();
    test_layered_animator_single();
    test_layered_animator_two_layers();
    test_layered_animator_blend_tree();
    test_layered_animator_weight();
    test_layered_animator_inactive();
    test_layered_animator_params();
    test_layered_animator_management();
    test_determinism();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
