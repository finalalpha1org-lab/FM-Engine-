// ============================================================================
// FM Engine — Platform: Input Rebinder Implementation (Step 27l)
// ============================================================================

#include "platform/InputRebinder.h"

#include "shared/Json.h"

namespace fm {

// ============================================================================
// InputRebinder
// ============================================================================

bool InputRebinder::startRebind(const std::string& actionName) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inputMap_->has_action(actionName)) return false;

    rebinding_ = true;
    rebindingAction_ = actionName;

    // Save the first binding as the old binding (for undo).
    auto bindings = inputMap_->get_actions(actionName);
    if (!bindings.empty()) {
        pendingOldBinding_ = bindings[0];
    } else {
        pendingOldBinding_ = InputAction{};
    }
    return true;
}

void InputRebinder::stopRebind() {
    std::lock_guard<std::mutex> lock(mutex_);
    rebinding_ = false;
    rebindingAction_.clear();
}

bool InputRebinder::captureInput(const InputAction& input) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!rebinding_) return false;

    InputRebindAction record(rebindingAction_, pendingOldBinding_, input);
    record.success = true;

    // Remove old binding, add new one.
    inputMap_->unbind(rebindingAction_, pendingOldBinding_);
    inputMap_->bind(rebindingAction_, input);

    history_.push_back(record);

    rebinding_ = false;
    rebindingAction_.clear();
    return true;
}

bool InputRebinder::captureKey(KeyCode key) {
    InputAction action;
    action.type = InputAction::Type::Key;
    action.key = key;
    return captureInput(action);
}

bool InputRebinder::captureMouseButton(MouseButton button) {
    InputAction action;
    action.type = InputAction::Type::MouseButton;
    action.mouseButton = button;
    return captureInput(action);
}

bool InputRebinder::captureGamepadButton(int button) {
    InputAction action;
    action.type = InputAction::Type::GamepadButton;
    action.gamepadButton = button;
    return captureInput(action);
}

bool InputRebinder::applyRebind(const std::string& actionName, const InputAction& newBinding) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inputMap_->has_action(actionName)) return false;

    auto bindings = inputMap_->get_actions(actionName);
    InputAction oldBinding = bindings.empty() ? InputAction{} : bindings[0];

    inputMap_->unbind(actionName, oldBinding);
    inputMap_->bind(actionName, newBinding);

    InputRebindAction record(actionName, oldBinding, newBinding);
    record.success = true;
    history_.push_back(record);

    return true;
}

bool InputRebinder::unbindInput(const std::string& actionName, const InputAction& binding) {
    std::lock_guard<std::mutex> lock(mutex_);
    // Check if the binding exists before unbinding.
    bool wasBound = false;
    for (const auto& b : inputMap_->get_actions(actionName)) {
        if (b == binding) { wasBound = true; break; }
    }
    if (wasBound) {
        inputMap_->unbind(actionName, binding);
    }
    return wasBound;
}

bool InputRebinder::undoLastRebind() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (history_.empty()) return false;

    const InputRebindAction& last = history_.back();
    if (!last.success) {
        history_.pop_back();
        return false;
    }

    // Restore the old binding.
    inputMap_->unbind(last.actionName, last.newBinding);
    inputMap_->bind(last.actionName, last.oldBinding);

    history_.pop_back();
    return true;
}

void InputRebinder::resetToDefaults() {
    std::lock_guard<std::mutex> lock(mutex_);

    // Clear all current bindings and restore defaults.
    for (const auto& [name, defaults] : defaultBindings_) {
        // Remove all current bindings for this action.
        inputMap_->clear_action(name);
        // Add default bindings.
        for (const auto& binding : defaults) {
            inputMap_->bind(name, binding);
        }
    }

    history_.clear();
}

std::string InputRebinder::saveCustomBindings() const {
    std::lock_guard<std::mutex> lock(mutex_);

    std::vector<JsonValue> actions;
    for (const auto& [name, bindings] : customBindings_) {
        JsonValue actionObj = JsonValue::makeObject({});
        // Store bindings as a list of type+value strings.
        std::vector<JsonValue> bindingList;
        for (const auto& b : bindings) {
            std::string typeStr;
            int value = 0;
            if (b.type == InputAction::Type::Key) {
                typeStr = "key";
                value = static_cast<int>(b.key);
            } else if (b.type == InputAction::Type::MouseButton) {
                typeStr = "mouse";
                value = static_cast<int>(b.mouseButton);
            } else {
                typeStr = "gamepad";
                value = b.gamepadButton;
            }
            JsonValue bv = JsonValue::makeObject({
                {"type", JsonValue::makeString(typeStr)},
                {"value", JsonValue::makeNumber(static_cast<double>(value))},
            });
            bindingList.push_back(bv);
        }
        JsonValue actionEntry = JsonValue::makeObject({
            {"name", JsonValue::makeString(name)},
            {"bindings", JsonValue::makeArray(std::move(bindingList))},
        });
        actions.push_back(actionEntry);
    }

    JsonValue root = JsonValue::makeArray(std::move(actions));
    return serializeJson(root);
}

bool InputRebinder::loadCustomBindings(const std::string& jsonText) {
    JsonValue root;
    if (!parseJson(jsonText, root)) return false;
    if (root.type() != JsonValue::Type::Array) return false;

    std::lock_guard<std::mutex> lock(mutex_);
    customBindings_.clear();

    for (const auto& actionEntry : root.asArray()) {
        if (actionEntry.type() != JsonValue::Type::Object) continue;

        std::string name;
        std::vector<InputAction> bindings;

        for (const auto& [key, val] : actionEntry.asObject()) {
            if (key == "name" && val.type() == JsonValue::Type::String) {
                name = val.asString();
            } else if (key == "bindings" && val.type() == JsonValue::Type::Array) {
                for (const auto& bv : val.asArray()) {
                    if (bv.type() != JsonValue::Type::Object) continue;
                    InputAction binding;
                    for (const auto& [bk, bval] : bv.asObject()) {
                        if (bk == "type" && bval.type() == JsonValue::Type::String) {
                            std::string t = bval.asString();
                            if (t == "key") binding.type = InputAction::Type::Key;
                            else if (t == "mouse") binding.type = InputAction::Type::MouseButton;
                            else binding.type = InputAction::Type::GamepadButton;
                        } else if (bk == "value" && bval.type() == JsonValue::Type::Number) {
                            int v = static_cast<int>(bval.asNumber());
                            if (binding.type == InputAction::Type::Key) {
                                binding.key = static_cast<KeyCode>(v);
                            } else if (binding.type == InputAction::Type::MouseButton) {
                                binding.mouseButton = static_cast<MouseButton>(v);
                            } else {
                                binding.gamepadButton = v;
                            }
                        }
                    }
                    bindings.push_back(binding);
                }
            }
        }

        if (!name.empty()) {
            customBindings_[name] = bindings;
            // Apply to the live InputMap.
            inputMap_->clear_action(name);
            for (const auto& b : bindings) {
                inputMap_->bind(name, b);
            }
        }
    }
    return true;
}

void InputRebinder::setDefaultBindings(const std::string& actionName,
                                       const std::vector<InputAction>& bindings) {
    std::lock_guard<std::mutex> lock(mutex_);
    defaultBindings_[actionName] = bindings;
    inputMap_->add_action(actionName);
    for (const auto& b : bindings) {
        inputMap_->bind(actionName, b);
    }
}

const std::vector<InputAction>& InputRebinder::getDefaultBindings(const std::string& actionName) const {
    static const std::vector<InputAction> empty;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = defaultBindings_.find(actionName);
    return it != defaultBindings_.end() ? it->second : empty;
}

std::vector<std::string> InputRebinder::defaultActionNames() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> result;
    result.reserve(defaultBindings_.size());
    for (const auto& [name, _] : defaultBindings_) result.push_back(name);
    return result;
}

const std::vector<InputAction>& InputRebinder::getBindings(const std::string& actionName) const {
    return inputMap_->get_actions(actionName);
}

bool InputRebinder::isBound(const std::string& actionName, const InputAction& binding) const {
    auto bindings = inputMap_->get_actions(actionName);
    for (const auto& b : bindings) {
        if (b == binding) return true;
    }
    return false;
}

void InputRebinder::recordRebind(const InputRebindAction& action) {
    history_.push_back(action);
}

} // namespace fm
