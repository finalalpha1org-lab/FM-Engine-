// ============================================================================
// FM Engine — Animation Layer System Tests (Step 31l)
// ----------------------------------------------------------------------------
// Tests for AnimLayerMask, AnimLayer, AnimLayerBlender,
// AnimLayerStack, and AnimLayerController.
//
// License: MIT / FM Engine.
// ============================================================================
#include "animation/AnimLayers.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using fm::Vec3;
using fm::Vec4;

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

// Helper: creates a pose with the given bone count, all identity.
static std::vector<fm::BonePose> makePose(std::size_t boneCount) {
    std::vector<fm::BonePose> pose(boneCount);
    for (auto& p : pose) {
        p.position = Vec3(0, 0, 0);
        p.rotation = fm::Quat::identity();
        p.scale = Vec3(1, 1, 1);
        p.animated = false;
    }
    return pose;
}

// ============================================================================
// AnimLayerMask: basic
// ============================================================================
static void test_mask_basic() {
    std::printf("-- AnimLayerMask: Basic --\n");

    fm::AnimLayerMask mask;
    CHECK(mask.empty());
    CHECK(mask.count() == 0);

    mask.setBone(0);
    mask.setBone(3);
    mask.setBone(7);

    CHECK(mask.covers(0));
    CHECK(mask.covers(3));
    CHECK(mask.covers(7));
    CHECK(!mask.covers(1));
    CHECK(!mask.covers(5));
    CHECK(!mask.covers(10));
    CHECK(mask.count() == 3);
    CHECK(!mask.empty());

    mask.setBone(3, false);
    CHECK(!mask.covers(3));
    CHECK(mask.count() == 2);

    mask.clear();
    CHECK(mask.empty());
}

// ============================================================================
// AnimLayerMask: range
// ============================================================================
static void test_mask_range() {
    std::printf("-- AnimLayerMask: Range --\n");

    fm::AnimLayerMask mask;
    mask.setBoneRange(2, 5);

    CHECK(mask.covers(2));
    CHECK(mask.covers(3));
    CHECK(mask.covers(4));
    CHECK(mask.covers(5));
    CHECK(!mask.covers(1));
    CHECK(!mask.covers(6));
    CHECK(mask.count() == 4);
}

// ============================================================================
// AnimLayerMask: presets
// ============================================================================
static void test_mask_presets() {
    std::printf("-- AnimLayerMask: Presets --\n");

    // 8 bones: root, spine, neck, head, leftArm, rightArm, leftLeg, rightLeg
    std::vector<std::string> bones = {
        "root", "spine", "neck", "head",
        "leftArm", "rightArm", "leftLeg", "rightLeg"
    };

    // Full body: all bones.
    fm::AnimLayerMask full;
    full.applyPreset(fm::AnimLayerMask::Preset::FullBody, bones);
    CHECK(full.count() == 8);
    CHECK(full.covers(0));
    CHECK(full.covers(7));

    // Upper body: spine, neck, head, arms.
    fm::AnimLayerMask upper;
    upper.applyPreset(fm::AnimLayerMask::Preset::UpperBody, bones);
    CHECK(upper.covers(1));  // spine
    CHECK(upper.covers(2));  // neck
    CHECK(upper.covers(3));  // head
    CHECK(upper.covers(4));  // leftArm
    CHECK(upper.covers(5));  // rightArm
    CHECK(!upper.covers(0));  // root
    CHECK(!upper.covers(6));  // leftLeg
    CHECK(!upper.covers(7));  // rightLeg

    // Lower body: root, legs.
    fm::AnimLayerMask lower;
    lower.applyPreset(fm::AnimLayerMask::Preset::LowerBody, bones);
    CHECK(lower.covers(0));  // root
    CHECK(lower.covers(6));  // leftLeg
    CHECK(lower.covers(7));  // rightLeg
    CHECK(!lower.covers(3));  // head

    // Left arm: only leftArm.
    fm::AnimLayerMask leftArm;
    leftArm.applyPreset(fm::AnimLayerMask::Preset::LeftArm, bones);
    CHECK(leftArm.covers(4));  // leftArm
    CHECK(!leftArm.covers(5));  // rightArm

    // Right leg: only rightLeg.
    fm::AnimLayerMask rightLeg;
    rightLeg.applyPreset(fm::AnimLayerMask::Preset::RightLeg, bones);
    CHECK(rightLeg.covers(7));  // rightLeg
    CHECK(!rightLeg.covers(6));  // leftLeg
}

// ============================================================================
// AnimLayerMask: bitmask
// ============================================================================
static void test_mask_bitmask() {
    std::printf("-- AnimLayerMask: Bitmask --\n");

    fm::AnimLayerMask mask;
    mask.setBitmask(0x0F);  // bones 0-3

    CHECK(mask.covers(0));
    CHECK(mask.covers(3));
    CHECK(!mask.covers(4));

    std::uint64_t bm = mask.getBitmask();
    CHECK(bm == 0x0F);

    mask.setBitmask(0xFF00);  // bones 8-15
    CHECK(mask.covers(8));
    CHECK(mask.covers(15));
    CHECK(!mask.covers(0));
}

// ============================================================================
// AnimLayer: basic
// ============================================================================
static void test_layer_basic() {
    std::printf("-- AnimLayer: Basic --\n");

    fm::AnimLayer layer;
    layer.name = "upper_body";
    layer.blendMode = fm::AnimBlendMode::Overwrite;
    layer.weight = 1.0f;
    layer.enabled = true;

    // Empty pose → not active.
    CHECK(!layer.isActive());

    auto pose = makePose(4);
    layer.pose = pose;

    CHECK(layer.isActive());
    CHECK(layer.name == "upper_body");

    // Disable → not active.
    layer.enabled = false;
    CHECK(!layer.isActive());

    // Zero weight → not active.
    layer.enabled = true;
    layer.weight = 0.0f;
    CHECK(!layer.isActive());
}

// ============================================================================
// AnimLayerBlender: overwrite
// ============================================================================
static void test_blender_overwrite() {
    std::printf("-- AnimLayerBlender: Overwrite --\n");

    // Base pose: bone 0 at (1, 0, 0), bone 1 at (2, 0, 0).
    auto base = makePose(2);
    base[0].position = Vec3(1, 0, 0);
    base[0].animated = true;
    base[1].position = Vec3(2, 0, 0);
    base[1].animated = true;

    // Layer pose: bone 0 at (5, 0, 0), bone 1 not covered.
    fm::AnimLayer layer;
    layer.blendMode = fm::AnimBlendMode::Overwrite;
    layer.weight = 1.0f;
    layer.mask.setBone(0);
    auto layerPose = makePose(2);
    layerPose[0].position = Vec3(5, 0, 0);
    layerPose[0].animated = true;
    layer.setPose(layerPose);

    auto result = fm::AnimLayerBlender::blendLayer(base, layer, 2);

    // Bone 0 should be replaced by layer value.
    CHECK_NEAR(result[0].position.x, 5.0f, 0.001f);
    // Bone 1 not covered → retains base.
    CHECK_NEAR(result[1].position.x, 2.0f, 0.001f);
}

// ============================================================================
// AnimLayerBlender: crossfade
// ============================================================================
static void test_blender_crossfade() {
    std::printf("-- AnimLayerBlender: Crossfade --\n");

    auto base = makePose(1);
    base[0].position = Vec3(0, 0, 0);
    base[0].animated = true;

    fm::AnimLayer layer;
    layer.blendMode = fm::AnimBlendMode::Crossfade;
    layer.weight = 0.5f;
    layer.mask.setBone(0);
    auto layerPose = makePose(1);
    layerPose[0].position = Vec3(10, 0, 0);
    layerPose[0].animated = true;
    layer.setPose(layerPose);

    auto result = fm::AnimLayerBlender::blendLayer(base, layer, 1);

    // At 0.5 weight, position should be 5.
    CHECK_NEAR(result[0].position.x, 5.0f, 0.001f);

    // At weight 1.0, fully layer.
    layer.weight = 1.0f;
    result = fm::AnimLayerBlender::blendLayer(base, layer, 1);
    CHECK_NEAR(result[0].position.x, 10.0f, 0.001f);

    // At weight 0.0, fully base.
    layer.weight = 0.0f;
    result = fm::AnimLayerBlender::blendLayer(base, layer, 1);
    CHECK_NEAR(result[0].position.x, 0.0f, 0.001f);
}

// ============================================================================
// AnimLayerBlender: additive
// ============================================================================
static void test_blender_additive() {
    std::printf("-- AnimLayerBlender: Additive --\n");

    // Base pose: bone 0 at origin, identity rotation.
    auto base = makePose(1);
    base[0].position = Vec3(0, 0, 0);
    base[0].animated = true;

    // Layer pose: bone 0 with rotation delta and position delta.
    fm::AnimLayer layer;
    layer.blendMode = fm::AnimBlendMode::Additive;
    layer.weight = 1.0f;
    layer.mask.setBone(0);
    auto layerPose = makePose(1);
    // 90° rotation around Y.
    layerPose[0].rotation = fm::Quat::fromAxisAngle(Vec3(0, 1, 0),
                                                   3.14159f * 0.5f);
    layerPose[0].position = Vec3(0, 1, 0);
    layerPose[0].animated = true;
    layer.setPose(layerPose);

    auto result = fm::AnimLayerBlender::blendLayer(base, layer, 1);

    // Position should have the additive delta.
    CHECK_NEAR(result[0].position.y, 1.0f, 0.01f);

    // Rotation should be the applied delta.
    // The resulting rotation should equal the layer rotation.
    float angle = result[0].rotation.angleBetween(layerPose[0].rotation);
    CHECK_NEAR(angle, 0.0f, 0.01f);

    // With weight 0.5, the delta should be halved.
    layer.weight = 0.5f;
    result = fm::AnimLayerBlender::blendLayer(base, layer, 1);
    CHECK_NEAR(result[0].position.y, 0.5f, 0.01f);
}

// ============================================================================
// AnimLayerBlender: mask filtering
// ============================================================================
static void test_blender_mask_filtering() {
    std::printf("-- AnimLayerBlender: Mask Filtering --\n");

    auto base = makePose(3);
    base[0].position = Vec3(0, 0, 0);
    base[0].animated = true;
    base[1].position = Vec3(0, 0, 0);
    base[1].animated = true;
    base[2].position = Vec3(0, 0, 0);
    base[2].animated = true;

    fm::AnimLayer layer;
    layer.blendMode = fm::AnimBlendMode::Overwrite;
    layer.weight = 1.0f;
    layer.mask.setBone(1);  // only bone 1
    auto layerPose = makePose(3);
    layerPose[0].position = Vec3(99, 0, 0);
    layerPose[1].position = Vec3(42, 0, 0);
    layerPose[2].position = Vec3(99, 0, 0);
    layer.setPose(layerPose);

    auto result = fm::AnimLayerBlender::blendLayer(base, layer, 3);

    // Only bone 1 should be affected.
    CHECK_NEAR(result[0].position.x, 0.0f, 0.001f);
    CHECK_NEAR(result[1].position.x, 42.0f, 0.001f);
    CHECK_NEAR(result[2].position.x, 0.0f, 0.001f);
}

// ============================================================================
// AnimLayerBlender: disabled layer
// ============================================================================
static void test_blender_disabled() {
    std::printf("-- AnimLayerBlender: Disabled --\n");

    auto base = makePose(1);
    base[0].position = Vec3(3, 0, 0);
    base[0].animated = true;

    fm::AnimLayer layer;
    layer.enabled = false;
    layer.blendMode = fm::AnimBlendMode::Overwrite;
    layer.mask.setBone(0);
    auto layerPose = makePose(1);
    layerPose[0].position = Vec3(99, 0, 0);
    layer.setPose(layerPose);

    auto result = fm::AnimLayerBlender::blendLayer(base, layer, 1);
    // Disabled layer → base unchanged.
    CHECK_NEAR(result[0].position.x, 3.0f, 0.001f);
}

// ============================================================================
// AnimLayerBlender: blend multiple layers
// ============================================================================
static void test_blender_multiple() {
    std::printf("-- AnimLayerBlender: Multiple Layers --\n");

    auto base = makePose(2);
    base[0].position = Vec3(0, 0, 0);
    base[0].animated = true;
    base[1].position = Vec3(0, 0, 0);
    base[1].animated = true;

    // Layer A: overwrite bone 0 to (10, 0, 0).
    fm::AnimLayer layerA;
    layerA.name = "A";
    layerA.blendMode = fm::AnimBlendMode::Overwrite;
    layerA.weight = 1.0f;
    layerA.mask.setBone(0);
    auto poseA = makePose(2);
    poseA[0].position = Vec3(10, 0, 0);
    poseA[0].animated = true;
    layerA.setPose(poseA);

    // Layer B: overwrite bone 1 to (20, 0, 0).
    fm::AnimLayer layerB;
    layerB.name = "B";
    layerB.blendMode = fm::AnimBlendMode::Overwrite;
    layerB.weight = 1.0f;
    layerB.mask.setBone(1);
    auto poseB = makePose(2);
    poseB[1].position = Vec3(20, 0, 0);
    poseB[1].animated = true;
    layerB.setPose(poseB);

    auto result = fm::AnimLayerBlender::blendLayers(
        base, {layerA, layerB}, 2);

    CHECK_NEAR(result[0].position.x, 10.0f, 0.001f);
    CHECK_NEAR(result[1].position.x, 20.0f, 0.001f);
}

// ============================================================================
// AnimLayerStack: basic
// ============================================================================
static void test_stack_basic() {
    std::printf("-- AnimLayerStack: Basic --\n");

    fm::AnimLayerStack stack;
    CHECK(stack.empty());

    fm::AnimLayerMask mask;
    mask.setBone(0);

    auto idx = stack.addLayer("layer1", fm::AnimBlendMode::Overwrite, mask);
    CHECK(idx == 0);
    CHECK(stack.layerCount() == 1);

    stack.addLayer("layer2", fm::AnimBlendMode::Additive, mask);
    CHECK(stack.layerCount() == 2);

    // Find by name.
    CHECK(stack.findLayer("layer1") != nullptr);
    CHECK(stack.findLayer("nonexistent") == nullptr);

    // Set weight by name.
    stack.setLayerWeight("layer1", 0.5f);
    CHECK_NEAR(stack.findLayer("layer1")->weight, 0.5f, 0.001f);

    // Remove by name.
    stack.removeLayerByName("layer1");
    CHECK(stack.layerCount() == 1);
    CHECK(stack.findLayer("layer1") == nullptr);

    // Clear.
    stack.clear();
    CHECK(stack.empty());
}

// ============================================================================
// AnimLayerStack: apply
// ============================================================================
static void test_stack_apply() {
    std::printf("-- AnimLayerStack: Apply --\n");

    fm::AnimLayerStack stack;
    fm::AnimLayerMask mask;
    mask.setBone(0);

    // Base layer: overwrite bone 0 to (10, 0, 0).
    fm::AnimLayer base;
    base.name = "base";
    base.blendMode = fm::AnimBlendMode::Overwrite;
    base.weight = 1.0f;
    base.mask = mask;
    auto basePose = makePose(2);
    basePose[0].position = Vec3(10, 0, 0);
    basePose[0].animated = true;
    base.setPose(basePose);
    stack.addLayer(base);

    // Upper layer: additive bone 0 with delta (0, 5, 0).
    fm::AnimLayer upper;
    upper.name = "upper";
    upper.blendMode = fm::AnimBlendMode::Additive;
    upper.weight = 1.0f;
    upper.mask = mask;
    auto upperPose = makePose(2);
    upperPose[0].position = Vec3(0, 5, 0);
    upperPose[0].animated = true;
    upper.setPose(upperPose);
    stack.addLayer(upper);

    auto baseInput = makePose(2);
    auto result = stack.apply(baseInput, 2);

    // Bone 0 should have base (10,0,0) + additive delta (0,5,0) = (10,5,0).
    CHECK_NEAR(result[0].position.x, 10.0f, 0.01f);
    CHECK_NEAR(result[0].position.y, 5.0f, 0.01f);
}

// ============================================================================
// AnimLayerController: basic
// ============================================================================
static void test_controller_basic() {
    std::printf("-- AnimLayerController: Basic --\n");

    fm::AnimLayerController ctrl;
    ctrl.setBoneCount(4);

    // Add a layer from a clip.
    fm::AnimationClip clip;
    clip.name = "walk";
    clip.duration = 2.0f;
    // Add a track for bone 0.
    fm::AnimationTrack track;
    track.boneIndex = 0;
    fm::AnimKeyframe kf1;
    kf1.time = 0.0f;
    kf1.position = Vec3(0, 0, 0);
    track.addKeyframe(kf1);
    fm::AnimKeyframe kf2;
    kf2.time = 1.0f;
    kf2.position = Vec3(1, 0, 0);
    track.addKeyframe(kf2);
    clip.tracks.push_back(track);

    fm::AnimLayerMask mask;
    mask.setBone(0);

    auto idx = ctrl.addLayerFromClip("walk_layer",
        fm::AnimBlendMode::Overwrite, mask, clip, 0.5f);

    CHECK(idx >= 0);
    CHECK(ctrl.stack.layerCount() == 1);

    // Blended pose should reflect the clip at t=0.5.
    auto result = ctrl.getBlendedPose();
    CHECK(result.size() == 4);
    CHECK_NEAR(result[0].position.x, 0.5f, 0.01f);
}

// ============================================================================
// AnimLayerController: layer weight
// ============================================================================
static void test_controller_weight() {
    std::printf("-- AnimLayerController: Layer Weight --\n");

    fm::AnimLayerController ctrl;
    ctrl.setBoneCount(1);

    // Set base pose.
    auto base = makePose(1);
    base[0].position = Vec3(0, 0, 0);
    base[0].animated = true;
    ctrl.setBasePose(base);

    // Add layer with overwrite pose.
    fm::AnimLayerMask mask;
    mask.setBone(0);

    fm::AnimLayer layer;
    layer.name = "test";
    layer.blendMode = fm::AnimBlendMode::Crossfade;
    layer.weight = 1.0f;
    layer.mask = mask;
    auto layerPose = makePose(1);
    layerPose[0].position = Vec3(10, 0, 0);
    layerPose[0].animated = true;
    layer.setPose(layerPose);
    ctrl.stack.addLayer(layer);

    // At weight 1.0, fully layer.
    auto result = ctrl.getBlendedPose();
    CHECK_NEAR(result[0].position.x, 10.0f, 0.01f);

    // At weight 0.5, half blend.
    ctrl.setLayerWeight("test", 0.5f);
    result = ctrl.getBlendedPose();
    CHECK_NEAR(result[0].position.x, 5.0f, 0.01f);

    // At weight 0.0, fully base.
    ctrl.setLayerWeight("test", 0.0f);
    result = ctrl.getBlendedPose();
    CHECK_NEAR(result[0].position.x, 0.0f, 0.01f);
}

// ============================================================================
// AnimLayerController: upper/lower body
// ============================================================================
static void test_controller_upper_lower() {
    std::printf("-- AnimLayerController: Upper/Lower Body --\n");

    // 4 bones: spine(0), leftArm(1), rightArm(2), leftLeg(3)
    fm::AnimLayerController ctrl;
    ctrl.setBoneCount(4);

    // Base pose: all at origin.
    auto base = makePose(4);
    for (auto& p : base) p.animated = true;
    ctrl.setBasePose(base);

    // Upper body layer: affects bones 0, 1, 2 (spine, arms).
    fm::AnimLayerMask upperMask;
    upperMask.setBone(0);
    upperMask.setBone(1);
    upperMask.setBone(2);

    fm::AnimLayer upper;
    upper.name = "upper";
    upper.blendMode = fm::AnimBlendMode::Overwrite;
    upper.weight = 1.0f;
    upper.mask = upperMask;
    auto upperPose = makePose(4);
    upperPose[0].position = Vec3(0, 5, 0);  // spine moves up
    upperPose[1].position = Vec3(1, 0, 0);  // left arm
    upperPose[2].position = Vec3(-1, 0, 0); // right arm
    upperPose[0].animated = true;
    upperPose[1].animated = true;
    upperPose[2].animated = true;
    upper.setPose(upperPose);
    ctrl.stack.addLayer(upper);

    // Lower body layer: affects bone 3 (left leg).
    fm::AnimLayerMask lowerMask;
    lowerMask.setBone(3);

    fm::AnimLayer lower;
    lower.name = "lower";
    lower.blendMode = fm::AnimBlendMode::Overwrite;
    lower.weight = 1.0f;
    lower.mask = lowerMask;
    auto lowerPose = makePose(4);
    lowerPose[3].position = Vec3(0, 0, 10);  // leg moves forward
    lowerPose[3].animated = true;
    lower.setPose(lowerPose);
    ctrl.stack.addLayer(lower);

    auto result = ctrl.getBlendedPose();

    // Upper body bones should be from upper layer.
    CHECK_NEAR(result[0].position.y, 5.0f, 0.01f);
    CHECK_NEAR(result[1].position.x, 1.0f, 0.01f);
    CHECK_NEAR(result[2].position.x, -1.0f, 0.01f);

    // Lower body bone should be from lower layer.
    CHECK_NEAR(result[3].position.z, 10.0f, 0.01f);
}

// ============================================================================
// AnimLayerController: update layers
// ============================================================================
static void test_controller_update() {
    std::printf("-- AnimLayerController: Update Layers --\n");

    fm::AnimLayerController ctrl;
    ctrl.setBoneCount(1);

    // Create a clip with keyframes at t=0 and t=1.
    fm::AnimationClip clip;
    clip.name = "test_anim";
    clip.duration = 2.0f;
    fm::AnimationTrack track;
    track.boneIndex = 0;
    fm::AnimKeyframe kf1;
    kf1.time = 0.0f;
    kf1.position = Vec3(0, 0, 0);
    track.addKeyframe(kf1);
    fm::AnimKeyframe kf2;
    kf2.time = 1.0f;
    kf2.position = Vec3(10, 0, 0);
    track.addKeyframe(kf2);
    clip.tracks.push_back(track);

    fm::AnimLayerMask mask;
    mask.setBone(0);

    ctrl.addLayerFromClip("test", fm::AnimBlendMode::Overwrite, mask, clip, 0.0f);

    // Initial: t=0, position should be 0.
    auto result = ctrl.getBlendedPose();
    CHECK_NEAR(result[0].position.x, 0.0f, 0.01f);

    // Update by 0.5s → t=0.5, position should be ~5.
    ctrl.updateAllLayers(0.5f);
    result = ctrl.getBlendedPose();
    CHECK_NEAR(result[0].position.x, 5.0f, 0.01f);

    // Update by 0.5s → t=1.0, position should be ~10.
    ctrl.updateAllLayers(0.5f);
    result = ctrl.getBlendedPose();
    CHECK_NEAR(result[0].position.x, 10.0f, 0.01f);

    // Update past duration → loops to 0.
    ctrl.updateAllLayers(2.0f);
    result = ctrl.getBlendedPose();
    CHECK_NEAR(result[0].position.x, 0.0f, 0.01f);
}

// ============================================================================
// AnimLayerController: clear
// ============================================================================
static void test_controller_clear() {
    std::printf("-- AnimLayerController: Clear --\n");

    fm::AnimLayerController ctrl;
    ctrl.setBoneCount(2);

    fm::AnimLayerMask mask;
    mask.setBone(0);
    ctrl.stack.addLayer("layer1", fm::AnimBlendMode::Overwrite, mask);
    ctrl.stack.addLayer("layer2", fm::AnimBlendMode::Additive, mask);

    CHECK(ctrl.stack.layerCount() == 2);
    ctrl.clear();
    CHECK(ctrl.stack.empty());
}

// ============================================================================
// Integration: aim while walking
// ============================================================================
static void test_integration_aim_while_walking() {
    std::printf("-- Integration: Aim While Walking --\n");

    // 3 bones: spine(0), rightArm(1), leftLeg(2)
    fm::AnimLayerController ctrl;
    ctrl.setBoneCount(3);

    // Base pose: walk cycle (bones at origin).
    auto base = makePose(3);
    base[0].animated = true;
    base[1].animated = true;
    base[2].animated = true;
    ctrl.setBasePose(base);

    // Walk layer: affects lower body (leg).
    fm::AnimLayerMask walkMask;
    walkMask.setBone(2);

    fm::AnimLayer walk;
    walk.name = "walk";
    walk.blendMode = fm::AnimBlendMode::Overwrite;
    walk.weight = 1.0f;
    walk.mask = walkMask;
    auto walkPose = makePose(3);
    walkPose[2].position = Vec3(0, 0, 1);  // leg forward
    walkPose[2].animated = true;
    walk.setPose(walkPose);
    ctrl.stack.addLayer(walk);

    // Aim layer: affects upper body (spine, arm).
    fm::AnimLayerMask aimMask;
    aimMask.setBone(0);
    aimMask.setBone(1);

    fm::AnimLayer aim;
    aim.name = "aim";
    aim.blendMode = fm::AnimBlendMode::Overwrite;
    aim.weight = 1.0f;
    aim.mask = aimMask;
    auto aimPose = makePose(3);
    aimPose[0].position = Vec3(0, 1, 0);   // spine raises
    aimPose[1].position = Vec3(0, 0, 2);   // arm extends forward
    aimPose[0].animated = true;
    aimPose[1].animated = true;
    aim.setPose(aimPose);
    ctrl.stack.addLayer(aim);

    auto result = ctrl.getBlendedPose();

    // Upper body: from aim layer.
    CHECK_NEAR(result[0].position.y, 1.0f, 0.01f);
    CHECK_NEAR(result[1].position.z, 2.0f, 0.01f);

    // Lower body: from walk layer.
    CHECK_NEAR(result[2].position.z, 1.0f, 0.01f);
}

int main() {
    std::printf("=== Animation Layer System Tests (Step 31l) ===\n\n");

    test_mask_basic();
    test_mask_range();
    test_mask_presets();
    test_mask_bitmask();
    test_layer_basic();
    test_blender_overwrite();
    test_blender_crossfade();
    test_blender_additive();
    test_blender_mask_filtering();
    test_blender_disabled();
    test_blender_multiple();
    test_stack_basic();
    test_stack_apply();
    test_controller_basic();
    test_controller_weight();
    test_controller_upper_lower();
    test_controller_update();
    test_controller_clear();
    test_integration_aim_while_walking();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
