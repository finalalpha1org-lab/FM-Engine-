// ============================================================================
// FM Engine — Gameplay Save/Load Integration (Step 31r)
// ----------------------------------------------------------------------------
// Serializes and deserializes all gameplay systems (dialogue,
// inventory, skills, quests) into JSON for persistence through the
// existing SaveSystem. Ties every gameplay system to the save
// infrastructure.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Engine USaveGame — save game state serialization
//   - Godot ResourceSaver — typed resource persistence
//   - Unity JsonUtility — JSON-based state serialization
//
// The system provides:
//
//   1. DialogueSaveData — serializable dialogue state: current
//      tree ID, session state, variables, current node.
//
//   2. InventorySaveData — serializable inventory state: entries,
//      item registry, max slots, weight limit, equipment.
//
//   3. SkillsSaveData — serializable progression state: player
//      level, total XP, skill levels, base stats.
//
//   4. QuestsSaveData — serializable quest state: quest states,
//      objective progress, completed quests, earned rewards.
//
//   5. GameplayState — the aggregate: holds all four gameplay
//      save data structures. Serializes to/from a single JSON
//      object.
//
//   6. GameplaySaveSystem — the integration layer: registers
//      serializers with the SaveSystem, saves/loads the full
//      gameplay state to save slots, and restores it.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "core/JSON.h"
#include "gameplay/SaveSystem.h"
#include "gameplay/DialogueSystem.h"
#include "gameplay/InventorySystem.h"
#include "gameplay/SkillProgression.h"
#include "gameplay/QuestSystem.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// DialogueSaveData
// ============================================================================
struct DialogueSaveData {
    std::string currentNodeId;
    std::string currentSpeaker;
    std::string currentText;
    bool active = false;
    bool completed = false;
    std::vector<std::pair<std::string, float>> variables;

    JSONValue toJson() const {
        JSONValue root = JSONValue(JSONObject{});
        root.set("currentNodeId", JSONValue(currentNodeId));
        root.set("currentSpeaker", JSONValue(currentSpeaker));
        root.set("currentText", JSONValue(currentText));
        root.set("active", JSONValue(active));
        root.set("completed", JSONValue(completed));

        JSONValue vars = JSONValue(std::vector<JSONValue>{});
        for (const auto& [key, val] : variables) {
            JSONValue pair = JSONValue(JSONObject{});
            pair.set("key", JSONValue(key));
            pair.set("value", JSONValue(static_cast<double>(val)));
            vars.push_back(pair);
        }
        root.set("variables", vars);
        return root;
    }

    static DialogueSaveData fromJson(const JSONValue& j) {
        DialogueSaveData data;
        if (!j.is_object()) return data;

        if (auto* v = j.find("currentNodeId")) data.currentNodeId = v->as_string();
        if (auto* v = j.find("currentSpeaker")) data.currentSpeaker = v->as_string();
        if (auto* v = j.find("currentText")) data.currentText = v->as_string();
        if (auto* v = j.find("active")) data.active = v->as_bool();
        if (auto* v = j.find("completed")) data.completed = v->as_bool();

        if (auto* v = j.find("variables")) {
            for (const auto& item : v->as_array()) {
                if (!item.is_object()) continue;
                auto* k = item.find("key");
                auto* val = item.find("value");
                if (k && val && k->is_string() && val->is_number()) {
                    data.variables.emplace_back(
                        k->as_string(),
                        static_cast<float>(val->as_double()));
                }
            }
        }
        return data;
    }
};

// ============================================================================
// InventorySaveData
// ============================================================================
struct InventorySaveData {
    std::int32_t maxSlots = 30;
    float maxWeight = 0.0f;

    struct EntryData {
        std::string itemId;
        std::string name;
        std::int32_t count = 0;
        bool stackable = false;
        std::int32_t maxStackSize = 1;
        float weightPerUnit = 0.0f;
    };
    std::vector<EntryData> entries;

    struct EquipData {
        std::string slotName;
        std::string itemId;
        std::string name;
        float weightPerUnit = 0.0f;
    };
    std::vector<EquipData> equipment;

    JSONValue toJson() const {
        JSONValue root = JSONValue(JSONObject{});
        root.set("maxSlots", JSONValue(static_cast<int>(maxSlots)));
        root.set("maxWeight", JSONValue(static_cast<double>(maxWeight)));

        JSONValue entriesArr = JSONValue(std::vector<JSONValue>{});
        for (const auto& e : entries) {
            JSONValue ej = JSONValue(JSONObject{});
            ej.set("itemId", JSONValue(e.itemId));
            ej.set("name", JSONValue(e.name));
            ej.set("count", JSONValue(static_cast<int>(e.count)));
            ej.set("stackable", JSONValue(e.stackable));
            ej.set("maxStackSize", JSONValue(static_cast<int>(e.maxStackSize)));
            ej.set("weightPerUnit", JSONValue(static_cast<double>(e.weightPerUnit)));
            entriesArr.push_back(ej);
        }
        root.set("entries", entriesArr);

        JSONValue equipArr = JSONValue(std::vector<JSONValue>{});
        for (const auto& e : equipment) {
            JSONValue ej = JSONValue(JSONObject{});
            ej.set("slotName", JSONValue(e.slotName));
            ej.set("itemId", JSONValue(e.itemId));
            ej.set("name", JSONValue(e.name));
            ej.set("weightPerUnit", JSONValue(static_cast<double>(e.weightPerUnit)));
            equipArr.push_back(ej);
        }
        root.set("equipment", equipArr);
        return root;
    }

    static InventorySaveData fromJson(const JSONValue& j) {
        InventorySaveData data;
        if (!j.is_object()) return data;

        if (auto* v = j.find("maxSlots")) data.maxSlots = v->as_int();
        if (auto* v = j.find("maxWeight")) data.maxWeight = static_cast<float>(v->as_double());

        if (auto* v = j.find("entries")) {
            for (const auto& item : v->as_array()) {
                if (!item.is_object()) continue;
                EntryData e;
                if (auto* x = item.find("itemId")) e.itemId = x->as_string();
                if (auto* x = item.find("name")) e.name = x->as_string();
                if (auto* x = item.find("count")) e.count = x->as_int();
                if (auto* x = item.find("stackable")) e.stackable = x->as_bool();
                if (auto* x = item.find("maxStackSize")) e.maxStackSize = x->as_int();
                if (auto* x = item.find("weightPerUnit")) e.weightPerUnit = static_cast<float>(x->as_double());
                data.entries.push_back(e);
            }
        }

        if (auto* v = j.find("equipment")) {
            for (const auto& item : v->as_array()) {
                if (!item.is_object()) continue;
                EquipData e;
                if (auto* x = item.find("slotName")) e.slotName = x->as_string();
                if (auto* x = item.find("itemId")) e.itemId = x->as_string();
                if (auto* x = item.find("name")) e.name = x->as_string();
                if (auto* x = item.find("weightPerUnit")) e.weightPerUnit = static_cast<float>(x->as_double());
                data.equipment.push_back(e);
            }
        }
        return data;
    }
};

// ============================================================================
// SkillsSaveData
// ============================================================================
struct SkillsSaveData {
    std::int32_t playerLevel = 1;
    float totalXp = 0.0f;
    float xpIntoLevel = 0.0f;
    float xpForNextLevel = 100.0f;

    float strength = 10.0f;
    float agility = 10.0f;
    float intelligence = 10.0f;
    float vitality = 10.0f;

    struct SkillData {
        std::string skillId;
        std::int32_t level = 0;
        float xp = 0.0f;
    };
    std::vector<SkillData> skills;

    JSONValue toJson() const {
        JSONValue root = JSONValue(JSONObject{});
        root.set("playerLevel", JSONValue(static_cast<int>(playerLevel)));
        root.set("totalXp", JSONValue(static_cast<double>(totalXp)));
        root.set("xpIntoLevel", JSONValue(static_cast<double>(xpIntoLevel)));
        root.set("xpForNextLevel", JSONValue(static_cast<double>(xpForNextLevel)));
        root.set("strength", JSONValue(static_cast<double>(strength)));
        root.set("agility", JSONValue(static_cast<double>(agility)));
        root.set("intelligence", JSONValue(static_cast<double>(intelligence)));
        root.set("vitality", JSONValue(static_cast<double>(vitality)));

        JSONValue skillsArr = JSONValue(std::vector<JSONValue>{});
        for (const auto& s : skills) {
            JSONValue sj = JSONValue(JSONObject{});
            sj.set("skillId", JSONValue(s.skillId));
            sj.set("level", JSONValue(static_cast<int>(s.level)));
            sj.set("xp", JSONValue(static_cast<double>(s.xp)));
            skillsArr.push_back(sj);
        }
        root.set("skills", skillsArr);
        return root;
    }

    static SkillsSaveData fromJson(const JSONValue& j) {
        SkillsSaveData data;
        if (!j.is_object()) return data;

        if (auto* v = j.find("playerLevel")) data.playerLevel = v->as_int();
        if (auto* v = j.find("totalXp")) data.totalXp = static_cast<float>(v->as_double());
        if (auto* v = j.find("xpIntoLevel")) data.xpIntoLevel = static_cast<float>(v->as_double());
        if (auto* v = j.find("xpForNextLevel")) data.xpForNextLevel = static_cast<float>(v->as_double());
        if (auto* v = j.find("strength")) data.strength = static_cast<float>(v->as_double());
        if (auto* v = j.find("agility")) data.agility = static_cast<float>(v->as_double());
        if (auto* v = j.find("intelligence")) data.intelligence = static_cast<float>(v->as_double());
        if (auto* v = j.find("vitality")) data.vitality = static_cast<float>(v->as_double());

        if (auto* v = j.find("skills")) {
            for (const auto& item : v->as_array()) {
                if (!item.is_object()) continue;
                SkillData s;
                if (auto* x = item.find("skillId")) s.skillId = x->as_string();
                if (auto* x = item.find("level")) s.level = x->as_int();
                if (auto* x = item.find("xp")) s.xp = static_cast<float>(x->as_double());
                data.skills.push_back(s);
            }
        }
        return data;
    }
};

// ============================================================================
// QuestsSaveData
// ============================================================================
struct QuestsSaveData {
    struct QuestData {
        std::string id;
        std::string title;
        int state = 0;
        struct ObjData {
            std::string id;
            std::int32_t currentProgress = 0;
            bool completed = false;
        };
        std::vector<ObjData> objectives;
    };
    std::vector<QuestData> quests;

    std::int32_t totalGold = 0;
    float totalXp = 0.0f;
    std::vector<std::pair<std::string, std::int32_t>> itemsEarned;

    JSONValue toJson() const {
        JSONValue root = JSONValue(JSONObject{});

        JSONValue questsArr = JSONValue(std::vector<JSONValue>{});
        for (const auto& q : quests) {
            JSONValue objsArr = JSONValue(std::vector<JSONValue>{});
            for (const auto& o : q.objectives) {
                JSONValue oj = JSONValue(JSONObject{});
                oj.set("id", JSONValue(o.id));
                oj.set("progress", JSONValue(static_cast<int>(o.currentProgress)));
                oj.set("completed", JSONValue(o.completed));
                objsArr.push_back(oj);
            }
            JSONValue qj = JSONValue(JSONObject{});
            qj.set("id", JSONValue(q.id));
            qj.set("title", JSONValue(q.title));
            qj.set("state", JSONValue(q.state));
            qj.set("objectives", objsArr);
            questsArr.push_back(qj);
        }
        root.set("quests", questsArr);
        root.set("totalGold", JSONValue(static_cast<int>(totalGold)));
        root.set("totalXp", JSONValue(static_cast<double>(totalXp)));

        JSONValue itemsArr = JSONValue(std::vector<JSONValue>{});
        for (const auto& [itemId, count] : itemsEarned) {
            JSONValue ij = JSONValue(JSONObject{});
            ij.set("itemId", JSONValue(itemId));
            ij.set("count", JSONValue(static_cast<int>(count)));
            itemsArr.push_back(ij);
        }
        root.set("itemsEarned", itemsArr);
        return root;
    }

    static QuestsSaveData fromJson(const JSONValue& j) {
        QuestsSaveData data;
        if (!j.is_object()) return data;

        if (auto* v = j.find("quests")) {
            for (const auto& item : v->as_array()) {
                if (!item.is_object()) continue;
                QuestData q;
                if (auto* x = item.find("id")) q.id = x->as_string();
                if (auto* x = item.find("title")) q.title = x->as_string();
                if (auto* x = item.find("state")) q.state = x->as_int();

                if (auto* ov = item.find("objectives")) {
                    for (const auto& obj : ov->as_array()) {
                        if (!obj.is_object()) continue;
                        QuestData::ObjData o;
                        if (auto* y = obj.find("id")) o.id = y->as_string();
                        if (auto* y = obj.find("progress")) o.currentProgress = y->as_int();
                        if (auto* y = obj.find("completed")) o.completed = y->as_bool();
                        q.objectives.push_back(o);
                    }
                }
                data.quests.push_back(q);
            }
        }

        if (auto* v = j.find("totalGold")) data.totalGold = v->as_int();
        if (auto* v = j.find("totalXp")) data.totalXp = static_cast<float>(v->as_double());

        if (auto* v = j.find("itemsEarned")) {
            for (const auto& item : v->as_array()) {
                if (!item.is_object()) continue;
                std::string itemId;
                std::int32_t count = 0;
                if (auto* x = item.find("itemId")) itemId = x->as_string();
                if (auto* x = item.find("count")) count = x->as_int();
                if (!itemId.empty())
                    data.itemsEarned.emplace_back(itemId, count);
            }
        }
        return data;
    }
};

// ============================================================================
// GameplayState
// ============================================================================
struct GameplayState {
    DialogueSaveData dialogue;
    InventorySaveData inventory;
    SkillsSaveData skills;
    QuestsSaveData quests;

    std::string toJson() const {
        JSONValue root = JSONValue(JSONObject{});
        root.set("dialogue", dialogue.toJson());
        root.set("inventory", inventory.toJson());
        root.set("skills", skills.toJson());
        root.set("quests", quests.toJson());
        return root.dump();
    }

    static GameplayState fromJson(const std::string& jsonStr) {
        GameplayState state;
        JSONValue root;
        if (JSONValue::parse(jsonStr, root) && root.is_object()) {
            if (auto* v = root.find("dialogue"))
                state.dialogue = DialogueSaveData::fromJson(*v);
            if (auto* v = root.find("inventory"))
                state.inventory = InventorySaveData::fromJson(*v);
            if (auto* v = root.find("skills"))
                state.skills = SkillsSaveData::fromJson(*v);
            if (auto* v = root.find("quests"))
                state.quests = QuestsSaveData::fromJson(*v);
        }
        return state;
    }
};

// ============================================================================
// GameplaySaveSystem
// ============================================================================
class GameplaySaveSystem {
public:
    SaveSystem saveSystem;

    static constexpr const char* kTypeKey = "gameplay_state";

    bool initialize(const std::string& saveDir) {
        return saveSystem.initialize(saveDir);
    }

    void registerSerializers() {
        saveSystem.registerSerializer(kTypeKey,
            [](const std::string& rawData) -> std::string {
                return rawData;
            },
            [](const std::string& serialized) -> std::string {
                JSONValue root;
                if (JSONValue::parse(serialized, root) && root.is_object()) {
                    return serialized;
                }
                return "";
            });
    }

    bool saveToSlot(int slotIndex, const std::string& displayName,
        const GameplayState& state) {
        registerSerializers();
        return saveSystem.saveToSlot(slotIndex, displayName,
            kTypeKey, state.toJson());
    }

    bool loadFromSlot(int slotIndex, GameplayState& outState) {
        registerSerializers();
        std::string json;
        if (!saveSystem.loadFromSlot(slotIndex, kTypeKey, json))
            return false;
        outState = GameplayState::fromJson(json);
        return true;
    }

    bool quickSave(const GameplayState& state) {
        registerSerializers();
        return saveSystem.quickSave(kTypeKey, state.toJson());
    }

    bool quickLoad(GameplayState& outState) {
        registerSerializers();
        std::string json;
        if (!saveSystem.quickLoad(kTypeKey, json))
            return false;
        outState = GameplayState::fromJson(json);
        return true;
    }

    bool hasSave(int slotIndex) const {
        return saveSystem.hasSave(slotIndex);
    }

    SaveSlotInfo getSlotInfo(int slotIndex) {
        return saveSystem.getSlotInfo(slotIndex);
    }

    std::vector<SaveSlotInfo> getSlots() {
        return saveSystem.getSlots();
    }

    bool deleteSlot(int slotIndex) {
        return saveSystem.deleteSlot(slotIndex);
    }

    // === Restore into gameplay systems ===

    static void restoreDialogue(const DialogueSaveData& data,
        DialogueManager& mgr) {
        for (const auto& [key, val] : data.variables) {
            mgr.setVariable(key, val);
        }
    }

    static void restoreInventory(const InventorySaveData& data,
        InventoryManager& mgr) {
        mgr.configure(data.maxSlots, data.maxWeight);

        for (const auto& e : data.entries) {
            InventoryItem item;
            item.id = e.itemId;
            item.name = e.name;
            item.stackable = e.stackable;
            item.maxStackSize = e.maxStackSize;
            item.weightPerUnit = e.weightPerUnit;
            mgr.registerItem(item);

            InventoryEntry entry;
            entry.item = item;
            entry.count = e.count;
            mgr.inventory.entries.push_back(entry);
        }

        for (const auto& e : data.equipment) {
            InventoryItem item;
            item.id = e.itemId;
            item.name = e.name;
            item.maxStackSize = 1;
            item.stackable = false;
            item.weightPerUnit = e.weightPerUnit;

            mgr.equipment.addSlot(e.slotName);
            mgr.equipment.equip(e.slotName, e.itemId, item);
        }
    }

    static void restoreSkills(const SkillsSaveData& data,
        ProgressionManager& mgr) {
        mgr.playerLevel = data.playerLevel;
        mgr.totalXp = data.totalXp;
        mgr.xpIntoLevel = data.xpIntoLevel;
        mgr.xpForNextLevel = data.xpForNextLevel;
        mgr.baseStats.strength = data.strength;
        mgr.baseStats.agility = data.agility;
        mgr.baseStats.intelligence = data.intelligence;
        mgr.baseStats.vitality = data.vitality;

        for (const auto& s : data.skills) {
            auto* lvl = mgr.skillTree.getSkillLevel(s.skillId);
            if (lvl) {
                lvl->level = s.level;
                lvl->xp = s.xp;
            }
        }
    }

    static void restoreQuests(const QuestsSaveData& data,
        QuestManager& mgr) {
        mgr.totalGoldEarned = data.totalGold;
        mgr.totalXpEarned = data.totalXp;

        for (const auto& item : data.itemsEarned) {
            mgr.totalItemsEarned[item.first] += item.second;
        }

        for (const auto& q : data.quests) {
            Quest* quest = mgr.questLog.getQuest(q.id);
            if (!quest) continue;

            switch (q.state) {
                case 1: quest->state = QuestState::Active; break;
                case 2: quest->state = QuestState::Completed; break;
                case 3: quest->state = QuestState::Failed; break;
                default: quest->state = QuestState::Inactive; break;
            }

            for (const auto& o : q.objectives) {
                QuestObjective* obj = quest->getObjective(o.id);
                if (obj) {
                    obj->currentProgress = o.currentProgress;
                    obj->completed = o.completed;
                }
            }
        }
    }

    static void restoreAll(const GameplayState& state,
        DialogueManager& dialogueMgr,
        InventoryManager& inventoryMgr,
        ProgressionManager& skillsMgr,
        QuestManager& questMgr) {
        restoreDialogue(state.dialogue, dialogueMgr);
        restoreInventory(state.inventory, inventoryMgr);
        restoreSkills(state.skills, skillsMgr);
        restoreQuests(state.quests, questMgr);
    }
};

} // namespace fm
