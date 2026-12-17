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
// together, split by inverse mass.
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
}

} // namespace phys

// Ball-socket / point joint: keeps one point on A aligned with one on B.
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
// rotational degree of freedom about a local axis. For v1 the rotational
// constraint is applied as a soft angular correction toward alignment.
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

        // Angular: align local axis A with local axis B (soft).
        fm::Vec3 axisAWorld = a->orientation.rotate(localAxisA);
        fm::Vec3 axisBLocal = b->orientation.conjugate().rotate(axisAWorld);
        // Reduce the misalignment by nudging angular velocity.
        fm::Vec3 misalign = axisBLocal - fm::Vec3(0, 1, 0) * axisBLocal.y;
        float mag = misalign.length();
        if (mag > 1e-4f) {
            float k = std::min(mag * 2.0f, 2.0f);
            a->angularVelocity += axisAWorld.cross(misalign.normalized()) * k;
            b->angularVelocity -= axisAWorld.cross(misalign.normalized()) * k;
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
        float corr = (dist / invSum) * 0.8f;
        fm::Vec3 c = n * corr;
        a->position += c * a->invMass;
        b->position -= c * b->invMass;
    }

private:
    fm::Vec3 localAxisA;
};

// Spring-damper: a distance constraint with a target rest length, applying
// forces (not hard correction) so it can compress/extend.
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
        a->applyForce(force);
        b->applyForce(-force);
    }

private:
    float restLength;
    float stiffness;
    float damping;
};

} // namespace fm
