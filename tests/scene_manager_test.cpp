// ============================================================================
// FM Engine — SceneManager Test (Step 27d)
// ----------------------------------------------------------------------------
// Tests scene lifecycle management: create/destroy scenes, active scene
// switching, load/save from JSON, scene transitions, callbacks, and
// metadata.
// ============================================================================

#include "ecs/SceneManager.h"
#include "ecs/Scene.h"
#include "shared/SceneFormat.h"

#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static void test_create_scene() {
    SECTION("SceneManager: Create Scene");
    fm::SceneManager mgr;
    fm::Scene* scene = mgr.createScene("Level1", "Level 1");
    CHECK(scene != nullptr, "createScene returns non-null");
    CHECK(mgr.hasScene("Level1"), "Scene exists after create");
    CHECK(mgr.count() == 1, "Count = 1 after create");
    CHECK(mgr.activeName() == "Level1", "Created scene is active");

    // Creating duplicate name returns nullptr.
    fm::Scene* dup = mgr.createScene("Level1");
    CHECK(dup == nullptr, "Duplicate scene name returns nullptr");
    CHECK(mgr.count() == 1, "Count still = 1 for duplicate");
}

static void test_create_inactive() {
    SECTION("SceneManager: Create Inactive");
    fm::SceneManager mgr;
    fm::Scene* active = mgr.createScene("Active");
    fm::Scene* inactive = mgr.createInactiveScene("Inactive");

    CHECK(inactive != nullptr, "createInactiveScene returns non-null");
    CHECK(mgr.count() == 2, "Count = 2 after inactive create");
    CHECK(mgr.activeName() == "Active", "Active scene unchanged");
}

static void test_set_active() {
    SECTION("SceneManager: Set Active");
    fm::SceneManager mgr;
    mgr.createScene("A");
    mgr.createInactiveScene("B");

    CHECK(mgr.activeName() == "A", "Initial active is A");

    bool ok = mgr.setActive("B");
    CHECK(ok, "setActive returns true");
    CHECK(mgr.activeName() == "B", "Active switched to B");

    // setActive on nonexistent scene.
    CHECK(!mgr.setActive("Nonexistent"), "setActive nonexistent returns false");
}

static void test_destroy_scene() {
    SECTION("SceneManager: Destroy Scene");
    fm::SceneManager mgr;
    mgr.createScene("A");
    mgr.createInactiveScene("B");

    bool ok = mgr.destroyScene("B");
    CHECK(ok, "destroyScene returns true");
    CHECK(mgr.count() == 1, "Count = 1 after destroy");
    CHECK(!mgr.hasScene("B"), "B no longer exists");

    // Destroying active scene picks another.
    ok = mgr.destroyScene("A");
    CHECK(ok, "Destroy active scene returns true");
    CHECK(mgr.count() == 0, "Count = 0 after destroying all");
    CHECK(mgr.activeName().empty(), "Active name empty after destroying all");

    // Destroying nonexistent.
    CHECK(!mgr.destroyScene("Nonexistent"), "Destroy nonexistent returns false");
}

static void test_clear() {
    SECTION("SceneManager: Clear");
    fm::SceneManager mgr;
    mgr.createScene("A");
    mgr.createInactiveScene("B");
    mgr.createInactiveScene("C");

    mgr.clear();
    CHECK(mgr.count() == 0, "Count = 0 after clear");
    CHECK(mgr.activeName().empty(), "Active name empty after clear");
}

static void test_get_scene() {
    SECTION("SceneManager: Get Scene");
    fm::SceneManager mgr;
    mgr.createScene("Test");

    fm::Scene* s = mgr.getScene("Test");
    CHECK(s != nullptr, "getScene returns non-null");
    CHECK(mgr.getScene("Missing") == nullptr, "getScene missing returns nullptr");

    const fm::SceneManager& cmgr = mgr;
    CHECK(cmgr.getScene("Test") != nullptr, "Const getScene returns non-null");
}

static void test_scene_names() {
    SECTION("SceneManager: Scene Names");
    fm::SceneManager mgr;
    mgr.createScene("zeta");
    mgr.createInactiveScene("alpha");
    mgr.createInactiveScene("mid");

    auto names = mgr.sceneNames();
    CHECK(names.size() == 3, "3 scene names");
    CHECK(names[0] == "alpha", "First name is alpha (sorted)");
    CHECK(names[2] == "zeta", "Last name is zeta (sorted)");
}

static void test_scene_meta() {
    SECTION("SceneManager: Scene Meta");
    fm::SceneManager mgr;
    fm::Scene* s = mgr.createScene("Meta1");
    s->createEntity();
    s->createEntity();
    mgr.createInactiveScene("Meta2");

    auto metas = mgr.sceneMeta();
    CHECK(metas.size() == 2, "2 scene metas");
    bool found1 = false, found2 = false;
    for (const auto& m : metas) {
        if (m.name == "Meta1") {
            found1 = true;
            CHECK(m.entityCount == 2, "Meta1 has 2 entities");
            CHECK(m.isActive, "Meta1 is active");
        }
        if (m.name == "Meta2") {
            found2 = true;
            CHECK(!m.isActive, "Meta2 is not active");
        }
    }
    CHECK(found1 && found2, "Both scenes found in meta");

    // getMeta for specific scene.
    auto m1 = mgr.getMeta("Meta1");
    CHECK(m1.name == "Meta1", "getMeta name correct");
    CHECK(m1.entityCount == 2, "getMeta entity count correct");

    // getMeta for nonexistent.
    auto missing = mgr.getMeta("Nonexistent");
    CHECK(missing.name.empty(), "getMeta nonexistent returns empty");
}

static void test_save_load_json() {
    SECTION("SceneManager: Save/Load JSON");
    fm::SceneManager mgr;
    fm::Scene* s = mgr.createScene("SaveTest");

    // Add entities with transforms.
    fm::Entity e1 = s->createEntity();
    s->getTransform(e1).position = fm::Vec3(1, 2, 3);
    fm::Entity e2 = s->createEntity();
    s->getTransform(e2).position = fm::Vec3(-1, -2, -3);

    // Save to JSON.
    std::string json;
    bool saved = mgr.saveSceneToJson("SaveTest", json);
    CHECK(saved, "saveSceneToJson returns true");
    CHECK(!json.empty(), "Saved JSON is non-empty");
    CHECK(json.find("entities") != std::string::npos, "JSON contains entities");

    // Load into a new scene.
    fm::SceneManager mgr2;
    bool loaded = mgr2.loadSceneFromJson("Loaded", json);
    CHECK(loaded, "loadSceneFromJson returns true");
    CHECK(mgr2.hasScene("Loaded"), "Loaded scene exists");

    fm::Scene* loadedScene = mgr2.getScene("Loaded");
    CHECK(loadedScene != nullptr, "Loaded scene is accessible");
    CHECK(loadedScene->entityCount() == 2, "Loaded scene has 2 entities");

    // Verify positions.
    bool found1 = false, found2 = false;
    loadedScene->forEachEntity([&](const fm::Entity& e, const fm::Transform& t) {
        if (t.position == fm::Vec3(1, 2, 3)) found1 = true;
        if (t.position == fm::Vec3(-1, -2, -3)) found2 = true;
    });
    CHECK(found1, "Loaded entity 1 has correct position");
    CHECK(found2, "Loaded entity 2 has correct position");
}

static void test_save_active_json() {
    SECTION("SceneManager: Save Active JSON");
    fm::SceneManager mgr;
    fm::Scene* s = mgr.createScene("Active");
    s->createEntity();

    std::string json;
    bool saved = mgr.saveActiveSceneToJson(json);
    CHECK(saved, "saveActiveSceneToJson returns true");
    CHECK(!json.empty(), "Active JSON is non-empty");

    // No active scene.
    fm::SceneManager mgr2;
    std::string empty;
    CHECK(!mgr2.saveActiveSceneToJson(empty), "saveActiveSceneToJson no active returns false");
}

static void test_transition_instant() {
    SECTION("SceneManager: Transition Instant");
    fm::SceneManager mgr;
    mgr.createScene("A");
    mgr.createInactiveScene("B");

    bool started = mgr.transitionTo("B", fm::TransitionType::Instant, 0.0f);
    CHECK(started, "transitionTo returns true");
    CHECK(mgr.isTransitioning(), "Transition is in progress (instant)");

    // Update with delta time — instant transition completes immediately.
    bool still = mgr.updateTransition(0.016f);
    CHECK(!still, "Instant transition completes immediately");
    CHECK(mgr.activeName() == "B", "Active scene switched to B after transition");
    CHECK(!mgr.isTransitioning(), "No transition after completion");
}

static void test_transition_fade() {
    SECTION("SceneManager: Transition Fade");
    fm::SceneManager mgr;
    mgr.createScene("A");
    mgr.createInactiveScene("B");

    mgr.transitionTo("B", fm::TransitionType::Fade, 1.0f);
    CHECK(mgr.isTransitioning(), "Fade transition in progress");

    // Advance 0.5 seconds — still in progress.
    bool still = mgr.updateTransition(0.5f);
    CHECK(still, "Fade still in progress at 0.5s");

    const fm::SceneTransition* t = mgr.currentTransition();
    CHECK(t != nullptr, "Transition object exists");
    CHECK(t->progress > 0.0f, "Progress > 0 at 0.5s");
    CHECK(t->progress < 1.0f, "Progress < 1 at 0.5s");

    // Advance remaining 0.5 seconds — completes.
    still = mgr.updateTransition(0.5f);
    CHECK(!still, "Fade completed after full duration");
    CHECK(mgr.activeName() == "B", "Active switched to B after fade");
    CHECK(!mgr.isTransitioning(), "No transition after fade complete");
}

static void test_transition_crossfade() {
    SECTION("SceneManager: Transition Crossfade");
    fm::SceneManager mgr;
    mgr.createScene("A");
    mgr.createInactiveScene("B");

    mgr.transitionTo("B", fm::TransitionType::Crossfade, 2.0f);
    CHECK(mgr.isTransitioning(), "Crossfade in progress");

    // Advance 1 second.
    bool still = mgr.updateTransition(1.0f);
    CHECK(still, "Crossfade still in progress at 1s");

    // Advance 1 more second — completes.
    still = mgr.updateTransition(1.0f);
    CHECK(!still, "Crossfade completed after 2s");
    CHECK(mgr.activeName() == "B", "Active switched to B after crossfade");
}

static void test_transition_create_target() {
    SECTION("SceneManager: Transition Creates Target");
    fm::SceneManager mgr;
    mgr.createScene("A");

    // Target doesn't exist yet — transition should create it.
    bool started = mgr.transitionTo("NewScene", fm::TransitionType::Instant, 0.0f);
    CHECK(started, "transitionTo creates missing target");
    CHECK(mgr.hasScene("NewScene"), "Target scene created by transition");

    mgr.updateTransition(0.016f);
    CHECK(mgr.activeName() == "NewScene", "Active switched to new scene");
}

static void test_transition_cancel() {
    SECTION("SceneManager: Transition Cancel");
    fm::SceneManager mgr;
    mgr.createScene("A");
    mgr.createInactiveScene("B");

    mgr.transitionTo("B", fm::TransitionType::Fade, 1.0f);
    CHECK(mgr.isTransitioning(), "Fade in progress");

    mgr.cancelTransition();
    CHECK(!mgr.isTransitioning(), "Transition cancelled");
    CHECK(mgr.activeName() == "A", "Active unchanged after cancel");
}

static void test_transition_no_active() {
    SECTION("SceneManager: Transition From No Active");
    fm::SceneManager mgr;
    mgr.createInactiveScene("B");

    mgr.transitionTo("B", fm::TransitionType::Instant, 0.0f);
    mgr.updateTransition(0.016f);
    CHECK(mgr.activeName() == "B", "Active set to B after transition from no active");
}

static void test_callbacks() {
    SECTION("SceneManager: Callbacks");
    fm::SceneManager mgr;

    int createCount = 0;
    int destroyCount = 0;
    int changeCount = 0;
    std::string lastFrom, lastTo;

    mgr.setOnSceneCreated([&](const std::string& name) { ++createCount; });
    mgr.setOnSceneDestroyed([&](const std::string& name) { ++destroyCount; });
    mgr.setOnSceneChanged([&](const std::string& from, const std::string& to) {
        ++changeCount;
        lastFrom = from;
        lastTo = to;
    });

    mgr.createScene("A");
    CHECK(createCount == 1, "SceneCreated called once");
    CHECK(changeCount == 1, "SceneChanged called once (create)");

    mgr.createInactiveScene("B");
    CHECK(createCount == 2, "SceneCreated called twice");

    mgr.setActive("B");
    CHECK(changeCount == 2, "SceneChanged called on setActive");
    CHECK(lastFrom == "A", "Last from = A");
    CHECK(lastTo == "B", "Last to = B");

    mgr.destroyScene("A");
    CHECK(destroyCount == 1, "SceneDestroyed called once");
    CHECK(changeCount == 3, "SceneChanged called on destroy");
}

static void test_add_existing_scene() {
    SECTION("SceneManager: Add Existing Scene");
    fm::SceneManager mgr;

    fm::Scene scene;
    scene.createEntity();

    fm::Scene* s = mgr.addExistingScene("Existing", "Existing Scene", std::move(scene));
    CHECK(s != nullptr, "addExistingScene returns non-null");
    CHECK(mgr.hasScene("Existing"), "Existing scene added");
    CHECK(s->entityCount() == 1, "Existing scene has 1 entity");

    // Duplicate name returns nullptr.
    fm::Scene scene2;
    fm::Scene* dup = mgr.addExistingScene("Existing", "", std::move(scene2));
    CHECK(dup == nullptr, "Duplicate addExistingScene returns nullptr");
}

static void test_multiple_scenes() {
    SECTION("SceneManager: Multiple Scenes");
    fm::SceneManager mgr;
    mgr.createScene("Level1");
    mgr.createInactiveScene("Level2");
    mgr.createInactiveScene("Level3");
    mgr.createInactiveScene("Level4");

    CHECK(mgr.count() == 4, "4 scenes total");

    mgr.setActive("Level2");
    CHECK(mgr.activeName() == "Level2", "Active is Level2");

    // Add entities to different scenes independently.
    mgr.getScene("Level1")->createEntity();
    mgr.getScene("Level1")->createEntity();
    mgr.getScene("Level2")->createEntity();

    CHECK(mgr.getScene("Level1")->entityCount() == 2, "Level1 has 2 entities");
    CHECK(mgr.getScene("Level2")->entityCount() == 1, "Level2 has 1 entity");
    CHECK(mgr.getScene("Level3")->entityCount() == 0, "Level3 has 0 entities");
}

int main() {
    std::printf("=== SceneManager Step 27d ===\n");

    test_create_scene();
    test_create_inactive();
    test_set_active();
    test_destroy_scene();
    test_clear();
    test_get_scene();
    test_scene_names();
    test_scene_meta();
    test_save_load_json();
    test_save_active_json();
    test_transition_instant();
    test_transition_fade();
    test_transition_crossfade();
    test_transition_create_target();
    test_transition_cancel();
    test_transition_no_active();
    test_callbacks();
    test_add_existing_scene();
    test_multiple_scenes();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
