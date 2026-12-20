// ============================================================================
// FM Engine — Bloom System (Step 29d)
// ----------------------------------------------------------------------------
// Bloom creates a glow around bright areas of an image, simulating the
// effect of light scattering in a camera lens. The system extracts bright
// pixels above a threshold, blurs them at multiple resolutions (mip chain),
// and composites the blurred result back onto the original image.
//
//   * BloomConfig — system configuration: threshold, soft threshold,
//     intensity, radius, iterations, mip levels, pre-filter, composite.
//   * BloomInput — per-pixel inputs: color, brightness, position.
//   * BloomMip — a single mip level: resolution, color buffer, brightness.
//   * BloomResult — the final bloom composite result.
//   * BloomExtractor — extracts bright pixels above the threshold.
//   * BloomBlurrer — applies separable Gaussian blur at a given radius.
//   * BloomComposer — composites the blurred bloom back onto the image.
//   * BloomRenderer — the main system orchestrating the full pipeline.
//
// Pipeline:
//   1. Extract bright pixels (above threshold) into a bright buffer.
//   2. Build a mip chain by downsampling the bright buffer.
//   3. Blur each mip level with a separable Gaussian kernel.
//   4. Upsample and combine the blurred mips (importance-weighted).
//   5. Composite the bloom color onto the original image.
//
// Ported from standard bloom post-processing techniques (MIT licensed).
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
// BloomConfig — system configuration
// ============================================================================

struct BloomConfig {
    float threshold = 0.8f;         // brightness threshold [0, 1]
    float softThreshold = 0.0f;     // soft threshold range [0, 1]
    float intensity = 1.0f;         // bloom intensity
    float radius = 4.0f;            // blur radius (pixels)
    int iterations = 1;             // blur iterations per mip
    int mipLevels = 5;              // mip chain depth
    float mipBrightness = 1.0f;     // per-mip brightness scaling
    float mipFadeStart = 0.0f;      // mip level where fade starts (0 = no fade)
    float mipFadeEnd = 0.0f;        // mip level where fade ends (0 = no fade)
    bool useSoftThreshold = true;   // smooth threshold transition
    bool useSeparableBlur = true;   // separable Gaussian blur
    bool enabled = true;            // enable bloom
    float prefilterWeight = 1.0f;   // bright extraction weight
    float compositeWeight = 1.0f;   // bloom composite weight
};

// ============================================================================
// BloomInput — per-pixel inputs
// ============================================================================

struct BloomInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float brightness = 0.0f;        // luminance/brightness [0, 1]
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// BloomMip — a single mip level
// ============================================================================

struct BloomMip {
    int width = 0;                  // mip width
    int height = 0;                 // mip height
    std::vector<Vec3> colors;       // bright color buffer at this mip
    float brightnessScale = 1.0f;   // brightness multiplier for this mip
};

// ============================================================================
// BloomResult — final bloom composite
// ============================================================================

struct BloomResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // bloom color to composite
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original image color
    Vec3 finalColor{0.0f, 0.0f, 0.0f};    // composited final color
    float brightness = 0.0f;        // pixel brightness
    float bloomAmount = 0.0f;       // bloom contribution
    float threshold = 0.0f;         // threshold used
    bool isBright = false;          // pixel is bright (contributes to bloom)
    bool valid = false;             // result is valid
};

// ============================================================================
// BloomExtractor — extracts bright pixels
// ============================================================================

class BloomExtractor {
public:
    explicit BloomExtractor(const BloomConfig& config = {})
        : config_(config) {}

    const BloomConfig& config() const { return config_; }
    void setConfig(const BloomConfig& c) { config_ = c; }

    // Compute the brightness of a color (luminance).
    static float computeBrightness(const Vec3& color) {
        // ITU-R BT.709 luma.
        return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
    }

    // Apply a soft threshold: pixels below the threshold are 0,
    // pixels above are 1, with a smooth transition in between.
    static float softThreshold(float brightness, float threshold,
                                float softRange) {
        if (softRange <= 0.0f) {
            // Hard threshold.
            return brightness >= threshold ? 1.0f : 0.0f;
        }
        float lower = threshold - softRange;
        float upper = threshold + softRange;
        if (brightness <= lower) return 0.0f;
        if (brightness >= upper) return 1.0f;
        // Smoothstep transition.
        float t = (brightness - lower) / (upper - lower);
        return t * t * (3.0f - 2.0f * t);
    }

    // Extract the bright contribution of a pixel.
    // Returns the bright color (masked by threshold) and the mask value.
    static Vec3 extractBright(const Vec3& color, float brightness,
                               const BloomConfig& config) {
        if (!config.enabled) return Vec3(0, 0, 0);

        float mask = softThreshold(brightness, config.threshold,
                                    config.softThreshold);
        if (mask <= 0.0f) return Vec3(0, 0, 0);

        // Subtract the threshold from the color to avoid blooming mid-tones.
        Vec3 result = color;
        // Normalize the color by brightness to avoid color shift.
        if (brightness > 0.001f) {
            result.x = std::max(0.0f, result.x - config.threshold * result.x / brightness);
            result.y = std::max(0.0f, result.y - config.threshold * result.y / brightness);
            result.z = std::max(0.0f, result.z - config.threshold * result.z / brightness);
        }
        // Apply mask.
        result.x *= mask;
        result.y *= mask;
        result.z *= mask;
        return result;
    }

    // Extract bright pixels into a bright buffer.
    std::vector<Vec3> extractBuffer(const std::vector<BloomInput>& inputs) const {
        std::vector<Vec3> brightBuffer(inputs.size(), Vec3(0, 0, 0));
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            brightBuffer[i] = extractBright(inputs[i].color,
                                              inputs[i].brightness, config_);
        }
        return brightBuffer;
    }

private:
    BloomConfig config_;
};

// ============================================================================
// BloomBlurrer — separable Gaussian blur
// ============================================================================

class BloomBlurrer {
public:
    explicit BloomBlurrer(const BloomConfig& config = {})
        : config_(config) {}

    const BloomConfig& config() const { return config_; }
    void setConfig(const BloomConfig& c) { config_ = c; }

    // Generate a Gaussian kernel of the given radius.
    // Kernel size is 2*radius + 1.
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

        // Normalize.
        if (sum > 0.0f) {
            for (float& k : kernel) k /= sum;
        }

        return kernel;
    }

    // Default sigma for a given radius (standard: radius / 2).
    static float defaultSigma(float radius) {
        return std::max(1.0f, radius / 2.0f);
    }

    // Apply a 1D Gaussian blur horizontally to a buffer.
    static void blurHorizontal(const std::vector<Vec3>& input,
                               std::vector<Vec3>& output,
                               int width, int height,
                               const std::vector<float>& kernel,
                               int radius) {
        output.assign(input.size(), Vec3(0, 0, 0));
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                Vec3 accum(0, 0, 0);
                for (int k = -radius; k <= radius; ++k) {
                    int sx = x + k;
                    // Clamp to edges.
                    sx = std::max(0, std::min(width - 1, sx));
                    float weight = kernel[static_cast<std::size_t>(k + radius)];
                    Vec3 c = input[static_cast<std::size_t>(y) * width + sx];
                    accum.x += c.x * weight;
                    accum.y += c.y * weight;
                    accum.z += c.z * weight;
                }
                output[static_cast<std::size_t>(y) * width + x] = accum;
            }
        }
    }

    // Apply a 1D Gaussian blur vertically to a buffer.
    static void blurVertical(const std::vector<Vec3>& input,
                              std::vector<Vec3>& output,
                              int width, int height,
                              const std::vector<float>& kernel,
                              int radius) {
        output.assign(input.size(), Vec3(0, 0, 0));
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                Vec3 accum(0, 0, 0);
                for (int k = -radius; k <= radius; ++k) {
                    int sy = y + k;
                    sy = std::max(0, std::min(height - 1, sy));
                    float weight = kernel[static_cast<std::size_t>(k + radius)];
                    Vec3 c = input[static_cast<std::size_t>(sy) * width + x];
                    accum.x += c.x * weight;
                    accum.y += c.y * weight;
                    accum.z += c.z * weight;
                }
                output[static_cast<std::size_t>(y) * width + x] = accum;
            }
        }
    }

    // Apply separable Gaussian blur to a buffer.
    void blurBuffer(std::vector<Vec3>& buffer, int width, int height,
                    float radius) const {
        if (!config_.enabled || radius < 1.0f) return;

        int iRadius = static_cast<int>(radius);
        float sigma = defaultSigma(radius);
        std::vector<float> kernel = generateGaussianKernel(iRadius, sigma);

        if (!config_.useSeparableBlur) {
            // Fallback: simple box blur.
            blurHorizontal(buffer, buffer, width, height, kernel, iRadius);
            return;
        }

        // Two-pass separable: horizontal then vertical.
        std::vector<Vec3> temp(buffer.size());
        blurHorizontal(buffer, temp, width, height, kernel, iRadius);
        blurVertical(temp, buffer, width, height, kernel, iRadius);
    }

private:
    BloomConfig config_;
};

// ============================================================================
// BloomComposer — composites bloom onto the image
// ============================================================================

class BloomComposer {
public:
    explicit BloomComposer(const BloomConfig& config = {})
        : config_(config) {}

    const BloomConfig& config() const { return config_; }
    void setConfig(const BloomConfig& c) { config_ = c; }

    // Composite bloom color onto original color.
    // finalColor = original + bloom * intensity * weight
    static Vec3 composite(const Vec3& original, const Vec3& bloom,
                          const BloomConfig& config) {
        if (!config.enabled) return original;
        return Vec3(
            original.x + bloom.x * config.intensity * config.compositeWeight,
            original.y + bloom.y * config.intensity * config.compositeWeight,
            original.z + bloom.z * config.intensity * config.compositeWeight);
    }

    // Composite a full buffer.
    static void compositeBuffer(const std::vector<Vec3>& original,
                                const std::vector<Vec3>& bloom,
                                std::vector<Vec3>& output,
                                const BloomConfig& config) {
        output.resize(original.size());
        for (std::size_t i = 0; i < original.size(); ++i) {
            output[i] = composite(original[i], bloom[i], config);
        }
    }

private:
    BloomConfig config_;
};

// ============================================================================
// BloomRenderer — the main bloom system
// ============================================================================

class BloomRenderer {
public:
    explicit BloomRenderer(const BloomConfig& config = {})
        : config_(config),
          extractor_(config),
          blurrer_(config),
          composer_(config) {}

    const BloomConfig& config() const { return config_; }
    void setConfig(const BloomConfig& c) {
        config_ = c;
        extractor_.setConfig(c);
        blurrer_.setConfig(c);
        composer_.setConfig(c);
    }

    const BloomExtractor& extractor() const { return extractor_; }
    const BloomBlurrer& blurrer() const { return blurrer_; }
    const BloomComposer& composer() const { return composer_; }

    // Compute the bloom result for a single pixel.
    // This is a CPU simplified version: extracts bright contribution,
    // applies a small blur from neighboring bright pixels, and composites.
    BloomResult computePixel(const BloomInput& input,
                              const std::vector<Vec3>& brightBuffer,
                              int width, int height) const {
        BloomResult result;
        result.originalColor = input.color;
        result.brightness = input.brightness;
        result.threshold = config_.threshold;
        result.valid = false;

        if (!config_.enabled) {
            result.finalColor = input.color;
            result.bloomAmount = 0.0f;
            result.isBright = false;
            result.valid = true;
            return result;
        }

        // Check if bright.
        float mask = BloomExtractor::softThreshold(
            input.brightness, config_.threshold, config_.softThreshold);
        result.isBright = mask > 0.0f;

        // Simple blur: average bright neighbors within the radius.
        int ix = static_cast<int>(input.screenX);
        int iy = static_cast<int>(input.screenY);
        int radius = static_cast<int>(std::max(1.0f, config_.radius));

        Vec3 blurredBright(0, 0, 0);
        float totalWeight = 0.0f;
        int sampleCount = 0;

        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                int sx = ix + dx;
                int sy = iy + dy;
                if (sx < 0 || sx >= width || sy < 0 || sy >= height) continue;

                float dist = std::sqrt(
                    static_cast<float>(dx * dx + dy * dy));
                float weight = 1.0f / (1.0f + dist * dist);
                Vec3 c = brightBuffer[static_cast<std::size_t>(sy) * width + sx];
                blurredBright.x += c.x * weight;
                blurredBright.y += c.y * weight;
                blurredBright.z += c.z * weight;
                totalWeight += weight;
                sampleCount++;
            }
        }

        if (totalWeight > 0.0f) {
            blurredBright.x /= totalWeight;
            blurredBright.y /= totalWeight;
            blurredBright.z /= totalWeight;
        }

        // Apply intensity and mip brightness.
        blurredBright.x *= config_.intensity * config_.mipBrightness;
        blurredBright.y *= config_.intensity * config_.mipBrightness;
        blurredBright.z *= config_.intensity * config_.mipBrightness;

        result.color = blurredBright;
        result.bloomAmount = std::sqrt(
            blurredBright.x * blurredBright.x +
            blurredBright.y * blurredBright.y +
            blurredBright.z * blurredBright.z);
        result.finalColor = BloomComposer::composite(input.color, blurredBright, config_);
        result.valid = true;
        return result;
    }

    // Apply the full bloom pipeline to a buffer.
    void applyToBuffer(const std::vector<BloomInput>& inputs,
                       int width, int height,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        // 1. Extract bright buffer.
        std::vector<Vec3> brightBuffer = extractor_.extractBuffer(inputs);

        // 2. Blur the bright buffer.
        if (config_.enabled && config_.radius >= 1.0f) {
            // Create a mutable copy for blurring.
            std::vector<Vec3> blurred = brightBuffer;
            // Apply blur iterations.
            for (int i = 0; i < config_.iterations; ++i) {
                std::vector<Vec3> temp = blurred;
                blurrer_.blurBuffer(temp, width, height, config_.radius);
                // Blend with previous iteration for smoother results.
                for (std::size_t j = 0; j < temp.size(); ++j) {
                    blurred[j].x = 0.5f * blurred[j].x + 0.5f * temp[j].x;
                    blurred[j].y = 0.5f * blurred[j].y + 0.5f * temp[j].y;
                    blurred[j].z = 0.5f * blurred[j].z + 0.5f * temp[j].z;
                }
            }
            brightBuffer = blurred;
        }

        // 3. Composite.
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            BloomResult result = computePixel(inputs[i], brightBuffer, width, height);
            outColors[i] = result.finalColor;
        }
    }

    // Build a mip chain from the bright buffer.
    std::vector<BloomMip> buildMipChain(const std::vector<Vec3>& brightBuffer,
                                         int width, int height) const {
        std::vector<BloomMip> mips;
        BloomMip mip0;
        mip0.width = width;
        mip0.height = height;
        mip0.colors = brightBuffer;
        mip0.brightnessScale = 1.0f;
        mips.push_back(mip0);

        int curW = width;
        int curH = height;
        std::vector<Vec3> curBuffer = brightBuffer;

        for (int level = 1; level < config_.mipLevels; ++level) {
            curW = std::max(1, curW / 2);
            curH = std::max(1, curH / 2);

            BloomMip mip;
            mip.width = curW;
            mip.height = curH;
            mip.colors.resize(static_cast<std::size_t>(curW) * curH, Vec3(0, 0, 0));

            // Box-filter downsample.
            for (int y = 0; y < curH; ++y) {
                for (int x = 0; x < curW; ++x) {
                    int srcX = x * 2;
                    int srcY = y * 2;
                    Vec3 c00 = curBuffer[static_cast<std::size_t>(srcY) * (curW * 2) + srcX];
                    Vec3 c10 = curBuffer[static_cast<std::size_t>(srcY) * (curW * 2) + srcX + 1];
                    Vec3 c01 = curBuffer[static_cast<std::size_t>(srcY + 1) * (curW * 2) + srcX];
                    Vec3 c11 = curBuffer[static_cast<std::size_t>(srcY + 1) * (curW * 2) + srcX + 1];

                    mip.colors[static_cast<std::size_t>(y) * curW + x] = Vec3(
                        (c00.x + c10.x + c01.x + c11.x) * 0.25f,
                        (c00.y + c10.y + c01.y + c11.y) * 0.25f,
                        (c00.z + c10.z + c01.z + c11.z) * 0.25f);
                }
            }

            // Apply mip brightness scaling and fade.
            float fade = 1.0f;
            if (config_.mipFadeEnd > config_.mipFadeStart) {
                float t = (static_cast<float>(level) - config_.mipFadeStart) /
                          (config_.mipFadeEnd - config_.mipFadeStart);
                fade = std::max(0.0f, std::min(1.0f, 1.0f - t));
            }
            mip.brightnessScale = config_.mipBrightness * fade;

            mips.push_back(mip);
            curBuffer = mip.colors;
        }

        return mips;
    }

    // Get the threshold.
    float threshold() const { return config_.threshold; }

    // Set the threshold.
    void setThreshold(float t) { config_.threshold = t; }

    // Get the intensity.
    float intensity() const { return config_.intensity; }

    // Set the intensity.
    void setIntensity(float i) { config_.intensity = i; }

private:
    BloomConfig config_;
    BloomExtractor extractor_;
    BloomBlurrer blurrer_;
    BloomComposer composer_;
};

} // namespace fm
