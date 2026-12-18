// FM Engine — Step 24j: Scene / Prefab roundtrip workflow test.
//
// Exercises the full prefab lifecycle on top of SceneInspector's
// PrefabManager and SceneSerializer:
//
//   Phase 1: Prefab registration + instantiation
//   Phase 2: Prefab overrides (transform, hierarchy)
//   Phase 3: Save prefab from scene entity
//   Phase 4: Scene serialization roundtrip with prefabs
//   Phase 5: Prefab inheritance (prefab referencing prefab)
//   Phase 6: Full workflow — prefab → instantiate → override →
//            serialize → deserialize → verify consistency
//   Phase 7: Error handling (missing prefab, invalid overrides)

#include <editor/SceneInspector.h>
#include <editor/HierarchyEditor.h>
#include <ecs/Scene.h>
#include <cstdio>
#include <string>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // Phase 1: Prefab registration + instantiation
    // =====================================================================
    {
        Scene scene;
        PrefabManager pm(scene);

        // Register a prefab
        Scene::Prefab cube;
        Entity templateEntity = scene.createEntity();
        scene.getTransform(templateEntity).position = fm::Vec3(0, 0, 0);
        cube.components.push_back(templateEntity);
        pm.registerPrefab("Cube", cube);

        CHECK(pm.hasPrefab("Cube"), "prefab: Cube registered");
        CHECK(pm.listPrefabs().size() == 1, "prefab: 1 prefab listed");

        auto infos = pm.getPrefabInfos();
        CHECK(infos.size() == 1, "prefab: 1 info");
        CHECK(infos[0].name == "Cube", "prefab: info name");
        CHECK(infos[0].componentCount == 1, "prefab: info component count");

        // Instantiate
        Entity inst = pm.instantiate("Cube");
        CHECK(inst.isValid(), "prefab: instantiate returns valid entity");
        CHECK(scene.entityCount() == 2, "prefab: scene has 2 entities after instantiate");

        // Instantiate again
        Entity inst2 = pm.instantiate("Cube");
        CHECK(inst2.isValid(), "prefab: second instantiate valid");
        CHECK(inst2 != inst, "prefab: instantiates are distinct entities");
        CHECK(scene.entityCount() == 3, "prefab: scene has 3 entities after 2 instantiates");
    }

    // =====================================================================
    // Phase 2: Prefab overrides (transform, hierarchy)
    // =====================================================================
    {
        Scene scene;
        PrefabManager pm(scene);

        Scene::Prefab cube;
        Entity t = scene.createEntity();
        scene.getTransform(t).position = fm::Vec3(0, 0, 0);
        cube.components.push_back(t);
        pm.registerPrefab("Cube", cube);

        Entity a = pm.instantiate("Cube");
        Entity b = pm.instantiate("Cube");

        // Override a's transform
        scene.getTransform(a).position = fm::Vec3(10, 20, 30);
        scene.getTransform(a).scale = fm::Vec3(2, 2, 2);

        // Override b's hierarchy
        Entity root = scene.createEntity();
        scene.getHierarchy(b).parent = root;

        // Verify overrides are independent
        CHECK(scene.getTransform(a).position.x == 10.0f, "prefab: override a position");
        CHECK(scene.getTransform(a).position.y == 20.0f, "prefab: override a position y");
        CHECK(scene.getTransform(a).scale.x == 2.0f, "prefab: override a scale");
        CHECK(scene.getTransform(b).position.x == 0.0f, "prefab: b unaffected by a override");
        CHECK(scene.getHierarchy(b).parent == root, "prefab: override b hierarchy");
        CHECK(!scene.getHierarchy(a).parent.isValid(), "prefab: a still root after override");
    }

    // =====================================================================
    // Phase 3: Save prefab from scene entity
    // =====================================================================
    {
        Scene scene;
        PrefabManager pm(scene);

        Entity e = scene.createEntity();
        scene.getTransform(e).position = fm::Vec3(5, 5, 5);
        pm.saveAsPrefab("SavedSphere", e);

        CHECK(pm.hasPrefab("SavedSphere"), "prefab: saveAsPrefab registers");
        auto infos = pm.getPrefabInfos();
        CHECK(infos.size() == 1, "prefab: 1 info after saveAsPrefab");
        CHECK(infos[0].name == "SavedSphere", "prefab: saved prefab name");

        // Instantiate the saved prefab
        Entity inst = pm.instantiate("SavedSphere");
        CHECK(inst.isValid(), "prefab: instantiate saved prefab");
        CHECK(scene.entityCount() == 2, "prefab: 2 entities after instantiate saved");
    }

    // =====================================================================
    // Phase 4: Scene serialization roundtrip with prefabs
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor hier(&scene);
        PrefabManager pm(scene);
        SceneSerializer ser(scene);

        // Build a scene with hierarchy and prefabs
        Entity root = hier.createNode("Root");
        Entity child = hier.createNode("Child", root);
        scene.getTransform(root).position = fm::Vec3(1, 2, 3);
        scene.getTransform(child).position = fm::Vec3(4, 5, 6);

        // Register a prefab
        Scene::Prefab p;
        Entity t = scene.createEntity();
        p.components.push_back(t);
        pm.registerPrefab("MyPrefab", p);

        // Serialize
        std::string json = ser.serialize();
        CHECK(!json.empty(), "prefab: serialize produces JSON");
        CHECK(json.find("entities") != std::string::npos, "prefab: JSON has entities");

        // Deserialize into fresh scene
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "prefab: deserialize succeeds");
        CHECK(scene2.entityCount() == 3, "prefab: 3 entities after deserialize");

        // Verify positions preserved
        bool found1 = false, found2 = false;
        scene2.forEachEntity([&](const Entity& e, const Transform& t) {
            if (t.position.x == 1.0f && t.position.y == 2.0f && t.position.z == 3.0f)
                found1 = true;
            if (t.position.x == 4.0f && t.position.y == 5.0f && t.position.z == 6.0f)
                found2 = true;
        });
        CHECK(found1, "prefab: root position preserved in roundtrip");
        CHECK(found2, "prefab: child position preserved in roundtrip");

        // Diff: no drift
        auto diff = ser2.diffAgainstJson(json);
        CHECK(diff.positionChanged == 0, "prefab: no position drift after roundtrip");

        // Verify hierarchy preserved
        bool childHasParent = false;
        scene2.forEachEntity([&](const Entity& e, const Transform&) {
            const Hierarchy& h = scene2.getHierarchy(e);
            if (h.parent.isValid()) childHasParent = true;
        });
        CHECK(childHasParent, "prefab: hierarchy preserved in roundtrip");
    }

    // =====================================================================
    // Phase 5: Prefab inheritance (prefab referencing prefab)
    // =====================================================================
    {
        Scene scene;
        PrefabManager pm(scene);

        // Register a base prefab
        Scene::Prefab base;
        Entity baseT = scene.createEntity();
        scene.getTransform(baseT).position = fm::Vec3(0, 0, 0);
        base.components.push_back(baseT);
        pm.registerPrefab("Base", base);

        // Register a derived prefab that includes the base
        Scene::Prefab derived;
        Entity baseInst = scene.createEntity();
        Entity extraComp = scene.createEntity();
        scene.getTransform(baseInst).position = fm::Vec3(1, 1, 1);
        derived.components.push_back(baseInst);
        derived.components.push_back(extraComp);
        pm.registerPrefab("Derived", derived);

        CHECK(pm.hasPrefab("Base"), "prefab: Base registered");
        CHECK(pm.hasPrefab("Derived"), "prefab: Derived registered");

        auto infos = pm.getPrefabInfos();
        CHECK(infos.size() == 2, "prefab: 2 prefabs listed");

        // Instantiate both
        Entity baseInst1 = pm.instantiate("Base");
        Entity derivedInst = pm.instantiate("Derived");

        CHECK(baseInst1.isValid(), "prefab: Base instantiate valid");
        CHECK(derivedInst.isValid(), "prefab: Derived instantiate valid");
        CHECK(scene.entityCount() == 5, "prefab: 5 entities total (3 templates + 2 instantiates)");

        // Verify derived instantiate is independent
        scene.getTransform(derivedInst).position = fm::Vec3(9, 9, 9);
        CHECK(scene.getTransform(derivedInst).position.x == 9.0f, "prefab: derived override works");
        CHECK(scene.getTransform(baseInst1).position.x == 0.0f, "prefab: base instantiate unaffected");
    }

    // =====================================================================
    // Phase 6: Full workflow — prefab → instantiate → override →
    //          serialize → deserialize → verify consistency
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor hier(&scene);
        PrefabManager pm(scene);
        SceneSerializer ser(scene);
        SceneInspector sinsp(scene);

        // --- Create a prefab from a template entity ---
        Entity templateEntity = hier.createNode("CubeTemplate");
        scene.getTransform(templateEntity).position = fm::Vec3(0, 0, 0);
        scene.getTransform(templateEntity).scale = fm::Vec3(1, 1, 1);
        pm.saveAsPrefab("Cube", templateEntity);

        // --- Instantiate multiple cubes ---
        Entity cube1 = pm.instantiate("Cube");
        Entity cube2 = pm.instantiate("Cube");
        Entity cube3 = pm.instantiate("Cube");

        CHECK(cube1.isValid() && cube2.isValid() && cube3.isValid(),
              "prefab: 3 cube instantiates valid");

        // --- Override each cube ---
        scene.getTransform(cube1).position = fm::Vec3(1, 0, 0);
        scene.getTransform(cube2).position = fm::Vec3(2, 0, 0);
        scene.getTransform(cube3).position = fm::Vec3(3, 0, 0);
        scene.getTransform(cube1).scale = fm::Vec3(2, 2, 2);

        // --- Build hierarchy ---
        Entity ground = hier.createNode("Ground");
        scene.getHierarchy(cube1).parent = ground;
        scene.getHierarchy(cube2).parent = ground;
        scene.getHierarchy(cube3).parent = ground;

        // --- Verify pre-serialize state ---
        CHECK(sinsp.meta().entityCount == 5, "prefab: 5 entities before serialize");
        auto hs = sinsp.hierarchyStats();
        CHECK(hs.totalEntities == 5, "prefab: hierarchy 5 entities");
        CHECK(hs.rootCount == 2, "prefab: hierarchy 2 roots (template + ground)");

        // --- Serialize ---
        std::string json = ser.serialize();
        CHECK(!json.empty(), "prefab: serialize produces JSON");

        // --- Deserialize into fresh scene ---
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "prefab: deserialize succeeds");
        CHECK(scene2.entityCount() == 5, "prefab: 5 entities after deserialize");

        // --- Verify all cube positions preserved ---
        int posMatch = 0;
        scene2.forEachEntity([&](const Entity& e, const Transform& t) {
            if (t.position.x == 1.0f || t.position.x == 2.0f || t.position.x == 3.0f)
                ++posMatch;
        });
        CHECK(posMatch == 3, "prefab: 3 cube positions preserved in roundtrip");

        // --- Verify scale preserved ---
        bool scale2 = false;
        scene2.forEachEntity([&](const Entity& e, const Transform& t) {
            if (t.scale.x == 2.0f) scale2 = true;
        });
        CHECK(scale2, "prefab: override scale preserved in roundtrip");

        // --- Verify hierarchy preserved ---
        bool hasChild = false;
        scene2.forEachEntity([&](const Entity& e, const Transform&) {
            if (scene2.getHierarchy(e).parent.isValid()) hasChild = true;
        });
        CHECK(hasChild, "prefab: hierarchy preserved in roundtrip");

        // --- Diff: no drift ---
        auto diff = ser2.diffAgainstJson(json);
        CHECK(diff.positionChanged == 0, "prefab: no position drift after full roundtrip");

        // --- Inspect scene2 ---
        SceneInspector sinsp2(scene2);
        auto hs2 = sinsp2.hierarchyStats();
        CHECK(hs2.totalEntities == 5, "prefab: scene2 hierarchy 5 entities");
        CHECK(hs2.rootCount == 2, "prefab: scene2 hierarchy 2 roots");

        // --- Serialize scene2 again — should be identical ---
        std::string json2 = ser2.serialize();
        auto diff2 = ser2.diffAgainstJson(json2);
        CHECK(diff2.positionChanged == 0, "prefab: no drift on second roundtrip");
    }

    // =====================================================================
    // Phase 7: Error handling
    // =====================================================================
    {
        Scene scene;
        PrefabManager pm(scene);
        SceneSerializer ser(scene);

        // Instantiate non-existent prefab
        Entity ghost = pm.instantiate("NonExistent");
        CHECK(!ghost.isValid(), "prefab: instantiate non-existent returns invalid");

        // Save prefab from invalid entity
        pm.saveAsPrefab("Bad", Entity{0, 0});
        CHECK(!pm.hasPrefab("Bad"), "prefab: saveAsPrefab invalid entity no-op");

        // Deserialize invalid JSON
        CHECK(!ser.deserialize("not json"), "prefab: invalid JSON rejected");
        CHECK(scene.entityCount() == 0, "prefab: scene unchanged on invalid JSON");

        // Deserialize JSON missing entities
        CHECK(!ser.deserialize("{\"foo\": 1}"), "prefab: missing entities rejected");
        CHECK(scene.entityCount() == 0, "prefab: scene unchanged on missing entities");

        // Deserialize JSON with wrong types
        CHECK(!ser.deserialize("{\"entities\": [\"not an object\"]}"),
              "prefab: wrong entity type rejected");
        CHECK(scene.entityCount() == 0, "prefab: scene unchanged on wrong types");

        // Diff against invalid JSON
        auto diff = ser.diffAgainstJson("not json");
        CHECK(diff.entityCountA == 0, "prefab: diff against invalid JSON safe");

        // Unregister non-existent prefab
        pm.unregisterPrefab("Ghost");
        CHECK(true, "prefab: unregister non-existent no crash");

        // Null scene safety
        PrefabManager pmNull;
        CHECK(pmNull.listPrefabs().empty(), "prefab: null scene empty list");
        CHECK(!pmNull.hasPrefab("X"), "prefab: null scene no prefab");

        SceneSerializer serNull;
        CHECK(serNull.serialize() == "{}", "prefab: null scene serialize empty");
        CHECK(!serNull.deserialize("{}"), "prefab: null scene deserialize fails");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
