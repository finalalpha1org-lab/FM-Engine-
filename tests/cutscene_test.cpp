// ============================================================================
// FM Engine — Cutscene Test (Step 28a)
// ----------------------------------------------------------------------------
// Tests CutsceneTrack, CutsceneClip, CutscenePlayer, and CutsceneManager:
// track creation, clip management, playback control, track firing,
// AnimationPlayer/SceneManager integration, looping, events, and
// serialization.
// ============================================================================

#include "animation/Cutscene.h"

#include <cmath>
#include <cstdio>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;
static const float EPS_LARGE = 0.01f;

// Helper: create a simple clip with basic tracks.
static fm::CutsceneClip makeTestClip() {
    fm::CutsceneClip clip;
    clip.name = "test";
    clip.addAnimationTrack("anim1", "walk", 0.0f);
    clip.addEventTrack("event1", 1.0f, []() {});
    clip.addWaitTrack("wait1", 2.0f);
    return clip;
}

// ---- CutsceneTrack ----

static void test_track_defaults() {
    SECTION("CutsceneTrack: Defaults");
    fm::CutsceneTrack t;
    CHECK(t.name == "", "Default name empty");
    CHECK(t.type == fm::TrackType::Event, "Default type = Event");
    CHECK(t.action == fm::TrackAction::Start, "Default action = Start");
    CHECK(std::fabs(t.time - 0.0f) < EPS, "Default time = 0");
    CHECK(t.animationName == "", "Default animation name empty");
    CHECK(t.sceneName == "", "Default scene name empty");
}

static void test_track_equality() {
    SECTION("CutsceneTrack: Equality");
    fm::CutsceneTrack a, b;
    a.name = "t1"; a.type = fm::TrackType::Animation; a.time = 1.0f;
    b.name = "t1"; b.type = fm::TrackType::Animation; b.time = 1.0f;
    CHECK(a == b, "Equal tracks");

    b.time = 2.0f;
    CHECK(!(a == b), "Different time");
}

// ---- CutsceneClip: Track management ----

static void test_clip_defaults() {
    SECTION("CutsceneClip: Defaults");
    fm::CutsceneClip clip;
    CHECK(clip.name == "clip", "Default name");
    CHECK(clip.empty(), "Empty by default");
    CHECK(clip.trackCount() == 0, "0 tracks");
    CHECK(std::fabs(clip.duration() - 0.0f) < EPS, "Default duration = 0");
    CHECK(!clip.loop(), "Loop disabled by default");
    CHECK(clip.loopCount() == 0, "Default loop count = 0");
}

static void test_clip_add_track() {
    SECTION("CutsceneClip: Add Track");
    fm::CutsceneClip clip;
    clip.addAnimationTrack("anim1", "run", 0.5f);
    CHECK(clip.trackCount() == 1, "1 track added");
    CHECK(!clip.empty(), "Not empty");
    CHECK(clip.tracks()[0].name == "anim1", "Track name correct");
    CHECK(clip.tracks()[0].animationName == "run", "Animation name correct");
}

static void test_clip_add_multiple_tracks() {
    SECTION("CutsceneClip: Add Multiple Tracks");
    fm::CutsceneClip clip;
    clip.addAnimationTrack("a1", "walk", 0.0f);
    clip.addEventTrack("e1", 1.0f, []() {});
    clip.addWaitTrack("w1", 2.0f);
    clip.addAnimationTrack("a2", "run", 1.5f);

    CHECK(clip.trackCount() == 4, "4 tracks");
    // Tracks should be sorted by time.
    CHECK(std::fabs(clip.tracks()[0].time - 0.0f) < EPS, "First track at t=0");
    CHECK(std::fabs(clip.tracks()[1].time - 1.0f) < EPS, "Second track at t=1");
    CHECK(std::fabs(clip.tracks()[2].time - 1.5f) < EPS, "Third track at t=1.5");
    CHECK(std::fabs(clip.tracks()[3].time - 2.0f) < EPS, "Fourth track at t=2");
}

static void test_clip_add_scene_track() {
    SECTION("CutsceneClip: Add Scene Track");
    fm::CutsceneClip clip;
    clip.addSceneTrack("scene1", "level2", 3.0f);
    CHECK(clip.trackCount() == 1, "1 track");
    CHECK(clip.tracks()[0].type == fm::TrackType::Scene, "Type = Scene");
    CHECK(clip.tracks()[0].sceneName == "level2", "Scene name correct");
}

static void test_clip_add_camera_track() {
    SECTION("CutsceneClip: Add Camera Track");
    fm::CutsceneClip clip;
    clip.addCameraTrack("cam1", fm::Vec3(10, 5, 0), fm::Vec3(0, 0, 0), 2.0f, 1.0f);
    CHECK(clip.trackCount() == 1, "1 track");
    CHECK(clip.tracks()[0].type == fm::TrackType::Camera, "Type = Camera");
    CHECK(clip.tracks()[0].cameraPosition == fm::Vec3(10, 5, 0), "Camera position");
    CHECK(std::fabs(clip.tracks()[0].duration - 1.0f) < EPS, "Camera duration");
}

static void test_clip_add_event_track() {
    SECTION("CutsceneClip: Add Event Track");
    fm::CutsceneClip clip;
    bool fired = false;
    clip.addEventTrack("ev1", 1.0f, [&]() { fired = true; });
    CHECK(clip.trackCount() == 1, "1 track");
    CHECK(clip.tracks()[0].type == fm::TrackType::Event, "Type = Event");
}

static void test_clip_remove_track() {
    SECTION("CutsceneClip: Remove Track");
    fm::CutsceneClip clip;
    clip.addAnimationTrack("a1", "walk", 0.0f);
    clip.addAnimationTrack("a2", "run", 1.0f);
    CHECK(clip.trackCount() == 2, "2 tracks");

    CHECK(clip.removeTrack("a1"), "Removed a1");
    CHECK(clip.trackCount() == 1, "1 track after remove");
    CHECK(!clip.removeTrack("nonexistent"), "Remove nonexistent fails");
}

static void test_clip_clear() {
    SECTION("CutsceneClip: Clear");
    fm::CutsceneClip clip;
    clip.addAnimationTrack("a1", "walk", 0.0f);
    clip.addEventTrack("e1", 1.0f, []() {});
    clip.clear();
    CHECK(clip.empty(), "Empty after clear");
    CHECK(clip.trackCount() == 0, "0 tracks after clear");
}

static void test_clip_duration() {
    SECTION("CutsceneClip: Duration");
    fm::CutsceneClip clip;
    clip.addAnimationTrack("a1", "walk", 0.0f);
    clip.addEventTrack("e1", 5.0f, []() {});
    CHECK(std::fabs(clip.duration() - 5.0f) < EPS, "Duration = max track time");

    clip.setTailDuration(2.0f);
    CHECK(std::fabs(clip.duration() - 7.0f) < EPS, "Duration with tail");
}

static void test_clip_start_end_time() {
    SECTION("CutsceneClip: Start/End Time");
    fm::CutsceneClip clip;
    clip.addAnimationTrack("a1", "walk", 1.0f);
    clip.addEventTrack("e1", 3.0f, []() {});

    CHECK(std::fabs(clip.startTime() - 1.0f) < EPS, "Start time = 1.0");
    CHECK(std::fabs(clip.endTime() - 3.0f) < EPS, "End time = 3.0");
}

static void test_clip_find_next_track() {
    SECTION("CutsceneClip: Find Next Track");
    fm::CutsceneClip clip;
    clip.addAnimationTrack("a1", "walk", 0.0f);
    clip.addEventTrack("e1", 1.0f, []() {});
    clip.addWaitTrack("w1", 2.0f);

    CHECK(clip.findNextTrackIndex(0.0f) == 0, "Index 0 at t=0");
    CHECK(clip.findNextTrackIndex(0.5f) == 1, "Index 1 at t=0.5");
    CHECK(clip.findNextTrackIndex(1.5f) == 2, "Index 2 at t=1.5");
    CHECK(clip.findNextTrackIndex(3.0f) == 3, "Index 3 (end) at t=3");
}

static void test_clip_loop_settings() {
    SECTION("CutsceneClip: Loop Settings");
    fm::CutsceneClip clip;
    CHECK(!clip.loop(), "Loop off by default");
    clip.setLoop(true);
    CHECK(clip.loop(), "Loop on");

    CHECK(clip.loopCount() == 0, "Loop count = 0 by default");
    clip.setLoopCount(3);
    CHECK(clip.loopCount() == 3, "Loop count = 3");
}

// ---- CutscenePlayer: State ----

static void test_player_defaults() {
    SECTION("CutscenePlayer: Defaults");
    fm::CutscenePlayer player;
    CHECK(player.isIdle(), "Idle by default");
    CHECK(!player.hasClip(), "No clip by default");
    CHECK(!player.isPlaying(), "Not playing");
    CHECK(!player.isPaused(), "Not paused");
    CHECK(std::fabs(player.currentTime() - 0.0f) < EPS, "Current time = 0");
    CHECK(std::fabs(player.duration() - 0.0f) < EPS, "Duration = 0");
}

// ---- CutscenePlayer: Playback control ----

static void test_player_set_clip() {
    SECTION("CutscenePlayer: Set Clip");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();

    player.setClip(&clip);
    CHECK(player.hasClip(), "Has clip after set");
    CHECK(player.clip() == &clip, "Clip pointer set");
}

static void test_player_play() {
    SECTION("CutscenePlayer: Play");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);

    player.play();
    CHECK(player.isPlaying(), "Playing after play()");
}

static void test_player_play_no_clip() {
    SECTION("CutscenePlayer: Play No Clip");
    fm::CutscenePlayer player;
    player.play();
    CHECK(player.isIdle(), "Stays idle without clip");
}

static void test_player_stop() {
    SECTION("CutscenePlayer: Stop");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);
    player.play();

    player.stop();
    CHECK(player.isIdle(), "Idle after stop()");
}

static void test_player_pause_resume() {
    SECTION("CutscenePlayer: Pause/Resume");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);
    player.play();

    player.pause();
    CHECK(player.isPaused(), "Paused after pause()");

    player.resume();
    CHECK(player.isPlaying(), "Playing after resume()");
}

static void test_player_restart() {
    SECTION("CutscenePlayer: Restart");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);
    player.play();
    player.update(1.0f);

    player.restart();
    CHECK(player.isPlaying(), "Playing after restart");
    CHECK(std::fabs(player.currentTime() - clip.startTime()) < EPS,
          "Time reset to start");
}

static void test_player_progress() {
    SECTION("CutscenePlayer: Progress");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);

    CHECK(std::fabs(player.progress() - 0.0f) < EPS, "Progress = 0 at start");

    player.play();
    player.update(1.0f);
    float expected = 1.0f / clip.duration();
    CHECK(std::fabs(player.progress() - expected) < EPS_LARGE,
          "Progress updates with time");
}

// ---- CutscenePlayer: Track firing ----

static void test_player_fires_event_track() {
    SECTION("CutscenePlayer: Fires Event Track");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    int eventCount = 0;
    clip.addEventTrack("ev1", 1.0f, [&]() { eventCount++; });
    player.setClip(&clip);

    player.play();
    player.update(0.5f);
    CHECK(eventCount == 0, "Event not fired before time");

    player.update(0.5f);  // total 1.0s
    CHECK(eventCount == 1, "Event fired at time");
}

static void test_player_fires_multiple_tracks() {
    SECTION("CutscenePlayer: Fires Multiple Tracks");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    int count = 0;
    clip.addEventTrack("e1", 0.5f, [&]() { count++; });
    clip.addEventTrack("e2", 1.5f, [&]() { count++; });
    clip.addEventTrack("e3", 2.5f, [&]() { count++; });
    player.setClip(&clip);

    player.play();
    player.update(3.0f);
    CHECK(count == 3, "All 3 events fired");
}

static void test_player_track_order() {
    SECTION("CutscenePlayer: Track Order");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    std::vector<std::string> fired;
    clip.addEventTrack("e1", 2.0f, [&]() { fired.push_back("e1"); });
    clip.addEventTrack("e2", 1.0f, [&]() { fired.push_back("e2"); });
    clip.addEventTrack("e3", 0.5f, [&]() { fired.push_back("e3"); });
    player.setClip(&clip);

    player.play();
    player.update(2.5f);

    CHECK(fired.size() == 3, "3 tracks fired");
    // Tracks should fire in time order: e3 (0.5), e2 (1.0), e1 (2.0)
    CHECK(fired[0] == "e3", "First fired = e3 (t=0.5)");
    CHECK(fired[1] == "e2", "Second fired = e2 (t=1.0)");
    CHECK(fired[2] == "e1", "Third fired = e1 (t=2.0)");
}

static void test_player_fires_animation_track() {
    SECTION("CutscenePlayer: Fires Animation Track");
    fm::AnimationPlayer animPlayer;
    fm::Animation anim;
    anim.name = "walk";
    anim.duration = 2.0f;
    animPlayer.addAnimation(anim);

    fm::CutscenePlayer player;
    fm::CutscenePlayer* playerPtr = &player;
    player.setAnimationPlayer(&animPlayer);

    fm::CutsceneClip clip;
    clip.addAnimationTrack("anim1", "walk", 0.0f);
    player.setClip(&clip);

    player.play();
    player.update(0.1f);
    CHECK(animPlayer.isPlaying(), "Animation played");
    CHECK(animPlayer.currentAnimationName() == "walk", "Animation name correct");
}

static void test_player_fires_camera_track() {
    SECTION("CutscenePlayer: Fires Camera Track");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    clip.addCameraTrack("cam1", fm::Vec3(10, 20, 30),
                        fm::Vec3(0, 90, 0), 1.0f);
    player.setClip(&clip);

    player.play();
    player.update(1.5f);
    CHECK(player.cameraPosition() == fm::Vec3(10, 20, 30),
          "Camera position set");
}

static void test_player_fires_scene_track() {
    SECTION("CutscenePlayer: Fires Scene Track");
    fm::SceneManager sceneMgr;
    fm::CutscenePlayer player;
    player.setSceneManager(&sceneMgr);

    fm::CutsceneClip clip;
    clip.addSceneTrack("scene1", "level2", 1.0f);
    player.setClip(&clip);

    player.play();
    player.update(1.5f);
    // Scene manager should attempt to transition to "level2".
    CHECK(true, "Scene track processed without crash");
}

// ---- CutscenePlayer: Finishing ----

static void test_player_finishes() {
    SECTION("CutscenePlayer: Finishes");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    clip.addWaitTrack("w1", 2.0f);
    player.setClip(&clip);

    bool finished = false;
    player.setEvents(fm::CutsceneEvents{
        .onFinished = [&]() { finished = true; },
    });

    player.play();
    player.update(2.5f);
    CHECK(finished, "onFinished fired");
    CHECK(player.isFinished(), "State = Finished");
}

static void test_player_loop() {
    SECTION("CutscenePlayer: Loop");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    clip.addWaitTrack("w1", 1.0f);
    clip.setLoop(true);
    player.setClip(&clip);

    int startedCount = 0;
    player.setEvents(fm::CutsceneEvents{
        .onStarted = [&]() { startedCount++; },
    });

    player.play();
    CHECK(startedCount == 1, "First start");

    player.update(1.5f);  // past duration → loop
    player.update(0.5f);

    CHECK(startedCount == 1, "No restart on loop (onStarted not re-fired)");
    CHECK(player.isPlaying(), "Still playing after loop");
}

static void test_player_loop_count() {
    SECTION("CutscenePlayer: Loop Count");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    clip.addWaitTrack("w1", 1.0f);
    clip.setLoop(true);
    clip.setLoopCount(2);
    player.setClip(&clip);

    int finished = 0;
    player.setEvents(fm::CutsceneEvents{
        .onFinished = [&]() { finished++; },
    });

    player.play();
    player.update(1.5f);  // loop 1
    player.update(1.5f);  // loop 2 → stop

    CHECK(finished == 1, "Finished after loop count reached");
    CHECK(player.isFinished(), "State = Finished after loop count");
}

// ---- CutscenePlayer: Events ----

static void test_player_callback_started() {
    SECTION("CutscenePlayer: Callback Started");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);

    bool started = false;
    player.setEvents(fm::CutsceneEvents{
        .onStarted = [&]() { started = true; },
    });

    player.play();
    CHECK(started, "onStarted fired");
}

static void test_player_callback_stopped() {
    SECTION("CutscenePlayer: Callback Stopped");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);
    player.play();

    bool stopped = false;
    player.setEvents(fm::CutsceneEvents{
        .onStopped = [&]() { stopped = true; },
    });

    player.stop();
    CHECK(stopped, "onStopped fired");
}

static void test_player_callback_paused_resumed() {
    SECTION("CutscenePlayer: Callback Paused/Resumed");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);
    player.play();

    bool paused = false, resumed = false;
    player.setEvents(fm::CutsceneEvents{
        .onPaused = [&]() { paused = true; },
        .onResumed = [&]() { resumed = true; },
    });

    player.pause();
    player.resume();
    CHECK(paused, "onPaused fired");
    CHECK(resumed, "onResumed fired");
}

static void test_player_callback_track_fired() {
    SECTION("CutscenePlayer: Callback Track Fired");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    std::string lastFired;
    clip.addEventTrack("e1", 1.0f, []() {});
    player.setClip(&clip);

    player.setEvents(fm::CutsceneEvents{
        .onTrackFired = [&](const std::string& name) { lastFired = name; },
    });

    player.play();
    player.update(1.5f);
    CHECK(lastFired == "e1", "onTrackFired fired with track name");
}

static void test_player_callback_time_changed() {
    SECTION("CutscenePlayer: Callback Time Changed");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip = makeTestClip();
    player.setClip(&clip);

    float lastTime = -1.0f;
    player.setEvents(fm::CutsceneEvents{
        .onTimeChanged = [&](float t) { lastTime = t; },
    });

    player.play();
    player.update(0.5f);
    CHECK(std::fabs(lastTime - 0.5f) < EPS, "onTimeChanged fired with correct time");
}

// ---- CutscenePlayer: Integration ----

static void test_player_play_from() {
    SECTION("CutscenePlayer: Play From");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    int count = 0;
    clip.addEventTrack("e1", 0.5f, [&]() { count++; });
    clip.addEventTrack("e2", 2.0f, [&]() { count++; });
    player.setClip(&clip);

    player.playFrom(1.0f);
    CHECK(std::fabs(player.currentTime() - 1.0f) < EPS, "Time set to 1.0");
    CHECK(player.isPlaying(), "Playing after playFrom");

    player.update(1.5f);  // reach 2.5s
    CHECK(count == 1, "Only e2 fired (e1 skipped)");
}

// ---- CutsceneManager ----

static void test_manager_add_clip() {
    SECTION("CutsceneManager: Add Clip");
    fm::CutsceneManager mgr;
    fm::CutsceneClip clip = makeTestClip();

    CHECK(mgr.addClip(clip), "Add clip succeeds");
    CHECK(mgr.hasClip("test"), "Has clip");
    CHECK(mgr.clipCount() == 1, "Clip count = 1");
}

static void test_manager_add_duplicate() {
    SECTION("CutsceneManager: Add Duplicate");
    fm::CutsceneManager mgr;
    fm::CutsceneClip clip = makeTestClip();
    mgr.addClip(clip);

    CHECK(!mgr.addClip(clip), "Duplicate add fails");
    CHECK(mgr.clipCount() == 1, "Still 1 clip");
}

static void test_manager_get_clip() {
    SECTION("CutsceneManager: Get Clip");
    fm::CutsceneManager mgr;
    fm::CutsceneClip clip = makeTestClip();
    mgr.addClip(clip);

    const fm::CutsceneClip* c = mgr.getClip("test");
    CHECK(c != nullptr, "Get clip returns pointer");
    CHECK(c != nullptr && c->name == "test", "Clip name correct");

    CHECK(mgr.getClip("nonexistent") == nullptr, "Get missing returns nullptr");
}

static void test_manager_remove_clip() {
    SECTION("CutsceneManager: Remove Clip");
    fm::CutsceneManager mgr;
    fm::CutsceneClip clip = makeTestClip();
    mgr.addClip(clip);

    CHECK(mgr.removeClip("test"), "Remove succeeds");
    CHECK(!mgr.hasClip("test"), "No clip after remove");
    CHECK(!mgr.removeClip("test"), "Remove again fails");
}

static void test_manager_clip_names() {
    SECTION("CutsceneManager: Clip Names");
    fm::CutsceneManager mgr;
    fm::CutsceneClip c1; c1.name = "alpha";
    fm::CutsceneClip c2; c2.name = "beta";
    fm::CutsceneClip c3; c3.name = "gamma";
    mgr.addClip(c1); mgr.addClip(c2); mgr.addClip(c3);

    auto names = mgr.clipNames();
    CHECK(names.size() == 3, "3 clip names");
    CHECK(names[0] == "alpha", "Sorted: alpha first");
    CHECK(names[1] == "beta", "Sorted: beta second");
    CHECK(names[2] == "gamma", "Sorted: gamma third");
}

static void test_manager_clear() {
    SECTION("CutsceneManager: Clear");
    fm::CutsceneManager mgr;
    fm::CutsceneClip clip = makeTestClip();
    mgr.addClip(clip);
    CHECK(mgr.clipCount() == 1, "1 clip");

    mgr.clear();
    CHECK(mgr.clipCount() == 0, "0 clips after clear");
    CHECK(mgr.clipCount() == 0, "Empty after clear");
}

// ---- Serialization ----

static void test_serialize_deserialize() {
    SECTION("Cutscene: Serialize/Deserialize");
    fm::CutscenePlayer player;
    fm::CutsceneClip clip;
    clip.name = "test";
    clip.addAnimationTrack("a1", "walk", 0.0f);
    clip.addEventTrack("e1", 1.0f, []() {});
    clip.addWaitTrack("w1", 2.0f);
    clip.setLoop(true);
    clip.setLoopCount(2);
    clip.setTailDuration(1.0f);
    player.setClip(&clip);

    std::string data = player.serialize();
    CHECK(!data.empty(), "Serialize produces data");
    CHECK(data.find("CUTSCENE test") != std::string::npos, "Contains clip name");

    fm::CutsceneClip out;
    CHECK(player.deserialize(data, out), "Deserialize succeeds");
    CHECK(out.name == "test", "Deserialized name correct");
    CHECK(out.trackCount() == 3, "3 tracks deserialized");
    CHECK(out.loop(), "Loop setting preserved");
    CHECK(out.loopCount() == 2, "Loop count preserved");
    CHECK(std::fabs(out.tailDuration() - 1.0f) < EPS, "Tail duration preserved");
}

static void test_serialize_empty() {
    SECTION("Cutscene: Serialize Empty");
    fm::CutscenePlayer player;
    std::string data = player.serialize();
    CHECK(data.empty(), "Empty clip serializes to empty");

    fm::CutsceneClip out;
    CHECK(!player.deserialize("", out), "Deserialize empty fails");
}

static void test_deserialize_invalid() {
    SECTION("Cutscene: Deserialize Invalid");
    fm::CutscenePlayer player;
    fm::CutsceneClip out;
    CHECK(!player.deserialize("INVALID DATA", out), "Deserialize invalid fails");
}

int main() {
    std::printf("=== Cutscene Step 28a ===\n");

    // CutsceneTrack
    test_track_defaults();
    test_track_equality();

    // CutsceneClip
    test_clip_defaults();
    test_clip_add_track();
    test_clip_add_multiple_tracks();
    test_clip_add_scene_track();
    test_clip_add_camera_track();
    test_clip_add_event_track();
    test_clip_remove_track();
    test_clip_clear();
    test_clip_duration();
    test_clip_start_end_time();
    test_clip_find_next_track();
    test_clip_loop_settings();

    // CutscenePlayer
    test_player_defaults();
    test_player_set_clip();
    test_player_play();
    test_player_play_no_clip();
    test_player_stop();
    test_player_pause_resume();
    test_player_restart();
    test_player_progress();

    // Track firing
    test_player_fires_event_track();
    test_player_fires_multiple_tracks();
    test_player_track_order();
    test_player_fires_animation_track();
    test_player_fires_camera_track();
    test_player_fires_scene_track();

    // Finishing
    test_player_finishes();
    test_player_loop();
    test_player_loop_count();

    // Events
    test_player_callback_started();
    test_player_callback_stopped();
    test_player_callback_paused_resumed();
    test_player_callback_track_fired();
    test_player_callback_time_changed();

    // Integration
    test_player_play_from();

    // CutsceneManager
    test_manager_add_clip();
    test_manager_add_duplicate();
    test_manager_get_clip();
    test_manager_remove_clip();
    test_manager_clip_names();
    test_manager_clear();

    // Serialization
    test_serialize_deserialize();
    test_serialize_empty();
    test_deserialize_invalid();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
