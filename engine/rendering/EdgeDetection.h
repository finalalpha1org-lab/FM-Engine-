// ============================================================================
// FM Engine — Edge Detection System (Step 29w)
// ----------------------------------------------------------------------------
// Edge detection post-processing effect. Applies a Sobel operator to the
// image to detect edges and outputs an edge map (edges in white, flat
// areas in black). Uses the standard 3×3 Sobel kernels for horizontal
// and vertical gradient detection.
//
//   * EdgeDetectionMethod — Sobel (gradient-based) or Laplacian.
//   * EdgeDetectionConfig — method, threshold, strength, enabled.
//   * EdgeDetectionInput  — per-pixel inputs: color, screen position,
//                           source buffer, buffer dimensions.
//   * EdgeDetectionResult — edge value, color, originalColor, gradient, valid.
//   * EdgeDetectionRenderer — the main system.
//
// Pipeline (Sobel):
//   1. Sample the 3×3 neighborhood of the pixel from the source buffer.
//   2. Compute horizontal gradient (Gx) and vertical gradient (Gy) via
//      Sobel kernels.
//   3. Gradient magnitude = sqrt(Gx^2 + Gy^2).
//   4. Threshold: edges below threshold are zeroed out.
//   5. Scale by strength and clamp to [0, 1].
//   6. Output the edge map color (grayscale edge value in all channels).
//
// Sobel kernels (standard, MIT-licensed):
//   Gx (horizontal):     Gy (vertical):
//    -1  0  1             -1 -2 -1
//    -2  0  2             -2  0  2
//    -1  0  1              -1  0  1
//
// Ported from standard Sobel edge-detection techniques (common GPU
// game-engine post-processing and computer-vision literature) — MIT licensed.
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
// EdgeDetectionMethod — edge detection algorithm
// ============================================================================

enum class EdgeDetectionMethod {
    Sobel,      // Sobel gradient operator (default, 3x3)
    Laplacian,  // Laplacian second-derivative operator (3x3)
};

// ============================================================================
// EdgeDetectionConfig — system configuration
// ============================================================================

struct EdgeDetectionConfig {
    EdgeDetectionMethod method     = EdgeDetectionMethod::Sobel;
    float threshold   = 0.1f;     // edge threshold [0, 1] (below = no edge)
    float strength    = 1.0f;     // output scaling [0, 1]
    bool  enabled     = true;
};

// ============================================================================
// EdgeDetectionInput — per-pixel inputs
// ============================================================================

struct EdgeDetectionInput {
    Vec3  color{0.0f, 0.0f, 0.0f};  // pixel color (for single-pixel mode)
    int   screenX = 0;              // pixel screen position x
    int   screenY = 0;              // pixel screen position y
    int   bufferWidth = 1;          // width of source buffer
    int   bufferHeight = 1;         // height of source buffer
};

// ============================================================================
// EdgeDetectionResult — edge detection result
// ============================================================================

struct EdgeDetectionResult {
    Vec3  color{0.0f, 0.0f, 0.0f};      // edge map color (grayscale in all channels)
    Vec3  originalColor{0.0f, 0.0f, 0.0f};  // original color
    float gradientX = 0.0f;             // horizontal gradient (Gx)
    float gradientY = 0.0f;             // vertical gradient (Gy)
    float gradientMagnitude = 0.0f;     // gradient magnitude sqrt(Gx^2 + Gy^2)
    float edgeValue = 0.0f;             // final edge value [0, 1] after threshold+strength
    bool  valid = false;
};

// ============================================================================
// EdgeDetectionRenderer — the main edge detection system
// ============================================================================

class EdgeDetectionRenderer {
public:
    explicit EdgeDetectionRenderer(const EdgeDetectionConfig& config = {})
        : config_(config) {}

    const EdgeDetectionConfig& config() const { return config_; }
    void setConfig(const EdgeDetectionConfig& c) { config_ = c; }

    // Clamp threshold to [0, 1].
    static float clampThreshold(float t) {
        return std::max(0.0f, std::min(1.0f, t));
    }

    // Clamp strength to [0, 1].
    static float clampStrength(float s) {
        return std::max(0.0f, std::min(1.0f, s));
    }

    // Clamp a channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // Sample a pixel from the source buffer at (x, y) with bounds clamping.
    // Returns the luminance (grayscale) of the pixel: (R + G + B) / 3.
    static float sampleLuminance(const std::vector<Vec3>& sourceBuffer,
                                 int x, int y, int width, int height) {
        int cx = std::max(0, std::min(x, width - 1));
        int cy = std::max(0, std::min(y, height - 1));
        std::size_t idx = static_cast<std::size_t>(cy) * width + cx;
        if (idx >= sourceBuffer.size()) {
            return 0.0f;
        }
        return (sourceBuffer[idx].x + sourceBuffer[idx].y + sourceBuffer[idx].z) / 3.0f;
    }

    // Compute Sobel gradients at pixel (x, y) from the source buffer.
    // Returns Gx (horizontal) and Gy (vertical) gradients.
    static void sobelGradients(const std::vector<Vec3>& sourceBuffer,
                               int x, int y, int width, int height,
                               float& outGx, float& outGy) {
        // Sobel kernels (applied to luminance):
        //   Gx: [-1  0  1]   Gy: [-1 -2 -1]
        //      [-2  0  2]       [-2  0  2]
        //      [-1  0  1]       [-1  0  1]
        // Sample 3x3 neighborhood (with bounds clamping).
        float p00 = sampleLuminance(sourceBuffer, x - 1, y - 1, width, height);
        float p10 = sampleLuminance(sourceBuffer, x + 0, y - 1, width, height);
        float p20 = sampleLuminance(sourceBuffer, x + 1, y - 1, width, height);

        float p01 = sampleLuminance(sourceBuffer, x - 1, y + 0, width, height);
        float p21 = sampleLuminance(sourceBuffer, x + 1, y + 0, width, height);

        float p02 = sampleLuminance(sourceBuffer, x - 1, y + 1, width, height);
        float p12 = sampleLuminance(sourceBuffer, x + 0, y + 1, width, height);
        float p22 = sampleLuminance(sourceBuffer, x + 1, y + 1, width, height);

        // Gx = p20 + 2*p21 + p22 - p00 - 2*p01 - p02
        outGx = (p20 + 2.0f * p21 + p22) - (p00 + 2.0f * p01 + p02);
        // Gy = p02 + 2*p12 + p22 - p00 - 2*p10 - p20
        outGy = (p02 + 2.0f * p12 + p22) - (p00 + 2.0f * p10 + p20);
    }

    // Compute Laplacian gradient at pixel (x, y) from the source buffer.
    // Laplacian kernel:  [ 0  1  0]
    //                     [ 1 -4  1]
    //                     [ 0  1  0]
    static float laplacianGradient(const std::vector<Vec3>& sourceBuffer,
                                   int x, int y, int width, int height) {
        float center = sampleLuminance(sourceBuffer, x, y, width, height);
        float up     = sampleLuminance(sourceBuffer, x, y - 1, width, height);
        float down   = sampleLuminance(sourceBuffer, x, y + 1, width, height);
        float left   = sampleLuminance(sourceBuffer, x - 1, y, width, height);
        float right  = sampleLuminance(sourceBuffer, x + 1, y, width, height);

        return up + down + left + right - 4.0f * center;
    }

    // Compute the edge value for a pixel using the configured method.
    // Returns the gradient magnitude (Sobel) or absolute Laplacian value,
    // then applies threshold and strength.
    EdgeDetectionResult computePixel(const EdgeDetectionInput& input,
                                     const std::vector<Vec3>& sourceBuffer) const {
        EdgeDetectionResult result;
        result.originalColor = input.color;

        float threshold = clampThreshold(config_.threshold);
        float strength = clampStrength(config_.strength);

        if (!config_.enabled || strength == 0.0f) {
            result.color = Vec3(0.0f, 0.0f, 0.0f);
            result.valid = true;
            return result;
        }

        if (config_.method == EdgeDetectionMethod::Sobel) {
            float gx = 0.0f;
            float gy = 0.0f;
            sobelGradients(sourceBuffer, input.screenX, input.screenY,
                           input.bufferWidth, input.bufferHeight, gx, gy);
            result.gradientX = gx;
            result.gradientY = gy;
            result.gradientMagnitude = std::sqrt(gx * gx + gy * gy);
        } else { // Laplacian
            float lap = laplacianGradient(sourceBuffer, input.screenX, input.screenY,
                                          input.bufferWidth, input.bufferHeight);
            // For Laplacian, treat magnitude as absolute value.
            result.gradientX = lap;
            result.gradientY = 0.0f;
            result.gradientMagnitude = std::fabs(lap);
        }

        // Apply threshold: zero out edges below threshold.
        float mag = result.gradientMagnitude;
        if (mag < threshold) {
            mag = 0.0f;
        }

        // Scale by strength. Sobel gradients can be large (up to ~4 for
        // luminance in [0,1]), so normalize by dividing by max magnitude.
        float maxMag = 4.0f;  // safe upper bound for luminance in [0,1]
        float edgeVal = (maxMag > 0.0f ? mag / maxMag : 0.0f);
        edgeVal = clampChannel(edgeVal * strength);

        result.edgeValue = edgeVal;

        // Output: grayscale edge value in all channels.
        result.color = Vec3(edgeVal, edgeVal, edgeVal);
        result.valid = true;
        return result;
    }

    // Apply edge detection to an entire buffer.
    // Produces an edge map where edge pixels are bright and flat areas are black.
    void applyToBuffer(const std::vector<Vec3>& inputColors,
                       int width, int height,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputColors.size());

        if (!config_.enabled || config_.strength == 0.0f) {
            // No edge detection: output all black (no edges).
            for (std::size_t i = 0; i < outColors.size(); ++i) {
                outColors[i] = Vec3(0.0f, 0.0f, 0.0f);
            }
            return;
        }

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                std::size_t idx = static_cast<std::size_t>(y) * width + x;
                if (idx >= inputColors.size()) break;

                EdgeDetectionInput input;
                input.color = inputColors[idx];
                input.screenX = x;
                input.screenY = y;
                input.bufferWidth = width;
                input.bufferHeight = height;

                EdgeDetectionResult result = computePixel(input, inputColors);
                outColors[idx] = result.color;
            }
        }
    }

    // ---- Config accessors ----
    EdgeDetectionMethod method() const { return config_.method; }
    float threshold() const { return config_.threshold; }
    float strength() const { return config_.strength; }
    bool  isEnabled() const { return config_.enabled; }

    void setMethod(EdgeDetectionMethod m) { config_.method = m; }
    void setThreshold(float t) { config_.threshold = clampThreshold(t); }
    void setStrength(float s) { config_.strength = clampStrength(s); }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    EdgeDetectionConfig config_;
};

} // namespace fm
