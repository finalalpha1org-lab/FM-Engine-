// FM Engine — Step 24m: Cross-Asset workflow test.
//
// Wires together AssetInspector, SceneInspector, PrefabManager, and
// PhysicsSceneEditor/PhysicsInspector in a realistic level-building
// workflow:
//
//   Phase 1: Register assets (scene, audio, physics, flow, script)
//   Phase 2: Build scene with hierarchy + prefab instantiation
//   Phase 3: Add physics bodies + step world + inspect
//   Phase 4: Track cross-asset references (scene -> audio/physics/script)
//   Phase 5: Serialize scene + verify asset registry consistency
//   Phase 6: Full cross-asset workflow — build, populate, simulate,
//            serialize, load, verify all inspectors agree
//   Phase 7: Cleanup — unregister assets, release references, verify

#include <editor/AssetInspector.h>
#include <editor/SceneInspector.h>
#include <editor/HierarchyEditor.h>
#include <editor/PhysicsInspector.h>
#include <ecs/Scene.h>
#include <physics/Physics.h>
#include <physics/PhysicsScene.h>

#include <cstdio>
#include <string>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // Phase 1: Register assets of all types
    // =====================================================================
    {
        AssetRegistry reg;
        AssetInspector ainsp(reg);

        uint32_t sceneId = reg.registerAsset("level1", AssetType::Scene, 8192,
                                             "/scenes/level1.json", "main level scene");
        uint32_t audioId = reg.registerAsset("level1_music", AssetType::AudioClip,
                                             441000, "/audio/level1.wav", "44100Hz stereo");
        uint32_t sfxId = reg.registerAsset("level1_sfx", AssetType::AudioClip,
                                           88200, "/audio/level1_sfx.wav", "44100Hz mono");
        uint32_t scriptId = reg.registerAsset("level1_script", AssetType::ScriptProgram,
                                              512, "/scripts/level1.fms", "player controller");
        uint32_t flowId = reg.registerAsset("level1_graph", AssetType::FlowGraph,
                                            1024, "/flow/level1.json", "behavior graph");
        uint32_t physId = reg.registerAsset("level1_physics", AssetType::PhysicsWorld,
                                            2048, "/physics/level1", "physics world");

        CHECK(reg.count() == 6, "cross: 6 assets registered");

        auto stats = ainsp.stats();
        CHECK(stats.sceneCount == 1, "cross: 1 scene asset");
        CHECK(stats.audioCount == 2, "cross: 2 audio assets");
        CHECK(stats.scriptCount == 1, "cross: 1 script asset");
        CHECK(stats.flowCount == 1, "cross: 1 flow asset");
        CHECK(stats.physicsCount == 1, "cross: 1 physics asset");

        // Verify all assets are findable.
        CHECK(reg.findById(sceneId) != nullptr, "cross: scene asset findable");
        CHECK(reg.findById(audioId) != nullptr, "cross: audio asset findable");
        CHECK(reg.findByName("level1") != nullptr, "cross: scene asset findable by name");
    }

    // =====================================================================
    // Phase 2: Build scene with hierarchy + prefab instantiation
    // =====================================================================
    {
        AssetRegistry reg;
        Scene scene;
        HierarchyEditor hier(&scene);
        PrefabManager pm(scene);
        AssetInspector ainsp(reg);
        SceneInspector sinsp(scene);

        // Register the scene as an asset.
        uint32_t sceneId = reg.registerAsset("level1", AssetType::Scene, 8192,
                                             "/scenes/level1.json");

        // Build hierarchy.
        Entity ground = hier.createNode("Ground");
        Entity player = hier.createNode("Player", ground);
        Entity enemy = hier.createNode("Enemy", ground);

        // Position entities.
        scene.getTransform(ground).position = fm::Vec3(0, 0, 0);
        scene.getTransform(player).position = fm::Vec3(0, 5, 0);
        scene.getTransform(enemy).position = fm::Vec3(5, 5, 0);

        // Create a prefab from the player template.
        Scene::Prefab playerPrefab;
        playerPrefab.components.push_back(player);
        pm.registerPrefab("PlayerTemplate", playerPrefab);

        // Instantiate a second player from the prefab.
        Entity player2 = pm.instantiate("PlayerTemplate");
        CHECK(player2.isValid(), "cross: prefab instantiate returns valid entity");
        scene.getTransform(player2).position = fm::Vec3(-3, 5, 0);

        // Verify scene inspector sees everything.
        CHECK(sinsp.meta().entityCount == 4, "cross: 4 entities in scene");
        auto hs = sinsp.hierarchyStats();
        CHECK(hs.totalEntities == 4, "cross: hierarchy 4 entities");
        CHECK(hs.rootCount == 2, "cross: hierarchy 2 roots (Ground + Player2)");

        // Verify asset registry still consistent.
        CHECK(reg.count() == 1, "cross: 1 asset registered");
        CHECK(ainsp.stats().sceneCount == 1, "cross: 1 scene asset");

        // Serialize scene and verify.
        SceneSerializer ser(scene);
        std::string json = ser.serialize();
        CHECK(!json.empty(), "cross: scene serializes");

        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "cross: scene deserializes");
        CHECK(scene2.entityCount() == 4, "cross: 4 entities after deserialize");

        // Diff — no drift.
        auto diff = ser2.diffAgainstJson(json);
        CHECK(diff.positionChanged == 0, "cross: no position drift in roundtrip");
    }

    // =====================================================================
    // Phase 3: Add physics bodies + step + inspect
    // =====================================================================
    {
        AssetRegistry reg;
        Scene scene;
        PhysicsWorld world;
        PhysicsScene pscene(world, scene);
        HierarchyEditor hier(&scene);
        PhysicsSceneEditor physEditor(world, &pscene);
        PhysicsInspector physInsp(world);
        AssetInspector ainsp(reg);
        SceneInspector sinsp(scene);

        // Register assets.
        uint32_t sceneId = reg.registerAsset("level1", AssetType::Scene, 8192);
        uint32_t physId = reg.registerAsset("level1_physics", AssetType::PhysicsWorld, 2048);

        world.setGravity(fm::Vec3(0, -9.81f, 0));

        // Build hierarchy.
        Entity ground = hier.createNode("Ground");
        Entity ball = hier.createNode("Ball", ground);
        scene.getTransform(ball).position = fm::Vec3(0, 5, 0);

        // Add physics.
        Collider groundC;
        groundC.type = Collider::Type::Box;
        groundC.halfExtents = fm::Vec3(5, 0.5f, 5);
        physEditor.addBody(ground, groundC, 1.0f, true);

        Collider ballC;
        ballC.type = Collider::Type::Sphere;
        ballC.radius = 0.5f;
        uint32_t ballBody = physEditor.addBody(ball, ballC, 1.0f, false);

        // Verify cross-asset state.
        CHECK(sinsp.meta().entityCount == 2, "cross: 2 entities in scene");
        CHECK(physInsp.stats().bodyCount == 2, "cross: 2 physics bodies");
        CHECK(ainsp.stats().sceneCount == 1, "cross: 1 scene asset");
        CHECK(ainsp.stats().physicsCount == 1, "cross: 1 physics asset");

        // Track scene -> physics reference.
        AssetReferenceTracker tracker(reg);
        CHECK(tracker.addReference(sceneId, physId), "cross: scene references physics");
        CHECK(reg.findById(physId)->refCount == 2, "cross: physics ref count 2 (initial + scene)");

        // Step physics.
        for (int i = 0; i < 60; ++i) physInsp.step(1.0f / 60.0f);

        CHECK(physInsp.contactCount() > 0, "cross: ball contacts ground");

        // Sync physics to scene.
        pscene.syncToTransforms();
        CHECK(scene.getTransform(ball).position.y < 1.5f,
              "cross: ball transform synced from physics");

        // Serialize scene.
        SceneSerializer ser(scene);
        std::string json = ser.serialize();
        CHECK(!json.empty(), "cross: scene serializes after physics");

        // Deserialize + verify.
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "cross: scene deserializes after physics");
        CHECK(scene2.entityCount() == 2, "cross: 2 entities after deserialize");

        // Release reference.
        tracker.removeReference(sceneId, physId);
        CHECK(reg.findById(physId)->refCount == 1, "cross: physics ref count back to 1");
    }

    // =====================================================================
    // Phase 4: Cross-asset reference tracking
    // =====================================================================
    {
        AssetRegistry reg;
        AssetReferenceTracker tracker(reg);
        AssetInspector ainsp(reg);

        // Register a full level's assets.
        uint32_t level = reg.registerAsset("level1", AssetType::Scene, 8192);
        uint32_t music = reg.registerAsset("level1_music", AssetType::AudioClip, 441000);
        uint32_t sfx = reg.registerAsset("level1_sfx", AssetType::AudioClip, 88200);
        uint32_t script = reg.registerAsset("level1_script", AssetType::ScriptProgram, 512);
        uint32_t graph = reg.registerAsset("level1_graph", AssetType::FlowGraph, 1024);
        uint32_t phys = reg.registerAsset("level1_physics", AssetType::PhysicsWorld, 2048);

        // Level references everything.
        CHECK(tracker.addReference(level, music), "cross: level -> music");
        CHECK(tracker.addReference(level, sfx), "cross: level -> sfx");
        CHECK(tracker.addReference(level, script), "cross: level -> script");
        CHECK(tracker.addReference(level, graph), "cross: level -> graph");
        CHECK(tracker.addReference(level, phys), "cross: level -> physics");

        // Verify ref counts.
        CHECK(reg.findById(music)->refCount == 2, "cross: music ref count 2");
        CHECK(reg.findById(sfx)->refCount == 2, "cross: sfx ref count 2");
        CHECK(reg.findById(script)->refCount == 2, "cross: script ref count 2");
        CHECK(reg.findById(graph)->refCount == 2, "cross: graph ref count 2");
        CHECK(reg.findById(phys)->refCount == 2, "cross: physics ref count 2");
        CHECK(reg.findById(level)->refCount == 1, "cross: level ref count 1");

        // Reference report.
        std::string report = tracker.formatReport();
        CHECK(report.find("level1") != std::string::npos, "cross: report has level name");
        CHECK(report.find("level1_music") != std::string::npos, "cross: report has music name");

        // Stats still consistent.
        auto stats = ainsp.stats();
        CHECK(stats.totalAssets == 6, "cross: 6 assets in stats");
        CHECK(stats.audioCount == 2, "cross: 2 audio in stats");
    }

    // =====================================================================
    // Phase 5: Serialize + asset registry consistency
    // =====================================================================
    {
        AssetRegistry reg;
        Scene scene;
        HierarchyEditor hier(&scene);
        PrefabManager pm(scene);
        AssetInspector ainsp(reg);
        SceneInspector sinsp(scene);
        SceneSerializer ser(scene);

        // Register assets.
        uint32_t sceneId = reg.registerAsset("level1", AssetType::Scene, 8192);
        uint32_t audioId = reg.registerAsset("level1_music", AssetType::AudioClip, 441000);
        uint32_t scriptId = reg.registerAsset("level1_script", AssetType::ScriptProgram, 512);

        // Build scene.
        Entity root = hier.createNode("Root");
        Entity child = hier.createNode("Child", root);
        scene.getTransform(root).position = fm::Vec3(1, 2, 3);
        scene.getTransform(child).position = fm::Vec3(4, 5, 6);

        // Register a prefab.
        Scene::Prefab p;
        Entity t = scene.createEntity();
        p.components.push_back(t);
        pm.registerPrefab("Template", p);

        // Serialize scene.
        std::string json = ser.serialize();
        CHECK(!json.empty(), "cross: scene serializes");

        // Deserialize into fresh scene.
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "cross: scene deserializes");
        CHECK(scene2.entityCount() == 3, "cross: 3 entities after deserialize");

        // Verify scene2 inspector consistent.
        SceneInspector sinsp2(scene2);
        CHECK(sinsp2.meta().entityCount == 3, "cross: scene2 inspector 3 entities");

        // Asset registry unchanged.
        CHECK(ainsp.stats().sceneCount == 1, "cross: asset registry scene count still 1");
        CHECK(ainsp.stats().audioCount == 1, "cross: asset registry audio count still 1");
        CHECK(ainsp.stats().scriptCount == 1, "cross: asset registry script count still 1");

        // Reference report.
        AssetReferenceTracker tracker(reg);
        tracker.addReference(sceneId, audioId);
        tracker.addReference(sceneId, scriptId);

        std::string report = tracker.formatReport();
        CHECK(report.find("level1") != std::string::npos, "cross: reference report has scene");
        CHECK(report.find("level1_music") != std::string::npos, "cross: reference report has music");
    }

    // =====================================================================
    // Phase 6: Full cross-asset workflow
    // =====================================================================
    {
        AssetRegistry reg;
        Scene scene;
        PhysicsWorld world;
        PhysicsScene pscene(world, scene);
        HierarchyEditor hier(&scene);
        PhysicsSceneEditor physEditor(world, &pscene);
        PhysicsInspector physInsp(world);
        AssetInspector ainsp(reg);
        SceneInspector sinsp(scene);
        SceneSerializer ser(scene);
        AssetReferenceTracker tracker(reg);

        world.setGravity(fm::Vec3(0, -9.81f, 0));

        // --- Register all level assets ---
        uint32_t levelId = reg.registerAsset("level1", AssetType::Scene, 8192);
        uint32_t musicId = reg.registerAsset("level1_music", AssetType::AudioClip, 441000);
        uint32_t sfxId = reg.registerAsset("level1_sfx", AssetType::AudioClip, 88200);
        uint32_t scriptId = reg.registerAsset("level1_script", AssetType::ScriptProgram, 512);
        uint32_t graphId = reg.registerAsset("level1_graph", AssetType::FlowGraph, 1024);
        uint32_t physId = reg.registerAsset("level1_physics", AssetType::PhysicsWorld, 2048);

        // --- Track level -> assets dependencies ---
        tracker.addReference(levelId, musicId);
        tracker.addReference(levelId, sfxId);
        tracker.addReference(levelId, scriptId);
        tracker.addReference(levelId, graphId);
        tracker.addReference(levelId, physId);

        // --- Build scene ---
        Entity ground = hier.createNode("Ground");
        Entity player = hier.createNode("Player", ground);
        Entity ball = hier.createNode("Ball", ground);
        scene.getTransform(player).position = fm::Vec3(0, 5, 0);
        scene.getTransform(ball).position = fm::Vec3(2, 2, 0);

        // --- Add physics ---
        Collider groundC;
        groundC.type = Collider::Type::Box;
        groundC.halfExtents = fm::Vec3(5, 0.5f, 5);
        physEditor.addBody(ground, groundC, 1.0f, true);

        Collider ballC;
        ballC.type = Collider::Type::Sphere;
        ballC.radius = 0.5f;
        physEditor.addBody(ball, ballC, 1.0f, false);

        // --- Verify all inspectors agree ---
        CHECK(sinsp.meta().entityCount == 3, "workflow: 3 entities in scene");
        CHECK(physInsp.stats().bodyCount == 2, "workflow: 2 physics bodies");
        CHECK(ainsp.stats().totalAssets == 6, "workflow: 6 assets in registry");
        CHECK(ainsp.stats().sceneCount == 1, "workflow: 1 scene asset");
        CHECK(ainsp.stats().audioCount == 2, "workflow: 2 audio assets");
        CHECK(ainsp.stats().scriptCount == 1, "workflow: 1 script asset");
        CHECK(ainsp.stats().flowCount == 1, "workflow: 1 flow asset");
        CHECK(ainsp.stats().physicsCount == 1, "workflow: 1 physics asset");

        // --- Verify ref counts ---
        CHECK(reg.findById(musicId)->refCount == 2, "workflow: music ref count 2");
        CHECK(reg.findById(physId)->refCount == 2, "workflow: physics ref count 2");
        CHECK(reg.findById(levelId)->refCount == 1, "workflow: level ref count 1");

        // --- Step physics ---
        for (int i = 0; i < 60; ++i) {
            physInsp.step(1.0f / 60.0f);
            pscene.syncToTransforms();
        }

        CHECK(physInsp.contactCount() > 0, "workflow: ball contacts ground");
        CHECK(scene.getTransform(ball).position.y < 1.5f, "workflow: ball fell to ground");

        // --- Serialize scene ---
        std::string json = ser.serialize();
        CHECK(!json.empty(), "workflow: scene serializes");

        // --- Deserialize into fresh scene ---
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "workflow: scene deserializes");
        CHECK(scene2.entityCount() == 3, "workflow: 3 entities after deserialize");

        // --- Verify scene2 inspector ---
        SceneInspector sinsp2(scene2);
        CHECK(sinsp2.meta().entityCount == 3, "workflow: scene2 inspector 3 entities");

        // --- Verify asset registry unchanged ---
        CHECK(ainsp.stats().totalAssets == 6, "workflow: asset registry 6 assets after roundtrip");
        CHECK(ainsp.stats().sceneCount == 1, "workflow: asset registry scene count unchanged");

        // --- Panels ---
        std::string aPanel = ainsp.formatPanel();
        CHECK(aPanel.find("Asset Registry") != std::string::npos, "workflow: asset panel header");
        std::string sPanel = sinsp.formatPanel();
        CHECK(sPanel.find("Scene") != std::string::npos, "workflow: scene panel header");
        std::string pPanel = physInsp.formatPanel();
        CHECK(pPanel.find("Physics World") != std::string::npos, "workflow: physics panel header");

        // --- Release references and verify ---
        tracker.removeReference(levelId, musicId);
        tracker.removeReference(levelId, sfxId);
        tracker.removeReference(levelId, scriptId);
        tracker.removeReference(levelId, graphId);
        tracker.removeReference(levelId, physId);

        CHECK(reg.findById(musicId)->refCount == 1, "workflow: music ref count back to 1");
        CHECK(reg.findById(sfxId)->refCount == 1, "workflow: sfx ref count back to 1");
        CHECK(reg.findById(scriptId)->refCount == 1, "workflow: script ref count back to 1");
        CHECK(reg.findById(graphId)->refCount == 1, "workflow: graph ref count back to 1");
        CHECK(reg.findById(physId)->refCount == 1, "workflow: physics ref count back to 1");
    }

    // =====================================================================
    // Phase 7: Cleanup — unregister assets
    // =====================================================================
    {
        AssetRegistry reg;
        AssetReferenceTracker tracker(reg);
        AssetInspector ainsp(reg);

        uint32_t a = reg.registerAsset("a", AssetType::Scene, 100);
        uint32_t b = reg.registerAsset("b", AssetType::AudioClip, 200);
        uint32_t c = reg.registerAsset("c", AssetType::PhysicsWorld, 300);

        tracker.addReference(a, b);
        tracker.addReference(a, c);

        CHECK(reg.count() == 3, "cleanup: 3 assets before cleanup");

        // Remove references first.
        tracker.removeReference(a, b);
        tracker.removeReference(a, c);

        // Unregister all.
        CHECK(reg.unregisterAsset(a), "cleanup: unregister a");
        CHECK(reg.unregisterAsset(b), "cleanup: unregister b");
        CHECK(reg.unregisterAsset(c), "cleanup: unregister c");

        CHECK(reg.count() == 0, "cleanup: 0 assets after cleanup");
        CHECK(ainsp.stats().totalAssets == 0, "cleanup: inspector 0 assets");

        // Unregister invalid.
        CHECK(!reg.unregisterAsset(9999), "cleanup: unregister invalid fails");

        // Reference report after cleanup.
        std::string report = tracker.formatReport();
        CHECK(report.find("No references") != std::string::npos ||
              report.find("a") == std::string::npos,
              "cleanup: references cleared after unregister");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
