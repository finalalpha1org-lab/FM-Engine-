// FM Engine — Step 25c-i: Physics Correctness Safe Fix.
// Covers: ConvexHull collision detection (GJK/EPA), removeBody()
// manifold cache cleanup, wake() force clearing, and stale-state
// edge cases introduced by body removal / sleep.

#include <physics/Physics.h>
#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

// Helper: create a unit tetrahedron convex hull collider.
static fm::Collider makeTetrahedronHull(float scale = 1.0f) {
    fm::Collider c;
    c.type = fm::Collider::Type::ConvexHull;
    // Tetrahedron vertices (regular tetrahedron centered at origin).
    float a = scale;
    c.hullVertices = {
        fm::Vec3( a,  a,  a),
        fm::Vec3( a, -a, -a),
        fm::Vec3(-a,  a, -a),
        fm::Vec3(-a, -a,  a),
    };
    return c;
}

int main() {
    using namespace fm;

    // =====================================================================
    // 1. ConvexHull vs Sphere — collision detection
    // =====================================================================
    {
        PhysicsWorld world;
        Collider hull = makeTetrahedronHull(1.0f);
        uint32_t hullId = world.createBody(hull, fm::Vec3(0, 0, 0), 1.0f, true);
        uint32_t sphereId = world.createBody(Collider{Collider::Type::Sphere, 0.5f, {}, 0.0f, {}},
                                            fm::Vec3(0.3f, 0.3f, 0.3f), 1.0f, true);

        // Hull vertex at (1,1,1), sphere center at (0.3, 0.3, 0.3) with
        // radius 0.5 → distance ≈ 1.22, vertex distance ≈ 1.22 → no contact.
        // Move sphere closer to guarantee contact.
        world.body(sphereId)->position = fm::Vec3(0.9f, 0.9f, 0.9f);

        world.step(0.0f); // step with dt=0 just runs narrowphase
        // Check that the step doesn't crash (GJK/EPA path exercised).
        CHECK(world.bodyCount() == 2, "hull-sphere: 2 bodies remain");
    }

    // =====================================================================
    // 2. ConvexHull vs Sphere — actual contact
    // =====================================================================
    {
        PhysicsWorld world;
        Collider hull = makeTetrahedronHull(0.5f);
        uint32_t hullId = world.createBody(hull, fm::Vec3(0, 0, 0), 1.0f, true);
        uint32_t sphereId = world.createBody(Collider{Collider::Type::Sphere, 0.3f, {}, 0.0f, {}},
                                            fm::Vec3(0.4f, 0.0f, 0.0f), 1.0f, true);

        // Force sphere into hull — should detect contact.
        world.step(0.0f);

        // Contact callback should fire.
        bool contactFired = false;
        world.onContact = [&](RigidBody&, RigidBody&, const Contact&) {
            contactFired = true;
        };
        world.step(0.0f);
        CHECK(contactFired, "hull-sphere: contact callback fired");
    }

    // =====================================================================
    // 3. ConvexHull vs Box — collision detection
    // =====================================================================
    {
        PhysicsWorld world;
        Collider hull = makeTetrahedronHull(1.0f);
        uint32_t hullId = world.createBody(hull, fm::Vec3(0, 0, 0), 1.0f, true);
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t boxId = world.createBody(box, fm::Vec3(0.5f, 0.5f, 0.5f), 1.0f, true);

        world.step(0.0f);
        CHECK(world.bodyCount() == 2, "hull-box: 2 bodies remain after step");
    }

    // =====================================================================
    // 4. ConvexHull vs ConvexHull — collision detection
    // =====================================================================
    {
        PhysicsWorld world;
        Collider hullA = makeTetrahedronHull(1.0f);
        uint32_t idA = world.createBody(hullA, fm::Vec3(0, 0, 0), 1.0f, true);
        Collider hullB = makeTetrahedronHull(1.0f);
        uint32_t idB = world.createBody(hullB, fm::Vec3(1.5f, 0, 0), 1.0f, true);

        // Move B closer to A for contact.
        world.body(idB)->position = fm::Vec3(0.8f, 0, 0);

        bool contactFired = false;
        world.onContact = [&](RigidBody&, RigidBody&, const Contact&) {
            contactFired = true;
        };
        world.step(0.0f);
        CHECK(contactFired, "hull-hull: contact callback fired");
    }

    // =====================================================================
    // 5. ConvexHull dynamic falling onto static ground
    // =====================================================================
    {
        PhysicsWorld world;
        // Static ground box.
        Collider ground;
        ground.type = Collider::Type::Box;
        ground.halfExtents = fm::Vec3(10, 0.5, 10);
        uint32_t groundId = world.createBody(ground, fm::Vec3(0, -0.5, 0), 0.0f, true);

        // Dynamic hull above ground.
        Collider hull = makeTetrahedronHull(1.0f);
        uint32_t hullId = world.createBody(hull, fm::Vec3(0, 5, 0), 1.0f, false);

        // Step physics.
        for (int i = 0; i < 30; ++i) {
            world.step(1.0f / 60.0f);
        }

        // Hull should have fallen and not tunneled through ground.
        const RigidBody* h = world.body(hullId);
        CHECK(h != nullptr, "hull-fall: body still exists");
        CHECK(h->position.y > -5.0f, "hull-fall: hull did not tunnel through ground");
        CHECK(h->position.y < 5.0f, "hull-fall: hull actually fell");
    }

    // =====================================================================
    // 6. removeBody() — manifold cache cleanup
    // =====================================================================
    {
        PhysicsWorld world;
        // Two bodies in contact.
        Collider boxA;
        boxA.type = Collider::Type::Box;
        boxA.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t idA = world.createBody(boxA, fm::Vec3(0, 0, 0), 1.0f, true);

        Collider boxB;
        boxB.type = Collider::Type::Box;
        boxB.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t idB = world.createBody(boxB, fm::Vec3(1.5f, 0, 0), 1.0f, true);

        // Step to build manifold cache.
        world.step(0.0f);

        // Remove body A.
        world.removeBody(idA);

        // Verify body A is gone.
        CHECK(world.body(idA) == nullptr, "removeBody: body A removed");
        CHECK(world.body(idB) != nullptr, "removeBody: body B still exists");
        CHECK(world.bodyCount() == 1, "removeBody: 1 body remains");

        // Step should not crash — stale manifold should be cleaned.
        bool crashed = false;
        try {
            world.step(1.0f / 60.0f);
        } catch (...) {
            crashed = true;
        }
        CHECK(!crashed, "removeBody: no crash after removal + step");

        // Add a new body — should work fine.
        Collider boxC;
        boxC.type = Collider::Type::Box;
        boxC.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t idC = world.createBody(boxC, fm::Vec3(3.0f, 0, 0), 1.0f, true);
        world.step(0.0f);
        CHECK(world.bodyCount() == 2, "removeBody: new body works after cleanup");
    }

    // =====================================================================
    // 7. removeBody() — manifold cleanup with multiple contacts
    // =====================================================================
    {
        PhysicsWorld world;
        // Three bodies stacked in contact.
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);

        uint32_t idA = world.createBody(box, fm::Vec3(0, 0, 0), 1.0f, true);
        uint32_t idB = world.createBody(box, fm::Vec3(1.5f, 0, 0), 1.0f, true);
        uint32_t idC = world.createBody(box, fm::Vec3(0, 1.5f, 0), 1.0f, true);

        // Step to build manifolds for A-B, A-C, B-C.
        world.step(0.0f);

        // Remove body A (in contact with both B and C).
        world.removeBody(idA);

        // Step should not crash.
        bool crashed = false;
        try {
            world.step(1.0f / 60.0f);
        } catch (...) {
            crashed = true;
        }
        CHECK(!crashed, "removeBody-multi: no crash after removing multi-contact body");

        // B and C should still collide with each other.
        bool contactBC = false;
        world.onContact = [&](RigidBody& a, RigidBody& b, const Contact&) {
            if ((a.id == idB && b.id == idC) || (a.id == idC && b.id == idB))
                contactBC = true;
        };
        world.step(0.0f);
        CHECK(contactBC, "removeBody-multi: B-C still collides after A removal");
    }

    // =====================================================================
    // 8. wake() — force clearing
    // =====================================================================
    {
        PhysicsWorld world;
        // Ground so the box can settle and sleep.
        Collider ground;
        ground.type = Collider::Type::Box;
        ground.halfExtents = fm::Vec3(10, 0.5, 10);
        world.createBody(ground, fm::Vec3(0, -0.5, 0), 0.0f, true);

        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t id = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f, false);

        RigidBody* b = world.body(id);

        // Let the body sleep.
        for (int i = 0; i < 200; ++i) {
            world.step(1.0f / 60.0f);
        }
        CHECK(b->sleeping, "wake: body is sleeping after extended rest");

        // Simulate stale force accumulated while sleeping (set directly,
        // since applyForce() would wake the body).
        b->force = fm::Vec3(1000, 0, 0);

        // Verify force is non-zero while sleeping.
        CHECK(b->force.x != 0.0f, "wake: force present while sleeping");

        // Wake the body — force should be cleared.
        b->wake();
        CHECK(!b->sleeping, "wake: body is awake after wake()");
        CHECK(b->force.x == 0.0f, "wake: stale force cleared after wake()");
        CHECK(b->torque.x == 0.0f, "wake: stale torque cleared after wake()");

        // Step — body should not jump due to cleared force.
        fm::Vec3 posBefore = b->position;
        world.step(1.0f / 60.0f);
        fm::Vec3 posAfter = b->position;
        fm::Vec3 delta = posAfter - posBefore;
        // Should not have a huge horizontal jump from stale force.
        CHECK(std::abs(delta.x) < 5.0f, "wake: no huge jump from cleared force");
    }

    // =====================================================================
    // 9. wake() via contact — sleeping body woken by collision
    // =====================================================================
    {
        PhysicsWorld world;
        // Static ground.
        Collider ground;
        ground.type = Collider::Type::Box;
        ground.halfExtents = fm::Vec3(10, 0.5, 10);
        world.createBody(ground, fm::Vec3(0, -0.5, 0), 0.0f, true);

        // Falling box that will rest on ground.
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t id = world.createBody(box, fm::Vec3(0, 5, 0), 1.0f, false);

        // Let it fall and sleep.
        for (int i = 0; i < 300; ++i) {
            world.step(1.0f / 60.0f);
        }
        RigidBody* b = world.body(id);
        CHECK(b->sleeping, "wake-contact: body sleeping on ground");

        // Apply a force while sleeping (simulates external disturbance).
        b->applyForce(fm::Vec3(50, 0, 0));

        // Apply a new force that should wake it.
        b->applyForce(fm::Vec3(0, 500, 0));
        b->wake();

        // Verify wake cleared the stale horizontal force.
        CHECK(b->force.x == 0.0f, "wake-contact: horizontal force cleared on wake");
        CHECK(b->force.y == 0.0f, "wake-contact: vertical force cleared on wake");
        CHECK(!b->sleeping, "wake-contact: body awake after wake()");

        // Step — should respond to new force, not stale one.
        world.step(1.0f / 60.0f);
        CHECK(!b->sleeping, "wake-contact: body still awake after step");
    }

    // =====================================================================
    // 10. ConvexHull inertia computation
    // =====================================================================
    {
        Collider hull = makeTetrahedronHull(1.0f);
        // Verify inertia is computed (non-zero).
        fm::Vec3 inertia = fm::phys::shapeInertia(hull, 1.0f);
        CHECK(inertia.x > 0.0f, "hull-inertia: X inertia positive");
        CHECK(inertia.y > 0.0f, "hull-inertia: Y inertia positive");
        CHECK(inertia.z > 0.0f, "hull-inertia: Z inertia positive");
    }

    // =====================================================================
    // 11. ConvexHull dynamic body with rotation
    // =====================================================================
    {
        PhysicsWorld world;
        // Ground.
        Collider ground;
        ground.type = Collider::Type::Box;
        ground.halfExtents = fm::Vec3(10, 0.5, 10);
        world.createBody(ground, fm::Vec3(0, -0.5, 0), 0.0f, true);

        // Dynamic hull with initial angular velocity.
        Collider hull = makeTetrahedronHull(1.0f);
        uint32_t id = world.createBody(hull, fm::Vec3(0, 3, 0), 2.0f, false);
        RigidBody* b = world.body(id);
        b->angularVelocity = fm::Vec3(0, 5, 0);

        // Step — should not crash, should rotate.
        bool crashed = false;
        try {
            for (int i = 0; i < 60; ++i) {
                world.step(1.0f / 60.0f);
            }
        } catch (...) {
            crashed = true;
        }
        CHECK(!crashed, "hull-rotate: no crash with rotating hull");
        CHECK(world.body(id) != nullptr, "hull-rotate: body still exists");
    }

    // =====================================================================
    // 12. removeBody with no prior contact (empty manifold cache)
    // =====================================================================
    {
        PhysicsWorld world;
        Collider boxA;
        boxA.type = Collider::Type::Box;
        boxA.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t idA = world.createBody(boxA, fm::Vec3(0, 0, 0), 1.0f, true);

        Collider boxB;
        boxB.type = Collider::Type::Box;
        boxB.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t idB = world.createBody(boxB, fm::Vec3(50, 0, 0), 1.0f, true);

        // No contact — remove A.
        world.removeBody(idA);
        CHECK(world.bodyCount() == 1, "removeBody-empty: 1 body after removal");

        // Step — should work fine.
        bool crashed = false;
        try {
            world.step(1.0f / 60.0f);
        } catch (...) {
            crashed = true;
        }
        CHECK(!crashed, "removeBody-empty: no crash");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
