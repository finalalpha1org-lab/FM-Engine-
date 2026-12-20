// ============================================================================
// FM Engine — Motion Blur (Step 28w)
// ----------------------------------------------------------------------------
// Screen-space motion blur using per-pixel velocity buffers. Each pixel
// stores a 2D velocity vector (screen-space motion vector) computed from
// camera and object motion. The motion blur shader samples the color
// buffer along the velocity direction, accumulating samples to produce
// a blur proportional to the motion speed.
//
//   * MotionBlurConfig — system configuration: sample count, max
//     velocity, blur strength, sample distribution, enable.
//   * VelocityBuffer — stores per-pixel 2D velocity vectors.
//   * MotionBlurSample — a single sample point along the velocity
//     direction.
//   * MotionBlurResult — the blurred color result.
//   * MotionBlurRenderer — computes velocity, generates sample points,
//     accumulates blurred color from a color buffer.
//
// Pipeline:
//   1. Compute per-pixel velocity from camera motion (parallax) and
//      object motion (world-space velocity projected to screen).
//   2. Store velocities in a VelocityBuffer.
//   3. For each pixel, generate sample points along the velocity
//      direction (linear or Gaussian distribution).
//   4. Accumulate color samples from the color buffer.
//   5. Return the blurred color (average of samples).
//
// Ported from standard motion blur techniques (MIT licensed refs).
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
// MotionBlurConfig — system configuration
// ============================================================================

struct MotionBlurConfig {
    int sampleCount = 8;           // number of samples per pixel
    float maxVelocity = 1.0f;      // max velocity magnitude (screen units)
    float blurStrength = 1.0f;     // overall blur multiplier [0, 1]
    float sampleRadius = 0.5f;     // sample spread radius
    bool useGaussian = true;       // use Gaussian distribution for samples
    bool enableCameraBlur = true;  // include camera-motion blur
    bool enableObjectBlur = true;  // include object-motion blur
    bool enabled = true;           // enable motion blur

    // Velocity computation: camera motion produces parallax velocity.
    float cameraParallax = 1.0f;   // camera motion contribution factor

    // Object velocity: world-space velocity projected to screen.
    float objectVelocityScale = 1.0f;  // object velocity scale factor
};

// ============================================================================
// VelocityBuffer — per-pixel 2D velocity storage
// ============================================================================

struct VelocityPixel {
    float vx = 0.0f;  // screen-space x velocity
    float vy = 0.0f;  // screen-space y velocity
};

class VelocityBuffer {
public:
    VelocityBuffer() = default;

    explicit VelocityBuffer(int width, int height) {
        resize(width, height);
    }

    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        pixels_.assign(static_cast<std::size_t>(width) * height, VelocityPixel{});
    }

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t size() const { return pixels_.size(); }

    VelocityPixel& pixel(int x, int y) {
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    const VelocityPixel& pixel(int x, int y) const {
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Clear all velocities to zero.
    void clear() {
        for (auto& p : pixels_) {
            p.vx = 0.0f;
            p.vy = 0.0f;
        }
    }

    // Get the velocity magnitude at a pixel.
    float magnitude(int x, int y) const {
        const VelocityPixel& p = pixel(x, y);
        return std::sqrt(p.vx * p.vx + p.vy * p.vy);
    }

    // Get the velocity direction (normalized).
    Vec2 direction(int x, int y) const {
        const VelocityPixel& p = pixel(x, y);
        float len = std::sqrt(p.vx * p.vx + p.vy * p.vy);
        if (len < 0.001f) return Vec2(0, 0);
        return Vec2(p.vx / len, p.vy / len);
    }

    // Add a velocity to a pixel (accumulates).
    void addVelocity(int x, int y, float vx, float vy) {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
        VelocityPixel& p = pixel(x, y);
        p.vx += vx;
        p.vy += vy;
    }

    // Set velocity at a pixel.
    void setVelocity(int x, int y, float vx, float vy) {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
        VelocityPixel& p = pixel(x, y);
        p.vx = vx;
        p.vy = vy;
    }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<VelocityPixel> pixels_;
};

// ============================================================================
// ColorBuffer — per-pixel color storage for sampling
// ============================================================================

struct ColorPixel {
    Vec3 color{0.0f, 0.0f, 0.0f};
    float alpha = 1.0f;
};

class ColorBuffer {
public:
    ColorBuffer() = default;

    explicit ColorBuffer(int width, int height) {
        resize(width, height);
    }

    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        pixels_.assign(static_cast<std::size_t>(width) * height, ColorPixel{});
    }

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t size() const { return pixels_.size(); }

    ColorPixel& pixel(int x, int y) {
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    const ColorPixel& pixel(int x, int y) const {
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Sample the color at a position (with clamping to buffer bounds).
    Vec3 sample(float x, float y) const {
        int ix = static_cast<int>(std::floor(x));
        int iy = static_cast<int>(std::floor(y));
        // Clamp to buffer bounds.
        ix = std::max(0, std::min(width_ - 1, ix));
        iy = std::max(0, std::min(height_ - 1, iy));
        return pixels_[static_cast<std::size_t>(iy) * width_ + ix].color;
    }

    // Sample with bilinear interpolation.
    Vec3 sampleBilinear(float x, float y) const {
        float fx = x - std::floor(x);
        float fy = y - std::floor(y);

        int x0 = static_cast<int>(std::floor(x));
        int y0 = static_cast<int>(std::floor(y));
        int x1 = x0 + 1;
        int y1 = y0 + 1;

        // Clamp.
        x0 = std::max(0, std::min(width_ - 1, x0));
        x1 = std::max(0, std::min(width_ - 1, x1));
        y0 = std::max(0, std::min(height_ - 1, y0));
        y1 = std::max(0, std::min(height_ - 1, y1));

        Vec3 c00 = pixels_[static_cast<std::size_t>(y0) * width_ + x0].color;
        Vec3 c10 = pixels_[static_cast<std::size_t>(y0) * width_ + x1].color;
        Vec3 c01 = pixels_[static_cast<std::size_t>(y1) * width_ + x0].color;
        Vec3 c11 = pixels_[static_cast<std::size_t>(y1) * width_ + x1].color;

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
    std::vector<ColorPixel> pixels_;
};

// ============================================================================
// MotionBlurSample — a single sample point
// ============================================================================

struct MotionBlurSample {
    float x = 0.0f;       // sample position x (screen space)
    float y = 0.0f;       // sample position y (screen space)
    float weight = 1.0f;  // sample weight
};

// ============================================================================
// MotionBlurResult — blurred color result
// ============================================================================

struct MotionBlurResult {
    Vec3 color{0.0f, 0.0f, 0.0f};     // blurred color
    float velocity = 0.0f;            // velocity magnitude
    int sampleCount = 0;              // number of samples used
    Vec2 velocityDir{0.0f, 0.0f};     // normalized velocity direction
    bool blurred = false;             // true if blur was applied
};

// ============================================================================
// MotionBlurRenderer — computes velocity and applies motion blur
// ============================================================================

class MotionBlurRenderer {
public:
    explicit MotionBlurRenderer(const MotionBlurConfig& config = {})
        : config_(config) {}

    const MotionBlurConfig& config() const { return config_; }
    void setConfig(const MotionBlurConfig& c) { config_ = c; }

    // Compute camera-motion velocity for a pixel.
    // Camera moves by (camDx, camDy) in screen space; the parallax
    // effect produces a velocity proportional to the camera displacement
    // and the depth of the pixel.
    static Vec2 computeCameraVelocity(float depth, float camDx, float camDy,
                                       float parallaxFactor) {
        if (depth < 0.001f) return Vec2(0, 0);
        // Parallax: closer objects move more.
        float factor = parallaxFactor / depth;
        return Vec2(camDx * factor, camDy * factor);
    }

    // Compute object-motion velocity for a pixel.
    // World-space velocity is projected to screen space.
    // For simplicity, this uses the projection directly:
    // screen velocity = world velocity * projectionScale / depth.
    static Vec2 computeObjectVelocity(const Vec3& worldVelocity,
                                       float depth, float projectionScale) {
        if (depth < 0.001f) return Vec2(0, 0);
        return Vec2(
            worldVelocity.x * projectionScale / depth,
            worldVelocity.y * projectionScale / depth);
    }

    // Generate sample points along the velocity direction.
    // Uses linear or Gaussian distribution based on config.
    std::vector<MotionBlurSample> generateSamples(const Vec2& velocity,
                                                    int sampleCount) const {
        std::vector<MotionBlurSample> samples;

        float mag = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y);
        if (mag < 0.001f || sampleCount <= 0) {
            // No velocity — single sample at center.
            MotionBlurSample s;
            s.x = 0.0f;
            s.y = 0.0f;
            s.weight = 1.0f;
            samples.push_back(s);
            return samples;
        }

        Vec2 dir(velocity.x / mag, velocity.y / mag);
        float totalWeight = 0.0f;

        for (int i = 0; i < sampleCount; ++i) {
            MotionBlurSample s;

            if (config_.useGaussian) {
                // Gaussian distribution: weight by distance from center.
                float t = (i + 0.5f) / sampleCount - 0.5f;  // [-0.5, 0.5]
                // Map to [-1, 1] range.
                float offset = t * 2.0f;
                // Gaussian weight.
                float weight = std::exp(-offset * offset * 4.0f);
                s.x = dir.x * offset * mag * config_.sampleRadius;
                s.y = dir.y * offset * mag * config_.sampleRadius;
                s.weight = weight;
            } else {
                // Linear distribution: equal spacing.
                float t = (i + 0.5f) / sampleCount - 0.5f;
                s.x = dir.x * t * mag * config_.sampleRadius;
                s.y = dir.y * t * mag * config_.sampleRadius;
                s.weight = 1.0f;
            }

            samples.push_back(s);
            totalWeight += s.weight;
        }

        // Normalize weights.
        if (totalWeight > 0.0f) {
            for (auto& s : samples) {
                s.weight /= totalWeight;
            }
        }

        return samples;
    }

    // Apply motion blur to a single pixel.
    // Samples the color buffer along the velocity direction and
    // accumulates the blurred color.
    MotionBlurResult applyBlur(int x, int y,
                               const VelocityBuffer& velocityBuffer,
                               const ColorBuffer& colorBuffer) const {
        MotionBlurResult result;

        if (!config_.enabled) {
            // No blur — return original color.
            result.color = colorBuffer.pixel(x, y).color;
            result.velocity = 0.0f;
            result.blurred = false;
            return result;
        }

        // Get velocity at this pixel.
        const VelocityPixel& vel = velocityBuffer.pixel(x, y);
        Vec2 velocity(vel.vx, vel.vy);
        float mag = std::sqrt(vel.vx * vel.vx + vel.vy * vel.vy);

        // Clamp velocity magnitude.
        if (mag > config_.maxVelocity) {
            velocity.x = velocity.x / mag * config_.maxVelocity;
            velocity.y = velocity.y / mag * config_.maxVelocity;
            mag = config_.maxVelocity;
        }

        result.velocity = mag;
        result.velocityDir = velocity;

        if (mag < 0.001f) {
            // No motion — return original color.
            result.color = colorBuffer.pixel(x, y).color;
            result.sampleCount = 1;
            result.blurred = false;
            return result;
        }

        // Generate samples.
        std::vector<MotionBlurSample> samples = generateSamples(velocity, config_.sampleCount);

        // Accumulate color.
        Vec3 accumColor(0.0f, 0.0f, 0.0f);
        int sampleCount = 0;

        for (const auto& s : samples) {
            // Sample position: center + offset.
            float sx = x + s.x * config_.blurStrength;
            float sy = y + s.y * config_.blurStrength;

            Vec3 sampleColor = colorBuffer.sampleBilinear(sx, sy);

            accumColor.x += sampleColor.x * s.weight;
            accumColor.y += sampleColor.y * s.weight;
            accumColor.z += sampleColor.z * s.weight;
            sampleCount++;
        }

        result.color = accumColor;
        result.sampleCount = sampleCount;
        result.blurred = true;
        return result;
    }

    // Apply motion blur to the entire buffer.
    void applyBlurToBuffer(VelocityBuffer& velocityBuffer,
                           ColorBuffer& colorBuffer,
                           ColorBuffer& outBuffer) const {
        if (colorBuffer.width() != velocityBuffer.width() ||
            colorBuffer.height() != velocityBuffer.height()) {
            return;
        }

        outBuffer.resize(colorBuffer.width(), colorBuffer.height());

        if (!config_.enabled) {
            // Copy input to output.
            for (int y = 0; y < colorBuffer.height(); ++y) {
                for (int x = 0; x < colorBuffer.width(); ++x) {
                    outBuffer.pixel(x, y) = colorBuffer.pixel(x, y);
                }
            }
            return;
        }

        for (int y = 0; y < colorBuffer.height(); ++y) {
            for (int x = 0; x < colorBuffer.width(); ++x) {
                MotionBlurResult result = applyBlur(x, y, velocityBuffer, colorBuffer);
                ColorPixel out;
                out.color = result.color;
                out.alpha = colorBuffer.pixel(x, y).alpha;
                outBuffer.pixel(x, y) = out;
            }
        }
    }

    // Fill a velocity buffer with camera-motion velocities.
    // depthBuffer: per-pixel depth values (0 = near, 1 = far).
    void fillCameraVelocity(VelocityBuffer& velocityBuffer,
                             const std::vector<float>& depthBuffer,
                             int width, int height,
                             float camDx, float camDy) const {
        if (!config_.enableCameraBlur) return;

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                std::size_t idx = static_cast<std::size_t>(y) * width + x;
                float depth = (idx < depthBuffer.size()) ? depthBuffer[idx] : 1.0f;
                if (depth < 0.001f) depth = 1.0f;

                Vec2 vel = computeCameraVelocity(depth, camDx, camDy,
                                                  config_.cameraParallax);
                velocityBuffer.addVelocity(x, y, vel.x, vel.y);
            }
        }
    }

    // Add object-motion velocity to a rectangular region.
    // worldVelocity: world-space velocity of the object.
    // depth: depth of the object at the region.
    void addObjectVelocity(VelocityBuffer& velocityBuffer,
                            const Vec3& worldVelocity,
                            float depth, float projectionScale,
                            int x0, int y0, int x1, int y1) const {
        if (!config_.enableObjectBlur) return;

        Vec2 screenVel = computeObjectVelocity(worldVelocity, depth, projectionScale);

        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                velocityBuffer.addVelocity(x, y, screenVel.x * config_.objectVelocityScale,
                                            screenVel.y * config_.objectVelocityScale);
            }
        }
    }

    // Compute the average velocity of the buffer.
    static float computeAverageVelocity(const VelocityBuffer& buffer) {
        if (buffer.size() == 0) return 0.0f;
        float total = 0.0f;
        for (int y = 0; y < buffer.height(); ++y) {
            for (int x = 0; x < buffer.width(); ++x) {
                total += buffer.magnitude(x, y);
            }
        }
        return total / static_cast<float>(buffer.size());
    }

    // Find the maximum velocity in the buffer.
    static float findMaxVelocity(const VelocityBuffer& buffer) {
        float max = 0.0f;
        for (int y = 0; y < buffer.height(); ++y) {
            for (int x = 0; x < buffer.width(); ++x) {
                float m = buffer.magnitude(x, y);
                if (m > max) max = m;
            }
        }
        return max;
    }

    // Generate sample points for a given velocity.
    // (Convenience wrapper returning just positions.)
    std::vector<Vec2> generateSamplePositions(const Vec2& velocity,
                                               int sampleCount) const {
        std::vector<MotionBlurSample> samples = generateSamples(velocity, sampleCount);
        std::vector<Vec2> positions;
        for (const auto& s : samples) {
            positions.push_back(Vec2(s.x, s.y));
        }
        return positions;
    }

    // Get the total weight of samples (should sum to ~1.0).
    float getTotalSampleWeight(int sampleCount) const {
        Vec2 testVel(1.0f, 0.0f);
        std::vector<MotionBlurSample> samples = generateSamples(testVel, sampleCount);
        float total = 0.0f;
        for (const auto& s : samples) total += s.weight;
        return total;
    }

private:
    MotionBlurConfig config_;
};

} // namespace fm
