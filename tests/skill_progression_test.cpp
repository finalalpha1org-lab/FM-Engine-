// ============================================================================
// FM Engine — Skill & Progression System Tests (Step 31o)
// ----------------------------------------------------------------------------
// Tests for StatModifier, SkillDef, SkillLevel, SkillTree, and
// ProgressionManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/SkillProgression.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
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

using fm::StatModifier;
using fm::SkillDef;
using fm::SkillLevel;
using fm::SkillTree;
using fm::ProgressionManager;

// ============================================================================
// StatModifier
// ============================================================================
static void test_stat_modifier() {
    std::printf("-- StatModifier --\n");

    StatModifier mod;
    mod.stat = StatModifier::StatType::Strength;
    mod.flatBonus = 5.0f;
    mod.percentBonus = 0.10f;

    CHECK(mod.hasEffect());
    CHECK_NEAR(mod.compute(100.0f), 115.0f, 0.001f);  // 100 + 5 + 10

    // Zero modifier.
    StatModifier zero;
    CHECK(!zero.hasEffect());
    CHECK_NEAR(zero.compute(100.0f), 100.0f, 0.001f);

    // Percent only.
    StatModifier pctOnly;
    pctOnly.percentBonus = 0.25f;
    CHECK_NEAR(pctOnly.compute(80.0f), 100.0f, 0.001f);  // 80 * 1.25

    // Flat only.
    StatModifier flatOnly;
    flatOnly.flatBonus = -10.0f;
    CHECK_NEAR(flatOnly.compute(50.0f), 40.0f, 0.001f);
}

// ============================================================================
// SkillDef
// ============================================================================
static void test_skill_def() {
    std::printf("-- SkillDef --\n");

    SkillDef def;
    def.id = "fireball";
    def.name = "Fireball";
    def.type = SkillDef::SkillType::Active;
    def.maxLevel = 5;
    def.xpPerLevel = {10, 20, 30, 40, 50};

    CHECK(def.id == "fireball");
    CHECK(def.name == "Fireball");
    CHECK(def.type == SkillDef::SkillType::Active);
    CHECK(def.maxLevel == 5);

    // XP per level.
    CHECK_NEAR(def.getXpForLevel(0), 10.0f, 0.001f);
    CHECK_NEAR(def.getXpForLevel(1), 20.0f, 0.001f);
    CHECK_NEAR(def.getXpForLevel(4), 50.0f, 0.001f);
    // Level beyond array — use last value.
    CHECK_NEAR(def.getXpForLevel(6), 50.0f, 0.001f);
    // Negative level.
    CHECK_NEAR(def.getXpForLevel(-1), 0.0f, 0.001f);

    // Stat modifiers.
    StatModifier mod;
    mod.stat = StatModifier::StatType::Strength;
    mod.flatBonus = 2.0f;
    def.levelModifiers = {mod, mod, mod};

    // getModifier is cumulative: level 0 = 0, level 2 = 2+2=4, level 4 = 4*2=8.
    CHECK_NEAR(def.getModifier(0).flatBonus, 0.0f, 0.001f);
    CHECK_NEAR(def.getModifier(2).flatBonus, 4.0f, 0.001f);
    // Level beyond array — use last modifier, accumulate all 4.
    CHECK_NEAR(def.getModifier(4).flatBonus, 8.0f, 0.001f);
}

// ============================================================================
// SkillTree: add and query
// ============================================================================
static void test_skill_tree_basic() {
    std::printf("-- SkillTree: Basic --\n");

    SkillTree tree;

    SkillDef sword;
    sword.id = "sword";
    sword.name = "Swordsmanship";
    sword.type = SkillDef::SkillType::Passive;
    sword.maxLevel = 3;
    sword.xpPerLevel = {10, 20, 30};
    tree.addSkill(sword);

    SkillDef archery;
    archery.id = "archery";
    archery.name = "Archery";
    archery.type = SkillDef::SkillType::Passive;
    archery.maxLevel = 3;
    archery.xpPerLevel = {10, 20, 30};
    tree.addSkill(archery);

    CHECK(tree.hasSkill("sword"));
    CHECK(tree.hasSkill("archery"));
    CHECK(!tree.hasSkill("magic"));

    CHECK(tree.getSkill("sword") != nullptr);
    CHECK(tree.getSkill("magic") == nullptr);

    CHECK(tree.getSkillLevel("sword") != nullptr);
    CHECK_NEAR(tree.getSkillLevel("sword")->level, 0, 0.001f);
}

// ============================================================================
// SkillTree: XP and leveling
// ============================================================================
static void test_skill_tree_xp() {
    std::printf("-- SkillTree: XP & Leveling --\n");

    SkillTree tree;

    SkillDef fireball;
    fireball.id = "fireball";
    fireball.name = "Fireball";
    fireball.type = SkillDef::SkillType::Active;
    fireball.maxLevel = 3;
    fireball.xpPerLevel = {10, 20, 30};
    tree.addSkill(fireball);

    // Add 10 XP — should level up to 1.
    std::int32_t gained = tree.addSkillXp("fireball", 10.0f);
    CHECK(gained == 1);
    CHECK_NEAR(tree.getSkillLevel("fireball")->level, 1, 0.001f);

    // Add 20 XP — should level up to 2.
    gained = tree.addSkillXp("fireball", 20.0f);
    CHECK(gained == 1);
    CHECK_NEAR(tree.getSkillLevel("fireball")->level, 2, 0.001f);

    // Add 30 XP — should level up to 3 (max).
    gained = tree.addSkillXp("fireball", 30.0f);
    CHECK(gained == 1);
    CHECK_NEAR(tree.getSkillLevel("fireball")->level, 3, 0.001f);

    // Add more — should be capped at max level.
    gained = tree.addSkillXp("fireball", 100.0f);
    CHECK(gained == 0);
    CHECK_NEAR(tree.getSkillLevel("fireball")->level, 3, 0.001f);

    // Partial XP — should not level up yet.
    SkillDef sword;
    sword.id = "sword";
    sword.name = "Sword";
    sword.maxLevel = 2;
    sword.xpPerLevel = {10, 20};
    tree.addSkill(sword);

    gained = tree.addSkillXp("sword", 5.0f);
    CHECK(gained == 0);
    CHECK_NEAR(tree.getSkillLevel("sword")->level, 0, 0.001f);
    CHECK_NEAR(tree.getSkillLevel("sword")->xp, 5.0f, 0.001f);

    // Add 5 more — should now level up.
    gained = tree.addSkillXp("sword", 5.0f);
    CHECK(gained == 1);
    CHECK_NEAR(tree.getSkillLevel("sword")->level, 1, 0.001f);
}

// ============================================================================
// SkillTree: prerequisites
// ============================================================================
static void test_skill_tree_prerequisites() {
    std::printf("-- SkillTree: Prerequisites --\n");

    SkillTree tree;

    SkillDef fire;
    fire.id = "fire";
    fire.name = "Fire Magic";
    fire.maxLevel = 3;
    fire.xpPerLevel = {10, 10, 10};
    tree.addSkill(fire);

    SkillDef fireball;
    fireball.id = "fireball";
    fireball.name = "Fireball";
    fireball.maxLevel = 2;
    fireball.xpPerLevel = {20, 20};
    fireball.prerequisites = {{"fire", 2}};  // requires fire level 2
    tree.addSkill(fireball);

    // Fireball cannot be leveled up without fire at level 2.
    CHECK(!tree.canLevelUp("fireball"));
    CHECK(!tree.canLearn("fireball"));

    // Level up fire to 2.
    tree.addSkillXp("fire", 10.0f);  // level 1
    tree.addSkillXp("fire", 10.0f);  // level 2
    CHECK_NEAR(tree.getSkillLevel("fire")->level, 2, 0.001f);

    // Now fireball can be leveled up.
    CHECK(tree.canLevelUp("fireball"));
    CHECK(tree.canLearn("fireball"));

    // Level up fireball.
    std::int32_t gained = tree.addSkillXp("fireball", 20.0f);
    CHECK(gained == 1);
    CHECK_NEAR(tree.getSkillLevel("fireball")->level, 1, 0.001f);

    // Multiple prerequisites.
    SkillDef iceball;
    iceball.id = "iceball";
    iceball.name = "Iceball";
    iceball.maxLevel = 1;
    iceball.xpPerLevel = {50};
    iceball.prerequisites = {{"fire", 2}, {"fireball", 1}};
    tree.addSkill(iceball);

    // Iceball requires fire=2 (met) AND fireball=1 (met).
    CHECK(tree.canLevelUp("iceball"));
    tree.addSkillXp("iceball", 50.0f);
    CHECK_NEAR(tree.getSkillLevel("iceball")->level, 1, 0.001f);
}

// ============================================================================
// SkillTree: stat modifiers
// ============================================================================
static void test_skill_tree_modifiers() {
    std::printf("-- SkillTree: Stat Modifiers --\n");

    SkillTree tree;

    SkillDef strength;
    strength.id = "strength";
    strength.name = "Strength Training";
    strength.maxLevel = 3;
    strength.xpPerLevel = {10, 10, 10};
    StatModifier mod;
    mod.stat = StatModifier::StatType::Strength;
    mod.flatBonus = 5.0f;
    strength.levelModifiers = {mod, mod, mod};
    tree.addSkill(strength);

    SkillDef archery;
    archery.id = "archery";
    archery.name = "Archery";
    archery.maxLevel = 2;
    archery.xpPerLevel = {10, 10};
    StatModifier archMod;
    archMod.stat = StatModifier::StatType::Agility;
    archMod.flatBonus = 3.0f;
    archery.levelModifiers = {archMod, archMod};
    tree.addSkill(archery);

    // Initially no modifiers (skills not learned).
    auto result = tree.getModifier(StatModifier::StatType::Strength);
    CHECK_NEAR(result.first, 0.0f, 0.001f);

    // Level up strength to 1 — +5 flat.
    tree.addSkillXp("strength", 10.0f);
    result = tree.getModifier(StatModifier::StatType::Strength);
    CHECK_NEAR(result.first, 5.0f, 0.001f);

    // Level up strength to 2 — accumulated +10 (5 per level).
    tree.addSkillXp("strength", 10.0f);
    result = tree.getModifier(StatModifier::StatType::Strength);
    CHECK_NEAR(result.first, 10.0f, 0.001f);

    // Level up archery — +3 agility.
    tree.addSkillXp("archery", 10.0f);
    result = tree.getModifier(StatModifier::StatType::Agility);
    CHECK_NEAR(result.first, 3.0f, 0.001f);

    // Compute stat.
    float str = tree.computeStat(StatModifier::StatType::Strength, 20.0f);
    CHECK_NEAR(str, 30.0f, 0.001f);  // 20 + 10
}

// ============================================================================
// SkillTree: set skill level
// ============================================================================
static void test_skill_tree_set_level() {
    std::printf("-- SkillTree: Set Skill Level --\n");

    SkillTree tree;

    SkillDef fire;
    fire.id = "fire";
    fire.name = "Fire";
    fire.maxLevel = 5;
    fire.xpPerLevel = {10, 10, 10, 10, 10};
    tree.addSkill(fire);

    // Set to level 3.
    bool ok = tree.setSkillLevel("fire", 3);
    CHECK(ok);
    CHECK_NEAR(tree.getSkillLevel("fire")->level, 3, 0.001f);

    // Try to downgrade — should fail.
    ok = tree.setSkillLevel("fire", 1);
    CHECK(!ok);
    CHECK_NEAR(tree.getSkillLevel("fire")->level, 3, 0.001f);

    // Set to max.
    ok = tree.setSkillLevel("fire", 5);
    CHECK(ok);
    CHECK_NEAR(tree.getSkillLevel("fire")->level, 5, 0.001f);

    // Try to go above max.
    ok = tree.setSkillLevel("fire", 6);
    CHECK(!ok);

    // Non-existent skill.
    ok = tree.setSkillLevel("nonexistent", 1);
    CHECK(!ok);
}

// ============================================================================
// SkillTree: counts and reset
// ============================================================================
static void test_skill_tree_counts() {
    std::printf("-- SkillTree: Counts & Reset --\n");

    SkillTree tree;

    SkillDef a;
    a.id = "a"; a.maxLevel = 3; a.xpPerLevel = {10, 10, 10};
    SkillDef b;
    b.id = "b"; b.maxLevel = 2; b.xpPerLevel = {10, 10};
    SkillDef c;
    c.id = "c"; c.maxLevel = 1; c.xpPerLevel = {10};
    tree.addSkill(a);
    tree.addSkill(b);
    tree.addSkill(c);

    // Initially nothing learned.
    CHECK(tree.learnedCount() == 0);
    CHECK(tree.totalSkillLevels() == 0);

    // Learn a to level 2, b to level 1.
    tree.addSkillXp("a", 20.0f);
    tree.addSkillXp("b", 10.0f);

    CHECK(tree.learnedCount() == 2);
    CHECK_NEAR(tree.totalSkillLevels(), 3, 0.001f);  // 2 + 1

    // Reset.
    tree.reset();
    CHECK(tree.learnedCount() == 0);
    CHECK(tree.totalSkillLevels() == 0);
}

// ============================================================================
// ProgressionManager: basic
// ============================================================================
static void test_manager_basic() {
    std::printf("-- ProgressionManager: Basic --\n");

    ProgressionManager mgr;

    SkillDef fireball;
    fireball.id = "fireball";
    fireball.name = "Fireball";
    fireball.type = SkillDef::SkillType::Active;
    fireball.maxLevel = 3;
    fireball.xpPerLevel = {10, 20, 30};
    mgr.addSkill(fireball);

    // Initial state.
    CHECK_NEAR(mgr.playerLevel, 1, 0.001f);
    CHECK_NEAR(mgr.totalXp, 0.0f, 0.001f);

    // Add XP to skill.
    std::int32_t gained = mgr.addSkillXp("fireball", 10.0f);
    CHECK(gained == 1);
    CHECK_NEAR(mgr.totalXp, 10.0f, 0.001f);

    // Player level should update.
    // totalXp = 10, xpForNextLevel = 100 → level = 1 + 0 = 1.
    CHECK_NEAR(mgr.playerLevel, 1, 0.001f);

    // Add more to reach level 2.
    mgr.addSkillXp("fireball", 90.0f);  // totalXp = 100
    CHECK_NEAR(mgr.playerLevel, 2, 0.001f);
    CHECK_NEAR(mgr.getXpToNextLevel(), 200.0f, 0.001f);  // 2 * 100
}

// ============================================================================
// ProgressionManager: stat computation
// ============================================================================
static void test_manager_stats() {
    std::printf("-- ProgressionManager: Stats --\n");

    ProgressionManager mgr;

    // Set base stats.
    mgr.baseStats.strength = 10.0f;
    mgr.baseStats.agility = 10.0f;
    mgr.baseStats.intelligence = 10.0f;
    mgr.baseStats.vitality = 10.0f;

    // No skills — stats should equal base.
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::Strength), 10.0f, 0.001f);
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::Agility), 10.0f, 0.001f);

    // Add a strength skill.
    SkillDef str;
    str.id = "strength";
    str.name = "Strength";
    str.maxLevel = 2;
    str.xpPerLevel = {10, 10};
    StatModifier mod;
    mod.stat = StatModifier::StatType::Strength;
    mod.flatBonus = 5.0f;
    str.levelModifiers = {mod, mod};
    mgr.addSkill(str);

    mgr.addSkillXp("strength", 10.0f);  // level 1
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::Strength), 15.0f, 0.001f);

    mgr.addSkillXp("strength", 10.0f);  // level 2
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::Strength), 20.0f, 0.001f);

    // Derived stats.
    // Health = vitality * 10 = 100.
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::Health), 100.0f, 0.001f);

    // Attack power = strength * 2 = 20 * 2 = 40.
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::AttackPower), 40.0f, 0.001f);

    // Defense = vitality * 1.5 = 15.
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::Defense), 15.0f, 0.001f);
}

// ============================================================================
// ProgressionManager: XP to all skills
// ============================================================================
static void test_manager_xp_to_all() {
    std::printf("-- ProgressionManager: XP to All --\n");

    ProgressionManager mgr;

    SkillDef a;
    a.id = "a"; a.maxLevel = 3; a.xpPerLevel = {10, 10, 10};
    SkillDef b;
    b.id = "b"; b.maxLevel = 3; b.xpPerLevel = {10, 10, 10};
    mgr.addSkill(a);
    mgr.addSkill(b);

    // Learn both skills first.
    mgr.addSkillXp("a", 10.0f);
    mgr.addSkillXp("b", 10.0f);

    CHECK_NEAR(mgr.getSkillLevel("a")->level, 1, 0.001f);
    CHECK_NEAR(mgr.getSkillLevel("b")->level, 1, 0.001f);

    // Add 20 XP to all — 10 each.
    auto result = mgr.addXpToAll(20.0f);
    CHECK(result["a"] == 1);
    CHECK(result["b"] == 1);
    CHECK_NEAR(mgr.getSkillLevel("a")->level, 2, 0.001f);
    CHECK_NEAR(mgr.getSkillLevel("b")->level, 2, 0.001f);
}

// ============================================================================
// ProgressionManager: XP progress
// ============================================================================
static void test_manager_xp_progress() {
    std::printf("-- ProgressionManager: XP Progress --\n");

    ProgressionManager mgr;

    SkillDef skill;
    skill.id = "s"; skill.maxLevel = 5; skill.xpPerLevel = {10, 10, 10, 10, 10};
    mgr.addSkill(skill);

    // Add 50 XP total.
    mgr.addSkillXp("s", 50.0f);

    // totalXp = 50, xpForNextLevel = 100.
    CHECK_NEAR(mgr.getXpIntoNextLevel(), 50.0f, 0.001f);
    CHECK_NEAR(mgr.getXpProgress(), 0.5f, 0.001f);

    // Add 50 more — should hit level 2.
    mgr.addSkillXp("s", 50.0f);
    CHECK_NEAR(mgr.playerLevel, 2, 0.001f);
    CHECK_NEAR(mgr.getXpIntoNextLevel(), 0.0f, 0.001f);
    CHECK_NEAR(mgr.getXpProgress(), 0.0f, 0.001f);
}

// ============================================================================
// Integration: full RPG progression
// ============================================================================
static void test_integration_rpg() {
    std::printf("-- Integration: RPG Progression --\n");

    ProgressionManager mgr;

    // Base stats.
    mgr.baseStats.strength = 10.0f;
    mgr.baseStats.agility = 10.0f;
    mgr.baseStats.intelligence = 10.0f;
    mgr.baseStats.vitality = 10.0f;

    // Skill tree: weapon skills + passive stat skills.
    SkillDef sword;
    sword.id = "sword";
    sword.name = "Swordsmanship";
    sword.type = SkillDef::SkillType::Passive;
    sword.maxLevel = 3;
    sword.xpPerLevel = {20, 40, 60};
    StatModifier swordMod;
    swordMod.stat = StatModifier::StatType::AttackPower;
    swordMod.flatBonus = 10.0f;
    sword.levelModifiers = {swordMod, swordMod, swordMod};
    mgr.addSkill(sword);

    SkillDef armor;
    armor.id = "armor";
    armor.name = "Armor Training";
    armor.type = SkillDef::SkillType::Passive;
    armor.maxLevel = 3;
    armor.xpPerLevel = {20, 40, 60};
    StatModifier armorMod;
    armorMod.stat = StatModifier::StatType::Defense;
    armorMod.flatBonus = 5.0f;
    armor.levelModifiers = {armorMod, armorMod, armorMod};
    mgr.addSkill(armor);

    SkillDef critical;
    critical.id = "critical";
    critical.name = "Critical Strikes";
    critical.type = SkillDef::SkillType::Passive;
    critical.maxLevel = 2;
    critical.xpPerLevel = {30, 50};
    critical.prerequisites = {{"sword", 2}};
    StatModifier critMod;
    critMod.stat = StatModifier::StatType::CritChance;
    critMod.flatBonus = 0.05f;  // +5% crit
    critical.levelModifiers = {critMod, critMod};
    mgr.addSkill(critical);

    // Level up sword to 2.
    mgr.addSkillXp("sword", 60.0f);  // 20 + 40 = 60, level 2
    CHECK_NEAR(mgr.getSkillLevel("sword")->level, 2, 0.001f);

    // Attack power = strength(10) * 2 + sword bonus(2 levels * 10 = 20) = 40.
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::AttackPower), 40.0f, 0.001f);

    // Level up armor to 1.
    mgr.addSkillXp("armor", 20.0f);
    CHECK_NEAR(mgr.getSkillLevel("armor")->level, 1, 0.001f);

    // Defense = vitality(10) * 1.5 + armor bonus(5) = 20.
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::Defense), 20.0f, 0.001f);

    // Critical strike requires sword level 2 — now available.
    CHECK(mgr.canLearn("critical"));
    mgr.addSkillXp("critical", 30.0f);
    CHECK_NEAR(mgr.getSkillLevel("critical")->level, 1, 0.001f);

    // Crit chance = agility(10) * 0.1 + crit bonus(0.05) = 1.05.
    CHECK_NEAR(mgr.getStat(StatModifier::StatType::CritChance), 1.05f, 0.001f);

    // Check total XP and level.
    CHECK(mgr.totalXp >= 110.0f);
    CHECK(mgr.playerLevel >= 1);
}

int main() {
    std::printf("=== Skill & Progression System Tests (Step 31o) ===\n\n");

    test_stat_modifier();
    test_skill_def();
    test_skill_tree_basic();
    test_skill_tree_xp();
    test_skill_tree_prerequisites();
    test_skill_tree_modifiers();
    test_skill_tree_set_level();
    test_skill_tree_counts();
    test_manager_basic();
    test_manager_stats();
    test_manager_xp_to_all();
    test_manager_xp_progress();
    test_integration_rpg();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
