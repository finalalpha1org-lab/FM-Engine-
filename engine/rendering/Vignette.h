// ============================================================================
// FM Engine — Vignette System (Step 29g)
// ----------------------------------------------------------------------------
// Vignette darkens the edges of an image to simulate the natural light
// falloff of a camera lens. The system computes a radial falloff from the
// center of the image and multiplies the color by that falloff, producing
// a smooth darkening at the corners and edges while keeping the center
// unaffected.
//
//   * VignetteConfig — system configuration: intensity, radius, falloff,
//     center offset, color tint, inner/outer bounds.
//   * VignetteInput — per-pixel inputs: color, screen position.
//   * VignetteResult — the vignetted color result with metadata.
//   * VignetteRenderer — the main system computing radial falloff and
//     applying it to the color buffer.
//
// Pipeline:
//   1. For each pixel, compute the normalized distance from the center.
//   2. Compute the radial falloff (smoothstep between inner and outer).
//   3. Multiply the color by the falloff (and optional tint).
//   4. The output is the vignetted color.
//
// Ported from standard vignette post-processing techniques (MIT licensed).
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
// VignetteConfig — system configuration
// ============================================================================

struct VignetteConfig {
    float intensity = 0.5f;         // vignette strength [0, 1]
    float radius = 0.7f;            // vignette radius (normalized)
    float falloff = 2.0f;           // falloff exponent (smoothness)
    float centerX = 0.5f;           // vignette center x (normalized)
    float centerY = 0.5f;           // vignette center y (normalized)
    float innerStart = 0.0f;        // inner bound where vignette starts
    float outerEnd = 1.0f;          // outer bound where vignette is full
    Vec3 tintColor{1.0f, 1.0f, 1.0f};  // color tint multiplied in
    bool enabled = true;            // enable vignette
    bool useSmoothFalloff = true;   // use smoothstep falloff
};

// ============================================================================
// VignetteInput — per-pixel inputs
// ============================================================================

struct VignetteInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
    float normalizedX = 0.0f;       // normalized position x (0..1)
    float normalizedY = 0.0f;       // normalized position y (0..1)
};

// ============================================================================
// VignetteResult — vignetted color result
// ============================================================================

struct VignetteResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // vignetted color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    float falloff = 1.0f;           // falloff multiplier applied
    float radialDistance = 0.0f;    // radial distance from center
    bool valid = false;             // result is valid
};

// ============================================================================
// VignetteRenderer — the main vignette system
// ============================================================================

class VignetteRenderer {
public:
    explicit VignetteRenderer(const VignetteConfig& config = {})
        : config_(config) {}

    const VignetteConfig& config() const { return config_; }
    void setConfig(const VignetteConfig& c) { config_ = c; }

    // Compute the normalized offset from the vignette center.
    // Returns (dx, dy) in normalized coordinates.
    static Vec2 computeOffset(float nx, float ny,
                              float cx, float cy) {
        return Vec2(nx - cx, ny - cy);
    }

    // Compute the radial distance from the center, normalized to [0, 1].
    // The maximum distance is the diagonal of the image.
    static float computeRadialDistance(float dx, float dy) {
        // Diagonal half-length: sqrt(0.5^2 + 0.5^2) = sqrt(0.5) ≈ 0.707
        float maxDist = std::sqrt(0.5f);
        float dist = std::sqrt(dx * dx + dy * dy);
        return std::min(dist / maxDist, 1.0f);
    }

    // Compute the vignette falloff at a given normalized radial distance.
    // Returns a value in [0, 1]: 1 = no darkening (center), 0 = full
    // darkening (edges).
    static float computeFalloff(float radialDist,
                                 const VignetteConfig& config) {
        if (!config.enabled) return 1.0f;

        // Map radial distance to the [innerStart, outerEnd] range.
        float t = (radialDist - config.innerStart) /
                  std::max(0.001f, config.outerEnd - config.innerStart);
        t = std::max(0.0f, std::min(1.0f, t));

        // Compute the falloff (0 = full dark, 1 = no darkening).
        float falloff;
        if (config.useSmoothFalloff) {
            // Smoothstep: smooth transition.
            falloff = 1.0f - t * t * (3.0f - 2.0f * t);
        } else {
            // Linear falloff.
            falloff = 1.0f - t;
        }

        // Apply intensity: the final multiplier blends between 1.0 (no
        // vignette) and the computed falloff.
        float multiplier = 1.0f - config.intensity * (1.0f - falloff);
        return std::max(0.0f, std::min(1.0f, multiplier));
    }

    // Apply vignette to a single color at a given normalized position.
    static Vec3 applyVignette(const Vec3& color, float radialDist,
                               const VignetteConfig& config) {
        if (!config.enabled) return color;

        float falloff = computeFalloff(radialDist, config);

        return Vec3(
            color.x * falloff * config.tintColor.x,
            color.y * falloff * config.tintColor.y,
            color.z * falloff * config.tintColor.z);
    }

    // Compute the vignette result for a single pixel.
    VignetteResult computePixel(const VignetteInput& input) const {
        VignetteResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.falloff = 1.0f;
            result.radialDistance = 0.0f;
            result.valid = true;
            return result;
        }

        // Compute offset from center.
        Vec2 offset = computeOffset(input.normalizedX, input.normalizedY,
                                    config_.centerX, config_.centerY);

        // Compute radial distance.
        float radialDist = computeRadialDistance(offset.x, offset.y);

        // Compute falloff.
        float falloff = computeFalloff(radialDist, config_);

        // Apply vignette.
        result.color = applyVignette(input.color, radialDist, config_);
        result.falloff = falloff;
        result.radialDistance = radialDist;
        result.valid = true;
        return result;
    }

    // Apply vignette to the entire buffer.
    void applyToBuffer(const std::vector<VignetteInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            VignetteResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // Get the intensity.
    float intensity() const { return config_.intensity; }

    // Set the intensity.
    void setIntensity(float i) { config_.intensity = i; }

    // Get the radius.
    float radius() const { return config_.radius; }

    // Set the radius.
    void setRadius(float r) { config_.radius = r; }

    // Get the falloff exponent.
    float falloff() const { return config_.falloff; }

    // Set the falloff exponent.
    void setFalloff(float f) { config_.falloff = f; }

    // Get the vignette center.
    Vec2 vignetteCenter() const { return Vec2(config_.centerX, config_.centerY); }

    // Set the vignette center.
    void setVignetteCenter(float cx, float cy) {
        config_.centerX = cx;
        config_.centerY = cy;
    }

private:
    VignetteConfig config_;
};

} // namespace fm
