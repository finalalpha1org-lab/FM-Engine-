// ============================================================================
// FM Engine — Sprite Animation Test (Step 27m)
// ----------------------------------------------------------------------------
// Tests SpriteAnimationClip and SpriteAnimator: clip validity, frame
// duration, play/pause/stop, frame selection, loop modes (Loop, PingPong,
// None), direction (Forward, Reverse), and Sprite2D building.
// ============================================================================

#include "rendering/SpriteAnimation.h"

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

// Helper: create a frame region at a known position.
static fm::SpriteRegion makeRegion(int frameIndex, int atlasW = 100, int atlasH = 100) {
    return fm::SpriteRegion::make(frameIndex * 10, 0, 10, 10, atlasW, atlasH);
}

// Helper: create a clip with N frames.
static fm::SpriteAnimationClip makeClip(const std::string& name, std::size_t numFrames,
                                         float frameRate = 12.0f,
                                         fm::SpriteAnimLoop loop = fm::SpriteAnimLoop::Loop,
                                         fm::SpriteAnimDirection dir = fm::SpriteAnimDirection::Forward) {
    fm::SpriteAnimationClip clip;
    clip.name = name;
    clip.frameRate = frameRate;
    clip.loop = loop;
    clip.direction = dir;
    for (std::size_t i = 0; i < numFrames; ++i) {
        clip.frames.push_back(makeRegion(static_cast<int>(i)));
    }
    return clip;
}

// ---- SpriteAnimationClip ----

static void test_clip_defaults() {
    SECTION("SpriteAnimationClip: Defaults");
    fm::SpriteAnimationClip clip;
    CHECK(!clip.isValid(), "Empty clip is invalid");
    CHECK(clip.frameDuration() == 0.0f, "Default frame duration = 0");
    CHECK(clip.totalDuration() == 0.0f, "Default total duration = 0");
}

static void test_clip_valid() {
    SECTION("SpriteAnimationClip: Valid");
    auto clip = makeClip("walk", 4);
    CHECK(clip.isValid(), "Clip with frames is valid");
    CHECK(clip.name == "walk", "Clip name set");
    CHECK(clip.frames.size() == 4, "4 frames");
    CHECK(std::fabs(clip.frameDuration() - 1.0f / 12.0f) < 0.001f, "Frame duration = 1/12s");
    CHECK(std::fabs(clip.totalDuration() - 4.0f / 12.0f) < 0.001f, "Total duration = 4/12s");
}

static void test_clip_frame_rate() {
    SECTION("SpriteAnimationClip: Frame Rate");
    auto clip = makeClip("anim", 4, 24.0f);
    CHECK(std::fabs(clip.frameDuration() - 1.0f / 24.0f) < 0.001f, "24fps frame duration = 1/24s");
    CHECK(std::fabs(clip.totalDuration() - 4.0f / 24.0f) < 0.001f, "24fps total = 4/24s");

    auto clip30 = makeClip("anim", 4, 30.0f);
    CHECK(std::fabs(clip30.frameDuration() - 1.0f / 30.0f) < 0.001f, "30fps frame duration = 1/30s");
}

static void test_clip_zero_frame_rate() {
    SECTION("SpriteAnimationClip: Zero Frame Rate");
    auto clip = makeClip("anim", 4, 0.0f);
    CHECK(clip.frameDuration() == 0.0f, "Zero frame rate → 0 duration");
    CHECK(clip.totalDuration() == 0.0f, "Zero frame rate → 0 total");
}

// ---- SpriteAnimator: Basic playback ----

static void test_animator_defaults() {
    SECTION("SpriteAnimator: Defaults");
    fm::SpriteAnimator animator;
    CHECK(animator.isStopped(), "Default state is stopped");
    CHECK(!animator.isPlaying(), "Not playing by default");
    CHECK(animator.totalFrames() == 0, "No frames without clip");
}

static void test_animator_set_clip() {
    SECTION("SpriteAnimator: Set Clip");
    auto clip = makeClip("walk", 4);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);

    CHECK(animator.totalFrames() == 4, "4 frames after setClip");
    CHECK(animator.isStopped(), "Stopped after setClip");
}

static void test_animator_play() {
    SECTION("SpriteAnimator: Play");
    auto clip = makeClip("walk", 4, 1.0f);  // 1 frame per second
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    CHECK(animator.isPlaying(), "Is playing after play()");
    CHECK(!animator.isPaused(), "Not paused");
}

static void test_animator_pause() {
    SECTION("SpriteAnimator: Pause");
    auto clip = makeClip("walk", 4, 1.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();
    animator.pause();

    CHECK(!animator.isPlaying(), "Not playing after pause()");
    CHECK(animator.isPaused(), "Is paused after pause()");
}

static void test_animator_stop() {
    SECTION("SpriteAnimator: Stop");
    auto clip = makeClip("walk", 4, 1.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();
    animator.stop();

    CHECK(!animator.isPlaying(), "Not playing after stop()");
    CHECK(animator.isStopped(), "Stopped after stop()");
    CHECK(animator.currentFrame() == 0, "Frame reset to 0 on stop");
    CHECK(animator.elapsedTime() == 0.0f, "Time reset on stop");
}

static void test_animator_reset() {
    SECTION("SpriteAnimator: Reset");
    auto clip = makeClip("walk", 4, 1.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();
    animator.update(0.5f);
    animator.reset();

    CHECK(animator.isStopped(), "Stopped after reset");
    CHECK(animator.currentFrame() == 0, "Frame 0 after reset");
    CHECK(animator.elapsedTime() == 0.0f, "Time 0 after reset");
}

// ---- Frame selection ----

static void test_animator_frame_advance() {
    SECTION("SpriteAnimator: Frame Advance");
    auto clip = makeClip("walk", 4, 1.0f);  // 1 fps
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    // After 0.5s, still on frame 0 (need 1s for frame 1).
    animator.update(0.5f);
    CHECK(animator.currentFrame() == 0, "Frame 0 after 0.5s");

    // After 1.0s total, on frame 1.
    animator.update(0.5f);
    CHECK(animator.currentFrame() == 1, "Frame 1 after 1.0s");

    // After 2.0s total, on frame 2.
    animator.update(1.0f);
    CHECK(animator.currentFrame() == 2, "Frame 2 after 2.0s");

    // After 3.0s total, on frame 3.
    animator.update(1.0f);
    CHECK(animator.currentFrame() == 3, "Frame 3 after 3.0s");
}

static void test_animator_loop_mode() {
    SECTION("SpriteAnimator: Loop Mode");
    auto clip = makeClip("walk", 4, 1.0f, fm::SpriteAnimLoop::Loop);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    // Advance past the last frame.
    animator.update(4.0f);  // 4 frames elapsed
    CHECK(animator.currentFrame() == 0, "Loop: back to frame 0 after full cycle");
    CHECK(animator.isPlaying(), "Loop: still playing");

    // Advance again.
    animator.update(2.0f);
    CHECK(animator.currentFrame() == 2, "Loop: frame 2 after another 2s");
}

static void test_animator_no_loop() {
    SECTION("SpriteAnimator: No Loop");
    auto clip = makeClip("walk", 4, 1.0f, fm::SpriteAnimLoop::None);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    // Advance past the last frame.
    animator.update(5.0f);
    CHECK(animator.currentFrame() == 3, "No loop: clamped to last frame");
    CHECK(!animator.isPlaying(), "No loop: stopped at end");
}

static void test_animator_ping_pong() {
    SECTION("SpriteAnimator: PingPong");
    auto clip = makeClip("walk", 4, 1.0f, fm::SpriteAnimLoop::PingPong);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    // Forward: 0, 1, 2, 3
    animator.update(3.0f);
    CHECK(animator.currentFrame() == 3, "PingPong: frame 3 after 3s (forward)");

    // Should bounce back: 2, 1, 0
    animator.update(1.0f);
    CHECK(animator.currentFrame() == 2, "PingPong: frame 2 after bounce (1s)");

    animator.update(1.0f);
    CHECK(animator.currentFrame() == 1, "PingPong: frame 1 after bounce (2s)");

    animator.update(1.0f);
    CHECK(animator.currentFrame() == 0, "PingPong: frame 0 after bounce (3s)");

    // Should go forward again.
    animator.update(1.0f);
    CHECK(animator.currentFrame() == 1, "PingPong: frame 1 after second forward");
}

static void test_animator_reverse() {
    SECTION("SpriteAnimator: Reverse");
    auto clip = makeClip("walk", 4, 1.0f, fm::SpriteAnimLoop::Loop,
                          fm::SpriteAnimDirection::Reverse);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    // Reverse: frames 3, 2, 1, 0
    animator.update(1.0f);
    CHECK(animator.currentFrame() == 2, "Reverse: frame 2 after 1s");

    animator.update(1.0f);
    CHECK(animator.currentFrame() == 1, "Reverse: frame 1 after 2s");

    animator.update(1.0f);
    CHECK(animator.currentFrame() == 0, "Reverse: frame 0 after 3s");

    // Loop: wraps to frame 3.
    animator.update(1.0f);
    CHECK(animator.currentFrame() == 3, "Reverse loop: frame 3 after 4s");
}

static void test_animator_reverse_no_loop() {
    SECTION("SpriteAnimator: Reverse No Loop");
    auto clip = makeClip("walk", 4, 1.0f, fm::SpriteAnimLoop::None,
                          fm::SpriteAnimDirection::Reverse);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    // Reverse all the way to frame 0.
    animator.update(4.0f);
    CHECK(animator.currentFrame() == 0, "Reverse no loop: frame 0 at end");
    CHECK(!animator.isPlaying(), "Reverse no loop: stopped at frame 0");
}

// ---- Current region / Sprite2D ----

static void test_animator_current_region() {
    SECTION("SpriteAnimator: Current Region");
    auto clip = makeClip("walk", 4, 1.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    animator.update(2.0f);
    auto region = animator.currentRegion();
    CHECK(region.valid(), "Current region is valid");
    CHECK(region.x == 20, "Current region x = 20 (frame 2)");
}

static void test_animator_current_region_invalid() {
    SECTION("SpriteAnimator: Invalid Region");
    fm::SpriteAnimator animator;
    auto region = animator.currentRegion();
    CHECK(!region.valid(), "No clip → invalid region");
}

static void test_animator_build_sprite() {
    SECTION("SpriteAnimator: Build Sprite");
    auto clip = makeClip("walk", 4, 1.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();
    animator.update(1.0f);

    fm::Sprite2D sprite = animator.buildSprite(
        fm::Vec3(100.0f, 50.0f, 0.0f),
        fm::Vec2(32.0f, 32.0f),
        0.5f,
        fm::Vec4(1.0f, 0.5f, 0.2f, 1.0f)
    );

    CHECK(sprite.position == fm::Vec3(100.0f, 50.0f, 0.0f), "Sprite position set");
    CHECK(sprite.size == fm::Vec2(32.0f, 32.0f), "Sprite size set");
    CHECK(sprite.rotation == 0.5f, "Sprite rotation set");
    CHECK(sprite.tint == fm::Vec4(1.0f, 0.5f, 0.2f, 1.0f), "Sprite tint set");
    CHECK(sprite.region.valid(), "Sprite region valid");
    CHECK(sprite.region.x == 10, "Sprite region x = 10 (frame 1)");
}

static void test_animator_loop_progress() {
    SECTION("SpriteAnimator: Loop Progress");
    auto clip = makeClip("walk", 4, 1.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    animator.update(1.0f);
    float progress = animator.loopProgress();
    CHECK(progress > 0.2f && progress < 0.4f, "Progress ~0.25 after 1s of 4s cycle");

    animator.update(2.0f);
    progress = animator.loopProgress();
    CHECK(progress > 0.7f && progress < 0.8f, "Progress ~0.75 after 3s of 4s cycle");
}

static void test_animator_no_clip_update() {
    SECTION("SpriteAnimator: Update Without Clip");
    fm::SpriteAnimator animator;
    animator.play();
    animator.update(0.1f);
    CHECK(!animator.isPlaying(), "No clip → no update, not playing");
}

static void test_animator_pause_resume() {
    SECTION("SpriteAnimator: Pause/Resume");
    auto clip = makeClip("walk", 4, 1.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    animator.update(1.0f);
    CHECK(animator.currentFrame() == 1, "Frame 1 after 1s");

    animator.pause();
    animator.update(2.0f);
    CHECK(animator.currentFrame() == 1, "Frame stays 1 while paused");

    animator.play();
    animator.update(1.0f);
    CHECK(animator.currentFrame() == 2, "Frame 2 after resume + 1s");
}

static void test_animator_high_frame_rate() {
    SECTION("SpriteAnimator: High Frame Rate");
    auto clip = makeClip("fast", 8, 60.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    // 60fps, 8 frames. 1 frame = 1/60s.
    animator.update(1.0f / 60.0f);
    CHECK(animator.currentFrame() == 1, "High fps: frame 1 after 1/60s");

    animator.update(1.0f / 60.0f);
    CHECK(animator.currentFrame() == 2, "High fps: frame 2 after 2/60s");
}

static void test_animator_single_frame() {
    SECTION("SpriteAnimator: Single Frame");
    auto clip = makeClip("single", 1, 1.0f, fm::SpriteAnimLoop::Loop);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    animator.update(5.0f);
    CHECK(animator.currentFrame() == 0, "Single frame: always frame 0");
    CHECK(animator.isPlaying(), "Single frame loop: still playing");
}

static void test_animator_zero_frame_rate() {
    SECTION("SpriteAnimator: Zero Frame Rate");
    auto clip = makeClip("slow", 4, 0.0f);
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    animator.update(10.0f);
    CHECK(animator.currentFrame() == 0, "Zero frame rate: no frame advance");
    CHECK(animator.isPlaying(), "Zero frame rate: still playing");
}

int main() {
    std::printf("=== Sprite Animation Step 27m ===\n");

    test_clip_defaults();
    test_clip_valid();
    test_clip_frame_rate();
    test_clip_zero_frame_rate();
    test_animator_defaults();
    test_animator_set_clip();
    test_animator_play();
    test_animator_pause();
    test_animator_stop();
    test_animator_reset();
    test_animator_frame_advance();
    test_animator_loop_mode();
    test_animator_no_loop();
    test_animator_ping_pong();
    test_animator_reverse();
    test_animator_reverse_no_loop();
    test_animator_current_region();
    test_animator_current_region_invalid();
    test_animator_build_sprite();
    test_animator_loop_progress();
    test_animator_no_clip_update();
    test_animator_pause_resume();
    test_animator_high_frame_rate();
    test_animator_single_frame();
    test_animator_zero_frame_rate();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
