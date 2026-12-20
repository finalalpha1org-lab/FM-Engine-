// ============================================================================
// FM Engine — Step 28j: Input Event System & Recording/Replay
// Test: input_event_test.cpp
// ----------------------------------------------------------------------------
// Tests the InputEvent, InputEventDispatcher, InputEventListener,
// InputEventCallback, InputModifiers, InputFocus, InputRecorder,
// and InputReplayer classes.
//
// License: MIT / FM Engine.
// ============================================================================
#include <platform/InputEvent.h>
#include <platform/InputRecorder.h>

#include <cstdio>
#include <cmath>
#include <string>
#include <vector>

// ---- Test framework ----
static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; \
        std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; \
        std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
            #a, #b, _a, _b, __LINE__); } \
} while(0)

// ---- Test listener ----
class TestListener : public fm::InputEventListener {
public:
    std::vector<fm::InputEvent> received;

    void onInputEvent(const fm::InputEvent& event) override {
        received.push_back(event);
    }

    void onRegistered() override { registered = true; }
    void onUnregistered() override { unregistered = true; }

    bool registered = false;
    bool unregistered = false;
};

int main() {
    std::printf("=== Step 28j: Input Event System ===\n");

    // ===== InputEvent =====
    std::printf("\n-- InputEvent --\n");
    {
        fm::InputEvent ev;
        ev.type = fm::InputEventType::KeyDown;
        ev.key = fm::KeyCode::KeyW;
        ev.shift = true;
        CHECK(ev.toString() == "KeyDown(W)");

        ev.type = fm::InputEventType::KeyUp;
        ev.key = fm::KeyCode::Enter;
        CHECK(ev.toString() == "KeyUp(Enter)");

        ev.type = fm::InputEventType::MouseMove;
        ev.mouseX = 100;
        ev.mouseY = 200;
        CHECK(ev.toString() == "MouseMove(100,200)");

        ev.type = fm::InputEventType::MouseButtonDown;
        ev.mouseButton = fm::MouseButton::Right;
        CHECK(ev.toString() == "MouseButtonDown(1)");

        ev.type = fm::InputEventType::MouseButtonUp;
        ev.mouseButton = fm::MouseButton::Left;
        CHECK(ev.toString() == "MouseButtonUp(0)");

        ev.type = fm::InputEventType::MouseWheel;
        ev.mouseWheel = 3.5;
        CHECK(ev.toString().find("MouseWheel") != std::string::npos);

        ev.type = fm::InputEventType::GamepadButtonDown;
        ev.gamepadButton = fm::GamepadButton::A;
        CHECK(ev.toString() == "GamepadButtonDown(0)");

        ev.type = fm::InputEventType::GamepadButtonUp;
        ev.gamepadButton = fm::GamepadButton::B;
        CHECK(ev.toString() == "GamepadButtonUp(1)");

        ev.type = fm::InputEventType::GamepadStickMove;
        ev.isLeftStick = true;
        ev.stickX = 0.5f;
        ev.stickY = -0.3f;
        CHECK(ev.toString().find("GamepadStickMove") != std::string::npos);

        ev.type = fm::InputEventType::GamepadTrigger;
        ev.isLeftTrigger = true;
        ev.triggerValue = 0.8f;
        CHECK(ev.toString().find("GamepadTrigger") != std::string::npos);

        ev.type = fm::InputEventType::TouchStart;
        ev.touchIndex = 2;
        CHECK(ev.toString() == "TouchStart(2)");

        ev.type = fm::InputEventType::TouchMove;
        CHECK(ev.toString() == "TouchMove(2)");

        ev.type = fm::InputEventType::TouchEnd;
        CHECK(ev.toString() == "TouchEnd(2)");

        ev.type = fm::InputEventType::GamepadConnected;
        ev.device = 1;
        CHECK(ev.toString() == "GamepadConnected(1)");

        ev.type = fm::InputEventType::GamepadDisconnected;
        CHECK(ev.toString() == "GamepadDisconnected(1)");
    }

    // ===== InputEventDispatcher: listener management =====
    std::printf("\n-- Dispatcher: Listener Management --\n");
    {
        fm::InputEventDispatcher dispatcher;
        CHECK(dispatcher.listenerCount() == 0);

        auto listener1 = std::make_shared<TestListener>();
        auto handle1 = dispatcher.addListener(listener1);
        CHECK(dispatcher.listenerCount() == 1);
        CHECK(listener1->registered);

        auto listener2 = std::make_shared<TestListener>();
        auto handle2 = dispatcher.addListener(listener2);
        CHECK(dispatcher.listenerCount() == 2);
        CHECK(listener2->registered);

        // Remove one
        dispatcher.removeListener(handle1);
        CHECK(dispatcher.listenerCount() == 1);
        CHECK(listener1->unregistered);

        // Remove the other
        dispatcher.removeListener(handle2);
        CHECK(dispatcher.listenerCount() == 0);
        CHECK(listener2->unregistered);
    }

    // ===== InputEventDispatcher: event dispatch =====
    std::printf("\n-- Dispatcher: Event Dispatch --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto listener = std::make_shared<TestListener>();
        dispatcher.addListener(listener);

        // Key down
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        CHECK(listener->received.size() == 1);
        CHECK(listener->received[0].type == fm::InputEventType::KeyDown);
        CHECK(listener->received[0].key == fm::KeyCode::KeyW);

        // Key up
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        CHECK(listener->received.size() == 2);
        CHECK(listener->received[1].type == fm::InputEventType::KeyUp);

        // Mouse move
        dispatcher.dispatchMouseMove(100, 200);
        CHECK(listener->received.size() == 3);
        CHECK(listener->received[2].type == fm::InputEventType::MouseMove);
        CHECK(listener->received[2].mouseX == 100);
        CHECK(listener->received[2].mouseY == 200);

        // Mouse button
        dispatcher.dispatchMouseButton(fm::MouseButton::Left, true);
        CHECK(listener->received.size() == 4);
        CHECK(listener->received[3].type == fm::InputEventType::MouseButtonDown);

        // Gamepad button
        dispatcher.dispatchGamepadButton(0, fm::GamepadButton::A, true);
        CHECK(listener->received.size() == 5);
        CHECK(listener->received[4].type == fm::InputEventType::GamepadButtonDown);
    }

    // ===== InputEventDispatcher: multiple listeners =====
    std::printf("\n-- Dispatcher: Multiple Listeners --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto listener1 = std::make_shared<TestListener>();
        auto listener2 = std::make_shared<TestListener>();
        dispatcher.addListener(listener1);
        dispatcher.addListener(listener2);

        dispatcher.dispatchKeyDown(fm::KeyCode::KeyA);

        // Both listeners should receive the event
        CHECK(listener1->received.size() == 1);
        CHECK(listener2->received.size() == 1);
        CHECK(listener1->received[0].key == fm::KeyCode::KeyA);
        CHECK(listener2->received[0].key == fm::KeyCode::KeyA);
    }

    // ===== InputEventDispatcher: function callbacks =====
    std::printf("\n-- Dispatcher: Function Callbacks --\n");
    {
        fm::InputEventDispatcher dispatcher;
        int count = 0;

        auto handle = dispatcher.addCallback(
            [&count](const fm::InputEvent&) -> bool {
                ++count;
                return false;  // don't consume
            });

        CHECK(dispatcher.listenerCount() == 1);

        dispatcher.dispatchKeyDown(fm::KeyCode::KeyA);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyA);
        CHECK(count == 2);

        dispatcher.removeListener(handle);
        CHECK(dispatcher.listenerCount() == 0);

        dispatcher.dispatchKeyDown(fm::KeyCode::KeyB);
        CHECK(count == 2);  // no more listeners
    }

    // ===== InputEventDispatcher: consume propagation =====
    std::printf("\n-- Dispatcher: Consume Propagation --\n");
    {
        fm::InputEventDispatcher dispatcher;
        int listener1Count = 0;
        int listener2Count = 0;

        // First listener consumes the event
        auto handle1 = dispatcher.addCallback(
            [&listener1Count](const fm::InputEvent&) -> bool {
                ++listener1Count;
                return true;  // consume
            }, true);

        // Second listener should not receive the event
        auto handle2 = dispatcher.addCallback(
            [&listener2Count](const fm::InputEvent&) -> bool {
                ++listener2Count;
                return false;
            }, true);

        dispatcher.dispatchKeyDown(fm::KeyCode::KeyA);
        CHECK(listener1Count == 1);
        CHECK(listener2Count == 0);

        // Remove the first listener, now second gets events
        dispatcher.removeListener(handle1);
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyB);
        CHECK(listener1Count == 1);
        CHECK(listener2Count == 1);

        dispatcher.removeListener(handle2);
    }

    // ===== InputEventDispatcher: clear =====
    std::printf("\n-- Dispatcher: Clear --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto listener = std::make_shared<TestListener>();
        dispatcher.addListener(listener);

        dispatcher.clear();
        CHECK(dispatcher.listenerCount() == 0);
        CHECK(listener->unregistered);

        // Events should go nowhere
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyA);
        CHECK(listener->received.size() == 0);
    }

    // ===== InputModifiers =====
    std::printf("\n-- InputModifiers --\n");
    {
        fm::InputModifiers mods;
        CHECK(!mods.shift());
        CHECK(!mods.ctrl());
        CHECK(!mods.alt());

        mods.setShift(true);
        CHECK(mods.shift());
        CHECK(!mods.ctrl());

        mods.setCtrl(true);
        CHECK(mods.shift());
        CHECK(mods.ctrl());
        CHECK(!mods.alt());

        CHECK(mods.matches(true, true, false));
        CHECK(!mods.matches(true, false, false));
        CHECK(!mods.matches(false, true, false));

        mods.setAlt(true);
        CHECK(mods.matches(true, true, true));

        mods.clear();
        CHECK(!mods.shift());
        CHECK(!mods.ctrl());
        CHECK(!mods.alt());
    }

    // ===== InputFocus =====
    std::printf("\n-- InputFocus --\n");
    {
        fm::InputFocus focus;

        // Add targets
        auto handle1 = focus.addTarget("ui_panel");
        focus.addTarget("modal_dialog");
        CHECK(focus.targetCount() == 2);
        CHECK(focus.hasTarget("ui_panel"));
        CHECK(focus.hasTarget("modal_dialog"));
        CHECK(!focus.hasTarget("nonexistent"));

        // No focus set initially
        CHECK(focus.activeFocus().empty());
        CHECK(!focus.isFocused("ui_panel"));

        // Set focus
        focus.setFocus("ui_panel");
        CHECK(focus.activeFocus() == "ui_panel");
        CHECK(focus.isFocused("ui_panel"));
        CHECK(!focus.isFocused("modal_dialog"));

        // Change focus
        focus.setFocus("modal_dialog");
        CHECK(focus.activeFocus() == "modal_dialog");
        CHECK(focus.isFocused("modal_dialog"));
        CHECK(!focus.isFocused("ui_panel"));

        // Clear focus
        focus.clearFocus();
        CHECK(focus.activeFocus().empty());
        CHECK(!focus.isFocused("ui_panel"));
        CHECK(!focus.isFocused("modal_dialog"));

        // Set focus to nonexistent (clears)
        focus.setFocus("ui_panel");
        focus.setFocus("nonexistent");
        CHECK(focus.activeFocus().empty());

        // Remove target
        focus.setFocus("ui_panel");
        focus.removeTarget(handle1);
        CHECK(focus.targetCount() == 1);
        CHECK(!focus.hasTarget("ui_panel"));
        CHECK(focus.hasTarget("modal_dialog"));

        // Clear all
        focus.clear();
        CHECK(focus.targetCount() == 0);
        CHECK(focus.activeFocus().empty());
    }

    // ===== InputRecorder =====
    std::printf("\n-- InputRecorder --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        // Not recording initially
        CHECK(!recorder->isRecording());
        CHECK(recorder->eventCount() == 0);

        // Start recording
        recorder->start();
        CHECK(recorder->isRecording());

        // Record some events
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        dispatcher.dispatchMouseMove(100, 200);
        dispatcher.dispatchMouseButton(fm::MouseButton::Left, true);
        dispatcher.dispatchGamepadButton(0, fm::GamepadButton::A, true);

        CHECK(recorder->eventCount() == 5);
        CHECK(recorder->duration() > 0.0f);

        // Stop recording
        recorder->stop();
        CHECK(!recorder->isRecording());

        // Events after stop are not recorded
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyX);
        CHECK(recorder->eventCount() == 5);

        // Verify recorded events
        const auto& rec = recorder->record();
        CHECK(rec.eventCount() == 5);
        CHECK(rec.events[0].type == fm::InputEventType::KeyDown);
        CHECK(rec.events[0].key == fm::KeyCode::KeyW);
        CHECK(rec.events[1].type == fm::InputEventType::KeyUp);
        CHECK(rec.events[2].type == fm::InputEventType::MouseMove);
        CHECK(rec.events[3].type == fm::InputEventType::MouseButtonDown);
        CHECK(rec.events[4].type == fm::InputEventType::GamepadButtonDown);
    }

    // ===== InputRecorder: serialization =====
    std::printf("\n-- InputRecorder: Serialization --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW, true, true);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        dispatcher.dispatchMouseMove(300, 400);
        dispatcher.dispatchMouseButton(fm::MouseButton::Right, true);
        dispatcher.dispatchMouseWheel(2.5);
        recorder->stop();

        // Serialize
        std::string data = recorder->serialize();
        CHECK(!data.empty());

        // Deserialize into a new recorder
        fm::InputRecorder recorder2;
        CHECK(recorder2.deserialize(data));
        CHECK(recorder2.eventCount() == 5);

        const auto& rec = recorder2.record();
        CHECK(rec.events[0].type == fm::InputEventType::KeyDown);
        CHECK(rec.events[0].key == fm::KeyCode::KeyW);
        CHECK(rec.events[0].shift);
        CHECK(rec.events[0].ctrl);
        CHECK(rec.events[1].type == fm::InputEventType::KeyUp);
        CHECK(rec.events[2].type == fm::InputEventType::MouseMove);
        CHECK(rec.events[2].mouseX == 300);
        CHECK(rec.events[2].mouseY == 400);
        CHECK(rec.events[3].type == fm::InputEventType::MouseButtonDown);
        CHECK(rec.events[3].mouseButton == fm::MouseButton::Right);
        CHECK(rec.events[4].type == fm::InputEventType::MouseWheel);
        CHECK_NEAR(rec.events[4].mouseWheel, 2.5, 0.001);
    }

    // ===== InputRecorder: serialization round-trip =====
    std::printf("\n-- InputRecorder: Round-trip --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyA);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyA);
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyB, false, true);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyB);
        recorder->stop();

        std::string data = recorder->serialize();

        fm::InputRecorder recorder2;
        CHECK(recorder2.deserialize(data));
        CHECK(recorder2.eventCount() == 4);

        const auto& rec2 = recorder2.record();
        CHECK(rec2.events[0].key == fm::KeyCode::KeyA);
        CHECK(rec2.events[1].key == fm::KeyCode::KeyA);
        CHECK(rec2.events[2].key == fm::KeyCode::KeyB);
        CHECK(rec2.events[2].ctrl);
        CHECK(rec2.events[3].key == fm::KeyCode::KeyB);
    }

    // ===== InputReplayer =====
    std::printf("\n-- InputReplayer --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        // Record some events
        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        dispatcher.dispatchMouseMove(100, 200);
        recorder->stop();

        // Set up replayer
        fm::InputReplayer replayer;
        replayer.setRecord(recorder->record());
        replayer.setDispatcher(&dispatcher);

        CHECK(replayer.eventCount() == 3);
        CHECK(!replayer.isPlaying());
        CHECK(!replayer.isFinished());

        // Play and update
        replayer.play();
        CHECK(replayer.isPlaying());

        std::size_t total = 0;
        for (int i = 0; i < 20 && replayer.isPlaying(); ++i)
            total += replayer.update(0.016f);
        CHECK(total >= 1);
        CHECK(!replayer.isPlaying());
        CHECK(replayer.isFinished());
    }

    // ===== InputReplayer: pause/resume =====
    std::printf("\n-- InputReplayer: Pause/Resume --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        recorder->stop();

        fm::InputReplayer replayer;
        replayer.setRecord(recorder->record());
        replayer.setDispatcher(&dispatcher);

        replayer.play();
        replayer.pause();
        CHECK(!replayer.isPlaying());

        // Update while paused — no events dispatched
        std::size_t dispatched = replayer.update(0.016f);
        CHECK(dispatched == 0);

        // Resume
        replayer.play();
        CHECK(replayer.isPlaying());
        std::size_t total = 0;
        for (int i = 0; i < 20 && replayer.isPlaying(); ++i)
            total += replayer.update(0.016f);
        CHECK(total >= 1);
    }

    // ===== InputReplayer: seek =====
    std::printf("\n-- InputReplayer: Seek --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyS);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyS);
        recorder->stop();

        fm::InputReplayer replayer;
        replayer.setRecord(recorder->record());
        replayer.setDispatcher(&dispatcher);

        // Seek to end
        replayer.seek(recorder->duration() + 1.0f);
        CHECK(replayer.currentTime() > recorder->duration());

        // Play — should be finished immediately
        replayer.play();
        std::size_t dispatched = replayer.update(0.016f);
        CHECK(dispatched == 0);
        CHECK(replayer.isFinished());

        // Seek back to beginning
        replayer.seek(0.0f);
        CHECK_NEAR(replayer.currentTime(), 0.0f, 0.001);

        replayer.play();
        dispatched = replayer.update(0.016f);
        CHECK(dispatched >= 1);
    }

    // ===== InputReplayer: speed control =====
    std::printf("\n-- InputReplayer: Speed --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        recorder->stop();

        fm::InputReplayer replayer;
        replayer.setRecord(recorder->record());
        replayer.setDispatcher(&dispatcher);

        // Set double speed
        replayer.setSpeed(2.0f);

        replayer.play();
        std::size_t total = 0;
        for (int i = 0; i < 20 && replayer.isPlaying(); ++i)
            total += replayer.update(0.016f);
        CHECK(total >= 1);
    }

    // ===== InputReplayer: from serialized string =====
    std::printf("\n-- InputReplayer: From Serialized --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        dispatcher.dispatchMouseMove(500, 600);
        recorder->stop();

        std::string data = recorder->serialize();

        fm::InputReplayer replayer;
        CHECK(replayer.setRecord(data));
        CHECK(replayer.eventCount() == 3);

        replayer.setDispatcher(&dispatcher);
        replayer.play();
        std::size_t total = 0;
        for (int i = 0; i < 20 && replayer.isPlaying(); ++i)
            total += replayer.update(0.016f);
        CHECK(total >= 1);
    }

    // ===== Integration: recorder captures modifiers =====
    std::printf("\n-- Integration: Modifier Capture --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyC, true, true, true);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyC, true, true, true);
        recorder->stop();

        const auto& rec = recorder->record();
        CHECK(rec.events[0].shift);
        CHECK(rec.events[0].ctrl);
        CHECK(rec.events[0].alt);
        CHECK(rec.events[1].shift);
        CHECK(rec.events[1].ctrl);
        CHECK(rec.events[1].alt);

        // Serialize and check modifiers survive
        std::string data = recorder->serialize();
        fm::InputRecorder recorder2;
        CHECK(recorder2.deserialize(data));
        const auto& rec2 = recorder2.record();
        CHECK(rec2.events[0].shift);
        CHECK(rec2.events[0].ctrl);
        CHECK(rec2.events[0].alt);
    }

    // ===== Integration: focus + dispatcher =====
    std::printf("\n-- Integration: Focus + Dispatcher --\n");
    {
        fm::InputEventDispatcher dispatcher;
        fm::InputFocus focus;
        auto globalRecorder = std::make_shared<fm::InputRecorder>();

        // Global recorder captures all events
        dispatcher.addListener(globalRecorder);

        // Focused recorder should only capture when focused
        auto focusedRecorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(focusedRecorder);

        focus.addTarget("ui_panel");

        // No focus — both recorders capture
        globalRecorder->start();
        focusedRecorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyW);
        CHECK(globalRecorder->eventCount() == 1);
        CHECK(focusedRecorder->eventCount() == 1);

        // Set focus — focused recorder still captures (it's a listener)
        // In a real system, the focused target would consume events.
        // Here we demonstrate the focus management works alongside
        // the dispatcher.
        focus.setFocus("ui_panel");
        CHECK(focus.isFocused("ui_panel"));

        dispatcher.dispatchKeyUp(fm::KeyCode::KeyW);
        CHECK(globalRecorder->eventCount() == 2);
        CHECK(focusedRecorder->eventCount() == 2);

        globalRecorder->stop();
        focusedRecorder->stop();
    }

    // ===== InputEvent: all event types round-trip =====
    std::printf("\n-- InputEvent: All Types Round-trip --\n");
    {
        fm::InputEventDispatcher dispatcher;
        auto recorder = std::make_shared<fm::InputRecorder>();
        dispatcher.addListener(recorder);

        recorder->start();
        dispatcher.dispatchKeyDown(fm::KeyCode::KeyA);
        dispatcher.dispatchKeyUp(fm::KeyCode::KeyA);
        dispatcher.dispatchMouseMove(10, 20);
        dispatcher.dispatchMouseButton(fm::MouseButton::Left, true);
        dispatcher.dispatchMouseButton(fm::MouseButton::Left, false);

        // Gamepad
        fm::InputEvent gpEv;
        gpEv.type = fm::InputEventType::GamepadButtonDown;
        gpEv.device = 1;
        gpEv.gamepadButton = fm::GamepadButton::X;
        dispatcher.dispatch(gpEv);

        gpEv.type = fm::InputEventType::GamepadButtonUp;
        dispatcher.dispatch(gpEv);

        gpEv.type = fm::InputEventType::GamepadStickMove;
        gpEv.isLeftStick = false;
        gpEv.stickX = 0.5f;
        gpEv.stickY = -0.3f;
        dispatcher.dispatch(gpEv);

        gpEv.type = fm::InputEventType::GamepadTrigger;
        gpEv.isLeftTrigger = true;
        gpEv.triggerValue = 0.7f;
        dispatcher.dispatch(gpEv);

        // Touch
        fm::InputEvent touchEv;
        touchEv.type = fm::InputEventType::TouchStart;
        touchEv.touchIndex = 0;
        touchEv.touchX = 100;
        touchEv.touchY = 200;
        dispatcher.dispatch(touchEv);

        touchEv.type = fm::InputEventType::TouchMove;
        dispatcher.dispatch(touchEv);

        touchEv.type = fm::InputEventType::TouchEnd;
        dispatcher.dispatch(touchEv);

        recorder->stop();

        // 12 events total: 5 key/mouse + 4 gamepad + 3 touch
        CHECK(recorder->eventCount() == 12);

        // Serialize and deserialize
        std::string data = recorder->serialize();
        fm::InputRecorder recorder2;
        CHECK(recorder2.deserialize(data));
        CHECK(recorder2.eventCount() == 12);

        const auto& rec = recorder2.record();
        CHECK(rec.events[0].type == fm::InputEventType::KeyDown);
        CHECK(rec.events[1].type == fm::InputEventType::KeyUp);
        CHECK(rec.events[2].type == fm::InputEventType::MouseMove);
        CHECK(rec.events[3].type == fm::InputEventType::MouseButtonDown);
        CHECK(rec.events[4].type == fm::InputEventType::MouseButtonUp);
        CHECK(rec.events[5].type == fm::InputEventType::GamepadButtonDown);
        CHECK(rec.events[5].device == 1);
        CHECK(rec.events[5].gamepadButton == fm::GamepadButton::X);
        CHECK(rec.events[7].type == fm::InputEventType::GamepadStickMove);
        CHECK(!rec.events[7].isLeftStick);
        CHECK_NEAR(rec.events[7].stickX, 0.5f, 0.001);
        CHECK_NEAR(rec.events[7].stickY, -0.3f, 0.001);
        CHECK(rec.events[8].type == fm::InputEventType::GamepadTrigger);
        CHECK_NEAR(rec.events[8].triggerValue, 0.7f, 0.001);
        CHECK(rec.events[9].type == fm::InputEventType::TouchStart);
        CHECK(rec.events[9].touchIndex == 0);
        CHECK(rec.events[9].touchX == 100);
        CHECK(rec.events[9].touchY == 200);
        CHECK(rec.events[11].type == fm::InputEventType::TouchEnd);
    }

    // ===== Results =====
    std::printf("\n--- Results: %d passed, %d failed ---\n",
                g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
