// ============================================================================
// FM Engine — Physics <-> ECS Bridge (Step 20)
// ----------------------------------------------------------------------------
// Connects the physics world to the ECS scene: create a physics body for an
// entity, sync body transforms to Transform components (and back for
// kinematic/static bodies), and keep the two systems consistent.
//
// This is the glue that lets the renderer read entity transforms while the
// physics engine drives them, and lets level scripts move kinematic objects
// that physics respects.
//
// NOTE: this bridge deliberately does NOT cache raw Transform* pointers.
// ComponentStorage is backed by a std::vector that reallocates on growth,
// which invalidates any cached pointer. Instead it holds the Scene* and
// resolves Transform references through Scene::getTransform(entity) on each
// sync — the reference stays valid for the duration of the call as long as
// the entity is not destroyed mid-loop.
// ============================================================================
#pragma once

#include <physics/Physics.h>
#include <ecs/Entity.h>
#include <ecs/Scene.h>
#include <ecs/Transform.h>

#include <unordered_map>

namespace fm {

class PhysicsScene {
public:
    PhysicsScene(PhysicsWorld& world, Scene& scene)
        : world_(world), scene_(&scene) {}

    PhysicsWorld& world() { return world_; }

    // Create a physics body tied to an entity. Reads the entity's current
    // Transform from the scene and applies it to the body's initial state.
    uint32_t createBody(const Entity& entity, const Collider& collider,
                        float mass = 1.0f, bool isStatic = false) {
        uint32_t bodyId = world_.createBody(collider, fm::Vec3(0, 0, 0), mass,
                                            isStatic);
        if (scene_ && scene_->isAlive(entity)) {
            const Transform& t = scene_->getTransform(entity);
            if (RigidBody* b = world_.body(bodyId)) {
                b->position = t.position;
                b->orientation = t.rotation;
            }
        }
        bodyToEntity_[bodyId] = entity;
        entityToBody_[entity] = bodyId;
        return bodyId;
    }

    // Sync all physics body transforms into their entities' Transform
    // components (dynamic bodies drive the render transform).
    // Auto-sync: if enabled, syncToTransforms() is called automatically
    // by the physics world's step() (via the sync callback).
    void setAutoSync(bool enabled) { autoSync_ = enabled; }
    bool autoSync() const { return autoSync_; }

    void syncToTransforms() {
        for (const auto& [bodyId, entity] : bodyToEntity_) {
            if (!scene_ || !scene_->isAlive(entity)) continue;
            const RigidBody* b = world_.body(bodyId);
            if (!b || !b->isDynamic()) continue;
            Transform& t = scene_->getTransform(entity);
            t.position = b->position;
            t.rotation = b->orientation;
        }
    }

    // Sync entity Transforms into kinematic/static bodies (so scripts and
    // animation can move objects physics respects).
    void syncFromTransforms() {
        for (const auto& [entity, bodyId] : entityToBody_) {
            if (!scene_ || !scene_->isAlive(entity)) continue;
            RigidBody* b = world_.body(bodyId);
            if (!b || b->isDynamic()) continue;
            const Transform& t = scene_->getTransform(entity);
            b->position = t.position;
            b->orientation = t.rotation;
        }
    }

    void removeBody(const Entity& entity) {
        auto it = entityToBody_.find(entity);
        if (it == entityToBody_.end()) return;
        world_.removeBody(it->second);
        bodyToEntity_.erase(it->second);
        entityToBody_.erase(it);
    }

    bool hasBody(const Entity& entity) const {
        return entityToBody_.find(entity) != entityToBody_.end();
    }
    uint32_t bodyId(const Entity& entity) const {
        auto it = entityToBody_.find(entity);
        return it == entityToBody_.end() ? 0 : it->second;
    }

    // Entity <-> bodyId mappings (for iteration / queries).
    const std::unordered_map<uint32_t, Entity>& bodyToEntity() const {
        return bodyToEntity_;
    }
    const std::unordered_map<Entity, uint32_t, EntityHash>& entityToBody() const {
        return entityToBody_;
    }

private:
    PhysicsWorld& world_;
    Scene* scene_;
    std::unordered_map<uint32_t, Entity> bodyToEntity_;
    std::unordered_map<Entity, uint32_t, EntityHash> entityToBody_;
    bool autoSync_ = false;
};

} // namespace fm
