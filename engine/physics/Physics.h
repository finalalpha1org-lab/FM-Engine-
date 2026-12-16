// ============================================================================
// FM Engine — Physics (Step 19)
// ----------------------------------------------------------------------------
// A from-scratch, real-time rigid-body physics engine:
//
//   * Collider shapes: Sphere, Box (AABB), Capsule (vertical, local Y axis)
//   * RigidBody: position, velocity, force accumulation, mass / invMass,
//     static bodies, restitution + Coulomb friction
//   * Broadphase: uniform spatial grid over world-space AABBs
//   * Narrowphase: sphere-sphere, sphere-box, box-box, capsule-sphere,
//     capsule-capsule, capsule-box (segment vs expanded AABB slab test)
//   * Resolution: impulse-based with positional correction (Baumgarte-style
//     bias + slop), semi-implicit Euler integration, fixed-timestep support
//
// v1 scope: linear motion only (no torque / angular velocity yet) — the
// collision and integration core is complete and designed so rotation can
// be layered on later without changing the API.
// ============================================================================
#pragma once

#include <core/Math.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace fm {

// ============================================================================
// Collider
// ============================================================================
struct Collider {
    enum class Type { Sphere, Box, Capsule };

    Type type = Type::Sphere;

    // Sphere / Capsule radius
    float radius = 0.5f;
    // Box half-extents (AABB centered at the body origin)
    fm::Vec3 halfExtents{0.5f, 0.5f, 0.5f};
    // Capsule half-height along local Y (total length = 2 * halfHeight)
    float halfHeight = 1.0f;

    // World-space AABB, refreshed by PhysicsWorld::step().
    fm::Vec3 aabbMin{0.0f, 0.0f, 0.0f};
    fm::Vec3 aabbMax{0.0f, 0.0f, 0.0f};

    // Recompute the world AABB from a world position.
    void computeAABB(const fm::Vec3& worldPos) {
        switch (type) {
            case Type::Sphere:
                aabbMin = worldPos - fm::Vec3(radius, radius, radius);
                aabbMax = worldPos + fm::Vec3(radius, radius, radius);
                break;
            case Type::Box:
                aabbMin = worldPos - halfExtents;
                aabbMax = worldPos + halfExtents;
                break;
            case Type::Capsule: {
                float rx = radius, rz = radius;
                float ry = halfHeight + radius;
                aabbMin = worldPos - fm::Vec3(rx, ry, rz);
                aabbMax = worldPos + fm::Vec3(rx, ry, rz);
                break;
            }
        }
    }

    // Cheap AABB overlap test against another collider (uses stored AABBs,
    // which must already be up to date).
    bool aabbOverlaps(const Collider& other) const {
        return aabbMin.x <= other.aabbMax.x && aabbMax.x >= other.aabbMin.x &&
               aabbMin.y <= other.aabbMax.y && aabbMax.y >= other.aabbMin.y &&
               aabbMin.z <= other.aabbMax.z && aabbMax.z >= other.aabbMin.z;
    }
};

// ============================================================================
// RigidBody
// ============================================================================
struct RigidBody {
    uint32_t id = 0;

    fm::Vec3 position{0.0f, 0.0f, 0.0f};
    fm::Vec3 velocity{0.0f, 0.0f, 0.0f};

    // Accumulated external force, cleared at the end of each step.
    fm::Vec3 force{0.0f, 0.0f, 0.0f};

    float mass = 1.0f;
    float invMass = 1.0f; // 0 for static bodies
    bool isStatic = false;

    Collider collider;

    // Material-ish contact properties.
    float restitution = 0.3f; // bounce (0..1)
    float friction = 0.5f;    // Coulomb friction coefficient

    void setMass(float m) {
        mass = m > 0.0f ? m : 1.0f;
        invMass = 1.0f / mass;
    }

    void setStatic(bool s) {
        isStatic = s;
        invMass = s ? 0.0f : 1.0f / mass;
    }

    void applyForce(const fm::Vec3& f) { force = force + f; }
    void applyImpulse(const fm::Vec3& impulse) {
        if (invMass > 0.0f) velocity = velocity + impulse * invMass;
    }
    void clearForces() { force = fm::Vec3(0.0f, 0.0f, 0.0f); }
};

// ============================================================================
// Collision detection (narrowphase)
// ============================================================================
struct Contact {
    fm::Vec3 normal;  // unit vector, points from body A to body B
    float depth = 0.0f; // penetration depth (> 0 when colliding)
    fm::Vec3 point{0.0f, 0.0f, 0.0f}; // approximate contact point
};

namespace phys {

inline bool sphereSphere(const fm::Vec3& p1, float r1, const fm::Vec3& p2,
                         float r2, Contact& out) {
    fm::Vec3 d = p2 - p1;
    float distSq = d.dot(d);
    float r = r1 + r2;
    if (distSq >= r * r) return false;
    float dist = distSq > 1e-12f ? std::sqrt(distSq) : 0.0f;
    out.normal = dist > 1e-12f ? d / dist : fm::Vec3(0.0f, 1.0f, 0.0f);
    out.depth = r - dist;
    out.point = p1 + out.normal * r1;
    return true;
}

inline fm::Vec3 closestPointOnBox(const fm::Vec3& p, const fm::Vec3& min,
                                  const fm::Vec3& max) {
    return fm::Vec3(std::clamp(p.x, min.x, max.x),
                    std::clamp(p.y, min.y, max.y),
                    std::clamp(p.z, min.z, max.z));
}

inline bool sphereBox(const fm::Vec3& center, float radius,
                      const fm::Vec3& boxMin, const fm::Vec3& boxMax,
                      Contact& out) {
    fm::Vec3 closest = closestPointOnBox(center, boxMin, boxMax);
    fm::Vec3 d = center - closest;
    float distSq = d.dot(d);

    if (distSq > 1e-12f) {
        float dist = std::sqrt(distSq);
        if (dist >= radius) return false;
        out.normal = d / dist;
        out.depth = radius - dist;
        out.point = closest;
        return true;
    }

    // Sphere center is inside the box: push out along the shallowest axis.
    // Resolution moves body A by -normal, so the normal points AWAY from
    // the face we push through: toward min-x face -> normal +x, etc.
    fm::Vec3 penMin = center - boxMin; // distance to the min faces
    fm::Vec3 penMax = boxMax - center; // distance to the max faces
    fm::Vec3 axis = fm::Vec3(1.0f, 0.0f, 0.0f);
    float minPen = penMin.x;
    if (penMax.x < minPen) {
        minPen = penMax.x;
        axis = fm::Vec3(-1.0f, 0.0f, 0.0f);
    }
    if (penMin.y < minPen) {
        minPen = penMin.y;
        axis = fm::Vec3(0.0f, 1.0f, 0.0f);
    }
    if (penMax.y < minPen) {
        minPen = penMax.y;
        axis = fm::Vec3(0.0f, -1.0f, 0.0f);
    }
    if (penMin.z < minPen) {
        minPen = penMin.z;
        axis = fm::Vec3(0.0f, 0.0f, 1.0f);
    }
    if (penMax.z < minPen) {
        minPen = penMax.z;
        axis = fm::Vec3(0.0f, 0.0f, -1.0f);
    }
    out.normal = axis;
    out.depth = minPen + radius;
    out.point = center;
    return true;
}

inline bool boxBox(const fm::Vec3& aMin, const fm::Vec3& aMax,
                   const fm::Vec3& bMin, const fm::Vec3& bMax, Contact& out) {
    float overlapX = std::min(aMax.x, bMax.x) - std::max(aMin.x, bMin.x);
    float overlapY = std::min(aMax.y, bMax.y) - std::max(aMin.y, bMin.y);
    float overlapZ = std::min(aMax.z, bMax.z) - std::max(aMin.z, bMin.z);
    if (overlapX <= 0.0f || overlapY <= 0.0f || overlapZ <= 0.0f) return false;

    // Axis of minimum penetration; normal points from A to B along it.
    fm::Vec3 mid((aMin.x + aMax.x + bMin.x + bMax.x) * 0.25f,
                 (aMin.y + aMax.y + bMin.y + bMax.y) * 0.25f,
                 (aMin.z + aMax.z + bMin.z + bMax.z) * 0.25f);
    if (overlapX <= overlapY && overlapX <= overlapZ) {
        out.normal = (bMin.x + bMax.x) * 0.5f >= (aMin.x + aMax.x) * 0.5f
                         ? fm::Vec3(1.0f, 0.0f, 0.0f)
                         : fm::Vec3(-1.0f, 0.0f, 0.0f);
        out.depth = overlapX;
    } else if (overlapY <= overlapZ) {
        out.normal = (bMin.y + bMax.y) * 0.5f >= (aMin.y + aMax.y) * 0.5f
                         ? fm::Vec3(0.0f, 1.0f, 0.0f)
                         : fm::Vec3(0.0f, -1.0f, 0.0f);
        out.depth = overlapY;
    } else {
        out.normal = (bMin.z + bMax.z) * 0.5f >= (aMin.z + aMax.z) * 0.5f
                         ? fm::Vec3(0.0f, 0.0f, 1.0f)
                         : fm::Vec3(0.0f, 0.0f, -1.0f);
        out.depth = overlapZ;
    }
    out.point = mid;
    return true;
}

// Closest point on segment [p0,p1] to point q, plus squared distance.
inline fm::Vec3 closestPointOnSegment(const fm::Vec3& p0, const fm::Vec3& p1,
                                      const fm::Vec3& q, float& distSqOut) {
    fm::Vec3 d = p1 - p0;
    float lenSq = d.dot(d);
    if (lenSq <= 1e-12f) {
        distSqOut = (q - p0).dot(q - p0);
        return p0;
    }
    float t = std::clamp((q - p0).dot(d) / lenSq, 0.0f, 1.0f);
    fm::Vec3 closest = p0 + d * t;
    distSqOut = (q - closest).dot(q - closest);
    return closest;
}

inline fm::Vec3 capsuleEndpoint(const fm::Vec3& center, float halfHeight,
                                bool top) {
    return center + fm::Vec3(0.0f, halfHeight, 0.0f) * (top ? 1.0f : -1.0f);
}

inline bool capsuleSphere(const fm::Vec3& capCenter, float capRadius,
                          float capHalfHeight, const fm::Vec3& sphereCenter,
                          float sphereRadius, Contact& out) {
    fm::Vec3 p0 = capsuleEndpoint(capCenter, capHalfHeight, true);
    fm::Vec3 p1 = capsuleEndpoint(capCenter, capHalfHeight, false);
    float distSq = 0.0f;
    fm::Vec3 closest = closestPointOnSegment(p0, p1, sphereCenter, distSq);
    float r = capRadius + sphereRadius;
    if (distSq >= r * r) return false;
    fm::Vec3 d = sphereCenter - closest;
    float dist = distSq > 1e-12f ? std::sqrt(distSq) : 0.0f;
    out.normal = dist > 1e-12f ? d / dist : fm::Vec3(0.0f, 1.0f, 0.0f);
    out.depth = r - dist;
    out.point = closest;
    return true;
}

inline bool capsuleCapsule(const fm::Vec3& c1, float r1, float h1,
                           const fm::Vec3& c2, float r2, float h2,
                           Contact& out) {
    fm::Vec3 p0 = capsuleEndpoint(c1, h1, true);
    fm::Vec3 p1 = capsuleEndpoint(c1, h1, false);
    fm::Vec3 q0 = capsuleEndpoint(c2, h2, true);
    fm::Vec3 q1 = capsuleEndpoint(c2, h2, false);

    // Closest points between two segments: test each endpoint of one
    // segment against the other segment (standard v1 approach).
    float best = 1e30f;
    fm::Vec3 bestA = p0, bestB = q0;

    bool bestFromB = false; // true when the winning point lies on capsule B
    auto consider = [&](const fm::Vec3& a, const fm::Vec3& segA,
                        const fm::Vec3& segB, bool fromB) {
        float distSq = 0.0f;
        fm::Vec3 closest = closestPointOnSegment(segA, segB, a, distSq);
        if (distSq < best) {
            best = distSq;
            bestA = a;
            bestB = closest;
            bestFromB = fromB;
        }
    };
    consider(p0, q0, q1, false);
    consider(p1, q0, q1, false);
    consider(q0, p0, p1, true);
    consider(q1, p0, p1, true);

    float r = r1 + r2;
    if (best >= r * r) return false;
    fm::Vec3 d = bestB - bestA; // points from the sampled point to its match
    if (bestFromB) d = -d;     // ensure A -> B
    float dist = best > 1e-12f ? std::sqrt(best) : 0.0f;
    out.normal = dist > 1e-12f ? d / dist : fm::Vec3(0.0f, 1.0f, 0.0f);
    out.depth = r - dist;
    out.point = (bestA + bestB) * 0.5f;
    return true;
}

// Capsule (vertical segment) vs AABB via closest points. The closest point
// on the box to the segment is found per-axis by clamping the segment's
// interval against each box slab; this handles both outside approach and
// the segment passing through the box (distance ~ 0).
inline bool capsuleBox(const fm::Vec3& capCenter, float capRadius,
                       float capHalfHeight, const fm::Vec3& boxMin,
                       const fm::Vec3& boxMax, Contact& out) {
    fm::Vec3 p0 = capsuleEndpoint(capCenter, capHalfHeight, true);
    fm::Vec3 p1 = capsuleEndpoint(capCenter, capHalfHeight, false);

    // Closest point on the box to the segment, computed per axis by
    // clamping the segment's interval against each box slab.
    fm::Vec3 boxPoint;
    {
        float cx, cy, cz;
        auto slabClosest = [](float s0, float s1, float lo, float hi) {
            if (s0 > s1) std::swap(s0, s1);
            if (s1 < lo) return lo;
            if (s0 > hi) return hi;
            return std::clamp((s0 + s1) * 0.5f, lo, hi);
        };
        cx = slabClosest(p0.x, p1.x, boxMin.x, boxMax.x);
        cy = slabClosest(p0.y, p1.y, boxMin.y, boxMax.y);
        cz = slabClosest(p0.z, p1.z, boxMin.z, boxMax.z);
        boxPoint = fm::Vec3(cx, cy, cz);
    }

    float distSq = 0.0f;
    fm::Vec3 segPoint = closestPointOnSegment(p0, p1, boxPoint, distSq);

    if (distSq >= capRadius * capRadius) return false;

    fm::Vec3 d = boxPoint - segPoint; // from capsule segment toward the box
    float dist = distSq > 1e-12f ? std::sqrt(distSq) : 0.0f;
    if (dist > 1e-12f) {
        out.normal = d / dist; // A(capsule) -> B(box)
        out.depth = capRadius - dist;
        out.point = segPoint;
    } else {
        // Segment is inside the box: push out along the shallowest face.
        fm::Vec3 penMin = segPoint - boxMin;
        fm::Vec3 penMax = boxMax - segPoint;
        fm::Vec3 axis = fm::Vec3(1.0f, 0.0f, 0.0f);
        float minPen = penMin.x;
        if (penMax.x < minPen) {
            minPen = penMax.x;
            axis = fm::Vec3(-1.0f, 0.0f, 0.0f);
        }
        if (penMin.y < minPen) {
            minPen = penMin.y;
            axis = fm::Vec3(0.0f, 1.0f, 0.0f);
        }
        if (penMax.y < minPen) {
            minPen = penMax.y;
            axis = fm::Vec3(0.0f, -1.0f, 0.0f);
        }
        if (penMin.z < minPen) {
            minPen = penMin.z;
            axis = fm::Vec3(0.0f, 0.0f, 1.0f);
        }
        if (penMax.z < minPen) {
            minPen = penMax.z;
            axis = fm::Vec3(0.0f, 0.0f, -1.0f);
        }
        out.normal = axis; // A(capsule) -> B(box): push capsule out
        out.depth = minPen + capRadius;
        out.point = segPoint;
    }
    return true;
}

// Dispatch narrowphase between two bodies. Returns true and fills `out` when
// the colliders intersect.
inline bool detect(const RigidBody& a, const RigidBody& b, Contact& out) {
    using T = Collider::Type;
    const Collider& ca = a.collider;
    const Collider& cb = b.collider;

    if (ca.type == T::Sphere && cb.type == T::Sphere) {
        return sphereSphere(a.position, ca.radius, b.position, cb.radius, out);
    }
    if (ca.type == T::Sphere && cb.type == T::Box) {
        // sphereBox returns box->sphere; flip to get A(sphere)->B(box).
        if (sphereBox(a.position, ca.radius, cb.aabbMin, cb.aabbMax, out)) {
            out.normal = -out.normal;
            return true;
        }
        return false;
    }
    if (ca.type == T::Box && cb.type == T::Sphere) {
        // sphereBox returns box(A)->sphere(B): already A->B.
        return sphereBox(b.position, cb.radius, ca.aabbMin, ca.aabbMax, out);
    }
    if (ca.type == T::Box && cb.type == T::Box) {
        return boxBox(ca.aabbMin, ca.aabbMax, cb.aabbMin, cb.aabbMax, out);
    }
    if (ca.type == T::Sphere && cb.type == T::Capsule) {
        if (capsuleSphere(b.position, cb.radius, cb.halfHeight, a.position,
                          ca.radius, out)) {
            out.normal = -out.normal;
            return true;
        }
        return false;
    }
    if (ca.type == T::Capsule && cb.type == T::Sphere) {
        return capsuleSphere(a.position, ca.radius, ca.halfHeight, b.position,
                             cb.radius, out);
    }
    if (ca.type == T::Capsule && cb.type == T::Capsule) {
        return capsuleCapsule(a.position, ca.radius, ca.halfHeight,
                              b.position, cb.radius, cb.halfHeight, out);
    }
    if (ca.type == T::Capsule && cb.type == T::Box) {
        return capsuleBox(a.position, ca.radius, ca.halfHeight, cb.aabbMin,
                          cb.aabbMax, out);
    }
    if (ca.type == T::Box && cb.type == T::Capsule) {
        if (capsuleBox(b.position, cb.radius, cb.halfHeight, ca.aabbMin,
                       ca.aabbMax, out)) {
            out.normal = -out.normal;
            return true;
        }
        return false;
    }
    return false;
}

// ============================================================================
// Impulse-based contact resolution
// ============================================================================
inline void resolveContact(RigidBody& a, RigidBody& b, const Contact& c) {
    float invSum = a.invMass + b.invMass;
    if (invSum == 0.0f) return;

    // Normal impulse (restitution = min of both bodies).
    fm::Vec3 rv = b.velocity - a.velocity;
    float vn = rv.dot(c.normal);
    if (vn > 0.0f) return; // already separating

    float e = std::min(a.restitution, b.restitution);
    float jn = -(1.0f + e) * vn / invSum;
    fm::Vec3 impulse = c.normal * jn;
    a.velocity -= impulse * a.invMass;
    b.velocity += impulse * b.invMass;

    // Tangential friction impulse (Coulomb clamp).
    fm::Vec3 tangent = rv - c.normal * vn;
    float tangentLen = tangent.length();
    if (tangentLen > 1e-6f) {
        fm::Vec3 t = tangent / tangentLen;
        float jt = -rv.dot(t) / invSum;
        float maxFriction = std::min(a.friction, b.friction) * jn;
        jt = std::clamp(jt, -maxFriction, maxFriction);
        fm::Vec3 frictionImpulse = t * jt;
        a.velocity -= frictionImpulse * a.invMass;
        b.velocity += frictionImpulse * b.invMass;
    }

    // Positional correction (split by inverse mass, biased with slop).
    const float slop = 0.01f;
    const float bias = 0.8f;
    float corr = (std::max(c.depth - slop, 0.0f) / invSum) * bias;
    fm::Vec3 posCorr = c.normal * corr;
    a.position -= posCorr * a.invMass;
    b.position += posCorr * b.invMass;
}

} // namespace phys

// ============================================================================
// PhysicsWorld
// ============================================================================
class PhysicsWorld {
public:
    explicit PhysicsWorld(fm::Vec3 gravity = fm::Vec3(0.0f, -9.81f, 0.0f))
        : gravity_(gravity) {}

    void setGravity(fm::Vec3 g) { gravity_ = g; }
    fm::Vec3 gravity() const { return gravity_; }

    // Create a body; static bodies have infinite mass (invMass = 0).
    uint32_t createBody(const Collider& collider, const fm::Vec3& position,
                        float mass = 1.0f, bool isStatic = false) {
        RigidBody body;
        body.id = nextId_++;
        body.collider = collider;
        body.position = position;
        body.setMass(mass);
        body.setStatic(isStatic);
        bodies_.push_back(body);
        return body.id;
    }

    void removeBody(uint32_t id) {
        auto it = std::find_if(bodies_.begin(), bodies_.end(),
                               [id](const RigidBody& b) { return b.id == id; });
        if (it != bodies_.end()) bodies_.erase(it);
    }

    RigidBody* body(uint32_t id) {
        for (auto& b : bodies_) {
            if (b.id == id) return &b;
        }
        return nullptr;
    }
    const RigidBody* body(uint32_t id) const {
        for (const auto& b : bodies_) {
            if (b.id == id) return &b;
        }
        return nullptr;
    }

    size_t bodyCount() const { return bodies_.size(); }

    // One simulation step: integrate, broadphase, narrowphase, resolve.
    void step(float dt) {
        // 1. Accumulate gravity and integrate (semi-implicit Euler).
        for (auto& b : bodies_) {
            if (b.invMass > 0.0f) {
                b.force += gravity_ * b.mass;
                b.velocity += b.force * b.invMass * dt;
                b.position += b.velocity * dt;
            }
            b.collider.computeAABB(b.position);
        }

        // 2. Broadphase: uniform grid over world AABBs.
        auto pairs = broadphase(bodies_);

        // 3. Narrowphase + resolution (two passes for stability).
        for (int pass = 0; pass < 2; ++pass) {
            for (const auto& [ia, ib] : pairs) {
                RigidBody& a = bodies_[ia];
                RigidBody& b = bodies_[ib];
                if (!a.collider.aabbOverlaps(b.collider)) continue;
                Contact contact;
                if (phys::detect(a, b, contact)) {
                    phys::resolveContact(a, b, contact);
                    a.collider.computeAABB(a.position);
                    b.collider.computeAABB(b.position);
                }
            }
        }

        // 4. Clear accumulated forces.
        for (auto& b : bodies_) b.clearForces();
    }

    // Fixed-timestep driver with accumulator (clamps steps per frame).
    void update(float deltaSeconds, float fixedDt = 1.0f / 60.0f,
                int maxSteps = 5) {
        accumulator_ += deltaSeconds;
        int steps = 0;
        while (accumulator_ >= fixedDt && steps < maxSteps) {
            step(fixedDt);
            accumulator_ -= fixedDt;
            ++steps;
        }
        if (steps == maxSteps) accumulator_ = 0.0f; // drop backlog
    }

private:
    // Uniform spatial grid broadphase: returns unique candidate pairs.
    static std::vector<std::pair<int, int>> broadphase(
        const std::vector<RigidBody>& bodies) {
        std::vector<std::pair<int, int>> pairs;
        if (bodies.size() < 2) return pairs;

        // World bounds from all AABBs.
        fm::Vec3 worldMin = bodies[0].collider.aabbMin;
        fm::Vec3 worldMax = bodies[0].collider.aabbMax;
        for (size_t i = 1; i < bodies.size(); ++i) {
            worldMin = fm::Vec3(std::min(worldMin.x, bodies[i].collider.aabbMin.x),
                                std::min(worldMin.y, bodies[i].collider.aabbMin.y),
                                std::min(worldMin.z, bodies[i].collider.aabbMin.z));
            worldMax = fm::Vec3(std::max(worldMax.x, bodies[i].collider.aabbMax.x),
                                std::max(worldMax.y, bodies[i].collider.aabbMax.y),
                                std::max(worldMax.z, bodies[i].collider.aabbMax.z));
        }

        fm::Vec3 extents = worldMax - worldMin;
        float maxExtent = std::max({extents.x, extents.y, extents.z});
        maxExtent = std::max(maxExtent, 1e-3f);
        float cellSize = std::max(maxExtent / 8.0f, 1.0f);

        int ix = static_cast<int>(extents.x / cellSize) + 2;
        int iy = static_cast<int>(extents.y / cellSize) + 2;
        int iz = static_cast<int>(extents.z / cellSize) + 2;
        size_t cellCount = static_cast<size_t>(ix) * iy * iz;
        std::vector<std::vector<int>> grid(cellCount);

        auto cellIndex = [&](int x, int y, int z) {
            return ((static_cast<size_t>(x) * iy) + y) * iz + z;
        };
        auto addCell = [&](int x, int y, int z, int bodyIdx) {
            if (x < 0 || y < 0 || z < 0 || x >= ix || y >= iy || z >= iz)
                return;
            grid[cellIndex(x, y, z)].push_back(static_cast<int>(bodyIdx));
        };

        for (size_t i = 0; i < bodies.size(); ++i) {
            const auto& c = bodies[i].collider;
            int x0 = static_cast<int>((c.aabbMin.x - worldMin.x) / cellSize);
            int x1 = static_cast<int>((c.aabbMax.x - worldMin.x) / cellSize);
            int y0 = static_cast<int>((c.aabbMin.y - worldMin.y) / cellSize);
            int y1 = static_cast<int>((c.aabbMax.y - worldMin.y) / cellSize);
            int z0 = static_cast<int>((c.aabbMin.z - worldMin.z) / cellSize);
            int z1 = static_cast<int>((c.aabbMax.z - worldMin.z) / cellSize);
            for (int x = x0; x <= x1; ++x)
                for (int y = y0; y <= y1; ++y)
                    for (int z = z0; z <= z1; ++z)
                        addCell(x, y, z, static_cast<int>(i));
        }

        // Collect pairs sharing a cell, then dedupe.
        for (const auto& cell : grid) {
            for (size_t i = 0; i < cell.size(); ++i)
                for (size_t j = i + 1; j < cell.size(); ++j) {
                    int a = cell[i], b = cell[j];
                    if (a > b) std::swap(a, b);
                    pairs.emplace_back(a, b);
                }
        }
        std::sort(pairs.begin(), pairs.end());
        pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
        return pairs;
    }

    std::vector<RigidBody> bodies_;
    uint32_t nextId_ = 1;
    fm::Vec3 gravity_;
    float accumulator_ = 0.0f;
};

} // namespace fm
