// ============================================================================
// FM Engine — Camera System (Step 18j)
// ----------------------------------------------------------------------------
// Camera component + view/projection matrix builders for the ECS.
//
// A Camera holds perspective intrinsics (fov, aspect, near, far) and a
// view-mode configuration. The view matrix is derived from the entity's
// Transform, depending on the mode:
//
//   - Transform: the camera's world transform (T*R*S) is inverted to
//     produce the view matrix. The camera looks down -Z in view space,
//     which maps to the rotation's -Z axis in world space. Cameras use
//     unit scale.
//   - LookAt:    the eye is the entity's position; the camera looks at a
//     world-space target (classic security-camera / RTS view).
//   - Orbit:     the eye orbits a target on a sphere (azimuth/elevation/
//     radius) — the standard modelling-camera view.
//
// The view-projection matrix feeds the culling pipeline (18d frustum,
// 18q occlusion) and the renderer. World-space eye position, forward,
// right and up are exposed for controls and gameplay.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Transform.h"

#include <algorithm>
#include <cmath>

namespace fm {

// Radians per degree (no constants file yet).
inline constexpr float kDegToRad = 0.01745329252f;

// Perspective camera component. Attach to an entity; the entity's
// Transform supplies the world position (and rotation, in Transform mode).
struct Camera {
    // ---- Perspective intrinsics ----
    float fovY = 60.0f * kDegToRad;  // vertical field of view (radians)
    float near = 0.1f;               // near clip plane (> 0)
    float far = 1000.0f;             // far clip plane (> near)
    float aspect = 1.0f;             // width / height (update from viewport)

    // ---- View mode ----
    enum class Mode {
        Transform,  // inverse of the entity's world transform
        LookAt,     // eye at entity position, looking at `target`
        Orbit,      // eye orbits `target` on a sphere
    };
    Mode mode = Mode::Transform;

    // Target + orientation (used by LookAt / Orbit).
    Vec3 target{0.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};

    // Orbit spherical parameters (used when mode == Orbit).
    float azimuth = 0.0f;    // horizontal angle around Y (radians)
    float elevation = 0.0f;  // vertical angle (radians)
    float radius = 10.0f;    // distance from the target (> 0)

    // ---- Projection ----
    // Perspective projection matrix from the intrinsics.
    Mat4 projection() const {
        return Mat4::perspective(fovY, aspect, near, far);
    }

    // ---- View (world → view space) ----
    Mat4 view(const Transform& transform) const {
        switch (mode) {
            case Mode::Transform:
                // Inverse of the camera's world transform. Cameras use
                // unit scale, so the full inverse is correct.
                return transform.toMatrix().inverse();
            case Mode::LookAt:
                return Mat4::lookAt(transform.position, target, up);
            case Mode::Orbit:
                return Mat4::lookAt(orbitEye(), target, up);
        }
        return Mat4::identity();
    }

    // Combined view-projection (projection * view) — the matrix the
    // renderer and culler consume.
    Mat4 viewProjection(const Transform& transform) const {
        return projection() * view(transform);
    }

    // ---- World-space eye position ----
    Vec3 eyePosition(const Transform& transform) const {
        if (mode == Mode::Orbit) return orbitEye();
        return transform.position;
    }

    // ---- World-space look direction (camera forward) ----
    // In view space the camera looks down -Z; this returns that
    // direction transformed into world space.
    Vec3 forward(const Transform& transform) const {
        if (mode == Mode::Transform) {
            // -Z axis of the camera's rotation.
            return transform.rotation.rotate(Vec3(0.0f, 0.0f, -1.0f))
                .normalized();
        }
        Vec3 eye = eyePosition(transform);
        Vec3 dir = target - eye;
        float len = dir.length();
        if (len < 1e-8f) return Vec3(0.0f, 0.0f, -1.0f);
        return dir * (1.0f / len);
    }

    // ---- World-space right / up (for controls and billboards) ----
    Vec3 right(const Transform& transform) const {
        if (mode == Mode::Transform) {
            return transform.rotation.rotate(Vec3(1.0f, 0.0f, 0.0f))
                .normalized();
        }
        Vec3 f = forward(transform);
        // Re-orthogonalize the world up against the forward axis.
        Vec3 u = up - f * f.dot(up);
        if (u.lengthSq() < 1e-8f) u = Vec3(0.0f, 1.0f, 0.0f);
        u = u.normalized();
        return f.cross(u).normalized();
    }

    Vec3 worldUp(const Transform& transform) const {
        if (mode == Mode::Transform) {
            return transform.rotation.rotate(Vec3(0.0f, 1.0f, 0.0f))
                .normalized();
        }
        Vec3 f = forward(transform);
        Vec3 r = right(transform);
        return f.cross(r).normalized();
    }

private:
    // Eye position for orbit mode: target + radius * spherical direction.
    // az = 0, el = 0 → eye along +Z from the target (camera in front,
    // looking back at the target along -Z).
    Vec3 orbitEye() const {
        float ce = std::cos(elevation);
        Vec3 dir(ce * std::sin(azimuth), std::sin(elevation),
                 ce * std::cos(azimuth));
        return target + dir * radius;
    }
};

// ---------------------------------------------------------------------------
// Camera control helpers.
// ---------------------------------------------------------------------------

// Sets the orbit parameters directly.
inline void setOrbit(Camera& cam, float azimuth, float elevation,
                     float radius) {
    cam.azimuth = azimuth;
    cam.elevation = elevation;
    cam.radius = radius;
}

// Incrementally rotates an orbit camera by the given angle deltas
// (radians). Clamps elevation to avoid flipping over the poles.
inline void orbitBy(Camera& cam, float dAzimuth, float dElevation) {
    cam.azimuth += dAzimuth;
    cam.elevation = std::clamp(cam.elevation + dElevation,
                               -1.5f * kDegToRad * 89.0f,
                               1.5f * kDegToRad * 89.0f);
}

// Zooms an orbit camera in/out by adjusting the radius (clamped to a
// positive minimum so the eye never reaches the target).
inline void orbitZoom(Camera& cam, float deltaRadius) {
    cam.radius = std::max(0.1f, cam.radius + deltaRadius);
}

// Builds a Transform oriented for first-person viewing from a yaw/pitch
// (radians). The camera looks down -Z, so yaw rotates around Y and pitch
// around the local X. Useful for first-person controls that drive a
// camera entity's rotation directly.
inline Transform firstPersonTransform(const Vec3& position,
                                      float yaw, float pitch) {
    Transform t;
    t.position = position;
    // Compose yaw (around Y) then pitch (around local X).
    Quat yawQ = Quat::fromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), yaw);
    Quat pitchQ = Quat::fromAxisAngle(Vec3(1.0f, 0.0f, 0.0f), pitch);
    t.rotation = yawQ * pitchQ;
    return t;
}

} // namespace fm
