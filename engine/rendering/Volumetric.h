// ============================================================================
// FM Engine — Volumetric Lighting / Raymarched Volumetric Fog (Step 28r)
// ----------------------------------------------------------------------------
// A volumetric fog and light scattering system based on raymarching
// through a 3D density field. Each ray through the volume accumulates
// light with Beer-Lambert extinction and in-scattering, producing
// realistic god rays, atmospheric scattering, and volumetric clouds.
//
//   * VolumetricConfig — system configuration: density, scattering
//     coefficient, absorption, phase function, raymarch steps, step size.
//   * PhaseFunction — angular scattering distribution (Henyey-Greenstein,
//     Isotropic, Rayleigh, Mie).
//   * VolumetricDensityField — a 3D density field for the volume.
//     Supports uniform density, procedural noise-based density (FBM),
//     and height-based density (for clouds).
//   * VolumetricRay — a ray through the volume (origin, direction).
//   * VolumetricSample — accumulated result of raymarching a ray.
//   * VolumetricRenderer — raymarches rays through the density field,
//     accumulating scattered light with extinction (Beer-Lambert).
//   * VolumetricLight — a directional light source for in-scattering.
//   * VolumetricStats — raymarch statistics.
//
// The raymarching algorithm:
//   For each step along the ray:
//     1. Sample density at the current position.
//     2. Compute extinction = density * (scattering + absorption).
//     3. Compute in-scattering = density * scattering * light * phase.
//     4. Accumulate: result += in_scattering * transmittance.
//     5. Update transmittance *= exp(-extinction * stepSize).
//
// Ported from standard volumetric rendering techniques (MIT licensed).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rendering/Noise.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// PhaseFunction — angular scattering distribution
// ============================================================================

enum class PhaseFunctionType {
    Isotropic,    // uniform scattering in all directions
    Rayleigh,     // forward/backward symmetric, small particles
    Mie,          // forward-biased, larger particles (clouds, fog)
    HenyeyGreenstein  // configurable forward/backward bias (g parameter)
};

struct PhaseFunction {
    PhaseFunctionType type = PhaseFunctionType::HenyeyGreenstein;
    float g = 0.5f;  // Henyey-Greenstein asymmetry parameter
    // g > 0 = forward scattering, g < 0 = backward, g = 0 = isotropic

    // Compute the phase function value for a given angle between the
    // light direction and the view direction. Returns [0, 1]-ish.
    float evaluate(const Vec3& lightDir, const Vec3& viewDir) const {
        float cosTheta = lightDir.x * viewDir.x +
                         lightDir.y * viewDir.y +
                         lightDir.z * viewDir.z;
        cosTheta = std::clamp(cosTheta, -1.0f, 1.0f);

        switch (type) {
            case PhaseFunctionType::Isotropic:
                return 1.0f / (4.0f * 3.14159265359f);

            case PhaseFunctionType::Rayleigh: {
                // Rayleigh phase: (3/16*pi) * (1 + cos^2(theta))
                return (3.0f / (16.0f * 3.14159265359f)) *
                       (1.0f + cosTheta * cosTheta);
            }

            case PhaseFunctionType::Mie: {
                // Mie phase (simplified): forward-biased.
                // g = 0.76 typical for fog/clouds.
                float g2 = g * g;
                float g2c = g2 * cosTheta;
                float denom = 1.0f - 2.0f * g2c + g2;
                if (denom < 0.001f) denom = 0.001f;
                return (1.0f - g2) / (4.0f * 3.14159265359f * denom * denom * denom);
            }

            case PhaseFunctionType::HenyeyGreenstein:
            default: {
                // HG phase: (1-g^2) / (4*pi * (1 + g^2 - 2g*cos)^(3/2))
                float g2 = g * g;
                float g2c = g2 - 2.0f * g * cosTheta;
                float denom = 1.0f + g2c;
                float denomSqrt = std::sqrt(denom);
                if (denomSqrt < 0.001f) denomSqrt = 0.001f;
                float denomPow = denom * denomSqrt;
                return (1.0f - g2) /
                       (4.0f * 3.14159265359f * denomPow);
            }
        }
    }
};

// ============================================================================
// VolumetricConfig — system configuration
// ============================================================================

struct VolumetricConfig {
    float density = 0.1f;            // base density of the volume
    float scattering = 0.8f;         // scattering coefficient [0, 1]
    float absorption = 0.0f;         // absorption coefficient [0, 1]
    int maxSteps = 32;               // maximum raymarch steps per ray
    float maxDistance = 100.0f;      // maximum ray march distance
    float stepSize = 1.0f;           // step size (smaller = more accurate)
    bool enableMultipleScattering = false;  // approximate multiple scattering
    float multipleScatteringWeight = 0.2f; // weight for 2nd-order scattering
    float densityFalloff = 0.0f;     // distance-based density falloff
    float noiseScale = 0.05f;        // noise scale for procedural density
    int noiseOctaves = 4;            // FBM octaves for procedural density
    uint32_t noiseSeed = 42;         // seed for deterministic noise
    bool enableNoise = false;        // use procedural noise density
    float cloudHeight = 0.0f;       // height for cloud density layer (0 = disabled)
    float cloudThickness = 5.0f;     // vertical thickness of cloud layer
    PhaseFunction phase;              // phase function for scattering
};

// ============================================================================
// VolumetricLight — directional light for in-scattering
// ============================================================================

struct VolumetricLight {
    Vec3 direction{0.0f, -1.0f, 0.0f};  // direction light travels (toward scene)
    Vec3 color{1.0f, 1.0f, 0.9f};      // light color
    float intensity = 1.0f;            // light intensity
};

// ============================================================================
// VolumetricStats — raymarch statistics
// ============================================================================

struct VolumetricStats {
    int rayCount = 0;           // number of rays marched
    int totalSteps = 0;         // total steps across all rays
    float maxTransmittance = 0.0f;  // maximum transmittance observed
    float minTransmittance = 1.0f;  // minimum transmittance observed
    float maxScatteredLight = 0.0f; // maximum scattered light observed
};

// ============================================================================
// VolumetricDensityField — 3D density field
// ============================================================================

class VolumetricDensityField {
public:
    explicit VolumetricDensityField(const VolumetricConfig& config = {})
        : config_(config) {}

    const VolumetricConfig& config() const { return config_; }
    void setConfig(const VolumetricConfig& c) { config_ = c; }

    // Sample the density at a 3D position. Returns [0, inf) — 0 = empty,
    // higher = denser.
    float sample(float x, float y, float z) const {
        float density;
        if (config_.enableNoise) {
            // Procedural FBM density.
            float n = noise::fbm3D(
                x * config_.noiseScale,
                y * config_.noiseScale,
                z * config_.noiseScale,
                config_.noiseOctaves,
                config_.noiseSeed);
            // Map noise [0,1] to density.
            density = config_.density * (0.5f + n * 0.5f);
        } else {
            // Uniform density.
            density = config_.density;
        }

        // Cloud layer: density falls off outside the cloud band.
        if (config_.cloudHeight > 0.0f) {
            float distFromCloud = std::abs(y - config_.cloudHeight);
            float falloff = 1.0f -
                std::clamp(distFromCloud / config_.cloudThickness,
                           0.0f, 1.0f);
            density *= falloff * falloff;
        }

        // Distance falloff from origin.
        if (config_.densityFalloff > 0.0f) {
            float dist = std::sqrt(x * x + y * y + z * z);
            density *= std::exp(-config_.densityFalloff * dist);
        }

        return density;
    }

    // Sample density along a ray at a specific distance from the origin.
    float sampleAlongRay(const Vec3& origin, const Vec3& dir,
                         float distance) const {
        Vec3 pos = origin + dir * distance;
        return sample(pos.x, pos.y, pos.z);
    }

    // Get the total extinction coefficient (scattering + absorption).
    float extinctionCoefficient() const {
        return config_.scattering + config_.absorption;
    }

    // Check if a position is inside the cloud layer.
    bool isInCloudLayer(float y) const {
        if (config_.cloudHeight <= 0.0f)
            return true;
        return std::abs(y - config_.cloudHeight) < config_.cloudThickness;
    }

private:
    VolumetricConfig config_;
};

// ============================================================================
// VolumetricRay — a ray through the volume
// ============================================================================

struct VolumetricRay {
    Vec3 origin{0.0f, 0.0f, 0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f};
    float maxDistance = 100.0f;

    // Get the position at a distance along the ray.
    Vec3 positionAt(float distance) const {
        return origin + direction * distance;
    }
};

// ============================================================================
// VolumetricSample — accumulated result of raymarching
// ============================================================================

struct VolumetricSample {
    Vec3 scatteredLight{0.0f, 0.0f, 0.0f};  // accumulated in-scattered light
    float transmittance = 1.0f;             // remaining transmittance (Beer-Lambert)
    int steps = 0;                          // number of steps taken
    bool hitDensity = false;               // whether any density was encountered
};

// ============================================================================
// VolumetricRenderer — raymarches rays through the density field
// ============================================================================

class VolumetricRenderer {
public:
    explicit VolumetricRenderer(const VolumetricConfig& config = {})
        : config_(config),
          density_(config),
          stats_() {}

    const VolumetricConfig& config() const { return config_; }
    void setConfig(const VolumetricConfig& c) {
        config_ = c;
        density_.setConfig(c);
    }

    const VolumetricDensityField& density() const { return density_; }

    // Set the light source for in-scattering.
    void setLight(const VolumetricLight& light) { light_ = light; }
    const VolumetricLight& light() const { return light_; }

    // Raymarch a single ray through the volume.
    // Returns the accumulated scattered light and transmittance.
    VolumetricSample marchRay(const VolumetricRay& ray) {
        VolumetricSample result;
        float t = 0.0f;
        float stepSize = config_.stepSize;
        float maxT = std::min(ray.maxDistance, config_.maxDistance);

        float transmittance = 1.0f;
        Vec3 viewDir = ray.direction;
        float viewLen = std::sqrt(viewDir.x * viewDir.x +
                                  viewDir.y * viewDir.y +
                                  viewDir.z * viewDir.z);
        if (viewLen > 0.001f) {
            viewDir = viewDir / viewLen;
        }

        Vec3 lightDir = light_.direction;
        float lightLen = std::sqrt(lightDir.x * lightDir.x +
                                   lightDir.y * lightDir.y +
                                   lightDir.z * lightDir.z);
        if (lightLen > 0.001f) {
            lightDir = lightDir / lightLen;
        }

        for (int step = 0; step < config_.maxSteps; ++step) {
            // Get position at current distance.
            Vec3 pos = ray.positionAt(t);

            // Sample density.
            float density = density_.sample(pos.x, pos.y, pos.z);

            if (density > 0.0f) {
                result.hitDensity = true;

                // Beer-Lambert extinction.
                float extinction = density * density_.extinctionCoefficient();
                float transmittanceStep =
                    std::exp(-extinction * stepSize);

                // In-scattering at this point.
                // phase(lightDir, viewDir) gives angular distribution.
                float phase = config_.phase.evaluate(lightDir, viewDir);

                Vec3 inScatter = light_.color * light_.intensity *
                                 density * config_.scattering *
                                 phase * stepSize;

                // Accumulate with current transmittance.
                result.scatteredLight =
                    result.scatteredLight + inScatter * transmittance;

                // Update transmittance.
                transmittance *= transmittanceStep;

                // Multiple scattering approximation (2nd order).
                if (config_.enableMultipleScattering && transmittance > 0.001f) {
                    Vec3 secondScatter = inScatter *
                        config_.multipleScatteringWeight * transmittance;
                    result.scatteredLight =
                        result.scatteredLight + secondScatter;
                }
            }

            t += stepSize;
            if (t >= maxT)
                break;
        }

        result.transmittance = transmittance;
        result.steps = static_cast<int>(std::ceil(std::min(t, maxT) / stepSize));

        // Update stats.
        stats_.rayCount++;
        stats_.totalSteps += result.steps;
        if (transmittance > stats_.maxTransmittance)
            stats_.maxTransmittance = transmittance;
        if (transmittance < stats_.minTransmittance)
            stats_.minTransmittance = transmittance;

        float maxLum = std::max(result.scatteredLight.x,
                               std::max(result.scatteredLight.y,
                                        result.scatteredLight.z));
        if (maxLum > stats_.maxScatteredLight)
            stats_.maxScatteredLight = maxLum;

        return result;
    }

    // Raymarch multiple rays and return the results.
    std::vector<VolumetricSample> marchRays(
        const std::vector<VolumetricRay>& rays) {
        std::vector<VolumetricSample> results;
        results.reserve(rays.size());
        for (const auto& ray : rays) {
            results.push_back(marchRay(ray));
        }
        return results;
    }

    // Raymarch a grid of rays (e.g., for a screen-space quad).
    // Returns a flat vector of [r, g, b, transmittance] per ray.
    std::vector<float> marchGrid(const Vec3& origin, const Vec3& right,
                                 const Vec3& up, int gridWidth,
                                 int gridHeight, float spacing) const {
        std::vector<float> results;
        results.reserve(static_cast<std::size_t>(gridWidth) *
                        gridHeight * 4);

        for (int j = 0; j < gridHeight; ++j) {
            for (int i = 0; i < gridWidth; ++i) {
                Vec3 offset = right * (i * spacing - (gridWidth - 1) * spacing * 0.5f)
                            + up * (j * spacing - (gridHeight - 1) * spacing * 0.5f);
                VolumetricRay ray;
                ray.origin = origin + offset;
                ray.direction = light_.direction;  // march toward light
                ray.maxDistance = config_.maxDistance;

                VolumetricSample sample = const_cast<VolumetricRenderer*>(this)
                    ->marchRay(ray);

                results.push_back(sample.scatteredLight.x);
                results.push_back(sample.scatteredLight.y);
                results.push_back(sample.scatteredLight.z);
                results.push_back(sample.transmittance);
            }
        }
        return results;
    }

    // Compute the transmittance (Beer-Lambert) through a uniform density
    // over a given distance. Useful for testing and quick estimates.
    float computeTransmittance(float density, float distance) const {
        float extinction = density * density_.extinctionCoefficient();
        return std::exp(-extinction * distance);
    }

    // Reset stats.
    void resetStats() {
        stats_.rayCount = 0;
        stats_.totalSteps = 0;
        stats_.maxTransmittance = 0.0f;
        stats_.minTransmittance = 1.0f;
        stats_.maxScatteredLight = 0.0f;
    }

    const VolumetricStats& stats() const { return stats_; }

private:
    VolumetricConfig config_;
    VolumetricDensityField density_;
    VolumetricLight light_;
    VolumetricStats stats_;
};

} // namespace fm
