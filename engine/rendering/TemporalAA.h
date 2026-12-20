// ============================================================================
// FM Engine — Temporal Anti-Aliasing System (Step 29q)
// ----------------------------------------------------------------------------
// Temporal Anti-Aliasing (TAA) reduces subpixel aliasing by accumulating
// the current frame with previous frames in screen space. Each pixel's
// color is blended with the history buffer using the pixel's screen-
// space velocity, which tells where the pixel came from in the previous
// frame. This distributes the sampling over multiple frames, producing
// effectively supersampled images at a fraction of the cost.
//
//   * TemporalAAConfig — blend factor, history resolution, clip modes.
//   * TemporalAAInput — per-pixel inputs: color, velocity, history color.
//   * TemporalAAResult — the blended color with metadata.
//   * TemporalAARenderer — the main system computing TAA.
//
// Pipeline:
//   1. For each pixel, compute the history position (prevPos = currentPos - velocity).
//   2. Sample the history buffer at the history position (with clamping).
//   3. Blend current color with history color using the blend factor.
//   4. Output the blended color and update the history buffer.
//
// Supports clip-length clamping to handle disocclusions (newly visible
// pixels that should not accumulate stale history).
//
// Ported from standard TAA techniques (McGuire, AMD, and common
// GPU game-engine implementations) — MIT licensed.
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
// TemporalAAClipMode — how to handle disocclusions (newly visible pixels)
// ============================================================================

enum class TemporalAAClipMode {
    None,      // No clipping: always blend with history
    ClipLength, // Clip history blend by max velocity length (reject stale samples)
    BoxClip,   // Box clip: reject samples outside the [0, 1] velocity range
};

// ============================================================================
// TemporalAAConfig — system configuration
// ============================================================================

struct TemporalAAConfig {
    float blendFactor = 0.9f;          // history blend weight [0, 1] (higher = more history)
    float clipLength = 2.0f;           // max velocity magnitude for clip-length [0.0, 10.0]
    TemporalAAClipMode clipMode = TemporalAAClipMode::ClipLength;  // clip mode
    bool useHistory = true;            // use history buffer (false = single-frame passthrough)
    bool enabled = true;               // enable TAA
};

// ============================================================================
// TemporalAAInput — per-pixel inputs
// ============================================================================

struct TemporalAAInput {
    Vec3 color{0.0f, 0.0f, 0.0f};      // current frame color
    Vec2 velocity{0.0f, 0.0f};         // screen-space velocity (pixel displacement)
    Vec3 historyColor{0.0f, 0.0f, 0.0f};  // previous frame color at this pixel
    bool hasHistory = false;           // history buffer has valid data for this pixel
    float screenX = 0.0f;              // pixel screen position x (integer)
    float screenY = 0.0f;              // pixel screen position y (integer)
    int textureWidth = 1;              // history buffer width
    int textureHeight = 1;             // history buffer height
    std::vector<Vec3> historyBuffer;   // full history color buffer (row-major)
};

// ============================================================================
// TemporalAAResult — TAA result
// ============================================================================

struct TemporalAAResult {
    Vec3 color{0.0f, 0.0f, 0.0f};      // blended (TAA'd) color
    Vec3 currentColor{0.0f, 0.0f, 0.0f};  // current frame color
    Vec3 historyColor{0.0f, 0.0f, 0.0f};  // sampled history color
    Vec2 historyPosition{0.0f, 0.0f}; // position in history buffer
    bool historyValid = false;         // history sample was valid (not clipped)
    float blendFactor = 1.0f;          // actual blend factor used
    bool valid = false;                // result is valid
};

// ============================================================================
// TemporalAARenderer — the main TAA system
// ============================================================================

class TemporalAARenderer {
public:
    explicit TemporalAARenderer(const TemporalAAConfig& config = {})
        : config_(config) {}

    const TemporalAAConfig& config() const { return config_; }
    void setConfig(const TemporalAAConfig& c) { config_ = c; }

    // Clamp blend factor to [0, 1].
    static float clampBlend(float bf) {
        return std::max(0.0f, std::min(1.0f, bf));
    }

    // Clamp clip length to [0.0, 10.0].
    static float clampClipLength(float cl) {
        return std::max(0.0f, std::min(10.0f, cl));
    }

    // Compute the history position (where the pixel was in the previous frame).
    static Vec2 computeHistoryPosition(const Vec2& velocity,
                                       float screenX, float screenY) {
        return Vec2(screenX - velocity.x, screenY - velocity.y);
    }

    // Check if the history position is within the texture bounds.
    static bool isInBounds(const Vec2& pos, int width, int height) {
        return pos.x >= 0.0f && pos.x < width &&
               pos.y >= 0.0f && pos.y < height;
    }

    // Sample the history buffer at a given position with bilinear interpolation.
    // Returns the sampled color, or (0,0,0) if out of bounds.
    static Vec3 sampleHistoryBilinear(const TemporalAAInput& input,
                                      const Vec2& pos) {
        int w = input.textureWidth;
        int h = input.textureHeight;

        // Clamp to bounds for sampling.
        float px = std::max(0.0f, std::min(static_cast<float>(w - 1), pos.x));
        float py = std::max(0.0f, std::min(static_cast<float>(h - 1), pos.y));

        if (w < 2 || h < 2) {
            int ix = static_cast<int>(std::floor(px + 0.5f));
            int iy = static_cast<int>(std::floor(py + 0.5f));
            ix = std::max(0, std::min(w - 1, ix));
            iy = std::max(0, std::min(h - 1, iy));
            return input.historyBuffer[iy * w + ix];
        }

        int x0 = static_cast<int>(std::floor(px));
        int y0 = static_cast<int>(std::floor(py));
        x0 = std::max(0, std::min(w - 2, x0));
        y0 = std::max(0, std::min(h - 2, y0));
        float fx = px - x0;
        float fy = py - y0;

        Vec3 c00 = input.historyBuffer[y0 * w + x0];
        Vec3 c10 = input.historyBuffer[y0 * w + x0 + 1];
        Vec3 c01 = input.historyBuffer[(y0 + 1) * w + x0];
        Vec3 c11 = input.historyBuffer[(y0 + 1) * w + x0 + 1];

        Vec3 c0 = c00 * (1.0f - fx) + c10 * fx;
        Vec3 c1 = c01 * (1.0f - fx) + c11 * fx;
        return c0 * (1.0f - fy) + c1 * fy;
    }

    // Check if the velocity is within the clip length.
    static bool isVelocityInRange(const Vec2& velocity, float clipLength) {
        float mag = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y);
        return mag <= clipLength;
    }

    // Check if the velocity is within the box clip range [-1, 1] per axis.
    static bool isVelocityInBox(const Vec2& velocity) {
        return velocity.x >= -1.0f && velocity.x <= 1.0f &&
               velocity.y >= -1.0f && velocity.y <= 1.0f;
    }

    // Clamp a color channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Apply TAA to a single pixel.
    TemporalAAResult computePixel(const TemporalAAInput& input) const {
        TemporalAAResult result;
        result.currentColor = input.color;
        result.valid = false;
        result.blendFactor = 1.0f;

        if (!config_.enabled) {
            result.color = input.color;
            result.valid = true;
            return result;
        }

        float bf = clampBlend(config_.blendFactor);

        // Compute history position.
        Vec2 histPos = computeHistoryPosition(input.velocity, input.screenX, input.screenY);
        result.historyPosition = histPos;

        // Check clipping.
        bool historyValid = true;
        if (config_.clipMode == TemporalAAClipMode::ClipLength) {
            if (!isVelocityInRange(input.velocity, clampClipLength(config_.clipLength))) {
                historyValid = false;
            }
        } else if (config_.clipMode == TemporalAAClipMode::BoxClip) {
            if (!isVelocityInBox(input.velocity)) {
                historyValid = false;
            }
        }

        // If no history or history is clipped, use current color only.
        if (!config_.useHistory || !input.hasHistory || !historyValid) {
            result.color = input.color;
            result.historyColor = input.color;
            result.historyValid = false;
            result.blendFactor = 0.0f;
            result.valid = true;
            return result;
        }

        // Sample history buffer.
        Vec3 histColor = sampleHistoryBilinear(input, histPos);
        result.historyColor = histColor;
        result.historyValid = true;

        // Blend current color with history.
        float historyWeight = bf;
        float currentWeight = 1.0f - bf;
        result.color = Vec3(
            clampChannel(currentWeight * input.color.x + historyWeight * histColor.x),
            clampChannel(currentWeight * input.color.y + historyWeight * histColor.y),
            clampChannel(currentWeight * input.color.z + historyWeight * histColor.z)
        );
        result.blendFactor = bf;
        result.valid = true;
        return result;
    }

    // Apply TAA to the entire buffer.
    void applyToBuffer(const std::vector<TemporalAAInput>& inputs,
                       std::vector<Vec3>& outColors,
                       std::vector<Vec3>& outHistory) const {
        outColors.resize(inputs.size());
        outHistory.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            TemporalAAResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
            // The new history is the blended result.
            outHistory[i] = result.color;
        }
    }

    // Blend two colors by a factor.
    static Vec3 blendColors(const Vec3& a, const Vec3& b, float t) {
        return Vec3(
            clampChannel(a.x * (1.0f - t) + b.x * t),
            clampChannel(a.y * (1.0f - t) + b.y * t),
            clampChannel(a.z * (1.0f - t) + b.z * t)
        );
    }

    // ---- Config accessors ----
    float blendFactor() const { return config_.blendFactor; }
    float clipLength() const { return config_.clipLength; }
    TemporalAAClipMode clipMode() const { return config_.clipMode; }
    bool useHistory() const { return config_.useHistory; }
    bool isEnabled() const { return config_.enabled; }

    void setBlendFactor(float bf) { config_.blendFactor = clampBlend(bf); }
    void setClipLength(float cl) { config_.clipLength = clampClipLength(cl); }
    void setClipMode(TemporalAAClipMode m) { config_.clipMode = m; }
    void setUseHistory(bool h) { config_.useHistory = h; }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    TemporalAAConfig config_;
};

} // namespace fm
