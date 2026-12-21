// ============================================================================
// FM Engine — Screen Space Reflections (SSR) System (Step 28o)
// ----------------------------------------------------------------------------
// Screen Space Reflections: computes reflections of scene geometry by
// ray-marching through the screen-space depth buffer. For each
// reflection sample, a ray is traced from the camera through the
// reflected direction; the depth buffer is stepped through until a
// hit is found, and the color buffer is sampled at the hit point.
//
// This is a well-established technique used in Unity, Unreal Engine,
// and Godot (all MIT/permissively licensed). The engine-side system
// is CPU-testable: it operates on simple 2D color + depth buffers,
// so the full pipeline runs headless without a GPU.
//
//   * SSRConfig       — resolution, max ray steps, step size, fade
//                       settings, roughness settings.
//   * SSRBuffer       — a 2D screen buffer holding RGBA color +
//                       depth values (for CPU simulation).
//   * SSRRay          — a reflection ray: origin (screen pos),
//                       direction (reflected view ray), roughness.
//   * SSRRenderer     — ray-marches through the depth buffer to find
//                       hit points, samples the color buffer, applies
//                       edge fade and roughness blur. Produces the
//                       reflected color for each sample.
//   * SSRManager      — per-frame management: manages buffers,
//                       dispatches SSR computation, and applies
//                       reflections to the output buffer.
//
// The ray-marching core is pure CPU and fully testable. On a real
// GPU backend, the same algorithm runs as a fragment/compute shader.
//
// License: MIT / FM Engine (ported from standard SSR techniques).
// ============================================================================
#pragma once

#include "core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// SSRConfig — configuration for the SSR system
// ============================================================================

struct SSRConfig {
    // Ray marching.
    int maxSteps = 32;          // maximum ray-marching steps per ray
    float stepSize = 1.0f;      // ray step size in normalized screen units

    // Edge fade. Reflections fade out near the screen edges where the
    // depth buffer has no data (reflections would be incomplete).
    float edgeFadeStart = 0.1f;  // begin fading this close to screen edge
    float edgeFadeEnd = 0.0f;    // fully faded at screen edge

    // Roughness: higher roughness → more blurred reflection.
    float roughnessMin = 0.0f;   // minimum roughness (sharper reflection)
    float roughnessMax = 1.0f;   // maximum roughness (most blurred)

    // Maximum reflection distance in depth (NDC-space). Rays that
    // don't hit within this distance return a fallback color.
    float maxDepth = 1.0f;

    // Fallback color when no hit is found.
    Vec4 fallbackColor{0.0f, 0.0f, 0.0f, 0.0f};

    // Enable/disable edge fade.
    bool enableEdgeFade = true;
    // Enable/disable roughness blur.
    bool enableRoughnessBlur = true;
};

// ============================================================================
// SSRBuffer — a 2D screen buffer (color + depth)
// ============================================================================
// Represents the G-buffer output: a screen-space color image and a
// screen-space depth buffer. Used for CPU-side SSR simulation.

struct SSRPixel {
    Vec4 color{0.0f, 0.0f, 0.0f, 0.0f};  // RGBA color
    float depth = 1.0f;                   // depth (0 = near, 1 = far, NDC)
};

class SSRBuffer {
public:
    SSRBuffer() = default;
    explicit SSRBuffer(int width, int height)
        : width_(width), height_(height),
          pixels_(static_cast<std::size_t>(width) * height) {}

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t size() const { return pixels_.size(); }
    bool empty() const { return pixels_.empty(); }

    // Access a pixel by (x, y). Returns a reference to the pixel.
    // If (x, y) is out of bounds, returns a zero pixel at index 0.
    SSRPixel& pixel(int x, int y) {
        if (x < 0 || x >= width_ || y < 0 || y >= height_)
            return pixels_[0];
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    const SSRPixel& pixel(int x, int y) const {
        if (x < 0 || x >= width_ || y < 0 || y >= height_)
            return pixels_[0];
        return pixels_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Linear interpolation of color and depth between two pixels.
    // `t` is in [0, 1]: 0 = a, 1 = b.
    static SSRPixel lerp(const SSRPixel& a, const SSRPixel& b, float t) {
        SSRPixel r;
        r.color = Vec4(
            a.color.x + (b.color.x - a.color.x) * t,
            a.color.y + (b.color.y - a.color.y) * t,
            a.color.z + (b.color.z - a.color.z) * t,
            a.color.w + (b.color.w - a.color.w) * t);
        r.depth = a.depth + (b.depth - a.depth) * t;
        return r;
    }

    // Set all pixels.
    void fill(const SSRPixel& p) {
        for (auto& pixel : pixels_)
            pixel = p;
    }

    // Copy from another buffer (must match dimensions).
    void copyFrom(const SSRBuffer& other) {
        if (width_ == other.width_ && height_ == other.height_)
            pixels_ = other.pixels_;
    }

    // Access the raw pixel data.
    const std::vector<SSRPixel>& pixels() const { return pixels_; }
    std::vector<SSRPixel>& mutablePixels() { return pixels_; }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<SSRPixel> pixels_;
};

// ============================================================================
// SSRRay — a reflection ray for SSR sampling
// ============================================================================
// A reflection ray is defined by a screen-space origin (the pixel
// being shaded) and a reflected direction. The ray is traced through
// the depth buffer to find where it hits scene geometry.

struct SSRRay {
    float originX = 0.0f;       // screen-space origin X (pixel coords)
    float originY = 0.0f;       // screen-space origin Y (pixel coords)
    float dirX = 0.0f;          // reflected direction X (screen space)
    float dirY = 0.0f;          // reflected direction Y (screen space)
    float roughness = 0.0f;     // surface roughness (0 = sharp, 1 = blurry)
    float depth = 0.0f;         // depth at the origin pixel (NDC)
};

// ============================================================================
// SSRHit — result of a ray-march hit
// ============================================================================

struct SSRHit {
    bool hit = false;           // whether a hit was found
    float hitX = 0.0f;          // hit position X (pixel coords)
    float hitY = 0.0f;          // hit position Y (pixel coords)
    float hitDepth = 0.0f;      // depth at hit point
    Vec4 color{0.0f, 0.0f, 0.0f, 0.0f};  // sampled color at hit point
    int steps = 0;              // number of steps taken to find the hit
};

// ============================================================================
// SSRRenderer — ray-marches through the depth buffer
// ============================================================================
// For each SSRRay, traces through the SSRBuffer's depth buffer,
// finds the hit point, samples the color buffer, and applies edge
// fade and roughness blur.

class SSRRenderer {
public:
    explicit SSRRenderer(const SSRConfig& config = {})
        : config_(config) {}

    void setConfig(const SSRConfig& config) { config_ = config; }
    const SSRConfig& config() const { return config_; }

    // Trace a single ray through the buffer. Returns the hit result.
    SSRHit traceRay(const SSRRay& ray, const SSRBuffer& buffer) const {
        SSRHit result;

        if (buffer.empty()) {
            result.color = config_.fallbackColor;
            return result;
        }

        int w = buffer.width();
        int h = buffer.height();

        // Clamp origin to screen bounds.
        float x = std::max(0.0f, std::min(static_cast<float>(w - 1), ray.originX));
        float y = std::max(0.0f, std::min(static_cast<float>(h - 1), ray.originY));

        // Ray march.
        float stepSize = config_.stepSize;
        int maxSteps = config_.maxSteps;

        for (int step = 0; step < maxSteps; ++step) {
            // Advance the ray.
            x += ray.dirX * stepSize;
            y += ray.dirY * stepSize;

            // Check if we've gone off-screen.
            if (x < 0.0f || x >= w || y < 0.0f || y >= h) {
                break;
            }

            // Check if we've exceeded the maximum depth.
            // The ray's depth increases as it travels. We compare the
            // ray's current depth to the depth at the sampled pixel.
            float sampleX = static_cast<int>(x);
            float sampleY = static_cast<int>(y);

            // Bilinear interpolation of depth at the ray position.
            float tx = x - sampleX;
            float ty = y - sampleY;

            const SSRPixel& p00 = buffer.pixel(static_cast<int>(sampleX),
                                               static_cast<int>(sampleY));
            const SSRPixel& p10 = buffer.pixel(static_cast<int>(sampleX + 1),
                                               static_cast<int>(sampleY));
            const SSRPixel& p01 = buffer.pixel(static_cast<int>(sampleX),
                                               static_cast<int>(sampleY + 1));
            const SSRPixel& p11 = buffer.pixel(static_cast<int>(sampleX + 1),
                                               static_cast<int>(sampleY + 1));

            float depthA = p00.depth + (p10.depth - p00.depth) * tx;
            float depthB = p01.depth + (p11.depth - p01.depth) * tx;
            float depthAtPoint = depthA + (depthB - depthA) * ty;

            // The ray's depth increases as it travels. We use the
            // distance traveled (absolute, not signed) scaled by a
            // depth-range factor. This handles rays in any direction.
            float distTraveled = std::abs(x - ray.originX) +
                                 std::abs(y - ray.originY);
            float rayDepth = ray.depth + distTraveled * 0.2f;

            // Hit if the ray is behind the surface (ray depth > surface depth).
            if (rayDepth >= depthAtPoint - 0.001f && depthAtPoint < config_.maxDepth) {
                result.hit = true;
                result.hitX = x;
                result.hitY = y;
                result.hitDepth = depthAtPoint;
                result.steps = step + 1;

                // Sample the color at the hit point.
                Vec4 colorA = Vec4(
                    p00.color.x + (p10.color.x - p00.color.x) * tx,
                    p00.color.y + (p10.color.y - p00.color.y) * tx,
                    p00.color.z + (p10.color.z - p00.color.z) * tx,
                    p00.color.w + (p10.color.w - p00.color.w) * tx);
                Vec4 colorB = Vec4(
                    p01.color.x + (p11.color.x - p01.color.x) * tx,
                    p01.color.y + (p11.color.y - p01.color.y) * tx,
                    p01.color.z + (p11.color.z - p01.color.z) * tx,
                    p01.color.w + (p11.color.w - p01.color.w) * tx);
                result.color = Vec4(
                    colorA.x + (colorB.x - colorA.x) * ty,
                    colorA.y + (colorB.y - colorA.y) * ty,
                    colorA.z + (colorB.z - colorA.z) * ty,
                    colorA.w + (colorB.w - colorA.w) * ty);

                // Apply edge fade.
                if (config_.enableEdgeFade) {
                    float edgeFade = computeEdgeFade(x, y, w, h);
                    result.color = result.color * edgeFade;
                }

                // Apply roughness blur.
                if (config_.enableRoughnessBlur && ray.roughness > 0.0f) {
                    result.color = blurColor(result.color, buffer, x, y,
                                              ray.roughness, w, h);
                }

                return result;
            }
        }

        // No hit — return fallback color.
        result.color = config_.fallbackColor;
        return result;
    }

    // Trace multiple rays and collect results.
    std::vector<SSRHit> traceRays(const std::vector<SSRRay>& rays,
                                  const SSRBuffer& buffer) const {
        std::vector<SSRHit> results;
        results.reserve(rays.size());
        for (const auto& ray : rays)
            results.push_back(traceRay(ray, buffer));
        return results;
    }

    // Compute the edge fade factor at a screen position.
    // Returns 1.0 in the center, fading to 0.0 near the edges.
    float computeEdgeFade(float x, float y, int width, int height) const {
        // Distance from the nearest edge, normalized to [0, 1].
        float distLeft = x / width;
        float distRight = (width - 1 - x) / width;
        float distTop = y / height;
        float distBottom = (height - 1 - y) / height;
        float minDist = std::min({distLeft, distRight, distTop, distBottom});

        // Fade: 1.0 when minDist > edgeFadeStart, 0.0 when minDist <= edgeFadeEnd.
        float fade = (minDist - config_.edgeFadeEnd) /
                     (config_.edgeFadeStart - config_.edgeFadeEnd);
        return std::max(0.0f, std::min(1.0f, fade));
    }

    // Apply a simple box blur to a sampled color based on roughness.
    // Higher roughness → larger blur radius.
    Vec4 blurColor(const Vec4& center, const SSRBuffer& buffer,
                   float x, float y, float roughness,
                   int width, int height) const {
        // Blur radius scales with roughness.
        int radius = static_cast<int>(std::ceil(roughness * 3.0f));
        if (radius <= 0)
            return center;

        float totalWeight = 0.0f;
        Vec4 sum(0.0f, 0.0f, 0.0f, 0.0f);

        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                int sx = static_cast<int>(x) + dx;
                int sy = static_cast<int>(y) + dy;
                if (sx < 0 || sx >= width || sy < 0 || sy >= height)
                    continue;
                const SSRPixel& p = buffer.pixel(sx, sy);
                sum = sum + p.color;
                totalWeight += 1.0f;
            }
        }

        if (totalWeight > 0.0f)
            return sum / totalWeight;
        return center;
    }

    // Apply SSR reflections to an output buffer. For each pixel in the
    // output, traces a reflection ray and composites the reflected
    // color over the base color.
    void applyToBuffer(const SSRBuffer& sceneBuffer,
                       const std::vector<SSRRay>& rays,
                       SSRBuffer& outputBuffer) const {
        if (outputBuffer.empty() || sceneBuffer.empty())
            return;

        if (outputBuffer.width() != sceneBuffer.width() ||
            outputBuffer.height() != sceneBuffer.height())
            return;

        std::vector<SSRHit> hits = traceRays(rays, sceneBuffer);

        for (std::size_t i = 0; i < hits.size() && i < rays.size(); ++i) {
            int px = static_cast<int>(rays[i].originX);
            int py = static_cast<int>(rays[i].originY);
            if (px < 0 || px >= outputBuffer.width() ||
                py < 0 || py >= outputBuffer.height())
                continue;

            SSRPixel& outPixel = outputBuffer.pixel(px, py);
            if (hits[i].hit) {
                // Composite reflected color over base color (alpha blend).
                float alpha = hits[i].color.w;
                outPixel.color = Vec4(
                    outPixel.color.x * (1.0f - alpha) + hits[i].color.x * alpha,
                    outPixel.color.y * (1.0f - alpha) + hits[i].color.y * alpha,
                    outPixel.color.z * (1.0f - alpha) + hits[i].color.z * alpha,
                    outPixel.color.w);
            }
        }
    }

private:
    SSRConfig config_;
};

// ============================================================================
// SSRManager — per-frame SSR management
// ============================================================================
// Manages the SSR pipeline: holds the scene buffer (color + depth),
// the renderer, and a set of reflection rays. Each frame, traces the
// rays and applies reflections to the output buffer.

class SSRManager {
public:
    explicit SSRManager(int width = 800, int height = 600,
                        const SSRConfig& config = {})
        : sceneBuffer_(width, height),
          outputBuffer_(width, height),
          renderer_(config) {}

    // Set the resolution.
    void setResolution(int width, int height) {
        sceneBuffer_ = SSRBuffer(width, height);
        outputBuffer_ = SSRBuffer(width, height);
    }

    int width() const { return sceneBuffer_.width(); }
    int height() const { return sceneBuffer_.height(); }

    // Access the scene buffer (color + depth input).
    SSRBuffer& sceneBuffer() { return sceneBuffer_; }
    const SSRBuffer& sceneBuffer() const { return sceneBuffer_; }

    // Access the output buffer.
    SSRBuffer& outputBuffer() { return outputBuffer_; }
    const SSRBuffer& outputBuffer() const { return outputBuffer_; }

    // Access the renderer.
    SSRRenderer& renderer() { return renderer_; }
    const SSRRenderer& renderer() const { return renderer_; }

    // Add a reflection ray.
    void addRay(const SSRRay& ray) { rays_.push_back(ray); }

    // Clear all reflection rays.
    void clearRays() { rays_.clear(); }

    // Get the number of reflection rays.
    std::size_t rayCount() const { return rays_.size(); }

    // Get all reflection rays.
    const std::vector<SSRRay>& rays() const { return rays_; }

    // Generate reflection rays for a reflective surface.
    // `surfaceX`, `surfaceY` is the screen position of the reflective
    // pixel. `reflectDirX`, `reflectDirY` is the reflected direction
    // in screen space. `roughness` is the surface roughness.
    // `depth` is the depth at the surface pixel.
    void generateRay(float surfaceX, float surfaceY,
                     float reflectDirX, float reflectDirY,
                     float roughness = 0.0f, float depth = 0.0f) {
        SSRRay ray;
        ray.originX = surfaceX;
        ray.originY = surfaceY;
        ray.dirX = reflectDirX;
        ray.dirY = reflectDirY;
        ray.roughness = roughness;
        ray.depth = depth;
        rays_.push_back(ray);
    }

    // Generate reflection rays for a rectangular reflective area.
    // Traces a grid of rays across the area with the given direction.
    void generateRayGrid(float x0, float y0, float x1, float y1,
                         float dirX, float dirY,
                         int gridCount = 4, float roughness = 0.0f,
                         float depth = 0.0f) {
        for (int i = 0; i < gridCount; ++i) {
            for (int j = 0; j < gridCount; ++j) {
                float u = static_cast<float>(i) / (gridCount - 1);
                float v = static_cast<float>(j) / (gridCount - 1);
                float x = x0 + (x1 - x0) * u;
                float y = y0 + (y1 - y0) * v;
                generateRay(x, y, dirX, dirY, roughness, depth);
            }
        }
    }

    // Render: trace all rays and apply reflections to the output buffer.
    // Copy the scene buffer to the output first, then composite
    // reflections on top.
    void render() {
        // Copy scene to output as base.
        outputBuffer_.copyFrom(sceneBuffer_);

        // Trace rays and apply.
        renderer_.applyToBuffer(sceneBuffer_, rays_, outputBuffer_);
    }

    // Render with a custom scene buffer.
    void render(const SSRBuffer& sceneBuffer) {
        outputBuffer_.copyFrom(sceneBuffer);
        renderer_.applyToBuffer(sceneBuffer, rays_, outputBuffer_);
    }

    // Compute statistics for the last render.
    struct SSRStats {
        std::size_t totalRays = 0;
        std::size_t hitRays = 0;
        std::size_t missRays = 0;
        float avgHitDepth = 0.0f;
    };

    SSRStats computeStats(const std::vector<SSRHit>& hits) const {
        SSRStats stats;
        stats.totalRays = hits.size();
        float depthSum = 0.0f;
        for (const auto& h : hits) {
            if (h.hit) {
                stats.hitRays++;
                depthSum += h.hitDepth;
            } else {
                stats.missRays++;
            }
        }
        if (stats.hitRays > 0)
            stats.avgHitDepth = depthSum / static_cast<float>(stats.hitRays);
        return stats;
    }

private:
    SSRBuffer sceneBuffer_;
    SSRBuffer outputBuffer_;
    SSRRenderer renderer_;
    std::vector<SSRRay> rays_;
};

// ============================================================================
// Utility functions
// ============================================================================

// Compute the reflected direction from an incident ray and a surface
// normal. `incidentDir` is the incoming ray direction, `normal` is
// the surface normal. Returns the reflected direction.
inline Vec3 computeReflection(const Vec3& incidentDir, const Vec3& normal) {
    // R = I - 2 * (I · N) * N
    float dot = incidentDir.dot(normal);
    return incidentDir - normal * (2.0f * dot);
}

// Convert a 3D reflected direction to screen-space (for SSR ray
// generation). `cameraPosition` and `targetPosition` define the view
// ray; `reflectedDir` is the 3D reflected direction.
// Returns (dirX, dirY) in screen space.
inline Vec2 reflectToScreenSpace(const Vec3& reflectedDir,
                                 const Vec3& cameraPosition,
                                 const Vec3& targetPosition,
                                 float fov, int width, int height) {
    // The view ray goes from camera to target.
    Vec3 viewDir = (targetPosition - cameraPosition).normalized();

    // The reflected direction relative to the view ray.
    // Project the reflected direction onto the screen plane.
    // Screen right = viewDir.cross(up), screen up = cross(right, viewDir).
    Vec3 up(0.0f, 1.0f, 0.0f);
    Vec3 right = viewDir.cross(up).normalized();
    Vec3 screenUp = right.cross(viewDir);

    // Decompose reflected direction into screen-space components.
    float rightComponent = reflectedDir.dot(right);
    float upComponent = reflectedDir.dot(screenUp);

    // Scale by FOV and aspect to get pixel-space direction.
    float fovRad = fov * 3.14159265f / 180.0f;
    float tanHalfFov = std::tan(fovRad * 0.5f);
    float scaleX = tanHalfFov * static_cast<float>(width) / static_cast<float>(height);

    return Vec2(rightComponent * scaleX, upComponent * scaleX);
}

} // namespace fm
