// ============================================================================
// FM Engine — Depth of Field System (Step 29c)
// ----------------------------------------------------------------------------
// Depth of field (DOF) blurs the background and foreground based on
// the camera's focus distance, simulating a real camera's limited depth
// of field. The system uses a depth buffer to determine which pixels
// are in focus, and applies a bokeh-style blur to out-of-focus pixels.
//
//   * DOFConfig — system configuration: focus distance, focus range,
//     max blur, sample count, bokeh shape, near/far blur.
//   * DOFInput — per-pixel inputs: color, depth, screen position.
//   * DOFResult — the blurred color result with focus info.
//   * ColorBuffer2D — a 2D color buffer for DOF sampling.
//   * DOFRenderer — the main renderer: computes the circle of confusion,
//     generates blur samples (hexagonal bokeh), and applies blur to
//     the color buffer.
//
// Pipeline:
//   1. For each pixel, compute the circle of confusion (CoC) from
//      the depth and the focus distance.
//   2. If the CoC is below a threshold, the pixel is in focus — no blur.
//   3. If the CoC is above the threshold, generate bokeh samples
//      along a hexagonal ring.
//   4. Sample the color buffer at the sample positions and accumulate.
//   5. The blurred color is a weighted average of the samples.
//
// Ported from standard depth of field techniques (MIT licensed refs).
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
// DOFConfig — system configuration
// ============================================================================

struct DOFConfig {
    float focusDistance = 10.0f;    // focus distance (world units)
    float focusRange = 2.0f;        // acceptable focus range (world units)
    float maxBlur = 1.0f;           // maximum blur radius (pixels)
    int sampleCount = 16;           // samples per blur ring
    float nearBlurStart = 0.0f;     // depth at which near blur starts
    float farBlurStart = 0.0f;      // depth at which far blur starts (0 = auto)
    float cocThreshold = 0.01f;     // CoC threshold for blur
    bool useHexagonalBokeh = true;  // use hexagonal bokeh shape
    bool enableNearBlur = true;     // blur near-focus pixels
    bool enableFarBlur = true;      // blur far-focus pixels
    bool enabled = true;            // enable depth of field

    // Bokeh parameters.
    float bokehScale = 1.0f;        // bokeh ring scale
    float bokehSoftness = 0.5f;     // bokeh edge softness [0, 1]
    float bokehWeight = 1.0f;       // overall bokeh weight
};

// ============================================================================
// DOFInput — per-pixel inputs
// ============================================================================

struct DOFInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float depth = 0.0f;             // pixel depth (0 = near, 1 = far)
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
    float worldDepth = 0.0f;        // world-space depth (for focus)
};

// ============================================================================
// DOFResult — blurred color result
// ============================================================================

struct DOFResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // blurred color
    float coc = 0.0f;               // circle of confusion
    float blurAmount = 0.0f;        // blur amount applied
    int sampleCount = 0;            // number of samples used
    bool inFocus = false;           // pixel is in focus (no blur)
    bool valid = false;             // result is valid
};

// ============================================================================
// ColorBuffer2D — a 2D color buffer for DOF sampling
// ============================================================================

class ColorBuffer2D {
public:
    ColorBuffer2D() = default;

    explicit ColorBuffer2D(int width, int height) {
        resize(width, height);
    }

    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        pixels_.assign(static_cast<std::size_t>(width) * height, Vec3(0, 0, 0));
    }

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t size() const { return pixels_.size(); }

    void setPixel(int x, int y, const Vec3& color) {
        if (x >= 0 && x < width_ && y >= 0 && y < height_) {
            pixels_[static_cast<std::size_t>(y) * width_ + x] = color;
        }
    }

    Vec3 getPixel(int x, int y) const {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) return Vec3(0, 0, 0);
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Sample with bilinear interpolation.
    Vec3 sampleBilinear(float x, float y) const {
        float fx = x - std::floor(x);
        float fy = y - std::floor(y);

        int x0 = static_cast<int>(std::floor(x));
        int y0 = static_cast<int>(std::floor(y));
        int x1 = x0 + 1;
        int y1 = y0 + 1;

        x0 = std::max(0, std::min(width_ - 1, x0));
        x1 = std::max(0, std::min(width_ - 1, x1));
        y0 = std::max(0, std::min(height_ - 1, y0));
        y1 = std::max(0, std::min(height_ - 1, y1));

        Vec3 c00 = pixels_[static_cast<std::size_t>(y0) * width_ + x0];
        Vec3 c10 = pixels_[static_cast<std::size_t>(y0) * width_ + x1];
        Vec3 c01 = pixels_[static_cast<std::size_t>(y1) * width_ + x0];
        Vec3 c11 = pixels_[static_cast<std::size_t>(y1) * width_ + x1];

        Vec3 top = Vec3(
            c00.x + (c10.x - c00.x) * fx,
            c00.y + (c10.y - c00.y) * fx,
            c00.z + (c10.z - c00.z) * fx);
        Vec3 bot = Vec3(
            c01.x + (c11.x - c01.x) * fx,
            c01.y + (c11.y - c01.y) * fx,
            c01.z + (c11.z - c01.z) * fx);

        return Vec3(
            top.x + (bot.x - top.x) * fy,
            top.y + (bot.y - top.y) * fy,
            top.z + (bot.z - top.z) * fy);
    }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<Vec3> pixels_;
};

// ============================================================================
// DOFRenderer — the main depth of field renderer
// ============================================================================

class DOFRenderer {
public:
    explicit DOFRenderer(const DOFConfig& config = {})
        : config_(config) {}

    const DOFConfig& config() const { return config_; }
    void setConfig(const DOFConfig& c) { config_ = c; }

    // Compute the circle of confusion for a pixel.
    // The CoC measures how out-of-focus a pixel is. A larger CoC
    // means more blur.
    //
    // depth: normalized depth (0 = near, 1 = far).
    // worldDepth: world-space depth for focus calculation.
    static float computeCoC(float depth, float worldDepth,
                             const DOFConfig& config) {
        (void)depth;
        if (!config.enabled) return 0.0f;

        // Compute the distance from the focus plane.
        float focusDist = std::fabs(worldDepth - config.focusDistance);

        // If within the focus range, no blur.
        if (focusDist <= config.focusRange) return 0.0f;

        // Compute the CoC proportional to the distance from focus.
        // Far objects get blurred more (typical camera behavior).
        float coc = (focusDist - config.focusRange) /
                    std::max(1.0f, config.focusDistance);

        // Clamp to max blur.
        coc = std::min(coc, config.maxBlur);

        // Apply threshold.
        if (coc < config.cocThreshold) return 0.0f;

        return coc;
    }

    // Check if a pixel is in focus.
    static bool isInFocus(float depth, float worldDepth,
                          const DOFConfig& config) {
        (void)depth;
        if (!config.enabled) return true;
        return computeCoC(depth, worldDepth, config) < config.cocThreshold;
    }

    // Generate bokeh sample positions for a given blur radius.
    // Uses a hexagonal ring (or circular ring if useHexagonalBokeh is false).
    std::vector<Vec2> generateBokehSamples(float blurRadius,
                                            int sampleCount) const {
        std::vector<Vec2> samples;

        if (blurRadius < config_.cocThreshold || sampleCount <= 0) {
            return samples;  // no blur needed
        }

        if (!config_.useHexagonalBokeh) {
            // Circular ring.
            for (int i = 0; i < sampleCount; ++i) {
                float angle = 2.0f * 3.14159265f * i / sampleCount;
                samples.push_back(Vec2(
                    std::cos(angle) * blurRadius,
                    std::sin(angle) * blurRadius));
            }
            return samples;
        }

        // Hexagonal ring: 6 main points with subdivisions.
        int pointsPerSide = std::max(1, sampleCount / 6);
        int totalPoints = 6 * pointsPerSide;

        for (int i = 0; i < totalPoints; ++i) {
            float angle = 2.0f * 3.14159265f * i / totalPoints;
            // Add slight variation for hexagonal shape.
            float r = blurRadius * (1.0f + 0.1f * std::sin(angle * 3.0f));
            samples.push_back(Vec2(
                std::cos(angle) * r,
                std::sin(angle) * r));
        }

        return samples;
    }

    // Compute the blur weight for a sample based on its distance
    // from the center (Gaussian-like falloff).
    static float computeSampleWeight(float dist, float blurRadius,
                                      float softness) {
        if (dist < 0.001f) return 1.0f;
        float t = dist / blurRadius;
        // Reciprocal falloff: never goes to zero, keeps edge samples weighted.
        float falloff = 1.0f / (1.0f + t * t);
        // Softness blends toward more uniform weights.
        return falloff + softness * (1.0f - falloff) * 0.5f;
    }

    // Apply depth of field blur to a single pixel.
    // colorBuffer: the source color buffer to sample from.
    DOFResult applyBlur(int x, int y, const DOFInput& input,
                        const ColorBuffer2D& colorBuffer) const {
        DOFResult result;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.inFocus = true;
            result.valid = true;
            return result;
        }

        // Compute the circle of confusion.
        result.coc = computeCoC(input.depth, input.worldDepth, config_);

        if (result.coc < config_.cocThreshold) {
            // In focus — no blur.
            result.color = input.color;
            result.inFocus = true;
            result.blurAmount = 0.0f;
            result.sampleCount = 0;
            result.valid = true;
            return result;
        }

        // Out of focus — apply blur.
        result.inFocus = false;
        result.blurAmount = result.coc * config_.bokehWeight;

        // Generate bokeh samples.
        std::vector<Vec2> samples = generateBokehSamples(result.blurAmount, config_.sampleCount);

        if (samples.empty()) {
            result.color = input.color;
            result.valid = true;
            return result;
        }

        // Accumulate color from samples.
        Vec3 accumColor(0.0f, 0.0f, 0.0f);
        float totalWeight = 0.0f;
        int sampleCount = 0;

        for (const auto& sample : samples) {
            float sx = x + sample.x;
            float sy = y + sample.y;

            float weight = computeSampleWeight(
                std::sqrt(sample.x * sample.x + sample.y * sample.y),
                result.blurAmount, config_.bokehSoftness);

            Vec3 sampleColor = colorBuffer.sampleBilinear(sx, sy);

            accumColor.x += sampleColor.x * weight;
            accumColor.y += sampleColor.y * weight;
            accumColor.z += sampleColor.z * weight;
            totalWeight += weight;
            sampleCount++;
        }

        if (totalWeight > 0.0f) {
            result.color = Vec3(
                accumColor.x / totalWeight,
                accumColor.y / totalWeight,
                accumColor.z / totalWeight);
        } else {
            result.color = input.color;
        }

        result.sampleCount = sampleCount;
        result.valid = true;
        return result;
    }

    // Apply DOF to the entire buffer.
    void applyToBuffer(const std::vector<DOFInput>& inputs,
                       const ColorBuffer2D& colorBuffer,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            DOFResult result = applyBlur(
                static_cast<int>(inputs[i].screenX),
                static_cast<int>(inputs[i].screenY),
                inputs[i], colorBuffer);
            outColors[i] = result.color;
        }
    }

    // Get the focus distance.
    float focusDistance() const { return config_.focusDistance; }

    // Set the focus distance.
    void setFocusDistance(float dist) { config_.focusDistance = dist; }

    // Get the blur radius for a given CoC.
    static float getBlurRadius(float coc, const DOFConfig& config) {
        return coc * config.maxBlur * config.bokehScale;
    }

    // Check if near blur should be applied.
    static bool shouldBlurNear(float worldDepth, const DOFConfig& config) {
        if (!config.enabled || !config.enableNearBlur) return false;
        return worldDepth < config.focusDistance - config.focusRange;
    }

    // Check if far blur should be applied.
    static bool shouldBlurFar(float worldDepth, const DOFConfig& config) {
        if (!config.enabled || !config.enableFarBlur) return false;
        return worldDepth > config.focusDistance + config.focusRange;
    }

private:
    DOFConfig config_;
};

} // namespace fm
