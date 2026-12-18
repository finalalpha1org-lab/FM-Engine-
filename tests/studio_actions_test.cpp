// FM Engine — Step 24q: FM Studio Phase 2 — Session Actions.
// Covers: SessionActions (push/undo/redo/history, batch operations,
// clear), EditorSession applyTemplate/listTemplates, action commands,
// end-to-end workflow with templates + actions + presets + selection.

#include <editor/Studio.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;
    using SA = SessionActions;

    // =====================================================================
    // 1. SessionActions — default state
    // =====================================================================
    {
        SA actions;
        CHECK(!actions.canUndo(), "actions: no undo initially");
        CHECK(!actions.canRedo(), "actions: no redo initially");
        CHECK(actions.undoCount() == 0, "actions: undo count 0");
        CHECK(actions.redoCount() == 0, "actions: redo count 0");
        CHECK(actions.lastActionName() == "", "actions: no action name initially");
    }

    // =====================================================================
    // 2. SessionActions — push, undo, redo
    // =====================================================================
    {
        SA actions;
        int counter = 0;

        actions.pushAction("increment",
            [&counter]() { ++counter; },
            [&counter]() { --counter; });
        CHECK(actions.undoCount() == 1, "actions: 1 executed");
        CHECK(actions.canUndo(), "actions: can undo");
        CHECK(!actions.canRedo(), "actions: no redo yet");
        CHECK(counter == 1, "actions: counter 1 after push");

        // Undo.
        CHECK(actions.undo(), "actions: undo succeeds");
        CHECK(!actions.canUndo(), "actions: no more undo");
        CHECK(actions.canRedo(), "actions: can redo");
        CHECK(counter == 0, "actions: counter 0 after undo");

        // Redo.
        CHECK(actions.redo(), "actions: redo succeeds");
        CHECK(actions.canUndo(), "actions: can undo after redo");
        CHECK(!actions.canRedo(), "actions: no more redo");
        CHECK(counter == 1, "actions: counter 1 after redo");

        // Push another — should clear redo.
        actions.pushAction("increment2",
            [&counter]() { ++counter; },
            [&counter]() { --counter; });
        CHECK(!actions.canRedo(), "actions: redo cleared after new push");
        CHECK(actions.undoCount() == 2, "actions: 2 executed");
        CHECK(counter == 2, "actions: counter 2 after second push");
    }

    // =====================================================================
    // 3. SessionActions — multiple undos and redos
    // =====================================================================
    {
        SA actions;
        int counter = 0;

        for (int i = 0; i < 5; ++i) {
            actions.pushAction("step",
                [&counter]() { ++counter; },
                [&counter]() { --counter; });
        }
        CHECK(actions.undoCount() == 5, "actions: 5 executed");
        CHECK(counter == 5, "actions: counter 5");

        // Undo 3 times.
        for (int i = 0; i < 3; ++i) {
            CHECK(actions.undo(), "actions: undo succeeds");
        }
        CHECK(counter == 2, "actions: counter 2 after 3 undos");
        CHECK(actions.redoCount() == 3, "actions: 3 redo");

        // Redo 2 times.
        for (int i = 0; i < 2; ++i) {
            CHECK(actions.redo(), "actions: redo succeeds");
        }
        CHECK(counter == 4, "actions: counter 4 after 2 redos");
        CHECK(actions.redoCount() == 1, "actions: 1 redo left");
    }

    // =====================================================================
    // 4. SessionActions — last action name
    // =====================================================================
    {
        SA actions;
        actions.pushAction("create_entity", [](){}, [](){});
        CHECK(actions.lastActionName() == "create_entity", "actions: last action name");

        actions.pushAction("delete_entity", [](){}, [](){});
        CHECK(actions.lastActionName() == "delete_entity", "actions: last action name updated");

        actions.undo();
        CHECK(actions.lastActionName() == "create_entity", "actions: last action name after undo");
    }

    // =====================================================================
    // 5. SessionActions — batch operations
    // =====================================================================
    {
        SA actions;
        int a = 0, b = 0, c = 0;

        std::vector<std::pair<SA::ActionFn, SA::UndoFn>> steps = {
            {[&a]() { a = 10; }, [&a]() { a = 0; }},
            {[&b]() { b = 20; }, [&b]() { b = 0; }},
            {[&c]() { c = 30; }, [&c]() { c = 0; }},
        };

        actions.batch("set all", steps);
        CHECK(actions.undoCount() == 1, "actions: batch is 1 action");
        CHECK(a == 10 && b == 20 && c == 30, "actions: all set after batch");

        // Undo batch — should reverse in reverse order.
        CHECK(actions.undo(), "actions: batch undo succeeds");
        CHECK(a == 0 && b == 0 && c == 0, "actions: all reset after batch undo");

        // Redo batch.
        CHECK(actions.redo(), "actions: batch redo succeeds");
        CHECK(a == 10 && b == 20 && c == 30, "actions: all set after batch redo");
    }

    // =====================================================================
    // 6. SessionActions — clear history
    // =====================================================================
    {
        SA actions;
        actions.pushAction("a", [](){}, [](){});
        actions.pushAction("b", [](){}, [](){});
        actions.undo();

        CHECK(actions.undoCount() == 1, "actions: 1 after undo");
        CHECK(actions.redoCount() == 1, "actions: 1 redo after undo");

        actions.clearHistory();
        CHECK(actions.undoCount() == 0, "actions: 0 after clear");
        CHECK(actions.redoCount() == 0, "actions: 0 redo after clear");
        CHECK(!actions.canUndo(), "actions: no undo after clear");
        CHECK(!actions.canRedo(), "actions: no redo after clear");
    }

    // =====================================================================
    // 7. SessionActions — getTemplates
    // =====================================================================
    {
        auto templates = SA::getTemplates();
        CHECK(templates.size() == 5, "actions: 5 templates");
        CHECK(templates[0].name == "Level Editor", "actions: first template Level Editor");
        CHECK(templates[1].name == "Physics Debug", "actions: second template Physics Debug");
        CHECK(templates[2].name == "Script Workspace", "actions: third template Script Workspace");
        CHECK(templates[3].name == "Flow Graph View", "actions: fourth template Flow Graph View");
        CHECK(templates[4].name == "Minimal", "actions: fifth template Minimal");

        // Check Level Editor panels.
        CHECK(templates[0].visiblePanels.size() == 6, "actions: Level Editor has 6 panels");

        // Check Minimal panels.
        CHECK(templates[4].visiblePanels.size() == 2, "actions: Minimal has 2 panels");
    }

    // =====================================================================
    // 8. EditorSession — actions access
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        CHECK(!session.actions().canUndo(), "session: no undo initially");
        CHECK(!session.actions().canRedo(), "session: no redo initially");
    }

    // =====================================================================
    // 9. EditorSession — action commands
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        int counter = 0;
        // Push an action via SessionActions directly.
        session.actions().pushAction("test",
            [&counter]() { ++counter; },
            [&counter]() { --counter; });
        CHECK(counter == 1, "session: counter 1 after push");

        // Undo via command.
        CHECK(session.palette().execute("action.undo"), "session: action.undo command");
        CHECK(counter == 0, "session: counter 0 after undo command");
        CHECK(!session.actions().canUndo(), "session: no more undo");

        // Redo via command.
        CHECK(session.palette().execute("action.redo"), "session: action.redo command");
        CHECK(counter == 1, "session: counter 1 after redo command");

        // Clear via command.
        CHECK(session.palette().execute("action.clear"), "session: action.clear command");
        CHECK(!session.actions().canUndo(), "session: no undo after clear");
        CHECK(!session.actions().canRedo(), "session: no redo after clear");
    }

    // =====================================================================
    // 10. EditorSession — applyTemplate
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // All 9 panels visible initially.
        CHECK(session.layout().visibleCount() == 9, "session: 9 visible initially");

        // Apply Minimal template.
        CHECK(session.applyTemplate("Minimal"), "session: apply Minimal template");
        CHECK(session.layout().visibleCount() == 2, "session: 2 visible after Minimal");
        CHECK(session.layout().getPanel(PANEL_SCENE())->visible, "session: scene visible");
        CHECK(session.layout().getPanel(PANEL_INSPECTOR())->visible, "session: inspector visible");
        CHECK(!session.layout().getPanel(PANEL_HIERARCHY())->visible, "session: hierarchy hidden");
        CHECK(!session.layout().getPanel(PANEL_PHYSICS())->visible, "session: physics hidden");

        // Apply Level Editor template.
        CHECK(session.applyTemplate("Level Editor"), "session: apply Level Editor template");
        CHECK(session.layout().visibleCount() == 6, "session: 6 visible after Level Editor");
        CHECK(session.layout().getPanel(PANEL_SCENE())->visible, "session: scene visible");
        CHECK(session.layout().getPanel(PANEL_HIERARCHY())->visible, "session: hierarchy visible");
        CHECK(session.layout().getPanel(PANEL_PHYSICS())->visible, "session: physics visible");
        CHECK(session.layout().getPanel(PANEL_ASSETS())->visible, "session: assets visible");
        CHECK(session.layout().getPanel(PANEL_INSPECTOR())->visible, "session: inspector visible");
        CHECK(session.layout().getPanel(PANEL_PROFILER())->visible, "session: profiler visible");
        CHECK(!session.layout().getPanel(PANEL_FLOW())->visible, "session: flow hidden");
        CHECK(!session.layout().getPanel(PANEL_SCRIPT())->visible, "session: script hidden");
        CHECK(!session.layout().getPanel(PANEL_CVARS())->visible, "session: cvars hidden");
    }

    // =====================================================================
    // 11. EditorSession — applyTemplate non-existent
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        CHECK(!session.applyTemplate("nonexistent"), "session: apply non-existent template fails");
        CHECK(session.layout().visibleCount() == 9, "session: layout unchanged on failure");
    }

    // =====================================================================
    // 12. EditorSession — listTemplates
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        auto names = session.listTemplates();
        CHECK(names.size() == 5, "session: 5 template names");
        CHECK(names[0] == "Level Editor", "session: first template name");
        CHECK(names[4] == "Minimal", "session: last template name");
    }

    // =====================================================================
    // 13. EditorSession — template commands
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Apply via command.
        CHECK(session.palette().execute("template.minimal"), "session: template.minimal command");
        CHECK(session.layout().visibleCount() == 2, "session: 2 visible after template.minimal");

        // Apply Level Editor via command.
        CHECK(session.palette().execute("template.apply"), "session: template.apply command");
        CHECK(session.layout().visibleCount() == 6, "session: 6 visible after template.apply");
    }

    // =====================================================================
    // 14. EditorSession — end-to-end workflow: actions + templates + presets
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // ---- Phase A: Build scene ----
        Entity root = session.hierarchyEditor().createNode("Root");
        Entity child = session.hierarchyEditor().createNode("Child", root);
        session.selectEntity(root);

        // ---- Phase B: Record actions ----

        // Action 1: select child.
        session.actions().pushAction("select child",
            [&session, child]() { session.selection().selectEntity(child); },
            [&session, root]() { session.selection().selectEntity(root); });
        CHECK(session.selection().isEntity(), "workflow: child selected after action 1");
        CHECK(session.selection().entity() == child, "workflow: child entity matches");

        // Action 2: play.
        session.actions().pushAction("play",
            [&session]() { session.play(); },
            [&session]() { session.stop(); });
        CHECK(session.isPlaying(), "workflow: playing after action 2");

        // Action 3: set time scale.
        session.actions().pushAction("set timescale",
            [&session]() { session.setTimeScale(2.0); },
            [&session]() { session.setTimeScale(1.0); });
        CHECK(session.timeScale() == 2.0, "workflow: timescale 2.0 after action 3");

        CHECK(session.actions().undoCount() == 3, "workflow: 3 actions recorded");

        // ---- Phase C: Undo actions one by one ----

        session.actions().undo();
        CHECK(session.timeScale() == 1.0, "workflow: timescale 1.0 after undo 3");
        CHECK(session.isPlaying(), "workflow: still playing after undo 3");
        CHECK(session.selection().entity() == child, "workflow: child still selected");

        session.actions().undo();
        CHECK(!session.isPlaying(), "workflow: stopped after undo 2");
        CHECK(session.timeScale() == 1.0, "workflow: timescale 1.0 after undo 2");

        session.actions().undo();
        CHECK(session.selection().entity() == root, "workflow: root selected after undo 1");
        CHECK(!session.isPlaying(), "workflow: still stopped after undo 1");
        CHECK(session.timeScale() == 1.0, "workflow: timescale 1.0 after undo 1");

        CHECK(session.actions().redoCount() == 3, "workflow: 3 redo available");

        // ---- Phase D: Redo actions ----

        session.actions().redo();
        CHECK(session.selection().entity() == child, "workflow: child selected after redo 1");
        CHECK(!session.isPlaying(), "workflow: still stopped after redo 1");

        session.actions().redo();
        CHECK(session.isPlaying(), "workflow: playing after redo 2");

        session.actions().redo();
        CHECK(session.timeScale() == 2.0, "workflow: timescale 2.0 after redo 3");
        CHECK(session.isPlaying(), "workflow: playing after redo 3");

        // ---- Phase E: Save preset with current state ----

        session.savePreset("action_state");
        CHECK(session.presetManager().has("action_state"), "workflow: preset saved");

        // ---- Phase F: Apply template, verify selection/playback preserved ----

        session.applyTemplate("Physics Debug");
        CHECK(session.layout().visibleCount() == 4, "workflow: 4 visible after Physics Debug");
        CHECK(session.isPlaying(), "workflow: playing preserved after template");
        CHECK(session.timeScale() == 2.0, "workflow: timescale preserved after template");
        CHECK(session.selection().isEntity(), "workflow: selection preserved after template");

        // ---- Phase G: Apply preset, verify layout restored ----

        session.applyPreset("action_state");
        CHECK(session.isPlaying(), "workflow: playing after preset apply");
        CHECK(session.timeScale() == 2.0, "workflow: timescale after preset apply");
        CHECK(session.selection().isEntity(), "workflow: selection after preset apply");

        // ---- Phase H: Batch action on layout ----

        std::vector<std::pair<SA::ActionFn, SA::UndoFn>> layoutSteps = {
            {[&session]() { session.layout().setPanelVisible(PANEL_FLOW(), false); },
             [&session]() { session.layout().setPanelVisible(PANEL_FLOW(), true); }},
            {[&session]() { session.layout().setPanelVisible(PANEL_SCRIPT(), false); },
             [&session]() { session.layout().setPanelVisible(PANEL_SCRIPT(), true); }},
        };
        session.actions().batch("hide panels", layoutSteps);
        CHECK(!session.layout().getPanel(PANEL_FLOW())->visible, "workflow: flow hidden after batch");
        CHECK(!session.layout().getPanel(PANEL_SCRIPT())->visible, "workflow: script hidden after batch");

        // Undo batch.
        session.actions().undo();
        CHECK(session.layout().getPanel(PANEL_FLOW())->visible, "workflow: flow visible after batch undo");
        CHECK(session.layout().getPanel(PANEL_SCRIPT())->visible, "workflow: script visible after batch undo");
    }

    // =====================================================================
    // 15. EditorSession — action + preset + selection integration
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Register an asset.
        session.assetRegistry().registerAsset("item1", AssetType::Scene, 500);

        // Action: select asset.
        session.actions().pushAction("select asset",
            [&session]() { session.selection().selectAsset(0); },
            [&session]() { session.selection().clear(); });
        CHECK(session.selection().isAsset(), "integration: asset selected");

        // Save preset.
        session.savePreset("asset_preset");

        // Clear selection via action.
        session.actions().undo();
        CHECK(!session.selection().hasSelection(), "integration: selection cleared after undo");

        // Load preset — should restore asset selection.
        session.applyPreset("asset_preset");
        CHECK(session.selection().isAsset(), "integration: asset selection restored from preset");
        CHECK(session.selection().index() == 0, "integration: asset index 0");
    }

    // =====================================================================
    // 16. EditorSession — command count after all additions
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // 13 (Phase 1) + 3 (selection) + 4 (presets) + 5 (actions/templates) = 25
        CHECK(session.palette().count() >= 25, "session: at least 25 commands");

        // Search for action commands.
        auto actionCmds = session.palette().search("Actions");
        CHECK(actionCmds.size() >= 3, "session: at least 3 action commands");

        // Search for template commands.
        auto templateCmds = session.palette().search("Templates");
        CHECK(templateCmds.size() >= 2, "session: at least 2 template commands");

        // Search for preset commands.
        auto presetCmds = session.palette().search("Presets");
        CHECK(presetCmds.size() >= 4, "session: at least 4 preset commands");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
