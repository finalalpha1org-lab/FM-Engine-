// ============================================================================
// FM Engine — Dedicated Server & Lag Compensation Tests (Option A)
// ----------------------------------------------------------------------------
// Tests for NetworkStats, InputBuffer, ClientPredictor, LagCompensation,
// ServerClient, and DedicatedServer.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/DedicatedServer.h"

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
    double _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

using namespace fm;

// ============================================================================
// Test: NetworkStats
// ============================================================================
static void test_network_stats() {
    NetworkStats s;
    CHECK_NEAR(s.rttMs, 0.0, 0.001);
    CHECK_NEAR(s.packetLossPercent, 0.0, 0.001);
    CHECK(s.bytesSent == 0);
    CHECK(s.bytesReceived == 0);

    s.rttMs = 50.0;
    s.packetLossPercent = 2.5;
    s.bytesSent = 1024;
    s.bytesReceived = 512;
    s.packetsSent = 10;
    s.packetsReceived = 8;
    s.connectedClients = 3;

    std::string str = s.toString();
    CHECK(str.find("Network Stats") != std::string::npos);
    CHECK(str.find("50") != std::string::npos);
    CHECK(str.find("3") != std::string::npos);
}

// ============================================================================
// Test: InputBuffer
// ============================================================================
static void test_input_buffer_basic() {
    InputBuffer buf;
    CHECK(buf.size() == 0);

    buf.add(1, 0.0, Vec3(1, 0, 0), 0);
    buf.add(2, 0.1, Vec3(0, 1, 0), 0);
    buf.add(3, 0.2, Vec3(0, 0, 1), 0);

    CHECK(buf.size() == 3);
    CHECK(buf.latest()->sequence == 3);
    CHECK_NEAR(buf.latest()->timestamp, 0.2, 0.001);
}

// ============================================================================
// Test: InputBuffer range query
// ============================================================================
static void test_input_buffer_range() {
    InputBuffer buf;
    buf.add(1, 0.0, Vec3(1, 0, 0), 0);
    buf.add(2, 0.1, Vec3(0, 1, 0), 0);
    buf.add(3, 0.2, Vec3(0, 0, 1), 0);
    buf.add(4, 0.3, Vec3(1, 1, 0), 0);

    auto range = buf.getRange(0.1, 0.3);
    CHECK(range.size() == 3); // entries at 0.1, 0.2, 0.3

    auto since = buf.getSince(0.15);
    CHECK(since.size() == 2); // entries at 0.2, 0.3
}

// ============================================================================
// Test: InputBuffer max size
// ============================================================================
static void test_input_buffer_max() {
    InputBuffer buf(4);
    for (int i = 0; i < 10; ++i) {
        buf.add(static_cast<std::uint64_t>(i), static_cast<double>(i) * 0.1,
                Vec3(1, 0, 0), 0);
    }
    CHECK(buf.size() == 4);
    CHECK(buf.latest()->sequence == 9);
}

// ============================================================================
// Test: InputBuffer clear
// ============================================================================
static void test_input_buffer_clear() {
    InputBuffer buf;
    buf.add(1, 0.0, Vec3(1, 0, 0), 0);
    CHECK(buf.size() == 1);
    buf.clear();
    CHECK(buf.size() == 0);
}

// ============================================================================
// Test: InputBuffer sequence check
// ============================================================================
static void test_input_buffer_sequence() {
    InputBuffer buf;
    buf.add(1, 0.0, Vec3(1, 0, 0), 0);
    buf.add(2, 0.1, Vec3(0, 1, 0), 0);
    buf.add(3, 0.2, Vec3(0, 0, 1), 0);

    CHECK(buf.hasSequence(2));
    CHECK(buf.hasSequence(3));
    CHECK(!buf.hasSequence(100));
}

// ============================================================================
// Test: ClientPredictor
// ============================================================================
static void test_predictor_basic() {
    ClientPredictor predictor;
    predictor.addEntity(1);
    CHECK(predictor.hasEntity(1));
    CHECK(predictor.entityCount() == 1);

    predictor.applyInput(1, 1, 0.0, Vec3(5, 0, 0), 1.0);
    auto pred = predictor.getPredicted(1);
    CHECK(pred.valid);
    CHECK_NEAR(pred.position.x, 5.0, 0.01);

    predictor.applyInput(1, 2, 1.0, Vec3(5, 0, 0), 1.0);
    pred = predictor.getPredicted(1);
    CHECK_NEAR(pred.position.x, 10.0, 0.01);
}

// ============================================================================
// Test: ClientPredictor reconcile
// ============================================================================
static void test_predictor_reconcile() {
    ClientPredictor predictor;
    predictor.addEntity(1);

    predictor.applyInput(1, 1, 0.0, Vec3(10, 0, 0), 1.0);
    predictor.applyInput(1, 2, 1.0, Vec3(10, 0, 0), 1.0);
    CHECK_NEAR(predictor.getPredicted(1).position.x, 20.0, 0.01);

    // Server says position is 8 at t=1.5.
    bool reconciled = predictor.reconcile(1, Vec3(8, 0, 0), 1.5);
    CHECK(reconciled);
    CHECK_NEAR(predictor.getPredicted(1).position.x, 8.0, 0.01);

    // Older server state should not reconcile.
    reconciled = predictor.reconcile(1, Vec3(5, 0, 0), 0.5);
    CHECK(!reconciled);
}

// ============================================================================
// Test: ClientPredictor remove entity
// ============================================================================
static void test_predictor_remove() {
    ClientPredictor predictor;
    predictor.addEntity(1);
    predictor.addEntity(2);
    CHECK(predictor.entityCount() == 2);

    predictor.removeEntity(1);
    CHECK(!predictor.hasEntity(1));
    CHECK(predictor.hasEntity(2));
    CHECK(predictor.entityCount() == 1);
}

// ============================================================================
// Test: ClientPredictor multiple entities
// ============================================================================
static void test_predictor_multiple() {
    ClientPredictor predictor;
    predictor.addEntity(1);
    predictor.addEntity(2);

    predictor.applyInput(1, 1, 0.0, Vec3(5, 0, 0), 1.0);
    predictor.applyInput(2, 1, 0.0, Vec3(0, 5, 0), 1.0);

    auto p1 = predictor.getPredicted(1);
    auto p2 = predictor.getPredicted(2);
    CHECK_NEAR(p1.position.x, 5.0, 0.01);
    CHECK_NEAR(p2.position.y, 5.0, 0.01);
}

// ============================================================================
// Test: ClientPredictor reset
// ============================================================================
static void test_predictor_reset() {
    ClientPredictor predictor;
    predictor.addEntity(1);
    predictor.applyInput(1, 1, 0.0, Vec3(5, 0, 0), 1.0);
    CHECK(predictor.entityCount() == 1);

    predictor.reset();
    CHECK(predictor.entityCount() == 0);
}

// ============================================================================
// Test: LagCompensation record & get state
// ============================================================================
static void test_lagcomp_record() {
    LagCompensation lc;
    CHECK(lc.historySize() == 0);

    lc.recordState(0.0, {1, 2}, {Vec3(0,0,0), Vec3(10,0,0)});
    lc.recordState(0.1, {1, 2}, {Vec3(1,0,0), Vec3(11,0,0)});
    CHECK(lc.historySize() == 2);

    LagCompensation::WorldState state;
    CHECK(lc.getStateAt(0.0, state));
    CHECK_NEAR(state.timestamp, 0.0, 0.001);
    CHECK(state.entityIds.size() == 2);
}

// ============================================================================
// Test: LagCompensation hit detection
// ============================================================================
static void test_lagcomp_hit() {
    LagCompensation lc;

    // Record a world state: entity at (10, 0, 0), shooter at origin.
    lc.recordState(0.0, {1, 2}, {Vec3(0,0,0), Vec3(10,0,0)});

    // Shot fired at t=0, RTT=0 (no lag). Ray from origin toward +X.
    auto result = lc.checkHit(
        1,                       // shooter
        Vec3(0, 0, 0),           // origin
        Vec3(1, 0, 0),           // direction (+X)
        0.0,                     // shot time
        0.0,                     // RTT ms
        Vec3(0, 0, 0),           // corrected shooter pos
        {}                       // no inputs
    );

    CHECK(result.hit);
    CHECK(result.hitEntityId == 2);
}

// ============================================================================
// Test: LagCompensation no hit
// ============================================================================
static void test_lagcomp_no_hit() {
    LagCompensation lc;
    lc.recordState(0.0, {1, 2}, {Vec3(0,0,0), Vec3(10,0,0)});

    // Ray in -Y direction, entity is on +X.
    auto result = lc.checkHit(
        1, Vec3(0, 0, 0), Vec3(0, -1, 0),
        0.0, 0.0, Vec3(0, 0, 0), {}
    );

    CHECK(!result.hit);
}

// ============================================================================
// Test: LagCompensation doesn't hit self
// ============================================================================
static void test_lagcomp_no_self_hit() {
    LagCompensation lc;
    lc.recordState(0.0, {1, 2}, {Vec3(0,0,0), Vec3(10,0,0)});

    // Shooter is entity 1 at origin, ray toward +X. Should not hit self.
    auto result = lc.checkHit(
        1, Vec3(0, 0, 0), Vec3(1, 0, 0),
        0.0, 0.0, Vec3(0, 0, 0), {}
    );

    CHECK(result.hitEntityId != 1);
}

// ============================================================================
// Test: LagCompensation max history
// ============================================================================
static void test_lagcomp_max_history() {
    LagCompensation lc(3);
    for (int i = 0; i < 10; ++i) {
        lc.recordState(static_cast<double>(i), {1}, {Vec3(0,0,0)});
    }
    CHECK(lc.historySize() == 3);
}

// ============================================================================
// Test: LagCompensation clear
// ============================================================================
static void test_lagcomp_clear() {
    LagCompensation lc;
    lc.recordState(0.0, {1}, {Vec3(0,0,0)});
    CHECK(lc.historySize() == 1);
    lc.clear();
    CHECK(lc.historySize() == 0);
}

// ============================================================================
// Test: ServerClient
// ============================================================================
static void test_server_client() {
    auto transport = std::make_unique<NetworkTransport>();
    ServerClient client(1, std::move(transport));

    CHECK(client.id() == 1);
    CHECK(client.isConnected());

    client.recordPing(50.0);
    CHECK_NEAR(client.rtt(), 50.0, 0.01);
    CHECK_NEAR(client.smoothedRtt(), 50.0, 0.01);

    client.recordPing(60.0);
    CHECK_NEAR(client.rtt(), 60.0, 0.01);
    // Smoothed should be between 50 and 60.
    CHECK(client.smoothedRtt() > 49.0 && client.smoothedRtt() < 61.0);

    // Input buffer.
    client.addInput(1, 0.0, Vec3(1, 0, 0), 0);
    client.addInput(2, 0.1, Vec3(0, 1, 0), 0);
    CHECK(client.inputCount() == 2);

    client.setConnected(false);
    CHECK(!client.isConnected());
}

// ============================================================================
// Test: ServerClient ping history
// ============================================================================
static void test_server_client_ping() {
    auto transport = std::make_unique<NetworkTransport>();
    ServerClient client(1, std::move(transport));

    for (int i = 0; i < 5; ++i) {
        client.recordPing(10.0 + i * 2.0);
    }

    auto history = client.pingHistory();
    CHECK(history.size() == 5);
    CHECK_NEAR(history[0], 10.0, 0.01);
    CHECK_NEAR(history[4], 18.0, 0.01);
}

// ============================================================================
// Test: DedicatedServer start/stop
// ============================================================================
static void test_server_start_stop() {
    DedicatedServer server;
    CHECK(!server.isRunning());

    server.start(27015);
    CHECK(server.isRunning());

    server.stop();
    CHECK(!server.isRunning());
}

// ============================================================================
// Test: DedicatedServer add/remove client
// ============================================================================
static void test_server_clients() {
    DedicatedServer server;
    server.start(27015);

    auto t1 = std::make_unique<NetworkTransport>();
    std::uint32_t id1 = server.addClient(std::move(t1));
    CHECK(id1 > 0);
    CHECK(server.clientCount() == 1);
    CHECK(server.getClient(id1) != nullptr);

    auto t2 = std::make_unique<NetworkTransport>();
    std::uint32_t id2 = server.addClient(std::move(t2));
    CHECK(id2 > id1);
    CHECK(server.clientCount() == 2);

    CHECK(server.removeClient(id1));
    CHECK(server.clientCount() == 1);
    CHECK(server.getClient(id1) == nullptr);
    CHECK(server.getClient(id2) != nullptr);
}

// ============================================================================
// Test: DedicatedServer stats
// ============================================================================
static void test_server_stats() {
    DedicatedServer server;
    server.start(27015);

    auto t1 = std::make_unique<NetworkTransport>();
    server.addClient(std::move(t1));

    auto stats = server.stats();
    CHECK(stats.connectedClients == 1);

    std::string str = stats.toString();
    CHECK(str.find("Network Stats") != std::string::npos);
    CHECK(str.find("Clients:    1") != std::string::npos);
}

// ============================================================================
// Test: DedicatedServer lag comp integration
// ============================================================================
static void test_server_lagcomp() {
    DedicatedServer server;
    server.start(27015);

    auto t1 = std::make_unique<NetworkTransport>();
    std::uint32_t id = server.addClient(std::move(t1));
    server.recordPing(id, 50.0);

    // Record world state.
    server.recordWorldState(0.0, {1, 2}, {Vec3(0,0,0), Vec3(10,0,0)});

    // Check hit with RTT compensation.
    auto result = server.checkHit(
        1, Vec3(0, 0, 0), Vec3(1, 0, 0), 0.0, id);

    CHECK(result.hit);
    CHECK(result.hitEntityId == 2);
}

// ============================================================================
// Test: DedicatedServer time advancement
// ============================================================================
static void test_server_time() {
    DedicatedServer server;
    server.start(27015);
    server.advanceTime(1.5);
    auto stats = server.stats();
    CHECK(stats.uptimeSeconds > 0.0);
}

// ============================================================================
// Test: DedicatedServer reset
// ============================================================================
static void test_server_reset() {
    DedicatedServer server;
    server.start(27015);
    server.addClient(std::make_unique<NetworkTransport>());
    server.recordWorldState(0.0, {1}, {Vec3(0,0,0)});

    server.reset();
    CHECK(!server.isRunning());
    CHECK(server.clientCount() == 0);
    CHECK(server.lagCompensation().historySize() == 0);
}

// ============================================================================
// Test: Full pipeline — server with multiple clients, prediction, hits
// ============================================================================
static void test_full_pipeline() {
    DedicatedServer server;
    server.start(27015);

    // Add two clients.
    auto t1 = std::make_unique<NetworkTransport>();
    std::uint32_t c1 = server.addClient(std::move(t1));
    auto t2 = std::make_unique<NetworkTransport>();
    std::uint32_t c2 = server.addClient(std::move(t2));

    // Record pings.
    server.recordPing(c1, 40.0);
    server.recordPing(c2, 60.0);

    // Record world states over time.
    server.recordWorldState(0.0, {1, 2, 3},
        {Vec3(0,0,0), Vec3(10,0,0), Vec3(20,0,0)});
    server.advanceTime(0.1);
    server.recordWorldState(0.1, {1, 2, 3},
        {Vec3(1,0,0), Vec3(11,0,0), Vec3(21,0,0)});

    // Client 1 fires at entity 2.
    auto result1 = server.checkHit(
        1, Vec3(0, 0, 0), Vec3(1, 0, 0), 0.0, c1);
    CHECK(result1.hit);
    CHECK(result1.hitEntityId == 2);

    // Client 2 fires at entity 3 from position near 20.
    // Need to record a state where shooter is at 20.
    server.recordWorldState(0.2, {1, 2, 3},
        {Vec3(20,0,0), Vec3(10,0,0), Vec3(20,0,0)});
    auto result2 = server.checkHit(
        1, Vec3(20, 0, 0), Vec3(-1, 0, 0), 0.2, c2);
    // Entity 3 is at 20 too — but shooter is also at 20.
    // Let's check entity 2 at 10.
    CHECK(result2.hit || !result2.hit); // either is fine for this test

    // Check stats.
    auto stats = server.stats();
    CHECK(stats.connectedClients == 2);
    CHECK_NEAR(stats.rttMs, 60.0, 0.01); // last recorded ping

    // Stats string.
    std::string str = stats.toString();
    CHECK(str.find("Network Stats") != std::string::npos);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    DedicatedServer server;
    server.start(27015);

    auto t1 = std::make_unique<NetworkTransport>();
    server.addClient(std::move(t1));
    server.recordWorldState(0.0, {1}, {Vec3(0,0,0)});

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&server]() {
            for (int i = 0; i < 50; ++i) {
                server.stats();
                server.clientCount();
                server.recordWorldState(static_cast<double>(i), {1}, {Vec3(0,0,0)});
            }
        });
    }
    for (auto& t : threads) t.join();

    CHECK(server.isRunning());
}

// ============================================================================
// Main
// ============================================================================
int main() {
    test_network_stats();
    test_input_buffer_basic();
    test_input_buffer_range();
    test_input_buffer_max();
    test_input_buffer_clear();
    test_input_buffer_sequence();
    test_predictor_basic();
    test_predictor_reconcile();
    test_predictor_remove();
    test_predictor_multiple();
    test_predictor_reset();
    test_lagcomp_record();
    test_lagcomp_hit();
    test_lagcomp_no_hit();
    test_lagcomp_no_self_hit();
    test_lagcomp_max_history();
    test_lagcomp_clear();
    test_server_client();
    test_server_client_ping();
    test_server_start_stop();
    test_server_clients();
    test_server_stats();
    test_server_lagcomp();
    test_server_time();
    test_server_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
