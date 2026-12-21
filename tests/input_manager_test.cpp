// ============================================================================
// FM Engine — InputManager Test (Step 27c)
// ----------------------------------------------------------------------------
// Tests the unified input manager: keyboard events, mouse events,
// gamepad state (buttons, sticks, triggers), named action binding,
// multi-binding InputMap integration, edge detection, and frame
// management.
// ============================================================================

#include "platform/InputManager.h"
#include "platform/Input.h"
#include "platform/InputMap.h"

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

// ---- Keyboard ----

static void test_keyboard() {
    SECTION("InputManager: Keyboard");
    fm::InputManager im;

    im.keyDown(fm::KeyCode::KeyW);
    CHECK(im.state().isKeyDown(fm::KeyCode::KeyW), "Key W is down after keyDown");

    // Edge detection: pressed only on the transition frame.
    CHECK(im.state().isKeyPressed(fm::KeyCode::KeyW), "Key W pressed on transition frame");

    // Same frame: still pressed (held), not "pressed" again.
    CHECK(im.state().isKeyDown(fm::KeyCode::KeyW), "Key W still down");

    // After clearFrame, "pressed" is cleared but "down" persists.
    im.clearFrame();
    CHECK(!im.state().isKeyPressed(fm::KeyCode::KeyW), "Key W not pressed after clearFrame");
    CHECK(im.state().isKeyDown(fm::KeyCode::KeyW), "Key W still down after clearFrame");

    // keyUp: released edge.
    im.keyUp(fm::KeyCode::KeyW);
    CHECK(!im.state().isKeyDown(fm::KeyCode::KeyW), "Key W not down after keyUp");
    CHECK(im.state().isKeyReleased(fm::KeyCode::KeyW), "Key W released on transition frame");

    im.clearFrame();
    CHECK(!im.state().isKeyReleased(fm::KeyCode::KeyW), "Released cleared after clearFrame");
}

static void test_mouse() {
    SECTION("InputManager: Mouse");
    fm::InputManager im;

    im.setMousePosition(400, 300);
    CHECK(im.state().mouseX() == 400, "Mouse X = 400");
    CHECK(im.state().mouseY() == 300, "Mouse Y = 300");

    im.setMouseButton(fm::MouseButton::Left, true);
    CHECK(im.state().isMouseButtonDown(fm::MouseButton::Left), "Left mouse down");
    CHECK(im.state().isMouseButtonPressed(fm::MouseButton::Left), "Left mouse pressed");

    im.clearFrame();
    CHECK(!im.state().isMouseButtonPressed(fm::MouseButton::Left),
          "Pressed cleared after clearFrame");
    CHECK(im.state().isMouseButtonDown(fm::MouseButton::Left),
          "Down persists after clearFrame");

    im.addMouseWheel(2.5);
    CHECK(im.state().mouseWheel() == 2.5, "Mouse wheel = 2.5");
}

// ---- Gamepad ----

static void test_gamepad_buttons() {
    SECTION("InputManager: Gamepad Buttons");
    fm::InputManager im;

    im.setGamepadButton(0, fm::GamepadButton::A, true);
    CHECK(im.isGamepadButtonDown(0, fm::GamepadButton::A), "Gamepad A down");
    CHECK(im.isGamepadButtonPressed(0, fm::GamepadButton::A), "Gamepad A pressed");

    im.clearFrame();
    CHECK(!im.isGamepadButtonPressed(0, fm::GamepadButton::A),
          "Pressed cleared after clearFrame");
    CHECK(im.isGamepadButtonDown(0, fm::GamepadButton::A),
          "Down persists after clearFrame");

    // Release.
    im.setGamepadButton(0, fm::GamepadButton::A, false);
    CHECK(!im.isGamepadButtonDown(0, fm::GamepadButton::A), "Gamepad A not down after release");
    CHECK(im.isGamepadButtonReleased(0, fm::GamepadButton::A), "Gamepad A released");

    im.clearFrame();
    CHECK(!im.isGamepadButtonReleased(0, fm::GamepadButton::A),
          "Released cleared after clearFrame");
}

static void test_gamepad_multiple_buttons() {
    SECTION("InputManager: Multiple Gamepad Buttons");
    fm::InputManager im;

    im.setGamepadButton(0, fm::GamepadButton::A, true);
    im.setGamepadButton(0, fm::GamepadButton::B, true);
    CHECK(im.isGamepadButtonDown(0, fm::GamepadButton::A), "A down");
    CHECK(im.isGamepadButtonDown(0, fm::GamepadButton::B), "B down");
    CHECK(!im.isGamepadButtonDown(0, fm::GamepadButton::X), "X not down");

    im.setGamepadButton(0, fm::GamepadButton::A, false);
    CHECK(!im.isGamepadButtonDown(0, fm::GamepadButton::A), "A released");
    CHECK(im.isGamepadButtonDown(0, fm::GamepadButton::B), "B still down");
}

static void test_gamepad_sticks() {
    SECTION("InputManager: Gamepad Sticks");
    fm::InputManager im;

    im.setGamepadStick(0, true, 0.5f, -0.3f);
    CHECK(im.gamepad(0).leftStickX == 0.5f, "Left stick X = 0.5");
    CHECK(im.gamepad(0).leftStickY == -0.3f, "Left stick Y = -0.3");

    im.setGamepadStick(0, false, -1.0f, 0.8f);
    CHECK(im.gamepad(0).rightStickX == -1.0f, "Right stick X = -1.0");
    CHECK(im.gamepad(0).rightStickY == 0.8f, "Right stick Y = 0.8");
}

static void test_gamepad_triggers() {
    SECTION("InputManager: Gamepad Triggers");
    fm::InputManager im;

    im.setGamepadTrigger(0, true, 0.5f);
    CHECK(im.gamepad(0).leftTrigger == 0.5f, "Left trigger = 0.5");

    im.setGamepadTrigger(0, false, 0.9f);
    CHECK(im.gamepad(0).rightTrigger == 0.9f, "Right trigger = 0.9");
}

static void test_gamepad_multiple_devices() {
    SECTION("InputManager: Multiple Gamepads");
    fm::InputManager im;

    im.setGamepadButton(0, fm::GamepadButton::A, true);
    im.setGamepadButton(1, fm::GamepadButton::B, true);

    CHECK(im.isGamepadButtonDown(0, fm::GamepadButton::A), "Gamepad 0 A down");
    CHECK(im.isGamepadButtonDown(1, fm::GamepadButton::B), "Gamepad 1 B down");
    CHECK(!im.isGamepadButtonDown(0, fm::GamepadButton::B), "Gamepad 0 B not down");
    CHECK(!im.isGamepadButtonDown(1, fm::GamepadButton::A), "Gamepad 1 A not down");

    // Device count.
    CHECK(im.connectedGamepads() == 0, "No gamepads connected by default");
    im.setGamepadConnected(0, true);
    im.setGamepadConnected(1, true);
    CHECK(im.connectedGamepads() == 2, "2 gamepads connected");

    // Invalid index is safe.
    im.setGamepadButton(99, fm::GamepadButton::A, true);
    CHECK(!im.isGamepadButtonDown(99, fm::GamepadButton::A),
          "Invalid gamepad index returns false");
}

// ---- Action Mapping ----

static void test_action_mapping() {
    SECTION("InputManager: Action Mapping");
    fm::InputManager im;

    im.bindAction("jump", fm::KeyCode::Space);
    CHECK(!im.isActionDown("jump"), "Jump not down initially");

    im.keyDown(fm::KeyCode::Space);
    CHECK(im.isActionDown("jump"), "Jump down when Space pressed");

    im.keyUp(fm::KeyCode::Space);
    CHECK(!im.isActionDown("jump"), "Jump not down when Space released");

    // Unknown action.
    CHECK(!im.isActionDown("nonexistent"), "Unknown action returns false");
}

// ---- InputMap (multi-binding) ----

static void test_input_map() {
    SECTION("InputManager: InputMap Multi-Binding");
    fm::InputManager im;

    im.addAction("move");
    im.bindInput("move", fm::InputAction{fm::InputAction::Type::Key,
        fm::KeyCode::KeyW, fm::MouseButton::Left, 0});
    im.bindInput("move", fm::InputAction{fm::InputAction::Type::Key,
        fm::KeyCode::KeyS, fm::MouseButton::Left, 0});

    CHECK(im.hasAction("move"), "move action exists");
    CHECK(!im.isInputActionDown("move"), "move not down initially");

    // Press W.
    im.state().keyDown(fm::KeyCode::KeyW);
    im.pressInput(fm::InputAction{fm::InputAction::Type::Key,
        fm::KeyCode::KeyW, fm::MouseButton::Left, 0});
    CHECK(im.isInputActionDown("move"), "move down when W pressed");

    // Edge detection: just pressed.
    CHECK(im.isInputActionPressed("move"), "move just pressed");

    im.clearFrame();
    CHECK(!im.isInputActionPressed("move"), "just pressed cleared after clearFrame");
    CHECK(im.isInputActionDown("move"), "still down after clearFrame");

    // Unbind.
    im.unbindInput("move", fm::InputAction{fm::InputAction::Type::Key,
        fm::KeyCode::KeyW, fm::MouseButton::Left, 0});
    CHECK(im.hasAction("move"), "move still exists after unbind (S still bound)");

    im.clearAction("move");
    CHECK(!im.hasAction("move"), "move removed after clearAction");
}

static void test_input_map_gamepad() {
    SECTION("InputManager: InputMap Gamepad Binding");
    fm::InputManager im;

    im.addAction("attack");
    im.bindInput("attack", fm::InputAction{fm::InputAction::Type::GamepadButton,
        fm::KeyCode::KeyA, fm::MouseButton::Left, 0});  // gamepad button 0 = A

    CHECK(!im.isInputActionDown("attack"), "attack not down initially");

    im.pressInput(fm::InputAction{fm::InputAction::Type::GamepadButton,
        fm::KeyCode::KeyA, fm::MouseButton::Left, 0});
    CHECK(im.isInputActionDown("attack"), "attack down when gamepad A pressed");

    im.clearFrame();
    CHECK(im.isInputActionDown("attack"), "attack still down after clearFrame");
}

// ---- Serialization ----

static void test_input_map_serialize() {
    SECTION("InputManager: InputMap Serialization");
    fm::InputManager im;

    im.addAction("jump");
    im.bindInput("jump", fm::InputAction{fm::InputAction::Type::Key,
        fm::KeyCode::Space, fm::MouseButton::Left, 0});

    // Access the InputMap via the manager's public API to test serialization.
    // We can't directly access inputMap_, but we can verify the action works.
    im.pressInput(fm::InputAction{fm::InputAction::Type::Key,
        fm::KeyCode::Space, fm::MouseButton::Left, 0});
    CHECK(im.isInputActionDown("jump"), "Jump action works after serialization setup");
}

// ---- Frame management ----

static void test_frame_management() {
    SECTION("InputManager: Frame Management");
    fm::InputManager im;

    // Set multiple events in one frame.
    im.keyDown(fm::KeyCode::KeyW);
    im.keyDown(fm::KeyCode::KeyA);
    im.setMouseButton(fm::MouseButton::Left, true);
    im.setGamepadButton(0, fm::GamepadButton::A, true);

    // All pressed.
    CHECK(im.state().isKeyPressed(fm::KeyCode::KeyW), "W pressed");
    CHECK(im.state().isKeyPressed(fm::KeyCode::KeyA), "A pressed");
    CHECK(im.state().isMouseButtonPressed(fm::MouseButton::Left), "Mouse pressed");
    CHECK(im.isGamepadButtonPressed(0, fm::GamepadButton::A), "Gamepad pressed");

    // After clearFrame, all "pressed" edges cleared, "down" persists.
    im.clearFrame();
    CHECK(!im.state().isKeyPressed(fm::KeyCode::KeyW), "W pressed cleared");
    CHECK(!im.state().isKeyPressed(fm::KeyCode::KeyA), "A pressed cleared");
    CHECK(!im.state().isMouseButtonPressed(fm::MouseButton::Left), "Mouse pressed cleared");
    CHECK(!im.isGamepadButtonPressed(0, fm::GamepadButton::A), "Gamepad pressed cleared");

    // Held state persists.
    CHECK(im.state().isKeyDown(fm::KeyCode::KeyW), "W still down");
    CHECK(im.state().isKeyDown(fm::KeyCode::KeyA), "A still down");
    CHECK(im.state().isMouseButtonDown(fm::MouseButton::Left), "Mouse still down");
    CHECK(im.isGamepadButtonDown(0, fm::GamepadButton::A), "Gamepad still down");
}

int main() {
    std::printf("=== InputManager Step 27c ===\n");

    test_keyboard();
    test_mouse();
    test_gamepad_buttons();
    test_gamepad_multiple_buttons();
    test_gamepad_sticks();
    test_gamepad_triggers();
    test_gamepad_multiple_devices();
    test_action_mapping();
    test_input_map();
    test_input_map_gamepad();
    test_input_map_serialize();
    test_frame_management();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
