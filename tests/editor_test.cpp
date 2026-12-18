// FM Engine — Step 24c: Editor toolkit test.
// Covers: SceneView, EntityInspector, ProfilerPanel, CVarPanel,
// EditorState (play/pause/step + serialization), Editor aggregation.

#include <editor/Editor.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. SceneView — list entities
    // =====================================================================
    {
        Scene scene;
        SceneView view(&scene);

        CHECK(view.entityCount() == 0, "editor: empty scene count");

        Entity e1 = scene.createEntity();
        Entity e2 = scene.createEntity();
        Entity e3 = scene.createEntity();

        CHECK(view.entityCount() == 3, "editor: scene with 3 entities");

        auto entities = view.listEntities();
        CHECK(entities.size() == 3, "editor: list entities size");
        CHECK(entities[0].entity == e1, "editor: first entity matches");
        CHECK(entities[1].entity == e2, "editor: second entity matches");
        CHECK(entities[2].entity == e3, "editor: third entity matches");

        // Check indices
        CHECK(entities[0].index == 0, "editor: entity index 0");
        CHECK(entities[1].index == 1, "editor: entity index 1");
        CHECK(entities[2].index == 2, "editor: entity index 2");

        // entityList
        auto list = view.entityList();
        CHECK(list.size() == 3, "editor: entityList size");
        CHECK(list[0] == e1, "editor: entityList first");
    }

    // =====================================================================
    // 2. SceneView — entity positions
    // =====================================================================
    {
        Scene scene;
        SceneView view(&scene);

        Entity e = scene.createEntity();
        scene.getTransform(e).position = Vec3{10.0f, 20.0f, 30.0f};

        auto entities = view.listEntities();
        CHECK(entities.size() == 1, "editor: one entity with position");
        CHECK(entities[0].position.x == 10.0f, "editor: position x");
        CHECK(entities[0].position.y == 20.0f, "editor: position y");
        CHECK(entities[0].position.z == 30.0f, "editor: position z");
    }

    // =====================================================================
    // 3. EntityInspector — inspect entity
    // =====================================================================
    {
        Scene scene;
        EntityInspector inspector(&scene);

        Entity e = scene.createEntity();
        scene.getTransform(e).position = Vec3{5.0f, 15.0f, 25.0f};
        scene.getTransform(e).scale = Vec3{2.0f, 2.0f, 2.0f};

        auto info = inspector.inspect(e);
        CHECK(info.valid, "editor: entity valid");
        CHECK(info.entity == e, "editor: entity matches");
        CHECK(info.position.x == 5.0f, "editor: inspector position x");
        CHECK(info.position.y == 15.0f, "editor: inspector position y");
        CHECK(info.position.z == 25.0f, "editor: inspector position z");
        CHECK(info.scale.x == 2.0f, "editor: inspector scale x");
        CHECK(info.hasHierarchy, "editor: inspector has hierarchy");
    }

    // =====================================================================
    // 4. EntityInspector — invalid entity
    // =====================================================================
    {
        Scene scene;
        EntityInspector inspector(&scene);

        Entity e = scene.createEntity();
        scene.destroyEntity(e);

        auto info = inspector.inspect(e);
        CHECK(!info.valid, "editor: destroyed entity invalid");
        CHECK(!inspector.isAlive(e), "editor: destroyed entity not alive");
    }

    // =====================================================================
    // 5. EntityInspector — parent hierarchy
    // =====================================================================
    {
        Scene scene;
        EntityInspector inspector(&scene);

        Entity parent = scene.createEntity();
        Entity child = scene.createEntity();
        scene.getHierarchy(child).parent = parent;

        auto info = inspector.inspect(child);
        CHECK(info.valid, "editor: child valid");
        CHECK(info.parent == parent, "editor: child parent set");
    }

    // =====================================================================
    // 6. ProfilerPanel — snapshot
    // =====================================================================
    {
        Profiler prof;
        ProfilerPanel panel(&prof);

        // Empty profiler
        auto snap = panel.snapshot();
        CHECK(snap.frameCount == 0, "editor: empty profiler frame count");
        CHECK(snap.topScopes.empty(), "editor: empty profiler no scopes");

        // With data
        prof.beginFrame();
        prof.beginScope("physics");
        volatile double x = 0;
        for (int i = 0; i < 50000; ++i) x += i * 0.5;
        prof.endScope();
        prof.beginScope("render");
        for (int i = 0; i < 10000; ++i) x += i * 0.3;
        prof.endScope();
        prof.endFrame();

        snap = panel.snapshot();
        CHECK(snap.frameCount == 1, "editor: profiler frame count after 1 frame");
        CHECK(snap.fps > 0.0, "editor: profiler fps > 0");
        CHECK(snap.frameTime > 0.0, "editor: profiler frame time > 0");
        CHECK(!snap.topScopes.empty(), "editor: profiler has top scopes");
        CHECK(snap.topScopes[0].name == "physics", "editor: physics is hottest");
        CHECK(snap.topScopes[0].percent > 0.0, "editor: scope percent > 0");

        // Format panel
        std::string panelText = panel.formatPanel();
        CHECK(panelText.find("Profiler Panel") != std::string::npos, "editor: panel header");
        CHECK(panelText.find("physics") != std::string::npos, "editor: panel contains physics");
    }

    // =====================================================================
    // 7. ProfilerPanel — null profiler
    // =====================================================================
    {
        ProfilerPanel panel(nullptr);
        auto snap = panel.snapshot();
        CHECK(snap.fps == 0.0, "editor: null profiler fps = 0");
        CHECK(snap.topScopes.empty(), "editor: null profiler no scopes");
    }

    // =====================================================================
    // 8. CVarPanel — snapshot and toggle
    // =====================================================================
    {
        CVarRegistry& reg = CVarRegistry::instance();
        reg.clear();
        reg.registerInt("max_entities", 1000, "Max entities");
        reg.registerFloat("gravity", 9.81, "Gravity");
        reg.registerBool("show_debug", true, "Debug overlay");
        reg.registerString("player_name", "Hero", "Player name");

        CVarPanel panel(&reg);
        auto entries = panel.snapshot();
        CHECK(entries.size() == 4, "editor: cvar panel snapshot size");

        // Find and check each entry
        bool foundInt = false, foundFloat = false, foundBool = false, foundStr = false;
        for (const auto& e : entries) {
            if (e.name == "max_entities") {
                foundInt = true;
                CHECK(e.valueStr == "1000", "editor: cvar int value");
                CHECK(e.isBool == false, "editor: cvar int not bool");
            }
            if (e.name == "gravity") {
                foundFloat = true;
                CHECK(e.valueStr == std::to_string(9.81), "editor: cvar float value");
            }
            if (e.name == "show_debug") {
                foundBool = true;
                CHECK(e.isBool, "editor: cvar bool flagged");
                CHECK(e.boolValue, "editor: cvar bool value true");
                CHECK(e.valueStr == "true", "editor: cvar bool string");
            }
            if (e.name == "player_name") {
                foundStr = true;
                CHECK(e.valueStr == "Hero", "editor: cvar string value");
            }
        }
        CHECK(foundInt, "editor: found int cvar");
        CHECK(foundFloat, "editor: found float cvar");
        CHECK(foundBool, "editor: found bool cvar");
        CHECK(foundStr, "editor: found string cvar");

        // Toggle bool
        CHECK(panel.toggleBool("show_debug"), "editor: toggle bool success");
        CHECK(!reg.getBool("show_debug"), "editor: bool toggled to false");
        CHECK(panel.toggleBool("show_debug"), "editor: toggle bool back");
        CHECK(reg.getBool("show_debug"), "editor: bool toggled back to true");

        // Toggle non-bool
        CHECK(!panel.toggleBool("gravity"), "editor: toggle non-bool fails");
        CHECK(!panel.toggleBool("nonexistent"), "editor: toggle nonexistent fails");

        // Set value
        CHECK(panel.setValue("max_entities", 2000.0), "editor: set int value");
        CHECK(reg.getValue("max_entities") == 2000.0, "editor: int value updated");
        CHECK(panel.setValue("gravity", 3.71), "editor: set float value");
        CHECK(panel.setStringValue("player_name", "Warrior"), "editor: set string value");
        CHECK(reg.getString("player_name") == "Warrior", "editor: string updated");

        // Format panel
        std::string panelText = panel.formatPanel();
        CHECK(panelText.find("CVar Panel") != std::string::npos, "editor: cvar panel header");
        CHECK(panelText.find("max_entities") != std::string::npos, "editor: cvar panel contains name");
    }

    // =====================================================================
    // 9. CVarPanel — null registry
    // =====================================================================
    {
        CVarPanel panel(nullptr);
        CHECK(panel.snapshot().empty(), "editor: null registry empty snapshot");
        CHECK(!panel.toggleBool("anything"), "editor: null registry toggle fails");
    }

    // =====================================================================
    // 10. EditorState — playback control
    // =====================================================================
    {
        EditorState state;
        CHECK(state.isStopped(), "editor: default state stopped");
        CHECK(!state.isPlaying(), "editor: default not playing");
        CHECK(!state.isPaused(), "editor: default not paused");

        state.play();
        CHECK(state.isPlaying(), "editor: play state");

        state.pause();
        CHECK(state.isPaused(), "editor: pause state");

        state.stop();
        CHECK(state.isStopped(), "editor: stop state");
    }

    // =====================================================================
    // 11. EditorState — time scale
    // =====================================================================
    {
        EditorState state;
        CHECK(state.timeScale() == 1.0, "editor: default time scale");
        state.setTimeScale(0.5);
        CHECK(state.timeScale() == 0.5, "editor: time scale set");
        state.setTimeScale(2.0);
        CHECK(state.timeScale() == 2.0, "editor: time scale doubled");
        state.setTimeScale(-1.0); // negative should be ignored
        CHECK(state.timeScale() == 2.0, "editor: negative time scale ignored");
    }

    // =====================================================================
    // 12. EditorState — selection
    // =====================================================================
    {
        EditorState state;
        CHECK(!state.hasSelection(), "editor: no selection initially");
        CHECK(state.selectedEntityIndex() == -1, "editor: default index -1");

        state.selectEntity(3);
        CHECK(state.hasSelection(), "editor: has selection after select");
        CHECK(state.selectedEntityIndex() == 3, "editor: selected index");

        state.clearSelection();
        CHECK(!state.hasSelection(), "editor: no selection after clear");
    }

    // =====================================================================
    // 13. EditorState — serialization round-trip
    // =====================================================================
    {
        EditorState state;
        state.play();
        state.setTimeScale(1.5);
        state.selectEntity(7);
        state.setSelectedTag("player");
        state.setSelectedName("Hero");

        // Serialize
        auto m = state.serialize();
        CHECK(m["playState"] == "playing", "editor: serialized play state");
        CHECK(m["timeScale"] == std::to_string(1.5), "editor: serialized time scale");
        CHECK(m["selectedEntityIndex"] == "7", "editor: serialized index");
        CHECK(m["selectedEntityTag"] == "player", "editor: serialized tag");
        CHECK(m["selectedEntityName"] == "Hero", "editor: serialized name");

        // Deserialize into new state
        EditorState state2;
        CHECK(state2.deserialize(m), "editor: deserialize success");
        CHECK(state2.isPlaying(), "editor: deserialized playing");
        CHECK(state2.timeScale() == 1.5, "editor: deserialized time scale");
        CHECK(state2.selectedEntityIndex() == 7, "editor: deserialized index");
        CHECK(state2.selectedTag() == "player", "editor: deserialized tag");
        CHECK(state2.selectedName() == "Hero", "editor: deserialized name");
    }

    // =====================================================================
    // 14. EditorState — deserialize failure
    // =====================================================================
    {
        EditorState state;
        CHECK(!state.deserialize({}), "editor: empty map deserialize fails");
        CHECK(!state.deserialize({{"wrongKey", "value"}}), "editor: wrong key deserialize fails");
    }

    // =====================================================================
    // 15. Editor — aggregation
    // =====================================================================
    {
        Scene scene;
        Entity e1 = scene.createEntity();
        Entity e2 = scene.createEntity();
        scene.getTransform(e1).position = Vec3{1.0f, 2.0f, 3.0f};
        scene.getTransform(e2).position = Vec3{4.0f, 5.0f, 6.0f};

        Profiler prof;
        prof.beginFrame();
        prof.beginScope("test");
        prof.endScope();
        prof.endFrame();

        CVarRegistry& reg = CVarRegistry::instance();
        reg.clear();
        reg.registerFloat("test_cvar", 42.0);

        Editor editor(&scene, &prof, &reg);
        editor.state().play();
        editor.state().setTimeScale(0.5);

        auto snap = editor.snapshot();
        CHECK(snap.entityCount == 2, "editor: full snapshot entity count");
        CHECK(snap.entities.size() == 2, "editor: full snapshot entities");
        CHECK(snap.profiler.fps > 0.0, "editor: full snapshot fps");
        CHECK(snap.cvars.size() == 1, "editor: full snapshot cvars");
        CHECK(snap.editorState.playState == "playing", "editor: full snapshot play state");
        CHECK(snap.editorState.timeScale == 0.5, "editor: full snapshot time scale");

        // Format summary
        std::string summary = editor.formatSummary();
        CHECK(summary.find("Editor Summary") != std::string::npos, "editor: summary header");
        CHECK(summary.find("Entities: 2") != std::string::npos, "editor: summary entity count");
        CHECK(summary.find("playing") != std::string::npos, "editor: summary play state");
    }

    // =====================================================================
    // 16. Editor — inspect selected entity
    // =====================================================================
    {
        Scene scene;
        Entity e = scene.createEntity();
        scene.getTransform(e).position = Vec3{100.0f, 200.0f, 300.0f};

        Profiler prof;
        CVarRegistry& reg = CVarRegistry::instance();
        reg.clear();

        Editor editor(&scene, &prof, &reg);
        auto entities = editor.sceneView().listEntities();
        CHECK(!entities.empty(), "editor: entities listed");

        auto info = editor.inspector().inspect(entities[0].entity);
        CHECK(info.valid, "editor: inspected entity valid");
        CHECK(info.position.x == 100.0f, "editor: inspected position x");
        CHECK(info.position.y == 200.0f, "editor: inspected position y");
        CHECK(info.position.z == 300.0f, "editor: inspected position z");
    }

    // =====================================================================
    // 17. Editor — null scene/profiler
    // =====================================================================
    {
        Profiler prof;
        CVarRegistry& reg = CVarRegistry::instance();
        reg.clear();

        Editor editor(nullptr, &prof, &reg);
        CHECK(editor.sceneView().entityCount() == 0, "editor: null scene count");
        CHECK(editor.sceneView().listEntities().empty(), "editor: null scene empty list");

        auto snap = editor.snapshot();
        CHECK(snap.entityCount == 0, "editor: null scene snapshot");
        CHECK(snap.entities.empty(), "editor: null scene snapshot empty");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
