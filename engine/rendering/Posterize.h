// ============================================================================
// FM Engine — Posterize System (Step 29o)
// ----------------------------------------------------------------------------
// Posterize reduces the number of distinct color values in an image by
// quantizing each color channel to a smaller set of discrete levels.
// This produces the classic "poster" look with banding and reduced
// color smoothness, useful for stylized rendering and emulating
// low-bit-depth displays.
//
//   * PosterizeConfig — number of levels per channel, method, enabled.
//   * PosterizeInput — per-pixel inputs: color, screen position.
//   * PosterizeResult — the posterized color with metadata.
//   * PosterizeRenderer — the main system applying posterization.
//
// Pipeline:
//   1. For each channel, scale the [0, 1] range to the number of levels.
//   2. Round to the nearest integer level.
//   3. Scale back to [0, 1] range.
//   4. Output the quantized color.
//
// Supports both per-channel and uniform level quantization, with
// an optional dithering mode to reduce visible banding.
//
// Ported from standard color quantization / posterization techniques
// (MIT licensed).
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
// PosterizeMethod — quantization method
// ============================================================================

enum class PosterizeMethod {
    Nearest,    // Round to nearest level (hard quantization)
    Floor,      // Always round down (floor quantization)
    Dither      // Ordered dithering to reduce visible banding
};

// ============================================================================
// PosterizeConfig — system configuration
// ============================================================================

struct PosterizeConfig {
    int redLevels = 5;          // number of quantization levels for red [2, 1024]
    int greenLevels = 5;        // number of quantization levels for green [2, 1024]
    int blueLevels = 5;         // number of quantization levels for blue [2, 1024]
    PosterizeMethod method = PosterizeMethod::Nearest;  // quantization method
    float ditherStrength = 0.5f;  // dither amplitude [0, 1] (only for Ditner method)
    bool enabled = true;        // enable posterization
};

// ============================================================================
// PosterizeInput — per-pixel inputs
// ============================================================================

struct PosterizeInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// PosterizeResult — posterized result
// ============================================================================

struct PosterizeResult {
    Vec3 color{0.0f, 0.0f, 0.0f};       // posterized color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    int redLevel = 0;                     // quantized red level
    int greenLevel = 0;                   // quantized green level
    int blueLevel = 0;                    // quantized blue level
    float redQuantized = 0.0f;           // quantized red value [0, 1]
    float greenQuantized = 0.0f;         // quantized green value [0, 1]
    float blueQuantized = 0.0f;          // quantized blue value [0, 1]
    float redError = 0.0f;               // quantization error (original - quantized)
    float greenError = 0.0f;             // quantization error
    float blueError = 0.0f;              // quantization error
    bool valid = false;                   // result is valid
};

// ============================================================================
// PosterizeRenderer — the main posterize system
// ============================================================================

class PosterizeRenderer {
public:
    explicit PosterizeRenderer(const PosterizeConfig& config = {})
        : config_(config) {}

    const PosterizeConfig& config() const { return config_; }
    void setConfig(const PosterizeConfig& c) { config_ = c; }

    // Clamp the number of levels to the valid range [2, 1024].
    static int clampLevels(int levels) {
        if (levels < 2) return 2;
        if (levels > 1024) return 1024;
        return levels;
    }

    // Quantize a single channel value to the nearest level.
    // Returns the quantized value in [0, 1].
    static float quantizeNearest(float value, int levels) {
        levels = clampLevels(levels);
        float scaled = value * levels;
        float rounded = std::round(scaled);
        return rounded / levels;
    }

    // Quantize a single channel value using floor (round down / truncate).
    static float quantizeFloor(float value, int levels) {
        levels = clampLevels(levels);
        float scaled = value * levels;
        float floored = std::floor(scaled);
        return floored / levels;
    }

    // 2D Bayer ordered dither matrix for 4x4.
    // Values are in [0, 1], scaled to the requested levels.
    static float bayerDither(int x, int y) {
        // 4x4 Bayer matrix:
        //  0   8   2   10
        //  12  4   14   6
        //  3   11  1   9
        //  15  7   13  5
        static const float bayer[16] = {
             0.0f / 16.0f,  8.0f / 16.0f,  2.0f / 16.0f, 10.0f / 16.0f,
            12.0f / 16.0f,  4.0f / 16.0f, 14.0f / 16.0f,  6.0f / 16.0f,
             3.0f / 16.0f, 11.0f / 16.0f,  1.0f / 16.0f,  9.0f / 16.0f,
            15.0f / 16.0f,  7.0f / 16.0f, 13.0f / 16.0f,  5.0f / 16.0f
        };
        return bayer[(y & 3) * 4 + (x & 3)];
    }

    // Quantize a single channel with ordered dithering.
    // The dither offset is scaled by the dither strength and the
    // inverse of the number of levels.
    static float quantizeDither(float value, int levels,
                                 float ditherStrength,
                                 int pixelX, int pixelY) {
        levels = clampLevels(levels);
        float dither = bayerDither(pixelX, pixelY) * ditherStrength * 2.0f;
        float adjusted = std::max(0.0f, std::min(1.0f, value + dither));
        float scaled = adjusted * levels;
        float rounded = std::round(scaled);
        return rounded / levels;
    }

    // Clamp a value to [0, 1].
    static float clamp01(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Apply posterization to a single pixel.
    PosterizeResult computePixel(const PosterizeInput& input) const {
        PosterizeResult result;
        result.originalColor = input.color;
        result.valid = false;

        int rl = clampLevels(config_.redLevels);
        int gl = clampLevels(config_.greenLevels);
        int bl = clampLevels(config_.blueLevels);

        // Quantize each channel based on the configured method.
        if (config_.method == PosterizeMethod::Nearest) {
            result.redQuantized = quantizeNearest(clamp01(input.color.x), rl);
            result.greenQuantized = quantizeNearest(clamp01(input.color.y), gl);
            result.blueQuantized = quantizeNearest(clamp01(input.color.z), bl);
        } else if (config_.method == PosterizeMethod::Floor) {
            result.redQuantized = quantizeFloor(clamp01(input.color.x), rl);
            result.greenQuantized = quantizeFloor(clamp01(input.color.y), gl);
            result.blueQuantized = quantizeFloor(clamp01(input.color.z), bl);
        } else { // Ditner
            int px = static_cast<int>(std::floor(input.screenX));
            int py = static_cast<int>(std::floor(input.screenY));
            result.redQuantized = quantizeDither(clamp01(input.color.x), rl,
                                                  config_.ditherStrength, px, py);
            result.greenQuantized = quantizeDither(clamp01(input.color.y), gl,
                                                    config_.ditherStrength, px, py);
            result.blueQuantized = quantizeDither(clamp01(input.color.z), bl,
                                                  config_.ditherStrength, px, py);
        }

        // Compute quantized level indices.
        result.redLevel = static_cast<int>(std::round(result.redQuantized * rl));
        result.greenLevel = static_cast<int>(std::round(result.greenQuantized * gl));
        result.blueLevel = static_cast<int>(std::round(result.blueQuantized * bl));

        // Clamp levels to valid range.
        result.redLevel = std::max(0, std::min(rl - 1, result.redLevel));
        result.greenLevel = std::max(0, std::min(gl - 1, result.greenLevel));
        result.blueLevel = std::max(0, std::min(bl - 1, result.blueLevel));

        // Compute quantization errors.
        result.redError = input.color.x - result.redQuantized;
        result.greenError = input.color.y - result.greenQuantized;
        result.blueError = input.color.z - result.blueQuantized;

        // Output color.
        if (!config_.enabled) {
            result.color = input.color;
            result.redQuantized = input.color.x;
            result.greenQuantized = input.color.y;
            result.blueQuantized = input.color.z;
        } else {
            result.color = Vec3(result.redQuantized, result.greenQuantized, result.blueQuantized);
        }

        result.valid = true;
        return result;
    }

    // Apply posterization to the entire buffer.
    void applyToBuffer(const std::vector<PosterizeInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            PosterizeResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // ---- Level accessors ----
    int redLevels() const { return config_.redLevels; }
    int greenLevels() const { return config_.greenLevels; }
    int blueLevels() const { return config_.blueLevels; }
    void setRedLevels(int v) { config_.redLevels = clampLevels(v); }
    void setGreenLevels(int v) { config_.greenLevels = clampLevels(v); }
    void setBlueLevels(int v) { config_.blueLevels = clampLevels(v); }

    // ---- Method accessors ----
    PosterizeMethod method() const { return config_.method; }
    void setMethod(PosterizeMethod m) { config_.method = m; }

    // ---- Dither accessors ----
    float ditherStrength() const { return config_.ditherStrength; }
    void setDitherStrength(float v) {
        config_.ditherStrength = std::max(0.0f, std::min(1.0f, v));
    }

    // ---- Enabled accessor ----
    bool isEnabled() const { return config_.enabled; }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    PosterizeConfig config_;
};

} // namespace fm
