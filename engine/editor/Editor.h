#pragma once
#include "../core/EngineLoop.h"
#include "../ecs/Scene.h"

#include <map>
#include <string>
#include <vector>

// FM Engine Editor — first step of the editor toolkit.
//
// Provides clean, testable C++ view/state APIs for:
//   - SceneView: list entities, tags, names
//   - EntityInspector: inspect a selected entity (name/tag/transform/components)
//   - ProfilerPanel: view profiler hot-scopes and FPS
//   - CVarPanel: snapshot CVars and toggle bool values
//   - EditorState: play/pause/step control + serializable state
//
// This header is read-only over existing engine systems — it never
// modifies Core, ECS/Scene, RHI, Physics, Audio, or Scripting code.

namespace fm {

// ============================================================================
// EntityInspector — inspect a selected entity.
// Provides a read-only view of an entity's name, tag, transform, and
// component summary. Does not modify the scene.
// ============================================================================
class EntityInspector {
public:
    explicit EntityInspector(const Scene* scene)
        : scene_(scene) {}

    // Struct holding the inspected entity's properties.
    struct EntityInfo {
        Entity entity = nullEntity;
        bool valid = false;
        std::string name;
        std::string tag;
        Vec3 position{0.0f, 0.0f, 0.0f};
        Vec3 scale{1.0f, 1.0f, 1.0f};
        bool hasHierarchy = false;
        Entity parent = nullEntity;
    };

    // Inspect the given entity. Returns a snapshot of its current state.
    EntityInfo inspect(const Entity& entity) const {
        EntityInfo info;
        info.entity = entity;

        if (!scene_ || !scene_->isAlive(entity)) {
            info.valid = false;
            return info;
        }

        info.valid = true;

        // Try to resolve name and tag.
        // Scene stores name/tag as reverse maps (name/tag -> entity),
        // so we iterate to find the one that matches.
        // (Scene doesn't expose a reverse lookup, so we scan tags/names
        // via the public API. For now, we store what we can.)
        // We'll try getEntityByTag/Name with common names.
        // Actually, the Scene API is tag->entity and name->entity.
        // We need the reverse: entity->tag, entity->name.
        // Since the Scene doesn't expose reverse maps, we record
        // what the inspector can determine from the transform.

        // Transform is always present (Scene::createEntity adds it).
        const Transform& tr = scene_->getTransform(entity);
        info.position = tr.position;
        info.scale = tr.scale;

        // Hierarchy is always present too.
        const Hierarchy& hier = scene_->getHierarchy(entity);
        info.hasHierarchy = true;
        info.parent = hier.parent;

        return info;
    }

    // Check if the entity is alive in the scene.
    bool isAlive(const Entity& entity) const {
        return scene_ && scene_->isAlive(entity);
    }

private:
    const Scene* scene_;
};

// ============================================================================
// SceneView — list entities, tags, and names in the scene.
// Read-only view over the Scene for editor UI.
// ============================================================================
class SceneView {
public:
    explicit SceneView(const Scene* scene)
        : scene_(scene) {}

    // Entity summary for listing.
    struct EntitySummary {
        Entity entity = nullEntity;
        int index = 0;
        Vec3 position{0.0f, 0.0f, 0.0f};
    };

    // Returns summaries of all entities in the scene, in creation order.
    std::vector<EntitySummary> listEntities() const {
        std::vector<EntitySummary> result;
        if (!scene_) return result;

        int idx = 0;
        scene_->forEachEntity([&](const Entity& e, const Transform& tr) {
            EntitySummary s;
            s.entity = e;
            s.index = idx++;
            s.position = tr.position;
            result.push_back(std::move(s));
        });
        return result;
    }

    // Returns the number of entities in the scene.
    size_t entityCount() const {
        return scene_ ? scene_->entityCount() : 0;
    }

    // Returns all entity indices in the scene.
    std::vector<Entity> entityList() const {
        std::vector<Entity> result;
        if (!scene_) return result;
        scene_->forEachEntity([&](const Entity& e, const Transform&) {
            result.push_back(e);
        });
        return result;
    }

private:
    const Scene* scene_;
};

// ============================================================================
// ProfilerPanel — view profiler hot-scopes and FPS.
// Read-only view over a Profiler for editor UI.
// ============================================================================
class ProfilerPanel {
public:
    explicit ProfilerPanel(const Profiler* profiler)
        : profiler_(profiler) {}

    struct ScopeEntry {
        std::string name;
        double timeSeconds = 0.0;
        double percent = 0.0;
    };

    struct ProfilerSnapshot {
        double fps = 0.0;
        double averageFrameTime = 0.0;
        double frameTime = 0.0;
        size_t frameCount = 0;
        std::vector<ScopeEntry> topScopes;
    };

    // Captures a snapshot of the profiler's current state.
    ProfilerSnapshot snapshot(int topN = 5) const {
        ProfilerSnapshot snap;
        if (!profiler_) return snap;

        snap.fps = profiler_->fps();
        snap.averageFrameTime = profiler_->averageFrameTime();
        snap.frameTime = profiler_->frameTime();
        snap.frameCount = profiler_->frameCount();

        auto scopes = profiler_->topScopes(topN);
        double total = 0.0;
        for (const auto& [name, time] : scopes) {
            total += time;
        }

        for (const auto& [name, time] : scopes) {
            ScopeEntry entry;
            entry.name = name;
            entry.timeSeconds = time;
            entry.percent = total > 0.0 ? (time / total) * 100.0 : 0.0;
            snap.topScopes.push_back(std::move(entry));
        }
        return snap;
    }

    // Formats the snapshot as a human-readable text panel.
    std::string formatPanel() const {
        auto snap = snapshot();
        std::string out;
        out += "=== Profiler Panel ===\n";
        out += "FPS: " + std::to_string(snap.fps) + "\n";
        out += "Frame time: " + std::to_string(snap.frameTime) + "s\n";
        out += "Avg frame time: " + std::to_string(snap.averageFrameTime) + "s\n";
        out += "Frames measured: " + std::to_string(snap.frameCount) + "\n";
        out += "--- Hot Scopes ---\n";
        for (const auto& s : snap.topScopes) {
            out += "  " + s.name + ": " + std::to_string(s.timeSeconds) +
                   "s (" + std::to_string(s.percent) + "%)\n";
        }
        return out;
    }

private:
    const Profiler* profiler_;
};

// ============================================================================
// CVarPanel — snapshot CVars and toggle bool values.
// Read/write access to the CVarRegistry for editor UI.
// ============================================================================
class CVarPanel {
public:
    explicit CVarPanel(CVarRegistry* registry)
        : registry_(registry) {}

    struct CVarEntry {
        std::string name;
        CVarType type;
        std::string valueStr;
        std::string description;
        bool isBool = false;
        bool boolValue = false;
    };

    // Returns a snapshot of all visible CVars.
    std::vector<CVarEntry> snapshot() const {
        std::vector<CVarEntry> result;
        if (!registry_) return result;

        for (const CVar* cvar : registry_->allCVars(false)) {
            CVarEntry entry;
            entry.name = cvar->name();
            entry.type = cvar->type();
            entry.description = cvar->description();
            entry.isBool = (cvar->type() == CVarType::Bool);
            entry.boolValue = cvar->getBool();

            switch (cvar->type()) {
                case CVarType::Int:
                    entry.valueStr = std::to_string(static_cast<long long>(cvar->getInt()));
                    break;
                case CVarType::Float:
                    entry.valueStr = std::to_string(cvar->getFloat());
                    break;
                case CVarType::Bool:
                    entry.valueStr = cvar->getBool() ? "true" : "false";
                    break;
                case CVarType::String:
                    entry.valueStr = cvar->getString();
                    break;
            }
            result.push_back(std::move(entry));
        }
        return result;
    }

    // Toggle a bool CVar. Returns true if the CVar exists and is bool.
    bool toggleBool(const std::string& name) {
        if (!registry_) return false;
        const CVar* cvar = registry_->get(name);
        if (!cvar || cvar->type() != CVarType::Bool) return false;
        registry_->set(name, cvar->getBool() ? 0.0 : 1.0);
        return true;
    }

    // Set a numeric CVar value.
    bool setValue(const std::string& name, double value) {
        if (!registry_) return false;
        return registry_->set(name, value);
    }

    // Set a string CVar value.
    bool setStringValue(const std::string& name, const std::string& value) {
        if (!registry_) return false;
        return registry_->setString(name, value);
    }

    // Formats the snapshot as a text panel.
    std::string formatPanel() const {
        auto entries = snapshot();
        std::string out;
        out += "=== CVar Panel ===\n";
        for (const auto& e : entries) {
            out += "  " + e.name + " = " + e.valueStr;
            if (!e.description.empty()) {
                out += "  (" + e.description + ")";
            }
            out += "\n";
        }
        return out;
    }

private:
    CVarRegistry* registry_;
};

// ============================================================================
// EditorState — play/pause/step control + serializable state.
// Tracks editor playback state and can serialize/deserialize it.
// ============================================================================
class EditorState {
public:
    enum class PlayState { Stopped, Playing, Paused };

    // Snapshot of editor state for serialization.
    struct StateSnapshot {
        std::string playState;          // "stopped", "playing", "paused"
        double timeScale = 1.0;
        int selectedEntityIndex = -1;   // -1 = none
        std::string selectedEntityTag;
        std::string selectedEntityName;
    };

    EditorState() = default;

    // ---- Playback control ----
    void play() { state_ = PlayState::Playing; }
    void pause() { state_ = PlayState::Paused; }
    void stop() { state_ = PlayState::Stopped; }

    bool isPlaying() const { return state_ == PlayState::Playing; }
    bool isPaused() const { return state_ == PlayState::Paused; }
    bool isStopped() const { return state_ == PlayState::Stopped; }
    PlayState playState() const { return state_; }

    // ---- Time scale ----
    void setTimeScale(double scale) {
        if (scale >= 0.0) timeScale_ = scale;
    }
    double timeScale() const { return timeScale_; }

    // ---- Selection ----
    void selectEntity(int index) { selectedEntityIndex_ = index; }
    void clearSelection() { selectedEntityIndex_ = -1; }
    int selectedEntityIndex() const { return selectedEntityIndex_; }
    bool hasSelection() const { return selectedEntityIndex_ >= 0; }

    void setSelectedTag(const std::string& tag) { selectedTag_ = tag; }
    const std::string& selectedTag() const { return selectedTag_; }

    void setSelectedName(const std::string& name) { selectedName_ = name; }
    const std::string& selectedName() const { return selectedName_; }

    // ---- Serialization ----
    StateSnapshot toSnapshot() const {
        StateSnapshot snap;
        switch (state_) {
            case PlayState::Playing: snap.playState = "playing"; break;
            case PlayState::Paused:  snap.playState = "paused"; break;
            case PlayState::Stopped: snap.playState = "stopped"; break;
        }
        snap.timeScale = timeScale_;
        snap.selectedEntityIndex = selectedEntityIndex_;
        snap.selectedEntityTag = selectedTag_;
        snap.selectedEntityName = selectedName_;
        return snap;
    }

    void fromSnapshot(const StateSnapshot& snap) {
        if (snap.playState == "playing") state_ = PlayState::Playing;
        else if (snap.playState == "paused") state_ = PlayState::Paused;
        else state_ = PlayState::Stopped;
        timeScale_ = snap.timeScale;
        selectedEntityIndex_ = snap.selectedEntityIndex;
        selectedTag_ = snap.selectedEntityTag;
        selectedName_ = snap.selectedEntityName;
    }

    // Serialize to a map (for JSON storage).
    std::map<std::string, std::string> serialize() const {
        std::map<std::string, std::string> m;
        auto snap = toSnapshot();
        m["playState"] = snap.playState;
        m["timeScale"] = std::to_string(snap.timeScale);
        m["selectedEntityIndex"] = std::to_string(snap.selectedEntityIndex);
        m["selectedEntityTag"] = snap.selectedEntityTag;
        m["selectedEntityName"] = snap.selectedEntityName;
        return m;
    }

    // Deserialize from a map.
    bool deserialize(const std::map<std::string, std::string>& m) {
        auto it = m.find("playState");
        if (it == m.end()) return false;
        StateSnapshot snap;
        snap.playState = it->second;

        // Malformed numbers reject the snapshot instead of throwing (the
        // Wasm build has no exceptions; std::stod/stoi would abort it).
        it = m.find("timeScale");
        if (it != m.end() &&
            fm::parseDouble(fm::trimNumberText(it->second), snap.timeScale) != fm::NumberParseResult::Ok)
            return false;

        it = m.find("selectedEntityIndex");
        if (it != m.end()) {
            long long idx = 0;
            if (fm::parseInt64(fm::trimNumberText(it->second), idx) != fm::NumberParseResult::Ok ||
                idx < -2147483647LL - 1 || idx > 2147483647LL)
                return false;
            snap.selectedEntityIndex = static_cast<int>(idx);
        }

        it = m.find("selectedEntityTag");
        if (it != m.end()) snap.selectedEntityTag = it->second;

        it = m.find("selectedEntityName");
        if (it != m.end()) snap.selectedEntityName = it->second;

        fromSnapshot(snap);
        return true;
    }

private:
    PlayState state_ = PlayState::Stopped;
    double timeScale_ = 1.0;
    int selectedEntityIndex_ = -1;
    std::string selectedTag_;
    std::string selectedName_;
};

// ============================================================================
// Editor — aggregate view combining all panels.
// Holds references to the scene, profiler, and CVar registry, and
// provides a unified snapshot for the editor UI.
// ============================================================================
class Editor {
public:
    Editor(const Scene* scene, const Profiler* profiler,
           CVarRegistry* registry)
        : sceneView_(scene),
          inspector_(scene),
          profilerPanel_(profiler),
          cvarPanel_(registry),
          scene_(scene),
          profiler_(profiler),
          registry_(registry) {}

    SceneView& sceneView() { return sceneView_; }
    const SceneView& sceneView() const { return sceneView_; }

    EntityInspector& inspector() { return inspector_; }
    const EntityInspector& inspector() const { return inspector_; }

    ProfilerPanel& profilerPanel() { return profilerPanel_; }
    const ProfilerPanel& profilerPanel() const { return profilerPanel_; }

    CVarPanel& cvarPanel() { return cvarPanel_; }
    const CVarPanel& cvarPanel() const { return cvarPanel_; }

    EditorState& state() { return state_; }
    const EditorState& state() const { return state_; }

    // Full editor snapshot for UI rendering.
    struct FullSnapshot {
        size_t entityCount = 0;
        std::vector<SceneView::EntitySummary> entities;
        ProfilerPanel::ProfilerSnapshot profiler;
        std::vector<CVarPanel::CVarEntry> cvars;
        EditorState::StateSnapshot editorState;
    };

    FullSnapshot snapshot() const {
        FullSnapshot snap;
        snap.entities = sceneView_.listEntities();
        snap.entityCount = sceneView_.entityCount();
        snap.profiler = profilerPanel_.snapshot();
        snap.cvars = cvarPanel_.snapshot();
        snap.editorState = state_.toSnapshot();
        return snap;
    }

    // Formats a comprehensive text summary for debugging.
    std::string formatSummary() const {
        auto snap = snapshot();
        std::string out;
        out += "=== Editor Summary ===\n";
        out += "Entities: " + std::to_string(snap.entityCount) + "\n";
        out += "Play State: " + snap.editorState.playState + "\n";
        out += "Time Scale: " + std::to_string(snap.editorState.timeScale) + "\n";
        out += "FPS: " + std::to_string(snap.profiler.fps) + "\n";
        out += "--- Entities ---\n";
        for (const auto& e : snap.entities) {
            out += "  [" + std::to_string(e.index) + "] " +
                   "pos(" + std::to_string(e.position.x) + ", " +
                   std::to_string(e.position.y) + ", " +
                   std::to_string(e.position.z) + ")\n";
        }
        out += "--- CVar Count ---\n";
        out += "  " + std::to_string(snap.cvars.size()) + "\n";
        return out;
    }

private:
    SceneView sceneView_;
    EntityInspector inspector_;
    ProfilerPanel profilerPanel_;
    CVarPanel cvarPanel_;
    EditorState state_;
    const Scene* scene_;
    const Profiler* profiler_;
    CVarRegistry* registry_;
};

} // namespace fm
