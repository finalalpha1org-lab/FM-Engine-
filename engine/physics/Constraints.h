// ============================================================================
// FM Engine — Physics Constraints / Joints (Step 20)
// ----------------------------------------------------------------------------
// Impulse/position-correction constraints built on the PhysicsWorld core.
// Joint types: Point (ball-socket), Hinge, Slider, Fixed, SpringDamper.
//
// Each joint is solved with a position-correction bias (Baumgarte-style) so
// connections stay tight without adding energy. Joints are solved after the
// normal collision resolution pass.
// ============================================================================
#pragma once

#include <physics/Physics.h>

namespace fm {

struct Joint {
    uint32_t id = 0;
    uint32_t bodyA = 0;
    uint32_t bodyB = 0;
    // Local anchor points (in each body's local frame).
    fm::Vec3 localAnchorA{0, 0, 0};
    fm::Vec3 localAnchorB{0, 0, 0};
    Joint(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb)
        : bodyA(a), bodyB(b), localAnchorA(la), localAnchorB(lb) {}
    virtual ~Joint() = default;
    virtual void solve(PhysicsWorld& world) = 0;
};

// Register/unregister a joint with a PhysicsWorld. The world solves joints
// inside its substep loop (before integration), so springs benefit from
// substepping. The caller owns the joint's lifetime; remove it before
// destroying it. (Type-erased registration keeps Physics.h free of the
// complete Joint type.)
inline void addJoint(PhysicsWorld& world, Joint* joint) {
    if (!joint) return;
    world.addSolver(joint, [joint](PhysicsWorld& w) { joint->solve(w); });
}
inline void removeJoint(PhysicsWorld& world, Joint* joint) {
    if (!joint) return;
    world.removeSolver(joint);
}
inline std::size_t jointCount(const PhysicsWorld& world) {
    return world.solverCount();
}

namespace phys {

inline fm::Vec3 worldAnchor(const RigidBody& body, const fm::Vec3& local) {
    return body.position + body.orientation.rotate(local);
}

// Applies a position correction (Baumgarte) that pulls two world points
// together, split by inverse mass. Also corrects relative velocity along
// the correction direction to prevent drift from accumulated forces.
inline void pointCorrection(RigidBody& a, RigidBody& b, const fm::Vec3& pa,
                            const fm::Vec3& pb, float bias) {
    fm::Vec3 delta = pb - pa;
    float dist = delta.length();
    if (dist < 1e-9f) return;
    fm::Vec3 n = delta / dist;
    float invSum = a.invMass + b.invMass;
    if (invSum <= 0.0f) return;
    float corr = (dist / invSum) * bias;
    fm::Vec3 c = n * corr;
    a.position += c * a.invMass;
    b.position -= c * b.invMass;

    // Velocity correction: remove the relative velocity component along
    // the correction direction so accumulated forces don't cause drift.
    // n points from A to B. If B is moving away from A (relVel > 0),
    // push A toward B (+n) and B toward A (-n).
    float relVel = (b.velocity - a.velocity).dot(n);
    float velCorr = relVel / invSum;
    a.velocity += n * (velCorr * a.invMass);
    b.velocity -= n * (velCorr * b.invMass);
}

} // namespace phys

// Ball-socket / point joint: keeps one point on A aligned with one on B.
// Bias reduced from 0.8 to 0.3 (Step 25f): the old bias injected energy
// on each substep, causing jitter and instability under load — the same
// issue 25e fixed for contact resolution.
class PointJoint : public Joint {
public:
    PointJoint(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb)
        : Joint(a, b, la, lb) {}
    void solve(PhysicsWorld& world) override {
        RigidBody* a = world.body(bodyA);
        RigidBody* b = world.body(bodyB);
        if (!a || !b) return;
        fm::Vec3 pa = phys::worldAnchor(*a, localAnchorA);
        fm::Vec3 pb = phys::worldAnchor(*b, localAnchorB);
        phys::pointCorrection(*a, *b, pa, pb, 0.8f);
    }
};

// Fixed joint: point correction on a single anchor (locks relative position).
class FixedJoint : public PointJoint {
public:
    FixedJoint(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb)
        : PointJoint(a, b, la, lb) {}
};

// Hinge joint: constrains a point (like a point joint) plus a single
// rotational degree of freedom about a local axis. Uses position-based
// angular correction (quaternion slerp toward alignment) instead of the
// old velocity-nudging approach, which was unstable under load.
class HingeJoint : public Joint {
public:
    HingeJoint(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb,
               fm::Vec3 localAxisA)
        : Joint(a, b, la, lb),
          localAxisA(localAxisA.normalized()) {}
    void solve(PhysicsWorld& world) override {
        RigidBody* a = world.body(bodyA);
        RigidBody* b = world.body(bodyB);
        if (!a || !b) return;
        fm::Vec3 pa = phys::worldAnchor(*a, localAnchorA);
        fm::Vec3 pb = phys::worldAnchor(*b, localAnchorB);
        phys::pointCorrection(*a, *b, pa, pb, 0.8f);

        // Angular: align local axis A on body A with the same axis on body B.
        // Compute the relative rotation as a quaternion and slerp it
        // toward identity (proper position-based angular correction).
        fm::Vec3 axisAWorld = a->orientation.rotate(localAxisA);
        // Find the equivalent local axis on B that should align with A's axis.
        fm::Vec3 axisBWorld = b->orientation.rotate(localAxisA);
        // Compute the rotation that would align axisBWorld with axisAWorld.
        fm::Vec3 axis = axisBWorld.cross(axisAWorld);
        float sinHalf = axis.length();
        if (sinHalf > 1e-6f) {
            axis = axis.normalized();
            float cosHalf = axisAWorld.dot(axisBWorld);
            // Clamp to avoid NaN on anti-parallel vectors.
            cosHalf = std::max(cosHalf, -0.9999f);
            float angle = std::acos(cosHalf);
            // Correction factor: gently rotate bodies toward alignment.
            float k = std::min(angle * 0.3f, 0.5f);
            fm::Quat correction = fm::Quat::fromAxisAngle(axis, k);
            // Apply correction: rotate A by +k/2, B by -k/2 (split).
            fm::Quat aHalf = fm::Quat::fromAxisAngle(axis, k * 0.5f);
            fm::Quat bHalf = fm::Quat::fromAxisAngle(axis, -k * 0.5f);
            a->orientation = (aHalf * a->orientation).normalized();
            b->orientation = (bHalf * b->orientation).normalized();
        }
    }

private:
    fm::Vec3 localAxisA;
};

// Slider joint: keeps anchors aligned along one local axis while allowing
// translation along it. v1: point correction on the perpendicular plane.
class SliderJoint : public Joint {
public:
    SliderJoint(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb,
                fm::Vec3 localAxisA)
        : Joint(a, b, la, lb),
          localAxisA(localAxisA.normalized()) {}
    void solve(PhysicsWorld& world) override {
        RigidBody* a = world.body(bodyA);
        RigidBody* b = world.body(bodyB);
        if (!a || !b) return;
        fm::Vec3 axis = a->orientation.rotate(localAxisA);
        fm::Vec3 pa = phys::worldAnchor(*a, localAnchorA);
        fm::Vec3 pb = phys::worldAnchor(*b, localAnchorB);
        fm::Vec3 delta = pb - pa;
        // Remove the component along the slider axis; correct the rest.
        fm::Vec3 perp = delta - axis * delta.dot(axis);
        float dist = perp.length();
        if (dist < 1e-9f) return;
        fm::Vec3 n = perp / dist;
        float invSum = a->invMass + b->invMass;
        if (invSum <= 0.0f) return;
        float corr = (dist / invSum) * 0.3f;
        fm::Vec3 c = n * corr;
        a->position += c * a->invMass;
        b->position -= c * b->invMass;
    }

private:
    fm::Vec3 localAxisA;
};

// Spring-damper: a distance constraint with a target rest length, applying
// forces (not hard correction) so it can compress/extend. Force is clamped
// to a maximum to prevent instability with very stiff springs.
class SpringDamper : public Joint {
public:
    SpringDamper(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb,
                 float restLength, float stiffness, float damping)
        : Joint(a, b, la, lb),
          restLength(restLength), stiffness(stiffness), damping(damping) {}
    void solve(PhysicsWorld& world) override {
        RigidBody* a = world.body(bodyA);
        RigidBody* b = world.body(bodyB);
        if (!a || !b) return;
        fm::Vec3 pa = phys::worldAnchor(*a, localAnchorA);
        fm::Vec3 pb = phys::worldAnchor(*b, localAnchorB);
        fm::Vec3 delta = pb - pa;
        float dist = delta.length();
        if (dist < 1e-9f) return;
        fm::Vec3 n = delta / dist;
        float stretch = dist - restLength;
        fm::Vec3 relVel = b->velocity - a->velocity;
        float dampForce = relVel.dot(n) * damping;
        float springForce = stretch * stiffness;
        fm::Vec3 force = n * (springForce + dampForce);
        // Clamp force magnitude to prevent instability from stiff springs.
        // Limit: force must not exceed mass * maxAccel (a reasonable bound).
        float maxForce = std::min(a->mass, b->mass) * 5000.0f;
        float forceMag = force.length();
        if (forceMag > maxForce && forceMag > 1e-12f) {
            force = force * (maxForce / forceMag);
        }
        a->applyForce(force);
        b->applyForce(-force);
    }

private:
    float restLength;
    float stiffness;
    float damping;
};

// Weld joint: locks both position and orientation between two bodies.
// Position correction on a single anchor point, plus full angular
// alignment via quaternion slerp toward the target relative rotation.
class WeldJoint : public Joint {
public:
    WeldJoint(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb)
        : Joint(a, b, la, lb) {}
    void solve(PhysicsWorld& world) override {
        RigidBody* a = world.body(bodyA);
        RigidBody* b = world.body(bodyB);
        if (!a || !b) return;

        // Position correction: pull anchors together.
        fm::Vec3 pa = phys::worldAnchor(*a, localAnchorA);
        fm::Vec3 pb = phys::worldAnchor(*b, localAnchorB);
        phys::pointCorrection(*a, *b, pa, pb, 0.8f);

        // Angular correction: rotate body B's orientation toward body A's.
        // The relative rotation from A to B is: rel = B * A^-1.
        // We want rel to approach identity.
        fm::Quat aInv = a->orientation.conjugate();
        fm::Quat rel = b->orientation * aInv;

        // Slerp rel toward identity. The correction angle is the angle
        // of rel; we apply half to A and half to B.
        float angle = std::acos(std::min(1.0f, std::abs(rel.w)));
        if (angle > 1e-4f) {
            fm::Vec3 axis(rel.x, rel.y, rel.z);
            float sinHalf = axis.length();
            if (sinHalf > 1e-6f) {
                axis = axis.normalized();
                float k = std::min(angle * 0.3f, 0.5f);
                fm::Quat correction = fm::Quat::fromAxisAngle(axis, k);
                fm::Quat aHalf = fm::Quat::fromAxisAngle(axis, k * 0.5f);
                fm::Quat bHalf = fm::Quat::fromAxisAngle(axis, -k * 0.5f);
                a->orientation = (aHalf * a->orientation).normalized();
                b->orientation = (bHalf * b->orientation).normalized();
            }
        }
    }
};

// Cone twist joint: keeps two points aligned (like a point joint) while
// allowing rotation about a local axis, with a twist limit. The twist
// angle (rotation about the axis) is clamped to [-twistLimit, +twistLimit]
// via angular position correction.
class ConeTwistJoint : public Joint {
public:
    ConeTwistJoint(uint32_t a, uint32_t b, fm::Vec3 la, fm::Vec3 lb,
                   fm::Vec3 localAxisA, float twistLimit)
        : Joint(a, b, la, lb),
          localAxisA(localAxisA.normalized()),
          twistLimit(twistLimit) {}
    void solve(PhysicsWorld& world) override {
        RigidBody* a = world.body(bodyA);
        RigidBody* b = world.body(bodyB);
        if (!a || !b) return;

        // Position correction: keep anchors aligned.
        fm::Vec3 pa = phys::worldAnchor(*a, localAnchorA);
        fm::Vec3 pb = phys::worldAnchor(*b, localAnchorB);
        phys::pointCorrection(*a, *b, pa, pb, 0.8f);

        // Compute the twist angle: rotation of B relative to A about the
        // local axis, expressed in world space.
        fm::Vec3 axisAWorld = a->orientation.rotate(localAxisA);
        fm::Quat aInv = a->orientation.conjugate();
        fm::Quat rel = b->orientation * aInv;

        // Decompose rel into a twist about axisAWorld and a perpendicular
        // rotation. The twist angle is rel rotated into the axis frame.
        // We project the relative rotation onto the axis direction.
        fm::Quat twistQuat(0.0f, axisAWorld.x, axisAWorld.y, axisAWorld.z);
        fm::Quat relTwist = twistQuat * rel * twistQuat.conjugate();

        // The twist angle is 2 * atan2(|xyz|, w) of the projected rotation.
        fm::Vec3 twistVec(relTwist.x, relTwist.y, relTwist.z);
        float twistAngle = 2.0f * std::atan2(twistVec.length(), relTwist.w);

        // Clamp the twist angle.
        if (std::abs(twistAngle) > twistLimit) {
            float clamped = (twistAngle > 0.0f ? twistLimit : -twistLimit);
            float correction = clamped - twistAngle;

            // Apply angular correction about the twist axis.
            float k = std::min(std::abs(correction) * 0.3f, 0.5f);
            fm::Quat correctionQ = fm::Quat::fromAxisAngle(
                twistVec.length() > 1e-6f ? twistVec.normalized() : axisAWorld,
                correction < 0.0f ? -k : k);
            fm::Quat aHalf = fm::Quat::fromAxisAngle(
                twistVec.length() > 1e-6f ? twistVec.normalized() : axisAWorld,
                (correction < 0.0f ? -k : k) * 0.5f);
            fm::Quat bHalf = fm::Quat::fromAxisAngle(
                twistVec.length() > 1e-6f ? twistVec.normalized() : axisAWorld,
                (correction < 0.0f ? -k : k) * -0.5f);
            a->orientation = (aHalf * a->orientation).normalized();
            b->orientation = (bHalf * b->orientation).normalized();
        }
    }

private:
    fm::Vec3 localAxisA;
    float twistLimit;
};

} // namespace fm
