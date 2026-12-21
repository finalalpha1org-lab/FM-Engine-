// ============================================================================
// FM Engine — Raycast Vehicle (Step 20)
// ----------------------------------------------------------------------------
// A raycast vehicle: a chassis rigid body suspended on rays cast downward
// from wheel positions. Each ray measures the suspension compression and
// applies spring/damper forces plus engine/drive and steering torques.
// Wheels are visualized via debug data; the chassis is a normal dynamic
// body so it collides and stacks like anything else.
// ============================================================================
#pragma once

#include <physics/Physics.h>

namespace fm {

struct Wheel {
    fm::Vec3 localPosition{0, 0, 0}; // relative to chassis COM (local frame)
    float radius = 0.4f;
    float suspensionRest = 0.3f;    // rest length of the suspension ray
    float suspensionStiffness = 40.0f;
    float suspensionDamping = 4.0f;
    float driveForce = 0.0f;        // applied along the wheel's forward axis
    float steerAngle = 0.0f;        // steering rotation (radians)
    bool inContact = false;
    float suspensionCompression = 0.0f;
    fm::Vec3 contactPoint{0, 0, 0};
};

class RaycastVehicle {
public:
    RaycastVehicle(PhysicsWorld& world, const Collider& chassisCollider,
                   const fm::Vec3& position, float mass = 150.0f)
        : world_(world) {
        chassisId_ = world_.createBody(chassisCollider, position, mass,
                                       /*isStatic=*/false);
        RigidBody* chassis = world_.body(chassisId_);
        chassis->restitution = 0.1f;
        chassis->friction = 0.9f;
    }

    uint32_t chassisId() const { return chassisId_; }
    RigidBody* chassis() { return world_.body(chassisId_); }

    void addWheel(const fm::Vec3& localPos, float radius,
                  float suspensionRest, float stiffness, float damping) {
        wheels_.push_back(Wheel{localPos, radius, suspensionRest, stiffness,
                                damping, 0.0f, 0.0f, false, 0.0f, {}});
    }
    Wheel& wheel(size_t i) { return wheels_[i]; }
    size_t wheelCount() const { return wheels_.size(); }

    // Set per-wheel drive and steering.
    void setDrive(size_t i, float force) { wheels_[i].driveForce = force; }
    void setSteer(size_t i, float angle) { wheels_[i].steerAngle = angle; }

    // Advance the vehicle: cast suspension rays, apply forces, integrate.
    void update(float dt) {
        RigidBody* chassis = world_.body(chassisId_);
        if (!chassis) return;

        fm::Vec3 forward = chassis->orientation.rotate(fm::Vec3(0, 0, 1));

        for (auto& w : wheels_) {
            // Wheel mount world position (where the suspension attaches).
            fm::Vec3 wheelWorld =
                chassis->position + chassis->orientation.rotate(w.localPosition);
            // Cast a ray downward from the wheel mount to the ground.
            RayHit hit = world_.raycast(wheelWorld, fm::Vec3(0, -1, 0), 5.0f);

            w.inContact = hit.hit;
            if (hit.hit) {
                // Ray length from the mount to the ground contact.
                float rayLength = wheelWorld.y - hit.point.y;
                // The rest length equals the wheel radius: at rest the wheel
                // just touches the ground, so rayLength == radius.
                float restLength = w.radius;
                // Compression is positive when the suspension is compressed
                // (wheel pushed up toward the chassis, ray shorter than rest).
                float compression = restLength - rayLength;
                if (compression < 0.0f) compression = 0.0f;
                w.suspensionCompression = compression;
                w.contactPoint = hit.point;

                // Suspension force along the ray normal (up).
                fm::Vec3 normal = hit.normal;
                float relVelN = chassis->velocity.dot(normal);
                float damp = relVelN * w.suspensionDamping;
                float spring = compression * w.suspensionStiffness;
                fm::Vec3 force = normal * (spring + damp);

                // Apply suspension force at the wheel contact.
                chassis->applyForceAtPoint(hit.point, force);

                // Drive force along the wheel's forward direction.
                if (w.driveForce != 0.0f) {
                    fm::Vec3 wheelForward = forward;
                    // Steer the forward direction by the steer angle.
                    if (w.steerAngle != 0.0f) {
                        fm::Quat steer =
                            fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0),
                                                    w.steerAngle);
                        wheelForward = steer.rotate(wheelForward);
                    }
                    chassis->applyForceAtPoint(hit.point,
                                               wheelForward * w.driveForce);
                }
            } else {
                w.suspensionCompression = 0.0f;
            }
        }
        // Integrate via the world (so collisions resolve too).
        world_.step(dt);
    }

private:
    PhysicsWorld& world_;
    uint32_t chassisId_;
    std::vector<Wheel> wheels_;
};

} // namespace fm
