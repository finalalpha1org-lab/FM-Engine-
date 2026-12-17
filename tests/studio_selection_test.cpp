// FM Engine — Step 24o: FM Studio Phase 2 — SelectionManager & Context Binding.
// Covers: SelectionManager (set/clear/types/callback/serialize/deserialize),
// EditorSession selection integration (selectEntity/clearSelection,
// selection commands, serialization roundtrip, end-to-end workflow
// with selection binding across inspectors).

#include <editor/Studio.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;
    using SMT = SelectionManager::Type;

    // =====================================================================
    // 1. SelectionManager — default state
    // =====================================================================
    {
        SelectionManager sel;
        CHECK(!sel.hasSelection(), "sel: no selection initially");
        CHECK(sel.type() == SMT::None, "sel: type None initially");
        CHECK(sel.index() == -1, "sel: index -1 initially");
        CHECK(!sel.isEntity(), "sel: not entity initially");
        CHECK(!sel.isFlowNode(), "sel: not flow node initially");
        CHECK(!sel.isScriptVar(), "sel: not script var initially");
        CHECK(!sel.isAsset(), "sel: not asset initially");
    }

    // =====================================================================
    // 2. SelectionManager — select entity
    // =====================================================================
    {
        SelectionManager sel;
        Entity e{123, 456};
        sel.selectEntity(e);

        CHECK(sel.hasSelection(), "sel: has selection after selectEntity");
        CHECK(sel.isEntity(), "sel: is entity after selectEntity");
        CHECK(sel.entity() == e, "sel: entity matches");
        CHECK(sel.index() == -1, "sel: index -1 for entity");
        CHECK(!sel.isFlowNode(), "sel: not flow node");
        CHECK(!sel.isAsset(), "sel: not asset");
    }

    // =====================================================================
    // 3. SelectionManager — select flow node
    // =====================================================================
    {
        SelectionManager sel;
        sel.selectFlowNode(5);

        CHECK(sel.hasSelection(), "sel: has selection after selectFlowNode");
        CHECK(sel.isFlowNode(), "sel: is flow node");
        CHECK(sel.index() == 5, "sel: flow node index 5");
        CHECK(!sel.isEntity(), "sel: not entity");
    }

    // =====================================================================
    // 4. SelectionManager — select script var
    // =====================================================================
    {
        SelectionManager sel;
        sel.selectScriptVar(3);

        CHECK(sel.isScriptVar(), "sel: is script var");
        CHECK(sel.index() == 3, "sel: script var index 3");
        CHECK(!sel.isEntity(), "sel: not entity");
    }

    // =====================================================================
    // 5. SelectionManager — select asset
    // =====================================================================
    {
        SelectionManager sel;
        sel.selectAsset(7);

        CHECK(sel.isAsset(), "sel: is asset");
        CHECK(sel.index() == 7, "sel: asset index 7");
        CHECK(!sel.isEntity(), "sel: not entity");
    }

    // =====================================================================
    // 6. SelectionManager — clear
    // =====================================================================
    {
        SelectionManager sel;
        Entity e{1, 1};
        sel.selectEntity(e);
        CHECK(sel.hasSelection(), "sel: has selection before clear");

        sel.clear();
        CHECK(!sel.hasSelection(), "sel: no selection after clear");
        CHECK(sel.type() == SMT::None, "sel: type None after clear");
        CHECK(sel.index() == -1, "sel: index -1 after clear");
    }

    // =====================================================================
    // 7. SelectionManager — callback notification
    // =====================================================================
    {
        SelectionManager sel;
        int callCount = 0;
        SMT lastType = SMT::None;
        Entity lastEntity{};
        int lastIndex = -1;

        sel.setCallback([&](SMT type, Entity e, int idx) {
            ++callCount;
            lastType = type;
            lastEntity = e;
            lastIndex = idx;
        });

        Entity e{99, 88};
        sel.selectEntity(e);
        CHECK(callCount == 1, "sel: callback fired once on selectEntity");
        CHECK(lastType == SMT::Entity, "sel: callback type Entity");
        CHECK(lastEntity == e, "sel: callback entity matches");

        sel.clear();
        CHECK(callCount == 2, "sel: callback fired twice after clear");
        CHECK(lastType == SMT::None, "sel: callback type None after clear");

        sel.selectAsset(4);
        CHECK(callCount == 3, "sel: callback fired thrice after selectAsset");
        CHECK(lastType == SMT::Asset, "sel: callback type Asset");
        CHECK(lastIndex == 4, "sel: callback index 4");
    }

    // =====================================================================
    // 8. SelectionManager — serialize / deserialize roundtrip
    // =====================================================================
    {
        SelectionManager sel;
        sel.selectFlowNode(12);
        std::string json = sel.serialize();
        CHECK(!json.empty(), "sel: serializes");
        CHECK(json.find("flownode") != std::string::npos, "sel: serialized has flownode");
        CHECK(json.find("12") != std::string::npos, "sel: serialized has index 12");

        SelectionManager sel2;
        CHECK(sel2.deserialize(json), "sel: deserializes");
        CHECK(sel2.isFlowNode(), "sel: deserialized is flow node");
        CHECK(sel2.index() == 12, "sel: deserialized index 12");
    }

    // =====================================================================
    // 9. SelectionManager — serialize/deserialize each type
    // =====================================================================
    {
        // Entity
        SelectionManager sel;
        Entity ent{5, 6};
        sel.selectEntity(ent);
        SelectionManager sel2;
        sel2.deserialize(sel.serialize());
        CHECK(sel2.isEntity(), "sel: entity roundtrip");
        CHECK(sel2.entity() == ent, "sel: entity value roundtrip");

        // ScriptVar
        sel.selectScriptVar(8);
        SelectionManager sel3;
        sel3.deserialize(sel.serialize());
        CHECK(sel3.isScriptVar(), "sel: scriptvar roundtrip");
        CHECK(sel3.index() == 8, "sel: scriptvar index roundtrip");

        // Asset
        sel.selectAsset(3);
        SelectionManager sel4;
        sel4.deserialize(sel.serialize());
        CHECK(sel4.isAsset(), "sel: asset roundtrip");
        CHECK(sel4.index() == 3, "sel: asset index roundtrip");

        // None
        sel.clear();
        SelectionManager sel5;
        sel5.deserialize(sel.serialize());
        CHECK(!sel5.hasSelection(), "sel: none roundtrip");
        CHECK(sel5.type() == SMT::None, "sel: none type roundtrip");
    }

    // =====================================================================
    // 10. SelectionManager — deserialize invalid
    // =====================================================================
    {
        SelectionManager sel;
        CHECK(!sel.deserialize("not json"), "sel: invalid JSON rejected");
        CHECK(!sel.deserialize("{}"), "sel: missing type rejected");
        CHECK(!sel.hasSelection(), "sel: still no selection after failed deserialize");
    }

    // =====================================================================
    // 11. EditorSession — selection access
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        CHECK(!session.selection().hasSelection(), "session: no selection initially");

        // Select an entity.
        Entity e = session.hierarchyEditor().createNode("Test");
        session.selectEntity(e);
        CHECK(session.selection().hasSelection(), "session: has selection after selectEntity");
        CHECK(session.selection().isEntity(), "session: is entity");
        CHECK(session.selection().entity() == e, "session: entity matches");

        // Clear.
        session.clearSelection();
        CHECK(!session.selection().hasSelection(), "session: no selection after clear");
    }

    // =====================================================================
    // 12. EditorSession — selection commands
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Create entities.
        session.hierarchyEditor().createNode("E1");
        session.hierarchyEditor().createNode("E2");

        // Select first entity via command.
        CHECK(session.palette().execute("selection.entity"), "session: select entity command");
        CHECK(session.selection().hasSelection(), "session: has selection after command");
        CHECK(session.selection().isEntity(), "session: selected entity via command");

        // Clear via command.
        CHECK(session.palette().execute("selection.clear"), "session: clear selection command");
        CHECK(!session.selection().hasSelection(), "session: no selection after clear command");

        // Select first asset via command (no assets → no-op).
        CHECK(session.palette().execute("selection.asset"), "session: select asset command no-op on empty");
        CHECK(!session.selection().hasSelection(), "session: still no selection after asset command on empty");
    }

    // =====================================================================
    // 13. EditorSession — selection with assets
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        session.assetRegistry().registerAsset("asset1", AssetType::Scene, 100);
        session.assetRegistry().registerAsset("asset2", AssetType::AudioClip, 200);

        // Select first asset via command.
        CHECK(session.palette().execute("selection.asset"), "session: select asset command with assets");
        CHECK(session.selection().isAsset(), "session: is asset after command");
        CHECK(session.selection().index() == 0, "session: asset index 0");

        // Clear.
        session.clearSelection();
        CHECK(!session.selection().hasSelection(), "session: cleared after asset selection");
    }

    // =====================================================================
    // 14. EditorSession — serialize/deserialize with selection
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Create entity and select it.
        Entity e = session.hierarchyEditor().createNode("Test");
        session.selectEntity(e);

        // Serialize.
        std::string json = session.serialize();
        CHECK(json.find("selection") != std::string::npos, "session: serialized has selection");
        CHECK(json.find("entity") != std::string::npos, "session: serialized has entity type");

        // Deserialize into new session.
        EditorSession session2;
        session2.init(scene, world);
        CHECK(session2.deserialize(json), "session: deserializes with selection");
        CHECK(session2.selection().hasSelection(), "session: deserialized has selection");
        CHECK(session2.selection().isEntity(), "session: deserialized is entity");
    }

    // =====================================================================
    // 15. EditorSession — selection callback in session
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        int callCount = 0;
        SMT lastType = SMT::None;
        session.selection().setCallback([&](SMT type, Entity, int) {
            ++callCount;
            lastType = type;
        });

        Entity e = session.hierarchyEditor().createNode("Test");
        session.selectEntity(e);
        CHECK(callCount == 1, "session: callback fired on selectEntity");
        CHECK(lastType == SMT::Entity, "session: callback type Entity");

        session.clearSelection();
        CHECK(callCount == 2, "session: callback fired on clear");
        CHECK(lastType == SMT::None, "session: callback type None");
    }

    // =====================================================================
    // 16. EditorSession — end-to-end workflow with selection
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Build a scene with hierarchy + physics + assets.
        Entity root = session.hierarchyEditor().createNode("Root");
        Entity child = session.hierarchyEditor().createNode("Child", root);
        Entity grandchild = session.hierarchyEditor().createNode("Grandchild", child);

        // Add physics to root.
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        session.physicsEditor().addBody(root, box, 1.0f, true);

        // Register assets.
        session.assetRegistry().registerAsset("level1", AssetType::Scene, 8192);
        session.assetRegistry().registerAsset("music.wav", AssetType::AudioClip, 44100);
        session.assetRegistry().registerAsset("script.fms", AssetType::ScriptProgram, 256);

        // ---- Phase A: Select an entity and verify all inspectors see it ----

        // Select the root entity.
        session.selectEntity(root);
        CHECK(session.selection().isEntity(), "workflow: root selected");
        CHECK(session.selection().entity() == root, "workflow: root entity matches");

        // All inspectors should reflect the active scene state.
        CHECK(session.sceneInspector().meta().entityCount == 3, "workflow: 3 entities");
        CHECK(session.physicsInspector().stats().bodyCount == 1, "workflow: 1 body");
        CHECK(session.assetInspector().stats().totalAssets == 3, "workflow: 3 assets");

        // ---- Phase B: Switch selection type — select an asset ----

        session.selection().selectAsset(1);  // music.wav
        CHECK(session.selection().isAsset(), "workflow: asset selected");
        CHECK(session.selection().index() == 1, "workflow: asset index 1");
        CHECK(!session.selection().isEntity(), "workflow: no longer entity");

        // ---- Phase C: Select a flow node ----

        session.selection().selectFlowNode(0);
        CHECK(session.selection().isFlowNode(), "workflow: flow node selected");
        CHECK(session.selection().index() == 0, "workflow: flow node index 0");

        // ---- Phase D: Clear and verify ----

        session.clearSelection();
        CHECK(!session.selection().hasSelection(), "workflow: cleared");

        // ---- Phase E: Select via command palette ----

        CHECK(session.palette().execute("selection.entity"), "workflow: select via command");
        CHECK(session.selection().isEntity(), "workflow: entity selected via command");

        // ---- Phase F: Serialize session with selection and restore ----

        std::string json = session.serialize();
        CHECK(json.find("\"selection\"") != std::string::npos, "workflow: serialized has selection key");

        EditorSession session2;
        session2.init(scene, world);
        session2.deserialize(json);
        CHECK(session2.selection().hasSelection(), "workflow: restored selection");
        CHECK(session2.selection().isEntity(), "workflow: restored entity type");

        // ---- Phase G: Verify panel layout still intact after session restore ----
        CHECK(session2.layout().panelCount() == 9, "workflow: 9 panels after restore");
        CHECK(session2.palette().count() >= 16, "workflow: at least 16 commands after restore");
    }

    // =====================================================================
    // 17. EditorSession — selection does not affect playback
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        Entity e = session.hierarchyEditor().createNode("Test");
        session.selectEntity(e);
        CHECK(session.selection().hasSelection(), "sel: has selection");

        // Playback should be independent.
        session.play();
        CHECK(session.isPlaying(), "sel: playing with selection");
        CHECK(session.selection().hasSelection(), "sel: selection preserved during play");

        session.stop();
        CHECK(session.isStopped(), "sel: stopped");
        CHECK(session.selection().hasSelection(), "sel: selection preserved after stop");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
