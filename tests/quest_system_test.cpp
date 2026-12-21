// ============================================================================
// FM Engine — Quest System Tests (Step 31p)
// ----------------------------------------------------------------------------
// Tests for QuestObjective, QuestReward, Quest, QuestLog, and
// QuestManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/QuestSystem.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

using fm::QuestObjective;
using fm::QuestObjectiveType;
using fm::QuestReward;
using fm::Quest;
using fm::QuestState;
using fm::QuestLog;
using fm::QuestManager;

// ============================================================================
// QuestObjective
// ============================================================================
static void test_objective_basic() {
    std::printf("-- QuestObjective: Basic --\n");

    QuestObjective obj;
    obj.id = "kill_goblins";
    obj.type = QuestObjectiveType::Kill;
    obj.targetId = "goblin";
    obj.requiredCount = 5;

    CHECK(!obj.isComplete());
    CHECK(!obj.hasProgress());

    // Add progress 3 times.
    bool completed = obj.addProgress();
    CHECK(!completed);
    completed = obj.addProgress();
    CHECK(!completed);
    completed = obj.addProgress();
    CHECK(!completed);
    CHECK(obj.hasProgress());
    CHECK_NEAR(obj.currentProgress, 3, 0.001f);
    CHECK(!obj.isComplete());

    // Add 2 more — should complete.
    completed = obj.addProgress(2);
    CHECK(completed);
    CHECK(obj.isComplete());

    // Adding after completion — no effect.
    completed = obj.addProgress(10);
    CHECK(!completed);
    CHECK_NEAR(obj.currentProgress, 5, 0.001f);
}

// ============================================================================
// QuestObjective: display text
// ============================================================================
static void test_objective_display() {
    std::printf("-- QuestObjective: Display --\n");

    QuestObjective kill;
    kill.id = "k";
    kill.type = QuestObjectiveType::Kill;
    kill.targetId = "goblin";
    kill.requiredCount = 3;
    CHECK(kill.getDisplayText() == "Defeat 3 goblin");

    QuestObjective collect;
    collect.id = "c";
    collect.type = QuestObjectiveType::Collect;
    collect.targetId = "crystal";
    collect.requiredCount = 10;
    CHECK(collect.getDisplayText() == "Collect 10 crystal");

    QuestObjective talk;
    talk.id = "t";
    talk.type = QuestObjectiveType::Talk;
    talk.targetId = "merchant";
    CHECK(talk.getDisplayText() == "Talk to merchant");

    QuestObjective craft;
    craft.id = "cr";
    craft.type = QuestObjectiveType::Craft;
    craft.targetId = "potion";
    craft.requiredCount = 2;
    CHECK(craft.getDisplayText() == "Craft 2 potion");
}

// ============================================================================
// QuestObjective: reset
// ============================================================================
static void test_objective_reset() {
    std::printf("-- QuestObjective: Reset --\n");

    QuestObjective obj;
    obj.id = "o";
    obj.requiredCount = 5;
    obj.addProgress(3);
    CHECK(obj.currentProgress == 3);

    obj.reset();
    CHECK(obj.currentProgress == 0);
    CHECK(!obj.completed);
    CHECK(!obj.isComplete());
}

// ============================================================================
// Quest: basic
// ============================================================================
static void test_quest_basic() {
    std::printf("-- Quest: Basic --\n");

    Quest quest;
    quest.id = "dragon_quest";
    quest.title = "The Dragon's Lair";
    quest.description = "Slay the dragon terrorizing the village.";

    QuestObjective killDragon;
    killDragon.id = "kill_dragon";
    killDragon.type = QuestObjectiveType::Kill;
    killDragon.targetId = "dragon";
    killDragon.requiredCount = 1;
    quest.objectives.push_back(killDragon);

    QuestReward reward;
    reward.type = QuestReward::RewardType::Gold;
    reward.count = 100;
    quest.rewards.push_back(reward);

    CHECK(quest.id == "dragon_quest");
    CHECK(quest.title == "The Dragon's Lair");
    CHECK(quest.state == QuestState::Inactive);
    CHECK(!quest.areObjectivesComplete());
    CHECK(quest.completedObjectiveCount() == 0);

    // Activate.
    quest.activate();
    CHECK(quest.state == QuestState::Active);

    // Complete objective.
    quest.objectives[0].addProgress(1);
    CHECK(quest.objectives[0].isComplete());
    CHECK(quest.areObjectivesComplete());
    CHECK(quest.completedObjectiveCount() == 1);

    // Check completion.
    bool complete = quest.checkCompletion();
    CHECK(complete);
    CHECK(quest.state == QuestState::Completed);
}

// ============================================================================
// Quest: progress percentage
// ============================================================================
static void test_quest_progress() {
    std::printf("-- Quest: Progress --\n");

    Quest quest;
    quest.id = "multi_obj";

    QuestObjective obj1;
    obj1.id = "o1";
    obj1.requiredCount = 4;
    quest.objectives.push_back(obj1);

    QuestObjective obj2;
    obj2.id = "o2";
    obj2.requiredCount = 2;
    quest.objectives.push_back(obj2);

    // Initially 0%.
    CHECK_NEAR(quest.getProgress(), 0.0f, 0.001f);

    // 2 of 6 = 33.3%.
    quest.objectives[0].addProgress(2);
    CHECK_NEAR(quest.getProgress(), 33.33f, 0.5f);

    // All done = 100%.
    quest.objectives[0].addProgress(2);
    quest.objectives[1].addProgress(2);
    CHECK_NEAR(quest.getProgress(), 100.0f, 0.001f);
}

// ============================================================================
// Quest: get objective
// ============================================================================
static void test_quest_get_objective() {
    std::printf("-- Quest: Get Objective --\n");

    Quest quest;
    quest.id = "q";

    QuestObjective obj;
    obj.id = "target";
    obj.requiredCount = 1;
    quest.objectives.push_back(obj);

    CHECK(quest.getObjective("target") != nullptr);
    CHECK(quest.getObjective("nonexistent") == nullptr);

    const Quest* cquest = &quest;
    CHECK(cquest->getObjective("target") != nullptr);
}

// ============================================================================
// Quest: fail
// ============================================================================
static void test_quest_fail() {
    std::printf("-- Quest: Fail --\n");

    Quest quest;
    quest.id = "q1";
    quest.canFail = false;

    quest.activate();
    quest.fail();
    CHECK(quest.state == QuestState::Active);  // cannot fail

    quest.canFail = true;
    quest.fail();
    CHECK(quest.state == QuestState::Failed);
}

// ============================================================================
// QuestLog: basic
// ============================================================================
static void test_log_basic() {
    std::printf("-- QuestLog: Basic --\n");

    QuestLog log;

    Quest quest;
    quest.id = "q1";
    quest.title = "Quest 1";
    quest.objectives.push_back(QuestObjective{"o1",
        QuestObjectiveType::Collect, "item", 2, 0, false});
    log.addQuest(quest);

    CHECK(log.hasQuest("q1"));
    CHECK(!log.hasQuest("q2"));
    CHECK(log.getQuest("q1") != nullptr);
    CHECK(log.getQuest("q2") == nullptr);

    // Start quest.
    bool ok = log.startQuest("q1");
    CHECK(ok);
    CHECK(log.getQuest("q1")->state == QuestState::Active);

    // Update objective.
    bool complete = log.updateObjective("q1", "o1", 2);
    CHECK(complete);
    CHECK(log.getQuest("q1")->state == QuestState::Completed);
}

// ============================================================================
// QuestLog: prerequisites
// ============================================================================
static void test_log_prerequisites() {
    std::printf("-- QuestLog: Prerequisites --\n");

    QuestLog log;

    Quest q1;
    q1.id = "q1";
    q1.title = "First Quest";
    q1.objectives.push_back(QuestObjective{"o1",
        QuestObjectiveType::Collect, "item", 1, 0, false});
    log.addQuest(q1);

    Quest q2;
    q2.id = "q2";
    q2.title = "Second Quest";
    q2.prerequisiteQuestId = "q1";
    q2.objectives.push_back(QuestObjective{"o2",
        QuestObjectiveType::Kill, "enemy", 1, 0, false});
    log.addQuest(q2);

    // Can't start q2 before q1 is completed.
    CHECK(!log.startQuest("q2"));

    // Start and complete q1.
    log.startQuest("q1");
    log.updateObjective("q1", "o1", 1);
    CHECK(log.getQuest("q1")->state == QuestState::Completed);

    // Now q2 can be started.
    CHECK(log.startQuest("q2"));
    CHECK(log.getQuest("q2")->state == QuestState::Active);
}

// ============================================================================
// QuestLog: update by target
// ============================================================================
static void test_log_update_by_target() {
    std::printf("-- QuestLog: Update By Target --\n");

    QuestLog log;

    Quest quest;
    quest.id = "hunt";
    quest.title = "Hunt the Wolf";
    quest.objectives.push_back(QuestObjective{"kill_wolves",
        QuestObjectiveType::Kill, "wolf", 3, 0, false});
    log.addQuest(quest);

    log.startQuest("hunt");

    // Kill 2 wolves.
    log.updateByTarget("hunt", "wolf", 2);
    CHECK_NEAR(log.getQuest("hunt")->objectives[0].currentProgress, 2, 0.001f);
    CHECK(!log.getQuest("hunt")->areObjectivesComplete());

    // Kill 1 more — should complete.
    bool complete = log.updateByTarget("hunt", "wolf", 1);
    CHECK(complete);
    CHECK(log.getQuest("hunt")->state == QuestState::Completed);
}

// ============================================================================
// QuestLog: counts and queries
// ============================================================================
static void test_log_counts() {
    std::printf("-- QuestLog: Counts & Queries --\n");

    QuestLog log;

    Quest q1;
    q1.id = "q1";
    q1.objectives.push_back(QuestObjective{"o1",
        QuestObjectiveType::Collect, "item", 1, 0, false});
    log.addQuest(q1);

    Quest q2;
    q2.id = "q2";
    q2.objectives.push_back(QuestObjective{"o2",
        QuestObjectiveType::Kill, "enemy", 1, 0, false});
    log.addQuest(q2);

    Quest q3;
    q3.id = "q3";
    q3.objectives.push_back(QuestObjective{"o3",
        QuestObjectiveType::Talk, "npc", 1, 0, false});
    log.addQuest(q3);

    // 0 active, 3 inactive.
    CHECK(log.activeCount() == 0);
    CHECK(log.completedCount() == 0);
    CHECK(log.getInactiveQuests().size() == 3);

    // Start q1 and q2.
    log.startQuest("q1");
    log.startQuest("q2");
    CHECK(log.activeCount() == 2);
    CHECK(log.getActiveQuests().size() == 2);
    CHECK(log.getInactiveQuests().size() == 1);

    // Complete q1.
    log.updateObjective("q1", "o1", 1);
    CHECK(log.completedCount() == 1);
    CHECK(log.getCompletedQuests().size() == 1);
    CHECK(log.activeCount() == 1);
}

// ============================================================================
// QuestLog: reset
// ============================================================================
static void test_log_reset() {
    std::printf("-- QuestLog: Reset --\n");

    QuestLog log;

    Quest quest;
    quest.id = "q";
    quest.objectives.push_back(QuestObjective{"o",
        QuestObjectiveType::Collect, "item", 3, 0, false});
    log.addQuest(quest);

    log.startQuest("q");
    log.updateObjective("q", "o", 2);
    CHECK(log.getQuest("q")->state == QuestState::Active);
    CHECK_NEAR(log.getQuest("q")->objectives[0].currentProgress, 2, 0.001f);

    log.reset();
    CHECK(log.getQuest("q")->state == QuestState::Inactive);
    CHECK_NEAR(log.getQuest("q")->objectives[0].currentProgress, 0, 0.001f);
}

// ============================================================================
// QuestManager: callbacks
// ============================================================================
static void test_manager_callbacks() {
    std::printf("-- QuestManager: Callbacks --\n");

    QuestManager mgr;

    std::vector<std::string> started;
    std::vector<std::string> completed;
    std::vector<std::string> failed;
    std::vector<std::string> updated;

    mgr.onQuestStarted = [&](const std::string& id) { started.push_back(id); };
    mgr.onQuestCompleted = [&](const std::string& id) { completed.push_back(id); };
    mgr.onQuestFailed = [&](const std::string& id) { failed.push_back(id); };
    mgr.onObjectiveUpdated = [&](const std::string& q, const std::string& o,
                                 std::int32_t amt) {
        updated.push_back(q + ":" + o);
    };

    Quest quest;
    quest.id = "q1";
    quest.objectives.push_back(QuestObjective{"o1",
        QuestObjectiveType::Collect, "item", 2, 0, false});
    mgr.addQuest(quest);

    // Start.
    mgr.startQuest("q1");
    CHECK(started.size() == 1);
    CHECK(started[0] == "q1");

    // Update objective.
    mgr.updateObjective("q1", "o1", 1);
    CHECK(updated.size() == 1);
    CHECK(completed.empty());

    // Complete.
    mgr.updateObjective("q1", "o1", 1);
    CHECK(completed.size() == 1);
    CHECK(completed[0] == "q1");
}

// ============================================================================
// QuestManager: rewards
// ============================================================================
static void test_manager_rewards() {
    std::printf("-- QuestManager: Rewards --\n");

    QuestManager mgr;

    Quest quest;
    quest.id = "reward_quest";
    quest.objectives.push_back(QuestObjective{"o1",
        QuestObjectiveType::Kill, "goblin", 1, 0, false});

    // Gold reward.
    QuestReward gold;
    gold.type = QuestReward::RewardType::Gold;
    gold.count = 50;
    quest.rewards.push_back(gold);

    // Item reward.
    QuestReward sword;
    sword.type = QuestReward::RewardType::Item;
    sword.targetId = "iron_sword";
    sword.count = 1;
    quest.rewards.push_back(sword);

    // XP reward.
    QuestReward xp;
    xp.type = QuestReward::RewardType::Xp;
    xp.xpAmount = 25.0f;
    quest.rewards.push_back(xp);

    mgr.addQuest(quest);
    mgr.startQuest("reward_quest");
    mgr.updateObjective("reward_quest", "o1", 1);

    // Complete and distribute rewards.
    bool gotItem = false;
    bool gotXp = false;

    bool ok = mgr.completeQuest("reward_quest",
        [&](const std::string& itemId, std::int32_t count) {
            if (itemId == "iron_sword" && count == 1)
                gotItem = true;
            return true;
        },
        [&](float amount) {
            if (amount == 25.0f)
                gotXp = true;
        });

    CHECK(ok);
    CHECK(gotItem);
    CHECK(gotXp);

    // Tracked totals.
    CHECK_NEAR(mgr.totalGoldEarned, 50, 0.001f);
    CHECK_NEAR(mgr.totalXpEarned, 25.0f, 0.001f);
    CHECK(mgr.totalItemsEarned["iron_sword"] == 1);
}

// ============================================================================
// QuestManager: integration with inventory
// ============================================================================
static void test_manager_inventory_integration() {
    std::printf("-- QuestManager: Inventory Integration --\n");

    QuestManager mgr;

    // Simulate an inventory.
    std::unordered_map<std::string, std::int32_t> inventory;
    auto giveItem = [&](const std::string& itemId, std::int32_t count) {
        inventory[itemId] += count;
        return true;
    };

    Quest quest;
    quest.id = "loot_quest";
    quest.objectives.push_back(QuestObjective{"o1",
        QuestObjectiveType::Kill, "bandit", 1, 0, false});

    QuestReward gold;
    gold.type = QuestReward::RewardType::Gold;
    gold.count = 100;
    quest.rewards.push_back(gold);

    QuestReward potion;
    potion.type = QuestReward::RewardType::Item;
    potion.targetId = "health_potion";
    potion.count = 3;
    quest.rewards.push_back(potion);

    mgr.addQuest(quest);
    mgr.startQuest("loot_quest");
    mgr.updateObjective("loot_quest", "o1", 1);

    mgr.completeQuest("loot_quest", giveItem);

    CHECK(inventory["health_potion"] == 3);
    CHECK(mgr.totalGoldEarned == 100);
}

// ============================================================================
// Integration: full quest chain
// ============================================================================
static void test_integration_chain() {
    std::printf("-- Integration: Quest Chain --\n");

    QuestManager mgr;

    std::vector<std::string> completed;
    mgr.onQuestCompleted = [&](const std::string& id) {
        completed.push_back(id);
    };

    // Quest 1: Kill 3 wolves.
    Quest q1;
    q1.id = "hunt_wolves";
    q1.title = "Hunt the Wolves";
    q1.objectives.push_back(QuestObjective{"kill_wolves",
        QuestObjectiveType::Kill, "wolf", 3, 0, false});
    QuestReward r1;
    r1.type = QuestReward::RewardType::Gold;
    r1.count = 50;
    q1.rewards.push_back(r1);
    mgr.addQuest(q1);

    // Quest 2: Collect 5 herbs (requires q1).
    Quest q2;
    q2.id = "gather_herbs";
    q2.title = "Gather Herbs";
    q2.prerequisiteQuestId = "hunt_wolves";
    q2.objectives.push_back(QuestObjective{"collect_herbs",
        QuestObjectiveType::Collect, "herb", 5, 0, false});
    QuestReward r2;
    r2.type = QuestReward::RewardType::Item;
    r2.targetId = "herb_tea";
    r2.count = 2;
    q2.rewards.push_back(r2);
    mgr.addQuest(q2);

    // Quest 3: Talk to the elder (requires q2).
    Quest q3;
    q3.id = "seek_elder";
    q3.title = "Seek the Elder";
    q3.prerequisiteQuestId = "gather_herbs";
    q3.objectives.push_back(QuestObjective{"talk_elder",
        QuestObjectiveType::Talk, "elder", 1, 0, false});
    QuestReward r3;
    r3.type = QuestReward::RewardType::Xp;
    r3.xpAmount = 50.0f;
    q3.rewards.push_back(r3);
    mgr.addQuest(q3);

    // Can't start q2 or q3 yet.
    CHECK(!mgr.startQuest("gather_herbs"));
    CHECK(!mgr.startQuest("seek_elder"));

    // Start q1, kill 2 wolves (not complete yet).
    mgr.startQuest("hunt_wolves");
    mgr.updateByTarget("hunt_wolves", "wolf", 2);
    CHECK(completed.empty());
    CHECK(mgr.isQuestActive("hunt_wolves"));

    // Kill 1 more — q1 completes.
    mgr.updateByTarget("hunt_wolves", "wolf", 1);
    CHECK(mgr.isQuestCompleted("hunt_wolves"));
    CHECK(completed.size() == 1);
    mgr.completeQuest("hunt_wolves");
    CHECK(mgr.totalGoldEarned == 50);

    // Now q2 can be started.
    CHECK(mgr.startQuest("gather_herbs"));
    mgr.updateByTarget("gather_herbs", "herb", 3);
    CHECK(!mgr.isQuestCompleted("gather_herbs"));
    mgr.updateByTarget("gather_herbs", "herb", 2);
    CHECK(mgr.isQuestCompleted("gather_herbs"));
    mgr.completeQuest("gather_herbs");
    CHECK(mgr.totalItemsEarned["herb_tea"] == 2);

    // Now q3 can be started.
    CHECK(mgr.startQuest("seek_elder"));
    mgr.updateByTarget("seek_elder", "elder", 1);
    CHECK(mgr.isQuestCompleted("seek_elder"));
    mgr.completeQuest("seek_elder");
    CHECK_NEAR(mgr.totalXpEarned, 50.0f, 0.001f);
    CHECK(completed.size() == 3);

    // All quests completed.
    CHECK(mgr.getCompletedQuests().size() == 3);
    CHECK(mgr.getActiveQuests().size() == 0);
}

int main() {
    std::printf("=== Quest System Tests (Step 31p) ===\n\n");

    test_objective_basic();
    test_objective_display();
    test_objective_reset();
    test_quest_basic();
    test_quest_progress();
    test_quest_get_objective();
    test_quest_fail();
    test_log_basic();
    test_log_prerequisites();
    test_log_update_by_target();
    test_log_counts();
    test_log_reset();
    test_manager_callbacks();
    test_manager_rewards();
    test_manager_inventory_integration();
    test_integration_chain();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
