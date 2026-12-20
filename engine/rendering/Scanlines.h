// ============================================================================
// FM Engine — Scanlines System (Step 29v)
// ----------------------------------------------------------------------------
// CRT-style scanline post-processing effect. Darkens alternating horizontal
// scanlines to simulate the appearance of old CRT (cathode-ray tube) displays,
// or can be used as a stylistic overlay for retro/retro-futuristic looks.
//
//   * ScanlineConfig  — intensity, lineWidth, enabled flag.
//   * ScanlineInput   — per-pixel inputs: color, screen position.
//   * ScanlineResult  — scanlined color with metadata.
//   * ScanlineRenderer — the main system.
//
// Pipeline:
//   1. Determine if the pixel falls on a scanline row (y % (lineWidth+1) < lineWidth).
//   2. If on a scanline, multiply the color by (1.0 - intensity).
//   3. If not on a scanline, leave the color unchanged.
//   4. Clamp to [0, 1].
//   5. Output the scanlined color.
//
// Ported from standard CRT scanline post-processing techniques (common GPU
// game-engine post-processing) — MIT licensed.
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
// ScanlineConfig — system configuration
// ============================================================================

struct ScanlineConfig {
    float intensity = 0.5f;   // scanline darkening [0, 1] (0 = none, 1 = full dark)
    int   lineWidth = 1;      // scanline thickness in pixels [1, 16]
    bool  enabled   = true;   // enable scanlines
};

// ============================================================================
// ScanlineInput — per-pixel inputs
// ============================================================================

struct ScanlineInput {
    Vec3 color{0.0f, 0.0f, 0.0f};  // pixel color
    int  screenX = 0;              // pixel screen position x (not used directly,
                                   // but included for API consistency)
    int  screenY = 0;              // pixel screen position y (determines scanline)
};

// ============================================================================
// ScanlineResult — scanline result
// ============================================================================

struct ScanlineResult {
    Vec3 color{0.0f, 0.0f, 0.0f};      // scanlined color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    float intensity = 0.0f;            // intensity used
    bool  onScanline = false;          // whether pixel is on a scanline
    bool  valid = false;               // result is valid
};

// ============================================================================
// ScanlineRenderer — the main scanline system
// ============================================================================

class ScanlineRenderer {
public:
    explicit ScanlineRenderer(const ScanlineConfig& config = {})
        : config_(config) {}

    const ScanlineConfig& config() const { return config_; }
    void setConfig(const ScanlineConfig& c) { config_ = c; }

    // Clamp intensity to [0, 1].
    static float clampIntensity(float i) {
        return std::max(0.0f, std::min(1.0f, i));
    }

    // Clamp line width to [1, 16].
    static int clampLineWidth(int w) {
        return std::max(1, std::min(16, w));
    }

    // Clamp a color channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Determine whether a pixel at row y is on a scanline.
    // The scanline period is (lineWidth + 1): lineWidth pixels are darkened,
    // 1 pixel is left unchanged.
    static bool isOnScanline(int y, int lineWidth) {
        int lw = clampLineWidth(lineWidth);
        int period = lw + 1;
        return (y % period) < lw;
    }

    // Compute the scanline multiplier (darkening factor) for a given row.
    // Returns 1.0 if not on a scanline, (1.0 - intensity) if on a scanline.
    static float scanlineMultiplier(int y, int lineWidth, float intensity) {
        if (isOnScanline(y, lineWidth)) {
            return 1.0f - clampIntensity(intensity);
        }
        return 1.0f;
    }

    // Apply scanlines to a single pixel.
    ScanlineResult computePixel(const ScanlineInput& input) const {
        ScanlineResult result;
        result.originalColor = input.color;

        float intensity = clampIntensity(config_.intensity);
        int lineWidth = clampLineWidth(config_.lineWidth);

        if (!config_.enabled || intensity == 0.0f || lineWidth == 0) {
            // Pass-through: original color unchanged.
            result.color = input.color;
            result.intensity = 0.0f;
            result.onScanline = false;
            result.valid = true;
            return result;
        }

        result.onScanline = isOnScanline(input.screenY, lineWidth);
        float mult = scanlineMultiplier(input.screenY, lineWidth, intensity);

        result.color = Vec3(
            clampChannel(input.color.x * mult),
            clampChannel(input.color.y * mult),
            clampChannel(input.color.z * mult)
        );
        result.intensity = intensity;
        result.valid = true;
        return result;
    }

    // Apply scanlines to an entire buffer.
    void applyToBuffer(const std::vector<ScanlineInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            ScanlineResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // ---- Config accessors ----
    float intensity() const { return config_.intensity; }
    int   lineWidth() const { return config_.lineWidth; }
    bool  isEnabled() const { return config_.enabled; }

    void setIntensity(float i) { config_.intensity = clampIntensity(i); }
    void setLineWidth(int w) { config_.lineWidth = clampLineWidth(w); }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    ScanlineConfig config_;
};

} // namespace fm
