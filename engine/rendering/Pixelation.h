// ============================================================================
// FM Engine — Pixelation System (Step 29u)
// ----------------------------------------------------------------------------
// Pixelation (mosaic / block-averaging) post-processing effect. Divides the
// image into uniform blocks of N×N pixels and replaces each pixel's color
// with the average color of its block. This produces a "pixelated" or
// "mosaic" look, commonly used for stylized rendering, cel-shading
// pipelines, and UI effects.
//
//   * PixelationConfig — block size, strength, enabled flag.
//   * PixelationInput  — per-pixel inputs: color, screen position,
//                        buffer width (needed for block mapping).
//   * PixelationResult — pixelated color with metadata.
//   * PixelationRenderer — the main system.
//
// Pipeline:
//   1. Determine which block the pixel belongs to: blockX = x / blockSize.
//   2. Compute block-average color (samples all pixels in the block).
//   3. Blend original and block-average by strength.
//   4. Clamp to [0, 1].
//   5. Output the pixelated color.
//
// The block average can be computed per-pixel (by sampling neighbors) or
// via a pre-computed block-average buffer for efficiency. This implementation
// supports both modes via the PixelationMethod enum.
//
// Ported from standard block-averaging / mosaic techniques (common GPU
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
// PixelationMethod — how block averages are computed
// ============================================================================

enum class PixelationMethod {
    PerPixel,   // Sample neighbors on-the-fly (simple, O(blockSize^2) per pixel)
    Precomputed, // Use a pre-computed block-average buffer (efficient for full buffer)
};

// ============================================================================
// PixelationConfig — system configuration
// ============================================================================

struct PixelationConfig {
    int          blockSize = 4;          // block size N (N×N pixels per block), [1, 64]
    float        strength  = 1.0f;       // pixelation strength [0, 1] (1.0 = full)
    PixelationMethod method = PixelationMethod::PerPixel;
    bool         enabled   = true;       // enable pixelation
};

// ============================================================================
// PixelationInput — per-pixel inputs
// ============================================================================

struct PixelationInput {
    Vec3  color{0.0f, 0.0f, 0.0f};   // pixel color
    int   screenX = 0;               // pixel screen position x
    int   screenY = 0;               // pixel screen position y
    int   bufferWidth = 1;           // width of the source buffer (for block mapping)
};

// ============================================================================
// PixelationResult — pixelation result
// ============================================================================

struct PixelationResult {
    Vec3 color{0.0f, 0.0f, 0.0f};         // pixelated color
    Vec3 originalColor{0.0f, 0.0f, 0.0f}; // original color
    Vec3 blockAverageColor{0.0f, 0.0f, 0.0f};  // average color of the block
    int  blockX = 0;                     // block column index
    int  blockY = 0;                     // block row index
    float strength = 0.0f;               // strength used
    bool  valid = false;                 // result is valid
};

// ============================================================================
// PixelationRenderer — the main pixelation system
// ============================================================================

class PixelationRenderer {
public:
    explicit PixelationRenderer(const PixelationConfig& config = {})
        : config_(config) {}

    const PixelationConfig& config() const { return config_; }
    void setConfig(const PixelationConfig& c) { config_ = c; }

    // Clamp strength to [0, 1].
    static float clampStrength(float s) {
        return std::max(0.0f, std::min(1.0f, s));
    }

    // Clamp block size to [1, 64].
    static int clampBlockSize(int b) {
        return std::max(1, std::min(64, b));
    }

    // Clamp a color channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Determine the block column index for a pixel x coordinate.
    static int blockX(int x, int blockSize) {
        return x / blockSize;
    }

    // Determine the block row index for a pixel y coordinate.
    static int blockY(int y, int blockSize) {
        return y / blockSize;
    }

    // Compute the block average color by sampling the source buffer.
    // Samples all pixels within the N×N block containing (x, y).
    // For pixels near the right/bottom edges, the block is clamped to
    // the buffer bounds.
    //
    // sourceBuffer: flat vector of Vec3 colors, width * height elements.
    // Returns the average color as Vec3.
    static Vec3 computeBlockAverage(const std::vector<Vec3>& sourceBuffer,
                                    int x, int y, int width, int height,
                                    int blockSize) {
        int blockSizeClamped = clampBlockSize(blockSize);
        int bx = blockX(x, blockSizeClamped);
        int by = blockY(y, blockSizeClamped);

        // Block bounds in pixel coordinates.
        int x0 = bx * blockSizeClamped;
        int y0 = by * blockSizeClamped;
        int x1 = std::min(x0 + blockSizeClamped, width);
        int y1 = std::min(y0 + blockSizeClamped, height);

        float sumR = 0.0f;
        float sumG = 0.0f;
        float sumB = 0.0f;
        int count = 0;

        for (int cy = y0; cy < y1; ++cy) {
            for (int cx = x0; cx < x1; ++cx) {
                std::size_t idx = static_cast<std::size_t>(cy) * width + cx;
                if (idx < sourceBuffer.size()) {
                    sumR += sourceBuffer[idx].x;
                    sumG += sourceBuffer[idx].y;
                    sumB += sourceBuffer[idx].z;
                    ++count;
                }
            }
        }

        if (count == 0) {
            return Vec3(0.0f, 0.0f, 0.0f);
        }

        return Vec3(sumR / count, sumG / count, sumB / count);
    }

    // Apply pixelation to a single pixel using on-the-fly block averaging.
    // Requires the full source buffer to compute block averages.
    PixelationResult computePixel(const PixelationInput& input,
                                  const std::vector<Vec3>& sourceBuffer) const {
        PixelationResult result;
        result.originalColor = input.color;

        int blockSize = clampBlockSize(config_.blockSize);
        float strength = clampStrength(config_.strength);

        int bx = blockX(input.screenX, blockSize);
        int by = blockY(input.screenY, blockSize);
        result.blockX = bx;
        result.blockY = by;

        if (!config_.enabled || strength == 0.0f || blockSize == 1) {
            // Pass-through: original color unchanged.
            result.color = input.color;
            result.strength = 0.0f;
            result.valid = true;
            return result;
        }

        // Compute block average from the source buffer.
        result.blockAverageColor = computeBlockAverage(
            sourceBuffer, input.screenX, input.screenY,
            input.bufferWidth,
            input.bufferWidth > 0 ? static_cast<int>(sourceBuffer.size()) / input.bufferWidth : 1,
            blockSize
        );

        // Blend between original and block-average by strength.
        Vec3 delta = result.blockAverageColor - input.color;
        result.color = Vec3(
            clampChannel(input.color.x + delta.x * strength),
            clampChannel(input.color.y + delta.y * strength),
            clampChannel(input.color.z + delta.z * strength)
        );
        result.strength = strength;
        result.valid = true;
        return result;
    }

    // Apply pixelation to an entire buffer.
    // Uses pre-computed block averages for efficiency: computes each
    // block's average once and assigns it to all pixels in the block.
    void applyToBuffer(const std::vector<Vec3>& inputColors, int width, int height,
                       std::vector<Vec3>& outColors) const {
        int blockSize = clampBlockSize(config_.blockSize);
        float strength = clampStrength(config_.strength);

        outColors.resize(inputColors.size());

        if (!config_.enabled || strength == 0.0f || blockSize == 1) {
            // Pass-through: copy input to output.
            outColors = inputColors;
            return;
        }

        // Pre-compute block averages.
        int blocksX = (width + blockSize - 1) / blockSize;
        int blocksY = (height + blockSize - 1) / blockSize;

        std::vector<Vec3> blockAverages(blocksX * blocksY);

        for (int by = 0; by < blocksY; ++by) {
            for (int bx = 0; bx < blocksX; ++bx) {
                // Block bounds in pixel coordinates.
                int x0 = bx * blockSize;
                int y0 = by * blockSize;
                int x1 = std::min(x0 + blockSize, width);
                int y1 = std::min(y0 + blockSize, height);

                float sumR = 0.0f;
                float sumG = 0.0f;
                float sumB = 0.0f;
                int count = 0;

                for (int cy = y0; cy < y1; ++cy) {
                    for (int cx = x0; cx < x1; ++cx) {
                        std::size_t idx = static_cast<std::size_t>(cy) * width + cx;
                        if (idx < inputColors.size()) {
                            sumR += inputColors[idx].x;
                            sumG += inputColors[idx].y;
                            sumB += inputColors[idx].z;
                            ++count;
                        }
                    }
                }

                if (count > 0) {
                    blockAverages[by * blocksX + bx] = Vec3(
                        sumR / count, sumG / count, sumB / count
                    );
                } else {
                    blockAverages[by * blocksX + bx] = Vec3(0.0f, 0.0f, 0.0f);
                }
            }
        }

        // Apply block averages to all pixels with strength blending.
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int bxi = blockX(x, blockSize);
                int byi = blockY(y, blockSize);
                std::size_t idx = static_cast<std::size_t>(y) * width + x;

                if (idx >= inputColors.size()) break;

                std::size_t bIdx = static_cast<std::size_t>(byi) * blocksX + bxi;
                Vec3 avg = blockAverages[bIdx];

                // Blend.
                Vec3 delta = avg - inputColors[idx];
                outColors[idx] = Vec3(
                    clampChannel(inputColors[idx].x + delta.x * strength),
                    clampChannel(inputColors[idx].y + delta.y * strength),
                    clampChannel(inputColors[idx].z + delta.z * strength)
                );
            }
        }
    }

    // ---- Config accessors ----
    int blockSize() const { return config_.blockSize; }
    float strength() const { return config_.strength; }
    PixelationMethod method() const { return config_.method; }
    bool isEnabled() const { return config_.enabled; }

    void setBlockSize(int b) { config_.blockSize = clampBlockSize(b); }
    void setStrength(float s) { config_.strength = clampStrength(s); }
    void setMethod(PixelationMethod m) { config_.method = m; }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    PixelationConfig config_;
};

} // namespace fm
