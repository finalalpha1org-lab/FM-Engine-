// ============================================================================
// FM Engine — Grayscale / Desaturation System (Step 29k)
// ----------------------------------------------------------------------------
// Grayscale converts colors to gray by removing chrominance (color) while
// preserving luminance (brightness). Desaturation blends between the
// original color and its grayscale version by an adjustable amount.
//
// Multiple methods are supported:
//   * Luminance: weighted average using ITU-R BT.709 luma coefficients.
//   * Average: simple average of R, G, B channels.
//   * Max: takes the maximum channel value.
//   * Min: takes the minimum channel value.
//   * Lightness: average of max and min.
//
//   * GrayscaleConfig — system configuration: method, amount, per-channel
//     weights, enabled.
//   * GrayscaleInput — per-pixel inputs: color, screen position.
//   * GrayscaleResult — the desaturated color result with metadata.
//   * GrayscaleRenderer — the main system applying grayscale/desaturation.
//
// Pipeline:
//   1. Compute the grayscale value using the selected method.
//   2. If amount < 1.0, blend between original and grayscale.
//   3. Output the desaturated color.
//
// Ported from standard grayscale/desaturation techniques (MIT licensed).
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
// GrayscaleMethod — methods for computing grayscale
// ============================================================================

enum class GrayscaleMethod {
    Luminance,    // BT.709 weighted luma (0.2126 R + 0.7152 G + 0.0722 B)
    Average,      // Simple average (R + G + B) / 3
    Max,          // Maximum channel value
    Min,          // Minimum channel value
    Lightness     // (max + min) / 2
};

// ============================================================================
// GrayscaleConfig — system configuration
// ============================================================================

struct GrayscaleConfig {
    GrayscaleMethod method = GrayscaleMethod::Luminance;  // grayscale method
    float amount = 1.0f;            // desaturation amount [0, 1]
    float redWeight = 0.2126f;      // red weight (for luminance method)
    float greenWeight = 0.7152f;    // green weight (for luminance method)
    float blueWeight = 0.0722f;     // blue weight (for luminance method)
    bool enabled = true;            // enable grayscale/desaturation
};

// ============================================================================
// GrayscaleInput — per-pixel inputs
// ============================================================================

struct GrayscaleInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// GrayscaleResult — desaturated color result
// ============================================================================

struct GrayscaleResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // desaturated color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    float grayValue = 0.0f;         // computed grayscale value
    float desaturationAmount = 0.0f;  // amount applied
    bool valid = false;             // result is valid
};

// ============================================================================
// GrayscaleRenderer — the main grayscale/desaturation system
// ============================================================================

class GrayscaleRenderer {
public:
    explicit GrayscaleRenderer(const GrayscaleConfig& config = {})
        : config_(config) {}

    const GrayscaleConfig& config() const { return config_; }
    void setConfig(const GrayscaleConfig& c) { config_ = c; }

    // Compute the grayscale value of a color using the selected method.
    static float computeGrayValue(const Vec3& color,
                                   const GrayscaleConfig& config) {
        switch (config.method) {
            case GrayscaleMethod::Luminance:
                return config.redWeight * color.x +
                       config.greenWeight * color.y +
                       config.blueWeight * color.z;
            case GrayscaleMethod::Average:
                return (color.x + color.y + color.z) / 3.0f;
            case GrayscaleMethod::Max:
                return std::max(color.x, std::max(color.y, color.z));
            case GrayscaleMethod::Min:
                return std::min(color.x, std::min(color.y, color.z));
            case GrayscaleMethod::Lightness:
                return (std::max(color.x, std::max(color.y, color.z)) +
                        std::min(color.x, std::min(color.y, color.z))) / 2.0f;
        }
        return (color.x + color.y + color.z) / 3.0f;
    }

    // Compute the grayscale color (all channels = gray value).
    static Vec3 computeGrayscaleColor(const Vec3& color,
                                       const GrayscaleConfig& config) {
        float g = computeGrayValue(color, config);
        return Vec3(g, g, g);
    }

    // Apply desaturation: blend between original and grayscale.
    // amount = 1.0: full grayscale.
    // amount = 0.0: original color.
    static Vec3 applyDesaturation(const Vec3& color,
                                   const GrayscaleConfig& config) {
        if (!config.enabled) return color;

        Vec3 gray = computeGrayscaleColor(color, config);
        float amount = std::max(0.0f, std::min(1.0f, config.amount));

        return Vec3(
            color.x + (gray.x - color.x) * amount,
            color.y + (gray.y - color.y) * amount,
            color.z + (gray.z - color.z) * amount);
    }

    // Compute the grayscale result for a single pixel.
    GrayscaleResult computePixel(const GrayscaleInput& input) const {
        GrayscaleResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.grayValue = computeGrayValue(input.color, config_);
            result.desaturationAmount = 0.0f;
            result.valid = true;
            return result;
        }

        result.grayValue = computeGrayValue(input.color, config_);
        result.color = applyDesaturation(input.color, config_);
        result.desaturationAmount = config_.amount;
        result.valid = true;
        return result;
    }

    // Apply grayscale/desaturation to the entire buffer.
    void applyToBuffer(const std::vector<GrayscaleInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            GrayscaleResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // Get the desaturation amount.
    float amount() const { return config_.amount; }

    // Set the desaturation amount.
    void setAmount(float a) { config_.amount = a; }

    // Get the grayscale method.
    GrayscaleMethod method() const { return config_.method; }

    // Set the grayscale method.
    void setMethod(GrayscaleMethod m) { config_.method = m; }

    // Check if enabled.
    bool isEnabled() const { return config_.enabled; }

    // Set enabled.
    void setEnabled(bool e) { config_.enabled = e; }

private:
    GrayscaleConfig config_;
};

} // namespace fm
