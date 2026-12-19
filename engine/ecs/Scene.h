#pragma once
#include "Animator.h"
#include "Camera.h"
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
    // Also cleans up any tag/name references pointing to it.
    void destroyEntity(const Entity& entity) {
        if (!manager_.isAlive(entity)) return;
        transforms_.remove(entity);
        hierarchies_.remove(entity);
        cameras_.remove(entity);
        skeletons_.remove(entity);
        animators_.remove(entity);
        manager_.destroy(entity);
        cleanupTagAndNameReferences();
    }

    // Destroys all entities and clears all tag/name/prefab/undo state.
    void clear() {
        for (auto it = tags_.begin(); it != tags_.end();) {
            if (!manager_.isAlive(it->second)) it = tags_.erase(it);
            else ++it;
        }
        for (auto it = names_.begin(); it != names_.end();) {
            if (!manager_.isAlive(it->second)) it = names_.erase(it);
            else ++it;
        }
        transforms_.forEach([this](const Entity& e, const Transform&) {
            manager_.destroy(e);
        });
        // Clear storage after destroying all entities.
        clearComponentStorage(transforms_);
        clearComponentStorage(hierarchies_);
        clearComponentStorage(cameras_);
        clearComponentStorage(skeletons_);
        clearComponentStorage(animators_);
        tags_.clear();
        names_.clear();
        prefabs_.clear();
        executed_.clear();
        redoStack_.clear();
    }

    bool isAlive(const Entity& entity) const { return manager_.isAlive(entity); }
    std::size_t entityCount() const { return transforms_.size(); }

    // ---- Hierarchy convenience ----
    void setParent(const Entity& entity, const Entity& parent) {
        hierarchies_.get(entity).parent = parent;
    }
    Entity getParent(const Entity& entity) const {
        return hierarchies_.get(entity).parent;
    }

    // ---- Tag / Name lookup ----
    void setTag(const Entity& entity, const std::string& tag) {
        tags_[tag] = entity;
    }
    Entity getEntityByTag(const std::string& tag) const {
        auto it = tags_.find(tag);
        return it != tags_.end() ? it->second : Entity{0, 0};
    }
    bool hasTag(const std::string& tag) const {
        auto it = tags_.find(tag);
        return it != tags_.end() && manager_.isAlive(it->second);
    }
    void removeTag(const std::string& tag) { tags_.erase(tag); }
    std::size_t tagCount() const { return tags_.size(); }

    void setName(const Entity& entity, const std::string& name) {
        names_[name] = entity;
    }
    Entity getEntityByName(const std::string& name) const {
        auto it = names_.find(name);
        return it != names_.end() ? it->second : Entity{0, 0};
    }
    bool hasName(const std::string& name) const {
        auto it = names_.find(name);
        return it != names_.end() && manager_.isAlive(it->second);
    }
    void removeName(const std::string& name) { names_.erase(name); }
    std::size_t nameCount() const { return names_.size(); }

private:
    // Removes tag/name entries whose entity is no longer alive.
    void cleanupTagAndNameReferences() {
        for (auto it = tags_.begin(); it != tags_.end();) {
            if (!manager_.isAlive(it->second)) it = tags_.erase(it);
            else ++it;
        }
        for (auto it = names_.begin(); it != names_.end();) {
            if (!manager_.isAlive(it->second)) it = names_.erase(it);
            else ++it;
        }
    }

    // Empties a component storage without destroying entities (used by clear()).
    template <typename T>
    static void clearComponentStorage(ComponentStorage<T>& storage) {
        storage.clear();
    }

public:

    // Component access (entities created by this scene always have both).
    Transform& getTransform(const Entity& entity) { return transforms_.get(entity); }
    const Transform& getTransform(const Entity& entity) const {
        return transforms_.get(entity);
    }
    Hierarchy& getHierarchy(const Entity& entity) { return hierarchies_.get(entity); }
    const Hierarchy& getHierarchy(const Entity& entity) const {
        return hierarchies_.get(entity);
    }

    // ---- Camera component (optional) ----
    // Cameras are optional components; add one to an entity to make it a
    // camera. The camera's view-projection is derived from its Transform.
    void addCamera(const Entity& entity, const Camera& cam) {
        cameras_.add(entity, cam);
    }
    Camera& getCamera(const Entity& entity) { return cameras_.get(entity); }
    const Camera& getCamera(const Entity& entity) const {
        return cameras_.get(entity);
    }
    bool hasCamera(const Entity& entity) const {
        return cameras_.has(entity);
    }
    std::size_t cameraCount() const { return cameras_.size(); }
    template <typename Fn>
    void forEachCamera(Fn&& fn) const {
        cameras_.forEach(std::forward<Fn>(fn));
    }

    // ---- Skeleton component (optional) ----
    // A skeleton is the bone hierarchy of a skinned mesh; add one to an
    // entity to make it an animated character root.
    void addSkeleton(const Entity& entity, const Skeleton& skeleton) {
        skeletons_.add(entity, skeleton);
    }
    Skeleton& getSkeleton(const Entity& entity) { return skeletons_.get(entity); }
    const Skeleton& getSkeleton(const Entity& entity) const {
        return skeletons_.get(entity);
    }
    bool hasSkeleton(const Entity& entity) const {
        return skeletons_.has(entity);
    }
    std::size_t skeletonCount() const { return skeletons_.size(); }
    template <typename Fn>
    void forEachSkeleton(Fn&& fn) const {
        skeletons_.forEach(std::forward<Fn>(fn));
    }

    // ---- Animator component (optional) ----
    // Plays an animation clip on a skeleton (referenced by entity).
    void addAnimator(const Entity& entity, const Animator& animator) {
        animators_.add(entity, animator);
    }
    Animator& getAnimator(const Entity& entity) { return animators_.get(entity); }
    const Animator& getAnimator(const Entity& entity) const {
        return animators_.get(entity);
    }
    bool hasAnimator(const Entity& entity) const {
        return animators_.has(entity);
    }
    std::size_t animatorCount() const { return animators_.size(); }
    template <typename Fn>
    void forEachAnimator(Fn&& fn) const {
        animators_.forEach(std::forward<Fn>(fn));
    }

    // Advances every animator by `dt` seconds: each playing animator
    // advances its clip time and applies the resulting pose to its
    // skeleton (which recomputes bone world matrices via forward
    // kinematics).
    void updateAnimations(float dt) {
        animators_.forEach([this, dt](const Entity& e, Animator& animator) {
            (void)e;
            if (!animator.playing || !animator.clip)
                return;
            if (animator.skeletonEntity == nullEntity ||
                !manager_.isAlive(animator.skeletonEntity))
                return;
            if (!skeletons_.has(animator.skeletonEntity))
                return;
            Skeleton& skeleton = skeletons_.get(animator.skeletonEntity);
            updateAnimator(animator, skeleton, *animator.clip, dt);
        });
    }

    // Iterates over all (entity, transform) pairs.
    template <typename Fn>
    void forEachEntity(Fn&& fn) const {
        transforms_.forEach(std::forward<Fn>(fn));
    }

    // ---- Safe batch destroy ----
    // Destroys a batch of entities safely (marks dead first, then cleans up).
    void destroyEntities(const std::vector<Entity>& entities) {
        for (const auto& e : entities) {
            if (manager_.isAlive(e)) {
                transforms_.remove(e);
                hierarchies_.remove(e);
                cameras_.remove(e);
                skeletons_.remove(e);
                animators_.remove(e);
                manager_.destroy(e);
            }
        }
        cleanupTagAndNameReferences();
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
    bool hasPrefab(const std::string& name) const {
        return prefabs_.find(name) != prefabs_.end();
    }
    const Prefab* getPrefab(const std::string& name) const {
        auto it = prefabs_.find(name);
        return it != prefabs_.end() ? &it->second : nullptr;
    }
    std::vector<std::string> prefabNames() const {
        std::vector<std::string> names;
        names.reserve(prefabs_.size());
        for (const auto& [key, _] : prefabs_) {
            names.push_back(key);
        }
        return names;
    }
    std::size_t prefabCount() const { return prefabs_.size(); }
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
    std::size_t undoCount() const { return executed_.size(); }
    std::size_t redoCount() const { return redoStack_.size(); }
    void clearUndo() { executed_.clear(); }
    void clearRedo() { redoStack_.clear(); }

private:
    EntityManager manager_;
    ComponentStorage<Transform> transforms_;
    ComponentStorage<Hierarchy> hierarchies_;
    ComponentStorage<Camera> cameras_;
    ComponentStorage<Skeleton> skeletons_;
    ComponentStorage<Animator> animators_;
    std::unordered_map<std::string, Entity> tags_;
    std::unordered_map<std::string, Entity> names_;
    std::unordered_map<std::string, Prefab> prefabs_;
    std::vector<std::unique_ptr<Command>> executed_;
    std::vector<std::unique_ptr<Command>> redoStack_;
};

} // namespace fm
