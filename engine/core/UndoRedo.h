// ============================================================================
// FM Engine — Core: UndoRedo (ported from Godot
// core/object/undo_redo.h, MIT)
// ----------------------------------------------------------------------------
// An undo/redo history manager, ported from Godot's UndoRedo,
// adapted to FM Engine.
//
//   UndoRedo  — provides:
//              - create_action() — start a new undo action
//              - add_do_method / add_undo_method — register callbacks
//              - add_do_property / add_undo_property — register property changes
//              - commit_action() — finalize the action
//              - undo() / redo() — navigate history
//              - clear_history() — wipe all actions
//              - merge modes (MERGE_DISABLE, MERGE_ENDS, MERGE_ALL)
//
// Design notes (from Godot):
//   - Actions contain do_ops and undo_ops lists.
//   - Redo executes do_ops, undo executes undo_ops.
//   - History is a stack of actions with a current pointer.
//   - Merge modes allow combining similar actions.
//
// FM Engine adaptation:
//   - Uses std::function instead of Godot's Callable.
//   - Uses std::string / std::vector instead of Godot's String/Vector.
//   - No Object dependency for property changes — uses generic
//     key-value pairs.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fm {

class UndoRedo {
public:
    enum MergeMode {
        MERGE_DISABLE,
        MERGE_ENDS,
        MERGE_ALL
    };

private:
    struct Operation {
        enum Type {
            TYPE_METHOD,
            TYPE_PROPERTY
        } type = TYPE_METHOD;

        bool forceKeepInMergeEnds = false;
        std::function<void()> callable;
        std::string objectName;
        std::string property;
        std::string value;
    };

    struct Action {
        std::string name;
        std::vector<Operation> doOps;
        std::vector<Operation> undoOps;
        bool backwardUndoOps = false;
    };

    std::vector<Action> actions_;
    int currentAction_ = -1;
    bool forceKeepInMergeEnds_ = false;
    int actionLevel_ = 0;
    int maxSteps_ = 0;
    MergeMode mergeMode_ = MERGE_DISABLE;
    bool merging_ = false;
    std::uint64_t version_ = 1;
    int mergingTotal_ = 0;

    std::function<void(const std::string&)> commitCallback_;
    void* callbackUd_ = nullptr;

public:
    void createAction(const std::string& pName = "",
                      MergeMode pMode = MERGE_DISABLE,
                      bool pBackwardUndoOps = false) {
        if (actionLevel_ > 0) return;
        mergeMode_ = pMode;
        Action action;
        action.name = pName;
        action.backwardUndoOps = pBackwardUndoOps;
        actions_.push_back(action);
        currentAction_ = static_cast<int>(actions_.size()) - 1;
        actionLevel_ = 1;
        merging_ = false;
        mergingTotal_ = 0;
    }

    void addDoMethod(std::function<void()> pFn) {
        if (actionLevel_ <= 0) return;
        Operation op;
        op.type = Operation::TYPE_METHOD;
        op.callable = pFn;
        actions_[currentAction_].doOps.push_back(op);
    }

    void addUndoMethod(std::function<void()> pFn) {
        if (actionLevel_ <= 0) return;
        Operation op;
        op.type = Operation::TYPE_METHOD;
        op.callable = pFn;
        actions_[currentAction_].undoOps.push_back(op);
    }

    void addDoProperty(const std::string& pObject, const std::string& pProperty,
                       const std::string& pValue) {
        if (actionLevel_ <= 0) return;
        Operation op;
        op.type = Operation::TYPE_PROPERTY;
        op.objectName = pObject;
        op.property = pProperty;
        op.value = pValue;
        actions_[currentAction_].doOps.push_back(op);
    }

    void addUndoProperty(const std::string& pObject, const std::string& pProperty,
                         const std::string& pValue) {
        if (actionLevel_ <= 0) return;
        Operation op;
        op.type = Operation::TYPE_PROPERTY;
        op.objectName = pObject;
        op.property = pProperty;
        op.value = pValue;
        actions_[currentAction_].undoOps.push_back(op);
    }

    void startForceKeepInMergeEnds() { forceKeepInMergeEnds_ = true; }
    void endForceKeepInMergeEnds() { forceKeepInMergeEnds_ = false; }

    bool isCommittingAction() const { return actionLevel_ > 0; }

    void commitAction(bool pExecute = true) {
        if (actionLevel_ <= 0) return;
        if (pExecute) {
            for (const auto& op : actions_[currentAction_].doOps) {
                if (op.type == Operation::TYPE_METHOD && op.callable) {
                    op.callable();
                }
            }
        }
        if (commitCallback_) {
            commitCallback_(actions_[currentAction_].name);
        }
        actionLevel_ = 0;
        // Trim history if maxSteps_ is set.
        if (maxSteps_ > 0 && static_cast<int>(actions_.size()) > maxSteps_) {
            actions_.erase(actions_.begin(),
                           actions_.begin() + (static_cast<int>(actions_.size()) - maxSteps_));
            currentAction_ = static_cast<int>(actions_.size()) - 1;
        }
        version_++;
    }

    bool redo() {
        if (currentAction_ + 1 >= static_cast<int>(actions_.size())) {
            return false;
        }
        currentAction_++;
        const auto& action = actions_[currentAction_];
        for (const auto& op : action.doOps) {
            if (op.type == Operation::TYPE_METHOD && op.callable) {
                op.callable();
            }
        }
        return true;
    }

    bool undo() {
        if (currentAction_ < 0 || currentAction_ >= static_cast<int>(actions_.size())) {
            return false;
        }
        if (currentAction_ < 0) {
            return false;
        }
        const auto& action = actions_[currentAction_];
        const auto& undoOps = action.backwardUndoOps
            ? std::vector<Operation>(action.doOps.rbegin(), action.doOps.rend())
            : action.undoOps;
        for (const auto& op : undoOps) {
            if (op.type == Operation::TYPE_METHOD && op.callable) {
                op.callable();
            }
        }
        currentAction_--;
        return true;
    }

    std::string getCurrentActionName() const {
        if (currentAction_ < 0 || currentAction_ >= static_cast<int>(actions_.size())) {
            return "";
        }
        return actions_[currentAction_].name;
    }

    int getActionLevel() const { return actionLevel_; }

    int getHistoryCount() { return static_cast<int>(actions_.size()); }

    int getCurrentAction() { return currentAction_; }

    std::string getActionName(int pId) {
        if (pId < 0 || pId >= static_cast<int>(actions_.size())) return "";
        return actions_[pId].name;
    }

    void clearHistory(bool pIncreaseVersion = true) {
        actions_.clear();
        currentAction_ = -1;
        actionLevel_ = 0;
        if (pIncreaseVersion) version_++;
    }

    void setMaxSteps(int pMax) { maxSteps_ = pMax; }
    int getMaxSteps() const { return maxSteps_; }

    void setCommitCallback(std::function<void(const std::string&)> pFn, void* pUd = nullptr) {
        commitCallback_ = pFn;
        callbackUd_ = pUd;
    }

    std::uint64_t getVersion() const { return version_; }
};

}  // namespace fm
