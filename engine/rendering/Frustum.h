// ============================================================================
// FM Engine — Frustum & AABB (Step 18d)
// ----------------------------------------------------------------------------
// Camera frustum extraction and intersection tests for view-space culling.
//
// A Frustum is the 6 planes (left, right, bottom, top, near, far) that
// bound the camera's view volume. Planes are extracted from a
// view-projection matrix by mapping the 8 corners of the unit NDC cube
// through the inverse matrix and building each face plane from a
// triangle (convention-independent, robust for any right-handed
// perspective projection).
//
// Provides point, sphere and axis-aligned bounding-box (AABB) intersection
// tests — the three queries a renderer needs to decide whether to draw
// an object. Engine-side (no RHI dependency): culling uses only camera
// and scene data.
//
// Column-major Mat4: element (row r, col c) = m[c][r].
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cmath>

namespace fm {

// A half-space: all points p with normal·p + distance >= 0 are inside.
struct Plane {
    Vec3 normal{0.0f, 0.0f, 1.0f};
    float distance = 0.0f;

    // Signed distance from the plane to a point (>= 0 = inside).
    float distanceToPoint(const Vec3& p) const {
        return normal.dot(p) + distance;
    }
};

// Axis-aligned bounding box: min/max corners.
struct AABB {
    Vec3 min{0.0f, 0.0f, 0.0f};
    Vec3 max{0.0f, 0.0f, 0.0f};

    AABB() = default;
    AABB(const Vec3& mn, const Vec3& mx) : min(mn), max(mx) {}

    // Center of the box.
    Vec3 center() const { return (min + max) * 0.5f; }
    // Half-extents along each axis.
    Vec3 halfExtents() const { return (max - min) * 0.5f; }
    // Extents (full size) along each axis.
    Vec3 extents() const { return max - min; }

    bool isValid() const {
        return min.x <= max.x && min.y <= max.y && min.z <= max.z;
    }

    // Builds an AABB from a center + half-extents.
    static AABB fromCenterHalf(const Vec3& center, const Vec3& half) {
        return AABB(center - half, center + half);
    }

    // Grows the box to include another point.
    void expand(const Vec3& p) {
        min = Vec3(std::min(min.x, p.x), std::min(min.y, p.y),
                   std::min(min.z, p.z));
        max = Vec3(std::max(max.x, p.x), std::max(max.y, p.y),
                   std::max(max.z, p.z));
    }

    // Returns the 8 world-space corners. Index convention:
    // bit2 = x (0 → min, 1 → max), bit1 = y, bit0 = z.
    Vec3 corner(int i) const {
        float sx = ((i & 4) != 0) ? max.x : min.x;
        float sy = ((i & 2) != 0) ? max.y : min.y;
        float sz = ((i & 1) != 0) ? max.z : min.z;
        return Vec3(sx, sy, sz);
    }
};

// The 6 camera frustum planes. Plane indices follow a fixed order so
// callers can reference them consistently.
enum class FrustumPlane {
    Left = 0,
    Right,
    Bottom,
    Top,
    Near,
    Far,
    Count
};

class Frustum {
public:
    Plane planes[static_cast<std::size_t>(FrustumPlane::Count)];

    // Extracts the 6 frustum planes from a view-projection matrix.
    // Method: map the 8 corners of the unit NDC cube through the inverse
    // view-projection to get the world-space frustum corners, then build
    // each plane from a face triangle, oriented inward. This is
    // convention-independent (works for any right-handed perspective
    // projection) and is what production engines use for robustness.
    // The matrix must be a combined view-projection (projection * view).
    void extractFromViewProjection(const Mat4& vp) {
        Mat4 invVP = vp.inverse();

        // 8 corners of the NDC cube: (x,y,z) each ±1, w = 1.
        // Corner index: bit2 = x sign (+1), bit1 = y sign, bit0 = z sign.
        Vec3 corners[8];
        for (int i = 0; i < 8; ++i) {
            float sx = ((i & 4) != 0) ? 1.0f : -1.0f;
            float sy = ((i & 2) != 0) ? 1.0f : -1.0f;
            float sz = ((i & 1) != 0) ? 1.0f : -1.0f;
            Vec4 clip(sx, sy, sz, 1.0f);
            Vec4 world = invVP * clip;
            corners[i] = Vec3(world.x / world.w, world.y / world.w,
                              world.z / world.w);
        }

        // Frustum center = average of all 8 corners (used to orient
        // each plane's normal inward).
        Vec3 center(0.0f, 0.0f, 0.0f);
        for (int i = 0; i < 8; ++i) center = center + corners[i];
        center = center * (1.0f / 8.0f);

        // Build a plane from three world-space points (a,b,c), oriented
        // so the normal points toward `inside`.
        auto makePlane = [](const Vec3& a, const Vec3& b, const Vec3& c,
                            const Vec3& inside) -> Plane {
            Vec3 n = (b - a).cross(c - a);
            float len = n.length();
            if (len < 1e-8f) {
                return Plane{Vec3(0.0f, 0.0f, 1.0f), 0.0f};
            }
            n = n * (1.0f / len);
            // Orient toward the inside point.
            if (n.dot(inside - a) < 0.0f) {
                n = n * -1.0f;
            }
            // distance so that n.dot(p) + distance == 0 on the plane.
            float d = -n.dot(a);
            return Plane{n, d};
        };

        // Face corner indices (corner index = (x?4:0)|(y?2:0)|(z?1:0)).
        // Left  : x = -1 → corners 0..3
        // Right : x = +1 → corners 4..7
        // Bottom: y = -1 → corners with bit1 = 0
        // Top   : y = +1 → corners with bit1 = 1
        // Near  : z = -1 → corners with bit0 = 0
        // Far   : z = +1 → corners with bit0 = 1
        planes[static_cast<std::size_t>(FrustumPlane::Left)]     =
            makePlane(corners[0], corners[2], corners[1], center);
        planes[static_cast<std::size_t>(FrustumPlane::Right)]    =
            makePlane(corners[4], corners[5], corners[7], center);
        planes[static_cast<std::size_t>(FrustumPlane::Bottom)]   =
            makePlane(corners[0], corners[1], corners[4], center);
        planes[static_cast<std::size_t>(FrustumPlane::Top)]      =
            makePlane(corners[2], corners[6], corners[3], center);
        planes[static_cast<std::size_t>(FrustumPlane::Near)]     =
            makePlane(corners[0], corners[2], corners[4], center);
        planes[static_cast<std::size_t>(FrustumPlane::Far)]      =
            makePlane(corners[1], corners[3], corners[5], center);
    }

    // True if the point is inside all 6 planes.
    bool containsPoint(const Vec3& p) const {
        for (std::size_t i = 0; i < planeCount(); ++i) {
            if (planes[i].distanceToPoint(p) < 0.0f)
                return false;
        }
        return true;
    }

    // True if the sphere (center, radius) intersects the frustum.
    // The sphere is inside if its center is inside all planes, or if
    // the distance to any plane is less than the radius.
    bool intersectsSphere(const Vec3& center, float radius) const {
        for (std::size_t i = 0; i < planeCount(); ++i) {
            if (planes[i].distanceToPoint(center) < -radius)
                return false;
        }
        return true;
    }

    // True if the AABB intersects the frustum. Uses the separating-axis
    // test: for each plane, if the box's most-inside corner is still
    // outside the plane, the box is entirely outside that plane.
    bool intersectsAABB(const AABB& box) const {
        for (std::size_t i = 0; i < planeCount(); ++i) {
            const Plane& pl = planes[i];
            // Pick the corner of the box most along the plane normal.
            Vec3 p(box.min.x, box.min.y, box.min.z);
            if (pl.normal.x >= 0.0f) p.x = box.max.x;
            if (pl.normal.y >= 0.0f) p.y = box.max.y;
            if (pl.normal.z >= 0.0f) p.z = box.max.z;
            if (pl.distanceToPoint(p) < 0.0f)
                return false;
        }
        return true;
    }

    static constexpr std::size_t planeCount() {
        return static_cast<std::size_t>(FrustumPlane::Count);
    }
};

} // namespace fm
