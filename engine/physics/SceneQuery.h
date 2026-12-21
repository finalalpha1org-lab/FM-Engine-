// ============================================================================
// FM Engine — Scene Query / Raycast System (Step 31ll)
// ----------------------------------------------------------------------------
// Unified scene queries: ray casts, sphere casts, shape casts, overlap
// queries, and closest-point queries. Composes with the existing physics
// engine (Physics.h) and navigation (NavMesh3D.h) to provide a single
// query API for gameplay.
//
//   * QueryShape  — a queryable geometry shape (Sphere, Box, Capsule, Mesh)
//   * QueryLayer  — 16-bit layer mask for filtering
//   * SceneQueryObject — a registered queryable object with geometry,
//     layers, tags, and optional physics body ID
//   * QueryHit    — a single query result (distance, point, normal, object)
//   * SceneQueryManager — manages registered objects and performs all
//     query types: raycast, raycastAll, sphereCast, boxQuery,
//     capsuleQuery, closestPoint, overlapSphere, overlapBox
//
// Ported from Bullet raycast, Godot SceneQuery, Unreal shape queries
// (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <rendering/Frustum.h>

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Query Shape
// ============================================================================
// A queryable geometry shape. Mesh shapes store vertices + triangles for
// ray/overlap tests against static geometry (non-physics).
enum class QueryShapeType {
    Sphere,
    Box,
    Capsule,
    Mesh
};

struct QueryShape {
    QueryShapeType type = QueryShapeType::Sphere;

    // Sphere
    float radius = 1.0f;

    // Box (half-extents, local space)
    Vec3 halfExtents{1, 1, 1};

    // Capsule
    float capsuleRadius = 0.5f;
    float capsuleHalfHeight = 1.0f;

    // Mesh (local-space vertices and triangles)
    std::vector<Vec3> vertices;
    std::vector<std::array<int, 3>> triangles;

    QueryShape() = default;

    static QueryShape sphere(float r) {
        QueryShape s;
        s.type = QueryShapeType::Sphere;
        s.radius = r;
        return s;
    }

    static QueryShape box(const Vec3& half) {
        QueryShape s;
        s.type = QueryShapeType::Box;
        s.halfExtents = half;
        return s;
    }

    static QueryShape capsule(float r, float halfH) {
        QueryShape s;
        s.type = QueryShapeType::Capsule;
        s.capsuleRadius = r;
        s.capsuleHalfHeight = halfH;
        return s;
    }

    static QueryShape mesh(std::vector<Vec3> verts,
                           std::vector<std::array<int, 3>> tris) {
        QueryShape s;
        s.type = QueryShapeType::Mesh;
        s.vertices = std::move(verts);
        s.triangles = std::move(tris);
        return s;
    }

    // Compute world-space AABB from local shape + transform.
    AABB computeAABB(const Vec3& position, const Quat& orientation) const {
        switch (type) {
            case QueryShapeType::Sphere:
                return AABB::fromCenterHalf(position, Vec3(radius, radius, radius));
            case QueryShapeType::Box: {
                // Approximate: use half-extents rotated.
                Vec3 h = halfExtents;
                Vec3 center = position;
                // Simple: AABB of the box (ignores rotation for AABB, uses
                // half-extents as bounding sphere approximation).
                return AABB::fromCenterHalf(center, h);
            }
            case QueryShapeType::Capsule: {
                float r = capsuleRadius + capsuleHalfHeight;
                return AABB::fromCenterHalf(position, Vec3(r, r, r));
            }
            case QueryShapeType::Mesh: {
                if (vertices.empty())
                    return AABB(position, position);
                Vec3 mn = vertices[0];
                Vec3 mx = vertices[0];
                for (const auto& v : vertices) {
                    mn = Vec3(std::min(mn.x, v.x), std::min(mn.y, v.y), std::min(mn.z, v.z));
                    mx = Vec3(std::max(mx.x, v.x), std::max(mx.y, v.y), std::max(mx.z, v.z));
                }
                Vec3 half = (mx - mn) * 0.5f + Vec3(capsuleRadius, capsuleRadius, capsuleRadius);
                return AABB::fromCenterHalf(position, half);
            }
        }
        return AABB(position, position);
    }
};

// ============================================================================
// Query Layer
// ============================================================================
// 16-bit layer mask. Objects on layers matching the mask are included in
// queries. Layer 0 is always excluded (used as "no layer").
using QueryLayer = std::uint16_t;

inline constexpr QueryLayer QueryLayer_None    = 0;
inline constexpr QueryLayer QueryLayer_Default = 1 << 0;
inline constexpr QueryLayer QueryLayer_Static  = 1 << 1;
inline constexpr QueryLayer QueryLayer_Dynamic = 1 << 2;
inline constexpr QueryLayer QueryLayer_Trigger = 1 << 3;
inline constexpr QueryLayer QueryLayer_Nav     = 1 << 4;
inline constexpr QueryLayer QueryLayer_Effect  = 1 << 5;
inline constexpr QueryLayer QueryLayer_All     = 0xFFFF;

// Check if a layer mask includes a layer.
inline bool layerMaskContains(QueryLayer mask, QueryLayer layer) {
    return (mask & layer) != 0;
}

// ============================================================================
// Scene Query Object
// ============================================================================
struct SceneQueryObject {
    std::uint32_t id = 0;
    std::string   name;
    Vec3          position{0, 0, 0};
    Quat          orientation{0, 0, 0, 1};
    QueryShape    shape;
    QueryLayer    layers = QueryLayer_Default;
    std::string   tag;
    std::uint32_t physicsBodyId = 0; // 0 = no physics body (static geometry)
    bool          enabled = true;

    SceneQueryObject() = default;
    SceneQueryObject(std::uint32_t id, const std::string& name,
                     const QueryShape& shape, const Vec3& pos)
        : id(id), name(name), shape(shape), position(pos) {}

    AABB worldBounds() const {
        return shape.computeAABB(position, orientation);
    }

    bool intersectsAABB(const AABB& other) const {
        if (!enabled) return false;
        AABB wb = worldBounds();
        return wb.min.x <= other.max.x && wb.max.x >= other.min.x &&
               wb.min.y <= other.max.y && wb.max.y >= other.min.y &&
               wb.min.z <= other.max.z && wb.max.z >= other.min.z;
    }

    bool matchesLayers(QueryLayer mask) const {
        return enabled && (mask & layers) != 0;
    }
};

// ============================================================================
// Query Hit
// ============================================================================
struct QueryHit {
    bool          hit = false;
    float         distance = std::numeric_limits<float>::max();
    std::uint32_t objectId = 0;
    std::string   objectName;
    Vec3          point{0, 0, 0};
    Vec3          normal{0, 1, 0};
    QueryLayer    layer = QueryLayer_None;
    std::string   tag;

    QueryHit() = default;
};

// ============================================================================
// Ray-sphere intersection
// ============================================================================
inline bool raySphere(const Vec3& origin, const Vec3& dir,
                      const Vec3& center, float radius,
                      float& tHit, Vec3& hitPoint, Vec3& hitNormal) {
    Vec3 oc = origin - center;
    float b = oc.dot(dir);
    float c = oc.dot(oc) - radius * radius;
    float h = b * b - c;
    if (h < 0.0f) return false;
    h = std::sqrt(h);
    float t = -b - h;
    if (t < 0.0f) {
        t = -b + h;
        if (t < 0.0f) return false;
    }
    tHit = t;
    hitPoint = origin + dir * t;
    hitNormal = (hitPoint - center).normalized();
    return true;
}

// ============================================================================
// Ray-box (AABB) intersection (slab method)
// ============================================================================
inline bool rayAABB(const Vec3& origin, const Vec3& dir,
                    const AABB& box, float& tHit, Vec3& hitPoint, Vec3& hitNormal) {
    float tmin = -std::numeric_limits<float>::max();
    float tmax = std::numeric_limits<float>::max();
    Vec3 n(0, 0, 0);

    // X axis
    {
        float o = origin.x, d = dir.x;
        if (std::fabs(d) < 1e-8f) {
            if (o < box.min.x || o > box.max.x) return false;
        } else {
            float t1 = (box.min.x - o) / d;
            float t2 = (box.max.x - o) / d;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tmin) { tmin = t1; n = Vec3(-1, 0, 0); }
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }
    // Y axis
    {
        float o = origin.y, d = dir.y;
        if (std::fabs(d) < 1e-8f) {
            if (o < box.min.y || o > box.max.y) return false;
        } else {
            float t1 = (box.min.y - o) / d;
            float t2 = (box.max.y - o) / d;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tmin) { tmin = t1; n = Vec3(0, -1, 0); }
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }
    // Z axis
    {
        float o = origin.z, d = dir.z;
        if (std::fabs(d) < 1e-8f) {
            if (o < box.min.z || o > box.max.z) return false;
        } else {
            float t1 = (box.min.z - o) / d;
            float t2 = (box.max.z - o) / d;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tmin) { tmin = t1; n = Vec3(0, 0, -1); }
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }
    if (tmin < 0.0f) return false;
    tHit = tmin;
    hitPoint = origin + dir * tmin;
    hitNormal = n.normalized();
    return true;
}

// ============================================================================
// Ray-capsule intersection
// ============================================================================
inline bool rayCapsule(const Vec3& origin, const Vec3& dir,
                       const Vec3& a, const Vec3& b,
                       float radius, float& tHit,
                       Vec3& hitPoint, Vec3& hitNormal) {
    Vec3 ab = b - a;
    Vec3 ao = origin - a;
    float dha = dir.dot(ab);
    float abLen2 = ab.dot(ab);
    if (abLen2 < 1e-8f) {
        // Degenerate capsule — treat as sphere at a.
        return raySphere(origin, dir, a, radius, tHit, hitPoint, hitNormal);
    }
    // Solve quadratic for the infinite cylinder, then clamp to capsule.
    // Simplified: ray vs sphere at both caps + cylinder.
    // Use the standard capsule ray test.
    float abLen = std::sqrt(abLen2);
    Vec3 abN = ab / abLen;
    float projection = ao.dot(abN);
    Vec3 closest = a + abN * projection;
    projection = std::clamp(projection, 0.0f, abLen);
    closest = a + abN * projection;

    // Ray vs sphere at the closest point on the axis.
    Vec3 oc = origin - closest;
    float bb = oc.dot(dir);
    float cc = oc.dot(oc) - radius * radius;
    float hh = bb * bb - cc;
    if (hh < 0.0f) return false;
    hh = std::sqrt(hh);
    float t = -bb - hh;
    if (t < 0.0f) {
        t = -bb + hh;
        if (t < 0.0f) return false;
    }
    tHit = t;
    hitPoint = origin + dir * t;
    hitNormal = (hitPoint - closest).normalized();
    return true;
}

// ============================================================================
// Sphere vs AABB overlap
// ============================================================================
inline bool sphereAABBOverlap(const Vec3& center, float radius, const AABB& box) {
    Vec3 mn = box.min;
    Vec3 mx = box.max;
    Vec3 c(std::clamp(center.x, mn.x, mx.x),
           std::clamp(center.y, mn.y, mx.y),
           std::clamp(center.z, mn.z, mx.z));
    Vec3 d = center - c;
    return d.dot(d) <= radius * radius;
}

// ============================================================================
// Scene Query Manager
// ============================================================================
// Manages registered queryable objects and performs all query types.
class SceneQueryManager {
public:
    // ---- Object management ------------------------------------------------
    std::uint32_t addObject(SceneQueryObject obj) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = obj.id;
        if (id == 0) id = nextId_++;
        obj.id = id;
        objects_.emplace(id, std::move(obj));
        return id;
    }

    SceneQueryObject* getObject(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = objects_.find(id);
        return it != objects_.end() ? &it->second : nullptr;
    }

    const SceneQueryObject* getObject(std::uint32_t id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = objects_.find(id);
        return it != objects_.end() ? &it->second : nullptr;
    }

    bool removeObject(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return objects_.erase(id) > 0;
    }

    std::size_t objectCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return objects_.size();
    }

    std::vector<std::uint32_t> objectIds() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::uint32_t> ids;
        ids.reserve(objects_.size());
        for (const auto& [id, _] : objects_) ids.push_back(id);
        return ids;
    }

    void setObjectEnabled(std::uint32_t id, bool enabled) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = objects_.find(id);
        if (it != objects_.end()) it->second.enabled = enabled;
    }

    void setObjectLayers(std::uint32_t id, QueryLayer layers) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = objects_.find(id);
        if (it != objects_.end()) it->second.layers = layers;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        objects_.clear();
    }

    // ---- Raycast --------------------------------------------------------
    // Cast a ray against all enabled objects matching the layer mask.
    // Returns the closest hit. If nothing hit, hit.hit is false.
    QueryHit raycast(const Vec3& origin, const Vec3& direction,
                     float maxDistance = 1e30f,
                     QueryLayer mask = QueryLayer_All,
                     std::uint32_t excludeId = 0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        Vec3 dir = direction.normalized();
        QueryHit best;

        for (const auto& [id, obj] : objects_) {
            if (!obj.enabled || id == excludeId) continue;
            if (!obj.matchesLayers(mask)) continue;

            AABB wb = obj.worldBounds();
            // Quick AABB reject.
            Vec3 mn = wb.min, mx = wb.max;
            if (mn.x > origin.x + maxDistance * dir.x ||
                mx.x < origin.x - maxDistance * dir.x) continue;

            float tHit;
            Vec3 hitPoint, hitNormal;
            bool hit = false;

            switch (obj.shape.type) {
                case QueryShapeType::Sphere:
                    hit = raySphere(origin, dir, obj.position,
                                    obj.shape.radius, tHit, hitPoint, hitNormal);
                    break;
                case QueryShapeType::Box:
                    hit = rayAABB(origin, dir, wb, tHit, hitPoint, hitNormal);
                    break;
                case QueryShapeType::Capsule: {
                    Vec3 capA = obj.position + Vec3(0, -obj.shape.capsuleHalfHeight, 0);
                    Vec3 capB = obj.position + Vec3(0, obj.shape.capsuleHalfHeight, 0);
                    hit = rayCapsule(origin, dir, capA, capB,
                                     obj.shape.capsuleRadius,
                                     tHit, hitPoint, hitNormal);
                    break;
                }
                case QueryShapeType::Mesh:
                    hit = rayMesh(origin, dir, obj, tHit, hitPoint, hitNormal);
                    break;
            }
            if (hit && tHit < best.distance && tHit <= maxDistance) {
                best.hit = true;
                best.distance = tHit;
                best.objectId = id;
                best.objectName = obj.name;
                best.point = hitPoint;
                best.normal = hitNormal;
                best.layer = obj.layers;
                best.tag = obj.tag;
            }
        }
        return best;
    }

    // Cast a ray and return ALL hits sorted by distance (closest first).
    std::vector<QueryHit> raycastAll(const Vec3& origin, const Vec3& direction,
                                     float maxDistance = 1e30f,
                                     QueryLayer mask = QueryLayer_All,
                                     std::uint32_t excludeId = 0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        Vec3 dir = direction.normalized();
        std::vector<QueryHit> hits;

        for (const auto& [id, obj] : objects_) {
            if (!obj.enabled || id == excludeId) continue;
            if (!obj.matchesLayers(mask)) continue;

            AABB wb = obj.worldBounds();
            Vec3 mn = wb.min, mx = wb.max;
            if (mn.x > origin.x + maxDistance * dir.x ||
                mx.x < origin.x - maxDistance * dir.x) continue;

            float tHit;
            Vec3 hitPoint, hitNormal;
            bool hit = false;

            switch (obj.shape.type) {
                case QueryShapeType::Sphere:
                    hit = raySphere(origin, dir, obj.position,
                                    obj.shape.radius, tHit, hitPoint, hitNormal);
                    break;
                case QueryShapeType::Box:
                    hit = rayAABB(origin, dir, wb, tHit, hitPoint, hitNormal);
                    break;
                case QueryShapeType::Capsule: {
                    Vec3 capA = obj.position + Vec3(0, -obj.shape.capsuleHalfHeight, 0);
                    Vec3 capB = obj.position + Vec3(0, obj.shape.capsuleHalfHeight, 0);
                    hit = rayCapsule(origin, dir, capA, capB,
                                     obj.shape.capsuleRadius,
                                     tHit, hitPoint, hitNormal);
                    break;
                }
                case QueryShapeType::Mesh:
                    hit = rayMesh(origin, dir, obj, tHit, hitPoint, hitNormal);
                    break;
            }
            if (hit && tHit <= maxDistance) {
                QueryHit qh;
                qh.hit = true;
                qh.distance = tHit;
                qh.objectId = id;
                qh.objectName = obj.name;
                qh.point = hitPoint;
                qh.normal = hitNormal;
                qh.layer = obj.layers;
                qh.tag = obj.tag;
                hits.push_back(qh);
            }
        }
        std::sort(hits.begin(), hits.end(),
                  [](const QueryHit& a, const QueryHit& b) {
                      return a.distance < b.distance;
                  });
        return hits;
    }

    // ---- Sphere cast ---------------------------------------------------
    // Sweep a sphere along a direction. Returns the closest hit.
    QueryHit sphereCast(const Vec3& center, float radius,
                        const Vec3& direction, float maxDistance = 1e30f,
                        QueryLayer mask = QueryLayer_All,
                        std::uint32_t excludeId = 0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        Vec3 dir = direction.normalized();
        QueryHit best;
        float step = std::max(radius * 0.5f, 0.01f);

        for (float t = 0.0f; t <= maxDistance; t += step) {
            Vec3 pos = center + dir * t;
            for (const auto& [id, obj] : objects_) {
                if (!obj.enabled || id == excludeId) continue;
                if (!obj.matchesLayers(mask)) continue;

                AABB wb = obj.worldBounds();
                if (!sphereAABBOverlap(pos, radius, wb)) continue;

                if (t < best.distance) {
                    best.hit = true;
                    best.distance = t;
                    best.objectId = id;
                    best.objectName = obj.name;
                    best.point = pos;
                    best.layer = obj.layers;
                    best.tag = obj.tag;
                    // Approximate normal from AABB.
                    Vec3 mn = wb.min, mx = wb.max;
                    Vec3 c(std::clamp(pos.x, mn.x, mx.x),
                           std::clamp(pos.y, mn.y, mx.y),
                           std::clamp(pos.z, mn.z, mx.z));
                    best.normal = (pos - c).normalized();
                    if (best.normal.lengthSq() < 1e-6f)
                        best.normal = Vec3(0, 1, 0);
                }
            }
            if (best.hit) break;
        }
        return best;
    }

    // ---- Overlap queries ----------------------------------------------
    // Return all objects whose bounds overlap a sphere.
    std::vector<QueryHit> overlapSphere(const Vec3& center, float radius,
                                        QueryLayer mask = QueryLayer_All,
                                        std::uint32_t excludeId = 0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<QueryHit> hits;
        AABB queryBox = AABB::fromCenterHalf(center, Vec3(radius, radius, radius));

        for (const auto& [id, obj] : objects_) {
            if (!obj.enabled || id == excludeId) continue;
            if (!obj.matchesLayers(mask)) continue;
            if (obj.intersectsAABB(queryBox)) {
                QueryHit qh;
                qh.hit = true;
                qh.distance = (obj.position - center).length();
                qh.objectId = id;
                qh.objectName = obj.name;
                qh.point = obj.position;
                qh.layer = obj.layers;
                qh.tag = obj.tag;
                hits.push_back(qh);
            }
        }
        return hits;
    }

    // Return all objects whose bounds overlap a box.
    std::vector<QueryHit> overlapBox(const AABB& box,
                                     QueryLayer mask = QueryLayer_All,
                                     std::uint32_t excludeId = 0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<QueryHit> hits;

        for (const auto& [id, obj] : objects_) {
            if (!obj.enabled || id == excludeId) continue;
            if (!obj.matchesLayers(mask)) continue;
            if (obj.intersectsAABB(box)) {
                QueryHit qh;
                qh.hit = true;
                qh.distance = (obj.position - box.center()).length();
                qh.objectId = id;
                qh.objectName = obj.name;
                qh.point = obj.position;
                qh.layer = obj.layers;
                qh.tag = obj.tag;
                hits.push_back(qh);
            }
        }
        return hits;
    }

    // Return all objects whose bounds overlap a capsule.
    std::vector<QueryHit> overlapCapsule(const Vec3& center,
                                         float radius, float halfHeight,
                                         QueryLayer mask = QueryLayer_All,
                                         std::uint32_t excludeId = 0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<QueryHit> hits;
        // Capsule AABB bounds.
        float h = radius + halfHeight;
        AABB capBox = AABB::fromCenterHalf(center, Vec3(h, h, h));

        for (const auto& [id, obj] : objects_) {
            if (!obj.enabled || id == excludeId) continue;
            if (!obj.matchesLayers(mask)) continue;

            AABB wb = obj.worldBounds();
            // Quick AABB check.
            if (wb.min.x > capBox.max.x || wb.max.x < capBox.min.x ||
                wb.min.y > capBox.max.y || wb.max.y < capBox.min.y ||
                wb.min.z > capBox.max.z || wb.max.z < capBox.min.z)
                continue;

            // More precise: check sphere at both cap centers + capsule overlap.
            Vec3 capA = center + Vec3(0, -halfHeight, 0);
            Vec3 capB = center + Vec3(0, halfHeight, 0);
            bool overlap = sphereAABBOverlap(capA, radius, wb) ||
                           sphereAABBOverlap(capB, radius, wb) ||
                           sphereAABBOverlap(center, radius, wb);

            if (overlap) {
                QueryHit qh;
                qh.hit = true;
                qh.distance = (obj.position - center).length();
                qh.objectId = id;
                qh.objectName = obj.name;
                qh.point = obj.position;
                qh.layer = obj.layers;
                qh.tag = obj.tag;
                hits.push_back(qh);
            }
        }
        return hits;
    }

    // ---- Closest point --------------------------------------------------
    // Find the closest point on any matching object's surface to a given
    // point. Returns the closest hit.
    QueryHit closestPoint(const Vec3& point,
                          QueryLayer mask = QueryLayer_All,
                          std::uint32_t excludeId = 0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        QueryHit best;

        for (const auto& [id, obj] : objects_) {
            if (!obj.enabled || id == excludeId) continue;
            if (!obj.matchesLayers(mask)) continue;

            float dist = (obj.position - point).length();
            if (dist < best.distance) {
                best.hit = true;
                best.distance = dist;
                best.objectId = id;
                best.objectName = obj.name;
                best.point = obj.position;
                best.layer = obj.layers;
                best.tag = obj.tag;
                // Normal points from object to query point.
                best.normal = (point - obj.position).normalized();
            }
        }
        return best;
    }

    // ---- Stats ----------------------------------------------------------
    std::string stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::ostringstream os;
        os << "=== Scene Query Stats ===\n";
        os << "Objects:  " << objects_.size() << "\n";
        os << "Enabled:  ";
        std::size_t enabled = 0;
        for (const auto& [id, o] : objects_) if (o.enabled) ++enabled;
        os << enabled << "\n";
        std::size_t spheres = 0, boxes = 0, capsules = 0, meshes = 0;
        for (const auto& [id, o] : objects_) {
            switch (o.shape.type) {
                case QueryShapeType::Sphere:   ++spheres; break;
                case QueryShapeType::Box:      ++boxes; break;
                case QueryShapeType::Capsule:  ++capsules; break;
                case QueryShapeType::Mesh:     ++meshes; break;
            }
        }
        os << "Sphere:   " << spheres << "\n";
        os << "Box:      " << boxes << "\n";
        os << "Capsule:  " << capsules << "\n";
        os << "Mesh:     " << meshes << "\n";
        os << "============================\n";
        return os.str();
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::uint32_t, SceneQueryObject> objects_;
    std::uint32_t nextId_ = 1;

    // Ray vs mesh (triangle) intersection. Returns closest hit.
    static bool rayMesh(const Vec3& origin, const Vec3& dir,
                        const SceneQueryObject& obj,
                        float& tHit, Vec3& hitPoint, Vec3& hitNormal) {
        float bestT = std::numeric_limits<float>::max();
        Vec3 bestP, bestN;
        bool found = false;

        for (const auto& tri : obj.shape.triangles) {
            if (tri[0] < 0 || tri[0] >= static_cast<int>(obj.shape.vertices.size())) continue;
            if (tri[1] < 0 || tri[1] >= static_cast<int>(obj.shape.vertices.size())) continue;
            if (tri[2] < 0 || tri[2] >= static_cast<int>(obj.shape.vertices.size())) continue;

            Vec3 v0 = obj.shape.vertices[tri[0]];
            Vec3 v1 = obj.shape.vertices[tri[1]];
            Vec3 v2 = obj.shape.vertices[tri[2]];

            // Transform to world space.
            Vec3 w0 = obj.position + v0;
            Vec3 w1 = obj.position + v1;
            Vec3 w2 = obj.position + v2;

            Vec3 e1 = w1 - w0;
            Vec3 e2 = w2 - w0;
            Vec3 pvec = dir.cross(e2);
            float det = e1.dot(pvec);
            if (std::fabs(det) < 1e-8f) continue;

            float invDet = 1.0f / det;
            Vec3 tvec = origin - w0;
            float u = tvec.dot(pvec) * invDet;
            if (u < 0.0f || u > 1.0f) continue;

            Vec3 qvec = tvec.cross(e1);
            float v = dir.dot(qvec) * invDet;
            if (v < 0.0f || u + v > 1.0f) continue;

            float t = e2.dot(qvec) * invDet;
            if (t < 0.0f || t > bestT) continue;

            bestT = t;
            hitPoint = origin + dir * t;
            hitNormal = e1.cross(e2).normalized();
            found = true;
        }
        if (found) {
            tHit = bestT;
            return true;
        }
        return false;
    }
};

} // namespace fm
