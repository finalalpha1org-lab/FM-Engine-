// ============================================================================
// FM Engine — Audio Music & Mixer System Tests (Step 31x)
// ----------------------------------------------------------------------------
// Tests for MusicTrack, MusicState, MusicTransition, AudioFade,
// and MusicSystem.
//
// License: MIT / FM Engine.
// ============================================================================
#include "audio/MusicSystem.h"

#include <cmath>
#include <cstdio>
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

using fm::MusicSystem;
using fm::MusicTrack;
using fm::MusicState;
using fm::MusicTransition;
using fm::AudioFade;
using fm::AudioClip;

// Helper: creates a fake AudioClip with a given duration.
static std::shared_ptr<AudioClip> makeClip(float durationSec) {
    auto clip = std::make_shared<AudioClip>();
    // AudioClip has a duration() method — we can't easily set it
    // without internals. Use a clip with a known number of samples.
    // AudioClip stores samples as float PCM.
    int sampleRate = 44100;
    int numSamples = static_cast<int>(durationSec * sampleRate);
    // We can't directly set the duration, but the clip's duration
    // is derived from its sample count.
    // Since we can't easily construct a full AudioClip in a test,
    // we'll use the existing clip and check the system logic with
    // duration = 0 (which means no position updates).
    return clip;
}

// ============================================================================
// AudioFade tests
// ============================================================================
static void test_audio_fade() {
    std::printf("-- AudioFade --\n");

    AudioFade fade;
    CHECK(!fade.active);

    // Fade in.
    fade.start(0.0f, 1.0f, 1.0f, AudioFade::Direction::In);
    CHECK(fade.active);
    CHECK(!fade.completed);
    CHECK_NEAR(fade.currentVolume, 0.0f, 0.001f);

    fade.update(0.5f);
    CHECK_NEAR(fade.currentVolume, 0.5f, 0.01f);

    bool done = fade.update(0.5f);
    CHECK(done);
    CHECK(!fade.active);
    CHECK(fade.completed);
    CHECK_NEAR(fade.currentVolume, 1.0f, 0.001f);

    // Fade out.
    fade.start(1.0f, 0.0f, 2.0f, AudioFade::Direction::Out);
    CHECK(fade.active);
    fade.update(1.0f);
    CHECK_NEAR(fade.currentVolume, 0.5f, 0.01f);
    done = fade.update(1.0f);
    CHECK(done);
    CHECK_NEAR(fade.currentVolume, 0.0f, 0.001f);
}

// ============================================================================
// MusicTransition tests
// ============================================================================
static void test_music_transition() {
    std::printf("-- MusicTransition --\n");

    MusicTransition trans;
    CHECK(!trans.active);

    trans.start("trackA", "trackB", 2.0f);
    CHECK(trans.active);
    CHECK_NEAR(trans.getFactor(), 0.0f, 0.001f);
    CHECK_NEAR(trans.getEasedFactor(), 0.0f, 0.01f);

    trans.update(1.0f);
    CHECK_NEAR(trans.getFactor(), 0.5f, 0.001f);
    CHECK_NEAR(trans.getEasedFactor(), 0.5f, 0.01f);

    bool done = trans.update(1.0f);
    CHECK(done);
    CHECK(!trans.active);
    CHECK(trans.completed);
    CHECK_NEAR(trans.getFactor(), 1.0f, 0.001f);
}

// ============================================================================
// MusicSystem: add tracks and states
// ============================================================================
static void test_music_system_add() {
    std::printf("-- MusicSystem: Add --\n");

    MusicSystem sys;

    // Create a minimal clip.
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track;
    track.id = "menu";
    track.name = "Main Menu Theme";
    track.clip = clip;
    track.volume = 0.7f;
    track.loop = true;
    track.category = "menu";
    track.priority = 1;

    CHECK(sys.addTrack(track));
    CHECK(sys.getTrack("menu") != nullptr);
    CHECK(sys.getTrack("menu")->name == "Main Menu Theme");

    // Add a state.
    MusicState state("menu", "Main Menu", "menu", 1, 1.5f);
    CHECK(sys.addState(state));
    CHECK(sys.getState("menu") != nullptr);
    CHECK(sys.getState("menu")->trackId == "menu");

    // Non-existent track/state.
    CHECK(sys.getTrack("nonexistent") == nullptr);
    CHECK(sys.getState("nonexistent") == nullptr);
}

// ============================================================================
// MusicSystem: play and stop
// ============================================================================
static void test_music_system_play_stop() {
    std::printf("-- MusicSystem: Play/Stop --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track;
    track.id = "battle";
    track.name = "Battle Theme";
    track.clip = clip;
    track.volume = 0.9f;
    track.loop = true;
    track.fadeInTime = 0.0f;
    track.fadeOutTime = 0.0f;
    sys.addTrack(track);

    // Play track.
    sys.playTrack("battle");
    CHECK(sys.isTrackPlaying("battle"));
    CHECK(sys.getCurrentTrack() != nullptr);
    CHECK(sys.getCurrentTrack()->id == "battle");

    // Stop track.
    sys.stopTrack(0.0f);
    CHECK(!sys.isTrackPlaying("battle"));

    // Stop non-existent track.
    sys.stopTrack(0.0f);  // should not crash
}

// ============================================================================
// MusicSystem: state switching
// ============================================================================
static void test_music_system_state_switch() {
    std::printf("-- MusicSystem: State Switch --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    // Add tracks.
    MusicTrack menuTrack;
    menuTrack.id = "menu";
    menuTrack.name = "Menu";
    menuTrack.clip = clip;
    menuTrack.volume = 0.7f;
    menuTrack.loop = true;
    menuTrack.fadeInTime = 0.0f;
    menuTrack.fadeOutTime = 0.0f;
    sys.addTrack(menuTrack);

    MusicTrack battleTrack;
    battleTrack.id = "battle";
    battleTrack.name = "Battle";
    battleTrack.clip = clip;
    battleTrack.volume = 0.9f;
    battleTrack.loop = true;
    battleTrack.fadeInTime = 0.0f;
    battleTrack.fadeOutTime = 0.0f;
    sys.addTrack(battleTrack);

    // Add states.
    MusicState menuState("menu", "Menu", "menu", 1, 1.0f);
    MusicState battleState("battle", "Battle", "battle", 2, 1.0f);
    sys.addState(menuState);
    sys.addState(battleState);

    // Switch to menu.
    CHECK(sys.switchToState("menu"));
    CHECK(sys.currentState == "menu");
    CHECK(sys.isTransitioning());

    // Update to complete transition.
    sys.update(1.0f);
    CHECK(!sys.isTransitioning());
    CHECK(sys.isTrackPlaying("menu"));

    // Switch to battle.
    CHECK(sys.switchToState("battle"));
    CHECK(sys.currentState == "battle");
    sys.update(1.0f);
    CHECK(!sys.isTransitioning());
    CHECK(sys.isTrackPlaying("battle"));
    CHECK(!sys.isTrackPlaying("menu"));
}

// ============================================================================
// MusicSystem: priority interruption
// ============================================================================
static void test_music_system_priority() {
    std::printf("-- MusicSystem: Priority --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack menuTrack;
    menuTrack.id = "menu";
    menuTrack.clip = clip;
    menuTrack.volume = 0.7f;
    menuTrack.loop = true;
    menuTrack.fadeInTime = 0.0f;
    menuTrack.fadeOutTime = 0.0f;
    sys.addTrack(menuTrack);

    MusicTrack battleTrack;
    battleTrack.id = "battle";
    battleTrack.clip = clip;
    battleTrack.volume = 0.9f;
    battleTrack.loop = true;
    battleTrack.fadeInTime = 0.0f;
    battleTrack.fadeOutTime = 0.0f;
    sys.addTrack(battleTrack);

    MusicTrack victoryTrack;
    victoryTrack.id = "victory";
    victoryTrack.clip = clip;
    victoryTrack.volume = 0.8f;
    victoryTrack.loop = true;
    victoryTrack.fadeInTime = 0.0f;
    victoryTrack.fadeOutTime = 0.0f;
    sys.addTrack(victoryTrack);

    // Menu has priority 1, battle priority 3, victory priority 5.
    MusicState menuState("menu", "Menu", "menu", 1, 1.0f);
    MusicState battleState("battle", "Battle", "battle", 3, 1.0f);
    MusicState victoryState("victory", "Victory", "victory", 5, 1.0f);
    sys.addState(menuState);
    sys.addState(battleState);
    sys.addState(victoryState);

    // Switch to menu.
    sys.switchToState("menu");
    sys.update(1.0f);
    CHECK(sys.currentState == "menu");

    // Try to switch to battle (higher priority) — should work.
    CHECK(sys.switchToState("battle"));
    sys.update(1.0f);
    CHECK(sys.currentState == "battle");

    // Try to switch to menu (lower priority than battle) — should fail.
    CHECK(!sys.switchToState("menu"));
    CHECK(sys.currentState == "battle");

    // Victory (highest priority) — should interrupt battle.
    CHECK(sys.switchToState("victory"));
    sys.update(1.0f);
    CHECK(sys.currentState == "victory");
}

// ============================================================================
// MusicSystem: ducking
// ============================================================================
static void test_music_system_ducking() {
    std::printf("-- MusicSystem: Ducking --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track;
    track.id = "exploration";
    track.clip = clip;
    track.volume = 0.8f;
    track.loop = true;
    track.fadeInTime = 0.0f;
    track.fadeOutTime = 0.0f;
    sys.addTrack(track);

    sys.playTrack("exploration");
    CHECK_NEAR(sys.getEffectiveVolume(), 0.8f, 0.001f);

    // Duck.
    sys.duck();
    CHECK(sys.isDucked);
    sys.update(0.5f);  // complete duck transition
    CHECK_NEAR(sys.getEffectiveVolume(), 0.8f * 0.3f, 0.01f);

    // Unduck.
    sys.unduck();
    CHECK(!sys.isDucked);
    sys.update(0.5f);  // complete unduck transition
    CHECK_NEAR(sys.getEffectiveVolume(), 0.8f, 0.01f);
}

// ============================================================================
// MusicSystem: fade in/out
// ============================================================================
static void test_music_system_fade() {
    std::printf("-- MusicSystem: Fade In/Out --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track;
    track.id = "theme";
    track.clip = clip;
    track.volume = 0.8f;
    track.loop = true;
    track.fadeInTime = 2.0f;
    track.fadeOutTime = 1.0f;
    sys.addTrack(track);

    // Play with fade-in.
    sys.playTrack("theme");
    CHECK_NEAR(sys.getEffectiveVolume(), 0.0f, 0.001f);  // fade starts at 0

    // After 1s of fade-in (2s total), volume should be ~0.4.
    sys.update(1.0f);
    CHECK_NEAR(sys.getEffectiveVolume(), 0.8f * 0.5f, 0.01f);

    // After 2s, fade-in complete.
    sys.update(1.0f);
    CHECK_NEAR(sys.getEffectiveVolume(), 0.8f, 0.001f);

    // Stop with fade-out.
    sys.stopTrack(1.0f);
    sys.update(0.5f);
    CHECK_NEAR(sys.getEffectiveVolume(), 0.8f * 0.5f, 0.01f);

    sys.update(0.5f);
    CHECK_NEAR(sys.getEffectiveVolume(), 0.0f, 0.001f);
}

// ============================================================================
// MusicSystem: callbacks
// ============================================================================
static void test_music_system_callbacks() {
    std::printf("-- MusicSystem: Callbacks --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track;
    track.id = "track1";
    track.clip = clip;
    track.volume = 0.8f;
    track.loop = true;
    track.fadeInTime = 0.0f;
    track.fadeOutTime = 0.0f;
    sys.addTrack(track);

    MusicState state("state1", "State 1", "track1", 1, 0.0f);
    sys.addState(state);

    std::string startedTrack, stoppedTrack;
    std::string fromState, toState;
    sys.onTrackStarted = [&](const std::string& id) { startedTrack = id; };
    sys.onTrackStopped = [&](const std::string& id) { stoppedTrack = id; };
    sys.onStateChanged = [&](const std::string& from, const std::string& to) {
        fromState = from;
        toState = to;
    };

    sys.switchToState("state1");
    CHECK(toState == "state1");

    sys.update(0.01f);  // complete the 0-time transition
    CHECK(startedTrack == "track1");

    sys.stopTrack(0.0f);
    CHECK(stoppedTrack == "track1");
}

// ============================================================================
// MusicSystem: transition progress
// ============================================================================
static void test_music_system_transition_progress() {
    std::printf("-- MusicSystem: Transition Progress --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track1;
    track1.id = "track1";
    track1.clip = clip;
    track1.volume = 0.5f;
    track1.loop = true;
    track1.fadeInTime = 0.0f;
    track1.fadeOutTime = 0.0f;
    sys.addTrack(track1);

    MusicTrack track2;
    track2.id = "track2";
    track2.clip = clip;
    track2.volume = 0.5f;
    track2.loop = true;
    track2.fadeInTime = 0.0f;
    track2.fadeOutTime = 0.0f;
    sys.addTrack(track2);

    MusicState state1("state1", "State 1", "track1", 1, 4.0f);
    MusicState state2("state2", "State 2", "track2", 1, 4.0f);
    sys.addState(state1);
    sys.addState(state2);

    sys.switchToState("state1");
    sys.update(1.0f);  // complete transition to state1

    // Transition to state2.
    sys.switchToState("state2");
    CHECK(sys.isTransitioning());
    CHECK_NEAR(sys.getTransitionProgress(), 0.0f, 0.01f);

    sys.update(2.0f);
    CHECK_NEAR(sys.getTransitionProgress(), 0.5f, 0.01f);

    sys.update(2.0f);
    CHECK(!sys.isTransitioning());
    CHECK_NEAR(sys.getTransitionProgress(), 1.0f, 0.001f);
}

// ============================================================================
// MusicSystem: clear
// ============================================================================
static void test_music_system_clear() {
    std::printf("-- MusicSystem: Clear --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track;
    track.id = "track1";
    track.clip = clip;
    track.volume = 0.8f;
    track.loop = true;
    track.fadeInTime = 0.0f;
    track.fadeOutTime = 0.0f;
    sys.addTrack(track);

    MusicState state("state1", "State 1", "track1", 1, 1.0f);
    sys.addState(state);

    sys.switchToState("state1");
    sys.update(1.0f);

    sys.clear();
    CHECK(sys.tracks.empty());
    CHECK(sys.states.empty());
    CHECK(sys.currentState.empty());
    CHECK(sys.currentTrackId.empty());
    CHECK(!sys.isDucked);
}

// ============================================================================
// MusicSystem: same track no transition
// ============================================================================
static void test_music_system_same_track() {
    std::printf("-- MusicSystem: Same Track --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    MusicTrack track;
    track.id = "track1";
    track.clip = clip;
    track.volume = 0.8f;
    track.loop = true;
    track.fadeInTime = 0.0f;
    track.fadeOutTime = 0.0f;
    sys.addTrack(track);

    MusicState state1("state1", "State 1", "track1", 1, 2.0f);
    MusicState state2("state2", "State 2", "track1", 1, 2.0f);
    sys.addState(state1);
    sys.addState(state2);

    sys.switchToState("state1");
    sys.update(2.0f);
    CHECK(sys.isTrackPlaying("track1"));

    // Switch to state2 which has the same track — no transition.
    sys.switchToState("state2");
    CHECK(!sys.isTransitioning());
    CHECK(sys.isTrackPlaying("track1"));
    CHECK(sys.currentState == "state2");
}

// ============================================================================
// MusicSystem: integration scenario
// ============================================================================
static void test_integration_scenario() {
    std::printf("-- Integration: Music Scenario --\n");

    MusicSystem sys;
    auto clip = std::make_shared<AudioClip>();

    // Add tracks for different gameplay states.
    MusicTrack menuTrack;
    menuTrack.id = "menu";
    menuTrack.clip = clip;
    menuTrack.volume = 0.7f;
    menuTrack.loop = true;
    menuTrack.fadeInTime = 0.0f;
    menuTrack.fadeOutTime = 0.0f;
    sys.addTrack(menuTrack);

    MusicTrack battleTrack;
    battleTrack.id = "battle";
    battleTrack.clip = clip;
    battleTrack.volume = 0.9f;
    battleTrack.loop = true;
    battleTrack.fadeInTime = 0.0f;
    battleTrack.fadeOutTime = 0.0f;
    sys.addTrack(battleTrack);

    MusicTrack victoryTrack;
    victoryTrack.id = "victory";
    victoryTrack.clip = clip;
    victoryTrack.volume = 0.8f;
    victoryTrack.loop = true;
    victoryTrack.fadeInTime = 0.0f;
    victoryTrack.fadeOutTime = 0.0f;
    sys.addTrack(victoryTrack);

    // Add states.
    MusicState menuState("menu", "Main Menu", "menu", 1, 1.0f);
    MusicState battleState("battle", "Battle", "battle", 3, 2.0f);
    MusicState victoryState("victory", "Victory", "victory", 5, 1.5f);
    sys.addState(menuState);
    sys.addState(battleState);
    sys.addState(victoryState);

    // 1. Menu → menu music.
    sys.switchToState("menu");
    sys.update(1.0f);
    CHECK(sys.isTrackPlaying("menu"));
    CHECK(sys.currentState == "menu");

    // 2. Menu → battle (higher priority, interrupts).
    sys.switchToState("battle");
    CHECK(sys.isTransitioning());
    CHECK_NEAR(sys.getTransitionProgress(), 0.0f, 0.01f);
    sys.update(2.0f);
    CHECK(!sys.isTransitioning());
    CHECK(sys.isTrackPlaying("battle"));
    CHECK(!sys.isTrackPlaying("menu"));

    // 3. During battle, duck for dialogue.
    sys.duck();
    sys.update(0.5f);
    CHECK_NEAR(sys.getEffectiveVolume(), 0.9f * 0.3f, 0.01f);
    sys.unduck();
    sys.update(0.5f);
    CHECK_NEAR(sys.getEffectiveVolume(), 0.9f, 0.01f);

    // 4. Battle → victory (highest priority, interrupts).
    sys.switchToState("victory");
    sys.update(1.5f);
    CHECK(sys.isTrackPlaying("victory"));
    CHECK(!sys.isTrackPlaying("battle"));

    // 5. Victory → menu (lower priority than victory? No, menu is
    //    priority 1, victory is 5. So menu cannot interrupt victory.)
    CHECK(!sys.switchToState("menu"));
    CHECK(sys.currentState == "victory");
}

int main() {
    std::printf("=== Audio Music & Mixer System Tests (Step 31x) ===\n\n");

    test_audio_fade();
    test_music_transition();

    test_music_system_add();
    test_music_system_play_stop();
    test_music_system_state_switch();
    test_music_system_priority();
    test_music_system_ducking();
    test_music_system_fade();
    test_music_system_callbacks();
    test_music_system_transition_progress();
    test_music_system_clear();
    test_music_system_same_track();

    test_integration_scenario();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
