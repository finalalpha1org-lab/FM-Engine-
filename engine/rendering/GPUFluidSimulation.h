// ============================================================================
// FM Engine — GPU Fluid Simulation System (Option AB)
// ----------------------------------------------------------------------------
// A real-time fluid simulation system based on Smoothed Particle
// Hydrodynamics (SPH), the AAA-standard approach used by Unreal Engine's
// Chaos Fluid, Unity's Fluid, and Godot's fluid simulation. SPH simulates
// fluids as a set of particles, each carrying mass, position, and velocity,
// with pressure and viscosity forces computed from neighboring particles
// within a smoothing radius.
//
// The system is architecturally designed for GPU compute-shader dispatch
// (all physics stages run on the GPU), but is implemented CPU-side for
// deterministic headless testing. The same algorithm runs on the GPU via
// the ComputeKernel/ComputePass pipeline.
//
// Key stages (each is a parallel pass over all particles):
//
//   1. Spatial Hash Grid — O(n) neighbor search. Particles are binned into
//      a uniform grid of cells sized to the smoothing radius. Neighbor
//      queries check only the 3x3x3 (27) surrounding cells.
//
//   2. Density Estimation — SPH density: ρ = Σ m_j * W(r_ij, h), where
//      W is a smoothing kernel (Wendland C2 or Poly6). Each particle
//      accumulates the mass-weighted kernel sum over its neighbors.
//
//   3. Pressure Force — Tait equation of state: P = k * ((ρ/ρ₀)^4 - 1).
//      Pressure force: F_pressure = -Σ m_j * (P_i + P_j) / (2 * ρ_j) *
//      grad(W, r_ij, h). Symmetrized to conserve momentum.
//
//   4. Viscosity Force — Müller Laplacian viscosity: F_viscosity = μ *
//      Σ m_j * (v_j - v_i) / ρ_j * Laplacian(W, r_ij, h). Smooths velocity
//      differences between neighbors, giving the fluid its cohesive
//      behavior.
//
//   5. Integration — Semi-implicit Euler: v += (F_total / ρ_i) * dt,
//      x += v * dt. Adaptive timestep via CFL condition.
//
//   6. Boundary Collision — Particles bounce off the simulation bounds
//      with velocity damping.
//
// Inspired by (all open-source / MIT):
//   - juliandashev/fluid-simulation (MIT) — SPH on GPU, counting sort grid
//   - Krishiv00/fluid-sim — SPH, Tait EOS, Müller viscosity, RK2
//   - talvinckb/OpenGL-Water-Simulation (MIT) — 3D SPH, spatial hash, bitonic sort
//   - owendpoole/FluidSim — SPH, spatial grid, density/pressure/viscosity
//   - multiprecision/sph_opengl (MIT) — SPH in compute shader
//   - Sebastian Lague's fluid simulation (MIT) — SPH tutorial
//   - Müller et al., "Particle-Based Fluid Simulation for Interactive
//     Applications" (2003)
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// FluidParticle — a single fluid particle
// ============================================================================

struct FluidParticle {
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 force = Vec3(0.0f, 0.0f, 0.0f);       // accumulated force this step
    float density = 0.0f;                      // SPH density ρ
    float pressure = 0.0f;                     // pressure P
    float mass = 1.0f;                         // particle mass
    float age = 0.0f;                          // age in simulation
    float lifetime = 1.0f;                     // max lifetime
    bool alive = true;
    int gridX = 0;                             // grid cell coordinates
    int gridY = 0;
    int gridZ = 0;
    int neighbourCount = 0;                    // number of neighbors found
};

// ============================================================================
// FluidConfig — configuration for the fluid simulation
// ============================================================================

struct FluidConfig {
    // --- Particles ---
    int particleCount = 1000;
    Vec3 spawnBoundsMin = Vec3(-2.0f, 0.0f, -2.0f);  // initial spawn volume
    Vec3 spawnBoundsMax = Vec3(2.0f, 4.0f, 2.0f);
    float particleMass = 1.0f;

    // --- SPH parameters ---
    float smoothingRadius = 0.5f;     // kernel radius h
    float restDensity = 1000.0f;      // target density ρ₀ (kg/m³)
    float stiffness = 2000.0f;        // pressure stiffness k
    float nearStiffness = 100.0f;     // near-pressure stiffness (anti-clumping)
    float viscosity = 10.0f;          // viscosity coefficient μ
    float smoothingRadiusNear = 0.25f; // near-density kernel radius

    // --- Simulation ---
    Vec3 gravity = Vec3(0.0f, -9.81f, 0.0f);
    float timeStep = 0.004f;          // base timestep
    bool adaptiveTimeStep = true;     // CFL-adaptive timestep
    float maxVelocity = 100.0f;       // velocity clamp
    float maxAcceleration = 1000.0f;  // acceleration clamp

    // --- Boundaries ---
    bool boundaryEnabled = true;
    Vec3 boundsMin = Vec3(-3.0f, -3.0f, -3.0f);
    Vec3 boundsMax = Vec3(3.0f, 6.0f, 3.0f);
    float boundaryDamping = 0.3f;     // velocity retention on bounce

    // --- External forces ---
    bool windEnabled = false;
    Vec3 windDirection = Vec3(1.0f, 0.0f, 0.0f);
    float windStrength = 5.0f;
};

// ============================================================================
// SPH Kernel Functions
// ============================================================================

// Poly6 kernel: W_poly6(r, h) = (315 / (64π h⁹)) * (h² - r²)³
// Used for density estimation. Smooth, zero gradient at r = h.
inline float poly6Kernel(float r, float h) {
    if (r >= h) return 0.0f;
    float h2 = h * h;
    float r2 = r * r;
    float diff = h2 - r2;
    float diff3 = diff * diff * diff;
    return (315.0f / (64.0f * M_PI * h2 * h2 * h2 * h2 * h)) * diff3;
}

// Spiky kernel gradient magnitude: |grad_spiky(r, h)| = (45 / (π h⁶)) * (h - r)² / r
// Used for pressure force. Non-zero gradient at r = 0, avoids particle
// clustering under pressure.
inline float spikyGradientMag(float r, float h) {
    if (r >= h || r < 1e-6f) return 0.0f;
    float h6 = h * h * h * h * h * h;
    float diff = h - r;
    return (45.0f / (M_PI * h6)) * diff * diff / r;
}

// Laplacian of Spiky kernel: used for viscosity.
// Laplacian_spiky(r, h) = (45 / (π h⁶)) * (h - r)
inline float spikyLaplacian(float r, float h) {
    if (r >= h) return 0.0f;
    float h6 = h * h * h * h * h * h;
    float diff = h - r;
    return (45.0f / (M_PI * h6)) * diff;
}

// Wendland C2 kernel (alternative, smoother than Poly6):
// W_wendland(r, h) = (1 / (π h⁸)) * (h - r)⁴ * (4r + h)  for r < h
inline float wendlandC2Kernel(float r, float h) {
    if (r >= h) return 0.0f;
    float diff = h - r;
    float diff4 = diff * diff * diff * diff;
    return (1.0f / (M_PI * h * h * h * h * h * h * h * h)) * diff4 * (4.0f * r + h);
}

// ============================================================================
// SpatialHashGrid — uniform grid for O(n) neighbor search
// ============================================================================

struct SpatialHashGrid {
    float cellSize = 0.5f;
    int dimX = 0, dimY = 0, dimZ = 0;

    // Cell key → list of particle indices
    struct CellKey {
        int x, y, z;
        bool operator==(const CellKey& o) const {
            return x == o.x && y == o.y && z == o.z;
        }
    };
    struct CellKeyHash {
        std::size_t operator()(const CellKey& k) const {
            std::size_t h = static_cast<std::size_t>(k.x) * 73856093u;
            h ^= static_cast<std::size_t>(k.y) * 19349663u;
            h ^= static_cast<std::size_t>(k.z) * 83492791u;
            return h;
        }
    };
    std::unordered_map<CellKey, std::vector<int>, CellKeyHash> cells;

    void init(float cs, const Vec3& min, const Vec3& max) {
        cellSize = cs;
        dimX = static_cast<int>(std::floor((max.x - min.x) / cs)) + 1;
        dimY = static_cast<int>(std::floor((max.y - min.y) / cs)) + 1;
        dimZ = static_cast<int>(std::floor((max.z - min.z) / cs)) + 1;
        cells.clear();
    }

    void clear() { cells.clear(); }

    void insert(int index, const Vec3& pos) {
        int gx = static_cast<int>(std::floor(pos.x / cellSize));
        int gy = static_cast<int>(std::floor(pos.y / cellSize));
        int gz = static_cast<int>(std::floor(pos.z / cellSize));
        cells[{gx, gy, gz}].push_back(index);
    }

    // Get all particle indices in the 27 cells surrounding (gx, gy, gz)
    std::vector<int> getNeighbors(int gx, int gy, int gz) const {
        std::vector<int> neighbors;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dz = -1; dz <= 1; ++dz) {
                    CellKey key = {gx + dx, gy + dy, gz + dz};
                    auto it = cells.find(key);
                    if (it != cells.end()) {
                        neighbors.insert(neighbors.end(),
                                         it->second.begin(), it->second.end());
                    }
                }
            }
        }
        return neighbors;
    }

    // Get the cell coordinates for a position
    void getCell(const Vec3& pos, int& gx, int& gy, int& gz) const {
        gx = static_cast<int>(std::floor(pos.x / cellSize));
        gy = static_cast<int>(std::floor(pos.y / cellSize));
        gz = static_cast<int>(std::floor(pos.z / cellSize));
    }

    std::size_t cellCount() const { return cells.size(); }
    std::size_t totalParticles() const {
        std::size_t total = 0;
        for (const auto& [key, indices] : cells)
            total += indices.size();
        return total;
    }
};

// ============================================================================
// FluidSimulator — the SPH fluid simulation system
// ============================================================================

struct FluidSimulator {
    FluidConfig config;
    std::vector<FluidParticle> particles;
    SpatialHashGrid grid;

    // Stats
    float currentTime = 0.0f;
    float currentDt = 0.0f;
    int stepsThisFrame = 0;
    float maxVelocityThisStep = 0.0f;

    explicit FluidSimulator(const FluidConfig& cfg = FluidConfig())
        : config(cfg) {
        initialize();
    }

    void setConfig(const FluidConfig& cfg) {
        config = cfg;
        initialize();
    }

    void initialize() {
        particles.clear();
        particles.resize(static_cast<std::size_t>(config.particleCount));

        // Spawn particles in a grid within the spawn bounds
        int count = config.particleCount;
        float spacing = config.smoothingRadius * 0.5f;

        // Calculate grid dimensions for spawning
        float sx = config.spawnBoundsMax.x - config.spawnBoundsMin.x;
        float sy = config.spawnBoundsMax.y - config.spawnBoundsMin.y;
        float sz = config.spawnBoundsMax.z - config.spawnBoundsMin.z;

        int nx = static_cast<int>(std::max(1.0f, std::floor(sx / spacing)));
        int ny = static_cast<int>(std::max(1.0f, std::floor(sy / spacing)));
        int nz = static_cast<int>(std::max(1.0f, std::floor(sz / spacing)));

        int total = nx * ny * nz;
        int index = 0;
        for (int z = 0; z < nz && index < count; ++z) {
            for (int y = 0; y < ny && index < count; ++y) {
                for (int x = 0; x < nx && index < count; ++x) {
                    auto& p = particles[index];
                    p.position = Vec3(
                        config.spawnBoundsMin.x + (x + 0.5f) * spacing,
                        config.spawnBoundsMin.y + (y + 0.5f) * spacing,
                        config.spawnBoundsMin.z + (z + 0.5f) * spacing
                    );
                    p.velocity = Vec3(0.0f, 0.0f, 0.0f);
                    p.force = Vec3(0.0f, 0.0f, 0.0f);
                    p.density = config.restDensity;
                    p.pressure = 0.0f;
                    p.mass = config.particleMass;
                    p.age = 0.0f;
                    p.lifetime = 10.0f;
                    p.alive = true;
                    p.neighbourCount = 0;
                    ++index;
                }
            }
        }

        // Initialize grid
        grid.init(config.smoothingRadius, config.boundsMin, config.boundsMax);
        currentTime = 0.0f;
    }

    std::size_t particleCount() const { return particles.size(); }
    FluidParticle& particle(std::size_t i) { return particles[i]; }
    const FluidParticle& particle(std::size_t i) const { return particles[i]; }

    // --- Simulation ---

    // Advance the simulation by dt seconds.
    void simulate(float dt) {
        float stepDt = dt;

        // Adaptive timestep (CFL condition)
        if (config.adaptiveTimeStep) {
            stepDt = computeAdaptiveDt(dt);
        }

        // Number of substeps for stability
        int substeps = static_cast<int>(std::ceil(dt / stepDt));
        if (substeps < 1) substeps = 1;
        if (substeps > 10) substeps = 10; // cap to avoid infinite loops

        for (int step = 0; step < substeps; ++step) {
            float sdt = stepDt;

            // 1. Build spatial hash grid
            rebuildGrid();

            // 2. Compute density and pressure
            computeDensityPressure();

            // 3. Compute forces (pressure + viscosity + gravity + wind)
            computeForces();

            // 4. Integrate (semi-implicit Euler)
            integrate(sdt);

            // 5. Boundary collision
            if (config.boundaryEnabled) {
                handleBoundaries();
            }

            // 6. Update age
            for (auto& p : particles) {
                p.age += sdt;
            }

            currentTime += sdt;
            ++stepsThisFrame;
        }
    }

    // Build the spatial hash grid from current particle positions.
    void rebuildGrid() {
        grid.clear();
        for (std::size_t i = 0; i < particles.size(); ++i) {
            auto& p = particles[i];
            if (!p.alive) continue;
            p.gridX = static_cast<int>(std::floor(p.position.x / grid.cellSize));
            p.gridY = static_cast<int>(std::floor(p.position.y / grid.cellSize));
            p.gridZ = static_cast<int>(std::floor(p.position.z / grid.cellSize));
            grid.insert(static_cast<int>(i), p.position);
        }
    }

    // Compute SPH density and pressure for all particles.
    // Density: ρ_i = Σ m_j * W_poly6(|r_ij|, h)
    // Pressure: P_i = k * ((ρ_i / ρ₀)^4 - 1)  (Tait EOS)
    void computeDensityPressure() {
        float h = config.smoothingRadius;
        float h2 = h * h;
        float coeff = 315.0f / (64.0f * M_PI * h2 * h2 * h2 * h2 * h);

        for (auto& pi : particles) {
            if (!pi.alive) continue;

            float density = 0.0f;
            float nearDensity = 0.0f;
            int neighborCount = 0;

            std::vector<int> neighbors = grid.getNeighbors(
                pi.gridX, pi.gridY, pi.gridZ);

            for (int j : neighbors) {
                if (j < 0 || j >= static_cast<int>(particles.size())) continue;
                const auto& pj = particles[j];
                if (!pj.alive) continue;

                Vec3 delta = pj.position - pi.position;
                float r = delta.length();
                if (r > h) continue;

                float r2 = r * r;
                float diff = h2 - r2;

                // Poly6 kernel for density
                density += pj.mass * coeff * diff * diff * diff;

                // Near-density for anti-clumping (using smaller radius)
                float hNear = config.smoothingRadiusNear;
                if (r < hNear) {
                    float hNear2 = hNear * hNear;
                    float diffNear = hNear2 - r2;
                    nearDensity += pj.mass * (315.0f /
                        (64.0f * M_PI * hNear2 * hNear2 * hNear2 * hNear2 * hNear))
                        * diffNear * diffNear * diffNear;
                }

                ++neighborCount;
            }

            // Add self-contribution
            density += pi.mass * coeff * h2 * h2 * h2;

            pi.density = density;
            pi.neighbourCount = neighborCount;

            // Tait equation of state: P = k * ((ρ/ρ₀)^4 - 1)
            float rhoRatio = density / config.restDensity;
            pi.pressure = config.stiffness * (rhoRatio * rhoRatio * rhoRatio * rhoRatio - 1.0f);

            // Near pressure (anti-clumping)
            if (nearDensity > 0.0f) {
                float nearRatio = nearDensity / config.restDensity;
                pi.pressure += config.nearStiffness * nearRatio;
            }
        }
    }

    // Compute forces: pressure, viscosity, gravity, wind.
    // SPH acceleration: a_i = -Σ_j m_j * (P_i/ρ_i² + P_j/ρ_j²) * ∇W_spiky
    //                   + μ Σ_j m_j * (v_j - v_i) / ρ_j * ∇²W_spiky + g + wind
    // We store p.force = ρ_i * a_i so that integrate() divides by ρ_i to recover a_i.
    void computeForces() {
        float h = config.smoothingRadius;
        float h2 = h * h;
        float h6 = h2 * h2 * h2;
        float spikyCoeff = 45.0f / (M_PI * h6);
        float laplCoeff = 45.0f / (M_PI * h6);

        // Reset forces (acceleration * density)
        for (auto& p : particles) {
            p.force = Vec3(0.0f, 0.0f, 0.0f);
        }

        // Accumulate pressure and viscosity acceleration
        for (auto& pi : particles) {
            if (!pi.alive) continue;

            std::vector<int> neighbors = grid.getNeighbors(
                pi.gridX, pi.gridY, pi.gridZ);

            Vec3 pressureAcc(0.0f, 0.0f, 0.0f);
            Vec3 viscosityAcc(0.0f, 0.0f, 0.0f);
            float rho_i = pi.density + 1e-6f;
            float invRho_i2 = 1.0f / (rho_i * rho_i);

            for (int j : neighbors) {
                if (j < 0 || j >= static_cast<int>(particles.size())) continue;
                auto& pj = particles[j];
                if (!pj.alive) continue;

                Vec3 delta = pj.position - pi.position;
                float r = delta.length();
                if (r > h || r < 1e-6f) continue;

                float rho_j = pj.density + 1e-6f;
                float invRho_j = 1.0f / rho_j;

                // Pressure gradient (Spiky)
                float gradMag = spikyCoeff * (h - r) * (h - r) / r;
                Vec3 grad = delta * (gradMag / r);

                float pressureTerm = pi.pressure * invRho_i2 + pj.pressure * invRho_j * invRho_j;
                pressureAcc = pressureAcc - pj.mass * pressureTerm * grad;

                // Viscosity (Müller Laplacian)
                float laplMag = laplCoeff * (h - r);
                Vec3 velDiff = pj.velocity - pi.velocity;
                viscosityAcc = viscosityAcc +
                    config.viscosity * pj.mass * invRho_j * velDiff * laplMag;
            }

            // Clamp pressure+viscosity acceleration
            float accLen = pressureAcc.length() + viscosityAcc.length();
            if (accLen > config.maxAcceleration && accLen > 1e-6f) {
                Vec3 total = pressureAcc + viscosityAcc;
                float len = total.length();
                if (len > 1e-6f) {
                    float scale = config.maxAcceleration / len;
                    pressureAcc = pressureAcc * scale;
                    viscosityAcc = viscosityAcc * scale;
                }
            }

            // Total acceleration: pressure + viscosity + gravity + wind
            Vec3 totalAcc = pressureAcc + viscosityAcc;
            totalAcc = totalAcc + config.gravity;
            if (config.windEnabled) {
                totalAcc = totalAcc + config.windDirection * config.windStrength;
            }

            // Store as force = ρ_i * a_i for integrate()
            pi.force = totalAcc * rho_i;
        }
    }

    // Integrate: semi-implicit Euler.
    // v += (F / ρ) * dt, x += v * dt
    void integrate(float dt) {
        for (auto& p : particles) {
            if (!p.alive) continue;

            float density = p.density + 1e-6f;
            Vec3 acceleration = p.force / density;

            // Update velocity
            p.velocity = p.velocity + acceleration * dt;

            // Clamp velocity
            float velLen = p.velocity.length();
            if (velLen > config.maxVelocity && velLen > 1e-6f) {
                p.velocity = p.velocity * (config.maxVelocity / velLen);
            }

            // Update position
            p.position = p.position + p.velocity * dt;

            // Track max velocity
            if (velLen > maxVelocityThisStep)
                maxVelocityThisStep = velLen;
        }
    }

    // Handle boundary collisions: bounce particles off the bounds.
    void handleBoundaries() {
        float damping = config.boundaryDamping;

        for (auto& p : particles) {
            if (!p.alive) continue;

            // X bounds
            if (p.position.x < config.boundsMin.x) {
                p.position.x = config.boundsMin.x;
                p.velocity.x = std::abs(p.velocity.x) * damping;
            } else if (p.position.x > config.boundsMax.x) {
                p.position.x = config.boundsMax.x;
                p.velocity.x = -std::abs(p.velocity.x) * damping;
            }

            // Y bounds
            if (p.position.y < config.boundsMin.y) {
                p.position.y = config.boundsMin.y;
                p.velocity.y = std::abs(p.velocity.y) * damping;
            } else if (p.position.y > config.boundsMax.y) {
                p.position.y = config.boundsMax.y;
                p.velocity.y = -std::abs(p.velocity.y) * damping;
            }

            // Z bounds
            if (p.position.z < config.boundsMin.z) {
                p.position.z = config.boundsMin.z;
                p.velocity.z = std::abs(p.velocity.z) * damping;
            } else if (p.position.z > config.boundsMax.z) {
                p.position.z = config.boundsMax.z;
                p.velocity.z = -std::abs(p.velocity.z) * damping;
            }
        }
    }

    // Compute adaptive timestep using CFL condition:
    // dt = min(dt_max, CFL * h / max_velocity)
    float computeAdaptiveDt(float dtMax) {
        // Estimate max velocity
        float maxVel = 0.0f;
        for (const auto& p : particles) {
            if (!p.alive) continue;
            float v = p.velocity.length();
            if (v > maxVel) maxVel = v;
        }

        if (maxVel < 1e-6f) {
            currentDt = dtMax;
            return currentDt;
        }

        // CFL condition: dt <= CFL * h / v
        float cfl = 0.25f;
        float cflDt = cfl * config.smoothingRadius / maxVel;

        currentDt = std::min(dtMax, cflDt);
        return currentDt;
    }

    // --- External interaction ---

    // Apply a force to particles within a sphere (e.g., mouse interaction).
    void applyForce(const Vec3& center, float radius, float strength,
                     const Vec3& direction) {
        for (auto& p : particles) {
            if (!p.alive) continue;
            Vec3 delta = p.position - center;
            float dist = delta.length();
            if (dist < radius && dist > 1e-6f) {
                float falloff = 1.0f - dist / radius;
                p.velocity = p.velocity + direction * strength * falloff;
            }
        }
    }

    // Reset the simulation to initial state.
    void reset() {
        initialize();
        currentTime = 0.0f;
        currentDt = 0.0f;
        stepsThisFrame = 0;
        maxVelocityThisStep = 0.0f;
    }

    // --- Stats ---

    struct FluidStats {
        int particleCount = 0;
        int aliveCount = 0;
        float maxDensity = 0.0f;
        float minDensity = 0.0f;
        float avgDensity = 0.0f;
        float maxVelocity = 0.0f;
        float maxPressure = 0.0f;
        float simulationTime = 0.0f;
        std::size_t gridCells = 0;
        std::size_t totalNeighbors = 0;
        Vec3 boundsMin = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 boundsMax = Vec3(0.0f, 0.0f, 0.0f);
    };

    FluidStats computeStats() const {
        FluidStats stats;
        stats.particleCount = static_cast<int>(particles.size());
        stats.simulationTime = currentTime;
        stats.gridCells = grid.cellCount();

        float sumDensity = 0.0f;
        int aliveCount = 0;

        if (!particles.empty()) {
            stats.boundsMin = particles[0].position;
            stats.boundsMax = particles[0].position;
        }

        for (const auto& p : particles) {
            if (!p.alive) continue;
            ++aliveCount;
            sumDensity += p.density;
            if (p.density > stats.maxDensity) stats.maxDensity = p.density;
            if (stats.minDensity == 0.0f || p.density < stats.minDensity)
                stats.minDensity = p.density;
            float v = p.velocity.length();
            if (v > stats.maxVelocity) stats.maxVelocity = v;
            if (p.pressure > stats.maxPressure) stats.maxPressure = p.pressure;
            stats.totalNeighbors += static_cast<std::size_t>(p.neighbourCount);

            stats.boundsMin.x = std::min(stats.boundsMin.x, p.position.x);
            stats.boundsMin.y = std::min(stats.boundsMin.y, p.position.y);
            stats.boundsMin.z = std::min(stats.boundsMin.z, p.position.z);
            stats.boundsMax.x = std::max(stats.boundsMax.x, p.position.x);
            stats.boundsMax.y = std::max(stats.boundsMax.y, p.position.y);
            stats.boundsMax.z = std::max(stats.boundsMax.z, p.position.z);
        }

        stats.aliveCount = aliveCount;
        stats.avgDensity = aliveCount > 0 ? sumDensity / aliveCount : 0.0f;
        return stats;
    }
};

} // namespace fm
