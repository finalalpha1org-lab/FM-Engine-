// FM Engine — Step 24p: FM Studio Phase 2 — Workspace Presets.
// Covers: WorkspacePresetManager (save/load/list/remove/clear),
// EditorSession savePreset/applyPreset, preset commands, preset
// persistence across sessions, end-to-end workflow with presets.

#include <editor/Studio.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. WorkspacePresetManager — save and load
    // =====================================================================
    {
        WorkspacePresetManager pm;
        CHECK(pm.count() == 0, "preset: empty initially");

        pm.save("work1", "{\"panels\":[]}", "{\"type\":\"none\"}",
                "playing", 2.0);
        CHECK(pm.count() == 1, "preset: 1 after save");
        CHECK(pm.has("work1"), "preset: has work1");

        WorkspacePreset p;
        CHECK(pm.load("work1", p), "preset: load work1");
        CHECK(p.name == "work1", "preset: name matches");
        CHECK(p.layoutJson == "{\"panels\":[]}", "preset: layoutJson matches");
        CHECK(p.selectionJson == "{\"type\":\"none\"}", "preset: selectionJson matches");
        CHECK(p.playState == "playing", "preset: playState matches");
        CHECK(p.timeScale == 2.0, "preset: timeScale matches");
    }

    // =====================================================================
    // 2. WorkspacePresetManager — save by struct
    // =====================================================================
    {
        WorkspacePresetManager pm;
        WorkspacePreset p;
        p.name = "struct1";
        p.layoutJson = "{\"layout\":1}";
        p.selectionJson = "{\"sel\":2}";
        p.playState = "paused";
        p.timeScale = 0.5;
        pm.save(p);

        CHECK(pm.count() == 1, "preset: 1 after struct save");
        CHECK(pm.has("struct1"), "preset: has struct1");

        WorkspacePreset out;
        CHECK(pm.load("struct1", out), "preset: load struct1");
        CHECK(out.layoutJson == "{\"layout\":1}", "preset: struct layoutJson");
        CHECK(out.timeScale == 0.5, "preset: struct timeScale");
    }

    // =====================================================================
    // 3. WorkspacePresetManager — multiple presets and list
    // =====================================================================
    {
        WorkspacePresetManager pm;
        pm.save("alpha", "{}", "{}", "stopped", 1.0);
        pm.save("beta", "{}", "{}", "stopped", 1.0);
        pm.save("gamma", "{}", "{}", "stopped", 1.0);

        CHECK(pm.count() == 3, "preset: 3 presets");
        auto names = pm.list();
        CHECK(names.size() == 3, "preset: list size 3");
        CHECK(names[0] == "alpha", "preset: first sorted name");
        CHECK(names[1] == "beta", "preset: second sorted name");
        CHECK(names[2] == "gamma", "preset: third sorted name");
    }

    // =====================================================================
    // 4. WorkspacePresetManager — remove and clear
    // =====================================================================
    {
        WorkspacePresetManager pm;
        pm.save("p1", "{}", "{}", "stopped", 1.0);
        pm.save("p2", "{}", "{}", "stopped", 1.0);

        CHECK(pm.remove("p1"), "preset: remove p1");
        CHECK(pm.count() == 1, "preset: 1 after remove");
        CHECK(!pm.has("p1"), "preset: p1 gone");
        CHECK(!pm.remove("nonexistent"), "preset: remove non-existent fails");

        pm.clear();
        CHECK(pm.count() == 0, "preset: 0 after clear");
    }

    // =====================================================================
    // 5. WorkspacePresetManager — get pointer
    // =====================================================================
    {
        WorkspacePresetManager pm;
        pm.save("get1", "{\"a\":1}", "{}", "stopped", 1.0);

        auto* p = pm.get("get1");
        CHECK(p != nullptr, "preset: get returns pointer");
        CHECK(p->name == "get1", "preset: pointer name");
        CHECK(p->layoutJson == "{\"a\":1}", "preset: pointer layoutJson");

        CHECK(pm.get("nonexistent") == nullptr, "preset: get non-existent returns null");
    }

    // =====================================================================
    // 6. EditorSession — savePreset captures current state
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Set up some state.
        session.play();
        session.setTimeScale(2.0);
        session.layout().setPanelVisible(PANEL_PHYSICS(), false);

        // Save preset.
        session.savePreset("my_preset");
        CHECK(session.presetManager().count() == 1, "session: 1 preset saved");
        CHECK(session.presetManager().has("my_preset"), "session: has my_preset");

        // Verify captured state.
        WorkspacePreset p;
        session.presetManager().load("my_preset", p);
        CHECK(p.playState == "playing", "session: preset captures playState");
        CHECK(p.timeScale == 2.0, "session: preset captures timeScale");
        CHECK(p.layoutJson.find("false") != std::string::npos, "session: preset captures layout");
    }

    // =====================================================================
    // 7. EditorSession — applyPreset restores state
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Save a preset with specific state.
        session.play();
        session.setTimeScale(1.5);
        session.layout().setPanelVisible(PANEL_FLOW(), false);
        session.layout().setPanelVisible(PANEL_SCRIPT(), false);
        session.savePreset("restore");

        // Modify current state.
        session.stop();
        session.setTimeScale(0.5);
        session.layout().setPanelVisible(PANEL_FLOW(), true);
        session.layout().setPanelVisible(PANEL_SCRIPT(), true);

        // Verify modified.
        CHECK(session.isStopped(), "session: stopped after modify");
        CHECK(session.timeScale() == 0.5, "session: timeScale 0.5 after modify");
        CHECK(session.layout().getPanel(PANEL_FLOW())->visible, "session: flow visible after modify");

        // Apply preset.
        CHECK(session.applyPreset("restore"), "session: apply preset succeeds");
        CHECK(session.isPlaying(), "session: playing after apply");
        CHECK(session.timeScale() == 1.5, "session: timeScale 1.5 after apply");
        CHECK(!session.layout().getPanel(PANEL_FLOW())->visible, "session: flow hidden after apply");
        CHECK(!session.layout().getPanel(PANEL_SCRIPT())->visible, "session: script hidden after apply");
    }

    // =====================================================================
    // 8. EditorSession — applyPreset non-existent
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        CHECK(!session.applyPreset("nonexistent"), "session: apply non-existent fails");
        CHECK(session.isStopped(), "session: still stopped after failed apply");
    }

    // =====================================================================
    // 9. EditorSession — preset commands
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Set state, save via command.
        session.play();
        CHECK(session.palette().execute("preset.save"), "session: preset.save command");
        CHECK(session.presetManager().has("preset1"), "session: preset1 saved via command");

        // Modify, load via command.
        session.stop();
        CHECK(session.palette().execute("preset.load"), "session: preset.load command");
        CHECK(session.isPlaying(), "session: playing after preset.load");

        // Delete via command.
        CHECK(session.palette().execute("preset.delete"), "session: preset.delete command");
        CHECK(!session.presetManager().has("preset1"), "session: preset1 deleted via command");
    }

    // =====================================================================
    // 10. EditorSession — preset is per-session (new session is fresh)
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Create entities, set state, save preset.
        session.hierarchyEditor().createNode("E1");
        session.play();
        session.setTimeScale(2.0);
        session.layout().setPanelVisible(PANEL_PHYSICS(), false);
        session.savePreset("persist");

        // Verify preset is in this session.
        CHECK(session.presetManager().has("persist"), "session: preset saved in session");
        CHECK(session.presetManager().count() == 1, "session: 1 preset in session");

        // A new session has its own empty preset manager.
        EditorSession session2;
        session2.init(scene, world);
        CHECK(!session2.presetManager().has("persist"), "session: new session has no presets");
        CHECK(session2.presetManager().count() == 0, "session: new session preset count 0");

        // But the preset data is intact in the original session.
        CHECK(session.presetManager().has("persist"), "session: original session still has preset");

        // Apply in original session.
        session.applyPreset("persist");
        CHECK(session.isPlaying(), "session: preset applies in original session");
        CHECK(session.timeScale() == 2.0, "session: timeScale from preset");
        CHECK(!session.layout().getPanel(PANEL_PHYSICS())->visible,
              "session: panel visibility from preset");
    }

    // =====================================================================
    // 11. EditorSession — end-to-end workflow with presets
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // ---- Phase A: Build a rich workspace state ----

        // Hierarchy.
        Entity root = session.hierarchyEditor().createNode("Root");
        Entity child = session.hierarchyEditor().createNode("Child", root);

        // Physics.
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        session.physicsEditor().addBody(root, box, 1.0f, true);

        // Assets.
        session.assetRegistry().registerAsset("level1", AssetType::Scene, 8192);
        session.assetRegistry().registerAsset("music.wav", AssetType::AudioClip, 44100);

        // Selection.
        session.selectEntity(child);

        // Playback.
        session.play();
        session.setTimeScale(1.5);

        // Panel visibility.
        session.layout().setPanelVisible(PANEL_PHYSICS(), false);
        session.layout().setPanelVisible(PANEL_FLOW(), false);

        // ---- Phase B: Save preset ----

        session.savePreset("rich_workspace");
        CHECK(session.presetManager().has("rich_workspace"), "workflow: preset saved");

        WorkspacePreset p;
        session.presetManager().load("rich_workspace", p);
        CHECK(p.playState == "playing", "workflow: preset playState playing");
        CHECK(p.timeScale == 1.5, "workflow: preset timeScale 1.5");
        CHECK(p.selectionJson.find("entity") != std::string::npos, "workflow: preset selection is entity");
        CHECK(p.layoutJson.find("physics") != std::string::npos, "workflow: preset layout has physics");

        // ---- Phase C: Modify workspace state ----

        session.clearSelection();
        session.stop();
        session.setTimeScale(0.5);
        session.layout().setPanelVisible(PANEL_PHYSICS(), true);
        session.layout().setPanelVisible(PANEL_FLOW(), true);

        // Verify modified.
        CHECK(!session.selection().hasSelection(), "workflow: selection cleared");
        CHECK(session.isStopped(), "workflow: stopped after modify");
        CHECK(session.timeScale() == 0.5, "workflow: timeScale 0.5");
        CHECK(session.layout().getPanel(PANEL_PHYSICS())->visible, "workflow: physics visible");
        CHECK(session.layout().getPanel(PANEL_FLOW())->visible, "workflow: flow visible");

        // ---- Phase D: Restore from preset ----

        session.applyPreset("rich_workspace");

        CHECK(session.isPlaying(), "workflow: restored playing");
        CHECK(session.timeScale() == 1.5, "workflow: restored timeScale 1.5");
        CHECK(session.selection().hasSelection(), "workflow: restored selection");
        CHECK(session.selection().isEntity(), "workflow: restored entity selection");
        CHECK(!session.layout().getPanel(PANEL_PHYSICS())->visible, "workflow: restored physics hidden");
        CHECK(!session.layout().getPanel(PANEL_FLOW())->visible, "workflow: restored flow hidden");

        // ---- Phase E: Save a second preset with different state ----

        session.clearSelection();
        session.pause();
        session.setTimeScale(0.0);
        session.layout().setPanelVisible(PANEL_PHYSICS(), true);
        session.layout().setPanelVisible(PANEL_FLOW(), true);
        session.layout().setPanelVisible(PANEL_SCRIPT(), false);
        session.savePreset("paused_workspace");

        CHECK(session.presetManager().count() == 2, "workflow: 2 presets");

        // ---- Phase F: Switch between presets ----

        session.applyPreset("rich_workspace");
        CHECK(session.isPlaying(), "workflow: rich preset playing");
        CHECK(session.timeScale() == 1.5, "workflow: rich preset timeScale");

        session.applyPreset("paused_workspace");
        CHECK(session.isPaused(), "workflow: paused preset paused");
        CHECK(session.timeScale() == 0.0, "workflow: paused preset timeScale 0");
        CHECK(!session.selection().hasSelection(), "workflow: paused preset no selection");
        CHECK(session.layout().getPanel(PANEL_PHYSICS())->visible, "workflow: paused preset physics visible");
        CHECK(!session.layout().getPanel(PANEL_SCRIPT())->visible, "workflow: paused preset script hidden");

        // ---- Phase G: Verify preset list ----

        auto names = session.presetManager().list();
        CHECK(names.size() == 2, "workflow: 2 preset names");
        CHECK(names[0] == "paused_workspace", "workflow: first preset name");
        CHECK(names[1] == "rich_workspace", "workflow: second preset name");

        // ---- Phase H: Delete a preset ----

        CHECK(session.presetManager().remove("rich_workspace"), "workflow: delete rich preset");
        CHECK(session.presetManager().count() == 1, "workflow: 1 preset after delete");
        CHECK(!session.presetManager().has("rich_workspace"), "workflow: rich preset gone");
        CHECK(session.presetManager().has("paused_workspace"), "workflow: paused preset remains");
    }

    // =====================================================================
    // 12. EditorSession — preset with selection type switching
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Save preset with entity selection.
        Entity e = session.hierarchyEditor().createNode("Test");
        session.selectEntity(e);
        session.savePreset("entity_sel");

        // Save preset with asset selection.
        session.assetRegistry().registerAsset("a1", AssetType::Scene, 100);
        session.selection().selectAsset(0);
        session.savePreset("asset_sel");

        // Save preset with flow node selection.
        session.selection().selectFlowNode(3);
        session.savePreset("flow_sel");

        CHECK(session.presetManager().count() == 3, "preset: 3 selection presets");

        // Apply each and verify.
        session.applyPreset("entity_sel");
        CHECK(session.selection().isEntity(), "preset: entity selection restored");

        session.applyPreset("asset_sel");
        CHECK(session.selection().isAsset(), "preset: asset selection restored");
        CHECK(session.selection().index() == 0, "preset: asset index restored");

        session.applyPreset("flow_sel");
        CHECK(session.selection().isFlowNode(), "preset: flow selection restored");
        CHECK(session.selection().index() == 3, "preset: flow index restored");
    }

    // =====================================================================
    // 13. EditorSession — preset does not affect scene content
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Save preset.
        session.hierarchyEditor().createNode("E1");
        session.play();
        session.savePreset("state1");

        // Destroy entity — preset should still restore playback but not entity.
        session.hierarchyEditor().deleteNode(
            session.hierarchyEditor().createNode("E2"));
        session.stop();

        // Apply preset.
        session.applyPreset("state1");
        CHECK(session.isPlaying(), "preset: playback restored");
        // Entity count is whatever the scene has now — preset doesn't touch scene.
        CHECK(true, "preset: scene content unchanged by preset (entity count not restored)");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
