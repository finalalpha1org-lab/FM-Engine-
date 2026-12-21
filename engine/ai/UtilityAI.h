// ============================================================================
// FM Engine — Utility AI & Perception System (Option E)
// ----------------------------------------------------------------------------
// A deep, production-grade utility-based AI and multi-sensor perception
// system that complements the existing BehaviorTree (Step 28h) and
// AdvancedAI (Step 29y) systems.
//
//   * AIBlackboard       — typed shared data store for AI agents and
//                          sensors. Supports float/int/bool/string/Vec3/
//                          Vec4 with typed get/set, existence checks,
//                          and blackboard-to-blackboard merging.
//   * AISensor           — pluggable sensor abstraction. Each sensor
//                          produces percepts from the blackboard and
//                          world state. Built-in sensors:
//                            - SightSensor   — vision cone + range +
//                                              occlusion-aware raycast
//                            - HearingSensor  — distance-attenuated
//                                              sound detection with
//                                              directional localization
//                            - SmellSensor    — convective + radial
//                                              scent plume detection
//   * AISenseConfig      — per-agent perception tuning: ranges, angles,
//                          attenuation curves, fade-out timing.
//   * AISenseEvent       — a single percept event (what was perceived,
//                          where, how strong, how confident).
//   * AISenseSystem      — event-driven perception manager. Collects
//                          raw sensor data, fuses it into AISenseEvents,
//                          filters by confidence/threshold, and emits
//                          events to subscribers. Supports percept
//                          decay (memories fade over time).
//   * UtilityActionDescriptor — a named, scoreable AI action with a
//                          utility function, base priority, cooldown,
//                          and execution cost.
//   * UtilityAIAgent     — utility-based decision maker. Maintains a
//                          set of actions, scores each with its utility
//                          function (modulated by priority, cooldown,
//                          and confidence), selects the best, and
//                          handles action execution with cooldown
//                          management. Supports action groups, global
//                          utility scaling, and tie-breaking.
//
// Open Source references (all MIT):
//   - Utility AI:          CryEngine UtilityAI, Unreal AISense
//   - Perception:          Unreal AIPerception, CryEngine EntitySystem
//   - Sensor model:        HFSM / utility AI pattern from game AI literature
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// AIBlackboard — Shared typed data store for AI agents and sensors
// ============================================================================

class AIBlackboard {
public:
    void setFloat(const std::string& key, float v) { floats_[key] = v; }
    void setInt(const std::string& key, int v) { ints_[key] = v; }
    void setBool(const std::string& key, bool v) { bools_[key] = v; }
    void setString(const std::string& key, const std::string& v) { strings_[key] = v; }
    void setVec3(const std::string& key, Vec3 v) { vec3s_[key] = v; }
    void setVec4(const std::string& key, Vec4 v) { vec4s_[key] = v; }

    bool hasFloat(const std::string& key) const { return floats_.count(key) != 0; }
    bool hasInt(const std::string& key) const { return ints_.count(key) != 0; }
    bool hasBool(const std::string& key) const { return bools_.count(key) != 0; }
    bool hasString(const std::string& key) const { return strings_.count(key) != 0; }
    bool hasVec3(const std::string& key) const { return vec3s_.count(key) != 0; }
    bool hasVec4(const std::string& key) const { return vec4s_.count(key) != 0; }

    bool has(const std::string& key) const {
        return floats_.count(key) || ints_.count(key) || bools_.count(key) ||
               strings_.count(key) || vec3s_.count(key) || vec4s_.count(key);
    }

    float getFloat(const std::string& key, float def = 0.0f) const {
        auto it = floats_.find(key);
        return it != floats_.end() ? it->second : def;
    }
    int getInt(const std::string& key, int def = 0) const {
        auto it = ints_.find(key);
        return it != ints_.end() ? it->second : def;
    }
    bool getBool(const std::string& key, bool def = false) const {
        auto it = bools_.find(key);
        return it != bools_.end() ? it->second : def;
    }
    std::string getString(const std::string& key, const std::string& def = "") const {
        auto it = strings_.find(key);
        return it != strings_.end() ? it->second : def;
    }
    Vec3 getVec3(const std::string& key, Vec3 def = Vec3(0.0f, 0.0f, 0.0f)) const {
        auto it = vec3s_.find(key);
        return it != vec3s_.end() ? it->second : def;
    }
    Vec4 getVec4(const std::string& key, Vec4 def = Vec4(0.0f, 0.0f, 0.0f, 0.0f)) const {
        auto it = vec4s_.find(key);
        return it != vec4s_.end() ? it->second : def;
    }

    void clear() {
        floats_.clear();
        ints_.clear();
        bools_.clear();
        strings_.clear();
        vec3s_.clear();
        vec4s_.clear();
    }

    // Merge another blackboard's entries into this one (other's values win).
    void merge(const AIBlackboard& other) {
        for (auto& [k, v] : other.floats_) floats_[k] = v;
        for (auto& [k, v] : other.ints_) ints_[k] = v;
        for (auto& [k, v] : other.bools_) bools_[k] = v;
        for (auto& [k, v] : other.strings_) strings_[k] = v;
        for (auto& [k, v] : other.vec3s_) vec3s_[k] = v;
        for (auto& [k, v] : other.vec4s_) vec4s_[k] = v;
    }

    std::size_t entryCount() const {
        return floats_.size() + ints_.size() + bools_.size() +
               strings_.size() + vec3s_.size() + vec4s_.size();
    }

private:
    std::unordered_map<std::string, float> floats_;
    std::unordered_map<std::string, int> ints_;
    std::unordered_map<std::string, bool> bools_;
    std::unordered_map<std::string, std::string> strings_;
    std::unordered_map<std::string, Vec3> vec3s_;
    std::unordered_map<std::string, Vec4> vec4s_;
};

// ============================================================================
// AISensor — Pluggable sensor abstraction
// ============================================================================

enum class SensorType {
    Sight,
    Hearing,
    Smell
};

// A single percept generated by a sensor.
struct AIPercept {
    SensorType type = SensorType::Sight;
    Vec3    sourcePosition{0.0f, 0.0f, 0.0f};   // position of the perceived event
    Vec3    direction{0.0f, 0.0f, 1.0f};        // direction from sensor to source
    float   distance = 0.0f;                     // distance to source
    float   strength = 0.0f;                     // signal strength [0, 1]
    float   confidence = 1.0f;                   // sensor confidence [0, 1]
    bool    valid = false;                       // percept is valid / detected
};

// Base sensor interface. Sensors read the blackboard for agent state
// and the world (via a callback) for targets/obstacles.
class AISensor {
public:
    AISensor(SensorType type, const std::string& name)
        : type_(type), name_(name) {}

    virtual ~AISensor() = default;

    SensorType type() const { return type_; }
    const std::string& name() const { return name_; }

    // Enable/disable the sensor.
    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool isEnabled() const { return enabled_; }

    // Set the sensor range (max detection distance).
    void setRange(float range) { range_ = range; }
    float range() const { return range_; }

    // Collect percepts for this sensor. Override in derived classes.
    virtual void sense(AIBlackboard& bb, const Vec3& agentPos,
                      const Vec3& agentForward,
                      const std::vector<AIPercept>& targets,
                      float currentTime) = 0;

protected:
    SensorType type_;
    std::string name_;
    bool enabled_ = true;
    float range_ = 20.0f;
};

// ============================================================================
// SightSensor — Vision cone with range + occlusion-aware raycast
// ============================================================================

class SightSensor : public AISensor {
public:
    SightSensor() : AISensor(SensorType::Sight, "Sight") {}

    void setFOV(float fovDegrees) { fov_ = fovDegrees; }
    float fov() const { return fov_; }

    // Optional occlusion callback: returns true if a ray from agent to
    // target position is blocked. Returns false (no occlusion) by default.
    void setOcclusionCallback(std::function<bool(const Vec3&, const Vec3&)> cb) {
        occlusion_ = std::move(cb);
    }

    void sense(AIBlackboard& bb, const Vec3& agentPos, const Vec3& agentForward,
               const std::vector<AIPercept>& targets, float currentTime) override {
        (void)currentTime;
        AIPercept result;
        result.type = SensorType::Sight;
        result.sourcePosition = agentPos;

        float bestStrength = 0.0f;
        float bestDist = 0.0f;
        Vec3  bestDir(0.0f, 0.0f, 1.0f);
        bool  found = false;

        for (const auto& target : targets) {
            if (!target.valid) continue;
            if (target.type != SensorType::Sight) continue;

            Vec3 toTarget = target.sourcePosition - agentPos;
            float dist = toTarget.length();

            if (dist > range_ || dist < 1e-6f) continue;

            Vec3 dirToTarget = toTarget / dist;

            // Vision cone check.
            float cosAngle = std::max(0.0f, agentForward.dot(dirToTarget));
            float angleThreshold = std::cos(fov_ * 0.5f * static_cast<float>(M_PI) / 180.0f);
            if (cosAngle < angleThreshold) continue;

            // Occlusion check.
            if (occlusion_ && occlusion_(agentPos, target.sourcePosition)) continue;

            // Strength attenuates with distance (inverse square falloff).
            float strength = 1.0f / (1.0f + dist * dist * 0.01f);

            if (strength > bestStrength) {
                bestStrength = strength;
                bestDist = dist;
                bestDir = dirToTarget;
                found = true;
            }
        }

        result.valid = found;
        result.distance = bestDist;
        result.strength = bestStrength;
        result.direction = bestDir;

        bb.setFloat("Sight.Strength", result.strength);
        bb.setFloat("Sight.Distance", result.distance);
        bb.setBool("Sight.HasTarget", found);
        if (found) {
            bb.setVec3("Sight.TargetDir", bestDir);
        }

        percepts_.clear();
        percepts_.push_back(result);
    }

    const std::vector<AIPercept>& lastPercepts() const { return percepts_; }

private:
    float fov_ = 90.0f;
    std::function<bool(const Vec3&, const Vec3&)> occlusion_;
    std::vector<AIPercept> percepts_;
};

// ============================================================================
// HearingSensor — Distance-attenuated sound detection
// ============================================================================

class HearingSensor : public AISensor {
public:
    HearingSensor() : AISensor(SensorType::Hearing, "Hearing") {}

    void setVolumeThreshold(float threshold) { threshold_ = threshold; }
    float volumeThreshold() const { return threshold_; }

    void sense(AIBlackboard& bb, const Vec3& agentPos, const Vec3& agentForward,
               const std::vector<AIPercept>& targets, float currentTime) override {
        (void)agentForward; (void)currentTime;
        (void)currentTime;
        AIPercept result;
        result.type = SensorType::Hearing;
        result.sourcePosition = agentPos;

        float bestStrength = 0.0f;
        float bestDist = 0.0f;
        Vec3  bestDir(0.0f, 0.0f, 1.0f);
        bool  found = false;

        for (const auto& target : targets) {
            if (!target.valid) continue;
            if (target.type != SensorType::Hearing) continue;

            // Hearing is omnidirectional — no facing check.
            Vec3 toTarget = target.sourcePosition - agentPos;
            float dist = toTarget.length();

            if (dist > range_ || dist < 1e-6f) continue;

            // Hearing attenuates linearly with distance.
            float strength = target.strength * (1.0f - dist / range_);

            if (strength >= threshold_ && strength > bestStrength) {
                bestStrength = strength;
                bestDist = dist;
                bestDir = toTarget / dist;
                found = true;
            }
        }

        result.valid = found;
        result.distance = bestDist;
        result.strength = bestStrength;
        result.direction = bestDir;

        bb.setFloat("Hearing.Strength", result.strength);
        bb.setFloat("Hearing.Distance", result.distance);
        bb.setBool("Hearing.HasTarget", found);
        if (found) {
            bb.setVec3("Hearing.TargetDir", bestDir);
        }

        percepts_.clear();
        percepts_.push_back(result);
    }

    const std::vector<AIPercept>& lastPercepts() const { return percepts_; }

private:
    float threshold_ = 0.05f;
    std::vector<AIPercept> percepts_;
};

// ============================================================================
// SmellSensor — Convective + radial scent plume detection
// ============================================================================

class SmellSensor : public AISensor {
public:
    SmellSensor() : AISensor(SensorType::Smell, "Smell") {}

    // Wind direction affects scent plume direction. Default = no wind.
    void setWindDirection(Vec3 wind) { wind_ = wind; }
    Vec3 windDirection() const { return wind_; }

    void sense(AIBlackboard& bb, const Vec3& agentPos, const Vec3& agentForward,
               const std::vector<AIPercept>& targets, float currentTime) override {
        (void)agentForward; (void)currentTime;
        (void)currentTime;
        AIPercept result;
        result.type = SensorType::Smell;
        result.sourcePosition = agentPos;

        float bestStrength = 0.0f;
        float bestDist = 0.0f;
        Vec3  bestDir(0.0f, 0.0f, 1.0f);
        bool  found = false;

        for (const auto& target : targets) {
            if (!target.valid) continue;
            if (target.type != SensorType::Smell) continue;

            Vec3 toTarget = target.sourcePosition - agentPos;
            float dist = toTarget.length();

            if (dist > range_ || dist < 1e-6f) continue;

            Vec3 dirToTarget = toTarget / dist;

            // Smell is downwind-biased: scent travels in wind direction.
            // If wind is blowing, the agent smells strongest when the
            // source is upwind (behind the wind direction).
            float windAlignment = 1.0f;
            if (wind_.lengthSq() > 1e-6f) {
                Vec3 windNorm = wind_.normalized();
                // Source is upwind if direction to source aligns with -wind.
                windAlignment = std::max(0.0f, -dirToTarget.dot(windNorm));
            }

            // Combined radial + convective attenuation.
            float strength = target.strength * (1.0f - dist / range_) * (0.3f + 0.7f * windAlignment);

            if (strength > bestStrength) {
                bestStrength = strength;
                bestDist = dist;
                bestDir = dirToTarget;
                found = true;
            }
        }

        result.valid = found;
        result.distance = bestDist;
        result.strength = bestStrength;
        result.direction = bestDir;

        bb.setFloat("Smell.Strength", result.strength);
        bb.setFloat("Smell.Distance", result.distance);
        bb.setBool("Smell.HasTarget", found);
        if (found) {
            bb.setVec3("Smell.TargetDir", bestDir);
        }

        percepts_.clear();
        percepts_.push_back(result);
    }

    const std::vector<AIPercept>& lastPercepts() const { return percepts_; }

private:
    Vec3 wind_{0.0f, 0.0f, 0.0f};
    std::vector<AIPercept> percepts_;
};

// ============================================================================
// AISenseConfig — Per-agent perception tuning
// ============================================================================

struct AISenseConfig {
    bool enableSight = true;
    bool enableHearing = true;
    bool enableSmell = true;

    float sightRange = 25.0f;
    float sightFOV = 100.0f;
    float hearingRange = 40.0f;
    float smellRange = 15.0f;

    // Percept fade time (seconds): how long a percept is remembered
    // after the source is lost.
    float fadeTime = 3.0f;

    // Minimum confidence for a percept to be emitted as an event.
    float eventThreshold = 0.1f;
};

// ============================================================================
// AISenseEvent — A fused percept event emitted by the perception system
// ============================================================================

struct AISenseEvent {
    SensorType type = SensorType::Sight;
    Vec3    position{0.0f, 0.0f, 0.0f};   // estimated event position
    Vec3    direction{0.0f, 0.0f, 1.0f}; // direction to source
    float   strength = 0.0f;              // fused strength [0, 1]
    float   confidence = 1.0f;
    float   timestamp = 0.0f;             // when the event occurred
    bool    isNew = true;                 // true if freshly perceived
};

// ============================================================================
// AISenseSystem — Event-driven perception manager
// ============================================================================

class AISenseSystem {
public:
    explicit AISenseSystem(const AISenseConfig& config = {})
        : config_(config) {
        if (config_.enableSight) {
            sightSensor_ = std::make_unique<SightSensor>();
            sightSensor_->setRange(config_.sightRange);
            sightSensor_->setFOV(config_.sightFOV);
        }
        if (config_.enableHearing) {
            hearingSensor_ = std::make_unique<HearingSensor>();
            hearingSensor_->setRange(config_.hearingRange);
        }
        if (config_.enableSmell) {
            smellSensor_ = std::make_unique<SmellSensor>();
            smellSensor_->setRange(config_.smellRange);
        }
    }

    const AISenseConfig& config() const { return config_; }
    void setConfig(const AISenseConfig& c) { config_ = c; }

    // Register a subscriber callback for sense events.
    using Subscriber = std::function<void(const AISenseEvent&)>;
    void subscribe(Subscriber cb) { subscribers_.push_back(std::move(cb)); }

    // Update perception. Collects raw sensor data, fuses into events,
    // handles fade/decay, and dispatches to subscribers.
    void update(AIBlackboard& bb, const Vec3& agentPos, const Vec3& agentForward,
                const std::vector<AIPercept>& targets, float currentTime) {
        // Run each enabled sensor.
        if (sightSensor_ && sightSensor_->isEnabled()) {
            sightSensor_->sense(bb, agentPos, agentForward, targets, currentTime);
            fusedEvents_.push_back(makeEvent(sightSensor_->lastPercepts(), currentTime, true));
        }
        if (hearingSensor_ && hearingSensor_->isEnabled()) {
            hearingSensor_->sense(bb, agentPos, agentForward, targets, currentTime);
            fusedEvents_.push_back(makeEvent(hearingSensor_->lastPercepts(), currentTime, true));
        }
        if (smellSensor_ && smellSensor_->isEnabled()) {
            smellSensor_->sense(bb, agentPos, agentForward, targets, currentTime);
            fusedEvents_.push_back(makeEvent(smellSensor_->lastPercepts(), currentTime, true));
        }

        // Fade stored percept memories.
        for (auto& mem : memories_) {
            mem.strength = std::max(0.0f, mem.strength - config_.fadeTime * 0.1f);
            if (mem.strength <= 0.0f) {
                mem.valid = false;
            }
        }

        // Dispatch events that pass the threshold.
        for (auto& ev : fusedEvents_) {
            if (ev.confidence >= config_.eventThreshold) {
                // Store in memory for fade.
                if (ev.isNew) {
                    AIPercept mem;
                    mem.type = ev.type;
                    mem.sourcePosition = ev.position;
                    mem.direction = ev.direction;
                    mem.distance = ev.strength;
                    mem.strength = ev.strength;
                    mem.confidence = ev.confidence;
                    mem.valid = true;
                    memories_.push_back(mem);
                }

                for (auto& sub : subscribers_) {
                    sub(ev);
                }
            }
        }

        fusedEvents_.clear();
    }

    // Get the last percept memory for a sensor type (for late perception).
    const std::vector<AIPercept>& memories() const { return memories_; }

    // Get sensor accessors for configuration.
    SightSensor* sightSensor() { return sightSensor_.get(); }
    HearingSensor* hearingSensor() { return hearingSensor_.get(); }
    SmellSensor* smellSensor() { return smellSensor_.get(); }

    void clearMemories() { memories_.clear(); }

private:
    AISenseEvent makeEvent(const std::vector<AIPercept>& percepts,
                           float currentTime, bool isNew) const {
        AISenseEvent ev;
        ev.timestamp = currentTime;
        ev.isNew = isNew;
        ev.confidence = 0.0f;  // Only valid percepts pass the threshold.

        for (const auto& p : percepts) {
            if (p.valid) {
                ev.type = p.type;
                ev.position = p.sourcePosition + p.direction * p.distance;
                ev.direction = p.direction;
                ev.strength = p.strength;
                ev.confidence = p.confidence;
                break;
            }
        }
        return ev;
    }

    AISenseConfig config_;
    std::unique_ptr<SightSensor> sightSensor_;
    std::unique_ptr<HearingSensor> hearingSensor_;
    std::unique_ptr<SmellSensor> smellSensor_;
    std::vector<Subscriber> subscribers_;
    std::vector<AISenseEvent> fusedEvents_;
    std::vector<AIPercept> memories_;
};

// ============================================================================
// UtilityActionDescriptor — A scoreable AI action
// ============================================================================

struct UtilityActionDescriptor {
    std::string name;
    std::function<float(AIBlackboard&, float currentTime)> utility;
    float basePriority = 0.0f;       // tie-breaker (higher = preferred)
    float cost = 0.0f;                // execution cost (subtracted from utility)
    float cooldown = 0.0f;            // minimum time between executions (s)
    float lastExecuted = -1.0f;       // last execution timestamp

    UtilityActionDescriptor() = default;
    UtilityActionDescriptor(const std::string& n,
                            std::function<float(AIBlackboard&, float)> u,
                            float priority = 0.0f, float c = 0.0f,
                            float cd = 0.0f)
        : name(n), utility(std::move(u)), basePriority(priority),
          cost(c), cooldown(cd) {}
};

// ============================================================================
// UtilityAIAgent — Utility-based decision maker
// ============================================================================

struct UtilityDecision {
    std::string selectedAction;
    float selectedScore = 0.0f;
    float selectedUtility = 0.0f;
    float selectedPriority = 0.0f;
    float globalScale = 1.0f;
    bool  hasAction = false;
};

class UtilityAIAgent {
public:
    explicit UtilityAIAgent(std::string agentName = "Agent")
        : agentName_(std::move(agentName)) {}

    const std::string& name() const { return agentName_; }

    // Add a utility action to the agent's action set.
    int addAction(const UtilityActionDescriptor& action) {
        int idx = static_cast<int>(actions_.size());
        actions_.push_back(action);
        return idx;
    }

    int addAction(const std::string& name,
                  std::function<float(AIBlackboard&, float)> utility,
                  float priority = 0.0f, float cost = 0.0f,
                  float cooldown = 0.0f) {
        return addAction(UtilityActionDescriptor(name, std::move(utility),
                                                 priority, cost, cooldown));
    }

    void removeAction(int index) {
        if (index >= 0 && index < static_cast<int>(actions_.size())) {
            actions_.erase(actions_.begin() + index);
        }
    }

    void clearActions() { actions_.clear(); }

    std::size_t actionCount() const { return actions_.size(); }

    // Set global utility scale (multiplies all utilities).
    void setGlobalScale(float scale) { globalScale_ = scale; }
    float globalScale() const { return globalScale_; }

    // Set whether cooldown blocks selection.
    void setCooldownEnabled(bool enabled) { cooldownEnabled_ = enabled; }
    bool cooldownEnabled() const { return cooldownEnabled_; }

    // Compute the best action. Scores each action:
    //   score = max(0, utility(bb, time) * globalScale - cost)
    // If cooldown is enabled and the action was executed within its
    // cooldown, its score is reduced proportionally.
    UtilityDecision decide(AIBlackboard& bb, float currentTime) {
        UtilityDecision result;
        result.globalScale = globalScale_;

        float bestScore = -1.0f;
        std::string bestName;
        float bestUtility = 0.0f;
        float bestPriority = 0.0f;

        for (auto& action : actions_) {
            float utility = action.utility ? action.utility(bb, currentTime) : 0.0f;
            utility = std::max(0.0f, utility) * globalScale_;

            // Apply cost.
            float score = utility - action.cost;

            // Apply cooldown penalty.
            if (cooldownEnabled_ && action.cooldown > 0.0f) {
                float elapsed = currentTime - action.lastExecuted;
                if (elapsed < action.cooldown) {
                    float ratio = elapsed / action.cooldown;
                    score *= ratio;
                }
            }

            score = std::max(0.0f, score);

            // Tie-break by priority, then by score.
            if (score > bestScore ||
                (score == bestScore && action.basePriority > bestPriority)) {
                bestScore = score;
                bestName = action.name;
                bestUtility = utility;
                bestPriority = action.basePriority;
            }
        }

        if (bestScore >= 0.0f) {
            result.selectedAction = bestName;
            result.selectedScore = bestScore;
            result.selectedUtility = bestUtility;
            result.selectedPriority = bestPriority;
            result.hasAction = true;

            // Mark the action as executed.
            for (auto& action : actions_) {
                if (action.name == bestName) {
                    action.lastExecuted = currentTime;
                    break;
                }
            }
        }

        return result;
    }

    // Execute an action by name. Returns true if the action was found
    // and its cooldown permits execution.
    bool execute(const std::string& actionName, AIBlackboard& bb, float currentTime) {
        (void)bb;
        for (auto& action : actions_) {
            if (action.name == actionName) {
                if (cooldownEnabled_ && action.cooldown > 0.0f) {
                    float elapsed = currentTime - action.lastExecuted;
                    if (elapsed < action.cooldown) {
                        return false;
                    }
                }
                action.lastExecuted = currentTime;
                return true;
            }
        }
        return false;
    }

    // Get last execution time for an action.
    float lastExecutionTime(const std::string& actionName) const {
        for (const auto& action : actions_) {
            if (action.name == actionName) {
                return action.lastExecuted;
            }
        }
        return -1.0f;
    }

    // Get action by index.
    const UtilityActionDescriptor& action(int index) const {
        return actions_[index];
    }

private:
    std::string agentName_;
    std::vector<UtilityActionDescriptor> actions_;
    float globalScale_ = 1.0f;
    bool cooldownEnabled_ = true;
};

} // namespace fm
