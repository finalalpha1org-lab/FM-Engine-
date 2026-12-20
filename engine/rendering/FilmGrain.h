// ============================================================================
// FM Engine — Film Grain System (Step 29e)
// ----------------------------------------------------------------------------
// Film grain adds stochastic noise to an image, simulating the random
// silver-halide grain structure of analog film stock. The amount of grain
// is typically modulated by luminance (more grain in shadows, less in
// highlights) and by exposure/ISO settings.
//
//   * GrainConfig — system configuration: intensity, grain size,
//     monochrome, luminance influence, ISO, exposure, sample count.
//   * GrainInput — per-pixel inputs: color, brightness, position.
//   * GrainResult — the grained color result.
//   * GrainNoiseGenerator — generates noise samples (Perlin-like,
//     value noise, seeded RNG).
//   * GrainApplier — applies grain to a color buffer.
//   * GrainRenderer — the main system orchestrating the full pipeline.
//
// Pipeline:
//   1. Generate a noise buffer (value noise with luminance weighting).
//   2. For each pixel, compute the grain amount based on brightness.
//   3. Sample the noise buffer at the pixel position (possibly with
//      grain-size-based offset).
//   4. Add the noise to the color channels (monochrome or per-channel).
//
// Ported from standard film grain post-processing techniques (MIT licensed).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>
#include <random>

namespace fm {

// ============================================================================
// GrainConfig — system configuration
// ============================================================================

struct GrainConfig {
    float intensity = 0.3f;         // grain intensity [0, 1]
    float grainSize = 1.0f;         // grain size (pixels; larger = coarser)
    bool monochrome = true;         // use same noise for all channels
    float luminanceWeight = 1.0f;   // how much brightness affects grain
    float shadowBoost = 1.5f;       // grain multiplier in shadows
    float highlightDamp = 0.5f;     // grain multiplier in highlights
    int sampleCount = 1;            // noise samples per grain cell
    float seed = 42.0f;             // noise seed
    bool enabled = true;            // enable grain
    float chromaWeight = 0.5f;      // per-channel noise weight (when monochrome=false)
    float exposure = 1.0f;          // exposure factor
    float iso = 800.0f;             // ISO value (affects grain amount)
};

// ============================================================================
// GrainInput — per-pixel inputs
// ============================================================================

struct GrainInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float brightness = 0.0f;        // luminance/brightness [0, 1]
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// GrainResult — grained color result
// ============================================================================

struct GrainResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // grained color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original image color
    float grainAmount = 0.0f;       // grain amount applied at this pixel
    float brightness = 0.0f;        // pixel brightness
    bool valid = false;             // result is valid
};

// ============================================================================
// GrainNoiseGenerator — generates noise for grain
// ============================================================================

class GrainNoiseGenerator {
public:
    explicit GrainNoiseGenerator(const GrainConfig& config = {})
        : config_(config) {
        // Seed the PRNG from the config seed.
        rng_.seed(static_cast<std::uint32_t>(config_.seed));
    }

    const GrainConfig& config() const { return config_; }
    void setConfig(const GrainConfig& c) {
        config_ = c;
        rng_.seed(static_cast<std::uint32_t>(c.seed));
    }

    // Generate a random value in [-1, 1].
    float randomValue() {
        return 2.0f * rng_() / static_cast<float>(std::numeric_limits<std::uint32_t>::max()) - 1.0f;
    }

    // Generate a random value in [0, 1].
    float randomUnit() {
        return static_cast<float>(rng_()) / static_cast<float>(std::numeric_limits<std::uint32_t>::max());
    }

    // Value noise: smooth interpolation between random grid values.
    // This produces coherent grain (grains don't jump randomly per pixel).
    float valueNoise(float x, float y) const {
        float ix = std::floor(x);
        float iy = std::floor(y);
        float fx = x - ix;
        float fy = y - iy;

        // Smoothstep interpolation.
        float ux = fx * fx * (3.0f - 2.0f * fx);
        float uy = fy * fy * (3.0f - 2.0f * fy);

        // Hash the grid coordinates to get random values.
        float v00 = hashValue(ix, iy);
        float v10 = hashValue(ix + 1.0f, iy);
        float v01 = hashValue(ix, iy + 1.0f);
        float v11 = hashValue(ix + 1.0f, iy + 1.0f);

        float top = v00 + (v10 - v00) * ux;
        float bot = v01 + (v11 - v01) * ux;
        return top + (bot - top) * uy;
    }

    // 2D value noise returning [-1, 1].
    float valueNoiseSigned(float x, float y) const {
        return valueNoise(x, y) * 2.0f - 1.0f;
    }

    // Generate a full noise buffer of the given dimensions.
    // Each grain cell is one value noise sample.
    std::vector<float> generateNoiseBuffer(int width, int height) const {
        int gw = std::max(1, static_cast<int>(std::ceil(
            static_cast<float>(width) / config_.grainSize)));
        int gh = std::max(1, static_cast<int>(std::ceil(
            static_cast<float>(height) / config_.grainSize)));

        // Generate grain grid.
        std::vector<float> grain(static_cast<std::size_t>(gw) * gh, 0.0f);
        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                float noise = valueNoiseSigned(
                    static_cast<float>(x) * config_.seed + 1.3f,
                    static_cast<float>(y) * config_.seed + 2.7f);
                grain[static_cast<std::size_t>(y) * gw + x] = noise;
            }
        }

        // Expand to full resolution using nearest-neighbor grain cells.
        // Each grain cell covers grainSize x grainSize pixels with the
        // same noise value, producing hard grain boundaries like real film.
        std::vector<float> buffer(static_cast<std::size_t>(width) * height, 0.0f);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int ix = static_cast<int>(static_cast<float>(x) / config_.grainSize);
                int iy = static_cast<int>(static_cast<float>(y) / config_.grainSize);
                ix = std::max(0, std::min(gw - 1, ix));
                iy = std::max(0, std::min(gh - 1, iy));
                buffer[static_cast<std::size_t>(y) * width + x] =
                    grain[static_cast<std::size_t>(iy) * gw + ix];
            }
        }

        return buffer;
    }

    // Hash a 2D coordinate to a value in [0, 1].
    static float hashValue(float x, float y) {
        // Simple hash: mix coordinates.
        float h = std::sin(x * 127.1f + y * 311.7f) * 43758.5453123f;
        return h - std::floor(h);
    }

private:
    GrainConfig config_;
    std::mt19937 rng_;
};

// ============================================================================
// GrainApplier — applies grain to colors
// ============================================================================

class GrainApplier {
public:
    explicit GrainApplier(const GrainConfig& config = {})
        : config_(config) {}

    const GrainConfig& config() const { return config_; }
    void setConfig(const GrainConfig& c) { config_ = c; }

    // Compute the grain amount at a pixel based on brightness.
    // Grain is stronger in shadows, weaker in highlights.
    static float computeGrainAmount(float brightness, const GrainConfig& config) {
        if (!config.enabled || config.intensity <= 0.0f) return 0.0f;

        // Shadow/highlight modulation: at brightness=0, multiply by
        // shadowBoost; at brightness=1, multiply by highlightDamp.
        // luminanceWeight controls how strongly this modulation applies.
        float modulation = 1.0f;
        if (config.luminanceWeight > 0.0f) {
            if (brightness < 0.5f) {
                float t = brightness * 2.0f;  // 0..1 in shadows
                float shadowMod = 1.0f + (config.shadowBoost - 1.0f) * (1.0f - t);
                modulation = 1.0f + config.luminanceWeight * (shadowMod - 1.0f);
            } else {
                float t = (brightness - 0.5f) * 2.0f;  // 0..1 in highlights
                float highlightMod = 1.0f + (config.highlightDamp - 1.0f) * t;
                modulation = 1.0f + config.luminanceWeight * (highlightMod - 1.0f);
            }
        }

        float amount = config.intensity * modulation;

        // ISO scaling: higher ISO = more grain (log scale).
        if (config.iso > 100.0f) {
            float isoFactor = std::sqrt(config.iso / 800.0f);
            amount *= std::min(2.0f, isoFactor);
        }

        return amount;
    }

    // Apply grain to a single color.
    static Vec3 applyGrain(const Vec3& color, float noise,
                           float brightness, const GrainConfig& config) {
        if (!config.enabled) return color;

        float amount = computeGrainAmount(brightness, config);

        Vec3 result = color;

        if (config.monochrome) {
            // Single noise value for all channels.
            result.x += noise * amount;
            result.y += noise * amount;
            result.z += noise * amount;
        } else {
            // Per-channel noise (with chroma weight).
            result.x += noise * amount * config.chromaWeight;
            result.y += noise * amount;
            result.z += noise * amount * config.chromaWeight;
        }

        // Clamp to valid color range to avoid negative artifacts.
        result.x = std::max(0.0f, result.x);
        result.y = std::max(0.0f, result.y);
        result.z = std::max(0.0f, result.z);

        return result;
    }

    // Apply grain to a full buffer.
    static void applyGrainBuffer(const std::vector<Vec3>& original,
                                 const std::vector<float>& noiseBuffer,
                                 const std::vector<float>& brightnessBuffer,
                                 std::vector<Vec3>& output,
                                 const GrainConfig& config) {
        output.resize(original.size());
        for (std::size_t i = 0; i < original.size(); ++i) {
            output[i] = applyGrain(original[i], noiseBuffer[i],
                                   brightnessBuffer[i], config);
        }
    }

private:
    GrainConfig config_;
};

// ============================================================================
// GrainRenderer — the main grain system
// ============================================================================

class GrainRenderer {
public:
    explicit GrainRenderer(const GrainConfig& config = {})
        : config_(config),
          noiseGen_(config),
          applier_(config) {}

    const GrainConfig& config() const { return config_; }
    void setConfig(const GrainConfig& c) {
        config_ = c;
        noiseGen_.setConfig(c);
        applier_.setConfig(c);
    }

    const GrainNoiseGenerator& noiseGenerator() const { return noiseGen_; }
    const GrainApplier& applier() const { return applier_; }

    // Compute the grain result for a single pixel.
    GrainResult computePixel(const GrainInput& input,
                              const std::vector<float>& noiseBuffer,
                              int width, int height) const {
        GrainResult result;
        result.originalColor = input.color;
        result.brightness = input.brightness;
        result.valid = false;

        if (!config_.enabled || config_.intensity <= 0.0f) {
            result.color = input.color;
            result.grainAmount = 0.0f;
            result.valid = true;
            return result;
        }

        // Sample the noise buffer at the pixel position.
        int ix = static_cast<int>(std::floor(input.screenX));
        int iy = static_cast<int>(std::floor(input.screenY));
        ix = std::max(0, std::min(width - 1, ix));
        iy = std::max(0, std::min(height - 1, iy));
        float noise = noiseBuffer[static_cast<std::size_t>(iy) * width + ix];

        // Apply grain.
        result.color = GrainApplier::applyGrain(
            input.color, noise, input.brightness, config_);
        result.grainAmount = GrainApplier::computeGrainAmount(
            input.brightness, config_);
        result.valid = true;
        return result;
    }

    // Apply grain to the entire buffer.
    void applyToBuffer(const std::vector<GrainInput>& inputs,
                       int width, int height,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        if (!config_.enabled || config_.intensity <= 0.0f) {
            // No grain: pass through.
            for (std::size_t i = 0; i < inputs.size(); ++i) {
                outColors[i] = inputs[i].color;
            }
            return;
        }

        // Generate noise buffer.
        std::vector<float> noiseBuffer = noiseGen_.generateNoiseBuffer(width, height);

        // Extract brightness buffer.
        std::vector<float> brightnessBuffer(inputs.size());
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            brightnessBuffer[i] = inputs[i].brightness;
        }

        // Apply grain.
        GrainApplier::applyGrainBuffer(
            inputs.empty() ? std::vector<Vec3>{} : extractColors(inputs),
            noiseBuffer, brightnessBuffer, outColors, config_);
    }

    // Get the intensity.
    float intensity() const { return config_.intensity; }

    // Set the intensity.
    void setIntensity(float i) { config_.intensity = i; }

    // Get the grain size.
    float grainSize() const { return config_.grainSize; }

    // Set the grain size.
    void setGrainSize(float g) { config_.grainSize = g; }

    // Check if monochrome.
    bool isMonochrome() const { return config_.monochrome; }

    // Set monochrome mode.
    void setMonochrome(bool m) { config_.monochrome = m; }

private:
    static std::vector<Vec3> extractColors(const std::vector<GrainInput>& inputs) {
        std::vector<Vec3> colors(inputs.size());
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            colors[i] = inputs[i].color;
        }
        return colors;
    }

    GrainConfig config_;
    GrainNoiseGenerator noiseGen_;
    GrainApplier applier_;
};

} // namespace fm
