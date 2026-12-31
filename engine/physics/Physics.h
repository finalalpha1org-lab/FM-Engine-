// ============================================================================
// FM Engine — Physics (Step 20: real-world-grade rigid body dynamics)
// ----------------------------------------------------------------------------
// A from-scratch, real-time 3D physics engine. This is the full core:
//
//   * Full 3D rigid-body dynamics: linear + ANGULAR motion, torque,
//     angular velocity, inertia tensors (exact shape formulas), orientation
//     via quaternions.
//   * Colliders: Sphere, Box (oriented box / OBB), Capsule (vertical, axis
//     follows body orientation). Compound colliders (many shapes per body).
//   * Broadphase: uniform spatial grid over world AABBs, deduped pairs.
//   * Narrowphase via separating-axis theorem (SAT): sphere-sphere,
//     sphere-OBB, OBB-OBB, capsule-sphere, capsule-capsule, capsule-OBB —
//     all orientation-aware.
//   * Resolution: warm-started accumulated impulses with angular response,
//     restitution, Coulomb friction, split positional correction, and a
//     configurable velocity-solver iteration count for stack stability.
//   * Collision filtering: per-body collision groups + masks, two-way.
//   * Kinematic bodies (user-driven, push dynamic bodies).
//   * Continuous Collision Detection (swept sphere / swept AABB) — no
//     tunneling at high speed.
//   * Substepping: split each step into N sub-steps for stiff systems.
//   * Body sleeping for large-scene performance.
//   * Contact events: a listener fired on body contact (gameplay hooks).
//   * Queries: raycast, sphereCast, AABB spatial query.
//   * Optimization: local diagonal inertia + quaternion rotate trick — the
//     world inertia matrix is never built per step.
//
// v1 scope note: constraints/joints, character controller, soft bodies and
// vehicles live in companion headers (Constraints.h, CharacterController.h,
// SoftBody.h, Vehicle.h) and build on this core.
// ============================================================================
#pragma once

#include <core/Math.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <unordered_map>
#include <vector>

namespace fm {

static constexpr float kPi = 3.14159265358979f;

// Forward declaration: constraints/joints live in Constraints.h (which
// includes this file). PhysicsWorld holds non-owning references so it can
// solve joints inside the substep loop without a circular include.
struct Joint;

// ============================================================================
// Collider (a single collision shape)
// ============================================================================
struct Collider {
    enum class Type { Sphere, Box, Capsule, ConvexHull, Cylinder,
                       Cone, ConcavePolygon, Heightmap };

    Type type = Type::Sphere;

    float radius = 0.5f;            // sphere / capsule radius
    fm::Vec3 halfExtents{0.5f, 0.5f, 0.5f}; // box half-extents (local axes)
    float halfHeight = 1.0f;        // capsule half-length along local Y

    // Cylinder: radius + half-height along local Y.
    float cylRadius = 0.5f;
    float cylHalfHeight = 1.0f;

    // Cone: radius at the base, half-height along local Y (apex at +Y).
    float coneRadius = 0.5f;
    float coneHalfHeight = 1.0f;

    // Concave polygon (trimesh): triangle list, 3 vertices per triangle.
    // Local-space. Static bodies only (like Godot's ConcavePolygonShape3D).
    std::vector<fm::Vec3> triVertices;

    // Heightmap: grid of heights. size = gridWidth * gridHeight.
    // Local XZ plane, Y = height. Static bodies only.
    int heightmapWidth = 0;
    int heightmapHeight = 0;
    float heightmapCellSize = 1.0f;
    float heightmapMaxHeight = 0.0f;
    std::vector<float> heightmapData;

    // Convex hull: vertices in local space (must form a convex polyhedron).
    // Collision uses GJK (detection) + EPA (penetration). At least 4 vertices
    // for a non-degenerate 3D volume.
    std::vector<fm::Vec3> hullVertices;

    // World-space AABB, refreshed by PhysicsWorld each step (broadphase).
    fm::Vec3 aabbMin{0.0f, 0.0f, 0.0f};
    fm::Vec3 aabbMax{0.0f, 0.0f, 0.0f};

    // Compute the world AABB from a world center + orientation.
    void computeAABB(const fm::Vec3& worldCenter, const fm::Quat& orientation) {
        switch (type) {
            case Type::Sphere:
                aabbMin = worldCenter - fm::Vec3(radius, radius, radius);
                aabbMax = worldCenter + fm::Vec3(radius, radius, radius);
                break;
            case Type::Box: {
                fm::Vec3 a0 = orientation.rotate(fm::Vec3(1, 0, 0));
                fm::Vec3 a1 = orientation.rotate(fm::Vec3(0, 1, 0));
                fm::Vec3 a2 = orientation.rotate(fm::Vec3(0, 0, 1));
                fm::Vec3 e0 = a0 * halfExtents.x;
                fm::Vec3 e1 = a1 * halfExtents.y;
                fm::Vec3 e2 = a2 * halfExtents.z;
                aabbMin = worldCenter - e0 - e1 - e2;
                aabbMax = worldCenter + e0 + e1 + e2;
                break;
            }
            case Type::Capsule: {
                fm::Vec3 axis = orientation.rotate(fm::Vec3(0, 1, 0));
                fm::Vec3 half = axis * halfHeight;
                fm::Vec3 top = worldCenter + half;
                fm::Vec3 bot = worldCenter - half;
                fm::Vec3 r(radius, radius, radius);
                aabbMin = fm::Vec3(std::min(top.x, bot.x) - radius,
                                   std::min(top.y, bot.y) - radius,
                                   std::min(top.z, bot.z) - radius);
                aabbMax = fm::Vec3(std::max(top.x, bot.x) + radius,
                                   std::max(top.y, bot.y) + radius,
                                   std::max(top.z, bot.z) + radius);
                break;
            }
            case Type::ConvexHull: {
                aabbMin = worldCenter;
                aabbMax = worldCenter;
                for (const auto& v : hullVertices) {
                    fm::Vec3 wv = worldCenter + orientation.rotate(v);
                    aabbMin = fm::Vec3(std::min(aabbMin.x, wv.x),
                                       std::min(aabbMin.y, wv.y),
                                       std::min(aabbMin.z, wv.z));
                    aabbMax = fm::Vec3(std::max(aabbMax.x, wv.x),
                                       std::max(aabbMax.y, wv.y),
                                       std::max(aabbMax.z, wv.z));
                }
                break;
            }
            case Type::Cylinder: {
                // Cylinder: axis along local Y, radius in XZ.
                fm::Vec3 axis = orientation.rotate(fm::Vec3(0, 1, 0));
                fm::Vec3 half = axis * cylHalfHeight;
                fm::Vec3 top = worldCenter + half;
                fm::Vec3 bot = worldCenter - half;
                aabbMin = fm::Vec3(std::min(top.x, bot.x) - cylRadius,
                                   std::min(top.y, bot.y),
                                   std::min(top.z, bot.z) - cylRadius);
                aabbMax = fm::Vec3(std::max(top.x, bot.x) + cylRadius,
                                   std::max(top.y, bot.y),
                                   std::max(top.z, bot.z) + cylRadius);
                break;
            }
            case Type::ConcavePolygon: {
                aabbMin = worldCenter;
                aabbMax = worldCenter;
                for (const auto& v : triVertices) {
                    fm::Vec3 wv = worldCenter + orientation.rotate(v);
                    aabbMin = fm::Vec3(std::min(aabbMin.x, wv.x),
                                       std::min(aabbMin.y, wv.y),
                                       std::min(aabbMin.z, wv.z));
                    aabbMax = fm::Vec3(std::max(aabbMax.x, wv.x),
                                       std::max(aabbMax.y, wv.y),
                                       std::max(aabbMax.z, wv.z));
                }
                break;
            }
            case Type::Heightmap: {
                float w = static_cast<float>(heightmapWidth) * heightmapCellSize;
                float h = static_cast<float>(heightmapHeight) * heightmapCellSize;
                fm::Vec3 ax = orientation.rotate(fm::Vec3(1, 0, 0));
                fm::Vec3 az = orientation.rotate(fm::Vec3(0, 0, 1));
                fm::Vec3 halfW = ax * (w * 0.5f);
                fm::Vec3 halfD = az * (h * 0.5f);
                aabbMin = worldCenter - halfW - halfD;
                aabbMax = worldCenter + halfW + halfD +
                          fm::Vec3(0, heightmapMaxHeight, 0);
                break;
            }
            case Type::Cone: {
                // Cone: base at -Y, apex at +Y. AABB encloses the apex and
                // the base disc (a circle of radius coneRadius in the plane
                // perpendicular to the axis). For each world axis, the base
                // disc extends R * sqrt(1 - axis_i^2) from the base center.
                fm::Vec3 axis = orientation.rotate(fm::Vec3(0, 1, 0));
                fm::Vec3 apex = worldCenter + axis * coneHalfHeight;
                fm::Vec3 base = worldCenter - axis * coneHalfHeight;
                float r = coneRadius;
                float rx = r * std::sqrt(std::max(0.0f, 1.0f - axis.x * axis.x));
                float ry = r * std::sqrt(std::max(0.0f, 1.0f - axis.y * axis.y));
                float rz = r * std::sqrt(std::max(0.0f, 1.0f - axis.z * axis.z));
                aabbMin = fm::Vec3(std::min(apex.x, base.x - rx),
                                   std::min(apex.y, base.y - ry),
                                   std::min(apex.z, base.z - rz));
                aabbMax = fm::Vec3(std::max(apex.x, base.x + rx),
                                   std::max(apex.y, base.y + ry),
                                   std::max(apex.z, base.z + rz));
                break;
            }
        }
    }

    bool aabbOverlaps(const Collider& other) const {
        return aabbMin.x <= other.aabbMax.x && aabbMax.x >= other.aabbMin.x &&
               aabbMin.y <= other.aabbMax.y && aabbMax.y >= other.aabbMin.y &&
               aabbMin.z <= other.aabbMax.z && aabbMax.z >= other.aabbMin.z;
    }
};

// A shape within a compound body: collider + local offset + local rotation.
struct Shape {
    Collider collider;
    fm::Vec3 localOffset{0.0f, 0.0f, 0.0f};
    fm::Quat localRotation = fm::Quat::identity();

    // World center and orientation of this shape given the body transform.
    void worldTransform(const fm::Vec3& bodyPos, const fm::Quat& bodyOrient,
                        fm::Vec3& outCenter, fm::Quat& outOrient) const {
        outCenter = bodyPos + bodyOrient.rotate(localOffset);
        outOrient = bodyOrient * localRotation;
    }
};

// ============================================================================
// Inertia tensors (exact formulas for each primitive)
// ============================================================================
namespace phys {

// Diagonal inertia (about the shape's own center, local axes).
inline fm::Vec3 shapeInertia(const Collider& c, float mass) {
    using T = Collider::Type;
    if (c.type == T::Sphere) {
        float r2 = c.radius * c.radius;
        float i = (2.0f / 5.0f) * mass * r2;
        return fm::Vec3(i, i, i);
    }
    if (c.type == T::Box) {
        float hx = c.halfExtents.x, hy = c.halfExtents.y, hz = c.halfExtents.z;
        return fm::Vec3((1.0f / 12.0f) * mass * (hy * hy + hz * hz),
                        (1.0f / 12.0f) * mass * (hx * hx + hz * hz),
                        (1.0f / 12.0f) * mass * (hx * hx + hy * hy));
    }
    if (c.type == T::ConvexHull) {
        // Vertex-mass model: distribute the mass equally over the hull
        // vertices and sum the inertia tensor about the centroid. A stable,
        // reasonable approximation for arbitrary convex shapes.
        const auto& v = c.hullVertices;
        size_t n = v.size();
        if (n == 0) return fm::Vec3(0, 0, 0);
        fm::Vec3 centroid(0, 0, 0);
        for (const auto& p : v) centroid += p;
        centroid /= static_cast<float>(n);
        fm::Vec3 I(0, 0, 0);
        float mPer = mass / static_cast<float>(n);
        for (const auto& p : v) {
            fm::Vec3 r = p - centroid;
            float r2 = r.dot(r);
            I.x += mPer * (r2 - r.x * r.x);
            I.y += mPer * (r2 - r.y * r.y);
            I.z += mPer * (r2 - r.z * r.z);
        }
        return fm::Vec3(std::max(I.x, 1e-9f), std::max(I.y, 1e-9f),
                        std::max(I.z, 1e-9f));
    }
    // Cylinder: exact inertia tensor for a solid cylinder (axis = local Y).
    if (c.type == T::Cylinder) {
        float rc = c.cylRadius, hc = c.cylHalfHeight;
        float rc2 = rc * rc;
        // Iy = (1/2) * m * r^2  (about the symmetry axis)
        // Ix = Iz = (1/4) * m * r^2 + (1/12) * m * (2h)^2
        float Iy = 0.5f * mass * rc2;
        float Ix = 0.25f * mass * rc2 + (1.0f / 12.0f) * mass * (4.0f * hc * hc);
        return fm::Vec3(Ix, Iy, Ix);
    }

    // Cone: exact inertia tensor for a solid cone (base at -Y, apex at +Y).
    // The cone has radius R and height H = 2*h (h = halfHeight).
    if (c.type == T::Cone) {
        float rc = c.coneRadius, hc = c.coneHalfHeight;
        float H = 2.0f * hc;
        float rc2 = rc * rc;
        // Iy (about the symmetry axis) = (3/10) * m * R^2
        // Ix = Iz = (3/20) * m * R^2 + (3/80) * m * H^2
        //     (about the axis perpendicular to the symmetry axis through the COM)
        float Iy = (3.0f / 10.0f) * mass * rc2;
        float Ix = (3.0f / 20.0f) * mass * rc2 +
                   (3.0f / 80.0f) * mass * (H * H);
        return fm::Vec3(Ix, Iy, Ix);
    }

    // Capsule: cylinder (half-length h) + two hemispheres, exact derivation.
    float r = c.radius, h = c.halfHeight;
    float r2 = r * r;
    float Vcyl = 2.0f * kPi * r2 * h;
    float Vhemi = (2.0f / 3.0f) * kPi * r2 * r;
    float V = Vcyl + 2.0f * Vhemi;
    float mc = mass * Vcyl / V;
    float ms = mass * Vhemi / V;
    float Iy = 0.5f * mc * r2 + 0.8f * ms * r2;
    float d = h + 3.0f * r / 8.0f;
    float Ix = (1.0f / 12.0f) * mc * (3.0f * r2 + 4.0f * h * h) +
               2.0f * ((83.0f / 320.0f) * ms * r2 + ms * d * d);
    return fm::Vec3(Ix, Iy, Ix);
}

} // namespace phys

// ============================================================================
// RigidBody
// ============================================================================
struct RigidBody {
    uint32_t id = 0;

    // Linear state
    fm::Vec3 position{0.0f, 0.0f, 0.0f};
    fm::Vec3 velocity{0.0f, 0.0f, 0.0f};
    fm::Vec3 force{0.0f, 0.0f, 0.0f};

    // Angular state
    fm::Quat orientation = fm::Quat::identity();
    fm::Vec3 angularVelocity{0.0f, 0.0f, 0.0f};
    fm::Vec3 torque{0.0f, 0.0f, 0.0f};

    float mass = 1.0f;
    float invMass = 1.0f;
    // Local diagonal inverse inertia (about COM, local axes). Zero = no
    // rotational response (static / point mass).
    fm::Vec3 invInertiaLocal{0.0f, 0.0f, 0.0f};

    enum class Mode { Dynamic, Static, Kinematic };
    Mode mode = Mode::Dynamic;

    // Collision shapes. If empty, the body uses a default unit sphere.
    std::vector<Shape> shapes;

    float restitution = 0.3f;
    float friction = 0.5f;

    // Per-body CCD: if true, this body uses continuous collision detection
    // during integration (swept raycast to prevent tunneling). Overrides
    // the world-level CCD toggle. Default: inherits world CCD setting.
    bool ccdEnabled = false;  // false = use world setting

    // Per-body angular velocity damping (0 = no damping, 1 = full damping).
    // Applied each substep alongside the world-level angular damping.
    float angularDamping = 0.0f;

    // Maximum linear velocity magnitude. Prevents instability from
    // explosive impulses (NaN/inf). 0 = unlimited (default).
    float maxLinearVelocity = 0.0f;

    // Collision filtering: a body only collides with another when the
    // other's group bit is set in this body's mask AND this body's group
    // bit is set in the other's mask. 0xFFFFFFFF = collide with everything.
    uint32_t collisionGroup = 0xFFFFFFFF;
    uint32_t collisionMask = 0xFFFFFFFF;

    // Sleeping
    bool sleeping = false;
    int sleepTimer = 0;

    bool isStatic() const { return mode == Mode::Static; }
    bool isKinematic() const { return mode == Mode::Kinematic; }
    bool isDynamic() const { return mode == Mode::Dynamic; }
    bool hasMass() const { return invMass > 0.0f; }

    // Collision filtering: can this body collide with `other`?
    bool canCollideWith(const RigidBody& other) const {
        return (other.collisionGroup & collisionMask) != 0 &&
               (collisionGroup & other.collisionMask) != 0;
    }

    void setMass(float m) {
        mass = m > 0.0f ? m : 1.0f;
        invMass = (mode == Mode::Dynamic) ? 1.0f / mass : 0.0f;
    }

    void setMode(Mode m) {
        mode = m;
        if (m == Mode::Static) {
            invMass = 0.0f;
            invInertiaLocal = fm::Vec3(0, 0, 0);
        } else if (m == Mode::Dynamic) {
            invMass = 1.0f / mass;
        } else { // Kinematic: infinite mass, but velocity is user-driven
            invMass = 0.0f;
            invInertiaLocal = fm::Vec3(0, 0, 0);
        }
    }

    // Set inertia from the current shapes (compound sums via parallel axis).
    void computeInertia() {
        if (shapes.empty()) {
            Collider def;
            shapes.push_back(Shape{def, fm::Vec3(0, 0, 0), fm::Quat::identity()});
        }
        if (mode == Mode::Static || mode == Mode::Kinematic) {
            invInertiaLocal = fm::Vec3(0, 0, 0);
            return;
        }
        fm::Vec3 com(0, 0, 0);
        float totalMass = 0.0f;
        // Sum of shape masses (each shape carries 1/N of the body mass).
        float n = static_cast<float>(shapes.size());
        fm::Vec3 I(0, 0, 0);
        for (const auto& s : shapes) {
            float m = mass / n;
            fm::Vec3 localI = phys::shapeInertia(s.collider, m);
            // Parallel axis: translate from shape center to body COM (origin).
            fm::Vec3 off = s.localOffset;
            fm::Vec3 Ishift = m * fm::Vec3(off.y * off.y + off.z * off.z,
                                           off.x * off.x + off.z * off.z,
                                           off.x * off.x + off.y * off.y);
            I = I + localI + Ishift;
            totalMass += m;
        }
        com = fm::Vec3(0, 0, 0); // COM kept at body origin by construction
        (void)com;
        invInertiaLocal = fm::Vec3(
            I.x > 1e-9f ? 1.0f / I.x : 0.0f,
            I.y > 1e-9f ? 1.0f / I.y : 0.0f,
            I.z > 1e-9f ? 1.0f / I.z : 0.0f);
    }

    void applyForce(const fm::Vec3& f) { wake(); force += f; }
    void applyForceAtPoint(const fm::Vec3& worldPoint, const fm::Vec3& f) {
        applyForce(f);
        fm::Vec3 r = worldPoint - position;
        applyTorque(r.cross(f));
    }
    void applyTorque(const fm::Vec3& t) { wake(); torque += t; }
    void applyImpulse(const fm::Vec3& impulse) {
        if (invMass > 0.0f) velocity += impulse * invMass;
        wake();
    }
    // Apply an impulse at a world point (linear + angular).
    void applyImpulseAtPoint(const fm::Vec3& worldPoint, const fm::Vec3& impulse) {
        applyImpulse(impulse);
        fm::Vec3 r = worldPoint - position;
        applyAngularImpulse(r.cross(impulse));
    }
    void applyAngularImpulse(const fm::Vec3& angImpulse) {
        // I^-1 * angImpulse via the quaternion rotate trick.
        fm::Vec3 local = orientation.conjugate().rotate(angImpulse);
        local = fm::Vec3(local.x * invInertiaLocal.x,
                         local.y * invInertiaLocal.y,
                         local.z * invInertiaLocal.z);
        angularVelocity += orientation.rotate(local);
        wake();
    }
    void clearForces() {
        force = fm::Vec3(0, 0, 0);
        torque = fm::Vec3(0, 0, 0);
    }
    void wake() {
        // Only clear stale forces if the body was actually sleeping —
        // clearing on every wake() call would undo forces added by
        // applyForce/applyForceAtPoint.
        if (sleeping) {
            sleeping = false;
            sleepTimer = 0;
            force = fm::Vec3(0, 0, 0);
            torque = fm::Vec3(0, 0, 0);
        } else {
            sleeping = false;
            sleepTimer = 0;
        }
    }
};

// ============================================================================
// Narrowphase collision (orientation-aware, SAT-based)
// ============================================================================
struct Contact {
    fm::Vec3 normal;   // unit, A -> B
    float depth = 0.0f;
    fm::Vec3 point{0.0f, 0.0f, 0.0f};
};

// A contact manifold with accumulated impulses (for warm starting). Warm
// starting seeds the solver with last frame's impulse, so stacks and
// resting contacts converge faster and stay stable without extra iterations.
struct Manifold {
    fm::Vec3 normal;         // unit, A -> B
    fm::Vec3 point;          // contact point (world)
    float normalImpulse = 0.0f;   // accumulated normal impulse (>= 0)
    fm::Vec3 frictionImpulse{0, 0, 0}; // accumulated friction impulse (world)
    uint32_t aId = 0, bId = 0;
};

namespace phys {

inline fm::Vec3 closestPointOnBox(const fm::Vec3& p, const fm::Vec3& min,
                                  const fm::Vec3& max) {
    return fm::Vec3(std::clamp(p.x, min.x, max.x),
                    std::clamp(p.y, min.y, max.y),
                    std::clamp(p.z, min.z, max.z));
}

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

inline fm::Vec3 capsuleAxis(const fm::Quat& q) {
    return q.rotate(fm::Vec3(0, 1, 0));
}

inline fm::Vec3 capsuleEndpoint(const fm::Vec3& center, const fm::Quat& q,
                                float halfHeight, bool top) {
    return center + capsuleAxis(q) * halfHeight * (top ? 1.0f : -1.0f);
}

inline bool sphereSphere(const fm::Vec3& p1, float r1, const fm::Vec3& p2,
                         float r2, Contact& out) {
    fm::Vec3 d = p2 - p1;
    float distSq = d.dot(d);
    float r = r1 + r2;
    if (distSq >= r * r) return false;
    float dist = distSq > 1e-12f ? std::sqrt(distSq) : 0.0f;
    out.normal = dist > 1e-12f ? d / dist : fm::Vec3(0, 1, 0);
    out.depth = r - dist;
    out.point = p1 + out.normal * r1;
    return true;
}

// Sphere vs OBB. Transforms the sphere into the box's local space, solves
// sphere-vs-AABB, then transforms the normal back to world space.
inline bool sphereOBB(const fm::Vec3& sphereCenter, float radius,
                      const fm::Vec3& boxCenter, const fm::Quat& boxOrient,
                      const fm::Vec3& half, Contact& out) {
    fm::Vec3 local = boxOrient.conjugate().rotate(sphereCenter - boxCenter);
    fm::Vec3 min = -half, max = half;
    fm::Vec3 closest = closestPointOnBox(local, min, max);
    fm::Vec3 d = local - closest;
    float distSq = d.dot(d);
    if (distSq > 1e-12f) {
        float dist = std::sqrt(distSq);
        if (dist >= radius) return false;
        out.normal = boxOrient.rotate(d / dist);
        out.depth = radius - dist;
        out.point = boxCenter + boxOrient.rotate(closest);
        return true;
    }
    // Sphere center inside the box: push out along the shallowest local axis.
    fm::Vec3 penMin = local - min;
    fm::Vec3 penMax = max - local;
    fm::Vec3 axis = fm::Vec3(1, 0, 0);
    float minPen = penMin.x;
    if (penMax.x < minPen) { minPen = penMax.x; axis = fm::Vec3(-1, 0, 0); }
    if (penMin.y < minPen) { minPen = penMin.y; axis = fm::Vec3(0, 1, 0); }
    if (penMax.y < minPen) { minPen = penMax.y; axis = fm::Vec3(0, -1, 0); }
    if (penMin.z < minPen) { minPen = penMin.z; axis = fm::Vec3(0, 0, 1); }
    if (penMax.z < minPen) { minPen = penMax.z; axis = fm::Vec3(0, 0, -1); }
    out.normal = boxOrient.rotate(axis);
    out.depth = minPen + radius;
    out.point = sphereCenter;
    return true;
}

// Support point of an OBB along a direction (for contact point generation).
inline fm::Vec3 obbSupport(const fm::Vec3& center, const fm::Quat& orient,
                           const fm::Vec3& half, const fm::Vec3& dir) {
    fm::Vec3 a0 = orient.rotate(fm::Vec3(1, 0, 0));
    fm::Vec3 a1 = orient.rotate(fm::Vec3(0, 1, 0));
    fm::Vec3 a2 = orient.rotate(fm::Vec3(0, 0, 1));
    fm::Vec3 v = center +
                 a0 * (half.x * (dir.dot(a0) >= 0 ? 1.0f : -1.0f)) +
                 a1 * (half.y * (dir.dot(a1) >= 0 ? 1.0f : -1.0f)) +
                 a2 * (half.z * (dir.dot(a2) >= 0 ? 1.0f : -1.0f));
    return v;
}

// OBB vs OBB via separating axis theorem (15 axes).
inline bool obbOBB(const fm::Vec3& ca, const fm::Quat& qa, const fm::Vec3& ha,
                   const fm::Vec3& cb, const fm::Quat& qb, const fm::Vec3& hb,
                   Contact& out) {
    fm::Vec3 a0 = qa.rotate(fm::Vec3(1, 0, 0));
    fm::Vec3 a1 = qa.rotate(fm::Vec3(0, 1, 0));
    fm::Vec3 a2 = qa.rotate(fm::Vec3(0, 0, 1));
    fm::Vec3 b0 = qb.rotate(fm::Vec3(1, 0, 0));
    fm::Vec3 b1 = qb.rotate(fm::Vec3(0, 1, 0));
    fm::Vec3 b2 = qb.rotate(fm::Vec3(0, 0, 1));
    fm::Vec3 dc = cb - ca;

    float minOverlap = 1e30f;
    fm::Vec3 bestAxis(0, 1, 0);

    auto testAxis = [&](const fm::Vec3& axis) -> bool {
        float len = axis.length();
        if (len < 1e-9f) return true;
        fm::Vec3 n = axis / len;
        float d = std::abs(n.dot(dc));
        float ra = std::abs(n.dot(a0)) * ha.x + std::abs(n.dot(a1)) * ha.y +
                   std::abs(n.dot(a2)) * ha.z;
        float rb = std::abs(n.dot(b0)) * hb.x + std::abs(n.dot(b1)) * hb.y +
                   std::abs(n.dot(b2)) * hb.z;
        float overlap = ra + rb - d;
        if (overlap <= 0.0f) return false;
        if (overlap < minOverlap) {
            minOverlap = overlap;
            bestAxis = n;
        }
        return true;
    };

    // Face normals
    if (!testAxis(a0) || !testAxis(a1) || !testAxis(a2)) return false;
    if (!testAxis(b0) || !testAxis(b1) || !testAxis(b2)) return false;
    // Edge cross products
    if (!testAxis(a0.cross(b0)) || !testAxis(a0.cross(b1)) ||
        !testAxis(a0.cross(b2)))
        return false;
    if (!testAxis(a1.cross(b0)) || !testAxis(a1.cross(b1)) ||
        !testAxis(a1.cross(b2)))
        return false;
    if (!testAxis(a2.cross(b0)) || !testAxis(a2.cross(b1)) ||
        !testAxis(a2.cross(b2)))
        return false;

    // Normal points from A to B.
    float sign = bestAxis.dot(dc) >= 0.0f ? 1.0f : -1.0f;
    out.normal = bestAxis * sign;
    out.depth = minOverlap;
    // Contact point: centroid of the corners of each box that lie inside the
    // other box. For a box resting on a larger box (a floor), these are the
    // box's bottom corners, so the point is the centre of its bottom face,
    // directly below its centre of mass, and adds no spurious torque. The
    // old midpoint of the two centres was only correct when the box sat
    // above the floor's centre. Anywhere else the lever arm was off-normal:
    // each contact impulse spun the box until it tipped through the floor.
    // Edge-edge contacts have no corner inside; they keep the midpoint.
    {
        const fm::Vec3 ax[3] = {a0, a1, a2}, bx[3] = {b0, b1, b2};
        auto inside = [](const fm::Vec3& p, const fm::Vec3& c, const fm::Vec3* axes, const fm::Vec3& h) {
            const fm::Vec3 d = p - c;
            const float tol = 1e-4f;
            return std::abs(d.dot(axes[0])) <= h.x + tol && std::abs(d.dot(axes[1])) <= h.y + tol &&
                   std::abs(d.dot(axes[2])) <= h.z + tol;
        };
        fm::Vec3 sum(0, 0, 0);
        int count = 0;
        for (int i = 0; i < 8; ++i) {
            const float sx = (i & 1) ? 1.0f : -1.0f, sy = (i & 2) ? 1.0f : -1.0f, sz = (i & 4) ? 1.0f : -1.0f;
            const fm::Vec3 pa = ca + a0 * (sx * ha.x) + a1 * (sy * ha.y) + a2 * (sz * ha.z);
            if (inside(pa, cb, bx, hb)) { sum += pa; ++count; }
            const fm::Vec3 pb = cb + b0 * (sx * hb.x) + b1 * (sy * hb.y) + b2 * (sz * hb.z);
            if (inside(pb, ca, ax, ha)) { sum += pb; ++count; }
        }
        out.point = count > 0 ? sum / float(count) : (ca + cb) * 0.5f;
    }
    return true;
}

inline bool capsuleSphere(const fm::Vec3& capCenter, const fm::Quat& capOrient,
                          float capRadius, float capHalfHeight,
                          const fm::Vec3& sphereCenter, float sphereRadius,
                          Contact& out) {
    fm::Vec3 p0 = capsuleEndpoint(capCenter, capOrient, capHalfHeight, true);
    fm::Vec3 p1 = capsuleEndpoint(capCenter, capOrient, capHalfHeight, false);
    float distSq = 0.0f;
    fm::Vec3 closest = closestPointOnSegment(p0, p1, sphereCenter, distSq);
    float r = capRadius + sphereRadius;
    if (distSq >= r * r) return false;
    fm::Vec3 d = sphereCenter - closest;
    float dist = distSq > 1e-12f ? std::sqrt(distSq) : 0.0f;
    out.normal = dist > 1e-12f ? d / dist : fm::Vec3(0, 1, 0);
    out.depth = r - dist;
    out.point = closest;
    return true;
}

inline bool capsuleCapsule(const fm::Vec3& c1, const fm::Quat& q1, float r1,
                           float h1, const fm::Vec3& c2, const fm::Quat& q2,
                           float r2, float h2, Contact& out) {
    fm::Vec3 p0 = capsuleEndpoint(c1, q1, h1, true);
    fm::Vec3 p1 = capsuleEndpoint(c1, q1, h1, false);
    fm::Vec3 q0 = capsuleEndpoint(c2, q2, h2, true);
    fm::Vec3 q1e = capsuleEndpoint(c2, q2, h2, false);

    float best = 1e30f;
    fm::Vec3 bestA = p0, bestB = q0;
    bool bestFromB = false;
    auto consider = [&](const fm::Vec3& a, const fm::Vec3& sa,
                        const fm::Vec3& sb, bool fromB) {
        float distSq = 0.0f;
        fm::Vec3 closest = closestPointOnSegment(sa, sb, a, distSq);
        if (distSq < best) {
            best = distSq;
            bestA = a;
            bestB = closest;
            bestFromB = fromB;
        }
    };
    consider(p0, p0, p1, false);
    consider(p1, p0, p1, false);
    consider(q0, q0, q1e, true);
    consider(q1e, q0, q1e, true);

    float r = r1 + r2;
    if (best >= r * r) return false;
    fm::Vec3 d = bestB - bestA;
    if (bestFromB) d = -d; // ensure A -> B
    float dist = best > 1e-12f ? std::sqrt(best) : 0.0f;
    out.normal = dist > 1e-12f ? d / dist : fm::Vec3(0, 1, 0);
    out.depth = r - dist;
    out.point = (bestA + bestB) * 0.5f;
    return true;
}

// Capsule (segment) vs OBB: transform the segment into box local space,
// closest-point against the AABB, transform normal back.
inline bool capsuleOBB(const fm::Vec3& capCenter, const fm::Quat& capOrient,
                       float capRadius, float capHalfHeight,
                       const fm::Vec3& boxCenter, const fm::Quat& boxOrient,
                       const fm::Vec3& half, Contact& out) {
    fm::Vec3 p0 = capsuleEndpoint(capCenter, capOrient, capHalfHeight, true);
    fm::Vec3 p1 = capsuleEndpoint(capCenter, capOrient, capHalfHeight, false);
    fm::Quat inv = boxOrient.conjugate();
    fm::Vec3 lp0 = inv.rotate(p0 - boxCenter);
    fm::Vec3 lp1 = inv.rotate(p1 - boxCenter);

    // Closest point on the box (local AABB) to the local segment.
    fm::Vec3 boxPoint;
    {
        auto slab = [](float s0, float s1, float lo, float hi) {
            if (s0 > s1) std::swap(s0, s1);
            if (s1 < lo) return lo;
            if (s0 > hi) return hi;
            return std::clamp((s0 + s1) * 0.5f, lo, hi);
        };
        boxPoint = fm::Vec3(slab(lp0.x, lp1.x, -half.x, half.x),
                            slab(lp0.y, lp1.y, -half.y, half.y),
                            slab(lp0.z, lp1.z, -half.z, half.z));
    }
    float distSq = 0.0f;
    fm::Vec3 segPoint = closestPointOnSegment(lp0, lp1, boxPoint, distSq);
    if (distSq >= capRadius * capRadius) return false;

    fm::Vec3 localD = boxPoint - segPoint; // capsule -> box, local space
    float dist = distSq > 1e-12f ? std::sqrt(distSq) : 0.0f;
    if (dist > 1e-12f) {
        out.normal = boxOrient.rotate(localD / dist);
        out.depth = capRadius - dist;
        out.point = boxCenter + boxOrient.rotate(segPoint);
    } else {
        // Segment inside the box: push out along shallowest local face.
        fm::Vec3 penMin = segPoint - (-half);
        fm::Vec3 penMax = half - segPoint;
        fm::Vec3 axis = fm::Vec3(1, 0, 0);
        float minPen = penMin.x;
        if (penMax.x < minPen) { minPen = penMax.x; axis = fm::Vec3(-1, 0, 0); }
        if (penMin.y < minPen) { minPen = penMin.y; axis = fm::Vec3(0, 1, 0); }
        if (penMax.y < minPen) { minPen = penMax.y; axis = fm::Vec3(0, -1, 0); }
        if (penMin.z < minPen) { minPen = penMin.z; axis = fm::Vec3(0, 0, 1); }
        if (penMax.z < minPen) { minPen = penMax.z; axis = fm::Vec3(0, 0, -1); }
        out.normal = boxOrient.rotate(axis);
        out.depth = minPen + capRadius;
        out.point = boxCenter + boxOrient.rotate(segPoint);
    }
    return true;
}

// ===========================================================================
// Convex collision: GJK (detection) + EPA (penetration depth / normal).
// Works for any pair of convex shapes (including ConvexHull vs anything)
// via a support mapping. Primitive-vs-primitive pairs use the faster analytic
// SAT above; hull-involving pairs use this path.
// ===========================================================================

// Support point of a shape in a world-space direction (farthest point along
// dir). Used by GJK/EPA.
inline fm::Vec3 shapeSupport(const fm::Vec3& center, const fm::Quat& orient,
                             const Collider& c, const fm::Vec3& dir) {
    fm::Vec3 d = dir.lengthSq() > 1e-18f ? dir.normalized() : fm::Vec3(0, 1, 0);
    using T = Collider::Type;
    if (c.type == T::Sphere) {
        return center + d * c.radius;
    }
    if (c.type == T::Box) {
        fm::Vec3 a0 = orient.rotate(fm::Vec3(1, 0, 0));
        fm::Vec3 a1 = orient.rotate(fm::Vec3(0, 1, 0));
        fm::Vec3 a2 = orient.rotate(fm::Vec3(0, 0, 1));
        return center + a0 * (c.halfExtents.x * (d.dot(a0) >= 0 ? 1.0f : -1.0f)) +
               a1 * (c.halfExtents.y * (d.dot(a1) >= 0 ? 1.0f : -1.0f)) +
               a2 * (c.halfExtents.z * (d.dot(a2) >= 0 ? 1.0f : -1.0f));
    }
    if (c.type == T::Capsule) {
        fm::Vec3 axis = orient.rotate(fm::Vec3(0, 1, 0));
        fm::Vec3 core = center + axis * c.halfHeight *
                        (d.dot(axis) >= 0 ? 1.0f : -1.0f);
        return core + d * c.radius;
    }
    if (c.type == T::Cylinder) {
        // Cylinder support: the extreme point on the cylinder along d.
        // The cylinder axis is along local Y. Project d onto the axis;
        // the extreme point is either on the top/bottom disc or on the
        // side.
        fm::Vec3 axis = orient.rotate(fm::Vec3(0, 1, 0));
        float dAxis = d.dot(axis);
        // Side component (perpendicular to axis).
        fm::Vec3 dSide = d - axis * dAxis;
        float dSideLen = dSide.length();
        if (dSideLen > 1e-6f) {
            fm::Vec3 sideDir = dSide / dSideLen;
            // Support point on the side at height clamped to [-halfH, +halfH].
            // If d is mostly along the axis, use the cap; otherwise the side.
            float height = (dAxis >= 0 ? c.cylHalfHeight : -c.cylHalfHeight);
            // If the direction is more sideways, use the mid-height.
            if (std::fabs(dAxis) < dSideLen)
                height = 0.0f;
            return center + axis * height + sideDir * c.cylRadius;
        }
        // Purely axial: use the cap.
        return center + axis * (dAxis >= 0 ? c.cylHalfHeight : -c.cylHalfHeight);
    }
    if (c.type == T::Cone) {
        // Cone: base at -Y (radius coneRadius), apex at +Y.
        // Support point: the extreme point on the cone along d.
        // If d points mostly upward (toward apex), use the apex.
        // If d points mostly downward or sideways, use a point on the
        // base disc or the side.
        fm::Vec3 axis = orient.rotate(fm::Vec3(0, 1, 0));
        float dAxis = d.dot(axis);
        fm::Vec3 dSide = d - axis * dAxis;
        float dSideLen = dSide.length();

        // Apex at +Y.
        fm::Vec3 apex = center + axis * c.coneHalfHeight;

        if (dSideLen > 1e-6f) {
            fm::Vec3 sideDir = dSide / dSideLen;
            // Side: the cone's side surface slopes from base to apex.
            // The extreme side point is at the base (max radius).
            fm::Vec3 base = center - axis * c.coneHalfHeight;
            // Compare apex vs side support point.
            float apexDot = apex.dot(d);
            float sideDot = (base + sideDir * c.coneRadius).dot(d);
            if (apexDot >= sideDot)
                return apex;
            return base + sideDir * c.coneRadius;
        }
        // Purely axial: apex (+Y) or base center (-Y).
        if (dAxis >= 0) return apex;
        return center - axis * c.coneHalfHeight;
    }
    // ConvexHull: extreme vertex.
    fm::Vec3 best = center + orient.rotate(c.hullVertices.front());
    float bestDot = best.dot(d);
    for (size_t i = 1; i < c.hullVertices.size(); ++i) {
        fm::Vec3 v = center + orient.rotate(c.hullVertices[i]);
        float dd = v.dot(d);
        if (dd > bestDot) { bestDot = dd; best = v; }
    }
    return best;
}

// Centroid of all vertices of a shape that are extreme along `dir` (within
// epsilon). For a flat face this returns the face center — a far better
// contact point than a single corner vertex, avoiding spurious torque. For
// primitives it equals the support point.
// Contact point for a shape along a contact normal `dir` (world space).
// Returns the projection of the body center onto the shape's supporting plane
// in direction `dir`: center + dir * (supportDistanceFromCenter). The lever
// arm (point - center) is parallel to the normal, so a normal impulse applied
// here produces ZERO torque — the key to stable, torque-free resting contacts
// for arbitrary convex shapes (sphere, box, capsule, hull). This avoids the
// corner-vertex and off-center-face-centroid torque that raw support points or
// face centroids produce.
inline fm::Vec3 shapeExtremeCentroid(const fm::Vec3& center,
                                     const fm::Quat& orient,
                                     const Collider& c, const fm::Vec3& dir) {
    fm::Vec3 d = dir.lengthSq() > 1e-18f ? dir.normalized() : fm::Vec3(0, 1, 0);
    // Support plane distance from the origin along d.
    float h = shapeSupport(center, orient, c, d).dot(d);
    // Distance from the center to that plane along d.
    float dist = h - center.dot(d);
    return center + d * dist;
}

// Closest point on triangle (A,B,C) to point P, and which feature it lies on
// (0=face, 1=edgeAB, 2=edgeBC, 3=edgeCA, 4=A, 5=B, 6=C).
inline fm::Vec3 closestPointOnTriangle(const fm::Vec3& P, const fm::Vec3& A,
                                       const fm::Vec3& B, const fm::Vec3& C,
                                       int& feat) {
    fm::Vec3 best;
    float bestD = 1e30f;
    auto consider = [&](const fm::Vec3& pt, int f) {
        float d = (pt - P).dot(pt - P);
        if (d < bestD) { bestD = d; best = pt; feat = f; }
    };
    consider(A, 4); consider(B, 5); consider(C, 6);
    auto edgeClosest = [&](const fm::Vec3& p0, const fm::Vec3& p1, int f) {
        fm::Vec3 dv = p1 - p0;
        float ls = dv.dot(dv);
        fm::Vec3 cp = (ls < 1e-16f) ? p0
               : p0 + dv * std::clamp(-(P - p0).dot(dv) / ls, 0.0f, 1.0f);
        consider(cp, f);
    };
    edgeClosest(A, B, 1);
    edgeClosest(B, C, 2);
    edgeClosest(C, A, 3);
    // Interior projection.
    fm::Vec3 n = (B - A).cross(C - A);
    float len = n.length();
    if (len > 1e-16f) {
        fm::Vec3 nrm = n / len;
        fm::Vec3 proj = P - nrm * (P - A).dot(nrm);
        fm::Vec3 v0 = C - A, v1 = B - A, v2 = proj - A;
        float d00 = v0.dot(v0), d01 = v0.dot(v1), d02 = v0.dot(v2);
        float d11 = v1.dot(v1), d12 = v1.dot(v2);
        float inv = 1.0f / (d00 * d11 - d01 * d01);
        float u = (d11 * d02 - d01 * d12) * inv;
        float v = (d00 * d12 - d01 * d02) * inv;
        if (u >= -1e-9f && v >= -1e-9f && (u + v) <= 1.0f + 1e-9f)
            consider(proj, 0);
    }
    return best;
}

// Reduce a GJK simplex (Minkowski-difference points) to the feature closest
// to the origin. Returns false if the origin is enclosed (collision). Sets
// `dir` to the new search direction (toward the origin). Keeps the minimal
// feature (segment / triangle / vertex) so the simplex can grow to enclose
// the origin.
inline bool gjkReduce(std::vector<fm::Vec3>& s, fm::Vec3& dir) {
    int n = static_cast<int>(s.size());
    if (n < 2) { dir = -s[0]; return true; }
    if (n == 2) {
        // Segment: keep both endpoints (the segment is the closest feature).
        fm::Vec3 a = s[0], b = s[1];
        fm::Vec3 ab = b - a;
        float ls = ab.dot(ab);
        fm::Vec3 cp = (ls < 1e-16f) ? a
               : a + ab * std::clamp(-a.dot(ab) / ls, 0.0f, 1.0f);
        dir = -cp;
        return true; // keep both points
    }
    if (n == 3) {
        int feat = 0;
        fm::Vec3 cp = closestPointOnTriangle(fm::Vec3(0, 0, 0), s[0], s[1], s[2], feat);
        dir = -cp;
        fm::Vec3 A = s[0], B = s[1], C = s[2];
        if (feat == 1) { s[0] = A; s[1] = B; s.resize(2); }      // edge AB
        else if (feat == 2) { s[0] = B; s[1] = C; s.resize(2); } // edge BC
        else if (feat == 3) { s[0] = C; s[1] = A; s.resize(2); } // edge CA
        else if (feat == 4) { s[0] = A; s.resize(1); }            // vertex A
        else if (feat == 5) { s[0] = B; s.resize(1); }            // vertex B
        else if (feat == 6) { s[0] = C; s.resize(1); }            // vertex C
        // feat == 0: keep all three (face).
        return true;
    }
    // n == 4: tetrahedron.
    int opp[4] = {3, 2, 1, 0};
    int tri[4][3] = {{0, 1, 2}, {0, 1, 3}, {0, 2, 3}, {1, 2, 3}};
    bool inside = true;
    for (int f = 0; f < 4; ++f) {
        fm::Vec3 A = s[tri[f][0]], B = s[tri[f][1]], C = s[tri[f][2]];
        fm::Vec3 n = (B - A).cross(C - A);
        fm::Vec3 D = s[opp[f]];
        if (n.dot(D - A) > 0.0f) n = -n; // outward (away from D)
        if (A.dot(n) < -1e-9f) inside = false;
    }
    if (inside) return false; // origin enclosed -> collision
    // Reduce to the closest face.
    fm::Vec3 bestCp; float bestD = 1e30f; int bestF = -1, bestFeat = 0;
    for (int f = 0; f < 4; ++f) {
        int feat = 0;
        fm::Vec3 cp = closestPointOnTriangle(fm::Vec3(0, 0, 0),
                                             s[tri[f][0]], s[tri[f][1]],
                                             s[tri[f][2]], feat);
        float d = cp.dot(cp);
        if (d < bestD) { bestD = d; bestCp = cp; bestF = f; bestFeat = feat; }
    }
    dir = -bestCp;
    fm::Vec3 A = s[tri[bestF][0]], B = s[tri[bestF][1]], C = s[tri[bestF][2]];
    s[0] = A; s[1] = B; s[2] = C; s.resize(3);
    if (bestFeat == 1) { s[0] = A; s[1] = B; s.resize(2); }
    else if (bestFeat == 2) { s[0] = B; s[1] = C; s.resize(2); }
    else if (bestFeat == 3) { s[0] = C; s[1] = A; s.resize(2); }
    else if (bestFeat == 4) { s[0] = A; s.resize(1); }
    else if (bestFeat == 5) { s[0] = B; s.resize(1); }
    else if (bestFeat == 6) { s[0] = C; s.resize(1); }
    return true;
}

// GJK collision test between two shapes. Returns true if they intersect and
// fills `simplex` with Minkowski-difference points (for EPA warm start).
inline bool gjkCollide(const std::function<fm::Vec3(const fm::Vec3&)>& sa,
                       const std::function<fm::Vec3(const fm::Vec3&)>& sb,
                       std::vector<fm::Vec3>& simplex) {
    auto mink = [&](const fm::Vec3& d) { return sa(d) - sb(-d); };
    simplex.clear();
    fm::Vec3 dir = fm::Vec3(1, 0, 0);
    fm::Vec3 p = mink(dir);
    simplex.push_back(p);
    dir = -p;
    for (int it = 0; it < 64; ++it) {
        if (dir.lengthSq() < 1e-16f) return true;
        fm::Vec3 q = mink(dir);
        if (q.dot(dir) <= 0.0f) return false; // origin not reachable
        simplex.push_back(q);
        if (!gjkReduce(simplex, dir)) return true; // origin enclosed
    }
    return false;
}

// Penetration estimate by sampling supporting planes of the Minkowski
// difference. For a collision (origin inside A-B), the penetration normal is
// the direction n minimizing h(n) = (sa(n) - sb(-n)).dot(n) (the distance to
// the supporting plane with outward normal n), and the depth is that minimum.
// Robust (no convex-polytope face management) and refined locally for accuracy.
inline bool sampledPenetration(
    const std::function<fm::Vec3(const fm::Vec3&)>& sa,
    const std::function<fm::Vec3(const fm::Vec3&)>& sb,
    fm::Vec3& outNormal, float& outDepth,
    fm::Vec3& outPA, fm::Vec3& outPB) {
    auto h = [&](const fm::Vec3& n) {
        return sa(n).dot(n) - sb(-n).dot(n);
    };
    // Fibonacci-sphere sample directions.
    const int N = 180;
    const float golden = 3.14159265f * (3.0f - std::sqrt(5.0f));
    fm::Vec3 bestN(0.0f, 1.0f, 0.0f);
    float bestH = 1e30f;
    for (int i = 0; i < N; ++i) {
        float y = 1.0f - 2.0f * (i + 0.5f) / static_cast<float>(N);
        float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
        float th = golden * static_cast<float>(i);
        fm::Vec3 n(r * std::cos(th), y, r * std::sin(th));
        float v = h(n);
        if (v < bestH) { bestH = v; bestN = n; }
    }
    // Local hill-climb refinement around the best direction.
    const fm::Vec3 axis[6] = {fm::Vec3(1,0,0), fm::Vec3(-1,0,0),
                              fm::Vec3(0,1,0), fm::Vec3(0,-1,0),
                              fm::Vec3(0,0,1), fm::Vec3(0,0,-1)};
    for (int ref = 0; ref < 20; ++ref) {
        bool improved = false;
        for (int k = 0; k < 6; ++k) {
            fm::Vec3 pert = (bestN + axis[k] * 0.6f).normalized();
            float v = h(pert);
            if (v < bestH) { bestH = v; bestN = pert; improved = true; }
        }
        if (!improved) break;
    }
    if (bestH < 0.0f) bestH = 0.0f;
    outNormal = bestN;
    outDepth = bestH;
    outPA = sa(bestN);
    outPB = sb(-bestN);
    return true;
}

// Full convex contact between two shapes (A first, B second). Uses GJK for
// detection and a simplex-based penetration estimate. Returns true on contact
// and fills `out` with normal (A -> B), depth, and contact point. The contact
// point uses the centroid of the extreme features (face centers) for stable,
// torque-free resting contacts.
inline bool convexContact(
    const fm::Vec3& ca, const fm::Quat& oa, const Collider& colA,
    const fm::Vec3& cb, const fm::Quat& ob, const Collider& colB,
    Contact& out) {
    auto sa = [&](const fm::Vec3& d) { return shapeSupport(ca, oa, colA, d); };
    auto sb = [&](const fm::Vec3& d) { return shapeSupport(cb, ob, colB, d); };
    std::vector<fm::Vec3> simplex;
    if (!gjkCollide(sa, sb, simplex)) return false;
    fm::Vec3 nM, pA, pB;
    float depth = 0.0f;
    if (!sampledPenetration(sa, sb, nM, depth, pA, pB)) return false;
    // EPA outward normal nM points from the Minkowski-difference interior
    // (containing the origin) toward the closest face. The direction to push
    // A to separate from B is -nM; resolveContact pushes A along -normal, so
    // the contact normal A -> B equals nM.
    out.normal = nM;
    out.depth = depth;
    // Contact point: centroid of the extreme features along the normal.
    pA = shapeExtremeCentroid(ca, oa, colA, nM);
    pB = shapeExtremeCentroid(cb, ob, colB, -nM);
    out.point = (pA + pB) * 0.5f;
    return true;
}

// Triangle vs sphere collision (for concave trimesh vs dynamic sphere).
// Uses the standard barycentric projection to find the closest point on
// the triangle to the sphere center (Ericson, Real-Time Collision Detection).
inline bool triSphere(const fm::Vec3& t0, const fm::Vec3& t1,
                      const fm::Vec3& t2, const fm::Vec3& center,
                      float radius, Contact& out) {
    fm::Vec3 e1 = t1 - t0;
    fm::Vec3 e2 = t2 - t0;
    fm::Vec3 p = center - t0;

    float a = e1.dot(e1);
    float b = e1.dot(e2);
    float c = e2.dot(e2);
    float d = e1.dot(p);
    float e = e2.dot(p);
    float denom = a * c - b * b;

    if (std::fabs(denom) < 1e-12f) {
        // Degenerate triangle — test against t0.
        fm::Vec3 delta = t0 - center;
        float dist = delta.length();
        if (dist >= radius) return false;
        fm::Vec3 normal = dist > 1e-6f ? delta / dist : fm::Vec3(0, 1, 0);
        out.normal = normal;
        out.depth = radius - dist;
        out.point = center + normal * radius;
        return true;
    }

    float u = (c * d - b * e) / denom;
    float v = (a * e - b * d) / denom;

    fm::Vec3 closest;
    if (u < 0.0f) { u = 0.0f; v = 0.0f; closest = t0; }
    else if (v < 0.0f || u + v > 1.0f) {
        u = std::max(0.0f, std::min(1.0f, u));
        v = 0.0f;
        closest = t0 + e1 * u;
    } else {
        closest = t0 + e1 * u + e2 * v;
    }

    fm::Vec3 delta = closest - center;
    float dist = delta.length();
    if (dist >= radius) return false;

    fm::Vec3 normal = dist > 1e-6f ? delta / dist : fm::Vec3(0, 1, 0);
    out.normal = normal;
    out.depth = radius - dist;
    out.point = center + normal * radius;
    return true;
}

// Triangle vs OBB collision (for concave trimesh vs dynamic box).
inline bool triOBB(const fm::Vec3& t0, const fm::Vec3& t1,
                   const fm::Vec3& t2, const fm::Vec3& center,
                   const fm::Quat& orient, const fm::Vec3& half,
                   Contact& out) {
    // Transform triangle into box local space.
    fm::Quat inv = orient.conjugate();
    fm::Vec3 lt0 = inv.rotate(t0 - center);
    fm::Vec3 lt1 = inv.rotate(t1 - center);
    fm::Vec3 lt2 = inv.rotate(t2 - center);

    // Test if any triangle vertex is inside the box (penetration).
    auto inside = [&](const fm::Vec3& v) -> bool {
        return std::fabs(v.x) <= half.x && std::fabs(v.y) <= half.y &&
               std::fabs(v.z) <= half.z;
    };
    bool hit = false;
    float deepest = 0.0f;
    fm::Vec3 bestNormal(0, 1, 0);
    fm::Vec3 bestPoint(0, 0, 0);

    for (const auto& v : {lt0, lt1, lt2}) {
        if (inside(v)) {
            // Find the minimum penetration axis.
            float px = half.x - std::fabs(v.x);
            float py = half.y - std::fabs(v.y);
            float pz = half.z - std::fabs(v.z);
            fm::Vec3 n(0, 0, 0);
            float depth = 0.0f;
            if (px <= py && px <= pz) { n = fm::Vec3(v.x >= 0 ? 1 : -1, 0, 0); depth = px; }
            else if (py <= pz) { n = fm::Vec3(0, v.y >= 0 ? 1 : -1, 0); depth = py; }
            else { n = fm::Vec3(0, 0, v.z >= 0 ? 1 : -1); depth = pz; }
            // Transform normal back to world space.
            fm::Vec3 wn = orient.rotate(n);
            if (depth > deepest) {
                deepest = depth;
                bestNormal = wn;
                bestPoint = center + orient.rotate(v);
                hit = true;
            }
        }
    }

    if (hit) {
        out.normal = bestNormal;
        out.depth = deepest;
        out.point = bestPoint;
    }
    return hit;
}

// Heightmap collision: test a sphere against the heightfield.
inline bool heightmapSphere(const Collider& hm,
                            const fm::Vec3& sphereCenter, float radius,
                            Contact& out) {
    // Find the height at the sphere's XZ position.
    float hx = sphereCenter.x + hm.heightmapWidth * hm.heightmapCellSize * 0.5f;
    float hz = sphereCenter.z + hm.heightmapHeight * hm.heightmapCellSize * 0.5f;
    int gx = static_cast<int>(hx / hm.heightmapCellSize);
    int gz = static_cast<int>(hz / hm.heightmapCellSize);
    if (gx < 0 || gx >= hm.heightmapWidth || gz < 0 || gz >= hm.heightmapHeight)
        return false;

    float height = hm.heightmapData[gz * hm.heightmapWidth + gx];
    float surfaceY = height;
    float penetration = surfaceY + radius - sphereCenter.y;
    if (penetration <= 0.0f) return false;

    out.normal = fm::Vec3(0, 1, 0);
    out.depth = penetration;
    out.point = fm::Vec3(sphereCenter.x, surfaceY + radius, sphereCenter.z);
    return true;
}

// Heightmap collision: test a box against the heightfield (simplified).
inline bool heightmapOBB(const Collider& hm, const fm::Vec3& center,
                         const fm::Quat& orient, const fm::Vec3& half,
                         Contact& out) {
    // Sample the height at the box's bottom corners.
    fm::Vec3 corners[8];
    int idx = 0;
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2)
            for (int sz = -1; sz <= 1; sz += 2)
                corners[idx++] = center + orient.rotate(fm::Vec3(
                    sx * half.x, sy * half.y, sz * half.z));

    float maxPenetration = 0.0f;
    fm::Vec3 bestPoint(0, 0, 0);
    for (const auto& corner : corners) {
        float hx = corner.x + hm.heightmapWidth * hm.heightmapCellSize * 0.5f;
        float hz = corner.z + hm.heightmapHeight * hm.heightmapCellSize * 0.5f;
        int gx = static_cast<int>(hx / hm.heightmapCellSize);
        int gz = static_cast<int>(hz / hm.heightmapCellSize);
        if (gx < 0 || gx >= hm.heightmapWidth || gz < 0 || gz >= hm.heightmapHeight)
            continue;
        float height = hm.heightmapData[gz * hm.heightmapWidth + gx];
        float pen = height - corner.y;
        if (pen > maxPenetration) {
            maxPenetration = pen;
            bestPoint = corner;
        }
    }
    if (maxPenetration <= 0.0f) return false;

    out.normal = fm::Vec3(0, 1, 0);
    out.depth = maxPenetration;
    out.point = bestPoint;
    return true;
}

// Concave polygon (trimesh) vs convex shape collision.
// Tests each triangle of the concave polygon against the convex shape.
inline bool concaveContact(
    const fm::Vec3& cconcave, const fm::Quat& oconcave,
    const Collider& colConcave,
    const fm::Vec3& cconvex, const fm::Quat& oconvex,
    const Collider& colConvex, Contact& out) {
    bool found = false;
    float deepest = 0.0f;

    // Transform convex shape's world transform to concave's local space
    // for triangle testing. Actually, test in world space directly.
    for (std::size_t i = 0; i + 2 < colConcave.triVertices.size(); i += 3) {
        fm::Vec3 t0 = cconcave + oconcave.rotate(colConcave.triVertices[i]);
        fm::Vec3 t1 = cconcave + oconcave.rotate(colConcave.triVertices[i + 1]);
        fm::Vec3 t2 = cconcave + oconcave.rotate(colConcave.triVertices[i + 2]);

        Contact c;
        bool hit = false;

        if (colConvex.type == Collider::Type::Sphere) {
            hit = triSphere(t0, t1, t2, cconvex, colConvex.radius, c);
        } else if (colConvex.type == Collider::Type::Box) {
            hit = triOBB(t0, t1, t2, cconvex, oconvex,
                         colConvex.halfExtents, c);
        } else if (colConvex.type == Collider::Type::Cylinder ||
                   colConvex.type == Collider::Type::ConvexHull) {
            // Approximate: treat as sphere of the bounding radius.
            float r = colConvex.type == Collider::Type::Cylinder
                          ? std::max(colConvex.cylRadius, colConvex.cylHalfHeight)
                          : 1.0f;
            hit = triSphere(t0, t1, t2, cconvex, r, c);
        } else if (colConvex.type == Collider::Type::Capsule) {
            // Approximate: test against the capsule's core sphere.
            hit = triSphere(t0, t1, t2, cconvex, colConvex.radius, c);
        }

        if (hit && c.depth > deepest) {
            deepest = c.depth;
            out = c;
            found = true;
        }
    }
    return found;
}

// Heightmap vs convex shape collision.
inline bool heightmapContact(
    const fm::Vec3& chm, const fm::Quat& ohm, const Collider& colHm,
    const fm::Vec3& cconvex, const fm::Quat& oconvex,
    const Collider& colConvex, Contact& out) {
    (void)chm; (void)ohm;
    bool found = false;
    float deepest = 0.0f;

    Contact c;
    bool hit = false;

    if (colConvex.type == Collider::Type::Sphere) {
        hit = heightmapSphere(colHm, cconvex, colConvex.radius, c);
    } else if (colConvex.type == Collider::Type::Box) {
        hit = heightmapOBB(colHm, cconvex, oconvex, colConvex.halfExtents, c);
    } else if (colConvex.type == Collider::Type::Cylinder) {
        // Approximate: treat as a sphere at the cylinder center.
        hit = heightmapSphere(colHm, cconvex, colConvex.cylRadius, c);
    } else if (colConvex.type == Collider::Type::Capsule) {
        hit = heightmapSphere(colHm, cconvex, colConvex.radius, c);
    }

    if (hit && c.depth > deepest) {
        deepest = c.depth;
        out = c;
        found = true;
    }
    return found;
}

// Dispatch narrowphase between two bodies. Checks ALL shape pairs (compound
// bodies) and keeps the deepest contact. Normal points A -> B.
inline bool detect(const RigidBody& a, const RigidBody& b, Contact& out) {
    using T = Collider::Type;
    bool found = false;
    float deepest = -1.0f;

    for (const auto& sa : a.shapes) {
        for (const auto& sb : b.shapes) {
            const Collider& ca = sa.collider;
            const Collider& cb = sb.collider;
            fm::Vec3 cwa, cwb;
            fm::Quat owa, owb;
            sa.worldTransform(a.position, a.orientation, cwa, owa);
            sb.worldTransform(b.position, b.orientation, cwb, owb);

            Contact c;
            bool hit = false;
            // Convex shapes (hull, cylinder, cone): use GJK + EPA.
            if (ca.type == T::ConvexHull || cb.type == T::ConvexHull ||
                ca.type == T::Cylinder || cb.type == T::Cylinder ||
                ca.type == T::Cone || cb.type == T::Cone) {
                hit = phys::convexContact(cwa, owa, ca, cwb, owb, cb, c);
            }
            // Concave polygon (trimesh): test each triangle.
            else if (ca.type == T::ConcavePolygon) {
                hit = concaveContact(cwa, owa, ca, cwb, owb, cb, c);
            } else if (cb.type == T::ConcavePolygon) {
                if (concaveContact(cwb, owb, cb, cwa, owa, ca, c)) {
                    c.normal = -c.normal;
                    hit = true;
                }
            }
            // Heightmap: test shape against heightfield.
            else if (ca.type == T::Heightmap) {
                hit = heightmapContact(cwa, owa, ca, cwb, owb, cb, c);
            } else if (cb.type == T::Heightmap) {
                if (heightmapContact(cwb, owb, cb, cwa, owa, ca, c)) {
                    c.normal = -c.normal;
                    hit = true;
                }
            }
            else if (ca.type == T::Sphere && cb.type == T::Sphere) {
                hit = sphereSphere(cwa, ca.radius, cwb, cb.radius, c);
            } else if (ca.type == T::Sphere && cb.type == T::Box) {
                if (sphereOBB(cwa, ca.radius, cwb, owb, cb.halfExtents, c)) {
                    c.normal = -c.normal;
                    hit = true;
                }
            } else if (ca.type == T::Box && cb.type == T::Sphere) {
                hit = sphereOBB(cwb, cb.radius, cwa, owa, ca.halfExtents, c);
            } else if (ca.type == T::Box && cb.type == T::Box) {
                hit = obbOBB(cwa, owa, ca.halfExtents, cwb, owb,
                             cb.halfExtents, c);
            } else if (ca.type == T::Sphere && cb.type == T::Capsule) {
                if (capsuleSphere(cwb, owb, cb.radius, cb.halfHeight, cwa,
                                  ca.radius, c)) {
                    c.normal = -c.normal;
                    hit = true;
                }
            } else if (ca.type == T::Capsule && cb.type == T::Sphere) {
                hit = capsuleSphere(cwa, owa, ca.radius, ca.halfHeight, cwb,
                                    cb.radius, c);
            } else if (ca.type == T::Capsule && cb.type == T::Capsule) {
                hit = capsuleCapsule(cwa, owa, ca.radius, ca.halfHeight, cwb,
                                     owb, cb.radius, cb.halfHeight, c);
            } else if (ca.type == T::Capsule && cb.type == T::Box) {
                hit = capsuleOBB(cwa, owa, ca.radius, ca.halfHeight, cwb, owb,
                                 cb.halfExtents, c);
            } else if (ca.type == T::Box && cb.type == T::Capsule) {
                if (capsuleOBB(cwb, owb, cb.radius, cb.halfHeight, cwa, owa,
                               ca.halfExtents, c)) {
                    c.normal = -c.normal;
                    hit = true;
                }
            }
            if (hit && c.depth > deepest) {
                deepest = c.depth;
                out = c;
                found = true;
            }
        }
    }
    return found;
}

// ============================================================================
// Impulse resolution (linear + angular)
// ============================================================================
inline float invInertiaAlong(const RigidBody& body, const fm::Vec3& worldVec) {
    // (r × dir) · I^-1 (r × dir) computed via the rotate trick.
    fm::Vec3 local = body.orientation.conjugate().rotate(worldVec);
    fm::Vec3 scaled = fm::Vec3(local.x * body.invInertiaLocal.x,
                               local.y * body.invInertiaLocal.y,
                               local.z * body.invInertiaLocal.z);
    return worldVec.dot(body.orientation.rotate(scaled));
}

inline void applyImpulseAtPoint(RigidBody& body, const fm::Vec3& r,
                                const fm::Vec3& impulse) {
    if (body.invMass > 0.0f) body.velocity += impulse * body.invMass;
    fm::Vec3 ang = r.cross(impulse);
    fm::Vec3 local = body.orientation.conjugate().rotate(ang);
    local = fm::Vec3(local.x * body.invInertiaLocal.x,
                     local.y * body.invInertiaLocal.y,
                     local.z * body.invInertiaLocal.z);
    body.angularVelocity += body.orientation.rotate(local);
}

// Warm-started impulse resolution. `m` carries accumulated impulses from
// previous frames/passes; `warmStart` applies them once at the start of a
// step (pass 0) so resting contacts and stacks converge in fewer iterations
// and stay rock-steady. New impulses are accumulated back into `m`. Normal
// points A -> B. `unloadThreshold` is the separating velocity above which the
// accumulated normal impulse is allowed to unload (a hard landing); below it
// the accumulated impulse is maintained so loaded stacks keep their support.
inline void resolveContact(RigidBody& a, RigidBody& b, const Contact& c,
                           Manifold& m, bool warmStart,
                           float unloadThreshold = 0.5f,
                           float bounceThreshold = 0.5f) {
    float invMassSum = a.invMass + b.invMass;

    fm::Vec3 rA = c.point - a.position;
    fm::Vec3 rB = c.point - b.position;

    // Update manifold geometry for this frame.
    m.normal = c.normal;
    m.point = c.point;
    m.aId = a.id;
    m.bId = b.id;

    // Warm start: apply accumulated impulses ONCE at the start of a step.
    if (warmStart && (m.normalImpulse > 0.0f ||
                      m.frictionImpulse.lengthSq() > 1e-18f)) {
        applyImpulseAtPoint(a, rA, -m.normal * m.normalImpulse);
        applyImpulseAtPoint(b, rB, m.normal * m.normalImpulse);
        applyImpulseAtPoint(a, rA, -m.frictionImpulse);
        applyImpulseAtPoint(b, rB, m.frictionImpulse);
    }

    fm::Vec3 rAxN = rA.cross(c.normal);
    fm::Vec3 rBxN = rB.cross(c.normal);
    float angA = invInertiaAlong(a, rAxN);
    float angB = invInertiaAlong(b, rBxN);
    float invSum = invMassSum + angA + angB;
    if (invSum <= 0.0f) return;

    // Relative velocity at the contact (linear + angular).
    auto relVel = [&](RigidBody& x, RigidBody& y, const fm::Vec3& rx,
                      const fm::Vec3& ry) {
        return y.velocity - x.velocity +
               y.angularVelocity.cross(ry) - x.angularVelocity.cross(rx);
    };
    fm::Vec3 rv = relVel(a, b, rA, rB);
    float vn = rv.dot(c.normal);

    // Normal impulse (accumulated formulation, with controlled unloading).
    // After warm start, vn is the residual velocity. When clearly separating
    // (vn > threshold, e.g. a hard landing) the accumulated impulse unloads
    // excess; when approaching or near-rest it only grows, so a loaded stack
    // keeps the impulse that counteracts gravity and stays supported.
    // Bounce threshold: below this approach velocity, restitution is
    // treated as 0 (perfectly inelastic). This prevents persistent
    // micro-bounces that prevent bodies from settling to sleep.
    float e = std::min(a.restitution, b.restitution);
    if (std::abs(vn) < bounceThreshold) e = 0.0f;
    float jn = -(1.0f + e) * vn / invSum;
    if (vn > unloadThreshold) {
        // Clearly separating: unload accumulated impulse (clamp >= 0).
        float accumBefore = m.normalImpulse;
        m.normalImpulse += jn;
        if (m.normalImpulse < 0.0f) {
            jn = -accumBefore;
            m.normalImpulse = 0.0f;
        }
    } else {
        // Approaching / near-rest: only push, never unload.
        if (jn < 0.0f) jn = 0.0f;
        m.normalImpulse += jn;
    }
    if (jn != 0.0f) {
        fm::Vec3 J = c.normal * jn;
        applyImpulseAtPoint(a, rA, -J);
        applyImpulseAtPoint(b, rB, J);
    }

    // Friction (Coulomb clamp) along the tangent, accumulated.
    rv = relVel(a, b, rA, rB);
    fm::Vec3 tangent = rv - c.normal * rv.dot(c.normal);
    float tlen = tangent.length();
    if (tlen > 1e-6f) {
        fm::Vec3 t = tangent / tlen;
        fm::Vec3 rAxT = rA.cross(t);
        fm::Vec3 rBxT = rB.cross(t);
        float invSumT = invMassSum + invInertiaAlong(a, rAxT) +
                        invInertiaAlong(b, rBxT);
        if (invSumT > 0.0f) {
            float jt = -rv.dot(t) / invSumT;
            float maxF = std::min(a.friction, b.friction) * m.normalImpulse;
            // Add this pass's friction to the accumulated vector, then clamp
            // its magnitude to the Coulomb limit.
            fm::Vec3 acc = m.frictionImpulse + t * jt;
            float accLen = acc.length();
            if (accLen > maxF && accLen > 1e-12f) {
                acc = acc * (maxF / accLen);
            }
            fm::Vec3 dF = acc - m.frictionImpulse;
            m.frictionImpulse = acc;
            if (dF.lengthSq() > 1e-18f) {
                applyImpulseAtPoint(a, rA, -dF);
                applyImpulseAtPoint(b, rB, dF);
            }
        }
    }

    // Positional correction (split by inverse mass, biased with slop).
    const float slop = 0.01f;
    const float bias = 0.2f;
    float corr = (std::max(c.depth - slop, 0.0f) / invMassSum) * bias;
    fm::Vec3 posCorr = c.normal * corr;
    a.position -= posCorr * a.invMass;
    b.position += posCorr * b.invMass;
}

} // namespace phys

// ============================================================================
// Queries
// ============================================================================
struct RayHit {
    bool hit = false;
    float distance = 1e30f;
    uint32_t bodyId = 0;
    fm::Vec3 point{0, 0, 0};
    fm::Vec3 normal{0, 1, 0};
};

// ============================================================================
// PhysicsWorld
// ============================================================================
class PhysicsWorld {
public:
    explicit PhysicsWorld(fm::Vec3 gravity = fm::Vec3(0.0f, -9.81f, 0.0f))
        : gravity_(gravity) {}

    void setGravity(fm::Vec3 g) { gravity_ = g; }
    fm::Vec3 gravity() const { return gravity_; }

    void setCCD(bool on) { ccd_ = on; }
    void setSleepEnabled(bool on) { sleepEnabled_ = on; }

    // Substepping: split each step into N sub-steps for stiff systems
    // (stiff springs, dense stacks, fast collisions). 1 = no substepping.
    void setSubsteps(int n) { substeps_ = n < 1 ? 1 : n; }
    int substeps() const { return substeps_; }

    // Accumulated-normal-impulse unload threshold: separating velocities
    // above this unload excess accumulated impulse (hard landings); below it
    // the accumulated impulse is maintained so loaded stacks stay supported.
    void setUnloadThreshold(float v) { unloadThreshold_ = v; }
    float unloadThreshold() const { return unloadThreshold_; }

    // Velocity-solver iteration count per step. More iterations = taller,
    // stiffer stacks and resting contacts; costs more CPU. Default 8.
    void setSolverIterations(int n) { solverIterations_ = n < 1 ? 1 : n; }
    int solverIterations() const { return solverIterations_; }

    // Bounce threshold: below this approach velocity, restitution is
    // treated as 0 (perfectly inelastic). Prevents persistent micro-bounces
    // that prevent bodies from settling to sleep. Box2D/Bullet/Jolt use
    // this technique. Default 0.5 (m/s).
    void setBounceThreshold(float v) { bounceThreshold_ = v; }
    float bounceThreshold() const { return bounceThreshold_; }

    // Linear velocity damping: applied each substep to gradually bleed
    // off residual velocity so bodies come to rest more reliably.
    // 0 = no damping, 1 = full damping (velocity zeroed each step).
    void setLinearDamping(float d) { linearDamping_ = d; }
    float linearDamping() const { return linearDamping_; }

    // Angular velocity damping: applied each substep to bleed off rotational
    // energy. Helps rotating stacks and free-spinning bodies settle to sleep.
    // 0 = no damping, 1 = full damping. Applied in addition to per-body
    // angularDamping (both are combined: 1-damp_world * (1-damp_body)).
    void setAngularDamping(float d) { angularDamping_ = d; }
    float angularDamping() const { return angularDamping_; }

    // Speculative CCD margin: extra clearance (in meters) added when
    // sweeping a body for CCD. A small margin prevents flickering at
    // the exact moment of contact. Default 0.01.
    void setCcdMargin(float m) { ccdMargin_ = m; }
    float ccdMargin() const { return ccdMargin_; }

    // ---- Constraints / joints (Step 20 gap-fill) ----------------------
    // The world solves registered constraints inside the substep loop (after
    // forces are applied, before integration), so springs benefit from
    // substepping and position-correction joints stay tight. Solvers are
    // type-erased (a std::function + a Joint* tag) so this header never
    // needs the complete Joint type. The CALLER owns joint lifetimes; keep
    // a joint alive while it is registered. Use addJoint()/removeJoint()
    // from Constraints.h (which has the complete type).
    struct Solver {
        Joint* joint = nullptr;                 // tag for removal (non-owning)
        std::function<void(PhysicsWorld&)> fn;  // the solve routine
    };
    void addSolver(Joint* joint, std::function<void(PhysicsWorld&)> fn) {
        solvers_.push_back(Solver{joint, std::move(fn)});
    }
    void removeSolver(Joint* joint) {
        solvers_.erase(
            std::remove_if(solvers_.begin(), solvers_.end(),
                           [joint](const Solver& s) { return s.joint == joint; }),
            solvers_.end());
    }
    std::size_t solverCount() const { return solvers_.size(); }
    void clearSolvers() { solvers_.clear(); }

    // Contact event listener — fired when two bodies touch. Use for gameplay
    // hooks (footsteps, weapon impacts, triggers). `a`/`b` are the bodies,
    // `c` the contact. May be called multiple times per pair per step.
    std::function<void(RigidBody&, RigidBody&, const Contact&)> onContact;

    // Create a body from a single collider (backward-compatible convenience).
    uint32_t createBody(const Collider& collider, const fm::Vec3& position,
                        float mass = 1.0f, bool isStatic = false) {
        RigidBody body;
        body.id = nextId_++;
        body.shapes.push_back(Shape{collider, fm::Vec3(0, 0, 0),
                                    fm::Quat::identity()});
        body.position = position;
        body.setMass(mass);
        body.setMode(isStatic ? RigidBody::Mode::Static
                              : RigidBody::Mode::Dynamic);
        body.computeInertia();
        refreshAABBs(body);
        bodies_.push_back(body);
        return body.id;
    }

    // Create a body with compound shapes.
    uint32_t createCompoundBody(const std::vector<Shape>& shapes,
                                const fm::Vec3& position, float mass = 1.0f,
                                bool isStatic = false) {
        RigidBody body;
        body.id = nextId_++;
        body.shapes = shapes;
        body.position = position;
        body.setMass(mass);
        body.setMode(isStatic ? RigidBody::Mode::Static
                              : RigidBody::Mode::Dynamic);
        body.computeInertia();
        refreshAABBs(body);
        bodies_.push_back(body);
        return body.id;
    }

    void removeBody(uint32_t id) {
        auto it = std::find_if(bodies_.begin(), bodies_.end(),
                               [id](const RigidBody& b) { return b.id == id; });
        if (it == bodies_.end()) return;
        bodies_.erase(it);
        // Remove all manifold cache entries involving this body — stale
        // manifolds would otherwise apply warm-start impulses to ghost
        // bodies, corrupting the solver state.
        std::vector<uint64_t> stale;
        for (const auto& [key, _] : manifolds_) {
            if (pairKey(id, id) == key) continue;
            uint32_t a = static_cast<uint32_t>(key & 0xFFFFFFFF);
            uint32_t b = static_cast<uint32_t>(key >> 32);
            if (a == id || b == id) stale.push_back(key);
        }
        for (uint64_t key : stale) manifolds_.erase(key);
    }

    RigidBody* body(uint32_t id) {
        for (auto& b : bodies_)
            if (b.id == id) return &b;
        return nullptr;
    }
    const RigidBody* body(uint32_t id) const {
        for (const auto& b : bodies_)
            if (b.id == id) return &b;
        return nullptr;
    }

    size_t bodyCount() const { return bodies_.size(); }
    const std::vector<RigidBody>& bodies() const { return bodies_; }

    // One simulation step. Runs `substeps_` sub-steps for stiff-system
    // stability; each sub-step integrates, broadphases, narrowphases with
    // warm-started manifolds, and resolves.
    void step(float dt) {
        float subDt = dt / static_cast<float>(substeps_);
        for (int sub = 0; sub < substeps_; ++sub) {
            // Solve constraints/joints: adds forces (springs) and applies
            // position correction. Solvers are type-erased (std::function)
            // so this header does not need the complete Joint type (defined
            // in Constraints.h). Done before integration so spring forces and
            // position corrections are integrated in this substep.
            for (auto& solv : solvers_) solv.fn(*this);

            integrate(subDt);

            // Clear forces AFTER integration so they do not accumulate across
            // substeps (a latent bug that over-applied gravity when
            // substeps > 1). User/joint forces applied before step() are
            // integrated this substep, then cleared for the next.
            for (auto& b : bodies_) b.clearForces();

            // Broadphase over world AABBs.
            auto pairs = broadphase(bodies_);

            // Narrowphase + resolution. The velocity solver runs
            // `solverIterations_` passes (warm start on the first) for stack
            // and resting-contact stability; tune up for tall stacks.
            for (int pass = 0; pass < solverIterations_; ++pass) {
                for (const auto& [ia, ib] : pairs) {
                    RigidBody& a = bodies_[ia];
                    RigidBody& b = bodies_[ib];
                    if (a.sleeping && b.sleeping) continue;
                    if (!bodyAABBOverlaps(a, b)) continue;
                    // Collision filtering.
                    if (!a.canCollideWith(b)) continue;
                    // Wake a sleeping body only if the other body is moving
                    // (a resting body in continuous contact must not keep
                    // resetting its own sleep timer).
                    float speedA = a.velocity.length() + a.angularVelocity.length();
                    float speedB = b.velocity.length() + b.angularVelocity.length();
                    if (a.sleeping) {
                        if (speedB < 0.1f) continue;
                        a.wake();
                    }
                    if (b.sleeping) {
                        if (speedA < 0.1f) continue;
                        b.wake();
                    }
                    Contact contact;
                    if (phys::detect(a, b, contact)) {
                        // Reuse the cached manifold for this pair (warm start
                        // applied only on the first pass).
                        uint64_t key = pairKey(a.id, b.id);
                        Manifold& m = manifolds_[key];
                        phys::resolveContact(a, b, contact, m, pass == 0,
                                             unloadThreshold_,
                                             bounceThreshold_);
                        // Fire contact event once per pair per substep (pass 0).
                        if (pass == 0 && onContact) onContact(a, b, contact);
                        refreshAABBs(a);
                        refreshAABBs(b);
                    } else {
                        // No contact this frame: drop the cached manifold.
                        uint64_t key = pairKey(a.id, b.id);
                        manifolds_.erase(key);
                    }
                }
            }
        }

        // (CCD is handled inside integrate() by clamping displacement.)

        for (auto& b : bodies_) b.clearForces();
        updateSleep(dt);
    }

    // Fixed-timestep driver with accumulator.
    void update(float deltaSeconds, float fixedDt = 1.0f / 60.0f,
                int maxSteps = 5) {
        accumulator_ += deltaSeconds;
        int steps = 0;
        while (accumulator_ >= fixedDt && steps < maxSteps) {
            step(fixedDt);
            accumulator_ -= fixedDt;
            ++steps;
        }
        if (steps == maxSteps) accumulator_ = 0.0f;
    }

    // ------------------------------------------------------------------
    // Raycast against all bodies. Returns the closest hit. `excludeBody`
    // skips one body (used by CCD so a body does not hit itself).
    RayHit raycast(const fm::Vec3& origin, const fm::Vec3& direction,
                   float maxDistance = 1e30f,
                   uint32_t excludeBody = 0) const {
        RayHit best;
        fm::Vec3 dir = direction.normalized();
        for (const auto& body : bodies_) {
            if (body.id == excludeBody) continue;
            for (const auto& shape : body.shapes) {
                fm::Vec3 center;
                fm::Quat orient;
                shape.worldTransform(body.position, body.orientation, center,
                                     orient);
                const Collider& c = shape.collider;
                float tHit = 1e30f;
                fm::Vec3 hitPoint, hitNormal;
                bool hit = false;

                if (c.type == Collider::Type::Sphere) {
                    hit = raySphere(origin, dir, center, c.radius, tHit,
                                    hitPoint, hitNormal);
                } else if (c.type == Collider::Type::Box) {
                    hit = rayOBB(origin, dir, center, orient, c.halfExtents,
                                 tHit, hitPoint, hitNormal);
                } else if (c.type == Collider::Type::ConvexHull) {
                    hit = rayConvexHull(origin, dir, center, orient, c,
                                        tHit, hitPoint, hitNormal);
                } else { // Capsule
                    hit = rayCapsule(origin, dir, center, orient, c.radius,
                                     c.halfHeight, tHit, hitPoint, hitNormal);
                }
                if (hit && tHit < best.distance && tHit <= maxDistance) {
                    best.hit = true;
                    best.distance = tHit;
                    best.bodyId = body.id;
                    best.point = hitPoint;
                    best.normal = hitNormal;
                }
            }
        }
        return best;
    }

    // Sphere cast: move a sphere along a ray, return first contact.
    RayHit sphereCast(const fm::Vec3& center, float radius,
                      const fm::Vec3& direction, float maxDistance = 1e30f) {
        // Sample along the ray; find the earliest step where the moving
        // sphere overlaps a shape. (Discrete swept sampling is robust for
        // gameplay and avoids full analytic sweep complexity.)
        fm::Vec3 dir = direction.normalized();
        RayHit best;
        float step = std::max(radius * 0.5f, 0.01f);
        for (float t = 0.0f; t <= maxDistance; t += step) {
            fm::Vec3 pos = center + dir * t;
            Contact c;
            for (const auto& body : bodies_) {
                for (const auto& shape : body.shapes) {
                    fm::Vec3 sc;
                    fm::Quat so;
                    shape.worldTransform(body.position, body.orientation, sc,
                                         so);
                    const Collider& col = shape.collider;
                    if (col.type == Collider::Type::Sphere) {
                        if (phys::sphereSphere(pos, radius, sc, col.radius, c)) {
                            if (t < best.distance) {
                                best.hit = true;
                                best.distance = t;
                                best.bodyId = body.id;
                                best.point = c.point;
                                best.normal = c.normal;
                            }
                        }
                    } else if (col.type == Collider::Type::Box) {
                        if (phys::sphereOBB(pos, radius, sc, so,
                                            col.halfExtents, c)) {
                            if (t < best.distance) {
                                best.hit = true;
                                best.distance = t;
                                best.bodyId = body.id;
                                best.point = c.point;
                                best.normal = c.normal;
                            }
                        }
                    } else {
                        if (phys::capsuleSphere(sc, so, col.radius,
                                                col.halfHeight, pos, radius,
                                                c)) {
                            if (t < best.distance) {
                                best.hit = true;
                                best.distance = t;
                                best.bodyId = body.id;
                                best.point = c.point;
                                best.normal = c.normal;
                            }
                        }
                    }
                }
            }
            if (best.hit) break;
        }
        return best;
    }

    // AABB spatial query: return all bodies whose combined AABB overlaps the
    // given world-space box. Cheap broadphase filter for gameplay queries.
    std::vector<uint32_t> queryAABB(const fm::Vec3& min, const fm::Vec3& max) const {
        std::vector<uint32_t> result;
        for (const auto& b : bodies_) {
            fm::Vec3 mn = bodyAABBMin(b), mx = bodyAABBMax(b);
            if (mn.x <= max.x && mx.x >= min.x && mn.y <= max.y &&
                mx.y >= min.y && mn.z <= max.z && mx.z >= min.z)
                result.push_back(b.id);
        }
        return result;
    }

private:
    // Refresh a body's shape AABBs (stored on the first shape for broadphase
    // uses a combined bounds). We keep per-shape AABBs on each shape.
    static void refreshAABBs(RigidBody& body) {
        for (auto& s : body.shapes) {
            fm::Vec3 center;
            fm::Quat orient;
            s.worldTransform(body.position, body.orientation, center, orient);
            s.collider.computeAABB(center, orient);
        }
    }

    // Combined AABB across all shapes of a body.
    static fm::Vec3 bodyAABBMin(const RigidBody& b) {
        fm::Vec3 mn = b.shapes[0].collider.aabbMin;
        for (size_t i = 1; i < b.shapes.size(); ++i) {
            mn = fm::Vec3(std::min(mn.x, b.shapes[i].collider.aabbMin.x),
                          std::min(mn.y, b.shapes[i].collider.aabbMin.y),
                          std::min(mn.z, b.shapes[i].collider.aabbMin.z));
        }
        return mn;
    }
    static fm::Vec3 bodyAABBMax(const RigidBody& b) {
        fm::Vec3 mx = b.shapes[0].collider.aabbMax;
        for (size_t i = 1; i < b.shapes.size(); ++i) {
            mx = fm::Vec3(std::max(mx.x, b.shapes[i].collider.aabbMax.x),
                          std::max(mx.y, b.shapes[i].collider.aabbMax.y),
                          std::max(mx.z, b.shapes[i].collider.aabbMax.z));
        }
        return mx;
    }

    // Quick overlap between two bodies' combined AABBs.
    static bool bodyAABBOverlaps(const RigidBody& a, const RigidBody& b) {
        fm::Vec3 amn = bodyAABBMin(a), amx = bodyAABBMax(a);
        fm::Vec3 bmn = bodyAABBMin(b), bmx = bodyAABBMax(b);
        return amn.x <= bmx.x && amx.x >= bmn.x && amn.y <= bmx.y &&
               amx.y >= bmn.y && amn.z <= bmx.z && amx.z >= bmn.z;
    }

    // Stable 64-bit key for a body pair (id ordering normalized).
    static uint64_t pairKey(uint32_t idA, uint32_t idB) {
        uint32_t lo = idA < idB ? idA : idB;
        uint32_t hi = idA < idB ? idB : idA;
        return (static_cast<uint64_t>(lo) << 32) | hi;
    }

    // Integration: linear + angular, gravity, kinematic motion.
    void integrate(float dt) {
        for (auto& b : bodies_) {
            if (b.mode == RigidBody::Mode::Kinematic) {
                b.position += b.velocity * dt;
                // Kinematic orientation advance (optional, from angular vel).
                if (b.angularVelocity.lengthSq() > 1e-12f) {
                    fm::Vec3 axis = b.angularVelocity.normalized();
                    float angle = b.angularVelocity.length() * dt;
                    fm::Quat dq = fm::Quat::fromAxisAngle(axis, angle);
                    b.orientation = (dq * b.orientation).normalized();
                }
                refreshAABBs(b);
                continue;
            }
            if (b.mode == RigidBody::Mode::Static) continue;
            if (b.sleeping) continue;

            b.force += gravity_ * b.mass;
            // Linear (semi-implicit Euler).
            b.velocity += b.force * b.invMass * dt;
            // Linear velocity damping: world-level, bleeds off residual
            // velocity so bodies settle to rest more reliably.
            if (linearDamping_ > 0.0f)
                b.velocity *= (1.0f - linearDamping_);
            // Angular velocity damping: world + per-body combined.
            // Prevents rotating stacks from spinning forever.
            if (angularDamping_ > 0.0f || b.angularDamping > 0.0f) {
                float angFactor = (1.0f - angularDamping_) *
                                  (1.0f - b.angularDamping);
                b.angularVelocity *= angFactor;
            }
            // Max linear velocity clamp: prevents instability from
            // explosive impulses (NaN/inf) and unbounded fall speed.
            if (b.maxLinearVelocity > 0.0f) {
                float speed = b.velocity.length();
                if (speed > b.maxLinearVelocity) {
                    b.velocity = b.velocity * (b.maxLinearVelocity / speed);
                }
            }
            // CCD: clamp the displacement so the body cannot tunnel through
            // a shape in one step. Sweep along the velocity and stop at the
            // first contact (leaving a radius of clearance + margin).
            // Per-body CCD overrides the world setting.
            bool ccdOn = ccd_ && b.ccdEnabled;
            fm::Vec3 disp = b.velocity * dt;
            if (ccdOn && disp.length() > estimateRadius(b) + ccdMargin_) {
                fm::Vec3 dir = b.velocity.normalized();
                RayHit hit = raycast(b.position, dir, disp.length(), b.id);
                if (hit.hit) {
                    float clearance = hit.distance - estimateRadius(b) - ccdMargin_;
                    if (clearance < 0.0f) clearance = 0.0f;
                    disp = dir * clearance;
                }
            }
            b.position += disp;
            // Angular.
            // dq/dt = 0.5 * omega * q  ->  integrate orientation.
            fm::Vec3 localTorque =
                b.orientation.conjugate().rotate(b.torque);
            fm::Vec3 localOmega =
                b.orientation.conjugate().rotate(b.angularVelocity);
            localOmega += fm::Vec3(localTorque.x * b.invInertiaLocal.x,
                                   localTorque.y * b.invInertiaLocal.y,
                                   localTorque.z * b.invInertiaLocal.z) * dt;
            b.angularVelocity = b.orientation.rotate(localOmega);
            if (b.angularVelocity.lengthSq() > 1e-12f) {
                fm::Vec3 axis = b.angularVelocity.normalized();
                float angle = b.angularVelocity.length() * dt;
                fm::Quat dq = fm::Quat::fromAxisAngle(axis, angle);
                b.orientation = (dq * b.orientation).normalized();
            }
            refreshAABBs(b);
        }
    }

public:
    // Estimates the collision radius of a body (max distance from COM to
    // any point on any shape). Used by CCD to determine when sweeping is
    // needed. Public for editor/debug tools.
    static float estimateRadius(const RigidBody& b) {
        float maxR = 0.0f;
        for (const auto& s : b.shapes) {
            const Collider& c = s.collider;
            float r = 0.0f;
            if (c.type == Collider::Type::Sphere) r = c.radius;
            else if (c.type == Collider::Type::Capsule)
                r = std::max(c.radius, c.halfHeight);
            else if (c.type == Collider::Type::ConvexHull) {
                for (const auto& v : c.hullVertices)
                    r = std::max(r, v.length());
            } else { // Box
                fm::Vec3 h = c.halfExtents;
                r = std::max({h.x, h.y, h.z});
            }
            // Offset from body origin to shape center adds to the radius.
            fm::Vec3 off = s.localOffset;
            r += off.length();
            maxR = std::max(maxR, r);
        }
        return maxR > 0.0f ? maxR : 0.5f;
    }

private:
    // Broadphase: uniform spatial grid over combined body AABBs.
    static std::vector<std::pair<int, int>> broadphase(
        const std::vector<RigidBody>& bodies) {
        std::vector<std::pair<int, int>> pairs;
        if (bodies.size() < 2) return pairs;

        fm::Vec3 worldMin = bodyAABBMin(bodies[0]);
        fm::Vec3 worldMax = bodyAABBMax(bodies[0]);
        for (size_t i = 1; i < bodies.size(); ++i) {
            worldMin = fm::Vec3(std::min(worldMin.x, bodyAABBMin(bodies[i]).x),
                                std::min(worldMin.y, bodyAABBMin(bodies[i]).y),
                                std::min(worldMin.z, bodyAABBMin(bodies[i]).z));
            worldMax = fm::Vec3(std::max(worldMax.x, bodyAABBMax(bodies[i]).x),
                                std::max(worldMax.y, bodyAABBMax(bodies[i]).y),
                                std::max(worldMax.z, bodyAABBMax(bodies[i]).z));
        }
        fm::Vec3 extents = worldMax - worldMin;
        float maxExtent = std::max({extents.x, extents.y, extents.z});
        maxExtent = std::max(maxExtent, 1e-3f);
        // Adaptive cell size: use the average body radius as the base,
        // scaled to cover ~8 cells across the world extent. This gives
        // better distribution than a fixed fraction of the total extent,
        // especially when bodies are clustered or widely spread.
        float avgRadius = 0.0f;
        for (const auto& bd : bodies) {
            avgRadius += estimateRadius(bd);
        }
        avgRadius = bodies.empty() ? 1.0f : avgRadius / bodies.size();
        avgRadius = std::max(avgRadius, 0.5f);
        float cellSize = std::max(maxExtent / 8.0f, avgRadius);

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
            grid[cellIndex(x, y, z)].push_back(bodyIdx);
        };

        for (size_t i = 0; i < bodies.size(); ++i) {
            fm::Vec3 mn = bodyAABBMin(bodies[i]);
            fm::Vec3 mx = bodyAABBMax(bodies[i]);
            int x0 = static_cast<int>((mn.x - worldMin.x) / cellSize);
            int x1 = static_cast<int>((mx.x - worldMin.x) / cellSize);
            int y0 = static_cast<int>((mn.y - worldMin.y) / cellSize);
            int y1 = static_cast<int>((mx.y - worldMin.y) / cellSize);
            int z0 = static_cast<int>((mn.z - worldMin.z) / cellSize);
            int z1 = static_cast<int>((mx.z - worldMin.z) / cellSize);
            for (int x = x0; x <= x1; ++x)
                for (int y = y0; y <= y1; ++y)
                    for (int z = z0; z <= z1; ++z)
                        addCell(x, y, z, static_cast<int>(i));
        }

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

    void updateSleep(float dt) {
        if (!sleepEnabled_) return;
        for (auto& b : bodies_) {
            if (!b.isDynamic()) continue;
            float linSpeed = b.velocity.length();
            float angSpeed = b.angularVelocity.length();
            if (linSpeed < 0.05f && angSpeed < 0.05f) {
                ++b.sleepTimer;
                if (b.sleepTimer > 60) {
                    b.sleeping = true;
                    // Zero out velocities on sleep to prevent jitter when
                    // the body is woken by a nearby collision.
                    b.velocity = fm::Vec3(0, 0, 0);
                    b.angularVelocity = fm::Vec3(0, 0, 0);
                }
            } else {
                b.sleepTimer = 0;
                b.sleeping = false;
            }
        }
    }

    // Ray vs sphere.
    static bool raySphere(const fm::Vec3& ro, const fm::Vec3& rd,
                          const fm::Vec3& center, float radius, float& tOut,
                          fm::Vec3& pOut, fm::Vec3& nOut) {
        fm::Vec3 oc = ro - center;
        float b = oc.dot(rd);
        float c = oc.dot(oc) - radius * radius;
        float h = b * b - c;
        if (h < 0.0f) return false;
        h = std::sqrt(h);
        float t = -b - h;
        if (t < 0.0f) t = -b + h;
        if (t < 0.0f) return false;
        tOut = t;
        pOut = ro + rd * t;
        nOut = (pOut - center).normalized();
        return true;
    }

    // Ray vs OBB (transform ray to box local space, slab test).
    static bool rayOBB(const fm::Vec3& ro, const fm::Vec3& rd,
                       const fm::Vec3& center, const fm::Quat& orient,
                       const fm::Vec3& half, float& tOut, fm::Vec3& pOut,
                       fm::Vec3& nOut) {
        fm::Quat inv = orient.conjugate();
        fm::Vec3 lro = inv.rotate(ro - center);
        fm::Vec3 lrd = inv.rotate(rd);
        float tmin = 0.0f, tmax = 1e30f;
        int axis = -1;
        float sign = 1.0f;
        auto slab = [&](int a, float lo, float hi) -> bool {
            float d = (a == 0) ? lrd.x : (a == 1) ? lrd.y : lrd.z;
            float p = (a == 0) ? lro.x : (a == 1) ? lro.y : lro.z;
            if (std::abs(d) < 1e-9f) return p >= lo && p <= hi;
            float t1 = (lo - p) / d;
            float t2 = (hi - p) / d;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tmin) { tmin = t1; axis = a; sign = d > 0 ? -1.0f : 1.0f; }
            if (t2 < tmax) tmax = t2;
            return tmin <= tmax && tmax >= 0.0f;
        };
        if (!slab(0, -half.x, half.x)) return false;
        if (!slab(1, -half.y, half.y)) return false;
        if (!slab(2, -half.z, half.z)) return false;
        if (tmax < 0.0f) return false;
        float t = tmin < 0.0f ? 0.0f : tmin;
        tOut = t;
        pOut = ro + rd * t;
        fm::Vec3 localN(0, 0, 0);
        if (axis == 0) localN = fm::Vec3(sign, 0, 0);
        else if (axis == 1) localN = fm::Vec3(0, sign, 0);
        else localN = fm::Vec3(0, 0, sign);
        nOut = orient.rotate(localN);
        return true;
    }

    // Ray vs capsule = min distance between ray and capsule segment.
    static bool rayCapsule(const fm::Vec3& ro, const fm::Vec3& rd,
                           const fm::Vec3& center, const fm::Quat& orient,
                           float radius, float halfHeight, float& tOut,
                           fm::Vec3& pOut, fm::Vec3& nOut) {
        fm::Vec3 p0 = phys::capsuleEndpoint(center, orient, halfHeight, true);
        fm::Vec3 p1 = phys::capsuleEndpoint(center, orient, halfHeight, false);
        // Closest points between ray (ro + t*rd, t>=0) and segment [p0,p1].
        fm::Vec3 d1 = rd;
        fm::Vec3 d2 = p1 - p0;
        fm::Vec3 r = p0 - ro;
        float a = d1.dot(d1);
        float e = d1.dot(d2);
        float f = d1.dot(r);
        float c = d2.dot(d2);
        float g = d2.dot(r);
        float denom = a * c - e * e;
        float s, t;
        if (std::abs(denom) > 1e-12f) {
            s = std::clamp((e * f - c * g) / denom, 0.0f, 1.0f);
        } else {
            s = 0.0f;
        }
        t = (e * s + f) / a;
        if (t < 0.0f) {
            t = 0.0f;
            s = std::clamp(-g / c, 0.0f, 1.0f);
        }
        fm::Vec3 closestOnRay = ro + d1 * t;
        fm::Vec3 closestOnSeg = p0 + d2 * s;
        fm::Vec3 diff = closestOnSeg - closestOnRay;
        float dist = diff.length();
        if (dist > radius) return false;
        tOut = t;
        pOut = closestOnRay;
        nOut = dist > 1e-9f ? diff / dist : fm::Vec3(0, 1, 0);
        return true;
    }

    // Ray vs convex hull. Transforms the ray into the hull's local space,
    // slabs against the hull AABB for a t-range, then binary-searches the
    // entry point using a GJK point-in-hull test.
    static bool rayConvexHull(const fm::Vec3& ro, const fm::Vec3& rd,
                              const fm::Vec3& center, const fm::Quat& orient,
                              const Collider& c, float& tOut, fm::Vec3& pOut,
                              fm::Vec3& nOut) {
        fm::Quat inv = orient.conjugate();
        fm::Vec3 lro = inv.rotate(ro - center);
        fm::Vec3 lrd = inv.rotate(rd);
        // Local AABB of the hull.
        fm::Vec3 mn = c.hullVertices[0], mx = mn;
        for (const auto& v : c.hullVertices) {
            mn = fm::Vec3(std::min(mn.x, v.x), std::min(mn.y, v.y),
                          std::min(mn.z, v.z));
            mx = fm::Vec3(std::max(mx.x, v.x), std::max(mx.y, v.y),
                          std::max(mx.z, v.z));
        }
        float tmin = 0.0f, tmax = 1e30f;
        for (int a = 0; a < 3; ++a) {
            float d = (a == 0) ? lrd.x : (a == 1) ? lrd.y : lrd.z;
            float p = (a == 0) ? lro.x : (a == 1) ? lro.y : lro.z;
            float lo = (a == 0) ? mn.x : (a == 1) ? mn.y : mn.z;
            float hi = (a == 0) ? mx.x : (a == 1) ? mx.y : mx.z;
            if (std::abs(d) < 1e-9f) {
                if (p < lo || p > hi) return false;
            } else {
                float t1 = (lo - p) / d, t2 = (hi - p) / d;
                if (t1 > t2) std::swap(t1, t2);
                if (t1 > tmin) tmin = t1;
                if (t2 < tmax) tmax = t2;
            }
        }
        if (tmin > tmax || tmax < 0.0f) return false;

        // Point-in-hull test in local space (hull centered at origin).
        auto extreme = [&](const fm::Vec3& d) {
            fm::Vec3 best = c.hullVertices[0];
            float bd = best.dot(d);
            for (size_t i = 1; i < c.hullVertices.size(); ++i) {
                float dd = c.hullVertices[i].dot(d);
                if (dd > bd) { bd = dd; best = c.hullVertices[i]; }
            }
            return best;
        };
        auto pointInHull = [&](const fm::Vec3& lp) {
            auto sa = [&](const fm::Vec3& d) { return extreme(d); };
            auto sb = [&](const fm::Vec3&) { return lp; };
            std::vector<fm::Vec3> simplex;
            return phys::gjkCollide(sa, sb, simplex);
        };

        auto localNormal = [&](const fm::Vec3& lp) {
            fm::Vec3 dirl = lp.lengthSq() > 1e-12f ? lp.normalized()
                                                   : fm::Vec3(0, 1, 0);
            fm::Vec3 sup = extreme(dirl);
            fm::Vec3 nl = sup - lp;
            if (nl.lengthSq() < 1e-12f) nl = dirl;
            else nl = nl.normalized();
            return orient.rotate(nl);
        };

        if (pointInHull(lro)) {
            tOut = 0.0f; pOut = ro; nOut = localNormal(lro);
            return true;
        }
        float tEnter = std::max(tmin, 0.0f);
        if (tEnter > tmax) return false;
        float lo = tEnter, hi = tmax;
        for (int i = 0; i < 28; ++i) {
            float mid = (lo + hi) * 0.5f;
            fm::Vec3 lp = lro + lrd * mid;
            if (pointInHull(lp)) hi = mid; else lo = mid;
        }
        float t = hi;
        if (t > 1e29f) return false;
        tOut = t;
        pOut = ro + rd * t;
        nOut = localNormal(lro + lrd * t);
        return true;
    }

    std::vector<RigidBody> bodies_;
    // Collision event callback: called when two bodies start/stop colliding.
    using CollisionCallback = std::function<void(uint32_t bodyA, uint32_t bodyB,
                                                  bool started)>;
    void setCollisionCallback(CollisionCallback cb) {
        collisionCallback_ = std::move(cb);
    }

    uint32_t nextId_ = 1;
    fm::Vec3 gravity_;
    bool ccd_ = false;
    bool sleepEnabled_ = true;
    int substeps_ = 1;
    int solverIterations_ = 8;
    std::vector<Solver> solvers_;
    float unloadThreshold_ = 0.5f;
    float bounceThreshold_ = 0.5f;
    float linearDamping_ = 0.0f;
    float angularDamping_ = 0.0f;
    float ccdMargin_ = 0.01f;
    float accumulator_ = 0.0f;

    // Warm-start manifold cache, keyed by normalized body-pair id.
    std::unordered_map<uint64_t, Manifold> manifolds_;
    CollisionCallback collisionCallback_;
};

} // namespace fm
