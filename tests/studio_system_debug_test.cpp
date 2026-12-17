// FM Engine — Step 25b: FM Studio Phase 3 — Live Physics/Memory/Audio Debugging.
// Covers: SystemDebug (physics/asset/audio/memory snapshots, format
// reports, body selection, memory tracking), EditorSession system
// debug integration (snapshots, format, body debug, memory tracking,
// commands, end-to-end workflow with selection binding).

#include <editor/Studio.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. SystemDebug — physics snapshot default
    // =====================================================================
    {
        SystemDebug sd;
        PhysicsInspector physInsp;
        auto snap = sd.physicsSnapshot(physInsp);
        CHECK(snap.bodyCount == 0, "sd: bodyCount 0 with null world");
        CHECK(snap.contactCount == 0, "sd: contactCount 0");
        CHECK(snap.jointCount == 0, "sd: jointCount 0");
        CHECK(snap.solverCount == 0, "sd: solverCount 0");
        CHECK(snap.gravity.x == 0.0f && snap.gravity.y == -9.81f && snap.gravity.z == 0.0f, "sd: default gravity");
    }

    // =====================================================================
    // 2. SystemDebug — physics snapshot with bodies
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsInspector physInsp(world);
        SystemDebug sd;

        // Add bodies.
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t id1 = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f, false);
        uint32_t id2 = world.createBody(box, fm::Vec3(0, 10, 0), 0.0f, true);

        auto snap = sd.physicsSnapshot(physInsp);
        CHECK(snap.bodyCount == 2, "sd: 2 bodies");
        CHECK(snap.dynamicCount == 1, "sd: 1 dynamic");
        CHECK(snap.staticCount == 1, "sd: 1 static");
        CHECK(snap.kinematicCount == 0, "sd: 0 kinematic");
    }

    // =====================================================================
    // 3. SystemDebug — body selection and detail
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsInspector physInsp(world);
        SystemDebug sd;

        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t id = world.createBody(box, fm::Vec3(2, 3, 4), 2.0f, false);

        // Select body.
        sd.selectBody(id, physInsp);
        CHECK(sd.hasSelectedBody(), "sd: has selected body");
        CHECK(sd.selectedBodyId() == id, "sd: selected body ID matches");
        CHECK(sd.selectedBody().id == id, "sd: selected body detail ID");
        CHECK(sd.selectedBody().mass == 2.0f, "sd: selected body mass");

        // Clear.
        sd.clearSelectedBody();
        CHECK(!sd.hasSelectedBody(), "sd: no selected body after clear");
    }

    // =====================================================================
    // 4. SystemDebug — formatPhysics
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsInspector physInsp(world);
        SystemDebug sd;

        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t id = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f, false);
        sd.selectBody(id, physInsp);

        std::string report = sd.formatPhysics(physInsp);
        CHECK(report.find("System Debug") != std::string::npos, "sd: formatPhysics has title");
        CHECK(report.find("Physics") != std::string::npos, "sd: formatPhysics has Physics");
        CHECK(report.find("Bodies") != std::string::npos, "sd: formatPhysics has Bodies");
        CHECK(report.find("Selected Body") != std::string::npos, "sd: formatPhysics has selected body");
    }

    // =====================================================================
    // 5. SystemDebug — asset snapshot
    // =====================================================================
    {
        AssetRegistry reg;
        AssetInspector insp(reg);
        SystemDebug sd;

        // Register assets of various types.
        reg.registerAsset("level1", AssetType::Scene, 8192);
        reg.registerAsset("music.wav", AssetType::AudioClip, 44100);
        reg.registerAsset("phys.json", AssetType::PhysicsWorld, 1024);
        reg.registerAsset("flow.json", AssetType::FlowGraph, 512);
        reg.registerAsset("script.fms", AssetType::ScriptProgram, 256);

        auto snap = sd.assetSnapshot(insp);
        CHECK(snap.totalAssets == 5, "sd: 5 assets");
        CHECK(snap.sceneCount == 1, "sd: 1 scene");
        CHECK(snap.audioCount == 1, "sd: 1 audio");
        CHECK(snap.physicsCount == 1, "sd: 1 physics");
        CHECK(snap.flowCount == 1, "sd: 1 flow");
        CHECK(snap.scriptCount == 1, "sd: 1 script");
    }

    // =====================================================================
    // 6. SystemDebug — formatAssets
    // =====================================================================
    {
        AssetRegistry reg;
        AssetInspector insp(reg);
        SystemDebug sd;

        reg.registerAsset("test", AssetType::Scene, 100);
        std::string report = sd.formatAssets(insp);
        CHECK(report.find("System Debug") != std::string::npos, "sd: formatAssets has title");
        CHECK(report.find("Assets") != std::string::npos, "sd: formatAssets has Assets");
        CHECK(report.find("Total") != std::string::npos, "sd: formatAssets has Total");
    }

    // =====================================================================
    // 7. SystemDebug — audio snapshot
    // =====================================================================
    {
        NullAudioBackend audio;
        audio.open();
        SystemDebug sd;

        auto snap = sd.audioSnapshot(audio);
        CHECK(snap.sourceCount == 0, "sd: 0 sources initially");

        // Create a source.
        AudioSource* src = audio.createSource();
        snap = sd.audioSnapshot(audio);
        CHECK(snap.sourceCount == 1, "sd: 1 source after create");

        std::string report = sd.formatAudio(audio);
        CHECK(report.find("System Debug") != std::string::npos, "sd: formatAudio has title");
        CHECK(report.find("Audio") != std::string::npos, "sd: formatAudio has Audio");
        CHECK(report.find("Sources") != std::string::npos, "sd: formatAudio has Sources");
    }

    // =====================================================================
    // 8. SystemDebug — memory tracking
    // =====================================================================
    {
        SystemDebug sd;
        CHECK(sd.memorySnapshot().liveCount == 0, "sd: 0 live initially");

        sd.trackAlloc(1024);
        sd.trackAlloc(2048);
        auto snap = sd.memorySnapshot();
        CHECK(snap.allocations == 2, "sd: 2 allocations");
        CHECK(snap.liveCount == 2, "sd: 2 live");
        CHECK(snap.estimatedBytes == 3072, "sd: 3072 bytes");

        sd.trackDealloc(1024);
        snap = sd.memorySnapshot();
        CHECK(snap.deallocations == 1, "sd: 1 deallocation");
        CHECK(snap.liveCount == 1, "sd: 1 live after dealloc");
        CHECK(snap.estimatedBytes == 2048, "sd: 2048 bytes after dealloc");

        std::string report = sd.formatMemory();
        CHECK(report.find("System Debug") != std::string::npos, "sd: formatMemory has title");
        CHECK(report.find("Memory") != std::string::npos, "sd: formatMemory has Memory");

        sd.resetMemoryTracker();
        CHECK(sd.memorySnapshot().liveCount == 0, "sd: 0 after reset");
    }

    // =====================================================================
    // 9. EditorSession — system debug access
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        CHECK(session.physicsDebugSnapshot().bodyCount == 0, "session: 0 bodies initially");
        CHECK(session.assetDebugSnapshot().totalAssets == 0, "session: 0 assets initially");
        CHECK(session.audioDebugSnapshot().sourceCount == 0, "session: 0 audio sources");
        CHECK(session.memoryDebugSnapshot().liveCount == 0, "session: 0 memory live");
    }

    // =====================================================================
    // 10. EditorSession — physics debug with bodies
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Add a body.
        Entity root = session.hierarchyEditor().createNode("Root");
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        session.physicsEditor().addBody(root, box, 1.0f, false);

        auto snap = session.physicsDebugSnapshot();
        CHECK(snap.bodyCount == 1, "session: 1 body");
        CHECK(snap.dynamicCount == 1, "session: 1 dynamic");

        // Select body for debug.
        auto bodies = session.physicsInspector().listBodies();
        CHECK(!bodies.empty(), "session: bodies list not empty");
        session.selectBodyForDebug(bodies[0].id);
        CHECK(session.systemDebug().hasSelectedBody(), "session: body selected for debug");

        // Format.
        std::string report = session.formatPhysicsDebug();
        CHECK(report.find("System Debug") != std::string::npos, "session: physics debug report");
        CHECK(report.find("Selected Body") != std::string::npos, "session: report has selected body");
    }

    // =====================================================================
    // 11. EditorSession — asset debug
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        session.assetRegistry().registerAsset("level1", AssetType::Scene, 8192);
        session.assetRegistry().registerAsset("music.wav", AssetType::AudioClip, 44100);

        auto snap = session.assetDebugSnapshot();
        CHECK(snap.totalAssets == 2, "session: 2 assets");
        CHECK(snap.sceneCount == 1, "session: 1 scene");
        CHECK(snap.audioCount == 1, "session: 1 audio");

        std::string report = session.formatAssetDebug();
        CHECK(report.find("Assets") != std::string::npos, "session: asset debug report");
    }

    // =====================================================================
    // 12. EditorSession — audio debug
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        auto snap = session.audioDebugSnapshot();
        CHECK(snap.sourceCount == 0, "session: 0 sources initially");

        // Play test audio via command.
        CHECK(session.palette().execute("debug.audio.play"), "session: debug.audio.play command");
        snap = session.audioDebugSnapshot();
        CHECK(snap.sourceCount == 1, "session: 1 source after play command");

        std::string report = session.formatAudioDebug();
        CHECK(report.find("Audio") != std::string::npos, "session: audio debug report");
    }

    // =====================================================================
    // 13. EditorSession — memory debug
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        session.trackMemoryAlloc(1000);
        session.trackMemoryAlloc(2000);
        auto snap = session.memoryDebugSnapshot();
        CHECK(snap.liveCount == 2, "session: 2 live after allocs");
        CHECK(snap.estimatedBytes == 3000, "session: 3000 bytes");

        session.trackMemoryDealloc(1000);
        snap = session.memoryDebugSnapshot();
        CHECK(snap.liveCount == 1, "session: 1 live after dealloc");

        std::string report = session.formatMemoryDebug();
        CHECK(report.find("Memory") != std::string::npos, "session: memory debug report");

        // Reset.
        session.resetMemoryDebug();
        CHECK(session.memoryDebugSnapshot().liveCount == 0, "session: 0 after reset");
    }

    // =====================================================================
    // 14. EditorSession — system debug commands
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // Add a body.
        Entity root = session.hierarchyEditor().createNode("Root");
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        session.physicsEditor().addBody(root, box, 1.0f, false);

        // Physics debug command — steps physics and captures contacts.
        CHECK(session.palette().execute("debug.physics"), "session: debug.physics command");

        // Select body via command.
        CHECK(session.palette().execute("debug.select_body"), "session: debug.select_body command");
        CHECK(session.systemDebug().hasSelectedBody(), "session: body selected via command");

        // Clear body via command.
        CHECK(session.palette().execute("debug.clear_body"), "session: debug.clear_body command");
        CHECK(!session.systemDebug().hasSelectedBody(), "session: body cleared via command");

        // Memory reset command.
        session.trackMemoryAlloc(500);
        CHECK(session.palette().execute("debug.memory.reset"), "session: debug.memory.reset command");
        CHECK(session.memoryDebugSnapshot().liveCount == 0, "session: memory reset via command");
    }

    // =====================================================================
    // 15. EditorSession — end-to-end workflow with system debug
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // ---- Phase A: Build scene with hierarchy, physics, assets ----

        Entity root = session.hierarchyEditor().createNode("Root");
        Entity child = session.hierarchyEditor().createNode("Child", root);

        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        session.physicsEditor().addBody(root, box, 1.0f, false);

        session.assetRegistry().registerAsset("level1", AssetType::Scene, 8192);
        session.assetRegistry().registerAsset("music.wav", AssetType::AudioClip, 44100);
        session.assetRegistry().registerAsset("script.fms", AssetType::ScriptProgram, 256);

        // ---- Phase B: Physics debug snapshot ----

        auto physSnap = session.physicsDebugSnapshot();
        CHECK(physSnap.bodyCount == 1, "workflow: 1 body");
        CHECK(physSnap.dynamicCount == 1, "workflow: 1 dynamic");

        // ---- Phase C: Step physics and check contacts ----

        session.physicsInspector().step(1.0f / 60.0f);
        auto physSnap2 = session.physicsDebugSnapshot();
        CHECK(physSnap2.bodyCount == 1, "workflow: still 1 body after step");

        // ---- Phase D: Select body for debug ----

        auto bodies = session.physicsInspector().listBodies();
        CHECK(!bodies.empty(), "workflow: bodies available");
        session.selectBodyForDebug(bodies[0].id);
        CHECK(session.systemDebug().hasSelectedBody(), "workflow: body selected");
        CHECK(session.systemDebug().selectedBody().id == bodies[0].id, "workflow: selected body ID matches");

        std::string physReport = session.formatPhysicsDebug();
        CHECK(physReport.find("Selected Body") != std::string::npos, "workflow: physics report has body");

        // ---- Phase E: Asset debug snapshot ----

        auto assetSnap = session.assetDebugSnapshot();
        CHECK(assetSnap.totalAssets == 3, "workflow: 3 assets");
        CHECK(assetSnap.sceneCount == 1, "workflow: 1 scene");
        CHECK(assetSnap.audioCount == 1, "workflow: 1 audio");
        CHECK(assetSnap.scriptCount == 1, "workflow: 1 script");

        std::string assetReport = session.formatAssetDebug();
        CHECK(assetReport.find("Assets") != std::string::npos, "workflow: asset report");

        // ---- Phase F: Audio debug ----

        session.palette().execute("debug.audio.play");
        auto audioSnap = session.audioDebugSnapshot();
        CHECK(audioSnap.sourceCount == 1, "workflow: 1 audio source");

        std::string audioReport = session.formatAudioDebug();
        CHECK(audioReport.find("Audio") != std::string::npos, "workflow: audio report");

        // ---- Phase G: Memory debug ----

        session.trackMemoryAlloc(1024);
        session.trackMemoryAlloc(2048);
        session.trackMemoryAlloc(4096);
        auto memSnap = session.memoryDebugSnapshot();
        CHECK(memSnap.liveCount == 3, "workflow: 3 memory allocations");
        CHECK(memSnap.estimatedBytes == 7168, "workflow: 7168 bytes tracked");

        session.trackMemoryDealloc(1024);
        memSnap = session.memoryDebugSnapshot();
        CHECK(memSnap.liveCount == 2, "workflow: 2 live after dealloc");

        std::string memReport = session.formatMemoryDebug();
        CHECK(memReport.find("Memory") != std::string::npos, "workflow: memory report");

        // ---- Phase H: Combined debug report ----

        std::string allReport = session.formatAllDebug();
        CHECK(allReport.find("Physics") != std::string::npos, "workflow: combined report has Physics");
        CHECK(allReport.find("Assets") != std::string::npos, "workflow: combined report has Assets");
        CHECK(allReport.find("Audio") != std::string::npos, "workflow: combined report has Audio");
        CHECK(allReport.find("Memory") != std::string::npos, "workflow: combined report has Memory");

        // ---- Phase I: Selection + physics debug binding ----

        // Select the root entity, then select its body for debug.
        session.selectEntity(root);
        CHECK(session.selection().isEntity(), "workflow: root entity selected");
        session.selectBodyForDebug(bodies[0].id);
        CHECK(session.systemDebug().hasSelectedBody(), "workflow: body debug selected alongside entity");

        // ---- Phase J: Use system debug commands ----

        CHECK(session.palette().execute("debug.physics"), "workflow: debug.physics command");
        CHECK(session.palette().execute("debug.select_body"), "workflow: debug.select_body command");
        CHECK(session.systemDebug().hasSelectedBody(), "workflow: body re-selected via command");
        CHECK(session.palette().execute("debug.clear_body"), "workflow: debug.clear_body command");
        CHECK(!session.systemDebug().hasSelectedBody(), "workflow: body cleared via command");
    }

    // =====================================================================
    // 16. EditorSession — command count after system debug additions
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        EditorSession session;
        session.init(scene, world);

        // 30 (Phase 1-3 runtime) + 6 (system debug) = 36
        CHECK(session.palette().count() >= 35, "session: at least 35 commands");

        // Search for system debug commands.
        auto sysCmds = session.palette().search("System Debug");
        CHECK(sysCmds.size() >= 5, "session: at least 5 system debug commands");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
