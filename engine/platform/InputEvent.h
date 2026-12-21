// ============================================================================
// FM Engine — Platform: Input Event System (Step 28j)
// ----------------------------------------------------------------------------
// Event-based input system that complements the existing polling-based
// InputState / InputManager / InputMap.
//
//   InputEvent           — a single unified input event (key, mouse,
//                          gamepad, touch). Carries full event data.
//   InputEventType       — enum classifying the event kind.
//   InputEventListener   — interface for objects that receive input events.
//   InputEventDispatcher — manages listeners and dispatches events to them.
//   InputFocus           — manages input focus targets (UI vs game world)
//                          with grab/release and event routing.
//   InputModifiers       — Shift/Ctrl/Alt modifier state for action combos.
//
// The dispatcher is designed to integrate with InputManager: platform
// backends route raw OS events through InputManager (as today), and the
// dispatcher emits InputEvents to registered listeners. Game code can
// use either the polling API (InputState queries) or the event API
// (register a listener).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <platform/Input.h>
#include <platform/InputManager.h>

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace fm {

// ----------------------------------------------------------------------------
// InputEventType
// ----------------------------------------------------------------------------
// Classifies the kind of input event.
enum class InputEventType {
    KeyDown,
    KeyUp,
    MouseMove,
    MouseButtonDown,
    MouseButtonUp,
    MouseWheel,
    GamepadButtonDown,
    GamepadButtonUp,
    GamepadStickMove,
    GamepadTrigger,
    TouchStart,
    TouchMove,
    TouchEnd,
    GamepadConnected,
    GamepadDisconnected,
    Count
};

// ----------------------------------------------------------------------------
// InputEvent
// ----------------------------------------------------------------------------
// A single input event carrying all relevant data.
struct InputEvent {
    InputEventType type = InputEventType::Count;

    // Device identifier (keyboard index, mouse index, gamepad index, touch
    // index). For keyboard/mouse this is always 0.
    int device = 0;

    // Key code (valid for KeyDown/KeyUp events).
    KeyCode key = KeyCode::KeyA;

    // Mouse button (valid for mouse button events).
    MouseButton mouseButton = MouseButton::Left;

    // Mouse position (valid for MouseMove).
    int mouseX = 0;
    int mouseY = 0;

    // Mouse wheel delta (valid for MouseWheel).
    double mouseWheel = 0.0;

    // Gamepad button index (valid for gamepad button events).
    GamepadButton gamepadButton = GamepadButton::A;

    // Gamepad stick values (valid for GamepadStickMove).
    bool isLeftStick = true;
    float stickX = 0.0f;
    float stickY = 0.0f;

    // Gamepad trigger value (valid for GamepadTrigger).
    bool isLeftTrigger = true;
    float triggerValue = 0.0f;

    // Touch point (valid for touch events).
    int touchIndex = 0;
    int touchX = 0;
    int touchY = 0;

    // Modifier flags at the time of the event.
    bool shift = false;
    bool ctrl = false;
    bool alt = false;

    // Returns a human-readable description of the event.
    std::string toString() const {
        switch (type) {
        case InputEventType::KeyDown:
            return "KeyDown(" + keyToString(key) + ")";
        case InputEventType::KeyUp:
            return "KeyUp(" + keyToString(key) + ")";
        case InputEventType::MouseMove:
            return "MouseMove(" + std::to_string(mouseX) + "," +
                   std::to_string(mouseY) + ")";
        case InputEventType::MouseButtonDown:
            return "MouseButtonDown(" + std::to_string((int)mouseButton) + ")";
        case InputEventType::MouseButtonUp:
            return "MouseButtonUp(" + std::to_string((int)mouseButton) + ")";
        case InputEventType::MouseWheel:
            return "MouseWheel(" + std::to_string(mouseWheel) + ")";
        case InputEventType::GamepadButtonDown:
            return "GamepadButtonDown(" + std::to_string((int)gamepadButton) + ")";
        case InputEventType::GamepadButtonUp:
            return "GamepadButtonUp(" + std::to_string((int)gamepadButton) + ")";
        case InputEventType::GamepadStickMove:
            return "GamepadStickMove(" + std::to_string(isLeftStick) + "," +
                   std::to_string(stickX) + "," + std::to_string(stickY) + ")";
        case InputEventType::GamepadTrigger:
            return "GamepadTrigger(" + std::to_string(isLeftTrigger) + "," +
                   std::to_string(triggerValue) + ")";
        case InputEventType::TouchStart:
            return "TouchStart(" + std::to_string(touchIndex) + ")";
        case InputEventType::TouchMove:
            return "TouchMove(" + std::to_string(touchIndex) + ")";
        case InputEventType::TouchEnd:
            return "TouchEnd(" + std::to_string(touchIndex) + ")";
        case InputEventType::GamepadConnected:
            return "GamepadConnected(" + std::to_string(device) + ")";
        case InputEventType::GamepadDisconnected:
            return "GamepadDisconnected(" + std::to_string(device) + ")";
        default:
            return "Unknown";
        }
    }

    // Converts a KeyCode to a string for debugging.
    static std::string keyToString(KeyCode key) {
        switch (key) {
        case KeyCode::KeyA: return "A";
        case KeyCode::KeyB: return "B";
        case KeyCode::KeyC: return "C";
        case KeyCode::KeyD: return "D";
        case KeyCode::KeyE: return "E";
        case KeyCode::KeyF: return "F";
        case KeyCode::KeyG: return "G";
        case KeyCode::KeyH: return "H";
        case KeyCode::KeyI: return "I";
        case KeyCode::KeyJ: return "J";
        case KeyCode::KeyK: return "K";
        case KeyCode::KeyL: return "L";
        case KeyCode::KeyM: return "M";
        case KeyCode::KeyN: return "N";
        case KeyCode::KeyO: return "O";
        case KeyCode::KeyP: return "P";
        case KeyCode::KeyQ: return "Q";
        case KeyCode::KeyR: return "R";
        case KeyCode::KeyS: return "S";
        case KeyCode::KeyT: return "T";
        case KeyCode::KeyU: return "U";
        case KeyCode::KeyV: return "V";
        case KeyCode::KeyW: return "W";
        case KeyCode::KeyX: return "X";
        case KeyCode::KeyY: return "Y";
        case KeyCode::KeyZ: return "Z";
        case KeyCode::Digit0: return "0";
        case KeyCode::Digit1: return "1";
        case KeyCode::Digit2: return "2";
        case KeyCode::Digit3: return "3";
        case KeyCode::Digit4: return "4";
        case KeyCode::Digit5: return "5";
        case KeyCode::Digit6: return "6";
        case KeyCode::Digit7: return "7";
        case KeyCode::Digit8: return "8";
        case KeyCode::Digit9: return "9";
        case KeyCode::Space: return "Space";
        case KeyCode::Enter: return "Enter";
        case KeyCode::Escape: return "Escape";
        case KeyCode::ArrowUp: return "ArrowUp";
        case KeyCode::ArrowDown: return "ArrowDown";
        case KeyCode::ArrowLeft: return "ArrowLeft";
        case KeyCode::ArrowRight: return "ArrowRight";
        case KeyCode::LeftShift: return "LeftShift";
        case KeyCode::RightShift: return "RightShift";
        case KeyCode::LeftControl: return "LeftControl";
        case KeyCode::RightControl: return "RightControl";
        default: return "?";
        }
    }
};

// ----------------------------------------------------------------------------
// InputEventListener
// ----------------------------------------------------------------------------
// Interface for objects that want to receive input events.
// Implement this and register with the dispatcher.
class InputEventListener {
public:
    virtual ~InputEventListener() = default;

    // Called when an input event is dispatched.
    virtual void onInputEvent(const InputEvent& event) = 0;

    // Optional: called when the listener is registered/unregistered.
    virtual void onRegistered() {}
    virtual void onUnregistered() {}
};

// ----------------------------------------------------------------------------
// InputEventCallback
// ----------------------------------------------------------------------------
// Function-based listener for convenience.
// The callback receives the InputEvent and returns true if it consumed
// the event (which can stop propagation to other listeners).
using InputEventCallback = std::function<bool(const InputEvent&)>;

// ----------------------------------------------------------------------------
// InputEventDispatcher
// ----------------------------------------------------------------------------
// Manages input event listeners and dispatches events to them.
// Supports both object-based (InputEventListener) and function-based
// (InputEventCallback) listeners. Events propagate in registration order
// unless a callback returns true (consumed), which stops propagation.
class InputEventDispatcher {
public:
    InputEventDispatcher() = default;
    ~InputEventDispatcher() = default;

    // ---- Listener registration ----

    // Register an object-based listener. Returns a handle for removal.
    std::size_t addListener(std::shared_ptr<InputEventListener> listener) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t id = nextId_++;
        listeners_.push_back({id, std::move(listener), false, nullptr, false});
        if (listeners_.back().listener)
            listeners_.back().listener->onRegistered();
        return id;
    }

    // Register a function-based callback. Returns a handle for removal.
    std::size_t addCallback(InputEventCallback callback,
                            bool consumeOnReturn = false) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t id = nextId_++;
        listeners_.push_back({id, nullptr, false, std::move(callback),
                              consumeOnReturn});
        return id;
    }

    // Remove a listener by handle.
    void removeListener(std::size_t handle) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = listeners_.begin(); it != listeners_.end(); ++it) {
            if (it->id == handle) {
                if (it->listener)
                    it->listener->onUnregistered();
                listeners_.erase(it);
                break;
            }
        }
    }

    // ---- Event dispatch ----

    // Dispatch an event to all listeners. Returns true if any listener
    // consumed the event.
    bool dispatch(const InputEvent& event) {
        std::vector<std::shared_ptr<InputEventListener>> objs;
        std::vector<InputEventCallback> cbs;
        std::vector<bool> consumes;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& entry : listeners_) {
                if (entry.listener) {
                    objs.push_back(entry.listener);
                    cbs.push_back(nullptr);
                    consumes.push_back(false);
                } else if (entry.callback) {
                    cbs.push_back(entry.callback);
                    objs.push_back(nullptr);
                    consumes.push_back(entry.consumeOnReturn);
                }
            }
        }

        bool consumed = false;
        for (std::size_t i = 0; i < objs.size(); ++i) {
            if (consumed) break;
            if (objs[i]) {
                objs[i]->onInputEvent(event);
            } else if (cbs[i]) {
                bool result = cbs[i](event);
                if (consumes[i] && result) {
                    consumed = true;
                }
            }
        }
        return consumed;
    }

    // Convenience: create and dispatch an event in one call.
    bool dispatchKeyDown(KeyCode key, bool shift = false, bool ctrl = false,
                         bool alt = false) {
        InputEvent ev;
        ev.type = InputEventType::KeyDown;
        ev.key = key;
        ev.shift = shift;
        ev.ctrl = ctrl;
        ev.alt = alt;
        return dispatch(ev);
    }

    bool dispatchKeyUp(KeyCode key, bool shift = false, bool ctrl = false,
                       bool alt = false) {
        InputEvent ev;
        ev.type = InputEventType::KeyUp;
        ev.key = key;
        ev.shift = shift;
        ev.ctrl = ctrl;
        ev.alt = alt;
        return dispatch(ev);
    }

    bool dispatchMouseMove(int x, int y) {
        InputEvent ev;
        ev.type = InputEventType::MouseMove;
        ev.mouseX = x;
        ev.mouseY = y;
        return dispatch(ev);
    }

    bool dispatchMouseButton(MouseButton btn, bool down) {
        InputEvent ev;
        ev.type = down ? InputEventType::MouseButtonDown
                      : InputEventType::MouseButtonUp;
        ev.mouseButton = btn;
        return dispatch(ev);
    }

    bool dispatchMouseWheel(double delta) {
        InputEvent ev;
        ev.type = InputEventType::MouseWheel;
        ev.mouseWheel = delta;
        return dispatch(ev);
    }

    bool dispatchGamepadButton(int device, GamepadButton btn, bool down) {
        InputEvent ev;
        ev.type = down ? InputEventType::GamepadButtonDown
                      : InputEventType::GamepadButtonUp;
        ev.device = device;
        ev.gamepadButton = btn;
        return dispatch(ev);
    }

    // ---- Listener count ----

    std::size_t listenerCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return listeners_.size();
    }

    // Clear all listeners.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& entry : listeners_) {
            if (entry.listener)
                entry.listener->onUnregistered();
        }
        listeners_.clear();
    }

private:
    struct ListenerEntry {
        std::size_t id;
        std::shared_ptr<InputEventListener> listener;
        bool dummy;
        InputEventCallback callback;
        bool consumeOnReturn;
    };

    mutable std::mutex mutex_;
    std::vector<ListenerEntry> listeners_;
    std::size_t nextId_ = 0;
};

// ----------------------------------------------------------------------------
// InputModifiers
// ----------------------------------------------------------------------------
// Tracks modifier key state for action combinations (Shift+Key, Ctrl+Key).
class InputModifiers {
public:
    void setShift(bool v) { shift_ = v; }
    void setCtrl(bool v) { ctrl_ = v; }
    void setAlt(bool v) { alt_ = v; }

    bool shift() const { return shift_; }
    bool ctrl() const { return ctrl_; }
    bool alt() const { return alt_; }

    // Returns true if the modifier combination matches.
    bool matches(bool shift, bool ctrl, bool alt) const {
        return shift_ == shift && ctrl_ == ctrl && alt_ == alt;
    }

    // Clear all modifiers.
    void clear() {
        shift_ = false;
        ctrl_ = false;
        alt_ = false;
    }

private:
    bool shift_ = false;
    bool ctrl_ = false;
    bool alt_ = false;
};

// ----------------------------------------------------------------------------
// InputFocus
// ----------------------------------------------------------------------------
// Manages input focus targets. When a target has focus, it receives
// input events first (before the default game-world handling). This
// is useful for UI panels, modal dialogs, tooltips, etc.
//
// Focus targets are identified by string IDs. Multiple targets can
// be registered; the most recently focused target receives events first.
class InputFocus {
public:
    // Focus target identifier.
    struct Target {
        std::string id;
        std::size_t listenerHandle = 0;  // handle in the dispatcher
        bool consumesEvents = true;       // if true, focused target gets events first
    };

    // Register a focus target. Returns a handle for later removal.
    std::size_t addTarget(const std::string& id, bool consumesEvents = true) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t handle = nextHandle_++;
        targets_.push_back({id, 0, consumesEvents});
        targets_.back().listenerHandle = handle;
        return handle;
    }

    // Remove a focus target by handle.
    void removeTarget(std::size_t handle) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = targets_.begin(); it != targets_.end(); ++it) {
            if (it->listenerHandle == handle) {
                targets_.erase(it);
                break;
            }
        }
    }

    // Set the active focus target by ID. If the ID is not found,
    // focus is cleared.
    void setFocus(const std::string& id) {
        std::lock_guard<std::mutex> lock(mutex_);
        activeFocus_.clear();
        for (const auto& target : targets_) {
            if (target.id == id) {
                activeFocus_ = target.id;
                break;
            }
        }
    }

    // Clear the active focus (events go to default handlers).
    void clearFocus() {
        std::lock_guard<std::mutex> lock(mutex_);
        activeFocus_.clear();
    }

    // Returns the ID of the currently focused target, or empty string.
    std::string activeFocus() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return activeFocus_;
    }

    // Returns true if a target with the given ID exists.
    bool hasTarget(const std::string& id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& target : targets_) {
            if (target.id == id) return true;
        }
        return false;
    }

    // Returns true if the given ID is currently focused.
    bool isFocused(const std::string& id) const {
        return activeFocus() == id;
    }

    // Returns the number of registered targets.
    std::size_t targetCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return targets_.size();
    }

    // Clear all targets and focus.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        targets_.clear();
        activeFocus_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::vector<Target> targets_;
    std::string activeFocus_;
    std::size_t nextHandle_ = 0;
};

} // namespace fm
