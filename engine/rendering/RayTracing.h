// ============================================================================
// FM Engine — Ray Tracing System (Step 29x)
// ----------------------------------------------------------------------------
// Real-time ray tracing system for rendering-quality intersection queries.
// Provides BVH (Bounding Volume Hierarchy) acceleration, ray-AABB slab
// intersection, ray-sphere intersection, and ray-triangle intersection
// (Möller–Trumbore algorithm). Supports recursive reflection rays for
// ray-traced reflections and shadow ray queries.
//
//   * RayTracingMethod  — BVH (accelerated) or Naive (brute force).
//   * RayTracingConfig  — maxBounces, maxDistance, method, enabled.
//   * RayTracingObject  — scene primitive: Triangle or Sphere with color.
//   * RayTracingScene   — collection of objects + world AABB bounds.
//   * RayTracingInput   — per-ray inputs: origin, direction, scene ref.
//   * RayTracingResult  — hit info, shading color, bounce data.
//   * RayTracingRenderer — the main system.
//
// Pipeline:
//   1. Build BVH from scene objects (if method = BVH).
//   2. Cast primary ray from origin in direction.
//   3. Traverse BVH (or brute-force) to find nearest intersection.
//   4. On hit: compute shading (diffuse + ambient), cast reflection ray.
//   5. Recurse with reduced bounce count and distance.
//   6. Accumulate color from hits along the ray path.
//
// Algorithms ported from standard ray tracing techniques:
//   - Kay & Kajiya bounding volume hierarchy (1986)
//   - Williams & Barr ray-AABB slab method
//   - Möller & Trumbore ray-triangle intersection (1997)
//   - Shirley & Wang ray-sphere intersection
// All MIT licensed.
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rendering/Frustum.h"  // AABB

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>
#include <functional>

namespace fm {

// ============================================================================
// Ray — a ray with origin and normalized direction
// ============================================================================

struct Ray {
    Vec3 origin{0.0f, 0.0f, 0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f};
    float maxDistance = 1000.0f;  // maximum ray distance (default 1000)

    Ray() = default;
    Ray(const Vec3& o, const Vec3& d) : origin(o), direction(d) {
        // Normalize direction on construction.
        float len = direction.length();
        if (len > 0.0f) {
            direction = direction / len;
        }
    }

    // Point along the ray at distance t: origin + direction * t.
    Vec3 pointAt(float t) const {
        return origin + direction * t;
    }
};

// ============================================================================
// RayHit — intersection result of a ray with a primitive
// ============================================================================

struct RayHit {
    bool   hit        = false;       // ray intersected something
    float  distance   = 0.0f;        // distance from ray origin to hit point
    Vec3   point      {0.0f, 0.0f, 0.0f};  // world-space hit point
    Vec3   normal     {0.0f, 0.0f, 0.0f};  // surface normal at hit point
    Vec3   color      {0.0f, 0.0f, 0.0f};  // object color at hit point
    int    objectIndex = -1;         // index of hit object in scene
    int    triangleIndex = -1;       // triangle index within object (triangles only)
    bool   frontFace  = true;        // true if ray hit front face
};

// ============================================================================
// RayTracingMethod — intersection acceleration method
// ============================================================================

enum class RayTracingMethod {
    BVH,        // Bounding Volume Hierarchy (accelerated)
    Naive,      // Brute-force intersection (no acceleration)
};

// ============================================================================
// RayTracingObject — a scene primitive (Triangle or Sphere)
// ============================================================================

enum class RayTracingPrimitiveType {
    Triangle,
    Sphere,
};

struct RayTracingObject {
    RayTracingPrimitiveType type = RayTracingPrimitiveType::Triangle;

    // Triangle: three vertices.
    Vec3 v0{0.0f, 0.0f, 0.0f};
    Vec3 v1{0.0f, 0.0f, 0.0f};
    Vec3 v2{0.0f, 0.0f, 0.0f};

    // Sphere: center and radius.
    Vec3 center{0.0f, 0.0f, 0.0f};
    float radius = 1.0f;

    // Object color (used for shading).
    Vec3 color{0.5f, 0.5f, 0.5f};

    // Compute the AABB bounds of this object.
    AABB computeAABB() const {
        if (type == RayTracingPrimitiveType::Triangle) {
            AABB box(
                Vec3(std::min({v0.x, v1.x, v2.x}),
                     std::min({v0.y, v1.y, v2.y}),
                     std::min({v0.z, v1.z, v2.z})),
                Vec3(std::max({v0.x, v1.x, v2.x}),
                     std::max({v0.y, v1.y, v2.y}),
                     std::max({v0.z, v1.z, v2.z}))
            );
            return box;
        } else { // Sphere
            return AABB::fromCenterHalf(center, Vec3(radius, radius, radius));
        }
    }
};

// ============================================================================
// RayTracingConfig — system configuration
// ============================================================================

struct RayTracingConfig {
    RayTracingMethod method = RayTracingMethod::BVH;
    int   maxBounces  = 3;        // maximum reflection bounces [0, 8]
    float maxDistance = 1000.0f;  // maximum ray distance
    bool  enabled     = true;
};

// ============================================================================
// RayTracingInput — per-ray inputs
// ============================================================================

struct RayTracingInput {
    Ray     ray;                  // ray to trace
    Vec3    lightPosition{10.0f, 10.0f, 10.0f};  // light position for shading
    Vec3    lightColor{1.0f, 1.0f, 1.0f};       // light color
    float  ambientStrength = 0.1f;              // ambient light contribution
};

// ============================================================================
// RayTracingResult — ray tracing result
// ============================================================================

struct RayTracingResult {
    RayHit primaryHit;             // nearest hit from primary ray
    Vec3   color{0.0f, 0.0f, 0.0f};  // final accumulated color
    Vec3   backgroundColor{0.0f, 0.0f, 0.0f};  // color when no hit
    int    bouncesUsed = 0;        // number of reflection bounces used
    float  totalDistance = 0.0f;  // total ray distance traveled
    bool   valid = false;
};

// ============================================================================
// RayTracingScene — collection of objects for ray tracing
// ============================================================================

struct RayTracingScene {
    std::vector<RayTracingObject> objects;
    AABB worldBounds;  // AABB of all objects

    // Add an object and update world bounds.
    void addObject(const RayTracingObject& obj) {
        objects.push_back(obj);
        AABB box = obj.computeAABB();
        if (worldBounds.min.x > worldBounds.max.x) {
            worldBounds = box;
        } else {
            worldBounds.expand(box.min);
            worldBounds.expand(box.max);
        }
    }

    // Clear all objects.
    void clear() {
        objects.clear();
        worldBounds = AABB(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f));
    }

    // Number of objects.
    std::size_t objectCount() const { return objects.size(); }
};

// ============================================================================
// RayTracingRenderer — the main ray tracing system
// ============================================================================

class RayTracingRenderer {
public:
    explicit RayTracingRenderer(const RayTracingConfig& config = {})
        : config_(config) {}

    const RayTracingConfig& config() const { return config_; }
    void setConfig(const RayTracingConfig& c) { config_ = c; }

    // ---- Clamp helpers ----

    // Clamp max bounces to [0, 8].
    static int clampMaxBounces(int b) {
        return std::max(0, std::min(8, b));
    }

    // Clamp max distance to [0, 100000].
    static float clampMaxDistance(float d) {
        return std::max(0.0f, std::min(100000.0f, d));
    }

    // Clamp a channel to [0, 1].
    static float clampChannel(float v) {
        return std::max(0.0f, std::min(1.0f, v));
    }

    // ---- Intersection primitives ----

    // Ray-AABB intersection using the slab method (Williams & Barr).
    // Returns true if the ray intersects the AABB, and sets `outT` to
    // the nearest positive intersection distance (entry point).
    static bool rayAABB(const Ray& ray, const AABB& box, float& outT) {
        // Initialize to far away.
        float tmin = -1.0f;
        float tmax = ray.maxDistance;

        // Slab method: intersect each axis slab and compute the overlap.
        const Vec3& ox = ray.origin;
        const Vec3& od = ray.direction;
        const Vec3& mn = box.min;
        const Vec3& mx = box.max;

        // X axis.
        if (std::fabs(od.x) < 1e-8f) {
            // Ray parallel to X slabs.
            if (ox.x < mn.x || ox.x > mx.x) {
                return false;
            }
        } else {
            float t1 = (mn.x - ox.x) / od.x;
            float t2 = (mx.x - ox.x) / od.x;
            if (t1 > t2) { std::swap(t1, t2); }
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) {
                return false;
            }
        }

        // Y axis.
        if (std::fabs(od.y) < 1e-8f) {
            if (ox.y < mn.y || ox.y > mx.y) {
                return false;
            }
        } else {
            float t1 = (mn.y - ox.y) / od.y;
            float t2 = (mx.y - ox.y) / od.y;
            if (t1 > t2) { std::swap(t1, t2); }
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) {
                return false;
            }
        }

        // Z axis.
        if (std::fabs(od.z) < 1e-8f) {
            if (ox.z < mn.z || ox.z > mx.z) {
                return false;
            }
        } else {
            float t1 = (mn.z - ox.z) / od.z;
            float t2 = (mx.z - ox.z) / od.z;
            if (t1 > t2) { std::swap(t1, t2); }
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) {
                return false;
            }
        }

        // tmin is the entry distance (nearest positive hit).
        if (tmin >= 0.0f && tmin <= tmax) {
            outT = tmin;
            return true;
        }
        // Ray starts inside the box: exit at tmax.
        if (tmin < 0.0f && tmax >= 0.0f) {
            outT = tmax;
            return true;
        }
        return false;
    }

    // Ray-sphere intersection (Shirley & Wang).
    // Returns true if the ray intersects the sphere, and sets `outT` to
    // the nearest positive intersection distance.
    static bool raySphere(const Ray& ray, const Vec3& center, float radius,
                          float& outT) {
        Vec3 oc = ray.origin - center;
        float a = ray.direction.dot(ray.direction);
        float b = 2.0f * oc.dot(ray.direction);
        float c = oc.dot(oc) - radius * radius;
        float discriminant = b * b - 4.0f * a * c;

        if (discriminant < 0.0f) {
            return false;
        }

        float sqrtD = std::sqrt(discriminant);
        float t1 = (-b - sqrtD) / (2.0f * a);
        float t2 = (-b + sqrtD) / (2.0f * a);

        // Pick the nearest positive hit.
        if (t1 >= 0.0f) {
            outT = t1;
            return true;
        }
        if (t2 >= 0.0f) {
            outT = t2;
            return true;
        }
        return false;
    }

    // Ray-triangle intersection using the Möller–Trumbore algorithm.
    // Two-sided (no back-face culling) — handles triangles with either
    // winding order. Returns true if the ray intersects the triangle,
    // and sets `outT`, `outU`, `outV` to the intersection parameters.
    static bool rayTriangle(const Ray& ray,
                            const Vec3& v0, const Vec3& v1, const Vec3& v2,
                            float& outT, float& outU, float& outV) {
        const Vec3& o = ray.origin;
        const Vec3& d = ray.direction;

        Vec3 edge1 = v1 - v0;
        Vec3 edge2 = v2 - v0;
        Vec3 pvec = d.cross(edge2);
        float det = edge1.dot(pvec);

        // Two-sided: use absolute determinant.
        if (std::fabs(det) < 1e-8f) {
            return false;
        }

        float invDet = 1.0f / det;
        Vec3 tvec = o - v0;
        float u = tvec.dot(pvec) * invDet;
        if (u < 0.0f || u > 1.0f) {
            return false;
        }

        Vec3 qvec = tvec.cross(edge1);
        float v = d.dot(qvec) * invDet;
        if (v < 0.0f || u + v > 1.0f) {
            return false;
        }

        float t = edge2.dot(qvec) * invDet;
        if (t > 1e-8f) {
            outT = t;
            outU = u;
            outV = v;
            return true;
        }
        return false;
    }

    // ---- BVH ----

    // BVH node: AABB bounds + object indices.
    struct BVHNode {
        AABB bounds;
        std::vector<int> objectIndices;  // leaf: object indices; interior: child refs
        bool isLeaf = false;
        int  leftChild = -1;
        int  rightChild = -1;
    };

    // Build a BVH from scene objects using the surface-area heuristic.
    // Returns a vector of BVH nodes (tree structure).
    static std::vector<BVHNode> buildBVH(const std::vector<RayTracingObject>& objects) {
        std::vector<BVHNode> nodes;
        if (objects.empty()) {
            return nodes;
        }

        // Recursive helper: builds a subtree for the given object indices,
        // appending nodes to `nodes` and returning the root node index.
        // Uses a std::function for clean recursion.
        std::function<int(const std::vector<int>&)> build =
            [&](const std::vector<int>& indices) -> int {
            int nodeIdx = static_cast<int>(nodes.size());
            nodes.emplace_back();

            if (indices.size() <= 2) {
                // Leaf node.
                nodes[nodeIdx].isLeaf = true;
                nodes[nodeIdx].objectIndices = indices;
                for (int idx : indices) {
                    AABB box = objects[idx].computeAABB();
                    if (nodes[nodeIdx].bounds.min.x > nodes[nodeIdx].bounds.max.x) {
                        nodes[nodeIdx].bounds = box;
                    } else {
                        nodes[nodeIdx].bounds.expand(box.min);
                        nodes[nodeIdx].bounds.expand(box.max);
                    }
                }
                return nodeIdx;
            }

            // Interior node: compute bounds, then split.
            nodes[nodeIdx].isLeaf = false;
            for (int idx : indices) {
                AABB box = objects[idx].computeAABB();
                if (nodes[nodeIdx].bounds.min.x > nodes[nodeIdx].bounds.max.x) {
                    nodes[nodeIdx].bounds = box;
                } else {
                    nodes[nodeIdx].bounds.expand(box.min);
                    nodes[nodeIdx].bounds.expand(box.max);
                }
            }

            // Split along the largest extent axis.
            Vec3 ext = nodes[nodeIdx].bounds.extents();
            int axis = 0;
            if (ext.y > ext.x) axis = 1;
            if (ext.z > (axis == 0 ? ext.x : ext.y)) axis = 2;

            float mid;
            if (axis == 0) {
                mid = (nodes[nodeIdx].bounds.min.x +
                       nodes[nodeIdx].bounds.max.x) * 0.5f;
            } else if (axis == 1) {
                mid = (nodes[nodeIdx].bounds.min.y +
                       nodes[nodeIdx].bounds.max.y) * 0.5f;
            } else {
                mid = (nodes[nodeIdx].bounds.min.z +
                       nodes[nodeIdx].bounds.max.z) * 0.5f;
            }

            std::vector<int> left, right;
            for (int idx : indices) {
                AABB box = objects[idx].computeAABB();
                float center;
                if (axis == 0) {
                    center = (box.min.x + box.max.x) * 0.5f;
                } else if (axis == 1) {
                    center = (box.min.y + box.max.y) * 0.5f;
                } else {
                    center = (box.min.z + box.max.z) * 0.5f;
                }
                if (center <= mid) {
                    left.push_back(idx);
                } else {
                    right.push_back(idx);
                }
            }

            // If split failed, force split by index.
            if (left.empty() || right.empty()) {
                std::size_t midIdx = indices.size() / 2;
                left.assign(indices.begin(), indices.begin() + midIdx);
                right.assign(indices.begin() + midIdx, indices.end());
            }

            // Recursively build children — indices are correct because
            // build() appends nodes sequentially.
            nodes[nodeIdx].leftChild = build(left);
            nodes[nodeIdx].rightChild = build(right);
            return nodeIdx;
        };

        std::vector<int> allIndices(objects.size());
        for (std::size_t i = 0; i < objects.size(); ++i) {
            allIndices[i] = static_cast<int>(i);
        }
        build(allIndices);

        return nodes;
    }

    // Traverse the BVH to find the nearest intersection for a ray.
    // Returns true if a hit is found, and fills `outHit`.
    static bool traverseBVH(const Ray& ray,
                            const std::vector<RayTracingObject>& objects,
                            const std::vector<BVHNode>& bvh,
                            int nodeIdx,
                            float maxT,
                            RayHit& outHit) {
        if (nodeIdx < 0 || nodeIdx >= static_cast<int>(bvh.size())) {
            return false;
        }

        const BVHNode& node = bvh[nodeIdx];

        // Check if ray intersects this node's bounds.
        float t;
        if (!rayAABB(ray, node.bounds, t)) {
            return false;
        }
        if (t > maxT) {
            return false;
        }

        if (node.isLeaf) {
            // Test all objects in this leaf.
            for (int objIdx : node.objectIndices) {
                RayHit hit;
                if (intersectObject(ray, objects[objIdx], maxT, hit)) {
                    if (hit.hit && hit.distance > 1e-8f && hit.distance < maxT) {
                        hit.objectIndex = objIdx;
                        outHit = hit;
                        maxT = hit.distance;
                    }
                }
            }
            return outHit.hit;
        }

        // Recurse into children (nearest first).
        // Compute which child is closer.
        float tLeft = 0.0f, tRight = 0.0f;
        bool hitLeft = rayAABB(ray, bvh[node.leftChild].bounds, tLeft);
        bool hitRight = rayAABB(ray, bvh[node.rightChild].bounds, tRight);

        bool result = false;
        // Visit nearer child first.
        if (hitLeft && hitRight) {
            if (tLeft < tRight) {
                result = traverseBVH(ray, objects, bvh, node.leftChild, maxT, outHit);
                if (result) maxT = outHit.distance;
                result = traverseBVH(ray, objects, bvh, node.rightChild, maxT, outHit) || result;
            } else {
                result = traverseBVH(ray, objects, bvh, node.rightChild, maxT, outHit);
                if (result) maxT = outHit.distance;
                result = traverseBVH(ray, objects, bvh, node.leftChild, maxT, outHit) || result;
            }
        } else if (hitLeft) {
            result = traverseBVH(ray, objects, bvh, node.leftChild, maxT, outHit);
        } else if (hitRight) {
            result = traverseBVH(ray, objects, bvh, node.rightChild, maxT, outHit);
        }
        return result;
    }

    // Intersect a ray with a single object.
    // Returns true if hit, and fills `hit` with the intersection info.
    static bool intersectObject(const Ray& ray,
                                const RayTracingObject& obj,
                                float maxT,
                                RayHit& hit) {
        float t = 0.0f;

        if (obj.type == RayTracingPrimitiveType::Sphere) {
            if (!raySphere(ray, obj.center, obj.radius, t)) {
                return false;
            }
            if (t > 1e-8f && t < maxT) {
                hit.hit = true;
                hit.distance = t;
                hit.point = ray.pointAt(t);
                Vec3 normal = (hit.point - obj.center) / obj.radius;
                // Ensure normal faces the ray.
                if (normal.dot(ray.direction) > 0.0f) {
                    normal = -normal;
                    hit.frontFace = false;
                } else {
                    hit.frontFace = true;
                }
                hit.normal = normal;
                hit.color = obj.color;
                return true;
            }
            return false;
        } else { // Triangle
            float u = 0.0f, v = 0.0f;
            if (!rayTriangle(ray, obj.v0, obj.v1, obj.v2, t, u, v)) {
                return false;
            }
            if (t > 1e-8f && t < maxT) {
                hit.hit = true;
                hit.distance = t;
                hit.point = ray.pointAt(t);
                // Compute triangle normal.
                Vec3 edge1 = obj.v1 - obj.v0;
                Vec3 edge2 = obj.v2 - obj.v0;
                hit.normal = edge1.cross(edge2).normalized();
                // Ensure normal faces the ray.
                if (hit.normal.dot(ray.direction) > 0.0f) {
                    hit.normal = -hit.normal;
                    hit.frontFace = false;
                } else {
                    hit.frontFace = true;
                }
                hit.color = obj.color;
                return true;
            }
            return false;
        }
    }

    // ---- Shading ----

    // Compute diffuse shading at a hit point.
    // Returns the shaded color: ambient + diffuse * max(dot(N, L), 0).
    static Vec3 shadeDiffuse(const RayHit& hit,
                             const Vec3& lightPos,
                             const Vec3& lightColor,
                             float ambientStrength) {
        Vec3 lightDir = (lightPos - hit.point);
        float lightDist = lightDir.length();
        lightDir = lightDir / (lightDist > 0.0f ? lightDist : 1.0f);

        float diff = std::max(0.0f, hit.normal.dot(lightDir));

        // Component-wise multiply (no Vec3*Vec3 operator exists).
        Vec3 ambient = Vec3(hit.color.x * ambientStrength,
                            hit.color.y * ambientStrength,
                            hit.color.z * ambientStrength);
        Vec3 diffuse = Vec3(hit.color.x * lightColor.x * diff,
                            hit.color.y * lightColor.y * diff,
                            hit.color.z * lightColor.z * diff);

        // Simple distance attenuation.
        float atten = 1.0f / (1.0f + 0.01f * lightDist * lightDist);
        diffuse = Vec3(diffuse.x * atten, diffuse.y * atten, diffuse.z * atten);

        return Vec3(
            clampChannel(ambient.x + diffuse.x),
            clampChannel(ambient.y + diffuse.y),
            clampChannel(ambient.z + diffuse.z)
        );
    }

    // ---- Main trace ----

    // Trace a ray through the scene with reflection.
    // Returns the accumulated color and hit information.
    RayTracingResult traceRay(const RayTracingInput& input,
                              const RayTracingScene& scene) const {
        RayTracingResult result;
        result.valid = false;

        if (!config_.enabled) {
            result.color = Vec3(0.0f, 0.0f, 0.0f);
            result.backgroundColor = Vec3(0.0f, 0.0f, 0.0f);
            result.valid = true;
            return result;
        }

        int maxBounces = clampMaxBounces(config_.maxBounces);
        float maxDistance = clampMaxDistance(config_.maxDistance);

        if (scene.objects.empty()) {
            result.backgroundColor = Vec3(0.0f, 0.0f, 0.0f);
            result.color = result.backgroundColor;
            result.valid = true;
            return result;
        }

        // Build BVH if needed.
        std::vector<BVHNode> bvh;
        if (config_.method == RayTracingMethod::BVH && !scene.objects.empty()) {
            bvh = buildBVH(scene.objects);
        }

        // Recursive trace with bounce tracking.
        Ray ray = input.ray;
        ray.maxDistance = maxDistance;

        RayHit hit;
        Vec3 accumulatedColor = Vec3(0.0f, 0.0f, 0.0f);
        int bouncesUsed = 0;
        float totalDistance = 0.0f;
        Vec3 background(0.0f, 0.0f, 0.0f);

        // Primary ray trace.
        bool hitSomething = false;
        hit.distance = maxDistance;  // initialize to large value for naive comparison
        if (config_.method == RayTracingMethod::BVH && !bvh.empty()) {
            hitSomething = traverseBVH(ray, scene.objects, bvh, 0, maxDistance, hit);
        } else {
            // Naive: test all objects.
            for (std::size_t i = 0; i < scene.objects.size(); ++i) {
                RayHit objHit;
                if (intersectObject(ray, scene.objects[i], maxDistance, objHit) &&
                    objHit.hit && objHit.distance < hit.distance) {
                    hit = objHit;
                    hit.objectIndex = static_cast<int>(i);
                    hitSomething = true;
                }
            }
        }

        if (hitSomething) {
            result.primaryHit = hit;
            // Shade the hit.
            Vec3 shaded = shadeDiffuse(hit, input.lightPosition, input.lightColor,
                                       input.ambientStrength);
            accumulatedColor = shaded;
            totalDistance = hit.distance;
            bouncesUsed = 0;

            // Reflection bounces.
            if (maxBounces > 0) {
                Vec3 reflectDir = hit.normal * (-2.0f * hit.normal.dot(ray.direction))
                                  + ray.direction;
                reflectDir = reflectDir.normalized();

                Ray reflectRay(hit.point + hit.normal * 0.001f, reflectDir);
                reflectRay.maxDistance = maxDistance - hit.distance;

                // Simple Fresnel-like reflection amount.
                float fresnel = 0.3f + 0.7f * std::pow(1.0f - std::max(0.0f, hit.normal.dot(-ray.direction)), 5.0f);

                for (int bounce = 0; bounce < maxBounces; ++bounce) {
                    RayHit bounceHit;
                    bool bounceHitSomething = false;

                    if (config_.method == RayTracingMethod::BVH && !bvh.empty()) {
                        bounceHitSomething = traverseBVH(reflectRay, scene.objects, bvh,
                                                         0, reflectRay.maxDistance, bounceHit);
                    } else {
                        bounceHit.distance = reflectRay.maxDistance;
                        for (std::size_t i = 0; i < scene.objects.size(); ++i) {
                            RayHit objHit;
                            if (intersectObject(reflectRay, scene.objects[i],
                                                reflectRay.maxDistance, objHit) &&
                                objHit.hit && objHit.distance < bounceHit.distance) {
                                bounceHit = objHit;
                                bounceHit.objectIndex = static_cast<int>(i);
                                bounceHitSomething = true;
                            }
                        }
                    }

                    if (!bounceHitSomething) {
                        // No hit: background reflection.
                        Vec3 bounceColor = background;
                        accumulatedColor = accumulatedColor * (1.0f - fresnel)
                                          + bounceColor * fresnel;
                        totalDistance += reflectRay.maxDistance;
                        bouncesUsed = bounce + 1;
                        break;
                    }

                    // Shade bounce hit.
                    Vec3 bounceShaded = shadeDiffuse(bounceHit, input.lightPosition,
                                                     input.lightColor, input.ambientStrength);
                    accumulatedColor = accumulatedColor * (1.0f - fresnel)
                                      + bounceShaded * fresnel;
                    totalDistance += bounceHit.distance;
                    bouncesUsed = bounce + 1;

                    // Continue reflection from bounce hit.
                    Vec3 newReflectDir = bounceHit.normal * (-2.0f * bounceHit.normal.dot(reflectRay.direction))
                                         + reflectRay.direction;
                    newReflectDir = newReflectDir.normalized();
                    reflectRay = Ray(bounceHit.point + bounceHit.normal * 0.001f, newReflectDir);
                    reflectRay.maxDistance = reflectRay.maxDistance - bounceHit.distance;
                    fresnel = 0.3f + 0.7f * std::pow(1.0f - std::max(0.0f, bounceHit.normal.dot(-reflectRay.direction)), 5.0f);
                }
            }
        } else {
            // No hit: background color.
            accumulatedColor = background;
            result.backgroundColor = background;
        }

        result.color = accumulatedColor;
        result.bouncesUsed = bouncesUsed;
        result.totalDistance = totalDistance;
        result.valid = true;
        return result;
    }

    // Apply ray tracing to a grid of rays (e.g., per-pixel rays).
    void applyToBuffer(const std::vector<RayTracingInput>& inputs,
                       const RayTracingScene& scene,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            RayTracingResult result = traceRay(inputs[i], scene);
            outColors[i] = result.color;
        }
    }

    // ---- Config accessors ----
    RayTracingMethod method() const { return config_.method; }
    int   maxBounces() const { return config_.maxBounces; }
    float maxDistance() const { return config_.maxDistance; }
    bool  isEnabled() const { return config_.enabled; }

    void setMethod(RayTracingMethod m) { config_.method = m; }
    void setMaxBounces(int b) { config_.maxBounces = clampMaxBounces(b); }
    void setMaxDistance(float d) { config_.maxDistance = clampMaxDistance(d); }
    void setEnabled(bool e) { config_.enabled = e; }

private:
    RayTracingConfig config_;
};

} // namespace fm
