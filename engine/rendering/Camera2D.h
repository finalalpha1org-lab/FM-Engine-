// ============================================================================
// FM Engine — Camera2D (ported from Godot's scene/2d/camera_2d.h)
// ----------------------------------------------------------------------------
// A 2D camera with follow, smoothing, zoom, rotation, and shake.
// Ported from Godot's `Camera2D` class (MIT licensed).
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cmath>

namespace fm {

class Camera2D {
public:
    Camera2D() = default;

    // The world-space point the camera is centered on.
    Vec2 position{0.0f, 0.0f};

    // Zoom factor (1.0 = no zoom, 0.5 = 2x zoom in, 2.0 = 0.5x zoom out).
    Vec2 zoom{1.0f, 1.0f};

    // Rotation in radians.
    float rotation = 0.0f;

    // ---- Follow (smooth tracking of a target) ----
    bool followEnabled = false;
    Vec2 followTarget{0.0f, 0.0f};
    Vec2 followOffset{0.0f, 0.0f};
    float followSmoothing = 8.0f;  // higher = snappier
    float followMaxSpeed = 1000.0f;

    // ---- Smoothing (inertial drag) ----
    bool smoothingEnabled = true;
    float smoothingSpeed = 5.0f;
    Vec2 dragging{0.0f, 0.0f};      // accumulated drag velocity

    // ---- Boundaries (optional) ----
    bool useBoundaries = false;
    Vec2 boundsMin{-10000.0f, -10000.0f};
    Vec2 boundsMax{10000.0f, 10000.0f};

    // ---- Shake ----
    bool shakeEnabled = false;
    float shakeAmplitude = 0.0f;
    float shakeFrequency = 10.0f;
    float shakeTime = 0.0f;
    float shakeMaxTime = 0.0f;
    float shakeOffsetX = 0.0f;
    float shakeOffsetY = 0.0f;

    // ---- Unculled viewport size (for boundary clamping) ----
    Vec2 viewportSize{800.0f, 600.0f};

    // ---- Shake control ----
    void shake(float amplitude, float frequency, float duration) {
        shakeEnabled = true;
        shakeAmplitude = amplitude;
        shakeFrequency = frequency;
        shakeTime = 0.0f;
        shakeMaxTime = duration;
    }

    void stop_shake() {
        shakeEnabled = false;
        shakeTime = 0.0f;
        shakeOffsetX = 0.0f;
        shakeOffsetY = 0.0f;
    }

    // ---- Update (call from the game loop) ----
    void update(float dt) {
        // Smooth follow.
        if (followEnabled) {
            Vec2 targetPos = followTarget + followOffset;
            if (followSmoothing > 0.0f && followSmoothing != 1.0f) {
                // Exponential smoothing.
                float t = 1.0f - std::exp(-followSmoothing * dt);
                position = lerp(position, targetPos, t);
            } else {
                position = targetPos;
            }
        }

        // Inertial smoothing (drag).
        if (smoothingEnabled) {
            position = position + dragging;
            dragging = dragging * (1.0f - smoothingSpeed * dt);
            if (std::fabs(dragging.x) < 0.001f) dragging.x = 0.0f;
            if (std::fabs(dragging.y) < 0.001f) dragging.y = 0.0f;
        }

        // Boundary clamping.
        if (useBoundaries && zoom.x > 0.0f && zoom.y > 0.0f) {
            float halfW = (viewportSize.x / 2.0f) / zoom.x;
            float halfH = (viewportSize.y / 2.0f) / zoom.y;
            position.x = clamp(position.x, boundsMin.x + halfW,
                               boundsMax.x - halfW);
            position.y = clamp(position.y, boundsMin.y + halfH,
                               boundsMax.y - halfH);
        }

        // Shake.
        if (shakeEnabled && shakeTime < shakeMaxTime) {
            shakeTime += dt;
            float progress = shakeTime / shakeMaxTime;
            // Decay amplitude over time.
            float amp = shakeAmplitude * (1.0f - progress);
            shakeOffsetX = std::sin(shakeTime * shakeFrequency) * amp;
            shakeOffsetY = std::cos(shakeTime * shakeFrequency * 1.3f) * amp;
            if (shakeTime >= shakeMaxTime) {
                shakeEnabled = false;
                shakeOffsetX = 0.0f;
                shakeOffsetY = 0.0f;
            }
        }
    }

    // Apply a drag impulse (e.g., from mouse movement).
    void add_drag(const Vec2& delta) {
        dragging = dragging + delta;
    }

    // ---- Transform: world → screen ----
    Vec2 world_to_screen(const Vec2& worldPos) const {
        Vec2 delta = worldPos - position;
        Vec2 rotated = rotate2(delta, rotation);
        return Vec2(
            viewportSize.x / 2.0f +
            rotated.x / zoom.x + shakeOffsetX,
            viewportSize.y / 2.0f +
            rotated.y / zoom.y + shakeOffsetY);
    }

    // ---- Transform: screen → world ----
    Vec2 screen_to_world(const Vec2& screenPos) const {
        Vec2 centered = Vec2(
            screenPos.x - viewportSize.x / 2.0f - shakeOffsetX,
            screenPos.y - viewportSize.y / 2.0f - shakeOffsetY);
        Vec2 unzoomed = Vec2(centered.x * zoom.x, centered.y * zoom.y);
        Vec2 rotated = rotate2(unzoomed, -rotation);
        return position + rotated;
    }

    // The visible world-space rectangle.
    Vec2 get_visible_rect_min() const {
        float halfW = (viewportSize.x / 2.0f) / zoom.x;
        float halfH = (viewportSize.y / 2.0f) / zoom.y;
        return position + Vec2(-halfW, -halfH);
    }

    Vec2 get_visible_rect_max() const {
        float halfW = (viewportSize.x / 2.0f) / zoom.x;
        float halfH = (viewportSize.y / 2.0f) / zoom.y;
        return position + Vec2(halfW, halfH);
    }
};

} // namespace fm
