// ============================================================================
// FM Engine — Skeletal Animation & Animation Pipeline Tests (Step 18k)
// ----------------------------------------------------------------------------
// Verifies:
//   1. Skeleton: hierarchy construction, forward-kinematics world
//      matrices, bind pose, inverse-bind matrices, validation.
//   2. Animation clips: track building, keyframe interpolation (linear
//      position/scale, slerp rotation), clip sampling at time t.
//   3. Skinning: skin matrices, vertex skinning math (weighted blend),
//      normal skinning, full mesh skinning.
//   4. Animator: clip playback, time advancement, looping, pose
//      application to a skeleton.
//   5. Scene: skeleton/animator component storage, updateAnimations.
//   6. Skinned renderer: CPU-skinned draw through the Null backend.
// ============================================================================

#include "animation/AnimationClip.h"
#include "animation/Skeleton.h"
#include "animation/Skinning.h"
#include "ecs/Animator.h"
#include "ecs/Scene.h"
#include "rendering/SkinnedRenderer.h"
#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace fm;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_failures;                                                   \
            std::printf("FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg);     \
        }                                                                   \
    } while (0)

#define CHECK_NEAR(a, b, eps, msg)                                          \
    do {                                                                    \
        ++g_checks;                                                         \
        double d = std::abs(static_cast<double>(a) -                        \
                            static_cast<double>(b));                         \
        if (d > (eps)) {                                                    \
            ++g_failures;                                                   \
            std::printf("FAIL [%s:%d]: %s (got %f, want %f)\n", __FILE__,  \
                        __LINE__, msg, (double)(a), (double)(b));          \
        }                                                                   \
    } while (0)

// ---------------------------------------------------------------------------
// 1. Skeleton
// ---------------------------------------------------------------------------
static void testSkeleton() {
    std::printf("== Skeleton ==\n");

    fm::Skeleton sk;
    CHECK(sk.boneCount() == 0, "empty skeleton has no bones");
    CHECK(sk.boneCount() == sk.localMatrices().size(),
          "localMatrices matches boneCount");
    CHECK(sk.worldMatrices().size() == sk.boneCount(),
          "worldMatrices sized to boneCount");
    CHECK(sk.bindPoseWorldMatrices().size() == sk.boneCount(),
          "bind pose matrices sized to boneCount");
    CHECK(sk.inverseBindMatrices().size() == sk.boneCount(),
          "inverse-bind matrices sized to boneCount");

    // Build a 3-bone chain: root at origin, child at +x, grandchild at +x.
    int root = sk.addBone("root", -1, fm::Vec3{0.0f, 0.0f, 0.0f});
    int child = sk.addBone("child", root, fm::Vec3{2.0f, 0.0f, 0.0f});
    int grand = sk.addBone("grand", child, fm::Vec3{3.0f, 0.0f, 0.0f});
    CHECK(root == 0, "root bone is first bone");
    CHECK(child == 1 && grand == 2, "bone indices sequential");
    CHECK(sk.bone(child).parentIndex == root, "child parent is root");
    CHECK(sk.bone(grand).parentIndex == child, "grandchild parent is child");
    CHECK(sk.rootIndex() == root, "rootIndex is root");
    CHECK(sk.boneCount() == 3, "skeleton has 3 bones");

    sk.computeWorldMatrices();
    const auto& wm = sk.worldMatrices();
    fm::Vec3 rootPos = wm[root].getTranslation();
    fm::Vec3 childPos = wm[child].getTranslation();
    fm::Vec3 grandPos = wm[grand].getTranslation();
    CHECK_NEAR(rootPos.x, 0.0f, 1e-5f, "root FK at origin");
    CHECK_NEAR(childPos.x, 2.0f, 1e-5f, "child FK at local offset");
    CHECK_NEAR(grandPos.x, 5.0f, 1e-5f, "grandchild FK accumulates chain");

    // Rotate the root by 90° about Z: the whole chain swings.
    sk.bone(root).localRotation =
        fm::Quat::fromAxisAngle(fm::Vec3{0.0f, 0.0f, 1.0f},
                                3.14159265358979f / 2.0f);
    sk.computeWorldMatrices();
    const auto& wm2 = sk.worldMatrices();
    fm::Vec3 grandPos2 = wm2[grand].getTranslation();
    CHECK_NEAR(grandPos2.x, 0.0f, 1e-4f, "rotated chain: x collapses");
    CHECK_NEAR(grandPos2.y, 5.0f, 1e-4f, "rotated chain: y = chain length");

    // Bind pose / inverse bind: at bind pose, world * inverseBind == I.
    const auto& bind = sk.bindPoseWorldMatrices();
    const auto& invBind = sk.inverseBindMatrices();
    for (std::size_t i = 0; i < bind.size(); ++i) {
        fm::Mat4 prod = bind[i] * invBind[i];
        fm::Vec3 t = prod.getTranslation();
        CHECK_NEAR(t.x, 0.0f, 1e-5f, "bind * inverseBind translation ~ 0");
        CHECK_NEAR(t.y, 0.0f, 1e-5f, "bind * inverseBind translation ~ 0");
        CHECK_NEAR(t.z, 0.0f, 1e-5f, "bind * inverseBind translation ~ 0");
    }

    // validate
    fm::Skeleton bad;
    bad.addBone("a", -1, fm::Vec3{0, 0, 0});
    bad.addBone("b", 0, fm::Vec3{1, 0, 0});
    CHECK(bad.validate(), "valid simple skeleton");

    fm::Skeleton cycle;
    int cy0 = cycle.addBone("a", -1, fm::Vec3{0, 0, 0});
    int cy1 = cycle.addBone("b", cy0, fm::Vec3{1, 0, 0});
    cycle.bone(cy1).parentIndex = cy0;
    // Force a cycle: bone 0 parent = bone 1.
    cycle.bone(cy0).parentIndex = cy1;
    CHECK(!cycle.validate(), "cycle detected as invalid");

    fm::Skeleton twoRoot;
    twoRoot.addBone("a", -1, fm::Vec3{0, 0, 0});
    twoRoot.addBone("b", 0, fm::Vec3{1, 0, 0});
    // Force a second root by reparenting bone 1 to root as well.
    twoRoot.bone(1).parentIndex = -1;
    CHECK(!twoRoot.validate(), "two roots detected as invalid");

    // A bone's local rotation rotates its children (not itself): the
    // child keeps its local position but the grandchild swings around it.
    fm::Skeleton rot;
    int r0 = rot.addBone("r0", -1, fm::Vec3{0, 0, 0});
    int r1 = rot.addBone("r1", r0, fm::Vec3{1, 0, 0});
    int r2 = rot.addBone("r2", r1, fm::Vec3{1, 0, 0});
    rot.bone(r1).localRotation =
        fm::Quat::fromAxisAngle(fm::Vec3{0.0f, 0.0f, 1.0f},
                                3.14159265358979f / 3.0f);
    rot.computeWorldMatrices();
    fm::Vec3 p1 = rot.worldMatrices()[r1].getTranslation();
    CHECK_NEAR(p1.x, 1.0f, 1e-5f, "rotated bone keeps its own position");
    fm::Vec3 p2 = rot.worldMatrices()[r2].getTranslation();
    CHECK_NEAR(p2.x, 1.0f + 0.5f, 1e-5f,
               "grandchild: x = child + cos(60)");
    CHECK_NEAR(p2.y, 0.866025f, 1e-5f,
               "grandchild: y = sin(60)");
}

// ---------------------------------------------------------------------------
// 2. Animation clips
// ---------------------------------------------------------------------------
static void testAnimationClip() {
    std::printf("== Animation Clips ==\n");

    fm::AnimationClip clip;
    clip.name = "wave";

    // Bone 0 track: position keyframes at t=0 and t=1.
    fm::AnimationTrack& t0 = clip.tracks.emplace_back();
    t0.boneIndex = 0;
    fm::AnimKeyframe k0;
    k0.time = 0.0f;
    k0.position = fm::Vec3{0.0f, 0.0f, 0.0f};
    t0.addKeyframe(k0);
    fm::AnimKeyframe k1;
    k1.time = 1.0f;
    k1.position = fm::Vec3{2.0f, 0.0f, 0.0f};
    t0.addKeyframe(k1);

    // Adding out of order must sort.
    fm::AnimKeyframe kMid;
    kMid.time = 0.5f;
    kMid.position = fm::Vec3{1.0f, 0.0f, 0.0f};
    t0.addKeyframe(kMid);
    CHECK(t0.keyframes.size() == 3, "track holds 3 keyframes");
    CHECK(t0.keyframes[0].time == 0.0f, "keyframes sorted: first t=0");
    CHECK(t0.keyframes[1].time == 0.5f, "keyframes sorted: mid t=0.5");
    CHECK(t0.keyframes[2].time == 1.0f, "keyframes sorted: last t=1");

    // Rotation track with slerp: identity → 180° about Y.
    fm::AnimationTrack& t1 = clip.tracks.emplace_back();
    t1.boneIndex = 1;
    fm::AnimKeyframe r0;
    r0.time = 0.0f;
    r0.rotation = fm::Quat::identity();
    t1.addKeyframe(r0);
    fm::AnimKeyframe r1;
    r1.time = 1.0f;
    r1.rotation = fm::Quat::fromAxisAngle(fm::Vec3{0.0f, 1.0f, 0.0f},
                                          3.14159265358979f);
    t1.addKeyframe(r1);

    clip.computeDuration();
    CHECK_NEAR(clip.duration, 1.0f, 1e-6f, "clip duration = max keyframe");

    // Sampling at t=0.25: position linear, rotation halfway (90°).
    auto poses = fm::sampleClip(clip, 2, 0.25f);
    CHECK(poses.size() == 2, "sample returns 2 poses");
    CHECK(poses[0].animated, "bone 0 animated");
    CHECK(poses[1].animated, "bone 1 animated");
    CHECK_NEAR(poses[0].position.x, 0.5f, 1e-5f, "pos lerp t=0.25");

    fm::Quat half = fm::Quat::slerp(fm::Quat::identity(),
                                    fm::Quat::fromAxisAngle(
                                        fm::Vec3{0.0f, 1.0f, 0.0f},
                                        3.14159265358979f),
                                    0.25f);
    fm::Vec3 axis(0.0f, 1.0f, 0.0f);
    float angle = 2.0f * std::acos(std::min(1.0f, std::abs(half.w)));
    CHECK_NEAR(angle, 3.14159265358979f * 0.25f, 1e-3f,
               "rotation slerp at t=0.25 is 45°");

    // Sampling clamps before/after: t=-5 → first keyframe.
    auto posesNeg = fm::sampleClip(clip, 2, -5.0f);
    CHECK_NEAR(posesNeg[0].position.x, 0.0f, 1e-6f, "t<0 clamps to first");
    auto posesOver = fm::sampleClip(clip, 2, 5.0f);
    CHECK_NEAR(posesOver[0].position.x, 2.0f, 1e-6f, "t>dur clamps to last");

    // Bone without a track is un-animated.
    auto poses2 = fm::sampleClip(clip, 3, 0.5f);
    CHECK(poses2.size() == 3, "3 bones sampled");
    CHECK(!poses2[2].animated, "bone 2 has no track");

    // Scale interpolation.
    fm::AnimationTrack& t2 = clip.tracks.emplace_back();
    t2.boneIndex = 0;
    fm::AnimKeyframe s0;
    s0.time = 0.0f;
    s0.scale = fm::Vec3{1.0f, 1.0f, 1.0f};
    t2.addKeyframe(s0);
    fm::AnimKeyframe s1;
    s1.time = 1.0f;
    s1.scale = fm::Vec3{3.0f, 3.0f, 3.0f};
    t2.addKeyframe(s1);
    auto posesS = fm::sampleClip(clip, 1, 0.5f);
    CHECK_NEAR(posesS[0].scale.x, 2.0f, 1e-5f, "scale lerp at midpoint");
}

// ---------------------------------------------------------------------------
// 3. Skinning
// ---------------------------------------------------------------------------
static void testSkinning() {
    std::printf("== Skinning ==\n");

    // 1-bone skeleton at origin (no offset), bind = identity-ish.
    fm::Skeleton sk;
    sk.addBone("root", -1, fm::Vec3{0.0f, 0.0f, 0.0f});
    sk.computeWorldMatrices();

    // Skin data: one vertex fully bound to bone 0.
    fm::SkinData skin;
    skin.vertexCount = 1;
    skin.joints.push_back(fm::SkinJoint{0, 1.0f});
    skin.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin.joints.push_back(fm::SkinJoint{-1, 0.0f});
    CHECK(skin.valid(), "skin data valid");

    std::vector<fm::Mat4> boneWorlds = sk.worldMatrices();
    std::vector<fm::Mat4> invBind = sk.inverseBindMatrices();
    auto skinMats = fm::computeSkinMatrices(boneWorlds, invBind);
    CHECK(skinMats.size() == 1, "one skin matrix");

    // At bind pose, skinning leaves the vertex where it was.
    fm::Vec3 bindPos{1.0f, 2.0f, 3.0f};
    fm::Vec3 out = fm::skinPosition(bindPos, skin.jointsForVertex(0),
                                    skinMats);
    CHECK_NEAR(out.x, 1.0f, 1e-5f, "identity skin: x unchanged");
    CHECK_NEAR(out.y, 2.0f, 1e-5f, "identity skin: y unchanged");
    CHECK_NEAR(out.z, 3.0f, 1e-5f, "identity skin: z unchanged");

    // Animate the bone: translate by +10 in X → vertex follows.
    sk.bone(0).localPosition = fm::Vec3{10.0f, 0.0f, 0.0f};
    sk.computeWorldMatrices();
    boneWorlds = sk.worldMatrices();
    skinMats = fm::computeSkinMatrices(boneWorlds, invBind);
    out = fm::skinPosition(bindPos, skin.jointsForVertex(0), skinMats);
    CHECK_NEAR(out.x, 11.0f, 1e-5f, "translated bone drags vertex");

    // Rotation by 90° about Z: (1,2,3) → (-2,1,3).
    sk.bone(0).localPosition = fm::Vec3{0.0f, 0.0f, 0.0f};
    sk.bone(0).localRotation =
        fm::Quat::fromAxisAngle(fm::Vec3{0.0f, 0.0f, 1.0f},
                                3.14159265358979f / 2.0f);
    sk.computeWorldMatrices();
    boneWorlds = sk.worldMatrices();
    skinMats = fm::computeSkinMatrices(boneWorlds, invBind);
    out = fm::skinPosition(bindPos, skin.jointsForVertex(0), skinMats);
    CHECK_NEAR(out.x, -2.0f, 1e-5f, "rotated bone: x");
    CHECK_NEAR(out.y, 1.0f, 1e-5f, "rotated bone: y");
    CHECK_NEAR(out.z, 3.0f, 1e-5f, "rotated bone: z");

    // Two-bone blend: vertex bound 0.5/0.5 to bone0 and bone1, with bone1
    // translated +4 → result = bind + 2.
    fm::Skeleton sk2;
    sk2.addBone("b0", -1, fm::Vec3{0.0f, 0.0f, 0.0f});
    sk2.addBone("b1", 0, fm::Vec3{0.0f, 0.0f, 0.0f});
    sk2.computeWorldMatrices();
    fm::SkinData skin2;
    skin2.vertexCount = 1;
    skin2.joints.push_back(fm::SkinJoint{0, 0.5f});
    skin2.joints.push_back(fm::SkinJoint{1, 0.5f});
    skin2.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin2.joints.push_back(fm::SkinJoint{-1, 0.0f});

    sk2.bone(1).localPosition = fm::Vec3{4.0f, 0.0f, 0.0f};
    sk2.computeWorldMatrices();
    auto w2 = sk2.worldMatrices();
    auto ib2 = sk2.inverseBindMatrices();
    auto sm2 = fm::computeSkinMatrices(w2, ib2);
    fm::Vec3 p2 = fm::skinPosition(bindPos, skin2.jointsForVertex(0), sm2);
    CHECK_NEAR(p2.x, 3.0f, 1e-5f, "weighted blend: (1+5)/2");

    // Normal skinning: rotating the bone rotates the normal.
    sk.bone(0).localPosition = fm::Vec3{0.0f, 0.0f, 0.0f};
    sk.bone(0).localRotation = fm::Quat::identity();
    sk.computeWorldMatrices();
    boneWorlds = sk.worldMatrices();
    skinMats = fm::computeSkinMatrices(boneWorlds, invBind);
    fm::Vec3 n = fm::skinNormal(fm::Vec3{1.0f, 0.0f, 0.0f},
                                skin.jointsForVertex(0), skinMats);
    CHECK_NEAR(n.x, 1.0f, 1e-5f, "identity skin: normal unchanged");

    sk.bone(0).localRotation =
        fm::Quat::fromAxisAngle(fm::Vec3{0.0f, 0.0f, 1.0f},
                                3.14159265358979f / 2.0f);
    sk.computeWorldMatrices();
    boneWorlds = sk.worldMatrices();
    skinMats = fm::computeSkinMatrices(boneWorlds, invBind);
    n = fm::skinNormal(fm::Vec3{1.0f, 0.0f, 0.0f},
                       skin.jointsForVertex(0), skinMats);
    CHECK_NEAR(n.x, 0.0f, 1e-5f, "rotated skin: normal.x");
    CHECK_NEAR(n.y, 1.0f, 1e-5f, "rotated skin: normal.y");

    // Full mesh skinning: 2 vertices, one per bone.
    fm::SkinData skin3;
    skin3.vertexCount = 2;
    skin3.joints.push_back(fm::SkinJoint{0, 1.0f});
    skin3.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin3.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin3.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin3.joints.push_back(fm::SkinJoint{1, 1.0f});
    skin3.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin3.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin3.joints.push_back(fm::SkinJoint{-1, 0.0f});

    std::vector<Vec3> pos = {fm::Vec3{0.0f, 0.0f, 0.0f}, fm::Vec3{0.0f, 0.0f, 0.0f}};
    std::vector<Vec3> nrm = {fm::Vec3{0.0f, 0.0f, 1.0f}, fm::Vec3{0.0f, 0.0f, 1.0f}};
    std::vector<Vec3> outPos, outNrm;
    sk2.bone(1).localPosition = fm::Vec3{4.0f, 0.0f, 0.0f};
    sk2.computeWorldMatrices();
    sm2 = fm::computeSkinMatrices(sk2.worldMatrices(), sk2.inverseBindMatrices());
    fm::skinMesh(pos, nrm, skin3, sm2, outPos, outNrm);
    CHECK_NEAR(outPos[0].x, 0.0f, 1e-5f, "mesh skin: v0 stays");
    CHECK_NEAR(outPos[1].x, 4.0f, 1e-5f, "mesh skin: v1 follows bone1");
    CHECK_NEAR(outNrm[1].z, 1.0f, 1e-5f, "mesh skin: normals preserved");
}

// ---------------------------------------------------------------------------
// 4. Animator
// ---------------------------------------------------------------------------
static void testAnimator() {
    std::printf("== Animator ==\n");

    // Skeleton with one bone at origin.
    fm::Skeleton sk;
    sk.addBone("root", -1, fm::Vec3{0.0f, 0.0f, 0.0f});

    // Clip: position goes 0 → 10 over 1s on bone 0.
    fm::AnimationClip clip;
    fm::AnimationTrack& t = clip.tracks.emplace_back();
    t.boneIndex = 0;
    fm::AnimKeyframe k0;
    k0.time = 0.0f;
    k0.position = fm::Vec3{0.0f, 0.0f, 0.0f};
    t.addKeyframe(k0);
    fm::AnimKeyframe k1;
    k1.time = 1.0f;
    k1.position = fm::Vec3{10.0f, 0.0f, 0.0f};
    t.addKeyframe(k1);
    clip.computeDuration();

    fm::Animator animator;
    animator.clip = &clip;
    animator.time = 0.0f;
    animator.speed = 1.0f;
    animator.loop = true;
    animator.playing = true;

    // Advance 0.25s → bone local position 2.5, world follows.
    bool applied = fm::updateAnimator(animator, sk, clip, 0.25f);
    CHECK(applied, "animator applied pose");
    CHECK_NEAR(animator.time, 0.25f, 1e-5f, "animator time advanced");
    CHECK_NEAR(sk.bone(0).localPosition.x, 2.5f, 1e-4f,
               "skeleton pose at 0.25s");
    CHECK_NEAR(sk.worldMatrices()[0].getTranslation().x, 2.5f, 1e-4f,
               "world matrix follows pose");

    // Advance 1s more → time wraps to 0.25 (loops).
    fm::updateAnimator(animator, sk, clip, 1.0f);
    CHECK_NEAR(animator.time, 0.25f, 1e-4f, "loop wraps time");

    // Non-looping: advance past the end → clamped, paused.
    animator.time = 0.0f;
    animator.loop = false;
    fm::updateAnimator(animator, sk, clip, 2.0f);
    CHECK_NEAR(animator.time, 1.0f, 1e-4f, "non-loop clamps to duration");
    CHECK(!animator.playing, "non-loop stops at end");

    // Stopped animator does not advance.
    animator.playing = false;
    fm::updateAnimator(animator, sk, clip, 0.5f);
    CHECK_NEAR(animator.time, 1.0f, 1e-5f, "paused animator keeps time");

    // Speed 2x: 0.25s of dt → 0.5s of time.
    animator.playing = true;
    animator.loop = true;
    animator.time = 0.0f;
    animator.speed = 2.0f;
    fm::updateAnimator(animator, sk, clip, 0.25f);
    CHECK_NEAR(animator.time, 0.5f, 1e-4f, "2x speed advances time 2x");
    CHECK_NEAR(sk.bone(0).localPosition.x, 5.0f, 1e-3f,
               "pose at t=0.5 with 2x speed");
}

// ---------------------------------------------------------------------------
// 5. Scene: skeleton/animator components
// ---------------------------------------------------------------------------
static void testSceneAnimator() {
    std::printf("== Scene Animator ==\n");

    fm::Scene scene;
    fm::Entity skEntity = scene.createEntity();
    fm::Skeleton sk;
    sk.addBone("root", -1, fm::Vec3{0.0f, 0.0f, 0.0f});
    scene.addSkeleton(skEntity, sk);
    CHECK(scene.hasSkeleton(skEntity), "skeleton component added");
    CHECK(scene.skeletonCount() == 1, "skeleton count");

    fm::AnimationClip clip;
    fm::AnimationTrack& t = clip.tracks.emplace_back();
    t.boneIndex = 0;
    fm::AnimKeyframe k0;
    k0.time = 0.0f;
    k0.position = fm::Vec3{0.0f, 0.0f, 0.0f};
    t.addKeyframe(k0);
    fm::AnimKeyframe k1;
    k1.time = 1.0f;
    k1.position = fm::Vec3{5.0f, 0.0f, 0.0f};
    t.addKeyframe(k1);
    clip.computeDuration();

    fm::Animator animator;
    animator.skeletonEntity = skEntity;
    animator.clip = &clip;
    fm::Entity animEntity = scene.createEntity();
    scene.addAnimator(animEntity, animator);
    CHECK(scene.hasAnimator(animEntity), "animator component added");
    CHECK(scene.animatorCount() == 1, "animator count");

    scene.updateAnimations(0.5f);
    CHECK_NEAR(scene.getSkeleton(skEntity).bone(0).localPosition.x, 2.5f,
               1e-4f, "scene updateAnimations drives skeleton");

    // Skeleton/animator removed with entity.
    scene.destroyEntity(skEntity);
    CHECK(!scene.hasSkeleton(skEntity), "skeleton removed with entity");
    scene.destroyEntity(animEntity);
    CHECK(!scene.hasAnimator(animEntity), "animator removed with entity");
    CHECK(scene.skeletonCount() == 0, "skeleton count after destroy");
    CHECK(scene.animatorCount() == 0, "animator count after destroy");

    // clear
    scene.addSkeleton(scene.createEntity(), sk);
    scene.addAnimator(scene.createEntity(), animator);
    scene.clear();
    CHECK(scene.skeletonCount() == 0, "clear clears skeletons");
    CHECK(scene.animatorCount() == 0, "clear clears animators");
}

// ---------------------------------------------------------------------------
// 6. Skinned renderer (Null backend draw path)
// ---------------------------------------------------------------------------
static void testSkinnedRenderer() {
    std::printf("== Skinned Renderer ==\n");

    nullrhi::NullBackend device;

    // A skeleton with one bone; animator poses it at +10 on X.
    fm::Skeleton sk;
    sk.addBone("root", -1, fm::Vec3{10.0f, 0.0f, 0.0f});
    sk.computeWorldMatrices();

    // Skin data: single vertex bound to bone 0.
    fm::SkinData skin;
    skin.vertexCount = 1;
    skin.joints.push_back(fm::SkinJoint{0, 1.0f});
    skin.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin.joints.push_back(fm::SkinJoint{-1, 0.0f});
    skin.joints.push_back(fm::SkinJoint{-1, 0.0f});

    // Index buffer: one triangle.
    std::vector<unsigned short> indices = {0, 0, 0};
    const std::size_t indexBytes = indices.size() * sizeof(unsigned short);
    std::unique_ptr<fm::RHIBuffer> indexBuf = device.createBuffer(indexBytes);
    CHECK(indexBuf != nullptr, "index buffer created");
    indexBuf->upload(indices.data(), indexBytes);

    std::unique_ptr<fm::RHIPipeline> pipeline = device.createPipeline();
    CHECK(pipeline != nullptr, "pipeline created");

    std::vector<Vec3> positions = {fm::Vec3{1.0f, 0.0f, 0.0f}};
    std::vector<Vec3> normals = {fm::Vec3{0.0f, 1.0f, 0.0f}};

    fm::SkinnedDrawItem item;
    item.positions = &positions;
    item.normals = &normals;
    item.indexBuffer = indexBuf.get();
    item.indexCount = 3;
    item.pipeline = pipeline.get();
    item.skin = &skin;
    item.skeleton = &sk;

    std::unique_ptr<fm::RHICommandList> cmd = device.createCommandList();
    CHECK(cmd != nullptr, "command list created");
    cmd->begin();

    fm::SkinnedRenderer renderer(device);
    renderer.render(*cmd, {item}, fm::Mat4::identity());

    cmd->end();

    auto* nullCmd = dynamic_cast<fm::nullrhi::NullCommandList*>(cmd.get());
    CHECK(nullCmd != nullptr, "command list is NullCommandList");
    CHECK(nullCmd->draws.size() == 1, "one draw issued");

    // The draw record captures the indexed draw; the CPU skinning math
    // itself is covered by testSkinning (vertex at x = 1 + 10 = 11).
    CHECK(nullCmd->draws[0].indexed, "draw is indexed");
    CHECK(nullCmd->draws[0].count == 3, "draw records index count");
    CHECK(nullCmd->draws[0].instanceCount == 1, "draw instance count");
}

int main() {
    testSkeleton();
    testAnimationClip();
    testSkinning();
    testAnimator();
    testSceneAnimator();
    testSkinnedRenderer();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("ALL ANIMATION TESTS PASSED\n");
        return 0;
    }
    std::printf("ANIMATION TESTS FAILED\n");
    return 1;
}
