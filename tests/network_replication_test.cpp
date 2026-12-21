// ============================================================================
// FM Engine — Server Replication Tests (Step 31c)
// ----------------------------------------------------------------------------
// Unit tests for NetworkReplicator (server-side) and NetworkReplicationClient
// (client-side). Tests spawn/despawn, snapshot generation, delta compression,
// client apply, entity mapping, and round-trip serialization.
//
// Uses a simple Position component for serialization.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/NetworkReplication.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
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

// ---- Test components ----
struct Position {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Health {
    int current = 100;
    int max = 100;
};

// ---- Serialization helpers ----
static std::vector<std::uint8_t> serializePosition(const void* comp) {
    const auto* p = static_cast<const Position*>(comp);
    std::vector<std::uint8_t> data;
    data.resize(12);
    std::memcpy(data.data(), &p->x, 4);
    std::memcpy(data.data() + 4, &p->y, 4);
    std::memcpy(data.data() + 8, &p->z, 4);
    return data;
}

static void deserializePosition(void* comp, const std::vector<std::uint8_t>& data) {
    auto* p = static_cast<Position*>(comp);
    if (data.size() >= 12) {
        std::memcpy(&p->x, data.data(), 4);
        std::memcpy(&p->y, data.data() + 4, 4);
        std::memcpy(&p->z, data.data() + 8, 4);
    }
}

static std::vector<std::uint8_t> serializeHealth(const void* comp) {
    const auto* h = static_cast<const Health*>(comp);
    std::vector<std::uint8_t> data;
    data.resize(8);
    std::memcpy(data.data(), &h->current, 4);
    std::memcpy(data.data() + 4, &h->max, 4);
    return data;
}

static void deserializeHealth(void* comp, const std::vector<std::uint8_t>& data) {
    auto* h = static_cast<Health*>(comp);
    if (data.size() >= 8) {
        std::memcpy(&h->current, data.data(), 4);
        std::memcpy(&h->max, data.data() + 4, 4);
    }
}

// ---- Component getters (type-erased access to Registry) ----
template <typename T>
static void* getComponentPtr(fm::Entity e, fm::Registry& reg) {
    if (reg.has<T>(e)) {
        return &reg.get<T>(e);
    }
    return nullptr;
}

// ============================================================================
// Server: register serializers
// ============================================================================
static fm::NetworkReplicator setupServer(fm::Registry& reg) {
    fm::NetworkReplicator server;

    server.registerComponentSerializer("Position",
        serializePosition, deserializePosition, sizeof(Position));
    server.registerComponentSerializer("Health",
        serializeHealth, deserializeHealth, sizeof(Health));

    server.registerComponentGetter("Position",
        [&reg](fm::Entity e) { return getComponentPtr<Position>(e, reg); });
    server.registerComponentGetter("Health",
        [&reg](fm::Entity e) { return getComponentPtr<Health>(e, reg); });

    return server;
}

// ============================================================================
// Snapshot serialization round-trip
// ============================================================================
static void test_snapshot_serialization() {
    std::printf("-- Snapshot Serialization --\n");

    fm::ReplicationSnapshot snap;

    fm::ReplicationSnapshot::ReplicatedEntityEntry e1;
    e1.networkId = 1;
    e1.version = 5;
    e1.spawned = true;
    e1.dirty = true;
    e1.components["Position"] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    e1.components["Health"] = {10, 0, 0, 0, 100, 0, 0, 0};
    snap.entities.push_back(e1);

    fm::ReplicationSnapshot::ReplicatedEntityEntry e2;
    e2.networkId = 2;
    e2.version = 3;
    e2.destroyed = true;
    snap.entities.push_back(e2);

    auto data = snap.serialize();
    CHECK(!data.empty());

    auto decoded = fm::ReplicationSnapshot::deserialize(data);
    CHECK(decoded.entities.size() == 2);

    CHECK(decoded.entities[0].networkId == 1);
    CHECK(decoded.entities[0].version == 5);
    CHECK(decoded.entities[0].spawned);
    CHECK(decoded.entities[0].dirty);
    CHECK(decoded.entities[0].components["Position"].size() == 12);
    CHECK(decoded.entities[0].components["Health"].size() == 8);

    CHECK(decoded.entities[1].networkId == 2);
    CHECK(decoded.entities[1].destroyed);
}

// ============================================================================
// Server: spawn entity and build snapshot
// ============================================================================
static void test_server_spawn_snapshot() {
    std::printf("-- Server Spawn + Snapshot --\n");

    fm::Registry reg;
    fm::NetworkReplicator server = setupServer(reg);

    // Create and spawn an entity with Position and Health.
    fm::Entity player = reg.create();
    reg.add<Position>(player, Position{1.0f, 2.0f, 3.0f});
    reg.add<Health>(player, Health{80, 100});

    std::uint32_t netId = server.spawnEntity(player, {"Position", "Health"}, reg);
    CHECK(netId != 0);
    CHECK(server.entityCount() == 1);
    CHECK(server.dirtyCount() == 1);

    // Build snapshot.
    auto snap = server.buildSnapshot();
    CHECK(snap.entities.size() == 1);

    CHECK(snap.entities[0].networkId == netId);
    CHECK(snap.entities[0].spawned);
    CHECK(snap.entities[0].dirty);
    CHECK(snap.entities[0].components.count("Position") > 0);
    CHECK(snap.entities[0].components.count("Health") > 0);

    // Verify position data.
    auto posData = snap.entities[0].components["Position"];
    float x, y, z;
    std::memcpy(&x, posData.data(), 4);
    std::memcpy(&y, posData.data() + 4, 4);
    std::memcpy(&z, posData.data() + 8, 4);
    CHECK_NEAR(x, 1.0f, 0.001f);
    CHECK_NEAR(y, 2.0f, 0.001f);
    CHECK_NEAR(z, 3.0f, 0.001f);

    // Verify health data.
    auto healthData = snap.entities[0].components["Health"];
    int cur, max;
    std::memcpy(&cur, healthData.data(), 4);
    std::memcpy(&max, healthData.data() + 4, 4);
    CHECK(cur == 80);
    CHECK(max == 100);

    // After buildSnapshot, dirty should be cleared.
    CHECK(server.dirtyCount() == 0);
    CHECK(server.getEntity(netId)->version == 2);  // incremented from 1
}

// ============================================================================
// Server: delta compression (clean entities not re-sent)
// ============================================================================
static void test_delta_compression() {
    std::printf("-- Delta Compression --\n");

    fm::Registry reg;
    fm::NetworkReplicator server = setupServer(reg);

    fm::Entity e = reg.create();
    reg.add<Position>(e, Position{0, 0, 0});
    server.spawnEntity(e, {"Position"}, reg);

    // First snapshot: entity is dirty.
    auto snap1 = server.buildSnapshot();
    CHECK(snap1.entities.size() == 1);

    // Second snapshot: entity is clean, should not be included.
    auto snap2 = server.buildSnapshot();
    CHECK(snap2.entities.size() == 0);

    // Mark dirty and update.
    reg.get<Position>(e).x = 10.0f;
    server.markDirty(server.getNetworkId(e));

    auto snap3 = server.buildSnapshot();
    CHECK(snap3.entities.size() == 1);

    // Verify new position.
    auto posData = snap3.entities[0].components["Position"];
    float x;
    std::memcpy(&x, posData.data(), 4);
    CHECK_NEAR(x, 10.0f, 0.001f);

    // Clean again.
    auto snap4 = server.buildSnapshot();
    CHECK(snap4.entities.size() == 0);
}

// ============================================================================
// Server: destroy entity
// ============================================================================
static void test_server_destroy() {
    std::printf("-- Server Destroy --\n");

    fm::Registry reg;
    fm::NetworkReplicator server = setupServer(reg);

    fm::Entity e = reg.create();
    reg.add<Position>(e, Position{0, 0, 0});
    std::uint32_t netId = server.spawnEntity(e, {"Position"}, reg);

    server.buildSnapshot();  // clear initial dirty

    // Destroy.
    server.destroyEntity(netId);
    CHECK(server.getEntity(netId)->destroyed);
    CHECK(server.dirtyCount() == 1);

    auto snap = server.buildSnapshot();
    CHECK(snap.entities.size() == 1);
    CHECK(snap.entities[0].destroyed);
    CHECK(snap.entities[0].networkId == netId);
}

// ============================================================================
// Client: apply snapshot (spawn)
// ============================================================================
static fm::NetworkReplicationClient setupClient() {
    fm::NetworkReplicationClient client;
    client.registerComponentDeserializer("Position",
        [](fm::Entity e, const std::vector<std::uint8_t>& data) {
            if (data.size() >= 12) {
                // Registry is not available here directly, so we use
                // a static approach. In real usage, the lambda captures
                // the registry. For testing, we use a global registry.
            }
        });
    return client;
}

// Use a global registry for client deserializers in tests.
static fm::Registry g_clientRegistry;

static fm::NetworkReplicationClient setupClientWithRegistry() {
    fm::NetworkReplicationClient client;

    client.registerComponentDeserializer("Position",
        [](fm::Entity e, const std::vector<std::uint8_t>& data) {
            if (data.size() >= 12) {
                Position p;
                std::memcpy(&p.x, data.data(), 4);
                std::memcpy(&p.y, data.data() + 4, 4);
                std::memcpy(&p.z, data.data() + 8, 4);
                g_clientRegistry.add<Position>(e, p);
            }
        });

    client.registerComponentDeserializer("Health",
        [](fm::Entity e, const std::vector<std::uint8_t>& data) {
            if (data.size() >= 8) {
                Health h;
                std::memcpy(&h.current, data.data(), 4);
                std::memcpy(&h.max, data.data() + 4, 4);
                g_clientRegistry.add<Health>(e, h);
            }
        });

    return client;
}

static void test_client_apply_spawn() {
    std::printf("-- Client Apply: Spawn --\n");

    g_clientRegistry.destroyAll();
    fm::NetworkReplicationClient client = setupClientWithRegistry();

    // Create a snapshot with one entity.
    fm::ReplicationSnapshot snap;
    fm::ReplicationSnapshot::ReplicatedEntityEntry e;
    e.networkId = 100;
    e.version = 1;
    e.spawned = true;
    e.dirty = true;
    e.components["Position"] = std::vector<std::uint8_t>(12, 0);
    Position p{5.0f, 6.0f, 7.0f};
    std::memcpy(e.components["Position"].data(), &p.x, 4);
    std::memcpy(e.components["Position"].data() + 4, &p.y, 4);
    std::memcpy(e.components["Position"].data() + 8, &p.z, 4);
    snap.entities.push_back(e);

    // Apply.
    auto result = client.applySnapshot(snap, g_clientRegistry);
    CHECK(result.spawned == 1);
    CHECK(result.updated == 0);
    CHECK(result.destroyed == 0);

    // Verify entity was created.
    CHECK(client.entityCount() == 1);
    CHECK(client.hasEntity(100));

    fm::Entity local = client.getLocalEntity(100);
    CHECK(g_clientRegistry.has<Position>(local));

    auto& pos = g_clientRegistry.get<Position>(local);
    CHECK_NEAR(pos.x, 5.0f, 0.001f);
    CHECK_NEAR(pos.y, 6.0f, 0.001f);
    CHECK_NEAR(pos.z, 7.0f, 0.001f);

    // Network ID mapping.
    CHECK(client.getNetworkId(local) == 100);
}

// ============================================================================
// Client: apply snapshot (update)
// ============================================================================
static void test_client_apply_update() {
    std::printf("-- Client Apply: Update --\n");

    g_clientRegistry.destroyAll();
    fm::NetworkReplicationClient client = setupClientWithRegistry();

    // Spawn first.
    fm::ReplicationSnapshot snap1;
    fm::ReplicationSnapshot::ReplicatedEntityEntry e1;
    e1.networkId = 200;
    e1.spawned = true;
    e1.components["Position"] = std::vector<std::uint8_t>(12, 0);
    Position p1{1, 1, 1};
    std::memcpy(e1.components["Position"].data(), &p1.x, 4);
    std::memcpy(e1.components["Position"].data() + 4, &p1.y, 4);
    std::memcpy(e1.components["Position"].data() + 8, &p1.z, 4);
    snap1.entities.push_back(e1);
    client.applySnapshot(snap1, g_clientRegistry);

    // Update with new position.
    fm::ReplicationSnapshot snap2;
    fm::ReplicationSnapshot::ReplicatedEntityEntry e2;
    e2.networkId = 200;
    e2.spawned = true;
    e2.dirty = true;
    e2.components["Position"] = std::vector<std::uint8_t>(12, 0);
    Position p2{10, 20, 30};
    std::memcpy(e2.components["Position"].data(), &p2.x, 4);
    std::memcpy(e2.components["Position"].data() + 4, &p2.y, 4);
    std::memcpy(e2.components["Position"].data() + 8, &p2.z, 4);
    snap2.entities.push_back(e2);

    auto result = client.applySnapshot(snap2, g_clientRegistry);
    CHECK(result.spawned == 0);
    CHECK(result.updated == 1);

    fm::Entity local = client.getLocalEntity(200);
    auto& pos = g_clientRegistry.get<Position>(local);
    CHECK_NEAR(pos.x, 10.0f, 0.001f);
    CHECK_NEAR(pos.y, 20.0f, 0.001f);
    CHECK_NEAR(pos.z, 30.0f, 0.001f);
}

// ============================================================================
// Client: apply snapshot (destroy)
// ============================================================================
static void test_client_apply_destroy() {
    std::printf("-- Client Apply: Destroy --\n");

    g_clientRegistry.destroyAll();
    fm::NetworkReplicationClient client = setupClientWithRegistry();

    // Spawn.
    fm::ReplicationSnapshot snap1;
    fm::ReplicationSnapshot::ReplicatedEntityEntry e1;
    e1.networkId = 300;
    e1.spawned = true;
    e1.components["Position"] = std::vector<std::uint8_t>(12, 0);
    snap1.entities.push_back(e1);
    client.applySnapshot(snap1, g_clientRegistry);

    CHECK(client.hasEntity(300));

    // Destroy.
    fm::ReplicationSnapshot snap2;
    fm::ReplicationSnapshot::ReplicatedEntityEntry e2;
    e2.networkId = 300;
    e2.destroyed = true;
    snap2.entities.push_back(e2);

    auto result = client.applySnapshot(snap2, g_clientRegistry);
    CHECK(result.destroyed == 1);
    CHECK(!client.hasEntity(300));
    CHECK(client.entityCount() == 0);
}

// ============================================================================
// Full round-trip: server snapshot -> client apply
// ============================================================================
static void test_full_round_trip() {
    std::printf("-- Full Round-Trip --\n");

    // Server side.
    fm::Registry serverReg;
    fm::NetworkReplicator server = setupServer(serverReg);

    // Create entities.
    fm::Entity player = serverReg.create();
    serverReg.add<Position>(player, Position{10.0f, 20.0f, 30.0f});
    serverReg.add<Health>(player, Health{75, 100});
    std::uint32_t playerNetId = server.spawnEntity(player, {"Position", "Health"}, serverReg);

    fm::Entity enemy = serverReg.create();
    serverReg.add<Position>(enemy, Position{-5.0f, 0.0f, 5.0f});
    serverReg.add<Health>(enemy, Health{50, 50});
    std::uint32_t enemyNetId = server.spawnEntity(enemy, {"Position", "Health"}, serverReg);

    // Build snapshot.
    auto snapData = server.buildSnapshot();

    // Serialize and deserialize (simulating network transmission).
    auto wireData = snapData.serialize();
    auto receivedSnap = fm::ReplicationSnapshot::deserialize(wireData);
    CHECK(receivedSnap.entities.size() == 2);

    // Client side.
    g_clientRegistry.destroyAll();
    fm::NetworkReplicationClient client = setupClientWithRegistry();

    auto result = client.applySnapshot(receivedSnap, g_clientRegistry);
    CHECK(result.spawned == 2);

    // Verify player.
    fm::Entity localPlayer = client.getLocalEntity(playerNetId);
    CHECK(g_clientRegistry.has<Position>(localPlayer));
    CHECK(g_clientRegistry.has<Health>(localPlayer));
    auto& playerPos = g_clientRegistry.get<Position>(localPlayer);
    CHECK_NEAR(playerPos.x, 10.0f, 0.001f);
    CHECK_NEAR(playerPos.y, 20.0f, 0.001f);
    CHECK_NEAR(playerPos.z, 30.0f, 0.001f);
    auto& playerHealth = g_clientRegistry.get<Health>(localPlayer);
    CHECK(playerHealth.current == 75);
    CHECK(playerHealth.max == 100);

    // Verify enemy.
    fm::Entity localEnemy = client.getLocalEntity(enemyNetId);
    auto& enemyPos = g_clientRegistry.get<Position>(localEnemy);
    CHECK_NEAR(enemyPos.x, -5.0f, 0.001f);
    auto& enemyHealth = g_clientRegistry.get<Health>(localEnemy);
    CHECK(enemyHealth.current == 50);

    // Update player position on server.
    serverReg.get<Position>(player).x = 99.0f;
    server.markDirty(playerNetId);

    // Build delta snapshot.
    auto deltaData = server.buildSnapshot();
    auto deltaWire = deltaData.serialize();
    auto deltaSnap = fm::ReplicationSnapshot::deserialize(deltaWire);
    CHECK(deltaSnap.entities.size() == 1);  // only dirty entity
    CHECK(deltaSnap.entities[0].networkId == playerNetId);

    // Apply to client.
    auto deltaResult = client.applySnapshot(deltaSnap, g_clientRegistry);
    CHECK(deltaResult.updated == 1);

    auto& updatedPos = g_clientRegistry.get<Position>(localPlayer);
    CHECK_NEAR(updatedPos.x, 99.0f, 0.001f);

    // Destroy enemy.
    server.destroyEntity(enemyNetId);
    auto destroySnap = server.buildSnapshot();
    auto destroyWire = destroySnap.serialize();
    auto destroyReceived = fm::ReplicationSnapshot::deserialize(destroyWire);
    auto destroyResult = client.applySnapshot(destroyReceived, g_clientRegistry);
    CHECK(destroyResult.destroyed == 1);
    CHECK(!client.hasEntity(enemyNetId));
}

// ============================================================================
// Network ID mapping
// ============================================================================
static void test_network_id_mapping() {
    std::printf("-- Network ID Mapping --\n");

    fm::Registry reg;
    fm::NetworkReplicator server = setupServer(reg);

    fm::Entity e1 = reg.create();
    fm::Entity e2 = reg.create();

    std::uint32_t id1 = server.spawnEntity(e1, {"Position"}, reg);
    std::uint32_t id2 = server.spawnEntity(e2, {"Position"}, reg);

    CHECK(id1 != 0);
    CHECK(id2 != 0);
    CHECK(id1 != id2);

    CHECK(server.getNetworkId(e1) == id1);
    CHECK(server.getNetworkId(e2) == id2);

    CHECK(server.getLocalEntity(id1) == e1);
    CHECK(server.getLocalEntity(id2) == e2);

    // Client mapping.
    g_clientRegistry.destroyAll();
    fm::NetworkReplicationClient client = setupClientWithRegistry();

    fm::ReplicationSnapshot snap;
    fm::ReplicationSnapshot::ReplicatedEntityEntry entry;
    entry.networkId = id1;
    entry.spawned = true;
    entry.components["Position"] = std::vector<std::uint8_t>(12, 0);
    snap.entities.push_back(entry);
    client.applySnapshot(snap, g_clientRegistry);

    fm::Entity local = client.getLocalEntity(id1);
    CHECK(client.getNetworkId(local) == id1);
    CHECK(client.hasEntity(id1));
    CHECK(!client.hasEntity(id2));
}

// ============================================================================
// Multiple snapshots in sequence
// ============================================================================
static void test_sequential_snapshots() {
    std::printf("-- Sequential Snapshots --\n");

    fm::Registry reg;
    fm::NetworkReplicator server = setupServer(reg);

    fm::Entity e = reg.create();
    reg.add<Position>(e, Position{0, 0, 0});
    std::uint32_t netId = server.spawnEntity(e, {"Position"}, reg);

    g_clientRegistry.destroyAll();
    fm::NetworkReplicationClient client = setupClientWithRegistry();

    // Apply 10 snapshots, moving the entity each time.
    for (int i = 0; i < 10; ++i) {
        reg.get<Position>(e).x = static_cast<float>(i);
        server.markDirty(netId);

        auto snap = server.buildSnapshot();
        auto wire = snap.serialize();
        auto received = fm::ReplicationSnapshot::deserialize(wire);
        client.applySnapshot(received, g_clientRegistry);

        fm::Entity local = client.getLocalEntity(netId);
        CHECK_NEAR(g_clientRegistry.get<Position>(local).x,
                   static_cast<float>(i), 0.001f);
    }

    CHECK(client.entityCount() == 1);
    CHECK(server.entityCount() == 1);
}

// ============================================================================
// Client clear
// ============================================================================
static void test_client_clear() {
    std::printf("-- Client Clear --\n");

    g_clientRegistry.destroyAll();
    fm::NetworkReplicationClient client = setupClientWithRegistry();

    // Spawn 3 entities.
    fm::ReplicationSnapshot snap;
    for (std::uint32_t i = 0; i < 3; ++i) {
        fm::ReplicationSnapshot::ReplicatedEntityEntry e;
        e.networkId = i + 1;
        e.spawned = true;
        e.components["Position"] = std::vector<std::uint8_t>(12, 0);
        snap.entities.push_back(e);
    }
    client.applySnapshot(snap, g_clientRegistry);
    CHECK(client.entityCount() == 3);

    // Clear.
    client.clear(g_clientRegistry);
    CHECK(client.entityCount() == 0);
    CHECK(g_clientRegistry.aliveCount() == 0);
}

int main() {
    std::printf("=== Server Replication Tests (Step 31c) ===\n\n");

    test_snapshot_serialization();
    test_server_spawn_snapshot();
    test_delta_compression();
    test_server_destroy();
    test_client_apply_spawn();
    test_client_apply_update();
    test_client_apply_destroy();
    test_full_round_trip();
    test_network_id_mapping();
    test_sequential_snapshots();
    test_client_clear();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
