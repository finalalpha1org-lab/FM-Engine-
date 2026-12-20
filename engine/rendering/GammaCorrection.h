// ============================================================================
// FM Engine — Gamma Correction / sRGB System (Step 29h)
// ----------------------------------------------------------------------------
// Gamma correction converts between linear (physically correct) and
// sRGB (display) color spaces. The rendering pipeline works in linear
// space, but displays expect sRGB. This system provides the standard
// sRGB encoding/decoding curves, gamma correction with configurable
// exponents, and a color management pipeline for converting buffers
// between color spaces.
//
//   * GammaConfig — system configuration: gamma value, sRGB enable,
//     working space, epsilon.
//   * GammaInput — per-pixel inputs: color (linear or sRGB), flags.
//   * GammaResult — the converted color with metadata.
//   * GammaConverter — the core converter: linearToSRGB, sRGBToLinear,
//     gammaEncode, gammaDecode, applyToBuffer.
//   * GammaRenderer — the main system orchestrating conversions.
//
// Pipeline:
//   1. Determine input and output color spaces.
//   2. Convert linear to sRGB (or vice versa) using the standard
//      piecewise sRGB transfer function.
//   3. Optionally apply additional gamma correction.
//   4. Output the converted color.
//
// Ported from standard sRGB color management techniques (MIT licensed).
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
// GammaConfig — system configuration
// ============================================================================

struct GammaConfig {
    float gamma = 2.2f;             // gamma value for correction
    bool useSRGB = true;            // use sRGB transfer function
    bool enabled = true;            // enable gamma correction
    float epsilon = 0.0031308f;     // sRGB linear threshold
    float sRGBThreshold = 0.04045f;  // sRGB threshold for encoding
    bool applyPerChannel = true;    // apply conversion per channel
    float displayGamma = 2.2f;      // display gamma
    float encodingGamma = 2.2f;     // encoding gamma
};

// ============================================================================
// GammaInput — per-pixel inputs
// ============================================================================

struct GammaInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // color value (linear or sRGB)
    bool isLinear = true;           // input is in linear space
    bool isSRGB = false;            // input is in sRGB space
    bool convertToSRGB = true;      // convert to sRGB
    bool convertToLinear = false;   // convert to linear
};

// ============================================================================
// GammaResult — converted color result
// ============================================================================

struct GammaResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // converted color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original input color
    float gammaApplied = 1.0f;      // gamma value applied
    bool sRGBApplied = false;       // sRGB transfer was applied
    bool valid = false;             // result is valid
};

// ============================================================================
// GammaConverter — the core color space converter
// ============================================================================

class GammaConverter {
public:
    explicit GammaConverter(const GammaConfig& config = {})
        : config_(config) {}

    const GammaConfig& config() const { return config_; }
    void setConfig(const GammaConfig& c) { config_ = c; }

    // Convert a single linear value to sRGB.
    // Uses the standard piecewise sRGB transfer function:
    //   if c <= 0.0031308: 12.92 * c
    //   else: 1.055 * c^(1/2.4) - 0.055
    static float linearToSRGB(float c) {
        c = std::max(0.0f, c);
        if (c <= 0.0031308f) {
            return c * 12.92f;
        }
        return 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    }

    // Convert a single sRGB value to linear.
    // Inverse of the standard piecewise sRGB transfer function:
    //   if c <= 0.04045: c / 12.92
    //   else: ((c + 0.055) / 1.055)^2.4
    static float sRGBToLinear(float c) {
        c = std::max(0.0f, std::min(1.0f, c));
        if (c <= 0.04045f) {
            return c / 12.92f;
        }
        return std::pow((c + 0.055f) / 1.055f, 2.4f);
    }

    // Apply simple gamma encoding: c^(1/gamma).
    static float gammaEncode(float c, float gamma) {
        c = std::max(0.0f, c);
        if (gamma <= 0.0f) return c;
        return std::pow(c, 1.0f / gamma);
    }

    // Apply simple gamma decoding: c^gamma.
    static float gammaDecode(float c, float gamma) {
        c = std::max(0.0f, c);
        if (gamma <= 0.0f) return c;
        return std::pow(c, gamma);
    }

    // Convert a single channel from linear to sRGB.
    static float convertChannelToSRGB(float c, const GammaConfig& config) {
        if (!config.enabled) return c;

        if (config.useSRGB) {
            return linearToSRGB(c);
        }
        // Fallback: simple gamma encoding.
        return gammaEncode(c, config.gamma);
    }

    // Convert a single channel from sRGB to linear.
    static float convertChannelToLinear(float c, const GammaConfig& config) {
        if (!config.enabled) return c;

        if (config.useSRGB) {
            return sRGBToLinear(c);
        }
        // Fallback: simple gamma decoding.
        return gammaDecode(c, config.gamma);
    }

    // Convert a Vec3 color from linear to sRGB.
    static Vec3 convertLinearToSRGB(const Vec3& color,
                                     const GammaConfig& config) {
        if (!config.enabled || !config.applyPerChannel) {
            // Apply uniform conversion.
            float c = (color.x + color.y + color.z) / 3.0f;
            float converted = convertChannelToSRGB(c, config);
            return Vec3(converted, converted, converted);
        }

        return Vec3(
            convertChannelToSRGB(color.x, config),
            convertChannelToSRGB(color.y, config),
            convertChannelToSRGB(color.z, config));
    }

    // Convert a Vec3 color from sRGB to linear.
    static Vec3 convertSRGBToLinear(const Vec3& color,
                                     const GammaConfig& config) {
        if (!config.enabled || !config.applyPerChannel) {
            float c = (color.x + color.y + color.z) / 3.0f;
            float converted = convertChannelToLinear(c, config);
            return Vec3(converted, converted, converted);
        }

        return Vec3(
            convertChannelToLinear(color.x, config),
            convertChannelToLinear(color.y, config),
            convertChannelToLinear(color.z, config));
    }

    // Convert a color between color spaces based on input flags.
    static Vec3 convertColor(const Vec3& color, const GammaInput& input,
                             const GammaConfig& config) {
        if (!config.enabled) return color;

        if (input.isLinear && input.convertToSRGB) {
            return convertLinearToSRGB(color, config);
        }
        if (input.isSRGB && input.convertToLinear) {
            return convertSRGBToLinear(color, config);
        }
        // If both flags or neither: default to linear -> sRGB.
        if (input.isLinear) {
            return convertLinearToSRGB(color, config);
        }
        return convertSRGBToLinear(color, config);
    }

private:
    GammaConfig config_;
};

// ============================================================================
// GammaRenderer — the main gamma correction system
// ============================================================================

class GammaRenderer {
public:
    explicit GammaRenderer(const GammaConfig& config = {})
        : config_(config), converter_(config) {}

    const GammaConfig& config() const { return config_; }
    void setConfig(const GammaConfig& c) {
        config_ = c;
        converter_.setConfig(c);
    }

    const GammaConverter& converter() const { return converter_; }

    // Compute the gamma correction result for a single pixel.
    GammaResult computePixel(const GammaInput& input) const {
        GammaResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.gammaApplied = 1.0f;
            result.sRGBApplied = false;
            result.valid = true;
            return result;
        }

        result.color = GammaConverter::convertColor(input.color, input, config_);
        result.gammaApplied = config_.gamma;
        result.sRGBApplied = config_.useSRGB;
        result.valid = true;
        return result;
    }

    // Apply gamma correction to the entire buffer.
    void applyToBuffer(const std::vector<GammaInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            GammaResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // Get the gamma value.
    float gamma() const { return config_.gamma; }

    // Set the gamma value.
    void setGamma(float g) { config_.gamma = g; }

    // Check if sRGB is enabled.
    bool isSRGB() const { return config_.useSRGB; }

    // Set sRGB mode.
    void setSRGB(bool s) { config_.useSRGB = s; }

    // Check if enabled.
    bool isEnabled() const { return config_.enabled; }

    // Set enabled.
    void setEnabled(bool e) { config_.enabled = e; }

private:
    GammaConfig config_;
    GammaConverter converter_;
};

} // namespace fm
