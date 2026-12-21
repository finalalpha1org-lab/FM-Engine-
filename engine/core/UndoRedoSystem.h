// ============================================================================
// FM Engine — Core: Undo/Redo System (Step 31y)
// ----------------------------------------------------------------------------
// A general-purpose undo/redo command system for editor and runtime use.
// Inspired by open-source undo stack implementations: Godot's UndoRedo
// (undo_redo.cpp, MIT), Qt's QUndoStack (LGPL), and Unreal's UObject
// history system. Header-only, thread-safe for the stack operations
// (action execution is the caller's responsibility).
//
//   Provides:
//     - UndoAction        — abstract base for any undoable action
//     - PropertyChangeAction — records a property's before/after value
//     - UndoRedoStack     — undo/redo stack with depth limits and merging
//     - UndoRedoSystem    — global manager with named stacks, transactions,
//                            and coalescing of consecutive similar actions
//
//   No engine systems are modified — this is a new core-side facility.
//
// License: MIT (ported from Godot / Qt / Unreal patterns) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// UndoAction — abstract base for any undoable action
// ============================================================================

// An UndoAction represents a single change that can be undone and redone.
// Subclasses must implement undo() and redo(). The action also carries a
// human-readable label (for UI display) and an optional description.
//
// Merging: when consecutive actions of the same type share a coalesce key,
// they can be merged into a single action to reduce stack clutter (e.g.,
// dragging a transform creates one merged action instead of many small ones).
class UndoAction {
public:
    UndoAction(std::string label, std::string description = "")
        : label_(std::move(label)), description_(std::move(description)) {}

    virtual ~UndoAction() = default;

    // ---- Core lifecycle ----

    // Revert the action. Called when the user triggers undo.
    virtual void undo() = 0;

    // Re-apply the action. Called when the user triggers redo.
    virtual void redo() = 0;

    // ---- Display ----

    // Short label shown in the UI (e.g., "Set Position").
    const std::string& label() const { return label_; }

    // Longer optional description for tooltips or detail panels.
    const std::string& description() const { return description_; }

    // ---- Coalescing / merging ----

    // Whether this action can be merged with a subsequent action of the
    // same type that shares the same coalesce key. Default: false.
    virtual bool isMergeable() const { return false; }

    // The coalesce key used to match mergeable actions. Two actions with
    // the same type and the same key can be merged. Empty key = no merging.
    virtual std::string coalesceKey() const { return {}; }

    // Merge the next action into this one. Called when this action is on
    // the stack and a new, mergeable action arrives. The default
    // implementation does nothing (no merge). Subclasses that implement
    // merging should update their internal state to cover both changes and
    // return true.
    virtual bool mergeWith(UndoAction* /*next*/) { return false; }

    // ---- State ----

    bool isValid() const { return valid_; }
    void setValid(bool v) { valid_ = v; }

private:
    std::string label_;
    std::string description_;
    bool valid_ = true;
};

// ============================================================================
// PropertyChangeAction — records a single property's before/after value
// ============================================================================

// A concrete UndoAction that captures the old and new values of a
// property. Useful for editor edits (e.g., changing a transform, a color,
// an animation curve). The caller provides the property setter/getter or
// supplies the before/after values as opaque strings or a typed pair.
//
// This is a generic action: the caller passes callbacks to apply the
// before/after state. This keeps the undo system independent of any
// particular property type.
class PropertyChangeAction : public UndoAction {
public:
    // Creates an action with before/after values and apply callbacks.
    //   label         — display label (e.g., "Set Position")
    //   beforeValue   — string representation of the previous value
    //   afterValue    — string representation of the new value
    //   applyBefore   — callback that sets the property to the before value
    //   applyAfter    — callback that sets the property to the after value
    //   propertyName  — optional property name for the coalesce key
    PropertyChangeAction(std::string label,
                         std::string beforeValue,
                         std::string afterValue,
                         std::function<void()> applyBefore,
                         std::function<void()> applyAfter,
                         std::string propertyName = "")
        : UndoAction(std::move(label)),
          beforeValue_(std::move(beforeValue)),
          afterValue_(std::move(afterValue)),
          applyBefore_(std::move(applyBefore)),
          applyAfter_(std::move(applyAfter)),
          propertyName_(std::move(propertyName)) {}

    void undo() override {
        if (applyBefore_) applyBefore_();
    }

    void redo() override {
        if (applyAfter_) applyAfter_();
    }

    bool isMergeable() const override { return !propertyName_.empty(); }

    std::string coalesceKey() const override { return propertyName_; }

    // Merges a subsequent PropertyChangeAction with the same property name.
    // The afterValue_ becomes the latest value; the beforeValue_ stays as
    // the original value. The applyAfter callback is updated to the new
    // callback if provided, so undo/redo work correctly for the merged range.
    bool mergeWith(UndoAction* next) override {
        auto* other = dynamic_cast<PropertyChangeAction*>(next);
        if (!other || !other->isMergeable()) return false;
        if (other->coalesceKey() != propertyName_) return false;

        // Keep the original before value; update the after value.
        afterValue_ = other->afterValue_;
        if (other->applyAfter_) {
            applyAfter_ = other->applyAfter_;
        }
        return true;
    }

    const std::string& beforeValue() const { return beforeValue_; }
    const std::string& afterValue() const { return afterValue_; }

private:
    std::string beforeValue_;
    std::string afterValue_;
    std::function<void()> applyBefore_;
    std::function<void()> applyAfter_;
    std::string propertyName_;
};

// ============================================================================
// UndoRedoStack — a single undo/redo stack with depth limits
// ============================================================================

// An UndoRedoStack manages a sequence of UndoActions that can be undone
// and redone. It supports:
//   - Depth limiting (maximum number of actions retained)
//   - Action merging (coalescing consecutive mergeable actions)
//   - Transaction grouping (multiple actions pushed as a single unit)
//   - Change notification (callback when the stack changes)
//   - Undo/redo history clearing
//
// Thread-safety: push/undo/redo/clear are protected by a mutex so that
// multiple threads can safely access the same stack. Action execution
// (calling undo()/redo()) is done inside the lock, so actions must not
// call back into the same stack in a way that would deadlock.
class UndoRedoStack {
public:
    // ---- Construction / configuration ----

    explicit UndoRedoStack(std::string name = "Default",
                           std::size_t maxDepth = 100)
        : name_(std::move(name)), maxDepth_(maxDepth) {}

    // ---- Display ----

    const std::string& name() const { return name_; }

    // ---- Depth configuration ----

    void setMaxDepth(std::size_t depth) {
        std::lock_guard<std::mutex> lock(mutex_);
        maxDepth_ = depth;
        trimStack_();
    }

    std::size_t maxDepth() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return maxDepth_;
    }

    // ---- Pushing actions ----

    // Pushes a new action onto the stack. If a transaction is active,
    // the action is recorded for later grouping instead of being pushed
    // immediately. Otherwise, if the action is mergeable and the top of
    // the stack is also mergeable with the same coalesce key, they are
    // merged. If not mergeable, the action is pushed as a new entry,
    // the redo stack is cleared, and the action's redo() is called.
    //
    // Returns true if the action was pushed (or merged or recorded),
    // false on error.
    bool push(std::shared_ptr<UndoAction> action) {
        if (!action || !action->isValid()) return false;

        std::lock_guard<std::mutex> lock(mutex_);

        // If inside a transaction, record the action without executing.
        if (inTransaction_) {
            transactionActions_.push_back(std::move(action));
            return true;
        }

        // Try to merge with the top of the undo stack.
        if (!undoStack_.empty() && action->isMergeable()) {
            auto* top = undoStack_.back().get();
            if (top->isMergeable() && top->coalesceKey() == action->coalesceKey()
                && top->mergeWith(action.get())) {
                // Merged — don't push a new entry, but re-apply redo state.
                action->redo();
                notify();
                return true;
            }
        }

        // Push as a new entry.
        undoStack_.push_back(std::move(action));

        // Trim if over depth.
        trimStack_();

        // Clear the redo stack (new action invalidates redo history).
        redoStack_.clear();

        // Execute the action's redo.
        undoStack_.back()->redo();

        notify();
        return true;
    }

    // ---- Undo ----

    // Undoes the top action on the undo stack. Returns true if an action
    // was undone, false if the stack is empty.
    bool undo() {
        std::lock_guard<std::mutex> lock(mutex_);

        if (undoStack_.empty()) return false;

        auto action = std::move(undoStack_.back());
        undoStack_.pop_back();

        action->undo();
        redoStack_.push_back(std::move(action));

        notify();
        return true;
    }

    // ---- Redo ----

    // Redoes the top action on the redo stack. Returns true if an action
    // was redone, false if the stack is empty.
    bool redo() {
        std::lock_guard<std::mutex> lock(mutex_);

        if (redoStack_.empty()) return false;

        auto action = std::move(redoStack_.back());
        redoStack_.pop_back();

        action->redo();
        undoStack_.push_back(std::move(action));

        notify();
        return true;
    }

    // ---- Queries ----

    bool canUndo() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return !undoStack_.empty();
    }

    bool canRedo() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return !redoStack_.empty();
    }

    // The label of the top action that would be undone (for UI display).
    std::string undoLabel() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (undoStack_.empty()) return {};
        return undoStack_.back()->label();
    }

    // The label of the top action that would be redone (for UI display).
    std::string redoLabel() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (redoStack_.empty()) return {};
        return redoStack_.back()->label();
    }

    std::size_t undoCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return undoStack_.size();
    }

    std::size_t redoCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return redoStack_.size();
    }

    // ---- Transactions ----

    // Starts a transaction. All actions pushed while the transaction is
    // open are grouped. When the transaction is committed, the grouped
    // actions are collapsed into a single composite action that is pushed
    // as one undoable unit. If no actions were pushed, the transaction is
    // a no-op.
    //
    // Transactions are not re-entrant: starting a transaction while one
    // is already open is a no-op (ignored).
    void beginTransaction(std::string transactionLabel) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (inTransaction_) return;
        inTransaction_ = true;
        transactionLabel_ = std::move(transactionLabel);
        transactionActions_.clear();
    }

    // Ends the current transaction. If any actions were pushed during the
    // transaction, they are wrapped in a CompositeAction and pushed onto
    // the undo stack as a single unit. Returns true if a composite was
    // pushed, false if no actions were recorded.
    bool endTransaction() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!inTransaction_) return false;

        inTransaction_ = false;

        if (transactionActions_.empty()) {
            transactionLabel_.clear();
            return false;
        }

        // Create a composite action from the grouped actions.
        auto composite = std::make_shared<CompositeAction>(
            transactionLabel_, std::move(transactionActions_));

        // Push the composite (this will call redo() on it).
        pushLocked(composite);

        transactionLabel_.clear();
        transactionActions_.clear();
        return true;
    }

    // ---- Clearing ----

    // Clears the undo and redo stacks. All actions are destroyed.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        undoStack_.clear();
        redoStack_.clear();
        notify();
    }

    // ---- Notification ----

    // Sets a callback invoked whenever the stack changes (push, undo,
    // redo, merge, clear, or transaction commit).
    void setOnChange(std::function<void()> callback) {
        std::lock_guard<std::mutex> lock(mutex_);
        onChange_ = std::move(callback);
    }

    // Snapshot of the current stack state (for debugging / UI).
    std::vector<std::string> undoLabels() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> labels;
        labels.reserve(undoStack_.size());
        for (const auto& a : undoStack_) {
            labels.push_back(a->label());
        }
        return labels;
    }

    std::vector<std::string> redoLabels() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> labels;
        labels.reserve(redoStack_.size());
        for (const auto& a : redoStack_) {
            labels.push_back(a->label());
        }
        return labels;
    }

private:
    // CompositeAction — groups multiple actions into one undoable unit.
    class CompositeAction : public UndoAction {
    public:
        CompositeAction(std::string label,
                        std::vector<std::shared_ptr<UndoAction>> actions)
            : UndoAction(std::move(label)), actions_(std::move(actions)) {}

        void undo() override {
            // Undo in reverse order (undo last action first).
            for (auto it = actions_.rbegin(); it != actions_.rend(); ++it) {
                (*it)->undo();
            }
        }

        void redo() override {
            // Redo in forward order (re-apply first action first).
            for (auto& a : actions_) a->redo();
        }

    private:
        std::vector<std::shared_ptr<UndoAction>> actions_;
    };

    // Pushes an action without acquiring the lock (for internal use).
    void pushLocked(std::shared_ptr<UndoAction> action) {
        if (!action || !action->isValid()) return;

        // Try to merge.
        if (!undoStack_.empty() && action->isMergeable()) {
            auto* top = undoStack_.back().get();
            if (top->isMergeable() && top->coalesceKey() == action->coalesceKey()
                && top->mergeWith(action.get())) {
                action->redo();
                notify();
                return;
            }
        }

        undoStack_.push_back(std::move(action));
        trimStack_();
        redoStack_.clear();
        undoStack_.back()->redo();
        notify();
    }

    // Trims the undo stack to the maximum depth.
    void trimStack_() {
        if (maxDepth_ == 0) return;
        while (undoStack_.size() > maxDepth_) {
            undoStack_.erase(undoStack_.begin());
        }
    }

    void notify() {
        if (onChange_) onChange_();
    }

    std::string name_;
    std::size_t maxDepth_;

    std::vector<std::shared_ptr<UndoAction>> undoStack_;
    std::vector<std::shared_ptr<UndoAction>> redoStack_;

    bool inTransaction_ = false;
    std::string transactionLabel_;
    std::vector<std::shared_ptr<UndoAction>> transactionActions_;

    mutable std::mutex mutex_;
    std::function<void()> onChange_;
};

// ============================================================================
// UndoRedoSystem — global manager with named stacks
// ============================================================================

// The UndoRedoSystem is a singleton that manages multiple named
// UndoRedoStacks. This allows different editor contexts (scene editing,
// property editing, material editing) to have their own undo history,
// while providing a unified interface for undo/redo operations.
//
//   getStack("Scene")  — get or create a named stack
//   undo("Scene")      — undo the top of the named stack
//   redo("Scene")      — redo the top of the named stack
//   clearAll()         — clear all stacks
//
// The system also tracks a "global" stack for runtime undo operations.
class UndoRedoSystem {
public:
    static UndoRedoSystem& instance() {
        static UndoRedoSystem sys;
        return sys;
    }

    // ---- Stack management ----

    // Gets the named stack, creating it if it doesn't exist.
    UndoRedoStack& getStack(const std::string& name,
                            std::size_t maxDepth = 100) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = stacks_.find(name);
        if (it != stacks_.end()) {
            return *it->second;
        }
        auto stack = std::make_shared<UndoRedoStack>(name, maxDepth);
        auto result = stacks_.emplace(name, std::move(stack));
        return *result.first->second;
    }

    // Gets a named stack by pointer (const). Returns nullptr if not found.
    UndoRedoStack* tryGetStack(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = stacks_.find(name);
        return it != stacks_.end() ? it->second.get() : nullptr;
    }

    // ---- Convenience: push to a named stack ----

    bool push(const std::string& stackName,
              std::shared_ptr<UndoAction> action) {
        return getStack(stackName).push(std::move(action));
    }

    // ---- Convenience: undo/redo a named stack ----

    bool undo(const std::string& stackName) {
        UndoRedoStack* stack = tryGetStack(stackName);
        return stack ? stack->undo() : false;
    }

    bool redo(const std::string& stackName) {
        UndoRedoStack* stack = tryGetStack(stackName);
        return stack ? stack->redo() : false;
    }

    bool canUndo(const std::string& stackName) {
        UndoRedoStack* stack = tryGetStack(stackName);
        return stack ? stack->canUndo() : false;
    }

    bool canRedo(const std::string& stackName) {
        UndoRedoStack* stack = tryGetStack(stackName);
        return stack ? stack->canRedo() : false;
    }

    // ---- Convenience: labels for UI display ----

    // Label of the top action that would be undone on the named stack.
    std::string undoLabelOf(const std::string& stackName) {
        UndoRedoStack* stack = tryGetStack(stackName);
        return stack ? stack->undoLabel() : std::string();
    }

    // Label of the top action that would be redone on the named stack.
    std::string redoLabelOf(const std::string& stackName) {
        UndoRedoStack* stack = tryGetStack(stackName);
        return stack ? stack->redoLabel() : std::string();
    }

    // ---- Convenience: transactions on a named stack ----

    void beginTransaction(const std::string& stackName,
                          std::string label) {
        getStack(stackName).beginTransaction(std::move(label));
    }

    bool endTransaction(const std::string& stackName) {
        return getStack(stackName).endTransaction();
    }

    // ---- Global stack (runtime fallback) ----

    // Pushes to the "Global" stack.
    bool pushGlobal(std::shared_ptr<UndoAction> action) {
        return getStack("Global").push(std::move(action));
    }

    bool undoGlobal() { return undo("Global"); }
    bool redoGlobal() { return redo("Global"); }
    bool canUndoGlobal() { return canUndo("Global"); }
    bool canRedoGlobal() { return canRedo("Global"); }

    // ---- Clearing ----

    void clearStack(const std::string& name) {
        UndoRedoStack* stack = tryGetStack(name);
        if (stack) stack->clear();
    }

    void clearAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [name, stack] : stacks_) {
            stack->clear();
        }
    }

    // ---- Enumeration ----

    // List of all stack names.
    std::vector<std::string> stackNames() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> names;
        names.reserve(stacks_.size());
        for (const auto& [name, _] : stacks_) {
            names.push_back(name);
        }
        return names;
    }

    // Number of stacks.
    std::size_t stackCount() {
        std::lock_guard<std::mutex> lock(mutex_);
        return stacks_.size();
    }

private:
    UndoRedoSystem() = default;
    ~UndoRedoSystem() = default;

    UndoRedoSystem(const UndoRedoSystem&) = delete;
    UndoRedoSystem& operator=(const UndoRedoSystem&) = delete;

    std::unordered_map<std::string, std::shared_ptr<UndoRedoStack>> stacks_;
    mutable std::mutex mutex_;
};

// ============================================================================
// UndoScope — RAII transaction helper
// ============================================================================

// UndoScope is a convenience RAII wrapper around a transaction on a named
// stack. On construction, it begins a transaction. On destruction, it
// commits the transaction. This ensures that even if an exception is
// thrown, the transaction is properly ended.
//
//   // Group multiple edits as one undoable step
//   {
//       fm::UndoScope scope(fm::UndoRedoSystem::instance(), "Scene", "Move Batch");
//       stack.push(action1);
//       stack.push(action2);
//       stack.push(action3);
//   } // transaction committed here
//
class UndoScope {
public:
    UndoScope(UndoRedoSystem& system,
              const std::string& stackName,
              std::string label)
        : system_(&system), stackName_(stackName), label_(std::move(label)) {
        system_->beginTransaction(stackName_, std::move(label_));
    }

    ~UndoScope() {
        if (active_) {
            system_->endTransaction(stackName_);
        }
    }

    // Move-only.
    UndoScope(UndoScope&& other) noexcept
        : system_(other.system_),
          stackName_(std::move(other.stackName_)),
          label_(std::move(other.label_)),
          active_(other.active_) {
        other.active_ = false;
        other.system_ = nullptr;
    }

    UndoScope& operator=(UndoScope&& other) noexcept {
        if (this != &other) {
            if (active_ && system_) {
                system_->endTransaction(stackName_);
            }
            system_ = other.system_;
            stackName_ = std::move(other.stackName_);
            label_ = std::move(other.label_);
            active_ = other.active_;
            other.active_ = false;
            other.system_ = nullptr;
        }
        return *this;
    }

    UndoScope(const UndoScope&) = delete;
    UndoScope& operator=(const UndoScope&) = delete;

    bool isActive() const { return active_; }

private:
    UndoRedoSystem* system_;
    std::string stackName_;
    std::string label_;
    bool active_ = true;
};

} // namespace fm
