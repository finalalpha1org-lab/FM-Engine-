// ============================================================================
// FM Engine — Platform: Input Rebinder System (Step 27l)
// ----------------------------------------------------------------------------
// A runtime input rebinding system that lets users remap gameplay
// actions to different keys, mouse buttons, and gamepad buttons.
// Builds on InputMap to provide:
//
//   InputRebindAction  — a single rebind operation: which action to
//                        rebind, the old binding, and the new binding.
//   InputRebinder      — manages rebind sessions: start/stop listening
//                        for a new input, apply rebinds, reset to
//                        defaults, and serialize/deserialize the
//                        custom binding configuration.
//
// The rebinder is UI-agnostic: it exposes startRebind() to begin
// listening for the next input event, and applyRebind() to commit
// the captured input to an action. A UI system (like RuntimeUI)
// calls these methods when the user initiates a rebind.
//
// No engine systems are modified — this is a new platform-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "platform/Input.h"
#include "platform/InputMap.h"

namespace fm {

// ============================================================================
// InputRebindAction — a single rebind record
// ============================================================================

// Records a single rebind operation: the action being rebound, the
// old binding (for undo), and the new binding.
struct InputRebindAction {
    std::string actionName;
    InputAction oldBinding;
    InputAction newBinding;
    bool success = false;  // true if the rebind was applied

    InputRebindAction() = default;
    InputRebindAction(const std::string& name, InputAction oldB, InputAction newB)
        : actionName(name), oldBinding(oldB), newBinding(newB) {}
};

// ============================================================================
// InputRebinder — runtime input rebinding manager
// ============================================================================

// Manages input rebind sessions. A rebind session captures the next
// key/mouse/gamepad input event and applies it as a new binding for
// a specified action. Supports resetting to defaults, undoing the
// last rebind, and serializing custom bindings.
class InputRebinder {
public:
    explicit InputRebinder(InputMap* inputMap) : inputMap_(inputMap) {}

    // ---- Rebind session ----

    // Starts a rebind session for the given action. The next input
    // event captured by captureInput() will be bound to this action.
    // Returns true if the session started (action exists).
    bool startRebind(const std::string& actionName);

    // Stops the current rebind session without applying.
    void stopRebind();

    // Checks if a rebind session is active.
    bool isRebinding() const { return rebinding_; }

    // Gets the action currently being rebound, or empty string.
    const std::string& rebindingAction() const { return rebindingAction_; }

    // Captures the next input event. If a rebind session is active,
    // binds the captured input to the action and ends the session.
    // Returns true if a rebind was applied.
    bool captureInput(const InputAction& input);

    // Captures a key press during a rebind session.
    bool captureKey(KeyCode key);

    // Captures a mouse button press during a rebind session.
    bool captureMouseButton(MouseButton button);

    // Captures a gamepad button press during a rebind session.
    bool captureGamepadButton(int button);

    // ---- Apply / Undo ----

    // Applies a rebind manually (without a capture session). Removes
    // the old binding and adds the new one.
    bool applyRebind(const std::string& actionName, const InputAction& newBinding);

    // Removes the specified binding from an action.
    bool unbindInput(const std::string& actionName, const InputAction& binding);

    // Undoes the last applied rebind (restores the old binding).
    bool undoLastRebind();

    // Restores all actions to their default bindings (clears custom).
    void resetToDefaults();

    // ---- History ----

    // Returns the rebind history (most recent first).
    const std::vector<InputRebindAction>& rebindHistory() const { return history_; }

    // Clears the rebind history.
    void clearHistory() { history_.clear(); }

    // ---- Serialization ----

    // Serializes the current custom bindings to a JSON string.
    // Only includes actions that have at least one custom binding.
    std::string saveCustomBindings() const;

    // Loads custom bindings from a JSON string. Clears existing
    // custom bindings before applying.
    bool loadCustomBindings(const std::string& jsonText);

    // ---- Defaults ----

    // Sets the default bindings for an action (stored for reset).
    void setDefaultBindings(const std::string& actionName,
                            const std::vector<InputAction>& bindings);

    // Gets the default bindings for an action.
    const std::vector<InputAction>& getDefaultBindings(const std::string& actionName) const;

    // Gets all default action names.
    std::vector<std::string> defaultActionNames() const;

    // ---- Query ----

    // Returns the bindings for an action (from the live InputMap).
    const std::vector<InputAction>& getBindings(const std::string& actionName) const;

    // Checks if a binding is currently assigned to an action.
    bool isBound(const std::string& actionName, const InputAction& binding) const;

private:
    InputMap* inputMap_;

    bool rebinding_ = false;
    std::string rebindingAction_;
    InputAction pendingOldBinding_;

    std::vector<InputRebindAction> history_;

    // Default bindings (for reset).
    std::map<std::string, std::vector<InputAction>> defaultBindings_;

    // Custom bindings (saved/loaded).
    std::map<std::string, std::vector<InputAction>> customBindings_;

    mutable std::mutex mutex_;

    void recordRebind(const InputRebindAction& action);
};

} // namespace fm
