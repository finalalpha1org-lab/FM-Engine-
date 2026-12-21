// FM Engine — Step 24n: FM Studio Session Manager test.
// Covers: PanelLayout (add/remove/toggle/reorder/serialize),
// CommandPalette (register/search/execute), EditorSession
// (init, inspectors, playback, panels, commands, serialize/deserialize).

#include <editor/Studio.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. PanelLayout — default layout
    // =====================================================================
    {
        PanelLayout layout;
        CHECK(layout.panelCount() == 9, "studio: 9 default panels");
        CHECK(layout.visibleCount() == 9, "studio: 9 visible panels initially");

        auto panels = layout.panels();
        CHECK(panels.size() == 9, "studio: panels list size 9");

        // Check first panel is scene.
        CHECK(panels[0].id.name == "scene", "studio: first panel is scene");
        CHECK(panels[0].order == 0, "studio: first panel order 0");
    }

    // =====================================================================
    // 2. PanelLayout — toggle and visibility
    // =====================================================================
    {
        PanelLayout layout;

        CHECK(layout.hasPanel(PANEL_SCENE()), "studio: scene panel exists");
        CHECK(layout.getPanel(PANEL_SCENE())->visible, "studio: scene panel visible");

        // Toggle scene panel.
        bool visible = layout.togglePanel(PANEL_SCENE());
        CHECK(!visible, "studio: toggle scene panel hides it");
        CHECK(layout.visibleCount() == 8, "studio: 8 visible after toggle");

        // Toggle back.
        visible = layout.togglePanel(PANEL_SCENE());
        CHECK(visible, "studio: toggle scene panel shows it again");
        CHECK(layout.visibleCount() == 9, "studio: 9 visible after second toggle");

        // Set visibility explicitly.
        CHECK(layout.setPanelVisible(PANEL_PHYSICS(), false), "studio: set physics hidden");
        CHECK(!layout.getPanel(PANEL_PHYSICS())->visible, "studio: physics panel hidden");
        CHECK(layout.visibleCount() == 8, "studio: 8 visible after hiding physics");
    }

    // =====================================================================
    // 3. PanelLayout — add and remove
    // =====================================================================
    {
        PanelLayout layout;

        // Add a custom panel.
        layout.addPanel({"custom", "Custom"}, 9);
        CHECK(layout.hasPanel({"custom", "Custom"}), "studio: custom panel added");
        CHECK(layout.panelCount() == 10, "studio: 10 panels after add");

        // Remove it.
        CHECK(layout.removePanel({"custom", "Custom"}), "studio: custom panel removed");
        CHECK(layout.panelCount() == 9, "studio: 9 panels after remove");

        // Remove non-existent.
        CHECK(!layout.removePanel({"nonexistent", "Nonexistent"}), "studio: remove non-existent fails");
    }

    // =====================================================================
    // 4. PanelLayout — reorder
    // =====================================================================
    {
        PanelLayout layout;

        // Reorder scene to position 5.
        CHECK(layout.reorderPanel(PANEL_SCENE(), 5), "studio: reorder scene to 5");
        auto panels = layout.panels();
        CHECK(panels[5].id.name == "scene", "studio: scene at position 5 after reorder");

        // Reorder non-existent.
        CHECK(!layout.reorderPanel({"nonexistent", "X"}, 0), "studio: reorder non-existent fails");
    }

    // =====================================================================
    // 5. PanelLayout — serialize / deserialize roundtrip
    // =====================================================================
    {
        PanelLayout layout;

        // Hide some panels.
        layout.setPanelVisible(PANEL_SCRIPT(), false);
        layout.setPanelVisible(PANEL_ASSETS(), false);

        std::string serialized = layout.serialize();
        CHECK(!serialized.empty(), "studio: layout serializes");
        CHECK(serialized.find("panels") != std::string::npos, "studio: serialized has panels");

        // Deserialize into new layout.
        PanelLayout layout2;
        CHECK(layout2.deserialize(serialized), "studio: layout deserializes");
        CHECK(layout2.panelCount() == layout.panelCount(), "studio: deserialized panel count matches");

        // Verify visibility preserved.
        CHECK(layout2.getPanel(PANEL_SCRIPT())->visible == false, "studio: script hidden after deserialize");
        CHECK(layout2.getPanel(PANEL_ASSETS())->visible == false, "studio: assets hidden after deserialize");

        // Verify order preserved.
        auto panels = layout2.panels();
        CHECK(panels[0].id.name == "scene", "studio: first panel still scene after roundtrip");
    }

    // =====================================================================
    // 6. PanelLayout — deserialize invalid
    // =====================================================================
    {
        PanelLayout layout;
        CHECK(!layout.deserialize("not json"), "studio: invalid JSON rejected");
        CHECK(!layout.deserialize("{}"), "studio: missing panels rejected");
        CHECK(layout.panelCount() == 9, "studio: default layout preserved on failed deserialize");
    }

    // =====================================================================
    // 7. CommandPalette — register and execute
    // =====================================================================
    {
        CommandPalette palette;
        int executed = 0;

        palette.registerCommand("test.cmd", "Test Command", "Test",
                                [&executed]() { ++executed; });

        CHECK(palette.count() == 1, "studio: 1 command registered");
        CHECK(palette.hasCommand("test.cmd"), "studio: command exists");

        CHECK(palette.execute("test.cmd"), "studio: command executes");
        CHECK(executed == 1, "studio: command action ran");

        // Execute non-existent.
        CHECK(!palette.execute("nonexistent"), "studio: non-existent command fails");
    }

    // =====================================================================
    // 8. CommandPalette — search
    // =====================================================================
    {
        CommandPalette palette;

        palette.registerCommand("play.cmd", "Play", "Playback", []() {});
        palette.registerCommand("pause.cmd", "Pause", "Playback", []() {});
        palette.registerCommand("step.cmd", "Step Frame", "Playback", []() {});
        palette.registerCommand("compile.cmd", "Compile Script", "Script", []() {});

        // Search by display name.
        auto results = palette.search("Play");
        CHECK(results.size() == 3, "studio: search Play returns 3 (Play + 2 Playback category)");

        // Search by category.
        auto playback = palette.search("Playback");
        CHECK(playback.size() == 3, "studio: search Playback returns 3");

        // Search by id.
        auto step = palette.search("step");
        CHECK(step.size() == 1, "studio: search step returns 1");

        // Search empty query returns all.
        auto all = palette.search("");
        CHECK(all.size() == 4, "studio: empty search returns all");

        // Search no match.
        auto none = palette.search("nonexistent");
        CHECK(none.empty(), "studio: search non-existent returns empty");
    }

    // =====================================================================
    // 9. CommandPalette — unregister
    // =====================================================================
    {
        CommandPalette palette;
        palette.registerCommand("cmd1", "Cmd 1", "Test", []() {});
        palette.registerCommand("cmd2", "Cmd 2", "Test", []() {});

        CHECK(palette.count() == 2, "studio: 2 commands before unregister");
        CHECK(palette.unregister("cmd1"), "studio: unregister cmd1");
        CHECK(palette.count() == 1, "studio: 1 command after unregister");
        CHECK(!palette.hasCommand("cmd1"), "studio: cmd1 gone after unregister");
        CHECK(!palette.unregister("nonexistent"), "studio: unregister non-existent fails");
    }

    // =====================================================================
    // 10. EditorSession — init and access
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;

        CHECK(!session.isInitialized(), "studio: not initialized initially");

        session.init(scene, world);
        CHECK(session.isInitialized(), "studio: initialized after init");

        // Verify inspectors are accessible.
        auto& hier = session.hierarchyEditor();
        auto& sinsp = session.sceneInspector();
        auto& pinsp = session.physicsInspector();
        auto& finsp = session.flowInspector();
        auto& ainsp = session.assetInspector();

        CHECK(sinsp.meta().entityCount == 0, "studio: scene inspector sees 0 entities");
        CHECK(pinsp.stats().bodyCount == 0, "studio: physics inspector sees 0 bodies");
        CHECK(finsp.stats().nodeCount == 0, "studio: flow inspector sees 0 nodes");
        CHECK(ainsp.stats().totalAssets == 0, "studio: asset inspector sees 0 assets");

        // Hierarchy editor works.
        Entity e = hier.createNode("Test");
        CHECK(scene.entityCount() == 1, "studio: hierarchy editor creates entity");
    }

    // =====================================================================
    // 11. EditorSession — playback state
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        CHECK(session.isStopped(), "studio: stopped initially");

        session.play();
        CHECK(session.isPlaying(), "studio: playing after play");

        session.pause();
        CHECK(session.isPaused(), "studio: paused after pause");

        session.stop();
        CHECK(session.isStopped(), "studio: stopped after stop");

        // Time scale.
        session.setTimeScale(2.0);
        CHECK(session.timeScale() == 2.0, "studio: time scale set");
        session.setTimeScale(0.0);
        CHECK(session.timeScale() == 0.0, "studio: time scale zero allowed");
        session.setTimeScale(-1.0);
        CHECK(session.timeScale() == 0.0, "studio: negative time scale clamped to 0");
    }

    // =====================================================================
    // 12. EditorSession — panel layout and commands
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Default layout.
        CHECK(session.layout().panelCount() == 9, "studio: 9 default panels");

        // Default commands registered.
        CHECK(session.palette().count() >= 13, "studio: at least 13 default commands");

        // Execute play command.
        CHECK(session.palette().execute("play"), "studio: play command executes");
        CHECK(session.isPlaying(), "studio: playing after play command");

        // Execute stop command.
        CHECK(session.palette().execute("stop"), "studio: stop command executes");
        CHECK(session.isStopped(), "studio: stopped after stop command");

        // Toggle a panel via command.
        CHECK(session.palette().execute("panel.toggle.script"), "studio: toggle script panel command");
        CHECK(!session.layout().getPanel(PANEL_SCRIPT())->visible, "studio: script panel hidden after command");

        // Toggle back.
        CHECK(session.palette().execute("panel.toggle.script"), "studio: toggle script panel back");
        CHECK(session.layout().getPanel(PANEL_SCRIPT())->visible, "studio: script panel visible again");

        // Search commands.
        auto results = session.palette().search("panel");
        CHECK(results.size() >= 6, "studio: at least 6 panel commands");
    }

    // =====================================================================
    // 13. EditorSession — flow graph integration
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Add a node to the flow graph.
        auto& flowEditor = session.flowEditor();
        auto& flowGraph = session.flowInspector();

        // Add a source node.
        // We can't easily create a FlowNode here without the test node class,
        // but we can verify the flow editor/inspector are wired.
        CHECK(flowGraph.stats().nodeCount == 0, "studio: flow graph empty initially");

        // Run flow command — should not crash on empty graph.
        CHECK(session.palette().execute("flow.run"), "studio: flow run command executes");
    }

    // =====================================================================
    // 14. EditorSession — serialize / deserialize
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Set some state.
        session.play();
        session.setTimeScale(1.5);
        session.layout().setPanelVisible(PANEL_PHYSICS(), false);

        // Add an asset.
        session.assetRegistry().registerAsset("test_asset", AssetType::Scene, 100);

        // Serialize.
        std::string json = session.serialize();
        CHECK(!json.empty(), "studio: session serializes");
        CHECK(json.find("playState") != std::string::npos, "studio: serialized has playState");
        CHECK(json.find("timeScale") != std::string::npos, "studio: serialized has timeScale");
        CHECK(json.find("assetCount") != std::string::npos, "studio: serialized has assetCount");
        CHECK(json.find("layout") != std::string::npos, "studio: serialized has layout");

        // Deserialize into new session.
        EditorSession session2;
        session2.init(scene, world);
        CHECK(session2.deserialize(json), "studio: session deserializes");

        // Verify playback state.
        CHECK(session2.isPlaying(), "studio: playback state preserved");

        // Verify time scale.
        CHECK(session2.timeScale() == 1.5, "studio: time scale preserved");

        // Verify panel visibility.
        CHECK(!session2.layout().getPanel(PANEL_PHYSICS())->visible,
              "studio: panel visibility preserved");
    }

    // =====================================================================
    // 15. EditorSession — full workflow
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Build hierarchy.
        Entity root = session.hierarchyEditor().createNode("Root");
        Entity child = session.hierarchyEditor().createNode("Child", root);

        // Add physics.
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        session.physicsEditor().addBody(root, box, 1.0f, true);

        // Register assets.
        session.assetRegistry().registerAsset("level1", AssetType::Scene, 8192);
        session.assetRegistry().registerAsset("music.wav", AssetType::AudioClip, 44100);
        session.assetRegistry().registerAsset("script.fms", AssetType::ScriptProgram, 256);

        // Track references.
        auto& reg = session.assetRegistry();
        uint32_t levelId = reg.findByName("level1")->id;
        uint32_t musicId = reg.findByName("music.wav")->id;
        session.referenceTracker().addReference(levelId, musicId);

        // Verify all inspectors agree.
        CHECK(session.sceneInspector().meta().entityCount == 2, "workflow: 2 entities");
        CHECK(session.physicsInspector().stats().bodyCount == 1, "workflow: 1 physics body");
        CHECK(session.assetInspector().stats().totalAssets == 3, "workflow: 3 assets");
        CHECK(session.assetInspector().stats().sceneCount == 1, "workflow: 1 scene asset");
        CHECK(session.assetInspector().stats().audioCount == 1, "workflow: 1 audio asset");
        CHECK(session.assetInspector().stats().scriptCount == 1, "workflow: 1 script asset");

        // Verify ref count.
        CHECK(reg.findById(musicId)->refCount == 2, "workflow: music ref count 2");

        // Play, step, stop.
        session.play();
        session.palette().execute("step");
        CHECK(session.isPlaying(), "workflow: still playing after step");
        session.stop();
        CHECK(session.isStopped(), "workflow: stopped after stop");

        // Toggle panels.
        session.palette().execute("panel.toggle.flow");
        CHECK(!session.layout().getPanel(PANEL_FLOW())->visible, "workflow: flow panel hidden");
        session.palette().execute("panel.toggle.flow");
        CHECK(session.layout().getPanel(PANEL_FLOW())->visible, "workflow: flow panel shown again");

        // Serialize + deserialize.
        std::string json = session.serialize();
        EditorSession session2;
        session2.init(scene, world);
        session2.deserialize(json);
        CHECK(session2.isStopped(), "workflow: deserialized session stopped");
        CHECK(session2.layout().panelCount() == 9, "workflow: deserialized 9 panels");

        // Panel reports.
        std::string aPanel = session.assetInspector().formatPanel();
        CHECK(aPanel.find("Asset Registry") != std::string::npos, "workflow: asset panel");
        std::string sPanel = session.sceneInspector().formatPanel();
        CHECK(sPanel.find("Scene") != std::string::npos, "workflow: scene panel");
        std::string pPanel = session.physicsInspector().formatPanel();
        CHECK(pPanel.find("Physics World") != std::string::npos, "workflow: physics panel");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
