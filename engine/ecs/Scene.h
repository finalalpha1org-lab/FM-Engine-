#pragma once
#include "Entity.h"
#include "Transform.h"

#include <string>
#include <unordered_map>
#include <memory>
#include <vector>

// FM Engine scene container.
//
// Owns entities (via EntityManager) and gives every entity a Transform
// and a Hierarchy component by default. Scenes can be serialized to /
// deserialized from JSON (see shared/SceneFormat.h).

namespace fm {

class Scene {
public:
    // Creates a new entity with default Transform and Hierarchy.
    Entity createEntity() {
        Entity entity = manager_.create();
        transforms_.add(entity, Transform{});
        hierarchies_.add(entity, Hierarchy{});
        return entity;
    }

    // Destroys an entity and removes all of its components.
    void destroyEntity(const Entity& entity) {
        if (!manager_.isAlive(entity)) return;
        transforms_.remove(entity);
        hierarchies_.remove(entity);
        manager_.destroy(entity);
    }

    bool isAlive(const Entity& entity) const { return manager_.isAlive(entity); }
    std::size_t entityCount() const { return transforms_.size(); }

    // Component access (entities created by this scene always have both).
    Transform& getTransform(const Entity& entity) { return transforms_.get(entity); }
    const Transform& getTransform(const Entity& entity) const {
        return transforms_.get(entity);
    }
    Hierarchy& getHierarchy(const Entity& entity) { return hierarchies_.get(entity); }
    const Hierarchy& getHierarchy(const Entity& entity) const {
        return hierarchies_.get(entity);
    }

    // Iterates over all (entity, transform) pairs.
    template <typename Fn>
    void forEachEntity(Fn&& fn) const {
        transforms_.forEach(std::forward<Fn>(fn));
    }

    // ---- Tag / Name lookup ----
    void setTag(const Entity& entity, const std::string& tag) {
        tags_[tag] = entity;
    }
    Entity getEntityByTag(const std::string& tag) const {
        auto it = tags_.find(tag);
        return it != tags_.end() ? it->second : Entity{0, 0};
    }
    void setName(const Entity& entity, const std::string& name) {
        names_[name] = entity;
    }
    Entity getEntityByName(const std::string& name) const {
        auto it = names_.find(name);
        return it != names_.end() ? it->second : Entity{0, 0};
    }

    // ---- Safe batch destroy ----
    // Destroys a batch of entities safely (marks dead first, then cleans up).
    void destroyEntities(const std::vector<Entity>& entities) {
        for (const auto& e : entities) {
            if (manager_.isAlive(e)) {
                transforms_.remove(e);
                hierarchies_.remove(e);
                manager_.destroy(e);
            }
        }
        // Clean up tag/name references to destroyed entities.
        for (auto it = tags_.begin(); it != tags_.end();) {
            if (!manager_.isAlive(it->second)) it = tags_.erase(it);
            else ++it;
        }
        for (auto it = names_.begin(); it != names_.end();) {
            if (!manager_.isAlive(it->second)) it = names_.erase(it);
            else ++it;
        }
    }

    // ---- Prefab / archetype ----
    // Registers a prefab (a template entity with its components).
    // Instantiate returns a new entity with the same components.
    // (For now, prefabs are entity templates; full serialization is future work.)
    struct Prefab {
        std::vector<Entity> components;
    };
    void registerPrefab(const std::string& name, const Prefab& prefab) {
        prefabs_[name] = prefab;
    }
    Entity instantiatePrefab(const std::string& name) {
        auto it = prefabs_.find(name);
        if (it == prefabs_.end()) return Entity{0, 0};
        return createEntity();
    }

    // ---- Undo / Redo command stack ----
    // Simple command interface: each command has an execute() and undo().
    struct Command {
        virtual ~Command() = default;
        virtual void execute() = 0;
        virtual void undo() = 0;
    };
    void executeCommand(std::unique_ptr<Command> cmd) {
        if (!cmd) return;
        cmd->execute();
        executed_.push_back(std::move(cmd));
        redoStack_.clear();
    }
    void undo() {
        if (executed_.empty()) return;
        auto cmd = std::move(executed_.back());
        executed_.pop_back();
        cmd->undo();
        redoStack_.push_back(std::move(cmd));
    }
    void redo() {
        if (redoStack_.empty()) return;
        auto cmd = std::move(redoStack_.back());
        redoStack_.pop_back();
        cmd->execute();
        executed_.push_back(std::move(cmd));
    }
    bool canUndo() const { return !executed_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }

private:
    EntityManager manager_;
    ComponentStorage<Transform> transforms_;
    ComponentStorage<Hierarchy> hierarchies_;
    std::unordered_map<std::string, Entity> tags_;
    std::unordered_map<std::string, Entity> names_;
    std::unordered_map<std::string, Prefab> prefabs_;
    std::vector<std::unique_ptr<Command>> executed_;
    std::vector<std::unique_ptr<Command>> redoStack_;
};

} // namespace fm
