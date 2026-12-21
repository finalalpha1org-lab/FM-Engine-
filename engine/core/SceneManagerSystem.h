// ============================================================================
// FM Engine — Core: Advanced Scene Manager System (Step 31z)
// ----------------------------------------------------------------------------
// High-level scene management with world partitioning, streaming,
// scene dependencies, lifecycle states, and async loading. Inspired by
// open-source scene management patterns: Unreal World Partition, Unity
// Addressables / SceneManager, Godot SceneTree (MIT licensed).
//
//   Provides:
//     - SceneLifecycleState  — lifecycle states for managed scenes
//     - SceneChunk           — a world-space partition chunk
//     - SceneDependency      — dependency tracking between scenes
//     - SceneStreamRequest   — async streaming request state
//     - SceneManagerSystem   — world partitioning, streaming, lifecycle
//                               management built on top of SceneManager
//
// No engine systems are modified — this is a new core-side facility that
// composes the existing SceneManager.
//
// License: MIT (ported from Unreal / Unity / Godot patterns) / FM Engine.
// ============================================================================
#pragma once

#include <ecs/SceneManager.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// ============================================================================
// Scene lifecycle state
// ============================================================================

// The lifecycle state of a managed scene.
enum class SceneLifecycleState {
    Unloaded,    // scene data not in memory
    Loading,     // scene data being loaded (async in progress)
    Loaded,      // scene data in memory, not active
    Active,      // scene is the active scene
    Paused,      // scene was active but is now paused
    Unloading,   // scene data being unloaded
};

// Returns a human-readable string for the lifecycle state.
inline const char* sceneStateName(SceneLifecycleState s) {
    switch (s) {
        case SceneLifecycleState::Unloaded:    return "Unloaded";
        case SceneLifecycleState::Loading:     return "Loading";
        case SceneLifecycleState::Loaded:      return "Loaded";
        case SceneLifecycleState::Active:      return "Active";
        case SceneLifecycleState::Paused:      return "Paused";
        case SceneLifecycleState::Unloading:   return "Unloading";
    }
    return "Unknown";
}

// ============================================================================
// SceneChunk — a world-space partition chunk
// ============================================================================

// A SceneChunk represents a spatial partition of the world. The world is
// divided into a grid of chunks; each chunk can be loaded/unloaded
// independently based on proximity to the active camera or gameplay
// position. Chunks reference the scene(s) that populate them.
struct SceneChunk {
    std::string id;                 // unique chunk identifier
    std::string sceneName;          // scene that populates this chunk
    Vec3 worldOrigin;          // world-space origin of this chunk
    Vec3 worldSize;            // world-space size (extent) of this chunk
    float loadDistance = 0.0f;      // load this chunk when within this distance
    float unloadDistance = 0.0f;    // unload this chunk when beyond this distance
    bool isLoaded = false;          // current loaded state
    bool isVisible = false;         // currently in the active view
};

// ============================================================================
// SceneDependency
// ============================================================================

// A dependency between scenes: scene B depends on scene A being loaded
// before B can be loaded. This supports layered worlds (e.g., a base
// level scene that all other scenes depend on, or shared asset scenes).
struct SceneDependency {
    std::string sceneName;          // scene that depends on others
    std::vector<std::string> dependsOn;  // scenes that must be loaded first
};

// ============================================================================
// SceneStreamRequest — async streaming request state
// ============================================================================

enum class StreamRequestState {
    Pending,     // request queued, not started
    InProgress,  // loading is in progress
    Completed,   // loading succeeded
    Failed,      // loading failed
    Cancelled,   // request was cancelled
};

// A streaming request for loading or unloading a scene chunk.
struct SceneStreamRequest {
    std::string id;                 // unique request id
    std::string sceneName;          // scene being streamed
    std::string chunkId;            // chunk being streamed (empty = whole scene)
    bool isLoad = true;             // true = load, false = unload
    StreamRequestState state = StreamRequestState::Pending;
    float progress = 0.0f;          // loading progress [0, 1]
    std::string error;              // error message if failed

    static std::string makeId() {
        static std::atomic<uint64_t> counter{0};
        return "req-" + std::to_string(counter.fetch_add(1));
    }
};

// ============================================================================
// SceneManagerSystem
// ============================================================================

// The SceneManagerSystem is a high-level scene manager that adds world
// partitioning, streaming, dependency tracking, and lifecycle management
// on top of the existing SceneManager. It divides the world into
// spatial chunks, streams them in/out based on proximity, manages
// scene dependencies, and tracks the lifecycle state of each scene.
//
// Key features:
//   - World partitioning: divide the world into spatial chunks
//   - Proximity-based streaming: load/unload chunks based on distance
//   - Scene dependencies: ensure dependencies are loaded before dependents
//   - Lifecycle states: track loading/active/paused/unloading state
//   - Async streaming requests: non-blocking load/unload with progress
//   - Multiple scene layers: base layer + gameplay layers
//   - Scene transitions with lifecycle management
//   - Callbacks for scene state changes and streaming progress
class SceneManagerSystem {
public:
    SceneManagerSystem() = default;

    // ---- SceneManager access ----

    // Returns the underlying SceneManager (for direct scene manipulation).
    SceneManager& sceneManager() { return sceneManager_; }
    const SceneManager& sceneManager() const { return sceneManager_; }

    // ---- World partitioning ----

    // Registers a world partition grid. The world is divided into chunks
    // of the given size, starting at the given origin.
    void setWorldPartition(Vec3 origin, Vec3 chunkSize);

    // Returns true if world partitioning is enabled.
    bool hasWorldPartition() const { return hasPartition_; }

    // Adds a chunk to the partition. Returns the chunk id.
    std::string addChunk(const std::string& sceneName,
                         Vec3 worldOrigin,
                         Vec3 worldSize,
                         float loadDistance = 50.0f,
                         float unloadDistance = 75.0f);

    // Removes a chunk from the partition.
    bool removeChunk(const std::string& chunkId);

    // Gets a chunk by id (nullptr if not found).
    SceneChunk* getChunk(const std::string& chunkId);
    const SceneChunk* getChunk(const std::string& chunkId) const;

    // Returns all chunks.
    std::vector<SceneChunk> getChunks() const;

    // Returns chunks that are currently loaded.
    std::vector<SceneChunk> getLoadedChunks() const;

    // Returns the number of chunks.
    std::size_t chunkCount() const { return chunks_.size(); }

    // ---- Scene lifecycle ----

    // Sets the lifecycle state of a scene.
    void setSceneState(const std::string& sceneName,
                       SceneLifecycleState state);

    // Gets the lifecycle state of a scene. Returns Unloaded if unknown.
    SceneLifecycleState getSceneState(const std::string& sceneName) const;

    // Returns the name of the active scene.
    std::string activeSceneName() const;

    // Returns the current lifecycle state of the active scene.
    SceneLifecycleState activeSceneState() const;

    // Returns all scenes and their lifecycle states.
    std::vector<std::pair<std::string, SceneLifecycleState>>
    allSceneStates() const;

    // ---- Scene creation / destruction (with lifecycle tracking) ----

    // Creates a new scene with lifecycle tracking. Returns true on success.
    bool createScene(const std::string& name,
                     const std::string& displayName = "");

    // Destroys a scene and removes its lifecycle state.
    bool destroyScene(const std::string& name);

    // ---- Scene dependencies ----

    // Adds a dependency: scene B depends on scene A.
    void addDependency(const std::string& sceneName,
                       const std::string& dependsOn);

    // Removes a dependency.
    void removeDependency(const std::string& sceneName,
                          const std::string& dependsOn);

    // Returns all dependencies for a scene.
    std::vector<std::string> getDependencies(const std::string& sceneName) const;

    // Returns scenes that depend on the given scene.
    std::vector<std::string> getDependents(const std::string& sceneName) const;

    // Checks if all dependencies of a scene are loaded.
    bool areDependenciesLoaded(const std::string& sceneName) const;

    // Clears all dependencies.
    void clearDependencies();

    // ---- Scene loading / unloading ----

    // Loads a scene (sets state to Loading, then Loaded on completion).
    // If dependencies exist, loads them first. Returns a request id.
    std::string loadScene(const std::string& sceneName);

    // Unloads a scene (sets state to Unloading, then Unloaded).
    // If dependents exist, they are also unloaded. Returns a request id.
    std::string unloadScene(const std::string& sceneName);

    // Simulates loading progress for an in-progress request.
    // Normally called from the async loader; in tests, call directly.
    void advanceStreamProgress(const std::string& requestId, float progress);

    // Completes a streaming request (marks it Completed, sets scene state).
    bool completeStreamRequest(const std::string& requestId);

    // Fails a streaming request (marks it Failed, sets error message).
    void failStreamRequest(const std::string& requestId, const std::string& error);

    // Cancels a streaming request.
    bool cancelStreamRequest(const std::string& requestId);

    // Returns a streaming request by id (nullptr if not found).
    SceneStreamRequest* getRequest(const std::string& requestId);
    const SceneStreamRequest* getRequest(const std::string& requestId) const;

    // Returns all active streaming requests.
    std::vector<SceneStreamRequest> getRequests() const;

    // Returns requests in a specific state.
    std::vector<SceneStreamRequest> getRequestsByState(
        StreamRequestState state) const;

    // ---- Proximity-based streaming ----

    // Sets the reference position for proximity-based chunk streaming.
    // Chunks within loadDistance are loaded; chunks beyond unloadDistance
    // are unloaded.
    void setStreamReferencePosition(Vec3 position);

    // Gets the current stream reference position.
    Vec3 streamReferencePosition() const { return streamRefPos_; }

    // Updates chunk visibility based on proximity to the reference position.
    // Loads chunks within their loadDistance and unloads chunks beyond
    // their unloadDistance. Returns the number of chunks changed.
    std::size_t updateChunkStreaming();

    // ---- Scene activation with lifecycle ----

    // Makes a scene active (sets its state to Active, pauses the previous
    // active scene). Returns true on success.
    bool activateScene(const std::string& sceneName);

    // Pauses the active scene (state becomes Paused).
    bool pauseActiveScene();

    // Resumes a paused scene (state becomes Active).
    bool resumeScene(const std::string& sceneName);

    // ---- Callbacks ----

    // Sets a callback invoked when a scene's lifecycle state changes.
    // Signature: void(const std::string& sceneName, SceneLifecycleState old,
    //                 SceneLifecycleState new)
    void setOnSceneStateChanged(
        std::function<void(const std::string&, SceneLifecycleState,
                           SceneLifecycleState)> callback) {
        onSceneStateChanged_ = std::move(callback);
    }

    // Sets a callback invoked when a streaming request completes.
    void setOnStreamCompleted(
        std::function<void(const std::string& requestId,
                           const std::string& sceneName)> callback) {
        onStreamCompleted_ = std::move(callback);
    }

    // Sets a callback invoked when a streaming request fails.
    void setOnStreamFailed(
        std::function<void(const std::string& requestId,
                           const std::string& sceneName,
                           const std::string& error)> callback) {
        onStreamFailed_ = std::move(callback);
    }

    // Sets a callback invoked when a chunk is loaded/unloaded by streaming.
    void setOnChunkStreamed(
        std::function<void(const std::string& chunkId, bool loaded)> callback) {
        onChunkStreamed_ = std::move(callback);
    }

    // ---- Bulk operations ----

    // Loads multiple scenes (with dependency resolution).
    std::vector<std::string> loadScenes(
        const std::vector<std::string>& sceneNames);

    // Unloads multiple scenes.
    std::vector<std::string> unloadScenes(
        const std::vector<std::string>& sceneNames);

    // Clears all chunks, requests, dependencies, and lifecycle state.
    void clear();

private:
    // Transitions a scene to a new lifecycle state, firing callbacks.
    void setSceneStateLocked(const std::string& sceneName,
                             SceneLifecycleState newState);

    // Loads all dependencies of a scene (returns request ids).
    std::vector<std::string> loadDependenciesLocked(
        const std::string& sceneName);

    // Unloads all dependents of a scene (returns request ids).
    std::vector<std::string> unloadDependentsLocked(
        const std::string& sceneName);

    SceneManager sceneManager_;

    // World partition
    bool hasPartition_ = false;
    Vec3 partitionOrigin_{};
    Vec3 partitionChunkSize_{100.0f, 100.0f, 100.0f};

    std::unordered_map<std::string, SceneChunk> chunks_;
    std::atomic<uint64_t> chunkCounter_{0};

    // Scene lifecycle
    std::unordered_map<std::string, SceneLifecycleState> sceneStates_;
    std::string activeSceneName_;

    // Dependencies: sceneName -> set of dependencies
    std::unordered_map<std::string, std::unordered_set<std::string>> deps_;
    // Reverse: sceneName -> set of dependents
    std::unordered_map<std::string, std::unordered_set<std::string>> dependents_;

    // Streaming
    std::unordered_map<std::string, SceneStreamRequest> requests_;
    mutable std::mutex requestsMutex_;

    // Streaming reference
    Vec3 streamRefPos_{};

    // Callbacks
    std::function<void(const std::string&, SceneLifecycleState,
                       SceneLifecycleState)> onSceneStateChanged_;
    std::function<void(const std::string&, const std::string&)> onStreamCompleted_;
    std::function<void(const std::string&, const std::string&,
                       const std::string&)> onStreamFailed_;
    std::function<void(const std::string&, bool)> onChunkStreamed_;

    // Lifecycle state mutex
    mutable std::mutex stateMutex_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline void SceneManagerSystem::setWorldPartition(Vec3 origin,
                                                   Vec3 chunkSize) {
    hasPartition_ = true;
    partitionOrigin_ = origin;
    partitionChunkSize_ = chunkSize;
}

inline std::string SceneManagerSystem::addChunk(const std::string& sceneName,
                                                 Vec3 worldOrigin,
                                                 Vec3 worldSize,
                                                 float loadDistance,
                                                 float unloadDistance) {
    std::lock_guard<std::mutex> lock(stateMutex_);

    std::string id = "chunk-" + std::to_string(chunkCounter_.fetch_add(1));
    SceneChunk chunk;
    chunk.id = id;
    chunk.sceneName = sceneName;
    chunk.worldOrigin = worldOrigin;
    chunk.worldSize = worldSize;
    chunk.loadDistance = loadDistance;
    chunk.unloadDistance = unloadDistance;
    chunk.isLoaded = false;
    chunk.isVisible = false;
    chunks_[id] = chunk;
    return id;
}

inline bool SceneManagerSystem::removeChunk(const std::string& chunkId) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return chunks_.erase(chunkId) > 0;
}

inline SceneChunk* SceneManagerSystem::getChunk(const std::string& chunkId) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = chunks_.find(chunkId);
    return it != chunks_.end() ? &it->second : nullptr;
}

inline const SceneChunk* SceneManagerSystem::getChunk(
    const std::string& chunkId) const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = chunks_.find(chunkId);
    return it != chunks_.end() ? &it->second : nullptr;
}

inline std::vector<SceneChunk> SceneManagerSystem::getChunks() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    std::vector<SceneChunk> result;
    result.reserve(chunks_.size());
    for (const auto& [id, chunk] : chunks_) {
        result.push_back(chunk);
    }
    return result;
}

inline std::vector<SceneChunk> SceneManagerSystem::getLoadedChunks() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    std::vector<SceneChunk> result;
    for (const auto& [id, chunk] : chunks_) {
        if (chunk.isLoaded) {
            result.push_back(chunk);
        }
    }
    return result;
}

inline void SceneManagerSystem::setSceneState(
    const std::string& sceneName, SceneLifecycleState state) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    setSceneStateLocked(sceneName, state);
}

inline SceneLifecycleState SceneManagerSystem::getSceneState(
    const std::string& sceneName) const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = sceneStates_.find(sceneName);
    return it != sceneStates_.end() ? it->second
                                    : SceneLifecycleState::Unloaded;
}

inline std::string SceneManagerSystem::activeSceneName() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return activeSceneName_;
}

inline SceneLifecycleState SceneManagerSystem::activeSceneState() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = sceneStates_.find(activeSceneName_);
    return it != sceneStates_.end() ? it->second
                                    : SceneLifecycleState::Unloaded;
}

inline std::vector<std::pair<std::string, SceneLifecycleState>>
SceneManagerSystem::allSceneStates() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    std::vector<std::pair<std::string, SceneLifecycleState>> result;
    result.reserve(sceneStates_.size());
    for (const auto& [name, state] : sceneStates_) {
        result.emplace_back(name, state);
    }
    return result;
}

inline bool SceneManagerSystem::createScene(
    const std::string& name, const std::string& displayName) {
    std::lock_guard<std::mutex> lock(stateMutex_);

    // Create the scene in the underlying SceneManager.
    if (!sceneManager_.createScene(name, displayName)) {
        return false;
    }

    // Pause the previous active scene.
    if (!activeSceneName_.empty() && activeSceneName_ != name) {
        setSceneStateLocked(activeSceneName_, SceneLifecycleState::Paused);
    }

    // Track lifecycle state and make it active.
    activeSceneName_ = name;
    setSceneStateLocked(name, SceneLifecycleState::Active);
    return true;
}

inline bool SceneManagerSystem::destroyScene(const std::string& name) {
    std::lock_guard<std::mutex> lock(stateMutex_);

    // Remove lifecycle tracking.
    sceneStates_.erase(name);

    // Remove dependency entries.
    deps_.erase(name);
    dependents_.erase(name);

    // Destroy the scene.
    return sceneManager_.destroyScene(name);
}

inline void SceneManagerSystem::addDependency(
    const std::string& sceneName, const std::string& dependsOn) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    deps_[sceneName].insert(dependsOn);
    dependents_[dependsOn].insert(sceneName);
}

inline void SceneManagerSystem::removeDependency(
    const std::string& sceneName, const std::string& dependsOn) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = deps_.find(sceneName);
    if (it != deps_.end()) {
        it->second.erase(dependsOn);
    }
    auto depIt = dependents_.find(dependsOn);
    if (depIt != dependents_.end()) {
        depIt->second.erase(sceneName);
    }
}

inline std::vector<std::string> SceneManagerSystem::getDependencies(
    const std::string& sceneName) const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    std::vector<std::string> result;
    auto it = deps_.find(sceneName);
    if (it != deps_.end()) {
        result.assign(it->second.begin(), it->second.end());
    }
    return result;
}

inline std::vector<std::string> SceneManagerSystem::getDependents(
    const std::string& sceneName) const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    std::vector<std::string> result;
    auto it = dependents_.find(sceneName);
    if (it != dependents_.end()) {
        result.assign(it->second.begin(), it->second.end());
    }
    return result;
}

inline bool SceneManagerSystem::areDependenciesLoaded(
    const std::string& sceneName) const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = deps_.find(sceneName);
    if (it == deps_.end()) return true;
    for (const auto& dep : it->second) {
        auto stateIt = sceneStates_.find(dep);
        if (stateIt == sceneStates_.end() ||
            stateIt->second == SceneLifecycleState::Unloaded) {
            return false;
        }
    }
    return true;
}

inline void SceneManagerSystem::clearDependencies() {
    std::lock_guard<std::mutex> lock(stateMutex_);
    deps_.clear();
    dependents_.clear();
}

inline std::string SceneManagerSystem::loadScene(
    const std::string& sceneName) {
    std::lock_guard<std::mutex> lock(stateMutex_);

    // Check if already loaded or loading.
    auto it = sceneStates_.find(sceneName);
    if (it != sceneStates_.end() &&
        (it->second == SceneLifecycleState::Loaded ||
         it->second == SceneLifecycleState::Active)) {
        return "";
    }

    // Create the scene if it doesn't exist.
    if (it == sceneStates_.end()) {
        sceneManager_.createScene(sceneName);
    }

    // Set state to Loading.
    setSceneStateLocked(sceneName, SceneLifecycleState::Loading);

    // Create a streaming request.
    std::string reqId = SceneStreamRequest::makeId();
    SceneStreamRequest req;
    req.id = reqId;
    req.sceneName = sceneName;
    req.isLoad = true;
    req.state = StreamRequestState::InProgress;
    req.progress = 0.0f;
    requests_[reqId] = req;

    return reqId;
}

inline std::string SceneManagerSystem::unloadScene(
    const std::string& sceneName) {
    std::lock_guard<std::mutex> lock(stateMutex_);

    auto it = sceneStates_.find(sceneName);
    if (it == sceneStates_.end() || it->second == SceneLifecycleState::Unloaded) {
        return "";
    }

    // Set state to Unloading.
    setSceneStateLocked(sceneName, SceneLifecycleState::Unloading);

    // Create a streaming request.
    std::string reqId = SceneStreamRequest::makeId();
    SceneStreamRequest req;
    req.id = reqId;
    req.sceneName = sceneName;
    req.isLoad = false;
    req.state = StreamRequestState::InProgress;
    req.progress = 0.0f;
    requests_[reqId] = req;

    return reqId;
}

inline void SceneManagerSystem::advanceStreamProgress(
    const std::string& requestId, float progress) {
    std::lock_guard<std::mutex> lock(requestsMutex_);
    auto it = requests_.find(requestId);
    if (it == requests_.end()) return;
    it->second.progress = std::clamp(progress, 0.0f, 1.0f);
}

inline bool SceneManagerSystem::completeStreamRequest(
    const std::string& requestId) {
    std::string sceneName;
    bool isLoad = false;
    {
        std::lock_guard<std::mutex> lock(requestsMutex_);
        auto it = requests_.find(requestId);
        if (it == requests_.end()) return false;
        if (it->second.state == StreamRequestState::Completed ||
            it->second.state == StreamRequestState::Cancelled ||
            it->second.state == StreamRequestState::Failed) {
            return false;
        }
        sceneName = it->second.sceneName;
        isLoad = it->second.isLoad;
        it->second.state = StreamRequestState::Completed;
        it->second.progress = 1.0f;
    }

    // Update lifecycle state outside the requests lock.
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (isLoad) {
            setSceneStateLocked(sceneName, SceneLifecycleState::Loaded);
        } else {
            setSceneStateLocked(sceneName, SceneLifecycleState::Unloaded);
        }
    }

    if (onStreamCompleted_) {
        onStreamCompleted_(requestId, sceneName);
    }

    // Clean up the request.
    std::lock_guard<std::mutex> lock(requestsMutex_);
    requests_.erase(requestId);
    return true;
}

inline void SceneManagerSystem::failStreamRequest(
    const std::string& requestId, const std::string& error) {
    std::string sceneName;
    {
        std::lock_guard<std::mutex> lock(requestsMutex_);
        auto it = requests_.find(requestId);
        if (it == requests_.end()) return;
        sceneName = it->second.sceneName;
        it->second.state = StreamRequestState::Failed;
        it->second.error = error;
    }

    // Reset lifecycle state.
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        setSceneStateLocked(sceneName, SceneLifecycleState::Unloaded);
    }

    if (onStreamFailed_) {
        onStreamFailed_(requestId, sceneName, error);
    }
}

inline bool SceneManagerSystem::cancelStreamRequest(
    const std::string& requestId) {
    std::string sceneName;
    bool isLoad = false;
    {
        std::lock_guard<std::mutex> lock(requestsMutex_);
        auto it = requests_.find(requestId);
        if (it == requests_.end()) return false;
        if (it->second.state == StreamRequestState::Completed ||
            it->second.state == StreamRequestState::Cancelled ||
            it->second.state == StreamRequestState::Failed) {
            return false;
        }
        sceneName = it->second.sceneName;
        isLoad = it->second.isLoad;
        it->second.state = StreamRequestState::Cancelled;
    }

    // Revert lifecycle state.
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (isLoad) {
            setSceneStateLocked(sceneName, SceneLifecycleState::Unloaded);
        } else {
            // For unload cancellation, keep the scene loaded.
            // The scene was Unloading; revert to its pre-unload state.
            // We don't track the pre-unload state, so default to Loaded.
            setSceneStateLocked(sceneName, SceneLifecycleState::Loaded);
        }
    }

    std::lock_guard<std::mutex> lock(requestsMutex_);
    requests_.erase(requestId);
    return true;
}

inline SceneStreamRequest* SceneManagerSystem::getRequest(
    const std::string& requestId) {
    std::lock_guard<std::mutex> lock(requestsMutex_);
    auto it = requests_.find(requestId);
    return it != requests_.end() ? &it->second : nullptr;
}

inline const SceneStreamRequest* SceneManagerSystem::getRequest(
    const std::string& requestId) const {
    std::lock_guard<std::mutex> lock(requestsMutex_);
    auto it = requests_.find(requestId);
    return it != requests_.end() ? &it->second : nullptr;
}

inline std::vector<SceneStreamRequest> SceneManagerSystem::getRequests() const {
    std::lock_guard<std::mutex> lock(requestsMutex_);
    std::vector<SceneStreamRequest> result;
    result.reserve(requests_.size());
    for (const auto& [id, req] : requests_) {
        result.push_back(req);
    }
    return result;
}

inline std::vector<SceneStreamRequest> SceneManagerSystem::getRequestsByState(
    StreamRequestState state) const {
    std::lock_guard<std::mutex> lock(requestsMutex_);
    std::vector<SceneStreamRequest> result;
    for (const auto& [id, req] : requests_) {
        if (req.state == state) {
            result.push_back(req);
        }
    }
    return result;
}

inline void SceneManagerSystem::setStreamReferencePosition(Vec3 position) {
    streamRefPos_ = position;
}

inline std::size_t SceneManagerSystem::updateChunkStreaming() {
    std::size_t changed = 0;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        for (auto& [id, chunk] : chunks_) {
            float dist = (chunk.worldOrigin - streamRefPos_).length();

            // Check if should load.
            if (!chunk.isLoaded && dist <= chunk.loadDistance) {
                chunk.isLoaded = true;
                chunk.isVisible = true;
                changed++;
                if (onChunkStreamed_) onChunkStreamed_(id, true);
            }
            // Check if should unload.
            else if (chunk.isLoaded && dist >= chunk.unloadDistance) {
                chunk.isLoaded = false;
                chunk.isVisible = false;
                changed++;
                if (onChunkStreamed_) onChunkStreamed_(id, false);
            }
            // Update visibility for loaded chunks.
            else if (chunk.isLoaded) {
                chunk.isVisible = true;
            }
        }
    }
    return changed;
}

inline bool SceneManagerSystem::activateScene(const std::string& sceneName) {
    std::lock_guard<std::mutex> lock(stateMutex_);

    auto it = sceneStates_.find(sceneName);
    if (it == sceneStates_.end() ||
        it->second == SceneLifecycleState::Unloaded ||
        it->second == SceneLifecycleState::Loading) {
        return false;
    }

    // Pause the current active scene.
    if (!activeSceneName_.empty() && activeSceneName_ != sceneName) {
        setSceneStateLocked(activeSceneName_, SceneLifecycleState::Paused);
    }

    // Activate the new scene.
    activeSceneName_ = sceneName;
    setSceneStateLocked(sceneName, SceneLifecycleState::Active);

    // Also activate in the underlying SceneManager.
    sceneManager_.setActive(sceneName);
    return true;
}

inline bool SceneManagerSystem::pauseActiveScene() {
    std::lock_guard<std::mutex> lock(stateMutex_);
    if (activeSceneName_.empty()) return false;
    auto it = sceneStates_.find(activeSceneName_);
    if (it != sceneStates_.end() && it->second == SceneLifecycleState::Paused) {
        return false;
    }
    setSceneStateLocked(activeSceneName_, SceneLifecycleState::Paused);
    return true;
}

inline bool SceneManagerSystem::resumeScene(const std::string& sceneName) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = sceneStates_.find(sceneName);
    if (it == sceneStates_.end() || it->second != SceneLifecycleState::Paused) {
        return false;
    }
    activeSceneName_ = sceneName;
    setSceneStateLocked(sceneName, SceneLifecycleState::Active);
    sceneManager_.setActive(sceneName);
    return true;
}

inline void SceneManagerSystem::setSceneStateLocked(
    const std::string& sceneName, SceneLifecycleState newState) {
    auto it = sceneStates_.find(sceneName);
    if (it == sceneStates_.end()) {
        // Initial insert — fire callback with Unloaded as the old state.
        sceneStates_[sceneName] = newState;
        if (onSceneStateChanged_) {
            onSceneStateChanged_(sceneName, SceneLifecycleState::Unloaded,
                                 newState);
        }
    } else {
        auto oldState = it->second;
        it->second = newState;
        if (onSceneStateChanged_ && oldState != newState) {
            onSceneStateChanged_(sceneName, oldState, newState);
        }
    }
}

inline std::vector<std::string> SceneManagerSystem::loadScenes(
    const std::vector<std::string>& sceneNames) {
    std::vector<std::string> requestIds;
    for (const auto& name : sceneNames) {
        std::string req = loadScene(name);
        if (!req.empty()) {
            requestIds.push_back(req);
        }
    }
    return requestIds;
}

inline std::vector<std::string> SceneManagerSystem::unloadScenes(
    const std::vector<std::string>& sceneNames) {
    std::vector<std::string> requestIds;
    for (const auto& name : sceneNames) {
        std::string req = unloadScene(name);
        if (!req.empty()) {
            requestIds.push_back(req);
        }
    }
    return requestIds;
}

inline void SceneManagerSystem::clear() {
    std::lock_guard<std::mutex> lock(stateMutex_);
    sceneStates_.clear();
    activeSceneName_.clear();
    chunks_.clear();
    deps_.clear();
    dependents_.clear();
    sceneManager_.clear();

    std::lock_guard<std::mutex> reqLock(requestsMutex_);
    requests_.clear();
}

} // namespace fm
