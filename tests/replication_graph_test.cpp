// ============================================================================
// FM Engine — Replication Graph Tests (Step 31nn)
// ----------------------------------------------------------------------------
// Tests for ReplicationGroup, InterpolationBuffer, EntityPrediction,
// ReplicationCluster, ClientInterest, and ReplicationGraph.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/ReplicationGraph.h"

#include <cmath>
#include <cstdio>
#include <iostream>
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

using namespace fm;

// ============================================================================
// Test: ReplicationGroup
// ============================================================================
static void test_replication_group() {
    ReplicationGroup g("players", 0.05f, 10);
    CHECK(g.name == "players");
    CHECK_NEAR(g.updateFrequency, 0.05f, 0.001f);
    CHECK(g.priority == 10);
    CHECK(!g.predictable);
    CHECK(!g.interpolate);

    ReplicationGroup g2("props", 1.0f, 0);
    CHECK(g2.name == "props");
    CHECK(g2.priority == 0);
}

// ============================================================================
// Test: InterpolationBuffer
// ============================================================================
static void test_interpolation_basic() {
    InterpolationBuffer buf;
    CHECK(buf.size() == 0);

    EntityState s1;
    s1.networkId = 1;
    s1.position = Vec3(0, 0, 0);
    s1.timestamp = 0.0f;
    s1.valid = true;
    buf.push(s1);

    EntityState s2;
    s2.networkId = 1;
    s2.position = Vec3(10, 0, 0);
    s2.timestamp = 1.0f;
    s2.valid = true;
    buf.push(s2);

    CHECK(buf.size() == 2);

    // Interpolate at t=0.5 — should be halfway.
    EntityState mid = buf.interpolate(0.5f);
    CHECK(mid.valid);
    CHECK_NEAR(mid.position.x, 5.0f, 0.01f);

    // Interpolate at t=0 — should be s1.
    EntityState at0 = buf.interpolate(0.0f);
    CHECK_NEAR(at0.position.x, 0.0f, 0.01f);

    // Interpolate at t=1 — should be s2.
    EntityState at1 = buf.interpolate(1.0f);
    CHECK_NEAR(at1.position.x, 10.0f, 0.01f);
}

// ============================================================================
// Test: InterpolationBuffer clamping
// ============================================================================
static void test_interpolation_clamp() {
    InterpolationBuffer buf;
    EntityState s1;
    s1.networkId = 1;
    s1.position = Vec3(0, 0, 0);
    s1.timestamp = 1.0f;
    s1.valid = true;
    buf.push(s1);

    // Before all states — should return first.
    EntityState before = buf.interpolate(-1.0f);
    CHECK_NEAR(before.position.x, 0.0f, 0.01f);

    // After all states — should return latest.
    EntityState after = buf.interpolate(5.0f);
    CHECK_NEAR(after.position.x, 0.0f, 0.01f);
}

// ============================================================================
// Test: InterpolationBuffer max size
// ============================================================================
static void test_interpolation_max_size() {
    InterpolationBuffer buf;
    buf.setMaxBufferSize(3);
    for (int i = 0; i < 10; ++i) {
        EntityState s;
        s.networkId = 1;
        s.position = Vec3(static_cast<float>(i), 0, 0);
        s.timestamp = static_cast<float>(i);
        s.valid = true;
        buf.push(s);
    }
    CHECK(buf.size() == 3);
}

// ============================================================================
// Test: InterpolationBuffer clear
// ============================================================================
static void test_interpolation_clear() {
    InterpolationBuffer buf;
    EntityState s;
    s.networkId = 1;
    s.timestamp = 0.0f;
    s.valid = true;
    buf.push(s);
    CHECK(buf.size() == 1);
    buf.clear();
    CHECK(buf.size() == 0);
}

// ============================================================================
// Test: EntityPrediction
// ============================================================================
static void test_prediction_basic() {
    EntityPrediction pred;
    CHECK(!pred.predicted().valid);

    pred.applyInput(Vec3(5, 0, 0), 1.0f);
    CHECK(pred.predicted().valid);
    CHECK_NEAR(pred.predicted().position.x, 5.0f, 0.01f);

    pred.applyInput(Vec3(5, 0, 0), 1.0f);
    CHECK_NEAR(pred.predicted().position.x, 10.0f, 0.01f);
}

// ============================================================================
// Test: Prediction reconciliation
// ============================================================================
static void test_prediction_reconcile() {
    EntityPrediction pred;
    pred.applyInput(Vec3(10, 0, 0), 1.0f);
    CHECK_NEAR(pred.predicted().position.x, 10.0f, 0.01f);

    // Server says position is 8 at t=1.5 (newer than prediction at t=1).
    EntityState server;
    server.networkId = 1;
    server.position = Vec3(8, 0, 0);
    server.timestamp = 1.5f;
    server.valid = true;

    CHECK(pred.reconcile(server));
    CHECK(pred.wasReconciled());
    CHECK_NEAR(pred.predicted().position.x, 8.0f, 0.01f);

    // Older server state should NOT reconcile.
    EntityState older;
    older.networkId = 1;
    older.position = Vec3(5, 0, 0);
    older.timestamp = 0.5f;
    older.valid = true;
    CHECK(!pred.reconcile(older));
}

// ============================================================================
// Test: Prediction reset
// ============================================================================
static void test_prediction_reset() {
    EntityPrediction pred;
    pred.applyInput(Vec3(5, 0, 0), 1.0f);
    CHECK(pred.predicted().valid);
    pred.reset();
    CHECK(!pred.predicted().valid);
    CHECK(!pred.wasReconciled());
}

// ============================================================================
// Test: ReplicationCluster
// ============================================================================
static void test_cluster_basic() {
    ReplicationCluster cluster(1, "zone1", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    CHECK(cluster.id == 1);
    CHECK(cluster.name == "zone1");
    CHECK(cluster.entityCount() == 0);
    CHECK(!cluster.dirty);

    cluster.entityIds.push_back(100);
    cluster.entityIds.push_back(101);
    CHECK(cluster.entityCount() == 2);
}

// ============================================================================
// Test: Cluster contains
// ============================================================================
static void test_cluster_contains() {
    ReplicationCluster cluster(1, "zone", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    AABB inside = AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(5, 5, 5));
    CHECK(cluster.contains(inside));

    AABB far = AABB::fromCenterHalf(Vec3(50, 50, 50), Vec3(5, 5, 5));
    CHECK(!cluster.contains(far));
}

// ============================================================================
// Test: Cluster distance
// ============================================================================
static void test_cluster_distance() {
    ReplicationCluster cluster(1, "zone", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    CHECK_NEAR(cluster.distanceTo(Vec3(0, 0, 0)), 0.0f, 0.01f);
    CHECK_NEAR(cluster.distanceTo(Vec3(25, 0, 0)), 15.0f, 0.01f);
}

// ============================================================================
// Test: Graph groups
// ============================================================================
static void test_graph_groups() {
    ReplicationGraph graph;
    CHECK(graph.groupCount() == 0);

    graph.addGroup(ReplicationGroup("players", 0.05f, 10));
    graph.addGroup(ReplicationGroup("props", 1.0f, 0));
    CHECK(graph.groupCount() == 2);

    auto* g = graph.getGroup("players");
    CHECK(g != nullptr);
    CHECK_NEAR(g->updateFrequency, 0.05f, 0.001f);
    CHECK(graph.getGroup("nonexistent") == nullptr);
}

// ============================================================================
// Test: Graph clusters
// ============================================================================
static void test_graph_clusters() {
    ReplicationGraph graph;
    CHECK(graph.clusterCount() == 0);

    std::uint32_t id = graph.addCluster("zone1", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    CHECK(id > 0);
    CHECK(graph.clusterCount() == 1);

    graph.addEntityToCluster(id, 100);
    graph.addEntityToCluster(id, 101);
    graph.addEntityToCluster(id, 100); // duplicate — should not add

    auto* cluster = graph.getCluster(id);
    CHECK(cluster != nullptr);
    CHECK(cluster->entityCount() == 2);
}

// ============================================================================
// Test: Graph remove entity
// ============================================================================
static void test_graph_remove_entity() {
    ReplicationGraph graph;
    std::uint32_t c1 = graph.addCluster("zone1", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    std::uint32_t c2 = graph.addCluster("zone2", AABB::fromCenterHalf(Vec3(20, 0, 0), Vec3(10, 10, 10)));

    graph.addEntityToCluster(c1, 100);
    graph.addEntityToCluster(c2, 100);

    graph.removeEntity(100);
    CHECK(graph.getCluster(c1)->entityCount() == 0);
    CHECK(graph.getCluster(c2)->entityCount() == 0);
}

// ============================================================================
// Test: Graph clients
// ============================================================================
static void test_graph_clients() {
    ReplicationGraph graph;
    CHECK(graph.clientCount() == 0);

    graph.addClient(1, Vec3(0, 0, 0), 50.0f);
    CHECK(graph.clientCount() == 1);

    auto* client = graph.getClient(1);
    CHECK(client != nullptr);
    CHECK_NEAR(client->radius, 50.0f, 0.001f);

    graph.updateClientPosition(1, Vec3(100, 0, 0));
    CHECK_NEAR(graph.getClient(1)->position.x, 100.0f, 0.001f);

    CHECK(graph.getClient(999) == nullptr);
}

// ============================================================================
// Test: Graph step marks dirty
// ============================================================================
static void test_graph_step() {
    ReplicationGraph graph;
    graph.addGroup(ReplicationGroup("players", 1.0f, 10));
    std::uint32_t id = graph.addCluster("zone1", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    graph.addEntityToCluster(id, 100);

    // First step — should mark dirty (frequency elapsed).
    std::size_t dirty1 = graph.step(1.0f, 0.0f);
    CHECK(dirty1 == 1);
    CHECK(graph.getCluster(id)->dirty);

    // Second step with small dt — frequency not elapsed yet.
    std::size_t dirty2 = graph.step(0.5f, 1.0f);
    CHECK(dirty2 == 0);

    // Third step — frequency elapsed again.
    std::size_t dirty3 = graph.step(0.5f, 1.5f);
    CHECK(dirty3 == 1);
}

// ============================================================================
// Test: Graph client interest
// ============================================================================
static void test_graph_client_interest() {
    ReplicationGraph graph;
    graph.addGroup(ReplicationGroup("players", 1.0f, 10));

    std::uint32_t nearCluster = graph.addCluster("near", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    std::uint32_t farCluster = graph.addCluster("far", AABB::fromCenterHalf(Vec3(200, 0, 0), Vec3(10, 10, 10)));

    graph.addEntityToCluster(nearCluster, 100);
    graph.addEntityToCluster(farCluster, 101);

    graph.addClient(1, Vec3(0, 0, 0), 50.0f);
    graph.step(1.0f, 0.0f); // triggers interest update

    // Near cluster should be in client's interest set.
    CHECK(graph.getClient(1)->interestedClusters.count(nearCluster) > 0);
    // Far cluster should NOT be in client's interest set.
    CHECK(graph.getClient(1)->interestedClusters.count(farCluster) == 0);
}

// ============================================================================
// Test: Graph get clusters for client
// ============================================================================
static void test_graph_clusters_for_client() {
    ReplicationGraph graph;
    graph.addGroup(ReplicationGroup("players", 1.0f, 10));

    std::uint32_t nearCluster = graph.addCluster("near", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    std::uint32_t farCluster = graph.addCluster("far", AABB::fromCenterHalf(Vec3(200, 0, 0), Vec3(10, 10, 10)));

    graph.addEntityToCluster(nearCluster, 100);
    graph.addEntityToCluster(farCluster, 101);

    graph.addClient(1, Vec3(0, 0, 0), 50.0f);
    graph.step(1.0f, 0.0f);

    auto clusters = graph.getClustersForClient(1);
    CHECK(clusters.size() == 1);
    CHECK(clusters[0].id == nearCluster);
}

// ============================================================================
// Test: Graph prediction
// ============================================================================
static void test_graph_prediction() {
    ReplicationGraph graph;
    auto& pred = graph.getPrediction(100);
    pred.applyInput(Vec3(5, 0, 0), 1.0f);
    CHECK_NEAR(pred.predicted().position.x, 5.0f, 0.01f);

    // Reconcile with server state.
    EntityState state;
    state.networkId = 100;
    state.position = Vec3(3, 0, 0);
    state.timestamp = 2.0f;
    state.valid = true;
    CHECK(graph.reconcileEntity(100, state));
    CHECK_NEAR(pred.predicted().position.x, 3.0f, 0.01f);
}

// ============================================================================
// Test: Graph interpolation
// ============================================================================
static void test_graph_interpolation() {
    ReplicationGraph graph;
    auto& buf = graph.getInterpolation(100);

    EntityState s1;
    s1.networkId = 100;
    s1.position = Vec3(0, 0, 0);
    s1.timestamp = 0.0f;
    s1.valid = true;
    buf.push(s1);

    EntityState s2;
    s2.networkId = 100;
    s2.position = Vec3(10, 0, 0);
    s2.timestamp = 1.0f;
    s2.valid = true;
    buf.push(s2);

    // Render state at t=0.5 should be interpolated.
    EntityState render = graph.getRenderState(100, 0.5f);
    CHECK(render.valid);
    CHECK_NEAR(render.position.x, 5.0f, 0.01f);
}

// ============================================================================
// Test: Graph receiveState
// ============================================================================
static void test_graph_receive_state() {
    ReplicationGraph graph;
    auto& pred = graph.getPrediction(100);
    pred.applyInput(Vec3(10, 0, 0), 1.0f);

    // Receive server state — should push to interpolation and reconcile.
    EntityState state;
    state.networkId = 100;
    state.position = Vec3(5, 0, 0);
    state.timestamp = 2.0f;
    state.valid = true;
    graph.receiveState(100, state);

    CHECK(graph.getInterpolation(100).size() == 1);
    CHECK(pred.wasReconciled());
    CHECK_NEAR(pred.predicted().position.x, 5.0f, 0.01f);
}

// ============================================================================
// Test: Graph stats
// ============================================================================
static void test_graph_stats() {
    ReplicationGraph graph;
    graph.addGroup(ReplicationGroup("players", 1.0f, 10));
    std::uint32_t id = graph.addCluster("zone", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    graph.addEntityToCluster(id, 100);
    graph.addClient(1, Vec3(0, 0, 0), 50.0f);

    std::string s = graph.stats();
    CHECK(s.find("Replication Graph Stats") != std::string::npos);
    CHECK(s.find("Groups:     1") != std::string::npos);
    CHECK(s.find("Clusters:   1") != std::string::npos);
    CHECK(s.find("Clients:    1") != std::string::npos);
    CHECK(s.find("Entities:   1") != std::string::npos);
}

// ============================================================================
// Test: Graph reset
// ============================================================================
static void test_graph_reset() {
    ReplicationGraph graph;
    graph.addGroup(ReplicationGroup("players", 1.0f, 10));
    graph.addCluster("zone", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    graph.addClient(1, Vec3(0, 0, 0), 50.0f);
    graph.getPrediction(100);

    graph.reset();
    CHECK(graph.groupCount() == 0);
    CHECK(graph.clusterCount() == 0);
    CHECK(graph.clientCount() == 0);
}

// ============================================================================
// Test: Full pipeline
// ============================================================================
static void test_full_pipeline() {
    ReplicationGraph graph;

    // Setup groups.
    graph.addGroup(ReplicationGroup("players", 0.1f, 100));
    graph.addGroup(ReplicationGroup("enemies", 0.2f, 50));
    graph.addGroup(ReplicationGroup("props", 1.0f, 0));

    // Setup clusters.
    std::uint32_t playerZone = graph.addCluster("player_zone", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(50, 50, 50)));
    std::uint32_t enemyZone = graph.addCluster("enemy_zone", AABB::fromCenterHalf(Vec3(200, 0, 0), Vec3(50, 50, 50)));

    // Add entities.
    graph.addEntityToCluster(playerZone, 1);
    graph.addEntityToCluster(playerZone, 2);
    graph.addEntityToCluster(enemyZone, 3);

    // Add client near player zone.
    graph.addClient(1, Vec3(0, 0, 0), 80.0f);

    // Step.
    graph.step(0.1f, 0.0f);

    // Client should be interested in player zone (near) but not enemy zone (far).
    CHECK(graph.getClient(1)->interestedClusters.count(playerZone) > 0);
    CHECK(graph.getClient(1)->interestedClusters.count(enemyZone) == 0);

    // Get clusters for client.
    auto clusters = graph.getClustersForClient(1);
    CHECK(clusters.size() >= 1);

    // Simulate receiving a player state.
    EntityState state;
    state.networkId = 1;
    state.position = Vec3(10, 0, 0);
    state.timestamp = 0.1f;
    state.valid = true;
    graph.receiveState(1, state);

    // Get render state.
    EntityState render = graph.getRenderState(1, 0.1f);
    CHECK(render.valid);
    CHECK_NEAR(render.position.x, 10.0f, 0.01f);

    // Stats.
    std::string s = graph.stats();
    CHECK(s.find("3") != std::string::npos);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    ReplicationGraph graph;
    graph.addGroup(ReplicationGroup("players", 1.0f, 10));
    std::uint32_t id = graph.addCluster("zone", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(10, 10, 10)));
    graph.addEntityToCluster(id, 100);
    graph.addClient(1, Vec3(0, 0, 0), 50.0f);

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&graph]() {
            for (int i = 0; i < 50; ++i) {
                graph.step(0.1f, static_cast<float>(i));
                graph.stats();
                graph.getClustersForClient(1);
            }
        });
    }
    for (auto& t : threads) t.join();

    CHECK(graph.clusterCount() == 1);
    CHECK(graph.clientCount() == 1);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    test_replication_group();
    test_interpolation_basic();
    test_interpolation_clamp();
    test_interpolation_max_size();
    test_interpolation_clear();
    test_prediction_basic();
    test_prediction_reconcile();
    test_prediction_reset();
    test_cluster_basic();
    test_cluster_contains();
    test_cluster_distance();
    test_graph_groups();
    test_graph_clusters();
    test_graph_remove_entity();
    test_graph_clients();
    test_graph_step();
    test_graph_client_interest();
    test_graph_clusters_for_client();
    test_graph_prediction();
    test_graph_interpolation();
    test_graph_receive_state();
    test_graph_stats();
    test_graph_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
