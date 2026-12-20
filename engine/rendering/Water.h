// ============================================================================
// FM Engine — Water / Ocean Wave Simulation System (Step 28q)
// ----------------------------------------------------------------------------
// A Gerstner-wave-based water surface simulation. Gerstner waves (also
// called "Stokes waves" or "QATM" — quasi-analytical texture mapping)
// produce realistic ocean surfaces by displacing the water plane both
// vertically (height) and horizontally (choppiness). The sum of multiple
// waves with different directions, wavelengths, amplitudes, and phases
// creates a realistic, time-animated ocean surface.
//
//   * WaveSpec — a single Gerstner wave: direction, wavelength,
//     amplitude, steepness, phase, speed.
//   * WaterConfig — system configuration: wave count, steepness,
//     chop, max height, normal computation method.
//   * WaterSurface — the main system: evaluates the sum of Gerstner
//     waves at a world position and time, returning the displaced
//     position, height, surface normal, and tangent vectors.
//   * WaterGrid — samples the water surface over a grid for rendering
//     or physics (height field extraction).
//   * WaterStats — simulation statistics (wave count, sample count).
//
// The Gerstner wave model:
//   For each wave with direction D (normalized), wavelength L,
//   amplitude A, angular frequency w = 2*pi/L, speed S, phase P:
//
//     theta = dot(D, x, z) * w - S * t + P
//     dh    = A * sin(theta)
//     dx    = -A * steepness * D.x * cos(theta)
//     dz    = -A * steepness * D.z * cos(theta)
//
//   Final displacement: X = x + sum(dx), Y = sum(dh), Z = z + sum(dz)
//   Surface normal from partial derivatives of height.
//
// Ported from standard Gerstner wave techniques (MIT licensed refs).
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
// WaveSpec — a single Gerstner wave definition
// ============================================================================

struct WaveSpec {
    Vec3 direction{1.0f, 0.0f, 0.0f};  // wave direction (XZ plane, normalized)
    float wavelength = 10.0f;          // wavelength in meters
    float amplitude = 1.0f;            // wave height amplitude in meters
    float steepness = 1.0f;            // chop steepness [0, 1]
    float phase = 0.0f;                // initial phase offset
    float speed = 1.0f;                // wave propagation speed (m/s)

    // Compute the angular frequency from wavelength.
    float angularFrequency() const {
        return 2.0f * 3.14159265359f / wavelength;
    }
};

// ============================================================================
// WaterConfig — system configuration
// ============================================================================

struct WaterConfig {
    int maxWaves = 4;                  // maximum number of waves
    float globalSteepness = 1.0f;      // global steepness multiplier
    float timeScale = 1.0f;            // global time scale
    bool computeNormals = true;        // compute surface normals
    bool computeDisplacement = true;   // apply horizontal displacement
    bool enableChop = true;            // enable horizontal chop
    float minWavelength = 0.5f;        // minimum allowed wavelength
    float maxWavelength = 200.0f;      // maximum allowed wavelength
    float maxWaveHeight = 50.0f;       // maximum expected wave height
};

// ============================================================================
// WaterStats — simulation statistics
// ============================================================================

struct WaterStats {
    int waveCount = 0;          // number of active waves
    int sampleCount = 0;        // number of surface evaluations
    float maxHeight = 0.0f;     // maximum height observed
    float minHeight = 0.0f;     // minimum height observed
    float lastHeight = 0.0f;    // last evaluated height
};

// ============================================================================
// WaterSurface — Gerstner wave water simulation
// ============================================================================

class WaterSurface {
public:
    explicit WaterSurface(const WaterConfig& config = {})
        : config_(config) {}

    // ---- Config ----
    const WaterConfig& config() const { return config_; }
    void setConfig(const WaterConfig& c) { config_ = c; }

    // ---- Waves ----
    int addWave(const WaveSpec& wave) {
        if (static_cast<int>(waves_.size()) >= config_.maxWaves)
            return -1;
        waves_.push_back(wave);
        stats_.waveCount = static_cast<int>(waves_.size());
        return static_cast<int>(waves_.size()) - 1;
    }

    void removeWave(int index) {
        if (index >= 0 && index < static_cast<int>(waves_.size())) {
            waves_.erase(waves_.begin() + index);
            stats_.waveCount = static_cast<int>(waves_.size());
        }
    }

    void clearWaves() {
        waves_.clear();
        stats_.waveCount = 0;
    }

    const std::vector<WaveSpec>& waves() const { return waves_; }
    WaveSpec& wave(int index) { return waves_[index]; }
    const WaveSpec& wave(int index) const { return waves_[index]; }
    int waveCount() const { return static_cast<int>(waves_.size()); }

    // ---- Time ----
    void setTime(float t) { time_ = t; }
    float time() const { return time_; }

    // ---- Evaluation ----
    // Evaluate the water surface at world position (x, z) at the current
    // time. Returns the displaced position and surface normal.
    //
    // displaced: the actual water surface position (with Gerstner displacement)
    // height:    the water height at (x, z)
    // normal:    the surface normal (unnormalized if computeNormals is false)
    void evaluate(float x, float z, Vec3& displaced, float& height,
                  Vec3& normal) const {
        displaced = Vec3(x, 0.0f, z);
        height = 0.0f;
        normal = Vec3(0.0f, 1.0f, 0.0f);

        float dhdx = 0.0f;
        float dhdz = 0.0f;

        float t = time_ * config_.timeScale;

        for (const auto& w : waves_) {
            float wlen = w.wavelength;
            if (wlen < config_.minWavelength || wlen > config_.maxWavelength)
                continue;

            float w_ = w.angularFrequency();
            float dirX = w.direction.x;
            float dirZ = w.direction.z;

            // Normalize direction (XZ plane only).
            float dirLen = std::sqrt(dirX * dirX + dirZ * dirZ);
            if (dirLen < 0.001f) {
                dirX = 1.0f;
                dirZ = 0.0f;
            } else {
                dirX /= dirLen;
                dirZ /= dirLen;
            }

            float theta = (dirX * x + dirZ * z) * w_ - w.speed * t + w.phase;
            float sinTheta = std::sin(theta);
            float cosTheta = std::cos(theta);

            float amp = w.amplitude;
            float steep = w.steepness * config_.globalSteepness;

            // Vertical displacement.
            height += amp * sinTheta;

            // Horizontal displacement (chop).
            if (config_.computeDisplacement && config_.enableChop) {
                displaced.x -= amp * steep * dirX * cosTheta;
                displaced.z -= amp * steep * dirZ * cosTheta;
            }

            // Partial derivatives for normal computation.
            if (config_.computeNormals) {
                dhdx += amp * w_ * dirX * cosTheta;
                dhdz += amp * w_ * dirZ * cosTheta;
            }
        }

        displaced.y = height;

        if (config_.computeNormals) {
            // Surface normal from partial derivatives of height.
            // The surface is defined by y = f(x, z), so:
            //   normal = normalize(-df/dx, 1, -df/dz)
            normal = Vec3(-dhdx, 1.0f, -dhdz);
            float len = std::sqrt(normal.x * normal.x +
                                  normal.y * normal.y +
                                  normal.z * normal.z);
            if (len > 0.001f) {
                normal.x /= len;
                normal.y /= len;
                normal.z /= len;
            }
        }

        // Update stats.
        if (height > stats_.maxHeight)
            stats_.maxHeight = height;
        if (height < stats_.minHeight)
            stats_.minHeight = height;
        stats_.lastHeight = height;
        stats_.sampleCount++;
    }

    // Convenience: evaluate and return just the height.
    float heightAt(float x, float z) const {
        Vec3 disp;
        float h;
        Vec3 n;
        evaluate(x, z, disp, h, n);
        return h;
    }

    // Convenience: evaluate and return the displaced position.
    Vec3 positionAt(float x, float z) const {
        Vec3 disp;
        float h;
        Vec3 n;
        evaluate(x, z, disp, h, n);
        return disp;
    }

    // Convenience: evaluate and return the surface normal.
    Vec3 normalAt(float x, float z) const {
        Vec3 disp;
        float h;
        Vec3 n;
        evaluate(x, z, disp, h, n);
        return n;
    }

    // ---- Grid sampling ----
    // Sample the water surface over a rectangular grid.
    // Returns a flat vector of [x, y, z, nx, ny, nz] per vertex.
    // Grid has (gridWidth+1) * (gridHeight+1) vertices.
    std::vector<float> sampleGrid(float originX, float originZ,
                                  float width, float height,
                                  int gridWidth, int gridHeight) const {
        std::vector<float> result;
        float stepX = gridWidth > 0 ? width / gridWidth : 0.0f;
        float stepZ = gridHeight > 0 ? height / gridHeight : 0.0f;

        result.reserve(static_cast<std::size_t>(gridWidth + 1) *
                       (gridHeight + 1) * 6);

        for (int j = 0; j <= gridHeight; ++j) {
            for (int i = 0; i <= gridWidth; ++i) {
                float x = originX + i * stepX;
                float z = originZ + j * stepZ;

                Vec3 disp;
                float h;
                Vec3 n;
                evaluate(x, z, disp, h, n);

                result.push_back(disp.x);
                result.push_back(disp.y);
                result.push_back(disp.z);
                result.push_back(n.x);
                result.push_back(n.y);
                result.push_back(n.z);
            }
        }
        return result;
    }

    // ---- Height field (for physics / collision) ----
    // Sample a 1D height field along a line or a 2D grid of heights.
    std::vector<float> sampleHeights(float originX, float originZ,
                                     float width, float height,
                                     int gridWidth, int gridHeight) const {
        std::vector<float> heights;
        float stepX = gridWidth > 0 ? width / gridWidth : 0.0f;
        float stepZ = gridHeight > 0 ? height / gridHeight : 0.0f;

        heights.reserve(static_cast<std::size_t>(gridWidth + 1) *
                        (gridHeight + 1));

        for (int j = 0; j <= gridHeight; ++j) {
            for (int i = 0; i <= gridWidth; ++i) {
                float x = originX + i * stepX;
                float z = originZ + j * stepZ;
                heights.push_back(heightAt(x, z));
            }
        }
        return heights;
    }

    // ---- Wave helpers ----
    // Compute the total wave height range (sum of all amplitudes).
    float totalAmplitude() const {
        float total = 0.0f;
        for (const auto& w : waves_)
            total += w.amplitude * config_.globalSteepness;
        return total;
    }

    // Compute the wave height at a specific time without changing
    // the system's time. (Useful for comparing wave states.)
    float heightAtTime(float x, float z, float t) const {
        float savedTime = time_;
        time_ = t / config_.timeScale;
        float h = heightAt(x, z);
        time_ = savedTime;
        return h;
    }

    // Reset stats.
    void resetStats() {
        stats_.sampleCount = 0;
        stats_.maxHeight = 0.0f;
        stats_.minHeight = 0.0f;
        stats_.lastHeight = 0.0f;
    }

    // ---- Stats ----
    const WaterStats& stats() const { return stats_; }

    // ---- Presets ----
    // Create a calm ocean with gentle, long waves.
    void setCalmOcean() {
        waves_.clear();
        WaveSpec w1;
        w1.direction = Vec3(1.0f, 0.0f, 0.0f);
        w1.wavelength = 50.0f;
        w1.amplitude = 0.5f;
        w1.steepness = 0.3f;
        w1.speed = 5.0f;
        waves_.push_back(w1);

        WaveSpec w2;
        w2.direction = Vec3(0.5f, 0.0f, 0.866f);
        w2.wavelength = 30.0f;
        w2.amplitude = 0.3f;
        w2.steepness = 0.2f;
        w2.speed = 4.0f;
        waves_.push_back(w2);

        stats_.waveCount = static_cast<int>(waves_.size());
    }

    // Create a stormy ocean with large, choppy waves.
    void setStormyOcean() {
        waves_.clear();
        WaveSpec w1;
        w1.direction = Vec3(1.0f, 0.0f, 0.0f);
        w1.wavelength = 30.0f;
        w1.amplitude = 4.0f;
        w1.steepness = 0.8f;
        w1.speed = 8.0f;
        waves_.push_back(w1);

        WaveSpec w2;
        w2.direction = Vec3(0.7f, 0.0f, 0.714f);
        w2.wavelength = 20.0f;
        w2.amplitude = 3.0f;
        w2.steepness = 0.7f;
        w2.speed = 7.0f;
        waves_.push_back(w2);

        WaveSpec w3;
        w3.direction = Vec3(-0.3f, 0.0f, 0.954f);
        w3.wavelength = 15.0f;
        w3.amplitude = 2.0f;
        w3.steepness = 0.6f;
        w3.speed = 6.0f;
        waves_.push_back(w3);

        WaveSpec w4;
        w4.direction = Vec3(-0.8f, 0.0f, 0.6f);
        w4.wavelength = 10.0f;
        w4.amplitude = 1.5f;
        w4.steepness = 0.5f;
        w4.speed = 5.0f;
        waves_.push_back(w4);

        stats_.waveCount = static_cast<int>(waves_.size());
    }

    // Create a small ripple / pond with short waves.
    void setPond() {
        waves_.clear();
        WaveSpec w1;
        w1.direction = Vec3(1.0f, 0.0f, 0.0f);
        w1.wavelength = 5.0f;
        w1.amplitude = 0.1f;
        w1.steepness = 0.2f;
        w1.speed = 1.0f;
        waves_.push_back(w1);

        WaveSpec w2;
        w2.direction = Vec3(0.0f, 0.0f, 1.0f);
        w2.wavelength = 3.0f;
        w2.amplitude = 0.05f;
        w2.steepness = 0.1f;
        w2.speed = 0.8f;
        waves_.push_back(w2);

        stats_.waveCount = static_cast<int>(waves_.size());
    }

private:
    WaterConfig config_;
    mutable WaterStats stats_;
    std::vector<WaveSpec> waves_;
    mutable float time_ = 0.0f;
};

} // namespace fm
