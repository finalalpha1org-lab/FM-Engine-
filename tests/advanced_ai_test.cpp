// ============================================================================
// FM Engine — Advanced AI System Tests (Step 29y)
// ============================================================================
#include "../engine/ai/AdvancedAI.h"
#include "../engine/core/Math.h"

#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>

using namespace fm;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_pass; } \
    else { ++g_fail; printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_pass; } \
    else { ++g_fail; printf("  [FAIL] %s:%d: %s (%.6f) vs %s (%.6f)\n", \
        __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

// ---- UtilityAI ----
static void test_utility_ai() {
    printf("-- UtilityAI --\n");

    UtilityAI ai;
    CHECK(ai.actionCount() == 0);

    // Add three actions with different utilities.
    ai.addAction(UtilityAction("Attack", 1.0f, []() { return 0.8f; }));
    ai.addAction(UtilityAction("Move", 0.5f, []() { return 0.3f; }));
    ai.addAction(UtilityAction("Wait", 0.1f, []() { return 0.1f; }));

    CHECK(ai.actionCount() == 3);

    UtilityResult result = ai.tick();
    CHECK(result.hasAction == true);
    CHECK(result.selectedAction == "Attack");
    CHECK_NEAR(result.selectedScore, 0.8f, 0.00001f);
    CHECK_NEAR(result.bestScore, 0.8f, 0.00001f);

    // All utilities zero → no action.
    ai.clearActions();
    ai.addAction(UtilityAction("A", 1.0f, []() { return 0.0f; }));
    ai.addAction(UtilityAction("B", 1.0f, []() { return 0.0f; }));
    result = ai.tick();
    CHECK(result.hasAction == false);
    CHECK(result.selectedAction == "");

    // Tie-break by priority.
    ai.clearActions();
    ai.addAction(UtilityAction("LowPriority", 0.1f, []() { return 0.5f; }));
    ai.addAction(UtilityAction("HighPriority", 1.0f, []() { return 0.5f; }));
    result = ai.tick();
    CHECK(result.hasAction == true);
    CHECK(result.selectedAction == "HighPriority");

    // Utility clamped to [0, 1].
    ai.clearActions();
    ai.addAction(UtilityAction("Over", 1.0f, []() { return 2.0f; }));
    result = ai.tick();
    CHECK(result.hasAction == true);
    CHECK_NEAR(result.selectedScore, 1.0f, 0.00001f);

    // Utility clamped to 0.
    ai.clearActions();
    ai.addAction(UtilityAction("Under", 1.0f, []() { return -1.0f; }));
    result = ai.tick();
    CHECK(result.hasAction == false);
}

// ---- GOAP ----
static void test_goap() {
    printf("-- GOAP --\n");

    GOAPPlanner planner;
    CHECK(planner.actionCount() == 0);

    // Define world state flags.
    const uint32_t FLAG_HAS_KEY = 1u << 0;
    const uint32_t FLAG_UNLOCKED = 1u << 1;
    const uint32_t FLAG_DOOR_OPEN = 1u << 2;

    // Actions:
    // - UseKey: requires HAS_KEY, sets UNLOCKED (cost 1)
    // - UnlockDoor: requires UNLOCKED, sets DOOR_OPEN (cost 1)
    // - FindKey: no preconditions, sets HAS_KEY (cost 2)
    planner.addAction(GOAPAction("FindKey", 2.0f, 0, FLAG_HAS_KEY));
    planner.addAction(GOAPAction("UseKey", 1.0f, FLAG_HAS_KEY, FLAG_UNLOCKED));
    planner.addAction(GOAPAction("UnlockDoor", 1.0f, FLAG_UNLOCKED, FLAG_DOOR_OPEN));

    CHECK(planner.actionCount() == 3);

    // Goal: DOOR_OPEN. Start: no flags.
    GOAPResult result = planner.plan(0, FLAG_DOOR_OPEN);
    CHECK(result.success == true);
    CHECK(result.steps == 3);
    CHECK_NEAR(result.totalCost, 4.0f, 0.00001f);  // 2 + 1 + 1
    CHECK(result.actions.size() == 3);
    // Should be: FindKey, UseKey, UnlockDoor.
    CHECK(result.actions[0] == "FindKey");
    CHECK(result.actions[1] == "UseKey");
    CHECK(result.actions[2] == "UnlockDoor");

    // Goal already achieved.
    result = planner.plan(FLAG_DOOR_OPEN, FLAG_DOOR_OPEN);
    CHECK(result.success == true);
    CHECK(result.steps == 0);
    CHECK_NEAR(result.totalCost, 0.0f, 0.00001f);

    // Impossible goal (no actions to achieve it).
    result = planner.plan(0, 1u << 10);  // Flag that no action sets.
    CHECK(result.success == false);

    // Action canExecute.
    GOAPAction action("Test", 1.0f, FLAG_HAS_KEY, FLAG_UNLOCKED);
    CHECK(action.canExecute(FLAG_HAS_KEY) == true);
    CHECK(action.canExecute(0) == false);
    CHECK(action.canExecute(FLAG_HAS_KEY | FLAG_UNLOCKED) == true);

    // Apply action.
    uint32_t newState = action.apply(FLAG_HAS_KEY);
    CHECK((newState & FLAG_HAS_KEY) != 0);
    CHECK((newState & FLAG_UNLOCKED) != 0);
}

// ---- PerceptionSystem ----
static void test_perception() {
    printf("-- Perception --\n");

    PerceptionConfig cfg;
    cfg.visionRange = 20.0f;
    cfg.visionAngle = 90.0f;
    cfg.hearingRange = 30.0f;
    cfg.hearingVolumeThreshold = 0.1f;

    PerceptionSystem perception(cfg);

    // ---- canSee ----
    AITarget target1;
    target1.position = Vec3(0.0f, 0.0f, 10.0f);  // 10 units ahead
    target1.isAlive = true;

    Vec3 agentPos(0.0f, 0.0f, 0.0f);
    Vec3 agentForward(0.0f, 0.0f, 1.0f);  // facing +Z

    CHECK(perception.canSee(agentPos, agentForward, target1) == true);

    // Target too far.
    AITarget target2;
    target2.position = Vec3(0.0f, 0.0f, 25.0f);  // 25 > 20 range
    target2.isAlive = true;
    CHECK(perception.canSee(agentPos, agentForward, target2) == false);

    // Target behind agent.
    AITarget target3;
    target3.position = Vec3(0.0f, 0.0f, -10.0f);  // behind
    target3.isAlive = true;
    CHECK(perception.canSee(agentPos, agentForward, target3) == false);

    // Target at edge of vision angle.
    AITarget target4;
    target4.position = Vec3(10.0f, 0.0f, 10.0f);  // 45° from forward
    target4.isAlive = true;
    // cos(45°) ≈ 0.707, threshold is cos(45°) ≈ 0.707 → should be at edge.
    CHECK(perception.canSee(agentPos, agentForward, target4) == true);

    // Target dead.
    AITarget target5;
    target5.position = Vec3(0.0f, 0.0f, 5.0f);
    target5.isAlive = false;
    CHECK(perception.canSee(agentPos, agentForward, target5) == false);

    // ---- canHear ----
    AITarget target6;
    target6.position = Vec3(0.0f, 0.0f, 10.0f);  // within hearing range
    target6.isAlive = true;
    CHECK(perception.canHear(agentPos, target6, 0.5f) == true);

    // Sound too quiet.
    CHECK(perception.canHear(agentPos, target6, 0.05f) == false);

    // Target too far for hearing.
    AITarget target7;
    target7.position = Vec3(0.0f, 0.0f, 35.0f);  // 35 > 30 hearing range
    target7.isAlive = true;
    CHECK(perception.canHear(agentPos, target7, 1.0f) == false);

    // ---- Clamp ----
    CHECK_NEAR(PerceptionSystem::clampVisionRange(20.0f), 20.0f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampVisionRange(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampVisionRange(2000.0f), 1000.0f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampHearingRange(30.0f), 30.0f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampHearingRange(-1.0f), 0.0f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampVisionAngle(90.0f), 90.0f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampVisionAngle(200.0f), 180.0f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampChannel(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(PerceptionSystem::clampChannel(1.5f), 1.0f, 0.00001f);

    // ---- update ----
    std::vector<AITarget> targets = {target1, target6};
    PerceptionResult result = perception.update(agentPos, agentForward, targets, 0.5f, 1.0f);
    CHECK(result.canSee == true);
    CHECK(result.canHear == true);
    CHECK(result.hasValidTarget == true);
    CHECK_NEAR(result.sightDistance, 10.0f, 0.00001f);
    CHECK_NEAR(result.hearingDistance, 10.0f, 0.00001f);

    // No targets.
    result = perception.update(agentPos, agentForward, {}, 0.0f, 2.0f);
    CHECK(result.canSee == false);
    CHECK(result.canHear == false);
    CHECK(result.hasValidTarget == false);

    // Config update.
    PerceptionConfig cfg2;
    cfg2.visionRange = 50.0f;
    perception.setConfig(cfg2);
    CHECK_NEAR(perception.config().visionRange, 50.0f, 0.00001f);
}

// ---- NavMeshAIAgent: Patrol ----
static void test_agent_patrol() {
    printf("-- Agent Patrol --\n");

    AIAgentConfig cfg;
    cfg.speed = 5.0f;
    NavMeshAIAgent agent(cfg);

    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);

    // Set patrol waypoints.
    agent.setPatrolWaypoints({Vec3(10.0f, 0.0f, 0.0f), Vec3(10.0f, 0.0f, 10.0f),
                              Vec3(0.0f, 0.0f, 10.0f), Vec3(0.0f, 0.0f, 0.0f)});

    // Update — should move toward first waypoint (10, 0, 0) and be in Patrol.
    agent.update(1.0f, {}, 0.0f, 1.0f);
    CHECK(agent.behavior() == AIBehavior::Patrol);
    // Position should have moved toward (10, 0, 0).
    CHECK(agent.position.x > 0.0f);
    CHECK_NEAR(agent.position.z, 0.0f, 0.01f);

    // Keep updating until reaching waypoint.
    for (int i = 0; i < 10; ++i) {
        agent.update(1.0f, {}, 0.0f, static_cast<float>(2 + i));
    }
    // Should have moved significantly toward waypoint.
    CHECK(agent.position.x > 5.0f);

    // Empty patrol → Idle.
    agent.setPatrolWaypoints({});
    agent.update(1.0f, {}, 0.0f, 20.0f);
    CHECK(agent.behavior() == AIBehavior::Idle);
    CHECK_NEAR(agent.velocity.length(), 0.0f, 0.0001f);
}

// ---- NavMeshAIAgent: Chase ----
static void test_agent_chase() {
    printf("-- Agent Chase --\n");

    AIAgentConfig cfg;
    cfg.speed = 5.0f;
    cfg.attackRange = 3.0f;
    NavMeshAIAgent agent(cfg);

    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);

    // Target 10 units ahead (visible, in vision cone).
    AITarget target;
    target.position = Vec3(0.0f, 0.0f, 10.0f);
    target.isAlive = true;
    target.isEnemy = true;

    // Update — should chase.
    agent.update(1.0f, {target}, 0.0f, 1.0f);
    CHECK(agent.behavior() == AIBehavior::Chase);
    // Should move toward target.
    CHECK(agent.position.z > 0.0f);

    // Keep updating with smaller steps until in attack range.
    for (int i = 0; i < 30; ++i) {
        agent.update(0.5f, {target}, 0.0f, static_cast<float>(2 + i * 0.5f));
        if (agent.behavior() == AIBehavior::Attack) break;
    }
    // Should be in attack range now.
    CHECK(agent.behavior() == AIBehavior::Attack);
    // Velocity should be zero (stopped to attack).
    CHECK_NEAR(agent.velocity.length(), 0.0f, 0.01f);
    // Facing should be toward target (+Z).
    CHECK_NEAR(agent.facing.z, 1.0f, 0.01f);
}

// ---- NavMeshAIAgent: Investigate ----
static void test_agent_investigate() {
    printf("-- Agent Investigate --\n");

    AIAgentConfig cfg;
    cfg.speed = 5.0f;
    cfg.investigateTimeout = 10.0f;
    NavMeshAIAgent agent(cfg);

    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);

    // Target behind agent (not visible) but audible.
    AITarget target;
    target.position = Vec3(0.0f, 0.0f, -10.0f);  // behind
    target.isAlive = true;

    // Update with sound — should investigate.
    agent.update(1.0f, {target}, 0.5f, 1.0f);
    CHECK(agent.behavior() == AIBehavior::Investigate);
    // Should move toward the heard position (behind).
    CHECK(agent.position.z < 0.0f);

    // After timeout with no new perception, should give up and patrol.
    agent.setPatrolWaypoints({Vec3(5.0f, 0.0f, 0.0f)});
    for (int i = 0; i < 15; ++i) {
        agent.update(1.0f, {}, 0.0f, static_cast<float>(2 + i));
    }
    CHECK(agent.behavior() == AIBehavior::Patrol);
}

// ---- NavMeshAIAgent: Attack range transition ----
static void test_agent_attack_transition() {
    printf("-- Agent Attack Transition --\n");

    AIAgentConfig cfg;
    cfg.speed = 5.0f;
    cfg.attackRange = 3.0f;
    NavMeshAIAgent agent(cfg);

    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);

    // Target 5 units ahead — chase (outside attack range).
    AITarget target;
    target.position = Vec3(0.0f, 0.0f, 5.0f);
    target.isAlive = true;

    agent.update(0.1f, {target}, 0.0f, 1.0f);
    CHECK(agent.behavior() == AIBehavior::Chase);

    // Reset agent close to target (in attack range) and face it.
    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);
    target.position = Vec3(0.0f, 0.0f, 2.0f);
    agent.update(0.1f, {target}, 0.0f, 2.0f);
    CHECK(agent.behavior() == AIBehavior::Attack);

    // Reset agent and move target out of range.
    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);
    target.position = Vec3(0.0f, 0.0f, 6.0f);
    agent.update(0.1f, {target}, 0.0f, 3.0f);
    CHECK(agent.behavior() == AIBehavior::Chase);
}

// ---- NavMeshAIAgent: No target ----
static void test_agent_no_target() {
    printf("-- Agent No Target --\n");

    NavMeshAIAgent agent;
    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);
    agent.setPatrolWaypoints({Vec3(5.0f, 0.0f, 0.0f)});

    agent.update(1.0f, {}, 0.0f, 1.0f);
    CHECK(agent.behavior() == AIBehavior::Patrol);
}

// ---- NavMeshAIAgent: config ----
static void test_agent_config() {
    printf("-- Agent Config --\n");

    AIAgentConfig cfg;
    cfg.speed = 7.0f;
    cfg.attackRange = 4.0f;
    cfg.fleeDistance = 20.0f;
    cfg.investigateTimeout = 8.0f;

    NavMeshAIAgent agent(cfg);

    CHECK_NEAR(agent.speed(), 7.0f, 0.00001f);
    CHECK_NEAR(agent.attackRange(), 4.0f, 0.00001f);
    CHECK_NEAR(agent.fleeDistance(), 20.0f, 0.00001f);
    CHECK_NEAR(agent.perception().config().visionRange, 20.0f, 0.00001f);

    agent.setSpeed(3.0f);
    CHECK_NEAR(agent.speed(), 3.0f, 0.00001f);

    agent.setAttackRange(5.0f);
    CHECK_NEAR(agent.attackRange(), 5.0f, 0.00001f);

    // setConfig updates perception too.
    AIAgentConfig cfg2;
    cfg2.perception.visionRange = 50.0f;
    cfg2.speed = 10.0f;
    agent.setConfig(cfg2);
    CHECK_NEAR(agent.speed(), 10.0f, 0.00001f);
    CHECK_NEAR(agent.perception().config().visionRange, 50.0f, 0.00001f);
}

// ---- Full pipeline: UtilityAI + Perception + Agent ----
static void test_full_pipeline() {
    printf("-- Full Pipeline --\n");

    // Setup utility AI with actions that depend on perception.
    UtilityAI ai;
    PerceptionSystem perception;
    AIAgentConfig agentCfg;
    agentCfg.speed = 5.0f;
    agentCfg.attackRange = 3.0f;
    NavMeshAIAgent agent(agentCfg);
    agent.position = Vec3(0.0f, 0.0f, 0.0f);
    agent.facing = Vec3(0.0f, 0.0f, 1.0f);
    agent.setPatrolWaypoints({Vec3(10.0f, 0.0f, 0.0f)});

    AITarget target;
    target.position = Vec3(0.0f, 0.0f, 10.0f);
    target.isAlive = true;

    float currentTime = 0.0f;
    for (int frame = 0; frame < 40; ++frame) {
        currentTime = static_cast<float>(frame) * 0.5f;

        // Update agent.
        agent.update(0.5f, {target}, 0.0f, currentTime);

        // Utility AI: check perception and select action.
        PerceptionResult p = perception.update(agent.position, agent.facing,
                                               {target}, 0.0f, currentTime);
        ai.clearActions();
        if (p.canSee) {
            ai.addAction(UtilityAction("Chase", 1.0f, [&]() {
                return p.sightDistance < 15.0f ? 0.9f : 0.3f;
            }));
            ai.addAction(UtilityAction("Attack", 1.0f, [&]() {
                return p.sightDistance < agent.attackRange() ? 0.95f : 0.0f;
            }));
        } else {
            ai.addAction(UtilityAction("Patrol", 0.5f, [&]() { return 0.7f; }));
            ai.addAction(UtilityAction("Wait", 0.1f, [&]() { return 0.1f; }));
        }
        UtilityResult u = ai.tick();

        // Verify agent is moving toward target on first frame.
        if (frame == 0) {
            CHECK(agent.behavior() == AIBehavior::Chase);
        }
    }

    // After enough frames, agent should be near target.
    CHECK(agent.position.z > 5.0f);
}

// ---- Determinism ----
static void test_determinism() {
    printf("-- Determinism --\n");

    AIAgentConfig cfg;
    cfg.speed = 5.0f;
    cfg.attackRange = 3.0f;

    NavMeshAIAgent agent1(cfg);
    NavMeshAIAgent agent2(cfg);

    agent1.position = Vec3(0.0f, 0.0f, 0.0f);
    agent2.position = Vec3(0.0f, 0.0f, 0.0f);
    agent1.facing = Vec3(0.0f, 0.0f, 1.0f);
    agent2.facing = Vec3(0.0f, 0.0f, 1.0f);
    agent1.setPatrolWaypoints({Vec3(10.0f, 0.0f, 0.0f)});
    agent2.setPatrolWaypoints({Vec3(10.0f, 0.0f, 0.0f)});

    AITarget target;
    target.position = Vec3(0.0f, 0.0f, 8.0f);
    target.isAlive = true;

    for (int i = 0; i < 10; ++i) {
        agent1.update(0.5f, {target}, 0.0f, static_cast<float>(i * 0.5f));
        agent2.update(0.5f, {target}, 0.0f, static_cast<float>(i * 0.5f));
    }

    CHECK_NEAR(agent1.position.x, agent2.position.x, 0.0001f);
    CHECK_NEAR(agent1.position.y, agent2.position.y, 0.0001f);
    CHECK_NEAR(agent1.position.z, agent2.position.z, 0.0001f);
    CHECK(agent1.behavior() == agent2.behavior());
    CHECK_NEAR(agent1.velocity.length(), agent2.velocity.length(), 0.0001f);
}

int main() {
    printf("=== Advanced AI System Tests (Step 29y) ===\n\n");

    test_utility_ai();
    test_goap();
    test_perception();
    test_agent_patrol();
    test_agent_chase();
    test_agent_investigate();
    test_agent_attack_transition();
    test_agent_no_target();
    test_agent_config();
    test_full_pipeline();
    test_determinism();

    printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
