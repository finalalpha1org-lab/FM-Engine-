// ============================================================================
// FM Engine — SDF (Signed Distance Field) Raymarching Renderer (Step 28s)
// ----------------------------------------------------------------------------
// A signed distance field (SDF) raymarching renderer. SDFs represent
// geometry as a function that returns the distance from any point to
// the nearest surface (negative inside, positive outside). Raymarching
// steps a ray through space, sampling the SDF at each step to find
// surface intersections. This enables procedural geometry, complex
// boolean operations, soft shadows, ambient occlusion, and infinite
// detail without traditional meshes.
//
//   * SDFPrimitive   — a single SDF shape (sphere, box, torus, capsule,
//                      cylinder, cone, plane) with a world transform.
//   * SDFOperation   — distance field operations: union, intersection,
//                      difference, smooth union (smooth-min).
//   * SDFMaterial    — surface material (color, emission, roughness,
//                      metalness, specular).
//   * SDFScene       — a collection of SDF primitives with boolean
//                      operations and materials.
//   * SDFRay         — a ray for raymarching (origin, direction).
//   * SDFHit         — a ray-SDF intersection result.
//   * SDFRenderer    — raymarching engine: marchRay, soft shadows,
//                      ambient occlusion, normal estimation, reflection.
//   * SDFStats       — raymarch statistics.
//
// The raymarching algorithm:
//   1. Start at the ray origin.
//   2. At each step, sample the SDF distance d.
//   3. If d < epsilon, we've hit the surface.
//   4. Advance: origin += direction * (d - epsilon).
//   5. Repeat until max steps or max distance.
//
// Normal estimation via tetrahedron technique (finite differences).
// Soft shadows via raymarching toward the light with distance lookup.
// Ambient occlusion via raymarching short steps and counting hits.
//
// Ported from standard SDF raymarching techniques (MIT licensed refs).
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
// SDFMaterial — surface material properties
// ============================================================================

struct SDFMaterial {
    Vec3 color{0.8f, 0.8f, 0.8f};  // base color
    Vec3 emission{0.0f, 0.0f, 0.0f}; // emissive color
    float roughness = 0.5f;        // surface roughness [0, 1]
    float metalness = 0.0f;        // metalness [0, 1]
    float specular = 0.5f;         // specular intensity
    float ambient = 0.1f;          // ambient occlusion strength
};

// ============================================================================
// SDFPrimitive — a single SDF shape
// ============================================================================

enum class SDFShape {
    Sphere,
    Box,
    Capsule,
    Cylinder,
    Cone,
    Torus,
    Plane,
    InfinitePlane
};

struct SDFPrimitive {
    SDFShape shape = SDFShape::Sphere;
    Vec3 position{0.0f, 0.0f, 0.0f};  // world position
    Vec3 rotation{0.0f, 0.0f, 0.0f};  // Euler rotation (radians, YXZ)
    Vec3 scale{1.0f, 1.0f, 1.0f};     // non-uniform scale

    // Shape parameters.
    float radius = 1.0f;              // sphere radius / capsule radius
    Vec3 halfExtents{1.0f, 1.0f, 1.0f}; // box half-extents
    float height = 2.0f;              // capsule/cylinder height
    float torusRadius = 1.0f;         // torus major radius
    float torusTube = 0.3f;           // torus minor radius
    float coneAngle = 0.5f;           // cone half-angle
    float planeY = 0.0f;              // plane height (y = planeY)

    SDFMaterial material;

    // Compute the local-space SDF (before transform).
    float localDistance(float x, float y, float z) const {
        switch (shape) {
            case SDFShape::Sphere: {
                float r = radius;
                float d = std::sqrt(x * x + y * y + z * z) - r;
                return d;
            }
            case SDFShape::Box: {
                Vec3 q = Vec3(std::abs(x) - halfExtents.x,
                              std::abs(y) - halfExtents.y,
                              std::abs(z) - halfExtents.z);
                float dx = std::max(q.x, 0.0f);
                float dy = std::max(q.y, 0.0f);
                float dz = std::max(q.z, 0.0f);
                return std::sqrt(dx * dx + dy * dy + dz * dz) +
                       std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f);
            }
            case SDFShape::Capsule: {
                // Capsule between (0, -halfH, 0) and (0, halfH, 0) with radius.
                float halfH = height * 0.5f;
                float t = std::clamp((y + halfH) /
                                     std::max(0.001f, height), 0.0f, 1.0f);
                float closestY = -halfH + t * height;
                float dx = x;
                float dy = y - closestY;
                float dz = z;
                return std::sqrt(dx * dx + dy * dy + dz * dz) - radius;
            }
            case SDFShape::Cylinder: {
                float halfH = height * 0.5f;
                float r = std::sqrt(x * x + z * z);
                float dx = r - radius;
                float dy = std::abs(y) - halfH;
                float dist = std::sqrt(std::max(dx, 0.0f) * std::max(dx, 0.0f) +
                                       std::max(dy, 0.0f) * std::max(dy, 0.0f)) +
                            std::min(std::max(dx, dy), 0.0f);
                return dist;
            }
            case SDFShape::Cone: {
                // Cone with apex at (0, halfH, 0), opening downward.
                // The cone side is defined by: r = (halfH - y) * tan(coneAngle)
                // for y in [-halfH, halfH]. The apex is at y = halfH.
                float halfH = height * 0.5f;
                float r = std::sqrt(x * x + z * z);
                float tanA = std::tan(coneAngle);

                // Distance from the point to the cone axis line.
                // The cone side in the (r, y) plane is a line from (0, halfH)
                // to (halfH*tanA, -halfH).
                // Direction along the side: (halfH*tanA, -2*halfH) / length.
                float sideDX = halfH * tanA;
                float sideDY = -2.0f * halfH;
                float sideLen = std::sqrt(sideDX * sideDX + sideDY * sideDY);
                if (sideLen < 0.001f)
                    return 1e9f;

                // Point relative to apex (0, halfH).
                float px = r;
                float py = y - halfH;

                // Project onto the side direction.
                float t = (px * sideDX + py * sideDY) / (sideLen * sideLen);
                t = std::clamp(t, 0.0f, 1.0f);

                // Closest point on the side segment.
                float cx = t * sideDX;
                float cy = t * sideDY;

                // Distance from point to closest point on side.
                float dx = px - cx;
                float dy = py - cy;
                float distSide = std::sqrt(dx * dx + dy * dy);

                // Distance to apex.
                float distApex = std::sqrt(px * px + py * py);

                // Distance to base center (0, -halfH).
                float distBase = std::sqrt(px * px + (y + halfH) * (y + halfH));

                // SDF: distance to cone surface.
                // If inside the cone, the distance is negative (distance
                // to the nearest surface, negated).
                float rAtY = (halfH - y) * tanA;
                bool inside = (r < rAtY && y < halfH && y > -halfH);
                float dist = std::min(distSide, std::min(distApex, distBase));
                if (inside) {
                    // Negative distance = penetration depth to nearest surface.
                    float toSide = rAtY - r;
                    float toApex = halfH - y;
                    float toBase = y + halfH;
                    dist = -std::min(std::min(toSide, toApex), toBase);
                }
                return dist;
            }
            case SDFShape::Torus: {
                Vec2 q(std::sqrt(x * x + z * z) - torusRadius, y);
                return std::sqrt(q.x * q.x + q.y * q.y) - torusTube;
            }
            case SDFShape::Plane:
            case SDFShape::InfinitePlane: {
                return y - planeY;
            }
            default:
                return 1e9f;
        }
    }

    // Apply world transform to a local point.
    Vec3 transformPoint(float x, float y, float z) const {
        // Simple YXZ Euler rotation around position.
        float cx = std::cos(rotation.x);
        float sx = std::sin(rotation.x);
        float cy = std::cos(rotation.y);
        float sy = std::sin(rotation.y);
        float cz = std::cos(rotation.z);
        float sz = std::sin(rotation.z);

        // Rotation matrix (YXZ order).
        // R = Ry * Rx * Rz
        float r00 = cy * cz;
        float r01 = cy * sz;
        float r02 = -sy;
        float r10 = sx * sy * cz - cx * sz;
        float r11 = sx * sy * sz + cx * cz;
        float r12 = sx * cy;
        float r20 = cx * sy * cz + sx * sz;
        float r21 = cx * sy * sz - sx * cz;
        float r22 = cx * cy;

        float wx = r00 * x + r01 * y + r02 * z;
        float wy = r10 * x + r11 * y + r12 * z;
        float wz = r20 * x + r21 * y + r22 * z;

        return Vec3(position.x + (wx * scale.x),
                    position.y + (wy * scale.y),
                    position.z + (wz * scale.z));
    }

    // Transform a world-space point back to local space (for distance).
    Vec3 worldToLocal(const Vec3& p) const {
        // Inverse of transformPoint (approximate: invert scale, then
        // inverse rotation, then subtract position).
        float cx = std::cos(rotation.x);
        float sx = std::sin(rotation.x);
        float cy = std::cos(rotation.y);
        float sy = std::sin(rotation.y);
        float cz = std::cos(rotation.z);
        float sz = std::sin(rotation.z);

        // Transpose of rotation (YXZ inverse).
        float r00 = cy * cz;
        float r01 = sx * sy * cz - cx * sz;
        float r02 = cx * sy * cz + sx * sz;
        float r10 = cy * sz;
        float r11 = sx * sy * sz + cx * cz;
        float r12 = cx * sy * sz - sx * cz;
        float r20 = -sy;
        float r21 = sx * cy;
        float r22 = cx * cy;

        Vec3 local(p.x - position.x, p.y - position.y, p.z - position.z);
        float lx = (r00 * local.x + r01 * local.y + r02 * local.z) / scale.x;
        float ly = (r10 * local.x + r11 * local.y + r12 * local.z) / scale.y;
        float lz = (r20 * local.x + r21 * local.y + r22 * local.z) / scale.z;

        return Vec3(lx, ly, lz);
    }

    // Compute the SDF distance from a world-space point.
    float distance(const Vec3& p) const {
        Vec3 local = worldToLocal(p);
        return localDistance(local.x, local.y, local.z);
    }
};

// ============================================================================
// SDFOperation — distance field operations
// ============================================================================

// Union: closest distance among all fields.
inline float sdUnion(float d1, float d2) {
    return std::min(d1, d2);
}

// Intersection: furthest inside (max distance, but still negative).
inline float sdIntersection(float d1, float d2) {
    return std::max(d1, d2);
}

// Difference: d1 minus d2 (subtract d2 from d1).
inline float sdDifference(float d1, float d2) {
    return std::max(d1, -d2);
}

// Smooth union (smooth-min): smooth blend between two fields.
// Dips at most k/4 below min(d1, d2), creating a smooth transition.
inline float sdSmoothUnion(float d1, float d2, float k = 1.0f) {
    float h = std::max(k - std::abs(d2 - d1), 0.0f);
    return std::min(d1, d2) - 0.25f * h * h / k;
}

// ============================================================================
// SDFScene — collection of SDF primitives with operations
// ============================================================================

enum class SDFOp {
    Union,
    Intersect,
    Subtract,
    Smooth
};

struct SDFNode {
    SDFPrimitive primitive;
    SDFOp op = SDFOp::Union;     // operation to combine with previous
    float smoothK = 1.0f;        // smooth-min smoothness parameter
};

struct SDFLight {
    Vec3 direction{0.0f, -1.0f, 0.0f};  // direction light travels
    Vec3 color{1.0f, 1.0f, 0.95f};
    float intensity = 1.0f;
};

struct SDFConfig {
    int maxSteps = 128;          // maximum raymarch steps per ray
    float maxDistance = 100.0f;  // maximum ray march distance
    float startDistance = 0.001f; // initial step distance
    float epsilon = 0.001f;      // hit threshold
    int shadowSteps = 32;        // steps for shadow raymarching
    int aoSteps = 8;             // steps for ambient occlusion
    float aoRadius = 1.0f;       // AO raymarching radius
    float softShadowSharpness = 8.0f; // soft shadow edge sharpness
    float ambientStrength = 0.1f;  // ambient light strength
    float reflectionBounces = 1;   // number of reflection bounces
};

struct SDFStats {
    int rayCount = 0;
    int totalSteps = 0;
    int hitCount = 0;
    int missCount = 0;
    float maxStepsUsed = 0.0f;
};

class SDFScene {
public:
    SDFScene() = default;

    explicit SDFScene(const SDFConfig& config)
        : config_(config) {}

    const SDFConfig& config() const { return config_; }
    void setConfig(const SDFConfig& c) { config_ = c; }

    // Add a primitive to the scene.
    int addPrimitive(const SDFPrimitive& prim, SDFOp op = SDFOp::Union,
                     float smoothK = 1.0f) {
        nodes_.push_back({prim, op, smoothK});
        return static_cast<int>(nodes_.size()) - 1;
    }

    void clear() { nodes_.clear(); }
    int primitiveCount() const { return static_cast<int>(nodes_.size()); }
    const SDFNode& node(int index) const { return nodes_[index]; }

    // Compute the combined SDF at a world-space point.
    float distance(const Vec3& p) const {
        if (nodes_.empty())
            return 1e9f;

        float result = nodes_[0].primitive.distance(p);
        for (std::size_t i = 1; i < nodes_.size(); ++i) {
            float d = nodes_[i].primitive.distance(p);
            switch (nodes_[i].op) {
                case SDFOp::Union:
                    result = sdUnion(result, d);
                    break;
                case SDFOp::Intersect:
                    result = sdIntersection(result, d);
                    break;
                case SDFOp::Subtract:
                    result = sdDifference(result, d);
                    break;
                case SDFOp::Smooth:
                    result = sdSmoothUnion(result, d, nodes_[i].smoothK);
                    break;
            }
        }
        return result;
    }

    // Find which primitive is closest to the point (for material).
    int closestPrimitive(const Vec3& p) const {
        int closest = -1;
        float bestDist = 1e9f;
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            float d = nodes_[i].primitive.distance(p);
            if (d < bestDist) {
                bestDist = d;
                closest = static_cast<int>(i);
            }
        }
        return closest;
    }

    // Get the material at a surface point.
    SDFMaterial materialAt(const Vec3& p) const {
        int idx = closestPrimitive(p);
        if (idx >= 0)
            return nodes_[idx].primitive.material;
        return SDFMaterial{};
    }

    // Get the light.
    void setLight(const SDFLight& l) { light_ = l; }
    const SDFLight& light() const { return light_; }

private:
    SDFConfig config_;
    SDFLight light_;
    std::vector<SDFNode> nodes_;
};

// ============================================================================
// SDFRay — a ray for raymarching
// ============================================================================

struct SDFRay {
    Vec3 origin{0.0f, 0.0f, 0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f};
    float maxDistance = 100.0f;

    Vec3 positionAt(float t) const {
        return origin + direction * t;
    }
};

// ============================================================================
// SDFHit — a ray-SDF intersection result
// ============================================================================

struct SDFHit {
    bool hit = false;
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float distance = 0.0f;
    int steps = 0;
    SDFMaterial material;
};

// ============================================================================
// SDFRenderer — raymarching engine
// ============================================================================

class SDFRenderer {
public:
    explicit SDFRenderer(const SDFConfig& config = {})
        : config_(config) {}

    const SDFConfig& config() const { return config_; }
    void setConfig(const SDFConfig& c) { config_ = c; }

    // March a ray through the scene SDF. Returns the hit result.
    SDFHit marchRay(const SDFRay& ray, const SDFScene& scene) {
        SDFHit result;
        Vec3 pos = ray.origin;
        Vec3 dir = ray.direction;
        float dirLen = dir.length();
        if (dirLen > 0.001f)
            dir = dir / dirLen;

        float t = 0.0f;
        float maxT = std::min(ray.maxDistance, config_.maxDistance);
        int steps = 0;

        for (; steps < config_.maxSteps; ++steps) {
            float d = scene.distance(pos);
            if (d < config_.epsilon) {
                result.hit = true;
                result.position = pos;
                result.distance = d;
                result.steps = steps + 1;
                result.material = scene.materialAt(pos);
                result.normal = estimateNormal(pos, scene);
                break;
            }
            t += d - config_.epsilon;
            if (t >= maxT)
                break;
            pos = ray.origin + dir * t;
        }

        result.steps = steps;
        return result;
    }

    // Estimate the surface normal using the tetrahedron technique.
    static Vec3 estimateNormal(const Vec3& p, const SDFScene& scene) {
        float e = 0.001f;
        Vec3 n;
        n.x = scene.distance(Vec3(p.x + e, p.y, p.z)) -
              scene.distance(Vec3(p.x - e, p.y, p.z));
        n.y = scene.distance(Vec3(p.x, p.y + e, p.z)) -
              scene.distance(Vec3(p.x, p.y - e, p.z));
        n.z = scene.distance(Vec3(p.x, p.y, p.z + e)) -
              scene.distance(Vec3(p.x, p.y, p.z - e));
        float len = n.length();
        if (len > 0.001f)
            n = n / len;
        else
            n = Vec3(0.0f, 1.0f, 0.0f);
        return n;
    }

    // Compute soft shadows by raymarching toward the light.
    // Returns 0 = fully shadowed, 1 = fully lit.
    float softShadow(const Vec3& origin, const SDFScene& scene) const {
        Vec3 lightDir = scene.light().direction;
        float lightLen = lightDir.length();
        if (lightLen < 0.001f)
            return 1.0f;
        lightDir = lightDir / lightLen;

        float t = 0.001f;
        float maxT = config_.maxDistance;
        float result = 1.0f;

        for (int i = 0; i < config_.shadowSteps; ++i) {
            Vec3 pos = origin + lightDir * t;
            float d = scene.distance(pos);
            if (d < config_.epsilon) {
                // Shadowed. Compute soft edge based on distance.
                float shadow = std::clamp(
                    (d - config_.epsilon) * config_.softShadowSharpness,
                    0.0f, 1.0f);
                result *= shadow;
                break;
            }
            t += d;
            if (t > maxT)
                break;
        }
        return result;
    }

    // Compute ambient occlusion by raymarching short steps.
    // Returns 0 = fully occluded, 1 = fully exposed.
    float ambientOcclusion(const Vec3& p, const Vec3& normal,
                           const SDFScene& scene) const {
        float result = 1.0f;
        float t = 0.1f;
        float maxT = config_.aoRadius;
        float stepSize = maxT / static_cast<float>(config_.aoSteps);

        for (int i = 0; i < config_.aoSteps; ++i) {
            Vec3 pos = p + normal * t;
            float d = scene.distance(pos);
            // AO contribution: how close is the surface.
            float occlusion = 1.0f -
                std::clamp(d / maxT, 0.0f, 1.0f);
            result *= (1.0f - occlusion * 0.5f);
            t += stepSize;
            if (t > maxT)
                break;
        }
        return result;
    }

    // Compute the full shading at a hit point.
    Vec3 shade(const SDFHit& hit, const SDFScene& scene) {
        Vec3 normal = hit.normal;
        Vec3 lightDir = scene.light().direction;
        float lightLen = lightDir.length();
        if (lightLen > 0.001f)
            lightDir = lightDir / lightLen;

        // Diffuse lighting.
        float NdotL = std::max(0.0f, normal.x * lightDir.x +
                                  normal.y * lightDir.y +
                                  normal.z * lightDir.z);

        // Soft shadow.
        float shadow = softShadow(hit.position + normal * 0.001f, scene);

        // Ambient occlusion.
        float ao = ambientOcclusion(hit.position, normal, scene);

        // Diffuse contribution.
        Vec3 diffuse = hit.material.color *
                       (NdotL * shadow * scene.light().intensity);

        // Ambient contribution.
        Vec3 ambient = hit.material.color *
                       (config_.ambientStrength + hit.material.ambient);
        ambient *= ao;

        // Emission.
        Vec3 emission = hit.material.emission;

        // Simple specular (Blinn-Phong).
        Vec3 viewDir = -hit.normal;  // approximate view direction
        Vec3 halfDir = (lightDir + viewDir).normalized();
        float NdotH = std::max(0.0f, normal.x * halfDir.x +
                                   normal.y * halfDir.y +
                                   normal.z * halfDir.z);
        float specPower = 32.0f / std::max(0.01f, hit.material.roughness);
        float specular = std::pow(NdotH, specPower) *
                         hit.material.specular * shadow;

        Vec3 specColor(specular * scene.light().color.x,
                       specular * scene.light().color.y,
                       specular * scene.light().color.z);

        return diffuse + ambient + emission + specColor;
    }

    // Render a single pixel: march the ray and shade the hit.
    Vec3 renderPixel(const SDFRay& ray, const SDFScene& scene) {
        SDFHit hit = marchRay(ray, scene);
        if (hit.hit) {
            return shade(hit, scene);
        }
        return Vec3(0.0f, 0.0f, 0.0f);  // background
    }

    // Reset stats.
    void resetStats() {
        stats_.rayCount = 0;
        stats_.totalSteps = 0;
        stats_.hitCount = 0;
        stats_.missCount = 0;
        stats_.maxStepsUsed = 0.0f;
    }

    const SDFStats& stats() const { return stats_; }

private:
    SDFConfig config_;
    SDFStats stats_;
};

} // namespace fm
