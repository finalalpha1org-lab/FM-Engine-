// FM Engine — Step 24l: AssetInspector test.
// Covers: AssetRegistry (register/unregister/lookup/type indexing),
// AssetInspector (listing, stats, filtering, formatPanel),
// AssetReferenceTracker (ref counting, dependency tracking).

#include <editor/AssetInspector.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Empty registry
    // =====================================================================
    {
        AssetRegistry reg;
        AssetInspector insp(reg);

        CHECK(reg.count() == 0, "inspector: empty registry count");
        CHECK(insp.listAssets().empty(), "inspector: empty registry asset list");
        CHECK(insp.stats().totalAssets == 0, "inspector: empty registry stats");

        std::string panel = insp.formatPanel();
        CHECK(panel.find("Asset Registry") != std::string::npos, "inspector: panel header");
    }

    // =====================================================================
    // 2. Register assets of different types
    // =====================================================================
    {
        AssetRegistry reg;
        AssetInspector insp(reg);

        uint32_t a1 = reg.registerAsset("music.wav", AssetType::AudioClip, 441000, "/audio/music.wav", "44100Hz stereo");
        uint32_t a2 = reg.registerAsset("sfx.wav", AssetType::AudioClip, 88200, "/audio/sfx.wav", "44100Hz mono");
        uint32_t s1 = reg.registerAsset("level1", AssetType::Scene, 2048, "/scenes/level1.json");
        uint32_t p1 = reg.registerAsset("physics_level1", AssetType::PhysicsWorld, 1024, "/physics/level1");
        uint32_t f1 = reg.registerAsset("behavior_graph", AssetType::FlowGraph, 512, "/flow/behavior.json");
        uint32_t sc1 = reg.registerAsset("player_script", AssetType::ScriptProgram, 256, "/scripts/player.fms");

        CHECK(reg.count() == 6, "inspector: 6 assets registered");
        CHECK(a1 != 0 && a2 != 0 && s1 != 0 && p1 != 0 && f1 != 0 && sc1 != 0,
              "inspector: all asset ids non-zero");

        // Check type counts
        auto stats = insp.stats();
        CHECK(stats.audioCount == 2, "inspector: 2 audio clips");
        CHECK(stats.sceneCount == 1, "inspector: 1 scene");
        CHECK(stats.physicsCount == 1, "inspector: 1 physics world");
        CHECK(stats.flowCount == 1, "inspector: 1 flow graph");
        CHECK(stats.scriptCount == 1, "inspector: 1 script program");

        // Check total size
        CHECK(stats.totalSize == 441000 + 88200 + 2048 + 1024 + 512 + 256,
              "inspector: total size correct");

        // Check available types
        auto types = insp.availableTypes();
        CHECK(types.size() == 5, "inspector: 5 asset types available");
    }

    // =====================================================================
    // 3. Lookup by id and name
    // =====================================================================
    {
        AssetRegistry reg;
        uint32_t id = reg.registerAsset("test_asset", AssetType::Custom, 128);

        const AssetMeta* byId = reg.findById(id);
        CHECK(byId != nullptr, "inspector: lookup by id");
        CHECK(byId->name == "test_asset", "inspector: asset name from lookup");
        CHECK(byId->type == AssetType::Custom, "inspector: asset type from lookup");
        CHECK(byId->size == 128, "inspector: asset size from lookup");

        const AssetMeta* byName = reg.findByName("test_asset");
        CHECK(byName != nullptr, "inspector: lookup by name");
        CHECK(byName->id == id, "inspector: id matches from name lookup");

        // Invalid lookups
        CHECK(reg.findById(9999) == nullptr, "inspector: invalid id returns null");
        CHECK(reg.findByName("nonexistent") == nullptr, "inspector: invalid name returns null");
    }

    // =====================================================================
    // 4. Type-filtered listing
    // =====================================================================
    {
        AssetRegistry reg;
        reg.registerAsset("a1.wav", AssetType::AudioClip, 100);
        reg.registerAsset("a2.wav", AssetType::AudioClip, 200);
        reg.registerAsset("scene1", AssetType::Scene, 300);
        reg.registerAsset("flow1", AssetType::FlowGraph, 400);

        AssetInspector insp(reg);

        auto audio = insp.listByType(AssetType::AudioClip);
        CHECK(audio.size() == 2, "inspector: 2 audio assets by type");

        auto scenes = insp.listByType(AssetType::Scene);
        CHECK(scenes.size() == 1, "inspector: 1 scene by type");

        auto flows = insp.listByType(AssetType::FlowGraph);
        CHECK(flows.size() == 1, "inspector: 1 flow graph by type");

        auto textures = insp.listByType(AssetType::Texture);
        CHECK(textures.empty(), "inspector: no textures by type");
    }

    // =====================================================================
    // 5. Reference counting
    // =====================================================================
    {
        AssetRegistry reg;
        uint32_t id = reg.registerAsset("ref_test", AssetType::Scene, 100);

        // Initial ref count is 1 (registration).
        CHECK(reg.findById(id)->refCount == 1, "inspector: initial ref count 1");

        // Add refs.
        reg.addRef(id);
        reg.addRef(id);
        CHECK(reg.findById(id)->refCount == 3, "inspector: ref count after 2 addRef");

        // Release.
        CHECK(!reg.release(id), "inspector: release does not hit 0 yet");
        CHECK(reg.findById(id)->refCount == 2, "inspector: ref count after 1 release");

        CHECK(!reg.release(id), "inspector: release does not hit 0 yet (2)");
        CHECK(reg.findById(id)->refCount == 1, "inspector: ref count after 2 releases");

        CHECK(reg.release(id), "inspector: release hits 0");
        CHECK(reg.findById(id)->refCount == 0, "inspector: ref count is 0");

        // Release on 0 ref — no crash.
        reg.release(id);
        CHECK(reg.findById(id)->refCount == 0, "inspector: release on 0 stays 0");

        // Invalid id.
        CHECK(!reg.addRef(9999), "inspector: addRef invalid id fails");
        CHECK(!reg.release(9999), "inspector: release invalid id fails");
    }

    // =====================================================================
    // 6. Unregister assets
    // =====================================================================
    {
        AssetRegistry reg;
        uint32_t a = reg.registerAsset("asset_a", AssetType::Custom, 100);
        uint32_t b = reg.registerAsset("asset_b", AssetType::Custom, 200);

        CHECK(reg.count() == 2, "inspector: 2 assets before unregister");
        CHECK(reg.unregisterAsset(a), "inspector: unregister succeeds");
        CHECK(reg.count() == 1, "inspector: 1 asset after unregister");
        CHECK(reg.findById(a) == nullptr, "inspector: unregistered asset gone");
        CHECK(reg.findByName("asset_a") == nullptr, "inspector: unregistered name gone");

        // Unregister invalid id.
        CHECK(!reg.unregisterAsset(9999), "inspector: unregister invalid id fails");
    }

    // =====================================================================
    // 7. Rename and update
    // =====================================================================
    {
        AssetRegistry reg;
        uint32_t id = reg.registerAsset("old_name", AssetType::Scene, 100);

        CHECK(reg.renameAsset(id, "new_name"), "inspector: rename succeeds");
        CHECK(reg.findByName("new_name") != nullptr, "inspector: renamed name found");
        CHECK(reg.findByName("old_name") == nullptr, "inspector: old name gone after rename");

        CHECK(reg.updateExtraInfo(id, "updated info"), "inspector: update extra info");
        CHECK(reg.findById(id)->extraInfo == "updated info", "inspector: extra info updated");

        // Invalid operations.
        CHECK(!reg.renameAsset(9999, "x"), "inspector: rename invalid id fails");
        CHECK(!reg.updateExtraInfo(9999, "x"), "inspector: update invalid id fails");
    }

    // =====================================================================
    // 8. Pointer tracking
    // =====================================================================
    {
        AssetRegistry reg;
        int dummy = 42;
        uint32_t id = reg.trackPointer("ptr_asset", AssetType::Custom,
                                       &dummy, 4, "mem://dummy", "tracked pointer");

        CHECK(reg.pointer(id) == &dummy, "inspector: pointer tracked correctly");

        // Unregister clears pointer.
        reg.unregisterAsset(id);
        CHECK(reg.pointer(id) == nullptr, "inspector: pointer cleared on unregister");

        // Invalid pointer lookup.
        CHECK(reg.pointer(9999) == nullptr, "inspector: invalid pointer id null");
    }

    // =====================================================================
    // 9. AssetReferenceTracker — dependencies
    // =====================================================================
    {
        AssetRegistry reg;
        AssetReferenceTracker tracker(reg);

        uint32_t scene = reg.registerAsset("level1", AssetType::Scene, 1000);
        uint32_t music = reg.registerAsset("music.wav", AssetType::AudioClip, 44100);
        uint32_t sfx = reg.registerAsset("sfx.wav", AssetType::AudioClip, 8820);
        uint32_t script = reg.registerAsset("player.fms", AssetType::ScriptProgram, 256);

        // Scene references music, sfx, and script.
        CHECK(tracker.addReference(scene, music), "tracker: scene -> music ref");
        CHECK(tracker.addReference(scene, sfx), "tracker: scene -> sfx ref");
        CHECK(tracker.addReference(scene, script), "tracker: scene -> script ref");

        // Verify ref counts incremented.
        CHECK(reg.findById(music)->refCount == 2, "tracker: music ref count 2 (initial + scene)");
        CHECK(reg.findById(sfx)->refCount == 2, "tracker: sfx ref count 2");
        CHECK(reg.findById(script)->refCount == 2, "tracker: script ref count 2");
        CHECK(reg.findById(scene)->refCount == 1, "tracker: scene ref count 1");

        // Get references from scene.
        auto refs = tracker.getReferences(scene);
        CHECK(refs.size() == 3, "tracker: scene has 3 references");

        // Get reverse lookup (who references music).
        auto refBy = tracker.getReferencedBy(music);
        CHECK(refBy.size() == 1, "tracker: music referenced by 1 asset");
        CHECK(refBy[0] == scene, "tracker: music referenced by scene");

        // Check hasReference.
        CHECK(tracker.hasReference(scene, music), "tracker: scene references music");
        CHECK(!tracker.hasReference(music, scene), "tracker: music does not reference scene");

        // Remove a reference.
        CHECK(tracker.removeReference(scene, music), "tracker: remove scene->music ref");
        CHECK(reg.findById(music)->refCount == 1, "tracker: music ref count back to 1");
        CHECK(!tracker.hasReference(scene, music), "tracker: ref removed");
    }

    // =====================================================================
    // 10. ReferenceTracker — invalid operations
    // =====================================================================
    {
        AssetRegistry reg;
        AssetReferenceTracker tracker(reg);

        uint32_t a = reg.registerAsset("a", AssetType::Custom, 10);
        uint32_t b = reg.registerAsset("b", AssetType::Custom, 20);

        CHECK(tracker.addReference(9999, b) == false, "tracker: addRef invalid from");
        CHECK(tracker.addReference(a, 9999) == false, "tracker: addRef invalid to");
        CHECK(tracker.removeReference(9999, b) == false, "tracker: removeRef invalid from");
        CHECK(tracker.hasReference(9999, b) == false, "tracker: hasRef invalid from");

        // referenceCount on unknown.
        CHECK(tracker.referenceCount(9999) == 0, "tracker: refCount unknown is 0");
    }

    // =====================================================================
    // 11. formatPanel with assets
    // =====================================================================
    {
        AssetRegistry reg;
        AssetInspector insp(reg);

        reg.registerAsset("music.wav", AssetType::AudioClip, 441000, "/audio/music.wav", "44100Hz stereo");
        reg.registerAsset("level1", AssetType::Scene, 2048, "/scenes/level1.json");
        reg.registerAsset("player.fms", AssetType::ScriptProgram, 256, "/scripts/player.fms");

        std::string panel = insp.formatPanel();
        CHECK(panel.find("Asset Registry") != std::string::npos, "inspector: panel header");
        CHECK(panel.find("Total assets: 3") != std::string::npos, "inspector: panel total count");
        CHECK(panel.find("music.wav") != std::string::npos, "inspector: panel has audio asset");
        CHECK(panel.find("level1") != std::string::npos, "inspector: panel has scene asset");
        CHECK(panel.find("player.fms") != std::string::npos, "inspector: panel has script asset");
        CHECK(panel.find("AudioClip: 1") != std::string::npos, "inspector: panel audio count");
        CHECK(panel.find("Scene: 1") != std::string::npos, "inspector: panel scene count");
        CHECK(panel.find("ScriptProgram: 1") != std::string::npos, "inspector: panel script count");
    }

    // =====================================================================
    // 12. ReferenceTracker formatReport
    // =====================================================================
    {
        AssetRegistry reg;
        AssetReferenceTracker tracker(reg);

        uint32_t scene = reg.registerAsset("scene1", AssetType::Scene, 100);
        uint32_t audio = reg.registerAsset("audio.wav", AssetType::AudioClip, 44100);

        tracker.addReference(scene, audio);

        std::string report = tracker.formatReport();
        CHECK(report.find("Asset References") != std::string::npos, "tracker: report header");
        CHECK(report.find("scene1") != std::string::npos, "tracker: report has from name");
        CHECK(report.find("audio.wav") != std::string::npos, "tracker: report has to name");
    }

    // =====================================================================
    // 13. Null registry safety
    // =====================================================================
    {
        AssetInspector insp;  // default (null)
        CHECK(insp.listAssets().empty(), "inspector: null registry empty list");
        CHECK(insp.stats().totalAssets == 0, "inspector: null registry stats");
        CHECK(insp.getAsset(1) == nullptr, "inspector: null registry getAsset");
        std::string panel = insp.formatPanel();
        CHECK(panel.find("null registry") != std::string::npos, "inspector: null registry panel");

        AssetReferenceTracker tracker;
        CHECK(tracker.formatReport().find("null registry") != std::string::npos,
              "tracker: null registry report");
        CHECK(!tracker.addReference(1, 2), "tracker: null registry addRef fails");
    }

    // =====================================================================
    // 14. Full workflow: register → reference → inspect → release
    // =====================================================================
    {
        AssetRegistry reg;
        AssetInspector insp(reg);
        AssetReferenceTracker tracker(reg);

        // Register a full level.
        uint32_t level = reg.registerAsset("level1", AssetType::Scene, 8192, "/scenes/level1.json");
        uint32_t music = reg.registerAsset("level1_music", AssetType::AudioClip, 441000, "/audio/level1.wav");
        uint32_t sfx = reg.registerAsset("level1_sfx", AssetType::AudioClip, 88200, "/audio/level1_sfx.wav");
        uint32_t script = reg.registerAsset("level1_script", AssetType::ScriptProgram, 512, "/scripts/level1.fms");
        uint32_t graph = reg.registerAsset("level1_graph", AssetType::FlowGraph, 1024, "/flow/level1.json");
        uint32_t phys = reg.registerAsset("level1_physics", AssetType::PhysicsWorld, 2048, "/physics/level1");

        // Level references all.
        tracker.addReference(level, music);
        tracker.addReference(level, sfx);
        tracker.addReference(level, script);
        tracker.addReference(level, graph);
        tracker.addReference(level, phys);

        // Verify stats.
        auto stats = insp.stats();
        CHECK(stats.totalAssets == 6, "workflow: 6 assets total");
        CHECK(stats.audioCount == 2, "workflow: 2 audio assets");
        CHECK(stats.sceneCount == 1, "workflow: 1 scene");
        CHECK(stats.scriptCount == 1, "workflow: 1 script");
        CHECK(stats.flowCount == 1, "workflow: 1 flow graph");
        CHECK(stats.physicsCount == 1, "workflow: 1 physics world");

        // Verify ref counts.
        CHECK(reg.findById(music)->refCount == 2, "workflow: music ref count 2");
        CHECK(reg.findById(level)->refCount == 1, "workflow: level ref count 1");

        // Panel.
        std::string panel = insp.formatPanel();
        CHECK(panel.find("Asset Registry") != std::string::npos, "workflow: panel header");
        CHECK(panel.find("level1") != std::string::npos, "workflow: panel has level");

        // Release level's references.
        tracker.removeReference(level, music);
        tracker.removeReference(level, sfx);
        tracker.removeReference(level, script);
        tracker.removeReference(level, graph);
        tracker.removeReference(level, phys);

        CHECK(reg.findById(music)->refCount == 1, "workflow: music ref count back to 1");
        CHECK(reg.findById(sfx)->refCount == 1, "workflow: sfx ref count back to 1");
        CHECK(reg.findById(level)->refCount == 1, "workflow: level ref count still 1");

        // Reference report.
        std::string report = tracker.formatReport();
        CHECK(report.find("No references") != std::string::npos ||
              report.find("level1") == std::string::npos,
              "workflow: references cleared after release");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
