#pragma once
#include <map>
#include <string>
#include <unordered_map>

// FM Engine platform input state system.
//
// InputState holds the raw current input state (keyboard, mouse, touch).
// Platform backends fill it from OS events; the engine reads it and
// passes it to ActionMapping for named gameplay actions.

namespace fm {

// Common key codes.
enum class KeyCode {
    KeyA, KeyB, KeyC, KeyD, KeyE, KeyF, KeyG, KeyH, KeyI, KeyJ,
    KeyK, KeyL, KeyM, KeyN, KeyO, KeyP, KeyQ, KeyR, KeyS, KeyT,
    KeyU, KeyV, KeyW, KeyX, KeyY, KeyZ,
    Digit0, Digit1, Digit2, Digit3, Digit4, Digit5,
    Digit6, Digit7, Digit8, Digit9,
    Space, Enter, Escape,
    ArrowUp, ArrowDown, ArrowLeft, ArrowRight,
    LeftShift, RightShift, LeftControl, RightControl
};

enum class MouseButton {
    Left,
    Right,
    Middle
};

struct TouchPoint {
    int x = 0;
    int y = 0;
    bool active = false;
};

class InputState {
public:
    // ---- Keyboard ----
    void keyDown(KeyCode key) {
        auto it = keys_.find(key);
        if (it != keys_.end() && it->second) return; // already down
        keys_[key] = true;
        keysPressed_[key] = true;
    }
    void keyUp(KeyCode key) {
        auto it = keys_.find(key);
        if (it == keys_.end() || !it->second) return; // not down
        keys_[key] = false;
        keysReleased_[key] = true;
    }
    bool isKeyDown(KeyCode key) const {
        auto it = keys_.find(key);
        return it != keys_.end() && it->second;
    }
    // Edge detection: true only on the frame the key transitioned to down.
    bool isKeyPressed(KeyCode key) const {
        auto it = keysPressed_.find(key);
        return it != keysPressed_.end() && it->second;
    }
    // Edge detection: true only on the frame the key transitioned to up.
    bool isKeyReleased(KeyCode key) const {
        auto it = keysReleased_.find(key);
        return it != keysReleased_.end() && it->second;
    }

    // ---- Mouse ----
    void setMousePosition(int x, int y) { mouseX_ = x; mouseY_ = y; }
    void setMouseButton(MouseButton button, bool down) {
        int idx = static_cast<int>(button);
        bool was = mouseButtons_[idx];
        mouseButtons_[idx] = down;
        if (down && !was) mouseButtonsPressed_[idx] = true;
        if (!down && was) mouseButtonsReleased_[idx] = true;
    }
    bool isMouseButtonDown(MouseButton button) const {
        return mouseButtons_.at(static_cast<int>(button));
    }
    bool isMouseButtonPressed(MouseButton button) const {
        auto it = mouseButtonsPressed_.find(static_cast<int>(button));
        return it != mouseButtonsPressed_.end() && it->second;
    }
    bool isMouseButtonReleased(MouseButton button) const {
        auto it = mouseButtonsReleased_.find(static_cast<int>(button));
        return it != mouseButtonsReleased_.end() && it->second;
    }
    void addMouseWheel(double delta) { mouseWheel_ += delta; }
    double mouseWheel() const { return mouseWheel_; }
    int mouseX() const { return mouseX_; }
    int mouseY() const { return mouseY_; }

    // ---- Touch ----
    void setTouch(int index, int x, int y, bool active) {
        touches_[index] = TouchPoint{x, y, active};
    }
    bool isTouchActive(int index) const {
        auto it = touches_.find(index);
        return it != touches_.end() && it->second.active;
    }
    int touchX(int index) const {
        auto it = touches_.find(index);
        return it != touches_.end() ? it->second.x : 0;
    }
    int touchY(int index) const {
        auto it = touches_.find(index);
        return it != touches_.end() ? it->second.y : 0;
    }

    // Clears the whole state, ready for the next frame's events.
    void clearFrame() {
        keysPressed_.clear();
        keysReleased_.clear();
        mouseButtonsPressed_.clear();
        mouseButtonsReleased_.clear();
        // Note: keys_ and mouseButtons_ persist across frames (held state).
        // clearFrame() only clears the per-frame edge-detection state.
        mouseWheel_ = 0.0;
        touches_.clear();
    }

private:
    std::unordered_map<KeyCode, bool> keys_;
    std::unordered_map<KeyCode, bool> keysPressed_;
    std::unordered_map<KeyCode, bool> keysReleased_;
    int mouseX_ = 0;
    int mouseY_ = 0;
    std::map<int, bool> mouseButtons_ = {{0, false}, {1, false}, {2, false}};
    std::map<int, bool> mouseButtonsPressed_;
    std::map<int, bool> mouseButtonsReleased_;
    double mouseWheel_ = 0.0;
    std::map<int, TouchPoint> touches_;
};

// Maps named gameplay actions ("jump", "move_forward", ...) to keys and
// checks them against the current input state.
class ActionMapping {
public:
    void bind(const std::string& action, KeyCode key) {
        bindings_[action] = key;
    }

    bool isActionDown(const std::string& action, const InputState& state) const {
        auto it = bindings_.find(action);
        if (it == bindings_.end()) return false;
        return state.isKeyDown(it->second);
    }

private:
    std::unordered_map<std::string, KeyCode> bindings_;
};

} // namespace fm
