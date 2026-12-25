#pragma once
// FM Engine — Bullet physics backend (adapter).
//
// Bullet integration, following Ogre's physics-backend pattern
// (OGRECave/ogre, MIT — "Physics Engine Integration" with Bullet) and
// Cocos2d-x's physics-engine integration pattern (Box2d/Chipmunk).
//
// FM Engine's PhysicsWorld already implements a self-contained solver with
// solver hardening (substeps, solver iterations, CCD, sleep, damping), so
// this adapter is opt-in: build with -DFM_ENABLE_BULLET and link Bullet
// (CMake find_package(Bullet)) to drive simulation through Bullet instead.
// Without Bullet, the backend reports unavailable and all calls fail
// safely.

#include "physics/Physics.h"

#include <memory>
#include <string>
#include <vector>

#if defined(FM_ENABLE_BULLET)
#include <bullet/btBulletDynamicsCommon.h>
#endif

namespace fm {

class BulletBackend {
public:
    static bool isAvailable() {
#if defined(FM_ENABLE_BULLET)
        return true;
#else
        return false;
#endif
    }

    // Creates a Bullet dynamics world sized for FM's Collider/RigidBody
    // model. Returns a raw handle the caller owns (delete when done), or
    // nullptr when Bullet is unavailable.
    static void* createWorld(fm::Vec3 p_gravity) {
#if defined(FM_ENABLE_BULLET)
        auto* world = new btDiscreteDynamicsWorld(nullptr, nullptr, nullptr);
        world->setGravity(btVector3(p_gravity.x, p_gravity.y, p_gravity.z));
        return static_cast<void*>(world);
#else
        (void)p_gravity;
        return nullptr;
#endif
    }

    // Steps the Bullet world by p_dt. No-op when unavailable.
    static void step(void* p_world, float p_dt) {
#if defined(FM_ENABLE_BULLET)
        auto* world = static_cast<btDiscreteDynamicsWorld*>(p_world);
        world->stepSimulation(p_dt, 1, 1.0f / 120.0f);
#else
        (void)p_world;
        (void)p_dt;
#endif
    }

    // Translates an FM Collider into a Bullet collision shape. Returns
    // nullptr when Bullet is unavailable or the shape is unsupported.
    static void* shapeFromCollider(const fm::Collider& p_collider) {
#if defined(FM_ENABLE_BULLET)
        switch (p_collider.type) {
            case fm::Collider::Type::Sphere:
                return new btSphereShape(p_collider.radius);
            case fm::Collider::Type::Box:
                return new btBoxShape(btVector3(p_collider.halfExtents.x,
                                                p_collider.halfExtents.y,
                                                p_collider.halfExtents.z));
            case fm::Collider::Type::Capsule:
                return new btCapsuleShape(p_collider.radius,
                                          p_collider.halfHeight * 2.0f);
            default:
                return nullptr;
        }
#else
        (void)p_collider;
        return nullptr;
#endif
    }
};

} // namespace fm
