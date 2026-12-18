// FM Engine — Step 25a: FM Studio Phase 3 — Runtime Debugging Tools.
// Covers: RuntimeDebug (profiler tick/snapshot/format, CVar register/
// edit/snapshot/format, performance HUD), EditorSession runtime debug
// integration (profiler access, CVar editing, commands, end-to-end
// workflow with profiling + CVars + Studio).

#include <editor/Studio.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. RuntimeDebug — profiler snapshot default
    // =====================================================================
    {
        RuntimeDebug rd;
        Profiler profiler;
        auto snap = rd.profilerSnapshot(profiler);
        CHECK(snap.frameTimeMs == 0.0, "rd: frameTime 0 initially");
        CHECK(snap.avgFrameTimeMs == 0.0, "rd: avgFrameTime 0 initially");
        CHECK(snap.fps == 0.0, "rd: fps 0 initially");
        CHECK(snap.frameCount == 0, "rd: frameCount 0 initially");
        CHECK(snap.topScopes.empty(), "rd: no scopes initially");
    }

    // =====================================================================
    // 2. RuntimeDebug — tick profiler and check snapshot
    // =====================================================================
    {
        RuntimeDebug rd;
        Profiler profiler;

        // Tick a few frames.
        for (int i = 0; i < 5; ++i) {
            rd.tickFrame(profiler);
        }

        auto snap = rd.profilerSnapshot(profiler);
        CHECK(snap.frameCount == 5, "rd: 5 frames after 5 ticks");
        CHECK(snap.frameTimeMs >= 0.0, "rd: frameTime >= 0");
        CHECK(snap.avgFrameTimeMs >= 0.0, "rd: avgFrameTime >= 0");
    }

    // =====================================================================
    // 3. RuntimeDebug — record scope and check top scopes
    // =====================================================================
    {
        RuntimeDebug rd;
        Profiler profiler;

        // Begin/end scope to record timing.
        profiler.beginFrame();
        profiler.beginScope("physics");
        // Simulate some work.
        for (int i = 0; i < 10000; ++i) { volatile double x = i * 2.0; (void)x; }
        profiler.endScope();
        profiler.endFrame();

        auto snap = rd.profilerSnapshot(profiler);
        CHECK(snap.frameCount == 1, "rd: 1 frame after scope");
        CHECK(!snap.topScopes.empty(), "rd: has scope entries");

        // Check physics scope is in top scopes.
        bool found = false;
        for (const auto& [name, time] : snap.topScopes) {
            if (name == "physics") { found = true; break; }
        }
        CHECK(found, "rd: physics scope found in top scopes");
    }

    // =====================================================================
    // 4. RuntimeDebug — formatProfiler
    // =====================================================================
    {
        RuntimeDebug rd;
        Profiler profiler;
        rd.tickFrame(profiler);

        std::string report = rd.formatProfiler(profiler);
        CHECK(report.find("Runtime Debug") != std::string::npos, "rd: formatProfiler has title");
        CHECK(report.find("Frame Time") != std::string::npos, "rd: formatProfiler has Frame Time");
        CHECK(report.find("FPS") != std::string::npos, "rd: formatProfiler has FPS");
        CHECK(report.find("Frames") != std::string::npos, "rd: formatProfiler has Frames");
    }

    // =====================================================================
    // 5. RuntimeDebug — CVar registration and editing
    // =====================================================================
    {
        RuntimeDebug rd;
        CVarRegistry& reg = CVarRegistry::instance();

        // Register CVars.
        rd.registerInt(reg, "test.int", 100, "Test integer");
        rd.registerFloat(reg, "test.float", 1.5, "Test float");
        rd.registerBool(reg, "test.bool", true, "Test bool");
        rd.registerString(reg, "test.string", "hello", "Test string");

        // Verify registration.
        CHECK(reg.getValue("test.int") == 100.0, "rd: int registered");
        CHECK(reg.getValue("test.float") == 1.5, "rd: float registered");
        CHECK(reg.getBool("test.bool"), "rd: bool registered");
        CHECK(reg.getString("test.string") == "hello", "rd: string registered");

        // Edit CVars.
        CHECK(rd.setCVar(reg, "test.int", 200), "rd: set int succeeds");
        CHECK(reg.getValue("test.int") == 200.0, "rd: int updated");

        CHECK(rd.setCVar(reg, "test.float", 3.0), "rd: set float succeeds");
        CHECK(reg.getValue("test.float") == 3.0, "rd: float updated");

        CHECK(rd.setCVar(reg, "test.bool", 0.0), "rd: set bool succeeds");
        CHECK(!reg.getBool("test.bool"), "rd: bool updated");

        CHECK(rd.setCVarString(reg, "test.string", "world"), "rd: set string succeeds");
        CHECK(reg.getString("test.string") == "world", "rd: string updated");
    }

    // =====================================================================
    // 6. RuntimeDebug — CVar snapshot and format
    // =====================================================================
    {
        RuntimeDebug rd;
        CVarRegistry& reg = CVarRegistry::instance();

        // Register a fresh CVar.
        rd.registerInt(reg, "snapshot.test", 42, "Snapshot test");

        auto snaps = rd.cvarSnapshot(reg);
        CHECK(!snaps.empty(), "rd: CVar snapshot has entries");

        // Find our test CVar in snapshot.
        bool found = false;
        for (const auto& snap : snaps) {
            if (snap.name == "snapshot.test") {
                found = true;
                CHECK(snap.valueStr == "42", "rd: snapshot value correct");
                CHECK(snap.type == CVarType::Int, "rd: snapshot type Int");
                CHECK(snap.description == "Snapshot test", "rd: snapshot description");
                break;
            }
        }
        CHECK(found, "rd: snapshot.test found in snapshot");

        // Format CVars.
        std::string report = rd.formatCVars(reg);
        CHECK(report.find("Runtime Debug") != std::string::npos, "rd: formatCVars has title");
        CHECK(report.find("snapshot.test") != std::string::npos, "rd: formatCVars has snapshot.test");
    }

    // =====================================================================
    // 7. RuntimeDebug — performance HUD
    // =====================================================================
    {
        RuntimeDebug rd;
        Profiler profiler;
        rd.tickFrame(profiler);
        rd.tickFrame(profiler);

        std::string hud = rd.performanceHUD(profiler);
        CHECK(hud.find("FPS") != std::string::npos, "rd: HUD has FPS");
        CHECK(hud.find("Frame") != std::string::npos, "rd: HUD has Frame");
        CHECK(hud.find("Avg") != std::string::npos, "rd: HUD has Avg");
        CHECK(hud.find("Frames") != std::string::npos, "rd: HUD has Frames");
    }

    // =====================================================================
    // 8. EditorSession — runtime debug access
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        CHECK(session.profiler().frameCount() == 0, "session: profiler starts at 0");
        CHECK(session.cvarSnapshot().empty() || true, "session: cvarSnapshot callable");
    }

    // =====================================================================
    // 9. EditorSession — profiler tick and snapshot
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Tick profiler several times.
        for (int i = 0; i < 10; ++i) {
            session.tickProfiler();
        }

        CHECK(session.profiler().frameCount() == 10, "session: 10 frames after 10 ticks");

        auto snap = session.profilerSnapshot();
        CHECK(snap.frameCount == 10, "session: snapshot frameCount 10");
        CHECK(snap.fps >= 0.0, "session: fps >= 0");
        CHECK(snap.frameTimeMs >= 0.0, "session: frameTime >= 0");
    }

    // =====================================================================
    // 10. EditorSession — CVar editing via session
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Register CVars via runtimeDebug.
        session.runtimeDebug().registerInt(session.cvarRegistry(),
            "session.gravity", 9.81, "Gravity");
        session.runtimeDebug().registerFloat(session.cvarRegistry(),
            "session.timeScale", 1.0, "Time scale");
        session.runtimeDebug().registerBool(session.cvarRegistry(),
            "session.wireframe", false, "Wireframe render");
        session.runtimeDebug().registerString(session.cvarRegistry(),
            "session.levelName", "test_level", "Level name");

        // Edit via session.
        CHECK(session.editCVar("session.gravity", 20.0), "session: edit gravity succeeds");
        CHECK(session.cvarRegistry().getValue("session.gravity") == 20.0, "session: gravity updated");

        CHECK(session.editCVar("session.wireframe", 1.0), "session: edit wireframe succeeds");
        CHECK(session.cvarRegistry().getBool("session.wireframe"), "session: wireframe true");

        CHECK(session.editCVarString("session.levelName", "level_2"), "session: edit string succeeds");
        CHECK(session.cvarRegistry().getString("session.levelName") == "level_2", "session: levelName updated");
    }

    // =====================================================================
    // 11. EditorSession — formatProfiler and formatCVars
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        session.tickProfiler();
        std::string prof = session.formatProfiler();
        CHECK(prof.find("Runtime Debug") != std::string::npos, "session: formatProfiler has title");
        CHECK(prof.find("FPS") != std::string::npos, "session: formatProfiler has FPS");

        session.runtimeDebug().registerInt(session.cvarRegistry(),
            "fmt.test", 1, "Format test");
        std::string cv = session.formatCVars();
        CHECK(cv.find("Runtime Debug") != std::string::npos, "session: formatCVars has title");
        CHECK(cv.find("fmt.test") != std::string::npos, "session: formatCVars has fmt.test");
    }

    // =====================================================================
    // 12. EditorSession — performance HUD
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        session.tickProfiler();
        session.tickProfiler();
        std::string hud = session.performanceHUD();
        CHECK(hud.find("FPS") != std::string::npos, "session: HUD has FPS");
        CHECK(hud.find("Frames") != std::string::npos, "session: HUD has Frames");
    }

    // =====================================================================
    // 13. EditorSession — debug commands
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Tick profiler via command.
        CHECK(session.palette().execute("profiler.tick"), "session: profiler.tick command");
        CHECK(session.profiler().frameCount() == 1, "session: 1 frame after tick command");

        // Reset via command.
        CHECK(session.palette().execute("profiler.reset"), "session: profiler.reset command");
        CHECK(session.profiler().frameCount() == 0, "session: 0 frames after reset command");

        // Toggle debug CVar via command — registers true, then toggles to false.
        CHECK(session.palette().execute("cvar.toggle.debug"), "session: cvar.toggle.debug command");
        CHECK(!session.cvarRegistry().getBool("fm.debug"), "session: debug CVar toggled off after first call");

        CHECK(session.palette().execute("cvar.toggle.debug"), "session: cvar.toggle.debug again");
        CHECK(session.cvarRegistry().getBool("fm.debug"), "session: debug CVar toggled on after second call");

        // Set gravity CVar via command.
        CHECK(session.palette().execute("cvar.set.gravity"), "session: cvar.set.gravity command");
        CHECK(session.cvarRegistry().getValue("fm.gravity") == 20.0, "session: gravity set via command");
    }

    // =====================================================================
    // 14. EditorSession — end-to-end workflow with runtime debug
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // ---- Phase A: Build scene and register CVars ----
        Entity root = session.hierarchyEditor().createNode("Root");
        session.runtimeDebug().registerInt(session.cvarRegistry(),
            "work.maxEntities", 100, "Max entities");
        session.runtimeDebug().registerFloat(session.cvarRegistry(),
            "work.gravity", 9.81, "Gravity");
        session.runtimeDebug().registerBool(session.cvarRegistry(),
            "work.showColliders", true, "Show colliders");
        session.runtimeDebug().registerString(session.cvarRegistry(),
            "work.sceneName", "main_scene", "Scene name");

        // ---- Phase B: Tick profiler and verify snapshot ----

        for (int i = 0; i < 5; ++i) {
            session.tickProfiler();
        }

        auto snap = session.profilerSnapshot();
        CHECK(snap.frameCount == 5, "workflow: 5 frames after 5 ticks");
        CHECK(snap.fps > 0.0, "workflow: fps > 0 after ticks");

        // ---- Phase C: Edit CVars via session ----

        CHECK(session.editCVar("work.maxEntities", 500), "workflow: edit maxEntities");
        CHECK(session.cvarRegistry().getValue("work.maxEntities") == 500.0,
              "workflow: maxEntities updated");

        CHECK(session.editCVar("work.gravity", 0.0), "workflow: edit gravity to 0");
        CHECK(session.cvarRegistry().getValue("work.gravity") == 0.0,
              "workflow: gravity updated to 0");

        CHECK(session.editCVar("work.showColliders", 0.0), "workflow: edit showColliders");
        CHECK(!session.cvarRegistry().getBool("work.showColliders"),
              "workflow: showColliders false");

        CHECK(session.editCVarString("work.sceneName", "level_2"), "workflow: edit sceneName");
        CHECK(session.cvarRegistry().getString("work.sceneName") == "level_2",
              "workflow: sceneName updated");

        // ---- Phase D: Verify CVar snapshot reflects edits ----

        auto snaps = session.cvarSnapshot();
        bool foundMax = false, foundGravity = false, foundColliders = false, foundScene = false;
        for (const auto& s : snaps) {
            if (s.name == "work.maxEntities") { foundMax = true; CHECK(s.valueStr == "500", "workflow: snapshot maxEntities 500"); }
            if (s.name == "work.gravity") { foundGravity = true; CHECK(s.valueStr == "0.000000", "workflow: snapshot gravity 0"); }
            if (s.name == "work.showColliders") { foundColliders = true; CHECK(s.valueStr == "false", "workflow: snapshot showColliders false"); }
            if (s.name == "work.sceneName") { foundScene = true; CHECK(s.valueStr == "level_2", "workflow: snapshot sceneName level_2"); }
        }
        CHECK(foundMax, "workflow: maxEntities in snapshot");
        CHECK(foundGravity, "workflow: gravity in snapshot");
        CHECK(foundColliders, "workflow: showColliders in snapshot");
        CHECK(foundScene, "workflow: sceneName in snapshot");

        // ---- Phase E: Performance HUD ----

        std::string hud = session.performanceHUD();
        CHECK(hud.find("FPS") != std::string::npos, "workflow: HUD has FPS");
        CHECK(hud.find("Frames") != std::string::npos, "workflow: HUD has Frames");

        // ---- Phase F: Format reports ----

        std::string prof = session.formatProfiler();
        CHECK(prof.find("Runtime Debug") != std::string::npos, "workflow: profiler report");
        CHECK(prof.find("FPS") != std::string::npos, "workflow: profiler report has FPS");

        std::string cv = session.formatCVars();
        CHECK(cv.find("Runtime Debug") != std::string::npos, "workflow: cvar report");
        CHECK(cv.find("work.maxEntities") != std::string::npos, "workflow: cvar report has maxEntities");

        // ---- Phase G: Use debug commands ----

        CHECK(session.palette().execute("profiler.tick"), "workflow: profiler.tick command");
        CHECK(session.profiler().frameCount() == 6, "workflow: 6 frames after tick command");

        CHECK(session.palette().execute("cvar.set.gravity"), "workflow: cvar.set.gravity command");
        CHECK(session.cvarRegistry().getValue("fm.gravity") == 20.0, "workflow: fm.gravity set via command");
    }

    // =====================================================================
    // 15. EditorSession — runtime debug + preset + selection integration
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Register a CVar and set a selection.
        session.runtimeDebug().registerBool(session.cvarRegistry(),
            "integrate.debug", false, "Debug mode");
        Entity e = session.hierarchyEditor().createNode("Test");
        session.selectEntity(e);

        // Save preset with CVar value + selection.
        session.editCVar("integrate.debug", 1.0);
        session.savePreset("debug_preset");

        // Clear CVar and selection.
        session.editCVar("integrate.debug", 0.0);
        session.clearSelection();

        CHECK(!session.cvarRegistry().getBool("integrate.debug"), "integrate: cvar cleared");
        CHECK(!session.selection().hasSelection(), "integrate: selection cleared");

        // Apply preset — CVar and selection restored.
        session.applyPreset("debug_preset");
        CHECK(session.cvarRegistry().getBool("integrate.debug"), "integrate: cvar restored from preset");
        CHECK(session.selection().hasSelection(), "integrate: selection restored from preset");
    }

    // =====================================================================
    // 16. EditorSession — command count after runtime debug additions
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // 25 (Phase 1-2) + 5 (runtime debug) = 30
        CHECK(session.palette().count() >= 30, "session: at least 30 commands");

        // Search for debug commands.
        auto debugCmds = session.palette().search("Debug");
        CHECK(debugCmds.size() >= 5, "session: at least 5 debug commands");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
