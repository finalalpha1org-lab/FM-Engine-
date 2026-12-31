// ============================================================================
// FM Engine — SPH fluid (engine/rendering/SPHFluid3D.h)
// ----------------------------------------------------------------------------
// Particle-based fluid using the double-density relaxation pressure model
// (density + near-density, Clavet et al. 2005) with predicted positions,
// a sorted spatial hash, Poly6 viscosity, and collision against an oriented
// box in its local space. Foam/spray/bubble secondary particles are spawned
// from trapped air and kinetic energy.
//
// The algorithm (kernel choice, step order, constants, foam classification)
// follows Sebastian Lague's "Fluid-Sim" 3D compute implementation
// (https://github.com/SebLague/Fluid-Sim @ 4717b72, MIT License,
//  Copyright (c) 2023 Sebastian Lague) — ported from HLSL compute kernels to
// portable single-threaded C++20 so the exact same code runs natively (PC
// editor, player) and in the WebAssembly editor. The original SPH framework
// is Müller, Charypar & Gross, "Particle-Based Fluid Simulation for
// Interactive Applications", SCA 2003.
//
// Original licence of the ported code:
//
//   MIT License
//
//   Copyright (c) 2023 Sebastian Lague
//
//   Permission is hereby granted, free of charge, to any person obtaining a
//   copy of this software and associated documentation files (the
//   "Software"), to deal in the Software without restriction, including
//   without limitation the rights to use, copy, modify, merge, publish,
//   distribute, sublicense, and/or sell copies of the Software, and to
//   permit persons to whom the Software is furnished to do so, subject to
//   the following conditions:
//
//   The above copyright notice and this permission notice shall be included
//   in all copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
//   OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
//   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
//   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
//   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
//   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
//   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
// Units: the density kernels are normalised (they integrate to 1 over the
// support sphere), so density = particles per unit volume. Spawning at
// `spawnDensity` particles / unit^3 with `targetDensity` slightly above it
// gives a fluid that settles without collapsing.
//
// Determinism: identical settings + identical step inputs produce bitwise
// identical state (no threads, no unordered containers, seeded PCG RNG).
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fm {
namespace sph {

constexpr float kPi = 3.14159265358979323846f;

struct Settings {
    int particleCount = 4096;
    float smoothingRadius = 0.2f;        // kernel support h
    float targetDensity = 630.0f;        // rest density (particles / unit^3)
    float pressureMultiplier = 288.0f;   // k
    float nearPressureMultiplier = 2.25f;// k_near (anti-clustering)
    float viscosityStrength = 0.001f;
    float gravity = -10.0f;              // along local-world -Y
    float collisionDamping = 0.95f;      // velocity kept on wall bounce
    int iterationsPerFrame = 3;
    float maxTimestepFPS = 60.0f;        // frame dt is clamped to 1 / this
    float timeScale = 1.0f;
    float spawnDensity = 600.0f;         // particles / unit^3 when spawning
    float spawnJitter = 0.2f;            // fraction of grid spacing
    // Spawn block, in box-local coordinates (box = [-0.5, 0.5]^3).
    Vec3 spawnCentre{-0.2f, 0.05f, 0.0f};
    std::uint32_t seed = 1;
    // Foam / spray / bubbles.
    bool foamEnabled = true;
    int maxFoamParticles = 8192;
    float trappedAirSpawnRate = 70.0f;
    float trappedAirMin = 5.0f, trappedAirMax = 25.0f;
    float kineticEnergyMin = 5.0f, kineticEnergyMax = 15.0f;
    float bubbleBuoyancy = 1.5f;
    int sprayMaxNeighbours = 5;
    int bubbleMinNeighbours = 15;
    float bubbleScale = 0.5f;
    float lifetimeMin = 5.0f, lifetimeMax = 15.0f;
};

struct FoamParticle {
    Vec3 position;
    Vec3 velocity;
    float lifetime = 0.0f;   // remaining seconds
    float scale = 1.0f;
    int kind = 0;            // 0 spray, 1 foam, 2 bubble
};

struct StepStats {
    float averageDensity = 0.0f;
    float maxSpeed = 0.0f;
    int foamCount = 0;
    int substeps = 0;
};

// Normalised kernels (h = radius, d = distance).
inline float spikyPow2(float d, float h) {
    if (d >= h) return 0.0f;
    const float v = h - d;
    return v * v * (15.0f / (2.0f * kPi * std::pow(h, 5.0f)));
}
inline float spikyPow3(float d, float h) {
    if (d >= h) return 0.0f;
    const float v = h - d;
    return v * v * v * (15.0f / (kPi * std::pow(h, 6.0f)));
}
inline float derivativeSpikyPow2(float d, float h) {
    if (d > h) return 0.0f;
    const float v = h - d;
    return -v * (15.0f / (kPi * std::pow(h, 5.0f)));
}
inline float derivativeSpikyPow3(float d, float h) {
    if (d > h) return 0.0f;
    const float v = h - d;
    return -v * v * (45.0f / (kPi * std::pow(h, 6.0f)));
}
inline float poly6(float d, float h) {
    if (d >= h) return 0.0f;
    const float v = h * h - d * d;
    return v * v * v * (315.0f / (64.0f * kPi * std::pow(h, 9.0f)));
}

// Kernel scale factors for a fixed radius (avoids pow() per neighbour).
struct KernelConstants {
    float h = 1.0f, h2 = 1.0f, spiky2 = 0.0f, spiky3 = 0.0f, dSpiky2 = 0.0f, dSpiky3 = 0.0f, poly6 = 0.0f;
    explicit KernelConstants(float radius = 1.0f) : h(radius), h2(radius * radius) {
        const double r = radius;
        spiky2 = float(15.0 / (2.0 * double(kPi) * std::pow(r, 5.0)));
        spiky3 = float(15.0 / (double(kPi) * std::pow(r, 6.0)));
        dSpiky2 = float(15.0 / (double(kPi) * std::pow(r, 5.0)));
        dSpiky3 = float(45.0 / (double(kPi) * std::pow(r, 6.0)));
        poly6 = float(315.0 / (64.0 * double(kPi) * std::pow(r, 9.0)));
    }
    float density(float d) const { const float v = h - d; return d < h ? v * v * spiky2 : 0.0f; }
    float nearDensity(float d) const { const float v = h - d; return d < h ? v * v * v * spiky3 : 0.0f; }
    float dDensity(float d) const { return d <= h ? -(h - d) * dSpiky2 : 0.0f; }
    float dNearDensity(float d) const { const float v = h - d; return d <= h ? -v * v * dSpiky3 : 0.0f; }
    float viscosity(float d) const { const float v = h2 - d * d; return d < h ? v * v * v * poly6 : 0.0f; }
};

// Spatial hash with counting sort (same primes as the reference).
struct SpatialHash {
    static std::uint32_t hashCell(int x, int y, int z) {
        return std::uint32_t(x) * 15823u + std::uint32_t(y) * 9737333u + std::uint32_t(z) * 440817757u;
    }
    static void cellOf(const Vec3& p, float h, int& x, int& y, int& z) {
        x = int(std::floor(p.x / h));
        y = int(std::floor(p.y / h));
        z = int(std::floor(p.z / h));
    }
};

class Simulation {
public:
    Simulation() = default;

    // (Re)spawns all particles. localToWorld maps the unit box [-0.5,0.5]^3
    // to the world volume (translation, rotation and size/scale).
    void reset(const Settings& s, const Mat4& localToWorld) {
        settings_ = sanitize(s);
        rng_ = settings_.seed * 747796405u + 2891336453u;
        localToWorld_ = localToWorld;
        worldToLocal_ = localToWorld.inverse();
        const int n = settings_.particleCount;
        pos_.assign(std::size_t(n), Vec3());
        vel_.assign(std::size_t(n), Vec3());
        pred_.assign(std::size_t(n), Vec3());
        density_.assign(std::size_t(n), 0.0f);
        nearDensity_.assign(std::size_t(n), 0.0f);
        neighbours_.assign(std::size_t(n), 0);
        foam_.clear();
        time_ = 0.0f;
        frame_ = 0;

        // World-space size of the box axes.
        const Vec3 ax = localToWorld.transformDirection(Vec3(1, 0, 0));
        const Vec3 ay = localToWorld.transformDirection(Vec3(0, 1, 0));
        const Vec3 az = localToWorld.transformDirection(Vec3(0, 0, 1));
        const Vec3 worldSize(ax.length(), ay.length(), az.length());
        // Cube-ish spawn block holding n particles at spawnDensity, clamped
        // to fit inside the box; spacing follows from the block volume.
        const float volume = float(n) / settings_.spawnDensity;
        float edge = std::cbrt(volume);
        Vec3 block(std::min(edge, worldSize.x * 0.9f), std::min(edge, worldSize.y * 0.9f), std::min(edge, worldSize.z * 0.9f));
        // If clamped on some axes, grow the free ones to keep the volume.
        for (int pass = 0; pass < 3; ++pass) {
            const float v = block.x * block.y * block.z;
            if (v >= volume * 0.999f) break;
            const float grow = std::cbrt(volume / std::max(1e-6f, v));
            block = Vec3(std::min(block.x * grow, worldSize.x * 0.9f), std::min(block.y * grow, worldSize.y * 0.9f),
                         std::min(block.z * grow, worldSize.z * 0.9f));
        }
        const float spacing = std::cbrt(block.x * block.y * block.z / float(n));
        const int nx = std::max(1, int(std::round(block.x / spacing)));
        const int ny = std::max(1, int(std::round(block.y / spacing)));
        const int nz = std::max(1, (n + nx * ny - 1) / (nx * ny));
        // Spawn centre in local coords, kept inside the box.
        Vec3 cLocal = settings_.spawnCentre;
        const Vec3 halfLocal(block.x / std::max(1e-6f, worldSize.x) * 0.5f, block.y / std::max(1e-6f, worldSize.y) * 0.5f,
                             block.z / std::max(1e-6f, worldSize.z) * 0.5f);
        cLocal.x = std::clamp(cLocal.x, -0.5f + halfLocal.x, 0.5f - halfLocal.x);
        cLocal.y = std::clamp(cLocal.y, -0.5f + halfLocal.y, 0.5f - halfLocal.y);
        cLocal.z = std::clamp(cLocal.z, -0.5f + halfLocal.z, 0.5f - halfLocal.z);
        int i = 0;
        for (int z = 0; z < nz && i < n; ++z)
            for (int y = 0; y < ny && i < n; ++y)
                for (int x = 0; x < nx && i < n; ++x, ++i) {
                    const float tx = nx > 1 ? float(x) / float(nx - 1) - 0.5f : 0.0f;
                    const float ty = ny > 1 ? float(y) / float(ny - 1) - 0.5f : 0.0f;
                    const float tz = nz > 1 ? float(z) / float(nz - 1) - 0.5f : 0.0f;
                    Vec3 local(cLocal.x + tx * halfLocal.x * 2.0f, cLocal.y + ty * halfLocal.y * 2.0f, cLocal.z + tz * halfLocal.z * 2.0f);
                    Vec3 jitter(randSigned(), randSigned(), randSigned());
                    Vec3 w = localToWorld.transformPoint(local) + jitter * (spacing * settings_.spawnJitter);
                    pos_[std::size_t(i)] = w;
                    pred_[std::size_t(i)] = w;
                }
        // Keep everything inside the box after jitter.
        for (int k = 0; k < n; ++k) resolveCollision(pos_[std::size_t(k)], vel_[std::size_t(k)]);
        spacing_ = spacing;
        initialised_ = true;
    }

    // Moves/resizes the container without respawning (particles keep their
    // world positions and are pushed back in on the next step).
    void setTransform(const Mat4& localToWorld) {
        localToWorld_ = localToWorld;
        worldToLocal_ = localToWorld.inverse();
    }

    // Live-tunable without respawning.
    void setTimeScale(float t) { settings_.timeScale = std::clamp(std::isfinite(t) ? t : 1.0f, 0.0f, 4.0f); }

    // Advances one rendered frame (iterationsPerFrame substeps).
    StepStats step(float frameDt) {
        StepStats st;
        if (!initialised_ || pos_.empty()) return st;
        if (!(frameDt > 0.0f) || !std::isfinite(frameDt)) return st;
        const float maxDt = 1.0f / settings_.maxTimestepFPS;
        const float dt = std::min(frameDt * settings_.timeScale, maxDt) / float(settings_.iterationsPerFrame);
        for (int it = 0; it < settings_.iterationsPerFrame; ++it) substep(dt);
        if (settings_.foamEnabled) updateFoam(std::min(frameDt * settings_.timeScale, maxDt));
        ++frame_;
        double dsum = 0.0;
        float maxV2 = 0.0f;
        for (std::size_t k = 0; k < pos_.size(); ++k) {
            dsum += density_[k];
            maxV2 = std::max(maxV2, vel_[k].lengthSq());
        }
        st.averageDensity = float(dsum / double(pos_.size()));
        st.maxSpeed = std::sqrt(maxV2);
        st.foamCount = int(foam_.size());
        st.substeps = settings_.iterationsPerFrame;
        last_ = st;
        return st;
    }

    const Settings& settings() const { return settings_; }
    const std::vector<Vec3>& positions() const { return pos_; }
    const std::vector<Vec3>& velocities() const { return vel_; }
    const std::vector<float>& densities() const { return density_; }
    const std::vector<float>& nearDensities() const { return nearDensity_; }
    const std::vector<FoamParticle>& foam() const { return foam_; }
    const StepStats& lastStats() const { return last_; }
    const Mat4& localToWorld() const { return localToWorld_; }
    std::size_t particleCount() const { return pos_.size(); }
    float spawnSpacing() const { return spacing_; }
    float time() const { return time_; }
    std::uint64_t frame() const { return frame_; }
    bool initialised() const { return initialised_; }

    // True when p (world) lies inside the container (with tolerance).
    bool insideBox(const Vec3& p, float eps = 1e-3f) const {
        const Vec3 l = worldToLocal_.transformPoint(p);
        return std::fabs(l.x) <= 0.5f + eps && std::fabs(l.y) <= 0.5f + eps && std::fabs(l.z) <= 0.5f + eps;
    }

    static Settings sanitize(Settings s) {
        s.particleCount = std::clamp(s.particleCount, 1, 262144);
        s.smoothingRadius = std::clamp(s.smoothingRadius, 0.01f, 10.0f);
        s.targetDensity = std::clamp(s.targetDensity, 1.0f, 1e6f);
        s.pressureMultiplier = std::clamp(s.pressureMultiplier, 0.0f, 1e5f);
        s.nearPressureMultiplier = std::clamp(s.nearPressureMultiplier, 0.0f, 1e4f);
        s.viscosityStrength = std::clamp(s.viscosityStrength, 0.0f, 10.0f);
        s.gravity = std::clamp(s.gravity, -100.0f, 100.0f);
        s.collisionDamping = std::clamp(s.collisionDamping, 0.0f, 1.0f);
        s.iterationsPerFrame = std::clamp(s.iterationsPerFrame, 1, 16);
        s.maxTimestepFPS = std::clamp(s.maxTimestepFPS, 10.0f, 1000.0f);
        s.timeScale = std::clamp(s.timeScale, 0.0f, 4.0f);
        s.spawnDensity = std::clamp(s.spawnDensity, 1.0f, 1e6f);
        s.spawnJitter = std::clamp(s.spawnJitter, 0.0f, 1.0f);
        s.maxFoamParticles = std::clamp(s.maxFoamParticles, 0, 262144);
        if (!(s.trappedAirMax > s.trappedAirMin)) s.trappedAirMax = s.trappedAirMin + 1.0f;
        if (!(s.kineticEnergyMax > s.kineticEnergyMin)) s.kineticEnergyMax = s.kineticEnergyMin + 1.0f;
        if (!(s.lifetimeMax >= s.lifetimeMin)) s.lifetimeMax = s.lifetimeMin;
        return s;
    }

private:
    // ---- one SPH substep (reference kernel order) ---------------------------
    void substep(float dt) {
        const std::size_t n = pos_.size();
        const float h = settings_.smoothingRadius;
        const Vec3 g(0.0f, settings_.gravity, 0.0f);
        const KernelConstants K(h);
        // ExternalForces: gravity + predicted positions (fixed 1/120 lookahead).
        constexpr float kPredictionFactor = 1.0f / 120.0f;
        for (std::size_t i = 0; i < n; ++i) {
            vel_[i] += g * dt;
            pred_[i] = pos_[i] + vel_[i] * kPredictionFactor;
        }
        // UpdateSpatialHash + Reorder: sort particles by cell key so neighbour
        // loops touch contiguous memory.
        buildHash(h);
        // Densities (+ neighbour list cache reused by pressure/viscosity;
        // predicted positions do not change within a substep).
        nbrStart_.resize(n + 1);
        nbrIdx_.clear();
        nbrDist_.clear();
        for (std::size_t i = 0; i < n; ++i) {
            nbrStart_[i] = std::uint32_t(nbrIdx_.size());
            float dens = 0.0f, nearDens = 0.0f;
            int count = 0;
            forNeighbours(pred_[i], h, [&](std::size_t j, float d) {
                dens += K.density(d);
                nearDens += K.nearDensity(d);
                ++count;
                if (j != i) {
                    nbrIdx_.push_back(std::uint32_t(j));
                    nbrDist_.push_back(d);
                }
            });
            density_[i] = dens;
            nearDensity_[i] = nearDens;
            neighbours_[i] = count - 1;  // excludes self
        }
        nbrStart_[n] = std::uint32_t(nbrIdx_.size());
        // PressureForce.
        const float k = settings_.pressureMultiplier, kn = settings_.nearPressureMultiplier, rho0 = settings_.targetDensity;
        scratch_.assign(n, Vec3());
        for (std::size_t i = 0; i < n; ++i) {
            const float di = density_[i], ndi = nearDensity_[i];
            const float pi = (di - rho0) * k, npi = ndi * kn;
            Vec3 force;
            const Vec3 p = pred_[i];
            for (std::uint32_t q = nbrStart_[i], qe = nbrStart_[i + 1]; q < qe; ++q) {
                const std::size_t j = nbrIdx_[q];
                const float d = nbrDist_[q];
                const Vec3 off = pred_[j] - p;
                const Vec3 dir = d > 0.0f ? off * (1.0f / d) : Vec3(0, 1, 0);
                const float dj = density_[j], ndj = nearDensity_[j];
                const float pj = (dj - rho0) * k, npj = ndj * kn;
                const float sp = (pi + pj) * 0.5f, snp = (npi + npj) * 0.5f;
                if (dj > 0.0f) force += dir * (K.dDensity(d) * sp / dj);
                if (ndj > 0.0f) force += dir * (K.dNearDensity(d) * snp / ndj);
            }
            Vec3 accel = di > 0.0f ? force * (1.0f / di) : Vec3();
            scratch_[i] = accel;
        }
        for (std::size_t i = 0; i < n; ++i) {
            vel_[i] += scratch_[i] * dt;
            // Isolated particles: mild air drag (reference behaviour).
            if (neighbours_[i] < 8) vel_[i] -= vel_[i] * (dt * 0.75f);
        }
        // Viscosity (Poly6-weighted velocity smoothing).
        if (settings_.viscosityStrength > 0.0f) {
            for (std::size_t i = 0; i < n; ++i) {
                Vec3 vf;
                const Vec3 vi = vel_[i];
                for (std::uint32_t q = nbrStart_[i], qe = nbrStart_[i + 1]; q < qe; ++q)
                    vf += (vel_[nbrIdx_[q]] - vi) * K.viscosity(nbrDist_[q]);
                scratch_[i] = vf;
            }
            for (std::size_t i = 0; i < n; ++i) vel_[i] += scratch_[i] * (settings_.viscosityStrength * dt);
        }
        // UpdatePositions + collisions.
        for (std::size_t i = 0; i < n; ++i) {
            pos_[i] += vel_[i] * dt;
            resolveCollision(pos_[i], vel_[i]);
            if (!std::isfinite(pos_[i].x) || !std::isfinite(pos_[i].y) || !std::isfinite(pos_[i].z) ||
                !std::isfinite(vel_[i].x) || !std::isfinite(vel_[i].y) || !std::isfinite(vel_[i].z)) {
                // Never let a NaN propagate: park the particle at the box centre.
                pos_[i] = localToWorld_.transformPoint(Vec3());
                vel_[i] = Vec3();
            }
        }
        time_ += dt;
    }

    void resolveCollision(Vec3& p, Vec3& v) const {
        Vec3 lp = worldToLocal_.transformPoint(p);
        Vec3 lv = worldToLocal_.transformDirection(v);
        const float half = 0.5f;
        const float damp = settings_.collisionDamping;
        auto axis = [&](float& x, float& vx) {
            const float edge = half - std::fabs(x);
            if (edge <= 0.0f) {
                x = half * (x < 0.0f ? -1.0f : 1.0f);
                vx *= -damp;
            }
        };
        axis(lp.x, lv.x);
        axis(lp.y, lv.y);
        axis(lp.z, lv.z);
        p = localToWorld_.transformPoint(lp);
        v = localToWorld_.transformDirection(lv);
    }

    // Builds the neighbour structure over predicted positions and reorders
    // the particle arrays by cell. A dense grid over the particles' bounding
    // box is used whenever it is small enough (no hash collisions, x-runs of
    // 3 cells are contiguous); otherwise the reference's spatial hash.
    void buildHash(float h) {
        const std::size_t n = pos_.size();
        Vec3 lo = pred_[0], hi = pred_[0];
        for (std::size_t i = 1; i < n; ++i) {
            const Vec3& p = pred_[i];
            lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
            hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
        }
        const double cx = std::floor(double(hi.x - lo.x) / h) + 1, cy = std::floor(double(hi.y - lo.y) / h) + 1,
                     cz = std::floor(double(hi.z - lo.z) / h) + 1;
        dense_ = cx * cy * cz <= double(4 * n + 4096);
        std::uint32_t table;
        keys_.resize(n);
        invH_ = 1.0f / h;
        if (dense_) {
            gridMin_ = lo;
            gx_ = int(cx); gy_ = int(cy); gz_ = int(cz);
            table = std::uint32_t(gx_ * gy_ * gz_);
            for (std::size_t i = 0; i < n; ++i) {
                const Vec3 d = (pred_[i] - lo) * invH_;
                const int x = std::min(gx_ - 1, int(d.x)), y = std::min(gy_ - 1, int(d.y)), z = std::min(gz_ - 1, int(d.z));
                keys_[i] = std::uint32_t((z * gy_ + y) * gx_ + x);
            }
        } else {
            table = std::uint32_t(n);
            for (std::size_t i = 0; i < n; ++i) {
                int x, y, z;
                SpatialHash::cellOf(pred_[i], h, x, y, z);
                keys_[i] = SpatialHash::hashCell(x, y, z) % table;
            }
        }
        tableSize_ = table;
        // Counting sort -> order_ (stable, deterministic).
        start_.assign(std::size_t(table) + 1, 0u);
        for (std::size_t i = 0; i < n; ++i) ++start_[keys_[i] + 1];
        for (std::uint32_t c = 0; c < table; ++c) start_[c + 1] += start_[c];
        order_.resize(n);
        fill_.assign(start_.begin(), start_.end());
        for (std::size_t i = 0; i < n; ++i) order_[fill_[keys_[i]]++] = std::uint32_t(i);
        // Reorder particle arrays into sorted order (Reorder + CopyBack).
        reorder(pos_);
        reorder(vel_);
        reorder(pred_);
    }

    void reorder(std::vector<Vec3>& a) {
        tmpV_.resize(a.size());
        for (std::size_t i = 0; i < a.size(); ++i) tmpV_[i] = a[order_[i]];
        a.swap(tmpV_);
    }

    // Calls fn(j, distance) for every particle j (sorted index) within h of p.
    template <class Fn>
    void forNeighbours(const Vec3& p, float h, Fn&& fn) const {
        const float h2 = h * h;
        auto visit = [&](std::uint32_t b, std::uint32_t e) {
            for (std::uint32_t j = b; j < e; ++j) {
                const Vec3 off = pred_[j] - p;
                const float d2 = off.lengthSq();
                if (d2 > h2) continue;
                fn(std::size_t(j), std::sqrt(d2));
            }
        };
        if (dense_) {
            const Vec3 d = (p - gridMin_) * invH_;
            const int cx = int(std::floor(d.x)), cy = int(std::floor(d.y)), cz = int(std::floor(d.z));
            const int x0 = std::max(cx - 1, 0), x1 = std::min(cx + 1, gx_ - 1);
            if (x0 > x1) return;
            for (int z = std::max(cz - 1, 0), ze = std::min(cz + 1, gz_ - 1); z <= ze; ++z)
                for (int y = std::max(cy - 1, 0), ye = std::min(cy + 1, gy_ - 1); y <= ye; ++y) {
                    const int row = (z * gy_ + y) * gx_;
                    visit(start_[std::size_t(row + x0)], start_[std::size_t(row + x1 + 1)]);
                }
            return;
        }
        const std::uint32_t table = tableSize_;
        int cx, cy, cz;
        SpatialHash::cellOf(p, h, cx, cy, cz);
        std::uint32_t seen[27];
        int seenCount = 0;
        for (int dz = -1; dz <= 1; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const std::uint32_t key = SpatialHash::hashCell(cx + dx, cy + dy, cz + dz) % table;
                    // Different cells can hash to the same bucket; visit each bucket once.
                    bool dup = false;
                    for (int s = 0; s < seenCount; ++s)
                        if (seen[s] == key) { dup = true; break; }
                    if (dup) continue;
                    seen[seenCount++] = key;
                    visit(start_[key], start_[key + 1]);
                }
    }

    // ---- foam -------------------------------------------------------------
    void updateFoam(float dt) {
        const float h = settings_.smoothingRadius;
        const std::size_t n = pos_.size();
        // Spawn from fluid particles (uses the last substep's hash/predictions).
        if (int(foam_.size()) < settings_.maxFoamParticles) {
            for (std::size_t i = 0; i < n && int(foam_.size()) < settings_.maxFoamParticles; ++i) {
                const Vec3 p = pred_[i], vi = vel_[i];
                float trapped = 0.0f;
                forNeighbours(p, h, [&](std::size_t j, float d) {
                    if (j == i || d <= 0.0f) return;
                    const Vec3 dir = (pred_[j] - p) * (1.0f / d);
                    const Vec3 rel = vel_[j] - vi;
                    const float relLen = rel.length();
                    if (relLen <= 1e-6f) return;
                    const Vec3 relDir = rel * (1.0f / relLen);
                    trapped += relLen * (1.0f - relDir.dot(dir * -1.0f)) * (1.0f - d / h);
                });
                const float speed2 = vi.lengthSq();
                const float ke = 0.5f * speed2;
                const float airT = remap01(trapped, settings_.trappedAirMin, settings_.trappedAirMax);
                const float keT = remap01(ke, settings_.kineticEnergyMin, settings_.kineticEnergyMax);
                const float spawnF = settings_.trappedAirSpawnRate * airT * keT * dt;
                int count = int(spawnF);
                if (rand01() < spawnF - float(count)) ++count;
                if (count <= 0) continue;
                const float speed = std::sqrt(speed2);
                const Vec3 fwd = speed > 1e-6f ? vi * (1.0f / speed) : Vec3(0, 1, 0);
                const Vec3 ref = std::fabs(fwd.y) < 0.95f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
                const Vec3 right = fwd.cross(ref).normalized();
                const Vec3 up = right.cross(fwd);
                for (int c = 0; c < count && int(foam_.size()) < settings_.maxFoamParticles; ++c) {
                    const float ang = rand01() * 2.0f * kPi;
                    const float rad = h * 0.5f * std::sqrt(rand01());
                    const Vec3 off = right * (std::cos(ang) * rad) + up * (std::sin(ang) * rad);
                    const Vec3 along = vi * (dt * rand01());
                    FoamParticle f;
                    f.position = pos_[i] + off + along;
                    f.velocity = vi + off * 2.0f;
                    f.lifetime = settings_.lifetimeMin + (settings_.lifetimeMax - settings_.lifetimeMin) * rand01();
                    f.lifetime *= 0.5f + 0.5f * remap01(spawnF, 0.0f, 4.0f);
                    f.scale = 1.0f;
                    f.kind = 0;
                    foam_.push_back(f);
                }
            }
        }
        // Classify + integrate.
        const Vec3 g(0.0f, settings_.gravity, 0.0f);
        std::size_t w = 0;
        for (std::size_t k = 0; k < foam_.size(); ++k) {
            FoamParticle f = foam_[k];
            int nb = 0;
            float wsum = 0.0f;
            Vec3 velSum;
            forNeighbours(f.position, h, [&](std::size_t j, float d) {
                const float wt = 1.0f - d / h;
                velSum += vel_[j] * wt;
                wsum += wt;
                ++nb;
            });
            const Vec3 fluidVel = wsum > 0.0f ? velSum * (1.0f / wsum) : Vec3();
            if (nb <= settings_.sprayMaxNeighbours) {
                f.kind = 0;  // spray: ballistic with drag
                f.velocity += g * dt;
                f.velocity -= f.velocity * (dt * 0.3f);
                f.scale = std::min(1.0f, f.scale + dt * 2.0f);
            } else if (nb >= settings_.bubbleMinNeighbours) {
                f.kind = 2;  // bubble: rises, dragged by the surrounding fluid
                f.velocity += (fluidVel - f.velocity) * std::min(1.0f, dt * 3.0f);
                f.velocity += g * (-settings_.bubbleBuoyancy * dt);
                f.scale = std::max(settings_.bubbleScale, f.scale - dt * 2.0f);
            } else {
                f.kind = 1;  // surface foam: advected with the fluid
                f.velocity = fluidVel;
                f.scale = std::min(1.0f, f.scale + dt * 2.0f);
                f.lifetime -= dt;  // foam decays faster than spray/bubbles
            }
            f.position += f.velocity * dt;
            resolveCollision(f.position, f.velocity);
            f.lifetime -= dt;
            const bool finite = std::isfinite(f.position.x) && std::isfinite(f.position.y) && std::isfinite(f.position.z);
            if (f.lifetime > 0.0f && finite) foam_[w++] = f;
        }
        foam_.resize(w);
    }

    static float remap01(float v, float a, float b) { return std::clamp((v - a) / (b - a), 0.0f, 1.0f); }
    // PCG hash RNG (deterministic).
    std::uint32_t nextRand() {
        std::uint32_t state = rng_;
        rng_ = rng_ * 747796405u + 2891336453u;
        std::uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
        return (word >> 22u) ^ word;
    }
    float rand01() { return float(nextRand() >> 8) * (1.0f / 16777216.0f); }
    float randSigned() { return rand01() * 2.0f - 1.0f; }

    Settings settings_;
    Mat4 localToWorld_, worldToLocal_;
    std::vector<Vec3> pos_, vel_, pred_, scratch_;
    std::vector<float> density_, nearDensity_;
    std::vector<int> neighbours_;
    std::vector<std::uint32_t> keys_, start_, fill_, order_, nbrStart_, nbrIdx_;
    std::vector<float> nbrDist_;
    Vec3 gridMin_;
    float invH_ = 1.0f;
    int gx_ = 1, gy_ = 1, gz_ = 1;
    std::uint32_t tableSize_ = 1;
    bool dense_ = false;
    std::vector<Vec3> tmpV_;
    std::vector<FoamParticle> foam_;
    StepStats last_;
    std::uint32_t rng_ = 1;
    float time_ = 0.0f;
    float spacing_ = 0.0f;
    std::uint64_t frame_ = 0;
    bool initialised_ = false;
};

// Speed -> colour gradient (deep blue -> cyan -> white), as in the
// reference's speed-coloured particle display.
inline Vec3 speedColour(float speed, float maxSpeed) {
    const float t = std::clamp(speed / std::max(1e-4f, maxSpeed), 0.0f, 1.0f);
    const Vec3 a(0.03f, 0.25f, 0.75f), b(0.10f, 0.70f, 0.95f), c(0.95f, 0.98f, 1.0f);
    if (t < 0.5f) return a + (b - a) * (t * 2.0f);
    return b + (c - b) * ((t - 0.5f) * 2.0f);
}

}  // namespace sph
}  // namespace fm
