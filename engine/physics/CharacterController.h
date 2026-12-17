// ============================================================================
// FM Engine — Character Controller (Step 20)
// ----------------------------------------------------------------------------
// A kinematic character controller for player/NPC movement: walks, jumps,
// gravity, grounded detection and collision against the physics world.
// The character is a kinematic body (moved by code) that pushes dynamic
// bodies out of the way via collision resolution.
// ============================================================================
#pragma once

#include <physics/Physics.h>

namespace fm {

class CharacterController {
public:
    CharacterController(PhysicsWorld& world, float radius = 0.4f,
                        float height = 1.8f)
        : world_(world), radius_(radius), height_(height) {
        Collider c;
        c.type = Collider::Type::Capsule;
        c.radius = radius_;
        c.halfHeight = height_ * 0.5f - radius_;
        bodyId_ = world_.createBody(c, fm::Vec3(0, height_, 0), 1.0f,
                                    /*isStatic=*/false);
        RigidBody* b = world_.body(bodyId_);
        b->setMode(RigidBody::Mode::Kinematic);
        b->restitution = 0.0f;
        b->friction = 0.9f;
    }

    void setPosition(const fm::Vec3& p) {
        world_.body(bodyId_)->position = p;
    }
    fm::Vec3 position() const { return world_.body(bodyId_)->position; }

    // Movement input: horizontal velocity target (walk/run), jump impulse.
    void move(const fm::Vec3& horizontalDir, float speed) {
        RigidBody* b = world_.body(bodyId_);
        fm::Vec3 dir = fm::Vec3(horizontalDir.x, 0, horizontalDir.z);
        if (dir.lengthSq() > 1e-9f) dir = dir.normalized();
        b->velocity = dir * speed + fm::Vec3(0, b->velocity.y, 0);
    }

    void jump(float impulse) {
        RigidBody* b = world_.body(bodyId_);
        if (grounded_) {
            b->velocity.y = impulse;
            grounded_ = false;
        }
    }

    // Advance the character: apply gravity, integrate, detect ground.
    void update(float dt) {
        RigidBody* b = world_.body(bodyId_);
        grounded_ = false;

        // Gravity on the vertical velocity.
        b->velocity.y -= world_.gravity().y * dt;
        // Clamp fall speed.
        b->velocity.y = std::max(b->velocity.y, -40.0f);

        // Integrate kinematic motion one step so collisions resolve.
        b->position += b->velocity * dt;

        // Ground detection: raycast straight down from the character feet.
        fm::Vec3 feet = b->position -
                        fm::Vec3(0, height_ * 0.5f - radius_ + 0.05f, 0);
        RayHit hit = world_.raycast(feet, fm::Vec3(0, -1, 0), 0.3f);
        if (hit.hit) {
            // Snap feet onto the ground and zero downward velocity.
            float groundY = hit.point.y + (height_ * 0.5f - radius_) + 0.05f;
            if (b->position.y <= groundY + 0.02f) {
                b->position.y = groundY;
                if (b->velocity.y < 0.0f) b->velocity.y = 0.0f;
                grounded_ = true;
            }
        }
    }

    bool grounded() const { return grounded_; }
    uint32_t bodyId() const { return bodyId_; }

private:
    PhysicsWorld& world_;
    uint32_t bodyId_;
    float radius_;
    float height_;
    bool grounded_ = false;
};

} // namespace fm
