// ============================================================================
// FM Engine — Physics Debug Visualization (Step 20)
// ----------------------------------------------------------------------------
// Collects renderable debug data from the physics world: collider wireframes
// (spheres, boxes, capsules), body AABBs, and contact points. The renderer
// (RHI) can draw these for the physics debug view. This header is data-only
// and renderer-agnostic — it produces geometry, it does not draw.
// ============================================================================
#pragma once

#include <physics/Physics.h>

#include <vector>

namespace fm {

enum class DebugShapeType { Sphere, Box, Capsule, AABB, Contact };

struct DebugShape {
    DebugShapeType type;
    fm::Vec3 center;
    fm::Quat orientation;
    float radius;          // sphere / capsule radius
    fm::Vec3 halfExtents;  // box half-extents
    float halfHeight;      // capsule half-height
    fm::Vec3 color{1.0f, 1.0f, 1.0f};
};

struct PhysicsDebugData {
    std::vector<DebugShape> shapes;

    void clear() { shapes.clear(); }

    // Gather debug geometry for every body in the world.
    void collect(const PhysicsWorld& world) {
        clear();
        for (const auto& body : world.bodies()) {
            for (const auto& shape : body.shapes) {
                fm::Vec3 center;
                fm::Quat orient;
                shape.worldTransform(body.position, body.orientation, center,
                                     orient);
                const Collider& c = shape.collider;
                DebugShape ds;
                ds.center = center;
                ds.orientation = orient;
                ds.radius = c.radius;
                ds.halfExtents = c.halfExtents;
                ds.halfHeight = c.halfHeight;
                if (body.sleeping)
                    ds.color = fm::Vec3(0.4f, 0.4f, 0.6f);
                else if (body.isStatic())
                    ds.color = fm::Vec3(0.5f, 0.7f, 0.5f);
                else if (body.isKinematic())
                    ds.color = fm::Vec3(0.7f, 0.7f, 0.4f);
                else
                    ds.color = fm::Vec3(0.9f, 0.5f, 0.3f);

                if (c.type == Collider::Type::Sphere)
                    ds.type = DebugShapeType::Sphere;
                else if (c.type == Collider::Type::Box)
                    ds.type = DebugShapeType::Box;
                else
                    ds.type = DebugShapeType::Capsule;
                shapes.push_back(ds);

                // Also emit the broadphase AABB.
                DebugShape aabb;
                aabb.type = DebugShapeType::AABB;
                aabb.center = (c.aabbMin + c.aabbMax) * 0.5f;
                aabb.halfExtents = (c.aabbMax - c.aabbMin) * 0.5f;
                aabb.color = fm::Vec3(0.2f, 0.4f, 0.8f);
                shapes.push_back(aabb);
            }
        }
    }
};

} // namespace fm
