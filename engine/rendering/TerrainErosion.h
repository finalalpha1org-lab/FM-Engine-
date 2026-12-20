// ============================================================================
// FM Engine — Terrain Erosion System (Step 29b)
// ----------------------------------------------------------------------------
// Terrain erosion simulates the natural processes that shape landscapes:
// thermal erosion (slope-driven material transport) and hydraulic
// erosion (water flow carving channels and depositing sediment).
// The system operates on a heightmap, modifying heights to produce
// realistic terrain features like valleys, ridges, and river networks.
//
//   * ErosionConfig — system configuration: iterations, radius,
//     inertia, sediment capacity, evaporation, gravity, min/max
//     slope, thermal parameters, hydraulic parameters.
//   * ErosionType — enum of available erosion types.
//   * HeightMap — a 2D height field for erosion (reuses the height
//     map concept from ParallaxMapping, but standalone here).
//   * ErosionStats — statistics from the erosion simulation.
//   * ThermalEroder — thermal erosion: moves material from steep
//     slopes to less steep areas, simulating gravity-driven flow.
//   * HydraulicEroder — hydraulic erosion: simulates water flow,
//     carving channels and depositing sediment.
//   * TerrainEroder — the main system: combines thermal and hydraulic
//     erosion, manages multiple passes, and produces eroded heightmaps.
//
// Pipeline:
//   1. Thermal erosion: for each cell, compute the average height of
//      neighbors. Move a fraction of the height difference (scaled by
//      slope) to the neighbors, reducing steepness.
//   2. Hydraulic erosion: simulate water particles flowing downhill,
//      carrying sediment and depositing it in lower areas.
//   3. Repeat for the configured number of iterations.
//
// Ported from standard terrain erosion algorithms (MIT licensed refs).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// ErosionType — available erosion types
// ============================================================================

enum class ErosionType {
    Thermal,    // thermal erosion (slope-driven)
    Hydraulic,  // hydraulic erosion (water flow)
    Combined    // thermal + hydraulic
};

// ============================================================================
// ErosionConfig — system configuration
// ============================================================================

struct ErosionConfig {
    // General
    ErosionType type = ErosionType::Combined;
    int iterations = 10;            // number of erosion iterations
    int thermalIterations = 5;      // thermal erosion passes per iteration
    int hydraulicIterations = 5;    // hydraulic erosion passes per iteration
    int particleCount = 100;        // water particles per hydraulic pass

    // Thermal erosion
    float thermalRadius = 1.0f;     // neighbor sampling radius (cells)
    float thermalInertia = 1.0f;    // inertia [0, 1] (0 = instant)
    float thermalMinSlope = 0.0f;   // minimum slope to erode
    float thermalMaxSlope = 1.0f;   // maximum slope to erode
    float thermalErosionRate = 0.1f; // fraction of height diff to move

    // Hydraulic erosion
    float hydraulicRadius = 1.0f;   // neighbor sampling radius (cells)
    float hydraulicInertia = 0.1f;  // water inertia [0, 1]
    float sedimentCapacity = 4.0f;  // max sediment capacity
    float evaporationRate = 0.01f;  // water evaporation per step
    float gravity = 9.81f;          // gravity constant
    float minSlope = 0.001f;        // minimum slope to flow
    float depositionRate = 0.3f;    // sediment deposition rate
    float erosionRate = 0.3f;       // sediment erosion rate
    float evaporation = 0.01f;      // water evaporation rate
    float startSpeed = 1.0f;        // initial water speed
    float startWater = 1.0f;        // initial water amount

    bool enableThermal = true;      // enable thermal erosion
    bool enableHydraulic = true;    // enable hydraulic erosion
};

// ============================================================================
// ErosionStats — statistics from erosion
// ============================================================================

struct ErosionStats {
    int iterations = 0;             // iterations performed
    int thermalPasses = 0;          // thermal passes performed
    int hydraulicPasses = 0;        // hydraulic passes performed
    int particlesSimulated = 0;      // total water particles simulated
    float totalSedimentMoved = 0.0f; // total sediment moved
    float heightChange = 0.0f;      // total height change
    float maxHeightChange = 0.0f;   // maximum single-cell height change
    float avgSlopeBefore = 0.0f;    // average slope before erosion
    float avgSlopeAfter = 0.0f;     // average slope after erosion
};

// ============================================================================
// ErosionHeightMap — a 2D height field for erosion
// ============================================================================

class ErosionHeightMap {
public:
    ErosionHeightMap() = default;

    explicit ErosionHeightMap(int width, int height) {
        resize(width, height);
    }

    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        heights_.assign(static_cast<std::size_t>(width) * height, 0.5f);
    }

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t size() const { return heights_.size(); }

    float& height(int x, int y) {
        return heights_[static_cast<std::size_t>(y) * width_ + x];
    }

    float height(int x, int y) const {
        return heights_[static_cast<std::size_t>(y) * width_ + x];
    }

    void setHeight(int x, int y, float h) {
        if (x >= 0 && x < width_ && y >= 0 && y < height_)
            heights_[static_cast<std::size_t>(y) * width_ + x] = h;
    }

    // Get the height at a position (with bounds clamping).
    float getHeightClamped(int x, int y) const {
        x = std::max(0, std::min(width_ - 1, x));
        y = std::max(0, std::min(height_ - 1, y));
        return heights_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Compute the gradient at a position (finite differences).
    Vec2 gradient(int x, int y) const {
        float left = getHeightClamped(x - 1, y);
        float right = getHeightClamped(x + 1, y);
        float down = getHeightClamped(x, y - 1);
        float up = getHeightClamped(x, y + 1);

        float gx = (right - left) * 0.5f;
        float gy = (up - down) * 0.5f;
        return Vec2(gx, gy);
    }

    // Compute the slope (gradient magnitude) at a position.
    float slope(int x, int y) const {
        Vec2 g = gradient(x, y);
        return std::sqrt(g.x * g.x + g.y * g.y);
    }

    // Get the minimum height.
    float minHeight() const {
        float min = heights_[0];
        for (float h : heights_)
            if (h < min) min = h;
        return min;
    }

    // Get the maximum height.
    float maxHeight() const {
        float max = heights_[0];
        for (float h : heights_)
            if (h > max) max = h;
        return max;
    }

    // Get the average height.
    float avgHeight() const {
        if (heights_.empty()) return 0.0f;
        float sum = 0.0f;
        for (float h : heights_) sum += h;
        return sum / static_cast<float>(heights_.size());
    }

    // Compute the average slope.
    float avgSlope() const {
        if (width_ < 2 || height_ < 2) return 0.0f;
        float sum = 0.0f;
        int count = 0;
        for (int y = 1; y < height_ - 1; ++y) {
            for (int x = 1; x < width_ - 1; ++x) {
                sum += slope(x, y);
                count++;
            }
        }
        return count > 0 ? sum / static_cast<float>(count) : 0.0f;
    }

    // Copy the heightmap.
    ErosionHeightMap copy() const {
        ErosionHeightMap result(width_, height_);
        result.heights_ = heights_;
        return result;
    }

    // Get the raw heights vector (for erosion algorithms).
    const std::vector<float>& getHeights() const { return heights_; }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<float> heights_;
};

// ============================================================================
// ThermalEroder — thermal erosion
// ============================================================================

class ThermalEroder {
public:
    explicit ThermalEroder(const ErosionConfig& config = {})
        : config_(config) {}

    const ErosionConfig& config() const { return config_; }
    void setConfig(const ErosionConfig& c) { config_ = c; }

    // Apply one pass of thermal erosion to the heightmap.
    // Returns the total height change.
    float erode(ErosionHeightMap& heightMap) {
        if (!config_.enableThermal) return 0.0f;

        int w = heightMap.width();
        int h = heightMap.height();
        if (w < 3 || h < 3) return 0.0f;

        // Copy the heightmap (we modify a copy to avoid interference).
        std::vector<float> old = heightMap.getHeights();

        float totalChange = 0.0f;

        // Sample neighbors in a radius.
        int radius = static_cast<int>(std::ceil(config_.thermalRadius));

        for (int y = radius; y < h - radius; ++y) {
            for (int x = radius; x < w - radius; ++x) {
                // Compute average height of neighbors.
                float sumH = 0.0f;
                float sumW = 0.0f;

                for (int dy = -radius; dy <= radius; ++dy) {
                    for (int dx = -radius; dx <= radius; ++dx) {
                        int dist = std::sqrt(dx * dx + dy * dy);
                        if (dist > config_.thermalRadius) continue;
                        if (dist == 0) continue;  // skip center cell

                        // Weight by distance (closer = more weight).
                        float weight = 1.0f - dist / config_.thermalRadius;
                        sumH += old[static_cast<std::size_t>(y + dy) * w + (x + dx)] * weight;
                        sumW += weight;
                    }
                }

                if (sumW < 0.001f) continue;

                float avgH = sumH / sumW;
                float curH = old[static_cast<std::size_t>(y) * w + x];

                // Compute the height difference.
                float diff = curH - avgH;

                // Apply slope constraints.
                float slope = std::fabs(diff);
                if (slope < config_.thermalMinSlope || slope > config_.thermalMaxSlope)
                    continue;

                // Move a fraction of the difference to the neighbors.
                float erosionAmount = diff * config_.thermalErosionRate * config_.thermalInertia;

                // Distribute to neighbors.
                float delta = erosionAmount / sumW;
                heightMap.height(x, y) -= erosionAmount;

                for (int dy = -radius; dy <= radius; ++dy) {
                    for (int dx = -radius; dx <= radius; ++dx) {
                        int dist = std::sqrt(dx * dx + dy * dy);
                        if (dist > config_.thermalRadius || dist == 0) continue;

                        float weight = 1.0f - dist / config_.thermalRadius;
                        heightMap.height(x + dx, y + dy) += delta * weight;
                    }
                }

                totalChange += std::fabs(erosionAmount);
            }
        }

        return totalChange;
    }

private:
    ErosionConfig config_;
};

// ============================================================================
// HydraulicEroder — hydraulic erosion
// ============================================================================

// A water particle for hydraulic erosion.
struct WaterParticle {
    int x = 0;              // position x
    int y = 0;              // position y
    float speed = 1.0f;     // current speed
    float water = 1.0f;     // water amount
    float sediment = 0.0f;  // carried sediment
};

class HydraulicEroder {
public:
    explicit HydraulicEroder(const ErosionConfig& config = {})
        : config_(config) {}

    const ErosionConfig& config() const { return config_; }
    void setConfig(const ErosionConfig& c) { config_ = c; }

    // Apply one pass of hydraulic erosion.
    // Returns the total sediment moved.
    float erode(ErosionHeightMap& heightMap) {
        if (!config_.enableHydraulic) return 0.0f;

        int w = heightMap.width();
        int h = heightMap.height();
        if (w < 3 || h < 3) return 0.0f;

        std::vector<float> old = heightMap.getHeights();

        float totalSediment = 0.0f;
        int particlesSimulated = 0;

        // Spawn water particles at random positions.
        for (int p = 0; p < config_.particleCount; ++p) {
            // Random start position (avoid edges).
            int sx = 1 + static_cast<int>(std::rand() % (w - 2));
            int sy = 1 + static_cast<int>(std::rand() % (h - 2));

            WaterParticle particle;
            particle.x = sx;
            particle.y = sy;
            particle.speed = config_.startSpeed;
            particle.water = config_.startWater;
            particle.sediment = 0.0f;

            // Simulate the particle.
            for (int step = 0; step < 32 && particle.water > 0.001f; ++step) {
                // Get the height at the current position.
                float curH = old[static_cast<std::size_t>(particle.y) * w + particle.x];

                // Find the steepest neighbor.
                int bestX = particle.x, bestY = particle.y;
                float bestSlope = 0.0f;

                int radius = static_cast<int>(std::ceil(config_.hydraulicRadius));
                for (int dy = -radius; dy <= radius; ++dy) {
                    for (int dx = -radius; dx <= radius; ++dx) {
                        if (dx == 0 && dy == 0) continue;

                        int nx = particle.x + dx;
                        int ny = particle.y + dy;
                        if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;

                        float neighborH = old[static_cast<std::size_t>(ny) * w + nx];
                        float slope = curH - neighborH;

                        // Include inertia.

                        if (slope > bestSlope) {
                            bestSlope = slope;
                            bestX = nx;
                            bestY = ny;
                        }
                    }
                }

                // If no slope, stop.
                if (bestSlope < config_.minSlope) break;

                // Compute new speed (erosion increases speed, deposition decreases).
                float newSpeed = particle.speed + config_.gravity * bestSlope * 0.01f;

                // Compute sediment capacity.
                float capacity = config_.sedimentCapacity *
                                 std::max(0.0f, newSpeed) *
                                 bestSlope * particle.water;

                if (particle.sediment > capacity) {
                    // Deposit sediment.
                    float deposit = (particle.sediment - capacity) * config_.depositionRate;
                    particle.sediment -= deposit;
                    heightMap.height(particle.x, particle.y) += deposit;
                    old[static_cast<std::size_t>(particle.y) * w + particle.x] += deposit;
                } else {
                    // Erode sediment.
                    float erodeAmount = (capacity - particle.sediment) * config_.erosionRate;
                    erodeAmount = std::min(erodeAmount, heightMap.getHeightClamped(particle.x, particle.y));
                    particle.sediment += erodeAmount;
                    heightMap.height(particle.x, particle.y) -= erodeAmount;
                    old[static_cast<std::size_t>(particle.y) * w + particle.x] -= erodeAmount;
                }

                // Move to the best neighbor.
                particle.x = bestX;
                particle.y = bestY;
                particle.speed = newSpeed * (1.0f - config_.hydraulicInertia * 0.5f);

                // Evaporate water.
                particle.water *= (1.0f - config_.evaporationRate);

                particlesSimulated++;
            }

            // Deposit remaining sediment.
            if (particle.sediment > 0.0f) {
                heightMap.height(particle.x, particle.y) += particle.sediment * 0.5f;
                old[static_cast<std::size_t>(particle.y) * w + particle.x] += particle.sediment * 0.5f;
                totalSediment += particle.sediment;
            }
        }

        return totalSediment;
    }

private:
    ErosionConfig config_;
};

// ============================================================================
// TerrainEroder — the main system
// ============================================================================

class TerrainEroder {
public:
    explicit TerrainEroder(const ErosionConfig& config = {})
        : config_(config), thermal_(config), hydraulic_(config) {}

    const ErosionConfig& config() const { return config_; }
    void setConfig(const ErosionConfig& c) {
        config_ = c;
        thermal_.setConfig(c);
        hydraulic_.setConfig(c);
    }

    // Apply erosion to a heightmap.
    // Modifies the heightmap in place.
    ErosionStats erode(ErosionHeightMap& heightMap) {
        ErosionStats stats;

        float slopeBefore = heightMap.avgSlope();

        for (int iter = 0; iter < config_.iterations; ++iter) {
            // Thermal erosion.
            if (config_.enableThermal) {
                for (int t = 0; t < config_.thermalIterations; ++t) {
                    float change = thermal_.erode(heightMap);
                    stats.thermalPasses++;
                    stats.totalSedimentMoved += change;
                    stats.maxHeightChange = std::max(stats.maxHeightChange, change);
                }
            }

            // Hydraulic erosion.
            if (config_.enableHydraulic) {
                for (int h = 0; h < config_.hydraulicIterations; ++h) {
                    float sediment = hydraulic_.erode(heightMap);
                    stats.hydraulicPasses++;
                    stats.totalSedimentMoved += sediment;
                    stats.particlesSimulated += config_.particleCount;
                    stats.maxHeightChange = std::max(stats.maxHeightChange, sediment);
                }
            }

            stats.iterations++;
        }

        float slopeAfter = heightMap.avgSlope();
        stats.avgSlopeBefore = slopeBefore;
        stats.avgSlopeAfter = slopeAfter;
        stats.heightChange = slopeAfter - slopeBefore;

        return stats;
    }

    // Apply erosion to a copy of the heightmap, returning the result.
    ErosionStats erodeCopy(const ErosionHeightMap& heightMap,
                           ErosionHeightMap& outEroded) {
        outEroded = heightMap.copy();
        return erode(outEroded);
    }

    // Get the thermal eroder.
    const ThermalEroder& thermalEroder() const { return thermal_; }

    // Get the hydraulic eroder.
    const HydraulicEroder& hydraulicEroder() const { return hydraulic_; }

private:
    ErosionConfig config_;
    ThermalEroder thermal_;
    HydraulicEroder hydraulic_;
};

} // namespace fm
