// ============================================================================
// Option N: ECS Archetype Optimization — Tests
// ============================================================================

#include "ecs/ArchetypeStore.h"
#include "core/Assert.h"

#include <cstdio>
using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

// Test component types.
struct Position { Vec3 p{0.0f, 0.0f, 0.0f}; };
struct Velocity { Vec3 v{0.0f, 0.0f, 0.0f}; };
struct Health { float h{100.0f}; };
struct Name { std::string n; };

int main() {
    // ---- Basic entity creation ----
    ArchetypeStore store(2);  // Small chunk capacity for testing.
    Entity e1 = store.createEntity();
    CHECK(store.isAlive(e1));
    CHECK(store.aliveCount() == 1);
    CHECK(store.archetypeCount() == 1);  // Empty archetype.

    Entity e2 = store.createEntity();
    Entity e3 = store.createEntity();
    CHECK(store.aliveCount() == 3);

    // ---- Component add/get ----
    store.addComponent<Position>(e1, Position{Vec3(1.0f, 2.0f, 3.0f)});
    store.addComponent<Health>(e1, Health{80.0f});
    CHECK(store.hasComponent<Position>(e1));
    CHECK(store.hasComponent<Health>(e1));
    CHECK(!store.hasComponent<Velocity>(e1));
    CHECK(store.getComponent<Position>(e1).p.x == 1.0f);
    CHECK(store.getComponent<Health>(e1).h == 80.0f);

    // Archetype count should increase (entity moved to new archetype).
    CHECK(store.archetypeCount() >= 2);

    // ---- Different entities with different components ----
    store.addComponent<Position>(e2, Position{Vec3(10.0f, 20.0f, 30.0f)});
    store.addComponent<Velocity>(e2, Velocity{Vec3(1.0f, 0.0f, 0.0f)});
    store.addComponent<Health>(e2, Health{50.0f});
    CHECK(store.hasComponent<Position>(e2));
    CHECK(store.hasComponent<Velocity>(e2));
    CHECK(store.hasComponent<Health>(e2));

    // e1 and e2 should have different archetypes (different component sets).
    CHECK(store.getEntityKey(e1) != store.getEntityKey(e2));

    // ---- Component update ----
    store.getComponent<Health>(e1) = Health{55.0f};
    CHECK(store.getComponent<Health>(e1).h == 55.0f);

    // ---- Component removal ----
    store.removeComponent<Health>(e1);
    CHECK(!store.hasComponent<Health>(e1));
    CHECK(store.hasComponent<Position>(e1));  // Position should remain.

    // ---- Entity destruction ----
    store.destroyEntity(e1);
    CHECK(!store.isAlive(e1));
    CHECK(store.aliveCount() == 2);

    // Destroyed entity should not have components.
    CHECK(!store.hasComponent<Position>(e1));

    // ---- Query: entities with Position only ----
    Entity e4 = store.createEntity();
    store.addComponent<Position>(e4, Position{Vec3(5.0f, 5.0f, 5.0f)});

    // Query for Position-only entities.
    int posOnlyCount = 0;
    store.query<Position>([&](Entity e, Position& p) {
        (void)p;
        ++posOnlyCount;
    });
    CHECK(posOnlyCount >= 2);  // e2 and e4 have Position.

    // ---- Query: entities with Position + Health ----
    Entity e5 = store.createEntity();
    store.addComponent<Position>(e5, Position{Vec3(100.0f, 100.0f, 100.0f)});
    store.addComponent<Health>(e5, Health{200.0f});

    int posHealthCount = 0;
    Vec3 foundPos;
    store.query<Position, Health>([&](Entity e, Position& p, Health& h) {
        ++posHealthCount;
        if (h.h == 200.0f) {
            foundPos = p.p;
        }
    });
    CHECK(posHealthCount >= 2);  // e2 and e5.
    CHECK(foundPos.x == 100.0f);
    CHECK(foundPos.y == 100.0f);
    CHECK(foundPos.z == 100.0f);

    // ---- Count ----
    std::size_t posCount = store.count<Position>();
    CHECK(posCount >= 3);
    std::size_t posHealthCount2 = store.count<Position, Health>();
    CHECK(posHealthCount2 >= 2);
    std::size_t velCount = store.count<Velocity>();
    CHECK(velCount >= 1);

    // ---- ForEach ----
    int totalCount = 0;
    store.forEach([&](Entity e) {
        (void)e;
        ++totalCount;
    });
    CHECK(totalCount == static_cast<int>(store.aliveCount()));

    // ---- Chunk splitting ----
    ArchetypeStore store2(2);  // Capacity = 2.
    Entity entities[5];
    for (int i = 0; i < 5; ++i) {
        entities[i] = store2.createEntity();
        store2.addComponent<Position>(entities[i],
            Position{Vec3(static_cast<float>(i), 0.0f, 0.0f)});
    }
    // Should have created multiple chunks.
    auto it = store2.entitiesInArchetype(store2.getEntityKey(entities[0]));
    CHECK(it.size() == 5);

    // ---- EntityBuffer: deferred destroy ----
    ArchetypeStore store3(4);
    Entity d1 = store3.createEntity();
    Entity d2 = store3.createEntity();
    store3.addComponent<Position>(d1, Position{Vec3(1.0f, 0.0f, 0.0f)});
    store3.addComponent<Position>(d2, Position{Vec3(2.0f, 0.0f, 0.0f)});

    store3.beginBuffer();
    CHECK(store3.isBufferActive());
    store3.deferDestroy(d1);
    CHECK(store3.isAlive(d1));  // Still alive during buffer.
    store3.flushBuffer();
    CHECK(!store3.isAlive(d1));  // Destroyed after flush.
    CHECK(store3.isAlive(d2));
    CHECK(store3.aliveCount() == 1);

    // ---- EntityBuffer: deferred create ----
    int created = 0;
    store3.beginBuffer();
    store3.deferCreate([&]() {
        Entity newE = store3.createEntity();
        store3.addComponent<Position>(newE, Position{Vec3(9.0f, 0.0f, 0.0f)});
        ++created;
    });
    CHECK(created == 0);  // Not created yet.
    store3.flushBuffer();
    CHECK(created == 1);
    CHECK(store3.aliveCount() == 2);

    // ---- Entity generation safety ----
    ArchetypeStore store4(4);
    Entity g1 = store4.createEntity();
    store4.destroyEntity(g1);
    Entity g2 = store4.createEntity();
    // g2 reuses g1's index but with a new generation.
    CHECK(g2.index == g1.index);
    CHECK(g2.generation != g1.generation);
    CHECK(store4.isAlive(g2));
    CHECK(!store4.isAlive(g1));

    // ---- ArchetypeKey operations ----
    ArchetypeKey key;
    key.add(5);
    key.add(3);
    key.add(7);
    key.sortUnique();
    CHECK(key.size() == 3);
    CHECK(key.at(0) == 3);
    CHECK(key.at(1) == 5);
    CHECK(key.at(2) == 7);
    CHECK(key.includes(5));
    CHECK(!key.includes(10));

    key.remove(5);
    CHECK(!key.includes(5));
    CHECK(key.size() == 2);

    // ---- destroyAll ----
    store.destroyAll();
    CHECK(store.aliveCount() == 0);
    CHECK(store.archetypeCount() == 1);  // Only empty archetype remains.

    std::printf("\n=== Option N: ECS Archetype Optimization ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
