// ============================================================================
// FM Engine — Status Effects / Buff System Tests (Step 31t)
// ----------------------------------------------------------------------------
// Tests for EffectType, EffectInstance, StatusEffectComponent,
// and BuffManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/StatusEffects.h"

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

using fm::EffectType;
using fm::EffectTypeDef;
using fm::EffectInstance;
using fm::StatusEffectComponent;
using fm::BuffManager;

// ============================================================================
// EffectType
// ============================================================================
static void test_effect_type() {
    std::printf("-- EffectType --\n");

    auto poison = fm::getEffectTypeDef(EffectType::Poison);
    CHECK(poison.type == EffectType::Poison);
    CHECK(poison.name == "Poison");
    CHECK(poison.isDebuff);
    CHECK(poison.isDamage);
    CHECK(!poison.isHealing);

    auto stun = fm::getEffectTypeDef(EffectType::Stun);
    CHECK(stun.isDisable);
    CHECK(stun.isDebuff);

    auto regen = fm::getEffectTypeDef(EffectType::Regen);
    CHECK(regen.isBuff);
    CHECK(regen.isHealing);

    auto shield = fm::getEffectTypeDef(EffectType::Shield);
    CHECK(shield.isBuff);
    CHECK(shield.isShield);

    auto strength = fm::getEffectTypeDef(EffectType::Strength);
    CHECK(strength.isBuff);
    CHECK(strength.isStatModifier);

    auto weakness = fm::getEffectTypeDef(EffectType::Weakness);
    CHECK(weakness.isDebuff);
    CHECK(weakness.isStatModifier);

    auto invuln = fm::getEffectTypeDef(EffectType::Invulnerable);
    CHECK(invuln.isBuff);
}

// ============================================================================
// EffectInstance
// ============================================================================
static void test_effect_instance() {
    std::printf("-- EffectInstance --\n");

    EffectInstance eff;
    eff.type = EffectType::Poison;
    eff.magnitude = 5.0f;
    eff.duration = 10.0f;
    eff.tickInterval = 1.0f;
    eff.stacks = 2;

    CHECK_NEAR(eff.getRemainingDuration(), 10.0f, 0.001f);
    CHECK(!eff.isExpired());
    CHECK_NEAR(eff.tickDamage(), 10.0f, 0.001f);  // 5 * 2 stacks

    // Update past duration — expired.
    eff.elapsed = 10.0f;
    CHECK(eff.isExpired());

    // Update with tick.
    EffectInstance eff2;
    eff2.type = EffectType::Burn;
    eff2.magnitude = 3.0f;
    eff2.duration = 5.0f;
    eff2.tickInterval = 1.0f;

    // After 1 second, tick should fire.
    eff2.update(1.0f);
    CHECK_NEAR(eff2.tickDamage(), 3.0f, 0.001f);

    // After 5 seconds, expired.
    for (int i = 0; i < 5; ++i) eff2.update(1.0f);
    CHECK(eff2.isExpired());
}

// ============================================================================
// StatusEffectComponent: add and remove
// ============================================================================
static void test_component_add_remove() {
    std::printf("-- StatusEffectComponent: Add & Remove --\n");

    StatusEffectComponent comp;
    comp.targetId = "hero";

    // Add poison.
    auto* poison = comp.addEffect(EffectType::Poison, 5.0f, 10.0f, 1.0f);
    CHECK(poison != nullptr);
    CHECK(comp.hasEffect(EffectType::Poison));
    CHECK(comp.activeEffectCount() == 1);

    // Add burn.
    comp.addEffect(EffectType::Burn, 3.0f, 8.0f, 1.0f);
    CHECK(comp.hasEffect(EffectType::Burn));
    CHECK(comp.activeEffectCount() == 2);

    // Remove poison.
    CHECK(comp.removeEffect(EffectType::Poison));
    CHECK(!comp.hasEffect(EffectType::Poison));
    CHECK(comp.activeEffectCount() == 1);

    // Remove non-existent.
    CHECK(!comp.removeEffect(EffectType::Stun));

    // Clear.
    comp.clearEffects();
    CHECK(comp.activeEffectCount() == 0);
}

// ============================================================================
// StatusEffectComponent: stacking
// ============================================================================
static void test_component_stacking() {
    std::printf("-- StatusEffectComponent: Stacking --\n");

    StatusEffectComponent comp;
    comp.targetId = "hero";

    // Add poison with stacking.
    auto* poison = comp.addEffect(EffectType::Poison, 5.0f, 10.0f, 1.0f,
        "enemy", 5);
    CHECK(poison->stacks == 1);

    // Add again — should stack.
    poison = comp.addEffect(EffectType::Poison, 5.0f, 10.0f, 1.0f,
        "enemy", 5);
    CHECK(poison->stacks == 2);
    CHECK(comp.activeEffectCount() == 1);  // still one instance

    // Add more — up to max.
    for (int i = 0; i < 5; ++i) {
        comp.addEffect(EffectType::Poison, 5.0f, 10.0f, 1.0f,
            "enemy", 5);
    }
    CHECK(poison->stacks == 5);  // maxed

    // Damage scales with stacks.
    CHECK_NEAR(poison->tickDamage(), 25.0f, 0.001f);  // 5 * 5
}

// ============================================================================
// StatusEffectComponent: state checks
// ============================================================================
static void test_component_state() {
    std::printf("-- StatusEffectComponent: State --\n");

    StatusEffectComponent comp;
    comp.targetId = "hero";

    CHECK(!comp.isStunned());
    CHECK(!comp.isRooted());
    CHECK(!comp.isSilenced());
    CHECK(!comp.isInvulnerable());
    CHECK_NEAR(comp.getSlowFactor(), 0.0f, 0.001f);
    CHECK_NEAR(comp.getShieldAmount(), 0.0f, 0.001f);
    CHECK_NEAR(comp.getDamageMultiplier(), 1.0f, 0.001f);

    // Add stun.
    comp.addEffect(EffectType::Stun, 1.0f, 3.0f);
    CHECK(comp.isStunned());

    // Add root.
    comp.addEffect(EffectType::Root, 1.0f, 3.0f);
    CHECK(comp.isRooted());

    // Add silence.
    comp.addEffect(EffectType::Silence, 1.0f, 3.0f);
    CHECK(comp.isSilenced());

    // Add invulnerable.
    comp.addEffect(EffectType::Invulnerable, 1.0f, 5.0f);
    CHECK(comp.isInvulnerable());

    // Add slow.
    comp.addEffect(EffectType::Slow, 0.5f, 5.0f);
    CHECK_NEAR(comp.getSlowFactor(), 0.5f, 0.001f);

    // Add shield.
    comp.addEffect(EffectType::Shield, 20.0f, 5.0f);
    CHECK_NEAR(comp.getShieldAmount(), 20.0f, 0.001f);

    // Add strength (+20% damage).
    auto* strength = comp.addEffect(EffectType::Strength, 1.0f, 5.0f);
    strength->statModifier = 0.2f;
    CHECK_NEAR(comp.getDamageMultiplier(), 1.2f, 0.001f);

    // Add weakness (-10% damage).
    auto* weakness = comp.addEffect(EffectType::Weakness, 1.0f, 5.0f);
    weakness->statModifier = 0.1f;
    // 1.2 * 0.9 = 1.08
    CHECK_NEAR(comp.getDamageMultiplier(), 1.08f, 0.001f);
}

// ============================================================================
// StatusEffectComponent: update with DoT
// ============================================================================
static void test_component_update_dot() {
    std::printf("-- StatusEffectComponent: Update DoT --\n");

    StatusEffectComponent comp;
    comp.targetId = "hero";

    float totalDamage = 0.0f;
    comp.onDotDamage = [&](const std::string&, float dmg) {
        totalDamage += dmg;
    };

    // Add poison: 5 damage, 1s interval, 5s duration.
    comp.addEffect(EffectType::Poison, 5.0f, 5.0f, 1.0f);

    // Tick 1 second — 5 damage.
    auto result = comp.update(1.0f);
    CHECK_NEAR(result.damageDealt, 5.0f, 0.001f);
    CHECK_NEAR(totalDamage, 5.0f, 0.001f);

    // Tick 1 more second — 5 more damage.
    result = comp.update(1.0f);
    CHECK_NEAR(result.damageDealt, 5.0f, 0.001f);
    CHECK_NEAR(totalDamage, 10.0f, 0.001f);

    // After 5 seconds — expired.
    for (int i = 0; i < 3; ++i) result = comp.update(1.0f);
    CHECK(result.anyExpired);
    CHECK(comp.activeEffectCount() == 0);
}

// ============================================================================
// StatusEffectComponent: update with regen
// ============================================================================
static void test_component_update_regen() {
    std::printf("-- StatusEffectComponent: Update Regen --\n");

    StatusEffectComponent comp;
    comp.targetId = "hero";

    float totalHeal = 0.0f;
    comp.onRegenHeal = [&](const std::string&, float heal) {
        totalHeal += heal;
    };

    // Add regen: 10 heal, 1s interval, 5s duration.
    comp.addEffect(EffectType::Regen, 10.0f, 5.0f, 1.0f);

    // Tick 1 second — 10 heal.
    auto result = comp.update(1.0f);
    CHECK_NEAR(result.healingDone, 10.0f, 0.001f);
    CHECK_NEAR(totalHeal, 10.0f, 0.001f);

    // Tick 1 more second — 10 more heal.
    result = comp.update(1.0f);
    CHECK_NEAR(result.healingDone, 10.0f, 0.001f);
    CHECK_NEAR(totalHeal, 20.0f, 0.001f);
}

// ============================================================================
// BuffManager: basic
// ============================================================================
static void test_manager_basic() {
    std::printf("-- BuffManager: Basic --\n");

    BuffManager mgr;
    mgr.addTarget("hero");
    mgr.addTarget("enemy");

    CHECK(mgr.hasTarget("hero"));
    CHECK(!mgr.hasTarget("nonexistent"));

    // Apply poison to hero.
    CHECK(mgr.applyEffect("hero", EffectType::Poison, 5.0f, 10.0f, 1.0f));
    CHECK(mgr.hasEffect("hero", EffectType::Poison));
    CHECK(!mgr.hasEffect("enemy", EffectType::Poison));

    // Apply stun to enemy.
    CHECK(mgr.applyEffect("enemy", EffectType::Stun, 1.0f, 3.0f));
    CHECK(mgr.isStunned("enemy"));
    CHECK(!mgr.isStunned("hero"));

    // Remove effect.
    CHECK(mgr.removeEffect("hero", EffectType::Poison));
    CHECK(!mgr.hasEffect("hero", EffectType::Poison));

    // Clear effects.
    mgr.clearEffects("enemy");
    CHECK(!mgr.isStunned("enemy"));
}

// ============================================================================
// BuffManager: global callbacks
// ============================================================================
static void test_manager_callbacks() {
    std::printf("-- BuffManager: Callbacks --\n");

    BuffManager mgr;
    mgr.addTarget("hero");

    float totalDot = 0.0f;
    float totalHeal = 0.0f;
    mgr.onGlobalDotDamage = [&](const std::string&, float dmg) {
        totalDot += dmg;
    };
    mgr.onGlobalRegenHeal = [&](const std::string&, float heal) {
        totalHeal += heal;
    };

    mgr.applyEffect("hero", EffectType::Poison, 5.0f, 3.0f, 1.0f);
    mgr.applyEffect("hero", EffectType::Regen, 3.0f, 3.0f, 1.0f);

    // Update 2 seconds.
    mgr.updateAll(1.0f);
    mgr.updateAll(1.0f);

    CHECK_NEAR(totalDot, 10.0f, 0.001f);  // 5 * 2 ticks
    CHECK_NEAR(totalHeal, 6.0f, 0.001f);  // 3 * 2 ticks
}

// ============================================================================
// BuffManager: updateAll
// ============================================================================
static void test_manager_update_all() {
    std::printf("-- BuffManager: Update All --\n");

    BuffManager mgr;
    mgr.addTarget("hero");
    mgr.addTarget("enemy");

    mgr.applyEffect("hero", EffectType::Poison, 5.0f, 10.0f, 1.0f);
    mgr.applyEffect("enemy", EffectType::Burn, 3.0f, 10.0f, 1.0f);

    auto results = mgr.updateAll(1.0f);
    CHECK(results.size() == 2);
    CHECK_NEAR(results["hero"].damageDealt, 5.0f, 0.001f);
    CHECK_NEAR(results["enemy"].damageDealt, 3.0f, 0.001f);

    // Total active effects.
    CHECK(mgr.totalActiveEffects() == 2);
}

// ============================================================================
// BuffManager: stats
// ============================================================================
static void test_manager_stats() {
    std::printf("-- BuffManager: Stats --\n");

    BuffManager mgr;
    mgr.addTarget("hero");

    CHECK_NEAR(mgr.getDamageMultiplier("hero"), 1.0f, 0.001f);
    CHECK_NEAR(mgr.getSlowFactor("hero"), 0.0f, 0.001f);
    CHECK_NEAR(mgr.getShieldAmount("hero"), 0.0f, 0.001f);

    // Apply strength buff.
    auto* comp = mgr.getTarget("hero");
    auto* strength = comp->addEffect(EffectType::Strength, 1.0f, 10.0f);
    strength->statModifier = 0.3f;  // +30% damage
    CHECK_NEAR(mgr.getDamageMultiplier("hero"), 1.3f, 0.001f);

    // Apply weakness debuff.
    auto* weakness = comp->addEffect(EffectType::Weakness, 1.0f, 10.0f);
    weakness->statModifier = 0.2f;  // -20% damage
    // 1.3 * 0.8 = 1.04
    CHECK_NEAR(mgr.getDamageMultiplier("hero"), 1.04f, 0.001f);

    // Apply slow.
    mgr.applyEffect("hero", EffectType::Slow, 0.4f, 10.0f);
    CHECK_NEAR(mgr.getSlowFactor("hero"), 0.4f, 0.001f);

    // Apply shield.
    mgr.applyEffect("hero", EffectType::Shield, 50.0f, 10.0f);
    CHECK_NEAR(mgr.getShieldAmount("hero"), 50.0f, 0.001f);

    // Non-existent target.
    CHECK_NEAR(mgr.getDamageMultiplier("nonexistent"), 1.0f, 0.001f);
}

// ============================================================================
// Integration: combat with status effects
// ============================================================================
static void test_integration_combat_effects() {
    std::printf("-- Integration: Combat with Effects --\n");

    BuffManager buffMgr;
    buffMgr.addTarget("hero");
    buffMgr.addTarget("enemy");

    float heroDamageTaken = 0.0f;
    float enemyDamageTaken = 0.0f;

    buffMgr.onGlobalDotDamage = [&](const std::string& tid, float dmg) {
        if (tid == "hero") heroDamageTaken += dmg;
        else if (tid == "enemy") enemyDamageTaken += dmg;
    };

    // Hero applies poison to enemy (5 dmg/tick, 3s duration).
    buffMgr.applyEffect("enemy", EffectType::Poison, 5.0f, 3.0f, 1.0f,
        "hero", 3);

    // Enemy applies burn to hero (3 dmg/tick, 3s duration).
    buffMgr.applyEffect("hero", EffectType::Burn, 3.0f, 3.0f, 1.0f,
        "enemy", 3);

    // Hero gets strength buff.
    auto* heroComp = buffMgr.getTarget("hero");
    auto* strength = heroComp->addEffect(EffectType::Strength, 1.0f, 10.0f);
    strength->statModifier = 0.5f;  // +50% damage

    // Enemy gets stunned.
    buffMgr.applyEffect("enemy", EffectType::Stun, 1.0f, 2.0f);

    CHECK(buffMgr.isStunned("enemy"));
    CHECK(!buffMgr.isStunned("hero"));
    CHECK_NEAR(buffMgr.getDamageMultiplier("hero"), 1.5f, 0.001f);

    // Update 3 seconds. Effects expire at 3.0s, so 2 ticks fire.
    for (int i = 0; i < 3; ++i) {
        buffMgr.updateAll(1.0f);
    }

    // Enemy took 5 * 2 = 10 poison damage (3rd tick doesn't fire at expiry).
    CHECK_NEAR(enemyDamageTaken, 10.0f, 0.001f);
    // Hero took 3 * 2 = 6 burn damage.
    CHECK_NEAR(heroDamageTaken, 6.0f, 0.001f);

    // Effects expired after 3 seconds.
    CHECK(!buffMgr.hasEffect("enemy", EffectType::Poison));
    CHECK(!buffMgr.hasEffect("hero", EffectType::Burn));
    CHECK(!buffMgr.isStunned("enemy"));

    // Strength buff still active (10s duration).
    CHECK(buffMgr.hasEffect("hero", EffectType::Strength));
    CHECK_NEAR(buffMgr.getDamageMultiplier("hero"), 1.5f, 0.001f);

    // Total active effects.
    CHECK(buffMgr.totalActiveEffects() == 1);
}

int main() {
    std::printf("=== Status Effects / Buff System Tests (Step 31t) ===\n\n");

    test_effect_type();
    test_effect_instance();
    test_component_add_remove();
    test_component_stacking();
    test_component_state();
    test_component_update_dot();
    test_component_update_regen();
    test_manager_basic();
    test_manager_callbacks();
    test_manager_update_all();
    test_manager_stats();
    test_integration_combat_effects();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
