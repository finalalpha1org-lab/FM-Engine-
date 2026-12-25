// FM Engine test: Skeleton + SkeletalAnimationPlayer (Defold/Cocos2d-x
// skeletal animation pattern) + ToolFramework (Esoterica tool framework
// pattern).
#include <animation/Skeleton.h>
#include <animation/SkeletalAnimationPlayer.h>
#include <editor/ToolFramework.h>

#include <cmath>
#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testSkeleton() {
    fm::Skeleton skeleton;

    int root = skeleton.addBone("root", -1, fm::Vec3(0.0f, 0.0f, 0.0f));
    int child = skeleton.addBone("child", root, fm::Vec3(1.0f, 0.0f, 0.0f));
    CHECK(root == 0, "root bone index");
    CHECK(child == 1, "child bone index");
    CHECK(skeleton.boneCount() == 2, "two bones");
    CHECK(skeleton.findBone("child") == 1, "findBone");
    CHECK(skeleton.findBone("missing") == -1, "findBone missing -> -1");

    // Duplicate / invalid parent rejected.
    CHECK(skeleton.addBone("root", -1) == -1, "duplicate bone rejected");
    CHECK(skeleton.addBone("bad", 99) == -1, "invalid parent rejected");

    skeleton.computeWorldTransforms();
    const fm::Bone& childBone = skeleton.bone(1);
    // Child world translation = root(0) + child local(1,0,0).
    fm::Vec3 childWorldPos = childBone.worldMatrix.transformPoint(fm::Vec3(0.0f, 0.0f, 0.0f));
    CHECK(std::fabs(childWorldPos.x - 1.0f) < 1e-5f, "child world position composed");
}

static void testSkeletalAnimation() {
    fm::Skeleton skeleton;
    skeleton.addBone("root", -1);
    skeleton.addBone("arm", 0, fm::Vec3(0.0f, 0.0f, 0.0f));

    fm::SkeletalClip clip;
    clip.name = "wave";
    clip.duration = 1.0f;
    fm::BoneTrack track;
    fm::BoneKeyframe kf0;
    kf0.time = 0.0f;
    kf0.position = fm::Vec3(0.0f, 0.0f, 0.0f);
    fm::BoneKeyframe kf1;
    kf1.time = 1.0f;
    kf1.position = fm::Vec3(0.0f, 1.0f, 0.0f);
    track.push_back(kf0);
    track.push_back(kf1);
    clip.boneTracks["arm"] = track;

    fm::SkeletalAnimationPlayer player;
    CHECK(player.addClip(clip), "clip added");
    CHECK(!player.addClip(clip), "duplicate clip rejected");
    CHECK(player.hasClip("wave"), "has clip");

    CHECK(player.play("wave"), "play clip");
    CHECK(player.isPlaying(), "playing");

    // At t=0.5 the arm bone should be at y=0.5.
    player.update(skeleton, 0.5f);
    const fm::Bone& arm = skeleton.bone(1);
    CHECK(std::fabs(arm.localPosition.y - 0.5f) < 1e-5f,
          "arm sampled at mid-animation");
    CHECK(!player.isPlaying() == false, "still playing before end");

    // At end without looping, playback stops.
    player.update(skeleton, 0.6f);
    CHECK(!player.isPlaying(), "stops at clip end without looping");

    // Looping wraps.
    CHECK(player.play("wave"), "replay for loop test");
    player.update(skeleton, 0.9f);
    player.update(skeleton, 0.2f, true); // wraps: 1.1 -> 0.1
    CHECK(player.isPlaying(), "looping keeps playing");
    CHECK(std::fabs(player.time() - 0.1f) < 1e-5f, "loop time wraps");

    // Unknown clip / pause / stop.
    CHECK(!player.play("missing"), "unknown clip rejected");
    player.pause();
    CHECK(!player.isPlaying(), "paused");
    player.stop();
    CHECK(player.time() == 0.0f, "stop resets time");
}

static void testToolFramework() {
    fm::ToolFramework framework;

    CHECK(framework.registerTool("scene"), "register scene tool");
    CHECK(!framework.registerTool("scene"), "duplicate tool rejected");

    bool commandRan = false;
    fm::ToolCommand cmd;
    cmd.name = "new_scene";
    cmd.description = "Creates a new scene";
    cmd.execute = [&commandRan]() { commandRan = true; return true; };
    CHECK(framework.addCommand("scene", cmd), "add command");
    CHECK(!framework.addCommand("scene", cmd), "duplicate command rejected");

    CHECK(framework.addPanel("scene", "hierarchy", "Hierarchy"), "add panel");
    CHECK(!framework.addPanel("scene", "hierarchy", "dup"), "duplicate panel rejected");
    CHECK(!framework.addPanel("missing", "p", "t"), "panel to unknown tool rejected");

    CHECK(framework.executeCommand("scene", "new_scene"), "execute command");
    CHECK(commandRan, "command body ran");
    CHECK(!framework.executeCommand("scene", "missing"), "unknown command fails");
    CHECK(!framework.executeCommand("missing", "new_scene"), "unknown tool fails");

    CHECK(framework.tools().size() == 1, "one tool registered");
    CHECK(framework.commands("scene").size() == 1, "one command");
    CHECK(framework.panels("scene").size() == 1, "one panel");
    CHECK(framework.commands("missing").empty(), "unknown tool -> empty");
}

int main() {
    testSkeleton();
    testSkeletalAnimation();
    testToolFramework();
    std::printf("\nSkeletal + ToolFramework test: %d passed, %d failed\n",
                gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
