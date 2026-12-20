// ============================================================================
// FM Engine — Lens Distortion System (Step 29f)
// ----------------------------------------------------------------------------
// Lens distortion simulates the optical imperfections of real camera lenses.
// The system applies barrel distortion (outward bulge at edges), pincushion
// distortion (inward pinch at edges), and chromatic aberration (different
// color channels sampled at slightly offset positions) to an image.
//
//   * LensDistortionConfig — system configuration: distortion amount,
//     chromatic aberration, center offset, radial falloff, type.
//   * LensDistortionInput — per-pixel inputs: color, screen position.
//   * LensDistortionResult — the distorted color result with metadata.
//   * LensDistortionSampler — samples the color buffer at distorted
//     coordinates (radial distortion + chromatic aberration).
//   * LensDistortionRenderer — the main system orchestrating the pipeline.
//
// Pipeline:
//   1. For each pixel, compute its normalized offset from the center.
//   2. Apply radial distortion to the offset (barrel or pincushion).
//   3. For chromatic aberration, offset the sample positions per channel.
//   4. Sample the color buffer at the distorted positions.
//   5. The output is the resampled color at the distorted position.
//
// Ported from standard lens distortion post-processing techniques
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
// LensDistortionConfig — system configuration
// ============================================================================

struct LensDistortionConfig {
    float distortionAmount = 0.1f;  // distortion strength [-1, 1]
    float chromaticAberration = 0.0f;  // chromatic aberration amount [0, 1]
    float centerX = 0.5f;           // distortion center x (normalized)
    float centerY = 0.5f;           // distortion center y (normalized)
    float radialFalloff = 2.0f;     // radial falloff exponent
    float chromaticFalloff = 1.0f;  // chromatic aberration radial falloff
    bool useBarrel = true;          // positive distortion = barrel
    bool useChromaticAberration = false;  // enable chromatic aberration
    bool enabled = true;            // enable lens distortion
    int sampleCount = 1;            // samples per pixel (1 = bilinear)
};

// ============================================================================
// LensDistortionInput — per-pixel inputs
// ============================================================================

struct LensDistortionInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
    float normalizedX = 0.0f;       // normalized position x (0..1)
    float normalizedY = 0.0f;       // normalized position y (0..1)
};

// ============================================================================
// LensDistortionResult — distorted color result
// ============================================================================

struct LensDistortionResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // distorted color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    float distortionAmount = 0.0f;  // distortion applied at this pixel
    float radialDistance = 0.0f;    // radial distance from center
    float sampleX = 0.0f;           // sampled x position
    float sampleY = 0.0f;           // sampled y position
    bool valid = false;             // result is valid
};

// ============================================================================
// ColorBuffer2DLD — a 2D color buffer for lens distortion sampling
// ============================================================================

class ColorBuffer2DLD {
public:
    ColorBuffer2DLD() = default;

    explicit ColorBuffer2DLD(int width, int height) {
        resize(width, height);
    }

    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        pixels_.assign(static_cast<std::size_t>(width) * height, Vec3(0, 0, 0));
    }

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t size() const { return pixels_.size(); }

    void setPixel(int x, int y, const Vec3& color) {
        if (x >= 0 && x < width_ && y >= 0 && y < height_) {
            pixels_[static_cast<std::size_t>(y) * width_ + x] = color;
        }
    }

    Vec3 getPixel(int x, int y) const {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) return Vec3(0, 0, 0);
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Sample with bilinear interpolation.
    Vec3 sampleBilinear(float x, float y) const {
        float fx = x - std::floor(x);
        float fy = y - std::floor(y);

        int x0 = static_cast<int>(std::floor(x));
        int y0 = static_cast<int>(std::floor(y));
        int x1 = x0 + 1;
        int y1 = y0 + 1;

        x0 = std::max(0, std::min(width_ - 1, x0));
        x1 = std::max(0, std::min(width_ - 1, x1));
        y0 = std::max(0, std::min(height_ - 1, y0));
        y1 = std::max(0, std::min(height_ - 1, y1));

        Vec3 c00 = pixels_[static_cast<std::size_t>(y0) * width_ + x0];
        Vec3 c10 = pixels_[static_cast<std::size_t>(y0) * width_ + x1];
        Vec3 c01 = pixels_[static_cast<std::size_t>(y1) * width_ + x0];
        Vec3 c11 = pixels_[static_cast<std::size_t>(y1) * width_ + x1];

        Vec3 top = Vec3(
            c00.x + (c10.x - c00.x) * fx,
            c00.y + (c10.y - c00.y) * fx,
            c00.z + (c10.z - c00.z) * fx);
        Vec3 bot = Vec3(
            c01.x + (c11.x - c01.x) * fx,
            c01.y + (c11.y - c01.y) * fx,
            c01.z + (c11.z - c01.z) * fx);

        return Vec3(
            top.x + (bot.x - top.x) * fy,
            top.y + (bot.y - top.y) * fy,
            top.z + (bot.z - top.z) * fy);
    }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<Vec3> pixels_;
};

// ============================================================================
// LensDistortionSampler — samples color buffer at distorted positions
// ============================================================================

class LensDistortionSampler {
public:
    explicit LensDistortionSampler(const LensDistortionConfig& config = {})
        : config_(config) {}

    const LensDistortionConfig& config() const { return config_; }
    void setConfig(const LensDistortionConfig& c) { config_ = c; }

    // Compute the normalized offset from the distortion center.
    // Returns (dx, dy) where each is in [-0.5, 0.5] for a centered image.
    static Vec2 computeOffset(float nx, float ny,
                               float cx, float cy) {
        return Vec2(nx - cx, ny - cy);
    }

    // Compute the radial distance from the center.
    static float computeRadialDistance(float dx, float dy) {
        return std::sqrt(dx * dx + dy * dy);
    }

    // Apply radial distortion to an offset.
    // DistortionAmount > 0: barrel (outward bulge at edges).
    // DistortionAmount < 0: pincushion (inward pinch at edges).
    // The distortion is weighted by the radial distance^falloff.
    static Vec2 applyRadialDistortion(float dx, float dy,
                                       const LensDistortionConfig& config) {
        if (!config.enabled || std::fabs(config.distortionAmount) < 0.0001f) {
            return Vec2(dx, dy);
        }

        float r = computeRadialDistance(dx, dy);
        if (r < 0.0001f) return Vec2(dx, dy);

        // Compute the distortion factor.
        // Barrel (positive): scale factor increases with distance.
        // Pincushion (negative): scale factor decreases with distance.
        float factor = 1.0f + config.distortionAmount *
                          std::pow(r, config.radialFalloff);

        return Vec2(dx * factor, dy * factor);
    }

    // Compute the chromatic aberration offset for a channel.
    // Red gets a positive offset, blue gets a negative offset,
    // green stays at the distorted position.
    static Vec2 computeChromaticOffset(float dx, float dy, int channel,
                                       const LensDistortionConfig& config) {
        if (!config.useChromaticAberration ||
            config.chromaticAberration < 0.0001f) {
            return Vec2(0, 0);
        }

        float r = computeRadialDistance(dx, dy);
        float aberration = config.chromaticAberration *
                            std::pow(r, config.chromaticFalloff);

        // Channel 0 = red (positive offset), 2 = blue (negative).
        float sign = (channel == 0) ? 1.0f : (channel == 2) ? -1.0f : 0.0f;

        // Offset is along the radial direction.
        float norm = r > 0.0001f ? 1.0f / r : 0.0f;
        return Vec2(dx * norm * sign * aberration,
                    dy * norm * sign * aberration);
    }

    // Compute the distorted sample position for a pixel.
    static Vec2 computeSamplePosition(float nx, float ny,
                                       const LensDistortionConfig& config) {
        Vec2 offset = computeOffset(nx, ny, config.centerX, config.centerY);
        Vec2 distorted = applyRadialDistortion(offset.x, offset.y, config);
        return Vec2(distorted.x + config.centerX,
                    distorted.y + config.centerY);
    }

    // Sample the color buffer at a distorted position with chromatic
    // aberration (per-channel offset).
    Vec3 sampleWithAberration(const ColorBuffer2DLD& buffer,
                               float sampleX, float sampleY,
                               float nx, float ny) const {
        if (!config_.useChromaticAberration ||
            config_.chromaticAberration < 0.0001f) {
            return buffer.sampleBilinear(sampleX, sampleY);
        }

        Vec2 offset = computeOffset(nx, ny, config_.centerX, config_.centerY);
        Vec3 result;

        // Red channel: offset in radial direction.
        Vec2 redOffset = computeChromaticOffset(offset.x, offset.y, 0, config_);
        result.x = buffer.sampleBilinear(
            sampleX + redOffset.x, sampleY + redOffset.y).x;

        // Green channel: no offset.
        result.y = buffer.sampleBilinear(sampleX, sampleY).y;

        // Blue channel: opposite offset.
        Vec2 blueOffset = computeChromaticOffset(offset.x, offset.y, 2, config_);
        result.z = buffer.sampleBilinear(
            sampleX + blueOffset.x, sampleY + blueOffset.y).z;

        return result;
    }

private:
    LensDistortionConfig config_;
};

// ============================================================================
// LensDistortionRenderer — the main lens distortion system
// ============================================================================

class LensDistortionRenderer {
public:
    explicit LensDistortionRenderer(const LensDistortionConfig& config = {})
        : config_(config), sampler_(config) {}

    const LensDistortionConfig& config() const { return config_; }
    void setConfig(const LensDistortionConfig& c) {
        config_ = c;
        sampler_.setConfig(c);
    }

    const LensDistortionSampler& sampler() const { return sampler_; }

    // Compute the lens distortion result for a single pixel.
    LensDistortionResult computePixel(const LensDistortionInput& input,
                                       const ColorBuffer2DLD& buffer) const {
        LensDistortionResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled || std::fabs(config_.distortionAmount) < 0.0001f) {
            result.color = input.color;
            result.distortionAmount = 0.0f;
            result.radialDistance = 0.0f;
            result.sampleX = input.screenX;
            result.sampleY = input.screenY;
            result.valid = true;
            return result;
        }

        // Compute normalized position (0..1 within the buffer).
        float nx = input.normalizedX;
        float ny = input.normalizedY;

        // Compute the distorted sample position.
        Vec2 samplePos = LensDistortionSampler::computeSamplePosition(nx, ny, config_);

        // Convert to buffer coordinates.
        float sampleX = samplePos.x * buffer.width();
        float sampleY = samplePos.y * buffer.height();

        // Sample the buffer at the distorted position.
        result.color = sampler_.sampleWithAberration(
            buffer, sampleX, sampleY, nx, ny);

        // Compute metadata.
        Vec2 offset = LensDistortionSampler::computeOffset(
            nx, ny, config_.centerX, config_.centerY);
        result.radialDistance = LensDistortionSampler::computeRadialDistance(
            offset.x, offset.y);
        result.distortionAmount = config_.distortionAmount;
        result.sampleX = sampleX;
        result.sampleY = sampleY;
        result.valid = true;
        return result;
    }

    // Apply lens distortion to the entire buffer.
    void applyToBuffer(const std::vector<LensDistortionInput>& inputs,
                       const ColorBuffer2DLD& buffer,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            LensDistortionResult result = computePixel(inputs[i], buffer);
            outColors[i] = result.color;
        }
    }

    // Get the distortion amount.
    float distortionAmount() const { return config_.distortionAmount; }

    // Set the distortion amount.
    void setDistortionAmount(float d) { config_.distortionAmount = d; }

    // Get the chromatic aberration.
    float chromaticAberration() const { return config_.chromaticAberration; }

    // Set the chromatic aberration.
    void setChromaticAberration(float c) { config_.chromaticAberration = c; }

    // Get the distortion center.
    Vec2 distortionCenter() const { return Vec2(config_.centerX, config_.centerY); }

    // Set the distortion center.
    void setDistortionCenter(float cx, float cy) {
        config_.centerX = cx;
        config_.centerY = cy;
    }

private:
    LensDistortionConfig config_;
    LensDistortionSampler sampler_;
};

} // namespace fm
