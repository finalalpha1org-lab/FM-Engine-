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
    void keyDown(KeyCode key) { keys_[key] = true; }
    void keyUp(KeyCode key) { keys_[key] = false; }
    bool isKeyDown(KeyCode key) const {
        auto it = keys_.find(key);
        return it != keys_.end() && it->second;
    }

    // ---- Mouse ----
    void setMousePosition(int x, int y) { mouseX_ = x; mouseY_ = y; }
    void setMouseButton(MouseButton button, bool down) {
        mouseButtons_[static_cast<int>(button)] = down;
    }
    bool isMouseButtonDown(MouseButton button) const {
        return mouseButtons_.at(static_cast<int>(button));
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
        keys_.clear();
        mouseButtons_[0] = false;
        mouseButtons_[1] = false;
        mouseButtons_[2] = false;
        mouseWheel_ = 0.0;
        touches_.clear();
    }

private:
    std::unordered_map<KeyCode, bool> keys_;
    int mouseX_ = 0;
    int mouseY_ = 0;
    std::map<int, bool> mouseButtons_ = {{0, false}, {1, false}, {2, false}};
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
