// physics_cone_joint_test.cpp — Tests for Step 19h physics hardening:
// Cone collider + ConeTwistJoint + WeldJoint.

#include "physics/Physics.h"
#include "physics/Constraints.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(a, b, eps) \
    do { \
        float _a = (a), _b = (b); \
        if (std::fabs(_a - _b) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #a, #b, _a, _b, __LINE__); } \
    } while (0)

#define CHECK_VEC_NEAR(vec, ex, ey, ez, eps) \
    do { \
        float _dx = (vec).x - (ex), _dy = (vec).y - (ey), _dz = (vec).z - (ez); \
        if (std::fabs(_dx) < (eps) && std::fabs(_dy) < (eps) && std::fabs(_dz) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: vec(%.4f,%.4f,%.4f) ~= (%f,%f,%f) (line %d)\n", \
                        (vec).x, (vec).y, (vec).z, (ex), (ey), (ez), __LINE__); } \
    } while (0)

int main() {
    std::printf("=== Physics Hardening 19h: Cone + Joints ===\n");

    // ===== Cone collider: AABB =====
    std::printf("\n-- Cone: AABB --\n");
    {
        fm::Collider cone;
        cone.type = fm::Collider::Type::Cone;
        cone.coneRadius = 1.0f;
        cone.coneHalfHeight = 2.0f;

        fm::Vec3 center(0, 0, 0);
        fm::Quat orient = fm::Quat::identity();
        cone.computeAABB(center, orient);

        // Base at -Y=2, apex at +Y=2, radius 1 in XZ.
        CHECK_VEC_NEAR(cone.aabbMin, -1.0f, -2.0f, -1.0f, 0.001f);
        CHECK_VEC_NEAR(cone.aabbMax, 1.0f, 2.0f, 1.0f, 0.001f);

        // Rotated 90° around Z: cone axis points +X.
        fm::Quat rotZ = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1),
                                                3.14159265f * 0.5f);
        cone.computeAABB(center, rotZ);

        // After 90° rotation: axis along X, so X range is [-2, 2],
        // Y and Z range is [-1, 1].
        CHECK_VEC_NEAR(cone.aabbMin, -2.0f, -1.0f, -1.0f, 0.01f);
        CHECK_VEC_NEAR(cone.aabbMax, 2.0f, 1.0f, 1.0f, 0.01f);
    }

    // ===== Cone collider: inertia =====
    std::printf("\n-- Cone: Inertia --\n");
    {
        fm::Collider cone;
        cone.type = fm::Collider::Type::Cone;
        cone.coneRadius = 1.0f;
        cone.coneHalfHeight = 1.0f;  // H = 2

        float mass = 2.0f;
        fm::Vec3 I = fm::phys::shapeInertia(cone, mass);

        // Iy = (3/10) * m * R^2 = (3/10)*2*1 = 0.6
        CHECK_NEAR(I.y, 0.6f, 0.001f);
        // Ix = Iz = (3/20)*m*R^2 + (3/80)*m*H^2
        //    = (3/20)*2*1 + (3/80)*2*4 = 0.3 + 0.3 = 0.6
        CHECK_NEAR(I.x, 0.6f, 0.001f);
        CHECK_NEAR(I.z, 0.6f, 0.001f);

        // Symmetry: Ix == Iz for a cone
        CHECK_NEAR(I.x, I.z, 0.001f);
    }

    // ===== Cone collider: support point =====
    std::printf("\n-- Cone: Support Point --\n");
    {
        fm::Collider cone;
        cone.type = fm::Collider::Type::Cone;
        cone.coneRadius = 1.0f;
        cone.coneHalfHeight = 1.0f;

        fm::Vec3 center(0, 0, 0);
        fm::Quat orient = fm::Quat::identity();

        // Support in +Y direction -> apex at (0, 1, 0)
        fm::Vec3 sp = fm::phys::shapeSupport(center, orient, cone,
                                       fm::Vec3(0, 1, 0));
        CHECK_VEC_NEAR(sp, 0.0f, 1.0f, 0.0f, 0.001f);

        // Support in -Y direction -> base center at (0, -1, 0)
        sp = fm::phys::shapeSupport(center, orient, cone,
                              fm::Vec3(0, -1, 0));
        CHECK_VEC_NEAR(sp, 0.0f, -1.0f, 0.0f, 0.001f);

        // Support in +X direction -> base edge at (1, -1, 0)
        sp = fm::phys::shapeSupport(center, orient, cone,
                              fm::Vec3(1, 0, 0));
        CHECK_VEC_NEAR(sp, 1.0f, -1.0f, 0.0f, 0.001f);
    }

    // ===== Cone collider: collision with sphere =====
    std::printf("\n-- Cone: Collision with Sphere --\n");
    {
        fm::PhysicsWorld world;

        fm::Collider coneCollider;
        coneCollider.type = fm::Collider::Type::Cone;
        coneCollider.coneRadius = 0.5f;
        coneCollider.coneHalfHeight = 1.0f;
        uint32_t coneId = world.createBody(coneCollider, fm::Vec3(0, 0, 0),
                                           1.0f, true);

        fm::Collider sphereCollider;
        sphereCollider.type = fm::Collider::Type::Sphere;
        sphereCollider.radius = 0.5f;
        uint32_t sphereId = world.createBody(sphereCollider,
                                             fm::Vec3(0, 3.0f, 0),
                                             1.0f, false);

        // Step the simulation
        for (int i = 0; i < 30; ++i) {
            world.step(1.0f / 60.0f);
        }

        fm::RigidBody* sphereBody = world.body(sphereId);
        // Sphere should have fallen and be resting near/on the cone (which
        // spans y=-1 to y=+1). It should not have fallen through.
        CHECK(sphereBody->position.y < 2.0f);
        CHECK(sphereBody->position.y > -2.0f);
    }

    // ===== Cone collider: collision with box =====
    std::printf("\n-- Cone: Collision with Box --\n");
    {
        fm::PhysicsWorld world;

        fm::Collider coneCollider;
        coneCollider.type = fm::Collider::Type::Cone;
        coneCollider.coneRadius = 0.5f;
        coneCollider.coneHalfHeight = 1.0f;
        uint32_t coneId = world.createBody(coneCollider, fm::Vec3(0, 0, 0),
                                           1.0f, true);

        fm::Collider boxCollider;
        boxCollider.type = fm::Collider::Type::Box;
        boxCollider.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);
        uint32_t boxId = world.createBody(boxCollider,
                                          fm::Vec3(0, 3.0f, 0),
                                          1.0f, false);

        for (int i = 0; i < 30; ++i) {
            world.step(1.0f / 60.0f);
        }

        fm::RigidBody* boxBody = world.body(boxId);
        // Box should have fallen and be resting near/on the cone. It should
        // not have fallen through.
        CHECK(boxBody->position.y < 2.0f);
        CHECK(boxBody->position.y > -2.0f);
    }

    // ===== Weld joint: locks position and orientation =====
    std::printf("\n-- WeldJoint: Locks Position & Orientation --\n");
    {
        fm::PhysicsWorld world;

        fm::Collider sphereCollider;
        sphereCollider.type = fm::Collider::Type::Sphere;
        sphereCollider.radius = 0.1f;

        uint32_t aId = world.createBody(sphereCollider,
                                       fm::Vec3(0, 0, 0), 1.0f, false);
        uint32_t bId = world.createBody(sphereCollider,
                                       fm::Vec3(1, 0, 0), 1.0f, false);

        fm::RigidBody* a = world.body(aId);
        fm::RigidBody* b = world.body(bId);

        // Disable collision between the two jointed bodies.
        a->collisionMask = 0;
        b->collisionMask = 0;

        fm::WeldJoint weld(aId, bId,
                          fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0));
        fm::addJoint(world, &weld);

        // Apply opposing forces to try to separate them.
        a->applyForce(fm::Vec3(-10, 0, 0));
        b->applyForce(fm::Vec3(10, 0, 0));

        for (int i = 0; i < 200; ++i) {
            world.step(1.0f / 60.0f);
        }

        // They should stay close together.
        fm::Vec3 dist = b->position - a->position;
        CHECK(dist.length() < 0.1f);

        // Remove the joint and verify they separate.
        fm::removeJoint(world, &weld);
        a->collisionMask = 0xFFFFFFFF;
        b->collisionMask = 0xFFFFFFFF;

        for (int i = 0; i < 200; ++i) {
            world.step(1.0f / 60.0f);
        }

        dist = b->position - a->position;
        CHECK(dist.length() > 0.1f);
    }

    // ===== Weld joint: locks orientation =====
    std::printf("\n-- WeldJoint: Locks Orientation --\n");
    {
        fm::PhysicsWorld world;

        fm::Collider sphereCollider;
        sphereCollider.type = fm::Collider::Type::Sphere;
        sphereCollider.radius = 0.1f;

        uint32_t aId = world.createBody(sphereCollider,
                                       fm::Vec3(0, 0, 0), 1.0f, false);
        uint32_t bId = world.createBody(sphereCollider,
                                       fm::Vec3(0, 0, 0), 1.0f, false);

        fm::RigidBody* a = world.body(aId);
        fm::RigidBody* b = world.body(bId);

        // B starts with a large twist about the Y axis.
        b->orientation = fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), 1.0f);

        fm::WeldJoint weld(aId, bId,
                          fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0));
        fm::addJoint(world, &weld);

        for (int i = 0; i < 60; ++i) {
            world.step(1.0f / 60.0f);
        }

        // B's orientation should converge toward A's (identity).
        fm::Quat aInv = a->orientation.conjugate();
        fm::Quat rel = b->orientation * aInv;
        float angle = std::acos(std::min(1.0f, std::abs(rel.w)));
        CHECK(angle < 0.1f);
    }

    // ===== ConeTwist joint: position constraint =====
    std::printf("\n-- ConeTwistJoint: Position Constraint --\n");
    {
        fm::PhysicsWorld world;

        fm::Collider sphereCollider;
        sphereCollider.type = fm::Collider::Type::Sphere;
        sphereCollider.radius = 0.1f;

        uint32_t aId = world.createBody(sphereCollider,
                                       fm::Vec3(0, 0, 0), 1.0f, false);
        uint32_t bId = world.createBody(sphereCollider,
                                       fm::Vec3(1, 0, 0), 1.0f, false);

        fm::RigidBody* a = world.body(aId);
        fm::RigidBody* b = world.body(bId);

        // Disable collision between the two jointed bodies.
        a->collisionMask = 0;
        b->collisionMask = 0;

        fm::ConeTwistJoint joint(aId, bId,
                                fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0),
                                fm::Vec3(0, 1, 0), 1.0f);
        fm::addJoint(world, &joint);

        // Apply opposing forces.
        a->applyForce(fm::Vec3(-10, 0, 0));
        b->applyForce(fm::Vec3(10, 0, 0));

        for (int i = 0; i < 200; ++i) {
            world.step(1.0f / 60.0f);
        }

        // They should stay close (position constraint).
        fm::Vec3 dist = b->position - a->position;
        CHECK(dist.length() < 0.1f);
    }

    // ===== ConeTwist joint: twist limit =====
    std::printf("\n-- ConeTwistJoint: Twist Limit --\n");
    {
        fm::PhysicsWorld world;

        fm::Collider sphereCollider;
        sphereCollider.type = fm::Collider::Type::Sphere;
        sphereCollider.radius = 0.1f;

        uint32_t aId = world.createBody(sphereCollider,
                                       fm::Vec3(0, 0, 0), 1.0f, false);
        uint32_t bId = world.createBody(sphereCollider,
                                       fm::Vec3(0, 0, 0), 1.0f, false);

        fm::RigidBody* a = world.body(aId);
        fm::RigidBody* b = world.body(bId);

        // B starts with a large twist about the Y axis.
        b->orientation = fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), 2.0f);

        fm::ConeTwistJoint joint(aId, bId,
                                fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0),
                                fm::Vec3(0, 1, 0), 0.5f);  // twist limit
        fm::addJoint(world, &joint);

        for (int i = 0; i < 60; ++i) {
            world.step(1.0f / 60.0f);
        }

        // The twist angle should be clamped to ~0.5 rad.
        fm::Quat aInv = a->orientation.conjugate();
        fm::Quat rel = b->orientation * aInv;

        // Decompose rel into twist about Y.
        fm::Quat twistQuat(0.0f, 0.0f, 1.0f, 0.0f);
        fm::Quat relTwist = twistQuat * rel * twistQuat.conjugate();
        fm::Vec3 twistVec(relTwist.x, relTwist.y, relTwist.z);
        float twistAngle = 2.0f * std::atan2(twistVec.length(), relTwist.w);

        // Should be clamped to ~0.5.
        CHECK(twistAngle < 0.6f);
        CHECK(twistAngle > 0.0f);
    }

    // ===== Cone collider: multiple bodies with cones =====
    std::printf("\n-- Cone: Multiple Bodies --\n");
    {
        fm::PhysicsWorld world;

        // Ground plane (static box).
        fm::Collider groundCollider;
        groundCollider.type = fm::Collider::Type::Box;
        groundCollider.halfExtents = fm::Vec3(10, 0.5f, 10);
        uint32_t groundId = world.createBody(groundCollider,
                                            fm::Vec3(0, -2, 0), 1.0f, true);

        // Several cones falling onto the ground.
        for (int i = 0; i < 5; ++i) {
            fm::Collider coneCollider;
            coneCollider.type = fm::Collider::Type::Cone;
            coneCollider.coneRadius = 0.3f;
            coneCollider.coneHalfHeight = 0.8f;

            uint32_t coneId = world.createBody(coneCollider,
                fm::Vec3(i * 1.0f - 2, 5.0f, 0),
                1.0f, false);

            // Rotate the body after creation.
            fm::RigidBody* coneBody = world.body(coneId);
            coneBody->orientation = fm::Quat::fromAxisAngle(
                fm::Vec3(1, 0, 0), static_cast<float>(i) * 0.3f);
        }

        for (int i = 0; i < 120; ++i) {
            world.step(1.0f / 60.0f);
        }

        // All cones should have settled near the ground.
        bool allSettled = true;
        for (const auto& body : world.bodies()) {
            if (body.id == groundId) continue;
            if (body.position.y > 1.0f) {
                allSettled = false;
                break;
            }
        }
        CHECK(allSettled);
    }

    // ===== Joint count =====
    std::printf("\n-- Joint Count --\n");
    {
        fm::PhysicsWorld world;
        CHECK(fm::jointCount(world) == 0);

        fm::Collider sphereCollider;
        sphereCollider.type = fm::Collider::Type::Sphere;
        sphereCollider.radius = 0.1f;

        uint32_t aId = world.createBody(sphereCollider,
                                       fm::Vec3(0, 0, 0), 1.0f, false);
        uint32_t bId = world.createBody(sphereCollider,
                                       fm::Vec3(1, 0, 0), 1.0f, false);

        fm::WeldJoint weld(aId, bId,
                          fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0));
        fm::addJoint(world, &weld);
        CHECK(fm::jointCount(world) == 1);

        fm::ConeTwistJoint ct(aId, bId,
                             fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 0),
                             fm::Vec3(0, 1, 0), 1.0f);
        fm::addJoint(world, &ct);
        CHECK(fm::jointCount(world) == 2);

        fm::removeJoint(world, &weld);
        CHECK(fm::jointCount(world) == 1);

        fm::removeJoint(world, &ct);
        CHECK(fm::jointCount(world) == 0);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
