#pragma once
// FM Engine — built-in physics backend "fm" (engine/physics/Backends/FMPhysicsBackend.h)
//
// Wraps FM's own solver, fm::PhysicsWorld (physics/Physics.h), behind
// physics::PhysicsBackend. Always compiled in; needs no third-party code.
// Body creation does exactly what WebEditor::createRuntimeBody did before
// the backend split: createBody(collider, position, mass, isStatic), then
// orientation, restitution and friction. Existing scenes therefore behave
// the same with "fm".

#include "physics/Physics.h"
#include "physics/api/PhysicsBackend.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace fm::physics {

class FMPhysicsBackend final : public PhysicsBackend {
public:
    const char* id() const override { return "fm"; }
    std::string displayName() const override { return "FM Built-in Physics"; }

    bool init(const WorldSettings& s, std::string&) override {
        world_.setGravity(s.gravity);
        return true;
    }
    void setGravity(const fm::Vec3& g) override { world_.setGravity(g); }
    fm::Vec3 gravity() const override { return world_.gravity(); }

    BodyId createBody(const BodyDesc& d, std::string& error) override {
        // Degenerate sizes (a node scaled to 0) would give a zero inertia
        // tensor and NaN velocities in fm::PhysicsWorld. Clamp them the way
        // the Jolt backend does.
        auto pos = [](float v) { return std::isfinite(v) ? std::max(v, 1e-3f) : 0.5f; };
        ShapeDesc sd = d.shape;
        sd.radius = pos(sd.radius);
        sd.halfHeight = pos(sd.halfHeight);
        sd.halfExtents = fm::Vec3(pos(sd.halfExtents.x), pos(sd.halfExtents.y), pos(sd.halfExtents.z));
        Collider c;
        switch (sd.type) {
            case ShapeDesc::Type::Sphere:
                c.type = Collider::Type::Sphere;
                c.radius = sd.radius;
                break;
            case ShapeDesc::Type::Capsule:
                c.type = Collider::Type::Capsule;
                c.radius = sd.radius;
                c.halfHeight = sd.halfHeight;
                break;
            case ShapeDesc::Type::Cylinder:
                c.type = Collider::Type::Cylinder;
                c.cylRadius = sd.radius;
                c.cylHalfHeight = sd.halfHeight;
                break;
            case ShapeDesc::Type::Box:
            default:
                c.type = Collider::Type::Box;
                c.halfExtents = sd.halfExtents;
                break;
        }
        if (!finite3(d.position)) {
            error = "body position is not finite";
            return kInvalidBody;
        }
        const bool isStatic = d.motion == MotionType::Static;
        const std::uint32_t id = world_.createBody(c, d.position, isStatic ? 0.0f : d.mass, isStatic);
        if (RigidBody* b = world_.body(id)) {
            if (d.motion == MotionType::Kinematic) b->setMode(RigidBody::Mode::Kinematic);
            b->orientation = d.rotation;
            b->restitution = d.restitution;
            b->friction = d.friction;
            b->angularDamping = d.angularDamping;
        }
        return id;
    }
    bool removeBody(BodyId id) override {
        if (!world_.body(id)) return false;
        world_.removeBody(id);
        return true;
    }
    bool hasBody(BodyId id) const override { return world_.body(id) != nullptr; }
    std::size_t bodyCount() const override { return world_.bodyCount(); }

    bool getState(BodyId id, BodyState& out) const override {
        const RigidBody* b = world_.body(id);
        if (!b) return false;
        out.position = b->position;
        out.rotation = b->orientation;
        out.linearVelocity = b->velocity;
        out.angularVelocity = b->angularVelocity;
        out.motion = b->isStatic() ? MotionType::Static : b->isKinematic() ? MotionType::Kinematic : MotionType::Dynamic;
        out.sleeping = b->sleeping;
        return true;
    }
    bool setTransform(BodyId id, const fm::Vec3& p, const fm::Quat& q, bool wake) override {
        RigidBody* b = world_.body(id);
        if (!b || !finite3(p)) return false;
        b->position = p;
        b->orientation = q;
        if (wake) b->wake();
        return true;
    }
    bool setLinearVelocity(BodyId id, const fm::Vec3& v) override {
        RigidBody* b = world_.body(id);
        if (!b || !b->isDynamic() || !finite3(v)) return false;
        b->velocity = v;
        b->wake();
        return true;
    }
    bool addImpulse(BodyId id, const fm::Vec3& j) override {
        RigidBody* b = world_.body(id);
        if (!b || !b->isDynamic() || !finite3(j)) return false;
        b->velocity += j * b->invMass;
        b->wake();
        return true;
    }
    bool wake(BodyId id) override {
        RigidBody* b = world_.body(id);
        if (!b) return false;
        b->wake();
        return true;
    }

    void step(float dt, const ContactPairFn& onPair) override {
        if (!(dt > 0.0f) || !std::isfinite(dt)) return;  // time never runs backwards
        // fm::PhysicsWorld calls onContact during step(); collect, then report.
        pairs_.clear();
        world_.onContact = [this](RigidBody& a, RigidBody& b, const Contact&) { pairs_.emplace_back(a.id, b.id); };
        world_.step(dt);
        world_.onContact = nullptr;
        if (onPair) for (const auto& p : pairs_) onPair(p.first, p.second);
    }

    RayHit raycast(const fm::Vec3& o, const fm::Vec3& dir, float maxDistance) const override {
        RayHit r;
        // A zero or non-finite direction is not a ray. fm::PhysicsWorld would
        // normalise it to NaN and report a hit at its origin. Jolt reports a miss.
        const float len2 = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
        if (!finite3(o) || !std::isfinite(len2) || len2 < 1e-12f || !(maxDistance > 0.0f)) return r;
        const fm::RayHit h = world_.raycast(o, dir, maxDistance);
        r.hit = h.hit;
        r.body = h.bodyId;
        r.point = h.point;
        r.normal = h.normal;
        r.distance = h.distance;
        return r;
    }

    // The wrapped solver, for FM-only tools (PhysicsInspector, debug draw).
    fm::PhysicsWorld& concrete() { return world_; }
    const fm::PhysicsWorld& concrete() const { return world_; }

private:
    static bool finite3(const fm::Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

    fm::PhysicsWorld world_;
    std::vector<std::pair<BodyId, BodyId>> pairs_;
};

}  // namespace fm::physics
