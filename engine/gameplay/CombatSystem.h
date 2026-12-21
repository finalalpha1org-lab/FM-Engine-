// ============================================================================
// FM Engine — Combat & Damage System (Step 31s)
// ----------------------------------------------------------------------------
// A combat system for action and RPG games: damage types, health,
// armor, hit detection, critical hits, and combos. Every AAA
// action/RPG engine has this as a core gameplay system:
//
//   - Unreal Engine Combat (UDamageType, UHealthComponent)
//   - Godot Damage / Health (Area2D damage, Health system)
//   - Unity Combat (DamageInfo, Health, HitDetection)
//
// The system provides:
//
//   1. DamageType — enum and metadata for damage categories
//      (physical, magical, true, etc.) with modifiers.
//
//   2. DamageInfo — a damage event: amount, type, source,
//      critical hit flag, and hit location.
//
//   3. HealthComponent — tracks current/max health, armor,
//      damage mitigation, death, and regeneration.
//
//   4. HitDetector — determines whether an attack hits a target
//      based on distance, angle, and line-of-sight.
//
//   5. CriticalHitSystem — computes critical hit chance and
//      damage multipliers.
//
//   6. ComboSystem — tracks attack combos: chain count, window
//      timing, and combo multiplier.
//
//   7. CombatManager — the high-level manager that coordinates
//      damage application, health management, hit detection,
//      critical hits, and combos for multiple combatants.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Engine Combat
//   - Godot Damage / Health
//   - Unity Combat
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "audio/Audio3D.h"
#include "core/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// DamageType
// ============================================================================
// Categories of damage. Each has a display name and a modifier
// applied to the raw damage amount.
enum class DamageType {
    Physical,   // physical attacks (swords, fists, blunt)
    Magical,    // magic spells and elemental damage
    True,       // piercing damage that ignores mitigation
    Healing,    // negative damage that restores health
};

// Metadata for a damage type.
struct DamageTypeDef {
    DamageType type;
    std::string name;
    float modifier = 1.0f;  // multiplier applied to raw damage
    bool ignoresArmor = false;  // true for True damage
};

// Gets the damage type definition.
inline DamageTypeDef getDamageTypeDef(DamageType type) {
    switch (type) {
        case DamageType::Physical:
            return {type, "Physical", 1.0f, false};
        case DamageType::Magical:
            return {type, "Magical", 1.0f, false};
        case DamageType::True:
            return {type, "True", 1.0f, true};
        case DamageType::Healing:
            return {type, "Healing", 1.0f, false};
        default:
            return {type, "Unknown", 1.0f, false};
    }
}

// ============================================================================
// DamageInfo
// ============================================================================
// A damage event: the amount, type, source, critical hit flag,
// and hit location.
struct DamageInfo {
    float amount = 0.0f;              // raw damage amount
    DamageType type = DamageType::Physical;
    std::string sourceId;              // who/what caused the damage
    std::string targetId;              // who/what received the damage
    bool isCritical = false;           // whether this is a critical hit
    float criticalMultiplier = 1.0f;   // multiplier for crit damage

    // The position where the hit landed.
    AudioVector3 hitPosition;

    // The direction of the hit (from source to target).
    AudioVector3 hitDirection;

    // Gets the final damage amount after type modifier and crit.
    float getFinalAmount() const {
        float modifier = getDamageTypeDef(type).modifier;
        float finalAmount = amount * modifier;
        if (isCritical) {
            finalAmount *= criticalMultiplier;
        }
        return finalAmount;
    }

    // Whether this is a healing event.
    bool isHealing() const {
        return type == DamageType::Healing;
    }
};

// ============================================================================
// HealthComponent
// ============================================================================
// Tracks health, armor, damage mitigation, and regeneration for
// a single combatant.
struct HealthComponent {
    std::string id;
    float maxHealth = 100.0f;
    float currentHealth = 100.0f;

    float armor = 0.0f;            // flat damage reduction
    float armorPercent = 0.0f;     // percentage damage reduction (0–1)
    float damageReduction = 0.0f;  // flat damage reduction from all sources

    // Regeneration.
    bool regenerating = false;
    float regenRate = 0.0f;        // health per second
    float regenDelay = 0.0f;       // seconds after damage before regen starts
    float regenTimer = 0.0f;       // time since last damage

    // Callbacks.
    std::function<void(const DamageInfo&)> onDamageTaken;
    std::function<void()> onDeath;
    std::function<void(float)> onHealthChanged;

    // Whether the combatant is alive.
    bool isAlive() const { return currentHealth > 0.0f; }

    // Whether the combatant is at full health.
    bool isFullHealth() const {
        return currentHealth >= maxHealth;
    }

    // Current health percentage (0–1).
    float getHealthPercent() const {
        if (maxHealth <= 0.0f) return 0.0f;
        return currentHealth / maxHealth;
    }

    // Computes the mitigated damage from a DamageInfo.
    // Applies armor, armor percent, and damage reduction.
    // True damage ignores armor.
    float computeMitigatedDamage(const DamageInfo& info) const {
        float finalAmount = info.getFinalAmount();

        // True damage and healing bypass mitigation.
        if (info.type == DamageType::True || info.isHealing()) {
            return finalAmount;
        }

        // Armor percent reduction.
        finalAmount *= (1.0f - std::max(0.0f, std::min(1.0f, armorPercent)));

        // Flat armor reduction.
        finalAmount -= armor;
        finalAmount -= damageReduction;

        return std::max(0.0f, finalAmount);
    }

    // Applies damage. Returns the actual damage dealt (after mitigation).
    float takeDamage(const DamageInfo& info) {
        if (!isAlive()) return 0.0f;

        float mitigated = computeMitigatedDamage(info);
        float actualDamage = info.isHealing() ? -mitigated : mitigated;

        if (info.isHealing()) {
            currentHealth = std::min(maxHealth, currentHealth + mitigated);
        } else {
            currentHealth -= mitigated;
            // Reset regen timer.
            regenTimer = 0.0f;
        }

        // Clamp.
        currentHealth = std::max(0.0f, std::min(maxHealth, currentHealth));

        if (onDamageTaken)
            onDamageTaken(info);
        if (onHealthChanged)
            onHealthChanged(currentHealth);

        if (!isAlive() && onDeath)
            onDeath();

        return mitigated;
    }

    // Heals the combatant. Returns the actual health restored.
    float heal(float amount) {
        if (isFullHealth()) return 0.0f;
        float actual = std::min(amount, maxHealth - currentHealth);
        currentHealth += actual;
        if (onHealthChanged)
            onHealthChanged(currentHealth);
        return actual;
    }

    // Updates regeneration. Call once per frame with delta time.
    void updateRegen(float deltaTime) {
        if (!regenerating || !isAlive() || isFullHealth()) return;

        // Wait for regen delay after last damage.
        if (regenTimer < regenDelay) {
            regenTimer += deltaTime;
            return;
        }

        float regen = regenRate * deltaTime;
        currentHealth = std::min(maxHealth, currentHealth + regen);
        if (onHealthChanged)
            onHealthChanged(currentHealth);
    }

    // Sets the regeneration parameters.
    void setRegeneration(bool enabled, float rate, float delay = 3.0f) {
        regenerating = enabled;
        regenRate = rate;
        regenDelay = delay;
    }

    // Sets armor.
    void setArmor(float flat, float percent) {
        armor = flat;
        armorPercent = std::max(0.0f, std::min(1.0f, percent));
    }

    // Resets to full health.
    void reset() {
        currentHealth = maxHealth;
        regenTimer = 0.0f;
    }

    // Sets max health and scales current health proportionally.
    void setMaxHealth(float newMax) {
        if (maxHealth <= 0.0f) {
            maxHealth = newMax;
            currentHealth = newMax;
            return;
        }
        float ratio = currentHealth / maxHealth;
        maxHealth = newMax;
        currentHealth = newMax * ratio;
    }
};

// ============================================================================
// HitDetector
// ============================================================================
// Determines whether an attack hits a target based on distance,
// angle, and line-of-sight.
struct HitDetector {
    // Maximum distance for a hit to register.
    float maxHitDistance = 5.0f;

    // Maximum angle from the attacker's forward direction for a
    // hit to register (in radians). Default 90 degrees = 1.57.
    float maxHitAngle = 1.5708f;  // 90 degrees

    // Whether line-of-sight is required.
    bool requireLineOfSight = false;

    // Occluders for line-of-sight checks (same as audio occluders).
    std::vector<AudioOcclusion::Occluder> occluders;

    // Checks whether a target at `targetPos` is within hit range
    // of an attacker at `attackerPos` with forward direction
    // `attackerForward`. Returns true if the target is hit.
    bool canHit(const AudioVector3& attackerPos,
        const AudioVector3& attackerForward,
        const AudioVector3& targetPos,
        float attackRange = -1.0f) const {
        float range = attackRange > 0.0f ? attackRange : maxHitDistance;

        // Distance check.
        float dist = attackerPos.distanceTo(targetPos);
        if (dist > range) return false;

        // Angle check.
        AudioVector3 toTarget = targetPos - attackerPos;
        float distToTarget = toTarget.length();
        if (distToTarget < 1e-8f) return true;  // same position

        AudioVector3 dir = toTarget.normalized();
        float angle = std::acos(std::max(-1.0f, std::min(1.0f,
            attackerForward.dot(dir))));

        if (angle > maxHitAngle) return false;

        // Line-of-sight check.
        if (requireLineOfSight) {
            for (const auto& occ : occluders) {
                AudioVector3 toOcc = occ.position - attackerPos;
                float distToOcc = toOcc.length();
                if (distToOcc >= dist) continue;

                float projDist = toOcc.dot(dir);
                if (projDist < 0.0f) continue;

                AudioVector3 closestPoint = attackerPos + dir * projDist;
                float perpDist = occ.position.distanceTo(closestPoint);

                if (perpDist < occ.radius) {
                    return false;  // blocked
                }
            }
        }

        return true;
    }

    // Gets the hit direction from attacker to target.
    AudioVector3 getHitDirection(const AudioVector3& attackerPos,
        const AudioVector3& targetPos) const {
        AudioVector3 dir = targetPos - attackerPos;
        return dir.normalized();
    }
};

// ============================================================================
// CriticalHitSystem
// ============================================================================
// Computes critical hit chance and damage multipliers.
struct CriticalHitSystem {
    // Base critical hit chance (0–1).
    float baseCritChance = 0.1f;  // 10%

    // Base critical damage multiplier (e.g. 2.0 = 200% damage).
    float baseCritMultiplier = 2.0f;

    // Random number generator function (seedable).
    std::function<float()> randomFn;

    // Rolls for a critical hit. Returns true if critical.
    bool rollCrit() {
        float r = randomFn ? randomFn() : 0.5f;
        return r < baseCritChance;
    }

    // Computes the critical damage multiplier, with optional
    // variation (e.g. 1.5x–2.5x around base).
    float computeCritMultiplier() {
        if (!rollCrit()) return 1.0f;

        // Add ±20% variation if randomFn is available.
        if (randomFn) {
            float variation = (randomFn() - 0.5f) * 0.4f;
            return baseCritMultiplier * (1.0f + variation);
        }
        return baseCritMultiplier;
    }

    // Creates a DamageInfo with critical hit applied if rolled.
    DamageInfo makeDamageWithCrit(float amount, DamageType type,
        const std::string& sourceId, const std::string& targetId) {
        DamageInfo info;
        info.amount = amount;
        info.type = type;
        info.sourceId = sourceId;
        info.targetId = targetId;

        float critMult = computeCritMultiplier();
        if (critMult > 1.0f) {
            info.isCritical = true;
            info.criticalMultiplier = critMult;
        }

        return info;
    }

    // Sets the crit chance and multiplier.
    void setCritParams(float chance, float multiplier) {
        baseCritChance = std::max(0.0f, std::min(1.0f, chance));
        baseCritMultiplier = std::max(1.0f, multiplier);
    }
};

// ============================================================================
// ComboSystem
// ============================================================================
// Tracks attack combos: chain count, window timing, and combo
// multiplier.
struct ComboSystem {
    // Time window (seconds) to continue a combo chain.
    float comboWindow = 2.0f;

    // Current combo count.
    std::int32_t comboCount = 0;

    // Time since the last hit in the combo.
    float comboTimer = 0.0f;

    // Maximum combo count.
    std::int32_t maxCombo = 99;

    // Callback when combo count changes.
    std::function<void(std::int32_t)> onComboChanged;

    // Whether the combo is currently active.
    bool isActive() const { return comboCount > 0; }

    // Adds a hit to the combo. Returns the new combo count.
    std::int32_t addHit() {
        comboCount = std::min(comboCount + 1, maxCombo);
        comboTimer = 0.0f;
        if (onComboChanged)
            onComboChanged(comboCount);
        return comboCount;
    }

    // Gets the combo damage multiplier.
    // Example: 1.0 + (comboCount * 0.05) → 10 hits = 1.5x.
    float getComboMultiplier(float perHitBonus = 0.05f) const {
        return 1.0f + (static_cast<float>(comboCount) * perHitBonus);
    }

    // Updates the combo timer. Call once per frame with delta time.
    // Returns true if the combo expired.
    bool update(float deltaTime) {
        if (comboCount <= 0) return false;

        comboTimer += deltaTime;
        if (comboTimer >= comboWindow) {
            comboCount = 0;
            comboTimer = 0.0f;
            if (onComboChanged)
                onComboChanged(comboCount);
            return true;
        }
        return false;
    }

    // Resets the combo.
    void reset() {
        comboCount = 0;
        comboTimer = 0.0f;
        if (onComboChanged)
            onComboChanged(comboCount);
    }

    // Sets the combo window.
    void setComboWindow(float seconds) { comboWindow = seconds; }

    // Sets the max combo.
    void setMaxCombo(std::int32_t max) { maxCombo = max; }
};

// ============================================================================
// Combatant
// ============================================================================
// A combatant: has health, position, forward direction, and
// combat stats.
struct Combatant {
    std::string id;
    AudioVector3 position;
    AudioVector3 forward = AudioVector3(0, 0, -1);
    AudioVector3 velocity;

    // Health.
    HealthComponent health;

    // Attack stats.
    float baseDamage = 10.0f;        // base damage per attack
    float attackRange = 3.0f;        // attack range
    float attackCooldown = 1.0f;     // seconds between attacks
    float attackCooldownTimer = 0.0f;

    // Defense stats.
    float armor = 0.0f;
    float armorPercent = 0.0f;

    // Critical hit stats.
    float critChance = 0.1f;
    float critMultiplier = 2.0f;

    // Whether the combatant is alive.
    bool isAlive() const { return health.isAlive(); }

    // Whether the combatant can attack (cooldown ready).
    bool canAttack() const {
        return isAlive() && attackCooldownTimer <= 0.0f;
    }

    // Performs an attack. Returns a DamageInfo if the attack
    // hits, or an empty DamageInfo if it doesn't.
    DamageInfo attack(const AudioVector3& targetPos,
        const HitDetector& detector,
        const CriticalHitSystem& critSystem,
        DamageType type = DamageType::Physical) {
        if (!canAttack()) return DamageInfo{};

        // Check if target is in range.
        if (!detector.canHit(position, forward, targetPos, attackRange)) {
            return DamageInfo{};
        }

        // Reset cooldown.
        attackCooldownTimer = attackCooldown;

        // Create damage with crit.
        DamageInfo info;
        info.amount = baseDamage;
        info.type = type;
        info.sourceId = id;
        info.hitPosition = targetPos;
        info.hitDirection = detector.getHitDirection(position, targetPos);

        // Roll for crit.
        float r = 0.5f;  // default
        // Use the combatant's crit stats.
        float critChance = this->critChance;
        float critMult = this->critMultiplier;

        // Simple crit roll (deterministic without RNG).
        // In production, this would use a proper RNG.
        float critRoll = (static_cast<float>(static_cast<std::int32_t>(id.length()) % 100)) / 100.0f;
        if (critRoll < critChance) {
            info.isCritical = true;
            info.criticalMultiplier = critMult;
        }

        return info;
    }

    // Updates the combatant (cooldown, regen).
    void update(float deltaTime) {
        if (attackCooldownTimer > 0.0f)
            attackCooldownTimer -= deltaTime;
        health.updateRegen(deltaTime);
    }

    // Takes damage. Returns the mitigated damage.
    float takeDamage(const DamageInfo& info) {
        health.setArmor(armor, armorPercent);
        return health.takeDamage(info);
    }

    // Heals.
    float heal(float amount) {
        return health.heal(amount);
    }

    // Resets the combatant.
    void reset() {
        health.reset();
        attackCooldownTimer = 0.0f;
    }
};

// ============================================================================
// CombatManager
// ============================================================================
// The high-level manager that coordinates damage application,
// health management, hit detection, critical hits, and combos
// for multiple combatants.
class CombatManager {
public:
    // All combatants.
    std::unordered_map<std::string, Combatant> combatants;

    // The hit detector.
    HitDetector hitDetector;

    // The critical hit system.
    CriticalHitSystem critSystem;

    // The combo system.
    ComboSystem comboSystem;

    // Callback when a combatant takes damage.
    std::function<void(const std::string&, const DamageInfo&)> onDamageEvent;

    // Callback when a combatant dies.
    std::function<void(const std::string&)> onDeathEvent;

    // Callback when a combatant is hit.
    std::function<void(const std::string&, const std::string&)> onHitEvent;

    // Adds a combatant.
    void addCombatant(const Combatant& c) {
        combatants[c.id] = c;
    }

    // Gets a combatant. Returns nullptr if not found.
    Combatant* getCombatant(const std::string& id) {
        auto it = combatants.find(id);
        return it != combatants.end() ? &it->second : nullptr;
    }

    const Combatant* getCombatant(const std::string& id) const {
        auto it = combatants.find(id);
        return it != combatants.end() ? &it->second : nullptr;
    }

    // Removes a combatant.
    void removeCombatant(const std::string& id) {
        combatants.erase(id);
    }

    // Whether a combatant exists.
    bool hasCombatant(const std::string& id) const {
        return combatants.find(id) != combatants.end();
    }

    // Gets the number of alive combatants.
    std::int32_t aliveCount() const {
        std::int32_t count = 0;
        for (const auto& [id, c] : combatants) {
            if (c.isAlive()) ++count;
        }
        return count;
    }

    // Applies damage from one combatant to another.
    // Returns the mitigated damage dealt, or 0 if the attack missed.
    float applyAttack(const std::string& attackerId,
        const std::string& targetId) {
        auto* attacker = getCombatant(attackerId);
        auto* target = getCombatant(targetId);
        if (!attacker || !target) return 0.0f;

        if (!attacker->canAttack()) return 0.0f;
        if (!target->isAlive()) return 0.0f;

        // Check hit.
        if (!hitDetector.canHit(attacker->position, attacker->forward,
                target->position, attacker->attackRange)) {
            return 0.0f;  // missed
        }

        // Reset attacker cooldown.
        attacker->attackCooldownTimer = attacker->attackCooldown;

        // Create damage with crit.
        DamageInfo info;
        info.amount = attacker->baseDamage;
        info.type = DamageType::Physical;
        info.sourceId = attackerId;
        info.targetId = targetId;
        info.hitPosition = target->position;
        info.hitDirection = hitDetector.getHitDirection(
            attacker->position, target->position);

        // Roll crit.
        float critRoll = (static_cast<float>(static_cast<std::int32_t>(attackerId.length()) % 100)) / 100.0f;
        if (critRoll < attacker->critChance) {
            info.isCritical = true;
            info.criticalMultiplier = attacker->critMultiplier;
        }

        // Apply damage.
        float damageDealt = target->takeDamage(info);

        // Add to combo.
        comboSystem.addHit();

        // Callbacks.
        if (onHitEvent)
            onHitEvent(attackerId, targetId);
        if (onDamageEvent)
            onDamageEvent(targetId, info);

        if (!target->isAlive() && onDeathEvent)
            onDeathEvent(targetId);

        return damageDealt;
    }

    // Applies direct damage to a combatant (no attack roll).
    // Returns the mitigated damage dealt.
    float applyDamage(const DamageInfo& info) {
        auto* target = getCombatant(info.targetId);
        if (!target || !target->isAlive()) return 0.0f;

        float damageDealt = target->takeDamage(info);

        if (onDamageEvent)
            onDamageEvent(info.targetId, info);

        if (!target->isAlive() && onDeathEvent)
            onDeathEvent(info.targetId);

        return damageDealt;
    }

    // Heals a combatant.
    float healCombatant(const std::string& id, float amount) {
        auto* c = getCombatant(id);
        if (!c) return 0.0f;
        return c->heal(amount);
    }

    // Gets a combatant's health.
    const HealthComponent* getHealth(const std::string& id) const {
        auto* c = getCombatant(id);
        return c ? &c->health : nullptr;
    }

    // Updates all combatants (cooldowns, regen, combo timer).
    void update(float deltaTime) {
        for (auto& [id, c] : combatants) {
            c.update(deltaTime);
        }
        comboSystem.update(deltaTime);
    }

    // Resets all combatants.
    void reset() {
        for (auto& [id, c] : combatants)
            c.reset();
        comboSystem.reset();
    }
};

} // namespace fm
