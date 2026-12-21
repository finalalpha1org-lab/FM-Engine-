// ============================================================================
// FM Engine — Particle System (Step 18u)
// ----------------------------------------------------------------------------
// A CPU-simulated particle system for effects (smoke, sparks, rain,
// magic). Each emitter spawns particles with an initial velocity
// distribution; particles live for a lifetime, move under gravity and
// drag, fade and shrink, and are culled when dead. Surviving particles
// are drawn as instanced quads (billboards) through the RHI.
//
//   * ParticleEmitter: spawn shape (point/cone/box), velocity,
//     gravity, drag, lifetime + jitter, color, size.
//   * ParticleSystem: pools particles, advances the simulation, and
//     renders via an RHI command list (instanced quads).
//   * Particle: position, velocity, life, color, size — updated per
//     step, packed into a GPU instance buffer for rendering.
//
// The simulation runs on the CPU (deterministic and testable headless
// with the Null backend); the draw issues instanced draws so a real
// GPU backend renders them in one call.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"

#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <vector>

namespace fm {

// One simulated particle.
struct Particle {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    float life{0.0f};         // remaining lifetime (seconds)
    float maxLife{1.0f};      // initial lifetime
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float size{1.0f};         // current size (half-extent)
    float maxSize{1.0f};      // initial size
    bool alive{false};
};

// Emitter configuration: how particles are spawned and how they move.
struct ParticleEmitterConfig {
    // Spawn origin (point emitter) — or box center if boxSpawn.
    Vec3 position{0.0f, 0.0f, 0.0f};

    // Spawn shape.
    enum class Spawn { Point, Cone, Box };
    Spawn spawn = Spawn::Point;

    // Box spawn extent (half-size) when spawn == Box.
    Vec3 boxHalf{1.0f, 1.0f, 1.0f};

    // Cone direction (unit) and half-angle (radians) when spawn == Cone.
    Vec3 coneDirection{0.0f, 1.0f, 0.0f};
    float coneHalfAngle = 0.3f;

    // Initial velocity: base plus random spread.
    Vec3 baseVelocity{0.0f, 2.0f, 0.0f};
    Vec3 velocitySpread{0.0f, 0.5f, 0.0f};

    // Motion: gravity and linear drag (0 = no drag, 1 = full stop).
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    float drag = 0.0f;

    // Lifetime (seconds) with random jitter (fraction of lifetime).
    float lifetime = 1.0f;
    float lifetimeJitter = 0.2f;

    // Color (base) and per-particle color jitter.
    Vec4 color{1.0f, 0.8f, 0.3f, 1.0f};
    Vec4 colorJitter{0.0f, 0.0f, 0.0f, 0.0f};

    // Size with shrink over lifetime.
    float size = 1.0f;
    float sizeShrink = 0.0f;  // fraction of size lost over lifetime

    // Emission rate (particles per second).
    float emissionRate = 20.0f;
};

// Emits and simulates a pool of particles.
class ParticleSystem {
public:
    ParticleEmitterConfig config;

    // Maximum simultaneous particles in the pool.
    explicit ParticleSystem(int maxParticles = 1024)
        : config(), maxParticles_(maxParticles > 0 ? maxParticles : 1) {
        particles_.reserve(maxParticles_);
    }

    int maxParticles() const { return maxParticles_; }
    int aliveCount() const { return aliveCount_; }
    const std::vector<Particle>& particles() const { return particles_; }

    // Spawns one particle from the current emitter config. Returns a
    // pointer to the spawned particle, or nullptr if the pool is full.
    Particle* spawn() {
        if (static_cast<int>(particles_.size()) >= maxParticles_)
            return nullptr;
        Particle p;
        implSpawn(p);
        particles_.push_back(p);
        ++aliveCount_;
        return &particles_.back();
    }

    // Spawns `count` particles (capped by the pool and emission rate
    // considerations handled by the caller).
    int spawnBurst(int count) {
        int spawned = 0;
        for (int i = 0; i < count; ++i) {
            if (spawn())
                ++spawned;
        }
        return spawned;
    }

    // Advances the simulation by `dt` seconds. Updates positions,
    // velocities, life, and color; culls dead particles.
    void update(float dt) {
        if (dt <= 0.0f)
            return;
        for (Particle& p : particles_) {
            if (!p.alive)
                continue;
            // Gravity.
            p.velocity += config.gravity * dt;
            // Drag: velocity *= (1 - drag*dt), clamped.
            float dragFactor = 1.0f - config.drag * dt;
            if (dragFactor < 0.0f)
                dragFactor = 0.0f;
            p.velocity *= dragFactor;
            // Integrate position.
            p.position += p.velocity * dt;
            // Lifetime.
            p.life -= dt;
            if (p.life <= 0.0f) {
                p.alive = false;
                --aliveCount_;
                continue;
            }
            // Size shrink.
            float t = 1.0f - p.life / p.maxLife;
            p.size = p.maxSize * (1.0f - config.sizeShrink * t);
        }
        // Compact dead particles (keep pool bounded).
        compact();
    }

    // Packs the alive particles into a GPU instance buffer for an
    // instanced quad draw. Each instance is: pos(3) + color(4) +
    // size(1) = 8 floats = 32 bytes. Returns the instance count.
    std::uint32_t packInstances(RHIDevice& device,
                                RHIBuffer** outBuffer) {
        std::uint32_t count = 0;
        for (const Particle& p : particles_) {
            if (p.alive)
                ++count;
        }
        if (count == 0) {
            *outBuffer = nullptr;
            return 0;
        }

        auto buf = device.createBuffer(count * sizeof(float) * 8);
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
        for (const Particle& p : particles_) {
            if (!p.alive)
                continue;
            data[idx++] = p.position.x;
            data[idx++] = p.position.y;
            data[idx++] = p.position.z;
            data[idx++] = p.color.x;
            data[idx++] = p.color.y;
            data[idx++] = p.color.z;
            data[idx++] = p.color.w;
            data[idx++] = p.size;
        }
        buf->unmap();
        *outBuffer = buf.release();
        return count;
    }

    // Renders the particles as instanced billboard quads. The caller
    // supplies a mesh pipeline that understands the instance layout
    // (pos + color + size per instance). Returns the instance count
    // drawn (0 if nothing to draw).
    std::uint32_t render(RHIDevice& device, RHICommandList& cmd,
                         RHIPipeline* pipeline, int quadVertexCount) {
        RHIBuffer* instances = nullptr;
        std::uint32_t count = packInstances(device, &instances);
        if (count == 0 || !instances)
            return 0;

        cmd.setPipeline(pipeline);
        cmd.setVertexBuffer(instances);
        // Draw `quadVertexCount` vertices per instance, `count`
        // instances.
        cmd.draw(quadVertexCount, count);
        // The instance buffer is owned by the system; the caller keeps
        // it for the frame. (Real backends would manage lifetime.)
        // For headless use, we release it here to avoid leaks.
        delete instances;
        return count;
    }

    // Clears all particles.
    void clear() {
        particles_.clear();
        aliveCount_ = 0;
    }

private:
    int maxParticles_;
    int aliveCount_ = 0;
    std::vector<Particle> particles_;

    // Applies the emitter config to produce a new particle's initial
    // state (randomized spawn position, velocity, life, color).
    void implSpawn(Particle& p) {
        using C = ParticleEmitterConfig;
        // Random helpers: uniform in [-1,1].
        auto rand1 = []() {
            return static_cast<float>(rand()) /
                   (static_cast<float>(RAND_MAX) * 2.0f) - 1.0f;
        };

        // Spawn position.
        switch (config.spawn) {
            case C::Spawn::Box:
                p.position = Vec3(config.position.x + rand1() * config.boxHalf.x,
                                  config.position.y + rand1() * config.boxHalf.y,
                                  config.position.z + rand1() * config.boxHalf.z);
                break;
            case C::Spawn::Cone: {
                // Random direction within the cone half-angle.
                Vec3 dir = config.coneDirection;
                float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
                if (len > 1e-6f)
                    dir = Vec3(dir.x / len, dir.y / len, dir.z / len);
                float angle = config.coneHalfAngle * rand1();
                float cosA = std::cos(angle);
                float sinA = std::sin(angle);
                // Perpendicular basis.
                Vec3 up = (std::abs(dir.y) < 0.999f) ? Vec3(0.0f, 1.0f, 0.0f)
                                                     : Vec3(0.0f, 0.0f, 1.0f);
                Vec3 xAxis = Vec3(up.y * dir.z - up.z * dir.y,
                                  up.z * dir.x - up.x * dir.z,
                                  up.x * dir.y - up.y * dir.x);
                float xl = std::sqrt(xAxis.x * xAxis.x + xAxis.y * xAxis.y + xAxis.z * xAxis.z);
                if (xl > 1e-6f)
                    xAxis = Vec3(xAxis.x / xl, xAxis.y / xl, xAxis.z / xl);
                Vec3 yAxis = Vec3(dir.y * xAxis.z - dir.z * xAxis.y,
                                  dir.z * xAxis.x - dir.x * xAxis.z,
                                  dir.x * xAxis.y - dir.y * xAxis.x);
                p.position = config.position +
                             (dir * cosA + xAxis * sinA * rand1() +
                              yAxis * sinA * rand1());
                break;
            }
            case C::Spawn::Point:
            default:
                p.position = config.position;
                break;
        }

        // Velocity.
        p.velocity = Vec3(config.baseVelocity.x + rand1() * config.velocitySpread.x,
                          config.baseVelocity.y + rand1() * config.velocitySpread.y,
                          config.baseVelocity.z + rand1() * config.velocitySpread.z);

        // Lifetime with jitter.
        float jitter = rand1() * config.lifetimeJitter;
        p.maxLife = config.lifetime * (1.0f + jitter);
        if (p.maxLife < 1e-4f)
            p.maxLife = 1e-4f;
        p.life = p.maxLife;

        // Color with jitter.
        p.color = Vec4(config.color.x + rand1() * config.colorJitter.x,
                       config.color.y + rand1() * config.colorJitter.y,
                       config.color.z + rand1() * config.colorJitter.z,
                       config.color.w + rand1() * config.colorJitter.w);

        // Size.
        p.maxSize = config.size;
        p.size = config.size;

        p.alive = true;
    }

    // Removes dead particles, preserving order.
    void compact() {
        std::size_t w = 0;
        for (std::size_t r = 0; r < particles_.size(); ++r) {
            if (particles_[r].alive) {
                if (w != r)
                    particles_[w] = particles_[r];
                ++w;
            }
        }
        particles_.resize(w);
    }
};

} // namespace fm
