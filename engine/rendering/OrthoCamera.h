// ============================================================================
// FM Engine — Orthographic 2D Camera (Step 18m)
// ----------------------------------------------------------------------------
// The 2D camera: a view rectangle in world space (centered on the
// camera position, sized by halfSize / zoom) projected orthographically
// to clip space, with a depth range for z-ordering.
//
//   viewProjection = ortho(bounds) · translate(-position)
//
// Sprites are drawn in world space; the orthographic projection keeps
// their size constant regardless of depth (no perspective foreshortening),
// which is what 2D rendering requires. Depth (z) is preserved for
// painter's-algorithm ordering in the sprite renderer.
// ============================================================================
#pragma once

#include "../core/Math.h"

namespace fm {

// Orthographic camera for 2D / sprite rendering.
struct OrthoCamera {
    // World-space position of the camera (center of the view rect).
    // z is the depth plane the camera looks along.
    Vec3 position{0.0f, 0.0f, 0.0f};

    // Half the visible rectangle's size in world units at zoom 1.
    Vec2 halfSize{800.0f, 600.0f};

    // Scales the visible area: zoom 2 shows half the area (sprites
    // appear twice as large).
    float zoom = 1.0f;

    // Depth range mapped to clip-space z. Sprites with z in
    // [nearZ, farZ] are visible.
    float nearZ = -1.0f;
    float farZ = 1.0f;

    // The visible half-extents, accounting for zoom.
    Vec2 halfExtents() const {
        float z = zoom > 0.0f ? zoom : 1.0f;
        return Vec2{halfSize.x / z, halfSize.y / z};
    }

    // Orthographic projection over the view rectangle centered at the
    // origin (camera space → clip space, no perspective divide). The
    // world-space offset is applied by view().
    //
    // Depth: the ortho convention maps view-space z = -near → -1 and
    // z = -far → +1. The camera's depth range is world-space
    // [nearZ, farZ]; negating it (near = -nearZ, far = -farZ) maps
    // world z = nearZ → clip -1 and z = farZ → clip +1.
    Mat4 projection() const {
        Vec2 half = halfExtents();
        return Mat4::ortho(-half.x, half.x, -half.y, half.y,
                           -nearZ, -farZ);
    }

    // World → camera space (translate by the camera position).
    Mat4 view() const {
        return Mat4::translation(Vec3{-position.x, -position.y, -position.z});
    }

    // Combined view-projection consumed by the 2D renderer.
    Mat4 viewProjection() const {
        return projection() * view();
    }

    // World-space position of the camera (for ray/pointer picking).
    Vec3 eyePosition() const { return position; }
};

} // namespace fm
