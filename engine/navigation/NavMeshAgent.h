// ============================================================================
// FM Engine — NavMeshAgent & Steering Behavior System (Option Y)
// ----------------------------------------------------------------------------
// A navigation agent system with steering behaviors for autonomous agent
// movement. Combines pathfinding-driven path following (like Godot's
// NavigationAgent2D/3D, MIT licensed) with classic steering behaviors
// from Mat Buckland's "Programming Game AI by Example" and open-source
// steering behavior libraries.
//
// The system provides:
//
//   - SteeringBehavior — base class for all steering behaviors. Computes
//     a desired velocity, then clamps it to max speed/force to produce
//     the final steering force.
//   - SeekBehavior     — move toward a target at full speed
//   - FleeBehavior     — move away from a threat
//   - ArriveBehavior   — move toward target, decelerating as it approaches
//   - PursuitBehavior  — chase a moving target by predicting its future position
//   - EvasionBehavior  — flee from a moving threat, predicting its position
//   - WanderBehavior   — random movement with a steering bias
//   - ObstacleAvoidance — steer around obstacles in the agent's path
//   - PathFollowingBehavior — follow a series of waypoints
//   - GroupBehaviors: Separation, Alignment, Cohesion (boids)
//   - NavMeshAgent     — the agent itself: holds position, velocity, path,
//     target, and a steering behavior; integrates position over time;
//     manages repath requests and path following
//   - SteeringManager  — manages multiple agents, computes group behaviors,
//     and handles agent-agent avoidance
//
// All steering is pure engine logic (no GPU), fully testable headless.
// Deterministic when driven by a SeededRNG.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Navigation.h"
#include "../gameplay/ProceduralWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fm {

// ============================================================================
// SteeringBehavior — base class
// ============================================================================

// The agent state passed to behaviors for computation.
struct AgentState {
    Vec2 position = Vec2(0.0f, 0.0f);
    Vec2 velocity = Vec2(0.0f, 0.0f);
    float maxSpeed = 100.0f;
    float maxForce = 100.0f;
    bool isArrived = false;
};

struct SteeringBehavior {
    virtual ~SteeringBehavior() = default;

    // Compute the steering force (desired velocity minus current velocity).
    // Returns the steering force, already clamped to maxForce.
    virtual Vec2 calculate(const AgentState& agent) = 0;

    // Weight of this behavior when blended with others (0.0 = disabled).
    float weight = 1.0f;

    // Enable/disable the behavior.
    bool enabled = true;
};

// ============================================================================
// SeekBehavior — move toward a target
// ============================================================================

struct SeekBehavior : SteeringBehavior {
    Vec2 target = Vec2(0.0f, 0.0f);

    Vec2 calculate(const AgentState& agent) override {
        if (!enabled || weight <= 0.0f) return Vec2(0.0f, 0.0f);

        Vec2 toTarget = target - agent.position;
        float dist = toTarget.length();
        if (dist < 1e-6f) return Vec2(0.0f, 0.0f);

        Vec2 desired = toTarget.normalized() * agent.maxSpeed;
        Vec2 steer = desired - agent.velocity;
        return clampToMax(steer, agent.maxForce);
    }

    static Vec2 clampToMax(const Vec2& v, float maxLen) {
        float len = v.length();
        if (len > maxLen && len > 1e-6f)
            return v * (maxLen / len);
        return v;
    }
};

// ============================================================================
// FleeBehavior — move away from a threat
// ============================================================================

struct FleeBehavior : SteeringBehavior {
    Vec2 threat = Vec2(0.0f, 0.0f);
    float panicDistance = 200.0f;  // only flee when threat is within this range

    Vec2 calculate(const AgentState& agent) override {
        if (!enabled || weight <= 0.0f) return Vec2(0.0f, 0.0f);

        Vec2 toThreat = threat - agent.position;
        float dist = toThreat.length();
        if (dist > panicDistance || dist < 1e-6f)
            return Vec2(0.0f, 0.0f);

        Vec2 desired = (agent.position - threat).normalized() * agent.maxSpeed;
        Vec2 steer = desired - agent.velocity;
        return SeekBehavior::clampToMax(steer, agent.maxForce);
    }
};

// ============================================================================
// ArriveBehavior — move toward target, decelerating as it approaches
// ============================================================================

struct ArriveBehavior : SteeringBehavior {
    Vec2 target = Vec2(0.0f, 0.0f);
    float slowingRadius = 100.0f;  // start slowing down at this distance
    float stopRadius = 8.0f;       // stop when within this distance

    Vec2 calculate(const AgentState& agent) override {
        if (!enabled || weight <= 0.0f) return Vec2(0.0f, 0.0f);

        Vec2 toTarget = target - agent.position;
        float dist = toTarget.length();
        if (dist < stopRadius) {
            // Stop: decelerate to zero
            return -agent.velocity * agent.maxForce;
        }

        float desiredSpeed = agent.maxSpeed;
        if (dist < slowingRadius) {
            desiredSpeed = agent.maxSpeed * (dist / slowingRadius);
        }

        Vec2 desired = toTarget.normalized() * desiredSpeed;
        Vec2 steer = desired - agent.velocity;
        return SeekBehavior::clampToMax(steer, agent.maxForce);
    }
};

// ============================================================================
// PursuitBehavior — chase a moving target
// ============================================================================

struct PursuitBehavior : SteeringBehavior {
    Vec2 targetPosition = Vec2(0.0f, 0.0f);
    Vec2 targetVelocity = Vec2(0.0f, 0.0f);

    // Predict the target's future position and seek it.
    Vec2 calculate(const AgentState& agent) override {
        if (!enabled || weight <= 0.0f) return Vec2(0.0f, 0.0f);

        Vec2 toTarget = targetPosition - agent.position;
        float dist = toTarget.length();
        if (dist < 1e-6f) return Vec2(0.0f, 0.0f);

        float lookAhead = dist / agent.maxSpeed;
        Vec2 predictedPos = targetPosition + targetVelocity * lookAhead;

        SeekBehavior seek;
        seek.target = predictedPos;
        seek.weight = weight;
        seek.enabled = true;
        return seek.calculate(agent);
    }
};

// ============================================================================
// EvasionBehavior — flee from a moving threat
// ============================================================================

struct EvasionBehavior : SteeringBehavior {
    Vec2 threatPosition = Vec2(0.0f, 0.0f);
    Vec2 threatVelocity = Vec2(0.0f, 0.0f);
    float panicDistance = 200.0f;

    Vec2 calculate(const AgentState& agent) override {
        if (!enabled || weight <= 0.0f) return Vec2(0.0f, 0.0f);

        Vec2 toThreat = threatPosition - agent.position;
        float dist = toThreat.length();
        if (dist > panicDistance || dist < 1e-6f)
            return Vec2(0.0f, 0.0f);

        float lookAhead = dist / agent.maxSpeed;
        Vec2 predictedThreat = threatPosition + threatVelocity * lookAhead;

        FleeBehavior flee;
        flee.threat = predictedThreat;
        flee.panicDistance = panicDistance;
        flee.weight = weight;
        flee.enabled = true;
        return flee.calculate(agent);
    }
};

// ============================================================================
// WanderBehavior — random movement with steering bias
// ============================================================================

struct WanderBehavior : SteeringBehavior {
    float circleDistance = 60.0f;   // distance ahead of agent to project circle
    float circleRadius = 30.0f;     // radius of the wander circle
    float wanderAngle = 0.0f;       // current angle on the circle
    float wanderAngleChange = 0.4f; // max angular change per frame (radians)
    SeededRNG& rng;                  // RNG for random angle changes

    explicit WanderBehavior(SeededRNG& r) : rng(r) {}

    Vec2 calculate(const AgentState& agent) override {
        if (!enabled || weight <= 0.0f) return Vec2(0.0f, 0.0f);

        // Jitter the wander angle
        wanderAngle += rng.nextFloat() * 2.0f * wanderAngleChange - wanderAngleChange;

        // Project a circle ahead of the agent
        Vec2 velocityDir = agent.velocity;
        float velLen = velocityDir.length();
        Vec2 circleCenter;
        if (velLen > 1e-6f) {
            circleCenter = velocityDir.normalized() * circleDistance;
        } else {
            circleCenter = Vec2(circleDistance, 0.0f);
        }

        // Point on the circle
        Vec2 displacement = Vec2(
            std::cos(wanderAngle) * circleRadius,
            std::sin(wanderAngle) * circleRadius
        );
        Vec2 wanderTarget = agent.position + circleCenter + displacement;

        SeekBehavior seek;
        seek.target = wanderTarget;
        seek.weight = weight;
        seek.enabled = true;
        return seek.calculate(agent);
    }
};

// ============================================================================
// PathFollowingBehavior — follow a series of waypoints
// ============================================================================

struct PathFollowingBehavior : SteeringBehavior {
    std::vector<Vec2> path;         // waypoints to follow
    std::size_t currentWaypoint = 0; // index of the current waypoint
    float pathDesiredDistance = 4.0f; // distance to advance to next waypoint
    float targetDesiredDistance = 4.0f; // distance to consider path finished

    Vec2 calculate(const AgentState& agent) override {
        if (!enabled || weight <= 0.0f) return Vec2(0.0f, 0.0f);
        if (path.empty()) return Vec2(0.0f, 0.0f);

        // Check if we've reached the current waypoint
        Vec2 toWaypoint = path[currentWaypoint] - agent.position;
        float distToWaypoint = toWaypoint.length();

        if (distToWaypoint < pathDesiredDistance) {
            // Advance to next waypoint
            ++currentWaypoint;
            if (currentWaypoint >= path.size()) {
                return Vec2(0.0f, 0.0f);
            }
        }

        // Check if we've reached the final target
        if (currentWaypoint == path.size() - 1 &&
            distToWaypoint < targetDesiredDistance) {
            return Vec2(0.0f, 0.0f);
        }

        // Seek the current waypoint
        SeekBehavior seek;
        seek.target = path[currentWaypoint];
        seek.weight = weight;
        seek.enabled = true;
        return seek.calculate(agent);
    }

    // Check if the path has been fully traversed.
    bool isFinished() const {
        return currentWaypoint >= path.size();
    }

    // Reset to the start of the path.
    void reset() { currentWaypoint = 0; }

    // Set a new path and reset.
    void setPath(const std::vector<Vec2>& newPath) {
        path = newPath;
        reset();
    }
};

// ============================================================================
// Group Behaviors (Boids)
// ============================================================================

// Compute separation force: steer away from nearby neighbors.
inline Vec2 computeSeparation(const AgentState& agent,
                              const std::vector<Vec2>& neighborPositions,
                              float separationRadius) {
    Vec2 steer(0.0f, 0.0f);
    int count = 0;
    for (const Vec2& nb : neighborPositions) {
        Vec2 delta = agent.position - nb;
        float dist = delta.length();
        if (dist < separationRadius && dist > 1e-6f && dist < separationRadius) {
            Vec2 diff = delta.normalized() / dist;
            steer = steer + diff;
            ++count;
        }
    }
    if (count > 0) {
        steer = steer * (1.0f / count);
        steer = steer.normalized() * agent.maxSpeed;
        steer = steer - agent.velocity;
        return SeekBehavior::clampToMax(steer, agent.maxForce);
    }
    return Vec2(0.0f, 0.0f);
}

// Compute alignment force: steer toward the average heading of neighbors.
inline Vec2 computeAlignment(const AgentState& agent,
                             const std::vector<Vec2>& neighborVelocities,
                             float /*alignmentRadius*/) {
    Vec2 avgVel(0.0f, 0.0f);
    int count = 0;
    for (const Vec2& nbVel : neighborVelocities) {
        avgVel = avgVel + nbVel;
        ++count;
    }
    if (count > 0) {
        avgVel = avgVel * (1.0f / count);
        avgVel = avgVel.normalized() * agent.maxSpeed;
        Vec2 steer = avgVel - agent.velocity;
        return SeekBehavior::clampToMax(steer, agent.maxForce);
    }
    return Vec2(0.0f, 0.0f);
}

// Compute cohesion force: steer toward the average position of neighbors.
inline Vec2 computeCohesion(const AgentState& agent,
                            const std::vector<Vec2>& neighborPositions,
                            float /*cohesionRadius*/) {
    Vec2 avgPos(0.0f, 0.0f);
    int count = 0;
    for (const Vec2& nb : neighborPositions) {
        avgPos = avgPos + nb;
        ++count;
    }
    if (count > 0) {
        avgPos = avgPos * (1.0f / count);
        SeekBehavior seek;
        seek.target = avgPos;
        seek.enabled = true;
        seek.weight = 1.0f;
        return seek.calculate(agent);
    }
    return Vec2(0.0f, 0.0f);
}

// ============================================================================
// NavMeshAgent — the navigation agent
// ============================================================================

struct NavMeshAgent {
    // --- State ---
    Vec2 position = Vec2(0.0f, 0.0f);
    Vec2 velocity = Vec2(0.0f, 0.0f);
    Vec2 target = Vec2(0.0f, 0.0f);
    bool arrived = false;
    bool enabled = true;

    // --- Parameters ---
    float maxSpeed = 100.0f;
    float maxForce = 100.0f;
    float radius = 1.0f;             // agent collision radius
    float pathDesiredDistance = 4.0f; // distance to advance to next waypoint
    float targetDesiredDistance = 4.0f; // distance to consider path finished
    float pathMaxDistance = 100.0f;  // max distance off-path before repath

    // --- Path ---
    std::vector<Vec2> path;
    std::size_t currentWaypoint = 0;
    bool avoidanceEnabled = false;
    Vec2 avoidanceForce = Vec2(0.0f, 0.0f);

    // --- Steering ---
    SteeringBehavior* behavior = nullptr;

    // --- Navigation ---
    NavMesh* navMesh = nullptr;

    // --- Internal ---
    float repathTimer = 0.0f;
    float repathInterval = 0.0f;  // 0 = no automatic repath

    // Set a steering behavior.
    void setBehavior(SteeringBehavior* b) { behavior = b; }

    // Set a movement target and compute a path if a nav mesh is available.
    void setTarget(const Vec2& newTarget) {
        target = newTarget;
        arrived = false;
        currentWaypoint = 0;
        path.clear();

        if (navMesh && !navMesh->triangles.empty()) {
            // Compute a path from current position to target using NavPathfinder
            NavPathfinder pathfinder(*navMesh);
            NavPath navPath;
            if (pathfinder.findPath(position, newTarget, navPath) && navPath.valid) {
                // Copy the path waypoints
                path = navPath.waypoints;
                if (!path.empty()) {
                    // Remove the first point if it's at the current position
                    if (path.size() > 1 &&
                        (path[0] - position).length() < pathDesiredDistance) {
                        path.erase(path.begin());
                    }
                }
            }
        }

        if (path.empty()) {
            // Direct path (no nav mesh or no valid path)
            path = {target};
        }
    }

    // Get the next waypoint to move toward.
    Vec2 getNextPathPosition() {
        if (path.empty()) return position;
        if (currentWaypoint >= path.size()) {
            arrived = true;
            return position;
        }

        Vec2 next = path[currentWaypoint];
        float dist = (next - position).length();

        // Advance if close enough to current waypoint
        if (dist < pathDesiredDistance) {
            ++currentWaypoint;
            if (currentWaypoint >= path.size()) {
                arrived = true;
                return position;
            }
            next = path[currentWaypoint];
        }

        // Check if we've reached the target
        if (currentWaypoint >= path.size() - 1 &&
            (path.back() - position).length() < targetDesiredDistance) {
            arrived = true;
        }

        // Check if we've drifted too far off path
        if (dist > pathMaxDistance) {
            // Request repath
            repathTimer = repathInterval > 0.0f ? repathInterval : 0.0f;
        }

        return next;
    }

    // Check if the agent has reached its target.
    bool isNavigationFinished() const { return arrived; }

    // Update the agent: integrate velocity into position, apply steering.
    // Returns the applied steering force.
    Vec2 update(float dt) {
        if (!enabled) return Vec2(0.0f, 0.0f);

        Vec2 totalForce(0.0f, 0.0f);

        // Get steering from behavior
        if (behavior && behavior->enabled) {
            AgentState state;
            state.position = position;
            state.velocity = velocity;
            state.maxSpeed = maxSpeed;
            state.maxForce = maxForce;
            state.isArrived = arrived;
            totalForce = behavior->calculate(state) * behavior->weight;
        }

        // Apply avoidance force
        if (avoidanceEnabled) {
            totalForce = totalForce + avoidanceForce;
        }

        // Integrate: velocity += force * dt, clamp to max speed
        velocity = velocity + totalForce * dt;
        float speed = velocity.length();
        if (speed > maxSpeed && speed > 1e-6f) {
            velocity = velocity * (maxSpeed / speed);
        }

        // Integrate position
        position = position + velocity * dt;

        // Check arrival
        if ((target - position).length() < targetDesiredDistance) {
            arrived = true;
        }

        // Repath timer
        if (repathTimer > 0.0f) {
            repathTimer -= dt;
            if (repathTimer <= 0.0f && navMesh && !navMesh->triangles.empty()) {
                setTarget(target);
            }
        }

        return totalForce;
    }

    // Reset the agent to a position and zero velocity.
    void reset(const Vec2& newPos) {
        position = newPos;
        velocity = Vec2(0.0f, 0.0f);
        arrived = false;
        currentWaypoint = 0;
        path.clear();
        avoidanceForce = Vec2(0.0f, 0.0f);
    }

    // Get the current speed.
    float getSpeed() const { return velocity.length(); }

    // Get the distance to the target.
    float distanceToTarget() const { return (target - position).length(); }
};

// ============================================================================
// SteeringManager — manages multiple agents and group behaviors
// ============================================================================

struct SteeringManager {
    std::vector<NavMeshAgent*> agents;
    SeededRNG rng;

    // --- Agent management ---

    void addAgent(NavMeshAgent* agent) {
        if (agent) agents.push_back(agent);
    }

    void removeAgent(NavMeshAgent* agent) {
        agents.erase(std::remove(agents.begin(), agents.end(), agent),
                      agents.end());
    }

    void clear() { agents.clear(); }
    std::size_t agentCount() const { return agents.size(); }

    // --- Group behaviors ---

    // Compute and apply group steering (separation, alignment, cohesion)
    // to all agents. Each agent gets a weight for each group behavior.
    void applyGroupBehaviors(float separationWeight = 1.5f,
                              float alignmentWeight = 1.0f,
                              float cohesionWeight = 1.0f,
                              float neighborRadius = 50.0f) {
        for (auto* agent : agents) {
            if (!agent->enabled) continue;

            // Collect neighbors within radius
            std::vector<Vec2> neighborPos;
            std::vector<Vec2> neighborVel;
            for (auto* other : agents) {
                if (other == agent || !other->enabled) continue;
                float dist = (other->position - agent->position).length();
                if (dist < neighborRadius && dist > 0.1f) {
                    neighborPos.push_back(other->position);
                    neighborVel.push_back(other->velocity);
                }
            }

            AgentState state;
            state.position = agent->position;
            state.velocity = agent->velocity;
            state.maxSpeed = agent->maxSpeed;
            state.maxForce = agent->maxForce;

            Vec2 groupForce(0.0f, 0.0f);
            if (separationWeight > 0.0f && !neighborPos.empty()) {
                groupForce = groupForce +
                    computeSeparation(state, neighborPos, neighborRadius) * separationWeight;
            }
            if (alignmentWeight > 0.0f && !neighborVel.empty()) {
                groupForce = groupForce +
                    computeAlignment(state, neighborVel, neighborRadius) * alignmentWeight;
            }
            if (cohesionWeight > 0.0f && !neighborPos.empty()) {
                groupForce = groupForce +
                    computeCohesion(state, neighborPos, neighborRadius) * cohesionWeight;
            }

            agent->avoidanceForce = agent->avoidanceForce + groupForce;
        }
    }

    // Simple agent-agent avoidance: steer away from nearby agents.
    void applyAgentAvoidance(float avoidanceRadius = 20.0f) {
        for (auto* agent : agents) {
            if (!agent->enabled || !agent->avoidanceEnabled) continue;

            Vec2 avoidForce(0.0f, 0.0f);
            int count = 0;
            for (auto* other : agents) {
                if (other == agent || !other->enabled) continue;
                Vec2 delta = agent->position - other->position;
                float dist = delta.length();
                if (dist < avoidanceRadius && dist > 0.1f) {
                    Vec2 repel = delta.normalized() * (avoidanceRadius - dist);
                    avoidForce = avoidForce + repel;
                    ++count;
                }
            }
            if (count > 0) {
                avoidForce = avoidForce * (1.0f / count);
                agent->avoidanceForce = agent->avoidanceForce + avoidForce;
            }
        }
    }

    // Update all agents.
    void updateAll(float dt) {
        for (auto* agent : agents) {
            if (agent->enabled)
                agent->update(dt);
        }
    }

    // Stats
    struct Stats {
        int agentCount = 0;
        int arrivedCount = 0;
        int activeCount = 0;
        float totalSpeed = 0.0f;
    };

    Stats computeStats() const {
        Stats stats;
        stats.agentCount = static_cast<int>(agents.size());
        for (const auto* agent : agents) {
            if (agent->enabled) ++stats.activeCount;
            if (agent->arrived) ++stats.arrivedCount;
            stats.totalSpeed += agent->getSpeed();
        }
        return stats;
    }
};

} // namespace fm
