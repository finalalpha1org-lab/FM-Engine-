#pragma once
// FM Engine — physics world facade (engine/physics/api/PhysicsWorld.h)
//
//   auto world = physics::PhysicsWorld::create("jolt", settings, err);
//   physics::PhysicsBody ball = world->createBody(desc, err);
//   world->step(1.0f / 60.0f);
//   for (const auto& e : world->collisions().lastEvents()) { ... }
//
// The backend list comes from what was compiled in (see PhysicsBackend.h).
// Asking for a backend that was not compiled in fails with an error. It
// never falls back silently to another solver.
//
// Note: fm::PhysicsWorld (physics/Physics.h) is FM's own solver. It is used
// by the "fm" backend. This class is fm::physics::PhysicsWorld.

#include "physics/api/CollisionSystem.h"
#include "physics/api/PhysicsBackend.h"
#include "physics/Backends/FMPhysicsBackend.h"

#include <memory>
#include <string>
#include <vector>

namespace fm::physics {

#if defined(FM_ENABLE_JOLT) && FM_ENABLE_JOLT
// Defined in engine/physics/Backends/JoltPhysicsBackend.cpp.
std::unique_ptr<PhysicsBackend> createJoltPhysicsBackend();
const char* joltPhysicsVersion();
#endif

struct BackendInfo {
    std::string id;           // "fm", "jolt"
    std::string displayName;  // UI label
    std::string description;
};

class PhysicsWorld;

// Handle to one body. Cheap to copy; becomes invalid when the body is removed.
class PhysicsBody {
public:
    PhysicsBody() = default;
    PhysicsBody(PhysicsWorld* w, BodyId id) : world_(w), id_(id) {}
    BodyId id() const { return id_; }
    bool valid() const;
    bool state(BodyState& out) const;
    bool setTransform(const fm::Vec3& p, const fm::Quat& q, bool wake = true);
    bool setLinearVelocity(const fm::Vec3& v);
    bool addImpulse(const fm::Vec3& j);
    bool wake();

private:
    PhysicsWorld* world_ = nullptr;
    BodyId id_ = kInvalidBody;
};

class PhysicsWorld {
public:
    static std::vector<BackendInfo> availableBackends() {
        std::vector<BackendInfo> v;
#if defined(FM_ENABLE_JOLT) && FM_ENABLE_JOLT
        v.push_back({"jolt", std::string("Jolt Physics ") + joltPhysicsVersion(),
                     "Jolt Physics (MIT): broadphase quadtree, continuous collision, sleeping islands"});
#endif
        v.push_back({"fm", "FM Built-in Physics", "FM Engine's own rigid-body solver (physics/Physics.h)"});
        return v;
    }
    static bool isAvailable(const std::string& id) {
        for (const auto& b : availableBackends()) if (b.id == id) return true;
        return false;
    }
    // Backend for new projects: Jolt when compiled in, otherwise FM.
    static std::string defaultBackend() {
#if defined(FM_ENABLE_JOLT) && FM_ENABLE_JOLT
        return "jolt";
#else
        return "fm";
#endif
    }

    static std::unique_ptr<PhysicsBackend> createBackend(const std::string& id, std::string& error) {
        if (id == "fm") return std::make_unique<FMPhysicsBackend>();
#if defined(FM_ENABLE_JOLT) && FM_ENABLE_JOLT
        if (id == "jolt") return createJoltPhysicsBackend();
#else
        if (id == "jolt") { error = "physics backend 'jolt' is not compiled into this build (FM_ENABLE_JOLT=0)"; return nullptr; }
#endif
        error = "unknown physics backend '" + id + "'";
        return nullptr;
    }

    static std::unique_ptr<PhysicsWorld> create(const std::string& backendId, const WorldSettings& s, std::string& error) {
        auto be = createBackend(backendId, error);
        if (!be) return nullptr;
        if (!be->init(s, error)) {
            if (error.empty()) error = "physics backend '" + backendId + "' failed to initialise";
            return nullptr;
        }
        return std::unique_ptr<PhysicsWorld>(new PhysicsWorld(std::move(be)));
    }

    PhysicsBackend& backend() { return *backend_; }
    const PhysicsBackend& backend() const { return *backend_; }
    CollisionSystem& collisions() { return collisions_; }
    const CollisionSystem& collisions() const { return collisions_; }

    PhysicsBody createBody(const BodyDesc& d, std::string& error) {
        return PhysicsBody(this, backend_->createBody(d, error));
    }
    PhysicsBody body(BodyId id) { return PhysicsBody(this, backend_->hasBody(id) ? id : kInvalidBody); }
    bool removeBody(BodyId id) {
        collisions_.forgetBody(id);
        return backend_->removeBody(id);
    }
    std::size_t bodyCount() const { return backend_->bodyCount(); }

    // One fixed step; contact events are available from lastEvents() afterwards.
    const std::vector<CollisionSystem::Event>& step(float dt) {
        collisions_.beginStep();
        backend_->step(dt, [this](BodyId a, BodyId b) { collisions_.report(a, b); });
        events_ = collisions_.endStep(*backend_);
        return events_;
    }
    const std::vector<CollisionSystem::Event>& lastEvents() const { return events_; }

    RayHit raycast(const fm::Vec3& o, const fm::Vec3& dir, float maxDistance) const {
        return backend_->raycast(o, dir, maxDistance);
    }

private:
    explicit PhysicsWorld(std::unique_ptr<PhysicsBackend> be) : backend_(std::move(be)) {}
    std::unique_ptr<PhysicsBackend> backend_;
    CollisionSystem collisions_;
    std::vector<CollisionSystem::Event> events_;
};

inline bool PhysicsBody::valid() const { return world_ && id_ != kInvalidBody && world_->backend().hasBody(id_); }
inline bool PhysicsBody::state(BodyState& out) const { return world_ && world_->backend().getState(id_, out); }
inline bool PhysicsBody::setTransform(const fm::Vec3& p, const fm::Quat& q, bool wake) { return world_ && world_->backend().setTransform(id_, p, q, wake); }
inline bool PhysicsBody::setLinearVelocity(const fm::Vec3& v) { return world_ && world_->backend().setLinearVelocity(id_, v); }
inline bool PhysicsBody::addImpulse(const fm::Vec3& j) { return world_ && world_->backend().addImpulse(id_, j); }
inline bool PhysicsBody::wake() { return world_ && world_->backend().wake(id_); }

}  // namespace fm::physics
