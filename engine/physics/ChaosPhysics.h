// ============================================================================
// FM Engine — Chaos Physics System (Step 31kk)
// ----------------------------------------------------------------------------
// Procedural destruction and advanced simulation: geometry fracture,
// damage-based destruction, cloth with tearing, and a unified chaos
// simulation manager.
//
//   * FracturePattern — algorithm for splitting a mesh into fragments
//     (Voxel, Voronoi, Random, Convex)
//   * FractureOptions — parameters controlling fragment generation
//   * Damageable — accumulates damage and shatters at a health threshold
//   * Fragment — a rigid-body shard with vertices, mass, velocity
//   * FracturedMesh — a destructible mesh holding original geometry +
//     generated fragments, with damage accumulation
//   * ChaosCloth — a cloth asset with stiffness, damping, tearing
//   * ChaosDestructionVolume — a region that damages overlapping meshes
//   * ChaosSimulationManager — manages all chaos assets, updates
//     fractures, cloth, and volumes, and emits destruction events
//
// Ported from Unreal Chaos destruction, Bullet fracture patterns,
// Godot Physics (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <rendering/Frustum.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Fracture Pattern
// ============================================================================
enum class FracturePattern {
    None,        // No fracture — single solid piece
    Voxel,       // Grid-based voxel fracture (uniform cubes)
    Voronoi,     // Voronoi cell fracture (organic shards)
    Random,      // Random planar fracture
    Convex       // Convex decomposition (multiple convex shards)
};

inline const char* fracturePatternName(FracturePattern p) {
    switch (p) {
        case FracturePattern::None:     return "None";
        case FracturePattern::Voxel:    return "Voxel";
        case FracturePattern::Voronoi:  return "Voronoi";
        case FracturePattern::Random:   return "Random";
        case FracturePattern::Convex:   return "Convex";
    }
    return "Unknown";
}

// ============================================================================
// Fracture Options
// ============================================================================
struct FractureOptions {
    FracturePattern pattern = FracturePattern::Voronoi;
    int    maxFragments   = 16;       // Maximum shards to generate
    float  minShardSize   = 0.1f;     // Minimum shard dimension
    float  maxShardSize   = 1.0f;     // Maximum shard dimension
    float  impactForce    = 5.0f;     // Applied impulse magnitude on fracture
    float  explosionForce = 0.0f;     // Radial explosion impulse (0 = no explosion)
    int    maxVelocityIterations = 4; // Solver iterations for fragment velocities

    FractureOptions() = default;
    FractureOptions(FracturePattern pat) : pattern(pat) {}
};

// ============================================================================
// Fragment
// ============================================================================
// A single rigid-body shard produced by fracture.
struct Fragment {
    Vec3 position{0, 0, 0};          // World position (centroid)
    Vec3 velocity{0, 0, 0};          // Current velocity
    Vec3 angularVelocity{0, 0, 0};   // Angular velocity
    Vec3 force{0, 0, 0};             // Accumulated force this step
    float mass = 1.0f;               // Mass
    float invMass = 1.0f;            // Inverse mass (0 = static)
    float radius = 0.1f;             // Collision radius (sphere)
    AABB bounds;                      // World AABB

    // Original local vertices (for rendering / re-meshing).
    std::vector<Vec3> vertices;

    Fragment() = default;

    void applyImpulse(const Vec3& impulse) {
        velocity += impulse * invMass;
    }

    void applyForce(const Vec3& f) {
        force += f;
    }

    void integrate(float dt) {
        if (invMass == 0.0f) return;
        velocity += force * invMass * dt;
        position += velocity * dt;
        force = Vec3(0, 0, 0);
        // Update bounds center.
        bounds.min += Vec3(0, 0, 0);
        bounds.max = bounds.min + Vec3(radius * 2.0f, radius * 2.0f, radius * 2.0f);
    }
};

// ============================================================================
// Damageable
// ============================================================================
// Accumulates damage and triggers destruction when health is depleted.
struct Damageable {
    float health          = 100.0f;   // Current health
    float maxHealth       = 100.0f;   // Max health (damage threshold)
    float damageAccum     = 0.0f;     // Accumulated damage this frame
    bool  destroyed       = false;    // Shattered?
    bool  damageable      = true;     // Can receive damage?

    Damageable() = default;
    Damageable(float maxH) : health(maxH), maxHealth(maxH) {}

    // Apply damage. Returns true if the damageable was destroyed.
    bool applyDamage(float amount) {
        if (!damageable || destroyed || amount <= 0.0f) return false;
        damageAccum += amount;
        health -= amount;
        if (health <= 0.0f) {
            health = 0.0f;
            destroyed = true;
            return true;
        }
        return false;
    }

    void reset() {
        health = maxHealth;
        damageAccum = 0.0f;
        destroyed = false;
    }

    float damagePercent() const {
        if (maxHealth <= 0.0f) return 0.0f;
        return std::clamp(health / maxHealth, 0.0f, 1.0f);
    }
};

// ============================================================================
// Fractured Mesh
// ============================================================================
// A destructible mesh: holds original geometry, generates fragments on
// fracture, accumulates damage, and tracks its active state.
class FracturedMesh {
public:
    FracturedMesh() : id_(nextMeshId_.fetch_add(1)) {}

    explicit FracturedMesh(const std::string& name, const AABB& bounds)
        : name_(name), bounds_(bounds), id_(nextMeshId_.fetch_add(1)) {}

    // ---- Identity ----------------------------------------------------------
    const std::string& name() const { return name_; }
    std::uint32_t id() const { return id_; }

    // ---- Geometry ---------------------------------------------------------
    void setGeometry(const std::vector<Vec3>& verts, const AABB& b) {
        vertices_ = verts;
        bounds_ = b;
    }

    const std::vector<Vec3>& vertices() const { return vertices_; }
    const AABB& bounds() const { return bounds_; }

    // ---- Damage -----------------------------------------------------------
    Damageable& damage() { return damage_; }
    const Damageable& damage() const { return damage_; }

    // Apply damage. Returns true if this fracture triggered destruction.
    bool applyDamage(float amount) { return damage_.applyDamage(amount); }

    // ---- Fracture ---------------------------------------------------------
    void setFractureOptions(const FractureOptions& opts) { options_ = opts; }
    const FractureOptions& fractureOptions() const { return options_; }

    // Generate fragments from the mesh. Returns the number of fragments
    // produced. If the mesh is already destroyed or has no geometry,
    // returns 0.
    std::size_t fracture();

    // ---- Fragments --------------------------------------------------------
    const std::vector<Fragment>& fragments() const { return fragments_; }
    std::vector<Fragment>& mutableFragments() { return fragments_; }
    bool hasFragments() const { return !fragments_.empty(); }
    std::size_t fragmentCount() const { return fragments_.size(); }

    // ---- State ------------------------------------------------------------
    bool isDestroyed() const { return damage_.destroyed; }
    bool isActive() const { return damage_.damageable && !damage_.destroyed; }
    void setActive(bool a) { damage_.damageable = a; }
    void reset() {
        damage_.reset();
        fragments_.clear();
        fragmented_ = false;
    }

    // Integrate all fragments forward by dt (gravity + velocity).
    void integrateFragments(const Vec3& gravity, float dt);

    // Get the combined AABB of all fragments (for broadphase).
    AABB fragmentBounds() const;

private:
    std::string name_;
    std::uint32_t id_ = 0;
    static std::atomic<std::uint32_t> nextMeshId_;

    std::vector<Vec3> vertices_;
    AABB bounds_{Vec3(0, 0, 0), Vec3(0, 0, 0)};
    FractureOptions options_;
    Damageable damage_;
    std::vector<Fragment> fragments_;
    bool fragmented_ = false;
};

inline std::atomic<std::uint32_t> FracturedMesh::nextMeshId_{1};

// Generate fragments for a mesh based on its fracture pattern.
inline std::size_t FracturedMesh::fracture() {
    if (!damage_.damageable || vertices_.empty())
        return 0;
    if (fragmented_) return fragments_.size(); // Already fractured

    const auto& opts = options_;
    int maxFrag = std::max(1, opts.maxFragments);
    fragments_.clear();

    switch (opts.pattern) {
        case FracturePattern::None:
            // No fracture — create a single solid fragment.
            fragments_.emplace_back();
            fragments_.back().position = bounds_.center();
            fragments_.back().radius = bounds_.halfExtents().x;
            fragments_.back().mass = 1.0f;
            fragments_.back().invMass = 1.0f;
            fragments_.back().vertices = vertices_;
            fragments_.back().bounds = bounds_;
            fragmented_ = true;
            return 1;

        case FracturePattern::Voxel: {
            // Grid-based: split the bounds into a uniform grid.
            Vec3 half = bounds_.halfExtents();
            int gx = std::max(1, static_cast<int>(std::ceil(2.0f * half.x / std::max(opts.minShardSize, 0.01f))));
            int gy = std::max(1, static_cast<int>(std::ceil(2.0f * half.y / std::max(opts.minShardSize, 0.01f))));
            int gz = std::max(1, static_cast<int>(std::ceil(2.0f * half.z / std::max(opts.minShardSize, 0.01f))));
            int total = gx * gy * gz;
            int limit = std::min(maxFrag, total);
            int idx = 0;
            for (int x = 0; x < gx && idx < limit; ++x)
                for (int y = 0; y < gy && idx < limit; ++y)
                    for (int z = 0; z < gz && idx < limit; ++z) {
                        Vec3 center = bounds_.min + Vec3(
                            (x + 0.5f) / gx * (bounds_.max.x - bounds_.min.x),
                            (y + 0.5f) / gy * (bounds_.max.y - bounds_.min.y),
                            (z + 0.5f) / gz * (bounds_.max.z - bounds_.min.z));
                        Fragment f;
                        f.position = center;
                        f.radius = std::min(opts.maxShardSize, (bounds_.max.x - bounds_.min.x) / gx * 0.5f);
                        f.mass = 1.0f;
                        f.invMass = 1.0f;
                        f.bounds = AABB::fromCenterHalf(center, Vec3(f.radius, f.radius, f.radius));
                        fragments_.push_back(f);
                        ++idx;
                    }
            fragmented_ = true;
            return fragments_.size();
        }

        case FracturePattern::Voronoi: {
            // Voronoi-style: random seed points, each becomes a shard center.
            // Uses a simple deterministic seed for reproducibility.
            std::uint32_t seed = id_ * 2654435761u;
            auto rand = [&seed]() {
                seed = seed * 1664525u + 1013904223u;
                return (static_cast<float>(seed >> 8) / 16777216.0f);
            };
            Vec3 half = bounds_.halfExtents();
            int limit = std::min(maxFrag, 64);
            for (int i = 0; i < limit; ++i) {
                Vec3 center = bounds_.center() + Vec3(
                    (rand() * 2.0f - 1.0f) * half.x,
                    (rand() * 2.0f - 1.0f) * half.y,
                    (rand() * 2.0f - 1.0f) * half.z);
                Fragment f;
                f.position = center;
                float sz = std::min(opts.maxShardSize,
                                    std::max(opts.minShardSize, half.length() * 0.3f));
                f.radius = sz;
                f.mass = 1.0f;
                f.invMass = 1.0f;
                f.bounds = AABB::fromCenterHalf(center, Vec3(f.radius, f.radius, f.radius));
                fragments_.push_back(f);
            }
            fragmented_ = true;
            return fragments_.size();
        }

        case FracturePattern::Random: {
            // Random planar: split along random planes.
            std::uint32_t seed = id_ * 40503u + 12345u;
            auto rand = [&seed]() {
                seed = seed * 1664525u + 1013904223u;
                return (static_cast<float>(seed >> 8) / 16777216.0f);
            };
            Vec3 half = bounds_.halfExtents();
            int limit = std::min(maxFrag, 32);
            for (int i = 0; i < limit; ++i) {
                Vec3 center = bounds_.center() + Vec3(
                    (rand() * 2.0f - 1.0f) * half.x,
                    (rand() * 2.0f - 1.0f) * half.y,
                    (rand() * 2.0f - 1.0f) * half.z);
                Fragment f;
                f.position = center;
                float sz = std::min(opts.maxShardSize, half.length() * 0.4f);
                f.radius = sz;
                f.mass = 1.0f;
                f.invMass = 1.0f;
                f.bounds = AABB::fromCenterHalf(center, Vec3(f.radius, f.radius, f.radius));
                fragments_.push_back(f);
            }
            fragmented_ = true;
            return fragments_.size();
        }

        case FracturePattern::Convex: {
            // Convex decomposition: split into convex shards (approximated
            // by splitting along each axis sequentially).
            int limit = std::min(maxFrag, 8);
            int splits = std::max(1, static_cast<int>(std::sqrt(static_cast<float>(limit))));
            float stepX = (bounds_.max.x - bounds_.min.x) / splits;
            float stepY = (bounds_.max.y - bounds_.min.y) / splits;
            float stepZ = (bounds_.max.z - bounds_.min.z) / splits;
            int idx = 0;
            for (int x = 0; x < splits && idx < limit; ++x)
                for (int y = 0; y < splits && idx < limit; ++y)
                    for (int z = 0; z < splits && idx < limit; ++z) {
                        Vec3 c = bounds_.min + Vec3(
                            (x + 0.5f) * stepX,
                            (y + 0.5f) * stepY,
                            (z + 0.5f) * stepZ);
                        Fragment f;
                        f.position = c;
                        float r = std::min({stepX, stepY, stepZ}) * 0.5f;
                        f.radius = std::max(opts.minShardSize, r);
                        f.mass = 1.0f;
                        f.invMass = 1.0f;
                        f.bounds = AABB::fromCenterHalf(c, Vec3(f.radius, f.radius, f.radius));
                        fragments_.push_back(f);
                        ++idx;
                    }
            fragmented_ = true;
            return fragments_.size();
        }
    }
    return 0;
}

inline void FracturedMesh::integrateFragments(const Vec3& gravity, float dt) {
    for (auto& f : fragments_) {
        f.applyForce(gravity * f.mass);
        f.integrate(dt);
    }
}

inline AABB FracturedMesh::fragmentBounds() const {
    if (fragments_.empty()) return bounds_;
    Vec3 mn = fragments_[0].bounds.min;
    Vec3 mx = fragments_[0].bounds.max;
    for (std::size_t i = 1; i < fragments_.size(); ++i) {
        mn = Vec3(std::min(mn.x, fragments_[i].bounds.min.x),
                  std::min(mn.y, fragments_[i].bounds.min.y),
                  std::min(mn.z, fragments_[i].bounds.min.z));
        mx = Vec3(std::max(mx.x, fragments_[i].bounds.max.x),
                  std::max(mx.y, fragments_[i].bounds.max.y),
                  std::max(mx.z, fragments_[i].bounds.max.z));
    }
    return AABB(mn, mx);
}

// ============================================================================
// Chaos Cloth
// ============================================================================
// A cloth simulation asset with tearing support. Builds on PBD concepts
// from SoftBody.h but adds tear-on-stress and per-cloth configuration.
struct ClothParticle {
    Vec3 position{0, 0, 0};
    Vec3 prevPosition{0, 0, 0};
    Vec3 velocity{0, 0, 0};
    Vec3 force{0, 0, 0};
    bool pinned = false;
    float mass = 1.0f;
    float invMass = 1.0f;
    float stress = 0.0f;   // Current constraint stress (for tearing)
};

struct ClothConstraint {
    int a = 0;
    int b = 0;
    float restLength = 0.0f;
    float stiffness = 1.0f;
    bool torn = false;     // Teared — no longer enforced
};

struct ChaosCloth {
    std::string name;
    std::vector<ClothParticle> particles;
    std::vector<ClothConstraint> constraints;

    // Cloth parameters.
    float stiffness    = 0.9f;    // Global stiffness multiplier
    float damping      = 0.1f;    // Velocity damping
    float tearThreshold = 2.5f;   // Stress level that tears a constraint
    bool  enableTearing = false;
    float gravityScale = 1.0f;

    ChaosCloth() = default;
    explicit ChaosCloth(const std::string& n) : name(n) {}

    std::size_t particleCount() const { return particles.size(); }
    std::size_t constraintCount() const { return constraints.size(); }

    // Count active (non-torn) constraints.
    std::size_t activeConstraints() const {
        std::size_t n = 0;
        for (const auto& c : constraints) if (!c.torn) ++n;
        return n;
    }

    // Build a grid cloth of size (width x height) particles.
    static ChaosCloth createGrid(const std::string& name,
                                 int width, int height,
                                 float cellSize = 1.0f,
                                 float startY = 0.0f) {
        ChaosCloth cloth(name);
        int idx = 0;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                ClothParticle p;
                p.position = Vec3(x * cellSize, startY, y * cellSize);
                p.prevPosition = p.position;
                p.mass = 1.0f;
                p.invMass = 1.0f;
                cloth.particles.push_back(p);
                ++idx;
            }
        // Distance constraints (structural: horizontal + vertical).
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int i = y * width + x;
                if (x + 1 < width) {
                    ClothConstraint c;
                    c.a = i;
                    c.b = i + 1;
                    c.restLength = cellSize;
                    cloth.constraints.push_back(c);
                }
                if (y + 1 < height) {
                    ClothConstraint c;
                    c.a = i;
                    c.b = i + width;
                    c.restLength = cellSize;
                    cloth.constraints.push_back(c);
                }
            }
        }
        // Pin the top row.
        for (int x = 0; x < width; ++x) {
            cloth.particles[x].pinned = true;
            cloth.particles[x].invMass = 0.0f;
        }
        return cloth;
    }

    // Step the cloth one frame using PBD with optional tearing.
    // dt: timestep. Returns the number of constraints torn this step.
    std::size_t step(float dt, const Vec3& gravity) {
        std::size_t tornCount = 0;
        Vec3 g = gravity * gravityScale;

        // 1. Predict: apply forces and predict new positions.
        for (auto& p : particles) {
            if (p.pinned) { p.velocity = Vec3(0, 0, 0); p.force = Vec3(0, 0, 0); continue; }
            p.force += g * p.mass;
            p.velocity += p.force * p.invMass * dt;
            p.velocity *= (1.0f - damping); // damping
            p.prevPosition = p.position;
            p.position += p.velocity * dt;
            p.force = Vec3(0, 0, 0);
            p.stress = 0.0f;
        }

        // 2. Solve constraints (PBD).
        int iterations = 4;
        for (int it = 0; it < iterations; ++it) {
            for (auto& c : constraints) {
                if (c.torn) continue;
                auto& pa = particles[c.a];
                auto& pb = particles[c.b];
                Vec3 delta = pb.position - pa.position;
                float dist = delta.length();
                if (dist < 1e-6f) continue;
                float error = (dist - c.restLength) / dist;
                float stiff = c.stiffness * stiffness;

                // Track stress for tearing.
                float stress = std::fabs(dist - c.restLength) / c.restLength;
                pa.stress = std::max(pa.stress, stress);
                pb.stress = std::max(pb.stress, stress);

                if (enableTearing && stress > tearThreshold) {
                    c.torn = true;
                    ++tornCount;
                    continue;
                }

                Vec3 correction = delta * (error * stiff * 0.5f);
                if (pa.invMass > 0.0f) pa.position += correction * pa.invMass;
                if (pb.invMass > 0.0f) pb.position -= correction * pb.invMass;
            }
        }

        // 3. Update velocities from position change.
        for (auto& p : particles) {
            if (p.pinned) continue;
            p.velocity = (p.position - p.prevPosition) / dt;
        }

        return tornCount;
    }
};

// ============================================================================
// Chaos Destruction Volume
// ============================================================================
// A region that applies damage to overlapping destructible meshes.
struct ChaosDestructionVolume {
    std::string name;
    AABB bounds;
    float damagePerSecond = 50.0f;   // Damage applied per second to overlaps
    float maxDamage       = 100.0f;  // Max damage this volume can deliver
    float currentDamage   = 0.0f;
    bool  active           = true;

    ChaosDestructionVolume() = default;
    ChaosDestructionVolume(const std::string& n, const AABB& b)
        : name(n), bounds(b) {}

    // Check if a point/AABB overlaps this volume.
    bool overlaps(const AABB& other) const {
        return bounds.min.x <= other.max.x && bounds.max.x >= other.min.x &&
               bounds.min.y <= other.max.y && bounds.max.y >= other.min.y &&
               bounds.min.z <= other.max.z && bounds.max.z >= other.min.z;
    }

    // Apply damage to a mesh if it overlaps. Returns damage applied.
    float applyToMesh(FracturedMesh& mesh, float dt) {
        if (!active || currentDamage >= maxDamage) return 0.0f;
        if (!mesh.isActive()) return 0.0f;
        AABB fb = mesh.bounds();
        if (!overlaps(fb)) return 0.0f;
        float dmg = damagePerSecond * dt;
        currentDamage += dmg;
        bool destroyed = mesh.applyDamage(dmg);
        if (destroyed && mesh.fractureOptions().pattern != FracturePattern::None) {
            mesh.fracture();
        }
        return dmg;
    }

    void reset() {
        currentDamage = 0.0f;
        active = true;
    }
};

// ============================================================================
// Destruction Event
// ============================================================================
struct DestructionEvent {
    std::uint32_t meshId     = 0;
    std::string   meshName;
    Vec3          position;
    float         damage;
    bool          destroyed;
};

// ============================================================================
// Chaos Simulation Manager
// ============================================================================
// Manages all chaos assets: fractured meshes, cloth, destruction volumes.
// Updates everything each frame and emits destruction events.
class ChaosSimulationManager {
public:
    // Callback for destruction events.
    using DestructionCallback = std::function<void(const DestructionEvent&)>;

    // ---- Mesh management --------------------------------------------------
    std::uint32_t addMesh(FracturedMesh mesh) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = mesh.id();
        meshes_.emplace(id, std::move(mesh));
        return id;
    }

    FracturedMesh* getMesh(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = meshes_.find(id);
        return it != meshes_.end() ? &it->second : nullptr;
    }

    const FracturedMesh* getMesh(std::uint32_t id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = meshes_.find(id);
        return it != meshes_.end() ? &it->second : nullptr;
    }

    bool removeMesh(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return meshes_.erase(id) > 0;
    }

    std::size_t meshCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return meshes_.size();
    }

    std::vector<std::uint32_t> meshIds() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::uint32_t> ids;
        ids.reserve(meshes_.size());
        for (const auto& [id, _] : meshes_) ids.push_back(id);
        return ids;
    }

    // ---- Cloth management ------------------------------------------------
    std::uint32_t addCloth(ChaosCloth cloth) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = nextClothId_++;
        cloth_.emplace(id, std::move(cloth));
        return id;
    }

    ChaosCloth* getCloth(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = cloth_.find(id);
        return it != cloth_.end() ? &it->second : nullptr;
    }

    bool removeCloth(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return cloth_.erase(id) > 0;
    }

    std::size_t clothCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return cloth_.size();
    }

    // ---- Volume management ----------------------------------------------
    std::uint32_t addVolume(ChaosDestructionVolume vol) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = nextVolumeId_++;
        volumes_.emplace(id, std::move(vol));
        return id;
    }

    ChaosDestructionVolume* getVolume(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = volumes_.find(id);
        return it != volumes_.end() ? &it->second : nullptr;
    }

    bool removeVolume(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return volumes_.erase(id) > 0;
    }

    std::size_t volumeCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return volumes_.size();
    }

    // ---- Callback --------------------------------------------------------
    void setDestructionCallback(DestructionCallback cb) {
        std::lock_guard<std::mutex> lock(mutex_);
        callback_ = std::move(cb);
    }

    // ---- Update ----------------------------------------------------------
    // Step the entire chaos simulation forward by dt.
    // Applies volumes to meshes, steps cloth, integrates fragments,
    // and fires destruction events. Returns the number of meshes destroyed
    // this frame.
    std::size_t update(float dt, const Vec3& gravity = Vec3(0, -9.81f, 0)) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t destroyedCount = 0;

        // Apply destruction volumes to meshes.
        for (auto& [vid, vol] : volumes_) {
            if (!vol.active) continue;
            for (auto& [mid, mesh] : meshes_) {
                float dmg = vol.applyToMesh(mesh, dt);
                if (dmg > 0.0f) {
                    if (mesh.isDestroyed()) {
                        ++destroyedCount;
                        if (callback_) {
                            DestructionEvent ev;
                            ev.meshId = mid;
                            ev.meshName = mesh.name();
                            ev.position = mesh.bounds().center();
                            ev.damage = mesh.damage().damageAccum;
                            ev.destroyed = true;
                            callback_(ev);
                        }
                    }
                }
            }
        }

        // Step cloth systems.
        for (auto& [cid, cloth] : cloth_) {
            cloth.step(dt, gravity);
        }

        // Integrate fragments of fractured meshes.
        for (auto& [mid, mesh] : meshes_) {
            if (mesh.hasFragments()) {
                mesh.integrateFragments(gravity, dt);
            }
        }

        // Reset accumulated frame damage.
        for (auto& [mid, mesh] : meshes_) {
            mesh.damage().damageAccum = 0.0f;
        }

        return destroyedCount;
    }

    // ---- Stats -----------------------------------------------------------
    std::string stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::ostringstream os;
        os << "=== Chaos Simulation Stats ===\n";
        os << "Meshes:       " << meshes_.size() << "\n";
        os << "Cloth:        " << cloth_.size() << "\n";
        os << "Volumes:      " << volumes_.size() << "\n";
        std::size_t totalFrags = 0;
        for (const auto& [id, mesh] : meshes_)
            totalFrags += mesh.fragmentCount();
        os << "Fragments:    " << totalFrags << "\n";
        std::size_t activeMeshes = 0;
        for (const auto& [id, mesh] : meshes_)
            if (mesh.isActive()) ++activeMeshes;
        os << "Active meshes: " << activeMeshes << "\n";
        os << "============================\n";
        return os.str();
    }

    // Reset all chaos assets.
    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        meshes_.clear();
        cloth_.clear();
        volumes_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::uint32_t, FracturedMesh> meshes_;
    std::unordered_map<std::uint32_t, ChaosCloth> cloth_;
    std::unordered_map<std::uint32_t, ChaosDestructionVolume> volumes_;
    DestructionCallback callback_;
    std::uint32_t nextClothId_ = 1;
    std::uint32_t nextVolumeId_ = 1;
};

} // namespace fm
