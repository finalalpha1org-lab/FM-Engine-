// ============================================================================
// FM Engine — ECS: SceneManager (Step 27d)
// ----------------------------------------------------------------------------
// High-level scene lifecycle management: manages multiple named scenes,
// loads/saves scenes from the JSON SceneFormat, switches between scenes,
// handles scene transitions, and tracks the active scene. Built on top
// of the existing Scene/ECS APIs and shared/SceneFormat.h.
//
//   SceneManager   — owns multiple Scene instances, manages active scene,
//                    load/save, transitions, dependency tracking.
//   SceneTransition — describes how to transition between scenes
//                    (instant, fade, crossfade).
//
// No engine systems are modified — this is a new ECS-side facility built
// on top of the existing Scene and SceneFormat APIs.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <ecs/Scene.h>
#include <shared/SceneFormat.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Scene metadata
// ============================================================================

// Metadata for a managed scene: name, file path, and descriptive info.
struct SceneMeta {
    std::string name;
    std::string filePath;       // source path for save/load (empty = in-memory)
    std::string displayName;    // human-readable name
    int entityCount = 0;
    bool isActive = false;
};

// ============================================================================
// Scene transition
// ============================================================================

// How a scene transition is performed.
enum class TransitionType {
    Instant,     // switch immediately, no visual effect
    Fade,        // fade to black, switch, fade back
    Crossfade,   // crossfade between old and new scenes
};

// Describes a transition from one scene to another.
struct SceneTransition {
    std::string fromScene;       // source scene name (empty = active)
    std::string toScene;         // target scene name
    TransitionType type = TransitionType::Instant;
    float duration = 0.0f;       // transition duration in seconds
    float progress = 0.0f;       // current progress [0, 1]
    bool completed = false;      // transition finished
};

// ============================================================================
// SceneManager
// ============================================================================

// Manages multiple scene instances: creation, destruction, load/save
// from JSON, switching the active scene, and transitions. Scenes are
// owned by the manager and identified by name.
class SceneManager {
public:
    SceneManager() = default;

    // ---- Scene management ----

    // Creates a new scene with the given name and makes it active.
    // Returns a pointer to the new scene (nullptr if name is taken).
    Scene* createScene(const std::string& name,
                       const std::string& displayName = "");

    // Creates a new scene without making it active.
    Scene* createInactiveScene(const std::string& name,
                               const std::string& displayName = "");

    // Destroys a scene by name. Returns true if the scene existed.
    bool destroyScene(const std::string& name);

    // Removes all scenes.
    void clear();

    // ---- Access ----

    // Returns the active scene (nullptr if none).
    Scene* activeScene();
    const Scene* activeScene() const;

    // Returns a scene by name (nullptr if not found).
    Scene* getScene(const std::string& name);
    const Scene* getScene(const std::string& name) const;

    // Checks if a scene exists.
    bool hasScene(const std::string& name) const;

    // Returns all scene names (sorted for determinism).
    std::vector<std::string> sceneNames() const;

    // Returns metadata for all scenes.
    std::vector<SceneMeta> sceneMeta() const;

    // Returns metadata for a specific scene.
    SceneMeta getMeta(const std::string& name) const;

    // Returns the number of managed scenes.
    std::size_t count() const { return scenes_.size(); }

    // ---- Activation ----

    // Makes a scene active. Returns true on success.
    bool setActive(const std::string& name);

    // Returns the name of the active scene (empty if none).
    std::string activeName() const;

    // ---- Load / Save ----

    // Loads a scene from a JSON string. Creates a new scene (or replaces
    // an existing one with the same name). Returns true on success.
    bool loadSceneFromJson(const std::string& name,
                           const std::string& json,
                           const std::string& filePath = "");

    // Saves the active scene to a JSON string. Returns true on success.
    bool saveActiveSceneToJson(std::string& outJson);

    // Saves a scene by name to a JSON string. Returns true on success.
    bool saveSceneToJson(const std::string& name, std::string& outJson);

    // Loads a scene from a JSON value (JsonValue object).
    bool loadSceneFromJsonValue(const std::string& name,
                                const JsonValue& json,
                                const std::string& filePath = "");

    // Saves a scene to a JSON value. Returns true on success.
    bool saveSceneToJsonValue(const std::string& name, JsonValue& outJson);

    // ---- Transitions ----

    // Starts a transition to the target scene. If the target scene
    // doesn't exist, it's created empty.
    bool transitionTo(const std::string& targetName,
                      TransitionType type = TransitionType::Instant,
                      float duration = 0.0f);

    // Advances the current transition by deltaTime seconds. Returns true
    // if the transition is still in progress, false if completed or no
    // transition active.
    bool updateTransition(float deltaTime);

    // Returns the current transition (nullptr if none).
    const SceneTransition* currentTransition() const;

    // Returns true if a transition is currently in progress.
    bool isTransitioning() const {
        return currentTransition_ && !currentTransition_->completed;
    }

    // Cancels the current transition.
    void cancelTransition();

    // ---- Callbacks ----

    // Sets a callback invoked when the active scene changes (after a
    // transition completes or on direct setActive). Signature:
    // void(const std::string& oldName, const std::string& newName)
    void setOnSceneChanged(std::function<void(const std::string&,
                                               const std::string&)> callback) {
        onSceneChanged_ = std::move(callback);
    }

    // Sets a callback invoked when a scene is created.
    void setOnSceneCreated(std::function<void(const std::string&)> callback) {
        onSceneCreated_ = std::move(callback);
    }

    // Sets a callback invoked when a scene is destroyed.
    void setOnSceneDestroyed(std::function<void(const std::string&)> callback) {
        onSceneDestroyed_ = std::move(callback);
    }

    // ---- Bulk operations ----

    // Creates a scene from a pre-built Scene (moves it in).
    Scene* addExistingScene(const std::string& name,
                            const std::string& displayName,
                            Scene scene);

private:
    // Internal: completes a transition (switches active scene).
    void completeTransition();

    std::unordered_map<std::string, std::unique_ptr<Scene>> scenes_;
    std::string activeName_;

    std::unique_ptr<SceneTransition> currentTransition_;

    std::function<void(const std::string&, const std::string&)> onSceneChanged_;
    std::function<void(const std::string&)> onSceneCreated_;
    std::function<void(const std::string&)> onSceneDestroyed_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline Scene* SceneManager::createScene(const std::string& name,
                                         const std::string& displayName) {
    if (scenes_.find(name) != scenes_.end()) {
        return nullptr;
    }
    auto scene = std::make_unique<Scene>();
    Scene* ptr = scene.get();
    scenes_[name] = std::move(scene);
    activeName_ = name;

    if (onSceneCreated_) onSceneCreated_(name);
    if (onSceneChanged_) onSceneChanged_("", name);
    return ptr;
}

inline Scene* SceneManager::createInactiveScene(const std::string& name,
                                                 const std::string& displayName) {
    if (scenes_.find(name) != scenes_.end()) {
        return nullptr;
    }
    auto scene = std::make_unique<Scene>();
    Scene* ptr = scene.get();
    scenes_[name] = std::move(scene);

    if (onSceneCreated_) onSceneCreated_(name);
    return ptr;
}

inline bool SceneManager::destroyScene(const std::string& name) {
    auto it = scenes_.find(name);
    if (it == scenes_.end()) return false;

    if (onSceneDestroyed_) onSceneDestroyed_(name);

    if (activeName_ == name) {
        // Pick another scene as active.
        activeName_.clear();
        if (!scenes_.empty()) {
            // Move the first remaining scene to active.
            for (auto& [n, s] : scenes_) {
                if (n != name) {
                    activeName_ = n;
                    break;
                }
            }
        }
    }

    std::string oldActive = activeName_;
    scenes_.erase(name);

    if (onSceneChanged_) onSceneChanged_(name, activeName_);
    return true;
}

inline void SceneManager::clear() {
    for (auto& [name, _] : scenes_) {
        if (onSceneDestroyed_) onSceneDestroyed_(name);
    }
    scenes_.clear();
    activeName_.clear();
    currentTransition_.reset();
}

inline Scene* SceneManager::activeScene() {
    auto it = scenes_.find(activeName_);
    return it != scenes_.end() ? it->second.get() : nullptr;
}

inline const Scene* SceneManager::activeScene() const {
    auto it = scenes_.find(activeName_);
    return it != scenes_.end() ? it->second.get() : nullptr;
}

inline Scene* SceneManager::getScene(const std::string& name) {
    auto it = scenes_.find(name);
    return it != scenes_.end() ? it->second.get() : nullptr;
}

inline const Scene* SceneManager::getScene(const std::string& name) const {
    auto it = scenes_.find(name);
    return it != scenes_.end() ? it->second.get() : nullptr;
}

inline bool SceneManager::hasScene(const std::string& name) const {
    return scenes_.find(name) != scenes_.end();
}

inline std::vector<std::string> SceneManager::sceneNames() const {
    std::vector<std::string> names;
    names.reserve(scenes_.size());
    for (const auto& [name, _] : scenes_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::vector<SceneMeta> SceneManager::sceneMeta() const {
    std::vector<SceneMeta> metas;
    metas.reserve(scenes_.size());
    for (const auto& [name, scene] : scenes_) {
        SceneMeta m;
        m.name = name;
        m.entityCount = static_cast<int>(scene->entityCount());
        m.isActive = (name == activeName_);
        metas.push_back(m);
    }
    return metas;
}

inline SceneMeta SceneManager::getMeta(const std::string& name) const {
    SceneMeta m;
    auto it = scenes_.find(name);
    if (it == scenes_.end()) return m;
    m.name = name;
    m.entityCount = static_cast<int>(it->second->entityCount());
    m.isActive = (name == activeName_);
    return m;
}

inline bool SceneManager::setActive(const std::string& name) {
    if (scenes_.find(name) == scenes_.end()) return false;
    if (activeName_ == name) return true;

    std::string oldName = activeName_;
    activeName_ = name;

    if (onSceneChanged_) onSceneChanged_(oldName, name);
    return true;
}

inline std::string SceneManager::activeName() const {
    return activeName_;
}

inline bool SceneManager::loadSceneFromJson(const std::string& name,
                                            const std::string& json,
                                            const std::string& filePath) {
    Scene* scene = getScene(name);
    if (!scene) {
        scene = createInactiveScene(name);
        if (!scene) return false;
    }
    return deserializeScene(json, *scene);
}

inline bool SceneManager::saveActiveSceneToJson(std::string& outJson) {
    if (!activeScene()) return false;
    outJson = serializeScene(*activeScene());
    return true;
}

inline bool SceneManager::saveSceneToJson(const std::string& name,
                                          std::string& outJson) {
    Scene* scene = getScene(name);
    if (!scene) return false;
    outJson = serializeScene(*scene);
    return true;
}

inline bool SceneManager::loadSceneFromJsonValue(const std::string& name,
        const JsonValue& json, const std::string& filePath) {
    // Serialize the JsonValue to a string, then deserialize.
    std::string jsonStr = serializeJson(json);
    Scene* scene = getScene(name);
    if (!scene) {
        scene = createInactiveScene(name);
        if (!scene) return false;
    }
    return deserializeScene(jsonStr, *scene);
}

inline bool SceneManager::saveSceneToJsonValue(const std::string& name,
        JsonValue& outJson) {
    Scene* scene = getScene(name);
    if (!scene) return false;
    std::string jsonStr = serializeScene(*scene);
    parseJson(jsonStr, outJson);
    return true;
}

inline bool SceneManager::transitionTo(const std::string& targetName,
                                       TransitionType type, float duration) {
    if (scenes_.find(targetName) == scenes_.end()) {
        // Target doesn't exist — create it.
        if (!createInactiveScene(targetName)) return false;
    }

    currentTransition_ = std::make_unique<SceneTransition>();
    currentTransition_->fromScene = activeName_;
    currentTransition_->toScene = targetName;
    currentTransition_->type = type;
    currentTransition_->duration = duration;
    currentTransition_->progress = 0.0f;
    currentTransition_->completed = false;
    return true;
}

inline bool SceneManager::updateTransition(float deltaTime) {
    if (!currentTransition_ || currentTransition_->completed) return false;

    currentTransition_->progress += deltaTime / currentTransition_->duration;
    if (currentTransition_->progress >= 1.0f) {
        currentTransition_->progress = 1.0f;
        completeTransition();
        return false;  // transition completed
    }
    return true;  // still in progress
}

inline const SceneTransition* SceneManager::currentTransition() const {
    return currentTransition_.get();
}

inline void SceneManager::cancelTransition() {
    currentTransition_.reset();
}

inline void SceneManager::completeTransition() {
    if (!currentTransition_) return;
    std::string from = currentTransition_->fromScene;
    std::string to = currentTransition_->toScene;
    currentTransition_->completed = true;
    activeName_ = to;
    currentTransition_.reset();

    if (onSceneChanged_) onSceneChanged_(from, to);
}

inline Scene* SceneManager::addExistingScene(const std::string& name,
        const std::string& displayName, Scene scene) {
    if (scenes_.find(name) != scenes_.end()) {
        return nullptr;
    }
    // Scene is move-only; wrap in unique_ptr.
    auto owned = std::make_unique<Scene>(std::move(scene));
    Scene* ptr = owned.get();
    scenes_[name] = std::move(owned);

    if (onSceneCreated_) onSceneCreated_(name);
    return ptr;
}

} // namespace fm
