// ============================================================================
// FM Engine — Editor: Viewport (Step 22)
// ----------------------------------------------------------------------------
// A rendering viewport for the FM Studio editor. Displays the scene in a
// 3D view with camera controls, grid, gizmo rendering, and selection
// highlighting. The viewport syncs with the Scene/ECS system and shared/
// scene format.
//
//   Viewport      — the viewport state: camera, viewport dimensions,
//                   grid settings, display flags, picking ray.
//   ViewportCamera — camera control: orbit, pan, zoom, with view/projection
//                   matrices for rendering and picking.
//   ViewportGrid  — grid rendering: size, spacing, color, snapping.
//   ViewportPicker — screen-to-world ray picking against scene entities.
//   ViewportFrame — a single frame: computes view-projection, collects
//                   visible entities, and produces draw commands.
//
// This is the editor-side viewport. It does not render to a real GPU
// (the RHI backend handles that); instead it computes the camera
// transforms, visibility culling, and picking data that the renderer
// uses to draw the scene.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../ecs/Camera.h"
#include "../ecs/Scene.h"
#include "../ecs/Transform.h"
#include "Gizmo.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Viewport camera — orbit/pan/zoom controls
// ============================================================================

// A camera controller for the editor viewport. Supports orbit (rotate
// around a target), pan (move the target), and zoom (dolly the camera
// distance). Maintains the view matrix, projection matrix, and
// view-projection matrix for rendering and picking.
class ViewportCamera {
public:
    ViewportCamera() {
        // Default: looking at origin from a 3/4 angle.
        target_ = Vec3(0, 0, 0);
        distance_ = 10.0f;
        pitch_ = 0.5f;  // radians from horizontal
        yaw_ = 0.7f;    // radians around Y
        fov_ = 60.0f;
        near_ = 0.1f;
        far_ = 1000.0f;
        updateMatrices(16, 16);
    }

    // Updates the view and projection matrices for the given viewport size.
    void updateMatrices(int viewportWidth, int viewportHeight) {
        viewportWidth_ = viewportWidth;
        viewportHeight_ = viewportHeight;

        // Compute camera position from orbit parameters.
        float cosPitch = std::cos(pitch_);
        float sinPitch = std::sin(pitch_);
        float cosYaw = std::cos(yaw_);
        float sinYaw = std::sin(yaw_);

        position_ = target_ + Vec3(
            distance_ * cosPitch * sinYaw,
            distance_ * sinPitch,
            distance_ * cosPitch * cosYaw
        );

        // Build view matrix.
        view_ = Mat4::lookAt(position_, target_, Vec3(0, 1, 0));

        // Build projection matrix.
        float aspect = viewportWidth > 0
            ? static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight)
            : 1.0f;
        projection_ = Mat4::perspective(fov_, aspect, near_, far_);

        // View-projection matrix for rendering and picking.
        vp_ = projection_ * view_;
    }

    // ---- Orbit controls ----

    void orbitBy(float deltaYaw, float deltaPitch) {
        yaw_ += deltaYaw;
        pitch_ = std::clamp(pitch_ + deltaPitch, -1.4f, 1.4f);
        updateMatrices(viewportWidth_, viewportHeight_);
    }

    void panBy(Vec3 delta) {
        target_ += delta;
        updateMatrices(viewportWidth_, viewportHeight_);
    }

    void zoomBy(float factor) {
        distance_ = std::clamp(distance_ * factor, 0.1f, 10000.0f);
        updateMatrices(viewportWidth_, viewportHeight_);
    }

    // Sets the target (the point the camera orbits around).
    void setTarget(const Vec3& target) {
        target_ = target;
        updateMatrices(viewportWidth_, viewportHeight_);
    }

    // Frames the camera to show a bounding box (fit all in view).
    void frameBounds(const Vec3& min, const Vec3& max) {
        Vec3 center = (min + max) * 0.5f;
        Vec3 extents = (max - min) * 0.5f;
        float radius = std::sqrt(extents.x * extents.x +
                                 extents.y * extents.y +
                                 extents.z * extents.z);
        target_ = center;
        distance_ = std::max(radius * 2.0f, 1.0f);
        updateMatrices(viewportWidth_, viewportHeight_);
    }

    // ---- Accessors ----

    const Vec3& position() const { return position_; }
    const Vec3& target() const { return target_; }
    float distance() const { return distance_; }
    float pitch() const { return pitch_; }
    float yaw() const { return yaw_; }
    float fov() const { return fov_; }

    const Mat4& view() const { return view_; }
    const Mat4& projection() const { return projection_; }
    const Mat4& viewProjection() const { return vp_; }

    int viewportWidth() const { return viewportWidth_; }
    int viewportHeight() const { return viewportHeight_; }

    void setFov(float fov) {
        fov_ = std::clamp(fov, 10.0f, 120.0f);
        updateMatrices(viewportWidth_, viewportHeight_);
    }

    void setNear(float near) { near_ = near; updateMatrices(viewportWidth_, viewportHeight_); }
    void setFar(float far) { far_ = far; updateMatrices(viewportWidth_, viewportHeight_); }

private:
    Vec3 position_ = {0, 0, 10};
    Vec3 target_ = {0, 0, 0};
    float distance_ = 10.0f;
    float pitch_ = 0.5f;
    float yaw_ = 0.7f;
    float fov_ = 60.0f;
    float near_ = 0.1f;
    float far_ = 1000.0f;
    Mat4 view_ = Mat4::identity();
    Mat4 projection_ = Mat4::identity();
    Mat4 vp_ = Mat4::identity();
    int viewportWidth_ = 16;
    int viewportHeight_ = 16;
};

// ============================================================================
// Viewport grid
// ============================================================================

// Grid rendering settings for the viewport floor.
struct ViewportGrid {
    bool enabled = true;
    int size = 20;              // grid extent in world units (half-size)
    int spacing = 1;            // spacing between grid lines
    Vec3 color = {0.3f, 0.3f, 0.3f};
    Vec3 majorColor = {0.5f, 0.5f, 0.5f};  // every 5 lines
    bool snapEnabled = true;
    float snapSize = 1.0f;      // snap size in world units

    // Returns the number of grid lines along one axis.
    int lineCount() const { return size / spacing; }

    // Returns the world position of the grid center.
    Vec3 origin() const { return Vec3(0, 0, 0); }
};

// ============================================================================
// Viewport display flags
// ============================================================================

struct ViewportDisplay {
    bool showGrid = true;
    bool showAxes = true;
    bool showGizmos = true;
    bool showSelection = true;
    bool showWireframe = false;
    bool showSkybox = true;
    bool showLights = true;
};

// ============================================================================
// Viewport
// ============================================================================

// A rendering viewport for the editor. Holds the camera, display flags,
// grid settings, and provides frame computation, picking, and camera
// control. Syncs with the Scene/ECS system.
class Viewport {
public:
    Viewport() = default;

    // Initializes the viewport with a scene reference and initial size.
    void init(Scene* scene, int width = 800, int height = 600) {
        scene_ = scene;
        resize(width, height);
    }

    // Resizes the viewport and updates the camera matrices.
    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        camera_.updateMatrices(width, height);
    }

    // ---- Camera control ----

    ViewportCamera& camera() { return camera_; }
    const ViewportCamera& camera() const { return camera_; }

    void orbit(float deltaYaw, float deltaPitch) {
        camera_.orbitBy(deltaYaw, deltaPitch);
    }

    void pan(Vec3 delta) {
        camera_.panBy(delta);
    }

    void zoom(float factor) {
        camera_.zoomBy(factor);
    }

    // Frames the camera to show all entities in the scene.
    void frameScene() {
        if (!scene_) return;
        Vec3 min(1e9f, 1e9f, 1e9f);
        Vec3 max(-1e9f, -1e9f, -1e9f);
        bool hasEntities = false;
        scene_->forEachEntity([&](const Entity&, const Transform& t) {
            hasEntities = true;
            min = Vec3(std::min(min.x, t.position.x),
                       std::min(min.y, t.position.y),
                       std::min(min.z, t.position.z));
            max = Vec3(std::max(max.x, t.position.x),
                       std::max(max.y, t.position.y),
                       std::max(max.z, t.position.z));
        });
        if (hasEntities)
            camera_.frameBounds(min, max);
    }

    // ---- Display settings ----

    ViewportDisplay& display() { return display_; }
    const ViewportDisplay& display() const { return display_; }

    ViewportGrid& grid() { return grid_; }
    const ViewportGrid& grid() const { return grid_; }

    // ---- Scene picking ----

    // Picks an entity at the given screen position. Returns the entity
    // index or -1 if nothing was hit. Uses ray-AABB intersection against
    // each entity's bounding box (simplified as a point-based hit).
    int pickAt(float screenX, float screenY) {
        if (!scene_) return -1;
        Ray ray = RayPicker::screenToRay(screenX, screenY,
                                         width_, height_,
                                         camera_.viewProjection());
        int best = -1;
        float bestT = 1e9f;
        int idx = 0;
        scene_->forEachEntity([&](const Entity& entity,
                                  const Transform& t) {
            // Use a small AABB at the entity's position.
            AABB box;
            box.min = t.position - Vec3(0.5f, 0.5f, 0.5f);
            box.max = t.position + Vec3(0.5f, 0.5f, 0.5f);
            auto hit = RayPicker::rayAABB(ray, box);
            if (hit && *hit < bestT) {
                bestT = *hit;
                best = static_cast<int>(entity.index);
            }
            ++idx;
        });
        return best;
    }

    // Returns the picking ray at the given screen position.
    Ray pickRay(float screenX, float screenY) const {
        return RayPicker::screenToRay(screenX, screenY,
                                      width_, height_,
                                      camera_.viewProjection());
    }

    // ---- Transform gizmo ----

    // Returns the transform gizmo for the selected entity.
    // If no entity is selected, returns a gizmo at the camera target.
    TransformGizmo& gizmo() { return gizmo_; }
    const TransformGizmo& gizmo() const { return gizmo_; }

    // Sets the gizmo to control the given entity's transform.
    void setGizmoEntity(const Vec3& position, const Vec3& rotation,
                        const Vec3& scale) {
        gizmo_.setPosition(position);
    }

    // Hit-tests the gizmo at a screen position. Returns the axis hit
    // or nullopt if no handle was hit.
    std::optional<GizmoAxis> hitTestGizmo(float screenX, float screenY) {
        Vec3 ndc(
            screenX / camera_.viewportWidth() * 2.0f - 1.0f,
            1.0f - screenY / camera_.viewportHeight() * 2.0f,
            0.0f);
        return gizmo_.hitTest(ndc, camera_.viewProjection(), 8.0f, 1.0f);
    }

    // ---- Frame computation ----

    // Computes a viewport frame: camera matrices, visible entities,
    // and picking ray. Returns the view-projection matrix.
    Mat4 computeFrame() {
        camera_.updateMatrices(width_, height_);
        return camera_.viewProjection();
    }

    // Returns the visible entity count (all entities in the scene
    // are considered visible; culling is done by the renderer).
    int visibleEntityCount() const {
        if (!scene_) return 0;
        int count = 0;
        scene_->forEachEntity([&](const Entity&, const Transform&) {
            ++count;
        });
        return count;
    }

    // ---- Accessors ----

    int width() const { return width_; }
    int height() const { return height_; }
    Scene* scene() const { return scene_; }
    bool isInitialized() const { return scene_ != nullptr; }

private:
    Scene* scene_ = nullptr;
    int width_ = 800;
    int height_ = 600;
    ViewportCamera camera_;
    ViewportDisplay display_;
    ViewportGrid grid_;
    TransformGizmo gizmo_;
};

// ============================================================================
// Viewport frame — per-frame rendering data
// ============================================================================

// Collects the data needed to render a single viewport frame:
// camera matrices, visible entities, grid data, and gizmo state.
struct ViewportFrame {
    Mat4 viewProjection;
    Vec3 cameraPosition;
    Vec3 cameraTarget;
    std::vector<Vec3> visiblePositions;
    std::vector<Vec3> visibleScales;
    bool gridVisible;
    Vec3 gridOrigin;
    int gridLineCount;

    ViewportFrame() :
        viewProjection(Mat4::identity()),
        cameraPosition(0, 0, 0),
        cameraTarget(0, 0, 0),
        gridVisible(false),
        gridOrigin(0, 0, 0),
        gridLineCount(0) {}
};

// Computes a viewport frame from the current viewport state.
inline ViewportFrame computeViewportFrame(const Viewport& vp) {
    ViewportFrame frame;
    frame.viewProjection = vp.camera().viewProjection();
    frame.cameraPosition = vp.camera().position();
    frame.cameraTarget = vp.camera().target();
    frame.gridVisible = vp.display().showGrid && vp.grid().enabled;
    frame.gridOrigin = vp.grid().origin();
    frame.gridLineCount = vp.grid().lineCount();

    if (vp.scene()) {
        vp.scene()->forEachEntity([&](const Entity&, const Transform& t) {
            frame.visiblePositions.push_back(t.position);
            frame.visibleScales.push_back(t.scale);
        });
    }
    return frame;
}

} // namespace fm
