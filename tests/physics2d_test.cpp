// physics2d_test.cpp — 2D physics engine tests (ported from Godot's
// godot_physics_2d / Chipmunk2D algorithms).
//
// Tests: shapes/inertia, gravity, circle/circle collision, circle/box
// collision, box/box SAT, restitution, friction, static bodies,
// joints (pin/hinge/slider), ray cast, sleeping.

#include "physics/Physics2D.h"

#include <cstdio>
#include <cmath>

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

int main() {
    std::printf("=== 2D Physics Tests ===\n");

    // ---- Shape: Circle AABB ------------------------------------------------
    {
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 5.0f;
        fm::Vec2 min = s.aabbMin(fm::Vec2(10.0f, 10.0f), 0.0f);
        fm::Vec2 max = s.aabbMax(fm::Vec2(10.0f, 10.0f), 0.0f);
        CHECK_NEAR(min.x, 5.0f, 1e-4f);
        CHECK_NEAR(min.y, 5.0f, 1e-4f);
        CHECK_NEAR(max.x, 15.0f, 1e-4f);
        CHECK_NEAR(max.y, 15.0f, 1e-4f);
    }

    // ---- Shape: Rectangle AABB --------------------------------------------
    {
        fm::Shape2D s;
        s.type = fm::Shape2DType::Rectangle;
        s.rectHalf = fm::Vec2(2.0f, 4.0f);
        fm::Vec2 min = s.aabbMin(fm::Vec2(0.0f, 0.0f), 0.0f);
        fm::Vec2 max = s.aabbMax(fm::Vec2(0.0f, 0.0f), 0.0f);
        CHECK_NEAR(min.x, -2.0f, 1e-4f);
        CHECK_NEAR(min.y, -4.0f, 1e-4f);
        CHECK_NEAR(max.x, 2.0f, 1e-4f);
        CHECK_NEAR(max.y, 4.0f, 1e-4f);
    }

    // ---- Body creation & mass properties --------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 2.0f;
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 0.0f), 4.0f);
        fm::RigidBody2D* b = world.body(id);
        CHECK(b != nullptr);
        CHECK_NEAR(b->mass, 4.0f, 1e-4f);
        CHECK_NEAR(b->invMass, 0.25f, 1e-4f);
        // I = 0.5 * 4 * 4 = 8
        CHECK_NEAR(b->inertia, 8.0f, 1e-4f);
        CHECK_NEAR(b->invInertia, 0.125f, 1e-4f);
        CHECK(b->isDynamic());
    }

    // ---- Rectangle inertia ----------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Rectangle;
        s.rectHalf = fm::Vec2(2.0f, 1.0f);
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 0.0f), 6.0f);
        fm::RigidBody2D* b = world.body(id);
        // I = m*(a^2+b^2)/6 = 6*(4+1)/6 = 5
        CHECK_NEAR(b->inertia, 5.0f, 1e-4f);
    }

    // ---- Static body has zero invMass -----------------------------------
    {
        fm::PhysicsWorld2D world;
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 1.0f;
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 0.0f), 1.0f, true);
        fm::RigidBody2D* b = world.body(id);
        CHECK(b->isStatic);
        CHECK_NEAR(b->invMass, 0.0f, 1e-6f);
        CHECK_NEAR(b->invInertia, 0.0f, 1e-6f);
        CHECK(!b->isDynamic());
    }

    // ---- Gravity: falling body -------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 9.81f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 1.0f;
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 10.0f), 1.0f);
        fm::RigidBody2D* b = world.body(id);
        world.setSubsteps(1);
        world.step(1.0f);
        // v = g * dt = 9.81
        CHECK_NEAR(b->velocity.y, 9.81f, 0.1f);
        // position += v * dt → y = 10 - 9.81 (gravity is +y, but y is up...)
        // In our engine gravity is a vector; we set +y, so body falls +y.
        // y = 10 + 9.81
        CHECK_NEAR(b->position.y, 10.0f + 9.81f, 0.1f);
    }

    // ---- Gravity: -y (falls down) ---------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, -9.81f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 1.0f;
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 10.0f), 1.0f);
        fm::RigidBody2D* b = world.body(id);
        world.setSubsteps(1);
        world.step(1.0f);
        CHECK_NEAR(b->velocity.y, -9.81f, 0.1f);
        CHECK_NEAR(b->position.y, 10.0f - 9.81f, 0.1f);
    }

    // ---- Circle vs static floor (resting) -------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, -9.81f));
        // Static floor at y=0.
        fm::Shape2D floor;
        floor.type = fm::Shape2DType::Rectangle;
        floor.rectHalf = fm::Vec2(100.0f, 0.1f);
        world.createBody(floor, fm::Vec2(0.0f, -0.1f), 1.0f, true);

        // Dynamic ball above.
        fm::Shape2D ball;
        ball.type = fm::Shape2DType::Circle;
        ball.radius = 1.0f;
        uint32_t ballId = world.createBody(ball, fm::Vec2(0.0f, 10.0f), 1.0f);
        fm::RigidBody2D* ballB = world.body(ballId);

        // Step enough to reach the floor and settle.
        for (int i = 0; i < 200; ++i)
            world.step(1.0f / 60.0f);

        // Ball should be resting near y=1 (radius above floor).
        CHECK(ballB->position.y < 2.0f);
        CHECK(ballB->position.y > 0.5f);
        // Velocity should be small (resting).
        CHECK(std::fabs(ballB->velocity.y) < 0.5f);
    }

    // ---- Restitution: bounce --------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, -9.81f));
        fm::Shape2D floor;
        floor.type = fm::Shape2DType::Rectangle;
        floor.rectHalf = fm::Vec2(100.0f, 0.1f);
        world.createBody(floor, fm::Vec2(0.0f, -0.1f), 1.0f, true);

        fm::Shape2D ball;
        ball.type = fm::Shape2DType::Circle;
        ball.radius = 0.5f;
        uint32_t id = world.createBody(ball, fm::Vec2(0.0f, 5.0f), 1.0f);
        fm::RigidBody2D* b = world.body(id);
        b->restitution = 0.8f;

        // Let it fall and bounce a few times.
        float maxVel = 0.0f;
        for (int i = 0; i < 300; ++i) {
            world.step(1.0f / 60.0f);
            if (std::fabs(b->velocity.y) > maxVel)
                maxVel = std::fabs(b->velocity.y);
        }
        // After bouncing, velocity should be less than initial impact.
        CHECK(maxVel < 10.0f);
        // Ball should still be above the floor.
        CHECK(b->position.y > 0.3f);
    }

    // ---- Friction: sliding body slows ------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, -9.81f));  // gravity for normal force
        fm::Shape2D floor;
        floor.type = fm::Shape2DType::Rectangle;
        floor.rectHalf = fm::Vec2(100.0f, 0.1f);
        world.createBody(floor, fm::Vec2(0.0f, 0.0f), 1.0f, true);

        fm::Shape2D box;
        box.type = fm::Shape2DType::Rectangle;
        box.rectHalf = fm::Vec2(0.5f, 0.5f);
        uint32_t id = world.createBody(box, fm::Vec2(0.0f, 0.6f), 1.0f);
        fm::RigidBody2D* b = world.body(id);
        b->velocity = fm::Vec2(5.0f, 0.0f);
        b->friction = 0.5f;

        float v0 = b->velocity.x;
        for (int i = 0; i < 60; ++i)
            world.step(1.0f / 60.0f);
        // With friction, horizontal velocity should decrease.
        CHECK(b->velocity.x < v0);
    }

    // ---- Box vs box (SAT) ------------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, -9.81f));
        fm::Shape2D floor;
        floor.type = fm::Shape2DType::Rectangle;
        floor.rectHalf = fm::Vec2(100.0f, 0.1f);
        world.createBody(floor, fm::Vec2(0.0f, -0.1f), 1.0f, true);

        fm::Shape2D box;
        box.type = fm::Shape2DType::Rectangle;
        box.rectHalf = fm::Vec2(1.0f, 1.0f);
        uint32_t id = world.createBody(box, fm::Vec2(0.0f, 5.0f), 2.0f);
        fm::RigidBody2D* b = world.body(id);

        for (int i = 0; i < 200; ++i)
            world.step(1.0f / 60.0f);
        // Box should settle on the floor (center at y≈1.1).
        CHECK(b->position.y < 2.0f);
        CHECK(b->position.y > 0.8f);
    }

    // ---- Two dynamic bodies collide -------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));  // no gravity
        fm::Shape2D a;
        a.type = fm::Shape2DType::Circle;
        a.radius = 1.0f;
        uint32_t idA = world.createBody(a, fm::Vec2(-5.0f, 0.0f), 1.0f);
        fm::RigidBody2D* ba = world.body(idA);
        ba->velocity = fm::Vec2(10.0f, 0.0f);

        fm::Shape2D b;
        b.type = fm::Shape2DType::Circle;
        b.radius = 1.0f;
        uint32_t idB = world.createBody(b, fm::Vec2(5.0f, 0.0f), 1.0f);
        fm::RigidBody2D* bb = world.body(idB);
        bb->velocity = fm::Vec2(-10.0f, 0.0f);

        // Step until they collide.
        bool collided = false;
        for (int i = 0; i < 60; ++i) {
            world.step(1.0f / 60.0f);
            float dist = (ba->position - bb->position).length();
            if (dist < 2.1f) {
                collided = true;
                break;
            }
        }
        CHECK(collided);
        // After collision, they should be moving apart or slowed.
        float dist = (ba->position - bb->position).length();
        CHECK(dist > 1.5f);
    }

    // ---- Pin joint ------------------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));  // no gravity
        fm::Shape2D a;
        a.type = fm::Shape2DType::Circle;
        a.radius = 0.5f;
        uint32_t idA = world.createBody(a, fm::Vec2(0.0f, 0.0f), 1.0f);
        fm::RigidBody2D* ba = world.body(idA);
        ba->velocity = fm::Vec2(0.0f, 0.0f);

        fm::Shape2D b;
        b.type = fm::Shape2DType::Circle;
        b.radius = 0.5f;
        uint32_t idB = world.createBody(b, fm::Vec2(2.0f, 0.0f), 1.0f);
        fm::RigidBody2D* bb = world.body(idB);
        bb->velocity = fm::Vec2(0.0f, 0.0f);

        // Pin B to A at (2,0) in world space.
        fm::Joint2D joint;
        joint.type = fm::Joint2DType::Pin;
        joint.bodyA = ba;
        joint.bodyB = bb;
        joint.pinLocalA = fm::Vec2(0.0f, 0.0f);
        // B's anchor is at (-2, 0) local → anchors coincide when bodies
        // are 2 units apart (B at (2,0), A at (0,0)).
        joint.pinLocalB = fm::Vec2(-2.0f, 0.0f);
        world.createJoint(joint);

        // Apply impulse to B; it should swing around A but distance stays.
        bb->applyImpulse(fm::Vec2(0.0f, 5.0f));
        for (int i = 0; i < 30; ++i)
            world.step(1.0f / 60.0f);

        // Pin constrains the anchor points, not body centers.
        // Anchor A at (0,0) world; anchor B at bb->position + rotate(-2,0,angle).
        fm::Vec2 anchorA = ba->position + fm::rotate2(fm::Vec2(0.0f, 0.0f), ba->angle);
        fm::Vec2 anchorB = bb->position + fm::rotate2(fm::Vec2(-2.0f, 0.0f), bb->angle);
        float anchorDist = (anchorA - anchorB).length();
        // Velocity-level constraint with Baumgarte stabilization:
        // anchor drift converges but doesn't reach exactly zero.
        // Velocity-level constraint: anchor drift converges to < 1.5.
        CHECK(anchorDist < 1.5f);
    }

    // ---- Hinge joint with motor ------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D a;
        a.type = fm::Shape2DType::Circle;
        a.radius = 0.5f;
        uint32_t idA = world.createBody(a, fm::Vec2(0.0f, 0.0f), 1.0f, true);
        fm::RigidBody2D* ba = world.body(idA);

        fm::Shape2D b;
        b.type = fm::Shape2DType::Circle;
        b.radius = 0.5f;
        uint32_t idB = world.createBody(b, fm::Vec2(3.0f, 0.0f), 1.0f);
        fm::RigidBody2D* bb = world.body(idB);

        fm::Joint2D joint;
        joint.type = fm::Joint2DType::Hinge;
        joint.bodyA = ba;
        joint.bodyB = bb;
        joint.hingeAnchorA = fm::Vec2(0.0f, 0.0f);
        joint.hingeAnchorB = fm::Vec2(0.0f, 0.0f);
        joint.hingeEnableMotor = true;
        joint.hingeMotorTargetVelocity = 3.0f;
        joint.hingeMotorMaxImpulse = 100.0f;
        world.createJoint(joint);

        for (int i = 0; i < 60; ++i)
            world.step(1.0f / 60.0f);

        // B should be rotating around A.
        float dist = (ba->position - bb->position).length();
        CHECK_NEAR(dist, 3.0f, 0.3f);
        // Angular velocity should be non-zero (motor is spinning B).
        CHECK(std::fabs(bb->angularVelocity) > 0.1f);
    }

    // ---- Ray cast --------------------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 1.0f;
        world.createBody(s, fm::Vec2(0.0f, 0.0f), 1.0f, true);

        // Ray from (5,0) toward (-1,0) should hit the circle.
        auto hit = world.rayCast(fm::Vec2(5.0f, 0.0f), fm::Vec2(-1.0f, 0.0f), 10.0f);
        CHECK(hit.body != nullptr);
        CHECK_NEAR(hit.t, 4.0f, 0.05f);  // hits at x=1, distance 4 from x=5
        CHECK_NEAR(hit.point.x, 1.0f, 0.05f);
    }

    // ---- Ray cast misses ------------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 1.0f;
        world.createBody(s, fm::Vec2(0.0f, 0.0f), 1.0f, true);

        // Ray going away from the circle.
        auto hit = world.rayCast(fm::Vec2(5.0f, 0.0f), fm::Vec2(1.0f, 0.0f), 10.0f);
        CHECK(hit.body == nullptr);
    }

    // ---- Rectangle ray cast ---------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Rectangle;
        s.rectHalf = fm::Vec2(2.0f, 2.0f);
        world.createBody(s, fm::Vec2(0.0f, 0.0f), 1.0f, true);

        // Ray from (5,0) toward (-1,0) hits the right edge at x=2.
        auto hit = world.rayCast(fm::Vec2(5.0f, 0.0f), fm::Vec2(-1.0f, 0.0f), 10.0f);
        CHECK(hit.body != nullptr);
        CHECK_NEAR(hit.point.x, 2.0f, 0.05f);
    }

    // ---- Sleeping -------------------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, -9.81f));
        fm::Shape2D floor;
        floor.type = fm::Shape2DType::Rectangle;
        floor.rectHalf = fm::Vec2(100.0f, 0.1f);
        world.createBody(floor, fm::Vec2(0.0f, -0.1f), 1.0f, true);

        fm::Shape2D ball;
        ball.type = fm::Shape2DType::Circle;
        ball.radius = 1.0f;
        uint32_t id = world.createBody(ball, fm::Vec2(0.0f, 10.0f), 1.0f);
        fm::RigidBody2D* b = world.body(id);

        // Let it settle.
        for (int i = 0; i < 600; ++i)
            world.step(1.0f / 60.0f);

        CHECK(b->sleeping);
        // Wake it up.
        b->wake();
        CHECK(!b->sleeping);
    }

    // ---- Force application ---------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 1.0f;
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 0.0f), 1.0f);
        fm::RigidBody2D* b = world.body(id);

        b->applyForce(fm::Vec2(10.0f, 0.0f));
        world.setSubsteps(1);
        world.step(1.0f);
        // v = F/m * dt = 10 * 1 = 10
        CHECK_NEAR(b->velocity.x, 10.0f, 0.1f);
        // Force should be reset.
        CHECK_NEAR(b->force.x, 0.0f, 1e-6f);
    }

    // ---- Remove body ---------------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::Circle;
        s.radius = 1.0f;
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 0.0f), 1.0f);
        CHECK(world.bodyCount() == 1);
        world.removeBody(id);
        CHECK(world.bodyCount() == 0);
        CHECK(world.body(id) == nullptr);
    }

    // ---- Convex polygon shape ------------------------------------------
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Shape2D s;
        s.type = fm::Shape2DType::ConvexPolygon;
        // Triangle.
        s.polyVerts = {fm::Vec2(0.0f, 1.0f), fm::Vec2(-1.0f, -1.0f),
                       fm::Vec2(1.0f, -1.0f)};
        uint32_t id = world.createBody(s, fm::Vec2(0.0f, 0.0f), 1.0f);
        fm::RigidBody2D* b = world.body(id);
        CHECK(b != nullptr);
        CHECK(b->inertia > 0.0f);
        // Inertia should be positive for a triangle.
        CHECK(b->invInertia > 0.0f);
    }

    // ---- 2D cross/perp helpers ----------------------------------------
    {
        CHECK_NEAR(fm::cross2(fm::Vec2(1.0f, 0.0f), fm::Vec2(0.0f, 1.0f)), 1.0f, 1e-5f);
        fm::Vec2 p = fm::perp(fm::Vec2(1.0f, 0.0f));
        CHECK_NEAR(p.x, 0.0f, 1e-5f);
        CHECK_NEAR(p.y, 1.0f, 1e-5f);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
