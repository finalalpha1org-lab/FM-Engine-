// ============================================================================
// FM Engine — Editor Gizmos & Viewport Picking (Step 22a)
// ----------------------------------------------------------------------------
// Provides the math and logic for 3D editor gizmos (translate, rotate,
// scale) and viewport click-select ray picking.
//
//   - RayPicker: unprojects screen coordinates to a world-space ray
//     using a camera's view-projection matrix, then tests ray-AABB
//     intersection for click-select.
//   - GizmoAxis: enumerates the 3 axis directions (X, Y, Z) and
//     their screen-space projected lengths for hit-testing.
//   - GizmoHandle: a single handle (axis line) with a position, direction,
//     and a hit-test distance.
//   - TransformGizmo: manages the 3 axes of a translate gizmo at an
//     entity's world position, with screen-space handle positions for
//     picking and drag-manipulation math.
//
// The system is header-only and pure math — no GPU or input state required.
// The editor layer feeds it screen coordinates and world transforms.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../ecs/Camera.h"
#include "../ecs/Transform.h"

#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace fm {

// ============================================================================
// RayPicker — screen-to-world ray generation and AABB picking
// ============================================================================

struct Ray {
    Vec3 origin{0.0f, 0.0f, 0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f};

    Vec3 pointAt(float t) const { return origin + direction * t; }
};

struct AABB {
    Vec3 min{0.0f, 0.0f, 0.0f};
    Vec3 max{0.0f, 0.0f, 0.0f};

    void expand(const Vec3& p) {
        min.x = std::min(min.x, p.x);
        min.y = std::min(min.y, p.y);
        min.z = std::min(min.z, p.z);
        max.x = std::max(max.x, p.x);
        max.y = std::max(max.y, p.y);
        max.z = std::max(max.z, p.z);
    }

    Vec3 center() const {
        return Vec3((min.x + max.x) * 0.5f,
                    (min.y + max.y) * 0.5f,
                    (min.z + max.z) * 0.5f);
    }

    Vec3 extents() const {
        return Vec3((max.x - min.x) * 0.5f,
                    (max.y - min.y) * 0.5f,
                    (max.z - min.z) * 0.5f);
    }
};

class RayPicker {
public:
    // Unprojects a screen-space point (pixels) to a world-space ray.
    // `screenX`/`screenY` are in pixels; `viewportWidth`/`viewportHeight`
    // define the viewport. `vp` is the camera's view-projection matrix.
    static Ray screenToRay(float screenX, float screenY,
                           int viewportWidth, int viewportHeight,
                           const Mat4& vp) {
        // Convert pixels to NDC (-1..1), flipping Y.
        float ndcX = (screenX / static_cast<float>(viewportWidth)) * 2.0f - 1.0f;
        float ndcY = 1.0f - (screenY / static_cast<float>(viewportHeight)) * 2.0f;

        // Unproject near and far points.
        Vec3 nearPoint = unproject(ndcX, ndcY, 0.0f, vp);
        Vec3 farPoint = unproject(ndcX, ndcY, 1.0f, vp);

        Ray ray;
        ray.origin = nearPoint;
        ray.direction = (farPoint - nearPoint).normalized();
        return ray;
    }

    // Unprojects an NDC point at depth `z` (0=near, 1=far) to world space.
    static Vec3 unproject(float ndcX, float ndcY, float z, const Mat4& vp) {
        Mat4 invVP = vp.inverse();
        Vec4 clip(ndcX, ndcY, z, 1.0f);
        Vec4 world = invVP * clip;
        if (std::abs(world.w) > 1e-12f) {
            world.x /= world.w;
            world.y /= world.w;
            world.z /= world.w;
        }
        return Vec3(world.x, world.y, world.z);
    }

    // Ray-AABB intersection test (slab method). Returns the hit distance
    // if the ray intersects, or nullopt if it misses.
    static std::optional<float> rayAABB(const Ray& ray, const AABB& box) {
        float tmin = -1e30f;
        float tmax = 1e30f;

        // X slab.
        if (std::abs(ray.direction.x) < 1e-12f) {
            if (ray.origin.x < box.min.x || ray.origin.x > box.max.x)
                return std::nullopt;
        } else {
            float t1 = (box.min.x - ray.origin.x) / ray.direction.x;
            float t2 = (box.max.x - ray.origin.x) / ray.direction.x;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
        }

        // Y slab.
        if (std::abs(ray.direction.y) < 1e-12f) {
            if (ray.origin.y < box.min.y || ray.origin.y > box.max.y)
                return std::nullopt;
        } else {
            float t1 = (box.min.y - ray.origin.y) / ray.direction.y;
            float t2 = (box.max.y - ray.origin.y) / ray.direction.y;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
        }

        // Z slab.
        if (std::abs(ray.direction.z) < 1e-12f) {
            if (ray.origin.z < box.min.z || ray.origin.z > box.max.z)
                return std::nullopt;
        } else {
            float t1 = (box.min.z - ray.origin.z) / ray.direction.z;
            float t2 = (box.max.z - ray.origin.z) / ray.direction.z;
            if (t1 > t2) std::swap(t1, t2);
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
        }

        if (tmax < tmin || tmax < 0.0f)
            return std::nullopt;

        return tmin >= 0.0f ? tmin : tmax;
    }

    // Picks the closest AABB from a list. Returns the index of the hit
    // and the distance, or -1 if nothing was hit.
    static int pickClosest(const Ray& ray,
                           const std::vector<AABB>& boxes) {
        int bestIndex = -1;
        float bestT = 1e30f;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            auto hit = rayAABB(ray, boxes[i]);
            if (hit && *hit < bestT) {
                bestT = *hit;
                bestIndex = static_cast<int>(i);
            }
        }
        return bestIndex;
    }

    // Builds an AABB from a world-space transform (using scale as extents
    // from the origin, which is the common case for gizmo picking).
    static AABB transformAABB(const Vec3& position, const Vec3& scale) {
        AABB box;
        box.min = position - scale;
        box.max = position + scale;
        return box;
    }

    // Builds a tight AABB from a transform (position + scale as half-extents).
    static AABB transformAABB(const Transform& transform) {
        return transformAABB(transform.position, transform.scale);
    }
};

// ============================================================================
// Gizmo axis definitions
// ============================================================================

enum class GizmoAxis { X = 0, Y = 1, Z = 2 };

// Returns the world-space direction vector for a gizmo axis.
inline Vec3 gizmoAxisDirection(GizmoAxis axis) {
    switch (axis) {
        case GizmoAxis::X: return Vec3(1.0f, 0.0f, 0.0f);
        case GizmoAxis::Y: return Vec3(0.0f, 1.0f, 0.0f);
        case GizmoAxis::Z: return Vec3(0.0f, 0.0f, 1.0f);
    }
    return Vec3(1.0f, 0.0f, 0.0f);
}

// Returns the axis name as a string.
inline const char* gizmoAxisName(GizmoAxis axis) {
    switch (axis) {
        case GizmoAxis::X: return "X";
        case GizmoAxis::Y: return "Y";
        case GizmoAxis::Z: return "Z";
    }
    return "X";
}

// ============================================================================
// GizmoHandle — a single axis handle for hit-testing
// ============================================================================

struct GizmoHandle {
    GizmoAxis axis = GizmoAxis::X;
    Vec3 worldPosition{0.0f, 0.0f, 0.0f};  // base position (gizmo origin)
    Vec3 worldDirection{1.0f, 0.0f, 0.0f}; // axis direction in world space
    float length = 1.0f;                   // handle length in world units

    // Endpoint of the handle.
    Vec3 endPoint() const {
        return worldPosition + worldDirection * length;
    }

    // Projects the handle to screen space for hit-testing.
    // Returns the projected start/end points, or nullopt if the camera
    // matrix is invalid.
    std::optional<std::pair<Vec3, Vec3>> project(const Mat4& vp) const {
        Vec3 start = worldPosition;
        Vec3 end = endPoint();

        Vec4 clipStart = vp * Vec4(start.x, start.y, start.z, 1.0f);
        Vec4 clipEnd = vp * Vec4(end.x, end.y, end.z, 1.0f);

        if (std::abs(clipStart.w) < 1e-12f || std::abs(clipEnd.w) < 1e-12f)
            return std::nullopt;

        Vec3 ndcStart(clipStart.x / clipStart.w,
                      clipStart.y / clipStart.w,
                      clipStart.z / clipStart.w);
        Vec3 ndcEnd(clipEnd.x / clipEnd.w,
                    clipEnd.y / clipEnd.w,
                    clipEnd.z / clipEnd.w);

        return std::make_pair(ndcStart, ndcEnd);
    }

    // Tests if a screen-space NDC point is near the projected handle.
    // `screenRadius` is the pick radius in NDC space (e.g. 0.05).
    bool hitTest(const Vec3& ndcPoint, const Mat4& vp,
                 float screenRadius = 0.05f) const {
        auto proj = project(vp);
        if (!proj) return false;

        const Vec3& start = proj->first;
        const Vec3& end = proj->second;

        // Distance from point to the line segment (in NDC X/Y).
        Vec2 seg = Vec2(end.x - start.x, end.y - start.y);
        Vec2 toPoint = Vec2(ndcPoint.x - start.x, ndcPoint.y - start.y);

        float segLenSq = seg.x * seg.x + seg.y * seg.y;
        if (segLenSq < 1e-12f) {
            // Handle is degenerate — just test distance to start.
            float dx = ndcPoint.x - start.x;
            float dy = ndcPoint.y - start.y;
            return (dx * dx + dy * dy) < screenRadius * screenRadius;
        }

        float t = (toPoint.x * seg.x + toPoint.y * seg.y) / segLenSq;
        t = std::max(0.0f, std::min(1.0f, t));

        float closestX = start.x + seg.x * t;
        float closestY = start.y + seg.y * t;
        float dx = ndcPoint.x - closestX;
        float dy = ndcPoint.y - closestY;
        return (dx * dx + dy * dy) < screenRadius * screenRadius;
    }
};

// ============================================================================
// TransformGizmo — manages translate gizmo handles at a position
// ============================================================================

class TransformGizmo {
public:
    enum class Mode { Translate, Rotate, Scale };

    explicit TransformGizmo(Mode mode = Mode::Translate) : mode_(mode) {}

    Mode mode() const { return mode_; }
    void setMode(Mode m) { mode_ = m; }

    // Sets the gizmo position (typically the entity's world position).
    void setPosition(const Vec3& position) { position_ = position; }
    Vec3 position() const { return position_; }

    // Sets the gizmo rotation (typically the entity's world rotation).
    // For translate gizmos, this rotates the axis directions.
    void setRotation(const Quat& rotation) { rotation_ = rotation; }

    // Builds the three axis handles at the current position and rotation.
    std::array<GizmoHandle, 3> buildHandles(float handleLength = 1.0f) const {
        std::array<GizmoHandle, 3> handles;
        handles[0].axis = GizmoAxis::X;
        handles[1].axis = GizmoAxis::Y;
        handles[2].axis = GizmoAxis::Z;

        for (int i = 0; i < 3; ++i) {
            handles[i].worldPosition = position_;
            Vec3 dir = gizmoAxisDirection(handles[i].axis);
            // Rotate the axis direction by the gizmo's rotation.
            handles[i].worldDirection = rotation_.rotate(dir).normalized();
            handles[i].length = handleLength;
        }
        return handles;
    }

    // Hit-tests all three handles against a screen-space NDC point.
    // Returns the axis that was hit, or nullopt if no handle was hit.
    std::optional<GizmoAxis> hitTest(const Vec3& ndcPoint,
                                     const Mat4& vp,
                                     float screenRadius = 0.05f,
                                     float handleLength = 1.0f) const {
        auto handles = buildHandles(handleLength);
        for (const auto& h : handles) {
            if (h.hitTest(ndcPoint, vp, screenRadius))
                return h.axis;
        }
        return std::nullopt;
    }

    // Computes the world-space delta for dragging along an axis. Projects
    // the two ray origins onto the axis direction and returns the
    // difference. This is the core of translate gizmo dragging: the user
    // drags on screen, and we project the motion onto the axis handle.
    static Vec3 computeDragDelta(const Ray& ray0, const Ray& ray1,
                                  GizmoAxis axis) {
        Vec3 axisDir = gizmoAxisDirection(axis);
        // Project each ray origin onto the axis direction.
        float d0 = ray0.origin.dot(axisDir);
        float d1 = ray1.origin.dot(axisDir);
        float delta = d1 - d0;
        return axisDir * delta;
    }

    // Snaps a world-position delta to the nearest axis. For translate
    // gizmos, only the dragged axis component is kept.
    static Vec3 snapToAxis(const Vec3& delta, GizmoAxis axis) {
        Vec3 axisDir = gizmoAxisDirection(axis);
        float proj = delta.dot(axisDir);
        return axisDir * proj;
    }

    // Builds an AABB for the gizmo handles (for picking the gizmo itself).
    AABB gizmoAABB(float handleLength = 1.0f) const {
        AABB box;
        box.min = position_ - Vec3(handleLength, handleLength, handleLength);
        box.max = position_ + Vec3(handleLength, handleLength, handleLength);
        return box;
    }

private:
    Mode mode_ = Mode::Translate;
    Vec3 position_{0.0f, 0.0f, 0.0f};
    Quat rotation_ = Quat::identity();
};

} // namespace fm
