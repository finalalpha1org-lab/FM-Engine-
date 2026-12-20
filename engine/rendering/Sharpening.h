// ============================================================================
// FM Engine — Sharpening System (Unsharp Mask) (Step 29i)
// ----------------------------------------------------------------------------
// Sharpening enhances image detail by increasing contrast at edges. The
// unsharp mask technique works by:
//   1. Blurring the original image (the "unsharp mask").
//   2. Subtracting the blurred image from the original to get a mask of
//      high-contrast edges.
//   3. Adding a scaled version of the edge mask back to the original.
//
// This produces a sharper appearance by amplifying edge contrast while
// leaving flat areas unchanged.
//
//   * SharpeningConfig — system configuration: amount, radius,
//     threshold, softness, channels, mode.
//   * SharpeningInput — per-pixel inputs: color, screen position.
//   * SharpeningResult — the sharpened color result with metadata.
//   * SharpeningBlurrer — Gaussian blur used for the unsharp mask.
//   * SharpeningRenderer — the main system orchestrating the pipeline.
//
// Pipeline:
//   1. Blur the color buffer with a Gaussian kernel (radius = radius).
//   2. For each pixel, compute the edge mask = original - blurred.
//   3. Apply the threshold to suppress low-contrast noise.
//   4. Scale the edge mask by amount and add back to the original.
//
// Ported from standard unsharp mask techniques (MIT licensed).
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
// SharpeningConfig — system configuration
// ============================================================================

struct SharpeningConfig {
    float amount = 1.0f;            // sharpening strength [0, 4]
    float radius = 1.0f;            // blur radius for unsharp mask (pixels)
    float threshold = 0.0f;         // edge threshold (suppress noise below)
    float softness = 1.0f;          // edge softness [0, 1]
    bool applyToAllChannels = true; // apply to R, G, B separately
    bool useLuminanceEdge = false;  // compute edge on luminance only
    bool enabled = true;            // enable sharpening
    bool useSoftThreshold = true;   // smooth threshold transition
};

// ============================================================================
// SharpeningInput — per-pixel inputs
// ============================================================================

struct SharpeningInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// SharpeningResult — sharpened color result
// ============================================================================

struct SharpeningResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // sharpened color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    Vec3 blurredColor{0.0f, 0.0f, 0.0f};  // blurred (unsharp mask) color
    Vec3 edgeMask{0.0f, 0.0f, 0.0f};     // computed edge mask
    float edgeStrength = 0.0f;      // magnitude of the edge
    bool valid = false;             // result is valid
};

// ============================================================================
// ColorBuffer2DS — a 2D color buffer for sharpening
// ============================================================================

class ColorBuffer2DS {
public:
    ColorBuffer2DS() = default;

    explicit ColorBuffer2DS(int width, int height) {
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

    // Sample with bilinear interpolation (clamped at edges).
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
// SharpeningBlurrer — Gaussian blur for the unsharp mask
// ============================================================================

class SharpeningBlurrer {
public:
    explicit SharpeningBlurrer(const SharpeningConfig& config = {})
        : config_(config) {}

    const SharpeningConfig& config() const { return config_; }
    void setConfig(const SharpeningConfig& c) { config_ = c; }

    // Generate a Gaussian kernel of the given radius.
    static std::vector<float> generateGaussianKernel(int radius, float sigma) {
        std::vector<float> kernel(2 * radius + 1, 0.0f);
        float sum = 0.0f;
        float sigma2 = sigma * sigma;

        for (int i = -radius; i <= radius; ++i) {
            float x = static_cast<float>(i);
            float value = std::exp(-(x * x) / (2.0f * sigma2));
            kernel[static_cast<std::size_t>(i + radius)] = value;
            sum += value;
        }

        if (sum > 0.0f) {
            for (float& k : kernel) k /= sum;
        }
        return kernel;
    }

    // Default sigma for a given radius.
    static float defaultSigma(float radius) {
        return std::max(1.0f, radius / 2.0f);
    }

    // Apply separable Gaussian blur to a buffer.
    void blurBuffer(const std::vector<Vec3>& input,
                    std::vector<Vec3>& output,
                    int width, int height,
                    float radius) const {
        if (radius < 1.0f) {
            output = input;
            return;
        }

        int iRadius = static_cast<int>(radius);
        float sigma = defaultSigma(radius);
        std::vector<float> kernel = generateGaussianKernel(iRadius, sigma);

        // Horizontal pass.
        std::vector<Vec3> temp(input.size());
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                Vec3 accum(0, 0, 0);
                for (int k = -iRadius; k <= iRadius; ++k) {
                    int sx = std::max(0, std::min(width - 1, x + k));
                    float weight = kernel[static_cast<std::size_t>(k + iRadius)];
                    Vec3 c = input[static_cast<std::size_t>(y) * width + sx];
                    accum.x += c.x * weight;
                    accum.y += c.y * weight;
                    accum.z += c.z * weight;
                }
                temp[static_cast<std::size_t>(y) * width + x] = accum;
            }
        }

        // Vertical pass.
        output.assign(temp.size(), Vec3(0, 0, 0));
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                Vec3 accum(0, 0, 0);
                for (int k = -iRadius; k <= iRadius; ++k) {
                    int sy = std::max(0, std::min(height - 1, y + k));
                    float weight = kernel[static_cast<std::size_t>(k + iRadius)];
                    Vec3 c = temp[static_cast<std::size_t>(sy) * width + x];
                    accum.x += c.x * weight;
                    accum.y += c.y * weight;
                    accum.z += c.z * weight;
                }
                output[static_cast<std::size_t>(y) * width + x] = accum;
            }
        }
    }

private:
    SharpeningConfig config_;
};

// ============================================================================
// SharpeningRenderer — the main sharpening system
// ============================================================================

class SharpeningRenderer {
public:
    explicit SharpeningRenderer(const SharpeningConfig& config = {})
        : config_(config), blurrer_(config) {}

    const SharpeningConfig& config() const { return config_; }
    void setConfig(const SharpeningConfig& c) {
        config_ = c;
        blurrer_.setConfig(c);
    }

    const SharpeningBlurrer& blurrer() const { return blurrer_; }

    // Compute luminance (ITU-R BT.709).
    static float computeLuminance(const Vec3& color) {
        return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
    }

    // Apply a soft threshold to a value.
    static float softThreshold(float value, float threshold,
                                float softness) {
        if (threshold <= 0.0f) return value;
        if (softness <= 0.0f) {
            return (std::fabs(value) > threshold) ? value : 0.0f;
        }
        float mag = std::fabs(value);
        if (mag <= threshold - softness) return 0.0f;
        if (mag >= threshold + softness) return value;
        // Smooth transition.
        float t = (mag - (threshold - softness)) / (2.0f * softness);
        float sign = value >= 0.0f ? 1.0f : -1.0f;
        return sign * t * t * (3.0f - 2.0f * t) * mag;
    }

    // Compute the sharpened result for a single pixel.
    SharpeningResult computePixel(const SharpeningInput& input,
                                   const std::vector<Vec3>& blurredBuffer,
                                   int width, int height) const {
        SharpeningResult result;
        result.originalColor = input.color;
        result.valid = false;

        if (!config_.enabled || config_.amount <= 0.0f) {
            result.color = input.color;
            result.blurredColor = blurredBuffer.empty() ? input.color : blurredBuffer[0];
            result.edgeMask = Vec3(0, 0, 0);
            result.edgeStrength = 0.0f;
            result.valid = true;
            return result;
        }

        // Get the blurred color at this pixel.
        int ix = static_cast<int>(std::floor(input.screenX));
        int iy = static_cast<int>(std::floor(input.screenY));
        ix = std::max(0, std::min(width - 1, ix));
        iy = std::max(0, std::min(height - 1, iy));
        Vec3 blurred = blurredBuffer[static_cast<std::size_t>(iy) * width + ix];
        result.blurredColor = blurred;

        // Compute the edge mask: original - blurred.
        Vec3 edge(
            input.color.x - blurred.x,
            input.color.y - blurred.y,
            input.color.z - blurred.z);

        // If using luminance edge, compute edge from luminance only.
        if (config_.useLuminanceEdge) {
            float origLum = computeLuminance(input.color);
            float blurLum = computeLuminance(blurred);
            float lumEdge = origLum - blurLum;
            float mask = softThreshold(lumEdge, config_.threshold, config_.softness);
            edge = Vec3(mask, mask, mask);
        } else if (config_.useSoftThreshold) {
            // Apply soft threshold per channel.
            edge.x = softThreshold(edge.x, config_.threshold, config_.softness);
            edge.y = softThreshold(edge.y, config_.threshold, config_.softness);
            edge.z = softThreshold(edge.z, config_.threshold, config_.softness);
        } else {
            // Hard threshold per channel.
            edge.x = std::fabs(edge.x) > config_.threshold ? edge.x : 0.0f;
            edge.y = std::fabs(edge.y) > config_.threshold ? edge.y : 0.0f;
            edge.z = std::fabs(edge.z) > config_.threshold ? edge.z : 0.0f;
        }

        result.edgeMask = edge;

        // Compute edge strength (magnitude of the edge).
        result.edgeStrength = std::sqrt(
            edge.x * edge.x + edge.y * edge.y + edge.z * edge.z);

        // Apply sharpening: original + amount * edge.
        if (config_.applyToAllChannels) {
            result.color = Vec3(
                input.color.x + config_.amount * edge.x,
                input.color.y + config_.amount * edge.y,
                input.color.z + config_.amount * edge.z);
        } else {
            // Apply to luminance only.
            float origLum = computeLuminance(input.color);
            float sharpenedLum = origLum + config_.amount * result.edgeStrength;
            float scale = sharpenedLum > 0.0f ? sharpenedLum / origLum : 1.0f;
            if (origLum <= 0.001f) scale = 1.0f;
            result.color = Vec3(
                input.color.x * scale,
                input.color.y * scale,
                input.color.z * scale);
        }

        // Clamp to valid range.
        result.color.x = std::max(0.0f, std::min(1.0f, result.color.x));
        result.color.y = std::max(0.0f, std::min(1.0f, result.color.y));
        result.color.z = std::max(0.0f, std::min(1.0f, result.color.z));

        result.valid = true;
        return result;
    }

    // Apply sharpening to the entire buffer.
    void applyToBuffer(const std::vector<SharpeningInput>& inputs,
                       int width, int height,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        if (!config_.enabled || config_.amount <= 0.0f) {
            for (std::size_t i = 0; i < inputs.size(); ++i) {
                outColors[i] = inputs[i].color;
            }
            return;
        }

        // Extract colors from inputs.
        std::vector<Vec3> colors(inputs.size());
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            colors[i] = inputs[i].color;
        }

        // Blur the buffer (unsharp mask).
        std::vector<Vec3> blurred;
        blurrer_.blurBuffer(colors, blurred, width, height, config_.radius);

        // Apply sharpening per pixel.
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            SharpeningResult result = computePixel(inputs[i], blurred, width, height);
            outColors[i] = result.color;
        }
    }

    // Get the sharpening amount.
    float amount() const { return config_.amount; }

    // Set the sharpening amount.
    void setAmount(float a) { config_.amount = a; }

    // Get the radius.
    float radius() const { return config_.radius; }

    // Set the radius.
    void setRadius(float r) { config_.radius = r; }

    // Get the threshold.
    float threshold() const { return config_.threshold; }

    // Set the threshold.
    void setThreshold(float t) { config_.threshold = t; }

private:
    SharpeningConfig config_;
    SharpeningBlurrer blurrer_;
};

} // namespace fm
