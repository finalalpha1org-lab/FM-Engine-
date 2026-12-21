// ============================================================================
// FM Engine — Ragdoll & Destruction System (Step 31w)
// ----------------------------------------------------------------------------
// A ragdoll physics system and a destructible environment system.
// Builds on the existing Physics.h (Step 20) rigid body engine.
//
//   * RagdollPart — a body part definition (position, mass, shape)
//   * RagdollDefinition — a set of parts with parent/child connections
//   * Ragdoll — an active ragdoll instance managing bodies by ID,
//     with activation, blending with animation, and force application
//   * Fragment — a debris fragment (rigid body by ID)
//   * DestructionVolume — a destructible region
//   * DestructionManager — manages volumes and spawns debris
//
// Ported from Bullet Physics ragdoll, Unreal Chaos destruction,
// Godot Physics (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "Physics.h"
#include "Constraints.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Ragdoll Part
// ============================================================================
struct RagdollPart {
    std::string name;
    enum class Type { Torso, Head, LeftArm, RightArm, LeftLeg, RightLeg };
    Type type = Type::Torso;

    std::string parent;  // parent part name, empty = root
    Vec3 localOffset{0.0f, 0.0f, 0.0f};
    Quat localRotation{0.0f, 0.0f, 0.0f, 1.0f};

    float mass = 1.0f;

    enum class Shape { Sphere, Box, Capsule };
    Shape shape = Shape::Box;
    float sphereRadius = 0.3f;
    Vec3 boxHalf{0.3f, 0.15f, 0.15f};
    float capsuleRadius = 0.15f;
    float capsuleHeight = 0.6f;
};

// ============================================================================
// Ragdoll Definition
// ============================================================================
struct RagdollDefinition {
    std::string name;
    std::vector<RagdollPart> parts;

    const RagdollPart* getPart(const std::string& name) const {
        for (const auto& p : parts) {
            if (p.name == name) return &p;
        }
        return nullptr;
    }

    const RagdollPart* getRootPart() const {
        for (const auto& p : parts) {
            if (p.parent.empty()) return &p;
        }
        return parts.empty() ? nullptr : &parts[0];
    }
};

// ============================================================================
// Ragdoll
// ============================================================================
// An active ragdoll instance: manages body parts as rigid bodies
// (by ID) connected by joints, supports activation, blending with
// animation, and force/impulse application.
class Ragdoll {
public:
    explicit Ragdoll(const RagdollDefinition& def, PhysicsWorld* world)
        : definition_(def), world_(world) {
        build();
    }

    ~Ragdoll() { destroy(); }

    const RagdollDefinition& definition() const { return definition_; }

    bool isActive() const { return active_; }
    bool isBlending() const { return blending_; }
    float getBlendWeight() const { return blendWeight_; }

    // Activates the ragdoll (starts simulation).
    void activate() {
        active_ = true;
        blending_ = false;
        blendWeight_ = 1.0f;
        for (const auto& [name, bodyId] : bodies_) {
            if (world_ && bodyId != UINT32_MAX) {
                if (auto* body = world_->body(bodyId)) {
                    body->setMode(RigidBody::Mode::Dynamic);
                }
            }
        }
    }

    // Deactivates the ragdoll (stops simulation).
    void deactivate() {
        active_ = false;
        blending_ = false;
        blendWeight_ = 0.0f;
        for (const auto& [name, bodyId] : bodies_) {
            if (world_ && bodyId != UINT32_MAX) {
                if (auto* body = world_->body(bodyId)) {
                    body->setMode(RigidBody::Mode::Kinematic);
                }
            }
        }
    }

    // Sets blend mode: 0 = animation, 1 = physics.
    void setBlend(float weight) {
        blending_ = (weight > 0.0f && weight < 1.0f);
        blendWeight_ = std::max(0.0f, std::min(1.0f, weight));
        if (blendWeight_ > 0.0f) active_ = true;
    }

    // Applies an impulse to a named part.
    void applyImpulse(const std::string& partName, const Vec3& impulse) {
        auto it = bodies_.find(partName);
        if (it != bodies_.end() && it->second != UINT32_MAX && active_) {
            if (auto* body = world_->body(it->second)) {
                body->applyImpulse(impulse);
            }
        }
    }

    // Applies a force to a named part.
    void applyForce(const std::string& partName, const Vec3& force) {
        auto it = bodies_.find(partName);
        if (it != bodies_.end() && it->second != UINT32_MAX && active_) {
            if (auto* body = world_->body(it->second)) {
                body->applyForce(force);
            }
        }
    }

    // Gets the world position of a named part.
    Vec3 getPartPosition(const std::string& partName) const {
        auto it = bodies_.find(partName);
        if (it != bodies_.end() && it->second != UINT32_MAX && world_) {
            if (auto* body = world_->body(it->second)) {
                return body->position;
            }
        }
        return Vec3();
    }

    // Gets the world rotation of a named part.
    Quat getPartRotation(const std::string& partName) const {
        auto it = bodies_.find(partName);
        if (it != bodies_.end() && it->second != UINT32_MAX && world_) {
            if (auto* body = world_->body(it->second)) {
                return body->orientation;
            }
        }
        return Quat();
    }

    // Sets the position of a named part (for animation blending).
    void setPartPosition(const std::string& partName, const Vec3& pos) {
        auto it = bodies_.find(partName);
        if (it != bodies_.end() && it->second != UINT32_MAX && world_) {
            if (auto* body = world_->body(it->second)) {
                body->position = pos;
            }
        }
    }

    // Sets the rotation of a named part (for animation blending).
    void setPartRotation(const std::string& partName, const Quat& rot) {
        auto it = bodies_.find(partName);
        if (it != bodies_.end() && it->second != UINT32_MAX && world_) {
            if (auto* body = world_->body(it->second)) {
                body->orientation = rot;
            }
        }
    }

    int getPartCount() const { return static_cast<int>(bodies_.size()); }

    std::vector<std::string> getPartNames() const {
        std::vector<std::string> names;
        for (const auto& [name, bodyId] : bodies_) {
            names.push_back(name);
        }
        return names;
    }

    // Resets the ragdoll to its initial pose.
    void reset() {
        for (const auto& [name, bodyId] : bodies_) {
            if (bodyId == UINT32_MAX || !world_) continue;
            auto* body = world_->body(bodyId);
            if (!body) continue;
            const auto* part = definition_.getPart(name);
            if (!part) continue;
            body->position = part->localOffset;
            body->orientation = part->localRotation;
            body->velocity = Vec3();
            body->angularVelocity = Vec3();
            body->force = Vec3();
            body->torque = Vec3();
        }
    }

    // Updates the ragdoll: if blending, scales velocities.
    void update(float dt) {
        if (!active_ || !world_) return;
        if (blending_ && blendWeight_ < 1.0f) {
            for (const auto& [name, bodyId] : bodies_) {
                if (bodyId == UINT32_MAX) continue;
                if (auto* body = world_->body(bodyId)) {
                    body->velocity *= blendWeight_;
                    body->angularVelocity *= blendWeight_;
                }
            }
        }
    }

    // Destroys the ragdoll (removes all bodies and joints).
    void destroy() {
        if (!world_) {
            bodies_.clear();
            joints_.clear();
            return;
        }
        for (const auto& [name, bodyId] : bodies_) {
            if (bodyId != UINT32_MAX) {
                world_->removeBody(bodyId);
            }
        }
        for (const auto& [name, joint] : joints_) {
            if (joint) {
                removeJoint(*world_, joint);
                delete joint;
            }
        }
        bodies_.clear();
        joints_.clear();
        active_ = false;
    }

private:
    RagdollDefinition definition_;
    PhysicsWorld* world_ = nullptr;
    std::unordered_map<std::string, std::uint32_t> bodies_;
    std::unordered_map<std::string, Joint*> joints_;
    bool active_ = false;
    bool blending_ = false;
    float blendWeight_ = 0.0f;

    void build() {
        if (!world_) return;

        // Create bodies for each part.
        for (const auto& part : definition_.parts) {
            Collider col;
            switch (part.shape) {
                case RagdollPart::Shape::Sphere:
                    col.type = Collider::Type::Sphere;
                    col.radius = part.sphereRadius;
                    break;
                case RagdollPart::Shape::Box:
                    col.type = Collider::Type::Box;
                    col.halfExtents = part.boxHalf;
                    break;
                case RagdollPart::Shape::Capsule:
                    col.type = Collider::Type::Capsule;
                    col.radius = part.capsuleRadius;
                    col.halfHeight = part.capsuleHeight * 0.5f;
                    break;
            }
            std::uint32_t bodyId = world_->createBody(
                col, part.localOffset, part.mass, false);
            bodies_[part.name] = bodyId;
        }

        // Create joints connecting parent to child.
        for (const auto& part : definition_.parts) {
            if (part.parent.empty()) continue;

            auto parentIt = bodies_.find(part.parent);
            if (parentIt == bodies_.end()) continue;

            // Create a point-to-point (ball-socket) joint.
            auto childIt = bodies_.find(part.name);
            if (childIt != bodies_.end()) {
                auto* joint = new PointJoint(
                    parentIt->second, childIt->second,
                    Vec3(),  // parent anchor at body origin
                    part.localOffset * -1.0f);  // child anchor
                if (world_) {
                    addJoint(*world_, joint);
                }
                joints_[part.name + "_" + part.parent] = joint;
            }
        }
    }
};

// ============================================================================
// Fragment
// ============================================================================
struct Fragment {
    std::uint32_t bodyId = 0;
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    bool alive = false;
    float life = 10.0f;

    static Fragment create(const Vec3& pos, const Vec3& vel,
                           const Vec3& boxHalf, float mass,
                           PhysicsWorld* world) {
        Fragment f;
        f.position = pos;
        f.velocity = vel;
        if (world) {
            Collider col;
            col.type = Collider::Type::Box;
            col.halfExtents = boxHalf;
            f.bodyId = world->createBody(col, pos, mass, false);
            f.alive = (f.bodyId != 0);
            if (f.alive) {
                if (auto* body = world->body(f.bodyId)) {
                    body->velocity = vel;
                    float angVel = 2.0f + static_cast<float>(rand()) / RAND_MAX * 3.0f;
                    body->angularVelocity = Vec3(
                        (static_cast<float>(rand()) / RAND_MAX - 0.5f) * angVel,
                        (static_cast<float>(rand()) / RAND_MAX - 0.5f) * angVel,
                        (static_cast<float>(rand()) / RAND_MAX - 0.5f) * angVel);
                }
            }
        }
        return f;
    }

    void update(float dt) {
        if (!alive) return;
        life -= dt;
        if (life <= 0.0f) alive = false;
    }
};

// ============================================================================
// DestructionVolume
// ============================================================================
struct DestructionVolume {
    std::string id;
    std::string name;

    bool useSphere = true;
    Vec3 center{0.0f, 0.0f, 0.0f};
    float radius = 5.0f;
    Vec3 boxHalf{2.0f, 2.0f, 2.0f};

    bool destroyed = false;
    bool destructible = true;
    float health = 100.0f;
    float damagePerImpact = 25.0f;
    float minImpactForce = 10.0f;

    int maxFragments = 20;
    float fragmentMass = 1.0f;
    Vec3 fragmentHalfSize{0.3f, 0.3f, 0.3f};

    bool applyImpact(const Vec3& impactPoint, float force) {
        if (!destructible || destroyed) return false;
        if (force < minImpactForce) return false;

        health -= damagePerImpact * (force / minImpactForce);
        if (health <= 0.0f) {
            health = 0.0f;
            destroyed = true;
            return true;
        }
        return false;
    }

    bool contains(const Vec3& point) const {
        if (useSphere) {
            return (point - center).length() <= radius;
        } else {
            Vec3 d = point - center;
            return std::abs(d.x) <= boxHalf.x &&
                   std::abs(d.y) <= boxHalf.y &&
                   std::abs(d.z) <= boxHalf.z;
        }
    }
};

// ============================================================================
// DestructionManager
// ============================================================================
class DestructionManager {
public:
    explicit DestructionManager(PhysicsWorld* world = nullptr)
        : world_(world) {}

    int addVolume(const DestructionVolume& vol) {
        volumes_.push_back(vol);
        return static_cast<int>(volumes_.size() - 1);
    }

    DestructionVolume* getVolume(int index) {
        if (index < 0 || index >= static_cast<int>(volumes_.size()))
            return nullptr;
        return &volumes_[index];
    }

    DestructionVolume* getVolume(const std::string& id) {
        for (auto& v : volumes_) {
            if (v.id == id) return &v;
        }
        return nullptr;
    }

    bool applyImpact(int volumeIndex, const Vec3& impactPoint, float force) {
        auto* vol = getVolume(volumeIndex);
        if (!vol || !vol->destructible || vol->destroyed) return false;

        if (vol->applyImpact(impactPoint, force)) {
            spawnDebris(*vol);
            return true;
        }
        return false;
    }

    bool applyImpact(const std::string& volumeId,
                     const Vec3& impactPoint, float force) {
        auto* vol = getVolume(volumeId);
        if (!vol) return false;
        return applyImpact(static_cast<int>(vol - volumes_.data()),
                           impactPoint, force);
    }

    void applyDamageAtPoint(const Vec3& point, float force) {
        for (int i = 0; i < static_cast<int>(volumes_.size()); ++i) {
            auto& vol = volumes_[i];
            if (vol.destructible && !vol.destroyed && vol.contains(point)) {
                applyImpact(i, point, force);
            }
        }
    }

    void spawnDebris(const DestructionVolume& vol) {
        if (!world_) return;

        int count = std::min(vol.maxFragments, 50);
        for (int i = 0; i < count; ++i) {
            Vec3 pos;
            if (vol.useSphere) {
                float r = vol.radius * std::sqrt(static_cast<float>(rand()) / RAND_MAX);
                float theta = static_cast<float>(rand()) / RAND_MAX * 3.14159f;
                float phi = static_cast<float>(rand()) / RAND_MAX * 2.0f * 3.14159f;
                pos = vol.center + Vec3(
                    r * std::sin(theta) * std::cos(phi),
                    r * std::cos(theta),
                    r * std::sin(theta) * std::sin(phi));
            } else {
                pos = vol.center + Vec3(
                    (static_cast<float>(rand()) / RAND_MAX - 0.5f) * 2.0f * vol.boxHalf.x,
                    (static_cast<float>(rand()) / RAND_MAX - 0.5f) * 2.0f * vol.boxHalf.y,
                    (static_cast<float>(rand()) / RAND_MAX - 0.5f) * 2.0f * vol.boxHalf.z);
            }

            Vec3 dir = pos - vol.center;
            float len = dir.length();
            if (len < 1e-4f) dir = Vec3(0, 1, 0);
            else dir = dir / len;
            float speed = 3.0f + static_cast<float>(rand()) / RAND_MAX * 5.0f;
            Vec3 vel = dir * speed;

            Fragment frag = Fragment::create(pos, vel, vol.fragmentHalfSize,
                                             vol.fragmentMass, world_);
            if (frag.alive) fragments_.push_back(frag);
        }
    }

    void update(float dt) {
        for (auto& frag : fragments_) {
            frag.update(dt);
            if (!frag.alive && world_ && frag.bodyId != 0) {
                world_->removeBody(frag.bodyId);
            }
        }
        fragments_.erase(
            std::remove_if(fragments_.begin(), fragments_.end(),
                           [](const Fragment& f) { return !f.alive; }),
            fragments_.end());
    }

    const std::vector<Fragment>& getFragments() const { return fragments_; }
    int getFragmentCount() const { return static_cast<int>(fragments_.size()); }
    int getVolumeCount() const { return static_cast<int>(volumes_.size()); }

    void reset() {
        for (auto& vol : volumes_) {
            vol.destroyed = false;
            vol.health = 100.0f;
        }
        for (auto& frag : fragments_) {
            if (world_ && frag.bodyId != 0) {
                world_->removeBody(frag.bodyId);
            }
        }
        fragments_.clear();
    }

private:
    PhysicsWorld* world_ = nullptr;
    std::vector<DestructionVolume> volumes_;
    std::vector<Fragment> fragments_;
};

// ============================================================================
// Default Ragdoll Definition
// ============================================================================
inline RagdollDefinition createDefaultRagdoll() {
    RagdollDefinition def;
    def.name = "Humanoid";

    RagdollPart torso;
    torso.name = "Torso";
    torso.type = RagdollPart::Type::Torso;
    torso.localOffset = Vec3(0.0f, 1.0f, 0.0f);
    torso.mass = 30.0f;
    torso.shape = RagdollPart::Shape::Box;
    torso.boxHalf = Vec3(0.25f, 0.35f, 0.15f);
    def.parts.push_back(torso);

    RagdollPart head;
    head.name = "Head";
    head.type = RagdollPart::Type::Head;
    head.parent = "Torso";
    head.localOffset = Vec3(0.0f, 0.7f, 0.0f);
    head.mass = 5.0f;
    head.shape = RagdollPart::Shape::Sphere;
    head.sphereRadius = 0.15f;
    def.parts.push_back(head);

    RagdollPart leftArm;
    leftArm.name = "LeftArm";
    leftArm.type = RagdollPart::Type::LeftArm;
    leftArm.parent = "Torso";
    leftArm.localOffset = Vec3(-0.35f, 0.1f, 0.0f);
    leftArm.mass = 3.0f;
    leftArm.shape = RagdollPart::Shape::Capsule;
    leftArm.capsuleRadius = 0.08f;
    leftArm.capsuleHeight = 0.6f;
    def.parts.push_back(leftArm);

    RagdollPart rightArm;
    rightArm.name = "RightArm";
    rightArm.type = RagdollPart::Type::RightArm;
    rightArm.parent = "Torso";
    rightArm.localOffset = Vec3(0.35f, 0.1f, 0.0f);
    rightArm.mass = 3.0f;
    rightArm.shape = RagdollPart::Shape::Capsule;
    rightArm.capsuleRadius = 0.08f;
    rightArm.capsuleHeight = 0.6f;
    def.parts.push_back(rightArm);

    RagdollPart leftLeg;
    leftLeg.name = "LeftLeg";
    leftLeg.type = RagdollPart::Type::LeftLeg;
    leftLeg.parent = "Torso";
    leftLeg.localOffset = Vec3(-0.12f, -0.4f, 0.0f);
    leftLeg.mass = 5.0f;
    leftLeg.shape = RagdollPart::Shape::Capsule;
    leftLeg.capsuleRadius = 0.1f;
    leftLeg.capsuleHeight = 0.7f;
    def.parts.push_back(leftLeg);

    RagdollPart rightLeg;
    rightLeg.name = "RightLeg";
    rightLeg.type = RagdollPart::Type::RightLeg;
    rightLeg.parent = "Torso";
    rightLeg.localOffset = Vec3(0.12f, -0.4f, 0.0f);
    rightLeg.mass = 5.0f;
    rightLeg.shape = RagdollPart::Shape::Capsule;
    rightLeg.capsuleRadius = 0.1f;
    rightLeg.capsuleHeight = 0.7f;
    def.parts.push_back(rightLeg);

    return def;
}

} // namespace fm
