// ============================================================================
// FM Engine — Screen Space Ambient Occlusion System (Step 29p)
// ----------------------------------------------------------------------------
// SSAO approximates indirect lighting occlusion by sampling the depth
// buffer around each pixel. The algorithm compares the depth of each
// sample against the pixel's depth: samples that are significantly
// closer (occluders) contribute to the occlusion value, reducing the
// ambient light reaching the surface. This produces the soft, natural
// contact shadows that every AAA game engine uses for realism.
//
//   * SSAOConfig — radius, bias, sample count, modes, enabled.
//   * SSAOInput — per-pixel inputs: color, depth, normal, screen pos.
//   * SSAOResult — the occlusion-modulated color with metadata.
//   * SSAORenderer — the main system computing SSAO.
//
// Pipeline:
//   1. For each pixel, generate sample directions (hemisphere or
//      random-disk).
//   2. Sample depth buffer at each direction offset.
//   3. Compare sample depth to pixel depth with bias.
//   4. Accumulate occlusion factors and average.
//   5. Modulate the pixel color by the occlusion factor.
//
// Ported from standard SSAO techniques (Mitchell et al., McGuire,
// and common GPU game-engine implementations) — MIT licensed.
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
// SSAOMethod — sampling method
// ============================================================================

enum class SSAOMethod {
    Hemisphere,  // Hemisphere sampling: directions above the normal plane
    RandomDisk,  // Random disk sampling: directions in a disk around normal
    Grid         // Grid-based sampling: uniform grid in screen space
};

// ============================================================================
// SSAOConfig — system configuration
// ============================================================================

struct SSAOConfig {
    float radius = 0.5f;         // sampling radius (normalized) [0.01, 2.0]
    float bias = 0.025f;         // depth bias to avoid self-occlusion [0.0, 0.5]
    int sampleCount = 16;        // number of samples [4, 64]
    SSAOMethod method = SSAOMethod::Hemisphere;  // sampling method
    float intensity = 1.0f;      // occlusion intensity multiplier [0.0, 2.0]
    bool useBilinear = true;     // use bilinear depth sampling
    bool enabled = true;         // enable SSAO
};

// ============================================================================
// SSAOInput — per-pixel inputs
// ============================================================================

struct SSAOInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    Vec3 normal{0.0f, 0.0f, 1.0f};  // surface normal (screen space or world)
    float depth = 0.0f;             // pixel depth [0, 1] (1 = far)
    float screenX = 0.0f;           // pixel screen position x (integer pixel coords)
    float screenY = 0.0f;           // pixel screen position y (integer pixel coords)
    int textureWidth = 1;           // depth buffer width
    int textureHeight = 1;          // depth buffer height
    std::vector<float> depthBuffer; // full depth buffer (row-major, [0,1] range)
};

// ============================================================================
// SSAOResult — SSAO result
// ============================================================================

struct SSAOResult {
    Vec3 color{0.0f, 0.0f, 0.0f};      // occlusion-modulated color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    float occlusion = 0.0f;          // occlusion factor [0, 1] (1 = fully occluded)
    float ambient = 1.0f;            // ambient light after occlusion (1 - occlusion * intensity)
    int samplesTested = 0;           // number of samples tested
    int samplesOccluded = 0;         // number of occluded samples
    float occlusionSum = 0.0f;       // sum of occlusion values
    bool valid = false;              // result is valid
};

// ============================================================================
// SSAORenderer — the main SSAO system
// ============================================================================

class SSAORenderer {
public:
    explicit SSAORenderer(const SSAOConfig& config = {})
        : config_(config) {}

    const SSAOConfig& config() const { return config_; }
    void setConfig(const SSAOConfig& c) { config_ = c; }

    // Clamp the sample count to the valid range [4, 64].
    static int clampSampleCount(int count) {
        if (count < 4) return 4;
        if (count > 64) return 64;
        return count;
    }

    // Clamp radius to the valid range.
    static float clampRadius(float r) {
        return std::max(0.01f, std::min(2.0f, r));
    }

    // Clamp bias to the valid range.
    static float clampBias(float b) {
        return std::max(0.0f, std::min(0.5f, b));
    }

    // Clamp intensity to the valid range.
    static float clampIntensity(float i) {
        return std::max(0.0f, std::min(2.0f, i));
    }

    // Generate a normalized sample direction for hemisphere sampling.
    // Returns a direction with positive y (above the plane).
    static Vec3 hemisphereDirection(int sampleIndex, int sampleCount) {
        // Distribute samples evenly across the upper hemisphere (phi in [0, 90deg]).
        float phi = (sampleIndex + 0.5f) / sampleCount * 3.14159265f * 0.5f;
        float theta = 3.14159265f * (1.0f + std::sqrt(5.0f)) * sampleIndex;
        return Vec3(
            std::sin(phi) * std::cos(theta),
            std::cos(phi),
            std::sin(phi) * std::sin(theta)
        );
    }

    // Generate a normalized sample direction for random-disk sampling.
    // Returns a direction perpendicular to the surface (in screen space).
    static Vec3 randomDiskDirection(int sampleIndex, int sampleCount) {
        // Deterministic pseudo-random directions in a disk.
        float angle = 2.0f * 3.14159265f * static_cast<float>(sampleIndex) / sampleCount;
        float radius = std::sqrt(static_cast<float>(sampleIndex + 0.5f) / sampleCount);
        return Vec3(radius * std::cos(angle), radius * std::sin(angle), 1.0f);
    }

    // Sample the depth buffer at a given pixel coordinate with optional
    // bilinear interpolation.
    static float sampleDepth(const SSAOInput& input,
                             float pixelX, float pixelY,
                             bool useBilinear) {
        int w = input.textureWidth;
        int h = input.textureHeight;

        // Clamp to texture bounds.
        float px = std::max(0.0f, std::min(static_cast<float>(w - 1), pixelX));
        float py = std::max(0.0f, std::min(static_cast<float>(h - 1), pixelY));

        if (!useBilinear || w < 2 || h < 2) {
            int ix = static_cast<int>(std::floor(px + 0.5f));
            int iy = static_cast<int>(std::floor(py + 0.5f));
            ix = std::max(0, std::min(w - 1, ix));
            iy = std::max(0, std::min(h - 1, iy));
            return input.depthBuffer[iy * w + ix];
        }

        // Bilinear interpolation.
        int x0 = static_cast<int>(std::floor(px));
        int y0 = static_cast<int>(std::floor(py));
        x0 = std::max(0, std::min(w - 2, x0));
        y0 = std::max(0, std::min(h - 2, y0));
        float fx = px - x0;
        float fy = py - y0;

        float d00 = input.depthBuffer[y0 * w + x0];
        float d10 = input.depthBuffer[y0 * w + x0 + 1];
        float d01 = input.depthBuffer[(y0 + 1) * w + x0];
        float d11 = input.depthBuffer[(y0 + 1) * w + x0 + 1];

        float d0 = d00 * (1.0f - fx) + d10 * fx;
        float d1 = d01 * (1.0f - fx) + d11 * fx;
        return d0 * (1.0f - fy) + d1 * fy;
    }

    // Compute the occlusion for a single pixel.
    SSAOResult computePixel(const SSAOInput& input) const {
        SSAOResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.occlusion = 0.0f;
            result.ambient = 1.0f;
            result.valid = true;
            return result;
        }

        int samples = clampSampleCount(config_.sampleCount);
        float radius = clampRadius(config_.radius);
        float bias = clampBias(config_.bias);

        result.samplesTested = samples;
        result.samplesOccluded = 0;
        result.occlusionSum = 0.0f;

        // Get the center pixel depth.
        float centerDepth = input.depth;

        // Generate sample offsets based on the method.
        float occlusionTotal = 0.0f;

        for (int i = 0; i < samples; ++i) {
            Vec3 dir;
            if (config_.method == SSAOMethod::Hemisphere) {
                dir = hemisphereDirection(i, samples);
            } else if (config_.method == SSAOMethod::RandomDisk) {
                dir = randomDiskDirection(i, samples);
            } else { // Grid
                // Grid-based: distribute samples in a square grid.
                int gridSize = static_cast<int>(std::ceil(std::sqrt(samples)));
                int gx = i % gridSize;
                int gy = i / gridSize;
                float gxNorm = (gx + 0.5f) / gridSize - 0.5f;
                float gyNorm = (gy + 0.5f) / gridSize - 0.5f;
                dir = Vec3(gxNorm, gyNorm, 1.0f);
            }

            // Compute the sample position in screen space.
            float offsetX = dir.x * radius;
            float offsetY = dir.y * radius;

            // Sample depth at the offset position.
            float sampleX = input.screenX + offsetX;
            float sampleY = input.screenY + offsetY;
            float sampledDepth = sampleDepth(input, sampleX, sampleY,
                                              config_.useBilinear);

            // Compute occlusion: how much closer the sample is.
            float depthDiff = centerDepth - sampledDepth;

            // If the sample is significantly closer, it occludes.
            // Apply bias to avoid self-occlusion.
            float occlusion = 0.0f;
            if (depthDiff > bias) {
                occlusion = std::min(1.0f, depthDiff / radius);
                result.samplesOccluded++;
            }

            occlusionTotal += occlusion;
        }

        // Average the occlusion.
        result.occlusion = occlusionTotal / static_cast<float>(samples);

        // Apply intensity.
        float ambient = 1.0f - result.occlusion * config_.intensity;
        result.ambient = std::max(0.0f, std::min(1.0f, ambient));

        // Modulate the color.
        result.color = Vec3(
            input.color.x * result.ambient,
            input.color.y * result.ambient,
            input.color.z * result.ambient
        );

        result.occlusionSum = occlusionTotal;
        result.valid = true;
        return result;
    }

    // Apply SSAO to the entire buffer.
    void applyToBuffer(const std::vector<SSAOInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            SSAOResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // ---- Config accessors ----
    float radius() const { return config_.radius; }
    float bias() const { return config_.bias; }
    int sampleCount() const { return config_.sampleCount; }
    SSAOMethod method() const { return config_.method; }
    float intensity() const { return config_.intensity; }
    bool useBilinear() const { return config_.useBilinear; }
    bool isEnabled() const { return config_.enabled; }

    void setRadius(float r) { config_.radius = clampRadius(r); }
    void setBias(float b) { config_.bias = clampBias(b); }
    void setSampleCount(int c) { config_.sampleCount = clampSampleCount(c); }
    void setMethod(SSAOMethod m) { config_.method = m; }
    void setIntensity(float i) { config_.intensity = clampIntensity(i); }
    void setUseBilinear(bool b) { config_.useBilinear = b; }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    SSAOConfig config_;
};

} // namespace fm
