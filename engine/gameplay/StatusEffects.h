// ============================================================================
// FM Engine — Status Effects / Buff System (Step 31t)
// ----------------------------------------------------------------------------
// A status effects and buff system for RPG and action games:
// poison, burn, stun, slow, regen, shields, and temporary stat
// modifiers. Every AAA RPG engine has this as a core combat
// system:
//
//   - Unreal GameplayEffects (UGameplayEffect)
//   - Godot StatusEffect / AreaEffect
//   - Unity Status / Buff systems
//
// The system provides:
//
//   1. EffectType — enum for status effect categories (poison,
//      burn, stun, slow, regen, shield, etc.) with metadata.
//
//   2. EffectInstance — a single active effect on a target: type,
//      magnitude, duration, tick interval, and remaining time.
//
//   3. StatusEffectComponent — manages all active effects on a
//      target: adding, removing, ticking, and checking presence.
//
//   4. BuffManager — the high-level manager that coordinates
//      effects across multiple targets, handles stacking, and
//      appies stat modifiers.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal GameplayEffects
//   - Godot StatusEffect
//   - Unity Status
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "audio/Audio3D.h"
#include "gameplay/CombatSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// EffectType
// ============================================================================
// Categories of status effects.
enum class EffectType {
    Poison,       // DoT: deals damage over time
    Burn,         // DoT: fire damage over time
    Bleed,        // DoT: physical damage over time
    Stun,         // Disables the target (cannot act)
    Root,         // Prevents movement
    Slow,         // Reduces movement speed
    Freeze,       // Root + damage vulnerability
    Regen,        // Heals over time
    Shield,       // Absorbs damage
    Strength,     // Buff: increases damage
    Weakness,     // Debuff: reduces damage
    Haste,        // Buff: increases attack speed
    Invulnerable, // Immune to all damage
    Silence,      // Prevents ability use
    Curse,        // Debuff: various negative effects
};

// Metadata for an effect type.
struct EffectTypeDef {
    EffectType type;
    std::string name;
    bool isDebuff = false;   // negative effect
    bool isBuff = false;     // positive effect
    bool isDamage = false;   // deals damage over time
    bool isHealing = false;  // heals over time
    bool isDisable = false;  // stuns/roots the target
    bool isShield = false;   // absorbs damage
    bool isStatModifier = false;  // modifies stats
};

inline EffectTypeDef getEffectTypeDef(EffectType type) {
    switch (type) {
        case EffectType::Poison:
            return {type, "Poison", true, false, true, false, false, false, false};
        case EffectType::Burn:
            return {type, "Burn", true, false, true, false, false, false, false};
        case EffectType::Bleed:
            return {type, "Bleed", true, false, true, false, false, false, false};
        case EffectType::Stun:
            return {type, "Stun", true, false, false, false, true, false, false};
        case EffectType::Root:
            return {type, "Root", true, false, false, false, true, false, false};
        case EffectType::Slow:
            return {type, "Slow", true, false, false, false, false, false, false};
        case EffectType::Freeze:
            return {type, "Freeze", true, false, false, false, true, false, false};
        case EffectType::Regen:
            return {type, "Regen", false, true, false, true, false, false, false};
        case EffectType::Shield:
            return {type, "Shield", false, true, false, false, false, true, false};
        case EffectType::Strength:
            return {type, "Strength", false, true, false, false, false, false, true};
        case EffectType::Weakness:
            return {type, "Weakness", true, false, false, false, false, false, true};
        case EffectType::Haste:
            return {type, "Haste", false, true, false, false, false, false, true};
        case EffectType::Invulnerable:
            return {type, "Invulnerable", false, true, false, false, false, false, false};
        case EffectType::Silence:
            return {type, "Silence", true, false, false, false, false, false, false};
        case EffectType::Curse:
            return {type, "Curse", true, false, false, false, false, false, false};
        default:
            return {type, "Unknown", false, false, false, false, false, false, false};
    }
}

// ============================================================================
// EffectInstance
// ============================================================================
// A single active effect on a target.
struct EffectInstance {
    EffectType type = EffectType::Poison;
    std::string id;                // unique instance ID
    std::string sourceId;          // who applied the effect
    std::string targetId;          // who has the effect

    // Magnitude: damage per tick, heal per tick, shield amount,
    // or stat modifier value.
    float magnitude = 0.0f;

    // Timing.
    float duration = 0.0f;         // total duration (seconds)
    float tickInterval = 1.0f;     // damage/heal tick interval
    float elapsed = 0.0f;          // time since application
    float tickTimer = 0.0f;        // time since last tick

    // Stacking.
    std::int32_t stacks = 1;       // number of stacks
    std::int32_t maxStacks = 1;    // maximum stacks

    // Whether the effect is expired.
    bool expired = false;

    // Stat modifier (for buff/debuff types).
    float statModifier = 0.0f;     // flat stat change
    float statPercentModifier = 0.0f;  // percentage stat change

    // Gets the remaining duration.
    float getRemainingDuration() const {
        return std::max(0.0f, duration - elapsed);
    }

    // Whether the effect has expired.
    bool isExpired() const {
        return expired || elapsed >= duration;
    }

    // Updates the effect. Returns true if the effect expired
    // this tick. If `doTick` is true, applies the effect's
    // damage/heal at tick intervals.
    bool update(float deltaTime, bool doTick = true) {
        elapsed += deltaTime;

        // Check expiry.
        if (isExpired()) {
            expired = true;
            return true;
        }

        // Tick damage/heal.
        if (doTick) {
            auto def = getEffectTypeDef(type);
            if (def.isDamage && tickTimer >= tickInterval) {
                tickTimer = 0.0f;
                // Damage is handled by the StatusEffectComponent.
            } else if (def.isHealing && tickTimer >= tickInterval) {
                tickTimer = 0.0f;
            }
        }
        tickTimer += deltaTime;

        return false;
    }

    // Applies a tick of damage. Returns the damage amount.
    float tickDamage() const {
        auto def = getEffectTypeDef(type);
        if (!def.isDamage) return 0.0f;
        return magnitude * static_cast<float>(stacks);
    }

    // Applies a tick of healing. Returns the heal amount.
    float tickHeal() const {
        auto def = getEffectTypeDef(type);
        if (!def.isHealing) return 0.0f;
        return magnitude * static_cast<float>(stacks);
    }
};

// ============================================================================
// StatusEffectComponent
// ============================================================================
// Manages all active effects on a single target.
class StatusEffectComponent {
public:
    std::string targetId;

    // All active effects.
    std::vector<EffectInstance> effects;

    // Callback when damage is dealt by a DoT effect.
    std::function<void(const std::string&, float)> onDotDamage;

    // Callback when healing is applied by a regen effect.
    std::function<void(const std::string&, float)> onRegenHeal;

    // Callback when an effect is applied.
    std::function<void(const EffectInstance&)> onEffectApplied;

    // Callback when an effect is removed.
    std::function<void(const EffectInstance&)> onEffectRemoved;

    // Adds an effect to the target. If the effect already exists
    // and supports stacking, adds a stack instead of a new instance.
    // Returns a pointer to the effect instance.
    EffectInstance* addEffect(EffectType type, float magnitude,
        float duration, float tickInterval = 1.0f,
        const std::string& sourceId = "",
        std::int32_t maxStacks = 1) {

        auto def = getEffectTypeDef(type);

        // Check for existing effect of the same type.
        for (auto& eff : effects) {
            if (eff.type == type && eff.maxStacks > 1) {
                // Stack: increase count, refresh duration.
                eff.stacks = std::min(eff.stacks + 1, maxStacks);
                eff.magnitude = std::max(eff.magnitude, magnitude);
                eff.elapsed = 0.0f;
                eff.tickTimer = 0.0f;
                if (onEffectApplied)
                    onEffectApplied(eff);
                return &eff;
            }
        }

        // New effect.
        EffectInstance eff;
        eff.type = type;
        eff.id = targetId + "_" + std::to_string(effects.size());
        eff.sourceId = sourceId;
        eff.targetId = targetId;
        eff.magnitude = magnitude;
        eff.duration = duration;
        eff.tickInterval = tickInterval;
        eff.maxStacks = maxStacks;

        effects.push_back(eff);
        if (onEffectApplied)
            onEffectApplied(effects.back());
        return &effects.back();
    }

    // Removes an effect by type. Returns true if removed.
    bool removeEffect(EffectType type) {
        for (auto it = effects.begin(); it != effects.end(); ++it) {
            if (it->type == type) {
                if (onEffectRemoved)
                    onEffectRemoved(*it);
                effects.erase(it);
                return true;
            }
        }
        return false;
    }

    // Removes all effects.
    void clearEffects() {
        for (const auto& eff : effects) {
            if (onEffectRemoved)
                onEffectRemoved(eff);
        }
        effects.clear();
    }

    // Checks whether an effect of the given type is active.
    bool hasEffect(EffectType type) const {
        for (const auto& eff : effects) {
            if (eff.type == type && !eff.isExpired())
                return true;
        }
        return false;
    }

    // Gets an effect by type. Returns nullptr if not found.
    EffectInstance* getEffect(EffectType type) {
        for (auto& eff : effects) {
            if (eff.type == type && !eff.isExpired())
                return &eff;
        }
        return nullptr;
    }

    const EffectInstance* getEffect(EffectType type) const {
        for (const auto& eff : effects) {
            if (eff.type == type && !eff.isExpired())
                return &eff;
        }
        return nullptr;
    }

    // Gets the number of active effects.
    std::int32_t activeEffectCount() const {
        std::int32_t count = 0;
        for (const auto& eff : effects) {
            if (!eff.isExpired()) ++count;
        }
        return count;
    }

    // Checks whether the target is stunned.
    bool isStunned() const {
        return hasEffect(EffectType::Stun) || hasEffect(EffectType::Freeze);
    }

    // Checks whether the target is rooted.
    bool isRooted() const {
        return hasEffect(EffectType::Root) || hasEffect(EffectType::Freeze);
    }

    // Checks whether the target is silenced.
    bool isSilenced() const {
        return hasEffect(EffectType::Silence);
    }

    // Checks whether the target is invulnerable.
    bool isInvulnerable() const {
        return hasEffect(EffectType::Invulnerable);
    }

    // Gets the slow factor (0 = no slow, 1 = full slow).
    // Returns 0 if not slowed.
    float getSlowFactor() const {
        auto* eff = getEffect(EffectType::Slow);
        if (!eff) return 0.0f;
        return std::min(1.0f, eff->magnitude);
    }

    // Gets the shield amount (total absorbed damage).
    float getShieldAmount() const {
        float total = 0.0f;
        for (const auto& eff : effects) {
            if (eff.type == EffectType::Shield && !eff.isExpired()) {
                total += eff.magnitude * static_cast<float>(eff.stacks);
            }
        }
        return total;
    }

    // Gets the total stat modifier (flat) for a given stat.
    // (Simplified: uses a single modifier value.)
    float getStatModifier() const {
        float total = 0.0f;
        for (const auto& eff : effects) {
            if (eff.isExpired()) continue;
            auto def = getEffectTypeDef(eff.type);
            if (!def.isStatModifier) continue;
            total += eff.statModifier;
        }
        return total;
    }

    // Gets the damage modifier multiplier (for strength/weakness).
    float getDamageMultiplier() const {
        float mult = 1.0f;
        for (const auto& eff : effects) {
            if (eff.isExpired()) continue;
            if (eff.type == EffectType::Strength) {
                mult *= (1.0f + eff.statModifier);
            } else if (eff.type == EffectType::Weakness) {
                mult *= (1.0f - std::min(1.0f, eff.statModifier));
            }
        }
        return mult;
    }

    // Updates all effects. Returns the total damage dealt by DoT
    // effects this tick, and the total healing from regen.
    struct UpdateResult {
        float damageDealt = 0.0f;
        float healingDone = 0.0f;
        bool anyExpired = false;
    };

    UpdateResult update(float deltaTime) {
        UpdateResult result;

        for (auto it = effects.begin(); it != effects.end();) {
            bool expired = it->update(deltaTime);

            if (expired) {
                if (onEffectRemoved)
                    onEffectRemoved(*it);
                it = effects.erase(it);
                result.anyExpired = true;
                continue;
            }

            // Process damage ticks.
            auto def = getEffectTypeDef(it->type);
            if (def.isDamage && it->tickTimer >= it->tickInterval - deltaTime) {
                float dmg = it->tickDamage();
                result.damageDealt += dmg;
                if (onDotDamage)
                    onDotDamage(it->targetId, dmg);
            }

            // Process healing ticks.
            if (def.isHealing && it->tickTimer >= it->tickInterval - deltaTime) {
                float heal = it->tickHeal();
                result.healingDone += heal;
                if (onRegenHeal)
                    onRegenHeal(it->targetId, heal);
            }

            ++it;
        }

        return result;
    }
};

// ============================================================================
// BuffManager
// ============================================================================
// The high-level manager that coordinates status effects across
// multiple targets, handles stacking, and applies stat modifiers.
class BuffManager {
public:
    // All targets with their status effect components.
    std::unordered_map<std::string, StatusEffectComponent> targets;

    // Callback when any target takes DoT damage.
    std::function<void(const std::string&, float)> onGlobalDotDamage;

    // Callback when any target is healed by regen.
    std::function<void(const std::string&, float)> onGlobalRegenHeal;

    // Adds a target to the manager.
    void addTarget(const std::string& targetId) {
        StatusEffectComponent comp;
        comp.targetId = targetId;
        comp.onDotDamage = [this](const std::string& tid, float dmg) {
            if (onGlobalDotDamage)
                onGlobalDotDamage(tid, dmg);
        };
        comp.onRegenHeal = [this](const std::string& tid, float heal) {
            if (onGlobalRegenHeal)
                onGlobalRegenHeal(tid, heal);
        };
        targets[targetId] = comp;
    }

    // Gets a target's status component. Returns nullptr if not found.
    StatusEffectComponent* getTarget(const std::string& targetId) {
        auto it = targets.find(targetId);
        return it != targets.end() ? &it->second : nullptr;
    }

    const StatusEffectComponent* getTarget(const std::string& targetId) const {
        auto it = targets.find(targetId);
        return it != targets.end() ? &it->second : nullptr;
    }

    // Removes a target.
    void removeTarget(const std::string& targetId) {
        targets.erase(targetId);
    }

    // Whether a target exists.
    bool hasTarget(const std::string& targetId) const {
        return targets.find(targetId) != targets.end();
    }

    // Applies an effect to a target. Returns true if successful.
    bool applyEffect(const std::string& targetId, EffectType type,
        float magnitude, float duration, float tickInterval = 1.0f,
        const std::string& sourceId = "", std::int32_t maxStacks = 1) {
        auto* comp = getTarget(targetId);
        if (!comp) return false;
        comp->addEffect(type, magnitude, duration, tickInterval,
            sourceId, maxStacks);
        return true;
    }

    // Removes an effect from a target. Returns true if removed.
    bool removeEffect(const std::string& targetId, EffectType type) {
        auto* comp = getTarget(targetId);
        if (!comp) return false;
        return comp->removeEffect(type);
    }

    // Clears all effects from a target.
    void clearEffects(const std::string& targetId) {
        auto* comp = getTarget(targetId);
        if (comp) comp->clearEffects();
    }

    // Checks whether a target has an effect.
    bool hasEffect(const std::string& targetId, EffectType type) const {
        const auto* comp = getTarget(targetId);
        return comp && comp->hasEffect(type);
    }

    // Checks whether a target is stunned.
    bool isStunned(const std::string& targetId) const {
        const auto* comp = getTarget(targetId);
        return comp && comp->isStunned();
    }

    // Checks whether a target is invulnerable.
    bool isInvulnerable(const std::string& targetId) const {
        const auto* comp = getTarget(targetId);
        return comp && comp->isInvulnerable();
    }

    // Gets a target's shield amount.
    float getShieldAmount(const std::string& targetId) const {
        const auto* comp = getTarget(targetId);
        return comp ? comp->getShieldAmount() : 0.0f;
    }

    // Gets a target's damage multiplier.
    float getDamageMultiplier(const std::string& targetId) const {
        const auto* comp = getTarget(targetId);
        return comp ? comp->getDamageMultiplier() : 1.0f;
    }

    // Gets a target's slow factor.
    float getSlowFactor(const std::string& targetId) const {
        const auto* comp = getTarget(targetId);
        return comp ? comp->getSlowFactor() : 0.0f;
    }

    // Updates all targets' effects. Returns a map of targetId →
    // UpdateResult.
    struct TargetUpdateResult {
        float damageDealt = 0.0f;
        float healingDone = 0.0f;
        bool anyExpired = false;
    };
    std::unordered_map<std::string, TargetUpdateResult> updateAll(
        float deltaTime) {
        std::unordered_map<std::string, TargetUpdateResult> results;
        for (auto& [targetId, comp] : targets) {
            auto result = comp.update(deltaTime);
            TargetUpdateResult tr;
            tr.damageDealt = result.damageDealt;
            tr.healingDone = result.healingDone;
            tr.anyExpired = result.anyExpired;
            results[targetId] = tr;
        }
        return results;
    }

    // Gets the total number of active effects across all targets.
    std::int32_t totalActiveEffects() const {
        std::int32_t total = 0;
        for (const auto& [targetId, comp] : targets) {
            total += comp.activeEffectCount();
        }
        return total;
    }

    // Resets all targets.
    void reset() {
        for (auto& [targetId, comp] : targets) {
            comp.clearEffects();
        }
    }
};

} // namespace fm
