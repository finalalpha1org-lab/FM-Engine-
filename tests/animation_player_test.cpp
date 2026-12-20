// ============================================================================
// FM Engine — AnimationPlayer Test (Step 27s)
// ----------------------------------------------------------------------------
// Tests AnimationPlayer: animation management, playback control,
// track sampling, easing, loop, speed, seek, callbacks, and crossfade.
// ============================================================================

#include "animation/AnimationPlayer.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;

// Helper: create a simple animation with a float track.
static fm::Animation makeFloatAnimation(const std::string& name,
                                         float dur, bool loop = false) {
    fm::Animation anim;
    anim.name = name;
    anim.loop = loop;

    auto& track = anim.addFloatTrack("x", "position.x");
    track.addKeyframe(0.0f, 0.0f);
    track.addKeyframe(dur, 100.0f);

    anim.computeDuration();
    return anim;
}

// ---- Animation management ----

static void test_add_animation() {
    SECTION("AnimationPlayer: Add Animation");
    fm::AnimationPlayer player;
    fm::Animation anim = makeFloatAnimation("walk", 2.0f);
    player.addAnimation(anim);

    CHECK(player.hasAnimation("walk"), "Animation added");
    CHECK(player.animationNames().size() == 1, "1 animation name");
}

static void test_get_animation() {
    SECTION("AnimationPlayer: Get Animation");
    fm::AnimationPlayer player;
    fm::Animation anim = makeFloatAnimation("run", 1.5f);
    player.addAnimation(anim);

    auto* a = player.getAnimation("run");
    CHECK(a != nullptr, "Animation retrieved");
    CHECK(a->name == "run", "Animation name correct");
    CHECK(a->duration == 1.5f, "Duration correct");
}

static void test_get_missing_animation() {
    SECTION("AnimationPlayer: Get Missing Animation");
    fm::AnimationPlayer player;
    auto* a = player.getAnimation("nonexistent");
    CHECK(a == nullptr, "Missing animation returns nullptr");
}

static void test_remove_animation() {
    SECTION("AnimationPlayer: Remove Animation");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("a", 1.0f));
    player.addAnimation(makeFloatAnimation("b", 1.0f));

    player.removeAnimation("a");
    CHECK(!player.hasAnimation("a"), "Animation removed");
    CHECK(player.hasAnimation("b"), "Other animation still present");
}

static void test_multiple_animations() {
    SECTION("AnimationPlayer: Multiple Animations");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.addAnimation(makeFloatAnimation("run", 1.5f));
    player.addAnimation(makeFloatAnimation("idle", 1.0f));

    CHECK(player.animationNames().size() == 3, "3 animations");
    CHECK(player.hasAnimation("walk"), "Has walk");
    CHECK(player.hasAnimation("run"), "Has run");
    CHECK(player.hasAnimation("idle"), "Has idle");
}

// ---- Playback control ----

static void test_play() {
    SECTION("AnimationPlayer: Play");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));

    player.play("walk");
    CHECK(player.isPlaying(), "Is playing after play()");
    CHECK(player.currentAnimationName() == "walk", "Current animation is walk");
    CHECK(player.currentTime() == 0.0f, "Time starts at 0");
}

static void test_play_unknown() {
    SECTION("AnimationPlayer: Play Unknown");
    fm::AnimationPlayer player;
    player.play("nonexistent");
    CHECK(!player.isPlaying(), "Playing unknown animation does not start");
    CHECK(player.currentAnimationName().empty(), "No current animation");
}

static void test_pause() {
    SECTION("AnimationPlayer: Pause");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");
    player.update(0.5f);

    player.pause();
    CHECK(!player.isPlaying(), "Not playing after pause");
    CHECK(player.isPaused(), "Is paused");
    CHECK(player.currentTime() > 0.0f, "Time preserved after pause");
}

static void test_stop() {
    SECTION("AnimationPlayer: Stop");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");
    player.update(0.5f);
    player.stop();

    CHECK(!player.isPlaying(), "Not playing after stop");
    CHECK(!player.isPaused(), "Not paused after stop");
    CHECK(player.isStopped(), "Is stopped");
    CHECK(player.currentTime() == 0.0f, "Time reset to 0");
    CHECK(player.currentAnimationName().empty(), "No current animation");
}

static void test_restart() {
    SECTION("AnimationPlayer: Restart");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");
    player.update(1.0f);
    CHECK(player.currentTime() > 0.0f, "Time advanced");

    player.restart();
    CHECK(player.currentTime() == 0.0f, "Time reset on restart");
    CHECK(player.isPlaying(), "Still playing after restart");
}

static void test_seek() {
    SECTION("AnimationPlayer: Seek");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");

    player.seek(1.0f);
    CHECK(std::fabs(player.currentTime() - 1.0f) < EPS, "Seek to 1.0");

    player.seek(5.0f);  // beyond duration
    CHECK(std::fabs(player.currentTime() - 2.0f) < EPS, "Seek clamps to duration");

    player.seek(-1.0f);  // negative
    CHECK(player.currentTime() == 0.0f, "Seek clamps to 0");
}

static void test_progress() {
    SECTION("AnimationPlayer: Progress");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");

    CHECK(player.progress() == 0.0f, "Progress 0 at start");
    player.update(1.0f);
    CHECK(std::fabs(player.progress() - 0.5f) < EPS, "Progress 0.5 at half");
    player.update(1.0f);
    CHECK(player.progress() == 1.0f, "Progress 1 at end");
}

static void test_update_advances() {
    SECTION("AnimationPlayer: Update Advances");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");

    player.update(0.5f);
    CHECK(std::fabs(player.currentTime() - 0.5f) < EPS, "Time advances by 0.5");

    player.update(0.3f);
    CHECK(std::fabs(player.currentTime() - 0.8f) < EPS, "Time advances to 0.8");
}

static void test_no_update_when_paused() {
    SECTION("AnimationPlayer: No Update When Paused");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");
    player.update(0.5f);
    player.pause();

    player.update(1.0f);
    CHECK(std::fabs(player.currentTime() - 0.5f) < EPS, "Time frozen when paused");
}

// ---- Loop ----

static void test_loop_animation() {
    SECTION("AnimationPlayer: Loop");
    fm::AnimationPlayer player;
    fm::Animation anim = makeFloatAnimation("walk", 1.0f, true);
    player.addAnimation(anim);
    player.play("walk");

    player.update(1.5f);  // past duration
    CHECK(std::fabs(player.currentTime() - 0.5f) < EPS, "Looped back to 0.5");
    CHECK(player.isPlaying(), "Still playing after loop");
}

static void test_loop_setting() {
    SECTION("AnimationPlayer: Loop Setting");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 1.0f));
    player.setLoop(true);
    player.play("walk");

    player.update(1.5f);
    CHECK(std::fabs(player.currentTime() - 0.5f) < EPS, "Loop setting works");
}

static void test_no_loop_stops() {
    SECTION("AnimationPlayer: No Loop Stops");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 1.0f, false));
    player.play("walk");

    player.update(1.5f);
    CHECK(!player.isPlaying(), "Stops at end without loop");
    CHECK(std::fabs(player.currentTime() - 1.0f) < EPS, "Time at duration");
}

// ---- Speed ----

static void test_speed() {
    SECTION("AnimationPlayer: Speed");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.setSpeed(2.0f);
    player.play("walk");

    player.update(0.5f);
    CHECK(std::fabs(player.currentTime() - 1.0f) < EPS, "Speed 2x advances twice as fast");

    player.setSpeed(0.5f);
    player.update(0.5f);
    CHECK(std::fabs(player.currentTime() - 1.25f) < EPS, "Speed 0.5x advances half as fast");
}

// ---- Sampling ----

static void test_sample_float_tracks() {
    SECTION("AnimationPlayer: Sample Float Tracks");
    fm::AnimationPlayer player;
    fm::Animation anim = makeFloatAnimation("walk", 2.0f);
    player.addAnimation(anim);
    player.play("walk");

    // At t=0, x should be 0.
    player.seek(0.0f);
    auto result = player.sampleFloatTracks();
    CHECK(result.find("x") != result.end(), "Float track found");
    CHECK(std::fabs(result["x"] - 0.0f) < EPS, "x = 0 at start");

    // At t=2, x should be 100.
    player.seek(2.0f);
    result = player.sampleFloatTracks();
    CHECK(std::fabs(result["x"] - 100.0f) < EPS, "x = 100 at end");

    // At t=1, x should be 50 (linear interp).
    player.seek(1.0f);
    result = player.sampleFloatTracks();
    CHECK(std::fabs(result["x"] - 50.0f) < EPS, "x = 50 at midpoint");
}

static void test_sample_float_track_by_name() {
    SECTION("AnimationPlayer: Sample Float Track by Name");
    fm::AnimationPlayer player;
    fm::Animation anim = makeFloatAnimation("walk", 2.0f);
    player.addAnimation(anim);
    player.play("walk");

    float value = 0.0f;
    CHECK(player.sampleFloatTrack("x", value), "Track found");
    CHECK(std::fabs(value - 0.0f) < EPS, "Value 0 at start");

    player.seek(2.0f);
    value = 0.0f;
    player.sampleFloatTrack("x", value);
    CHECK(std::fabs(value - 100.0f) < EPS, "Value 100 at end");
}

static void test_sample_missing_track() {
    SECTION("AnimationPlayer: Sample Missing Track");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");

    float value = 0.0f;
    CHECK(!player.sampleFloatTrack("nonexistent", value), "Missing track returns false");
}

static void test_sample_vec2_tracks() {
    SECTION("AnimationPlayer: Sample Vec2 Tracks");
    fm::AnimationPlayer player;
    fm::Animation anim;
    anim.name = "move";

    auto& track = anim.addVec2Track("position", "transform.position");
    track.addKeyframe(0.0f, fm::Vec2(0.0f, 0.0f));
    track.addKeyframe(1.0f, fm::Vec2(10.0f, 20.0f));
    anim.computeDuration();

    player.addAnimation(anim);
    player.play("move");

    // At t=0.5, should be (5, 10).
    player.seek(0.5f);
    auto result = player.sampleVec2Tracks();
    CHECK(result.find("position") != result.end(), "Vec2 track found");
    CHECK(std::fabs(result["position"].x - 5.0f) < EPS, "Vec2 x interpolated");
    CHECK(std::fabs(result["position"].y - 10.0f) < EPS, "Vec2 y interpolated");
}

static void test_sample_vec3_tracks() {
    SECTION("AnimationPlayer: Sample Vec3 Tracks");
    fm::AnimationPlayer player;
    fm::Animation anim;
    anim.name = "scale";

    auto& track = anim.addVec3Track("scale", "transform.scale");
    track.addKeyframe(0.0f, fm::Vec3(1.0f, 1.0f, 1.0f));
    track.addKeyframe(1.0f, fm::Vec3(2.0f, 3.0f, 4.0f));
    anim.computeDuration();

    player.addAnimation(anim);
    player.play("scale");

    player.seek(0.5f);
    auto result = player.sampleVec3Tracks();
    CHECK(result.find("scale") != result.end(), "Vec3 track found");
    CHECK(std::fabs(result["scale"].x - 1.5f) < EPS, "Vec3 x interpolated");
    CHECK(std::fabs(result["scale"].y - 2.0f) < EPS, "Vec3 y interpolated");
    CHECK(std::fabs(result["scale"].z - 2.5f) < EPS, "Vec3 z interpolated");
}

static void test_sample_disabled_track() {
    SECTION("AnimationPlayer: Sample Disabled Track");
    fm::AnimationPlayer player;
    fm::Animation anim = makeFloatAnimation("walk", 2.0f);
    anim.floatTracks[0].enabled = false;
    player.addAnimation(anim);
    player.play("walk");

    auto result = player.sampleFloatTracks();
    CHECK(result.find("x") == result.end(), "Disabled track not sampled");
}

static void test_sample_no_animation() {
    SECTION("AnimationPlayer: Sample No Animation");
    fm::AnimationPlayer player;
    auto result = player.sampleFloatTracks();
    CHECK(result.empty(), "No animation → empty sample");
}

// ---- Easing ----

static void test_easing_linear() {
    SECTION("AnimationPlayer: Easing Linear");
    fm::AnimationPlayer player;
    fm::Animation anim;
    anim.name = "eased";

    auto& track = anim.addFloatTrack("x", "prop");
    track.easing = fm::EaseType::Linear;
    track.addKeyframe(0.0f, 0.0f);
    track.addKeyframe(1.0f, 100.0f);
    anim.computeDuration();

    player.addAnimation(anim);
    player.play("eased");
    player.seek(0.5f);

    auto result = player.sampleFloatTracks();
    CHECK(std::fabs(result["x"] - 50.0f) < EPS, "Linear: 50 at midpoint");
}

static void test_easing_ease_in() {
    SECTION("AnimationPlayer: Easing EaseIn");
    fm::AnimationPlayer player;
    fm::Animation anim;
    anim.name = "eased";

    auto& track = anim.addFloatTrack("x", "prop");
    track.easing = fm::EaseType::EaseIn;
    track.addKeyframe(0.0f, 0.0f);
    track.addKeyframe(1.0f, 100.0f);
    anim.computeDuration();

    player.addAnimation(anim);
    player.play("eased");
    player.seek(0.5f);

    auto result = player.sampleFloatTracks();
    // EaseIn at 0.5: (0.5)^2 = 0.25 → 25
    CHECK(std::fabs(result["x"] - 25.0f) < 0.1f, "EaseIn: 25 at midpoint");
}

static void test_easing_ease_out() {
    SECTION("AnimationPlayer: Easing EaseOut");
    fm::AnimationPlayer player;
    fm::Animation anim;
    anim.name = "eased";

    auto& track = anim.addFloatTrack("x", "prop");
    track.easing = fm::EaseType::EaseOut;
    track.addKeyframe(0.0f, 0.0f);
    track.addKeyframe(1.0f, 100.0f);
    anim.computeDuration();

    player.addAnimation(anim);
    player.play("eased");
    player.seek(0.5f);

    auto result = player.sampleFloatTracks();
    // EaseOut at 0.5: 1 - (0.5)^2 = 0.75 → 75
    CHECK(std::fabs(result["x"] - 75.0f) < 0.1f, "EaseOut: 75 at midpoint");
}

static void test_easing_ease_in_out() {
    SECTION("AnimationPlayer: Easing EaseInOut");
    fm::AnimationPlayer player;
    fm::Animation anim;
    anim.name = "eased";

    auto& track = anim.addFloatTrack("x", "prop");
    track.easing = fm::EaseType::EaseInOut;
    track.addKeyframe(0.0f, 0.0f);
    track.addKeyframe(1.0f, 100.0f);
    anim.computeDuration();

    player.addAnimation(anim);
    player.play("eased");
    player.seek(0.5f);

    auto result = player.sampleFloatTracks();
    // EaseInOut at 0.5: 2 * (0.5)^2 = 0.5 → 50
    CHECK(std::fabs(result["x"] - 50.0f) < 0.1f, "EaseInOut: 50 at midpoint");
}

// ---- Callbacks ----

static void test_finished_callback() {
    SECTION("AnimationPlayer: Finished Callback");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 1.0f));

    int finishedCount = 0;
    player.setFinishedCallback([&]() { ++finishedCount; });
    player.play("walk");

    player.update(1.5f);  // past duration
    CHECK(finishedCount == 1, "Finished callback called once");
    CHECK(!player.isPlaying(), "Stopped after finish");
}

static void test_started_callback() {
    SECTION("AnimationPlayer: Started Callback");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 1.0f));

    int startedCount = 0;
    player.setStartedCallback([&]() { ++startedCount; });
    player.play("walk");

    CHECK(startedCount == 1, "Started callback called on play");

    player.restart();
    CHECK(startedCount == 2, "Started callback called on restart");
}

static void test_step_callback() {
    SECTION("AnimationPlayer: Step Callback");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));

    std::vector<float> stepTimes;
    player.setStepCallback([&](float t) { stepTimes.push_back(t); });
    player.play("walk");

    player.update(0.5f);
    player.update(0.5f);

    CHECK(stepTimes.size() == 2, "Step callback called twice");
    CHECK(std::fabs(stepTimes[0] - 0.5f) < EPS, "First step at 0.5");
    CHECK(std::fabs(stepTimes[1] - 1.0f) < EPS, "Second step at 1.0");
}

// ---- PlayWithFade ----

static void test_play_with_fade() {
    SECTION("AnimationPlayer: Play With Fade");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.addAnimation(makeFloatAnimation("run", 2.0f));

    player.play("walk");
    player.update(0.5f);
    CHECK(player.currentAnimationName() == "walk", "On walk");

    player.playWithFade("run", 0.5f);
    CHECK(player.currentAnimationName() == "run", "Switched to run");
    CHECK(player.isPlaying(), "Still playing");
}

static void test_play_with_fade_zero() {
    SECTION("AnimationPlayer: Play With Fade Zero");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.addAnimation(makeFloatAnimation("run", 2.0f));

    player.play("walk");
    player.playWithFade("run", 0.0f);
    CHECK(player.currentAnimationName() == "run", "Fade 0 = instant switch");
}

// ---- Multi-keyframe ----

static void test_multi_keyframe() {
    SECTION("AnimationPlayer: Multi Keyframe");
    fm::AnimationPlayer player;
    fm::Animation anim;
    anim.name = "multi";

    auto& track = anim.addFloatTrack("x", "prop");
    track.addKeyframe(0.0f, 0.0f);
    track.addKeyframe(1.0f, 50.0f);
    track.addKeyframe(2.0f, 100.0f);
    anim.computeDuration();

    player.addAnimation(anim);
    player.play("multi");

    player.seek(0.5f);
    auto result = player.sampleFloatTracks();
    CHECK(std::fabs(result["x"] - 25.0f) < EPS, "Interpolated between kf1 and kf2");

    player.seek(1.5f);
    result = player.sampleFloatTracks();
    CHECK(std::fabs(result["x"] - 75.0f) < EPS, "Interpolated between kf2 and kf3");
}

// ---- Edge cases ----

static void test_update_no_animation() {
    SECTION("AnimationPlayer: Update No Animation");
    fm::AnimationPlayer player;
    player.update(0.1f);  // Should not crash.
    CHECK(!player.isPlaying(), "Not playing without animation");
}

static void test_remove_current_animation() {
    SECTION("AnimationPlayer: Remove Current Animation");
    fm::AnimationPlayer player;
    player.addAnimation(makeFloatAnimation("walk", 2.0f));
    player.play("walk");
    CHECK(player.isPlaying(), "Playing");

    player.removeAnimation("walk");
    CHECK(!player.isPlaying(), "Stopped when current animation removed");
}

static void test_progress_no_duration() {
    SECTION("AnimationPlayer: Progress No Duration");
    fm::AnimationPlayer player;
    CHECK(player.progress() == 0.0f, "Progress 0 without animation");
}

int main() {
    std::printf("=== AnimationPlayer Step 27s ===\n");

    test_add_animation();
    test_get_animation();
    test_get_missing_animation();
    test_remove_animation();
    test_multiple_animations();
    test_play();
    test_play_unknown();
    test_pause();
    test_stop();
    test_restart();
    test_seek();
    test_progress();
    test_update_advances();
    test_no_update_when_paused();
    test_loop_animation();
    test_loop_setting();
    test_no_loop_stops();
    test_speed();
    test_sample_float_tracks();
    test_sample_float_track_by_name();
    test_sample_missing_track();
    test_sample_vec2_tracks();
    test_sample_vec3_tracks();
    test_sample_disabled_track();
    test_sample_no_animation();
    test_easing_linear();
    test_easing_ease_in();
    test_easing_ease_out();
    test_easing_ease_in_out();
    test_finished_callback();
    test_started_callback();
    test_step_callback();
    test_play_with_fade();
    test_play_with_fade_zero();
    test_multi_keyframe();
    test_update_no_animation();
    test_remove_current_animation();
    test_progress_no_duration();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
