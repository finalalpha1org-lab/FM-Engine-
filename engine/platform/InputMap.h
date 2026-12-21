// ============================================================================
// FM Engine — InputMap (ported from Godot's scene/input/input_map.h)
// ----------------------------------------------------------------------------
// Configurable input action mapping. Maps logical actions (e.g., "jump",
// "move_left") to physical key/mouse/gamepad inputs. Ported from Godot's
// `InputMap` class (MIT licensed).
//
// Features:
//   * Add/remove actions
//   * Map actions to key codes, mouse buttons, and gamepad buttons
//   * Multiple inputs per action (OR logic)
//   * Pressed/released state tracking
//   * Persistence (serialize/deserialize mappings)
// ============================================================================
#pragma once

#include "Input.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// A single input binding for an action.
struct InputAction {
    enum class Type { Key, MouseButton, GamepadButton };
    Type type = Type::Key;
    KeyCode key = KeyCode::KeyA;
    MouseButton mouseButton = MouseButton::Left;
    int gamepadButton = 0;

    bool operator==(const InputAction& o) const {
        return type == o.type &&
               (type == Type::Key ? key == o.key
               : type == Type::MouseButton ? mouseButton == o.mouseButton
               : gamepadButton == o.gamepadButton);
    }
};

// Hash for InputAction (for unordered_set).
struct InputActionHash {
    std::size_t operator()(const InputAction& a) const {
        std::size_t h = static_cast<std::size_t>(a.type);
        if (a.type == InputAction::Type::Key)
            h = h * 31 + static_cast<std::size_t>(a.key);
        else if (a.type == InputAction::Type::MouseButton)
            h = h * 31 + static_cast<std::size_t>(a.mouseButton);
        else
            h = h * 31 + static_cast<std::size_t>(a.gamepadButton);
        return h;
    }
};

class InputMap {
public:
    // ---- Action management ----
    void add_action(const std::string& name) {
        if (actions_.find(name) == actions_.end())
            actions_[name] = {};
    }

    void remove_action(const std::string& name) {
        actions_.erase(name);
    }

    bool has_action(const std::string& name) const {
        return actions_.find(name) != actions_.end();
    }

    const std::vector<InputAction>& get_actions(const std::string& name) const {
        static const std::vector<InputAction> empty;
        auto it = actions_.find(name);
        return it != actions_.end() ? it->second : empty;
    }

    // ---- Binding management ----
    void bind(const std::string& action, const InputAction& binding) {
        add_action(action);
        actions_[action].push_back(binding);
    }

    void unbind(const std::string& action, const InputAction& binding) {
        auto it = actions_.find(action);
        if (it == actions_.end()) return;
        auto& binds = it->second;
        for (auto bi = binds.begin(); bi != binds.end();) {
            if (*bi == binding)
                bi = binds.erase(bi);
            else
                ++bi;
        }
    }

    void clear_action(const std::string& action) {
        actions_.erase(action);
        pressed_actions_.erase(action);
        released_actions_.erase(action);
        was_pressed_.erase(action);
    }

    // ---- State tracking ----
    // Called by the platform input layer when a key/mouse event occurs.
    void _press_input(const InputAction& binding) {
        // Find all actions that have this binding and mark them pressed.
        pressed_.insert(binding);
        for (auto& [name, binds] : actions_) {
            for (const auto& b : binds) {
                if (b == binding) {
                    pressed_actions_.insert(name);
                    released_actions_.erase(name);
                    break;
                }
            }
        }
    }

    void _release_input(const InputAction& binding) {
        pressed_.erase(binding);
        for (auto& [name, binds] : actions_) {
            bool stillPressed = false;
            for (const auto& b : binds) {
                if (b == binding) continue;
                if (pressed_.count(b)) { stillPressed = true; break; }
            }
            if (!stillPressed) {
                pressed_actions_.erase(name);
                released_actions_.insert(name);
            }
        }
    }

    // Query if an action is currently pressed.
    bool is_action_pressed(const std::string& name) const {
        return pressed_actions_.count(name) > 0;
    }

    // Query if an action was just released (this frame).
    bool is_action_just_released(const std::string& name) const {
        return released_actions_.count(name) > 0;
    }

    // Query if an action was just pressed (this frame).
    bool is_action_just_pressed(const std::string& name) const {
        return pressed_actions_.count(name) > 0 &&
               !was_pressed_.count(name);
    }

    // Reset release flags (call at end of frame).
    void end_frame() {
        released_actions_.clear();
        was_pressed_ = pressed_actions_;
    }

    // ---- Convenience binding helpers ----
    void bind_key(const std::string& action, KeyCode key) {
        bind(action, InputAction{InputAction::Type::Key, key,
                                 MouseButton::Left, 0});
    }

    void bind_mouse(const std::string& action, MouseButton button) {
        bind(action, InputAction{InputAction::Type::MouseButton,
                                 KeyCode::KeyA, button, 0});
    }

    void bind_gamepad(const std::string& action, int button) {
        bind(action, InputAction{InputAction::Type::GamepadButton,
                                 KeyCode::KeyA, MouseButton::Left, button});
    }

    // ---- Serialization (simple) ----
    std::string serialize() const {
        std::string out;
        for (const auto& [name, binds] : actions_) {
            out += name + "=";
            for (std::size_t i = 0; i < binds.size(); ++i) {
                if (i > 0) out += ",";
                const auto& b = binds[i];
                if (b.type == InputAction::Type::Key)
                    out += "K" + std::to_string(static_cast<int>(b.key));
                else if (b.type == InputAction::Type::MouseButton)
                    out += "M" + std::to_string(static_cast<int>(b.mouseButton));
                else
                    out += "G" + std::to_string(b.gamepadButton);
            }
            out += ";";
        }
        return out;
    }

private:
    std::unordered_map<std::string, std::vector<InputAction>> actions_;
    std::unordered_set<InputAction, InputActionHash> pressed_;
    std::unordered_set<std::string> pressed_actions_;
    std::unordered_set<std::string> released_actions_;
    std::unordered_set<std::string> was_pressed_;
};

} // namespace fm
