// ============================================================================
// FM Engine — Chromatic Aberration System (Step 29r)
// ----------------------------------------------------------------------------
// Chromatic aberration simulates the optical defect where different
// color channels are refracted by slightly different amounts through
// a lens. In real lenses, red and blue light bend differently, causing
// color fringing at high-contrast edges — especially toward the
// periphery of the image. This system offsets each color channel by
// a radially-dependent amount, producing the classic lens fringing
// effect used for stylized rendering and cinematic looks.
//
//   * ChromaticAberrationMethod — radial, radial-falloff, directional.
//   * ChromaticAberrationConfig — amount, center, falloff, method, enabled.
//   * ChromaticAberrationInput — per-pixel inputs: color, screen pos.
//   * ChromaticAberrationResult — the aberrated color with metadata.
//   * ChromaticAberrationRenderer — the main system.
//
// Pipeline:
//   1. Compute the radial distance from the aberration center.
//   2. For each channel, compute the offset direction and magnitude.
//   3. Sample the source buffer at the offset position.
//   4. Assemble the output from the per-channel samples.
//
// Supports radial falloff (stronger at edges) and directional modes.
//
// Ported from standard chromatic aberration / lens distortion
// techniques (MIT licensed).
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
// ChromaticAberrationMethod — aberration distribution method
// ============================================================================

enum class ChromaticAberrationMethod {
    Radial,        // Offset proportional to radial distance (stronger at edges)
    RadialFalloff, // Radial with smoothstep falloff (smooth transition)
    Directional,   // Fixed direction offset per channel
};

// ============================================================================
// ChromaticAberrationConfig — system configuration
// ============================================================================

struct ChromaticAberrationConfig {
    float amount = 0.0f;            // aberration strength [0, 1]
    float centerX = 0.5f;           // aberration center x (normalized) [0, 1]
    float centerY = 0.5f;           // aberration center y (normalized) [0, 1]
    float radialFalloff = 1.0f;     // radial falloff power [0.5, 4.0]
    ChromaticAberrationMethod method = ChromaticAberrationMethod::RadialFalloff;
    bool enabled = true;             // enable chromatic aberration
};

// ============================================================================
// ChromaticAberrationInput — per-pixel inputs
// ============================================================================

struct ChromaticAberrationInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
    int textureWidth = 1;           // source buffer width
    int textureHeight = 1;          // source buffer height
    std::vector<Vec3> sourceBuffer; // source color buffer (row-major)
};

// ============================================================================
// ChromaticAberrationResult — aberrated result
// ============================================================================

struct ChromaticAberrationResult {
    Vec3 color{0.0f, 0.0f, 0.0f};       // aberrated color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    Vec2 offset{0.0f, 0.0f};          // total offset applied
    Vec2 radialDistance{0.0f, 0.0f};  // radial distance from center
    Vec3 samplePosition{0.0f, 0.0f, 0.0f};  // sampled position (for debugging)
    float falloff = 0.0f;             // radial falloff value [0, 1]
    bool valid = false;               // result is valid
};

// ============================================================================
// ChromaticAberrationRenderer — the main chromatic aberration system
// ============================================================================

class ChromaticAberrationRenderer {
public:
    explicit ChromaticAberrationRenderer(const ChromaticAberrationConfig& config = {})
        : config_(config) {}

    const ChromaticAberrationConfig& config() const { return config_; }
    void setConfig(const ChromaticAberrationConfig& c) { config_ = c; }

    // Clamp amount to [0, 1].
    static float clampAmount(float a) {
        return std::max(0.0f, std::min(1.0f, a));
    }

    // Clamp radial falloff to [0.5, 4.0].
    static float clampFalloff(float f) {
        return std::max(0.5f, std::min(4.0f, f));
    }

    // Compute the normalized pixel position [0, 1] from screen coordinates.
    static Vec2 toNormalized(float screenX, float screenY,
                              int textureWidth, int textureHeight) {
        return Vec2(screenX / static_cast<float>(textureWidth),
                    screenY / static_cast<float>(textureHeight));
    }

    // Compute the radial distance from the aberration center.
    // Returns the distance in normalized coordinates [0, ~1.4].
    static Vec2 computeRadialDistance(const Vec2& normalizedPos,
                                      float centerX, float centerY) {
        return Vec2(normalizedPos.x - centerX, normalizedPos.y - centerY);
    }

    // Compute the radial falloff value [0, 1] using smoothstep.
    // At the center: 0. At the corners: 1.
    static float computeRadialFalloff(const Vec2& radialDist,
                                      float falloffPower) {
        float dist = std::sqrt(radialDist.x * radialDist.x + radialDist.y * radialDist.y);
        // Normalize to [0, 1] range (max distance ~ 0.707 for center at 0.5,0.5).
        float normalized = std::min(1.0f, dist / 0.707f);
        // Apply power for falloff curve control.
        float powered = std::pow(normalized, falloffPower);
        return powered;
    }

    // Compute the channel offset for a given channel and radial falloff.
    // Red channel offsets outward (positive), blue channel offsets inward
    // (negative), green stays at center.
    static Vec2 computeChannelOffset(int channel,
                                     const Vec2& radialDist,
                                     float amount,
                                     float falloff) {
        float offsetMag = amount * falloff;
        if (channel == 0) {
            // Red: offset outward (positive radial direction).
            return Vec2(radialDist.x * offsetMag, radialDist.y * offsetMag);
        } else if (channel == 1) {
            // Green: no offset (center reference).
            return Vec2(0.0f, 0.0f);
        } else {
            // Blue: offset inward (negative radial direction).
            return Vec2(-radialDist.x * offsetMag, -radialDist.y * offsetMag);
        }
    }

    // Compute the directional offset for a given channel.
    static Vec2 computeDirectionalOffset(int channel, float amount) {
        if (channel == 0) {
            return Vec2(amount, 0.0f);  // Red: shift right
        } else if (channel == 1) {
            return Vec2(0.0f, 0.0f);    // Green: no shift
        } else {
            return Vec2(-amount, 0.0f); // Blue: shift left
        }
    }

    // Sample the source buffer at a given position with bilinear interpolation.
    static Vec3 sampleSource(const ChromaticAberrationInput& input,
                             float pixelX, float pixelY) {
        int w = input.textureWidth;
        int h = input.textureHeight;

        // Clamp to texture bounds.
        float px = std::max(0.0f, std::min(static_cast<float>(w - 1), pixelX));
        float py = std::max(0.0f, std::min(static_cast<float>(h - 1), pixelY));

        if (w < 2 || h < 2) {
            int ix = static_cast<int>(std::floor(px + 0.5f));
            int iy = static_cast<int>(std::floor(py + 0.5f));
            ix = std::max(0, std::min(w - 1, ix));
            iy = std::max(0, std::min(h - 1, iy));
            return input.sourceBuffer[iy * w + ix];
        }

        int x0 = static_cast<int>(std::floor(px));
        int y0 = static_cast<int>(std::floor(py));
        x0 = std::max(0, std::min(w - 2, x0));
        y0 = std::max(0, std::min(h - 2, y0));
        float fx = px - x0;
        float fy = py - y0;

        Vec3 c00 = input.sourceBuffer[y0 * w + x0];
        Vec3 c10 = input.sourceBuffer[y0 * w + x0 + 1];
        Vec3 c01 = input.sourceBuffer[(y0 + 1) * w + x0];
        Vec3 c11 = input.sourceBuffer[(y0 + 1) * w + x0 + 1];

        Vec3 c0 = c00 * (1.0f - fx) + c10 * fx;
        Vec3 c1 = c01 * (1.0f - fx) + c11 * fx;
        return c0 * (1.0f - fy) + c1 * fy;
    }

    // Apply chromatic aberration to a single pixel.
    ChromaticAberrationResult computePixel(const ChromaticAberrationInput& input) const {
        ChromaticAberrationResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled || config_.amount < 0.0001f) {
            result.color = input.color;
            result.valid = true;
            return result;
        }

        float amount = clampAmount(config_.amount);
        float falloffPower = clampFalloff(config_.radialFalloff);

        // Compute normalized position and radial distance.
        Vec2 normPos = toNormalized(input.screenX, input.screenY,
                                    input.textureWidth, input.textureHeight);
        Vec2 radialDist = computeRadialDistance(normPos, config_.centerX, config_.centerY);
        result.radialDistance = radialDist;

        // Compute radial falloff.
        float falloff = computeRadialFalloff(radialDist, falloffPower);
        result.falloff = falloff;

        // Sample each channel at its offset position.
        Vec3 red, green, blue;

        if (config_.method == ChromaticAberrationMethod::Directional) {
            // Directional mode: fixed offsets per channel.
            Vec2 redOffset = computeDirectionalOffset(0, amount);
            Vec2 greenOffset = computeDirectionalOffset(1, amount);
            Vec2 blueOffset = computeDirectionalOffset(2, amount);

            red = sampleSource(input, input.screenX + redOffset.x * input.textureWidth,
                               input.screenY + redOffset.y * input.textureHeight);
            green = sampleSource(input, input.screenX + greenOffset.x * input.textureWidth,
                                 input.screenY + greenOffset.y * input.textureHeight);
            blue = sampleSource(input, input.screenX + blueOffset.x * input.textureWidth,
                                input.screenY + blueOffset.y * input.textureHeight);

            result.offset = Vec2(
                (redOffset.x + greenOffset.x + blueOffset.x) / 3.0f,
                (redOffset.y + greenOffset.y + blueOffset.y) / 3.0f
            );
        } else {
            // Radial / RadialFalloff mode: offset proportional to radial distance.
            float offsetScale = amount * falloff;

            // Red: offset outward.
            Vec2 redOffset = Vec2(radialDist.x * offsetScale, radialDist.y * offsetScale);
            red = sampleSource(input,
                               input.screenX + redOffset.x * input.textureWidth,
                               input.screenY + redOffset.y * input.textureHeight);

            // Green: no offset.
            green = input.color;

            // Blue: offset inward.
            Vec2 blueOffset = Vec2(-radialDist.x * offsetScale, -radialDist.y * offsetScale);
            blue = sampleSource(input,
                                input.screenX + blueOffset.x * input.textureWidth,
                                input.screenY + blueOffset.y * input.textureHeight);

            result.offset = Vec2(
                (redOffset.x + 0.0f + blueOffset.x) / 3.0f,
                (redOffset.y + 0.0f + blueOffset.y) / 3.0f
            );
        }

        // Assemble the output: take red from red sample, green from green, blue from blue.
        result.color = Vec3(red.x, green.y, blue.z);
        result.valid = true;
        return result;
    }

    // Apply chromatic aberration to the entire buffer.
    void applyToBuffer(const std::vector<ChromaticAberrationInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            ChromaticAberrationResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // ---- Config accessors ----
    float amount() const { return config_.amount; }
    float centerX() const { return config_.centerX; }
    float centerY() const { return config_.centerY; }
    float radialFalloff() const { return config_.radialFalloff; }
    ChromaticAberrationMethod method() const { return config_.method; }
    bool isEnabled() const { return config_.enabled; }

    void setAmount(float a) { config_.amount = clampAmount(a); }
    void setCenter(float cx, float cy) {
        config_.centerX = std::max(0.0f, std::min(1.0f, cx));
        config_.centerY = std::max(0.0f, std::min(1.0f, cy));
    }
    void setCenterX(float cx) { config_.centerX = std::max(0.0f, std::min(1.0f, cx)); }
    void setCenterY(float cy) { config_.centerY = std::max(0.0f, std::min(1.0f, cy)); }
    void setRadialFalloff(float f) { config_.radialFalloff = clampFalloff(f); }
    void setMethod(ChromaticAberrationMethod m) { config_.method = m; }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    ChromaticAberrationConfig config_;
};

} // namespace fm
