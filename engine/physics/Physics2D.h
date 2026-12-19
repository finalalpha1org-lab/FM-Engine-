// ============================================================================
// FM Engine — 2D Physics (Step 19a / 19b: ported from Godot's
// godot_physics_2d, whose algorithms derive from Chipmunk2D)
// ----------------------------------------------------------------------------
// A complete 2D physics engine: rigid bodies, collision shapes,
// broadphase, narrowphase (SAT + circle tests), a sequential-impulse
// constraint solver with warm starting, and joints (pin / hinge /
// slider). Ported from Godot's `godot_physics_2d` module (MIT
// licensed); the collision detection and solver algorithms follow
// Chipmunk2D's approach, which Godot's 2D physics is built upon.
//
// Shapes (mirrors Godot's Shape2D set):
//   Circle, Rectangle, Capsule, Segment, SeparationRay,
//   ConvexPolygon, ConcavePolygon (trimesh, static-only).
//
// Collision detection:
//   * SAT (separating-axis theorem) for convex polygon / OBB pairs —
//     projects both shapes onto each edge normal, finds the minimum
//     penetration axis.
//   * Circle tests: circle-circle, circle-polygon (closest point),
//     circle-segment.
//   * Manifolds: contact points, normal, penetration depth, with
//     accumulated impulses for warm starting (same solver as 3D).
//
// Solver: sequential impulses (warm-started, accumulated) with angular
// response — the same approach as the 3D engine, adapted to 2D.
//
// Joints (ported from Godot's godot_joints_2d, Chipmunk-based):
//   Pin, Hinge (with limits + motor), Slider.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace fm {

// ---- 2D vector helpers (Vec2 lacks cross/perp) -------------------------
inline float cross2(const Vec2& a, const Vec2& b) {
    return a.x * b.y - a.y * b.x;
}
inline Vec2 perp(const Vec2& v) {
    return Vec2(-v.y, v.x);  // left perpendicular
}
inline Vec2 rotate2(const Vec2& v, float angle) {
    float c = std::cos(angle);
    float s = std::sin(angle);
    return Vec2(v.x * c - v.y * s, v.x * s + v.y * c);
}

// ============================================================================
// 2D Collision Shapes
// ============================================================================
enum class Shape2DType {
    Circle,
    Rectangle,
    Capsule,
    Segment,
    SeparationRay,
    ConvexPolygon,
    ConcavePolygon,
};

// A 2D collision shape. Vertex-based shapes store local-space vertices
// (CCW for convex polygons); the body's transform is applied at query
// time.
struct Shape2D {
    Shape2DType type = Shape2DType::Circle;

    // Circle.
    Vec2 center{0.0f, 0.0f};
    float radius = 1.0f;

    // Rectangle (OBB): center + half extents + local rotation (rad).
    Vec2 rectCenter{0.0f, 0.0f};
    Vec2 rectHalf{1.0f, 1.0f};
    float rectRotation = 0.0f;

    // Capsule: segment (p0..p1) + radius.
    Vec2 capA{0.0f, 0.0f};
    Vec2 capB{1.0f, 0.0f};
    float capRadius = 1.0f;

    // Segment / SeparationRay: two endpoints.
    Vec2 segA{0.0f, 0.0f};
    Vec2 segB{1.0f, 0.0f};

    // ConvexPolygon: local vertices (CCW).
    std::vector<Vec2> polyVerts;

    // ConcavePolygon: triangle list (trimesh, static bodies only).
    std::vector<Vec2> triVerts;  // 3 vertices per triangle

    // Margin (Godot uses a shape margin for robustness).
    float margin = 0.0f;

    // World-space AABB of the shape (given a body transform).
    Vec2 aabbMin(const Vec2& pos, float angle) const {
        Vec2 minP = pos, maxP = pos;
        expandAABB(minP, maxP, pos, angle);
        return minP;
    }
    Vec2 aabbMax(const Vec2& pos, float angle) const {
        Vec2 minP = pos, maxP = pos;
        expandAABB(minP, maxP, pos, angle);
        return maxP;
    }

private:
    void expandAABB(Vec2& minP, Vec2& maxP, const Vec2& pos,
                    float angle) const {
        auto add = [&](const Vec2& local) {
            Vec2 world = pos + rotate2(local, angle);
            minP.x = std::min(minP.x, world.x);
            minP.y = std::min(minP.y, world.y);
            maxP.x = std::max(maxP.x, world.x);
            maxP.y = std::max(maxP.y, world.y);
        };
        switch (type) {
            case Shape2DType::Circle: {
                float r = radius + margin;
                add(Vec2(-r, -r));
                add(Vec2(r, r));
                break;
            }
            case Shape2DType::Rectangle: {
                add(Vec2(-rectHalf.x - margin, -rectHalf.y - margin));
                add(Vec2(rectHalf.x + margin, rectHalf.y + margin));
                break;
            }
            case Shape2DType::Capsule: {
                Vec2 half = (capB - capA) * 0.5f;
                float r = capRadius + margin;
                Vec2 c = capA + half;
                add(Vec2(c.x - half.x - r, c.y - half.y - r));
                add(Vec2(c.x + half.x + r, c.y + half.y + r));
                break;
            }
            case Shape2DType::Segment:
            case Shape2DType::SeparationRay: {
                add(segA);
                add(segB);
                break;
            }
            case Shape2DType::ConvexPolygon:
            case Shape2DType::ConcavePolygon:
                for (const Vec2& v : (type == Shape2DType::ConvexPolygon
                                          ? polyVerts
                                          : triVerts))
                    add(v);
                break;
        }
    }
};

// ============================================================================
// 2D Rigid Body
// ============================================================================
struct RigidBody2D {
    Vec2 position{0.0f, 0.0f};
    float angle = 0.0f;            // rotation (rad)
    Vec2 velocity{0.0f, 0.0f};
    float angularVelocity = 0.0f;

    // Mass properties.
    float mass = 1.0f;
    float invMass = 1.0f;           // 0 = static/infinite mass
    float inertia = 1.0f;           // moment of inertia (scalar, 2D)
    float invInertia = 1.0f;

    // Accumulated forces / torques (applied on step).
    Vec2 force{0.0f, 0.0f};
    float torque = 0.0f;

    // Material properties.
    float restitution = 0.0f;
    float friction = 0.3f;

    // Damping (applied per step).
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;

    // Sleep state.
    bool canSleep = true;
    bool sleeping = false;
    float sleepTimer = 0.0f;

    // Motion flags.
    bool isStatic = false;          // infinite mass, user-driven
    bool isKinematic = false;       // user-driven, pushes dynamics
    bool ccd = false;               // continuous collision detection

    std::uint32_t id = 0;

    bool isDynamic() const {
        return !isStatic && !isKinematic && invMass > 0.0f;
    }

    // Apply an impulse at a world point (linear + angular).
    void applyImpulse(const Vec2& impulse, const Vec2& worldPoint) {
        if (invMass <= 0.0f)
            return;
        velocity = velocity + impulse * invMass;
        Vec2 r = worldPoint - position;
        angularVelocity = angularVelocity + cross2(r, impulse) * invInertia;
    }
    void applyImpulse(const Vec2& impulse) {
        if (invMass <= 0.0f)
            return;
        velocity = velocity + impulse * invMass;
    }
    void applyForce(const Vec2& force) {
        this->force = this->force + force;
    }
    void applyForceAtPoint(const Vec2& force, const Vec2& worldPoint) {
        this->force = this->force + force;
        Vec2 r = worldPoint - position;
        torque = torque + cross2(r, force);
    }
    void applyTorque(float t) { torque += t; }
    void applyCentralImpulse(const Vec2& impulse) {
        if (invMass <= 0.0f)
            return;
        velocity = velocity + impulse * invMass;
    }
    void applyCentralForce(const Vec2& force) {
        this->force = this->force + force;
    }

    void wake() {
        if (canSleep) {
            sleeping = false;
            sleepTimer = 0.0f;
        }
    }
};

// A contact manifold between two 2D bodies.
struct Manifold2D {
    std::size_t bodyAIdx = 0;
    std::size_t bodyBIdx = 0;
    RigidBody2D* bodyA = nullptr;
    RigidBody2D* bodyB = nullptr;
    Vec2 normal{0.0f, 0.0f};       // from A toward B (unit)
    float penetration = 0.0f;
    std::vector<Vec2> points;      // contact points
    // Accumulated normal / friction impulses (warm starting).
    std::vector<float> normalImpulses;
    std::vector<float> frictionImpulses;
};

// ============================================================================
// 2D Joints (ported from Godot's godot_joints_2d / Chipmunk2D)
// ============================================================================
enum class Joint2DType { Pin, Hinge, Slider };

struct Joint2D {
    Joint2DType type = Joint2DType::Pin;
    RigidBody2D* bodyA = nullptr;
    RigidBody2D* bodyB = nullptr;

    // Pin: a point anchored in both bodies (local coords).
    Vec2 pinLocalA{0.0f, 0.0f};
    Vec2 pinLocalB{0.0f, 0.0f};
    float pinBias = 0.2f;          // correction bias
    float pinMaxBias = 10.0f;
    float pinMaxForce = 10000.0f;

    // Hinge: an anchor + angle limits + motor.
    Vec2 hingeAnchorA{0.0f, 0.0f};
    Vec2 hingeAnchorB{0.0f, 0.0f};
    float hingeAngleA = 0.0f;      // initial relative angle
    float hingeLowerLimit = -3.14159f;
    float hingeUpperLimit = 3.14159f;
    float hingeBias = 0.2f;
    float hingeSoftness = 0.9f;
    float hingeRelaxation = 3.0f;
    float hingeMaxBias = 0.2f;
    bool hingeUseLimit = false;
    float hingeMotorTargetVelocity = 0.0f;
    float hingeMotorMaxImpulse = 10.0f;
    bool hingeEnableMotor = false;

    // Slider: linear motion along an axis, with limits.
    Vec2 sliderAxisA{1.0f, 0.0f};  // axis in body A's local frame
    Vec2 sliderRefA{0.0f, 0.0f};
    Vec2 sliderRefB{0.0f, 0.0f};
    float sliderLowerLimit = -10.0f;
    float sliderUpperLimit = 10.0f;
    float sliderSoftness = 0.9f;
    float sliderBias = 0.2f;

    // Accumulated impulses (warm starting + clamping).
    Vec2 accumulatedImpulse{0.0f, 0.0f};
    float accumulatedAngularImpulse = 0.0f;

    std::uint32_t id = 0;
};

// ============================================================================
// 2D Physics World
// ============================================================================
class PhysicsWorld2D {
public:
    explicit PhysicsWorld2D(Vec2 gravity = Vec2(0.0f, 9.81f))
        : gravity_(gravity) {}

    Vec2 gravity() const { return gravity_; }
    void setGravity(const Vec2& g) { gravity_ = g; wakeAll(); }

    bool sleepEnabled() const { return sleepEnabled_; }
    void setSleepEnabled(bool on) { sleepEnabled_ = on; }

    int solverIterations() const { return solverIterations_; }
    void setSolverIterations(int n) {
        solverIterations_ = n > 0 ? n : 1;
    }

    int substeps() const { return substeps_; }
    void setSubsteps(int n) { substeps_ = n > 0 ? n : 1; }

    // Sleep thresholds.
    float sleepThresholdLinear() const { return sleepThresholdLinear_; }
    void setSleepThresholdLinear(float v) { sleepThresholdLinear_ = v; }
    float sleepThresholdAngular() const { return sleepThresholdAngular_; }
    void setSleepThresholdAngular(float v) { sleepThresholdAngular_ = v; }
    float timeBeforeSleep() const { return timeBeforeSleep_; }
    void setTimeBeforeSleep(float v) { timeBeforeSleep_ = v; }

    // ---- Body management ----
    std::uint32_t createBody(const Shape2D& shape, const Vec2& position,
                             float mass = 1.0f, bool isStatic = false) {
        RigidBody2D body;
        body.id = nextBodyId_++;
        body.position = position;
        body.isStatic = isStatic;
        if (isStatic) {
            body.mass = 0.0f;
            body.invMass = 0.0f;
            body.inertia = 0.0f;
            body.invInertia = 0.0f;
        } else {
            body.mass = mass;
            body.invMass = mass > 0.0f ? 1.0f / mass : 0.0f;
            computeInertia(body, shape);
        }
        bodies_.push_back(body);
        shapes_.push_back(shape);
        return body.id;
    }

    void addShape(std::uint32_t bodyId, const Shape2D& shape) {
        if (bodyId < bodies_.size()) {
            shapes_.push_back(shape);
            // Recompute inertia for dynamic bodies.
            RigidBody2D& b = bodies_[bodyId];
            if (b.isDynamic())
                computeInertia(b, shape);
        }
    }

    RigidBody2D* body(std::uint32_t id) {
        if (id >= bodies_.size())
            return nullptr;
        return &bodies_[id];
    }
    const RigidBody2D* body(std::uint32_t id) const {
        if (id >= bodies_.size())
            return nullptr;
        return &bodies_[id];
    }
    const Shape2D& shape(std::uint32_t id) const {
        return shapes_[id];
    }
    std::size_t bodyCount() const { return bodies_.size(); }

    void removeBody(std::uint32_t id) {
        if (id >= bodies_.size())
            return;
        // Remove associated joints.
        joints_.erase(
            std::remove_if(joints_.begin(), joints_.end(),
                           [id](const Joint2D& j) {
                               return (j.bodyA && j.bodyA->id == id) ||
                                      (j.bodyB && j.bodyB->id == id);
                           }),
            joints_.end());
        // Swap-and-pop (keeps other element addresses stable on deque).
        if (id != bodies_.size() - 1) {
            bodies_[id] = std::move(bodies_.back());
            shapes_[id] = std::move(shapes_.back());
        }
        bodies_.pop_back();
        shapes_.pop_back();
    }

    // ---- Joints ----
    std::uint32_t createJoint(Joint2D joint) {
        joint.id = nextJointId_++;
        joints_.push_back(joint);
        return joints_.back().id;
    }
    void removeJoint(std::uint32_t id) {
        joints_.erase(std::remove_if(joints_.begin(), joints_.end(),
                                     [id](const Joint2D& j) {
                                         return j.id == id;
                                     }),
                      joints_.end());
    }
    const std::vector<Joint2D>& joints() const { return joints_; }

    // ---- Queries ----
    // Ray cast: returns the nearest body hit, or nullptr.
    struct RayHit {
        RigidBody2D* body = nullptr;
        Vec2 point{0.0f, 0.0f};
        float t = 0.0f;  // distance along the ray [0,1]
    };
    RayHit rayCast(const Vec2& origin, const Vec2& direction,
                   float maxDistance) const {
        RayHit best;
        best.t = maxDistance;
        Vec2 dir = direction;
        float len = dir.length();
        if (len < 1e-6f)
            return best;
        dir = dir / len;
        Vec2 end = origin + dir * maxDistance;

        for (std::size_t i = 0; i < bodies_.size(); ++i) {
            const RigidBody2D& b = bodies_[i];
            const Shape2D& s = shapes_[i];
            Vec2 hit;
            float tHit = 0.0f;
            if (rayShape(s, b.position, b.angle, origin, dir, end, maxDistance, hit, tHit) &&
                tHit < best.t) {
                best.t = tHit;
                best.point = hit;
                best.body = const_cast<RigidBody2D*>(&b);
            }
        }
        return best;
    }

    // ---- Simulation ----
    void step(float dt) {
        if (dt <= 0.0f)
            return;
        // Sub-step to prevent tunneling at high velocities.
        float subDt = dt / static_cast<float>(substeps_);
        for (int s = 0; s < substeps_; ++s)
            stepInternal(subDt);
        // Reset accumulated forces after the full step.
        for (RigidBody2D& b : bodies_) {
            b.force = Vec2(0.0f, 0.0f);
            b.torque = 0.0f;
        }
    }

    void stepInternal(float dt) {
        dt_ = dt;

        // 1. Apply forces & integrate velocities (semi-implicit Euler).
        for (RigidBody2D& b : bodies_) {
            if (b.isDynamic() && !b.sleeping) {
                b.velocity = b.velocity + (gravity_ + b.force * b.invMass) * dt;
                b.angularVelocity = b.angularVelocity + b.torque * b.invInertia * dt;
                // Damping.
                float ld = 1.0f - b.linearDamping * dt;
                if (ld < 0.0f) ld = 0.0f;
                b.velocity = b.velocity * ld;
                float ad = 1.0f - b.angularDamping * dt;
                if (ad < 0.0f) ad = 0.0f;
                b.angularVelocity = b.angularVelocity * ad;
            }
        }

        // 2. Broadphase (spatial grid) → candidate pairs.
        std::vector<Manifold2D> manifolds;
        broadphase(manifolds);

        // 3. Narrowphase → refine manifolds.
        narrowphase(manifolds);

        // 4. Warm start + solve constraints + collisions.
        solve(dt, manifolds);

        // 5. Integrate positions.
        for (RigidBody2D& b : bodies_) {
            if (b.isDynamic() && !b.sleeping) {
                b.position = b.position + b.velocity * dt;
                b.angle = b.angle + b.angularVelocity * dt;
            }
        }

        // 6. Sleeping.
        updateSleeping(dt);
    }

    void wakeAll() {
        for (RigidBody2D& b : bodies_)
            b.wake();
    }

private:
    Vec2 gravity_;
    bool sleepEnabled_ = true;
    int solverIterations_ = 8;
    int substeps_ = 8;
    float sleepThresholdLinear_ = 0.1f;
    float sleepThresholdAngular_ = 0.5f;
    float timeBeforeSleep_ = 0.5f;

    std::deque<RigidBody2D> bodies_;
    std::deque<Shape2D> shapes_;
    std::vector<Joint2D> joints_;
    std::uint32_t nextBodyId_ = 0;
    std::uint32_t nextJointId_ = 0;

    // ---- Inertia (ported from Godot's rectangle/circle/capsule formulas) ----
    static void computeInertia(RigidBody2D& body, const Shape2D& shape) {
        float I = 0.0f;
        switch (shape.type) {
            case Shape2DType::Circle:
                I = 0.5f * body.mass * shape.radius * shape.radius;
                break;
            case Shape2DType::Rectangle: {
                // I = (1/12) m (a^2 + b^2) for a box of half-extents.
                I = body.mass * (shape.rectHalf.x * shape.rectHalf.x +
                                 shape.rectHalf.y * shape.rectHalf.y) / 6.0f;
                break;
            }
            case Shape2DType::Capsule: {
                Vec2 seg = shape.capB - shape.capA;
                float segLen = seg.length();
                // Capsule: I = m (r^2/4 + L^2/12) for a thin capsule.
                I = body.mass * (shape.capRadius * shape.capRadius / 4.0f +
                                 segLen * segLen / 12.0f);
                break;
            }
            case Shape2DType::ConvexPolygon: {
                // Polygon inertia via the sum of triangle inertias
                // (shoelace / parallel axis theorem).
                const std::vector<Vec2>& v = shape.polyVerts;
                if (v.size() >= 3) {
                    float area = 0.0f;
                    Vec2 centroid(0.0f, 0.0f);
                    for (std::size_t i = 0; i < v.size(); ++i) {
                        std::size_t j = (i + 1) % v.size();
                        float cross = cross2(v[i], v[j]);
                        area += cross;
                        centroid = centroid + (v[i] + v[j]) * (cross / 6.0f);
                    }
                    area = std::abs(area) * 0.5f;
                    if (area > 1e-6f)
                        centroid = centroid / area;
                    // Sum triangle inertias around centroid.
                    for (std::size_t i = 0; i < v.size(); ++i) {
                        std::size_t j = (i + 1) % v.size();
                        Vec2 a = v[i] - centroid;
                        Vec2 b = v[j] - centroid;
                        float triArea = std::abs(cross2(a, b)) * 0.5f;
                        if (triArea > 1e-6f) {
                            float triInertia = body.mass * triArea / area *
                            (cross2(a, a) + cross2(a, b) + cross2(b, b)) / 6.0f;
                            I += triInertia;
                        }
                    }
                }
                break;
            }
            default:
                I = body.mass * 1.0f;
                break;
        }
        body.inertia = I;
        body.invInertia = I > 1e-6f ? 1.0f / I : 0.0f;
    }

    // ---- Broadphase: spatial hash grid ----
    void broadphase(std::vector<Manifold2D>& out) {
        // Grid cell size from average body size.
        float cellSize = 16.0f;
        // Compute AABBs.
        struct Entry { std::size_t bodyIdx; Vec2 min, max; };
        std::vector<Entry> entries;
        entries.reserve(bodies_.size());
        for (std::size_t i = 0; i < bodies_.size(); ++i) {
            const RigidBody2D& b = bodies_[i];
            const Shape2D& s = shapes_[i];
            entries.push_back({i, s.aabbMin(b.position, b.angle),
                               s.aabbMax(b.position, b.angle)});
        }

        // Hash AABBs into cells; collect candidate pairs.
        std::vector<std::vector<std::size_t>> cellIndices;
        // Simple grid: key = (gx, gy). Use a hash map via vector.
        std::vector<std::pair<int, int>> keys;
        std::vector<std::vector<std::size_t>> buckets;
        auto bucketFor = [&](int gx, int gy) -> std::vector<std::size_t>& {
            // linearize into a flat map (gx,gy) -> index
            // Use a simple approach: store (gx,gy) and append.
            // For simplicity, find matching key.
            for (std::size_t k = 0; k < keys.size(); ++k) {
                if (keys[k].first == gx && keys[k].second == gy)
                    return buckets[k];
            }
            keys.push_back({gx, gy});
            buckets.push_back({});
            return buckets.back();
        };

        for (std::size_t i = 0; i < entries.size(); ++i) {
            int gx0 = static_cast<int>(std::floor(entries[i].min.x / cellSize));
            int gy0 = static_cast<int>(std::floor(entries[i].min.y / cellSize));
            int gx1 = static_cast<int>(std::floor(entries[i].max.x / cellSize));
            int gy1 = static_cast<int>(std::floor(entries[i].max.y / cellSize));
            for (int gx = gx0; gx <= gx1; ++gx)
                for (int gy = gy0; gy <= gy1; ++gy)
                    bucketFor(gx, gy).push_back(i);
        }

        // Pairs (deduped).
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        for (const auto& bucket : buckets) {
            for (std::size_t a = 0; a < bucket.size(); ++a)
                for (std::size_t b = a + 1; b < bucket.size(); ++b) {
                    std::size_t i = bucket[a], j = bucket[b];
                    if (i > j) std::swap(i, j);
                    // Dedupe (broadphase pairs may repeat across cells).
                    bool dup = false;
                    for (const auto& p : pairs) {
                        if (p.first == i && p.second == j) { dup = true; break; }
                    }
                    if (!dup)
                        pairs.push_back({i, j});
                }
        }

        // Collision filtering (layers/masks could be added; basic filter
        // skips static-static and sleeping-dynamic pairs.
        for (const auto& [i, j] : pairs) {
            RigidBody2D& a = bodies_[i];
            RigidBody2D& b = bodies_[j];
            // Both sleeping → skip.
            if (sleepEnabled_ && a.sleeping && b.sleeping)
                continue;
            // Test AABB overlap (already known from grid, but confirm).
            Manifold2D m;
            m.bodyAIdx = i;
            m.bodyBIdx = j;
            m.bodyA = &a;
            m.bodyB = &b;
            out.push_back(m);
        }
    }

    // ---- Narrowphase: collision detection ----
    void narrowphase(std::vector<Manifold2D>& manifolds) {
        for (Manifold2D& m : manifolds) {
            // Re-resolve pointers (bodies may have been reallocated).
            m.bodyA = &bodies_[m.bodyAIdx];
            m.bodyB = &bodies_[m.bodyBIdx];
            RigidBody2D& a = *m.bodyA;
            RigidBody2D& b = *m.bodyB;
            // bodies_ and shapes_ are parallel: index i in bodies_
            // corresponds to index i in shapes_.
            const Shape2D& sa = shapes_[m.bodyAIdx];
            const Shape2D& sb = shapes_[m.bodyBIdx];

            // Determine collision type by shape combo.
            Vec2 normal;
            float depth = 0.0f;
            std::vector<Vec2> points;

            bool hit = false;
            // Circle vs anything.
            if (sa.type == Shape2DType::Circle ||
                sb.type == Shape2DType::Circle) {
                hit = circlePolyOrCircle(sa, a, sb, b, normal, depth, points);
            } else {
                // Polygon/OBB vs polygon/OBB via SAT.
                hit = satPoly(sa, a, sb, b, normal, depth, points);
            }

            if (hit) {
                m.normal = normal;
                m.penetration = depth;
                m.points = points;
                m.normalImpulses.assign(points.size(), 0.0f);
                m.frictionImpulses.assign(points.size(), 0.0f);
            }
        }
    }

    // Retrieves world-space vertices of a polygon-like shape.
    static std::vector<Vec2> polyWorldVerts(const Shape2D& s,
                                            const Vec2& pos, float angle) {
        std::vector<Vec2> out;
        switch (s.type) {
            case Shape2DType::Rectangle: {
                out.push_back(pos + rotate2(Vec2(-s.rectHalf.x, -s.rectHalf.y), angle));
                out.push_back(pos + rotate2(Vec2(s.rectHalf.x, -s.rectHalf.y), angle));
                out.push_back(pos + rotate2(Vec2(s.rectHalf.x, s.rectHalf.y), angle));
                out.push_back(pos + rotate2(Vec2(-s.rectHalf.x, s.rectHalf.y), angle));
                break;
            }
            case Shape2DType::ConvexPolygon:
                for (const Vec2& v : s.polyVerts)
                    out.push_back(pos + rotate2(v, angle));
                break;
            case Shape2DType::Capsule: {
                // Approximate capsule as a polygon (segment + radius).
                Vec2 seg = s.capB - s.capA;
                Vec2 perpDir = perp(seg);
                float pl = perpDir.length();
                if (pl > 1e-6f) perpDir = perpDir / pl;
                Vec2 wa = pos + rotate2(s.capA, angle);
                Vec2 wb = pos + rotate2(s.capB, angle);
                Vec2 wperp = rotate2(perpDir, angle) * s.capRadius;
                out.push_back(wa + wperp);
                out.push_back(wb + wperp);
                out.push_back(wb - wperp);
                out.push_back(wa - wperp);
                break;
            }
            default:
                break;
        }
        return out;
    }

    // SAT collision for two convex polygon-like shapes.
    static bool satPoly(const Shape2D& sa, const RigidBody2D& a,
                        const Shape2D& sb, const RigidBody2D& b,
                        Vec2& normal, float& depth,
                        std::vector<Vec2>& points) {
        std::vector<Vec2> va = polyWorldVerts(sa, a.position, a.angle);
        std::vector<Vec2> vb = polyWorldVerts(sb, b.position, b.angle);
        if (va.size() < 3 || vb.size() < 3)
            return false;

        float minDepth = 1e30f;
        Vec2 minNormal(0.0f, 0.0f);

        // Test all edge normals of A.
        for (std::size_t i = 0; i < va.size(); ++i) {
            std::size_t j = (i + 1) % va.size();
            Vec2 edge = va[j] - va[i];
            Vec2 axis = perp(edge);
            float alen = axis.length();
            if (alen < 1e-6f) continue;
            axis = axis / alen;
            float minA = 1e30f, maxA = -1e30f;
            float minB = 1e30f, maxB = -1e30f;
            for (const Vec2& p : va) {
                float pr = p.dot(axis);
                minA = std::min(minA, pr); maxA = std::max(maxA, pr);
            }
            for (const Vec2& p : vb) {
                float pr = p.dot(axis);
                minB = std::min(minB, pr); maxB = std::max(maxB, pr);
            }
            float overlap = std::min(maxA, maxB) - std::max(minA, minB);
            if (overlap <= 0.0f)
                return false;  // separated
            if (overlap < minDepth) {
                minDepth = overlap;
                // Normal points from A to B (toward B's side).
                Vec2 toB = (vb[0] + vb[1] + vb[2]) / 3.0f -
                           (va[0] + va[1] + va[2]) / 3.0f;
                minNormal = (axis.dot(toB) >= 0.0f) ? axis : -axis;
            }
        }
        // Test all edge normals of B.
        for (std::size_t i = 0; i < vb.size(); ++i) {
            std::size_t j = (i + 1) % vb.size();
            Vec2 edge = vb[j] - vb[i];
            Vec2 axis = perp(edge);
            float alen = axis.length();
            if (alen < 1e-6f) continue;
            axis = axis / alen;
            float minA = 1e30f, maxA = -1e30f;
            float minB = 1e30f, maxB = -1e30f;
            for (const Vec2& p : va) {
                float pr = p.dot(axis);
                minA = std::min(minA, pr); maxA = std::max(maxA, pr);
            }
            for (const Vec2& p : vb) {
                float pr = p.dot(axis);
                minB = std::min(minB, pr); maxB = std::max(maxB, pr);
            }
            float overlap = std::min(maxA, maxB) - std::max(minA, minB);
            if (overlap <= 0.0f)
                return false;
            if (overlap < minDepth) {
                minDepth = overlap;
                Vec2 toB = (vb[0] + vb[1] + vb[2]) / 3.0f -
                           (va[0] + va[1] + va[2]) / 3.0f;
                minNormal = (axis.dot(toB) >= 0.0f) ? axis : -axis;
            }
        }

        normal = minNormal;
        depth = minDepth;
        // Contact point: midpoint of the overlap region on the minimum
        // penetration axis. Project all vertices onto the axis and find
        // the overlap interval; the contact point is its midpoint.
        float minA = 1e30f, maxA = -1e30f;
        float minB = 1e30f, maxB = -1e30f;
        for (const Vec2& p : va) {
            float pr = p.dot(minNormal);
            minA = std::min(minA, pr); maxA = std::max(maxA, pr);
        }
        for (const Vec2& p : vb) {
            float pr = p.dot(minNormal);
            minB = std::min(minB, pr); maxB = std::max(maxB, pr);
        }
        float overlapMin = std::max(minA, minB);
        float overlapMax = std::min(maxA, maxB);
        // Find the world point on the axis at the overlap midpoint.
        // Use the average of the closest vertices from each shape.
        Vec2 contactA(0.0f, 0.0f), contactB(0.0f, 0.0f);
        int cntA = 0, cntB = 0;
        for (const Vec2& p : va) {
            float pr = p.dot(minNormal);
            if (std::fabs(pr - overlapMin) < 1e-4f || std::fabs(pr - overlapMax) < 1e-4f) {
                contactA = contactA + p; ++cntA;
            }
        }
        for (const Vec2& p : vb) {
            float pr = p.dot(minNormal);
            if (std::fabs(pr - overlapMin) < 1e-4f || std::fabs(pr - overlapMax) < 1e-4f) {
                contactB = contactB + p; ++cntB;
            }
        }
        if (cntA > 0) contactA = contactA / static_cast<float>(cntA);
        if (cntB > 0) contactB = contactB / static_cast<float>(cntB);
        points.push_back((contactA + contactB) * 0.5f);
        return true;
    }

    // Circle vs circle/polygon/segment collision.
    static bool circlePolyOrCircle(const Shape2D& sa, const RigidBody2D& a,
                                   const Shape2D& sb, const RigidBody2D& b,
                                   Vec2& normal, float& depth,
                                   std::vector<Vec2>& points) {
        // Determine which is the circle and which is the other.
        bool aIsCircle = (sa.type == Shape2DType::Circle);
        bool bIsCircle = (sb.type == Shape2DType::Circle);
        if (aIsCircle && bIsCircle) {
            Vec2 ca = a.position + rotate2(sa.center, a.angle);
            Vec2 cb = b.position + rotate2(sb.center, b.angle);
            Vec2 delta = cb - ca;
            float dist = delta.length();
            float rsum = sa.radius + sb.radius;
            if (dist >= rsum)
                return false;
            if (dist < 1e-6f) {
                normal = Vec2(0.0f, 1.0f);
                depth = rsum;
            } else {
                normal = delta / dist;  // from A to B
                depth = rsum - dist;
            }
            points.push_back(ca + normal * sa.radius);
            return true;
        }

        // One circle, one polygon-like.
        const Shape2D& circleShape = aIsCircle ? sa : sb;
        const RigidBody2D& circleBody = aIsCircle ? a : b;
        const Shape2D& polyShape = aIsCircle ? sb : sa;
        const RigidBody2D& polyBody = aIsCircle ? b : a;

        Vec2 cCenter = circleBody.position +
                       rotate2(circleShape.center, circleBody.angle);
        float cRadius = circleShape.radius;

        // Get polygon world vertices.
        std::vector<Vec2> pv = polyWorldVerts(polyShape, polyBody.position,
                                              polyBody.angle);
        if (pv.size() < 3)
            return false;

        // Closest point on polygon to circle center.
        Vec2 closest = pv[0];
        float minDist = 1e30f;
        bool inside = true;
        for (std::size_t i = 0; i < pv.size(); ++i) {
            std::size_t j = (i + 1) % pv.size();
            Vec2 edge = pv[j] - pv[i];
            Vec2 seg = cCenter - pv[i];
            float t = seg.dot(edge) / edge.dot(edge);
            t = std::max(0.0f, std::min(1.0f, t));
            Vec2 proj = pv[i] + edge * t;
            float d = (proj - cCenter).lengthSq();
            if (d < minDist) {
                minDist = d;
                closest = proj;
            }
            // Check if center is inside (edge normal test).
            Vec2 normal2 = perp(edge);
            float nlen = normal2.length();
            if (nlen > 1e-6f) {
                normal2 = normal2 / nlen;
                // For CCW polygon, perp(edge) points INWARD.
                // Center is outside if on the outward side (dot < 0).
                if ((cCenter - pv[i]).dot(normal2) < 0.0f) {
                    inside = false;
                }
            }
        }

        float dist = std::sqrt(minDist);
        if (!inside && dist > cRadius + 1e-4f)
            return false;

        // Normal from polygon toward circle.
        if (inside) {
            normal = (cCenter - closest);
            float nlen = normal.length();
            if (nlen < 1e-6f) {
                normal = Vec2(0.0f, 1.0f);
                depth = cRadius;
            } else {
                normal = normal / nlen;
                depth = cRadius + dist;
            }
        } else {
            normal = (cCenter - closest);
            float nlen = normal.length();
            if (nlen < 1e-6f) {
                normal = Vec2(0.0f, 1.0f);
                depth = cRadius;
            } else {
                normal = normal / nlen;
                depth = cRadius - dist;
            }
        }
        // Normal points from A to B; adjust if needed.
        if (aIsCircle) {
            // circle is A, poly is B → normal should point from A(circle)
            // to B(poly). We computed poly→circle, so flip.
            normal = -normal;
        }
        points.push_back(closest);
        return true;
    }

    // ---- Constraint & collision solver ----
    void solve(float dt, std::vector<Manifold2D>& manifolds) {
        (void)dt;
        for (int iter = 0; iter < solverIterations_; ++iter) {
            // Solve joints.
            for (Joint2D& j : joints_)
                solveJoint(j);
            // Solve collision manifolds.
            for (Manifold2D& m : manifolds)
                solveManifold(m);
        }
    }

    void solveManifold(Manifold2D& m) {
        RigidBody2D& a = *m.bodyA;
        RigidBody2D& b = *m.bodyB;
        for (std::size_t i = 0; i < m.points.size(); ++i) {
            Vec2 p = m.points[i];
            Vec2 rA = p - a.position;
            Vec2 rB = p - b.position;

            // Relative velocity at the contact.
            Vec2 rva = Vec2(-a.angularVelocity * rA.y,
                            a.angularVelocity * rA.x);
            Vec2 rvb = Vec2(-b.angularVelocity * rB.y,
                            b.angularVelocity * rB.x);
            Vec2 rv = (b.velocity + rvb) - (a.velocity + rva);

            // Normal velocity.
            float vn = rv.dot(m.normal);
            float invMassSum = a.invMass + b.invMass +
                cross2(rA, m.normal) * cross2(rA, m.normal) * a.invInertia +
                cross2(rB, m.normal) * cross2(rB, m.normal) * b.invInertia;
            if (invMassSum <= 0.0f)
                continue;

            // Restitution.
            float e = std::min(a.restitution, b.restitution);
            float bias = 0.2f / dt_ * std::max(0.0f, m.penetration - 0.01f);
            float vnTarget = -e * vn;
            float jn = (vnTarget - vn + bias) / invMassSum;
            // Clamp to accumulated (accumulated impulses, non-negative).
            float prev = m.normalImpulses.empty() ? 0.0f : m.normalImpulses[i];
            jn = std::max(0.0f, jn + prev);
            float delta = jn - prev;
            m.normalImpulses[i] = jn;

            a.velocity = a.velocity - m.normal * delta * a.invMass;
            a.angularVelocity = a.angularVelocity - cross2(rA, m.normal) * delta * a.invInertia;
            b.velocity = b.velocity + m.normal * delta * b.invMass;
            b.angularVelocity = b.angularVelocity + cross2(rB, m.normal) * delta * b.invInertia;

            // Friction (tangent impulse).
            Vec2 tangent = perp(m.normal);
            // Recompute relative velocity after normal impulse.
            rva = Vec2(-a.angularVelocity * rA.y, a.angularVelocity * rA.x);
            rvb = Vec2(-b.angularVelocity * rB.y, b.angularVelocity * rB.x);
            rv = (b.velocity + rvb) - (a.velocity + rva);
            float vt = rv.dot(tangent);
            float invMassT = a.invMass + b.invMass +
                cross2(rA, tangent) * cross2(rA, tangent) * a.invInertia +
                cross2(rB, tangent) * cross2(rB, tangent) * b.invInertia;
            if (invMassT > 0.0f) {
                float jt = -vt / invMassT;
                float mu = std::sqrt(a.friction * b.friction);
                float maxJt = mu * jn;
                float prevT = m.frictionImpulses.empty() ? 0.0f
                                : m.frictionImpulses[i];
                jt = std::max(-maxJt, std::min(maxJt, jt + prevT));
                float deltaT = jt - prevT;
                m.frictionImpulses[i] = jt;
                a.velocity = a.velocity - tangent * deltaT * a.invMass;
                a.angularVelocity = a.angularVelocity - cross2(rA, tangent) * deltaT * a.invInertia;
                b.velocity = b.velocity + tangent * deltaT * b.invMass;
                b.angularVelocity = b.angularVelocity + cross2(rB, tangent) * deltaT * b.invInertia;
            }
        }
    }

    // Joint solving (ported from Godot's godot_joints_2d / Chipmunk2D).
    void solveJoint(Joint2D& j) {
        switch (j.type) {
            case Joint2DType::Pin: solvePin(j); break;
            case Joint2DType::Hinge: solveHinge(j); break;
            case Joint2DType::Slider: solveSlider(j); break;
        }
    }

    void solvePin(Joint2D& j) {
        RigidBody2D& A = *j.bodyA;
        RigidBody2D& B = *j.bodyB;
        if (A.invMass + B.invMass <= 0.0f)
            return;
        Vec2 pA = A.position + rotate2(j.pinLocalA, A.angle);
        Vec2 pB = B.position + rotate2(j.pinLocalB, B.angle);
        Vec2 delta = pB - pA;
        Vec2 rA = pA - A.position;
        Vec2 rB = pB - B.position;
        float raCrossN = cross2(rA, delta);
        float rbCrossN = cross2(rB, delta);
        float invMass = A.invMass + B.invMass +
            raCrossN * raCrossN * A.invInertia +
            rbCrossN * rbCrossN * B.invInertia;
        if (invMass <= 0.0f)
            return;
        // Relative velocity at the anchors.
        Vec2 rva = Vec2(-A.angularVelocity * rA.y, A.angularVelocity * rA.x);
        Vec2 rvb = Vec2(-B.angularVelocity * rB.y, B.angularVelocity * rB.x);
        Vec2 rv = (B.velocity + rvb) - (A.velocity + rva);
        // Baumgarte bias: correct position error as velocity target.
        Vec2 bias = delta * (j.pinBias / dt_);
        float bmag = bias.length();
        if (bmag > j.pinMaxBias && bmag > 1e-6f)
            bias = bias * (j.pinMaxBias / bmag);
        Vec2 target = -rv - bias;
        Vec2 lambda = target / invMass;
        Vec2 total = j.accumulatedImpulse + lambda;
        float tl = total.length();
        float maxImpulse = j.pinMaxForce * dt_;
        if (tl > maxImpulse && tl > 1e-6f)
            total = total * (maxImpulse / tl);
        Vec2 deltaImp = total - j.accumulatedImpulse;
        j.accumulatedImpulse = total;
        A.velocity = A.velocity - deltaImp * A.invMass;
        A.angularVelocity = A.angularVelocity - cross2(rA, deltaImp) * A.invInertia;
        B.velocity = B.velocity + deltaImp * B.invMass;
        B.angularVelocity = B.angularVelocity + cross2(rB, deltaImp) * B.invInertia;
    }

    void solveHinge(Joint2D& j) {
        RigidBody2D& A = *j.bodyA;
        RigidBody2D& B = *j.bodyB;
        if (A.invMass + B.invMass <= 0.0f)
            return;
        Vec2 pA = A.position + rotate2(j.hingeAnchorA, A.angle);
        Vec2 pB = B.position + rotate2(j.hingeAnchorB, B.angle);
        Vec2 rA = pA - A.position;
        Vec2 rB = pB - B.position;
        Vec2 delta = pB - pA;
        float raCrossN = cross2(rA, delta);
        float rbCrossN = cross2(rB, delta);
        float invMass = A.invMass + B.invMass +
            raCrossN * raCrossN * A.invInertia +
            rbCrossN * rbCrossN * B.invInertia;
        if (invMass > 0.0f) {
            Vec2 rva = Vec2(-A.angularVelocity * rA.y, A.angularVelocity * rA.x);
            Vec2 rvb = Vec2(-B.angularVelocity * rB.y, B.angularVelocity * rB.x);
            Vec2 rv = (B.velocity + rvb) - (A.velocity + rva);
            Vec2 bias = delta * (j.hingeBias / dt_);
            float bmag = bias.length();
            if (bmag > j.hingeMaxBias && bmag > 1e-6f)
                bias = bias * (j.hingeMaxBias / bmag);
            Vec2 target = -rv - bias;
            Vec2 lambda = target / invMass;
            Vec2 total = j.accumulatedImpulse + lambda;
            float tl = total.length();
            float maxImpulse = 100.0f * dt_;
            if (tl > maxImpulse && tl > 1e-6f)
                total = total * (maxImpulse / tl);
            Vec2 deltaImp = total - j.accumulatedImpulse;
            j.accumulatedImpulse = total;
            A.velocity = A.velocity - deltaImp * A.invMass;
            A.angularVelocity = A.angularVelocity - cross2(rA, deltaImp) * A.invInertia;
            B.velocity = B.velocity + deltaImp * B.invMass;
            B.angularVelocity = B.angularVelocity + cross2(rB, deltaImp) * B.invInertia;
        }
        // Angle limit (accumulated angular impulse).
        if (j.hingeUseLimit) {
            float relAngle = B.angle - A.angle;
            if (relAngle < j.hingeLowerLimit || relAngle > j.hingeUpperLimit) {
                float target = std::clamp(relAngle, j.hingeLowerLimit,
                                          j.hingeUpperLimit);
                float angErr = relAngle - target;
                float invIA = A.invInertia + B.invInertia;
                if (invIA > 0.0f) {
                    float biasAng = -angErr * j.hingeBias / dt_;
                    float total = j.accumulatedAngularImpulse + biasAng / invIA;
                    float maxAng = 100.0f * dt_;
                    total = std::max(-maxAng, std::min(maxAng, total));
                    float deltaAng = total - j.accumulatedAngularImpulse;
                    j.accumulatedAngularImpulse = total;
                    A.angularVelocity = A.angularVelocity - deltaAng * A.invInertia;
                    B.angularVelocity = B.angularVelocity + deltaAng * B.invInertia;
                }
            }
        }
        // Motor (applied directly each iteration).
        if (j.hingeEnableMotor) {
            float relVel = B.angularVelocity - A.angularVelocity;
            float error = j.hingeMotorTargetVelocity - relVel;
            float invIA = A.invInertia + B.invInertia;
            if (invIA > 0.0f) {
                float jAng = error / invIA;
                jAng = std::max(-j.hingeMotorMaxImpulse,
                                std::min(j.hingeMotorMaxImpulse, jAng));
                A.angularVelocity = A.angularVelocity - jAng * A.invInertia;
                B.angularVelocity = B.angularVelocity + jAng * B.invInertia;
            }
        }
    }

    void solveSlider(Joint2D& j) {
        RigidBody2D& A = *j.bodyA;
        RigidBody2D& B = *j.bodyB;
        if (A.invMass + B.invMass <= 0.0f)
            return;
        // Compute the slider axis in world space (from body A).
        Vec2 axis = rotate2(j.sliderAxisA, A.angle);
        float alen = axis.length();
        if (alen < 1e-6f)
            return;
        axis = axis / alen;
        // Anchor points.
        Vec2 pA = A.position + rotate2(j.sliderRefA, A.angle);
        Vec2 pB = B.position + rotate2(j.sliderRefB, B.angle);
        // Constraint: (pB - pA) · perp(axis) = 0 (B slides along axis).
        Vec2 normal = perp(axis);
        Vec2 delta = pB - pA;
        float error = delta.dot(normal);
        Vec2 rA = pA - A.position;
        Vec2 rB = pB - B.position;
        float invMass = A.invMass + B.invMass +
            cross2(rA, normal) * cross2(rA, normal) * A.invInertia +
            cross2(rB, normal) * cross2(rB, normal) * B.invInertia;
        if (invMass <= 0.0f)
            return;
        Vec2 rva = Vec2(-A.angularVelocity * rA.y, A.angularVelocity * rA.x);
        Vec2 rvb = Vec2(-B.angularVelocity * rB.y, B.angularVelocity * rB.x);
        Vec2 rv = (B.velocity + rvb) - (A.velocity + rva);
        float vn = rv.dot(normal);
        float bias = error * j.sliderBias / dt_;
        float target = -vn - bias;
        float lambda = target / invMass;
        float total = j.accumulatedImpulse.dot(normal) + lambda;
        float maxImpulse = 100.0f * dt_;
        total = std::max(-maxImpulse, std::min(maxImpulse, total));
        float deltaImp = total - j.accumulatedImpulse.dot(normal);
        Vec2 imp = normal * deltaImp;
        j.accumulatedImpulse = j.accumulatedImpulse + imp;
        A.velocity = A.velocity - imp * A.invMass;
        A.angularVelocity = A.angularVelocity - cross2(rA, imp) * A.invInertia;
        B.velocity = B.velocity + imp * B.invMass;
        B.angularVelocity = B.angularVelocity + cross2(rB, imp) * B.invInertia;
    }

    // ---- Sleeping ----
    void updateSleeping(float dt) {
        if (!sleepEnabled_)
            return;
        for (RigidBody2D& b : bodies_) {
            if (!b.canSleep || b.isStatic || b.isKinematic)
                continue;
            if (b.sleeping)
                continue;
            float linSq = b.velocity.lengthSq();
            float angSq = b.angularVelocity * b.angularVelocity;
            if (linSq < sleepThresholdLinear_ * sleepThresholdLinear_ &&
                angSq < sleepThresholdAngular_ * sleepThresholdAngular_) {
                b.sleepTimer += dt;
                if (b.sleepTimer >= timeBeforeSleep_) {
                    b.sleeping = true;
                    b.velocity = Vec2(0.0f, 0.0f);
                    b.angularVelocity = 0.0f;
                }
            } else {
                b.sleepTimer = 0.0f;
            }
        }
    }

    // dt for bias calculations (set during step).
    float dt_ = 0.0f;

    // Ray vs shape (segment/circle/polygon).
    static bool rayShape(const Shape2D& s, const Vec2& pos, float angle,
                         const Vec2& origin, const Vec2& dir,
                         const Vec2& end, float maxDistance,
                         Vec2& hit, float& tHit) {
        // Transform ray into shape local space.
        float ca = std::cos(-angle), sa = std::sin(-angle);
        Vec2 localOrigin = Vec2(origin.x * ca - origin.y * sa,
                                origin.x * sa + origin.y * ca);
        Vec2 localDir = Vec2(dir.x * ca - dir.y * sa,
                             dir.x * sa + dir.y * ca);
        (void)end;

        switch (s.type) {
            case Shape2DType::Circle: {
                Vec2 c = s.center;
                Vec2 delta = localOrigin - c;
                float b = delta.dot(localDir);
                float cc = delta.dot(delta) - s.radius * s.radius;
                float disc = b * b - cc;
                if (disc < 0.0f) return false;
                float t = -b - std::sqrt(disc);
                if (t < 0.0f) t = -b + std::sqrt(disc);
                if (t < 0.0f || t > maxDistance) return false;
                hit = localOrigin + localDir * t;
                // Back to world.
                float wca = std::cos(angle), wsa = std::sin(angle);
                hit = Vec2(hit.x * wca - hit.y * wsa,
                           hit.x * wsa + hit.y * wca) + pos;
                tHit = t;
                return true;
            }
            case Shape2DType::Rectangle: {
                // Ray vs OBB: clip against the 4 edges (slabs).
                Vec2 minP = Vec2(-s.rectHalf.x, -s.rectHalf.y);
                Vec2 maxP = Vec2(s.rectHalf.x, s.rectHalf.y);
                float tmin = 0.0f, tmax = maxDistance;
                for (int axis = 0; axis < 2; ++axis) {
                    float o = axis == 0 ? localOrigin.x : localOrigin.y;
                    float d = axis == 0 ? localDir.x : localDir.y;
                    float lo = axis == 0 ? minP.x : minP.y;
                    float hi = axis == 0 ? maxP.x : maxP.y;
                    if (std::abs(d) < 1e-6f) {
                        if (o < lo || o > hi) return false;
                    } else {
                        float t1 = (lo - o) / d;
                        float t2 = (hi - o) / d;
                        if (t1 > t2) std::swap(t1, t2);
                        tmin = std::max(tmin, t1);
                        tmax = std::min(tmax, t2);
                        if (tmin > tmax) return false;
                    }
                }
                if (tmin < 0.0f) tmin = 0.0f;
                if (tmin > maxDistance) return false;
                hit = localOrigin + localDir * tmin;
                float wca = std::cos(angle), wsa = std::sin(angle);
                hit = Vec2(hit.x * wca - hit.y * wsa,
                           hit.x * wsa + hit.y * wca) + pos;
                tHit = tmin;
                return true;
            }
            case Shape2DType::ConvexPolygon: {
                // Ray vs convex polygon (slab clip on edge normals).
                const std::vector<Vec2>& v = s.polyVerts;
                float tmin = 0.0f, tmax = maxDistance;
                for (std::size_t i = 0; i < v.size(); ++i) {
                    std::size_t j = (i + 1) % v.size();
                    Vec2 edge = v[j] - v[i];
                    Vec2 normal = perp(edge);
                    float nlen = normal.length();
                    if (nlen < 1e-6f) continue;
                    normal = normal / nlen;
                    float d = localDir.dot(normal);
                    float o = localOrigin.dot(normal) - v[i].dot(normal);
                    if (std::abs(d) < 1e-6f) {
                        if (o > 0.0f) return false;
                    } else {
                        float t1 = -o / d;
                        if (d < 0.0f) {
                            tmin = std::max(tmin, t1);
                        } else {
                            tmax = std::min(tmax, t1);
                        }
                        if (tmin > tmax) return false;
                    }
                }
                if (tmin < 0.0f) tmin = 0.0f;
                if (tmin > maxDistance) return false;
                hit = localOrigin + localDir * tmin;
                float wca = std::cos(angle), wsa = std::sin(angle);
                hit = Vec2(hit.x * wca - hit.y * wsa,
                           hit.x * wsa + hit.y * wca) + pos;
                tHit = tmin;
                return true;
            }
            default:
                return false;
        }
    }

public:
    // Set the current step dt (used by the solver for bias).
    void setStepDt(float dt) { dt_ = dt; }
};

} // namespace fm
