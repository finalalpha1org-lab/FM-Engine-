#pragma once
#include "Entity.h"
#include "Transform.h"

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

private:
    EntityManager manager_;
    ComponentStorage<Transform> transforms_;
    ComponentStorage<Hierarchy> hierarchies_;
};

} // namespace fm
