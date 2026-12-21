// ============================================================================
// FM Engine — Parallax Occlusion Mapping (Step 28y)
// ----------------------------------------------------------------------------
// Parallax occlusion mapping adds depth to textured surfaces without
// extra geometry. A height map (grayscale texture) is used to offset
// the texture coordinates along the surface, creating the illusion of
// depth. Occlusion mapping uses ray marching through the height field
// to find the intersection point, producing correct self-shadowing.
//
//   * ParallaxConfig — system configuration: scale, layers, bias,
//     maxSteps, epsilon.
//   * HeightMap — a 1D or 2D height field for sampling.
//   * ParallaxRay — a ray originating at the surface point, marching
//     through the height field.
//   * ParallaxResult — result of the occlusion mapping: offset UVs,
//     height at intersection, occlusion factor.
//   * ParallaxMapper — the main mapper: computes ray direction,
//     marches through the height field, finds intersection, and
//     computes the offset UVs and occlusion.
//
// Pipeline:
//   1. Compute the tangent-space ray direction from the view direction
//      and the height map scale.
//   2. March through the height field in steps.
//   3. At each step, compare the ray height to the texture height.
//   4. When the ray crosses the height field, interpolate to find
//      the exact intersection point.
//   5. Compute the offset UVs and occlusion factor.
//
// Ported from standard parallax occlusion mapping techniques (MIT
// licensed refs).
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
// ParallaxConfig — system configuration
// ============================================================================

struct ParallaxConfig {
    float scale = 0.1f;         // height map scale (world units)
    int maxSteps = 32;          // max ray march steps
    float epsilon = 0.001f;     // intersection tolerance
    float bias = 0.0f;          // bias to reduce artifacts
    float minLayer = 0.0f;      // minimum height layer
    float maxLayer = 1.0f;      // maximum height layer
    bool enableOcclusion = true; // enable occlusion (vs simple parallax)
    bool enableSelfShadow = true; // enable self-shadowing
    float selfShadowStrength = 0.5f; // self-shadow opacity [0, 1]
};

// ============================================================================
// HeightMap — a 2D height field
// ============================================================================

class HeightMap {
public:
    HeightMap() = default;

    explicit HeightMap(int width, int height) {
        resize(width, height);
    }

    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        heights_.assign(static_cast<std::size_t>(width) * height, 0.5f);
    }

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t size() const { return heights_.size(); }

    // Set the height at a pixel (clamped to [0, 1]).
    void setHeight(int x, int y, float h) {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
        heights_[static_cast<std::size_t>(y) * width_ + x] =
            std::max(0.0f, std::min(1.0f, h));
    }

    // Get the height at a pixel (with clamping).
    float getHeight(int x, int y) const {
        x = std::max(0, std::min(width_ - 1, x));
        y = std::max(0, std::min(height_ - 1, y));
        return heights_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Sample the height at a UV coordinate (bilinear interpolation).
    float sample(float u, float v) const {
        if (width_ < 2 || height_ < 2) {
            return getHeight(0, 0);
        }

        float x = u * (width_ - 1);
        float y = v * (height_ - 1);

        int x0 = static_cast<int>(std::floor(x));
        int y0 = static_cast<int>(std::floor(y));
        int x1 = x0 + 1;
        int y1 = y0 + 1;

        x0 = std::max(0, std::min(width_ - 1, x0));
        x1 = std::max(0, std::min(width_ - 1, x1));
        y0 = std::max(0, std::min(height_ - 1, y0));
        y1 = std::max(0, std::min(height_ - 1, y1));

        float fx = x - x0;
        float fy = y - y0;

        float h00 = heights_[static_cast<std::size_t>(y0) * width_ + x0];
        float h10 = heights_[static_cast<std::size_t>(y0) * width_ + x1];
        float h01 = heights_[static_cast<std::size_t>(y1) * width_ + x0];
        float h11 = heights_[static_cast<std::size_t>(y1) * width_ + x1];

        float top = h00 + (h10 - h00) * fx;
        float bot = h01 + (h11 - h01) * fx;

        return top + (bot - top) * fy;
    }

    // Fill the height map with a simple gradient.
    void fillGradient() {
        for (int y = 0; y < height_; ++y) {
            for (int x = 0; x < width_; ++x) {
                float u = static_cast<float>(x) / (width_ - 1);
                float v = static_cast<float>(y) / (height_ - 1);
                setHeight(x, y, (u + v) * 0.5f);
            }
        }
    }

    // Fill with a checkerboard pattern.
    void fillCheckerboard(float scale = 4.0f) {
        for (int y = 0; y < height_; ++y) {
            for (int x = 0; x < width_; ++x) {
                float u = static_cast<float>(x) / (width_ - 1);
                float v = static_cast<float>(y) / (height_ - 1);
                float pattern = std::fmod(u * scale + v * scale, 2.0f);
                setHeight(x, y, pattern < 1.0f ? 0.8f : 0.2f);
            }
        }
    }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<float> heights_;
};

// ============================================================================
// ParallaxRay — a ray in tangent space
// ============================================================================

struct ParallaxRay {
    Vec3 origin{0.0f, 0.0f, 0.0f};     // ray origin (surface point)
    Vec3 direction{0.0f, 0.0f, 1.0f};  // ray direction (normalized)
    float currentT = 0.0f;             // current march distance
    float currentHeight = 0.0f;        // current height of the ray
    bool hit = false;                  // ray hit the height field
    bool missed = false;               // ray missed the height field
};

// ============================================================================
// ParallaxResult — result of parallax occlusion mapping
// ============================================================================

struct ParallaxResult {
    Vec2 offsetUv{0.0f, 0.0f};     // offset UVs after mapping
    float height = 0.0f;          // height at the intersection point
    float occlusion = 0.0f;       // occlusion factor (0 = no occlusion, 1 = full)
    Vec3 rayDir{0.0f, 0.0f, 1.0f}; // ray direction used
    int steps = 0;                // number of march steps taken
    bool hit = false;             // ray hit the height field
    bool valid = false;           // result is valid
};

// ============================================================================
// ParallaxMapper — the main mapper
// ============================================================================

class ParallaxMapper {
public:
    explicit ParallaxMapper(const ParallaxConfig& config = {})
        : config_(config) {}

    const ParallaxConfig& config() const { return config_; }
    void setConfig(const ParallaxConfig& c) { config_ = c; }

    // Compute the tangent-space ray direction from the view direction.
    // The ray starts at the surface point and marches in the direction
    // opposite to the view direction, offset by the height map scale.
    //
    // tangentSpaceViewDir: the view direction in tangent space (normalized).
    // The ray direction is the 2D projection of the view direction onto
    // the surface plane, scaled by the height map scale.
    static Vec3 computeRayDirection(const Vec3& tangentSpaceViewDir,
                                     float scale) {
        // The ray marches in the XY plane (tangent space), with the
        // height (Z) being the height map value.
        // The ray direction's X and Y components come from the view
        // direction's X and Y, scaled. The Z component is the step size.
        float viewX = tangentSpaceViewDir.x;
        float viewY = tangentSpaceViewDir.y;
        float viewLen = std::sqrt(viewX * viewX + viewY * viewY);

        if (viewLen < 0.001f) {
            // View is perpendicular to the surface — no parallax offset.
            return Vec3(0.0f, 0.0f, 1.0f);
        }

        // Normalize the 2D view direction.
        float dirX = viewX / viewLen;
        float dirY = viewY / viewLen;

        // The ray direction: march in the view direction, with height
        // step proportional to the scale.
        float heightStep = 1.0f / scale;

        return Vec3(dirX * 0.01f, dirY * 0.01f, heightStep).normalized();
    }

    // Simple parallax mapping (no occlusion).
    // Computes the UV offset from the view direction and height.
    static Vec2 simpleParallax(const Vec3& tangentSpaceViewDir,
                               float height, float scale) {
        float viewX = tangentSpaceViewDir.x;
        float viewY = tangentSpaceViewDir.y;

        // Offset = height * scale * viewDir / |viewDir.xy|
        float viewLen = std::sqrt(viewX * viewX + viewY * viewY);
        if (viewLen < 0.001f) {
            return Vec2(0.0f, 0.0f);
        }

        float offset = height * scale / viewLen;
        return Vec2(viewX / viewLen * offset, viewY / viewLen * offset);
    }

    // Perform parallax occlusion mapping.
    // Inputs:
    //   tangentSpaceViewDir: view direction in tangent space (normalized).
    //   uv: base texture coordinates.
    //   heightMap: the height field to sample.
    //   tangent: surface tangent (for orientation).
    //   bitangent: surface bitangent (for orientation).
    ParallaxResult map(const Vec3& tangentSpaceViewDir,
                       const Vec2& uv,
                       const HeightMap& heightMap,
                       const Vec3& tangent,
                       const Vec3& bitangent) const {
        (void)tangent;
        (void)bitangent;
        ParallaxResult result;
        result.rayDir = computeRayDirection(tangentSpaceViewDir, config_.scale);

        // If the view is nearly perpendicular, no parallax.
        float viewLen = std::sqrt(
            tangentSpaceViewDir.x * tangentSpaceViewDir.x +
            tangentSpaceViewDir.y * tangentSpaceViewDir.y);
        if (viewLen < 0.001f) {
            result.offsetUv = uv;
            result.height = heightMap.sample(uv.x, uv.y);
            result.occlusion = 0.0f;
            result.valid = true;
            result.hit = false;
            result.steps = 0;
            return result;
        }

        // Ray march.
        // (dirX/dirY computed but not used directly — the ray direction
        // handles the march.)
        float rayX = 0.0f;  // current ray position in UV space (tangent)
        float rayY = 0.0f;
        float rayZ = 0.0f;  // current height of the ray (starts at 0)

        float stepU = result.rayDir.x * config_.scale;
        float stepV = result.rayDir.y * config_.scale;
        float stepH = result.rayDir.z * config_.scale;

        float prevH = heightMap.sample(uv.x, uv.y);
        float prevRayZ = rayZ;

        int steps = 0;
        bool hit = false;
        float hitU = 0.0f, hitV = 0.0f, hitH = 0.0f;

        for (int i = 0; i < config_.maxSteps; ++i) {
            rayX += stepU;
            rayY += stepV;
            rayZ += stepH;

            float uvX = uv.x + rayX;
            float uvY = uv.y + rayY;

            float curH = heightMap.sample(uvX, uvY);

            // Check if the ray crossed the height field.
            if (prevRayZ > curH || rayZ > curH + config_.epsilon) {
                // The ray is above the height field — continue marching.
                prevH = curH;
                prevRayZ = rayZ;
                steps++;
                continue;
            }

            // The ray is below the height field — we've found the
            // intersection. Interpolate for the exact crossing point.
            float diff = prevRayZ - curH;
            float totalDiff = prevRayZ - rayZ + curH - prevH;

            if (totalDiff > 0.001f) {
                float t = diff / totalDiff;
                hitU = uv.x + (rayX - stepU) + stepU * t;
                hitV = uv.y + (rayY - stepV) + stepV * t;
                hitH = prevH + (curH - prevH) * t;
            } else {
                hitU = uv.x + rayX;
                hitV = uv.y + rayY;
                hitH = curH;
            }

            hit = true;
            steps++;
            break;
        }

        result.hit = hit;
        result.steps = steps;

        if (hit) {
            result.offsetUv = Vec2(hitU, hitV);
            result.height = hitH;
            result.valid = true;

            // Compute occlusion: how much the surface is occluded by
            // the height field above it.
            if (config_.enableOcclusion) {
                // The occlusion is based on the height difference
                // between the original surface height and the intersection.
                float originalHeight = heightMap.sample(uv.x, uv.y);
                result.occlusion = std::max(0.0f,
                    (originalHeight - hitH) * config_.selfShadowStrength);
            } else {
                result.occlusion = 0.0f;
            }
        } else {
            // Ray missed the height field — no offset.
            result.offsetUv = uv;
            result.height = heightMap.sample(uv.x, uv.y);
            result.occlusion = 0.0f;
            result.valid = true;
        }

        // Apply bias to UVs to reduce artifacts.
        if (config_.bias != 0.0f) {
            result.offsetUv.x -= config_.bias * tangentSpaceViewDir.x;
            result.offsetUv.y -= config_.bias * tangentSpaceViewDir.y;
        }

        return result;
    }

    // Compute the tangent-space view direction from world-space inputs.
    // worldViewDir: view direction in world space (normalized, pointing
    // toward the camera).
    // normal: surface normal in world space (normalized).
    // tangent: surface tangent in world space (normalized).
    // bitangent: surface bitangent in world space (normalized).
    static Vec3 worldToTangentViewDir(const Vec3& worldViewDir,
                                       const Vec3& normal,
                                       const Vec3& tangent,
                                       const Vec3& bitangent) {
        // Project the view direction onto the tangent plane.
        float dotT = worldViewDir.x * tangent.x +
                     worldViewDir.y * tangent.y +
                     worldViewDir.z * tangent.z;
        float dotB = worldViewDir.x * bitangent.x +
                     worldViewDir.y * bitangent.y +
                     worldViewDir.z * bitangent.z;
        float dotN = worldViewDir.x * normal.x +
                     worldViewDir.y * normal.y +
                     worldViewDir.z * normal.z;

        return Vec3(dotT, dotB, -dotN);
    }

    // Apply the offset UVs to sample a color from a texture.
    static Vec3 offsetColor(const Vec3& color, const ParallaxResult& result) {
        (void)result;
        return color;  // Placeholder: actual texture sampling happens elsewhere.
    }

    // Combine the occlusion factor with a base color.
    static Vec3 applyOcclusion(const Vec3& baseColor, float occlusion) {
        return Vec3(
            baseColor.x * (1.0f - occlusion),
            baseColor.y * (1.0f - occlusion),
            baseColor.z * (1.0f - occlusion));
    }

    // Get the number of steps required for a given view angle.
    static int estimateSteps(const Vec3& tangentSpaceViewDir,
                              const ParallaxConfig& config) {
        float viewLen = std::sqrt(
            tangentSpaceViewDir.x * tangentSpaceViewDir.x +
            tangentSpaceViewDir.y * tangentSpaceViewDir.y);
        if (viewLen < 0.001f) return 1;
        // More grazing angles require more steps.
        int steps = static_cast<int>(viewLen * config.maxSteps);
        return std::max(1, std::min(steps, config.maxSteps));
    }

private:
    ParallaxConfig config_;
};

} // namespace fm
