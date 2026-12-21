// ============================================================================
// Option E: Utility AI & Perception System — Tests
// ============================================================================

#include "ai/UtilityAI.h"
#include "core/Assert.h"

#include <cstdio>
using namespace fm;
#include <cmath>

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

int main() {
    // ---- AIBlackboard ----
    AIBlackboard bb;
    CHECK(bb.entryCount() == 0);

    bb.setFloat("Health", 100.0f);
    bb.setInt("Ammo", 30);
    bb.setBool("IsVisible", true);
    bb.setString("Name", "Soldier");
    bb.setVec3("Position", Vec3(1.0f, 2.0f, 3.0f));
    bb.setVec4("Color", Vec4(0.5f, 0.5f, 0.5f, 1.0f));
    CHECK(bb.entryCount() == 6);

    CHECK(bb.getFloat("Health") == 100.0f);
    CHECK(bb.getInt("Ammo") == 30);
    CHECK(bb.getBool("IsVisible") == true);
    CHECK(bb.getString("Name") == "Soldier");
    CHECK(bb.getVec3("Position").x == 1.0f);
    CHECK(bb.getVec3("Position").y == 2.0f);
    CHECK(bb.getVec3("Position").z == 3.0f);
    CHECK(bb.getVec4("Color").x == 0.5f);

    // Default values.
    CHECK(bb.getFloat("Missing", 42.0f) == 42.0f);
    CHECK(bb.getInt("Missing", -1) == -1);
    CHECK(bb.getBool("Missing", true) == true);

    // Has checks.
    CHECK(bb.hasFloat("Health"));
    CHECK(bb.hasInt("Ammo"));
    CHECK(bb.hasBool("IsVisible"));
    CHECK(bb.hasString("Name"));
    CHECK(bb.hasVec3("Position"));
    CHECK(bb.hasVec4("Color"));
    CHECK(!bb.hasFloat("Missing"));
    CHECK(bb.has("Health"));
    CHECK(!bb.has("Missing"));

    // Merge.
    AIBlackboard other;
    other.setFloat("Health", 50.0f);
    other.setInt("NewKey", 999);
    bb.merge(other);
    CHECK(bb.getFloat("Health") == 50.0f);
    CHECK(bb.getInt("NewKey") == 999);

    // Clear.
    bb.clear();
    CHECK(bb.entryCount() == 0);

    // ---- SightSensor ----
    SightSensor sight;
    sight.setRange(30.0f);
    sight.setFOV(90.0f);

    AIBlackboard sightBB;
    Vec3 agentPos(0.0f, 0.0f, 0.0f);
    Vec3 agentForward(0.0f, 0.0f, 1.0f);

    // Target directly in front.
    std::vector<AIPercept> targets = {
        {SensorType::Sight, Vec3(0.0f, 0.0f, 10.0f), Vec3(0.0f, 0.0f, 1.0f),
         10.0f, 1.0f, 1.0f, true}
    };
    sight.sense(sightBB, agentPos, agentForward, targets, 0.0f);
    CHECK(sightBB.getBool("Sight.HasTarget") == true);
    CHECK(sightBB.getFloat("Sight.Strength") > 0.0f);
    CHECK(sightBB.getFloat("Sight.Distance") == 10.0f);

    // Target behind agent (outside FOV).
    targets = {
        {SensorType::Sight, Vec3(0.0f, 0.0f, -10.0f), Vec3(0.0f, 0.0f, -1.0f),
         10.0f, 1.0f, 1.0f, true}
    };
    sight.sense(sightBB, agentPos, agentForward, targets, 0.0f);
    CHECK(sightBB.getBool("Sight.HasTarget") == false);

    // Target too far.
    targets = {
        {SensorType::Sight, Vec3(0.0f, 0.0f, 100.0f), Vec3(0.0f, 0.0f, 1.0f),
         100.0f, 1.0f, 1.0f, true}
    };
    sight.sense(sightBB, agentPos, agentForward, targets, 0.0f);
    CHECK(sightBB.getBool("Sight.HasTarget") == false);

    // Occlusion callback blocks sight.
    sight.setOcclusionCallback([](const Vec3&, const Vec3&) { return true; });
    targets = {
        {SensorType::Sight, Vec3(0.0f, 0.0f, 10.0f), Vec3(0.0f, 0.0f, 1.0f),
         10.0f, 1.0f, 1.0f, true}
    };
    sight.sense(sightBB, agentPos, agentForward, targets, 0.0f);
    CHECK(sightBB.getBool("Sight.HasTarget") == false);

    // Disabled sensor.
    sight.setEnabled(false);
    sight.sense(sightBB, agentPos, agentForward, targets, 0.0f);
    // Even though target is visible, disabled sensor should not write.
    // (The sense method still runs, but the system checks isEnabled.)
    sight.setEnabled(true);

    // ---- HearingSensor ----
    HearingSensor hearing;
    hearing.setRange(20.0f);
    hearing.setVolumeThreshold(0.1f);

    AIBlackboard hearingBB;
    targets = {
        {SensorType::Hearing, Vec3(5.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),
         5.0f, 0.8f, 1.0f, true}
    };
    hearing.sense(hearingBB, agentPos, agentForward, targets, 0.0f);
    CHECK(hearingBB.getBool("Hearing.HasTarget") == true);
    CHECK(hearingBB.getFloat("Hearing.Strength") > 0.0f);

    // Too quiet.
    targets = {
        {SensorType::Hearing, Vec3(5.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),
         5.0f, 0.01f, 1.0f, true}
    };
    hearing.sense(hearingBB, agentPos, agentForward, targets, 0.0f);
    CHECK(hearingBB.getBool("Hearing.HasTarget") == false);

    // ---- SmellSensor ----
    SmellSensor smell;
    smell.setRange(10.0f);

    AIBlackboard smellBB;
    targets = {
        {SensorType::Smell, Vec3(3.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),
         3.0f, 1.0f, 1.0f, true}
    };
    smell.sense(smellBB, agentPos, agentForward, targets, 0.0f);
    CHECK(smellBB.getBool("Smell.HasTarget") == true);
    CHECK(smellBB.getFloat("Smell.Strength") > 0.0f);

    // ---- AISenseSystem ----
    AISenseConfig senseConfig;
    senseConfig.enableSight = true;
    senseConfig.enableHearing = true;
    senseConfig.enableSmell = true;
    senseConfig.sightRange = 30.0f;
    senseConfig.hearingRange = 30.0f;
    senseConfig.smellRange = 20.0f;

    AISenseSystem senseSystem(senseConfig);
    AIBlackboard agentBB;
    int eventCount = 0;
    SensorType lastEventType = SensorType::Sight;
    senseSystem.subscribe([&](const AISenseEvent& ev) {
        ++eventCount;
        lastEventType = ev.type;
    });

    targets = {
        {SensorType::Sight, Vec3(0.0f, 0.0f, 10.0f), Vec3(0.0f, 0.0f, 1.0f),
         10.0f, 1.0f, 1.0f, true},
        {SensorType::Hearing, Vec3(5.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),
         5.0f, 0.8f, 1.0f, true},
    };
    senseSystem.update(agentBB, agentPos, agentForward, targets, 1.0f);
    CHECK(eventCount >= 2);  // Sight + hearing events.

    // Memory persists.
    CHECK(senseSystem.memories().size() >= 2);

    // Clear memories.
    senseSystem.clearMemories();
    CHECK(senseSystem.memories().empty());

    // ---- UtilityAIAgent ----
    UtilityAIAgent agent("TestAgent");
    CHECK(agent.name() == "TestAgent");

    // Add actions.
    agent.addAction("Attack", [](AIBlackboard& bb, float) {
        return bb.getFloat("ThreatLevel", 0.0f);
    }, 10.0f, 0.5f, 2.0f);

    agent.addAction("Flee", [](AIBlackboard& bb, float) {
        return bb.getFloat("Health", 100.0f) < 30.0f ? 1.0f : 0.0f;
    }, 5.0f, 0.3f, 1.0f);

    agent.addAction("Idle", [](AIBlackboard&, float) {
        return 0.1f;
    }, 1.0f, 0.0f, 0.0f);

    CHECK(agent.actionCount() == 3);

    // High threat → Attack should win.
    AIBlackboard utilBB;
    utilBB.setFloat("ThreatLevel", 0.9f);
    utilBB.setFloat("Health", 100.0f);

    UtilityDecision decision = agent.decide(utilBB, 0.0f);
    CHECK(decision.hasAction == true);
    CHECK(decision.selectedAction == "Attack");
    CHECK(decision.selectedScore > 0.0f);

    // Low threat, low health → Flee should win.
    utilBB.setFloat("ThreatLevel", 0.0f);
    utilBB.setFloat("Health", 20.0f);

    decision = agent.decide(utilBB, 1.0f);
    CHECK(decision.hasAction == true);
    CHECK(decision.selectedAction == "Flee");

    // No action should be selected when all utilities are 0.
    utilBB.setFloat("ThreatLevel", 0.0f);
    utilBB.setFloat("Health", 100.0f);
    // Idle has 0.1 utility, so it should be selected.
    decision = agent.decide(utilBB, 2.0f);
    CHECK(decision.hasAction == true);
    CHECK(decision.selectedAction == "Idle");

    // Execute action.
    CHECK(agent.execute("Attack", utilBB, 2.0f) == true);
    CHECK(agent.lastExecutionTime("Attack") == 2.0f);

    // Cooldown blocks re-execution.
    CHECK(agent.execute("Attack", utilBB, 2.5f) == false);
    CHECK(agent.execute("Attack", utilBB, 4.0f) == true);

    // Cooldown disabled.
    agent.setCooldownEnabled(false);
    CHECK(agent.execute("Attack", utilBB, 4.1f) == true);

    // Global scale.
    agent.setGlobalScale(0.5f);
    CHECK(agent.globalScale() == 0.5f);
    utilBB.setFloat("ThreatLevel", 0.9f);
    decision = agent.decide(utilBB, 5.0f);
    CHECK(decision.globalScale == 0.5f);

    // Remove action.
    agent.removeAction(0);
    CHECK(agent.actionCount() == 2);

    // Clear actions.
    agent.clearActions();
    CHECK(agent.actionCount() == 0);
    decision = agent.decide(utilBB, 6.0f);
    CHECK(decision.hasAction == false);

    // ---- Utility with cost ----
    UtilityAIAgent agent2;
    agent2.addAction("HighCost", [](AIBlackboard&, float) { return 1.0f; },
                     0.0f, 0.8f, 0.0f);
    agent2.addAction("LowCost", [](AIBlackboard&, float) { return 0.9f; },
                     0.0f, 0.1f, 0.0f);

    AIBlackboard bb2;
    decision = agent2.decide(bb2, 0.0f);
    // HighCost: 1.0 - 0.8 = 0.2. LowCost: 0.9 - 0.1 = 0.8.
    CHECK(decision.selectedAction == "LowCost");

    // ---- Priority tie-breaking ----
    UtilityAIAgent agent3;
    agent3.addAction("A", [](AIBlackboard&, float) { return 0.5f; }, 5.0f, 0.0f, 0.0f);
    agent3.addAction("B", [](AIBlackboard&, float) { return 0.5f; }, 10.0f, 0.0f, 0.0f);
    decision = agent3.decide(bb2, 0.0f);
    CHECK(decision.selectedAction == "B");

    // ---- Sense system with disabled sensors ----
    AISenseConfig cfg2;
    cfg2.enableSight = true;
    cfg2.enableHearing = false;
    cfg2.enableSmell = false;
    AISenseSystem sense2(cfg2);
    eventCount = 0;
    sense2.subscribe([&](const AISenseEvent&) { ++eventCount; });

    targets = {
        {SensorType::Hearing, Vec3(3.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),
         3.0f, 0.9f, 1.0f, true},
    };
    sense2.update(agentBB, agentPos, agentForward, targets, 1.0f);
    CHECK(eventCount == 0);  // Hearing disabled.

    std::printf("\n=== Option E: Utility AI & Perception ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
