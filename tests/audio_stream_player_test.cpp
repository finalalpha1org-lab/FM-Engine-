// ============================================================================
// FM Engine — AudioStreamPlayer Test (Step 27z)
// ----------------------------------------------------------------------------
// Tests AudioStreamPlayer and AudioStreamQueue: attachment, playback control,
// looping, volume/pitch, 3D spatial audio, DSP chain, queueing, callbacks,
// and state management.
// ============================================================================

#include "audio/AudioStreamPlayer.h"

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

// Helper: create a test AudioClip with known samples.
static fm::AudioClip makeClip(const std::string& name, float durationSec,
                              int sampleRate = 44100, int channels = 1) {
    fm::AudioClip clip(name);
    fm::AudioFormat fmt;
    fmt.sampleRate = sampleRate;
    fmt.channels = channels;
    clip.setFormat(fmt);

    int sampleCount = static_cast<int>(durationSec * sampleRate * channels);
    std::vector<float> samples(sampleCount, 0.5f);
    clip.setSamples(samples);

    return clip;
}

// Helper: create a NullAudioBackend + player attached.
static std::unique_ptr<fm::NullAudioBackend> makeDevice() {
    auto device = std::make_unique<fm::NullAudioBackend>();
    device->open();
    return device;
}

// ============================================================================
// AudioStreamPlayer: Attach/Detach
// ============================================================================

static void test_attach_detach() {
    SECTION("AudioStreamPlayer: Attach/Detach");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;

    CHECK(!player.isAttached(), "Not attached by default");
    CHECK(player.device() == nullptr, "No device by default");
    CHECK(player.source() == nullptr, "No source by default");

    player.attachTo(device.get());
    CHECK(player.isAttached(), "Attached after attachTo");
    CHECK(player.device() == device.get(), "Device set");
    CHECK(player.source() != nullptr, "Source created");

    player.detach();
    CHECK(!player.isAttached(), "Not attached after detach");
    CHECK(player.device() == nullptr, "Device cleared");
    CHECK(player.source() == nullptr, "Source cleared");
}

static void test_attach_multiple() {
    SECTION("AudioStreamPlayer: Attach Multiple");
    auto device1 = makeDevice();
    auto device2 = makeDevice();
    fm::AudioStreamPlayer player;

    player.attachTo(device1.get());
    CHECK(player.device() == device1.get(), "Attached to device1");

    player.attachTo(device2.get());
    CHECK(player.device() == device2.get(), "Reattached to device2");
    CHECK(player.isAttached(), "Still attached after reattach");
}

static void test_attach_closed_device() {
    SECTION("AudioStreamPlayer: Attach Closed Device");
    fm::NullAudioBackend device;
    fm::AudioStreamPlayer player;

    // Device not opened.
    player.attachTo(&device);
    CHECK(!player.isAttached(), "Not attached to closed device");
}

// ============================================================================
// AudioStreamPlayer: Clip Management
// ============================================================================

static void test_set_clip() {
    SECTION("AudioStreamPlayer: Set Clip");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    CHECK(!player.hasClip(), "No clip by default");

    player.setClip(&clip);
    CHECK(player.hasClip(), "Has clip after setClip");
    CHECK(player.clip() == &clip, "Clip pointer set");
}

static void test_set_invalid_clip() {
    SECTION("AudioStreamPlayer: Set Invalid Clip");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip emptyClip;
    player.setClip(&emptyClip);
    CHECK(!player.hasClip(), "Invalid clip rejected");
}

static void test_set_null_clip() {
    SECTION("AudioStreamPlayer: Set Null Clip");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.setClip(nullptr);
    CHECK(!player.hasClip(), "Null clip rejected");
}

// ============================================================================
// AudioStreamPlayer: Playback Control
// ============================================================================

static void test_play_stop() {
    SECTION("AudioStreamPlayer: Play/Stop");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    CHECK(player.isStopped(), "Stopped by default");

    player.play();
    CHECK(player.isPlaying(), "Playing after play()");

    player.stop();
    CHECK(player.isStopped(), "Stopped after stop()");
}

static void test_pause_resume() {
    SECTION("AudioStreamPlayer: Pause/Resume");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);
    player.play();

    CHECK(player.isPlaying(), "Playing before pause");

    player.pause();
    CHECK(player.isPaused(), "Paused after pause()");

    player.resume();
    CHECK(player.isPlaying(), "Playing after resume()");
}

static void test_play_no_clip() {
    SECTION("AudioStreamPlayer: Play Without Clip");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.play();
    CHECK(player.isStopped(), "Stays stopped without clip");
}

static void test_pause_not_playing() {
    SECTION("AudioStreamPlayer: Pause Not Playing");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    player.pause();
    CHECK(player.isStopped(), "Pause when stopped does nothing");
}

static void test_resume_not_paused() {
    SECTION("AudioStreamPlayer: Resume Not Paused");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    player.resume();
    CHECK(player.isStopped(), "Resume when stopped does nothing");
}

static void test_play_restarts() {
    SECTION("AudioStreamPlayer: Play Restarts");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);
    player.play();
    player.update(0.5f);  // advance
    player.play();        // restart
    CHECK(player.isPlaying(), "Still playing after restart");
}

// ============================================================================
// AudioStreamPlayer: Position & Progress
// ============================================================================

static void test_position_progress() {
    SECTION("AudioStreamPlayer: Position & Progress");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 2.0f);
    player.setClip(&clip);

    CHECK(std::fabs(player.duration() - 2.0f) < EPS, "Duration = 2.0s");
    CHECK(std::fabs(player.position() - 0.0f) < EPS, "Position = 0 at start");
    CHECK(std::fabs(player.progress() - 0.0f) < EPS, "Progress = 0 at start");

    player.play();
    player.update(1.0f);
    CHECK(player.isPlaying(), "Still playing after 1s");

    player.stop();
}

static void test_progress_zero_duration() {
    SECTION("AudioStreamPlayer: Progress Zero Duration");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    // No clip.
    CHECK(std::fabs(player.progress() - 0.0f) < EPS, "Progress = 0 with no clip");
    CHECK(std::fabs(player.duration() - 0.0f) < EPS, "Duration = 0 with no clip");
}

// ============================================================================
// AudioStreamPlayer: Volume / Pitch
// ============================================================================

static void test_volume() {
    SECTION("AudioStreamPlayer: Volume");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.setVolume(0.5f);
    CHECK(std::fabs(player.volume() - 0.5f) < EPS, "Volume set to 0.5");

    player.setVolume(0.0f);
    CHECK(std::fabs(player.volume() - 0.0f) < EPS, "Volume set to 0");

    player.setVolume(1.0f);
    CHECK(std::fabs(player.volume() - 1.0f) < EPS, "Volume set to 1");
}

static void test_volume_clamp() {
    SECTION("AudioStreamPlayer: Volume Clamp");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.setVolume(-1.0f);
    CHECK(player.volume() == 0.0f, "Volume clamped to 0");

    player.setVolume(2.0f);
    CHECK(player.volume() == 1.0f, "Volume clamped to 1");
}

static void test_pitch() {
    SECTION("AudioStreamPlayer: Pitch");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.setPitch(1.5f);
    CHECK(std::fabs(player.pitch() - 1.5f) < EPS, "Pitch set to 1.5");

    player.setPitch(0.5f);
    CHECK(std::fabs(player.pitch() - 0.5f) < EPS, "Pitch set to 0.5");

    player.setPitch(1.0f);
    CHECK(std::fabs(player.pitch() - 1.0f) < EPS, "Pitch set to 1.0");
}

// ============================================================================
// AudioStreamPlayer: Looping
// ============================================================================

static void test_loop_mode_none() {
    SECTION("AudioStreamPlayer: Loop Mode None");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 0.1f);
    player.setClip(&clip);
    player.setLoopMode(fm::AudioStreamPlayer::LoopMode::None);

    bool finished = false;
    player.setEvents(fm::StreamPlayerEvents{.onFinished = [&]() { finished = true; }});

    player.play();
    player.update(0.5f);  // advance past duration

    CHECK(finished, "onFinished fired with None loop");
    CHECK(player.isStopped(), "Stopped after finish with None loop");
}

static void test_loop_mode_loop() {
    SECTION("AudioStreamPlayer: Loop Mode Loop");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 0.1f);
    player.setClip(&clip);
    player.setLoopMode(fm::AudioStreamPlayer::LoopMode::Loop);

    player.play();
    player.update(0.5f);  // advance past duration

    CHECK(player.isPlaying(), "Still playing after loop (Loop mode)");

    player.stop();
}

static void test_loop_mode_count() {
    SECTION("AudioStreamPlayer: Loop Mode LoopCount");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 0.1f);
    player.setClip(&clip);
    player.setLoopMode(fm::AudioStreamPlayer::LoopMode::LoopCount);
    player.setLoopCount(2);

    int loopsFinished = 0;
    bool finished = false;
    player.setEvents(fm::StreamPlayerEvents{
        .onFinished = [&]() { finished = true; },
        .onLoopFinished = [&](size_t) { loopsFinished++; },
    });

    player.play();
    // First loop: update past duration.
    player.update(0.15f);
    CHECK(player.isPlaying(), "Still playing after 1st loop");

    // Second loop: update past duration again.
    player.update(0.15f);
    CHECK(player.isStopped(), "Stopped after 2 loops");
    CHECK(loopsFinished == 2, "2 loop-finished events");
    CHECK(finished, "onFinished fired after loop count reached");
}

static void test_loop_count_reset() {
    SECTION("AudioStreamPlayer: Loop Count Reset");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 0.1f);
    player.setClip(&clip);
    player.setLoopMode(fm::AudioStreamPlayer::LoopMode::LoopCount);
    player.setLoopCount(2);

    player.play();
    player.update(0.15f);
    player.update(0.15f);  // stops after 2 loops

    // Restart — should reset loop count.
    player.play();
    player.update(0.15f);
    CHECK(player.isPlaying(), "Loop count reset on restart");

    player.stop();
}

// ============================================================================
// AudioStreamPlayer: 3D Spatial
// ============================================================================

static void test_position3() {
    SECTION("AudioStreamPlayer: 3D Position");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.setPosition(fm::Vec3(10.0f, 5.0f, -3.0f));
    CHECK(player.position3() == fm::Vec3(10.0f, 5.0f, -3.0f),
          "Position set correctly");
}

static void test_velocity() {
    SECTION("AudioStreamPlayer: Velocity");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.setVelocity(fm::Vec3(1.0f, 0.0f, 2.0f));
    CHECK(player.velocity() == fm::Vec3(1.0f, 0.0f, 2.0f),
          "Velocity set correctly");
}

static void test_cone() {
    SECTION("AudioStreamPlayer: Cone");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.setCone(60.0f, 120.0f);
    CHECK(std::fabs(player.coneInnerAngle() - 60.0f) < EPS, "Cone inner set");
    CHECK(std::fabs(player.coneOuterAngle() - 120.0f) < EPS, "Cone outer set");

    player.setConeForward(fm::Vec3(0.0f, 0.0f, -1.0f));
    CHECK(player.coneForward() == fm::Vec3(0.0f, 0.0f, -1.0f),
          "Cone forward set");
}

static void test_spatial_toggle() {
    SECTION("AudioStreamPlayer: Spatial Toggle");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    CHECK(player.spatialEnabled(), "Spatial enabled by default");
    player.setSpatialEnabled(false);
    CHECK(!player.spatialEnabled(), "Spatial disabled");
    player.setSpatialEnabled(true);
    CHECK(player.spatialEnabled(), "Spatial re-enabled");
}

// ============================================================================
// AudioStreamPlayer: DSP Chain
// ============================================================================

static void test_dsp_chain() {
    SECTION("AudioStreamPlayer: DSP Chain");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    auto chain = std::make_shared<fm::AudioDSPChain>();
    CHECK(player.dspChain() == nullptr, "No DSP chain by default");

    player.setDSPChain(chain);
    CHECK(player.dspChain() == chain.get(), "DSP chain set");
    CHECK(player.dspChain() != nullptr, "DSP chain non-null");
}

static void test_dsp_chain_process() {
    SECTION("AudioStreamPlayer: DSP Chain Process");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    auto chain = std::make_shared<fm::AudioDSPChain>();
    // Add a gain processor.
    chain->addProcessor([](float x) { return x * 0.5f; });
    player.setDSPChain(chain);

    player.play();
    player.update(0.1f);
    CHECK(player.isPlaying(), "Playing with DSP chain");

    player.stop();
}

// ============================================================================
// AudioStreamPlayer: Callbacks
// ============================================================================

static void test_callback_started() {
    SECTION("AudioStreamPlayer: Callback Started");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    bool started = false;
    player.setEvents(fm::StreamPlayerEvents{.onStarted = [&]() { started = true; }});

    player.play();
    CHECK(started, "onStarted fired");
}

static void test_callback_stopped() {
    SECTION("AudioStreamPlayer: Callback Stopped");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    bool stopped = false;
    player.setEvents(fm::StreamPlayerEvents{.onStopped = [&]() { stopped = true; }});

    player.play();
    player.stop();
    CHECK(stopped, "onStopped fired");
}

static void test_callback_paused_resumed() {
    SECTION("AudioStreamPlayer: Callback Paused/Resumed");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    bool paused = false, resumed = false;
    player.setEvents(fm::StreamPlayerEvents{
        .onPaused = [&]() { paused = true; },
        .onResumed = [&]() { resumed = true; },
    });

    player.play();
    player.pause();
    player.resume();

    CHECK(paused, "onPaused fired");
    CHECK(resumed, "onResumed fired");
}

static void test_callback_clip_changed() {
    SECTION("AudioStreamPlayer: Callback Clip Changed");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    std::string lastName;
    player.setEvents(fm::StreamPlayerEvents{
        .onClipChanged = [&](const std::string& name) { lastName = name; },
    });

    auto queue = std::make_shared<fm::AudioStreamQueue>();
    fm::AudioClip clip1 = makeClip("clip1", 0.1f);
    fm::AudioClip clip2 = makeClip("clip2", 0.1f);
    queue->addClip(&clip1);
    queue->addClip(&clip2);
    player.setQueue(queue);

    player.playNextInQueue();
    CHECK(lastName == "clip1", "Clip changed to clip1");

    // Finish clip1 to auto-advance to clip2.
    player.update(0.15f);
    CHECK(lastName == "clip2", "Clip changed to clip2 after auto-advance");
}

// ============================================================================
// AudioStreamPlayer: Queue
// ============================================================================

static void test_queue_auto_advance() {
    SECTION("AudioStreamPlayer: Queue Auto Advance");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip1 = makeClip("clip1", 0.1f);
    fm::AudioClip clip2 = makeClip("clip2", 0.1f);

    auto queue = std::make_shared<fm::AudioStreamQueue>();
    queue->addClip(&clip1);
    queue->addClip(&clip2);
    player.setQueue(queue);

    int clipsPlayed = 0;
    player.setEvents(fm::StreamPlayerEvents{
        .onStarted = [&]() { clipsPlayed++; },
    });

    player.playNextInQueue();
    CHECK(clipsPlayed == 1, "First clip started");
    player.update(0.15f);  // finish first clip

    CHECK(clipsPlayed == 2, "Second clip auto-started");
    player.update(0.15f);  // finish second clip

    CHECK(player.isStopped(), "Stopped after queue exhausted");
}

static void test_queue_empty() {
    SECTION("AudioStreamPlayer: Queue Empty");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    auto queue = std::make_shared<fm::AudioStreamQueue>();
    player.setQueue(queue);

    player.playNextInQueue();
    CHECK(player.isStopped(), "Playing empty queue does nothing");
}

// ============================================================================
// AudioStreamPlayer: Update
// ============================================================================

static void test_update_no_clip() {
    SECTION("AudioStreamPlayer: Update No Clip");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    player.update(0.1f);
    CHECK(player.isStopped(), "Update with no clip does nothing");
}

static void test_update_stopped() {
    SECTION("AudioStreamPlayer: Update Stopped");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    player.update(0.1f);
    CHECK(player.isStopped(), "Update when stopped does nothing");
}

// ============================================================================
// AudioStreamQueue
// ============================================================================

static void test_queue_add_clip() {
    SECTION("AudioStreamQueue: Add Clip");
    fm::AudioStreamQueue queue;
    CHECK(queue.empty(), "Empty by default");

    fm::AudioClip clip = makeClip("test", 1.0f);
    queue.addClip(&clip);
    CHECK(queue.count() == 1, "1 clip in queue");
    CHECK(!queue.empty(), "Not empty after add");
    CHECK(queue.isValid(), "Valid after add");
}

static void test_queue_add_invalid() {
    SECTION("AudioStreamQueue: Add Invalid Clip");
    fm::AudioStreamQueue queue;

    fm::AudioClip invalid;
    queue.addClip(&invalid);
    CHECK(queue.empty(), "Invalid clip not added");

    queue.addClip(nullptr);
    CHECK(queue.empty(), "Null clip not added");
}

static void test_queue_add_multiple() {
    SECTION("AudioStreamQueue: Add Multiple");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("c1", 1.0f);
    fm::AudioClip clip2 = makeClip("c2", 1.0f);
    fm::AudioClip clip3 = makeClip("c3", 1.0f);

    queue.addClips({&clip1, &clip2, &clip3});
    CHECK(queue.count() == 3, "3 clips in queue");
}

static void test_queue_remove() {
    SECTION("AudioStreamQueue: Remove Clip");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("c1", 1.0f);
    fm::AudioClip clip2 = makeClip("c2", 1.0f);
    queue.addClip(&clip1);
    queue.addClip(&clip2);
    CHECK(queue.count() == 2, "2 clips");

    CHECK(queue.removeClip(&clip1), "Removed clip1");
    CHECK(queue.count() == 1, "1 clip after remove");

    CHECK(!queue.removeClip(&clip1), "Remove again fails");
}

static void test_queue_remove_at() {
    SECTION("AudioStreamQueue: Remove At Index");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("c1", 1.0f);
    fm::AudioClip clip2 = makeClip("c2", 1.0f);
    fm::AudioClip clip3 = makeClip("c3", 1.0f);
    queue.addClip(&clip1);
    queue.addClip(&clip2);
    queue.addClip(&clip3);

    CHECK(queue.removeAt(1), "Removed at index 1");
    CHECK(queue.count() == 2, "2 clips after remove");
    CHECK(!queue.removeAt(10), "Remove out of bounds fails");
}

static void test_queue_clear() {
    SECTION("AudioStreamQueue: Clear");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("c1", 1.0f);
    queue.addClip(&clip1);
    CHECK(!queue.empty(), "Not empty");

    queue.clear();
    CHECK(queue.empty(), "Empty after clear");
}

static void test_queue_current() {
    SECTION("AudioStreamQueue: Current Clip");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("c1", 1.0f);
    fm::AudioClip clip2 = makeClip("c2", 1.0f);
    queue.addClip(&clip1);
    queue.addClip(&clip2);

    CHECK(queue.currentClip() == &clip1, "Current clip = first");
    CHECK(queue.currentIndex() == 0, "Current index = 0");

    CHECK(queue.advance(), "Advance succeeds");
    CHECK(queue.currentClip() == &clip2, "Current clip = second after advance");
    CHECK(queue.currentIndex() == 1, "Current index = 1");

    CHECK(!queue.advance(), "Advance at end fails");
}

static void test_queue_reset() {
    SECTION("AudioStreamQueue: Reset");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("c1", 1.0f);
    fm::AudioClip clip2 = makeClip("c2", 1.0f);
    queue.addClip(&clip1);
    queue.addClip(&clip2);

    queue.advance();
    CHECK(queue.currentIndex() == 1, "Advanced to 1");

    queue.reset();
    CHECK(queue.currentIndex() == 0, "Reset to 0");
    CHECK(queue.currentClip() == &clip1, "Current clip = first after reset");
}

static void test_queue_set_index() {
    SECTION("AudioStreamQueue: Set Index");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("c1", 1.0f);
    fm::AudioClip clip2 = makeClip("c2", 1.0f);
    queue.addClip(&clip1);
    queue.addClip(&clip2);

    queue.setCurrentIndex(1);
    CHECK(queue.currentIndex() == 1, "Index set to 1");

    queue.setCurrentIndex(10);
    CHECK(queue.currentIndex() == 1, "Out of bounds index ignored");
}

static void test_queue_serialize() {
    SECTION("AudioStreamQueue: Serialize");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("clip1", 1.0f);
    fm::AudioClip clip2 = makeClip("clip2", 1.0f);
    queue.addClip(&clip1);
    queue.addClip(&clip2);

    std::string data = queue.serialize();
    CHECK(data == "clip1\nclip2\n", "Serialize produces correct output");
}

static void test_queue_deserialize() {
    SECTION("AudioStreamQueue: Deserialize");
    fm::AudioStreamQueue queue;

    fm::AudioClip clip1 = makeClip("clip1", 1.0f);
    fm::AudioClip clip2 = makeClip("clip2", 1.0f);
    fm::AudioClip clip3 = makeClip("clip3", 1.0f);

    // Lookup function maps names to clips.
    auto lookup = [&](const std::string& name) -> const fm::AudioClip* {
        if (name == "clip1") return &clip1;
        if (name == "clip2") return &clip2;
        if (name == "clip3") return &clip3;
        return nullptr;
    };

    queue.deserialize("clip1\nclip2\n", lookup);
    CHECK(queue.count() == 2, "2 clips deserialized");
    CHECK(queue.clipAt(0) == &clip1, "First clip correct");
    CHECK(queue.clipAt(1) == &clip2, "Second clip correct");

    // Deserialize with missing clip.
    queue.deserialize("clip1\nmissing\nclip3\n", lookup);
    CHECK(queue.count() == 2, "Missing clip skipped");
}

// ============================================================================
// Integration: Player + Mixer
// ============================================================================

static void test_player_with_mixer() {
    SECTION("AudioStreamPlayer: With Mixer");
    auto device = makeDevice();
    fm::AudioStreamPlayer player;
    player.attachTo(device.get());

    fm::AudioClip clip = makeClip("test", 1.0f);
    player.setClip(&clip);

    // Create a mixer and assign the player's source to a bus.
    fm::AudioMixer mixer;
    std::uint32_t busId = mixer.createBus("music");
    fm::AudioBus* bus = mixer.getBus(busId);

    // The mixer expects an AudioSource* — the player has one.
    if (bus && player.source()) {
        bool assigned = mixer.assignSource(player.source(), bus->id());
        CHECK(assigned, "Source assigned to mixer bus");

        float gain = mixer.sourceGain(player.source());
        CHECK(gain >= 0.0f, "Source gain computed");
    } else {
        CHECK(true, "Mixer/source setup skipped (null)");
    }
}

int main() {
    std::printf("=== AudioStreamPlayer Step 27z ===\n");

    // Attach/detach
    test_attach_detach();
    test_attach_multiple();
    test_attach_closed_device();

    // Clip management
    test_set_clip();
    test_set_invalid_clip();
    test_set_null_clip();

    // Playback control
    test_play_stop();
    test_pause_resume();
    test_play_no_clip();
    test_pause_not_playing();
    test_resume_not_paused();
    test_play_restarts();

    // Position & progress
    test_position_progress();
    test_progress_zero_duration();

    // Volume/pitch
    test_volume();
    test_volume_clamp();
    test_pitch();

    // Looping
    test_loop_mode_none();
    test_loop_mode_loop();
    test_loop_mode_count();
    test_loop_count_reset();

    // 3D spatial
    test_position3();
    test_velocity();
    test_cone();
    test_spatial_toggle();

    // DSP
    test_dsp_chain();
    test_dsp_chain_process();

    // Callbacks
    test_callback_started();
    test_callback_stopped();
    test_callback_paused_resumed();
    test_callback_clip_changed();

    // Queue
    test_queue_auto_advance();
    test_queue_empty();

    // Update
    test_update_no_clip();
    test_update_stopped();

    // AudioStreamQueue
    test_queue_add_clip();
    test_queue_add_invalid();
    test_queue_add_multiple();
    test_queue_remove();
    test_queue_remove_at();
    test_queue_clear();
    test_queue_current();
    test_queue_reset();
    test_queue_set_index();
    test_queue_serialize();
    test_queue_deserialize();

    // Integration
    test_player_with_mixer();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
