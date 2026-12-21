// ============================================================================
// FM Engine — Color Balance System (Step 29n)
// ----------------------------------------------------------------------------
// Color balance adjusts the gain of the red, green, and blue color
// channels independently. The adjustment is applied per-pixel with
// tone-range weighting: shadows, midtones, and highlights each have
// their own set of per-channel gains, and the effective gain is
// computed by blending between adjacent tone ranges based on the
// pixel's luminance.
//
// This is the standard technique used in AAA game engines (Godot,
// Unity, Unreal) for color grading and white balance correction.
//
//   * ColorBalanceConfig — per-channel gains for shadows/midtones/
//     highlights, tone range boundaries, enabled.
//   * ColorBalanceInput — per-pixel inputs: color, screen position.
//   * ColorBalanceResult — the color-balanced color with metadata.
//   * ColorBalanceRenderer — the main system applying color balance.
//
// Pipeline:
//   1. Compute pixel luminance (BT.709).
//   2. Determine tone range weights (shadow/midtone/highlight blend).
//   3. Blend per-channel gains across tone ranges.
//   4. Apply blended gains to the color.
//
// Ported from standard color balance / white balance techniques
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
// ColorBalanceConfig — system configuration
// ============================================================================

struct ColorBalanceConfig {
    // ---- Per-channel gains [0, 2] (1.0 = no change) ----
    // Shadows (dark tones)
    float redShadow = 1.0f;
    float greenShadow = 1.0f;
    float blueShadow = 1.0f;

    // Midtones (mid-range tones)
    float redMidtone = 1.0f;
    float greenMidtone = 1.0f;
    float blueMidtone = 1.0f;

    // Highlights (bright tones)
    float redHighlight = 1.0f;
    float greenHighlight = 1.0f;
    float blueHighlight = 1.0f;

    // ---- Tone range boundaries [0, 1] ----
    float shadowToMidtone = 0.25f;  // luminance below this = pure shadow
    float midtoneToHighlight = 0.75f;  // luminance above this = pure highlight

    bool enabled = true;           // enable color balance
};

// ============================================================================
// ColorBalanceInput — per-pixel inputs
// ============================================================================

struct ColorBalanceInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// ColorBalanceResult — color-balanced result
// ============================================================================

struct ColorBalanceResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // color-balanced color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    Vec3 shadowGain{1.0f, 1.0f, 1.0f};     // shadow-range gains
    Vec3 midtoneGain{1.0f, 1.0f, 1.0f};    // midtone-range gains
    Vec3 highlightGain{1.0f, 1.0f, 1.0f};  // highlight-range gains
    Vec3 effectiveGain{1.0f, 1.0f, 1.0f};  // blended gains applied
    float luminance = 0.0f;          // pixel luminance
    float shadowWeight = 0.0f;       // shadow tone weight [0, 1]
    float midtoneWeight = 0.0f;      // midtone tone weight [0, 1]
    float highlightWeight = 0.0f;    // highlight tone weight [0, 1]
    bool valid = false;              // result is valid
};

// ============================================================================
// ColorBalanceRenderer — the main color balance system
// ============================================================================

class ColorBalanceRenderer {
public:
    explicit ColorBalanceRenderer(const ColorBalanceConfig& config = {})
        : config_(config) {}

    const ColorBalanceConfig& config() const { return config_; }
    void setConfig(const ColorBalanceConfig& c) { config_ = c; }

    // Compute luminance using BT.709 weights.
    static float computeLuminance(const Vec3& color) {
        return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
    }

    // Compute tone range weights for a given luminance.
    // Returns Vec3(shadow, midtone, highlight) weights, all in [0, 1]
    // and summing to 1.0.
    //
    // The shadow weight transitions from 1.0 (at luminance=0) to 0.0
    // (at luminance=shadowToMid). The highlight weight transitions
    // from 0.0 (at luminance=midToHi) to 1.0 (at luminance=1). The
    // midtone weight is the remainder, reaching 1.0 across the full
    // [shadowToMid, midToHi] range.
    static Vec3 computeToneWeights(float luminance,
                                   float shadowToMid,
                                   float midToHi) {
        float shadow = 0.0f;
        float highlight = 0.0f;

        // Shadow weight: 1.0 at luminance=0, 0.0 at luminance=shadowToMid.
        if (shadowToMid > 0.001f) {
            shadow = 1.0f - luminance / shadowToMid;
            shadow = std::max(0.0f, std::min(1.0f, shadow));
        }

        // Highlight weight: 0.0 at luminance=midToHi, 1.0 at luminance=1.
        if (midToHi < 0.999f) {
            highlight = (luminance - midToHi) / (1.0f - midToHi);
            highlight = std::max(0.0f, std::min(1.0f, highlight));
        }

        // Midtone weight is the remainder.
        float midtone = 1.0f - shadow - highlight;
        midtone = std::max(0.0f, std::min(1.0f, midtone));

        return Vec3(shadow, midtone, highlight);
    }

    // Blend per-channel gains across tone ranges using weights.
    static Vec3 blendGains(const Vec3& shadowGain,
                           const Vec3& midtoneGain,
                           const Vec3& highlightGain,
                           const Vec3& weights) {
        return Vec3(
            shadowGain.x * weights.x + midtoneGain.x * weights.y + highlightGain.x * weights.z,
            shadowGain.y * weights.x + midtoneGain.y * weights.y + highlightGain.y * weights.z,
            shadowGain.z * weights.x + midtoneGain.z * weights.y + highlightGain.z * weights.z
        );
    }

    // Clamp a color channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Apply color balance to a single pixel.
    ColorBalanceResult computePixel(const ColorBalanceInput& input) const {
        ColorBalanceResult result;
        result.originalColor = input.color;
        result.valid = false;

        // Store the configured gains.
        result.shadowGain = Vec3(
            config_.redShadow, config_.greenShadow, config_.blueShadow);
        result.midtoneGain = Vec3(
            config_.redMidtone, config_.greenMidtone, config_.blueMidtone);
        result.highlightGain = Vec3(
            config_.redHighlight, config_.greenHighlight, config_.blueHighlight);

        // Compute luminance.
        result.luminance = computeLuminance(input.color);

        // Compute tone weights.
        Vec3 weights = computeToneWeights(
            result.luminance, config_.shadowToMidtone, config_.midtoneToHighlight);
        result.shadowWeight = weights.x;
        result.midtoneWeight = weights.y;
        result.highlightWeight = weights.z;

        if (!config_.enabled) {
            // Disabled: pass through.
            result.color = input.color;
            result.effectiveGain = Vec3(1.0f, 1.0f, 1.0f);
            result.valid = true;
            return result;
        }

        // Blend gains.
        result.effectiveGain = blendGains(
            result.shadowGain, result.midtoneGain, result.highlightGain, weights);

        // Apply gains.
        result.color = Vec3(
            clampChannel(input.color.x * result.effectiveGain.x),
            clampChannel(input.color.y * result.effectiveGain.y),
            clampChannel(input.color.z * result.effectiveGain.z)
        );
        result.valid = true;
        return result;
    }

    // Apply color balance to the entire buffer.
    void applyToBuffer(const std::vector<ColorBalanceInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            ColorBalanceResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // ---- Shadow gain accessors ----
    float redShadow() const { return config_.redShadow; }
    float greenShadow() const { return config_.greenShadow; }
    float blueShadow() const { return config_.blueShadow; }
    void setRedShadow(float v) { config_.redShadow = v; }
    void setGreenShadow(float v) { config_.greenShadow = v; }
    void setBlueShadow(float v) { config_.blueShadow = v; }

    // ---- Midtone gain accessors ----
    float redMidtone() const { return config_.redMidtone; }
    float greenMidtone() const { return config_.greenMidtone; }
    float blueMidtone() const { return config_.blueMidtone; }
    void setRedMidtone(float v) { config_.redMidtone = v; }
    void setGreenMidtone(float v) { config_.greenMidtone = v; }
    void setBlueMidtone(float v) { config_.blueMidtone = v; }

    // ---- Highlight gain accessors ----
    float redHighlight() const { return config_.redHighlight; }
    float greenHighlight() const { return config_.greenHighlight; }
    float blueHighlight() const { return config_.blueHighlight; }
    void setRedHighlight(float v) { config_.redHighlight = v; }
    void setGreenHighlight(float v) { config_.greenHighlight = v; }
    void setBlueHighlight(float v) { config_.blueHighlight = v; }

    // ---- Tone boundary accessors ----
    float shadowToMidtone() const { return config_.shadowToMidtone; }
    float midtoneToHighlight() const { return config_.midtoneToHighlight; }
    void setShadowToMidtone(float v) { config_.shadowToMidtone = v; }
    void setMidtoneToHighlight(float v) { config_.midtoneToHighlight = v; }

    // ---- Enabled accessor ----
    bool isEnabled() const { return config_.enabled; }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    ColorBalanceConfig config_;
};

} // namespace fm
