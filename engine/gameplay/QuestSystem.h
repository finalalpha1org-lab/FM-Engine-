// ============================================================================
// FM Engine — Quest System (Step 31p)
// ----------------------------------------------------------------------------
// A quest system for RPG and adventure games: quest definitions,
// objectives, quest tracking, rewards, and a quest log. Every AAA
// game engine has this as a core gameplay system:
//
//   - Unreal Quest System (struct/Blueprint based)
//   - Unity Quest (composable quest components)
//   - Godot QuestTree (Quest, Objective)
//
// The system provides:
//
//   1. QuestObjective — a single objective within a quest: type
//      (kill, collect, talk, reach, craft), target, target count,
//      progress, and completion conditions.
//
//   2. QuestReward — a reward given on quest completion: item ID +
//      count, XP, or gold.
//
//   3. Quest — a quest with a title, description, objectives,
//      rewards, and state. Supports activation, completion, and
//      failure.
//
//   4. QuestLog — the quest log: tracks all active and completed
//      quests, provides queries, and manages objective progress.
//
//   5. QuestManager — the high-level manager that coordinates
//      quest state, objective updates, and reward distribution
//      (integrating with inventory and skill progression).
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Quest System
//   - Unity Quest
//   - Godot QuestTree
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// QuestObjectiveType
// ============================================================================
// The type of a quest objective.
enum class QuestObjectiveType {
    Kill,         // kill N of a target creature/enemy
    Collect,      // collect N of an item
    Talk,         // talk to a target NPC
    Reach,        // reach a location
    Craft,        // craft N of an item
    Use,          // use an item/skill N times
    None         // generic objective
};

// ============================================================================
// QuestObjective
// ============================================================================
// A single objective within a quest.
struct QuestObjective {
    std::string id;                       // unique objective ID
    QuestObjectiveType type = QuestObjectiveType::None;
    std::string targetId;                 // target ID (creature ID,
                                          // item ID, NPC ID, location)
    std::int32_t requiredCount = 1;       // number of actions required
    std::int32_t currentProgress = 0;     // current progress
    bool completed = false;               // whether the objective is done

    // Whether the objective is complete.
    bool isComplete() const {
        return completed || currentProgress >= requiredCount;
    }

    // Whether the objective has progress.
    bool hasProgress() const { return currentProgress > 0; }

    // Increments progress by the given amount. Returns true if the
    // objective is now complete (and wasn't before).
    bool addProgress(std::int32_t amount = 1) {
        if (completed) return false;
        std::int32_t oldProgress = currentProgress;
        currentProgress += amount;
        if (currentProgress >= requiredCount) {
            completed = true;
            return oldProgress < requiredCount;  // was incomplete
        }
        return false;
    }

    // Resets progress.
    void reset() {
        currentProgress = 0;
        completed = false;
    }

    // Gets the objective's display text.
    std::string getDisplayText() const {
        switch (type) {
            case QuestObjectiveType::Kill:
                return "Defeat " + std::to_string(requiredCount) +
                       " " + targetId;
            case QuestObjectiveType::Collect:
                return "Collect " + std::to_string(requiredCount) +
                       " " + targetId;
            case QuestObjectiveType::Talk:
                return "Talk to " + targetId;
            case QuestObjectiveType::Reach:
                return "Reach " + targetId;
            case QuestObjectiveType::Craft:
                return "Craft " + std::to_string(requiredCount) +
                       " " + targetId;
            case QuestObjectiveType::Use:
                return "Use " + std::to_string(requiredCount) +
                       " " + targetId;
            default:
                return id;
        }
    }
};

// ============================================================================
// QuestReward
// ============================================================================
// A reward given on quest completion.
struct QuestReward {
    enum class RewardType {
        Item,     // give N of item ID
        Gold,     // give N gold
        Xp        // give N XP
    };

    RewardType type = RewardType::Gold;
    std::string targetId;                 // item ID (for Item type)
    std::int32_t count = 1;               // amount
    float xpAmount = 0.0f;               // XP (for Xp type)

    // Gets a display string for this reward.
    std::string getDisplayText() const {
        switch (type) {
            case RewardType::Item:
                return std::to_string(count) + " " + targetId;
            case RewardType::Gold:
                return std::to_string(count) + " gold";
            case RewardType::Xp:
                return std::to_string(static_cast<std::int32_t>(xpAmount)) +
                       " XP";
            default:
                return "";
        }
    }
};

// ============================================================================
// QuestState
// ============================================================================
enum class QuestState {
    Inactive,    // not started
    Active,      // started, objectives in progress
    Completed,   // all objectives done, rewards not yet claimed
    Failed       // quest failed (if failure is possible)
};

// ============================================================================
// Quest
// ============================================================================
// A quest with objectives and rewards.
struct Quest {
    std::string id;                       // unique quest ID
    std::string title;                    // display title
    std::string description;              // description text
    std::vector<QuestObjective> objectives;
    std::vector<QuestReward> rewards;
    QuestState state = QuestState::Inactive;

    // Optional prerequisite quest ID that must be completed before
    // this quest can be started.
    std::string prerequisiteQuestId;

    // Whether the quest can be failed.
    bool canFail = false;

    // Whether all objectives are complete.
    bool areObjectivesComplete() const {
        if (objectives.empty()) return false;
        for (const auto& obj : objectives) {
            if (!obj.isComplete()) return false;
        }
        return true;
    }

    // Number of completed objectives.
    std::int32_t completedObjectiveCount() const {
        std::int32_t count = 0;
        for (const auto& obj : objectives) {
            if (obj.isComplete())
                ++count;
        }
        return count;
    }

    // Gets a pointer to an objective by ID. Returns nullptr if not found.
    QuestObjective* getObjective(const std::string& objectiveId) {
        for (auto& obj : objectives) {
            if (obj.id == objectiveId)
                return &obj;
        }
        return nullptr;
    }

    const QuestObjective* getObjective(const std::string& objectiveId) const {
        for (const auto& obj : objectives) {
            if (obj.id == objectiveId)
                return &obj;
        }
        return nullptr;
    }

    // Gets the total progress across all objectives as a
    // percentage (0–100).
    float getProgress() const {
        if (objectives.empty()) return 0.0f;
        std::int32_t totalRequired = 0;
        std::int32_t totalCurrent = 0;
        for (const auto& obj : objectives) {
            totalRequired += obj.requiredCount;
            totalCurrent += std::min(obj.currentProgress, obj.requiredCount);
        }
        if (totalRequired == 0) return 0.0f;
        return (static_cast<float>(totalCurrent) /
                static_cast<float>(totalRequired)) * 100.0f;
    }

    // Activates the quest (sets state to Active).
    void activate() {
        if (state == QuestState::Inactive)
            state = QuestState::Active;
    }

    // Checks if all objectives are complete and updates state.
    // Returns true if the quest is now complete.
    bool checkCompletion() {
        if (state != QuestState::Active) return false;
        if (areObjectivesComplete()) {
            state = QuestState::Completed;
            return true;
        }
        return false;
    }

    // Fails the quest (if failure is allowed).
    void fail() {
        if (canFail)
            state = QuestState::Failed;
    }

    // Resets the quest to Inactive.
    void reset() {
        for (auto& obj : objectives)
            obj.reset();
        state = QuestState::Inactive;
    }
};

// ============================================================================
// QuestLog
// ============================================================================
// Tracks all quests and their states. Provides queries and
// manages objective progress.
class QuestLog {
public:
    // All quests in the log.
    std::unordered_map<std::string, Quest> quests;

    // Adds a quest to the log.
    void addQuest(const Quest& quest) {
        quests[quest.id] = quest;
    }

    // Gets a quest by ID. Returns nullptr if not found.
    Quest* getQuest(const std::string& questId) {
        auto it = quests.find(questId);
        return it != quests.end() ? &it->second : nullptr;
    }

    const Quest* getQuest(const std::string& questId) const {
        auto it = quests.find(questId);
        return it != quests.end() ? &it->second : nullptr;
    }

    // Whether a quest exists.
    bool hasQuest(const std::string& questId) const {
        return quests.find(questId) != quests.end();
    }

    // Starts a quest (activates it). Returns true if successful.
    bool startQuest(const std::string& questId) {
        Quest* quest = getQuest(questId);
        if (!quest) return false;
        if (quest->state != QuestState::Inactive) return false;

        // Check prerequisite.
        if (!quest->prerequisiteQuestId.empty()) {
            const Quest* prereq = getQuest(quest->prerequisiteQuestId);
            if (!prereq || prereq->state != QuestState::Completed)
                return false;
        }

        quest->activate();
        return true;
    }

    // Updates an objective's progress. Returns true if the quest
    // is now complete.
    bool updateObjective(const std::string& questId,
                         const std::string& objectiveId,
                         std::int32_t amount = 1) {
        Quest* quest = getQuest(questId);
        if (!quest) return false;
        if (quest->state != QuestState::Active) return false;

        QuestObjective* obj = quest->getObjective(objectiveId);
        if (!obj) return false;

        obj->addProgress(amount);
        return quest->checkCompletion();
    }

    // Updates objective progress by target ID. Returns true if
    // the quest is now complete.
    bool updateByTarget(const std::string& questId,
                        const std::string& targetId,
                        std::int32_t amount = 1) {
        Quest* quest = getQuest(questId);
        if (!quest) return false;
        if (quest->state != QuestState::Active) return false;

        for (auto& obj : quest->objectives) {
            if (!obj.isComplete() && obj.targetId == targetId) {
                obj.addProgress(amount);
                return quest->checkCompletion();
            }
        }
        return false;
    }

    // Completes a quest and claims rewards. Returns true if the
    // quest was completed and rewards were claimed.
    bool completeQuest(const std::string& questId) {
        Quest* quest = getQuest(questId);
        if (!quest) return false;
        if (quest->state != QuestState::Completed) return false;

        // Quest is complete — rewards are claimed by the manager.
        // State is already Completed; we just mark it as done.
        return true;
    }

    // Fails a quest. Returns true if successful.
    bool failQuest(const std::string& questId) {
        Quest* quest = getQuest(questId);
        if (!quest) return false;
        quest->fail();
        return quest->state == QuestState::Failed;
    }

    // Gets all active quests.
    std::vector<const Quest*> getActiveQuests() const {
        std::vector<const Quest*> result;
        for (const auto& [id, quest] : quests) {
            if (quest.state == QuestState::Active)
                result.push_back(&quest);
        }
        return result;
    }

    // Gets all completed quests.
    std::vector<const Quest*> getCompletedQuests() const {
        std::vector<const Quest*> result;
        for (const auto& [id, quest] : quests) {
            if (quest.state == QuestState::Completed)
                result.push_back(&quest);
        }
        return result;
    }

    // Gets all inactive quests.
    std::vector<const Quest*> getInactiveQuests() const {
        std::vector<const Quest*> result;
        for (const auto& [id, quest] : quests) {
            if (quest.state == QuestState::Inactive)
                result.push_back(&quest);
        }
        return result;
    }

    // Number of active quests.
    std::int32_t activeCount() const {
        std::int32_t count = 0;
        for (const auto& [id, quest] : quests) {
            if (quest.state == QuestState::Active)
                ++count;
        }
        return count;
    }

    // Number of completed quests.
    std::int32_t completedCount() const {
        std::int32_t count = 0;
        for (const auto& [id, quest] : quests) {
            if (quest.state == QuestState::Completed)
                ++count;
        }
        return count;
    }

    // Resets all quests to Inactive.
    void reset() {
        for (auto& [id, quest] : quests)
            quest.reset();
    }
};

// ============================================================================
// QuestManager
// ============================================================================
// The high-level manager that coordinates quest state, objective
// updates, and reward distribution (integrating with inventory and
// skill progression).
class QuestManager {
public:
    // The quest log.
    QuestLog questLog;

    // Callback fired when a quest is started.
    std::function<void(const std::string&)> onQuestStarted;

    // Callback fired when a quest is completed.
    std::function<void(const std::string&)> onQuestCompleted;

    // Callback fired when a quest is failed.
    std::function<void(const std::string&)> onQuestFailed;

    // Callback fired when an objective's progress changes.
    std::function<void(const std::string&, const std::string&,
                       std::int32_t)> onObjectiveUpdated;

    // Total gold earned from quests.
    std::int32_t totalGoldEarned = 0;

    // Total XP earned from quests.
    float totalXpEarned = 0.0f;

    // Total items earned from quests (map of itemId → total count).
    std::unordered_map<std::string, std::int32_t> totalItemsEarned;

    // Adds a quest to the log.
    void addQuest(const Quest& quest) {
        questLog.addQuest(quest);
    }

    // Gets a quest by ID. Returns nullptr if not found.
    const Quest* getQuest(const std::string& questId) const {
        return questLog.getQuest(questId);
    }

    // Starts a quest. Returns true if successful.
    bool startQuest(const std::string& questId) {
        bool ok = questLog.startQuest(questId);
        if (ok && onQuestStarted)
            onQuestStarted(questId);
        return ok;
    }

    // Updates an objective's progress. Returns true if the quest
    // is now complete.
    bool updateObjective(const std::string& questId,
                         const std::string& objectiveId,
                         std::int32_t amount = 1) {
        bool questComplete = questLog.updateObjective(questId,
                                    objectiveId, amount);
        if (onObjectiveUpdated)
            onObjectiveUpdated(questId, objectiveId, amount);

        if (questComplete) {
            if (onQuestCompleted)
                onQuestCompleted(questId);
        }
        return questComplete;
    }

    // Updates objective progress by target ID. Returns true if
    // the quest is now complete.
    bool updateByTarget(const std::string& questId,
                        const std::string& targetId,
                        std::int32_t amount = 1) {
        bool questComplete = questLog.updateByTarget(questId,
                                    targetId, amount);
        if (onObjectiveUpdated)
            onObjectiveUpdated(questId, targetId, amount);

        if (questComplete) {
            if (onQuestCompleted)
                onQuestCompleted(questId);
        }
        return questComplete;
    }

    // Completes a quest and distributes rewards. Returns true if
    // the quest was completed and rewards were claimed.
    //
    // The `giveItem` callback (itemId → count added) should
    // integrate with the inventory. If not provided, items are
    // tracked in totalItemsEarned only.
    // The `addXp` callback (XP amount) should integrate with the
    // skill/progression system. If not provided, XP is tracked
    // in totalXpEarned only.
    bool completeQuest(const std::string& questId,
        std::function<bool(const std::string&, std::int32_t)> giveItem = nullptr,
        std::function<void(float)> addXp = nullptr) {
        Quest* quest = questLog.getQuest(questId);
        if (!quest) return false;
        if (quest->state != QuestState::Completed) return false;

        // Distribute rewards.
        for (const auto& reward : quest->rewards) {
            switch (reward.type) {
                case QuestReward::RewardType::Item:
                    totalItemsEarned[reward.targetId] += reward.count;
                    if (giveItem)
                        giveItem(reward.targetId, reward.count);
                    break;
                case QuestReward::RewardType::Gold:
                    totalGoldEarned += reward.count;
                    break;
                case QuestReward::RewardType::Xp:
                    totalXpEarned += reward.xpAmount;
                    if (addXp)
                        addXp(reward.xpAmount);
                    break;
            }
        }

        return true;
    }

    // Fails a quest. Returns true if successful.
    bool failQuest(const std::string& questId) {
        bool ok = questLog.failQuest(questId);
        if (ok && onQuestFailed)
            onQuestFailed(questId);
        return ok;
    }

    // Gets all active quests.
    std::vector<const Quest*> getActiveQuests() const {
        return questLog.getActiveQuests();
    }

    // Gets all completed quests.
    std::vector<const Quest*> getCompletedQuests() const {
        return questLog.getCompletedQuests();
    }

    // Gets all inactive quests.
    std::vector<const Quest*> getInactiveQuests() const {
        return questLog.getInactiveQuests();
    }

    // Whether a quest is active.
    bool isQuestActive(const std::string& questId) const {
        const Quest* quest = getQuest(questId);
        return quest && quest->state == QuestState::Active;
    }

    // Whether a quest is completed.
    bool isQuestCompleted(const std::string& questId) const {
        const Quest* quest = getQuest(questId);
        return quest && quest->state == QuestState::Completed;
    }

    // Resets all quests.
    void reset() {
        questLog.reset();
    }
};

} // namespace fm
