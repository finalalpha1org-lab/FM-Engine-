#pragma once
// FM Engine — physics backend interface (engine/physics/api/PhysicsBackend.h)
//
// The FM physics API is the only thing the editor, the player and scripts
// talk to:
//
//   physics::PhysicsWorld     owns one backend, plus a CollisionSystem
//   physics::PhysicsBody      handle to one body in a PhysicsWorld
//   physics::CollisionSystem  begin/end contact events, built from the pairs
//                             the backend reports each step
//   physics::PhysicsBackend   this interface; one implementation per solver
//
// Backends (engine/physics/Backends/):
//   "fm"    FMPhysicsBackend    — FM's own solver (fm::PhysicsWorld in
//                                 Physics.h). Always compiled in.
//   "jolt"  JoltPhysicsBackend  — Jolt Physics (third_party/Jolt, MIT).
//                                 Compiled only with FM_ENABLE_JOLT=1
//                                 (CMake option FM_ENABLE_JOLT,
//                                 build-wasm.sh FM_ENABLE_JOLT=0|1).
//
// Bodies are referenced by id only, never by pointer, so a backend can
// keep its own storage. All calls happen on one thread (the game thread). A
// backend may use worker threads inside step(), but it reports contacts
// only after step() returns.

#include "core/Math.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fm::physics {

using BodyId = std::uint32_t;
constexpr BodyId kInvalidBody = 0;

enum class MotionType : std::uint8_t { Static, Kinematic, Dynamic };

// Collision shape of a body, in body-local space (centred on the body origin).
struct ShapeDesc {
    enum class Type : std::uint8_t { Sphere, Box, Capsule, Cylinder };
    Type type = Type::Box;
    float radius = 0.5f;                 // Sphere, Capsule, Cylinder
    fm::Vec3 halfExtents{0.5f, 0.5f, 0.5f}; // Box
    float halfHeight = 0.5f;             // Capsule (cylinder part), Cylinder (along local Y)
};

struct BodyDesc {
    ShapeDesc shape;
    fm::Vec3 position{0.0f, 0.0f, 0.0f};
    fm::Quat rotation = fm::Quat::identity();
    MotionType motion = MotionType::Dynamic;
    float mass = 1.0f;          // Dynamic only; ignored for Static/Kinematic
    float friction = 0.5f;
    float restitution = 0.3f;
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;
};

struct BodyState {
    fm::Vec3 position{0.0f, 0.0f, 0.0f};
    fm::Quat rotation = fm::Quat::identity();
    fm::Vec3 linearVelocity{0.0f, 0.0f, 0.0f};
    fm::Vec3 angularVelocity{0.0f, 0.0f, 0.0f};
    MotionType motion = MotionType::Static;
    bool sleeping = false;
};

struct RayHit {
    bool hit = false;
    BodyId body = kInvalidBody;
    fm::Vec3 point{0.0f, 0.0f, 0.0f};
    fm::Vec3 normal{0.0f, 0.0f, 0.0f};
    float distance = 0.0f;
};

struct WorldSettings {
    fm::Vec3 gravity{0.0f, -9.81f, 0.0f};
    std::uint32_t maxBodies = 16384;  // Jolt preallocates per-body tables from this
};

// Called once per touching pair after each step (a < b).
using ContactPairFn = std::function<void(BodyId a, BodyId b)>;

class PhysicsBackend {
public:
    virtual ~PhysicsBackend() = default;

    // Stable id stored in project settings ("fm", "jolt").
    virtual const char* id() const = 0;
    // Human-readable name for the UI and the log ("Jolt Physics 5.7.0").
    virtual std::string displayName() const = 0;

    virtual bool init(const WorldSettings& settings, std::string& error) = 0;

    virtual void setGravity(const fm::Vec3& g) = 0;
    virtual fm::Vec3 gravity() const = 0;

    // Returns kInvalidBody (and sets error) if the body cannot be created.
    virtual BodyId createBody(const BodyDesc& desc, std::string& error) = 0;
    virtual bool removeBody(BodyId id) = 0;
    virtual bool hasBody(BodyId id) const = 0;
    virtual std::size_t bodyCount() const = 0;

    virtual bool getState(BodyId id, BodyState& out) const = 0;
    // Teleport (wakes the body when `wake` is set).
    virtual bool setTransform(BodyId id, const fm::Vec3& position, const fm::Quat& rotation, bool wake) = 0;
    virtual bool setLinearVelocity(BodyId id, const fm::Vec3& v) = 0;
    // Impulse at the centre of mass: delta-v = impulse / mass. Dynamic bodies only.
    virtual bool addImpulse(BodyId id, const fm::Vec3& impulse) = 0;
    virtual bool wake(BodyId id) = 0;

    // Advance the simulation by dt seconds; then call onPair for each touching pair.
    virtual void step(float dt, const ContactPairFn& onPair) = 0;

    virtual RayHit raycast(const fm::Vec3& origin, const fm::Vec3& direction, float maxDistance) const = 0;
};

}  // namespace fm::physics
