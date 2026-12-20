// ============================================================================
// FM Engine — Sepia Tone System (Step 29l)
// ----------------------------------------------------------------------------
// Sepia converts colors to a warm brownish tone reminiscent of old
// photographs. The system applies a color matrix transformation that
// maps each input channel to a weighted combination of all channels,
// producing the characteristic warm, desaturated look. Multiple sepia
// presets are supported, and the amount can be blended with the
// original color for partial sepia effects.
//
//   * SepiaConfig — system configuration: amount, preset, weights,
//     enabled.
//   * SepiaInput — per-pixel inputs: color, screen position.
//   * SepiaResult — the sepia-toned color result with metadata.
//   * SepiaRenderer — the main system applying sepia transformations.
//
// Pipeline:
//   1. Select the sepia weight matrix (preset or custom).
//   2. For each channel, compute the output as a weighted sum of
//      input channels.
//   3. If amount < 1.0, blend between original and sepia.
//   4. Output the sepia-toned color.
//
// Ported from standard sepia tone techniques (MIT licensed).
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
// SepiaPreset — built-in sepia weight presets
// ============================================================================

enum class SepiaPreset {
    Classic,    // Classic sepia (0.393 R + 0.769 G + 0.189 B for R channel)
    Warm,       // Warmer sepia with more red
    Cool,       // Cooler sepia with more blue
    Light,      // Lighter, more subtle sepia
    Dark        // Darker, more pronounced sepia
};

// ============================================================================
// SepiaConfig — system configuration
// ============================================================================

struct SepiaConfig {
    SepiaPreset preset = SepiaPreset::Classic;  // sepia preset
    float amount = 1.0f;            // sepia amount [0, 1]
    float rR = 0.393f;              // red channel: red weight
    float rG = 0.769f;              // red channel: green weight
    float rB = 0.189f;              // red channel: blue weight
    float gR = 0.349f;              // green channel: red weight
    float gG = 0.686f;              // green channel: green weight
    float gB = 0.168f;              // green channel: blue weight
    float bR = 0.272f;              // blue channel: red weight
    float bG = 0.534f;              // blue channel: green weight
    float bB = 0.131f;              // blue channel: blue weight
    bool enabled = true;            // enable sepia
};

// ============================================================================
// SepiaInput — per-pixel inputs
// ============================================================================

struct SepiaInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// SepiaResult — sepia-toned color result
// ============================================================================

struct SepiaResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // sepia-toned color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    Vec3 fullSepia{0.0f, 0.0f, 0.0f};  // full sepia color (before blend)
    float amount = 0.0f;            // amount applied
    bool valid = false;             // result is valid
};

// ============================================================================
// SepiaRenderer — the main sepia tone system
// ============================================================================

class SepiaRenderer {
public:
    explicit SepiaRenderer(const SepiaConfig& config = {})
        : config_(config) {}

    const SepiaConfig& config() const { return config_; }
    void setConfig(const SepiaConfig& c) { config_ = c; }

    // Apply the preset weights to the config.
    static void applyPreset(SepiaConfig& config, SepiaPreset preset) {
        switch (preset) {
            case SepiaPreset::Classic:
                config.rR = 0.393f; config.rG = 0.769f; config.rB = 0.189f;
                config.gR = 0.349f; config.gG = 0.686f; config.gB = 0.168f;
                config.bR = 0.272f; config.bG = 0.534f; config.bB = 0.131f;
                break;
            case SepiaPreset::Warm:
                config.rR = 0.500f; config.rG = 0.650f; config.rB = 0.100f;
                config.gR = 0.400f; config.gG = 0.550f; config.gB = 0.080f;
                config.bR = 0.300f; config.bG = 0.400f; config.bB = 0.050f;
                break;
            case SepiaPreset::Cool:
                config.rR = 0.300f; config.rG = 0.700f; config.rB = 0.250f;
                config.gR = 0.250f; config.gG = 0.600f; config.gB = 0.200f;
                config.bR = 0.200f; config.bG = 0.500f; config.bB = 0.180f;
                break;
            case SepiaPreset::Light:
                config.rR = 0.250f; config.rG = 0.500f; config.rB = 0.150f;
                config.gR = 0.220f; config.gG = 0.450f; config.gB = 0.130f;
                config.bR = 0.180f; config.bG = 0.380f; config.bB = 0.110f;
                break;
            case SepiaPreset::Dark:
                config.rR = 0.600f; config.rG = 0.900f; config.rB = 0.250f;
                config.gR = 0.500f; config.gG = 0.800f; config.gB = 0.200f;
                config.bR = 0.400f; config.bG = 0.650f; config.bB = 0.150f;
                break;
        }
    }

    // Compute the full sepia color for a given input color.
    // Uses the weight matrix: output.R = rR*R + rG*G + rB*B, etc.
    static Vec3 computeSepia(const Vec3& color,
                              const SepiaConfig& config) {
        float r = config.rR * color.x + config.rG * color.y + config.rB * color.z;
        float g = config.gR * color.x + config.gG * color.y + config.gB * color.z;
        float b = config.bR * color.x + config.bG * color.y + config.bB * color.z;
        return Vec3(r, g, b);
    }

    // Apply sepia with blending: amount = 1.0 = full sepia,
    // amount = 0.0 = original.
    static Vec3 applySepia(const Vec3& color,
                            const SepiaConfig& config) {
        if (!config.enabled) return color;

        Vec3 sepia = computeSepia(color, config);
        float amount = std::max(0.0f, std::min(1.0f, config.amount));

        return Vec3(
            color.x + (sepia.x - color.x) * amount,
            color.y + (sepia.y - color.y) * amount,
            color.z + (sepia.z - color.z) * amount);
    }

    // Clamp a color to [0, 1].
    static Vec3 clampColor(const Vec3& color) {
        return Vec3(
            std::max(0.0f, std::min(1.0f, color.x)),
            std::max(0.0f, std::min(1.0f, color.y)),
            std::max(0.0f, std::min(1.0f, color.z)));
    }

    // Compute the sepia result for a single pixel.
    SepiaResult computePixel(const SepiaInput& input) const {
        SepiaResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.fullSepia = computeSepia(input.color, config_);
            result.amount = 0.0f;
            result.valid = true;
            return result;
        }

        result.fullSepia = computeSepia(input.color, config_);
        result.color = applySepia(input.color, config_);
        // Clamp to valid range (sepia weights can produce values > 1).
        result.color = clampColor(result.color);
        result.amount = config_.amount;
        result.valid = true;
        return result;
    }

    // Apply sepia to the entire buffer.
    void applyToBuffer(const std::vector<SepiaInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            SepiaResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // Get the sepia amount.
    float amount() const { return config_.amount; }

    // Set the sepia amount.
    void setAmount(float a) { config_.amount = a; }

    // Get the current preset.
    SepiaPreset preset() const { return config_.preset; }

    // Set the preset (also updates weights).
    void setPreset(SepiaPreset p) {
        config_.preset = p;
        applyPreset(config_, p);
    }

    // Check if enabled.
    bool isEnabled() const { return config_.enabled; }

    // Set enabled.
    void setEnabled(bool e) { config_.enabled = e; }

private:
    SepiaConfig config_;
};

} // namespace fm
