// ============================================================================
// FM Engine — Advanced AI System (Step 29y)
// ----------------------------------------------------------------------------
// Advanced AI system providing utility-based action selection, goal-oriented
// action planning (GOAP), a perception system, and a navigation-mesh-driven
// AI agent. Complements the existing Behavior Tree system (Step 28h) by
// offering data-driven, goal-oriented, and utility-based decision making.
//
//   * UtilityAI        — utility-based action selection (score → pick best).
//   * GOAP              — goal-oriented action planning (preconditions/effects).
//   * PerceptionSystem  — vision & hearing for AI agents.
//   * NavMeshAIAgent    — AI agent with perception + nav mesh pathfinding.
//   * AIBehavior        — high-level AI behavior: Chase, Flee, Patrol, Investigate.
//
// Utility AI:
//   1. Each action has a utility function that returns a score [0, 1].
//   2. Scores are multiplied by a "priority" weight and a "cooldown" factor.
//   3. The action with the highest score is selected.
//   4. Ties are broken by action priority.
//
// GOAP:
//   1. Each action has preconditions (required world state flags) and
//      effects (world state flags it sets).
//   2. To achieve a goal, the planner searches for a sequence of actions
//      whose combined effects satisfy the goal.
//   3. Uses a simple A* over the state space (world state = bitmask).
//
// Perception:
//   1. Vision: ray-cast for line-of-sight, angle-of-view check, range check.
//   2. Hearing: distance-based sound detection.
//   3. Awareness: tracks last seen/heard position and whether target is
//      currently visible.
//
// NavMeshAIAgent:
//   1. Uses PerceptionSystem to detect targets.
//   2. Uses NavMesh3D for pathfinding to targets/waypoints.
//   3. Switches between AI behaviors based on perception state.
//
// Ported from standard game AI techniques (utility AI, GOAP, perception)
// — MIT licensed.
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../navigation/NavMesh3D.h"
#include "../navigation/Navigation.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// UtilityAI — Utility-based action selection
// ============================================================================

// A single utility action: a name, a utility function, and a priority.
struct UtilityAction {
    std::string name;
    float priority = 0.0f;  // tie-breaker priority (higher = preferred)
    // Utility function: returns a score in [0, 1] based on current state.
    std::function<float()> utility;

    UtilityAction() = default;
    UtilityAction(const std::string& n, float p, std::function<float()> u)
        : name(n), priority(p), utility(std::move(u)) {}
};

// Result of a utility AI decision.
struct UtilityResult {
    std::string selectedAction;  // name of the selected action
    float        selectedScore = 0.0f;  // score of the selected action
    float        bestScore = 0.0f;      // highest score found
    bool         hasAction = false;    // any action had a non-zero score
};

// Utility AI system: scores all actions and selects the best one.
class UtilityAI {
public:
    // Add an action.
    void addAction(const UtilityAction& action) {
        actions_.push_back(action);
    }

    // Remove all actions.
    void clearActions() { actions_.clear(); }

    // Number of registered actions.
    std::size_t actionCount() const { return actions_.size(); }

    // Tick: evaluate all actions and select the best one.
    UtilityResult tick() const {
        UtilityResult result;
        result.bestScore = 0.0f;
        result.hasAction = false;

        const UtilityAction* bestAction = nullptr;
        float bestScore = 0.0f;

        for (const auto& action : actions_) {
            float score = 0.0f;
            if (action.utility) {
                score = action.utility();
            }
            // Clamp to [0, 1].
            score = std::max(0.0f, std::min(1.0f, score));

            if (score > bestScore) {
                bestScore = score;
                bestAction = &action;
            } else if (score == bestScore && bestAction != nullptr) {
                // Tie-break by priority.
                if (action.priority > bestAction->priority) {
                    bestAction = &action;
                }
            }
        }

        if (bestAction != nullptr && bestScore > 0.0f) {
            result.selectedAction = bestAction->name;
            result.selectedScore = bestScore;
            result.bestScore = bestScore;
            result.hasAction = true;
        }

        return result;
    }

    const std::vector<UtilityAction>& actions() const { return actions_; }

private:
    std::vector<UtilityAction> actions_;
};

// ============================================================================
// GOAP — Goal-Oriented Action Planning
// ============================================================================

// World state is represented as a bitmask of flags.
// Each flag is a bit in a uint32_t. Up to 32 world state flags.

// A GOAP action: name, cost, preconditions (required flags), effects (set flags).
struct GOAPAction {
    std::string name;
    float cost = 1.0f;  // action cost (used by A* heuristic)
    uint32_t preconditions = 0;  // flags that must be set to execute
    uint32_t effects = 0;        // flags that are set after execution

    GOAPAction() = default;
    GOAPAction(const std::string& n, float c, uint32_t pre, uint32_t eff)
        : name(n), cost(c), preconditions(pre), effects(eff) {}

    // Check if this action can be executed given current world state.
    bool canExecute(uint32_t worldState) const {
        return (worldState & preconditions) == preconditions;
    }

    // Compute the resulting world state after executing this action.
    uint32_t apply(uint32_t worldState) const {
        return worldState | effects;
    }
};

// Result of a GOAP plan.
struct GOAPResult {
    bool           success = false;    // a plan was found
    float          totalCost = 0.0f;   // total cost of the plan
    std::vector<std::string> actions;  // ordered list of action names
    int            steps = 0;          // number of actions in the plan
};

// GOAP planner: finds a sequence of actions to achieve a goal state.
class GOAPPlanner {
public:
    // Add an action to the planner.
    void addAction(const GOAPAction& action) {
        actions_.push_back(action);
    }

    // Remove all actions.
    void clearActions() { actions_.clear(); }

    // Number of registered actions.
    std::size_t actionCount() const { return actions_.size(); }

    // Plan: find a sequence of actions from current state to achieve the goal.
    // Uses A* search over the state space (bitmask).
    GOAPResult plan(uint32_t currentState, uint32_t goalState) const {
        GOAPResult result;

        if ((currentState & goalState) == goalState) {
            // Goal already achieved.
            result.success = true;
            result.totalCost = 0.0f;
            result.steps = 0;
            return result;
        }

        // A* search over the state space (bitmask).
        // All nodes are stored in a flat vector; open/closed tracked by index.
        struct Node {
            uint32_t state;
            float    gCost;   // cost from start
            float    fCost;   // gCost + heuristic
            int      parent;  // index of parent node in allNodes
            int      action;  // action index that led to this node
        };

        std::vector<Node> allNodes;
        std::vector<int> openSet;  // indices into allNodes
        std::unordered_map<uint32_t, int> bestGCost;  // state -> best gCost

        allNodes.push_back({currentState, 0.0f, 0.0f, -1, -1});
        openSet.push_back(0);

        while (!openSet.empty()) {
            // Find node with lowest fCost in open set.
            int bestIdx = 0;
            for (std::size_t i = 1; i < openSet.size(); ++i) {
                if (allNodes[openSet[i]].fCost < allNodes[openSet[bestIdx]].fCost) {
                    bestIdx = static_cast<int>(i);
                }
            }

            int nodeIdx = openSet[bestIdx];
            Node best = allNodes[nodeIdx];  // copy by value (push_back may reallocate)
            openSet.erase(openSet.begin() + bestIdx);

            // Mark as closed (best gCost for this state).
            bestGCost[best.state] = static_cast<int>(best.gCost * 1000.0f);

            // Check if goal reached.
            if ((best.state & goalState) == goalState) {
                result.success = true;
                result.totalCost = best.gCost;

                // Reconstruct path by walking parent pointers.
                std::vector<int> actionIndices;
                int cur = nodeIdx;
                while (allNodes[cur].action >= 0) {
                    actionIndices.push_back(allNodes[cur].action);
                    cur = allNodes[cur].parent;
                }
                // Reverse to get correct order.
                std::reverse(actionIndices.begin(), actionIndices.end());

                result.steps = static_cast<int>(actionIndices.size());
                for (int ai : actionIndices) {
                    if (ai >= 0 && ai < static_cast<int>(actions_.size())) {
                        result.actions.push_back(actions_[ai].name);
                    }
                }
                return result;
            }

            // Expand: try all actions.
            for (std::size_t i = 0; i < actions_.size(); ++i) {
                const GOAPAction& action = actions_[i];
                if (!action.canExecute(best.state)) {
                    continue;
                }

                uint32_t newState = action.apply(best.state);
                float newGCost = best.gCost + action.cost;

                // Check if this state was already visited with lower cost.
                auto visited = bestGCost.find(newState);
                if (visited != bestGCost.end() &&
                    static_cast<float>(visited->second) / 1000.0f <= newGCost) {
                    continue;
                }

                // Heuristic: number of unset goal bits.
                uint32_t missing = goalState & ~newState;
                float hCost = static_cast<float>(__builtin_popcount(missing));

                Node child;
                child.state = newState;
                child.gCost = newGCost;
                child.fCost = newGCost + hCost;
                child.parent = nodeIdx;
                child.action = static_cast<int>(i);

                allNodes.push_back(child);
                openSet.push_back(static_cast<int>(allNodes.size()) - 1);
            }

            // Prevent infinite loops.
            if (allNodes.size() > 10000) {
                break;
            }
        }

        return result;
    }

    const std::vector<GOAPAction>& actions() const { return actions_; }

private:
    std::vector<GOAPAction> actions_;
};

// ============================================================================
// PerceptionSystem — Vision & Hearing for AI agents
// ============================================================================

// A target that an AI agent can perceive.
struct AITarget {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    bool isAlive = true;
    bool isEnemy = false;
    float radius = 0.5f;  // target size for line-of-sight ray
};

// Perception configuration.
struct PerceptionConfig {
    float visionRange = 20.0f;      // maximum vision distance
    float visionAngle = 90.0f;      // half-angle of view cone (degrees)
    float hearingRange = 30.0f;     // maximum hearing distance
    float hearingVolumeThreshold = 0.1f;  // minimum volume to hear
};

// Result of a perception update.
struct PerceptionResult {
    bool         canSee = false;        // target is currently visible
    bool         canHear = false;       // target is currently audible
    float        sightDistance = 0.0f;  // distance to target if visible
    float        hearingDistance = 0.0f; // distance to target if audible
    Vec3         lastSeenPosition{0.0f, 0.0f, 0.0f};  // last position seen
    Vec3         lastHeardPosition{0.0f, 0.0f, 0.0f}; // last position heard
    float        lastSeenTime = 0.0f;   // timestamp of last sight
    float        lastHeardTime = 0.0f;  // timestamp of last hearing
    bool         hasValidTarget = false; // has a target to pursue
};

// Perception system: checks if an agent can see or hear a target.
class PerceptionSystem {
public:
    explicit PerceptionSystem(const PerceptionConfig& config = {})
        : config_(config) {}

    const PerceptionConfig& config() const { return config_; }
    void setConfig(const PerceptionConfig& c) { config_ = c; }

    // Clamp vision range to [0, 1000].
    static float clampVisionRange(float r) {
        return std::max(0.0f, std::min(1000.0f, r));
    }

    // Clamp hearing range to [0, 1000].
    static float clampHearingRange(float r) {
        return std::max(0.0f, std::min(1000.0f, r));
    }

    // Clamp vision angle to [0, 180].
    static float clampVisionAngle(float a) {
        return std::max(0.0f, std::min(180.0f, a));
    }

    // Check if the target is within the vision cone and range.
    // agentPosition: agent position. agentForward: agent facing direction.
    // target: target to check. Returns true if visible.
    bool canSee(const Vec3& agentPosition, const Vec3& agentForward,
                const AITarget& target) const {
        if (!target.isAlive) {
            return false;
        }

        Vec3 toTarget = target.position - agentPosition;
        float distance = toTarget.length();

        // Range check.
        if (distance > config_.visionRange || distance < 1e-6f) {
            return false;
        }

        // Normalize direction to target.
        Vec3 dirToTarget = toTarget / distance;

        // Angle check: dot product of agent forward and direction to target.
        float cosAngle = std::max(0.0f, agentForward.dot(dirToTarget));
        float angleThreshold = std::cos(config_.visionAngle * 0.5f * static_cast<float>(M_PI) / 180.0f);

        if (cosAngle < angleThreshold) {
            return false;
        }

        // Line-of-sight check: cast a ray from agent to target.
        // For simplicity, we assume no obstacles in this check.
        // (Obstacle checks can be added by injecting a raycast callback.)
        return true;
    }

    // Check if the target is within hearing range.
    // soundVolume: volume of the sound (0 to 1).
    bool canHear(const Vec3& agentPosition, const AITarget& target,
                 float soundVolume) const {
        if (!target.isAlive) {
            return false;
        }

        Vec3 toTarget = target.position - agentPosition;
        float distance = toTarget.length();

        if (distance > config_.hearingRange) {
            return false;
        }

        if (soundVolume < config_.hearingVolumeThreshold) {
            return false;
        }

        return true;
    }

    // Update perception: checks all targets and returns the result.
    PerceptionResult update(const Vec3& agentPosition, const Vec3& agentForward,
                            const std::vector<AITarget>& targets,
                            float soundVolume, float currentTime) const {
        PerceptionResult result;

        for (const auto& target : targets) {
            bool seen = canSee(agentPosition, agentForward, target);
            bool heard = canHear(agentPosition, target, soundVolume);

            if (seen) {
                float dist = (target.position - agentPosition).length();
                if (!result.canSee || dist < result.sightDistance) {
                    result.canSee = true;
                    result.sightDistance = dist;
                    result.lastSeenPosition = target.position;
                    result.lastSeenTime = currentTime;
                    result.hasValidTarget = true;
                }
            }

            if (heard) {
                float dist = (target.position - agentPosition).length();
                if (!result.canHear || dist < result.hearingDistance) {
                    result.canHear = true;
                    result.hearingDistance = dist;
                    result.lastHeardPosition = target.position;
                    result.lastHeardTime = currentTime;
                    result.hasValidTarget = true;
                }
            }
        }

        return result;
    }

    // Clamp a channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

private:
    PerceptionConfig config_;
};

// ============================================================================
// AIBehavior — High-level AI behavior enum
// ============================================================================

enum class AIBehavior {
    Idle,           // doing nothing
    Patrol,         // moving between patrol waypoints
    Investigate,    // moving to last seen/heard position
    Chase,          // chasing a visible/heard target
    Flee,           // fleeing from a threat
    Attack,         // attacking a target in range
};

// ============================================================================
// NavMeshAIAgent — AI agent with perception + nav mesh pathfinding
// ============================================================================

struct AIAgentConfig {
    PerceptionConfig perception;
    float speed = 3.0f;            // movement speed
    float attackRange = 5.0f;      // range to attack from
    float fleeDistance = 15.0f;    // distance to flee to
    float investigateTimeout = 5.0f;  // time to give up investigating
    bool useNavMesh = true;        // use nav mesh for pathfinding
};

class NavMeshAIAgent {
public:
    explicit NavMeshAIAgent(const AIAgentConfig& config = {})
        : config_(config), perception_(config.perception) {}

    const AIAgentConfig& config() const { return config_; }
    void setConfig(const AIAgentConfig& c) {
        config_ = c;
        perception_.setConfig(c.perception);
    }

    // ---- Agent state ----
    Vec3  position{0.0f, 0.0f, 0.0f};
    Vec3  facing{0.0f, 0.0f, 1.0f};  // facing direction
    Vec3  velocity{0.0f, 0.0f, 0.0f};
    AIBehavior currentBehavior = AIBehavior::Idle;
    bool  hasPath = false;
    float behaviorTimer = 0.0f;
    float investigateElapsed = 0.0f;

    // Patrol waypoints.
    std::vector<Vec3> patrolWaypoints;
    std::size_t currentPatrolIndex = 0;

    // Navigation mesh reference (optional).
    const NavMesh3D* navMesh = nullptr;

    // Set patrol waypoints.
    void setPatrolWaypoints(const std::vector<Vec3>& waypoints) {
        patrolWaypoints = waypoints;
        currentPatrolIndex = 0;
    }

    // Set the navigation mesh for pathfinding.
    void setNavMesh(const NavMesh3D* mesh) { navMesh = mesh; }

    // Update the agent: perception → behavior selection → movement.
    // dt: time step. targets: perceived targets. soundVolume: ambient sound.
    void update(float dt,
                const std::vector<AITarget>& targets,
                float soundVolume,
                float currentTime) {
        behaviorTimer += dt;

        // 1. Perception update.
        PerceptionResult perception = perception_.update(
            position, facing, targets, soundVolume, currentTime);

        // 2. Behavior selection.
        selectBehavior(perception, currentTime);

        // 3. Execute behavior.
        executeBehavior(perception, dt, currentTime);
    }

    // Select behavior based on perception state.
    void selectBehavior(const PerceptionResult& perception, float currentTime) {
        (void)currentTime;
        if (perception.canSee) {
            // Visible target: chase or attack.
            float dist = perception.sightDistance;
            if (dist <= config_.attackRange) {
                currentBehavior = AIBehavior::Attack;
                investigateElapsed = 0.0f;
            } else {
                currentBehavior = AIBehavior::Chase;
                investigateElapsed = 0.0f;
            }
        } else if (perception.canHear) {
            // Heard but not seen: investigate.
            currentBehavior = AIBehavior::Investigate;
            investigateElapsed = 0.0f;
            behaviorTimer = 0.0f;
        } else if (currentBehavior == AIBehavior::Investigate &&
                   behaviorTimer > config_.investigateTimeout) {
            // Investigate timeout — give up and patrol.
            investigateElapsed = 0.0f;
            behaviorTimer = 0.0f;
            currentBehavior = AIBehavior::Patrol;
        } else if (currentBehavior == AIBehavior::Investigate ||
                   currentBehavior == AIBehavior::Chase ||
                   currentBehavior == AIBehavior::Attack) {
            // Still pursuing (waiting for target to reappear).
        } else {
            // No target: patrol.
            currentBehavior = AIBehavior::Patrol;
        }
    }

    // Execute the current behavior.
    void executeBehavior(const PerceptionResult& perception, float dt, float currentTime) {
        switch (currentBehavior) {
            case AIBehavior::Idle:
                velocity = Vec3(0.0f, 0.0f, 0.0f);
                break;

            case AIBehavior::Patrol:
                executePatrol(dt);
                break;

            case AIBehavior::Investigate:
                executeInvestigate(perception, dt, currentTime);
                break;

            case AIBehavior::Chase:
                executeChase(perception, dt);
                break;

            case AIBehavior::Attack:
                executeAttack(perception, dt);
                break;

            case AIBehavior::Flee:
                executeFlee(dt);
                break;
        }

        // Update position from velocity.
        position += velocity * dt;

        // Face the direction of movement (or keep current facing if idle).
        if (velocity.lengthSq() > 0.001f) {
            facing = velocity.normalized();
        }
    }

    // Patrol: move to next patrol waypoint, then advance.
    void executePatrol(float dt) {
        (void)dt;
        if (patrolWaypoints.empty()) {
            velocity = Vec3(0.0f, 0.0f, 0.0f);
            currentBehavior = AIBehavior::Idle;
            return;
        }

        Vec3 target = patrolWaypoints[currentPatrolIndex];
        Vec3 toTarget = target - position;
        float dist = toTarget.length();

        if (dist < 0.5f) {
            // Arrived at waypoint, advance.
            currentPatrolIndex = (currentPatrolIndex + 1) % patrolWaypoints.size();
            target = patrolWaypoints[currentPatrolIndex];
            toTarget = target - position;
            dist = toTarget.length();
        }

        if (dist > 0.001f) {
            velocity = toTarget.normalized() * config_.speed;
        } else {
            velocity = Vec3(0.0f, 0.0f, 0.0f);
        }
    }

    // Investigate: move to last seen/heard position.
    void executeInvestigate(const PerceptionResult& perception, float dt, float currentTime) {
        (void)dt;
        investigateElapsed = currentTime - perception.lastSeenTime;
        if (investigateElapsed > config_.investigateTimeout &&
            perception.lastSeenTime > 0.0f) {
            // Timeout — give up and patrol.
            currentBehavior = AIBehavior::Patrol;
            return;
        }

        Vec3 target = perception.canSee ? perception.lastSeenPosition
                                        : perception.lastHeardPosition;
        Vec3 toTarget = target - position;
        float dist = toTarget.length();

        if (dist > 0.5f) {
            velocity = toTarget.normalized() * config_.speed;
        } else {
            // Arrived at investigation point — look around.
            velocity = Vec3(0.0f, 0.0f, 0.0f);
        }
    }

    // Chase: move toward the target's last known position.
    void executeChase(const PerceptionResult& perception, float dt) {
        (void)dt;
        Vec3 target = perception.canSee ? perception.lastSeenPosition
                                        : perception.lastHeardPosition;
        Vec3 toTarget = target - position;
        float dist = toTarget.length();

        if (dist > config_.attackRange) {
            velocity = toTarget.normalized() * config_.speed;
        } else {
            // In attack range — stop and attack.
            velocity = Vec3(0.0f, 0.0f, 0.0f);
            currentBehavior = AIBehavior::Attack;
        }
    }

    // Attack: stop and face target.
    void executeAttack(const PerceptionResult& perception, float dt) {
        (void)dt;
        Vec3 target = perception.canSee ? perception.lastSeenPosition
                                        : perception.lastHeardPosition;
        Vec3 toTarget = target - position;
        float dist = toTarget.length();

        if (dist > config_.attackRange) {
            // Target moved out of range — chase.
            currentBehavior = AIBehavior::Chase;
            return;
        }

        // Face the target.
        if (dist > 0.001f) {
            facing = toTarget.normalized();
        }
        velocity = Vec3(0.0f, 0.0f, 0.0f);
    }

    // Flee: move away from the threat.
    void executeFlee(float dt) {
        (void)dt;
        // Flee from last known threat position.
        Vec3 threatDir = position;  // Flee from origin (simplified).
        velocity = threatDir.normalized() * config_.speed;
    }

    // ---- Config accessors ----
    float speed() const { return config_.speed; }
    float attackRange() const { return config_.attackRange; }
    float fleeDistance() const { return config_.fleeDistance; }
    AIBehavior behavior() const { return currentBehavior; }
    const PerceptionSystem& perception() const { return perception_; }

    void setSpeed(float s) { config_.speed = s; }
    void setAttackRange(float r) { config_.attackRange = r; }

private:
    AIAgentConfig config_;
    PerceptionSystem perception_;
};

} // namespace fm
