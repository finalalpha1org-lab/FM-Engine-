// FM Engine — Step 24h: SceneInspector test.
// Covers: scene metadata, entity inventory, hierarchy stats, validation,
// formatPanel, SceneSerializer (serialize/deserialize/diff),
// PrefabManager (register/instantiate/list), SceneEditor (name/tag/
// reparent/batch-destroy + undo/redo).

#include <editor/SceneInspector.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Empty scene
    // =====================================================================
    {
        Scene scene;
        SceneInspector insp(scene);

        auto meta = insp.meta();
        CHECK(meta.entityCount == 0, "inspector: empty scene entity count");
        CHECK(insp.listEntities().empty(), "inspector: empty scene entity list");

        auto hs = insp.hierarchyStats();
        CHECK(hs.maxDepth == 0, "inspector: empty scene max depth");
        CHECK(hs.rootCount == 0, "inspector: empty scene root count");

        auto vr = insp.validate();
        CHECK(vr.valid, "inspector: empty scene valid");

        std::string panel = insp.formatPanel();
        CHECK(panel.find("Scene") != std::string::npos, "inspector: panel header");
    }

    // =====================================================================
    // 2. Entity inventory
    // =====================================================================
    {
        Scene scene;
        SceneInspector insp(scene);

        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        Entity c = scene.createEntity();

        scene.getTransform(a).position = fm::Vec3(1, 0, 0);
        scene.getTransform(b).position = fm::Vec3(2, 0, 0);
        scene.getTransform(c).position = fm::Vec3(3, 0, 0);

        // Set hierarchy: a is parent of b, b is parent of c
        scene.getHierarchy(b).parent = a;
        scene.getHierarchy(c).parent = b;

        auto entities = insp.listEntities();
        CHECK(entities.size() == 3, "inspector: 3 entities listed");

        // Find by entity id
        auto findE = [&](Entity e) {
            for (const auto& ei : entities)
                if (ei.entity == e) return ei;
            return SceneInspector::EntityInfo{};
        };

        auto ea = findE(a);
        CHECK(ea.entity == a, "inspector: entity a found");
        CHECK(ea.hasParent == false, "inspector: entity a is root");
        CHECK(ea.depth == 0, "inspector: entity a depth 0");
        CHECK(ea.childCount == 1, "inspector: entity a has 1 child");

        auto eb = findE(b);
        CHECK(eb.hasParent, "inspector: entity b has parent");
        CHECK(eb.parent == a, "inspector: entity b parent is a");
        CHECK(eb.depth == 1, "inspector: entity b depth 1");
        CHECK(eb.childCount == 1, "inspector: entity b has 1 child");

        auto ec = findE(c);
        CHECK(ec.depth == 2, "inspector: entity c depth 2");
        CHECK(ec.hasParent, "inspector: entity c has parent");
        CHECK(ec.parent == b, "inspector: entity c parent is b");
        CHECK(ec.childCount == 0, "inspector: entity c has 0 children");
    }

    // =====================================================================
    // 3. Hierarchy stats
    // =====================================================================
    {
        Scene scene;
        SceneInspector insp(scene);

        Entity root = scene.createEntity();
        Entity child1 = scene.createEntity();
        Entity child2 = scene.createEntity();
        Entity grandchild = scene.createEntity();

        scene.getHierarchy(child1).parent = root;
        scene.getHierarchy(child2).parent = root;
        scene.getHierarchy(grandchild).parent = child1;

        auto hs = insp.hierarchyStats();
        CHECK(hs.totalEntities == 4, "inspector: hierarchy total entities");
        CHECK(hs.rootCount == 1, "inspector: hierarchy 1 root");
        CHECK(hs.maxDepth == 2, "inspector: hierarchy max depth 2");
        CHECK(hs.roots.size() == 1, "inspector: hierarchy roots list size");
        CHECK(hs.roots[0] == root, "inspector: hierarchy root is correct");
    }

    // =====================================================================
    // 4. Validation — deep hierarchy
    // =====================================================================
    {
        Scene scene;
        SceneInspector insp(scene);

        Entity prev = scene.createEntity();
        for (int i = 0; i < 70; ++i) {
            Entity cur = scene.createEntity();
            scene.getHierarchy(cur).parent = prev;
            prev = cur;
        }

        auto vr = insp.validate();
        CHECK(!vr.valid, "inspector: deep hierarchy invalid");
        bool hasDeep = false;
        for (const auto& issue : vr.issues) {
            if (issue.type == SceneInspector::ValidationIssue::Type::DeepHierarchy)
                hasDeep = true;
        }
        CHECK(hasDeep, "inspector: deep hierarchy issue detected");
    }

    // =====================================================================
    // 5. Validation — invalid parent
    // =====================================================================
    {
        Scene scene;
        SceneInspector insp(scene);

        Entity e = scene.createEntity();
        Entity deadParent = scene.createEntity();
        scene.destroyEntity(deadParent);  // destroy it so it's dead
        scene.getHierarchy(e).parent = deadParent;

        auto vr = insp.validate();
        CHECK(!vr.valid, "inspector: invalid parent makes scene invalid");
        bool hasInvalid = false;
        for (const auto& issue : vr.issues) {
            if (issue.type == SceneInspector::ValidationIssue::Type::InvalidParent)
                hasInvalid = true;
        }
        CHECK(hasInvalid, "inspector: invalid parent issue detected");
    }

    // =====================================================================
    // 6. formatPanel
    // =====================================================================
    {
        Scene scene;
        SceneInspector insp(scene);

        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        scene.getHierarchy(b).parent = a;
        scene.getTransform(a).position = fm::Vec3(5, 3, 2);

        std::string panel = insp.formatPanel();
        CHECK(panel.find("Scene") != std::string::npos, "inspector: panel header");
        CHECK(panel.find("Entities: 2") != std::string::npos, "inspector: panel entity count");
        CHECK(panel.find("Validation: OK") != std::string::npos, "inspector: panel validation OK");
        CHECK(panel.find("depth=") != std::string::npos, "inspector: panel depth info");
        CHECK(panel.find("5.00, 3.00, 2.00") != std::string::npos,
              "inspector: panel position formatted");
    }

    // =====================================================================
    // 7. SceneSerializer — serialize
    // =====================================================================
    {
        Scene scene;
        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        scene.getTransform(a).position = fm::Vec3(1, 2, 3);
        scene.getHierarchy(b).parent = a;

        SceneSerializer ser(scene);
        std::string json = ser.serialize();
        CHECK(!json.empty(), "serializer: serialize produces non-empty");
        CHECK(json.find("entities") != std::string::npos, "serializer: JSON has entities");
        CHECK(json.find("position") != std::string::npos, "serializer: JSON has position");
        CHECK(json.find("1") != std::string::npos, "serializer: JSON has entity data");
    }

    // =====================================================================
    // 8. SceneSerializer — deserialize round-trip
    // =====================================================================
    {
        Scene scene;
        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        scene.getTransform(a).position = fm::Vec3(1, 2, 3);
        scene.getHierarchy(b).parent = a;

        SceneSerializer ser(scene);
        std::string json = ser.serialize();

        // Deserialize into a fresh scene.
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "serializer: deserialize succeeds");
        CHECK(scene2.entityCount() == 2, "serializer: 2 entities after deserialize");

        // Verify position preserved.
        bool found = false;
        scene2.forEachEntity([&](const Entity& e, const Transform& t) {
            if (t.position.x == 1.0f && t.position.y == 2.0f && t.position.z == 3.0f)
                found = true;
        });
        CHECK(found, "serializer: position preserved in round-trip");
    }

    // =====================================================================
    // 9. SceneSerializer — diff
    // =====================================================================
    {
        Scene scene;
        Entity a = scene.createEntity();
        scene.getTransform(a).position = fm::Vec3(1, 2, 3);

        SceneSerializer ser(scene);
        std::string json = ser.serialize();

        // Move entity after serialize.
        scene.getTransform(a).position = fm::Vec3(5, 6, 7);

        auto diff = ser.diffAgainstJson(json);
        CHECK(diff.entityCountA == 1, "serializer: diff count A");
        CHECK(diff.entityCountB == 1, "serializer: diff count B");
        CHECK(diff.positionChanged == 1, "serializer: diff position changed = 1");
        CHECK(!diff.changedEntities.empty(), "serializer: diff has changed entities");

        // No diff when unchanged.
        auto diff2 = ser.diffAgainstJson(ser.serialize());
        CHECK(diff2.positionChanged == 0, "serializer: diff no change when same");
    }

    // =====================================================================
    // 10. SceneSerializer — invalid JSON
    // =====================================================================
    {
        Scene scene;
        Entity a = scene.createEntity();

        SceneSerializer ser(scene);
        CHECK(!ser.deserialize("not json"), "serializer: invalid JSON rejected");
        CHECK(scene.entityCount() == 1, "serializer: scene unchanged on failed deserialize");

        CHECK(!ser.deserialize("{\"no_entities\": 1}"), "serializer: missing entities rejected");
        CHECK(scene.entityCount() == 1, "serializer: scene unchanged on missing entities");
    }

    // =====================================================================
    // 11. PrefabManager — register / instantiate / list
    // =====================================================================
    {
        Scene scene;
        PrefabManager pm(scene);

        CHECK(pm.listPrefabs().empty(), "prefab: no prefabs initially");

        Scene::Prefab p;
        Entity e = scene.createEntity();
        p.components.push_back(e);
        pm.registerPrefab("Cube", p);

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

        // Unregister
        pm.unregisterPrefab("Cube");
        CHECK(!pm.hasPrefab("Cube"), "prefab: unregistered");
        CHECK(pm.listPrefabs().empty(), "prefab: list empty after unregister");
    }

    // =====================================================================
    // 12. PrefabManager — save as prefab
    // =====================================================================
    {
        Scene scene;
        PrefabManager pm(scene);

        Entity e = scene.createEntity();
        scene.getTransform(e).position = fm::Vec3(9, 9, 9);
        pm.saveAsPrefab("Sphere", e);

        CHECK(pm.hasPrefab("Sphere"), "prefab: saveAsPrefab registers");
        auto infos = pm.getPrefabInfos();
        CHECK(infos.size() == 1, "prefab: 1 info after saveAsPrefab");
    }

    // =====================================================================
    // 13. SceneEditor — reparent
    // =====================================================================
    {
        Scene scene;
        SceneEditor editor(scene);

        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        Entity c = scene.createEntity();

        scene.getHierarchy(b).parent = a;
        scene.getHierarchy(c).parent = a;

        // Reparent b from a to c (make b a child of c)
        editor.reparent(b, c);
        CHECK(scene.getHierarchy(b).parent == c, "editor: reparent sets new parent");

        // Undo
        editor.undo();
        CHECK(scene.getHierarchy(b).parent == a, "editor: reparent undo restores old parent");

        // Redo
        editor.redo();
        CHECK(scene.getHierarchy(b).parent == c, "editor: reparent redo re-applies");
    }

    // =====================================================================
    // 14. SceneEditor — batch destroy + undo
    // =====================================================================
    {
        Scene scene;
        SceneEditor editor(scene);

        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        Entity c = scene.createEntity();
        CHECK(scene.entityCount() == 3, "editor: 3 entities before batch destroy");

        editor.destroyEntities({a, b});
        CHECK(scene.entityCount() == 1, "editor: 1 entity after batch destroy");

        editor.undo();
        CHECK(scene.entityCount() == 3, "editor: undo restores destroyed entities");

        editor.redo();
        CHECK(scene.entityCount() == 1, "editor: redo re-destroys");
    }

    // =====================================================================
    // 15. SceneEditor — undo/redo lifecycle
    // =====================================================================
    {
        Scene scene;
        SceneEditor editor(scene);

        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        scene.getHierarchy(b).parent = a;

        editor.reparent(b, a);  // no-op change but creates a command
        CHECK(editor.canUndo(), "editor: can undo after reparent");
        CHECK(editor.canRedo() == false, "editor: no redo after command");

        editor.undo();
        CHECK(editor.canRedo(), "editor: can redo after undo");
        editor.redo();
        CHECK(!editor.canRedo(), "editor: no more redo");
    }

    // =====================================================================
    // 16. SceneEditor — new command clears redo
    // =====================================================================
    {
        Scene scene;
        SceneEditor editor(scene);

        Entity a = scene.createEntity();
        Entity b = scene.createEntity();
        editor.reparent(b, a);
        editor.undo();
        CHECK(editor.canRedo(), "editor: can redo before new command");

        editor.reparent(a, b);
        CHECK(!editor.canRedo(), "editor: new command clears redo stack");
    }

    // =====================================================================
    // 17. Full workflow: inspect → serialize → deserialize → validate
    // =====================================================================
    {
        Scene scene;
        SceneInspector insp(scene);
        SceneSerializer ser(scene);

        // Build a scene.
        Entity root = scene.createEntity();
        Entity child = scene.createEntity();
        Entity grandchild = scene.createEntity();
        scene.getTransform(root).position = fm::Vec3(0, 0, 0);
        scene.getTransform(child).position = fm::Vec3(1, 0, 0);
        scene.getTransform(grandchild).position = fm::Vec3(2, 0, 0);
        scene.getHierarchy(child).parent = root;
        scene.getHierarchy(grandchild).parent = child;

        // Inspect
        auto hs = insp.hierarchyStats();
        CHECK(hs.totalEntities == 3, "workflow: 3 entities");
        CHECK(hs.maxDepth == 2, "workflow: max depth 2");
        CHECK(hs.rootCount == 1, "workflow: 1 root");

        auto vr = insp.validate();
        CHECK(vr.valid, "workflow: scene valid");

        // Serialize
        std::string json = ser.serialize();
        CHECK(!json.empty(), "workflow: serialized");

        // Deserialize into new scene
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "workflow: deserialized");
        CHECK(scene2.entityCount() == 3, "workflow: 3 entities after load");

        // Diff
        auto diff = ser2.diffAgainstJson(json);
        CHECK(diff.positionChanged == 0, "workflow: no diff after round-trip");

        // Panel
        std::string panel = insp.formatPanel();
        CHECK(panel.find("Scene") != std::string::npos, "workflow: panel header");
        CHECK(panel.find("3") != std::string::npos, "workflow: panel has counts");
    }

    // =====================================================================
    // 18. Null scene safety
    // =====================================================================
    {
        SceneInspector insp = SceneInspector();  // default (null)
        CHECK(insp.listEntities().empty(), "inspector: null scene empty entities");
        CHECK(insp.meta().entityCount == 0, "inspector: null scene meta");
        std::string panel = insp.formatPanel();
        CHECK(panel.find("null") != std::string::npos, "inspector: null scene panel");

        SceneSerializer ser = SceneSerializer();
        CHECK(ser.serialize() == "{}", "serializer: null scene serialize empty");

        PrefabManager pm = PrefabManager();
        CHECK(pm.listPrefabs().empty(), "prefab: null scene empty list");

        SceneEditor editor = SceneEditor();
        editor.reparent(Entity{}, Entity{});
        editor.destroyEntities({Entity{}});
        editor.undo();
        editor.redo();
        CHECK(true, "editor: null scene no crash");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
