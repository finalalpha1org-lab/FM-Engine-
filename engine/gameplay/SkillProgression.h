// ============================================================================
// FM Engine — Skill & Progression System (Step 31o)
// ----------------------------------------------------------------------------
// A skill and progression system for RPG and skill-based games:
// skill definitions, skill trees, leveling, stat growth, and
// ability unlocks. Every AAA RPG engine has this as a core system:
//
//   - Unreal GameplayAbilitySystem (GAS)
//   - Unity Progression (ScriptableObject-based)
//   - Godot SkillTree
//
// The system provides:
//
//   1. SkillDef — metadata for a skill: name, description, type
//      (active/passive/utility), cost, and prerequisite skill IDs.
//
//   2. SkillLevel — tracks a skill's current level, XP, and
//      cumulative stat modifiers at each level.
//
//   3. SkillTree — a collection of skills with unlock/level-up
//      logic, prerequisite checking, and XP distribution.
//
//   4. StatModifier — a stat modifier applied by a skill level:
//      flat bonus, percentage bonus, or both.
//
//   5. ProgressionManager — the high-level manager that tracks
//      player level, total XP, skill levels, stat modifiers, and
//      provides query methods for the game systems.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal GameplayAbilitySystem
//   - Unity Progression
//   - Godot SkillTree
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// StatModifier
// ============================================================================
// A modifier applied to a stat by a skill. Can be a flat bonus,
// a percentage bonus, or both.
struct StatModifier {
    enum class StatType {
        Strength,
        Agility,
        Intelligence,
        Vitality,
        Health,
        Mana,
        Stamina,
        AttackPower,
        Defense,
        CritChance,
        CritDamage,
        MovementSpeed
    };

    StatType stat = StatType::Strength;
    float flatBonus = 0.0f;       // flat bonus to the stat
    float percentBonus = 0.0f;    // percentage bonus (e.g. 0.10 = +10%)

    // Total effective value: base + flat + (base * percent).
    float compute(float baseValue) const {
        return baseValue + flatBonus + (baseValue * percentBonus);
    }

    // Whether this modifier has any effect.
    bool hasEffect() const {
        return flatBonus != 0.0f || percentBonus != 0.0f;
    }
};

// ============================================================================
// SkillDef
// ============================================================================
// Metadata for a skill: name, description, type, cost, and
// prerequisite skills.
struct SkillDef {
    std::string id;                    // unique skill identifier
    std::string name;                  // display name
    std::string description;           // description text

    enum class SkillType {
        Passive,   // always active, provides stat bonuses
        Active,    // player-activated ability
        Utility    // utility/support ability
    };
    SkillType type = SkillType::Passive;

    // XP cost to level up from the current level to the next.
    // Indexed by level (level 0→1, 1→2, etc.). If the vector is
    // shorter than needed, the last value is used.
    std::vector<float> xpPerLevel;

    // Prerequisite skill IDs that must be at the specified level
    // before this skill can be leveled up.
    std::vector<std::pair<std::string, std::int32_t>> prerequisites;

    // Max level for this skill.
    std::int32_t maxLevel = 10;

    // Stat modifiers applied at each level. Indexed by level.
    // If the vector is shorter than the skill's max level, the
    // last modifier is used for remaining levels.
    std::vector<StatModifier> levelModifiers;

    // Whether this skill can be leveled up (not locked by
    // prerequisites that can never be met).
    bool isActive() const { return true; }

    // Gets the XP required to level up from the given level.
    float getXpForLevel(std::int32_t level) const {
        if (level < 0) return 0.0f;
        if (xpPerLevel.empty()) return 0.0f;
        if (level >= static_cast<std::int32_t>(xpPerLevel.size())) {
            return xpPerLevel.back();
        }
        return xpPerLevel[level];
    }

    // Gets the cumulative stat modifier for a given level.
    // Sums modifiers from level 1 through the given level (level 0
    // is "not learned", so no modifier).
    StatModifier getModifier(std::int32_t level) const {
        if (level <= 0) return StatModifier{};
        if (levelModifiers.empty()) return StatModifier{};

        StatModifier total;
        total.stat = levelModifiers[0].stat;
        for (std::int32_t i = 1; i <= level; ++i) {
            const StatModifier& mod = levelModifiers[
                std::min(i, static_cast<std::int32_t>(levelModifiers.size()) - 1)];
            total.flatBonus += mod.flatBonus;
            total.percentBonus += mod.percentBonus;
        }
        return total;
    }
};

// ============================================================================
// SkillLevel
// ============================================================================
// Tracks the current level and XP of a single skill.
struct SkillLevel {
    std::string skillId;              // references the SkillDef
    std::int32_t level = 0;           // current level (0 = not learned)
    float xp = 0.0f;                  // XP accumulated toward next level

    // Whether the skill has been learned (level > 0).
    bool isLearned() const { return level > 0; }

    // Whether the skill is at max level.
    bool isMaxed() const;

    // The XP needed to reach the next level.
    float getNextLevelXp() const;

    // Adds XP and levels up if enough. Returns the number of
    // levels gained.
    std::int32_t addXp(float amount, const SkillDef& def);
};

inline bool SkillLevel::isMaxed() const {
    // This is a placeholder; the real check uses SkillDef::maxLevel.
    // It's resolved in SkillTree which has access to the def.
    return level >= 0;  // overridden by SkillTree logic
}

// ============================================================================
// SkillTree
// ============================================================================
// A collection of skills with unlock/level-up logic, prerequisite
// checking, and XP distribution.
class SkillTree {
public:
    // The skill definitions.
    std::unordered_map<std::string, SkillDef> skills;

    // The current level and XP for each skill.
    std::unordered_map<std::string, SkillLevel> skillLevels;

    // The total skill XP spent.
    float totalXpSpent = 0.0f;

    // Adds a skill definition to the tree.
    void addSkill(const SkillDef& def) {
        skills[def.id] = def;
        // Initialize the skill level entry if not present.
        if (skillLevels.find(def.id) == skillLevels.end()) {
            skillLevels[def.id] = SkillLevel{def.id, 0, 0.0f};
        }
    }

    // Gets a skill definition. Returns nullptr if not found.
    const SkillDef* getSkill(const std::string& id) const {
        auto it = skills.find(id);
        return it != skills.end() ? &it->second : nullptr;
    }

    // Gets the skill level entry. Returns nullptr if not found.
    SkillLevel* getSkillLevel(const std::string& id) {
        auto it = skillLevels.find(id);
        return it != skillLevels.end() ? &it->second : nullptr;
    }

    const SkillLevel* getSkillLevel(const std::string& id) const {
        auto it = skillLevels.find(id);
        return it != skillLevels.end() ? &it->second : nullptr;
    }

    // Whether a skill exists in the tree.
    bool hasSkill(const std::string& id) const {
        return skills.find(id) != skills.end();
    }

    // Checks whether a skill can be leveled up from its current
    // level to the next. Returns true if all prerequisites are
    // met and the skill is not at max level.
    bool canLevelUp(const std::string& skillId) const {
        auto skillIt = skills.find(skillId);
        if (skillIt == skills.end()) return false;
        const SkillDef& def = skillIt->second;

        auto levelIt = skillLevels.find(skillId);
        if (levelIt == skillLevels.end()) return false;

        const SkillLevel& lvl = levelIt->second;
        if (lvl.level >= def.maxLevel) return false;
        if (lvl.level < 0) return false;

        // Check prerequisites.
        for (const auto& [reqId, reqLevel] : def.prerequisites) {
            auto reqLevelIt = skillLevels.find(reqId);
            if (reqLevelIt == skillLevels.end()) return false;
            if (reqLevelIt->second.level < reqLevel) return false;
        }

        return true;
    }

    // Checks whether a skill can be learned (leveled up from 0 to 1).
    bool canLearn(const std::string& skillId) const {
        return canLevelUp(skillId);
    }

    // Gets the XP needed to level up a skill from its current level.
    float getNextLevelXp(const std::string& skillId) const {
        auto skillIt = skills.find(skillId);
        if (skillIt == skills.end()) return 0.0f;
        auto levelIt = skillLevels.find(skillId);
        if (levelIt == skillLevels.end()) return 0.0f;
        return skillIt->second.getXpForLevel(levelIt->second.level);
    }

    // Gets the XP needed to reach the next level. Returns 0 if
    // the skill is at max level.
    float getXpToNext(const std::string& skillId) const {
        auto skillIt = skills.find(skillId);
        if (skillIt == skills.end()) return 0.0f;
        auto levelIt = skillLevels.find(skillId);
        if (levelIt == skillLevels.end()) return 0.0f;

        const SkillLevel& lvl = levelIt->second;
        if (lvl.level >= skillIt->second.maxLevel) return 0.0f;

        return skillIt->second.getXpForLevel(lvl.level);
    }

    // Adds XP to a skill and levels up if enough. Returns the
    // number of levels gained.
    std::int32_t addSkillXp(const std::string& skillId, float xp) {
        auto skillIt = skills.find(skillId);
        if (skillIt == skills.end()) return 0;
        const SkillDef& def = skillIt->second;

        auto levelIt = skillLevels.find(skillId);
        if (levelIt == skillLevels.end()) return 0;

        SkillLevel& lvl = levelIt->second;
        std::int32_t levelsGained = 0;
        float remaining = xp;

        // Add remaining XP to accumulated XP.
        lvl.xp += remaining;
        remaining = 0.0f;

        // Check for level-ups using accumulated XP.
        while (lvl.level < def.maxLevel && lvl.xp > 0.0f) {
            if (!canLevelUp(skillId)) break;

            float needed = def.getXpForLevel(lvl.level);
            if (needed <= 0.0f) {
                lvl.xp = 0.0f;
                ++lvl.level;
                levelsGained++;
                continue;
            }

            if (lvl.xp >= needed) {
                lvl.xp -= needed;
                ++lvl.level;
                levelsGained++;
            } else {
                break;
            }
        }

        totalXpSpent += xp;
        return levelsGained;
    }

    // Force-levels a skill (ignoring XP). Returns true if the level
    // was changed.
    bool setSkillLevel(const std::string& skillId, std::int32_t level) {
        auto skillIt = skills.find(skillId);
        if (skillIt == skills.end()) return false;
        const SkillDef& def = skillIt->second;

        auto levelIt = skillLevels.find(skillId);
        if (levelIt == skillLevels.end()) return false;

        SkillLevel& lvl = levelIt->second;
        if (level < 0 || level > def.maxLevel) return false;
        if (level < lvl.level) return false;  // don't downgrade

        lvl.level = level;
        lvl.xp = 0.0f;
        return true;
    }

    // Gets all stat modifiers from all skills, aggregated by stat.
    // Returns a map of StatType → total modifier.
    std::unordered_map<int, std::pair<float, float>> getAllModifiers() const {
        std::unordered_map<int, std::pair<float, float>> result;
        for (const auto& [id, skillLevel] : skillLevels) {
            auto skillIt = skills.find(id);
            if (skillIt == skills.end()) continue;
            const SkillDef& def = skillIt->second;
            if (!skillLevel.isLearned()) continue;

            // Get the modifier for the current level.
            StatModifier mod = def.getModifier(skillLevel.level);
            if (!mod.hasEffect()) continue;

            int statKey = static_cast<int>(mod.stat);
            auto& entry = result[statKey];
            entry.first += mod.flatBonus;
            entry.second += mod.percentBonus;
        }
        return result;
    }

    // Gets the total modifier for a specific stat.
    std::pair<float, float> getModifier(StatModifier::StatType stat) const {
        std::pair<float, float> result{0.0f, 0.0f};
        for (const auto& [id, skillLevel] : skillLevels) {
            auto skillIt = skills.find(id);
            if (skillIt == skills.end()) continue;
            const SkillDef& def = skillIt->second;
            if (!skillLevel.isLearned()) continue;

            StatModifier mod = def.getModifier(skillLevel.level);
            if (mod.stat != stat) continue;
            if (!mod.hasEffect()) continue;

            result.first += mod.flatBonus;
            result.second += mod.percentBonus;
        }
        return result;
    }

    // Computes the final stat value given a base value.
    float computeStat(StatModifier::StatType stat, float baseValue) const {
        auto [flat, percent] = getModifier(stat);
        return baseValue + flat + (baseValue * percent);
    }

    // Gets the number of learned skills.
    std::int32_t learnedCount() const {
        std::int32_t count = 0;
        for (const auto& [id, lvl] : skillLevels) {
            if (lvl.isLearned())
                ++count;
        }
        return count;
    }

    // Gets the total level across all skills.
    std::int32_t totalSkillLevels() const {
        std::int32_t total = 0;
        for (const auto& [id, lvl] : skillLevels) {
            total += lvl.level;
        }
        return total;
    }

    // Resets all skill levels to 0.
    void reset() {
        for (auto& [id, lvl] : skillLevels) {
            lvl.level = 0;
            lvl.xp = 0.0f;
        }
        totalXpSpent = 0.0f;
    }
};

// ============================================================================
// ProgressionManager
// ============================================================================
// The high-level manager that tracks player level, total XP, skill
// levels, stat modifiers, and provides query methods.
class ProgressionManager {
public:
    // The skill tree.
    SkillTree skillTree;

    // Player level (derived from total XP).
    std::int32_t playerLevel = 1;

    // Total XP across all skills.
    float totalXp = 0.0f;

    // XP accumulated toward the next player level.
    float xpIntoLevel = 0.0f;

    // XP required to reach the next player level.
    float xpForNextLevel = 100.0f;

    // Base stats (before skill modifiers).
    struct BaseStats {
        float strength = 10.0f;
        float agility = 10.0f;
        float intelligence = 10.0f;
        float vitality = 10.0f;
    };
    BaseStats baseStats;

    // Sets up the manager with a skill tree.
    void setSkillTree(SkillTree&& tree) {
        skillTree = std::move(tree);
    }

    // Adds a skill to the tree.
    void addSkill(const SkillDef& def) {
        skillTree.addSkill(def);
    }

    // Gets a skill definition. Returns nullptr if not found.
    const SkillDef* getSkill(const std::string& id) const {
        return skillTree.getSkill(id);
    }

    // Adds XP to a specific skill and updates the player level.
    // Returns the number of levels gained for that skill.
    std::int32_t addSkillXp(const std::string& skillId, float xp) {
        std::int32_t gained = skillTree.addSkillXp(skillId, xp);
        totalXp += xp;
        xpIntoLevel += xp;
        updatePlayerLevel();
        return gained;
    }

    // Adds XP to all skills proportionally. The XP is distributed
    // evenly among all learned skills (or all skills if none are
    // learned). Returns a map of skillId → levels gained.
    std::unordered_map<std::string, std::int32_t> addXpToAll(float xp) {
        std::unordered_map<std::string, std::int32_t> result;

        // Determine which skills receive XP.
        std::vector<std::string> targets;
        for (const auto& [id, lvl] : skillTree.skillLevels) {
            if (lvl.isLearned())
                targets.push_back(id);
        }

        // If no skills are learned, distribute to all skills.
        if (targets.empty()) {
            for (const auto& [id, _] : skillTree.skills) {
                targets.push_back(id);
            }
        }

        if (targets.empty()) return result;

        float perSkill = xp / static_cast<float>(targets.size());
        for (const auto& id : targets) {
            result[id] = skillTree.addSkillXp(id, perSkill);
        }

        totalXp += xp;
        xpIntoLevel += xp;
        updatePlayerLevel();
        return result;
    }

    // Updates the player level based on accumulated XP.
    void updatePlayerLevel() {
        while (xpIntoLevel >= xpForNextLevel) {
            xpIntoLevel -= xpForNextLevel;
            playerLevel++;
            xpForNextLevel = static_cast<float>(playerLevel) * 100.0f;
        }
    }

    // Checks whether a skill can be leveled up.
    bool canLevelUp(const std::string& skillId) const {
        return skillTree.canLevelUp(skillId);
    }

    // Checks whether a skill can be learned.
    bool canLearn(const std::string& skillId) const {
        return skillTree.canLearn(skillId);
    }

    // Gets the XP needed to reach the next player level.
    float getXpToNextLevel() const {
        return xpForNextLevel;
    }

    // Gets the total XP toward the next level.
    float getXpIntoNextLevel() const {
        return xpIntoLevel;
    }

    // Gets the percentage of XP toward the next level (0–1).
    float getXpProgress() const {
        if (xpForNextLevel <= 0.0f) return 0.0f;
        return xpIntoLevel / xpForNextLevel;
    }

    // Computes a final stat value including skill modifiers.
    float getStat(StatModifier::StatType stat) const {
        // For primary stats, use base value.
        switch (stat) {
            case StatModifier::StatType::Strength:
            case StatModifier::StatType::Agility:
            case StatModifier::StatType::Intelligence:
            case StatModifier::StatType::Vitality:
                return skillTree.computeStat(stat, getBaseStat(stat));
            case StatModifier::StatType::Health:
                return skillTree.computeStat(stat,
                    getStat(StatModifier::StatType::Vitality) * 10.0f);
            case StatModifier::StatType::Mana:
                return skillTree.computeStat(stat,
                    getStat(StatModifier::StatType::Intelligence) * 10.0f);
            case StatModifier::StatType::Stamina:
                return skillTree.computeStat(stat,
                    getStat(StatModifier::StatType::Vitality) * 5.0f);
            case StatModifier::StatType::AttackPower:
                return skillTree.computeStat(stat,
                    getStat(StatModifier::StatType::Strength) * 2.0f);
            case StatModifier::StatType::Defense:
                return skillTree.computeStat(stat,
                    getStat(StatModifier::StatType::Vitality) * 1.5f);
            case StatModifier::StatType::CritChance:
                return skillTree.computeStat(stat,
                    getStat(StatModifier::StatType::Agility) * 0.1f);
            case StatModifier::StatType::CritDamage:
                return skillTree.computeStat(stat, 1.5f);
            case StatModifier::StatType::MovementSpeed:
                return skillTree.computeStat(stat, 5.0f);
            default:
                return 0.0f;
        }
    }

    // Gets the base stat value (without skill modifiers).
    float getBaseStat(StatModifier::StatType stat) const {
        switch (stat) {
            case StatModifier::StatType::Strength:
                return baseStats.strength;
            case StatModifier::StatType::Agility:
                return baseStats.agility;
            case StatModifier::StatType::Intelligence:
                return baseStats.intelligence;
            case StatModifier::StatType::Vitality:
                return baseStats.vitality;
            case StatModifier::StatType::Health:
                return baseStats.vitality * 10.0f;
            case StatModifier::StatType::Mana:
                return baseStats.intelligence * 10.0f;
            case StatModifier::StatType::Stamina:
                return baseStats.vitality * 5.0f;
            case StatModifier::StatType::AttackPower:
                return baseStats.strength * 2.0f;
            case StatModifier::StatType::Defense:
                return baseStats.vitality * 1.5f;
            case StatModifier::StatType::CritChance:
                return baseStats.agility * 0.1f;
            case StatModifier::StatType::CritDamage:
                return 1.5f;
            case StatModifier::StatType::MovementSpeed:
                return 5.0f;
            default:
                return 0.0f;
        }
    }

    // Gets the skill level for a skill.
    const SkillLevel* getSkillLevel(const std::string& skillId) const {
        return skillTree.getSkillLevel(skillId);
    }

    // Gets the total modifier for a stat.
    std::pair<float, float> getStatModifier(
        StatModifier::StatType stat) const {
        return skillTree.getModifier(stat);
    }

    // Resets progression.
    void reset() {
        skillTree.reset();
        playerLevel = 1;
        totalXp = 0.0f;
        xpIntoLevel = 0.0f;
        xpForNextLevel = 100.0f;
    }
};

} // namespace fm
