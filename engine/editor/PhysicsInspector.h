// ============================================================================
// FM Engine — Editor: Physics Scene Inspector (Step 24g)
// ----------------------------------------------------------------------------
// Read-only inspection over the physics system, plus an editor layer that
// manipulates the physics world with undo/redo. No existing physics code is
// modified — this header only reads PhysicsWorld state and uses its public
// API (createBody/removeBody/step/setters) and the onContact callback.
//
//   PhysicsInspector   — body list, body detail, aggregate stats, contact
//                        capture during stepping, joint/solver counts,
//                        step history, formatPanel text panel.
//   PhysicsSceneEditor — addBody/removeBody + world setting changes
//                        (gravity/substeps/sleep/CCD) with undo/redo.
//
// Contact capture: the inspector temporarily installs a chained onContact
// callback while stepping, records the contacts, then restores the previous
// callback — so a user's own onContact hook keeps working.
// ============================================================================
#pragma once

#include <physics/Physics.h>
#include <physics/PhysicsScene.h>
#include <physics/Constraints.h>
#include <ecs/Entity.h>

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <algorithm>
#include <cstdio>
#include <typeinfo>

namespace fm {

// ============================================================================
// PhysicsInspector — read-only physics state view
// ============================================================================
class PhysicsInspector {
public:
    explicit PhysicsInspector(PhysicsWorld& world) : world_(&world) {}
    PhysicsInspector() : world_(nullptr) {}

    PhysicsWorld& world() const { return *world_; }

    // ---- Body inspection ----

    struct BodySummary {
        uint32_t id = 0;
        std::string mode;      // "Dynamic" / "Static" / "Kinematic"
        float mass = 0.0f;
        bool sleeping = false;
        float speed = 0.0f;    // linear speed magnitude
        fm::Vec3 position;
    };

    std::vector<BodySummary> listBodies() const {
        std::vector<BodySummary> out;
        if (!world_) return out;
        for (const auto& b : world_->bodies()) {
            out.push_back(summarize(b));
        }
        return out;
    }

    BodySummary getBodySummary(uint32_t id) const {
        if (!world_) return {};
        const RigidBody* b = world_->body(id);
        if (!b) return {};
        return summarize(*b);
    }

    struct BodyDetail {
        uint32_t id = 0;
        std::string mode;
        float mass = 0.0f;
        float invMass = 0.0f;
        fm::Vec3 position;
        fm::Vec3 velocity;
        fm::Vec3 force;
        fm::Vec3 angularVelocity;
        fm::Vec3 torque;
        fm::Quat orientation;
        bool sleeping = false;
        int sleepTimer = 0;
        float restitution = 0.0f;
        float friction = 0.0f;
        uint32_t collisionGroup = 0;
        uint32_t collisionMask = 0;
        std::size_t shapeCount = 0;
        float kineticEnergy = 0.0f;
    };

    BodyDetail getBody(uint32_t id) const {
        BodyDetail d;
        if (!world_) return d;
        const RigidBody* b = world_->body(id);
        if (!b) return d;
        d.id = b->id;
        d.mode = modeString(b->mode);
        d.mass = b->mass;
        d.invMass = b->invMass;
        d.position = b->position;
        d.velocity = b->velocity;
        d.force = b->force;
        d.angularVelocity = b->angularVelocity;
        d.torque = b->torque;
        d.orientation = b->orientation;
        d.sleeping = b->sleeping;
        d.sleepTimer = b->sleepTimer;
        d.restitution = b->restitution;
        d.friction = b->friction;
        d.collisionGroup = b->collisionGroup;
        d.collisionMask = b->collisionMask;
        d.shapeCount = b->shapes.size();
        d.kineticEnergy = kineticEnergy(*b);
        return d;
    }

    // ---- Aggregate statistics ----

    struct PhysicsStats {
        int bodyCount = 0;
        int dynamicCount = 0;
        int staticCount = 0;
        int kinematicCount = 0;
        int sleepingCount = 0;
        float totalKineticEnergy = 0.0f;
        float maxSpeed = 0.0f;
    };

    PhysicsStats stats() const {
        PhysicsStats s;
        if (!world_) return s;
        for (const auto& b : world_->bodies()) {
            ++s.bodyCount;
            if (b.isDynamic()) ++s.dynamicCount;
            else if (b.isStatic()) ++s.staticCount;
            else ++s.kinematicCount;
            if (b.sleeping) ++s.sleepingCount;
            s.totalKineticEnergy += kineticEnergy(b);
            s.maxSpeed = std::max(s.maxSpeed, b.velocity.length());
        }
        return s;
    }

    // ---- Contact capture (via onContact during stepping) ----

    struct ContactInfo {
        uint32_t aId = 0;
        uint32_t bId = 0;
        fm::Vec3 normal;
        fm::Vec3 point;
        float depth = 0.0f;
    };

    const std::vector<ContactInfo>& lastContacts() const { return contacts_; }
    int contactCount() const { return static_cast<int>(contacts_.size()); }

    void clearContacts() { contacts_.clear(); }

    // ---- Joints / solvers ----

    std::size_t jointCount() const {
        if (!world_) return 0;
        return ::fm::jointCount(*world_);
    }

    std::size_t solverCount() const {
        if (!world_) return 0;
        return world_->solverCount();
    }

    // ---- World settings (read views) ----

    fm::Vec3 gravity() const { return world_ ? world_->gravity() : fm::Vec3(0, -9.81f, 0); }
    int substeps() const { return world_ ? world_->substeps() : 1; }
    float unloadThreshold() const { return world_ ? world_->unloadThreshold() : 0.0f; }
    int solverIterations() const { return world_ ? world_->solverIterations() : 1; }

    // ---- Stepping + step history ----

    struct StepRecord {
        float dt = 0.0f;
        int bodyCount = 0;
        int contactCount = 0;
        float maxSpeed = 0.0f;
        float totalKineticEnergy = 0.0f;
    };

    void step(float dt) {
        if (!world_) return;
        // Chain: capture contacts while preserving any user callback.
        auto prev = world_->onContact;
        contacts_.clear();
        world_->onContact = [this, prev](RigidBody& a, RigidBody& b, const Contact& c) {
            ContactInfo ci;
            ci.aId = a.id;
            ci.bId = b.id;
            ci.normal = c.normal;
            ci.point = c.point;
            ci.depth = c.depth;
            contacts_.push_back(ci);
            if (prev) prev(a, b, c);
        };
        world_->step(dt);
        world_->onContact = prev;

        StepRecord rec;
        rec.dt = dt;
        auto st = stats();
        rec.bodyCount = st.bodyCount;
        rec.contactCount = static_cast<int>(contacts_.size());
        rec.maxSpeed = st.maxSpeed;
        rec.totalKineticEnergy = st.totalKineticEnergy;
        history_.push_back(rec);
        if (history_.size() > maxHistory_) history_.erase(history_.begin());
    }

    void update(float deltaSeconds, float fixedDt = 1.0f / 60.0f, int maxSteps = 5) {
        if (!world_) return;
        auto prev = world_->onContact;
        contacts_.clear();
        world_->onContact = [this, prev](RigidBody& a, RigidBody& b, const Contact& c) {
            ContactInfo ci;
            ci.aId = a.id;
            ci.bId = b.id;
            ci.normal = c.normal;
            ci.point = c.point;
            ci.depth = c.depth;
            contacts_.push_back(ci);
            if (prev) prev(a, b, c);
        };
        int steps = 0;
        while (deltaSeconds > 0.0f && steps < maxSteps) {
            float dt = std::min(fixedDt, deltaSeconds);
            world_->step(dt);
            deltaSeconds -= dt;
            ++steps;
        }
        world_->onContact = prev;

        StepRecord rec;
        rec.dt = fixedDt * steps;
        auto st = stats();
        rec.bodyCount = st.bodyCount;
        rec.contactCount = static_cast<int>(contacts_.size());
        rec.maxSpeed = st.maxSpeed;
        rec.totalKineticEnergy = st.totalKineticEnergy;
        history_.push_back(rec);
        if (history_.size() > maxHistory_) history_.erase(history_.begin());
    }

    bool stepRecorded() const { return !history_.empty(); }
    const StepRecord& lastStep() const { return history_.empty() ? emptyRecord_ : history_.back(); }
    const std::vector<StepRecord>& stepHistory() const { return history_; }

    // ---- Text panel ----

    std::string formatPanel() const {
        std::string out;
        if (!world_) {
            out += "=== Physics (null world) ===\n";
            return out;
        }
        auto s = stats();
        out += "=== Physics World ===\n";
        out += "Gravity: (" + fmt(gravity()) + ")\n";
        out += "Substeps: " + std::to_string(substeps()) +
               "  CCD: " + (ccd_ ? "on" : "off") +
               "  Sleep: " + (sleepEnabled_ ? "on" : "off") + "\n";
        out += "Solvers: " + std::to_string(solverCount()) +
               "  Joints: " + std::to_string(jointCount()) + "\n";
        out += "Bodies: " + std::to_string(s.bodyCount) +
               " (dynamic " + std::to_string(s.dynamicCount) +
               ", static " + std::to_string(s.staticCount) +
               ", kinematic " + std::to_string(s.kinematicCount) +
               ", sleeping " + std::to_string(s.sleepingCount) + ")\n";
        out += "Kinetic energy: " + std::to_string(s.totalKineticEnergy) +
               "  Max speed: " + std::to_string(s.maxSpeed) + "\n";
        if (!history_.empty()) {
            const auto& last = history_.back();
            out += "Last step: dt=" + std::to_string(last.dt) +
                   ", contacts=" + std::to_string(last.contactCount) +
                   ", KE=" + std::to_string(last.totalKineticEnergy) + "\n";
        }
        if (contacts_.size() > 0) {
            out += "Contacts (" + std::to_string(contacts_.size()) + "):\n";
            for (const auto& c : contacts_) {
                out += "  " + std::to_string(c.aId) + " <-> " + std::to_string(c.bId) +
                       "  depth=" + std::to_string(c.depth) + "\n";
            }
        }
        for (const auto& b : world_->bodies()) {
            auto sum = summarize(b);
            out += "  Body " + std::to_string(sum.id) + " [" + sum.mode + "]" +
                   " mass=" + std::to_string(sum.mass) +
                   " pos=(" + fmt(sum.position) + ")\n";
        }
        return out;
    }

private:
    static constexpr std::size_t maxHistory_ = 64;

    static std::string modeString(RigidBody::Mode m) {
        switch (m) {
            case RigidBody::Mode::Dynamic:  return "Dynamic";
            case RigidBody::Mode::Static:   return "Static";
            case RigidBody::Mode::Kinematic: return "Kinematic";
        }
        return "?";
    }

    static BodySummary summarize(const RigidBody& b) {
        BodySummary s;
        s.id = b.id;
        s.mode = modeString(b.mode);
        s.mass = b.mass;
        s.sleeping = b.sleeping;
        s.speed = b.velocity.length();
        s.position = b.position;
        return s;
    }

    static float kineticEnergy(const RigidBody& b) {
        // Linear KE = 0.5 * m * |v|^2.
        float ke = 0.5f * b.mass * b.velocity.lengthSq();
        // Angular KE = 0.5 * omega_local . I_local . omega_local,
        // where I_local is the diagonal inverse of invInertiaLocal.
        if (b.invInertiaLocal.x > 1e-12f || b.invInertiaLocal.y > 1e-12f ||
            b.invInertiaLocal.z > 1e-12f) {
            fm::Vec3 omegaLocal = b.orientation.conjugate().rotate(b.angularVelocity);
            float Ix = b.invInertiaLocal.x > 1e-12f ? 1.0f / b.invInertiaLocal.x : 0.0f;
            float Iy = b.invInertiaLocal.y > 1e-12f ? 1.0f / b.invInertiaLocal.y : 0.0f;
            float Iz = b.invInertiaLocal.z > 1e-12f ? 1.0f / b.invInertiaLocal.z : 0.0f;
            ke += 0.5f * (omegaLocal.x * omegaLocal.x * Ix +
                          omegaLocal.y * omegaLocal.y * Iy +
                          omegaLocal.z * omegaLocal.z * Iz);
        }
        return ke;
    }

    static std::string fmt(const fm::Vec3& v) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.2f, %.2f, %.2f", v.x, v.y, v.z);
        return buf;
    }

    static StepRecord emptyRecord_;

    // Editor-tracked views of settings that have no public getter on
    // PhysicsWorld (set via setCCDTracked/setSleepEnabledTracked).
    void setCCDTracked(bool on) { ccd_ = on; }
    void setSleepEnabledTracked(bool on) { sleepEnabled_ = on; }

    PhysicsWorld* world_ = nullptr;
    bool ccd_ = false;
    bool sleepEnabled_ = true;
    std::vector<ContactInfo> contacts_;
    std::vector<StepRecord> history_;
};

inline PhysicsInspector::StepRecord PhysicsInspector::emptyRecord_;

// ============================================================================
// PhysicsCommand — interface for undoable physics edits
// ============================================================================
struct PhysicsCommand {
    virtual ~PhysicsCommand() = default;
    virtual void execute() = 0;
    virtual void undo() = 0;
};

// ============================================================================
// PhysicsSceneEditor — physics world manipulation with undo/redo
// ============================================================================
class PhysicsSceneEditor {
public:
    PhysicsSceneEditor(PhysicsWorld& world, PhysicsScene* scene = nullptr)
        : world_(&world), scene_(scene) {}
    PhysicsSceneEditor() : world_(nullptr), scene_(nullptr) {}

    PhysicsWorld& world() { return *world_; }
    PhysicsScene* scene() { return scene_; }

    // Editor-tracked views of settings that have no public getter on
    // PhysicsWorld.
    bool ccd() const { return ccd_; }
    bool sleepEnabled() const { return sleepEnabled_; }

    // ---- Body commands ----

    uint32_t addBody(const Entity& entity, const Collider& collider,
                     float mass = 1.0f, bool isStatic = false) {
        if (!world_) return 0;
        auto cmd = std::make_unique<AddBodyCommand>(world_, scene_, entity, collider, mass, isStatic);
        auto* raw = cmd.get();
        executeCommand(std::move(cmd));
        return raw->bodyId();
    }

    uint32_t addBody(const Collider& collider, const fm::Vec3& position,
                     float mass = 1.0f, bool isStatic = false) {
        if (!world_) return 0;
        auto cmd = std::make_unique<AddBodyCommand>(world_, nullptr, Entity{}, collider, position, mass, isStatic);
        auto* raw = cmd.get();
        executeCommand(std::move(cmd));
        return raw->bodyId();
    }

    bool removeBody(const Entity& entity) {
        if (!world_ || !scene_) return false;
        auto it = scene_->entityToBody().find(entity);
        if (it == scene_->entityToBody().end()) return false;
        auto cmd = std::make_unique<RemoveBodyCommand>(world_, scene_, entity, it->second);
        executeCommand(std::move(cmd));
        return true;
    }

    // ---- World setting commands ----

    void setGravity(fm::Vec3 g) {
        if (!world_) return;
        auto cmd = std::make_unique<SetGravityCommand>(world_, g);
        executeCommand(std::move(cmd));
    }

    void setSubsteps(int n) {
        if (!world_) return;
        auto cmd = std::make_unique<SetSubstepsCommand>(world_, n);
        executeCommand(std::move(cmd));
    }

    void setSleepEnabled(bool on) {
        if (!world_) return;
        auto cmd = std::make_unique<SetSleepCommand>(world_, sleepEnabled_, on);
        executeCommand(std::move(cmd));
        sleepEnabled_ = on;
    }

    void setCCD(bool on) {
        if (!world_) return;
        auto cmd = std::make_unique<SetCCDCommand>(world_, ccd_, on);
        executeCommand(std::move(cmd));
        ccd_ = on;
    }

    // ---- Undo/redo ----

    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }

    void undo() {
        if (undoStack_.empty()) return;
        auto cmd = std::move(undoStack_.back());
        undoStack_.pop_back();
        cmd->undo();
        redoStack_.push_back(std::move(cmd));
        syncTrackedSettings();
    }

    void redo() {
        if (redoStack_.empty()) return;
        auto cmd = std::move(redoStack_.back());
        redoStack_.pop_back();
        cmd->execute();
        undoStack_.push_back(std::move(cmd));
        syncTrackedSettings();
    }

    // Recompute tracked settings by walking the undo stack top-down.
    void syncTrackedSettings() {
        ccd_ = false;
        sleepEnabled_ = true;
        for (const auto& cmd : undoStack_) {
            if (auto* g = dynamic_cast<SetGravityCommand*>(cmd.get()); g) {
                // gravity not tracked as bool, skip
            }
            if (auto* s = dynamic_cast<SetSubstepsCommand*>(cmd.get()); s) {
                // substeps not tracked, skip
            }
            if (auto* sl = dynamic_cast<SetSleepCommand*>(cmd.get()); sl) {
                sleepEnabled_ = sl->current();
            }
            if (auto* c = dynamic_cast<SetCCDCommand*>(cmd.get()); c) {
                ccd_ = c->current();
            }
        }
    }

private:
    void executeCommand(std::unique_ptr<PhysicsCommand> cmd) {
        cmd->execute();
        undoStack_.push_back(std::move(cmd));
        redoStack_.clear();
    }

    // ---- Command implementations ----

    // AddBodyCommand: creates a body (via PhysicsScene if present).
    // Undo removes it; redo re-creates it from the stored snapshot.
    class AddBodyCommand : public PhysicsCommand {
    public:
        AddBodyCommand(PhysicsWorld* world, PhysicsScene* scene, const Entity& entity,
                       const Collider& collider, float mass, bool isStatic)
            : world_(world), scene_(scene), entity_(entity), collider_(collider),
              mass_(mass), isStatic_(isStatic), bodyId_(0) {}

        AddBodyCommand(PhysicsWorld* world, PhysicsScene* scene, const Entity&,
                       const Collider& collider, const fm::Vec3& position,
                       float mass, bool isStatic)
            : world_(world), scene_(scene), collider_(collider),
              position_(position), mass_(mass), isStatic_(isStatic), bodyId_(0) {}

        void execute() override {
            if (!world_) return;
            if (scene_ && entity_.isValid()) {
                bodyId_ = scene_->createBody(entity_, collider_, mass_, isStatic_);
            } else {
                bodyId_ = world_->createBody(collider_, position_, mass_, isStatic_);
            }
        }

        void undo() override {
            if (!world_ || bodyId_ == 0) return;
            if (scene_ && entity_.isValid()) {
                scene_->removeBody(entity_);
            } else {
                world_->removeBody(bodyId_);
            }
            bodyId_ = 0;
        }

        uint32_t bodyId() const { return bodyId_; }

    private:
        PhysicsWorld* world_;
        PhysicsScene* scene_;
        Entity entity_;
        Collider collider_;
        fm::Vec3 position_;
        float mass_;
        bool isStatic_;
        uint32_t bodyId_;
    };

    // RemoveBodyCommand: removes a body and snapshots its state for undo.
    class RemoveBodyCommand : public PhysicsCommand {
    public:
        RemoveBodyCommand(PhysicsWorld* world, PhysicsScene* scene, const Entity& entity,
                          uint32_t bodyId)
            : world_(world), scene_(scene), entity_(entity), bodyId_(bodyId) {
            if (world_) {
                if (const RigidBody* b = world_->body(bodyId)) {
                    collider_ = !b->shapes.empty() ? b->shapes[0].collider : Collider{};
                    mass_ = b->mass;
                    isStatic_ = b->isStatic();
                    position_ = b->position;
                    velocity_ = b->velocity;
                    isKinematic_ = b->isKinematic();
                }
            }
        }

        void execute() override {
            if (!world_) return;
            if (scene_ && entity_.isValid()) {
                scene_->removeBody(entity_);
            } else {
                world_->removeBody(bodyId_);
            }
            bodyId_ = 0;
        }

        void undo() override {
            if (!world_) return;
            if (scene_ && entity_.isValid()) {
                bodyId_ = scene_->createBody(entity_, collider_, mass_, isStatic_);
            } else {
                bodyId_ = world_->createBody(collider_, position_, mass_, isStatic_);
            }
            if (bodyId_ != 0) {
                if (RigidBody* b = world_->body(bodyId_)) {
                    if (isKinematic_) b->setMode(RigidBody::Mode::Kinematic);
                    b->velocity = velocity_;
                }
            }
        }

    private:
        PhysicsWorld* world_;
        PhysicsScene* scene_;
        Entity entity_;
        uint32_t bodyId_;
        Collider collider_;
        float mass_ = 1.0f;
        bool isStatic_ = false;
        bool isKinematic_ = false;
        fm::Vec3 position_;
        fm::Vec3 velocity_;
    };

    class SetGravityCommand : public PhysicsCommand {
    public:
        SetGravityCommand(PhysicsWorld* world, fm::Vec3 g)
            : world_(world), new_(g) {
            if (world_) old_ = world_->gravity();
        }
        void execute() override {
            if (world_) world_->setGravity(new_);
        }
        void undo() override {
            if (world_) world_->setGravity(old_);
        }
    private:
        PhysicsWorld* world_;
        fm::Vec3 old_;
        fm::Vec3 new_;
    };

    class SetSubstepsCommand : public PhysicsCommand {
    public:
        SetSubstepsCommand(PhysicsWorld* world, int n)
            : world_(world), new_(n) {
            if (world_) old_ = world_->substeps();
        }
        void execute() override {
            if (world_) world_->setSubsteps(new_);
        }
        void undo() override {
            if (world_) world_->setSubsteps(old_);
        }
    private:
        PhysicsWorld* world_;
        int old_;
        int new_;
    };

    class SetSleepCommand : public PhysicsCommand {
    public:
        SetSleepCommand(PhysicsWorld* world, bool oldVal, bool on)
            : world_(world), old_(oldVal), new_(on) {}
        void execute() override {
            if (world_) world_->setSleepEnabled(new_);
        }
        void undo() override {
            if (world_) world_->setSleepEnabled(old_);
        }
        bool current() const { return new_; }
    private:
        PhysicsWorld* world_;
        bool old_;
        bool new_;
    };

    class SetCCDCommand : public PhysicsCommand {
    public:
        SetCCDCommand(PhysicsWorld* world, bool oldVal, bool on)
            : world_(world), old_(oldVal), new_(on) {}
        void execute() override {
            if (world_) world_->setCCD(new_);
        }
        void undo() override {
            if (world_) world_->setCCD(old_);
        }
        bool current() const { return new_; }
    private:
        PhysicsWorld* world_;
        bool old_;
        bool new_;
    };

    PhysicsWorld* world_ = nullptr;
    PhysicsScene* scene_ = nullptr;
    // Editor-tracked views of settings that have no public getter on
    // PhysicsWorld (the editor is the writer, so it keeps the values).
    bool ccd_ = false;
    bool sleepEnabled_ = true;
    std::vector<std::unique_ptr<PhysicsCommand>> undoStack_;
    std::vector<std::unique_ptr<PhysicsCommand>> redoStack_;
};

} // namespace fm
