// ============================================================================
// FM Engine — Advanced Scene Manager System Tests (Step 31z)
// ----------------------------------------------------------------------------
// Tests for SceneLifecycleState, SceneChunk, SceneDependency,
// SceneStreamRequest, and SceneManagerSystem.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/SceneManagerSystem.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

using fm::SceneLifecycleState;
using fm::SceneChunk;
using fm::SceneDependency;
using fm::SceneStreamRequest;
using fm::StreamRequestState;
using fm::SceneManagerSystem;
using fm::Vec3;

// ============================================================================
// SceneLifecycleState
// ============================================================================

static void test_lifecycle_state_names() {
    std::printf("  test_lifecycle_state_names...\n");
    CHECK(std::string(fm::sceneStateName(SceneLifecycleState::Unloaded)) == "Unloaded");
    CHECK(std::string(fm::sceneStateName(SceneLifecycleState::Loading)) == "Loading");
    CHECK(std::string(fm::sceneStateName(SceneLifecycleState::Loaded)) == "Loaded");
    CHECK(std::string(fm::sceneStateName(SceneLifecycleState::Active)) == "Active");
    CHECK(std::string(fm::sceneStateName(SceneLifecycleState::Paused)) == "Paused");
    CHECK(std::string(fm::sceneStateName(SceneLifecycleState::Unloading)) == "Unloading");
}

// ============================================================================
// Scene creation / destruction with lifecycle
// ============================================================================

static void test_create_scene() {
    std::printf("  test_create_scene...\n");

    SceneManagerSystem sys;
    CHECK(sys.createScene("Menu"));
    CHECK(sys.getSceneState("Menu") == SceneLifecycleState::Active);
    CHECK(sys.activeSceneName() == "Menu");
    CHECK(sys.activeSceneState() == SceneLifecycleState::Active);

    // Create another scene — first becomes Paused
    CHECK(sys.createScene("Game"));
    CHECK(sys.getSceneState("Menu") == SceneLifecycleState::Paused);
    CHECK(sys.getSceneState("Game") == SceneLifecycleState::Active);
    CHECK(sys.activeSceneName() == "Game");
    CHECK(sys.getSceneState("Game") == SceneLifecycleState::Active);
}

static void test_create_duplicate_scene() {
    std::printf("  test_create_duplicate_scene...\n");

    SceneManagerSystem sys;
    CHECK(sys.createScene("Level1"));
    CHECK(!sys.createScene("Level1"));  // duplicate
}

static void test_destroy_scene() {
    std::printf("  test_destroy_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("Level1");
    sys.createScene("Level2");

    CHECK(sys.destroyScene("Level1"));
    CHECK(sys.getSceneState("Level1") == SceneLifecycleState::Unloaded);
    CHECK(sys.activeSceneName() == "Level2");

    CHECK(!sys.destroyScene("NonExistent"));
}

static void test_all_scene_states() {
    std::printf("  test_all_scene_states...\n");

    SceneManagerSystem sys;
    sys.createScene("A");
    sys.createScene("B");

    auto states = sys.allSceneStates();
    CHECK(states.size() == 2);

    bool hasA = false, hasB = false;
    for (const auto& [name, state] : states) {
        if (name == "A") hasA = true;
        if (name == "B") hasB = true;
    }
    CHECK(hasA);
    CHECK(hasB);
}

// ============================================================================
// Scene activation / pause / resume
// ============================================================================

static void test_activate_scene() {
    std::printf("  test_activate_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("SceneA");
    sys.createScene("SceneB");

    // SceneB is active, SceneA is paused
    CHECK(sys.activeSceneName() == "SceneB");

    // Activate SceneA
    CHECK(sys.activateScene("SceneA"));
    CHECK(sys.activeSceneName() == "SceneA");
    CHECK(sys.getSceneState("SceneA") == SceneLifecycleState::Active);
    CHECK(sys.getSceneState("SceneB") == SceneLifecycleState::Paused);

    // Activate SceneB again
    CHECK(sys.activateScene("SceneB"));
    CHECK(sys.activeSceneName() == "SceneB");
    CHECK(sys.getSceneState("SceneA") == SceneLifecycleState::Paused);
}

static void test_activate_unloaded_scene() {
    std::printf("  test_activate_unloaded_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("SceneA");
    // Don't load SceneB
    CHECK(!sys.activateScene("SceneB"));
}

static void test_pause_active_scene() {
    std::printf("  test_pause_active_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("SceneA");
    CHECK(sys.pauseActiveScene());
    CHECK(sys.getSceneState("SceneA") == SceneLifecycleState::Paused);
    CHECK(!sys.pauseActiveScene());  // already paused, no active
}

static void test_resume_scene() {
    std::printf("  test_resume_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("SceneA");
    sys.createScene("SceneB");  // SceneA becomes paused

    CHECK(sys.resumeScene("SceneA"));
    CHECK(sys.activeSceneName() == "SceneA");
    CHECK(sys.getSceneState("SceneA") == SceneLifecycleState::Active);

    // Can't resume a non-paused scene
    CHECK(!sys.resumeScene("SceneB"));  // SceneB is active, not paused
}

// ============================================================================
// Scene loading / unloading
// ============================================================================

static void test_load_scene() {
    std::printf("  test_load_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);

    std::string reqId = sys.loadScene("Base");
    CHECK(!reqId.empty());
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Loading);

    // Complete the request
    CHECK(sys.completeStreamRequest(reqId));
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Loaded);

    // Get the request — should be cleaned up
    CHECK(sys.getRequest(reqId) == nullptr);
}

static void test_load_already_loaded_scene() {
    std::printf("  test_load_already_loaded_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    // Base is already Loaded
    std::string reqId = sys.loadScene("Base");
    CHECK(reqId.empty());  // no request needed
}

static void test_unload_scene() {
    std::printf("  test_unload_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");

    std::string reqId = sys.unloadScene("Base");
    CHECK(!reqId.empty());
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Unloading);

    CHECK(sys.completeStreamRequest(reqId));
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Unloaded);
}

static void test_unload_already_unloaded_scene() {
    std::printf("  test_unload_already_unloaded_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);
    std::string reqId = sys.unloadScene("Base");
    CHECK(reqId.empty());
}

static void test_stream_progress() {
    std::printf("  test_stream_progress...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);

    std::string reqId = sys.loadScene("Base");
    CHECK(!reqId.empty());

    sys.advanceStreamProgress(reqId, 0.5f);
    auto* req = sys.getRequest(reqId);
    CHECK(req != nullptr);
    CHECK(req->progress > 0.49f);
    CHECK(req->progress < 0.51f);

    sys.advanceStreamProgress(reqId, 1.0f);
    CHECK(sys.getRequest(reqId)->progress == 1.0f);
}

static void test_stream_progress_clamp() {
    std::printf("  test_stream_progress_clamp...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    // Unload first so loadScene returns a request
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);
    std::string reqId = sys.loadScene("Base");

    sys.advanceStreamProgress(reqId, 2.0f);
    CHECK(sys.getRequest(reqId)->progress == 1.0f);

    sys.advanceStreamProgress(reqId, -1.0f);
    CHECK(sys.getRequest(reqId)->progress == 0.0f);
}

static void test_fail_stream_request() {
    std::printf("  test_fail_stream_request...\n");

    SceneManagerSystem sys;
    int failCount = 0;
    sys.setOnStreamFailed([&](const std::string&, const std::string&,
                               const std::string&) { ++failCount; });

    sys.createScene("Base");
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);
    std::string reqId = sys.loadScene("Base");

    sys.failStreamRequest(reqId, "Disk error");
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Unloaded);
    CHECK(failCount == 1);
}

static void test_cancel_stream_request() {
    std::printf("  test_cancel_stream_request...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);

    // Load request
    std::string reqId = sys.loadScene("Base");
    CHECK(sys.cancelStreamRequest(reqId));
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Unloaded);
    CHECK(sys.getRequest(reqId) == nullptr);

    // Unload request
    sys.setSceneState("Base", SceneLifecycleState::Loaded);
    std::string reqId2 = sys.unloadScene("Base");
    CHECK(sys.cancelStreamRequest(reqId2));
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Loaded);
    CHECK(sys.getRequest(reqId2) == nullptr);

    // Cancel non-existent
    CHECK(!sys.cancelStreamRequest("nonexistent"));
}

static void test_stream_callbacks() {
    std::printf("  test_stream_callbacks...\n");

    SceneManagerSystem sys;
    int completed = 0;
    int failed = 0;

    sys.setOnStreamCompleted([&](const std::string&, const std::string&) {
        ++completed;
    });
    sys.setOnStreamFailed([&](const std::string&, const std::string&,
                               const std::string&) { ++failed; });

    sys.createScene("Base");
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);

    std::string reqId = sys.loadScene("Base");
    sys.completeStreamRequest(reqId);
    CHECK(completed == 1);
    CHECK(failed == 0);

    sys.setSceneState("Base", SceneLifecycleState::Unloaded);
    std::string reqId2 = sys.loadScene("Base");
    sys.failStreamRequest(reqId2, "error");
    CHECK(completed == 1);
    CHECK(failed == 1);
}

static void test_get_requests() {
    std::printf("  test_get_requests...\n");

    SceneManagerSystem sys;
    sys.createScene("A");
    sys.setSceneState("A", SceneLifecycleState::Unloaded);
    sys.createScene("B");
    sys.setSceneState("B", SceneLifecycleState::Unloaded);

    std::string reqA = sys.loadScene("A");
    std::string reqB = sys.loadScene("B");

    auto all = sys.getRequests();
    CHECK(all.size() == 2);

    auto inProgress = sys.getRequestsByState(StreamRequestState::InProgress);
    CHECK(inProgress.size() == 2);

    sys.completeStreamRequest(reqA);
    inProgress = sys.getRequestsByState(StreamRequestState::InProgress);
    CHECK(inProgress.size() == 1);
}

// ============================================================================
// Scene dependencies
// ============================================================================

static void test_dependencies() {
    std::printf("  test_dependencies...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.createScene("Level1");

    sys.addDependency("Level1", "Base");
    auto deps = sys.getDependencies("Level1");
    CHECK(deps.size() == 1);
    CHECK(deps[0] == "Base");

    auto dependents = sys.getDependents("Base");
    CHECK(dependents.size() == 1);
    CHECK(dependents[0] == "Level1");
}

static void test_remove_dependency() {
    std::printf("  test_remove_dependency...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.createScene("Level1");

    sys.addDependency("Level1", "Base");
    CHECK(sys.getDependencies("Level1").size() == 1);

    sys.removeDependency("Level1", "Base");
    CHECK(sys.getDependencies("Level1").size() == 0);
    CHECK(sys.getDependents("Base").size() == 0);
}

static void test_dependencies_loaded_check() {
    std::printf("  test_dependencies_loaded_check...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.createScene("Level1");

    sys.addDependency("Level1", "Base");

    // Base is Loaded, so dependencies are satisfied
    CHECK(sys.areDependenciesLoaded("Level1"));

    // Unload Base
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);
    CHECK(!sys.areDependenciesLoaded("Level1"));
}

static void test_clear_dependencies() {
    std::printf("  test_clear_dependencies...\n");

    SceneManagerSystem sys;
    sys.createScene("Base");
    sys.createScene("Level1");
    sys.addDependency("Level1", "Base");

    sys.clearDependencies();
    CHECK(sys.getDependencies("Level1").size() == 0);
    CHECK(sys.getDependents("Base").size() == 0);
}

// ============================================================================
// World partitioning
// ============================================================================

static void test_world_partition() {
    std::printf("  test_world_partition...\n");

    SceneManagerSystem sys;
    CHECK(!sys.hasWorldPartition());

    sys.setWorldPartition(Vec3{}, Vec3(50.0f, 50.0f, 50.0f));
    CHECK(sys.hasWorldPartition());
}

static void test_add_chunk() {
    std::printf("  test_add_chunk...\n");

    SceneManagerSystem sys;
    sys.setWorldPartition(Vec3{}, Vec3(50.0f, 50.0f, 50.0f));

    std::string id = sys.addChunk("Level1", Vec3{}, Vec3(50.0f, 50.0f, 50.0f));
    CHECK(!id.empty());
    CHECK(sys.chunkCount() == 1);

    auto* chunk = sys.getChunk(id);
    CHECK(chunk != nullptr);
    CHECK(chunk->sceneName == "Level1");
    CHECK(!chunk->isLoaded);
    CHECK(!chunk->isVisible);
}

static void test_remove_chunk() {
    std::printf("  test_remove_chunk...\n");

    SceneManagerSystem sys;
    std::string id = sys.addChunk("Level1", Vec3{}, Vec3(50.0f, 50.0f, 50.0f));
    CHECK(sys.chunkCount() == 1);

    CHECK(sys.removeChunk(id));
    CHECK(sys.chunkCount() == 0);
    CHECK(sys.getChunk(id) == nullptr);

    CHECK(!sys.removeChunk("nonexistent"));
}

static void test_get_chunks() {
    std::printf("  test_get_chunks...\n");

    SceneManagerSystem sys;
    sys.addChunk("Level1", Vec3(0.0f, 0.0f, 0.0f), Vec3(50.0f, 50.0f, 50.0f));
    sys.addChunk("Level2", Vec3(50.0f, 0.0f, 0.0f), Vec3(50.0f, 50.0f, 50.0f));
    sys.addChunk("Level3", Vec3(100.0f, 0.0f, 0.0f), Vec3(50.0f, 50.0f, 50.0f));

    CHECK(sys.chunkCount() == 3);
    auto chunks = sys.getChunks();
    CHECK(chunks.size() == 3);
}

static void test_get_loaded_chunks() {
    std::printf("  test_get_loaded_chunks...\n");

    SceneManagerSystem sys;
    std::string id1 = sys.addChunk("Level1", Vec3{}, Vec3(50.0f, 50.0f, 50.0f));
    std::string id2 = sys.addChunk("Level2", Vec3(50.0f, 0.0f, 0.0f), Vec3(50.0f, 50.0f, 50.0f));

    // Manually load chunk 1
    sys.getChunk(id1)->isLoaded = true;

    auto loaded = sys.getLoadedChunks();
    CHECK(loaded.size() == 1);
    CHECK(loaded[0].id == id1);
}

// ============================================================================
// Proximity-based streaming
// ============================================================================

static void test_stream_reference_position() {
    std::printf("  test_stream_reference_position...\n");

    SceneManagerSystem sys;
    sys.setStreamReferencePosition(Vec3(10.0f, 0.0f, 0.0f));
    CHECK(sys.streamReferencePosition().x == 10.0f);
}

static void test_update_chunk_streaming() {
    std::printf("  test_update_chunk_streaming...\n");

    SceneManagerSystem sys;
    // Chunk at origin, load within 10, unload beyond 20
    sys.addChunk("Level1", Vec3{}, Vec3(50.0f, 50.0f, 50.0f), 10.0f, 20.0f);

    // Far away — should not load
    sys.setStreamReferencePosition(Vec3(50.0f, 0.0f, 0.0f));
    CHECK(sys.updateChunkStreaming() == 0);

    // Move close — should load
    sys.setStreamReferencePosition(Vec3(5.0f, 0.0f, 0.0f));
    CHECK(sys.updateChunkStreaming() == 1);
    CHECK(sys.getLoadedChunks().size() == 1);

    // Move far — should unload
    sys.setStreamReferencePosition(Vec3(50.0f, 0.0f, 0.0f));
    CHECK(sys.updateChunkStreaming() == 1);
    CHECK(sys.getLoadedChunks().size() == 0);
}

static void test_chunk_streaming_callback() {
    std::printf("  test_chunk_streaming_callback...\n");

    SceneManagerSystem sys;
    int streamed = 0;
    sys.setOnChunkStreamed([&](const std::string&, bool loaded) {
        if (loaded) ++streamed;
    });

    sys.addChunk("Level1", Vec3{}, Vec3(50.0f, 50.0f, 50.0f), 10.0f, 20.0f);

    sys.setStreamReferencePosition(Vec3(5.0f, 0.0f, 0.0f));
    sys.updateChunkStreaming();
    CHECK(streamed == 1);

    sys.setStreamReferencePosition(Vec3(50.0f, 0.0f, 0.0f));
    sys.updateChunkStreaming();
    CHECK(streamed == 1);  // unload doesn't increment streamed counter
}

static void test_multiple_chunks_streaming() {
    std::printf("  test_multiple_chunks_streaming...\n");

    SceneManagerSystem sys;
    sys.addChunk("A", Vec3(0.0f, 0.0f, 0.0f), Vec3(50.0f, 50.0f, 50.0f), 10.0f, 20.0f);
    sys.addChunk("B", Vec3(10.0f, 0.0f, 0.0f), Vec3(50.0f, 50.0f, 50.0f), 10.0f, 20.0f);
    sys.addChunk("C", Vec3(100.0f, 0.0f, 0.0f), Vec3(50.0f, 50.0f, 50.0f), 10.0f, 20.0f);

    // Near A and B
    sys.setStreamReferencePosition(Vec3(5.0f, 0.0f, 0.0f));
    CHECK(sys.updateChunkStreaming() == 2);  // A and B load
    CHECK(sys.getLoadedChunks().size() == 2);

    // Move to C
    sys.setStreamReferencePosition(Vec3(100.0f, 0.0f, 0.0f));
    CHECK(sys.updateChunkStreaming() == 3);  // A and B unload, C loads
    CHECK(sys.getLoadedChunks().size() == 1);
}

// ============================================================================
// Scene state changed callback
// ============================================================================

static void test_scene_state_changed_callback() {
    std::printf("  test_scene_state_changed_callback...\n");

    SceneManagerSystem sys;
    int changes = 0;
    std::string lastScene;
    SceneLifecycleState lastOld, lastNew;

    sys.setOnSceneStateChanged([&](const std::string& name,
                                    SceneLifecycleState old,
                                    SceneLifecycleState new_) {
        ++changes;
        lastScene = name;
        lastOld = old;
        lastNew = new_;
    });

    sys.createScene("Base");
    CHECK(changes == 1);
    CHECK(lastScene == "Base");
    CHECK(lastNew == SceneLifecycleState::Active);

    sys.setSceneState("Base", SceneLifecycleState::Paused);
    CHECK(changes == 2);
    CHECK(lastNew == SceneLifecycleState::Paused);
}

// ============================================================================
// Bulk operations
// ============================================================================

static void test_load_multiple_scenes() {
    std::printf("  test_load_multiple_scenes...\n");

    SceneManagerSystem sys;
    sys.createScene("A");
    sys.createScene("B");
    sys.setSceneState("A", SceneLifecycleState::Unloaded);
    sys.setSceneState("B", SceneLifecycleState::Unloaded);

    auto reqs = sys.loadScenes({"A", "B"});
    CHECK(reqs.size() == 2);
    CHECK(sys.getSceneState("A") == SceneLifecycleState::Loading);
    CHECK(sys.getSceneState("B") == SceneLifecycleState::Loading);
}

static void test_unload_multiple_scenes() {
    std::printf("  test_unload_multiple_scenes...\n");

    SceneManagerSystem sys;
    sys.createScene("A");
    sys.createScene("B");

    auto reqs = sys.unloadScenes({"A", "B"});
    CHECK(reqs.size() == 2);
    CHECK(sys.getSceneState("A") == SceneLifecycleState::Unloading);
    CHECK(sys.getSceneState("B") == SceneLifecycleState::Unloading);
}

// ============================================================================
// SceneManager access
// ============================================================================

static void test_underlying_scene_manager() {
    std::printf("  test_underlying_scene_manager...\n");

    SceneManagerSystem sys;
    sys.createScene("Level1");

    // Access the underlying SceneManager
    auto& sm = sys.sceneManager();
    CHECK(sm.hasScene("Level1"));
    CHECK(sm.activeScene() != nullptr);
}

// ============================================================================
// Full lifecycle flow
// ============================================================================

static void test_full_lifecycle_flow() {
    std::printf("  test_full_lifecycle_flow...\n");

    SceneManagerSystem sys;
    int stateChanges = 0;
    sys.setOnSceneStateChanged([&](const std::string&,
                                    SceneLifecycleState,
                                    SceneLifecycleState) { ++stateChanges; });

    // Create base scene
    sys.createScene("Base");
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Active);

    // Load level
    sys.createScene("Level1");
    sys.addDependency("Level1", "Base");
    sys.setSceneState("Base", SceneLifecycleState::Loaded);

    // Unload base, then try loading Level1 — should be Loading
    sys.setSceneState("Base", SceneLifecycleState::Unloaded);
    CHECK(!sys.areDependenciesLoaded("Level1"));

    // Load base
    std::string reqBase = sys.loadScene("Base");
    sys.completeStreamRequest(reqBase);
    CHECK(sys.areDependenciesLoaded("Level1"));

    // Unload Level1 first (createScene made it Active)
    sys.setSceneState("Level1", SceneLifecycleState::Unloaded);
    // Load Level1
    std::string reqLevel = sys.loadScene("Level1");
    CHECK(!reqLevel.empty());
    sys.completeStreamRequest(reqLevel);
    CHECK(sys.getSceneState("Level1") == SceneLifecycleState::Loaded);

    // Activate Base first, then activate Level1 (should pause Base)
    CHECK(sys.activateScene("Base"));
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Active);
    CHECK(sys.activateScene("Level1"));
    CHECK(sys.getSceneState("Level1") == SceneLifecycleState::Active);
    CHECK(sys.getSceneState("Base") == SceneLifecycleState::Paused);

    // Pause Level1
    CHECK(sys.pauseActiveScene());
    CHECK(sys.getSceneState("Level1") == SceneLifecycleState::Paused);

    // Resume Level1
    CHECK(sys.resumeScene("Level1"));
    CHECK(sys.getSceneState("Level1") == SceneLifecycleState::Active);

    // Unload Level1
    std::string reqUnload = sys.unloadScene("Level1");
    sys.completeStreamRequest(reqUnload);
    CHECK(sys.getSceneState("Level1") == SceneLifecycleState::Unloaded);
}

static void test_clear_all() {
    std::printf("  test_clear_all...\n");

    SceneManagerSystem sys;
    sys.createScene("A");
    sys.createScene("B");
    sys.addChunk("C1", Vec3{}, Vec3(50.0f, 50.0f, 50.0f));
    sys.addDependency("B", "A");

    sys.clear();

    CHECK(sys.getSceneState("A") == SceneLifecycleState::Unloaded);
    CHECK(sys.getSceneState("B") == SceneLifecycleState::Unloaded);
    CHECK(sys.chunkCount() == 0);
    CHECK(sys.getDependencies("B").size() == 0);
    CHECK(sys.activeSceneName().empty());
}

// ============================================================================
// SceneStreamRequest
// ============================================================================

static void test_request_id_unique() {
    std::printf("  test_request_id_unique...\n");

    std::string id1 = SceneStreamRequest::makeId();
    std::string id2 = SceneStreamRequest::makeId();
    CHECK(id1 != id2);
    CHECK(id1.find("req-") == 0);
}

// ============================================================================
// Edge cases
// ============================================================================

static void test_activate_same_scene() {
    std::printf("  test_activate_same_scene...\n");

    SceneManagerSystem sys;
    sys.createScene("SceneA");
    CHECK(sys.activateScene("SceneA"));
    CHECK(sys.activeSceneName() == "SceneA");
    CHECK(sys.getSceneState("SceneA") == SceneLifecycleState::Active);
}

static void test_get_state_unknown_scene() {
    std::printf("  test_get_state_unknown_scene...\n");

    SceneManagerSystem sys;
    CHECK(sys.getSceneState("Unknown") == SceneLifecycleState::Unloaded);
}

static void test_chunk_streaming_no_change() {
    std::printf("  test_chunk_streaming_no_change...\n");

    SceneManagerSystem sys;
    sys.addChunk("Level1", Vec3{}, Vec3(50.0f, 50.0f, 50.0f), 10.0f, 20.0f);

    // Far away
    sys.setStreamReferencePosition(Vec3(50.0f, 0.0f, 0.0f));
    CHECK(sys.updateChunkStreaming() == 0);

    // Still far — no change
    CHECK(sys.updateChunkStreaming() == 0);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Advanced Scene Manager System Tests (Step 31z) ===\n\n");

    std::printf("-- SceneLifecycleState --\n");
    test_lifecycle_state_names();

    std::printf("\n-- Scene Creation/Destruction --\n");
    test_create_scene();
    test_create_duplicate_scene();
    test_destroy_scene();
    test_all_scene_states();

    std::printf("\n-- Activation/Pause/Resume --\n");
    test_activate_scene();
    test_activate_unloaded_scene();
    test_pause_active_scene();
    test_resume_scene();

    std::printf("\n-- Scene Loading/Unloading --\n");
    test_load_scene();
    test_load_already_loaded_scene();
    test_unload_scene();
    test_unload_already_unloaded_scene();
    test_stream_progress();
    test_stream_progress_clamp();
    test_fail_stream_request();
    test_cancel_stream_request();
    test_stream_callbacks();
    test_get_requests();

    std::printf("\n-- Dependencies --\n");
    test_dependencies();
    test_remove_dependency();
    test_dependencies_loaded_check();
    test_clear_dependencies();

    std::printf("\n-- World Partitioning --\n");
    test_world_partition();
    test_add_chunk();
    test_remove_chunk();
    test_get_chunks();
    test_get_loaded_chunks();

    std::printf("\n-- Proximity Streaming --\n");
    test_stream_reference_position();
    test_update_chunk_streaming();
    test_chunk_streaming_callback();
    test_multiple_chunks_streaming();

    std::printf("\n-- Callbacks --\n");
    test_scene_state_changed_callback();

    std::printf("\n-- Bulk Operations --\n");
    test_load_multiple_scenes();
    test_unload_multiple_scenes();

    std::printf("\n-- SceneManager Access --\n");
    test_underlying_scene_manager();

    std::printf("\n-- Full Lifecycle --\n");
    test_full_lifecycle_flow();
    test_clear_all();

    std::printf("\n-- Edge Cases --\n");
    test_request_id_unique();
    test_activate_same_scene();
    test_get_state_unknown_scene();
    test_chunk_streaming_no_change();

    std::printf("\n=== Results: %d passed, %d failed ===\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
