// ============================================================================
// FM Engine — Combat System Tests (Step 31s)
// ----------------------------------------------------------------------------
// Tests for DamageType, DamageInfo, HealthComponent, HitDetector,
// CriticalHitSystem, ComboSystem, Combatant, and CombatManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/CombatSystem.h"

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

using fm::DamageType;
using fm::DamageInfo;
using fm::HealthComponent;
using fm::HitDetector;
using fm::CriticalHitSystem;
using fm::ComboSystem;
using fm::Combatant;
using fm::CombatManager;
using fm::AudioVector3;
using fm::AudioOcclusion;

// ============================================================================
// DamageType
// ============================================================================
static void test_damage_type() {
    std::printf("-- DamageType --\n");

    auto physical = fm::getDamageTypeDef(DamageType::Physical);
    CHECK(physical.type == DamageType::Physical);
    CHECK(physical.name == "Physical");
    CHECK_NEAR(physical.modifier, 1.0f, 0.001f);
    CHECK(!physical.ignoresArmor);

    auto magical = fm::getDamageTypeDef(DamageType::Magical);
    CHECK(magical.type == DamageType::Magical);
    CHECK(magical.name == "Magical");
    CHECK(!magical.ignoresArmor);

    auto trueDmg = fm::getDamageTypeDef(DamageType::True);
    CHECK(trueDmg.type == DamageType::True);
    CHECK(trueDmg.ignoresArmor);

    auto healing = fm::getDamageTypeDef(DamageType::Healing);
    CHECK(healing.type == DamageType::Healing);
}

// ============================================================================
// DamageInfo
// ============================================================================
static void test_damage_info() {
    std::printf("-- DamageInfo --\n");

    DamageInfo info;
    info.amount = 20.0f;
    info.type = DamageType::Physical;
    info.sourceId = "sword";
    info.targetId = "goblin";
    info.isCritical = false;

    // Non-critical: final amount = 20 * 1.0 = 20.
    CHECK_NEAR(info.getFinalAmount(), 20.0f, 0.001f);
    CHECK(!info.isHealing());

    // Critical: 20 * 1.0 * 2.0 = 40.
    info.isCritical = true;
    info.criticalMultiplier = 2.0f;
    CHECK_NEAR(info.getFinalAmount(), 40.0f, 0.001f);

    // Healing.
    DamageInfo heal;
    heal.amount = 15.0f;
    heal.type = DamageType::Healing;
    CHECK(heal.isHealing());
    CHECK_NEAR(heal.getFinalAmount(), 15.0f, 0.001f);

    // True damage.
    DamageInfo trueDmg;
    trueDmg.amount = 30.0f;
    trueDmg.type = DamageType::True;
    CHECK_NEAR(trueDmg.getFinalAmount(), 30.0f, 0.001f);
}

// ============================================================================
// HealthComponent: damage
// ============================================================================
static void test_health_damage() {
    std::printf("-- HealthComponent: Damage --\n");

    HealthComponent health;
    health.id = "test";
    health.maxHealth = 100.0f;
    health.currentHealth = 100.0f;

    CHECK(health.isAlive());
    CHECK(health.isFullHealth());
    CHECK_NEAR(health.getHealthPercent(), 1.0f, 0.001f);

    // Take 30 damage.
    DamageInfo info;
    info.amount = 30.0f;
    info.type = DamageType::Physical;
    float dealt = health.takeDamage(info);
    CHECK_NEAR(dealt, 30.0f, 0.001f);
    CHECK_NEAR(health.currentHealth, 70.0f, 0.001f);
    CHECK(health.isAlive());

    // Take 70 more — should die.
    DamageInfo info2;
    info2.amount = 70.0f;
    info2.type = DamageType::Physical;
    dealt = health.takeDamage(info2);
    CHECK_NEAR(dealt, 70.0f, 0.001f);
    CHECK_NEAR(health.currentHealth, 0.0f, 0.001f);
    CHECK(!health.isAlive());

    // Take damage while dead — no effect.
    dealt = health.takeDamage(info);
    CHECK_NEAR(dealt, 0.0f, 0.001f);
}

// ============================================================================
// HealthComponent: armor mitigation
// ============================================================================
static void test_health_armor() {
    std::printf("-- HealthComponent: Armor --\n");

    HealthComponent health;
    health.maxHealth = 100.0f;
    health.currentHealth = 100.0f;

    // Set armor: 10 flat + 20% percent.
    health.setArmor(10.0f, 0.2f);

    // 100 damage: 100 * 0.8 = 80, minus 10 flat = 70.
    DamageInfo info;
    info.amount = 100.0f;
    info.type = DamageType::Physical;
    float dealt = health.takeDamage(info);
    CHECK_NEAR(dealt, 70.0f, 0.001f);
    CHECK_NEAR(health.currentHealth, 30.0f, 0.001f);

    // True damage ignores armor.
    HealthComponent h2;
    h2.maxHealth = 100.0f;
    h2.currentHealth = 100.0f;
    h2.setArmor(50.0f, 0.5f);

    DamageInfo trueDmg;
    trueDmg.amount = 100.0f;
    trueDmg.type = DamageType::True;
    dealt = h2.takeDamage(trueDmg);
    CHECK_NEAR(dealt, 100.0f, 0.001f);  // ignores armor
}

// ============================================================================
// HealthComponent: healing and regen
// ============================================================================
static void test_health_heal_regen() {
    std::printf("-- HealthComponent: Heal & Regen --\n");

    HealthComponent health;
    health.maxHealth = 100.0f;
    health.currentHealth = 50.0f;

    // Heal 30.
    float healed = health.heal(30.0f);
    CHECK_NEAR(healed, 30.0f, 0.001f);
    CHECK_NEAR(health.currentHealth, 80.0f, 0.001f);

    // Heal beyond max.
    healed = health.heal(50.0f);
    CHECK_NEAR(healed, 20.0f, 0.001f);
    CHECK_NEAR(health.currentHealth, 100.0f, 0.001f);

    // Heal when full — no effect.
    healed = health.heal(10.0f);
    CHECK_NEAR(healed, 0.0f, 0.001f);

    // Regen.
    HealthComponent h2;
    h2.maxHealth = 100.0f;
    h2.currentHealth = 50.0f;
    h2.setRegeneration(true, 10.0f, 2.0f);  // 10 hp/s, 2s delay

    // Before delay — no regen.
    h2.updateRegen(1.0f);
    CHECK_NEAR(h2.currentHealth, 50.0f, 0.001f);

    // After delay — regen.
    h2.updateRegen(1.0f);  // total 2s, delay reached
    h2.updateRegen(1.0f);  // 1s of regen = 10 hp
    CHECK_NEAR(h2.currentHealth, 60.0f, 0.001f);
}

// ============================================================================
// HealthComponent: callbacks
// ============================================================================
static void test_health_callbacks() {
    std::printf("-- HealthComponent: Callbacks --\n");

    HealthComponent health;
    health.maxHealth = 100.0f;
    health.currentHealth = 100.0f;

    int damageCount = 0;
    int deathCount = 0;
    float lastHealth = 100.0f;

    health.onDamageTaken = [&](const DamageInfo&) { ++damageCount; };
    health.onDeath = [&]() { ++deathCount; };
    health.onHealthChanged = [&](float h) { lastHealth = h; };

    DamageInfo info;
    info.amount = 50.0f;
    info.type = DamageType::Physical;
    health.takeDamage(info);

    CHECK(damageCount == 1);
    CHECK_NEAR(lastHealth, 50.0f, 0.001f);

    // Kill.
    DamageInfo kill;
    kill.amount = 50.0f;
    kill.type = DamageType::Physical;
    health.takeDamage(kill);

    CHECK(damageCount == 2);
    CHECK(deathCount == 1);
    CHECK_NEAR(lastHealth, 0.0f, 0.001f);
}

// ============================================================================
// HitDetector
// ============================================================================
static void test_hit_detector() {
    std::printf("-- HitDetector --\n");

    HitDetector detector;
    detector.maxHitDistance = 5.0f;
    detector.maxHitAngle = 1.5708f;  // 90 degrees

    AudioVector3 attackerPos(0, 0, 0);
    AudioVector3 forward(0, 0, -1);  // facing -z

    // Target directly ahead, in range.
    CHECK(detector.canHit(attackerPos, forward, AudioVector3(0, 0, -3)));

    // Target directly behind — out of angle.
    CHECK(!detector.canHit(attackerPos, forward, AudioVector3(0, 0, 3)));

    // Target to the side — at the edge of 90° angle.
    // 45° to the left.
    float angle45 = 0.7854f;  // 45 degrees
    AudioVector3 leftTarget(-std::sin(angle45) * 3, 0,
        -std::cos(angle45) * 3);
    CHECK(detector.canHit(attackerPos, forward, leftTarget));

    // Target too far.
    CHECK(!detector.canHit(attackerPos, forward, AudioVector3(0, 0, -10)));

    // Target at same position.
    CHECK(detector.canHit(attackerPos, forward, attackerPos));

    // Hit direction.
    AudioVector3 dir = detector.getHitDirection(
        AudioVector3(0, 0, 0), AudioVector3(0, 0, -5));
    CHECK_NEAR(dir.x, 0.0f, 0.001f);
    CHECK_NEAR(dir.z, -1.0f, 0.001f);
}

// ============================================================================
// HitDetector: line of sight
// ============================================================================
static void test_hit_detector_los() {
    std::printf("-- HitDetector: Line of Sight --\n");

    HitDetector detector;
    detector.maxHitDistance = 10.0f;
    detector.maxHitAngle = 3.14159f;  // 180 degrees
    detector.requireLineOfSight = true;

    AudioVector3 attackerPos(0, 0, 0);
    AudioVector3 forward(0, 0, -1);

    // No occluders — hit.
    CHECK(detector.canHit(attackerPos, forward, AudioVector3(0, 0, -5)));

    // Add a wall between attacker and target.
    AudioOcclusion::Occluder wall;
    wall.position = AudioVector3(0, 0, -3);
    wall.radius = 2.0f;
    wall.opacity = 1.0f;
    detector.occluders.push_back(wall);

    // Target behind wall — no hit.
    CHECK(!detector.canHit(attackerPos, forward, AudioVector3(0, 0, -5)));

    // Target beside wall — hit.
    CHECK(detector.canHit(attackerPos, forward, AudioVector3(5, 0, -5)));
}

// ============================================================================
// CriticalHitSystem
// ============================================================================
static void test_crit_system() {
    std::printf("-- CriticalHitSystem --\n");

    CriticalHitSystem crit;
    crit.setCritParams(0.5f, 2.0f);

    // With a deterministic RNG that always returns 0.0.
    crit.randomFn = []() { return 0.0f; };
    CHECK(crit.rollCrit());  // 0.0 < 0.5

    // RNG that returns 0.9 — no crit.
    crit.randomFn = []() { return 0.9f; };
    CHECK(!crit.rollCrit());  // 0.9 >= 0.5

    // Crit multiplier with RNG always 0.0.
    crit.randomFn = []() { return 0.0f; };
    float mult = crit.computeCritMultiplier();
    CHECK(mult > 1.0f);  // crit triggered

    // makeDamageWithCrit with crit RNG.
    crit.randomFn = []() { return 0.0f; };
    DamageInfo info = crit.makeDamageWithCrit(20.0f, DamageType::Physical,
        "attacker", "target");
    CHECK(info.isCritical);
    // With RNG=0.0, variation = -0.2, so mult = 2.0 * 0.8 = 1.6
    CHECK_NEAR(info.criticalMultiplier, 1.6f, 0.01f);
    CHECK_NEAR(info.getFinalAmount(), 20.0f * 1.6f, 0.01f);
}

// ============================================================================
// ComboSystem
// ============================================================================
static void test_combo_system() {
    std::printf("-- ComboSystem --\n");

    ComboSystem combo;
    combo.setComboWindow(2.0f);

    CHECK(!combo.isActive());

    // Add hits.
    CHECK(combo.addHit() == 1);
    CHECK(combo.isActive());
    CHECK_NEAR(combo.getComboMultiplier(), 1.05f, 0.001f);

    CHECK(combo.addHit() == 2);
    CHECK_NEAR(combo.getComboMultiplier(), 1.10f, 0.001f);

    CHECK(combo.addHit() == 3);
    CHECK_NEAR(combo.getComboMultiplier(), 1.15f, 0.001f);

    // Update without exceeding window — combo persists.
    combo.update(1.0f);
    CHECK(combo.isActive());
    CHECK(combo.comboCount == 3);

    // Update past window — combo resets.
    combo.update(2.0f);
    CHECK(!combo.isActive());
    CHECK(combo.comboCount == 0);

    // Reset.
    combo.addHit();
    combo.reset();
    CHECK(!combo.isActive());
    CHECK(combo.comboCount == 0);

    // Max combo.
    ComboSystem combo2;
    combo2.setMaxCombo(5);
    for (int i = 0; i < 10; ++i) combo2.addHit();
    CHECK(combo2.comboCount == 5);
}

// ============================================================================
// Combatant
// ============================================================================
static void test_combatant_basic() {
    std::printf("-- Combatant: Basic --\n");

    Combatant c;
    c.id = "hero";
    c.position = AudioVector3(0, 0, 0);
    c.forward = AudioVector3(0, 0, -1);
    c.health.maxHealth = 100.0f;
    c.health.currentHealth = 100.0f;
    c.baseDamage = 20.0f;
    c.attackRange = 5.0f;
    c.attackCooldown = 1.0f;

    CHECK(c.isAlive());
    CHECK(c.canAttack());

    // Attack a target in range.
    HitDetector detector;
    detector.maxHitDistance = 5.0f;

    DamageInfo info = c.attack(AudioVector3(0, 0, -3), detector,
        CriticalHitSystem());

    // Check that damage info is valid (source and target set).
    CHECK(info.sourceId == "hero");
    CHECK_NEAR(info.amount, 20.0f, 0.001f);

    // Cooldown should be set.
    CHECK(!c.canAttack());

    // Update to reset cooldown.
    c.update(1.5f);
    CHECK(c.canAttack());

    // Take damage.
    DamageInfo dmg;
    dmg.amount = 30.0f;
    dmg.type = DamageType::Physical;
    c.takeDamage(dmg);
    CHECK_NEAR(c.health.currentHealth, 70.0f, 0.001f);

    // Heal.
    c.heal(20.0f);
    CHECK_NEAR(c.health.currentHealth, 90.0f, 0.001f);
}

// ============================================================================
// CombatManager: apply attack
// ============================================================================
static void test_combat_manager_attack() {
    std::printf("-- CombatManager: Attack --\n");

    CombatManager mgr;

    // Set up two combatants.
    Combatant hero;
    hero.id = "hero";
    hero.position = AudioVector3(0, 0, 0);
    hero.forward = AudioVector3(0, 0, -1);
    hero.health.maxHealth = 100.0f;
    hero.health.currentHealth = 100.0f;
    hero.baseDamage = 25.0f;
    hero.attackRange = 5.0f;
    hero.attackCooldown = 1.0f;
    hero.critChance = 0.0f;  // no crits for deterministic test
    mgr.addCombatant(hero);

    Combatant goblin;
    goblin.id = "goblin";
    goblin.position = AudioVector3(0, 0, -3);
    goblin.health.maxHealth = 50.0f;
    goblin.health.currentHealth = 50.0f;
    goblin.armor = 5.0f;
    mgr.addCombatant(goblin);

    // Set hit detector.
    mgr.hitDetector.maxHitDistance = 5.0f;
    mgr.hitDetector.maxHitAngle = 1.5708f;

    // Callbacks.
    int hitCount = 0;
    int damageCount = 0;
    int deathCount = 0;
    mgr.onHitEvent = [&](const std::string&, const std::string&) { ++hitCount; };
    mgr.onDamageEvent = [&](const std::string&, const DamageInfo&) { ++damageCount; };
    mgr.onDeathEvent = [&](const std::string&) { ++deathCount; };

    // Attack.
    float damage = mgr.applyAttack("hero", "goblin");
    // 25 damage, goblin has 5 armor → 20 damage.
    CHECK_NEAR(damage, 20.0f, 0.001f);
    CHECK(hitCount == 1);
    CHECK(damageCount == 1);
    CHECK_NEAR(mgr.getCombatant("goblin")->health.currentHealth, 30.0f, 0.001f);

    // Goblin is alive.
    CHECK(mgr.aliveCount() == 2);

    // Attack again (hero cooldown should be ready after update).
    mgr.update(1.5f);
    damage = mgr.applyAttack("hero", "goblin");
    CHECK_NEAR(damage, 20.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("goblin")->health.currentHealth, 10.0f, 0.001f);

    // Third attack kills goblin.
    mgr.update(1.5f);
    damage = mgr.applyAttack("hero", "goblin");
    CHECK_NEAR(damage, 20.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("goblin")->health.currentHealth, 0.0f, 0.001f);
    CHECK(deathCount == 1);
    CHECK(mgr.aliveCount() == 1);

    // Attack dead target — no damage.
    mgr.update(1.5f);
    damage = mgr.applyAttack("hero", "goblin");
    CHECK_NEAR(damage, 0.0f, 0.001f);
}

// ============================================================================
// CombatManager: missed attack
// ============================================================================
static void test_combat_manager_miss() {
    std::printf("-- CombatManager: Miss --\n");

    CombatManager mgr;

    Combatant hero;
    hero.id = "hero";
    hero.position = AudioVector3(0, 0, 0);
    hero.forward = AudioVector3(0, 0, -1);
    hero.health.maxHealth = 100.0f;
    hero.health.currentHealth = 100.0f;
    hero.baseDamage = 25.0f;
    hero.attackRange = 3.0f;
    hero.attackCooldown = 1.0f;
    mgr.addCombatant(hero);

    Combatant target;
    target.id = "target";
    target.position = AudioVector3(0, 0, -10);  // out of range
    target.health.maxHealth = 100.0f;
    target.health.currentHealth = 100.0f;
    mgr.addCombatant(target);

    mgr.hitDetector.maxHitDistance = 3.0f;

    // Attack out of range — miss.
    float damage = mgr.applyAttack("hero", "target");
    CHECK_NEAR(damage, 0.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("target")->health.currentHealth, 100.0f, 0.001f);

    // Hero cooldown should NOT reset on miss.
    CHECK(!mgr.getCombatant("hero")->canAttack() == false);  // cooldown was NOT set
    CHECK(mgr.getCombatant("hero")->canAttack());
}

// ============================================================================
// CombatManager: direct damage and healing
// ============================================================================
static void test_combat_manager_direct() {
    std::printf("-- CombatManager: Direct Damage & Heal --\n");

    CombatManager mgr;

    Combatant c;
    c.id = "c1";
    c.health.maxHealth = 100.0f;
    c.health.currentHealth = 80.0f;
    mgr.addCombatant(c);

    // Direct damage.
    DamageInfo dmg;
    dmg.amount = 30.0f;
    dmg.type = DamageType::Physical;
    dmg.targetId = "c1";
    float dealt = mgr.applyDamage(dmg);
    CHECK_NEAR(dealt, 30.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("c1")->health.currentHealth, 50.0f, 0.001f);

    // Heal.
    float healed = mgr.healCombatant("c1", 20.0f);
    CHECK_NEAR(healed, 20.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("c1")->health.currentHealth, 70.0f, 0.001f);

    // Heal non-existent.
    healed = mgr.healCombatant("nonexistent", 10.0f);
    CHECK_NEAR(healed, 0.0f, 0.001f);

    // Direct true damage.
    DamageInfo trueDmg;
    trueDmg.amount = 40.0f;
    trueDmg.type = DamageType::True;
    trueDmg.targetId = "c1";
    dealt = mgr.applyDamage(trueDmg);
    CHECK_NEAR(dealt, 40.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("c1")->health.currentHealth, 30.0f, 0.001f);
}

// ============================================================================
// CombatManager: update
// ============================================================================
static void test_combat_manager_update() {
    std::printf("-- CombatManager: Update --\n");

    CombatManager mgr;

    Combatant c;
    c.id = "c1";
    c.health.maxHealth = 100.0f;
    c.health.currentHealth = 50.0f;
    c.health.setRegeneration(true, 5.0f, 0.0f);
    c.attackCooldown = 2.0f;
    c.attackCooldownTimer = 2.0f;
    mgr.addCombatant(c);

    // Verify can't attack (cooldown).
    CHECK(!c.canAttack());

    // Update — cooldown decreases, regen applies.
    mgr.update(1.0f);
    auto* c1 = mgr.getCombatant("c1");
    CHECK(!c1->canAttack());  // still on cooldown
    CHECK_NEAR(c1->health.currentHealth, 55.0f, 0.001f);  // +5 regen

    mgr.update(1.0f);
    CHECK(c1->canAttack());  // cooldown ready
    CHECK_NEAR(c1->health.currentHealth, 60.0f, 0.001f);  // +5 regen
}

// ============================================================================
// Integration: arena combat
// ============================================================================
static void test_integration_arena() {
    std::printf("-- Integration: Arena Combat --\n");

    CombatManager mgr;

    // Two combatants facing each other.
    Combatant player;
    player.id = "player";
    player.position = AudioVector3(0, 0, 0);
    player.forward = AudioVector3(0, 0, -1);
    player.health.maxHealth = 200.0f;
    player.health.currentHealth = 200.0f;
    player.baseDamage = 15.0f;
    player.attackRange = 4.0f;
    player.attackCooldown = 0.8f;
    player.armor = 5.0f;
    player.armorPercent = 0.1f;
    player.critChance = 0.0f;  // no crits for deterministic test
    player.critMultiplier = 2.5f;
    mgr.addCombatant(player);

    Combatant enemy;
    enemy.id = "enemy";
    enemy.position = AudioVector3(0, 0, -3);
    enemy.forward = AudioVector3(0, 0, 1);
    enemy.health.maxHealth = 100.0f;
    enemy.health.currentHealth = 100.0f;
    enemy.baseDamage = 10.0f;
    enemy.attackRange = 3.0f;
    enemy.attackCooldown = 1.0f;
    enemy.critChance = 0.0f;  // no crits for deterministic test
    mgr.addCombatant(enemy);

    mgr.hitDetector.maxHitDistance = 5.0f;
    mgr.hitDetector.maxHitAngle = 1.5708f;

    // Track combo.
    int comboCount = 0;
    mgr.comboSystem.onComboChanged = [&](std::int32_t count) {
        comboCount = count;
    };

    // Player attacks enemy.
    float damage = mgr.applyAttack("player", "enemy");
    // 15 damage, enemy has no armor → 15.
    CHECK_NEAR(damage, 15.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("enemy")->health.currentHealth, 85.0f, 0.001f);
    CHECK(comboCount >= 1);

    // Enemy attacks back.
    mgr.update(1.0f);
    damage = mgr.applyAttack("enemy", "player");
    // 10 damage, player has 5 armor + 10% percent → 10*0.9 - 5 = 4.
    CHECK_NEAR(damage, 4.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("player")->health.currentHealth, 196.0f, 0.001f);

    // Player attacks again.
    mgr.update(1.0f);
    damage = mgr.applyAttack("player", "enemy");
    CHECK_NEAR(damage, 15.0f, 0.001f);
    CHECK_NEAR(mgr.getCombatant("enemy")->health.currentHealth, 70.0f, 0.001f);

    // Kill enemy.
    int kills = 0;
    mgr.onDeathEvent = [&](const std::string& id) {
        if (id == "enemy") ++kills;
    };

    mgr.update(1.0f);
    mgr.applyAttack("player", "enemy");
    mgr.update(1.0f);
    mgr.applyAttack("player", "enemy");
    mgr.update(1.0f);
    mgr.applyAttack("player", "enemy");
    mgr.update(1.0f);
    mgr.applyAttack("player", "enemy");
    mgr.update(1.0f);
    mgr.applyAttack("player", "enemy");

    CHECK(mgr.getCombatant("enemy")->health.currentHealth <= 0.0f);
    CHECK(kills == 1);
    CHECK(mgr.aliveCount() == 1);
}

int main() {
    std::printf("=== Combat System Tests (Step 31s) ===\n\n");

    test_damage_type();
    test_damage_info();
    test_health_damage();
    test_health_armor();
    test_health_heal_regen();
    test_health_callbacks();
    test_hit_detector();
    test_hit_detector_los();
    test_crit_system();
    test_combo_system();
    test_combatant_basic();
    test_combat_manager_attack();
    test_combat_manager_miss();
    test_combat_manager_direct();
    test_combat_manager_update();
    test_integration_arena();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
