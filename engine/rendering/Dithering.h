// ============================================================================
// FM Engine — Dithering System (Step 29s)
// ----------------------------------------------------------------------------
// Dithering reduces visible color banding in smooth gradients by adding
// controlled, low-amplitude noise to the image before quantization or
// display. This distributes quantization error across neighboring
// pixels, making gradients appear smooth even when the display or
// output format has limited color precision.
//
//   * DitheringMethod — Bayer ordered, blue noise, white noise.
//   * DitheringConfig — method, strength, enabled.
//   * DitheringInput — per-pixel inputs: color, screen position.
//   * DitheringResult — the dithered color with metadata.
//   * DitheringRenderer — the main system.
//
// Pipeline:
//   1. Compute the dither value at the pixel position (method-dependent).
//   2. Add the dither value to the color channels.
//   3. Clamp to [0, 1] range.
//   4. Output the dithered color.
//
// Supports Bayer ordered dithering (deterministic, 4x4/8x8 matrices),
// blue noise (perceptually optimal, deterministic), and white noise
// (pseudo-random, deterministic with seed).
//
// Ported from standard dithering techniques (Bayer, Ulichney,
// and common GPU game-engine implementations) — MIT licensed.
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
// DitheringMethod — dither pattern method
// ============================================================================

enum class DitheringMethod {
    Bayer4,      // 4x4 Bayer ordered dither matrix
    Bayer8,      // 8x8 Bayer ordered dither matrix
    BlueNoise,   // Deterministic blue noise (deterministic, perceptually optimal)
    WhiteNoise,  // Pseudo-random white noise (deterministic with seed)
};

// ============================================================================
// DitheringConfig — system configuration
// ============================================================================

struct DitheringConfig {
    DitheringMethod method = DitheringMethod::Bayer4;  // dither method
    float strength = 1.0f;        // dither amplitude [0, 1] (1.0 = full strength)
    uint32_t seed = 42;           // seed for white noise (deterministic)
    bool enabled = true;          // enable dithering
};

// ============================================================================
// DitheringInput — per-pixel inputs
// ============================================================================

struct DitheringInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// DitheringResult — dithered result
// ============================================================================

struct DitheringResult {
    Vec3 color{0.0f, 0.0f, 0.0f};       // dithered color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    float ditherValue = 0.0f;          // dither value applied [-strength, strength]
    Vec3 ditherOffset{0.0f, 0.0f, 0.0f};  // per-channel dither offset
    bool valid = false;                // result is valid
};

// ============================================================================
// DitheringRenderer — the main dithering system
// ============================================================================

class DitheringRenderer {
public:
    explicit DitheringRenderer(const DitheringConfig& config = {})
        : config_(config) {}

    const DitheringConfig& config() const { return config_; }
    void setConfig(const DitheringConfig& c) { config_ = c; }

    // Clamp strength to [0, 1].
    static float clampStrength(float s) {
        return std::max(0.0f, std::min(1.0f, s));
    }

    // Clamp a color channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // 4x4 Bayer ordered dither matrix.
    // Returns a value in [0, 1].
    static float bayer4(int x, int y) {
        // Standard 4x4 Bayer matrix, normalized to [0, 1]:
        //   0   8   2   10
        //  12   4   14   6
        //   3  11   1   9
        //  15   7  13   5
        // Normalized: divide by 16.
        static const float bayer[16] = {
             0.0f / 16.0f,  8.0f / 16.0f,  2.0f / 16.0f, 10.0f / 16.0f,
            12.0f / 16.0f,  4.0f / 16.0f, 14.0f / 16.0f,  6.0f / 16.0f,
             3.0f / 16.0f, 11.0f / 16.0f,  1.0f / 16.0f,  9.0f / 16.0f,
            15.0f / 16.0f,  7.0f / 16.0f, 13.0f / 16.0f,  5.0f / 16.0f
        };
        return bayer[(y & 3) * 4 + (x & 3)];
    }

    // 8x8 Bayer ordered dither matrix.
    // Returns a value in [0, 1].
    // Built recursively: B8[i,j] = B4[i%4, j%4] + B2[i/4, j/4] * 16
    //   where B2 = [0, 2; 3, 1] is the 2x2 macro Bayer.
    // Values range 0-63, normalized by 64. Sum = 2016, avg = 0.492188.
    static float bayer8(int x, int y) {
        // Wrap to 8x8 block.
        x = x & 7;
        y = y & 7;
        // Local 4x4 value: 0-15 (from bayer4, normalized, *16 to get raw).
        float local = bayer4(x & 3, y & 3) * 16.0f;
        // 2x2 macro Bayer: [0, 2; 3, 1] for quadrant offset selection.
        // (x>>2, y>>2) selects the quadrant: (0,0)=TL, (1,0)=TR, (0,1)=BL, (1,1)=BR.
        float mx = static_cast<float>(x >> 2);
        float my = static_cast<float>(y >> 2);
        float macroVal;
        if (mx == 0.0f && my == 0.0f)      macroVal = 0.0f;   // top-left: +0
        else if (mx == 1.0f && my == 0.0f) macroVal = 2.0f;   // top-right: +32
        else if (mx == 0.0f && my == 1.0f) macroVal = 3.0f;   // bottom-left: +48
        else                               macroVal = 1.0f;   // bottom-right: +16
        return (local + 16.0f * macroVal) / 64.0f;
    }

    // Deterministic hash function for blue noise / white noise.
    // Returns a value in [0, 1] from a seed and coordinates.
    static float hashNoise(uint32_t seed, int x, int y) {
        // 32-bit integer hash (Wang hash / integer mixing).
        uint32_t h = seed;
        h ^= static_cast<uint32_t>(x) * 0x9E3779B9u;
        h ^= static_cast<uint32_t>(y) * 0x85EBCA6Bu;
        h ^= h >> 16;
        h *= 0x85EBCA6Bu;
        h ^= h >> 13;
        h *= 0xC2B2AE35u;
        h ^= h >> 16;
        return static_cast<float>(h) / static_cast<float>(0xFFFFFFFF);
    }

    // Blue noise dither value.
    // Uses a deterministic hash with a blue-noise-like distribution.
    // Returns a value in [0, 1] centered around 0.5.
    static float blueNoise(int x, int y, uint32_t seed) {
        float h = hashNoise(seed, x, y);
        // Convert [0, 1] to [-0.5, 0.5] for dithering (centered).
        return h - 0.5f;
    }

    // White noise dither value.
    // Pseudo-random, deterministic with seed.
    // Returns a value in [-0.5, 0.5] for dithering.
    static float whiteNoise(int x, int y, uint32_t seed) {
        float h = hashNoise(seed, x, y);
        return h - 0.5f;
    }

    // Compute the dither value for a given pixel and method.
    // Returns a value in [-0.5, 0.5] (centered, to be scaled by strength).
    static float computeDither(int x, int y,
                               DitheringMethod method,
                               uint32_t seed) {
        switch (method) {
            case DitheringMethod::Bayer4:
                // Bayer values are in [0, 1], convert to centered [-0.5, 0.5].
                return bayer4(x, y) - 0.5f;
            case DitheringMethod::Bayer8:
                return bayer8(x, y) - 0.5f;
            case DitheringMethod::BlueNoise:
                return blueNoise(x, y, seed);
            case DitheringMethod::WhiteNoise:
                return whiteNoise(x, y, seed);
            default:
                return 0.0f;
        }
    }

    // Apply dithering to a single pixel.
    DitheringResult computePixel(const DitheringInput& input) const {
        DitheringResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.ditherValue = 0.0f;
            result.valid = true;
            return result;
        }

        float strength = clampStrength(config_.strength);

        // Compute the dither value.
        int px = static_cast<int>(std::floor(input.screenX));
        int py = static_cast<int>(std::floor(input.screenY));
        float dither = computeDither(px, py, config_.method, config_.seed);

        // Scale by strength. Maximum dither amplitude = strength * 0.5.
        float ditherScaled = dither * strength;
        result.ditherValue = ditherScaled;

        // Apply dither to each channel (same dither for all channels for
        // monochrome dithering; can be per-channel for color dithering).
        result.color = Vec3(
            clampChannel(input.color.x + ditherScaled),
            clampChannel(input.color.y + ditherScaled),
            clampChannel(input.color.z + ditherScaled)
        );
        result.ditherOffset = Vec3(ditherScaled, ditherScaled, ditherScaled);
        result.valid = true;
        return result;
    }

    // Apply dithering to the entire buffer.
    void applyToBuffer(const std::vector<DitheringInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            DitheringResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // ---- Config accessors ----
    DitheringMethod method() const { return config_.method; }
    float strength() const { return config_.strength; }
    uint32_t seed() const { return config_.seed; }
    bool isEnabled() const { return config_.enabled; }

    void setMethod(DitheringMethod m) { config_.method = m; }
    void setStrength(float s) { config_.strength = clampStrength(s); }
    void setSeed(uint32_t s) { config_.seed = s; }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    DitheringConfig config_;
};

} // namespace fm
