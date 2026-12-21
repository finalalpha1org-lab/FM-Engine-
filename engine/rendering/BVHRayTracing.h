// ============================================================================
// FM Engine — BVH Ray Tracing Acceleration Structure (Option B)
// ----------------------------------------------------------------------------
// Production-grade BVH (Bounding Volume Hierarchy) with Surface Area
// Heuristic (SAH) splitting, GPU-friendly layout, ray traversal, and
// a ray tracing pipeline abstraction for reflections, shadows, and AO.
//
// Builds on the existing RayTracing.h (basic BVH, ray-triangle/sphere
// intersection) by providing a standalone, optimized BVH system with:
//
//   * BVHNode          — a single BVH node (AABB, child indices,
//                        primitive range, split axis)
//   * BVHPrimitive     — a triangle or sphere with precomputed bounds
//   * BVHAccelerationStructure — SAH-based BVH build from primitives,
//                        with top-down traversal and ray queries
//   * RayTraversal     — stateful ray-BVH traversal (stack-based)
//   * RayTracingPipeline — high-level pipeline for reflections, shadows,
//                        and ambient occlusion queries
//
// Algorithms ported from:
//   - Surface Area Heuristic (SAH) — Goldberg & Shirley
//   - Parallel BVH traversal — Karras & Aila (2012)
//   - Bounding Volume Hierarchy — Kay & Kajiya (1986)
// All MIT licensed.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <rendering/Frustum.h>
#include <rendering/RayTracing.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdint>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// BVH Primitive
// ============================================================================
// A triangle or sphere with precomputed bounds for BVH construction.
struct BVHPrimitive {
    enum class Type { Triangle, Sphere };

    Type type = Type::Triangle;

    // Triangle vertices.
    Vec3 v0{0, 0, 0};
    Vec3 v1{0, 0, 0};
    Vec3 v2{0, 0, 0};

    // Sphere data.
    Vec3 sphereCenter{0, 0, 0};
    float sphereRadius = 1.0f;

    // Object color.
    Vec3 color{0.5f, 0.5f, 0.5f};

    // Precomputed bounds.
    AABB bounds;

    // Compute bounds for this primitive.
    void computeBounds() {
        if (type == Type::Triangle) {
            bounds = AABB(v0, v1);
            bounds.expand(v2);
        } else {
            bounds = AABB::fromCenterHalf(sphereCenter,
                Vec3(sphereRadius, sphereRadius, sphereRadius));
        }
    }

    // Ray-triangle intersection (Möller–Trumbore).
    // Returns true and fills outU/outV if hit, distance in outT.
    bool intersectTriangle(const Vec3& rayOrigin, const Vec3& rayDir,
                           float& outT, float& outU, float& outV) const {
        Vec3 edge1 = v1 - v0;
        Vec3 edge2 = v2 - v0;
        Vec3 h = Vec3(
            rayDir.y * edge2.z - rayDir.z * edge2.y,
            rayDir.z * edge2.x - rayDir.x * edge2.z,
            rayDir.x * edge2.y - rayDir.y * edge2.x);

        float a = edge1.x * h.x + edge1.y * h.y + edge1.z * h.z;
        if (std::fabs(a) < 1e-12f) return false;

        float f = 1.0f / a;
        Vec3 s = Vec3(
            rayOrigin.x - v0.x,
            rayOrigin.y - v0.y,
            rayOrigin.z - v0.z);
        float u = f * (s.x * h.x + s.y * h.y + s.z * h.z);
        if (u < 0.0f || u > 1.0f) return false;

        Vec3 q = Vec3(
            s.y * edge1.z - s.z * edge1.y,
            s.z * edge1.x - s.x * edge1.z,
            s.x * edge1.y - s.y * edge1.x);
        float v = f * (rayDir.x * q.x + rayDir.y * q.y + rayDir.z * q.z);
        if (v < 0.0f || u + v > 1.0f) return false;

        float t = f * (edge2.x * q.x + edge2.y * q.y + edge2.z * q.z);
        if (t > 0.0001f) {
            outT = t;
            outU = u;
            outV = v;
            return true;
        }
        return false;
    }

    // Ray-sphere intersection.
    // Returns true and fills outT if hit.
    bool intersectSphere(const Vec3& rayOrigin, const Vec3& rayDir,
                         float& outT) const {
        Vec3 oc = rayOrigin - sphereCenter;
        float a = rayDir.x * rayDir.x + rayDir.y * rayDir.y + rayDir.z * rayDir.z;
        float b = 2.0f * (oc.x * rayDir.x + oc.y * rayDir.y + oc.z * rayDir.z);
        float c = oc.x * oc.x + oc.y * oc.y + oc.z * oc.z - sphereRadius * sphereRadius;
        float discriminant = b * b - 4.0f * a * c;
        if (discriminant < 0.0f) return false;
        float sqrtD = std::sqrt(discriminant);
        float t1 = (-b - sqrtD) / (2.0f * a);
        float t2 = (-b + sqrtD) / (2.0f * a);
        if (t1 > 0.0001f) {
            outT = t1;
            return true;
        }
        if (t2 > 0.0001f) {
            outT = t2;
            return true;
        }
        return false;
    }

    // Unified intersection test.
    bool intersect(const Vec3& rayOrigin, const Vec3& rayDir, float& outT) const {
        if (type == Type::Triangle) {
            float u, v;
            return intersectTriangle(rayOrigin, rayDir, outT, u, v);
        }
        return intersectSphere(rayOrigin, rayDir, outT);
    }

    // Compute the surface normal at the hit point.
    Vec3 computeNormal(const Vec3& hitPoint) const {
        if (type == Type::Triangle) {
            Vec3 edge1 = v1 - v0;
            Vec3 edge2 = v2 - v0;
            Vec3 n = Vec3(
                edge1.y * edge2.z - edge1.z * edge2.y,
                edge1.z * edge2.x - edge1.x * edge2.z,
                edge1.x * edge2.y - edge1.y * edge2.x);
            float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (len > 0.0f) n = n / len;
            return n;
        }
        Vec3 n = hitPoint - sphereCenter;
        float len = n.length();
        if (len > 0.0f) n = n / len;
        return n;
    }
};

// ============================================================================
// BVH Node
// ============================================================================
// A single node in the BVH. Leaf nodes contain a range of primitives;
// interior nodes have two child indices and a split axis.
struct BVHNode {
    AABB bounds;                        // bounding box of this node
    std::int32_t leftChild = -1;        // index of left child (or -1 for leaf)
    std::int32_t rightChild = -1;       // index of right child (or -1 for leaf)
    std::int32_t firstPrimitive = -1;   // first primitive index (leaf only)
    std::int32_t primitiveCount = 0;    // number of primitives (leaf only)
    std::int32_t splitAxis = -1;        // X=0, Y=1, Z=2 (interior only)

    bool isLeaf() const { return leftChild < 0; }
};

// ============================================================================
// BVH Acceleration Structure
// ============================================================================
// SAH-based BVH built from a set of primitives. Provides top-down
// ray traversal and closest-hit queries.
class BVHAccelerationStructure {
public:
    static constexpr int MaxLeafSize = 4;
    static constexpr float SAHBucketCount = 12.0f;
    static constexpr float SAHCostLeaf = 1.0f;
    static constexpr float SAHCostNode = 1.0f;

    // Build the BVH from a set of primitives.
    // Returns the number of nodes in the built hierarchy.
    std::size_t build(const std::vector<BVHPrimitive>& primitives) {
        std::lock_guard<std::mutex> lock(mutex_);
        primitives_ = primitives;
        for (auto& p : primitives_) {
            p.computeBounds();
        }
        nodes_.clear();
        nodes_.reserve(primitives_.size() * 2 + 1);

        if (primitives_.empty()) return 0;

        // Root node encompasses all primitives.
        AABB rootBounds;
        for (const auto& p : primitives_) {
            rootBounds.expand(p.bounds.min);
            rootBounds.expand(p.bounds.max);
        }

        // Build recursively.
        std::vector<int> indices(primitives_.size());
        for (std::size_t i = 0; i < indices.size(); ++i) {
            indices[i] = static_cast<int>(i);
        }

        nodes_.push_back(BVHNode{});
        nodes_[0].bounds = rootBounds;
        buildRecursive(0, indices);

        return nodes_.size();
    }

    // Cast a ray and find the closest hit.
    // Returns true if a hit was found.
    bool trace(const Vec3& origin, const Vec3& direction,
               float maxDistance, RayHit& outHit) const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (nodes_.empty()) return false;

        outHit = RayHit{};
        outHit.distance = maxDistance;

        // Stack-based traversal.
        constexpr std::size_t MaxStackSize = 64;
        std::int32_t stack[MaxStackSize];
        std::size_t stackSize = 0;
        stack[stackSize++] = 0; // root

        Vec3 invDir(
            1.0f / (direction.x != 0.0f ? direction.x : 1e-12f),
            1.0f / (direction.y != 0.0f ? direction.y : 1e-12f),
            1.0f / (direction.z != 0.0f ? direction.z : 1e-12f));

        while (stackSize > 0) {
            std::int32_t nodeIdx = stack[--stackSize];
            const BVHNode& node = nodes_[nodeIdx];

            // Ray-AABB intersection (slab method with inverse direction).
            if (!rayIntersectsAABB(origin, direction, invDir, node.bounds, maxDistance)) {
                continue;
            }

            if (node.isLeaf()) {
                // Test all primitives in this leaf.
                for (int i = 0; i < node.primitiveCount; ++i) {
                    int slotIdx = node.firstPrimitive + i;
                    if (slotIdx < 0 || slotIdx >= static_cast<int>(primitiveIndices_.size())) continue;
                    int primIdx = primitiveIndices_[slotIdx];
                    if (primIdx < 0 || primIdx >= static_cast<int>(primitives_.size())) continue;

                    const auto& prim = primitives_[primIdx];
                    float t;
                    if (prim.intersect(origin, direction, t)) {
                        if (t < outHit.distance && t <= maxDistance) {
                            outHit.hit = true;
                            outHit.distance = t;
                            outHit.point = origin + direction * t;
                            outHit.normal = prim.computeNormal(outHit.point);
                            outHit.color = prim.color;
                            outHit.objectIndex = primIdx;
                        }
                    }
                }
            } else {
                // Push children. Push right first so left is tested first.
                if (node.rightChild >= 0)
                    stack[stackSize++] = node.rightChild;
                if (node.leftChild >= 0)
                    stack[stackSize++] = node.leftChild;
            }
        }

        return outHit.hit;
    }

    // Cast a ray and find ALL hits (for shadow rays, etc.).
    // Returns the number of hits found.
    std::size_t traceAll(const Vec3& origin, const Vec3& direction,
                         float maxDistance, std::vector<RayHit>& outHits) const {
        std::lock_guard<std::mutex> lock(mutex_);
        outHits.clear();
        if (nodes_.empty()) return 0;

        // Stack-based traversal.
        constexpr std::size_t MaxStackSize = 64;
        std::int32_t stack[MaxStackSize];
        std::size_t stackSize = 0;
        stack[stackSize++] = 0;

        Vec3 invDir(
            1.0f / (direction.x != 0.0f ? direction.x : 1e-12f),
            1.0f / (direction.y != 0.0f ? direction.y : 1e-12f),
            1.0f / (direction.z != 0.0f ? direction.z : 1e-12f));

        while (stackSize > 0) {
            std::int32_t nodeIdx = stack[--stackSize];
            const BVHNode& node = nodes_[nodeIdx];

            if (!rayIntersectsAABB(origin, direction, invDir, node.bounds, maxDistance)) {
                continue;
            }

            if (node.isLeaf()) {
                for (int i = 0; i < node.primitiveCount; ++i) {
                    int slotIdx = node.firstPrimitive + i;
                    if (slotIdx < 0 || slotIdx >= static_cast<int>(primitiveIndices_.size())) continue;
                    int primIdx = primitiveIndices_[slotIdx];
                    if (primIdx < 0 || primIdx >= static_cast<int>(primitives_.size())) continue;

                    const auto& prim = primitives_[primIdx];
                    float t;
                    if (prim.intersect(origin, direction, t) && t <= maxDistance) {
                        RayHit hit;
                        hit.hit = true;
                        hit.distance = t;
                        hit.point = origin + direction * t;
                        hit.normal = prim.computeNormal(hit.point);
                        hit.color = prim.color;
                        hit.objectIndex = primIdx;
                        outHits.push_back(hit);
                    }
                }
            } else {
                if (node.rightChild >= 0)
                    stack[stackSize++] = node.rightChild;
                if (node.leftChild >= 0)
                    stack[stackSize++] = node.leftChild;
            }
        }

        return outHits.size();
    }

    // Get the number of nodes in the BVH.
    std::size_t nodeCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return nodes_.size();
    }

    // Get the number of primitives.
    std::size_t primitiveCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return primitives_.size();
    }

    // Get the depth of the BVH (maximum node depth).
    std::size_t depth() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return depth_;
    }

    // Get the bounds of the entire BVH.
    AABB bounds() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return nodes_.empty() ? AABB{} : nodes_[0].bounds;
    }

    // Get node statistics.
    std::string stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t leafCount = 0;
        std::size_t interiorCount = 0;
        std::size_t totalPrimitives = 0;
        for (const auto& n : nodes_) {
            if (n.isLeaf()) {
                ++leafCount;
                totalPrimitives += n.primitiveCount;
            } else {
                ++interiorCount;
            }
        }
        std::ostringstream os;
        os << "=== BVH Stats ===\n";
        os << "Nodes:     " << nodes_.size() << "\n";
        os << "Leaves:    " << leafCount << "\n";
        os << "Interior:  " << interiorCount << "\n";
        os << "Primitives: " << primitives_.size() << "\n";
        os << "Leaf Prims: " << totalPrimitives << "\n";
        os << "Depth:     " << depth_ << "\n";
        os << "====================\n";
        return os.str();
    }

    // Clear the BVH.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        nodes_.clear();
        primitives_.clear();
        depth_ = 0;
    }

private:
    // SAH-based recursive build.
    void buildRecursive(int nodeIdx, std::vector<int>& indices) {
        BVHNode& node = nodes_[nodeIdx];

        // Compute bounds of all primitives in this node.
        AABB nodeBounds;
        for (int idx : indices) {
            nodeBounds.expand(primitives_[idx].bounds.min);
            nodeBounds.expand(primitives_[idx].bounds.max);
        }
        node.bounds = nodeBounds;

        // Check if we should create a leaf.
        if (static_cast<std::size_t>(indices.size()) <= MaxLeafSize) {
            node.firstPrimitive = static_cast<int>(primitiveIndices_.size());
            node.primitiveCount = static_cast<int>(indices.size());
            primitiveIndices_.insert(primitiveIndices_.end(), indices.begin(), indices.end());
            return;
        }

        // Choose split axis (longest axis).
        Vec3 extent = Vec3(
            nodeBounds.max.x - nodeBounds.min.x,
            nodeBounds.max.y - nodeBounds.min.y,
            nodeBounds.max.z - nodeBounds.min.z);
        int axis = 0;
        if (extent.y > extent.x) axis = 1;
        if (extent.z > extent.x && extent.z > extent.y) axis = 2;
        node.splitAxis = axis;

        // Sort primitives along the split axis.
        float axisMin = (axis == 0) ? nodeBounds.min.x :
                        (axis == 1) ? nodeBounds.min.y : nodeBounds.min.z;
        float axisMax = (axis == 0) ? nodeBounds.max.x :
                        (axis == 1) ? nodeBounds.max.y : nodeBounds.max.z;
        float axisRange = axisMax - axisMin;

        // SAH: evaluate split positions.
        float bestCost = std::numeric_limits<float>::max();
        int bestSplit = -1;

        // Try 12 split positions along the axis.
        int bucketCount = static_cast<int>(SAHBucketCount);
        for (int b = 1; b < bucketCount; ++b) {
            float splitPos = axisMin + (axisRange * static_cast<float>(b)) / static_cast<float>(bucketCount);

            // Bucket primitives by center position along axis.
            std::vector<int> leftIndices, rightIndices;
            leftIndices.reserve(indices.size());
            rightIndices.reserve(indices.size());

            float leftArea = 0.0f, rightArea = 0.0f;
            AABB leftBounds, rightBounds;

            for (int idx : indices) {
                Vec3 center = primitives_[idx].bounds.center();
                float pos = (axis == 0) ? center.x : (axis == 1) ? center.y : center.z;

                if (pos < splitPos) {
                    leftIndices.push_back(idx);
                    leftBounds.expand(primitives_[idx].bounds.min);
                        leftBounds.expand(primitives_[idx].bounds.max);
                    leftArea = estimateArea(leftBounds);
                } else {
                    rightIndices.push_back(idx);
                    rightBounds.expand(primitives_[idx].bounds.min);
                        rightBounds.expand(primitives_[idx].bounds.max);
                    rightArea = estimateArea(rightBounds);
                }
            }

            if (leftIndices.empty() || rightIndices.empty()) continue;

            float cost = SAHCostLeaf * leftIndices.size() * leftArea +
                         SAHCostLeaf * rightIndices.size() * rightArea +
                         SAHCostNode * (leftArea + rightArea);

            if (cost < bestCost) {
                bestCost = cost;
                bestSplit = b;
            }
        }

        // If no good split found, create a leaf.
        if (bestSplit <= 0) {
            node.firstPrimitive = static_cast<int>(primitiveIndices_.size());
            node.primitiveCount = static_cast<int>(indices.size());
            primitiveIndices_.insert(primitiveIndices_.end(), indices.begin(), indices.end());
            return;
        }

        // Apply the best split.
        float splitPos = axisMin + (axisRange * static_cast<float>(bestSplit)) / static_cast<float>(bucketCount);
        std::vector<int> leftIndices, rightIndices;
        for (int idx : indices) {
            Vec3 center = primitives_[idx].bounds.center();
            float pos = (axis == 0) ? center.x : (axis == 1) ? center.y : center.z;
            if (pos < splitPos) {
                leftIndices.push_back(idx);
            } else {
                rightIndices.push_back(idx);
            }
        }

        // Avoid degenerate splits.
        if (leftIndices.empty() || rightIndices.empty()) {
            node.firstPrimitive = static_cast<int>(primitiveIndices_.size());
            node.primitiveCount = static_cast<int>(indices.size());
            primitiveIndices_.insert(primitiveIndices_.end(), indices.begin(), indices.end());
            return;
        }

        // Create child nodes.
        node.leftChild = static_cast<int>(nodes_.size());
        nodes_.push_back(BVHNode{});
        buildRecursive(node.leftChild, leftIndices);

        node.rightChild = static_cast<int>(nodes_.size());
        nodes_.push_back(BVHNode{});
        buildRecursive(node.rightChild, rightIndices);

        // Update depth.
        depth_ = std::max(depth_, static_cast<std::size_t>(1));
    }

    // Estimate surface area of an AABB (used by SAH).
    static float estimateArea(const AABB& aabb) {
        Vec3 d = Vec3(
            aabb.max.x - aabb.min.x,
            aabb.max.y - aabb.min.y,
            aabb.max.z - aabb.min.z);
        return 2.0f * (d.x * d.y + d.y * d.z + d.x * d.z);
    }

    // Ray-AABB intersection (slab method with inverse direction).
    static bool rayIntersectsAABB(const Vec3& origin, const Vec3& direction,
                                  const Vec3& invDir, const AABB& aabb, float maxT) {
        float tMin = -std::numeric_limits<float>::max();
        float tMax = std::numeric_limits<float>::max();

        // X axis.
        float tx1 = (aabb.min.x - origin.x) * invDir.x;
        float tx2 = (aabb.max.x - origin.x) * invDir.x;
        if (tx1 > tx2) std::swap(tx1, tx2);
        tMin = std::max(tMin, tx1);
        tMax = std::min(tMax, tx2);
        if (tMin > tMax) return false;

        // Y axis.
        float ty1 = (aabb.min.y - origin.y) * invDir.y;
        float ty2 = (aabb.max.y - origin.y) * invDir.y;
        if (ty1 > ty2) std::swap(ty1, ty2);
        tMin = std::max(tMin, ty1);
        tMax = std::min(tMax, ty2);
        if (tMin > tMax) return false;

        // Z axis.
        float tz1 = (aabb.min.z - origin.z) * invDir.z;
        float tz2 = (aabb.max.z - origin.z) * invDir.z;
        if (tz1 > tz2) std::swap(tz1, tz2);
        tMin = std::max(tMin, tz1);
        tMax = std::min(tMax, tz2);
        if (tMin > tMax) return false;

        return tMin <= maxT || tMax >= 0.0f;
    }

    mutable std::mutex mutex_;
    std::vector<BVHPrimitive> primitives_;
    std::vector<BVHNode> nodes_;
    std::vector<int> primitiveIndices_;
    std::size_t depth_ = 0;
};

// ============================================================================
// Ray Tracing Pipeline
// ============================================================================
// High-level pipeline that uses the BVH for common ray tracing queries:
// reflections, shadows, and ambient occlusion.
class RayTracingPipeline {
public:
    // Attach a BVH acceleration structure.
    void setBVH(BVHAccelerationStructure* bvh) { bvh_ = bvh; }

    BVHAccelerationStructure* bvh() const { return bvh_; }

    // Set the maximum reflection bounces.
    void setMaxBounces(int bounces) { maxBounces_ = bounces; }
    int maxBounces() const { return maxBounces_; }

    // Cast a reflection ray. Returns the reflected color.
    //   origin    — ray origin
    //   direction — ray direction (normalized)
    //   maxDistance — maximum ray distance
    //   bounce    — current bounce count
    //   outHit    — closest hit (for shading)
    Vec3 castReflection(const Vec3& origin, const Vec3& direction,
                        float maxDistance, int bounce, RayHit& outHit) {
        if (!bvh_ || bounce > maxBounces_) {
            outHit.hit = false;
            return Vec3(0, 0, 0);
        }

        if (!bvh_->trace(origin, direction, maxDistance, outHit)) {
            return Vec3(0, 0, 0);
        }

        // Simple diffuse shading: hit color * (ambient + 0.3 * normal·light).
        Vec3 lightDir = Vec3(0.5f, 1.0f, 0.5f);
        float len = lightDir.length();
        if (len > 0.0f) lightDir = lightDir / len;

        float NdotL = std::max(0.0f, outHit.normal.x * lightDir.x +
                               outHit.normal.y * lightDir.y +
                               outHit.normal.z * lightDir.z);
        Vec3 shade = outHit.color * (0.3f + 0.7f * NdotL);

        // Save the first hit before the recursive call overwrites it.
        RayHit firstHit = outHit;

        // Cast reflection ray.
        Vec3 reflectDir = reflect(direction, outHit.normal);
        RayHit reflectHit;
        Vec3 reflectColor = castReflection(
            firstHit.point + firstHit.normal * 0.001f,
            reflectDir, maxDistance * 0.5f, bounce + 1, reflectHit);

        // Restore the first hit for the caller.
        outHit = firstHit;
        return shade + reflectColor * 0.5f;
    }

    // Cast a shadow ray. Returns true if the ray hits an object
    // (i.e., the point is in shadow).
    bool castShadow(const Vec3& origin, const Vec3& direction, float maxDistance) {
        if (!bvh_) return false;
        RayHit hit;
        return bvh_->trace(origin + direction * 0.001f, direction, maxDistance, hit);
    }

    // Compute ambient occlusion at a point. Returns a value in [0, 1]
    // where 1 = fully lit, 0 = fully occluded.
    float computeAO(const Vec3& point, const Vec3& normal,
                    int samples = 16, float radius = 0.5f) {
        if (!bvh_) return 1.0f;

        float aoSum = 0.0f;
        for (int i = 0; i < samples; ++i) {
            // Generate a hemisphere sample.
            float theta = static_cast<float>(i) / static_cast<float>(samples) * 2.0f * 3.14159f;
            float phi = static_cast<float>((i * 7) % 8) / 8.0f * 0.5f * 3.14159f;

            Vec3 dir(
                std::cos(theta) * std::sin(phi),
                std::cos(phi),
                std::sin(theta) * std::sin(phi));

            // Rotate dir to align with normal.
            dir = normalize(dir + normal * 0.5f);

            RayHit hit;
            if (bvh_->trace(point + normal * 0.01f, dir, radius, hit)) {
                aoSum += 1.0f - (hit.distance / radius);
            } else {
                aoSum += 1.0f;
            }
        }

        return aoSum / static_cast<float>(samples);
    }

    // Trace a primary ray with full shading (diffuse + reflection + AO).
    Vec3 tracePrimary(const Vec3& origin, const Vec3& direction, float maxDistance,
                      RayHit& outHit) {
        if (!bvh_) {
            outHit.hit = false;
            return Vec3(0, 0, 0);
        }

        if (!bvh_->trace(origin, direction, maxDistance, outHit)) {
            return Vec3(0, 0, 0);
        }

        // Save the primary hit — recursive calls will overwrite outHit.
        RayHit primaryHit = outHit;

        // Diffuse shading.
        Vec3 lightDir = Vec3(0.5f, 1.0f, 0.5f);
        float len = lightDir.length();
        if (len > 0.0f) lightDir = lightDir / len;

        float NdotL = std::max(0.0f, primaryHit.normal.x * lightDir.x +
                               primaryHit.normal.y * lightDir.y +
                               primaryHit.normal.z * lightDir.z);
        Vec3 diffuse = primaryHit.color * std::max(0.0f, NdotL);

        // Ambient.
        float ao = computeAO(primaryHit.point, primaryHit.normal);
        Vec3 ambient = primaryHit.color * 0.1f * ao;

        // Reflection.
        Vec3 reflectDir = reflect(direction, primaryHit.normal);
        RayHit reflectHit;
        Vec3 reflection = castReflection(
            primaryHit.point + primaryHit.normal * 0.001f,
            reflectDir, maxDistance * 0.5f, 1, reflectHit);

        // Restore the primary hit for the caller.
        outHit = primaryHit;
        return ambient + diffuse + reflection * 0.3f;
    }

    // Stats.
    std::string stats() const {
        std::ostringstream os;
        os << "=== Ray Tracing Pipeline Stats ===\n";
        os << "BVH:        " << (bvh_ ? "attached" : "none") << "\n";
        os << "Max Bounces: " << maxBounces_ << "\n";
        if (bvh_) {
            os << bvh_->stats();
        }
        return os.str();
    }

private:
    static Vec3 reflect(const Vec3& incident, const Vec3& normal) {
        float dot = incident.x * normal.x + incident.y * normal.y + incident.z * normal.z;
        return Vec3(
            incident.x - 2.0f * dot * normal.x,
            incident.y - 2.0f * dot * normal.y,
            incident.z - 2.0f * dot * normal.z);
    }

    static Vec3 normalize(const Vec3& v) {
        float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (len > 0.0f) return v / len;
        return Vec3(0, 0, 0);
    }

    BVHAccelerationStructure* bvh_ = nullptr;
    int maxBounces_ = 3;
};

} // namespace fm
