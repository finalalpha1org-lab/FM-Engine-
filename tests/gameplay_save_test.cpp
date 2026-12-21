// ============================================================================
// FM Engine — Gameplay Save/Load Integration Tests (Step 31r)
// ----------------------------------------------------------------------------
// Tests for DialogueSaveData, InventorySaveData, SkillsSaveData,
// QuestsSaveData, GameplayState, and GameplaySaveSystem.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/GameplaySave.h"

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

using fm::DialogueSaveData;
using fm::InventorySaveData;
using fm::SkillsSaveData;
using fm::QuestsSaveData;
using fm::GameplayState;
using fm::GameplaySaveSystem;
using fm::DialogueManager;
using fm::InventoryManager;
using fm::ProgressionManager;
using fm::QuestManager;
using fm::InventoryItem;
using fm::SkillDef;
using fm::StatModifier;
using fm::Quest;
using fm::QuestObjective;
using fm::QuestObjectiveType;
using fm::QuestReward;

// Helper: create a test item.
static InventoryItem makeStackable(const std::string& id,
                                   const std::string& name,
                                   std::int32_t maxStack,
                                   float weight) {
    InventoryItem item;
    item.id = id; item.name = name; item.maxStackSize = maxStack;
    item.weightPerUnit = weight; item.stackable = maxStack > 1;
    return item;
}

static InventoryItem makeNonStackable(const std::string& id,
                                      const std::string& name,
                                      float weight) {
    InventoryItem item;
    item.id = id; item.name = name; item.maxStackSize = 1;
    item.weightPerUnit = weight; item.stackable = false;
    return item;
}

// ============================================================================
// DialogueSaveData
// ============================================================================
static void test_dialogue_save() {
    std::printf("-- DialogueSaveData --\n");

    DialogueSaveData data;
    data.currentNodeId = "king";
    data.currentSpeaker = "King";
    data.currentText = "Welcome, traveler.";
    data.active = true;
    data.completed = false;
    data.variables = {{"quest_level", 5.0f}, {"gold", 100.0f}};

    std::string json = data.toJson().dump();
    CHECK(!json.empty());

    // Parse and verify.
    fm::JSONValue root;
    CHECK(fm::JSONValue::parse(json, root));
    DialogueSaveData restored = DialogueSaveData::fromJson(root);

    CHECK(restored.currentNodeId == "king");
    CHECK(restored.currentSpeaker == "King");
    CHECK(restored.currentText == "Welcome, traveler.");
    CHECK(restored.active);
    CHECK(!restored.completed);
    CHECK(restored.variables.size() == 2);
    CHECK_NEAR(restored.variables[0].second, 5.0f, 0.001f);
    CHECK_NEAR(restored.variables[1].second, 100.0f, 0.001f);
}

// ============================================================================
// InventorySaveData
// ============================================================================
static void test_inventory_save() {
    std::printf("-- InventorySaveData --\n");

    InventorySaveData data;
    data.maxSlots = 20;
    data.maxWeight = 50.0f;

    InventorySaveData::EntryData e1;
    e1.itemId = "potion";
    e1.name = "Health Potion";
    e1.count = 10;
    e1.stackable = true;
    e1.maxStackSize = 10;
    e1.weightPerUnit = 0.5f;
    data.entries.push_back(e1);

    InventorySaveData::EntryData e2;
    e2.itemId = "sword";
    e2.name = "Iron Sword";
    e2.count = 1;
    e2.stackable = false;
    e2.maxStackSize = 1;
    e2.weightPerUnit = 5.0f;
    data.entries.push_back(e2);

    InventorySaveData::EquipData eq1;
    eq1.slotName = "hands";
    eq1.itemId = "shield";
    eq1.name = "Wooden Shield";
    eq1.weightPerUnit = 3.0f;
    data.equipment.push_back(eq1);

    std::string json = data.toJson().dump();
    CHECK(!json.empty());

    fm::JSONValue root;
    CHECK(fm::JSONValue::parse(json, root));
    InventorySaveData restored = InventorySaveData::fromJson(root);

    CHECK(restored.maxSlots == 20);
    CHECK_NEAR(restored.maxWeight, 50.0f, 0.001f);
    CHECK(restored.entries.size() == 2);
    CHECK(restored.entries[0].itemId == "potion");
    CHECK_NEAR(restored.entries[0].count, 10, 0.001f);
    CHECK(restored.entries[0].stackable);
    CHECK(restored.entries[1].itemId == "sword");
    CHECK(!restored.entries[1].stackable);
    CHECK_NEAR(restored.entries[1].weightPerUnit, 5.0f, 0.001f);
    CHECK(restored.equipment.size() == 1);
    CHECK(restored.equipment[0].slotName == "hands");
    CHECK(restored.equipment[0].itemId == "shield");
}

// ============================================================================
// SkillsSaveData
// ============================================================================
static void test_skills_save() {
    std::printf("-- SkillsSaveData --\n");

    SkillsSaveData data;
    data.playerLevel = 5;
    data.totalXp = 500.0f;
    data.xpIntoLevel = 50.0f;
    data.xpForNextLevel = 600.0f;
    data.strength = 15.0f;
    data.agility = 12.0f;
    data.intelligence = 10.0f;
    data.vitality = 20.0f;

    SkillsSaveData::SkillData s1;
    s1.skillId = "sword";
    s1.level = 3;
    s1.xp = 10.0f;
    data.skills.push_back(s1);

    SkillsSaveData::SkillData s2;
    s2.skillId = "archery";
    s2.level = 2;
    s2.xp = 0.0f;
    data.skills.push_back(s2);

    std::string json = data.toJson().dump();
    CHECK(!json.empty());

    fm::JSONValue root;
    CHECK(fm::JSONValue::parse(json, root));
    SkillsSaveData restored = SkillsSaveData::fromJson(root);

    CHECK(restored.playerLevel == 5);
    CHECK_NEAR(restored.totalXp, 500.0f, 0.001f);
    CHECK_NEAR(restored.xpIntoLevel, 50.0f, 0.001f);
    CHECK_NEAR(restored.xpForNextLevel, 600.0f, 0.001f);
    CHECK_NEAR(restored.strength, 15.0f, 0.001f);
    CHECK_NEAR(restored.agility, 12.0f, 0.001f);
    CHECK_NEAR(restored.intelligence, 10.0f, 0.001f);
    CHECK_NEAR(restored.vitality, 20.0f, 0.001f);
    CHECK(restored.skills.size() == 2);
    CHECK(restored.skills[0].skillId == "sword");
    CHECK(restored.skills[0].level == 3);
    CHECK_NEAR(restored.skills[0].xp, 10.0f, 0.001f);
    CHECK(restored.skills[1].skillId == "archery");
    CHECK(restored.skills[1].level == 2);
}

// ============================================================================
// QuestsSaveData
// ============================================================================
static void test_quests_save() {
    std::printf("-- QuestsSaveData --\n");

    QuestsSaveData data;

    QuestsSaveData::QuestData q1;
    q1.id = "hunt_wolves";
    q1.title = "Hunt the Wolves";
    q1.state = 2;  // completed
    QuestsSaveData::QuestData::ObjData o1;
    o1.id = "kill_wolves";
    o1.currentProgress = 3;
    o1.completed = true;
    q1.objectives.push_back(o1);
    data.quests.push_back(q1);

    QuestsSaveData::QuestData q2;
    q2.id = "gather_herbs";
    q2.title = "Gather Herbs";
    q2.state = 1;  // active
    QuestsSaveData::QuestData::ObjData o2;
    o2.id = "collect_herbs";
    o2.currentProgress = 2;
    o2.completed = false;
    q2.objectives.push_back(o2);
    data.quests.push_back(q2);

    data.totalGold = 100;
    data.totalXp = 50.0f;
    data.itemsEarned = {{"herb_tea", 2}, {"potion", 5}};

    std::string json = data.toJson().dump();
    CHECK(!json.empty());

    fm::JSONValue root;
    CHECK(fm::JSONValue::parse(json, root));
    QuestsSaveData restored = QuestsSaveData::fromJson(root);

    CHECK(restored.quests.size() == 2);
    CHECK(restored.quests[0].id == "hunt_wolves");
    CHECK(restored.quests[0].state == 2);
    CHECK(restored.quests[0].objectives[0].id == "kill_wolves");
    CHECK_NEAR(restored.quests[0].objectives[0].currentProgress, 3, 0.001f);
    CHECK(restored.quests[1].id == "gather_herbs");
    CHECK(restored.quests[1].state == 1);
    CHECK_NEAR(restored.quests[1].objectives[0].currentProgress, 2, 0.001f);
    CHECK(restored.totalGold == 100);
    CHECK_NEAR(restored.totalXp, 50.0f, 0.001f);
    CHECK(restored.itemsEarned.size() == 2);
    CHECK(restored.itemsEarned[0].first == "herb_tea");
    CHECK(restored.itemsEarned[0].second == 2);
    CHECK(restored.itemsEarned[1].first == "potion");
    CHECK(restored.itemsEarned[1].second == 5);
}

// ============================================================================
// GameplayState: round-trip
// ============================================================================
static void test_state_roundtrip() {
    std::printf("-- GameplayState: Round-trip --\n");

    GameplayState state;

    // Dialogue.
    state.dialogue.currentNodeId = "npc1";
    state.dialogue.currentSpeaker = "NPC";
    state.dialogue.currentText = "Hello.";
    state.dialogue.active = true;
    state.dialogue.variables = {{"gold", 50.0f}};

    // Inventory.
    state.inventory.maxSlots = 15;
    state.inventory.maxWeight = 30.0f;
    InventorySaveData::EntryData e;
    e.itemId = "arrow";
    e.name = "Arrow";
    e.count = 20;
    e.stackable = true;
    e.maxStackSize = 50;
    e.weightPerUnit = 0.05f;
    state.inventory.entries.push_back(e);

    // Skills.
    state.skills.playerLevel = 3;
    state.skills.totalXp = 300.0f;
    state.skills.strength = 12.0f;
    state.skills.skills = {{"sword", 2, 0.0f}};

    // Quests.
    state.quests.totalGold = 50;
    state.quests.quests = {
        {"quest1", "Test Quest", 1, {{"obj1", 1, false}}}
    };

    // Serialize.
    std::string json = state.toJson();
    CHECK(!json.empty());

    // Deserialize.
    GameplayState restored = GameplayState::fromJson(json);

    CHECK(restored.dialogue.currentNodeId == "npc1");
    CHECK(restored.dialogue.currentSpeaker == "NPC");
    CHECK(restored.dialogue.currentText == "Hello.");
    CHECK(restored.dialogue.active);
    CHECK_NEAR(restored.dialogue.variables[0].second, 50.0f, 0.001f);

    CHECK(restored.inventory.maxSlots == 15);
    CHECK_NEAR(restored.inventory.maxWeight, 30.0f, 0.001f);
    CHECK(restored.inventory.entries.size() == 1);
    CHECK(restored.inventory.entries[0].itemId == "arrow");
    CHECK_NEAR(restored.inventory.entries[0].count, 20, 0.001f);

    CHECK(restored.skills.playerLevel == 3);
    CHECK_NEAR(restored.skills.totalXp, 300.0f, 0.001f);
    CHECK_NEAR(restored.skills.strength, 12.0f, 0.001f);
    CHECK(restored.skills.skills.size() == 1);
    CHECK(restored.skills.skills[0].skillId == "sword");
    CHECK(restored.skills.skills[0].level == 2);

    CHECK(restored.quests.totalGold == 50);
    CHECK(restored.quests.quests.size() == 1);
    CHECK(restored.quests.quests[0].id == "quest1");
    CHECK(restored.quests.quests[0].state == 1);
}

// ============================================================================
// GameplaySaveSystem: save and load
// ============================================================================
static void test_save_system() {
    std::printf("-- GameplaySaveSystem: Save & Load --\n");

    GameplaySaveSystem saveSystem;
    CHECK(saveSystem.initialize("/tmp/fm_saves"));
    saveSystem.registerSerializers();

    // Create a test state.
    GameplayState state;
    state.dialogue.currentNodeId = "start";
    state.dialogue.active = true;
    state.skills.playerLevel = 1;
    state.skills.totalXp = 0.0f;

    // Save to slot 0.
    bool saved = saveSystem.saveToSlot(0, "Test Save", state);
    CHECK(saved);
    CHECK(saveSystem.hasSave(0));

    // Load from slot 0.
    GameplayState loaded;
    bool loadedOk = saveSystem.loadFromSlot(0, loaded);
    CHECK(loadedOk);
    CHECK(loaded.dialogue.currentNodeId == "start");
    CHECK(loaded.dialogue.active);
    CHECK(loaded.skills.playerLevel == 1);

    // Save to slot 1.
    state.skills.playerLevel = 5;
    state.skills.totalXp = 100.0f;
    saved = saveSystem.saveToSlot(1, "Second Save", state);
    CHECK(saved);
    CHECK(saveSystem.hasSave(1));

    // Load slot 1.
    loadedOk = saveSystem.loadFromSlot(1, loaded);
    CHECK(loadedOk);
    CHECK(loaded.skills.playerLevel == 5);
    CHECK_NEAR(loaded.skills.totalXp, 100.0f, 0.001f);

    // Get slot info.
    auto info = saveSystem.getSlotInfo(0);
    CHECK(info.valid);
    CHECK(info.displayName == "Test Save");

    // Get all slots.
    auto slots = saveSystem.getSlots();
    CHECK(slots.size() >= 2);

    // Delete slot 0.
    bool deleted = saveSystem.deleteSlot(0);
    CHECK(deleted);
    CHECK(!saveSystem.hasSave(0));

    // Clean up.
    saveSystem.deleteSlot(1);
}

// ============================================================================
// GameplaySaveSystem: quick save / load
// ============================================================================
static void test_quick_save() {
    std::printf("-- GameplaySaveSystem: Quick Save --\n");

    GameplaySaveSystem saveSystem;
    CHECK(saveSystem.initialize("/tmp/fm_quick_saves"));

    GameplayState state;
    state.dialogue.currentNodeId = "quick";
    state.skills.playerLevel = 7;
    state.skills.totalXp = 700.0f;

    // Quick save.
    bool saved = saveSystem.quickSave(state);
    CHECK(saved);

    // Quick load.
    GameplayState loaded;
    bool loadedOk = saveSystem.quickLoad(loaded);
    CHECK(loadedOk);
    CHECK(loaded.dialogue.currentNodeId == "quick");
    CHECK(loaded.skills.playerLevel == 7);
    CHECK_NEAR(loaded.skills.totalXp, 700.0f, 0.001f);
}

// ============================================================================
// Restore inventory
// ============================================================================
static void test_restore_inventory() {
    std::printf("-- Restore: Inventory --\n");

    InventorySaveData data;
    data.maxSlots = 10;
    data.maxWeight = 20.0f;

    InventorySaveData::EntryData e;
    e.itemId = "potion";
    e.name = "Health Potion";
    e.count = 5;
    e.stackable = true;
    e.maxStackSize = 10;
    e.weightPerUnit = 0.5f;
    data.entries.push_back(e);

    InventorySaveData::EquipData eq;
    eq.slotName = "hands";
    eq.itemId = "sword";
    eq.name = "Iron Sword";
    eq.weightPerUnit = 5.0f;
    data.equipment.push_back(eq);

    InventoryManager mgr;
    GameplaySaveSystem::restoreInventory(data, mgr);

    CHECK(mgr.inventory.maxSlots == 10);
    CHECK_NEAR(mgr.inventory.maxWeight, 20.0f, 0.001f);
    CHECK(mgr.inventory.entries.size() == 1);
    CHECK(mgr.inventory.entries[0].item.id == "potion");
    CHECK_NEAR(mgr.inventory.entries[0].count, 5, 0.001f);
    CHECK(mgr.equipment.isEquipped("hands"));
}

// ============================================================================
// Restore skills
// ============================================================================
static void test_restore_skills() {
    std::printf("-- Restore: Skills --\n");

    SkillsSaveData data;
    data.playerLevel = 5;
    data.totalXp = 500.0f;
    data.strength = 15.0f;
    data.agility = 12.0f;
    data.skills = {{"sword", 3, 10.0f}, {"archery", 2, 0.0f}};

    ProgressionManager mgr;
    // Add skill defs so the tree has entries.
    SkillDef s;
    s.id = "sword"; s.name = "Sword"; s.maxLevel = 5;
    s.xpPerLevel = {10, 10, 10, 10, 10};
    mgr.addSkill(s);
    SkillDef a;
    a.id = "archery"; a.name = "Archery"; a.maxLevel = 5;
    a.xpPerLevel = {10, 10, 10, 10, 10};
    mgr.addSkill(a);

    GameplaySaveSystem::restoreSkills(data, mgr);

    CHECK(mgr.playerLevel == 5);
    CHECK_NEAR(mgr.totalXp, 500.0f, 0.001f);
    CHECK_NEAR(mgr.baseStats.strength, 15.0f, 0.001f);
    CHECK_NEAR(mgr.baseStats.agility, 12.0f, 0.001f);
    CHECK_NEAR(mgr.skillTree.getSkillLevel("sword")->level, 3, 0.001f);
    CHECK_NEAR(mgr.skillTree.getSkillLevel("sword")->xp, 10.0f, 0.001f);
    CHECK_NEAR(mgr.skillTree.getSkillLevel("archery")->level, 2, 0.001f);
}

// ============================================================================
// Restore quests
// ============================================================================
static void test_restore_quests() {
    std::printf("-- Restore: Quests --\n");

    QuestsSaveData data;
    data.totalGold = 75;
    data.totalXp = 25.0f;
    data.itemsEarned = {{"potion", 3}};

    QuestsSaveData::QuestData q;
    q.id = "test_quest";
    q.title = "Test Quest";
    q.state = 1;  // active
    QuestsSaveData::QuestData::ObjData o;
    o.id = "collect";
    o.currentProgress = 2;
    o.completed = false;
    q.objectives.push_back(o);
    data.quests.push_back(q);

    QuestManager mgr;
    // Add the quest to the manager.
    Quest quest;
    quest.id = "test_quest";
    quest.title = "Test Quest";
    quest.objectives.push_back(QuestObjective{"collect",
        QuestObjectiveType::Collect, "item", 5, 0, false});
    mgr.addQuest(quest);
    mgr.questLog.startQuest("test_quest");

    GameplaySaveSystem::restoreQuests(data, mgr);

    CHECK(mgr.totalGoldEarned == 75);
    CHECK_NEAR(mgr.totalXpEarned, 25.0f, 0.001f);
    CHECK(mgr.totalItemsEarned["potion"] == 3);

    const auto* restoredQuest = mgr.getQuest("test_quest");
    CHECK(restoredQuest != nullptr);
    CHECK(restoredQuest->state == fm::QuestState::Active);
    CHECK_NEAR(restoredQuest->objectives[0].currentProgress, 2, 0.001f);
    CHECK(!restoredQuest->objectives[0].completed);
}

// ============================================================================
// Integration: full save/load cycle
// ============================================================================
static void test_integration_full_cycle() {
    std::printf("-- Integration: Full Save/Load Cycle --\n");

    // 1. Set up gameplay managers with state.
    DialogueManager dialogueMgr;
    InventoryManager inventoryMgr;
    ProgressionManager skillsMgr;
    QuestManager questMgr;

    // Dialogue: start a session and set variables.
    fm::DialogueTree tree;
    auto nid = tree.addNode("NPC", "Hello.");
    tree.setStartNode(nid);
    dialogueMgr.startDialogue(tree);
    dialogueMgr.setVariable("gold", 100.0f);
    dialogueMgr.setVariable("quest_level", 5.0f);

    // Inventory: configure and add items.
    inventoryMgr.configure(20, 50.0f);
    inventoryMgr.registerItem(makeStackable("potion", "Health Potion", 10, 0.5f));
    inventoryMgr.registerItem(makeNonStackable("sword", "Iron Sword", 5.0f));
    inventoryMgr.addItem("potion", 10);
    inventoryMgr.addItem("sword", 1);
    inventoryMgr.equipment.addSlot("hands");
    inventoryMgr.equipFromInventory("hands", "sword");

    // Skills: add and level up.
    SkillDef swordSkill;
    swordSkill.id = "sword";
    swordSkill.name = "Swordsmanship";
    swordSkill.maxLevel = 5;
    swordSkill.xpPerLevel = {20, 40, 60, 80, 100};
    skillsMgr.addSkill(swordSkill);
    skillsMgr.addSkillXp("sword", 60.0f);  // level 2
    skillsMgr.baseStats.strength = 15.0f;

    // Quests: add and progress.
    Quest quest;
    quest.id = "hunt";
    quest.title = "Hunt the Wolves";
    quest.objectives.push_back(QuestObjective{"kill",
        QuestObjectiveType::Kill, "wolf", 3, 0, false});
    questMgr.addQuest(quest);
    questMgr.startQuest("hunt");
    questMgr.updateByTarget("hunt", "wolf", 1);

    // 2. Capture state into GameplayState.
    GameplayState state;
    state.dialogue.currentNodeId = "";
    state.dialogue.active = false;
    for (const auto& [key, val] : dialogueMgr.getSessionVariables()) {
        state.dialogue.variables.emplace_back(key, val);
    }

    state.inventory.maxSlots = inventoryMgr.inventory.maxSlots;
    state.inventory.maxWeight = inventoryMgr.inventory.maxWeight;
    for (const auto& entry : inventoryMgr.inventory.entries) {
        if (entry.isEmpty()) continue;
        InventorySaveData::EntryData e;
        e.itemId = entry.item.id;
        e.name = entry.item.name;
        e.count = entry.count;
        e.stackable = entry.item.stackable;
        e.maxStackSize = entry.item.maxStackSize;
        e.weightPerUnit = entry.item.weightPerUnit;
        state.inventory.entries.push_back(e);
    }
    for (const auto& [slotName, entry] : inventoryMgr.equipment.slots) {
        if (entry.isEmpty()) continue;
        InventorySaveData::EquipData eq;
        eq.slotName = slotName;
        eq.itemId = entry.item.id;
        eq.name = entry.item.name;
        eq.weightPerUnit = entry.item.weightPerUnit;
        state.inventory.equipment.push_back(eq);
    }

    state.skills.playerLevel = skillsMgr.playerLevel;
    state.skills.totalXp = skillsMgr.totalXp;
    state.skills.xpIntoLevel = skillsMgr.xpIntoLevel;
    state.skills.xpForNextLevel = skillsMgr.xpForNextLevel;
    state.skills.strength = skillsMgr.baseStats.strength;
    state.skills.agility = skillsMgr.baseStats.agility;
    state.skills.intelligence = skillsMgr.baseStats.intelligence;
    state.skills.vitality = skillsMgr.baseStats.vitality;
    for (const auto& [skillId, lvl] : skillsMgr.skillTree.skillLevels) {
        SkillsSaveData::SkillData s;
        s.skillId = skillId;
        s.level = lvl.level;
        s.xp = lvl.xp;
        state.skills.skills.push_back(s);
    }

    state.quests.totalGold = questMgr.totalGoldEarned;
    state.quests.totalXp = questMgr.totalXpEarned;
    for (const auto& [itemId, count] : questMgr.totalItemsEarned) {
        state.quests.itemsEarned.emplace_back(itemId, count);
    }
    for (const auto& [questId, q] : questMgr.questLog.quests) {
        QuestsSaveData::QuestData qd;
        qd.id = questId;
        qd.title = q.title;
        qd.state = static_cast<int>(q.state);
        for (const auto& obj : q.objectives) {
            QuestsSaveData::QuestData::ObjData od;
            od.id = obj.id;
            od.currentProgress = obj.currentProgress;
            od.completed = obj.completed;
            qd.objectives.push_back(od);
        }
        state.quests.quests.push_back(qd);
    }

    // 3. Save and load.
    GameplaySaveSystem saveSystem;
    CHECK(saveSystem.initialize("/tmp/fm_integration_saves"));
    CHECK(saveSystem.saveToSlot(0, "Full Cycle", state));

    GameplayState loaded;
    CHECK(saveSystem.loadFromSlot(0, loaded));

    // 4. Restore into fresh managers.
    DialogueManager d2;
    InventoryManager i2;
    ProgressionManager s2;
    QuestManager q2;

    // Add skill defs for restore.
    SkillDef swordSkill2;
    swordSkill2.id = "sword";
    swordSkill2.name = "Swordsmanship";
    swordSkill2.maxLevel = 5;
    swordSkill2.xpPerLevel = {20, 40, 60, 80, 100};
    s2.addSkill(swordSkill2);

    // Add quest for restore.
    Quest quest2;
    quest2.id = "hunt";
    quest2.title = "Hunt the Wolves";
    quest2.objectives.push_back(QuestObjective{"kill",
        QuestObjectiveType::Kill, "wolf", 3, 0, false});
    q2.addQuest(quest2);

    // Start a dialogue session on d2 so variables can be stored.
    fm::DialogueTree tree2;
    auto nid2 = tree2.addNode("NPC", "Hello.");
    tree2.setStartNode(nid2);
    d2.startDialogue(tree2);

    GameplaySaveSystem::restoreAll(loaded, d2, i2, s2, q2);

    // 5. Verify restored state.
    // Dialogue variables.
    bool foundGold = false;
    for (const auto& [key, val] : d2.getSessionVariables()) {
        if (key == "gold") {
            CHECK_NEAR(val, 100.0f, 0.001f);
            foundGold = true;
        }
    }
    CHECK(foundGold);

    // Inventory: potion remains in inventory, sword is equipped.
    CHECK(i2.inventory.entries.size() == 1);  // potion only
    CHECK_NEAR(i2.inventory.entries[0].count, 10, 0.001f);
    CHECK(i2.equipment.isEquipped("hands"));

    // Skills.
    CHECK_NEAR(s2.playerLevel, 1, 0.001f);
    CHECK_NEAR(s2.baseStats.strength, 15.0f, 0.001f);
    CHECK_NEAR(s2.skillTree.getSkillLevel("sword")->level, 2, 0.001f);

    // Quests.
    CHECK(q2.totalGoldEarned == 0);
    const auto* restoredQuest = q2.getQuest("hunt");
    CHECK(restoredQuest != nullptr);
    CHECK_NEAR(restoredQuest->objectives[0].currentProgress, 1, 0.001f);

    // Clean up.
    saveSystem.deleteSlot(0);
}

int main() {
    std::printf("=== Gameplay Save/Load Integration Tests (Step 31r) ===\n\n");

    test_dialogue_save();
    test_inventory_save();
    test_skills_save();
    test_quests_save();
    test_state_roundtrip();
    test_save_system();
    test_quick_save();
    test_restore_inventory();
    test_restore_skills();
    test_restore_quests();
    test_integration_full_cycle();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
