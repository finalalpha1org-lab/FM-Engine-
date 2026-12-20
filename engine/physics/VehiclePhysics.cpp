// ============================================================================
// FM Engine — Vehicle Physics System (Step 28i)
// ----------------------------------------------------------------------------
// Implementation of the vehicle physics: suspension, differential,
// transmission, engine, drive/brake forces, and wheel colliders.
// ============================================================================
#include "physics/VehiclePhysics.h"

#include <algorithm>
#include <cmath>

namespace fm {

namespace {
constexpr float kEpsilon = 1e-6f;
} // namespace

// --------------------------------------------------------------------------
// Constructor
// --------------------------------------------------------------------------
Vehicle::Vehicle(PhysicsWorld& world, const VehicleConfig& config,
                 const Vec3& position)
    : world_(world), config_(config) {

    // Create the chassis body.
    Collider chassisCollider;
    chassisCollider.type = Collider::Type::Box;
    chassisCollider.halfExtents = config_.chassisHalfExtents;
    chassisId_ = world_.createBody(chassisCollider, position,
                                   config_.chassisMass, false);

    RigidBody* chassis = world_.body(chassisId_);
    if (chassis) {
        chassis->restitution = 0.1f;
        chassis->friction = 0.1f;
    }

    // Set up engine and transmission.
    engine_.maxTorque = config_.engineMaxTorque;
    engine_.maxRpm = 7500.0f;
    transmission_ = Transmission::makeDefault();

    // Add default 4 wheels.
    auto positions = VehicleConfig::defaultWheelPositions();
    for (const auto& pos : positions)
        addWheel(pos);
}

// --------------------------------------------------------------------------
// Wheels
// --------------------------------------------------------------------------
void Vehicle::addWheel(const Vec3& localPos) {
    VehicleWheel w;
    w.localPosition = localPos;
    w.radius = config_.wheelRadius;
    w.width = config_.wheelWidth;
    w.suspensionRest = config_.suspensionRest;
    w.suspensionStiffness = config_.suspensionStiffness;
    w.suspensionDamping = config_.suspensionDamping;
    w.maxSuspensionTravel = config_.maxSuspensionTravel;

    // Create a wheel collider (cylinder) if enabled.
    if (config_.createWheelColliders) {
        Collider wheelCollider;
        wheelCollider.type = Collider::Type::Cylinder;
        wheelCollider.radius = w.radius;
        wheelCollider.halfHeight = w.width * 0.5f;
        w.bodyId = world_.createBody(wheelCollider,
                                     Vec3(0, -config_.chassisHalfExtents.y -
                                             w.radius, 0),
                                     1.0f, true);  // static initially
        w.hasCollider = true;
    }

    wheels_.push_back(w);

    // Count front wheels (positive Z local).
    if (localPos.z > 0.0f)
        ++frontWheelCount_;
}

// --------------------------------------------------------------------------
// Speed
// --------------------------------------------------------------------------
float Vehicle::speed() const {
    RigidBody* chassis = world_.body(chassisId_);
    if (!chassis) return 0.0f;
    Vec3 forward = chassis->orientation.rotate(Vec3(0, 0, 1));
    return chassis->velocity.dot(forward);
}

float Vehicle::wheelRpm(std::size_t wheelIndex) const {
    if (wheelIndex >= wheels_.size()) return 0.0f;
    return wheels_[wheelIndex].wheelRpm;
}

// --------------------------------------------------------------------------
// Reset
// --------------------------------------------------------------------------
void Vehicle::reset(const Vec3& position) {
    RigidBody* chassis = world_.body(chassisId_);
    if (chassis) {
        chassis->position = position;
        chassis->velocity = Vec3(0, 0, 0);
        chassis->angularVelocity = Vec3(0, 0, 0);
        chassis->force = Vec3(0, 0, 0);
        chassis->torque = Vec3(0, 0, 0);
    }
    engine_.currentRpm = engine_.minRpm;
    engine_.throttle = 0.0f;
    for (auto& w : wheels_) {
        w.inContact = false;
        w.suspensionCompression = 0.0f;
        w.wheelRpm = 0.0f;
        w.driveForce = 0.0f;
        w.brakeForce = 0.0f;
        w.steerAngle = 0.0f;
    }
    transmission_.currentGear = 1;
    transmission_.clutchEngaged = true;
}

// --------------------------------------------------------------------------
// Destroy wheel colliders
// --------------------------------------------------------------------------
void Vehicle::destroyWheelColliders() {
    // The PhysicsWorld doesn't have a destroyBody method in the public
    // API used here; wheel colliders are managed by the world. We mark
    // them as destroyed so they won't be updated.
    for (auto& w : wheels_) {
        w.hasCollider = false;
        w.bodyId = 0;
    }
}

// --------------------------------------------------------------------------
// Suspension
// --------------------------------------------------------------------------
void Vehicle::applySuspensionForce(VehicleWheel& w, const Vec3& chassisPos,
                                   const fm::Quat& chassisOrient, float dt) {
    // Wheel mount world position (attachment point on the chassis).
    Vec3 wheelWorld = chassisPos + chassisOrient.rotate(w.localPosition);

    // Cast a ray downward from the wheel mount to find the ground.
    // Exclude the wheel's own collider body (if any) so the ray passes
    // through it and hits the ground. The chassis is above the wheel
    // mount, so a downward ray won't hit it.
    uint32_t excludeId = w.hasCollider ? w.bodyId : chassisId_;
    RayHit hit = world_.raycast(wheelWorld, Vec3(0, -1, 0), 5.0f, excludeId);

    if (!hit.hit) {
        // No ground contact — wheel is in the air.
        w.inContact = false;
        w.suspensionCompression = 0.0f;
        w.contactPoint = wheelWorld;
        w.contactNormal = Vec3(0, 1, 0);
        return;
    }

    // Ray length from the wheel mount to the ground contact point.
    float rayLength = hit.distance;

    // Rest length: distance from wheel mount to ground when the wheel
    // is resting on the ground = suspension rest + wheel radius.
    float restLength = w.suspensionRest + w.radius;

    // Compression: positive when the suspension is compressed (wheel
    // pushed up toward the chassis). compression = restLength - rayLength.
    float compression = restLength - rayLength;
    if (compression < 0.0f) compression = 0.0f;
    if (compression > w.maxSuspensionTravel)
        compression = w.maxSuspensionTravel;

    // inContact is true when the suspension is compressing (wheel is
    // touching or very close to the ground).
    w.inContact = compression > 0.0f;
    w.suspensionCompression = compression;
    w.contactPoint = hit.point;
    w.contactNormal = hit.normal;

    RigidBody* chassis = world_.body(chassisId_);
    if (!chassis) return;

    // Only apply suspension force when the wheel is compressing.
    if (compression <= 0.0f) return;

    // Suspension force along the ray normal (up). Apply at the wheel
    // mount position for stability.
    Vec3 normal = hit.normal;
    Vec3 wheelMount = wheelWorld;

    // Relative velocity of the wheel mount along the normal.
    Vec3 mountVel = chassis->velocity +
                    chassis->angularVelocity.cross(wheelMount - chassisPos);
    float relVelN = mountVel.dot(normal);
    // Damping opposes the relative velocity.
    float damp = -relVelN * w.suspensionDamping;
    float spring = compression * w.suspensionStiffness;
    Vec3 force = normal * (spring + damp);

    chassis->applyForce(force);
}

// --------------------------------------------------------------------------
// Drive
// --------------------------------------------------------------------------
void Vehicle::applyDriveForce(VehicleWheel& w, const Vec3& contactPoint,
                              const Vec3& wheelForward, float dt) {
    RigidBody* chassis = world_.body(chassisId_);
    if (!chassis) return;

    // Compute the force to apply at the contact point.
    // Engine torque -> force at wheel contact = torque / radius.
    // Use max torque * throttle directly — the RPM-based torque curve
    // is for display, but drive force should be throttle-proportional.
    float engineTorque = engine_.maxTorque * engine_.throttle;

    // Determine if this wheel is driven.
    bool isDriven = false;
    switch (config_.differential) {
    case DifferentialType::FrontWheel:
        isDriven = (w.localPosition.z > 0.0f);
        break;
    case DifferentialType::RearWheel:
        isDriven = (w.localPosition.z < 0.0f);
        break;
    case DifferentialType::FourWheel:
        isDriven = true;
        break;
    case DifferentialType::Open:
    case DifferentialType::LimitedSlip:
        isDriven = (w.localPosition.z < 0.0f);  // default to rear
        break;
    }

    if (isDriven && w.inContact && transmission_.clutchEngaged) {
        // Force at contact = torque / wheel radius.
        float driveForce = engineTorque / w.radius;

        // For limited-slip: reduce force on slipping wheels.
        if (config_.differential == DifferentialType::LimitedSlip) {
            float slip = std::abs(w.wheelRpm * w.radius -
                                  chassis->velocity.length());
            if (slip > 2.0f)
                driveForce *= 0.3f;  // traction limit
        }

        // Apply drive force as an impulse at COM (impulses modify velocity
        // directly and are not cleared between substeps, so the drive force
        // is applied every substep for consistent acceleration).
        Vec3 impulse = wheelForward * (driveForce * dt);
        chassis->applyImpulse(impulse);
    }

    // Brake force: opposes the wheel's forward motion.
    if (w.brakeForce > 0.0f && w.inContact) {
        float brakeForce = config_.brakeStrength * w.brakeForce;
        Vec3 brakeImpulse = -wheelForward * (brakeForce * dt);
        chassis->applyImpulse(brakeImpulse);
    }

    // Rolling resistance: opposes motion when not braking/driving.
    if (w.inContact && w.driveForce == 0.0f && w.brakeForce == 0.0f) {
        Vec3 vel = chassis->velocity;
        float speed = vel.length();
        if (speed > kEpsilon) {
            Vec3 drag = -vel * (config_.rollingResistance * speed);
            chassis->applyForce(drag);
        }
    }
}

// --------------------------------------------------------------------------
// Wheel RPM
// --------------------------------------------------------------------------
void Vehicle::updateWheelRpm(VehicleWheel& w, const Vec3& chassisVel,
                             const Vec3& wheelForward, float dt) {
    if (w.inContact) {
        // Wheel RPM from the chassis velocity projected onto forward.
        float forwardSpeed = chassisVel.dot(wheelForward);
        w.wheelRpm = (forwardSpeed / w.radius) * (60.0f / (2.0f * 3.14159f));
    } else {
        // In air: RPM decays.
        w.wheelRpm *= (1.0f - dt * 0.5f);
    }
}

// --------------------------------------------------------------------------
// Update
// --------------------------------------------------------------------------
void Vehicle::update(float dt) {
    RigidBody* chassis = world_.body(chassisId_);
    if (!chassis) return;

    Vec3 chassisPos = chassis->position;
    fm::Quat chassisOrient = chassis->orientation;
    Vec3 forward = chassisOrient.rotate(Vec3(0, 0, 1));

    // 1. Cast suspension rays and apply suspension forces.
    for (auto& w : wheels_) {
        applySuspensionForce(w, chassisPos, chassisOrient, dt);
    }

    // 2. Update wheel RPM and apply drive/brake forces.
    // Compute forward speed for RPM calculation.
    float forwardSpeed = chassis->velocity.dot(forward);

    for (auto& w : wheels_) {
        // Steered forward direction.
        Vec3 wheelForward = forward;
        if (w.steerAngle != 0.0f) {
            fm::Quat steer = fm::Quat::fromAxisAngle(Vec3(0, 1, 0),
                                                     w.steerAngle);
            wheelForward = steer.rotate(wheelForward);
        }

        updateWheelRpm(w, chassis->velocity, wheelForward, dt);

        if (w.inContact) {
            applyDriveForce(w, w.contactPoint, wheelForward, dt);
        }
    }

    // 3. Update engine RPM based on average wheel RPM.
    float avgWheelRpm = 0.0f;
    if (!wheels_.empty()) {
        for (const auto& w : wheels_)
            avgWheelRpm += w.wheelRpm;
        avgWheelRpm /= static_cast<float>(wheels_.size());
    }
    engine_.update(dt, avgWheelRpm, transmission_);

    // 4. Sync wheel colliders with the chassis transform.
    if (config_.createWheelColliders) {
        for (auto& w : wheels_) {
            if (!w.hasCollider) continue;
            RigidBody* wheelBody = world_.body(w.bodyId);
            if (!wheelBody) continue;
            Vec3 wheelWorld = chassisPos +
                chassisOrient.rotate(w.localPosition);
            wheelBody->position = wheelWorld;
            // Align wheel collider with steer angle.
            fm::Quat steer = fm::Quat::fromAxisAngle(Vec3(0, 1, 0),
                                                     w.steerAngle);
            wheelBody->orientation = chassisOrient * steer;
        }
    }

    // 5. Integrate the physics world.
    world_.step(dt);
}

} // namespace fm
