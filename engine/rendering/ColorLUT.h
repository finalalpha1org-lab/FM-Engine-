// ============================================================================
// FM Engine — 3D LUT Color Grading System (Step 29j)
// ----------------------------------------------------------------------------
// A 3D LUT (Look-Up Table) maps input colors to output colors through a
// three-dimensional lookup table. Each axis represents a color channel
// (R, G, B), and the table stores the graded output color at each grid
// point. Trilinear interpolation between grid points produces smooth
// color transitions. This is the standard professional color grading
// technique used in photography, film, and broadcast.
//
//   * ColorLUTConfig — system configuration: size, interpolation mode,
//     enabled, input/output ranges.
//   * ColorLUTInput — per-pixel inputs: color, metadata.
//   * ColorLUTResult — the graded color result with metadata.
//   * ColorLUT — the 3D lookup table: set, get, trilinear interpolation,
//     normalize, denormalize.
//   * ColorLUTRenderer — the main system applying the LUT to buffers.
//
// Pipeline:
//   1. Normalize the input color to [0, 1] (or LUT size range).
//   2. Compute the grid indices and fractional offsets.
//   3. Sample the 8 surrounding grid points.
//   4. Trilinearly interpolate between the 8 samples.
//   5. Output the graded color.
//
// Ported from standard 3D LUT color grading techniques (MIT licensed).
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
// ColorLUTConfig — system configuration
// ============================================================================

struct ColorLUTConfig {
    int size = 33;                  // LUT grid size per dimension (must be >= 2)
    bool useTrilinear = true;       // use trilinear interpolation
    bool enabled = true;            // enable LUT grading
    float inputMin = 0.0f;          // minimum input value
    float inputMax = 1.0f;          // maximum input value
    float outputMin = 0.0f;         // minimum output value
    float outputMax = 1.0f;         // maximum output value
    float gamma = 1.0f;             // pre-LUT gamma correction
};

// ============================================================================
// ColorLUTInput — per-pixel inputs
// ============================================================================

struct ColorLUTInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // input color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// ColorLUTResult — graded color result
// ============================================================================

struct ColorLUTResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // graded (output) color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original input color
    Vec3 normalizedInput{0.0f, 0.0f, 0.0f};  // normalized input
    Vec3 interpolatedSample{0.0f, 0.0f, 0.0f};  // interpolated LUT output
    bool valid = false;             // result is valid
};

// ============================================================================
// ColorLUT — the 3D lookup table
// ============================================================================

class ColorLUT {
public:
    explicit ColorLUT(const ColorLUTConfig& config = {})
        : config_(config) {
        resize(config.size);
    }

    const ColorLUTConfig& config() const { return config_; }
    void setConfig(const ColorLUTConfig& c) {
        config_ = c;
        if (config_.size != size_) {
            resize(config_.size);
        }
    }

    // Resize the LUT grid.
    void resize(int size) {
        size_ = std::max(2, size);
        config_.size = size_;
        // Size^3 entries, each a Vec3 (R, G, B).
        data_.assign(static_cast<std::size_t>(size_) * size_ * size_,
                     Vec3(0, 0, 0));
    }

    int size() const { return size_; }
    std::size_t totalEntries() const {
        return static_cast<std::size_t>(size_) * size_ * size_;
    }

    // Compute the flat index for a given (r, g, b) grid coordinate.
    static std::size_t computeIndex(int r, int g, int b, int size) {
        r = std::max(0, std::min(size - 1, r));
        g = std::max(0, std::min(size - 1, g));
        b = std::max(0, std::min(size - 1, b));
        return (static_cast<std::size_t>(r) * size + g) * size + b;
    }

    // Set a LUT value at grid coordinates.
    void set(int r, int g, int b, const Vec3& color) {
        if (r < 0 || r >= size_ || g < 0 || g >= size_ || b < 0 || b >= size_)
            return;
        data_[computeIndex(r, g, b, size_)] = color;
    }

    // Get a LUT value at grid coordinates (clamped to bounds).
    Vec3 get(int r, int g, int b) const {
        return data_[computeIndex(r, g, b, size_)];
    }

    // Get a value at normalized coordinates (0..1 per channel).
    Vec3 getNormalized(float nr, float ng, float nb) const {
        int ri = static_cast<int>(nr * (size_ - 1));
        int gi = static_cast<int>(ng * (size_ - 1));
        int bi = static_cast<int>(nb * (size_ - 1));
        return get(ri, gi, bi);
    }

    // Normalize a color from input range to [0, 1].
    static Vec3 normalize(const Vec3& color, const ColorLUTConfig& config) {
        float range = std::max(0.001f, config.inputMax - config.inputMin);
        return Vec3(
            (color.x - config.inputMin) / range,
            (color.y - config.inputMin) / range,
            (color.z - config.inputMin) / range);
    }

    // Denormalize a color from [0, 1] to output range.
    static Vec3 denormalize(const Vec3& color, const ColorLUTConfig& config) {
        float range = std::max(0.001f, config.outputMax - config.outputMin);
        return Vec3(
            color.x * range + config.outputMin,
            color.y * range + config.outputMin,
            color.z * range + config.outputMin);
    }

    // Clamp a normalized value to [0, 1].
    static float clamp01(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Sample the LUT at normalized coordinates with nearest-neighbor.
    Vec3 sampleNearest(float nr, float ng, float nb) const {
        nr = clamp01(nr);
        ng = clamp01(ng);
        nb = clamp01(nb);
        int ri = static_cast<int>(nr * (size_ - 1));
        int gi = static_cast<int>(ng * (size_ - 1));
        int bi = static_cast<int>(nb * (size_ - 1));
        return get(ri, gi, bi);
    }

    // Sample the LUT at normalized coordinates with trilinear interpolation.
    Vec3 sampleTrilinear(float nr, float ng, float nb) const {
        nr = clamp01(nr);
        ng = clamp01(ng);
        nb = clamp01(nb);

        // Scale to grid coordinates.
        float fr = nr * (size_ - 1);
        float fg = ng * (size_ - 1);
        float fb = nb * (size_ - 1);

        int r0 = static_cast<int>(std::floor(fr));
        int g0 = static_cast<int>(std::floor(fg));
        int b0 = static_cast<int>(std::floor(fb));

        int r1 = std::min(r0 + 1, size_ - 1);
        int g1 = std::min(g0 + 1, size_ - 1);
        int b1 = std::min(b0 + 1, size_ - 1);
        r0 = std::min(r0, size_ - 1);
        g0 = std::min(g0, size_ - 1);
        b0 = std::min(b0, size_ - 1);

        float fr_frac = fr - r0;
        float fg_frac = fg - g0;
        float fb_frac = fb - b0;

        // Sample the 8 corners.
        Vec3 c000 = get(r0, g0, b0);
        Vec3 c100 = get(r1, g0, b0);
        Vec3 c010 = get(r0, g1, b0);
        Vec3 c110 = get(r1, g1, b0);
        Vec3 c001 = get(r0, g0, b1);
        Vec3 c101 = get(r1, g0, b1);
        Vec3 c011 = get(r0, g1, b1);
        Vec3 c111 = get(r1, g1, b1);

        // Interpolate along R.
        Vec3 c00 = Vec3(
            c000.x + (c100.x - c000.x) * fr_frac,
            c000.y + (c100.y - c000.y) * fr_frac,
            c000.z + (c100.z - c000.z) * fr_frac);
        Vec3 c10 = Vec3(
            c010.x + (c110.x - c010.x) * fr_frac,
            c010.y + (c110.y - c010.y) * fr_frac,
            c010.z + (c110.z - c010.z) * fr_frac);
        Vec3 c01 = Vec3(
            c001.x + (c101.x - c001.x) * fr_frac,
            c001.y + (c101.y - c001.y) * fr_frac,
            c001.z + (c101.z - c001.z) * fr_frac);
        Vec3 c11 = Vec3(
            c011.x + (c111.x - c011.x) * fr_frac,
            c011.y + (c111.y - c011.y) * fr_frac,
            c011.z + (c111.z - c011.z) * fr_frac);

        // Interpolate along G.
        Vec3 c0 = Vec3(
            c00.x + (c10.x - c00.x) * fg_frac,
            c00.y + (c10.y - c00.y) * fg_frac,
            c00.z + (c10.z - c00.z) * fg_frac);
        Vec3 c1 = Vec3(
            c01.x + (c11.x - c01.x) * fg_frac,
            c01.y + (c11.y - c01.y) * fg_frac,
            c01.z + (c11.z - c01.z) * fg_frac);

        // Interpolate along B.
        return Vec3(
            c0.x + (c1.x - c0.x) * fb_frac,
            c0.y + (c1.y - c0.y) * fb_frac,
            c0.z + (c1.z - c0.z) * fb_frac);
    }

    // Sample the LUT at normalized coordinates (trilinear or nearest).
    Vec3 sample(float nr, float ng, float nb) const {
        if (config_.useTrilinear) {
            return sampleTrilinear(nr, ng, nb);
        }
        return sampleNearest(nr, ng, nb);
    }

    // Sample the LUT for a color (normalize -> sample -> denormalize).
    Vec3 apply(const Vec3& color) const {
        if (!config_.enabled) return color;

        Vec3 norm = normalize(color, config_);

        // Apply gamma correction if configured.
        if (config_.gamma > 0.0f && config_.gamma != 1.0f) {
            norm.x = std::pow(norm.x, 1.0f / config_.gamma);
            norm.y = std::pow(norm.y, 1.0f / config_.gamma);
            norm.z = std::pow(norm.z, 1.0f / config_.gamma);
        }

        Vec3 sampled = sample(norm.x, norm.y, norm.z);
        return denormalize(sampled, config_);
    }

    // Get all LUT data (for serialization).
    const std::vector<Vec3>& data() const { return data_; }

    // Set all LUT data at once.
    void setData(const std::vector<Vec3>& data) {
        if (data.size() == data_.size()) {
            data_ = data;
        }
    }

private:
    ColorLUTConfig config_;
    int size_ = 33;
    std::vector<Vec3> data_;
};

// ============================================================================
// ColorLUTRenderer — the main LUT grading system
// ============================================================================

class ColorLUTRenderer {
public:
    explicit ColorLUTRenderer(const ColorLUTConfig& config = {})
        : config_(config), lut_(config) {}

    const ColorLUTConfig& config() const { return config_; }
    void setConfig(const ColorLUTConfig& c) {
        config_ = c;
        lut_.setConfig(c);
    }

    ColorLUT& lut() { return lut_; }
    const ColorLUT& lut() const { return lut_; }

    // Compute the LUT grading result for a single pixel.
    ColorLUTResult computePixel(const ColorLUTInput& input) const {
        ColorLUTResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled) {
            result.color = input.color;
            result.normalizedInput = ColorLUT::normalize(input.color, config_);
            result.interpolatedSample = result.normalizedInput;
            result.valid = true;
            return result;
        }

        // Normalize input.
        Vec3 norm = ColorLUT::normalize(input.color, config_);
        result.normalizedInput = norm;

        // Apply gamma if configured.
        if (config_.gamma > 0.0f && config_.gamma != 1.0f) {
            norm.x = std::pow(norm.x, 1.0f / config_.gamma);
            norm.y = std::pow(norm.y, 1.0f / config_.gamma);
            norm.z = std::pow(norm.z, 1.0f / config_.gamma);
        }

        // Sample LUT.
        Vec3 sampled = lut_.sample(norm.x, norm.y, norm.z);
        result.interpolatedSample = sampled;

        // Denormalize output.
        result.color = ColorLUT::denormalize(sampled, config_);
        result.valid = true;
        return result;
    }

    // Apply LUT to the entire buffer.
    void applyToBuffer(const std::vector<ColorLUTInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            ColorLUTResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // Get the LUT size.
    int lutSize() const { return lut_.size(); }

    // Check if enabled.
    bool isEnabled() const { return config_.enabled; }

    // Set enabled.
    void setEnabled(bool e) { config_.enabled = e; }

private:
    ColorLUTConfig config_;
    ColorLUT lut_;
};

} // namespace fm
