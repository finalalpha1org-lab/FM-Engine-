// ============================================================================
// FM Engine — Invert System (Step 29t)
// ----------------------------------------------------------------------------
// Color inversion (negative) post-processing effect. Inverts each color
// channel by mapping value v → 1.0 - v, producing a photographic negative.
// A strength parameter allows partial inversion by blending between the
// original and fully inverted color.
//
//   * InvertConfig — strength [0,1], enabled flag.
//   * InvertInput   — per-pixel inputs: color.
//   * InvertResult  — inverted color with metadata.
//   * InvertRenderer — the main system.
//
// Pipeline:
//   1. Compute fully inverted color: channel = 1.0 - channel.
//   2. Blend original and inverted by strength: result = lerp(original, inverted, strength).
//   3. Clamp to [0, 1].
//   4. Output the inverted color.
//
// Ported from standard color-inversion techniques (standard GPU game-engine
// post-processing) — MIT licensed.
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// InvertConfig — system configuration
// ============================================================================

struct InvertConfig {
    float strength = 1.0f;   // inversion strength [0, 1] (1.0 = full inversion)
    bool  enabled   = true;  // enable invert
};

// ============================================================================
// InvertInput — per-pixel inputs
// ============================================================================

struct InvertInput {
    Vec3 color{0.0f, 0.0f, 0.0f};  // pixel color
};

// ============================================================================
// InvertResult — inversion result
// ============================================================================

struct InvertResult {
    Vec3 color{0.0f, 0.0f, 0.0f};          // inverted color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    Vec3 fullyInvertedColor{0.0f, 0.0f, 0.0f};  // fully inverted color (strength=1)
    float strength = 0.0f;                 // strength used
    bool  valid = false;                   // result is valid
};

// ============================================================================
// InvertRenderer — the main invert system
// ============================================================================

class InvertRenderer {
public:
    explicit InvertRenderer(const InvertConfig& config = {})
        : config_(config) {}

    const InvertConfig& config() const { return config_; }
    void setConfig(const InvertConfig& c) { config_ = c; }

    // Clamp strength to [0, 1].
    static float clampStrength(float s) {
        return std::max(0.0f, std::min(1.0f, s));
    }

    // Clamp a color channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Fully invert a single color channel: v → 1.0 - v.
    static float invertChannel(float v) {
        return 1.0f - v;
    }

    // Fully invert a color (all channels).
    static Vec3 invertColor(const Vec3& color) {
        return Vec3(invertChannel(color.x),
                    invertChannel(color.y),
                    invertChannel(color.z));
    }

    // Apply inversion to a single pixel.
    InvertResult computePixel(const InvertInput& input) const {
        InvertResult result;
        result.originalColor = input.color;

        float strength = clampStrength(config_.strength);

        // Fully inverted color (before strength blending).
        result.fullyInvertedColor = invertColor(input.color);

        if (!config_.enabled || strength == 0.0f) {
            // Pass-through: original color unchanged.
            result.color = input.color;
            result.strength = 0.0f;
            result.valid = true;
            return result;
        }

        // Blend between original and fully inverted by strength.
        // result = original * (1 - strength) + inverted * strength
        //        = original + (inverted - original) * strength
        Vec3 delta = result.fullyInvertedColor - input.color;
        result.color = Vec3(
            clampChannel(input.color.x + delta.x * strength),
            clampChannel(input.color.y + delta.y * strength),
            clampChannel(input.color.z + delta.z * strength)
        );
        result.strength = strength;
        result.valid = true;
        return result;
    }

    // Apply inversion to an entire buffer.
    void applyToBuffer(const std::vector<InvertInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            InvertResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // ---- Config accessors ----
    float strength() const { return config_.strength; }
    bool  isEnabled() const { return config_.enabled; }

    void setStrength(float s) { config_.strength = clampStrength(s); }
    void setEnabled(bool e)  { config_.enabled = e; }

private:
    InvertConfig config_;
};

} // namespace fm
