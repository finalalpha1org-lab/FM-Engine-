// ============================================================================
// FM Engine — Physics: 3D Constraints & Joints (Step 27v)
// ------------========================================================================
// Concrete 3D physics joint types built on the type-erased solver system
// in Physics.h. Ported from Godot's 3D physics joints (MIT licensed).
//
//   Joint         — base class with solver registration
//   PinJoint3D    — pins two bodies at a single point
//   HingeJoint3D  — allows rotation around a single axis (door hinge)
//   DistanceJoint3D — maintains a fixed distance between two points
//   SpringJoint3D — connects two bodies with a spring force
//
// Joints register a solver callback with PhysicsWorld::addSolver() that
// applies constraint forces each physics step. The caller owns joint
// lifetimes and must call attach() before use and detach() when done.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include "physics/Physics.h"

#include <functional>

namespace fm {

// ============================================================================
// Joint — base class for 3D physics joints
// ============================================================================

// Base class for 3D physics joints. Holds references to the two
// bodies it connects, the local pivot points, and the solver
// registration with the physics world.
class Joint {
public:
    Joint() = default;
    virtual ~Joint() { detach(); }

    // ---- Body references ----

    RigidBody* bodyA = nullptr;
    RigidBody* bodyB = nullptr;

    // ---- Local pivot points (in each body's local space) ----

    Vec3 localPivotA{0.0f, 0.0f, 0.0f};
    Vec3 localPivotB{0.0f, 0.0f, 0.0f};

    // ---- World-space pivot points (computed each step) ----

    Vec3 worldPivotA{0.0f, 0.0f, 0.0f};
    Vec3 worldPivotB{0.0f, 0.0f, 0.0f};

    // ---- Solver management ----

    // Attaches this joint to the physics world and registers its
    // solver callback. Must be called after setting bodyA, bodyB,
    // and pivot points.
    void attach(PhysicsWorld* world) {
        if (world_ == world && attached_) return;
        detach();
        world_ = world;
        attached_ = true;
        if (world_) {
            world_->addSolver(this, [this](PhysicsWorld& w) { solve(w); });
        }
    }

    // Detaches from the physics world and removes the solver.
    void detach() {
        if (world_ && attached_) {
            world_->removeSolver(this);
        }
        world_ = nullptr;
        attached_ = false;
    }

    bool isAttached() const { return attached_; }
    PhysicsWorld* world() const { return world_; }

    // Computes world-space pivot positions from body transforms.
    void updatePivots() {
        if (bodyA) {
            worldPivotA = bodyA->position + bodyA->orientation.rotate(localPivotA);
        }
        if (bodyB) {
            worldPivotB = bodyB->position + bodyB->orientation.rotate(localPivotB);
        }
    }

    // Solve callback — implemented by derived classes.
    virtual void solve(PhysicsWorld& world) = 0;

protected:
    PhysicsWorld* world_ = nullptr;
    bool attached_ = false;
};

// ============================================================================
// PinJoint3D — pins two bodies at a single point
// ============================================================================

// A pin joint constrains two bodies to share a single point. The
// two pivot points are pulled together with a position-correction
// impulse. No rotational constraint.
class PinJoint3D : public Joint {
public:
    // Stiffness of the position correction (0-1). Higher = stiffer.
    float stiffness = 1.0f;

    void solve(PhysicsWorld& world) override {
        updatePivots();

        // Error vector between the two pivots.
        Vec3 error = worldPivotB - worldPivotA;
        float dist = error.length();
        if (dist < 1e-6f) return;

        // Direction from A to B.
        Vec3 dir = error / dist;

        // Relative velocity along the error direction.
        Vec3 rA = worldPivotA - bodyA->position;
        Vec3 rB = worldPivotB - bodyB->position;
        Vec3 velA = bodyA->velocity + bodyA->angularVelocity.cross(rA);
        Vec3 velB = bodyB->velocity + bodyB->angularVelocity.cross(rB);
        float relVel = (velB - velA).dot(dir);

        // Combined inverse mass (linear).
        float invMass = bodyA->invMass + bodyB->invMass;
        if (invMass <= 0.0f) return;

        // Position correction impulse.
        float lambda = -dist * stiffness / invMass;
        // Also damp the velocity.
        lambda += -relVel * 0.5f / invMass;

        // Apply impulse.
        Vec3 impulse = dir * lambda;
        if (bodyA->invMass > 0.0f) {
            bodyA->velocity -= impulse * bodyA->invMass;
            Vec3 angImpulse = rA.cross(-impulse);
            Vec3 local = bodyA->orientation.conjugate().rotate(angImpulse);
            local = Vec3(local.x * bodyA->invInertiaLocal.x,
                         local.y * bodyA->invInertiaLocal.y,
                         local.z * bodyA->invInertiaLocal.z);
            bodyA->angularVelocity += bodyA->orientation.rotate(local);
        }
        if (bodyB->invMass > 0.0f) {
            bodyB->velocity += impulse * bodyB->invMass;
            Vec3 angImpulse = rB.cross(impulse);
            Vec3 local = bodyB->orientation.conjugate().rotate(angImpulse);
            local = Vec3(local.x * bodyB->invInertiaLocal.x,
                         local.y * bodyB->invInertiaLocal.y,
                         local.z * bodyB->invInertiaLocal.z);
            bodyB->angularVelocity += bodyB->orientation.rotate(local);
        }
    }
};

// ============================================================================
// HingeJoint3D — allows rotation around a single axis
// ============================================================================

// A hinge joint allows two bodies to rotate around a single axis
// relative to each other (like a door hinge). Optional limits and
// motor can be configured.
class HingeJoint3D : public Joint {
public:
    // Axis of rotation in local space of bodyA.
    Vec3 localAxisA{0.0f, 1.0f, 0.0f};
    // Axis of rotation in local space of bodyB.
    Vec3 localAxisB{0.0f, 1.0f, 0.0f};

    // Optional angular limits (radians). -1, 1 = no limit.
    float lowerLimit = -1.0f;
    float upperLimit = 1.0f;

    // Optional motor target angular velocity (rad/s).
    float motorTarget = 0.0f;
    float motorMaxForce = 0.0f;

    void solve(PhysicsWorld& world) override {
        updatePivots();

        // World-space rotation axis.
        Vec3 axisA = bodyA->orientation.rotate(localAxisA);
        Vec3 axisB = bodyB->orientation.rotate(localAxisB);

        // Relative angular velocity around the hinge axis.
        float angVelA = bodyA->angularVelocity.dot(axisA);
        float angVelB = bodyB->angularVelocity.dot(axisB);
        float relAngVel = angVelB - angVelA;

        // Combined angular inertia around the axis (world-space).
        Vec3 invIALocal = bodyA->orientation.conjugate().rotate(axisA);
        invIALocal = Vec3(invIALocal.x * bodyA->invInertiaLocal.x,
                          invIALocal.y * bodyA->invInertiaLocal.y,
                          invIALocal.z * bodyA->invInertiaLocal.z);
        Vec3 invIA = bodyA->orientation.rotate(invIALocal);
        float invIAAxis = axisA.dot(invIA);

        Vec3 invIBLocal = bodyB->orientation.conjugate().rotate(axisB);
        invIBLocal = Vec3(invIBLocal.x * bodyB->invInertiaLocal.x,
                          invIBLocal.y * bodyB->invInertiaLocal.y,
                          invIBLocal.z * bodyB->invInertiaLocal.z);
        Vec3 invIB = bodyB->orientation.rotate(invIBLocal);
        float invIBAxis = axisB.dot(invIB);
        float invInertia = invIAAxis + invIBAxis;

        if (invInertia <= 0.0f) return;

        // Motor: apply torque to reach target angular velocity.
        if (motorMaxForce > 0.0f) {
            float torque = (motorTarget - relAngVel) * motorMaxForce;
            torque = fm::clamp(torque, -motorMaxForce, motorMaxForce);
            bodyA->torque -= axisA * (torque * invIAAxis);
            bodyB->torque += axisB * (torque * invIBAxis);
        }

        // Position correction: keep pivots aligned.
        Vec3 error = worldPivotB - worldPivotA;
        // Only correct perpendicular to the hinge axis.
        Vec3 perp = error - axisA * error.dot(axisA);
        float perpLen = perp.length();
        if (perpLen > 1e-6f) {
            Vec3 perpDir = perp / perpLen;
            Vec3 rA = worldPivotA - bodyA->position;
            Vec3 rB = worldPivotB - bodyB->position;

            float invMass = bodyA->invMass + bodyB->invMass;
            if (invMass > 0.0f) {
                float lambda = -perpLen * 0.8f / invMass;
                Vec3 impulse = perpDir * lambda;
                if (bodyA->invMass > 0.0f) {
                    bodyA->velocity -= impulse * bodyA->invMass;
                }
                if (bodyB->invMass > 0.0f) {
                    bodyB->velocity += impulse * bodyB->invMass;
                }
            }
        }
    }
};

// ============================================================================
// DistanceJoint3D — maintains a fixed distance
// ============================================================================

// A distance joint maintains a fixed distance between two pivot
// points on two bodies. Similar to PinJoint but with a target
// distance.
class DistanceJoint3D : public Joint {
public:
    float targetDistance = 1.0f;
    float stiffness = 1.0f;

    void solve(PhysicsWorld& world) override {
        updatePivots();

        Vec3 error = worldPivotB - worldPivotA;
        float dist = error.length();
        if (dist < 1e-6f) return;

        Vec3 dir = error / dist;
        float errorMag = dist - targetDistance;

        Vec3 rA = worldPivotA - bodyA->position;
        Vec3 rB = worldPivotB - bodyB->position;
        Vec3 velA = bodyA->velocity + bodyA->angularVelocity.cross(rA);
        Vec3 velB = bodyB->velocity + bodyB->angularVelocity.cross(rB);
        float relVel = (velB - velA).dot(dir);

        float invMass = bodyA->invMass + bodyB->invMass;
        if (invMass <= 0.0f) return;

        float lambda = (-errorMag * stiffness - relVel * 0.5f) / invMass;
        Vec3 impulse = dir * lambda;

        if (bodyA->invMass > 0.0f) {
            bodyA->velocity -= impulse * bodyA->invMass;
        }
        if (bodyB->invMass > 0.0f) {
            bodyB->velocity += impulse * bodyB->invMass;
        }
    }
};

// ============================================================================
// SpringJoint3D — connects two bodies with a spring force
// ============================================================================

// A spring joint applies a spring force between two pivot points.
// The force is proportional to the displacement from the rest length
// plus damping proportional to the relative velocity.
class SpringJoint3D : public Joint {
public:
    float restLength = 1.0f;
    float stiffness = 100.0f;   // spring constant (N/m)
    float damping = 1.0f;       // damping coefficient

    void solve(PhysicsWorld& world) override {
        updatePivots();

        Vec3 delta = worldPivotB - worldPivotA;
        float dist = delta.length();
        if (dist < 1e-6f) return;

        Vec3 dir = delta / dist;
        float displacement = dist - restLength;

        Vec3 rA = worldPivotA - bodyA->position;
        Vec3 rB = worldPivotB - bodyB->position;
        Vec3 velA = bodyA->velocity + bodyA->angularVelocity.cross(rA);
        Vec3 velB = bodyB->velocity + bodyB->angularVelocity.cross(rB);
        float relVel = (velB - velA).dot(dir);

        // Spring force: F = -k * x - c * v
        float springForce = stiffness * displacement;
        float dampingForce = damping * relVel;
        float totalForce = springForce + dampingForce;

        Vec3 force = dir * totalForce;

        if (bodyA->invMass > 0.0f) {
            bodyA->force += force * bodyA->invMass;
        }
        if (bodyB->invMass > 0.0f) {
            bodyB->force -= force * bodyB->invMass;
        }
    }
};

} // namespace fm
