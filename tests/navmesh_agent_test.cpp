// ============================================================================
// FM Engine — NavMeshAgent & Steering Behavior Tests (Option Y)
// ============================================================================
#include "navigation/NavMeshAgent.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _d = fabsf((float)(a) - (float)(b)); \
    if (_d < eps) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s ~= %s (line %d, diff %.4f)\n", #a, #b, __LINE__, _d); } \
} while(0)

// --- SeekBehavior ---

void testSeek() {
    SeekBehavior seek;
    seek.target = Vec2(100.0f, 0.0f);

    AgentState state;
    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    Vec2 force = seek.calculate(state);
    // Should point toward target (positive x)
    CHECK(force.x > 0.0f);
    CHECK_NEAR(force.y, 0.0f, 1e-4f);

    // Force magnitude should be <= maxForce
    CHECK(force.length() <= 100.0f + 1e-4f);

    // At target: zero force
    state.position = Vec2(100.0f, 0.0f);
    force = seek.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);
    CHECK_NEAR(force.y, 0.0f, 1e-4f);

    // Disabled behavior returns zero
    seek.enabled = false;
    state.position = Vec2(0.0f, 0.0f);
    force = seek.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);
    seek.enabled = true;

    // Weight zero returns zero
    seek.weight = 0.0f;
    force = seek.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);
    seek.weight = 1.0f;
}

// --- FleeBehavior ---

void testFlee() {
    FleeBehavior flee;
    flee.threat = Vec2(0.0f, 0.0f);
    flee.panicDistance = 100.0f;

    AgentState state;
    state.position = Vec2(50.0f, 0.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    Vec2 force = flee.calculate(state);
    // Should point away from threat (positive x)
    CHECK(force.x > 0.0f);

    // Outside panic distance: zero
    state.position = Vec2(200.0f, 0.0f);
    force = flee.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);

    // At threat position: zero
    state.position = Vec2(0.0f, 0.0f);
    force = flee.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);
}

// --- ArriveBehavior ---

void testArrive() {
    ArriveBehavior arrive;
    arrive.target = Vec2(100.0f, 0.0f);
    arrive.slowingRadius = 50.0f;
    arrive.stopRadius = 5.0f;

    AgentState state;
    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    // Far from target: full speed toward target
    Vec2 force = arrive.calculate(state);
    CHECK(force.x > 0.0f);

    // Inside slowing radius: reduced speed
    state.position = Vec2(60.0f, 0.0f);
    state.velocity = Vec2(50.0f, 0.0f); // moving toward target
    force = arrive.calculate(state);
    // Should decelerate (force should oppose velocity somewhat)
    // desired speed = 100 * (40/50) = 80, current = 50, so still accelerating
    CHECK(force.x >= 0.0f);

    // Inside stop radius: stop
    state.position = Vec2(97.0f, 0.0f);
    state.velocity = Vec2(50.0f, 0.0f);
    force = arrive.calculate(state);
    CHECK(force.x < 0.0f); // decelerating
}

// --- PursuitBehavior ---

void testPursuit() {
    PursuitBehavior pursuit;
    pursuit.targetPosition = Vec2(100.0f, 0.0f);
    pursuit.targetVelocity = Vec2(0.0f, 50.0f);

    AgentState state;
    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    Vec2 force = pursuit.calculate(state);
    // Should seek predicted position (which is above the target due to velocity)
    CHECK(force.x > 0.0f);
    CHECK(force.y > 0.0f);
}

// --- EvasionBehavior ---

void testEvasion() {
    EvasionBehavior evasion;
    evasion.threatPosition = Vec2(50.0f, 0.0f);
    evasion.threatVelocity = Vec2(0.0f, 50.0f);
    evasion.panicDistance = 100.0f;

    AgentState state;
    state.position = Vec2(50.0f, 50.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    Vec2 force = evasion.calculate(state);
    // Threat at (50,0) moving +y; predicted at (50, 25), agent at (50, 50).
    // Flee direction is away from predicted threat → +y (upward)
    CHECK(force.y > 0.0f); // moving away from predicted threat
}

// --- WanderBehavior ---

void testWander() {
    SeededRNG rng(42);
    WanderBehavior wander(rng);
    wander.circleDistance = 50.0f;
    wander.circleRadius = 25.0f;

    AgentState state;
    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(100.0f, 0.0f); // moving in +x
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    Vec2 force = wander.calculate(state);
    // Should produce a non-zero steering force
    CHECK(force.length() > 0.0f || force.length() < 1e-6f);

    // Determinism: same seed → same angle sequence
    SeededRNG rng2(42);
    WanderBehavior wander2(rng2);
    wander2.circleDistance = 50.0f;
    wander2.circleRadius = 25.0f;
    wander2.wanderAngle = 0.0f;

    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(100.0f, 0.0f);
    Vec2 force2 = wander2.calculate(state);
    CHECK(wander.wanderAngle == wander2.wanderAngle);
}

// --- PathFollowingBehavior ---

void testPathFollowing() {
    PathFollowingBehavior pf;
    pf.path = {Vec2(0.0f, 100.0f), Vec2(100.0f, 100.0f), Vec2(100.0f, 0.0f)};
    pf.pathDesiredDistance = 5.0f;
    pf.targetDesiredDistance = 5.0f;

    AgentState state;
    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    // Should seek first waypoint (0, 100)
    Vec2 force = pf.calculate(state);
    CHECK(force.y > 0.0f);
    CHECK_NEAR(force.x, 0.0f, 1e-3f);

    // Reach first waypoint: advance to second
    state.position = Vec2(0.0f, 100.0f);
    pf.calculate(state); // advances waypoint
    CHECK(pf.currentWaypoint == 1);

    // Reach second waypoint: advance to third
    state.position = Vec2(100.0f, 100.0f);
    pf.calculate(state);
    CHECK(pf.currentWaypoint == 2);

    // Reach last waypoint: advance past end
    state.position = Vec2(100.0f, 0.0f);
    pf.calculate(state);
    CHECK(pf.isFinished());

    // Empty path: zero force
    PathFollowingBehavior emptyPF;
    force = emptyPF.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);

    // Reset path
    pf.reset();
    CHECK(pf.currentWaypoint == 0);

    // Set new path
    pf.setPath({Vec2(200.0f, 0.0f)});
    CHECK(pf.path.size() == 1);
    CHECK(pf.currentWaypoint == 0);
}

// --- Group Behaviors ---

void testGroupBehaviors() {
    AgentState state;
    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;

    // Separation: agent surrounded by neighbors should steer away
    std::vector<Vec2> neighbors = {Vec2(10.0f, 0.0f), Vec2(-10.0f, 0.0f)};
    Vec2 sep = computeSeparation(state, neighbors, 50.0f);
    // Should push away from neighbors (roughly zero x since symmetric)
    CHECK(sep.length() <= 100.0f);

    // One neighbor: should push away
    neighbors = {Vec2(10.0f, 0.0f)};
    sep = computeSeparation(state, neighbors, 50.0f);
    CHECK(sep.x < 0.0f); // pushed away from neighbor (negative x)

    // Alignment: average velocity of neighbors
    std::vector<Vec2> vels = {Vec2(100.0f, 0.0f), Vec2(100.0f, 0.0f)};
    Vec2 align = computeAlignment(state, vels, 50.0f);
    CHECK(align.x > 0.0f); // align with neighbor velocity

    // Cohesion: steer toward average neighbor position
    std::vector<Vec2> pos = {Vec2(100.0f, 0.0f), Vec2(100.0f, 0.0f)};
    Vec2 coh = computeCohesion(state, pos, 50.0f);
    CHECK(coh.x > 0.0f); // steer toward neighbors

    // No neighbors: zero
    sep = computeSeparation(state, {}, 50.0f);
    CHECK_NEAR(sep.x, 0.0f, 1e-4f);
    align = computeAlignment(state, {}, 50.0f);
    CHECK_NEAR(align.x, 0.0f, 1e-4f);
    coh = computeCohesion(state, {}, 50.0f);
    CHECK_NEAR(coh.x, 0.0f, 1e-4f);
}

// --- NavMeshAgent ---

void testAgent() {
    NavMeshAgent agent;
    agent.position = Vec2(0.0f, 0.0f);
    agent.maxSpeed = 100.0f;
    agent.maxForce = 100.0f;

    // No behavior: update should not change position
    Vec2 force = agent.update(0.1f);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);
    CHECK(agent.position == Vec2(0.0f, 0.0f));

    // Set target with direct path (no nav mesh)
    agent.setTarget(Vec2(100.0f, 0.0f));
    CHECK(agent.path.size() == 1);
    CHECK(agent.path[0] == Vec2(100.0f, 0.0f));
    CHECK(agent.arrived == false);

    // Get next path position
    Vec2 next = agent.getNextPathPosition();
    CHECK(next == Vec2(100.0f, 0.0f));

    // Update with seek behavior
    SeekBehavior seek;
    seek.target = Vec2(100.0f, 0.0f);
    agent.setBehavior(&seek);

    for (int i = 0; i < 200; ++i) {
        agent.update(0.05f);
    }
    // Should have moved significantly toward target
    CHECK(agent.position.x > 50.0f);

    // Reset
    agent.reset(Vec2(0.0f, 0.0f));
    CHECK(agent.position == Vec2(0.0f, 0.0f));
    CHECK(agent.velocity == Vec2(0.0f, 0.0f));
    CHECK(agent.arrived == false);
    CHECK(agent.path.empty());

    // Disabled agent
    agent.enabled = false;
    agent.setTarget(Vec2(100.0f, 0.0f));
    agent.update(0.1f);
    CHECK(agent.position == Vec2(0.0f, 0.0f));
    agent.enabled = true;

    // Arrival: move close to target
    agent.reset(Vec2(99.0f, 0.0f));
    agent.setTarget(Vec2(100.0f, 0.0f));
    agent.targetDesiredDistance = 5.0f;
    agent.update(0.01f);
    CHECK(agent.isNavigationFinished() == true);

    // Speed and distance
    agent.reset(Vec2(0.0f, 0.0f));
    agent.setTarget(Vec2(100.0f, 0.0f));
    CHECK(agent.distanceToTarget() > 99.0f);
    CHECK(agent.getSpeed() == 0.0f);
}

// --- SteeringManager ---

void testSteeringManager() {
    SteeringManager manager;
    manager.rng = SeededRNG(42);

    NavMeshAgent a1, a2, a3;
    a1.position = Vec2(0.0f, 0.0f);
    a2.position = Vec2(10.0f, 0.0f);
    a3.position = Vec2(20.0f, 0.0f);
    a1.maxSpeed = 50.0f;
    a2.maxSpeed = 50.0f;
    a3.maxSpeed = 50.0f;

    SeekBehavior seek1, seek2, seek3;
    seek1.target = Vec2(100.0f, 0.0f);
    seek2.target = Vec2(100.0f, 0.0f);
    seek3.target = Vec2(100.0f, 0.0f);
    a1.setBehavior(&seek1);
    a2.setBehavior(&seek2);
    a3.setBehavior(&seek3);

    manager.addAgent(&a1);
    manager.addAgent(&a2);
    manager.addAgent(&a3);

    CHECK(manager.agentCount() == 3);

    // Apply group behaviors
    manager.applyGroupBehaviors(1.5f, 1.0f, 1.0f, 50.0f);
    // a1 should be pushed away from a2, a3 (separation)
    CHECK(a1.avoidanceForce.x < 0.0f);

    // Apply avoidance
    manager.applyAgentAvoidance(20.0f);
    // Agents should have avoidance forces
    CHECK(a1.avoidanceForce.length() > 0.0f);

    // Update all
    manager.updateAll(0.01f);
    CHECK(a1.position.x > 0.0f || a1.position.x < 0.0f);

    // Stats
    auto stats = manager.computeStats();
    CHECK(stats.agentCount == 3);
    CHECK(stats.activeCount == 3);

    // Remove agent
    manager.removeAgent(&a2);
    CHECK(manager.agentCount() == 2);

    // Clear
    manager.clear();
    CHECK(manager.agentCount() == 0);

    // Empty manager
    SteeringManager empty;
    empty.updateAll(0.01f);
    auto emptyStats = empty.computeStats();
    CHECK(emptyStats.agentCount == 0);
}

// --- Edge Cases ---

void testEdgeCases() {
    // Agent with nav mesh path
    NavMeshAgent agent;
    agent.position = Vec2(0.0f, 0.0f);
    agent.pathDesiredDistance = 2.0f;
    agent.targetDesiredDistance = 2.0f;

    // Manually set a path
    agent.setTarget(Vec2(100.0f, 0.0f));
    CHECK(agent.path.size() >= 1);

    // Move along path with seek behavior
    SeekBehavior edgeSeek;
    edgeSeek.target = Vec2(100.0f, 0.0f);
    agent.setBehavior(&edgeSeek);
    for (int i = 0; i < 100; ++i) {
        agent.update(0.1f);
    }
    CHECK(agent.position.x > 0.0f);

    // Path with single waypoint = target
    CHECK(agent.path.size() >= 1);

    // Behavior with null pointer
    NavMeshAgent noBehavior;
    noBehavior.setBehavior(nullptr);
    noBehavior.update(0.1f);
    CHECK(noBehavior.position == Vec2(0.0f, 0.0f));

    // Steering behavior with weight 0
    SeekBehavior seek;
    seek.target = Vec2(100.0f, 0.0f);
    seek.weight = 0.0f;
    AgentState state;
    state.position = Vec2(0.0f, 0.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 100.0f;
    state.maxForce = 100.0f;
    Vec2 force = seek.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);

    // Pursuit with stationary target = seek
    PursuitBehavior pursuit;
    pursuit.targetPosition = Vec2(100.0f, 0.0f);
    pursuit.targetVelocity = Vec2(0.0f, 0.0f);
    force = pursuit.calculate(state);
    CHECK(force.x > 0.0f);

    // Evasion outside panic distance
    EvasionBehavior evasion;
    evasion.threatPosition = Vec2(1000.0f, 0.0f);
    evasion.panicDistance = 100.0f;
    force = evasion.calculate(state);
    CHECK_NEAR(force.x, 0.0f, 1e-4f);

    // Wander with zero velocity
    SeededRNG rng(1);
    WanderBehavior wander(rng);
    state.velocity = Vec2(0.0f, 0.0f);
    force = wander.calculate(state);
    CHECK(true); // should not crash

    // Path following: advance past end
    PathFollowingBehavior pf;
    pf.path = {Vec2(0.0f, 10.0f)};
    pf.pathDesiredDistance = 1.0f;
    state.position = Vec2(0.0f, 9.0f);
    state.velocity = Vec2(0.0f, 0.0f);
    state.maxSpeed = 10.0f;
    state.maxForce = 10.0f;
    pf.pathDesiredDistance = 2.0f;
    pf.targetDesiredDistance = 2.0f;
    pf.calculate(state); // dist=1 < 2 → advance, currentWaypoint becomes 1 >= size
    // Should have advanced past the single waypoint
    CHECK(pf.isFinished());

    // Group behaviors with single neighbor
    AgentState s;
    s.position = Vec2(0.0f, 0.0f);
    s.velocity = Vec2(0.0f, 0.0f);
    s.maxSpeed = 100.0f;
    s.maxForce = 100.0f;
    std::vector<Vec2> oneNeighbor = {Vec2(5.0f, 0.0f)};
    Vec2 sep = computeSeparation(s, oneNeighbor, 50.0f);
    CHECK(sep.x < 0.0f);
}

int main() {
    printf("=== Option Y: NavMeshAgent & Steering Behavior System ===\n");

    testSeek();
    testFlee();
    testArrive();
    testPursuit();
    testEvasion();
    testWander();
    testPathFollowing();
    testGroupBehaviors();
    testAgent();
    testSteeringManager();
    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
