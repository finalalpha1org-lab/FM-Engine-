// ============================================================================
// FM Engine — Animation Event System Tests (Step 31k)
// ----------------------------------------------------------------------------
// Tests for AnimEvent, AnimEventTracker, AnimEventDispatcher,
// AnimationEventPlayer, and AnimEventEmitter.
//
// License: MIT / FM Engine.
// ============================================================================
#include "animation/AnimEvents.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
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

// ============================================================================
// AnimEvent
// ============================================================================
static void test_anim_event_basic() {
    std::printf("-- AnimEvent: Basic --\n");

    fm::AnimEvent ev;
    ev.name = "footstep";
    ev.time = 1.5f;
    ev.boneIndex = 3;
    ev.boneName = "LeftFoot";
    ev.payload = "intensity=0.8";
    ev.parameter = 0.8f;
    ev.flag = true;

    CHECK(ev.name == "footstep");
    CHECK_NEAR(ev.time, 1.5f, 0.001f);
    CHECK(ev.boneIndex == 3);
    CHECK(ev.boneName == "LeftFoot");
    CHECK(ev.payload == "intensity=0.8");
    CHECK_NEAR(ev.parameter, 0.8f, 0.001f);
    CHECK(ev.flag);
    CHECK(!ev.fired);
}

// ============================================================================
// AnimEvent: comparison
// ============================================================================
static void test_anim_event_comparison() {
    std::printf("-- AnimEvent: Comparison --\n");

    fm::AnimEvent a, b;
    a.time = 1.0f;
    b.time = 2.0f;

    CHECK(a < b);
    CHECK(b > a);

    // Equality: same name and time.
    a.name = "test";
    b.name = "test";
    a.time = 1.0f;
    b.time = 1.0f;
    CHECK(a == b);

    // Different name: not equal.
    b.name = "other";
    CHECK(!(a == b));
}

// ============================================================================
// AnimEventTracker: add and sort
// ============================================================================
static void test_tracker_add_sort() {
    std::printf("-- AnimEventTracker: Add & Sort --\n");

    fm::AnimEventTracker tracker;
    tracker.addEvent("e3", 3.0f);
    tracker.addEvent("e1", 1.0f);
    tracker.addEvent("e2", 2.0f);

    CHECK(tracker.count() == 3);

    // Events should be sorted by time.
    CHECK(tracker.eventAt(0).time < tracker.eventAt(1).time);
    CHECK(tracker.eventAt(1).time < tracker.eventAt(2).time);
    CHECK(tracker.eventAt(0).name == "e1");
    CHECK(tracker.eventAt(1).name == "e2");
    CHECK(tracker.eventAt(2).name == "e3");
}

// ============================================================================
// AnimEventTracker: queries
// ============================================================================
static void test_tracker_queries() {
    std::printf("-- AnimEventTracker: Queries --\n");

    fm::AnimEventTracker tracker;
    tracker.addEvent("a", 0.5f);
    tracker.addEvent("b", 1.0f);
    tracker.addEvent("c", 1.5f);
    tracker.addEvent("d", 2.0f);

    // firstEventAtOrAfter(1.0) should return "b".
    const auto* ev = tracker.firstEventAtOrAfter(1.0f);
    CHECK(ev != nullptr);
    if (ev) CHECK(ev->name == "b");

    // firstEventAtOrAfter(3.0) should return nullptr.
    ev = tracker.firstEventAtOrAfter(3.0f);
    CHECK(ev == nullptr);

    // lastEventAtOrBefore(1.5) should return "c".
    ev = tracker.lastEventAtOrBefore(1.5f);
    CHECK(ev != nullptr);
    if (ev) CHECK(ev->name == "c");

    // lastEventAtOrBefore(-1.0) should return nullptr.
    ev = tracker.lastEventAtOrBefore(-1.0f);
    CHECK(ev == nullptr);

    // eventsInRange(1.0, 2.0) should return b, c, d.
    auto inRange = tracker.eventsInRange(1.0f, 2.0f);
    CHECK(inRange.size() == 3);

    // eventsInRange(0.6, 1.4) should return b only.
    inRange = tracker.eventsInRange(0.6f, 1.4f);
    CHECK(inRange.size() == 1);

    // findByName("c") should return "c".
    ev = tracker.findByName("c");
    CHECK(ev != nullptr);
    if (ev) CHECK(ev->name == "c");

    // findByName("nonexistent") should return nullptr.
    ev = tracker.findByName("nonexistent");
    CHECK(ev == nullptr);
}

// ============================================================================
// AnimEventTracker: remove and clear
// ============================================================================
static void test_tracker_remove_clear() {
    std::printf("-- AnimEventTracker: Remove & Clear --\n");

    fm::AnimEventTracker tracker;
    tracker.addEvent("a", 0.5f);
    tracker.addEvent("b", 1.0f);
    tracker.addEvent("a2", 1.5f);

    CHECK(tracker.count() == 3);

    // Remove events by name.
    tracker.removeEventsByName("a");
    CHECK(tracker.count() == 2);
    CHECK(tracker.findByName("a") == nullptr);

    // Clear all.
    tracker.clear();
    CHECK(tracker.empty());
    CHECK(tracker.count() == 0);
}

// ============================================================================
// AnimEventDispatcher
// ============================================================================
static void test_dispatcher() {
    std::printf("-- AnimEventDispatcher --\n");

    fm::AnimEventDispatcher dispatcher;

    // No handler registered yet.
    fm::AnimEvent ev;
    ev.name = "test";
    CHECK(!dispatcher.dispatch(ev));

    // Register a handler.
    int callCount = 0;
    float receivedTime = 0.0f;
    dispatcher.registerHandler("test", [&](const fm::AnimEvent& e) {
        callCount++;
        receivedTime = e.time;
        return true;
    });

    CHECK(dispatcher.hasHandler("test"));
    CHECK(dispatcher.handlerCount() == 1);

    // Dispatch should call the handler.
    ev.time = 2.5f;
    CHECK(dispatcher.dispatch(ev));
    CHECK(callCount == 1);
    CHECK_NEAR(receivedTime, 2.5f, 0.001f);

    // Dispatch with no name match.
    fm::AnimEvent ev2;
    ev2.name = "other";
    CHECK(!dispatcher.dispatch(ev2));

    // Unregister.
    dispatcher.unregisterHandler("test");
    CHECK(!dispatcher.hasHandler("test"));
    CHECK(dispatcher.handlerCount() == 0);
}

// ============================================================================
// AnimEventDispatcher: multiple handlers
// ============================================================================
static void test_dispatcher_multiple() {
    std::printf("-- AnimEventDispatcher: Multiple Handlers --\n");

    fm::AnimEventDispatcher dispatcher;

    std::vector<std::string> called;
    dispatcher.registerHandler("event_a", [&](const fm::AnimEvent&) { called.push_back("a"); return true; });
    dispatcher.registerHandler("event_b", [&](const fm::AnimEvent&) { called.push_back("b"); return true; });

    CHECK(dispatcher.handlerCount() == 2);

    dispatcher.dispatch("event_a", 1.0f);
    dispatcher.dispatch("event_b", 2.0f);

    CHECK(called.size() == 2);
    CHECK(called[0] == "a");
    CHECK(called[1] == "b");
}

// ============================================================================
// AnimationEventPlayer: basic event firing
// ============================================================================
static void test_player_basic_firing() {
    std::printf("-- AnimationEventPlayer: Basic Firing --\n");

    fm::AnimEventTracker tracker;
    fm::AnimEventDispatcher dispatcher;
    fm::AnimationEventPlayer player;

    player.tracker = &tracker;
    player.dispatcher = &dispatcher;
    player.attachClip(&tracker, 5.0f);

    // Add events at 1.0 and 3.0.
    tracker.addEvent("e1", 1.0f);
    tracker.addEvent("e2", 3.0f);

    // Register handlers.
    int fired1 = 0, fired2 = 0;
    dispatcher.registerHandler("e1", [&](const fm::AnimEvent&) { fired1++; return true; });
    dispatcher.registerHandler("e2", [&](const fm::AnimEvent&) { fired2++; return true; });

    // Play and advance time.
    player.play();
    player.update(0.5f);  // t=0.5 — no events
    CHECK(fired1 == 0);
    CHECK(fired2 == 0);

    player.update(0.6f);  // t=1.1 — e1 fires
    CHECK(fired1 == 1);
    CHECK(fired2 == 0);

    player.update(1.5f);  // t=2.6 — no new events
    CHECK(fired1 == 1);
    CHECK(fired2 == 0);

    player.update(0.5f);  // t=3.1 — e2 fires
    CHECK(fired1 == 1);
    CHECK(fired2 == 1);
}

// ============================================================================
// AnimationEventPlayer: no re-fire
// ============================================================================
static void test_player_no_refire() {
    std::printf("-- AnimationEventPlayer: No Re-Fire --\n");

    fm::AnimEventTracker tracker;
    fm::AnimEventDispatcher dispatcher;
    fm::AnimationEventPlayer player;

    player.tracker = &tracker;
    player.dispatcher = &dispatcher;
    player.attachClip(&tracker, 5.0f);
    player.loopMode = fm::AnimationEventPlayer::LoopMode::Loop;
    player.fireOnLoop = false;

    tracker.addEvent("e1", 1.0f);

    int fired = 0;
    dispatcher.registerHandler("e1", [&](const fm::AnimEvent&) { fired++; return true; });

    // First loop.
    player.play();
    player.update(2.0f);  // t=2.0 — e1 fires
    CHECK(fired == 1);

    // Second loop — should not fire again.
    player.update(4.0f);  // loops past 5.0, t=1.0
    CHECK(fired == 1);
}

// ============================================================================
// AnimationEventPlayer: re-fire on loop
// ============================================================================
static void test_player_refire_on_loop() {
    std::printf("-- AnimationEventPlayer: Re-Fire on Loop --\n");

    fm::AnimEventTracker tracker;
    fm::AnimEventDispatcher dispatcher;
    fm::AnimationEventPlayer player;

    player.tracker = &tracker;
    player.dispatcher = &dispatcher;
    player.attachClip(&tracker, 3.0f);
    player.loopMode = fm::AnimationEventPlayer::LoopMode::Loop;
    player.fireOnLoop = true;

    tracker.addEvent("e1", 1.0f);

    int fired = 0;
    dispatcher.registerHandler("e1", [&](const fm::AnimEvent&) { fired++; return true; });

    // First loop.
    player.play();
    player.update(2.0f);  // t=2.0 — e1 fires
    CHECK(fired == 1);

    // Second loop — should fire again.
    player.update(3.0f);  // loops past 3.0, t=2.0 — e1 fires again
    CHECK(fired == 2);
}

// ============================================================================
// AnimationEventPlayer: seek
// ============================================================================
static void test_player_seek() {
    std::printf("-- AnimationEventPlayer: Seek --\n");

    fm::AnimEventTracker tracker;
    fm::AnimEventDispatcher dispatcher;
    fm::AnimationEventPlayer player;

    player.tracker = &tracker;
    player.dispatcher = &dispatcher;
    player.attachClip(&tracker, 5.0f);

    tracker.addEvent("e1", 1.0f);
    tracker.addEvent("e2", 2.0f);
    tracker.addEvent("e3", 3.0f);

    int fired = 0;
    dispatcher.registerHandler("e1", [&](const fm::AnimEvent&) { fired++; return true; });
    dispatcher.registerHandler("e2", [&](const fm::AnimEvent&) { fired++; return true; });
    dispatcher.registerHandler("e3", [&](const fm::AnimEvent&) { fired++; return true; });

    // Seek past all events.
    player.setTime(4.0f);
    CHECK(fired == 3);

    // Seek back to 0.
    fired = 0;
    player.setTime(0.0f);
    // Events between 0 and 0 — none fire.
    CHECK(fired == 0);

    // Advance to 1.5 — e1 should fire.
    player.play();
    player.update(1.5f);
    CHECK(fired == 1);
}

// ============================================================================
// AnimationEventPlayer: stop and reset
// ============================================================================
static void test_player_stop_reset() {
    std::printf("-- AnimationEventPlayer: Stop & Reset --\n");

    fm::AnimEventTracker tracker;
    fm::AnimEventDispatcher dispatcher;
    fm::AnimationEventPlayer player;

    player.tracker = &tracker;
    player.dispatcher = &dispatcher;
    player.attachClip(&tracker, 5.0f);

    tracker.addEvent("e1", 1.0f);

    int fired = 0;
    dispatcher.registerHandler("e1", [&](const fm::AnimEvent&) { fired++; return true; });

    player.play();
    player.update(2.0f);
    CHECK(fired == 1);

    // Stop should reset.
    player.stop();
    CHECK_NEAR(player.currentTime, 0.0f, 0.001f);
    CHECK(!player.playing);

    // After stop, all events should have fired=false.
    CHECK(!tracker.eventAt(0).fired);

    // Re-play should fire again.
    player.play();
    player.update(2.0f);
    CHECK(fired == 2);
}

// ============================================================================
// AnimationEventPlayer: disabled
// ============================================================================
static void test_player_disabled() {
    std::printf("-- AnimationEventPlayer: Disabled --\n");

    fm::AnimEventTracker tracker;
    fm::AnimEventDispatcher dispatcher;
    fm::AnimationEventPlayer player;

    player.tracker = &tracker;
    player.dispatcher = &dispatcher;
    player.attachClip(&tracker, 5.0f);
    player.eventsEnabled = false;

    tracker.addEvent("e1", 1.0f);

    int fired = 0;
    dispatcher.registerHandler("e1", [&](const fm::AnimEvent&) { fired++; return true; });

    player.play();
    player.update(3.0f);
    CHECK(fired == 0);
}

// ============================================================================
// AnimationEventPlayer: manual fire
// ============================================================================
static void test_player_manual_fire() {
    std::printf("-- AnimationEventPlayer: Manual Fire --\n");

    fm::AnimEventTracker tracker;
    fm::AnimEventDispatcher dispatcher;
    fm::AnimationEventPlayer player;

    player.tracker = &tracker;
    player.dispatcher = &dispatcher;
    player.attachClip(&tracker, 5.0f);

    tracker.addEvent("e1", 1.0f);
    tracker.addEvent("e2", 2.0f);

    int fired1 = 0, fired2 = 0;
    dispatcher.registerHandler("e1", [&](const fm::AnimEvent&) { fired1++; return true; });
    dispatcher.registerHandler("e2", [&](const fm::AnimEvent&) { fired2++; return true; });

    // Manually fire e1.
    player.fireEvent("e1");
    CHECK(fired1 == 1);
    CHECK(fired2 == 0);

    // Manually fire all.
    player.fireAllEvents();
    CHECK(fired1 == 2);
    CHECK(fired2 == 1);
}

// ============================================================================
// AnimEventEmitter: high-level API
// ============================================================================
static void test_emitter_basic() {
    std::printf("-- AnimEventEmitter: Basic --\n");

    fm::AnimEventEmitter emitter;

    // Create a clip.
    fm::AnimationClip clip;
    clip.name = "test_anim";
    clip.duration = 5.0f;

    emitter.attachClip(clip);
    CHECK(emitter.eventCount() == 0);

    // Add events.
    emitter.addEvent("footstep", 1.0f, 0, "LeftFoot");
    emitter.addEvent("footstep", 3.0f, 1, "RightFoot");
    emitter.addEvent("land", 2.5f);

    CHECK(emitter.eventCount() == 3);

    // Register handlers.
    int steps = 0, lands = 0;
    emitter.on("footstep", [&](const fm::AnimEvent& e) {
        steps++;
        return true;
    });
    emitter.on("land", [&](const fm::AnimEvent& e) {
        lands++;
        return true;
    });

    // Play and advance.
    emitter.play();
    emitter.update(0.5f);
    CHECK(steps == 0);

    emitter.update(0.6f);  // t=1.1 — footstep fires
    CHECK(steps == 1);

    emitter.update(1.4f);  // t=2.5 — land fires
    CHECK(lands == 1);

    emitter.update(0.5f);  // t=3.0 — footstep fires
    CHECK(steps == 2);
}

// ============================================================================
// AnimEventEmitter: payload and parameters
// ============================================================================
static void test_emitter_payload() {
    std::printf("-- AnimEventEmitter: Payload & Parameters --\n");

    fm::AnimEventEmitter emitter;
    fm::AnimationClip clip;
    clip.duration = 5.0f;
    emitter.attachClip(clip);

    float receivedParam = 0.0f;
    bool receivedFlag = false;
    std::string receivedPayload;

    emitter.addEvent("impact", 2.0f, 0, "", "explosion", 0.75f, true);

    emitter.on("impact", [&](const fm::AnimEvent& e) {
        receivedParam = e.parameter;
        receivedFlag = e.flag;
        receivedPayload = e.payload;
        return true;
    });

    emitter.play();
    emitter.update(2.5f);

    CHECK_NEAR(receivedParam, 0.75f, 0.001f);
    CHECK(receivedFlag);
    CHECK(receivedPayload == "explosion");
}

// ============================================================================
// AnimEventEmitter: loop mode
// ============================================================================
static void test_emitter_loop() {
    std::printf("-- AnimEventEmitter: Loop --\n");

    fm::AnimEventEmitter emitter;
    fm::AnimationClip clip;
    clip.duration = 2.0f;
    emitter.attachClip(clip);

    emitter.player.loopMode = fm::AnimationEventPlayer::LoopMode::Loop;
    emitter.player.fireOnLoop = true;

    emitter.addEvent("loop_evt", 1.0f);

    int fired = 0;
    emitter.on("loop_evt", [&](const fm::AnimEvent&) { fired++; return true; });

    emitter.play();

    // First loop.
    emitter.update(1.5f);
    CHECK(fired == 1);

    // Loop around.
    emitter.update(2.0f);
    CHECK(fired == 2);
}

// ============================================================================
// AnimEventEmitter: clear
// ============================================================================
static void test_emitter_clear() {
    std::printf("-- AnimEventEmitter: Clear --\n");

    fm::AnimEventEmitter emitter;
    fm::AnimationClip clip;
    clip.duration = 5.0f;
    emitter.attachClip(clip);

    emitter.addEvent("e1", 1.0f);
    emitter.on("e1", [](const fm::AnimEvent&) { return true; });

    CHECK(emitter.eventCount() == 1);
    CHECK(emitter.dispatcher.handlerCount() == 1);

    emitter.clear();

    CHECK(emitter.eventCount() == 0);
    CHECK(emitter.dispatcher.handlerCount() == 0);
    CHECK(!emitter.isPlaying());
}

// ============================================================================
// AnimEventEmitter: speed
// ============================================================================
static void test_emitter_speed() {
    std::printf("-- AnimEventEmitter: Speed --\n");

    fm::AnimEventEmitter emitter;
    fm::AnimationClip clip;
    clip.duration = 10.0f;
    emitter.attachClip(clip);

    emitter.addEvent("e1", 2.0f);

    int fired = 0;
    emitter.on("e1", [&](const fm::AnimEvent&) { fired++; return true; });

    emitter.player.speed = 2.0f;
    emitter.play();

    // At speed 2x, 1 second of real time = 2 seconds of clip time.
    emitter.update(1.0f);  // clip time = 2.0 — e1 fires
    CHECK(fired == 1);
}

// ============================================================================
// Integration: multi-event sequence
// ============================================================================
static void test_integration_sequence() {
    std::printf("-- Integration: Multi-Event Sequence --\n");

    fm::AnimEventEmitter emitter;
    fm::AnimationClip clip;
    clip.name = "attack_anim";
    clip.duration = 4.0f;
    emitter.attachClip(clip);

    // Simulate an attack animation: draw, strike, retract.
    emitter.addEvent("draw", 0.3f, 0, "RightHand");
    emitter.addEvent("strike", 1.0f, 0, "RightHand");
    emitter.addEvent("impact", 1.1f, 1, "LeftHand");
    emitter.addEvent("retract", 2.0f, 0, "RightHand");

    std::vector<std::string> order;
    emitter.on("draw", [&](const fm::AnimEvent&) { order.push_back("draw"); return true; });
    emitter.on("strike", [&](const fm::AnimEvent&) { order.push_back("strike"); return true; });
    emitter.on("impact", [&](const fm::AnimEvent&) { order.push_back("impact"); return true; });
    emitter.on("retract", [&](const fm::AnimEvent&) { order.push_back("retract"); return true; });

    emitter.play();
    emitter.update(0.4f);
    CHECK(order.size() == 1);
    CHECK(order[0] == "draw");

    emitter.update(0.7f);
    CHECK(order.size() == 3);
    CHECK(order[1] == "strike");
    CHECK(order[2] == "impact");

    emitter.update(1.5f);
    CHECK(order.size() == 4);
    CHECK(order[3] == "retract");
}

int main() {
    std::printf("=== Animation Event System Tests (Step 31k) ===\n\n");

    test_anim_event_basic();
    test_anim_event_comparison();
    test_tracker_add_sort();
    test_tracker_queries();
    test_tracker_remove_clear();
    test_dispatcher();
    test_dispatcher_multiple();
    test_player_basic_firing();
    test_player_no_refire();
    test_player_refire_on_loop();
    test_player_seek();
    test_player_stop_reset();
    test_player_disabled();
    test_player_manual_fire();
    test_emitter_basic();
    test_emitter_payload();
    test_emitter_loop();
    test_emitter_clear();
    test_emitter_speed();
    test_integration_sequence();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
