// IPhysicsWorld.h — Backend-agnostic physics world abstraction.
//
// Defines the abstract interface that any physics backend (custom engine,
// Jolt, Rapier) must implement. `CustomPhysicsWorld` is the default
// implementation that wraps the existing `PhysicsWorld` engine.
//
// Design goals:
//   - Zero breaking changes: the concrete `PhysicsWorld` class is NOT
//     modified to implement this interface. Instead, `CustomPhysicsWorld`
//     delegates to it. Existing code that uses `PhysicsWorld` directly
//     continues to work unchanged.
//   - Selectable backends: games/editors depend on `IPhysicsWorld*` and
//     never touch the concrete type. A factory creates the desired backend.
//   - Full API coverage: every public operation of `PhysicsWorld` is
//     exposed on the interface so no capability is lost by abstraction.

#pragma once

#include "Physics.h"
#include <functional>
#include <memory>

namespace fm {

// ---------------------------------------------------------------------------
// IPhysicsWorld — abstract physics world interface
// ---------------------------------------------------------------------------
class IPhysicsWorld {
public:
    virtual ~IPhysicsWorld() = default;

    // ---- Configuration ----------------------------------------------------
    virtual void setGravity(fm::Vec3 g) = 0;
    virtual fm::Vec3 gravity() const = 0;

    virtual void setCCD(bool on) = 0;
    virtual void setSleepEnabled(bool on) = 0;

    virtual void setSubsteps(int n) = 0;
    virtual int substeps() const = 0;

    virtual void setUnloadThreshold(float v) = 0;
    virtual float unloadThreshold() const = 0;

    virtual void setSolverIterations(int n) = 0;
    virtual int solverIterations() const = 0;

    // ---- Body management -------------------------------------------------
    // Create a body from a single collider. Returns the new body ID.
    virtual uint32_t createBody(const Collider& collider, const fm::Vec3& position,
                                float mass = 1.0f, bool isStatic = false) = 0;

    // Create a body with compound shapes. Returns the new body ID.
    virtual uint32_t createCompoundBody(const std::vector<Shape>& shapes,
                                        const fm::Vec3& position, float mass = 1.0f,
                                        bool isStatic = false) = 0;

    // Remove a body and clean up all associated state (manifold cache, etc.).
    virtual void removeBody(uint32_t id) = 0;

    // Raw body access. Returns nullptr if the ID is invalid.
    virtual RigidBody* body(uint32_t id) = 0;
    virtual const RigidBody* body(uint32_t id) const = 0;

    virtual std::size_t bodyCount() const = 0;
    virtual const std::vector<RigidBody>& bodies() const = 0;

    // ---- Simulation -----------------------------------------------------
    // One fixed-timestep simulation step.
    virtual void step(float dt) = 0;

    // Fixed-timestep driver with accumulator.
    virtual void update(float deltaSeconds, float fixedDt = 1.0f / 60.0f,
                        int maxSteps = 5) = 0;

    // ---- Queries ---------------------------------------------------------
    // Raycast against all bodies. Returns the closest hit.
    virtual RayHit raycast(const fm::Vec3& origin, const fm::Vec3& direction,
                           float maxDistance = 1e30f,
                           uint32_t excludeBody = 0) const = 0;

    // Sphere cast along a ray; return first contact.
    virtual RayHit sphereCast(const fm::Vec3& center, float radius,
                              const fm::Vec3& direction,
                              float maxDistance = 1e30f) = 0;

    // AABB spatial query: return all body IDs whose AABB overlaps the box.
    virtual std::vector<uint32_t> queryAABB(const fm::Vec3& min,
                                            const fm::Vec3& max) const = 0;

    // ---- Constraints / joints --------------------------------------------
    // The world solves registered constraints inside the substep loop.
    // The CALLER owns joint lifetimes; keep a joint alive while registered.
    // The callback receives the concrete world (backend-specific) for
    // position correction and force application.
    using SolverFn = std::function<void(IPhysicsWorld&)>;
    virtual void addSolver(Joint* joint, SolverFn fn) = 0;
    virtual void removeSolver(Joint* joint) = 0;
    virtual std::size_t solverCount() const = 0;
    virtual void clearSolvers() = 0;

    // ---- Contact events --------------------------------------------------
    // Fired when two bodies touch. May be called multiple times per pair
    // per step. `a`/`b` are the bodies, `c` the contact.
    virtual void setContactCallback(
        std::function<void(RigidBody&, RigidBody&, const Contact&)> cb) = 0;
};

// ---------------------------------------------------------------------------
// CustomPhysicsWorld — default backend wrapping the built-in engine
// ---------------------------------------------------------------------------
// Delegates every call to an internal `PhysicsWorld`. This is the
// zero-risk path: the existing engine is reused as-is behind the
// interface, so switching to Jolt/Rapier later only requires creating
// a new IPhysicsWorld implementation and swapping it at the factory.
class CustomPhysicsWorld : public IPhysicsWorld {
public:
    explicit CustomPhysicsWorld(fm::Vec3 gravity = fm::Vec3(0.0f, -9.81f, 0.0f))
        : world_(gravity) {}

    // ---- Configuration ----------------------------------------------------
    void setGravity(fm::Vec3 g) override { world_.setGravity(g); }
    fm::Vec3 gravity() const override { return world_.gravity(); }

    void setCCD(bool on) override { world_.setCCD(on); }
    void setSleepEnabled(bool on) override { world_.setSleepEnabled(on); }

    void setSubsteps(int n) override { world_.setSubsteps(n); }
    int substeps() const override { return world_.substeps(); }

    void setUnloadThreshold(float v) override { world_.setUnloadThreshold(v); }
    float unloadThreshold() const override { return world_.unloadThreshold(); }

    void setSolverIterations(int n) override { world_.setSolverIterations(n); }
    int solverIterations() const override { return world_.solverIterations(); }

    // ---- Body management -------------------------------------------------
    uint32_t createBody(const Collider& collider, const fm::Vec3& position,
                        float mass, bool isStatic) override {
        return world_.createBody(collider, position, mass, isStatic);
    }

    uint32_t createCompoundBody(const std::vector<Shape>& shapes,
                                const fm::Vec3& position, float mass,
                                bool isStatic) override {
        return world_.createCompoundBody(shapes, position, mass, isStatic);
    }

    void removeBody(uint32_t id) override { world_.removeBody(id); }

    RigidBody* body(uint32_t id) override { return world_.body(id); }
    const RigidBody* body(uint32_t id) const override { return world_.body(id); }

    std::size_t bodyCount() const override { return world_.bodyCount(); }
    const std::vector<RigidBody>& bodies() const override {
        return world_.bodies();
    }

    // ---- Simulation -----------------------------------------------------
    void step(float dt) override { world_.step(dt); }

    void update(float deltaSeconds, float fixedDt, int maxSteps) override {
        world_.update(deltaSeconds, fixedDt, maxSteps);
    }

    // ---- Queries ---------------------------------------------------------
    RayHit raycast(const fm::Vec3& origin, const fm::Vec3& direction,
                   float maxDistance, uint32_t excludeBody) const override {
        return world_.raycast(origin, direction, maxDistance, excludeBody);
    }

    RayHit sphereCast(const fm::Vec3& center, float radius,
                      const fm::Vec3& direction, float maxDistance) override {
        return world_.sphereCast(center, radius, direction, maxDistance);
    }

    std::vector<uint32_t> queryAABB(const fm::Vec3& min,
                                    const fm::Vec3& max) const override {
        return world_.queryAABB(min, max);
    }

    // ---- Constraints / joints --------------------------------------------
    // Adapt the interface callback (IPhysicsWorld&) to the concrete
    // callback (PhysicsWorld&) by casting through this wrapper.
    void addSolver(Joint* joint, SolverFn fn) override {
        world_.addSolver(joint,
            [this, fn = std::move(fn)](PhysicsWorld& w) mutable {
                // `w` is the internal world; `this` is the IPhysicsWorld.
                // The user callback receives the interface, not the concrete.
                (void)w;
                fn(*this);
            });
    }

    void removeSolver(Joint* joint) override { world_.removeSolver(joint); }
    std::size_t solverCount() const override { return world_.solverCount(); }
    void clearSolvers() override { world_.clearSolvers(); }

    // ---- Contact events --------------------------------------------------
    void setContactCallback(
        std::function<void(RigidBody&, RigidBody&, const Contact&)> cb) override {
        world_.onContact = std::move(cb);
    }

    // Access the underlying concrete world (for editor inspectors, etc.).
    PhysicsWorld& concrete() { return world_; }
    const PhysicsWorld& concrete() const { return world_; }

private:
    PhysicsWorld world_;
};

// ---------------------------------------------------------------------------
// Factory — selectable backend
// ---------------------------------------------------------------------------
// Currently only the custom backend is available. When Jolt or Rapier
// integration lands, add `createJoltPhysicsWorld()` / `createRapierPhysicsWorld()`
// and a string-based selector here.
inline std::unique_ptr<IPhysicsWorld> createPhysicsWorld(
    fm::Vec3 gravity = fm::Vec3(0.0f, -9.81f, 0.0f)) {
    return std::make_unique<CustomPhysicsWorld>(gravity);
}

} // namespace fm
