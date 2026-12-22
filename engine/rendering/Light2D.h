// ============================================================================
// FM Engine — 2D Lighting & Shadow System (Option U)
// ----------------------------------------------------------------------------
// A complete 2D lighting and shadow system for 2D rendering, ported from
// the architectural patterns of Godot's 2D lighting system (MIT licensed):
// Light2D, PointLight2D, DirectionalLight2D, LightOccluder2D, CanvasModulate.
//
// Godot's 2D lighting works by overlaying light textures over the scene
// with additive (or subtractive/mix) blending. Shadows are computed by
// intersecting light rays with occluder polygons. The engine's CPU-side
// simulation here provides the same conceptual pipeline:
//
//   1. Light2D  — base class for all 2D lights (color, energy, blend mode,
//                  layer/z ranges, item cull masks, shadow settings).
//   2. PointLight2D  — omnidirectional light with a position, range, and
//                      radial falloff. Shadows are computed from the light
//                      center to occluder polygons.
//   3. DirectionalLight2D  — light with a direction, optionally with a
//                      max distance. Shadows computed along the direction.
//   4. LightOccluder2D  — polygon(s) that block light and cast shadows.
//   5. CanvasModulate  — darkens the scene by a base ambient color,
//                      representing the final color in unlit areas.
//   6. Shadow2D  — computes whether a point is in shadow for a given
//                    light, using occluder polygons and ray casting.
//   7. LightManager2D  — manages all lights and occluders, computes
//                      lighting at arbitrary 2D points, sorts and culls
//                      lights by range, and reports statistics.
//
// The system is pure engine logic (no GPU), fully testable headless,
// and integrates with SpriteRenderer2D / Camera2D by providing light
// contribution values at sprite positions.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace fm {

// ============================================================================
// Enums
// ============================================================================

// How a light's color blends with the underlying scene.
enum class Light2DBlendMode {
    Add,  // add light color to scene (standard light)
    Sub,  // subtract light color (negative light / darkening)
    Mix,  // linear interpolation between light color and scene
};

// Shadow filtering mode, matching Godot's ShadowFilter.
enum class ShadowFilter {
    None,  // hard shadow edges, fastest
    PCF5,  // percentage closer filtering (5 samples)
    PCF13, // percentage closer filtering (13 samples)
};

// Which direction an open polygon occludes from.
enum class OccluderCullMode {
    Disabled,       // occlude from all directions
    Clockwise,      // occlude based on clockwise winding
    CounterClockwise, // occlude based on counter-clockwise winding
};

// ============================================================================
// Light2D — base class for all 2D lights
// ============================================================================

struct Light2D {
    // --- Identity ---
    std::uint32_t id = 0;

    // --- Core ---
    bool enabled = true;
    bool editorOnly = false;
    Vec3 color = Vec3(1.0f, 1.0f, 1.0f);  // light color (RGB)
    float energy = 1.0f;                   // intensity multiplier
    Light2DBlendMode blendMode = Light2DBlendMode::Add;

    // --- Range ---
    int zMin = -1024;   // minimum z-index affected
    int zMax = 1024;    // maximum z-index affected
    int layerMin = 0;   // minimum visual layer affected
    int layerMax = 0;   // maximum visual layer affected

    // --- Cull masks ---
    int itemCullMask = 1;      // which objects receive light
    int shadowItemCullMask = 1; // which occluders cast shadows

    // --- Shadow ---
    bool shadowEnabled = false;
    Vec3 shadowColor = Vec3(0.0f, 0.0f, 0.0f);  // color of shadowed areas
    ShadowFilter shadowFilter = ShadowFilter::None;
    float shadowSmooth = 0.0f;                  // shadow edge softening

    // --- Height (for z-sorting of lights) ---
    float height = 0.0f;

    // --- Texture (light blob) ---
    // The light blob texture dimensions (in world units). A null/zero
    // texture means the light uses a default radial falloff.
    Vec2 textureSize = Vec2(128.0f, 128.0f);
    Vec2 textureOffset = Vec2(0.0f, 0.0f);
    float textureScale = 1.0f;

    bool isValid() const { return enabled; }
};

// ============================================================================
// PointLight2D — omnidirectional 2D light
// ============================================================================

struct PointLight2D : Light2D {
    Vec2 position = Vec2(0.0f, 0.0f);  // world position of the light
    float range = 128.0f;              // radius of light influence

    // Compute the light contribution at a point, with falloff.
    // Returns Vec3 (color × energy × falloff). Returns zero if outside range.
    Vec3 sampleLight(const Vec2& worldPos) const {
        Vec2 delta = worldPos - position;
        float distSq = delta.dot(delta);
        float rangeSq = range * range;
        if (distSq >= rangeSq || range <= 0.0f)
            return Vec3(0.0f, 0.0f, 0.0f);

        // Smooth radial falloff (smoothstep from 1 at center to 0 at edge)
        float t = distSq / rangeSq;
        float falloff = 1.0f - t * t;  // simple quadratic falloff
        falloff = falloff * falloff;    // smoother

        return Vec3(color.x * energy * falloff,
                    color.y * energy * falloff,
                    color.z * energy * falloff);
    }

    // Distance from light to point (for sorting/culling).
    float distanceTo(const Vec2& worldPos) const {
        Vec2 delta = worldPos - position;
        return sqrtf(delta.dot(delta));
    }

    bool isPointInRange(const Vec2& worldPos) const {
        return distanceTo(worldPos) <= range;
    }
};

// ============================================================================
// DirectionalLight2D — light with a direction
// ============================================================================

struct DirectionalLight2D : Light2D {
    Vec2 direction = Vec2(0.0f, 1.0f);  // normalized light direction
    float maxDistance = 10000.0f;       // max distance for shadow computation

    // Normalize the direction on construction.
    DirectionalLight2D() {
        normalizeDirection();
    }

    // Set the direction and normalize it.
    void setDirection(const Vec2& dir) {
        direction = dir;
        normalizeDirection();
    }

    void normalizeDirection() {
        float len = sqrtf(direction.dot(direction));
        if (len > 1e-6f)
            direction = direction / len;
    }

    // Compute the light contribution at a point. Directional lights
    // don't have a falloff by position — they light everything uniformly
    // (unless maxDistance limits shadows).
    Vec3 sampleLight(const Vec2& /*worldPos*/) const {
        return Vec3(color.x * energy,
                    color.y * energy,
                    color.z * energy);
    }

    // Project a point onto the light direction to compute shadow ray.
    // Returns the signed distance along the direction from origin to point.
    float projectAlongDirection(const Vec2& point) const {
        return point.dot(direction);
    }
};

// ============================================================================
// LightOccluder2D — polygon that blocks light and casts shadows
// ============================================================================

struct LightOccluder2D {
    std::uint32_t id = 0;
    bool enabled = true;

    // Occluder polygon in world space.
    std::vector<Vec2> polygon;

    // Cull mode for open polygons.
    OccluderCullMode cullMode = OccluderCullMode::Disabled;

    // The z-index / layer of the occluder (for matching against lights).
    int zIndex = 0;
    int lightMask = 1;  // matches against light's shadowItemCullMask

    // Whether this occluder is closed (blocks from all directions).
    bool closed = true;

    bool isValid() const { return enabled && polygon.size() >= 2; }

    // Compute the signed area of the polygon (positive = CCW).
    float signedArea() const {
        float area = 0.0f;
        std::size_t n = polygon.size();
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2& a = polygon[i];
            const Vec2& b = polygon[(i + 1) % n];
            area += a.x * b.y - b.x * a.y;
        }
        return area * 0.5f;
    }

    // Is the polygon wound counter-clockwise?
    bool isCounterClockwise() const { return signedArea() > 0.0f; }

    // Is the polygon wound clockwise?
    bool isClockwise() const { return signedArea() < 0.0f; }

    // Is the point inside the polygon? (ray casting / winding number)
    bool containsPoint(const Vec2& p) const {
        if (polygon.empty()) return false;
        bool inside = false;
        std::size_t n = polygon.size();
        for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
            const Vec2& vi = polygon[i];
            const Vec2& vj = polygon[j];
            if (((vi.y > p.y) != (vj.y > p.y)) &&
                (p.x < (vj.x - vi.x) * (p.y - vi.y) / (vj.y - vi.y) + vi.x))
                inside = !inside;
        }
        return inside;
    }

    // Compute the intersection of a ray (from origin along direction)
    // with the polygon edges. Returns the t-value of the closest hit.
    // Returns -1.0 if no intersection.
    float rayIntersect(const Vec2& origin, const Vec2& dir) const {
        if (dir.dot(dir) < 1e-12f) return -1.0f;
        float tMin = -1.0f;
        std::size_t n = polygon.size();
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2& a = polygon[i];
            const Vec2& b = polygon[(i + 1) % n];
            Vec2 edge = b - a;
            float denom = cross2(dir, edge);
            if (fabsf(denom) < 1e-9f) continue; // parallel

            Vec2 toA = a - origin;
            float tEdge = cross2(toA, edge);
            float tRay = cross2(toA, dir);

            // t = distance along ray, s = position on edge
            float t = tEdge / denom;
            float s = tRay / denom;

            // t must be positive (ray goes forward), s in [0,1] (on edge)
            if (t > 1e-6f && s >= -1e-6f && s <= 1.0f + 1e-6f) {
                if (tMin < 0.0f || t < tMin)
                    tMin = t;
            }
        }
        return tMin;
    }
};

// ============================================================================
// CanvasModulate — base ambient color modulator
// ============================================================================

struct CanvasModulate {
    Vec3 color = Vec3(1.0f, 1.0f, 1.0f);  // multiplies unlit scene areas

    // Apply modulation to a color: returns color × modulate color
    Vec3 apply(const Vec3& sceneColor) const {
        return Vec3(sceneColor.x * color.x,
                    sceneColor.y * color.y,
                    sceneColor.z * color.z);
    }

    // Returns the darkened color (1 - modulate) for shadowed areas.
    Vec3 shadowColor() const {
        return Vec3(1.0f - color.x,
                    1.0f - color.y,
                    1.0f - color.z);
    }
};

// ============================================================================
// Shadow2D — shadow computation
// ============================================================================

struct Shadow2D {
    // Compute whether a point is in shadow for a point light.
    // Uses ray casting from the light to the point, testing against all
    // occluders. A point is in shadow if any occluder intersects the ray
    // closer to the light than the point.
    static bool isPointInShadow(const PointLight2D& light,
                                const Vec2& worldPos,
                                const std::vector<LightOccluder2D>& occluders) {
        // If shadow is disabled, no shadows.
        if (!light.shadowEnabled)
            return false;

        Vec2 toPoint = worldPos - light.position;
        float distToPoint = sqrtf(toPoint.dot(toPoint));
        if (distToPoint < 1e-6f)
            return false; // at the light source itself

        Vec2 dir = toPoint / distToPoint;

        for (const auto& occ : occluders) {
            if (!occ.isValid()) continue;
            if ((occ.lightMask & light.shadowItemCullMask) == 0) continue;

            float t = occ.rayIntersect(light.position, dir);
            if (t > 0.0f && t < distToPoint)
                return true;
        }
        return false;
    }

    // Compute whether a point is in shadow for a directional light.
    // Traces a ray opposite to the light direction.
    static bool isPointInShadow(const DirectionalLight2D& light,
                                const Vec2& worldPos,
                                const std::vector<LightOccluder2D>& occluders) {
        if (!light.shadowEnabled)
            return false;

        Vec2 dir = light.direction; // ray goes toward the light
        float tMax = light.maxDistance;

        for (const auto& occ : occluders) {
            if (!occ.isValid()) continue;
            if ((occ.lightMask & light.shadowItemCullMask) == 0) continue;

            float t = occ.rayIntersect(worldPos, dir);
            if (t > 0.0f && t < tMax)
                return true;
        }
        return false;
    }

    // Compute the shadow contribution color for a point light.
    // Returns light color × shadow color if in shadow, else light color.
    static Vec3 computeShadowedLight(const PointLight2D& light,
                                     const Vec2& worldPos,
                                     const std::vector<LightOccluder2D>& occluders) {
        Vec3 lightContrib = light.sampleLight(worldPos);
        if (isPointInShadow(light, worldPos, occluders)) {
            return Vec3(lightContrib.x * light.shadowColor.x,
                        lightContrib.y * light.shadowColor.y,
                        lightContrib.z * light.shadowColor.z);
        }
        return lightContrib;
    }

    // Compute the shadow contribution color for a directional light.
    static Vec3 computeShadowedLight(const DirectionalLight2D& light,
                                     const Vec2& worldPos,
                                     const std::vector<LightOccluder2D>& occluders) {
        Vec3 lightContrib = light.sampleLight(worldPos);
        if (isPointInShadow(light, worldPos, occluders)) {
            return Vec3(lightContrib.x * light.shadowColor.x,
                        lightContrib.y * light.shadowColor.y,
                        lightContrib.z * light.shadowColor.z);
        }
        return lightContrib;
    }

    // Apply PCF (percentage closer filtering) shadow smoothing.
    // Samples multiple offsets around the point and averages the shadow
    // result. The number of samples depends on the filter mode.
    static float applyPCF(const PointLight2D& light,
                          const Vec2& worldPos,
                          const std::vector<LightOccluder2D>& occluders) {
        if (light.shadowFilter == ShadowFilter::None ||
            light.shadowSmooth <= 0.0f)
            return isPointInShadow(light, worldPos, occluders) ? 0.0f : 1.0f;

        // Sample offsets for PCF
        float offsets[][2] = {
            {-1, -1}, {0, -1}, {1, -1},
            {-1,  0}, {0,  0}, {1,  0},
            {-1,  1}, {0,  1}, {1,  1},
        };

        int sampleCount = light.shadowFilter == ShadowFilter::PCF13 ? 9 : 5;
        int shadowedCount = 0;

        for (int i = 0; i < sampleCount; ++i) {
            Vec2 offset = Vec2(offsets[i][0], offsets[i][1]) * light.shadowSmooth;
            if (isPointInShadow(light, worldPos + offset, occluders))
                ++shadowedCount;
        }

        // Returns 1.0 = fully lit, 0.0 = fully shadowed
        return 1.0f - static_cast<float>(shadowedCount) / sampleCount;
    }
};

// ============================================================================
// LightManager2D — manages lights, occluders, and computes lighting
// ============================================================================

struct LightManager2D {
    std::vector<PointLight2D> pointLights;
    std::vector<DirectionalLight2D> directionalLights;
    std::vector<LightOccluder2D> occluders;
    CanvasModulate canvasModulate;

    std::uint32_t nextId = 1;

    // --- Management ---

    PointLight2D addPointLight() {
        PointLight2D light;
        light.id = nextId++;
        pointLights.push_back(light);
        return light;
    }

    PointLight2D addPointLight(const Vec2& pos, float range,
                               const Vec3& color, float energy = 1.0f) {
        pointLights.push_back(PointLight2D());
        PointLight2D& light = pointLights.back();
        light.id = nextId++;
        light.position = pos;
        light.range = range;
        light.color = color;
        light.energy = energy;
        return light;
    }

    DirectionalLight2D addDirectionalLight() {
        DirectionalLight2D light;
        light.id = nextId++;
        directionalLights.push_back(light);
        return light;
    }

    DirectionalLight2D addDirectionalLight(const Vec2& dir,
                                           const Vec3& color,
                                           float energy = 1.0f) {
        directionalLights.push_back(DirectionalLight2D());
        DirectionalLight2D& light = directionalLights.back();
        light.id = nextId++;
        light.direction = dir;
        light.normalizeDirection();
        light.color = color;
        light.energy = energy;
        return light;
    }

    LightOccluder2D addOccluder() {
        LightOccluder2D occ;
        occ.id = nextId++;
        occluders.push_back(occ);
        return occ;
    }

    LightOccluder2D addOccluder(const std::vector<Vec2>& polygon,
                                bool closed = true,
                                int lightMask = 1) {
        occluders.push_back(LightOccluder2D());
        LightOccluder2D& occ = occluders.back();
        occ.id = nextId++;
        occ.polygon = polygon;
        occ.closed = closed;
        occ.lightMask = lightMask;
        return occ;
    }

    void setCanvasModulate(const Vec3& color) {
        canvasModulate.color = color;
    }

    void clear() {
        pointLights.clear();
        directionalLights.clear();
        occluders.clear();
    }

    // --- Lighting computation ---

    // Compute the total light contribution at a world-space point.
    // Sums all point lights and directional lights, applying shadow
    // occlusion and canvas modulation. Returns the final lit color.
    Vec3 computeLighting(const Vec2& worldPos) const {
        Vec3 totalLight(0.0f, 0.0f, 0.0f);

        // Point lights
        for (const auto& light : pointLights) {
            if (!light.enabled) continue;
            if (!light.isPointInRange(worldPos)) continue;

            Vec3 contrib = Shadow2D::computeShadowedLight(
                light, worldPos, occluders);
            totalLight = Vec3(totalLight.x + contrib.x,
                              totalLight.y + contrib.y,
                              totalLight.z + contrib.z);
        }

        // Directional lights
        for (const auto& light : directionalLights) {
            if (!light.enabled) continue;

            Vec3 contrib = Shadow2D::computeShadowedLight(
                light, worldPos, occluders);
            totalLight = Vec3(totalLight.x + contrib.x,
                              totalLight.y + contrib.y,
                              totalLight.z + contrib.z);
        }

        return totalLight;
    }

    // Compute lighting at a point, returning the final scene color
    // after applying both lighting and canvas modulation.
    // `baseColor` is the unlit color of the surface at that point.
    Vec3 computeSceneColor(const Vec2& worldPos,
                           const Vec3& baseColor) const {
        Vec3 light = computeLighting(worldPos);
        // Add light contribution, then modulate by canvas
        Vec3 lit = Vec3(baseColor.x + light.x,
                        baseColor.y + light.y,
                        baseColor.z + light.z);
        // Clamp to [0,1] (lights can add beyond 1 for additive blending)
        lit = Vec3(fm::clamp(lit.x, 0.0f, 1.0f),
                   fm::clamp(lit.y, 0.0f, 1.0f),
                   fm::clamp(lit.z, 0.0f, 1.0f));
        return canvasModulate.apply(lit);
    }

    // Compute lighting for a sprite with a given center position.
    // Useful for sprite lighting integration.
    Vec3 computeSpriteLight(const Vec2& center) const {
        return computeLighting(center);
    }

    // --- Culling & sorting ---

    // Cull point lights that don't affect the given bounding rect.
    // Returns the lights that do affect the rect.
    std::vector<PointLight2D> cullLightsForRect(const Vec2& center,
                                                float halfSize) const {
        std::vector<PointLight2D> result;
        for (const auto& light : pointLights) {
            if (!light.enabled) continue;
            // Check if the light's range intersects the rect
            if (light.distanceTo(center) <= light.range + halfSize)
                result.push_back(light);
        }
        return result;
    }

    // Sort point lights by z-index (height) for correct compositing.
    std::vector<PointLight2D> sortLightsByHeight() const {
        std::vector<PointLight2D> sorted = pointLights;
        std::sort(sorted.begin(), sorted.end(),
            [](const PointLight2D& a, const PointLight2D& b) {
                return a.height < b.height;
            });
        return sorted;
    }

    // Check if a light's cull mask matches an item's mask.
    static bool maskMatches(int lightMask, int itemMask) {
        return (lightMask & itemMask) != 0;
    }

    // --- Statistics ---

    struct Stats {
        int pointLightCount = 0;
        int directionalLightCount = 0;
        int occluderCount = 0;
        int enabledLightCount = 0;
        int shadowEnabledCount = 0;
        bool hasCanvasModulate = false;
    };

    Stats computeStats() const {
        Stats stats;
        stats.pointLightCount = static_cast<int>(pointLights.size());
        stats.directionalLightCount =
            static_cast<int>(directionalLights.size());
        stats.occluderCount = static_cast<int>(occluders.size());
        for (const auto& light : pointLights) {
            if (light.enabled) ++stats.enabledLightCount;
            if (light.shadowEnabled) ++stats.shadowEnabledCount;
        }
        for (const auto& light : directionalLights) {
            if (light.enabled) ++stats.enabledLightCount;
            if (light.shadowEnabled) ++stats.shadowEnabledCount;
        }
        stats.hasCanvasModulate = canvasModulate.color != Vec3(1.0f, 1.0f, 1.0f);
        return stats;
    }
};

} // namespace fm
