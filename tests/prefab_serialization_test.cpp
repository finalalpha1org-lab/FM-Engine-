// ============================================================================
// FM Engine — Prefab Serialization & Instantiation Test (Step 18r)
// ----------------------------------------------------------------------------
// Tests the Prefab struct's toJson/fromJson serialization, the Scene's
// registerPrefab/instantiatePrefab/serializePrefabs/deserializePrefabs API,
// and full round-trip (save → clear → load → instantiate).
// ============================================================================

#include "ecs/Scene.h"
#include "core/JSON.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

int main() {
    std::printf("=== Prefab Serialization 18r ===\n");

    // ---- Create and register prefabs ----
    SECTION("Register Prefabs");

    fm::Scene scene;

    // Prefab 1: simple transform.
    fm::Scene::Prefab prefab1;
    prefab1.name = "Enemy";
    prefab1.transform.position = fm::Vec3(10.0f, 5.0f, 0.0f);
    prefab1.transform.rotation = fm::Quat(0.0f, 0.0f, 0.0f, 1.0f);
    prefab1.transform.scale = fm::Vec3(2.0f, 2.0f, 2.0f);
    prefab1.tag = "enemy";
    prefab1.displayName = "Enemy NPC";
    scene.registerPrefab("Enemy", prefab1);

    // Prefab 2: with camera.
    fm::Scene::Prefab prefab2;
    prefab2.name = "MainCamera";
    prefab2.transform.position = fm::Vec3(0.0f, 10.0f, 5.0f);
    prefab2.hasCamera = true;
    scene.registerPrefab("MainCamera", prefab2);

    // Prefab 3: with skeleton + animator.
    fm::Scene::Prefab prefab3;
    prefab3.name = "Character";
    prefab3.transform.position = fm::Vec3(0.0f, 0.0f, 0.0f);
    prefab3.hasSkeleton = true;
    prefab3.hasAnimator = true;
    scene.registerPrefab("Character", prefab3);

    CHECK(scene.hasPrefab("Enemy"), "Has prefab 'Enemy'");
    CHECK(scene.hasPrefab("MainCamera"), "Has prefab 'MainCamera'");
    CHECK(scene.hasPrefab("Character"), "Has prefab 'Character'");
    CHECK(!scene.hasPrefab("Nonexistent"), "Does not have nonexistent prefab");
    CHECK(scene.prefabCount() == 3, "Prefab count is 3");

    // ---- Query prefabs ----
    SECTION("Query Prefabs");

    auto* e = scene.getPrefab("Enemy");
    CHECK(e != nullptr, "Get prefab 'Enemy'");
    if (e) {
        CHECK(e->name == "Enemy", "Prefab name is 'Enemy'");
        CHECK(std::abs(e->transform.position.x - 10.0f) < 0.001f, "Prefab position.x is 10.0");
        CHECK(std::abs(e->transform.position.y - 5.0f) < 0.001f, "Prefab position.y is 5.0");
        CHECK(std::abs(e->transform.scale.x - 2.0f) < 0.001f, "Prefab scale.x is 2.0");
        CHECK(e->tag == "enemy", "Prefab tag is 'enemy'");
        CHECK(e->displayName == "Enemy NPC", "Prefab displayName is 'Enemy NPC'");
        CHECK(!e->hasCamera, "Prefab 'Enemy' has no camera");
        CHECK(!e->hasSkeleton, "Prefab 'Enemy' has no skeleton");
    }

    auto names = scene.prefabNames();
    CHECK(names.size() == 3, "Prefab names count is 3");
    bool hasEnemy = false, hasCam = false, hasChar = false;
    for (const auto& n : names) {
        if (n == "Enemy") hasEnemy = true;
        if (n == "MainCamera") hasCam = true;
        if (n == "Character") hasChar = true;
    }
    CHECK(hasEnemy, "Prefab names include 'Enemy'");
    CHECK(hasCam, "Prefab names include 'MainCamera'");
    CHECK(hasChar, "Prefab names include 'Character'");

    // ---- Instantiate prefabs ----
    SECTION("Instantiate Prefabs");

    fm::Entity enemyEntity = scene.instantiatePrefab("Enemy");
    CHECK(scene.isAlive(enemyEntity), "Instantiated 'Enemy' entity is alive");
    CHECK(std::abs(scene.getTransform(enemyEntity).position.x - 10.0f) < 0.001f,
          "Instantiated enemy position.x is 10.0");
    CHECK(std::abs(scene.getTransform(enemyEntity).position.y - 5.0f) < 0.001f,
          "Instantiated enemy position.y is 5.0");
    CHECK(std::abs(scene.getTransform(enemyEntity).scale.x - 2.0f) < 0.001f,
          "Instantiated enemy scale.x is 2.0");
    CHECK(scene.hasTag("enemy"), "Instantiated enemy has tag 'enemy'");
    CHECK(scene.hasName("Enemy NPC"), "Instantiated enemy has name 'Enemy NPC'");

    fm::Entity camEntity = scene.instantiatePrefab("MainCamera");
    CHECK(scene.isAlive(camEntity), "Instantiated 'MainCamera' entity is alive");
    CHECK(scene.hasCamera(camEntity), "Instantiated camera has camera component");
    CHECK(std::abs(scene.getTransform(camEntity).position.y - 10.0f) < 0.001f,
          "Instantiated camera position.y is 10.0");

    fm::Entity charEntity = scene.instantiatePrefab("Character");
    CHECK(scene.isAlive(charEntity), "Instantiated 'Character' entity is alive");
    CHECK(scene.hasSkeleton(charEntity), "Instantiated character has skeleton");
    CHECK(scene.hasAnimator(charEntity), "Instantiated character has animator");

    // Instantiate nonexistent prefab.
    fm::Entity badEntity = scene.instantiatePrefab("Nonexistent");
    CHECK(!badEntity.isValid(), "Instantiated nonexistent prefab returns invalid entity");

    // ---- Prefab toJson / fromJson ----
    SECTION("Prefab JSON Serialization");

    fm::Scene::Prefab testPrefab;
    testPrefab.name = "TestPrefab";
    testPrefab.transform.position = fm::Vec3(1.0f, 2.0f, 3.0f);
    testPrefab.transform.rotation = fm::Quat(0.1f, 0.2f, 0.3f, 0.9f);
    testPrefab.transform.scale = fm::Vec3(1.5f, 2.0f, 2.5f);
    testPrefab.hasCamera = true;
    testPrefab.hasSkeleton = true;
    testPrefab.tag = "test";
    testPrefab.displayName = "Test Object";

    fm::JSONValue json = testPrefab.toJson();
    CHECK(json.find("name") != nullptr, "Prefab JSON has 'name'");
    CHECK(json.find("position") != nullptr, "Prefab JSON has 'position'");
    CHECK(json.find("rotation") != nullptr, "Prefab JSON has 'rotation'");
    CHECK(json.find("scale") != nullptr, "Prefab JSON has 'scale'");
    CHECK(json.find("hasCamera") != nullptr, "Prefab JSON has 'hasCamera'");
    CHECK(json.find("hasSkeleton") != nullptr, "Prefab JSON has 'hasSkeleton'");
    CHECK(json.find("tag") != nullptr, "Prefab JSON has 'tag'");
    CHECK(json.find("displayName") != nullptr, "Prefab JSON has 'displayName'");

    // Round-trip via fromJson.
    fm::Scene::Prefab restored;
    bool ok = restored.fromJson(json);
    CHECK(ok, "fromJson succeeds");
    CHECK(restored.name == "TestPrefab", "Restored name is 'TestPrefab'");
    CHECK(std::abs(restored.transform.position.x - 1.0f) < 0.001f,
          "Restored position.x is 1.0");
    CHECK(std::abs(restored.transform.position.y - 2.0f) < 0.001f,
          "Restored position.y is 2.0");
    CHECK(std::abs(restored.transform.position.z - 3.0f) < 0.001f,
          "Restored position.z is 3.0");
    CHECK(std::abs(restored.transform.rotation.x - 0.1f) < 0.001f,
          "Restored rotation.x is 0.1");
    CHECK(std::abs(restored.transform.scale.z - 2.5f) < 0.001f,
          "Restored scale.z is 2.5");
    CHECK(restored.hasCamera, "Restored hasCamera is true");
    CHECK(restored.hasSkeleton, "Restored hasSkeleton is true");
    CHECK(!restored.hasAnimator, "Restored hasAnimator is false");
    CHECK(restored.tag == "test", "Restored tag is 'test'");
    CHECK(restored.displayName == "Test Object", "Restored displayName is 'Test Object'");

    // ---- Scene serializePrefabs / deserializePrefabs ----
    SECTION("Scene Prefab Serialization");

    std::string serialized = scene.serializePrefabs();
    CHECK(!serialized.empty(), "serializePrefabs returns non-empty string");
    CHECK(serialized.find("Enemy") != std::string::npos, "Serialized contains 'Enemy'");
    CHECK(serialized.find("MainCamera") != std::string::npos, "Serialized contains 'MainCamera'");
    CHECK(serialized.find("Character") != std::string::npos, "Serialized contains 'Character'");

    // Full round-trip: serialize → clear → deserialize → verify.
    fm::Scene scene2;
    bool loaded = scene2.deserializePrefabs(serialized);
    CHECK(loaded, "deserializePrefabs succeeds");
    CHECK(scene2.hasPrefab("Enemy"), "Round-trip: has prefab 'Enemy'");
    CHECK(scene2.hasPrefab("MainCamera"), "Round-trip: has prefab 'MainCamera'");
    CHECK(scene2.hasPrefab("Character"), "Round-trip: has prefab 'Character'");
    CHECK(scene2.prefabCount() == 3, "Round-trip: prefab count is 3");

    // Verify round-trip data integrity.
    auto* rtEnemy = scene2.getPrefab("Enemy");
    CHECK(rtEnemy != nullptr, "Round-trip: get prefab 'Enemy'");
    if (rtEnemy) {
        CHECK(rtEnemy->name == "Enemy", "Round-trip: enemy name correct");
        CHECK(std::abs(rtEnemy->transform.position.x - 10.0f) < 0.001f,
              "Round-trip: enemy position.x correct");
        CHECK(std::abs(rtEnemy->transform.scale.x - 2.0f) < 0.001f,
              "Round-trip: enemy scale.x correct");
        CHECK(rtEnemy->tag == "enemy", "Round-trip: enemy tag correct");
        CHECK(rtEnemy->displayName == "Enemy NPC", "Round-trip: enemy displayName correct");
    }

    auto* rtCam = scene2.getPrefab("MainCamera");
    CHECK(rtCam != nullptr, "Round-trip: get prefab 'MainCamera'");
    if (rtCam) {
        CHECK(rtCam->hasCamera, "Round-trip: camera has camera flag");
        CHECK(std::abs(rtCam->transform.position.y - 10.0f) < 0.001f,
              "Round-trip: camera position.y correct");
    }

    auto* rtChar = scene2.getPrefab("Character");
    CHECK(rtChar != nullptr, "Round-trip: get prefab 'Character'");
    if (rtChar) {
        CHECK(rtChar->hasSkeleton, "Round-trip: character has skeleton flag");
        CHECK(rtChar->hasAnimator, "Round-trip: character has animator flag");
    }

    // ---- Instantiate from deserialized prefabs ----
    SECTION("Instantiate from Deserialized Prefabs");

    fm::Entity rtEnemyEntity = scene2.instantiatePrefab("Enemy");
    CHECK(scene2.isAlive(rtEnemyEntity), "Deserialized enemy instantiates");
    CHECK(std::abs(scene2.getTransform(rtEnemyEntity).position.x - 10.0f) < 0.001f,
          "Deserialized enemy position.x is 10.0");

    fm::Entity rtCamEntity = scene2.instantiatePrefab("MainCamera");
    CHECK(scene2.hasCamera(rtCamEntity), "Deserialized camera instantiates with camera");

    fm::Entity rtCharEntity = scene2.instantiatePrefab("Character");
    CHECK(scene2.hasSkeleton(rtCharEntity), "Deserialized character instantiates with skeleton");
    CHECK(scene2.hasAnimator(rtCharEntity), "Deserialized character instantiates with animator");

    // ---- Invalid JSON ----
    SECTION("Invalid JSON");

    fm::Scene scene3;
    CHECK(!scene3.deserializePrefabs("not json"), "deserializePrefabs fails on invalid JSON");
    CHECK(!scene3.deserializePrefabs("{\"wrong\":1}"), "deserializePrefabs fails on wrong key");
    CHECK(!scene3.deserializePrefabs("{\"prefabs\":\"not array\"}"),
          "deserializePrefabs fails on non-array prefabs");

    // ---- Multiple instantiations ----
    SECTION("Multiple Instantiations");

    fm::Scene scene4;
    fm::Scene::Prefab p;
    p.name = "SpawnPoint";
    p.transform.position = fm::Vec3(5.0f, 0.0f, 5.0f);
    p.tag = "spawn";
    scene4.registerPrefab("SpawnPoint", p);

    fm::Entity e1 = scene4.instantiatePrefab("SpawnPoint");
    fm::Entity e2 = scene4.instantiatePrefab("SpawnPoint");
    fm::Entity e3 = scene4.instantiatePrefab("SpawnPoint");

    CHECK(scene4.isAlive(e1) && scene4.isAlive(e2) && scene4.isAlive(e3),
          "Three instantiations are all alive");
    CHECK(e1.index != e2.index, "e1 and e2 have different indices");
    CHECK(e2.index != e3.index, "e2 and e3 have different indices");
    CHECK(e1.index != e3.index, "e1 and e3 have different indices");
    CHECK(std::abs(scene4.getTransform(e1).position.x - 5.0f) < 0.001f,
          "e1 position.x is 5.0");
    CHECK(std::abs(scene4.getTransform(e2).position.x - 5.0f) < 0.001f,
          "e2 position.x is 5.0");
    CHECK(std::abs(scene4.getTransform(e3).position.x - 5.0f) < 0.001f,
          "e3 position.x is 5.0");

    // ---- Summary ----
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
