// ============================================================================
// FM Engine — Decal System (Step 28n)
// ----------------------------------------------------------------------------
// Projected decals for surface modifications: bullet holes, stickers,
// environment damage, footprints, blood splatter. A decal is defined
// by a projection volume (typically a box) and a texture. The decal
// is projected onto scene geometry: for each triangle that intersects
// the decal volume, the decal's texture is applied to the surface.
//
// Design (standard projected-decal technique, MIT licensed references):
//
//   * DecalType — enum: Box (box volume projection), Plane (flat plane).
//   * Decal — a decal instance: position, rotation, size, type, texture
//     reference, opacity, face mode, and current state.
//   * DecalProjector — computes the projection matrix for a decal
//     (world-space → decal local space), and performs triangle
//     clipping against the decal volume using Sutherland-Hodgman.
//   * DecalRenderer — manages a collection of decals, sorts them by
//     distance to camera (back-to-front for alpha blending), and
//     renders them. The CPU simulation path clips triangles against
//     decal volumes so the system is fully testable headless.
//   * DecalManager — per-frame management: add/remove decals, update
//     fade progress, cull decals outside the frustum, and dispatch
//     rendering. Integrates with the Frustum culling system (Step 18d).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "core/Math.h"
#include "rendering/Frustum.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <array>
#include <algorithm>

namespace fm {

// ============================================================================
// DecalType — the projection volume type
// ============================================================================

enum class DecalType {
    Box,       // Box volume: decals projected onto geometry inside a box
    Plane,     // Flat plane: decals on a single plane surface
};

// ============================================================================
// Decal — a single decal instance
// ============================================================================
// A decal is defined by its transform (position + rotation), size, and
// the texture to project. The projection volume is centered at the
// decal's position, oriented by its rotation, and sized by the
// extents.

struct Decal {
    // Transform.
    Vec3 position{0.0f, 0.0f, 0.0f};      // world-space position (volume center)
    Quat rotation{0.0f, 0.0f, 0.0f, 1.0f}; // world-space rotation (identity = no rotation)

    // Size (half-extents for box volume).
    Vec3 size{1.0f, 1.0f, 1.0f};          // half-extents of the projection volume

    // Properties.
    DecalType type = DecalType::Box;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};  // decal tint (RGB) and opacity (A)
    bool faceSurface = true;              // if true, decal normals point along surface normal
    bool enabled = true;                  // whether this decal is active

    // Texture reference (index into the renderer's texture atlas or
    // a direct RHI texture — stored as an ID for the renderer to
    // resolve).
    std::uint32_t textureId = 0;

    // Fade state.
    float fadeProgress = 1.0f;   // 1.0 = fully visible, 0.0 = fully faded out
    bool fadingOut = false;      // if true, fadeProgress is decreasing

    // Computed state (updated by the renderer/manager).
    AABB bounds;                 // world-space AABB of the decal volume
    bool boundsValid = false;    // whether bounds have been computed

    // Unique identifier.
    std::uint32_t id = 0;

    // Compute the world-space AABB of this decal's projection volume.
    void computeBounds() {
        Mat4 rot = Mat4::rotation(rotation);

        // The 8 corners of the box in local space.
        Vec3 corners[8] = {
            Vec3(-size.x, -size.y, -size.z),
            Vec3( size.x, -size.y, -size.z),
            Vec3(-size.x,  size.y, -size.z),
            Vec3( size.x,  size.y, -size.z),
            Vec3(-size.x, -size.y,  size.z),
            Vec3( size.x, -size.y,  size.z),
            Vec3(-size.x,  size.y,  size.z),
            Vec3( size.x,  size.y,  size.z),
        };

        Vec3 minP(1e30f, 1e30f, 1e30f);
        Vec3 maxP(-1e30f, -1e30f, -1e30f);
        for (const Vec3& c : corners) {
            Vec4 local(c.x, c.y, c.z, 1.0f);
            Vec4 world = rot * local;
            Vec3 w(world.x, world.y, world.z);
            if (w.x < minP.x) minP.x = w.x;
            if (w.y < minP.y) minP.y = w.y;
            if (w.z < minP.z) minP.z = w.z;
            if (w.x > maxP.x) maxP.x = w.x;
            if (w.y > maxP.y) maxP.y = w.y;
            if (w.z > maxP.z) maxP.z = w.z;
        }
        // Add position offset.
        minP += position;
        maxP += position;

        bounds.min = minP;
        bounds.max = maxP;
        boundsValid = true;
    }

    bool empty() const { return !enabled; }
};

// ============================================================================
// DecalProjector — clips triangles against a decal volume
// ============================================================================
// Computes the projection matrix and clips scene triangles against the
// decal's box volume. Clipped triangles are re-triangulated and
// texture coordinates are projected using the decal's local-to-world
// matrix.

struct ClippedTriangle {
    Vec3 v0, v1, v2;           // world-space vertices
    Vec2 uv0, uv1, uv2;        // projected texture coordinates
};

// Helper: multiply a Mat4 by a Vec3 (treating it as a point, w=1).
inline Vec3 mat4TransformVec3(const Mat4& m, const Vec3& v) {
    Vec4 result = m * Vec4(v.x, v.y, v.z, 1.0f);
    if (std::abs(result.w) > 1e-12f) {
        return Vec3(result.x / result.w,
                    result.y / result.w,
                    result.z / result.w);
    }
    return Vec3(result.x, result.y, result.z);
}

class DecalProjector {
public:
    // Set the decal to project.
    void setDecal(const Decal& decal) {
        decal_ = decal;
        decal_.computeBounds();

        // Compute the world-to-local matrix.
        // Local-to-world: T(position) * R(rotation)
        // World-to-local: R^-1 * T^-1
        Mat4 rot = Mat4::rotation(decal_.rotation);
        Mat4 translate = Mat4::translation(decal_.position);
        Mat4 localToWorld = translate * rot;
        worldToLocal_ = localToWorld.inverse();
    }

    // Clip a triangle against the decal's box volume.
    // Returns the clipped triangles (0, 1, 2, or more — the Sutherland-
    // Hodgman algorithm can produce a polygon that fans into multiple
    // triangles).
    std::vector<ClippedTriangle> clipTriangle(const Vec3& v0,
                                               const Vec3& v1,
                                               const Vec3& v2) const {
        std::vector<ClippedTriangle> result;

        // Transform vertices to decal local space.
        Vec3 lv0 = mat4TransformVec3(worldToLocal_, v0);
        Vec3 lv1 = mat4TransformVec3(worldToLocal_, v1);
        Vec3 lv2 = mat4TransformVec3(worldToLocal_, v2);

        // Clip against the 6 box planes using Sutherland-Hodgman.
        // The box in local space is [-size, +size] on each axis.
        std::vector<Vec3> poly = {lv0, lv1, lv2};

        float sizes[3] = {decal_.size.x, decal_.size.y, decal_.size.z};

        for (int axis = 0; axis < 3; ++axis) {
            float minVal = -sizes[axis];
            float maxVal =  sizes[axis];

            std::vector<Vec3> input = std::move(poly);
            poly.clear();

            if (input.empty())
                return result;

            std::size_t n = input.size();
            for (std::size_t i = 0; i < n; ++i) {
                const Vec3& cur = input[i];
                const Vec3& prev = input[(i + n - 1) % n];

                float curVal, prevVal;
                if (axis == 0)      { curVal = cur.x;  prevVal = prev.x;  }
                else if (axis == 1) { curVal = cur.y;  prevVal = prev.y;  }
                else                { curVal = cur.z;  prevVal = prev.z;  }

                bool curInside = (curVal >= minVal && curVal <= maxVal);
                bool prevInside = (prevVal >= minVal && prevVal <= maxVal);

                if (curInside) {
                    if (!prevInside) {
                        // Entering the box: add intersection point.
                        float plane = (prevVal < minVal) ? minVal : maxVal;
                        float t = (plane - prevVal) / (curVal - prevVal);
                        Vec3 inter = prev + (cur - prev) * t;
                        poly.push_back(inter);
                    }
                    poly.push_back(cur);
                } else if (prevInside) {
                    // Exiting the box: add intersection point.
                    float plane = (curVal > maxVal) ? maxVal : minVal;
                    float t = (plane - prevVal) / (curVal - prevVal);
                    Vec3 inter = prev + (cur - prev) * t;
                    poly.push_back(inter);
                }
            }

            if (poly.empty())
                return result;  // fully clipped
        }

        // Re-triangulate the clipped polygon (fan from vertex 0).
        if (poly.size() < 3)
            return result;

        // Precompute world-to-local inverse (= local-to-world).
        Mat4 localToWorld = worldToLocal_.inverse();

        for (std::size_t i = 1; i + 1 < poly.size(); ++i) {
            ClippedTriangle tri;
            tri.v0 = mat4TransformVec3(localToWorld, poly[0]);
            tri.v1 = mat4TransformVec3(localToWorld, poly[i]);
            tri.v2 = mat4TransformVec3(localToWorld, poly[i + 1]);

            // Project UVs: in local space, UV = (x, y) / size mapped to [0,1].
            tri.uv0 = Vec2(poly[0].x / sizes[0] * 0.5f + 0.5f,
                           poly[0].y / sizes[1] * 0.5f + 0.5f);
            tri.uv1 = Vec2(poly[i].x / sizes[0] * 0.5f + 0.5f,
                           poly[i].y / sizes[1] * 0.5f + 0.5f);
            tri.uv2 = Vec2(poly[i + 1].x / sizes[0] * 0.5f + 0.5f,
                           poly[i + 1].y / sizes[1] * 0.5f + 0.5f);

            result.push_back(tri);
        }

        return result;
    }

    // Test if a point is inside the decal volume (world space).
    bool containsPoint(const Vec3& worldPoint) const {
        Vec3 local = mat4TransformVec3(worldToLocal_, worldPoint);
        return std::abs(local.x) <= decal_.size.x &&
               std::abs(local.y) <= decal_.size.y &&
               std::abs(local.z) <= decal_.size.z;
    }

    // Test if an AABB intersects the decal volume (world space).
    bool intersectsAABB(const AABB& aabb) const {
        // AABB-AABB overlap test on all three axes.
        if (aabb.max.x < decal_.bounds.min.x || aabb.min.x > decal_.bounds.max.x)
            return false;
        if (aabb.max.y < decal_.bounds.min.y || aabb.min.y > decal_.bounds.max.y)
            return false;
        if (aabb.max.z < decal_.bounds.min.z || aabb.min.z > decal_.bounds.max.z)
            return false;
        return true;
    }

    const Decal& decal() const { return decal_; }

private:
    Decal decal_;
    Mat4 worldToLocal_{Mat4::identity()};
};

// ============================================================================
// DecalRenderer — renders a collection of decals
// ============================================================================
// Manages decal instances, sorts them back-to-front for correct alpha
// blending, and renders them. The CPU simulation path clips triangles
// against decal volumes and produces projected geometry.

struct DecalRenderStats {
    std::size_t totalDecals = 0;
    std::size_t visibleDecals = 0;
    std::size_t culledDecals = 0;
    std::size_t totalClippedTriangles = 0;
    std::size_t maxDecals = 0;
};

class DecalRenderer {
public:
    explicit DecalRenderer(std::size_t maxDecals = 256)
        : maxDecals_(maxDecals) {}

    // Add a decal. Returns the decal ID, or 0 if the pool is full.
    std::uint32_t addDecal(Decal decal) {
        if (decals_.size() >= maxDecals_)
            return 0;
        decal.id = nextId_++;
        decal.computeBounds();
        decals_.push_back(std::move(decal));
        return decals_.back().id;
    }

    // Remove a decal by ID. Returns true if found and removed.
    bool removeDecal(std::uint32_t id) {
        for (auto it = decals_.begin(); it != decals_.end(); ++it) {
            if (it->id == id) {
                decals_.erase(it);
                return true;
            }
        }
        return false;
    }

    // Remove all decals.
    void clear() { decals_.clear(); }

    // Get a decal by ID. Returns nullptr if not found.
    Decal* getDecal(std::uint32_t id) {
        for (auto& d : decals_) {
            if (d.id == id)
                return &d;
        }
        return nullptr;
    }

    const Decal* getDecal(std::uint32_t id) const {
        for (const auto& d : decals_) {
            if (d.id == id)
                return &d;
        }
        return nullptr;
    }

    const std::vector<Decal>& decals() const { return decals_; }
    std::vector<Decal>& mutableDecals() { return decals_; }

    std::size_t count() const { return decals_.size(); }
    std::size_t maxDecals() const { return maxDecals_; }

    // Sort decals back-to-front by distance to camera (for alpha
    // blending — decals with lower distance are drawn first).
    void sortByDistance(const Vec3& cameraPosition) {
        std::sort(decals_.begin(), decals_.end(),
            [&](const Decal& a, const Decal& b) {
                float distA = (a.position - cameraPosition).length();
                float distB = (b.position - cameraPosition).length();
                return distA > distB;  // farther first
            });
    }

    // Cull decals outside the frustum. Returns the number culled.
    std::size_t cullFrustum(const Frustum& frustum) {
        std::size_t culled = 0;
        for (auto it = decals_.begin(); it != decals_.end();) {
            if (!it->enabled || it->fadeProgress <= 0.0f) {
                ++it;
                continue;
            }
            if (frustum.intersectsAABB(it->bounds)) {
                ++it;
            } else {
                it = decals_.erase(it);
                ++culled;
            }
        }
        return culled;
    }

    // Update fade progress for all decals.
    void updateFade(float dt) {
        for (auto& d : decals_) {
            if (d.fadingOut && d.fadeProgress > 0.0f) {
                d.fadeProgress -= dt;
                if (d.fadeProgress < 0.0f)
                    d.fadeProgress = 0.0f;
            }
        }
    }

    // Begin fading out a decal.
    void fadeOut(std::uint32_t id) {
        Decal* d = getDecal(id);
        if (d)
            d->fadingOut = true;
    }

    // Compute render statistics.
    DecalRenderStats computeStats() const {
        DecalRenderStats stats;
        stats.totalDecals = decals_.size();
        stats.maxDecals = maxDecals_;
        for (const auto& d : decals_) {
            if (d.enabled && d.fadeProgress > 0.0f)
                stats.visibleDecals++;
            else
                stats.culledDecals++;
        }
        return stats;
    }

    // Project scene triangles against all decals and collect the
    // clipped geometry. This is the CPU simulation of the render pass.
    // Returns a vector of (decal ID, clipped triangles) pairs, sorted
    // back-to-front by decal distance to camera.
    struct DecalGeometry {
        std::uint32_t decalId = 0;
        std::vector<ClippedTriangle> triangles;
    };

    std::vector<DecalGeometry> projectScene(
        const std::vector<std::array<Vec3, 3>>& sceneTriangles,
        const Vec3& cameraPosition) {

        sortByDistance(cameraPosition);

        std::vector<DecalGeometry> result;
        for (const auto& decal : decals_) {
            if (!decal.enabled || decal.fadeProgress <= 0.0f)
                continue;

            DecalProjector projector;
            projector.setDecal(decal);

            DecalGeometry geo;
            geo.decalId = decal.id;

            for (const auto& tri : sceneTriangles) {
                // Quick reject: test AABB intersection.
                AABB triAABB;
                triAABB.min = Vec3(std::min({tri[0].x, tri[1].x, tri[2].x}),
                                   std::min({tri[0].y, tri[1].y, tri[2].y}),
                                   std::min({tri[0].z, tri[1].z, tri[2].z}));
                triAABB.max = Vec3(std::max({tri[0].x, tri[1].x, tri[2].x}),
                                   std::max({tri[0].y, tri[1].y, tri[2].y}),
                                   std::max({tri[0].z, tri[1].z, tri[2].z}));
                if (!projector.intersectsAABB(triAABB))
                    continue;

                auto clipped = projector.clipTriangle(tri[0], tri[1], tri[2]);
                for (auto& ct : clipped)
                    geo.triangles.push_back(ct);
            }

            if (!geo.triangles.empty())
                result.push_back(std::move(geo));
        }

        return result;
    }

private:
    std::vector<Decal> decals_;
    std::size_t maxDecals_;
    std::uint32_t nextId_ = 1;
};

// ============================================================================
// DecalManager — per-frame decal management
// ============================================================================
// Wraps the DecalRenderer with per-frame update logic: fade updates,
// frustum culling, and rendering dispatch.

class DecalManager {
public:
    explicit DecalManager(std::size_t maxDecals = 256)
        : renderer_(maxDecals) {}

    // Add a decal. Returns the decal ID.
    std::uint32_t addDecal(Decal decal) {
        return renderer_.addDecal(std::move(decal));
    }

    // Remove a decal by ID.
    bool removeDecal(std::uint32_t id) {
        return renderer_.removeDecal(id);
    }

    // Clear all decals.
    void clear() { renderer_.clear(); }

    // Get a decal by ID.
    Decal* getDecal(std::uint32_t id) { return renderer_.getDecal(id); }
    const Decal* getDecal(std::uint32_t id) const { return renderer_.getDecal(id); }

    // Per-frame update: fade, cull, and prepare for rendering.
    // `cameraPosition` is used for sorting.
    // `frustum` is used to cull decals outside the view.
    // Returns the number of decals culled.
    std::size_t update(const Vec3& cameraPosition,
                       const Frustum& frustum,
                       float dt) {
        (void)cameraPosition;  // used by render() for sorting
        renderer_.updateFade(dt);
        std::size_t culled = renderer_.cullFrustum(frustum);
        return culled;
    }

    // Render decals against scene triangles. Returns the projected
    // geometry for the RHI to draw (CPU simulation path).
    std::vector<DecalRenderer::DecalGeometry> render(
        const std::vector<std::array<Vec3, 3>>& sceneTriangles,
        const Vec3& cameraPosition) {
        return renderer_.projectScene(sceneTriangles, cameraPosition);
    }

    // Get the underlying renderer.
    DecalRenderer& renderer() { return renderer_; }
    const DecalRenderer& renderer() const { return renderer_; }

    // Statistics.
    DecalRenderStats stats() const { return renderer_.computeStats(); }

    std::size_t count() const { return renderer_.count(); }

private:
    DecalRenderer renderer_;
};

// ============================================================================
// Utility functions
// ============================================================================

// Compute the total number of clipped triangles across all decals.
inline std::size_t totalDecalTriangles(
    const std::vector<DecalRenderer::DecalGeometry>& geometry) {
    std::size_t total = 0;
    for (const auto& g : geometry)
        total += g.triangles.size();
    return total;
}

// Find the nearest decal to a given point. Returns the decal ID, or 0
// if no decals are near.
inline std::uint32_t nearestDecalToPoint(
    const DecalManager& manager, const Vec3& point) {
    std::uint32_t nearest = 0;
    float minDist = 1e30f;

    for (const auto& d : manager.renderer().decals()) {
        if (!d.enabled || d.fadeProgress <= 0.0f)
            continue;
        float dist = (d.position - point).length();
        if (dist < minDist) {
            minDist = dist;
            nearest = d.id;
        }
    }
    return nearest;
}

} // namespace fm
