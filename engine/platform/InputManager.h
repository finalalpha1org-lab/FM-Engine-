// ============================================================================
// FM Engine — Platform: InputManager (Step 27c)
// ----------------------------------------------------------------------------
// Unified input management: extends InputState with gamepad support and
// ties InputState + ActionMapping + InputMap into a single manager that
// platforms fill from OS events and game code reads.
//
//   InputState      — raw input state (keyboard, mouse, touch, gamepad).
//   InputManager    — owns InputState + ActionMapping + InputMap; routes
//                     raw events, queries named actions, manages
//                     gamepad state (buttons, sticks, triggers).
//
// No engine systems are modified — this is a new platform-side facility
// built on top of the existing InputState/ActionMapping/InputMap APIs.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <platform/Input.h>
#include <platform/InputMap.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// Gamepad button indices (Xbox-style layout).
enum class GamepadButton {
    A = 0,       // bottom face button
    B = 1,       // right face button
    X = 2,       // left face button
    Y = 3,       // top face button
    LeftBumper = 4,
    RightBumper = 5,
    LeftTrigger = 6,
    RightTrigger = 7,
    Back = 8,
    Start = 9,
    LeftStick = 10,
    RightStick = 11,
    Up = 12,
    Down = 13,
    Left = 14,
    Right = 15,
    Count = 16
};

// Gamepad state: buttons, analog sticks, and triggers for one device.
struct GamepadState {
    std::array<bool, static_cast<std::size_t>(GamepadButton::Count)> buttons{};
    std::array<bool, static_cast<std::size_t>(GamepadButton::Count)> buttonsPressed{};
    std::array<bool, static_cast<std::size_t>(GamepadButton::Count)> buttonsReleased{};

    // Left stick: x = right/left, y = up/down (range [-1, 1]).
    float leftStickX = 0.0f;
    float leftStickY = 0.0f;

    // Right stick: x = right/left, y = up/down (range [-1, 1]).
    float rightStickX = 0.0f;
    float rightStickY = 0.0f;

    // Triggers: range [0, 1].
    float leftTrigger = 0.0f;
    float rightTrigger = 0.0f;

    // Clears per-frame edge detection (button pressed/released).
    void clearFrame() {
        for (auto& b : buttonsPressed) b = false;
        for (auto& b : buttonsReleased) b = false;
    }
};

// ---- Extended InputState with gamepad ----
//
// Note: InputState in Input.h does not have gamepad support. This
// InputManager owns gamepad state separately and queries it through
// the unified API. This avoids modifying the existing InputState.

// ============================================================================
// InputManager
// ============================================================================

// Unified input manager: owns the raw InputState, the ActionMapping
// for keyboard actions, the InputMap for multi-binding actions, and
// gamepad state. Platform backends call the event methods; game code
// queries actions and raw state.
class InputManager {
public:
    InputManager() = default;

    // ---- Raw event routing (platform backends call these) ----

    void keyDown(KeyCode key) { state_.keyDown(key); }
    void keyUp(KeyCode key) { state_.keyUp(key); }
    void setMousePosition(int x, int y) { state_.setMousePosition(x, y); }
    void setMouseButton(MouseButton button, bool down) {
        state_.setMouseButton(button, down);
    }
    void addMouseWheel(double delta) { state_.addMouseWheel(delta); }
    void setTouch(int index, int x, int y, bool active) {
        state_.setTouch(index, x, y, active);
    }

    // ---- Gamepad events ----

    void setGamepadButton(int index, GamepadButton button, bool down) {
        if (index < 0 || index >= maxGamepads) return;
        auto& gp = gamepads_[index];
        auto idx = static_cast<std::size_t>(button);
        if (idx >= gp.buttons.size()) return;

        bool was = gp.buttons[idx];
        gp.buttons[idx] = down;
        if (down && !was) gp.buttonsPressed[idx] = true;
        if (!down && was) gp.buttonsReleased[idx] = true;
    }

    void setGamepadStick(int index, bool isLeft, float x, float y) {
        if (index < 0 || index >= maxGamepads) return;
        auto& gp = gamepads_[index];
        if (isLeft) {
            gp.leftStickX = x;
            gp.leftStickY = y;
        } else {
            gp.rightStickX = x;
            gp.rightStickY = y;
        }
    }

    void setGamepadTrigger(int index, bool isLeft, float value) {
        if (index < 0 || index >= maxGamepads) return;
        auto& gp = gamepads_[index];
        if (isLeft) {
            gp.leftTrigger = value;
        } else {
            gp.rightTrigger = value;
        }
    }

    // ---- Frame management ----

    // Clears per-frame edge-detection state. Call once per frame after
    // all events have been processed.
    void clearFrame() {
        state_.clearFrame();
        inputMap_.end_frame();
        for (auto& gp : gamepads_) {
            gp.clearFrame();
        }
    }

    // ---- Raw state access ----

    const InputState& state() const { return state_; }
    InputState& state() { return state_; }

    const GamepadState& gamepad(int index) const {
        if (index < 0 || index >= maxGamepads) return emptyGamepad;
        return gamepads_[index];
    }

    GamepadState& gamepad(int index) {
        return gamepads_[index < 0 ? 0 : (index >= maxGamepads ? maxGamepads - 1 : index)];
    }

    // ---- Named action queries (keyboard) ----

    void bindAction(const std::string& action, KeyCode key) {
        actionMapping_.bind(action, key);
    }

    bool isActionDown(const std::string& action) const {
        return actionMapping_.isActionDown(action, state_);
    }

    // ---- Multi-binding queries (keyboard, mouse, gamepad) ----

    void addAction(const std::string& action) {
        inputMap_.add_action(action);
    }

    void bindInput(const std::string& action, const InputAction& binding) {
        inputMap_.bind(action, binding);
    }

    void unbindInput(const std::string& action, const InputAction& binding) {
        inputMap_.unbind(action, binding);
    }

    bool hasAction(const std::string& action) const {
        return inputMap_.has_action(action);
    }

    void clearAction(const std::string& action) {
        inputMap_.clear_action(action);
    }

    // Press a key through the input map (simulates a key event for
    // testing / replay systems).
    void pressInput(const InputAction& binding) {
        inputMap_._press_input(binding);
    }

    // Query whether any binding for an action is currently held down.
    bool isInputActionDown(const std::string& action) const {
        return inputMap_.is_action_pressed(action);
    }

    // Query whether any binding for an action was just pressed this frame.
    bool isInputActionPressed(const std::string& action) const {
        return inputMap_.is_action_just_pressed(action);
    }

    // ---- Gamepad action queries ----

    // Checks if a gamepad button is down on the given device.
    bool isGamepadButtonDown(int index, GamepadButton button) const {
        if (index < 0 || index >= maxGamepads) return false;
        return gamepads_[index].buttons[static_cast<std::size_t>(button)];
    }

    // Checks if a gamepad button was pressed this frame (edge detection).
    bool isGamepadButtonPressed(int index, GamepadButton button) const {
        if (index < 0 || index >= maxGamepads) return false;
        return gamepads_[index].buttonsPressed[static_cast<std::size_t>(button)];
    }

    // Checks if a gamepad button was released this frame.
    bool isGamepadButtonReleased(int index, GamepadButton button) const {
        if (index < 0 || index >= maxGamepads) return false;
        return gamepads_[index].buttonsReleased[static_cast<std::size_t>(button)];
    }

    // Returns the number of connected gamepads.
    int connectedGamepads() const;

    // Sets a gamepad as connected/disconnected.
    void setGamepadConnected(int index, bool connected);

    static constexpr int maxGamepads = 4;

private:
    InputState state_;
    ActionMapping actionMapping_;
    InputMap inputMap_;
    std::array<GamepadState, maxGamepads> gamepads_{};
    std::array<bool, maxGamepads> gamepadConnected_{
        false, false, false, false};

    static inline GamepadState emptyGamepad{};
};

// ============================================================================
// Inline implementations
// ============================================================================

inline int InputManager::connectedGamepads() const {
    int count = 0;
    for (bool connected : gamepadConnected_) {
        if (connected) ++count;
    }
    return count;
}

inline void InputManager::setGamepadConnected(int index, bool connected) {
    if (index >= 0 && index < maxGamepads) {
        gamepadConnected_[index] = connected;
    }
}

} // namespace fm
