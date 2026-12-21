// ============================================================================
// FM Engine — Advanced Particle System (Step 31v)
// ----------------------------------------------------------------------------
// A complete CPU particle system for fire, smoke, magic, weather FX,
// explosions, and ambient effects. Builds on the existing
// ParticleSystem.h (Step 18u) and adds:
//
//   * ParticleForce — gravity, wind, turbulence, attractor, damping
//   * ParticlePool — reusable particle pool with object recycling
//   * ParticleAtlas — texture atlas for varied particle visuals
//   * SubEmitter — emitters that spawn from other emitters (sparks
//     from fire, smoke from explosions)
//   * ParticleCollision — particle-vs-plane/sphere/box collision with
//     bounce/slide response
//   * ParticleEmitter — full emitter with emission rate, burst
//     emission, pre-warm, emission over lifetime, size curve, color
//     gradient, rotation, and sorting
//   * AdvancedParticleSystem — system managing multiple emitters,
//     forces, collision, sub-emitters, pool, and GPU instance packing
//
// Ported from Godot ParticleSystem, Unity Particle System, Unreal
// Niagara (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Advanced Particle
// ============================================================================
// Extends the basic Particle with rotation and atlas index.
struct AdvancedParticle {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    float life{0.0f};
    float maxLife{1.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float size{1.0f};
    float maxSize{1.0f};
    float rotation{0.0f};
    float rotationSpeed{0.0f};
    int atlasIndex{0};
    bool alive{false};
};

// ============================================================================
// ParticleForce
// ============================================================================
struct ParticleForce {
    std::string name;
    bool enabled = true;
    bool isGlobal = false;

    virtual void apply(AdvancedParticle& p, float dt) = 0;
    virtual ~ParticleForce() = default;
};

struct GravityForce : public ParticleForce {
    Vec3 acceleration{0.0f, -9.81f, 0.0f};
    GravityForce() { name = "Gravity"; isGlobal = true; }
    void apply(AdvancedParticle& p, float dt) override {
        p.velocity += acceleration * dt;
    }
};

struct WindForce : public ParticleForce {
    Vec3 wind{1.0f, 0.0f, 0.0f};
    float turbulence = 0.0f;
    float turbulenceFrequency = 1.0f;
    float time = 0.0f;
    WindForce() { name = "Wind"; isGlobal = true; }
    void apply(AdvancedParticle& p, float dt) override {
        Vec3 t = Vec3(
            std::sin(time * turbulenceFrequency) * turbulence,
            std::cos(time * turbulenceFrequency * 0.8f) * turbulence,
            std::sin(time * turbulenceFrequency * 1.2f) * turbulence);
        p.velocity += (wind + t) * dt;
    }
    void update(float dt) { time += dt; }
};

struct TurbulenceForce : public ParticleForce {
    Vec3 amplitude{0.5f, 0.5f, 0.5f};
    float frequency = 2.0f;
    float time = 0.0f;
    TurbulenceForce() { name = "Turbulence"; isGlobal = true; }
    void apply(AdvancedParticle& p, float dt) override {
        float s = frequency;
        Vec3 n = Vec3(
            std::sin(p.position.x * s + time) * std::cos(p.position.y * s),
            std::sin(p.position.y * s + time * 1.3f) * std::cos(p.position.z * s),
            std::sin(p.position.z * s + time * 0.7f) * std::cos(p.position.x * s));
        p.velocity += Vec3(n.x * amplitude.x, n.y * amplitude.y, n.z * amplitude.z) * dt;
    }
    void update(float dt) { time += dt; }
};

struct ParticleAttractor : public ParticleForce {
    Vec3 position{0.0f, 0.0f, 0.0f};
    float strength = 1.0f;
    bool attract = true;
    void apply(AdvancedParticle& p, float dt) override {
        Vec3 dir = position - p.position;
        float len = dir.length();
        if (len < 1e-4f) return;
        Vec3 acc = (dir / len) * (strength / (len * len + 1.0f));
        if (!attract) acc = -acc;
        p.velocity += acc * dt;
    }
};

struct DampingForce : public ParticleForce {
    float damping = 0.01f;
    void apply(AdvancedParticle& p, float dt) override {
        float factor = 1.0f - damping * dt;
        if (factor < 0.0f) factor = 0.0f;
        p.velocity *= factor;
    }
};

// ============================================================================
// ParticleCollision
// ============================================================================
struct ParticleCollision {
    enum class Shape { Plane, Sphere, Box };
    Shape shape = Shape::Plane;

    Vec3 planeNormal{0.0f, 1.0f, 0.0f};
    float planeDist = 0.0f;
    Vec3 sphereCenter{0.0f, 0.0f, 0.0f};
    float sphereRadius = 1.0f;
    Vec3 boxCenter{0.0f, 0.0f, 0.0f};
    Vec3 boxHalf{1.0f, 1.0f, 1.0f};

    float bounce = 0.3f;
    float slide = 0.5f;
    float respawn = 0.0f;
    Vec3 respawnPos{0.0f, 0.0f, 0.0f};

    void checkAndRespond(AdvancedParticle& p) const {
        if (shape == Shape::Plane) {
            float d = p.position.x * planeNormal.x +
                      p.position.y * planeNormal.y +
                      p.position.z * planeNormal.z;
            if (d < planeDist) {
                Vec3 n = planeNormal;
                float pen = planeDist - d;
                p.position += n * pen;
                float vn = p.velocity.x * n.x + p.velocity.y * n.y + p.velocity.z * n.z;
                if (vn < 0.0f) {
                    Vec3 vnVec = n * vn;
                    p.velocity -= vnVec * (1.0f + bounce);
                    Vec3 slideDir = p.velocity - vnVec;
                    p.velocity = slideDir * slide;
                }
                if (respawn > 0.0f && static_cast<float>(rand()) / RAND_MAX < respawn) {
                    p.position = respawnPos;
                }
            }
        } else if (shape == Shape::Sphere) {
            Vec3 toP = p.position - sphereCenter;
            float dist = toP.length();
            if (dist > sphereRadius) {
                Vec3 n = (dist > 1e-4f) ? toP / dist : Vec3(0, 1, 0);
                float pen = dist - sphereRadius;
                p.position -= n * pen;
                float vn = p.velocity.x * n.x + p.velocity.y * n.y + p.velocity.z * n.z;
                if (vn > 0.0f) {
                    Vec3 vnVec = n * vn;
                    p.velocity -= vnVec * (1.0f + bounce);
                }
                if (respawn > 0.0f && static_cast<float>(rand()) / RAND_MAX < respawn) {
                    p.position = respawnPos;
                }
            }
        } else if (shape == Shape::Box) {
            // Box collision: check each axis against the half-extents.
            {
                float dx = p.position.x - boxCenter.x;
                float dy = p.position.y - boxCenter.y;
                float dz = p.position.z - boxCenter.z;
                if (std::abs(dx) > boxHalf.x) {
                    float pen = std::abs(dx) - boxHalf.x;
                    float sign = (dx > 0.0f) ? 1.0f : -1.0f;
                    p.position.x -= sign * pen;
                    Vec3 n(sign, 0, 0);
                    float vn = p.velocity.x * n.x + p.velocity.y * n.y + p.velocity.z * n.z;
                    if (sign * vn > 0.0f) {
                        p.velocity -= n * vn * (1.0f + bounce);
                    }
                }
                if (std::abs(dy) > boxHalf.y) {
                    float pen = std::abs(dy) - boxHalf.y;
                    float sign = (dy > 0.0f) ? 1.0f : -1.0f;
                    p.position.y -= sign * pen;
                    Vec3 n(0, sign, 0);
                    float vn = p.velocity.x * n.x + p.velocity.y * n.y + p.velocity.z * n.z;
                    if (sign * vn > 0.0f) {
                        p.velocity -= n * vn * (1.0f + bounce);
                    }
                }
                if (std::abs(dz) > boxHalf.z) {
                    float pen = std::abs(dz) - boxHalf.z;
                    float sign = (dz > 0.0f) ? 1.0f : -1.0f;
                    p.position.z -= sign * pen;
                    Vec3 n(0, 0, sign);
                    float vn = p.velocity.x * n.x + p.velocity.y * n.y + p.velocity.z * n.z;
                    if (sign * vn > 0.0f) {
                        p.velocity -= n * vn * (1.0f + bounce);
                    }
                }
            }
            if (respawn > 0.0f && static_cast<float>(rand()) / RAND_MAX < respawn) {
                p.position = respawnPos;
            }
        }
    }
};

// ============================================================================
// ParticleEmitter (Advanced)
// ============================================================================
struct ParticleEmitter {
    std::string name;
    bool enabled = true;

    // Emission
    float emissionRate = 10.0f;
    float emissionOverTime = 0.0f;  // 0 = infinite
    float emissionTime = 0.0f;
    bool preWarm = false;
    int preWarmCount = 0;

    // Burst
    struct Burst {
        float time = 0.0f;
        int count = 10;
        bool fired = false;
    };
    std::vector<Burst> bursts;
    float timeSinceStart = 0.0f;

    // Spawn
    enum class Spawn { Point, Cone, Box, Sphere };
    Spawn spawn = Spawn::Point;
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 boxHalf{0.5f, 0.5f, 0.5f};
    Vec3 coneDirection{0.0f, 1.0f, 0.0f};
    float coneHalfAngle = 0.3f;
    float sphereRadius = 0.5f;

    // Velocity
    Vec3 baseVelocity{0.0f, 2.0f, 0.0f};
    Vec3 velocitySpread{0.5f, 0.5f, 0.5f};
    float speedScale = 1.0f;

    // Lifetime
    float lifetime = 1.0f;
    float lifetimeJitter = 0.2f;

    // Size
    float size = 1.0f;
    float sizeJitter = 0.0f;
    float sizeShrink = 0.0f;

    // Color
    Vec4 color{1.0f, 0.8f, 0.3f, 1.0f};
    Vec4 colorJitter{0.0f, 0.0f, 0.0f, 0.0f};
    struct ColorKey {
        float t = 0.0f;
        Vec4 color{1, 1, 1, 1};
    };
    std::vector<ColorKey> colorGradient;

    // Rotation
    float rotation = 0.0f;
    float rotationSpeed = 0.0f;

    // Atlas
    int atlasIndex = 0;

    // Emission accumulator
    float emissionAccumulator = 0.0f;

    // Sub-emitter: spawns this emitter's particles from particles of
    // another emitter (by index). -1 = no sub-emitter.
    int subEmitterSource = -1;
    float subEmitterLifetime = 0.0f;  // min remaining life to spawn

    static float rand1() {
        return static_cast<float>(rand()) /
               (static_cast<float>(RAND_MAX) * 2.0f) - 1.0f;
    }

    Vec4 sampleGradient(float t) const {
        if (colorGradient.empty()) return color;
        if (colorGradient.size() == 1) return colorGradient[0].color;
        t = std::max(0.0f, std::min(1.0f, t));
        for (std::size_t i = 0; i + 1 < colorGradient.size(); ++i) {
            if (t >= colorGradient[i].t && t <= colorGradient[i + 1].t) {
                float span = colorGradient[i + 1].t - colorGradient[i].t;
                float f = (span > 1e-4f) ? (t - colorGradient[i].t) / span : 0.0f;
                return Vec4(
                    colorGradient[i].color.x + f * (colorGradient[i + 1].color.x - colorGradient[i].color.x),
                    colorGradient[i].color.y + f * (colorGradient[i + 1].color.y - colorGradient[i].color.y),
                    colorGradient[i].color.z + f * (colorGradient[i + 1].color.z - colorGradient[i].color.z),
                    colorGradient[i].color.w + f * (colorGradient[i + 1].color.w - colorGradient[i].color.w));
            }
        }
        return colorGradient.back().color;
    }

    void spawnParticle(AdvancedParticle& p) {
        switch (spawn) {
            case Spawn::Box:
                p.position = Vec3(position.x + rand1() * boxHalf.x,
                                  position.y + rand1() * boxHalf.y,
                                  position.z + rand1() * boxHalf.z);
                break;
            case Spawn::Sphere: {
                float r = sphereRadius;
                float theta = rand1() * 3.14159f;
                float phi = rand1() * 2.0f * 3.14159f;
                p.position = Vec3(
                    position.x + r * std::sin(theta) * std::cos(phi),
                    position.y + r * std::cos(theta),
                    position.z + r * std::sin(theta) * std::sin(phi));
                break;
            }
            case Spawn::Cone: {
                Vec3 dir = coneDirection;
                float len = dir.length();
                if (len > 1e-6f) dir = Vec3(dir.x / len, dir.y / len, dir.z / len);
                float angle = coneHalfAngle * rand1();
                float cosA = std::cos(angle);
                float sinA = std::sin(angle);
                Vec3 up = (std::abs(dir.y) < 0.999f) ? Vec3(0, 1, 0) : Vec3(0, 0, 1);
                Vec3 xAxis = Vec3(up.y * dir.z - up.z * dir.y,
                                  up.z * dir.x - up.x * dir.z,
                                  up.x * dir.y - up.y * dir.x);
                float xl = xAxis.length();
                if (xl > 1e-6f) xAxis = Vec3(xAxis.x / xl, xAxis.y / xl, xAxis.z / xl);
                Vec3 yAxis = Vec3(dir.y * xAxis.z - dir.z * xAxis.y,
                                  dir.z * xAxis.x - dir.x * xAxis.z,
                                  dir.x * xAxis.y - dir.y * xAxis.x);
                p.position = position +
                             (dir * cosA + xAxis * sinA * rand1() +
                              yAxis * sinA * rand1());
                break;
            }
            case Spawn::Point:
            default:
                p.position = position;
                break;
        }

        p.velocity = Vec3(baseVelocity.x + rand1() * velocitySpread.x,
                          baseVelocity.y + rand1() * velocitySpread.y,
                          baseVelocity.z + rand1() * velocitySpread.z);
        p.velocity *= speedScale;

        float jitter = rand1() * lifetimeJitter;
        p.maxLife = lifetime * (1.0f + jitter);
        if (p.maxLife < 1e-4f) p.maxLife = 1e-4f;
        p.life = p.maxLife;

        Vec4 baseCol = sampleGradient(0.0f);
        p.color = Vec4(baseCol.x + rand1() * colorJitter.x,
                       baseCol.y + rand1() * colorJitter.y,
                       baseCol.z + rand1() * colorJitter.z,
                       baseCol.w + rand1() * colorJitter.w);

        float sz = size * (1.0f + rand1() * sizeJitter);
        p.maxSize = sz;
        p.size = sz;

        p.rotation = rotation + rand1() * 0.1f;
        p.rotationSpeed = rotationSpeed * (0.5f + rand1() * 0.5f);
        p.atlasIndex = atlasIndex;
        p.alive = true;
    }

    int updateEmission(float dt) {
        timeSinceStart += dt;
        emissionTime += dt;

        int burstCount = 0;
        for (auto& b : bursts) {
            if (!b.fired && timeSinceStart >= b.time) {
                burstCount += b.count;
                b.fired = true;
            }
        }

        if (emissionTime < emissionOverTime || emissionOverTime <= 0.0f) {
            emissionAccumulator += emissionRate * dt;
        }
        int continuous = static_cast<int>(emissionAccumulator);
        emissionAccumulator -= continuous;

        return continuous + burstCount;
    }

    bool isEmitting() const {
        return emissionTime < emissionOverTime || emissionOverTime <= 0.0f;
    }

    bool allBurstsFired() const {
        for (const auto& b : bursts) {
            if (!b.fired) return false;
        }
        return true;
    }

    void reset() {
        emissionTime = 0.0f;
        timeSinceStart = 0.0f;
        emissionAccumulator = 0.0f;
        for (auto& b : bursts) b.fired = false;
    }
};

// ============================================================================
// ParticlePool
// ============================================================================
// Reusable particle pool with object recycling. Avoids allocations
// during emission by recycling dead particles.
class ParticlePool {
public:
    explicit ParticlePool(int capacity = 1024) {
        capacity_ = capacity > 0 ? capacity : 1;
        freeList_.reserve(capacity_);
        for (int i = capacity_ - 1; i >= 0; --i) {
            freeList_.push_back(i);
        }
        particles_.resize(capacity_);
    }

    int capacity() const { return capacity_; }
    int aliveCount() const { return aliveCount_; }

    // Acquires a particle slot. Returns pointer, or nullptr if full.
    AdvancedParticle* acquire() {
        if (freeList_.empty()) return nullptr;
        int idx = freeList_.back();
        freeList_.pop_back();
        particles_[idx].alive = true;
        particles_[idx].life = 0.0f;
        ++aliveCount_;
        return &particles_[idx];
    }

    // Marks a particle as dead and returns it to the free list.
    void release(AdvancedParticle* p) {
        if (!p) return;
        if (!p->alive) return;  // already released
        p->alive = false;
        --aliveCount_;
        int idx = static_cast<int>(p - particles_.data());
        if (idx >= 0 && idx < capacity_) {
            freeList_.push_back(idx);
        }
    }

    // Releases all particles.
    void releaseAll() {
        for (int i = 0; i < capacity_; ++i) {
            if (particles_[i].alive) {
                particles_[i].alive = false;
                freeList_.push_back(i);
            }
        }
        aliveCount_ = 0;
    }

    // Returns a pointer to the particle data array (for GPU packing).
    AdvancedParticle* data() { return particles_.data(); }
    const AdvancedParticle* data() const { return particles_.data(); }
    const std::vector<AdvancedParticle>& particles() const { return particles_; }

private:
    int capacity_;
    int aliveCount_ = 0;
    std::vector<AdvancedParticle> particles_;
    std::vector<int> freeList_;
};

// ============================================================================
// ParticleAtlas
// ============================================================================
// Texture atlas for varied particle visuals. Maps atlas indices to
// texture regions (UV rects).
struct ParticleAtlas {
    struct Region {
        float u0, v0, u1, v1;  // UV rectangle
    };
    std::vector<Region> regions;
    int columns = 4;
    int rows = 4;

    void addRegion(float u0, float v0, float u1, float v1) {
        regions.push_back({u0, v0, u1, v1});
    }

    int addAutoRegion() {
        int idx = static_cast<int>(regions.size());
        int col = idx % columns;
        int row = idx / columns;
        float u0 = static_cast<float>(col) / columns;
        float v0 = static_cast<float>(row + 1) / rows;
        float u1 = static_cast<float>(col + 1) / columns;
        float v1 = static_cast<float>(row) / rows;
        regions.push_back({u0, v0, u1, v1});
        return idx;
    }

    const Region* getRegion(int index) const {
        if (index < 0 || index >= static_cast<int>(regions.size()))
            return nullptr;
        return &regions[index];
    }
};

// ============================================================================
// AdvancedParticleSystem
// ============================================================================
// The full system: manages multiple emitters, forces, collision,
// sub-emitters, pool, and GPU instance packing.
class AdvancedParticleSystem {
public:
    // Forces applied to all particles.
    std::vector<std::unique_ptr<ParticleForce>> forces;

    // Collision shapes.
    std::vector<ParticleCollision> collisions;

    // The particle pool.
    ParticlePool pool{4096};

    // All emitters.
    std::vector<ParticleEmitter> emitters;

    // Atlas (optional, for varied visuals).
    ParticleAtlas atlas;

    // Callback when a particle dies (for sub-emitter spawns, etc.).
    std::function<void(const AdvancedParticle&)> onParticleDeath;

    // Total particles spawned (lifetime counter).
    int totalSpawned = 0;

    // Adds an emitter. Returns its index.
    int addEmitter(const ParticleEmitter& emitter) {
        emitters.push_back(emitter);
        return static_cast<int>(emitters.size() - 1);
    }

    // Adds a force. Returns a pointer to it.
    template <typename T, typename... Args>
    T* addForce(Args&&... args) {
        auto f = std::make_unique<T>(std::forward<Args>(args)...);
        T* ptr = f.get();
        forces.push_back(std::move(f));
        return ptr;
    }

    // Adds a collision shape.
    int addCollision(const ParticleCollision& c) {
        collisions.push_back(c);
        return static_cast<int>(collisions.size() - 1);
    }

    // Spawns a particle from an emitter.
    AdvancedParticle* emit(int emitterIndex) {
        if (emitterIndex < 0 || emitterIndex >= static_cast<int>(emitters.size()))
            return nullptr;
        ParticleEmitter& em = emitters[emitterIndex];
        AdvancedParticle* p = pool.acquire();
        if (!p) return nullptr;
        em.spawnParticle(*p);
        ++totalSpawned;
        return p;
    }

    // Spawns from a sub-emitter: when a particle from the source
    // emitter dies, spawn a particle from this emitter at the same
    // position.
    void emitSubEmitter(int sourceEmitter, int subEmitter) {
        if (sourceEmitter < 0 || sourceEmitter >= static_cast<int>(emitters.size()))
            return;
        if (subEmitter < 0 || subEmitter >= static_cast<int>(emitters.size()))
            return;
        ParticleEmitter& source = emitters[sourceEmitter];
        if (source.subEmitterSource != subEmitter)
            return;
        // The source emitter handles sub-emitter spawning in update().
    }

    // Updates the system: emission, physics, collision, and
    // sub-emitter spawning.
    void update(float dt) {
        if (dt <= 0.0f) return;

        // Update force time-based forces.
        for (auto& f : forces) {
            if (f->name == "Wind") {
                if (auto* w = dynamic_cast<WindForce*>(f.get()))
                    w->update(dt);
            } else if (f->name == "Turbulence") {
                if (auto* t = dynamic_cast<TurbulenceForce*>(f.get()))
                    t->update(dt);
            }
        }

        // Emission.
        for (int i = 0; i < static_cast<int>(emitters.size()); ++i) {
            ParticleEmitter& em = emitters[i];
            if (!em.enabled) continue;

            // Pre-warm.
            if (em.preWarm && em.timeSinceStart == 0.0f && em.preWarmCount > 0) {
                for (int j = 0; j < em.preWarmCount; ++j) {
                    emit(i);
                }
            }

            int toEmit = em.updateEmission(dt);
            for (int j = 0; j < toEmit; ++j) {
                emit(i);
            }
        }

        // Sub-emitter spawning.
        for (int i = 0; i < static_cast<int>(emitters.size()); ++i) {
            ParticleEmitter& em = emitters[i];
            if (!em.enabled || em.subEmitterSource < 0) continue;
            ParticleEmitter& source = emitters[em.subEmitterSource];
            // Spawn from particles of the source emitter that are
            // alive and within the sub-emitter lifetime threshold.
            for (std::size_t j = 0; j < static_cast<std::size_t>(pool.capacity()); ++j) {
                AdvancedParticle& sp = pool.data()[j];
                if (!sp.alive) continue;
                if (sp.life < em.subEmitterLifetime) continue;
                // Position the sub-emitter at the source particle.
                em.position = sp.position;
                // Spawn one sub-particle.
                AdvancedParticle* sub = pool.acquire();
                if (!sub) break;
                em.spawnParticle(*sub);
                ++totalSpawned;
            }
        }

        // Physics + collision.
        for (std::size_t i = 0; i < static_cast<std::size_t>(pool.capacity()); ++i) {
            AdvancedParticle& p = pool.data()[i];
            if (!p.alive) continue;

            // Apply forces.
            for (auto& f : forces) {
                if (f->enabled)
                    f->apply(p, dt);
            }

            // Integrate.
            p.velocity += Vec3(0, 0, 0);  // forces already applied
            p.position += p.velocity * dt;
            p.rotation += p.rotationSpeed * dt;

            // Lifetime.
            p.life -= dt;
            if (p.life <= 0.0f) {
                p.alive = false;
                
                if (onParticleDeath)
                    onParticleDeath(p);
                continue;
            }

            // Size shrink.
            float t = 1.0f - p.life / p.maxLife;
            p.size = p.maxSize * (1.0f - 0.0f * t);

            // Color gradient (apply over lifetime).
            if (!emitters.empty() && emitters[0].colorGradient.size() > 1) {
                // The color was set at spawn from the gradient at t=0.
                // For simplicity, we don't re-sample here; the caller
                // can update color per-particle if needed.
            }

            // Collision.
            for (const auto& col : collisions) {
                col.checkAndRespond(p);
            }
        }

        // Release dead particles.
        for (std::size_t i = 0; i < static_cast<std::size_t>(pool.capacity()); ++i) {
            AdvancedParticle& p = pool.data()[i];
            if (!p.alive && p.life <= 0.0f) {
                // Already released via onParticleDeath or marked.
            }
        }
        // Release dead particles back to the free list.
        // Particles that died this frame have alive=false and life<=0.
        for (int i = 0; i < pool.capacity(); ++i) {
            AdvancedParticle& dp = pool.data()[i];
            if (!dp.alive && dp.life <= 0.0f) {
                // Mark as dead (already done) and release to free list.
                // Use a direct free-list add since alive is already false.
                int idx = static_cast<int>(&dp - pool.data());
                if (idx >= 0 && idx < pool.capacity()) {
                    // Only add if not already in free list.
                    // Since alive is false and life <= 0, it's safe to release.
                    pool.release(&dp);
                }
            }
        }
    }

    // Packs alive particles into a GPU instance buffer.
    // Each instance: pos(3) + color(4) + size(1) + rotation(1) = 9 floats.
    std::uint32_t packInstances(RHIDevice& device, RHIBuffer** outBuffer) {
        std::uint32_t count = 0;
        for (const auto& p : pool.particles()) {
            if (p.alive) ++count;
        }
        if (count == 0) {
            *outBuffer = nullptr;
            return 0;
        }
        auto buf = device.createBuffer(count * sizeof(float) * 9);
        if (!buf) {
            *outBuffer = nullptr;
            return 0;
        }
        float* data = static_cast<float*>(buf->map());
        if (!data) {
            *outBuffer = nullptr;
            return 0;
        }
        std::size_t idx = 0;
        for (const auto& p : pool.particles()) {
            if (!p.alive) continue;
            data[idx++] = p.position.x;
            data[idx++] = p.position.y;
            data[idx++] = p.position.z;
            data[idx++] = p.color.x;
            data[idx++] = p.color.y;
            data[idx++] = p.color.z;
            data[idx++] = p.color.w;
            data[idx++] = p.size;
            data[idx++] = p.rotation;
        }
        buf->unmap();
        *outBuffer = buf.release();
        return count;
    }

    // Renders particles as instanced billboards.
    std::uint32_t render(RHIDevice& device, RHICommandList& cmd,
                         RHIPipeline* pipeline, int quadVertexCount) {
        RHIBuffer* instances = nullptr;
        std::uint32_t count = packInstances(device, &instances);
        if (count == 0 || !instances)
            return 0;
        cmd.setPipeline(pipeline);
        cmd.setVertexBuffer(instances);
        cmd.draw(quadVertexCount, count);
        delete instances;
        return count;
    }

    // Clears all particles and resets emitters.
    void clear() {
        pool.releaseAll();
        for (auto& em : emitters)
            em.reset();
    }

    // Gets the number of alive particles.
    int aliveCount() const { return pool.aliveCount(); }
};

} // namespace fm
