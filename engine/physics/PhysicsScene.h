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
// ============================================================================
#pragma once

#include <physics/Physics.h>
#include <ecs/Entity.h>
#include <ecs/Transform.h>

#include <unordered_map>

namespace fm {

class PhysicsScene {
public:
    explicit PhysicsScene(PhysicsWorld& world) : world_(world) {}

    PhysicsWorld& world() { return world_; }

    // Create a physics body tied to an entity. Stores the mapping and syncs
    // the initial transform from the entity's Transform.
    uint32_t createBody(const Entity& entity, const Collider& collider,
                        float mass = 1.0f, bool isStatic = false) {
        uint32_t bodyId = world_.createBody(collider, fm::Vec3(0, 0, 0), mass,
                                            isStatic);
        auto it = transformLookup_.find(entity);
        fm::Vec3 pos = fm::Vec3(0, 0, 0);
        fm::Quat rot = fm::Quat::identity();
        if (it != transformLookup_.end()) {
            pos = it->second->position;
            rot = it->second->rotation;
        }
        if (RigidBody* b = world_.body(bodyId)) {
            b->position = pos;
            b->orientation = rot;
        }
        bodyToEntity_[bodyId] = entity;
        entityToBody_[entity] = bodyId;
        return bodyId;
    }

    void attachTransform(const Entity& entity, Transform* transform) {
        transformLookup_[entity] = transform;
    }

    // Sync all physics body transforms into their entities' Transform
    // components (dynamic bodies drive the render transform).
    void syncToTransforms() {
        for (const auto& [bodyId, entity] : bodyToEntity_) {
            auto tIt = transformLookup_.find(entity);
            if (tIt == transformLookup_.end()) continue;
            const RigidBody* b = world_.body(bodyId);
            if (!b) continue;
            if (b->isDynamic()) {
                tIt->second->position = b->position;
                tIt->second->rotation = b->orientation;
            }
        }
    }

    // Sync entity Transforms into kinematic/static bodies (so scripts and
    // animation can move objects physics respects).
    void syncFromTransforms() {
        for (const auto& [entity, bodyId] : entityToBody_) {
            auto tIt = transformLookup_.find(entity);
            if (tIt == transformLookup_.end()) continue;
            RigidBody* b = world_.body(bodyId);
            if (!b) continue;
            if (!b->isDynamic()) {
                b->position = tIt->second->position;
                b->orientation = tIt->second->rotation;
            }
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

private:
    PhysicsWorld& world_;
    std::unordered_map<uint32_t, Entity> bodyToEntity_;
    std::unordered_map<Entity, uint32_t, EntityHash> entityToBody_;
    std::unordered_map<Entity, Transform*, EntityHash> transformLookup_;
};

} // namespace fm
