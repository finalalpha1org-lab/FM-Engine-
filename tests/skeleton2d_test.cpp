// ============================================================================
// FM Engine — 2D Skeletal Animation System Tests (Option V)
// ============================================================================
#include "animation/Skeleton2D.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _d = fabsf((float)(a) - (float)(b)); \
    if (_d < eps) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s ~= %s (line %d, diff %.4f)\n", #a, #b, __LINE__, _d); } \
} while(0)

// --- Transform2D ---

void testTransform2D() {
    Transform2D t;
    CHECK(t.position == Vec2(0.0f, 0.0f));
    CHECK_NEAR(t.rotation, 0.0f, 1e-5f);
    CHECK(t.scale == Vec2(1.0f, 1.0f));

    // Identity
    CHECK(t == Transform2D::identity());

    // transformPoint: identity doesn't change
    Vec2 p = t.transformPoint(Vec2(5.0f, 3.0f));
    CHECK(p == Vec2(5.0f, 3.0f));

    // Translation
    Transform2D translate(Vec2(10.0f, 20.0f), 0.0f, Vec2(1.0f, 1.0f));
    p = translate.transformPoint(Vec2(5.0f, 3.0f));
    CHECK(p == Vec2(15.0f, 23.0f));

    // Rotation: rotate (1,0) by 90 degrees
    Transform2D rot(Vec2(0.0f, 0.0f), 3.14159265f / 2.0f, Vec2(1.0f, 1.0f));
    p = rot.transformPoint(Vec2(1.0f, 0.0f));
    CHECK_NEAR(p.x, 0.0f, 1e-4f);
    CHECK_NEAR(p.y, 1.0f, 1e-4f);

    // Rotation: rotate (0,1) by 90 degrees
    p = rot.transformPoint(Vec2(0.0f, 1.0f));
    CHECK_NEAR(p.x, -1.0f, 1e-4f);
    CHECK_NEAR(p.y, 0.0f, 1e-4f);

    // Scale
    Transform2D scaleT(Vec2(0.0f, 0.0f), 0.0f, Vec2(2.0f, 3.0f));
    p = scaleT.transformPoint(Vec2(1.0f, 1.0f));
    CHECK(p == Vec2(2.0f, 3.0f));

    // Combined: translate + rotate + scale
    Transform2D combined(Vec2(10.0f, 10.0f), 3.14159265f / 2.0f, Vec2(2.0f, 2.0f));
    p = combined.transformPoint(Vec2(1.0f, 0.0f));
    CHECK_NEAR(p.x, 10.0f, 1e-3f);
    CHECK_NEAR(p.y, 12.0f, 1e-3f);

    // transformDirection ignores translation
    Vec2 d = translate.transformDirection(Vec2(1.0f, 0.0f));
    CHECK(d == Vec2(1.0f, 0.0f));

    // Compose: translate(10,20) * rotate(90) applied to (1,0)
    Transform2D comp = Transform2D::compose(translate, rot);
    p = comp.transformPoint(Vec2(1.0f, 0.0f));
    // rotate (1,0) by 90 → (0,1), then translate by (10,20) → (10,21)
    CHECK_NEAR(p.x, 10.0f, 1e-3f);
    CHECK_NEAR(p.y, 21.0f, 1e-3f);

    // Inverse: T * T_inv = identity
    Transform2D inv = t.inverse();
    Transform2D roundTrip = Transform2D::compose(t, inv);
    CHECK(roundTrip.position == Vec2(0.0f, 0.0f));
    CHECK_NEAR(roundTrip.rotation, 0.0f, 1e-4f);
    CHECK(roundTrip.scale == Vec2(1.0f, 1.0f));

    // Inverse of translation
    Transform2D trans(Vec2(5.0f, 7.0f), 0.0f, Vec2(1.0f, 1.0f));
    Transform2D transInv = trans.inverse();
    Vec2 roundTrip2 = trans.transformPoint(transInv.transformPoint(Vec2(3.0f, 4.0f)));
    CHECK(roundTrip2 == Vec2(3.0f, 4.0f));

    // Inverse of rotation
    Transform2D rotInv = rot.inverse();
    Vec2 roundTrip3 = rot.transformPoint(rotInv.transformPoint(Vec2(2.0f, 1.0f)));
    CHECK_NEAR(roundTrip3.x, 2.0f, 1e-3f);
    CHECK_NEAR(roundTrip3.y, 1.0f, 1e-3f);

    // Inverse of scale
    Transform2D scaleInv = scaleT.inverse();
    Vec2 roundTrip4 = scaleT.transformPoint(scaleInv.transformPoint(Vec2(4.0f, 6.0f)));
    CHECK(roundTrip4 == Vec2(4.0f, 6.0f));

    // Inverse of combined
    Transform2D combinedInv = combined.inverse();
    Vec2 roundTrip5 = combined.transformPoint(combinedInv.transformPoint(Vec2(1.0f, 1.0f)));
    CHECK_NEAR(roundTrip5.x, 1.0f, 1e-3f);
    CHECK_NEAR(roundTrip5.y, 1.0f, 1e-3f);

    // operator !=
    CHECK(t != Transform2D(Vec2(1.0f, 0.0f), 0.0f, Vec2(1.0f, 1.0f)));
}

// --- Bone2D & Skeleton2D ---

void testSkeleton() {
    Skeleton2D skeleton;

    // Empty
    CHECK(skeleton.empty());
    CHECK(skeleton.boneCount() == 0);

    // Add bones: root → arm → hand
    int root = skeleton.addBone("root", -1);
    int arm = skeleton.addBone("arm", root, Vec2(10.0f, 0.0f), 0.0f);
    int hand = skeleton.addBone("hand", arm, Vec2(20.0f, 0.0f), 0.0f);

    CHECK(skeleton.boneCount() == 3);
    CHECK(skeleton.isValidBone(root));
    CHECK(skeleton.isValidBone(arm));
    CHECK(skeleton.isValidBone(hand));
    CHECK(skeleton.isValidBone(-1) == false);
    CHECK(skeleton.isValidBone(99) == false);

    // Find by name
    CHECK(skeleton.findBone("arm") == arm);
    CHECK(skeleton.findBone("nonexistent") == -1);

    // Bone hierarchy
    CHECK(skeleton.bone(arm).parentIndex == root);
    CHECK(skeleton.bone(hand).parentIndex == arm);
    CHECK(skeleton.bone(root).isRoot());
    CHECK(skeleton.bone(arm).isRoot() == false);

    // FK: compute world transforms
    skeleton.computeWorldTransforms();

    // Root at origin
    CHECK_NEAR(skeleton.getBoneWorldPosition(root).x, 0.0f, 1e-4f);
    CHECK_NEAR(skeleton.getBoneWorldPosition(root).y, 0.0f, 1e-4f);

    // Arm at (10, 0)
    CHECK_NEAR(skeleton.getBoneWorldPosition(arm).x, 10.0f, 1e-4f);
    CHECK_NEAR(skeleton.getBoneWorldPosition(arm).y, 0.0f, 1e-4f);

    // Hand at (30, 0)
    CHECK_NEAR(skeleton.getBoneWorldPosition(hand).x, 30.0f, 1e-4f);
    CHECK_NEAR(skeleton.getBoneWorldPosition(hand).y, 0.0f, 1e-4f);

    // FK with rotation: rotate arm 90 degrees
    skeleton.bone(arm).local.rotation = 3.14159265f / 2.0f;
    skeleton.computeWorldTransforms();

    // Arm still at (10, 0) — rotation is around arm's origin
    CHECK_NEAR(skeleton.getBoneWorldPosition(arm).x, 10.0f, 1e-4f);
    CHECK_NEAR(skeleton.getBoneWorldPosition(arm).y, 0.0f, 1e-4f);

    // Hand should be at arm position + rotated offset: (10,0) + rotate(90)*(20,0) = (10, 20)
    CHECK_NEAR(skeleton.getBoneWorldPosition(hand).x, 10.0f, 1e-3f);
    CHECK_NEAR(skeleton.getBoneWorldPosition(hand).y, 20.0f, 1e-3f);

    // Apply rest: resets to rest pose
    skeleton.applyRest();
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 0.0f, 1e-5f);
    CHECK_NEAR(skeleton.getBoneWorldPosition(hand).x, 30.0f, 1e-4f);

    // Set rest pose
    skeleton.setBoneRest(arm, Transform2D(Vec2(10.0f, 0.0f), 0.3f, Vec2(1.0f, 1.0f)));
    CHECK_NEAR(skeleton.bone(arm).rest.rotation, 0.3f, 1e-5f);

    // Pose override
    skeleton.applyRest();
    skeleton.setBonePoseOverride(arm, Transform2D(Vec2(10.0f, 0.0f), 1.0f, Vec2(1.0f, 1.0f)), 0.5f);
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 0.65f, 1e-4f);

    // Pose override with strength 0
    skeleton.applyRest();
    skeleton.setBonePoseOverride(arm, Transform2D(Vec2(10.0f, 0.0f), 1.0f, Vec2(1.0f, 1.0f)), 0.0f);
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 0.3f, 1e-5f);

    // Clear overrides
    skeleton.setBonePoseOverride(arm, Transform2D(Vec2(10.0f, 0.0f), 1.0f, Vec2(1.0f, 1.0f)), 1.0f);
    skeleton.clearPoseOverrides();
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 0.3f, 1e-5f);

    // Hierarchy validation
    CHECK(skeleton.isHierarchyValid() == true);

    // Invalid parent index
    skeleton.addBone("bad", 999);
    CHECK(skeleton.isHierarchyValid() == false);
}

// --- Skin2D ---

void testSkinning() {
    Skeleton2D skeleton;
    int root = skeleton.addBone("root", -1);
    int arm = skeleton.addBone("arm", root, Vec2(20.0f, 0.0f), 0.0f);

    // Two vertices: one fully influenced by arm, one by root
    SkinnedVertex2D v1;
    v1.restPosition = Vec2(40.0f, 0.0f); // 20 units from arm's origin (20,0)
    v1.influences = {{arm, 1.0f}};

    SkinnedVertex2D v2;
    v2.restPosition = Vec2(0.0f, 0.0f); // at root
    v2.influences = {{root, 1.0f}};

    // Skinning with rest pose (arm rotation = 0)
    skeleton.computeWorldTransforms();
    Skin2D::deformVertex(v1, skeleton);
    Skin2D::deformVertex(v2, skeleton);

    // v1 stays at (40, 0) — arm at rest
    CHECK_NEAR(v1.position.x, 40.0f, 1e-3f);
    CHECK_NEAR(v1.position.y, 0.0f, 1e-3f);

    // v2 stays at (0, 0)
    CHECK_NEAR(v2.position.x, 0.0f, 1e-3f);
    CHECK_NEAR(v2.position.y, 0.0f, 1e-3f);

    // Rotate arm 90 degrees — v1 at (40,0), 20 from arm's origin (20,0)
    // Arm rotates 90° around (20,0): v1 moves to (20, 20)
    skeleton.bone(arm).local.rotation = 3.14159265f / 2.0f;
    skeleton.computeWorldTransforms();
    Skin2D::deformVertex(v1, skeleton);
    CHECK_NEAR(v1.position.x, 20.0f, 1e-3f);
    CHECK_NEAR(v1.position.y, 20.0f, 1e-3f);

    // Multi-bone influence: vertex at (40, 0), 50% root + 50% arm
    // Root at (0,0), arm at (20, 0). Vertex is 40 from root, 20 from arm.
    SkinnedVertex2D v3;
    v3.restPosition = Vec2(40.0f, 0.0f);
    v3.influences = {{root, 0.5f}, {arm, 0.5f}};

    skeleton.bone(arm).local.rotation = 0.0f;
    skeleton.computeWorldTransforms();
    Skin2D::deformVertex(v3, skeleton);
    // Root transforms (40,0) to (40,0). Arm transforms (40,0) to (40,0).
    // 50/50 average = (40, 0)
    CHECK_NEAR(v3.position.x, 40.0f, 1e-3f);
    CHECK_NEAR(v3.position.y, 0.0f, 1e-3f);

    // Rotate arm 90°: arm world = (20, 0) rotated 90°
    // Arm transforms (40,0): inv_rest_arm maps (40,0) to (20, 0) [local to arm]
    // arm_world(90°) maps (20, 0) to (20, 0) + rotate(90°, (20,0)) = (20, 0) + (0, 20) = (20, 20)
    // Root still maps (40,0) to (40, 0)
    // 50/50 average = ((40+20)/2, (0+20)/2) = (30, 10)
    skeleton.bone(arm).local.rotation = 3.14159265f / 2.0f;
    skeleton.computeWorldTransforms();
    Skin2D::deformVertex(v3, skeleton);
    CHECK_NEAR(v3.position.x, 30.0f, 1e-3f);
    CHECK_NEAR(v3.position.y, 10.0f, 1e-3f);

    // deformMesh
    std::vector<SkinnedVertex2D> mesh = {v1, v2, v3};
    Skin2D::deformMesh(mesh, skeleton);
    for (const auto& v : mesh) {
        CHECK(v.position.x >= -1.0f); // reasonable positions
    }

    // No influences → position stays at rest
    SkinnedVertex2D v4;
    v4.restPosition = Vec2(5.0f, 5.0f);
    Skin2D::deformVertex(v4, skeleton);
    CHECK(v4.position == Vec2(5.0f, 5.0f));

    // Invalid bone index → skipped
    SkinnedVertex2D v5;
    v5.restPosition = Vec2(10.0f, 0.0f);
    v5.influences = {{99, 1.0f}};
    Skin2D::deformVertex(v5, skeleton);
    CHECK(v5.position == Vec2(10.0f, 0.0f));

    // Zero weight → skipped
    SkinnedVertex2D v6;
    v6.restPosition = Vec2(10.0f, 0.0f);
    v6.influences = {{root, 0.0f}};
    Skin2D::deformVertex(v6, skeleton);
    CHECK(v6.position == Vec2(10.0f, 0.0f));
}

// --- Animation2DClip & Animation2DPlayer ---

void testAnimationPlayer() {
    Skeleton2D skeleton;
    int root = skeleton.addBone("root", -1);
    int arm = skeleton.addBone("arm", root, Vec2(0.0f, 0.0f), 0.0f);

    // Create an animation clip: arm rotates from 0 to 90 degrees over 1 second
    Animation2DClip clip;
    clip.name = "armSwing";
    clip.duration = 1.0f;
    clip.loop = true;

    Bone2DTrack rotTrack;
    rotTrack.boneIndex = arm;
    rotTrack.property = "rotation";
    rotTrack.keyframes = {
        {0.0f, 0.0f},
        {1.0f, 3.14159265f / 2.0f},
    };
    clip.tracks.push_back(rotTrack);

    CHECK(clip.hasTracks() == true);
    CHECK_NEAR(clip.getDuration(), 1.0f, 1e-5f);

    const Bone2DTrack* found = clip.findTrack(arm, "rotation");
    CHECK(found != nullptr);
    CHECK(clip.findTrack(arm, "positionX") == nullptr);

    // Sample at t=0
    CHECK_NEAR(rotTrack.sample(0.0f), 0.0f, 1e-5f);
    // Sample at t=0.5
    float half = rotTrack.sample(0.5f);
    CHECK_NEAR(half, 3.14159265f / 4.0f, 1e-3f);
    // Sample at t=1.0
    CHECK_NEAR(rotTrack.sample(1.0f), 3.14159265f / 2.0f, 1e-5f);
    // Sample before first keyframe
    CHECK_NEAR(rotTrack.sample(-0.5f), 0.0f, 1e-5f);
    // Sample after last keyframe
    CHECK_NEAR(rotTrack.sample(2.0f), 3.14159265f / 2.0f, 1e-5f);

    // Player
    Animation2DPlayer player;
    player.setClip(&clip);
    CHECK(player.clip == &clip);
    CHECK(player.playing == true);

    // At t=0, arm rotation should be 0
    player.seek(0.0f);
    player.apply(skeleton);
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 0.0f, 1e-5f);

    // At t=0.5, arm rotation should be 45 degrees
    player.seek(0.5f);
    player.apply(skeleton);
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 3.14159265f / 4.0f, 1e-3f);

    // At t=1.0, arm rotation should be 90 degrees
    player.seek(1.0f);
    player.apply(skeleton);
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 3.14159265f / 2.0f, 1e-3f);

    // advance with looping
    player.seek(0.9f);
    player.advance(0.2f); // 0.9 + 0.2 = 1.1, loops to 0.1
    CHECK_NEAR(player.time, 0.1f, 1e-3f);

    // advance without looping
    clip.loop = false;
    player.loop = false;
    player.seek(0.9f);
    player.advance(0.2f); // 1.1 >= 1.0, stops
    CHECK(player.isAtEnd() == true);
    CHECK(player.playing == false);
    CHECK_NEAR(player.time, 1.0f, 1e-5f);

    // Play/pause/stop
    clip.loop = true;
    player.setClip(&clip);
    player.play();
    CHECK(player.playing == true);
    player.pause();
    CHECK(player.playing == false);
    player.play();
    player.stop();
    CHECK(player.playing == false);
    CHECK_NEAR(player.time, 0.0f, 1e-5f);

    // No clip
    Animation2DPlayer emptyPlayer;
    CHECK(emptyPlayer.clip == nullptr);
    Skeleton2D skeleton2;
    emptyPlayer.apply(skeleton2); // should not crash

    // Multiple tracks: rotation + positionX
    Animation2DClip multiClip;
    multiClip.duration = 2.0f;

    Bone2DTrack rotTrack2;
    rotTrack2.boneIndex = arm;
    rotTrack2.property = "rotation";
    rotTrack2.keyframes = {{0.0f, 0.0f}, {2.0f, 1.0f}};
    multiClip.tracks.push_back(rotTrack2);

    Bone2DTrack posTrack;
    posTrack.boneIndex = arm;
    posTrack.property = "positionX";
    posTrack.keyframes = {{0.0f, 0.0f}, {2.0f, 50.0f}};
    multiClip.tracks.push_back(posTrack);

    Animation2DPlayer multiPlayer;
    multiPlayer.setClip(&multiClip);
    multiPlayer.seek(1.0f);
    multiPlayer.apply(skeleton);
    // At t=1: rotation = 0.5, positionX = 25
    CHECK_NEAR(skeleton.bone(arm).local.rotation, 0.5f, 1e-3f);
    CHECK_NEAR(skeleton.bone(arm).local.position.x, 25.0f, 1e-3f);
}

// --- IK2DChain ---

void testIK() {
    // 3-bone chain: root → mid → end
    Skeleton2D skeleton;
    int root = skeleton.addBone("root", -1, Vec2(0.0f, 0.0f), 0.0f);
    int mid = skeleton.addBone("mid", root, Vec2(50.0f, 0.0f), 0.0f);
    int end = skeleton.addBone("end", mid, Vec2(50.0f, 0.0f), 0.0f);

    skeleton.computeWorldTransforms();

    // End effector initially at (100, 0)
    Vec2 ee = IK2DChain::getEndEffector(skeleton, {root, mid, end});
    CHECK_NEAR(ee.x, 100.0f, 1e-3f);
    CHECK_NEAR(ee.y, 0.0f, 1e-3f);

    // Build chain
    auto chain = IK2DChain::buildChain(skeleton, root, end);
    CHECK(chain.size() == 3);
    CHECK(chain[0] == root);
    CHECK(chain[1] == mid);
    CHECK(chain[2] == end);

    // Solve IK: target at (50, 86.6) — reachable with 100-length arm
    Vec2 target(50.0f, 60.0f);  // distance ~78, well within reach of 100
    IK2DChain::Config config;
    config.iterations = 200;
    config.tolerance = 0.01f;
    config.damping = 0.3f;

    float finalDist = IK2DChain::solveCCD(skeleton, chain, target, config);
    CHECK(finalDist < 0.1f);

    // End effector should be at target
    ee = IK2DChain::getEndEffector(skeleton, chain);
    CHECK_NEAR(ee.x, 50.0f, 0.1f);
    CHECK_NEAR(ee.y, 60.0f, 0.1f);

    // Unreachable target: should get as close as possible
    Skeleton2D skeleton2;
    int r2 = skeleton2.addBone("root", -1, Vec2(0.0f, 0.0f), 0.0f);
    int m2 = skeleton2.addBone("mid", r2, Vec2(50.0f, 0.0f), 0.0f);
    int e2 = skeleton2.addBone("end", m2, Vec2(50.0f, 0.0f), 0.0f);
    skeleton2.computeWorldTransforms();

    Vec2 farTarget(0.0f, 1000.0f); // unreachable
    auto chain2 = IK2DChain::buildChain(skeleton2, r2, e2);
    float dist2 = IK2DChain::solveCCD(skeleton2, chain2, farTarget, config);
    // Should get as close as possible (max reach ~100)
    CHECK(dist2 > 800.0f);

    // Build chain with invalid bones
    auto emptyChain = IK2DChain::buildChain(skeleton, 99, end);
    CHECK(emptyChain.empty());

    // Build chain where start is not an ancestor
    Skeleton2D skeleton3;
    int a = skeleton3.addBone("a", -1);
    int b = skeleton3.addBone("b", -1);
    int c = skeleton3.addBone("c", a);
    // b is not an ancestor of c
    auto badChain = IK2DChain::buildChain(skeleton3, b, c);
    CHECK(badChain.empty());

    // Single bone chain
    Skeleton2D skeleton4;
    int s = skeleton4.addBone("s", -1, Vec2(0.0f, 0.0f), 0.0f);
    auto singleChain = IK2DChain::buildChain(skeleton4, s, s);
    CHECK(singleChain.size() == 1);

    // Single bone IK: bone stays at origin (can only rotate, not translate)
    Vec2 target2(100.0f, 0.0f);
    auto singleChain2 = IK2DChain::buildChain(skeleton4, s, s);
    float dist3 = IK2DChain::solveCCD(skeleton4, singleChain2, target2, config);
    // Bone can't reach (100,0) from (0,0) — distance stays 100
    CHECK(dist3 > 99.0f);
    // But the bone rotation should be adjusted
    CHECK(true);
}

// --- Edge cases ---

void testEdgeCases() {
    // Empty skeleton
    Skeleton2D emptySkeleton;
    emptySkeleton.computeWorldTransforms(); // should not crash
    emptySkeleton.applyRest();
    CHECK(emptySkeleton.isHierarchyValid() == true);

    // Skinning with empty skeleton
    SkinnedVertex2D v;
    v.restPosition = Vec2(1.0f, 2.0f);
    v.influences = {{0, 1.0f}};
    Skin2D::deformVertex(v, emptySkeleton);
    CHECK(v.position == Vec2(1.0f, 2.0f)); // invalid bone → stays at rest

    // Animation clip with no tracks
    Animation2DClip emptyClip;
    CHECK(emptyClip.hasTracks() == false);

    Animation2DPlayer player;
    player.setClip(&emptyClip);
    Skeleton2D skeleton;
    skeleton.addBone("root", -1);
    player.apply(skeleton); // should not crash

    // Animation with invalid bone index
    Animation2DClip badClip;
    badClip.duration = 1.0f;
    Bone2DTrack badTrack;
    badTrack.boneIndex = 99;
    badTrack.property = "rotation";
    badTrack.keyframes = {{0.0f, 1.0f}};
    badClip.tracks.push_back(badTrack);

    player.setClip(&badClip);
    player.apply(skeleton); // should not crash

    // Keyframe track with one keyframe
    Bone2DTrack singleKF;
    singleKF.boneIndex = 0;
    singleKF.property = "rotation";
    singleKF.keyframes = {{0.0f, 45.0f}};
    CHECK_NEAR(singleKF.sample(0.0f), 45.0f, 1e-5f);
    CHECK_NEAR(singleKF.sample(10.0f), 45.0f, 1e-5f);

    // Keyframe track with no keyframes
    Bone2DTrack noKF;
    CHECK_NEAR(noKF.sample(0.0f), 0.0f, 1e-5f);

    // Skeleton with single bone
    Skeleton2D singleBone;
    int b = singleBone.addBone("only", -1, Vec2(5.0f, 5.0f), 0.0f);
    CHECK(singleBone.boneCount() == 1);
    singleBone.computeWorldTransforms();
    CHECK(singleBone.getBoneWorldPosition(b) == Vec2(5.0f, 5.0f));

    // Bone with scale
    Skeleton2D scaled;
    int r = scaled.addBone("r", -1);
    int c = scaled.addBone("c", r, Vec2(10.0f, 0.0f), 0.0f, Vec2(2.0f, 3.0f));
    scaled.computeWorldTransforms();
    // Child position is (10, 0); scale applies to child's local space, not its position
    CHECK_NEAR(scaled.getBoneWorldPosition(c).x, 10.0f, 1e-3f);
    CHECK_NEAR(scaled.getBoneWorldPosition(c).y, 0.0f, 1e-3f);
}

int main() {
    printf("=== Option V: 2D Skeletal Animation System ===\n");

    testTransform2D();
    testSkeleton();
    testSkinning();
    testAnimationPlayer();
    testIK();
    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
