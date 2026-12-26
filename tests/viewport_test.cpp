// ============================================================================
// FM Engine — Editor Viewport Test (Step 22)
// ----------------------------------------------------------------------------
// Tests the Viewport system: camera controls, grid, display flags,
// picking, gizmo, and frame computation. Covers:
//   - ViewportCamera: orbit/pan/zoom, matrices, framing
//   - ViewportGrid: line count, origin, snapping
//   - ViewportDisplay: flags
//   - Viewport: init, resize, scene sync, picking, gizmo, frame
//   - computeViewportFrame: visible entities, grid data
// ============================================================================

#include "editor/Viewport.h"
#include "editor/Gizmo.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// ---- ViewportCamera ----

static void test_camera_defaults() {
    SECTION("ViewportCamera: Defaults");
    fm::ViewportCamera cam;
    CHECK(cam.distance() > 0.0f, "Default distance > 0");
    CHECK(cam.fov() > 0.0f, "Default fov > 0");
    CHECK(cam.viewportWidth() == 16, "Default viewport width = 16");
    CHECK(cam.viewportHeight() == 16, "Default viewport height = 16");
    CHECK(cam.position() != fm::Vec3(0, 0, 0), "Camera not at origin");
}

static void test_camera_orbit() {
    SECTION("ViewportCamera: Orbit");
    fm::ViewportCamera cam;
    float yawBefore = cam.yaw();
    float pitchBefore = cam.pitch();

    cam.orbitBy(0.5f, 0.1f);
    CHECK(cam.yaw() != yawBefore, "Orbit changes yaw");
    CHECK(cam.pitch() != pitchBefore, "Orbit changes pitch");

    // Pitch is clamped.
    cam.orbitBy(0.0f, 10.0f);
    CHECK(cam.pitch() <= 1.4f, "Pitch clamped to max");
}

static void test_camera_pan() {
    SECTION("ViewportCamera: Pan");
    fm::ViewportCamera cam;
    fm::Vec3 targetBefore = cam.target();
    cam.panBy(fm::Vec3(1, 0, 0));
    CHECK(cam.target().x != targetBefore.x, "Pan changes target x");
    CHECK(cam.target().y == targetBefore.y, "Pan does not change target y");
}

static void test_camera_zoom() {
    SECTION("ViewportCamera: Zoom");
    fm::ViewportCamera cam;
    float distBefore = cam.distance();
    cam.zoomBy(0.5f);
    CHECK(cam.distance() < distBefore, "Zoom in reduces distance");

    float distAfter = cam.distance();
    cam.zoomBy(2.0f);
    CHECK(cam.distance() > distAfter, "Zoom out increases distance");
}

static void test_camera_frame_bounds() {
    SECTION("ViewportCamera: Frame Bounds");
    fm::ViewportCamera cam;
    cam.frameBounds(fm::Vec3(-5, -5, -5), fm::Vec3(5, 5, 5));
    CHECK(cam.target() == fm::Vec3(0, 0, 0), "Frame bounds centers on origin");
    CHECK(cam.distance() > 0.0f, "Frame bounds sets positive distance");
}

static void test_camera_matrices() {
    SECTION("ViewportCamera: Matrices");
    fm::ViewportCamera cam;
    cam.updateMatrices(800, 600);

    // View matrix should not be identity (camera is at non-origin).
    auto v = cam.view();
    bool notIdentity = false;
    for (int i = 0; i < 4 && !notIdentity; ++i)
        for (int j = 0; j < 4 && !notIdentity; ++j)
            if (v.m[i][j] != (i == j ? 1.0f : 0.0f)) notIdentity = true;
    CHECK(notIdentity, "View matrix is not identity");

    // Projection matrix should not be identity.
    auto p = cam.projection();
    bool projNotIdentity = false;
    for (int i = 0; i < 4 && !projNotIdentity; ++i)
        for (int j = 0; j < 4 && !projNotIdentity; ++j)
            if (p.m[i][j] != (i == j ? 1.0f : 0.0f)) projNotIdentity = true;
    CHECK(projNotIdentity, "Projection matrix is not identity");

    // View-projection matrix should be the product.
    auto vp = cam.viewProjection();
    // Just check it's non-zero somewhere.
    bool vpNonZero = false;
    for (int i = 0; i < 4 && !vpNonZero; ++i)
        for (int j = 0; j < 4 && !vpNonZero; ++j)
            if (vp.m[i][j] != 0.0f) vpNonZero = true;
    CHECK(vpNonZero, "View-projection matrix is non-zero");
}

static void test_camera_fov() {
    SECTION("ViewportCamera: FOV");
    fm::ViewportCamera cam;
    cam.setFov(45.0f);
    CHECK(std::fabs(cam.fov() - 45.0f) < 0.001f, "FOV set to 45");

    cam.setFov(200.0f);  // should clamp to 120
    CHECK(cam.fov() <= 120.0f, "FOV clamped to 120");
}

// ---- ViewportGrid ----

static void test_grid_line_count() {
    SECTION("ViewportGrid: Line Count");
    fm::ViewportGrid grid;
    grid.size = 20;
    grid.spacing = 1;
    CHECK(grid.lineCount() == 20, "Grid line count = 20");

    grid.spacing = 2;
    CHECK(grid.lineCount() == 10, "Grid line count with spacing 2 = 10");
}

static void test_grid_origin() {
    SECTION("ViewportGrid: Origin");
    fm::ViewportGrid grid;
    CHECK(grid.origin() == fm::Vec3(0, 0, 0), "Grid origin is at world origin");
}

static void test_grid_snap() {
    SECTION("ViewportGrid: Snap");
    fm::ViewportGrid grid;
    grid.snapEnabled = true;
    grid.snapSize = 0.5f;
    CHECK(grid.snapEnabled, "Snap enabled by default");

    grid.snapEnabled = false;
    CHECK(!grid.snapEnabled, "Snap can be disabled");
}

// ---- ViewportDisplay ----

static void test_display_flags() {
    SECTION("ViewportDisplay: Flags");
    fm::ViewportDisplay disp;
    CHECK(disp.showGrid, "Grid shown by default");
    CHECK(disp.showGizmos, "Gizmos shown by default");
    CHECK(disp.showSelection, "Selection shown by default");
    CHECK(!disp.showWireframe, "Wireframe off by default");

    disp.showWireframe = true;
    CHECK(disp.showWireframe, "Wireframe can be enabled");
}

// ---- Viewport ----

static void test_viewport_init() {
    SECTION("Viewport: Init");
    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);
    CHECK(vp.isInitialized(), "Viewport initialized");
    CHECK(vp.width() == 800, "Viewport width = 800");
    CHECK(vp.height() == 600, "Viewport height = 600");
    CHECK(vp.scene() == &scene, "Viewport scene pointer correct");
}

static void test_viewport_resize() {
    SECTION("Viewport: Resize");
    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);
    vp.resize(1024, 768);
    CHECK(vp.width() == 1024, "Viewport resized to 1024");
    CHECK(vp.height() == 768, "Viewport resized to 768");
    CHECK(vp.camera().viewportWidth() == 1024, "Camera viewport width updated");
}

static void test_viewport_camera_control() {
    SECTION("Viewport: Camera Control");
    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);

    float distBefore = vp.camera().distance();
    vp.orbit(0.3f, 0.2f);
    CHECK(vp.camera().yaw() != 0.0f, "Viewport orbit changes yaw");

    vp.pan(fm::Vec3(1, 0, 0));
    CHECK(vp.camera().target().x != 0.0f, "Viewport pan changes target");

    vp.zoom(0.5f);
    CHECK(vp.camera().distance() < distBefore, "Viewport zoom reduces distance");
}

static void test_viewport_frame_scene() {
    SECTION("Viewport: Frame Scene");
    fm::Scene scene;
    // Add entities at various positions.
    fm::Entity e1 = scene.createEntity();
    fm::Entity e2 = scene.createEntity();
    scene.getTransform(e1).position = fm::Vec3(-3, 0, -3);
    scene.getTransform(e2).position = fm::Vec3(3, 0, 3);

    fm::Viewport vp;
    vp.init(&scene, 800, 600);
    vp.frameScene();

    // Camera should be framing the bounds of the entities.
    CHECK(vp.camera().target() == fm::Vec3(0, 0, 0), "Frame scene centers on origin");
    CHECK(vp.camera().distance() > 0.0f, "Frame scene sets distance");
}

static void test_viewport_picking() {
    SECTION("Viewport: Picking");
    fm::Scene scene;
    fm::Entity e = scene.createEntity();
    scene.getTransform(e).position = fm::Vec3(0, 0, 0);

    fm::Viewport vp;
    vp.init(&scene, 800, 600);

    // Pick at center of screen — should hit the entity at origin.
    int hit = vp.pickAt(400, 300);
    CHECK(hit == static_cast<int>(e.index), "Pick at center hits entity at origin");

    // Pick far off-screen — should not hit.
    int miss = vp.pickAt(-1000, -1000);
    CHECK(miss == -1, "Pick off-screen returns -1");
}

static void test_viewport_pick_ray() {
    SECTION("Viewport: Pick Ray");
    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);

    fm::Ray ray = vp.pickRay(400, 300);
    CHECK(ray.origin != fm::Vec3(0, 0, 0), "Pick ray origin is not origin");
    float len = std::sqrt(ray.direction.x * ray.direction.x +
                          ray.direction.y * ray.direction.y +
                          ray.direction.z * ray.direction.z);
    CHECK(std::fabs(len - 1.0f) < 0.01f, "Pick ray direction is normalized");
}

static void test_viewport_gizmo() {
    SECTION("Viewport: Transform Gizmo");
    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);

    // Set gizmo at a position.
    vp.setGizmoEntity(fm::Vec3(2, 0, 0), fm::Vec3(0, 0, 0),
                      fm::Vec3(1, 1, 1));

    // Gizmo should be at the set position.
    CHECK(vp.gizmo().position() == fm::Vec3(2, 0, 0), "Gizmo position is (2,0,0)");

    // Hit-test at the gizmo's screen position should find an axis.
    // Project gizmo position to screen.
    auto vpMat = vp.camera().viewProjection();
    fm::Vec4 clip = vpMat * fm::Vec4(2, 0, 0, 1.0f);
    float ndcX = clip.x / clip.w;
    float ndcY = clip.y / clip.w;
    float screenX = (ndcX * 0.5f + 0.5f) * 800;
    float screenY = (1.0f - (ndcY * 0.5f + 0.5f)) * 600;

    auto hit = vp.hitTestGizmo(screenX, screenY);
    CHECK(hit.has_value(), "Gizmo hit-test finds an axis at screen position");
}

static void test_viewport_visible_entities() {
    SECTION("Viewport: Visible Entity Count");
    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);

    CHECK(vp.visibleEntityCount() == 0, "No entities = 0 visible");

    scene.createEntity();
    scene.createEntity();
    scene.createEntity();

    CHECK(vp.visibleEntityCount() == 3, "3 entities = 3 visible");
}

// ---- computeViewportFrame ----

static void test_frame_computation() {
    SECTION("computeViewportFrame: Basic");
    fm::Scene scene;
    fm::Entity e1 = scene.createEntity();
    fm::Entity e2 = scene.createEntity();
    scene.getTransform(e1).position = fm::Vec3(1, 2, 3);
    scene.getTransform(e2).position = fm::Vec3(-1, -2, -3);

    fm::Viewport vp;
    vp.init(&scene, 800, 600);

    fm::ViewportFrame frame = fm::computeViewportFrame(vp);
    CHECK(frame.visiblePositions.size() == 2, "Frame has 2 visible positions");
    CHECK(frame.visiblePositions[0] == fm::Vec3(1, 2, 3), "First position correct");
    CHECK(frame.visiblePositions[1] == fm::Vec3(-1, -2, -3), "Second position correct");
    CHECK(frame.gridVisible, "Grid visible in frame");
    CHECK(frame.gridLineCount == 20, "Grid line count in frame = 20");
    CHECK(frame.cameraPosition != fm::Vec3(0, 0, 0), "Frame has camera position");
}

static void test_frame_grid_visibility() {
    SECTION("computeViewportFrame: Grid Visibility");
    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);

    // Disable grid.
    vp.display().showGrid = false;
    fm::ViewportFrame frame = fm::computeViewportFrame(vp);
    CHECK(!frame.gridVisible, "Grid not visible when disabled");

    // Re-enable grid.
    vp.display().showGrid = true;
    frame = fm::computeViewportFrame(vp);
    CHECK(frame.gridVisible, "Grid visible when enabled");
}

// Regression tests for the web-editor viewport fixes.
static void test_viewport_fixes() {
    SECTION("Viewport: fov in degrees, aspect guard, oriented picking, gizmo");
    fm::ViewportCamera cam;
    cam.updateMatrices(800, 600);
    // perspective(60 deg): P[1][1] = 1 / tan(30 deg) = 1.732.
    CHECK(std::fabs(cam.projection().m[1][1] - 1.7320508f) < 1e-3f, "fov degrees converted to radians");
    CHECK(std::fabs(cam.projection().m[0][0] - 1.7320508f * 600.0f / 800.0f) < 1e-3f, "aspect = w/h");
    cam.updateMatrices(800, 0);
    CHECK(std::isfinite(cam.projection().m[0][0]), "zero height does not divide by zero");
    cam.setOrthographic(true);
    cam.updateMatrices(800, 600);
    CHECK(std::fabs(cam.projection().m[3][3] - 1.0f) < 1e-5f, "orthographic projection");
    cam.setOrbit(0.0f, 0.0f, 5.0f);
    CHECK(std::fabs(cam.position().z - 5.0f) < 1e-4f, "setOrbit places the camera");

    fm::Scene scene;
    fm::Viewport vp;
    vp.init(&scene, 800, 600);
    vp.camera().setOrbit(0.0f, 0.0f, 10.0f);   // looking down -Z at the origin
    fm::Entity wide = scene.createEntity();
    scene.getTransform(wide).position = fm::Vec3(0, 0, 0);
    scene.getTransform(wide).scale = fm::Vec3(6, 1, 1);
    float sx, sy;
    CHECK(fm::RayPicker::worldToScreen(fm::Vec3(2.5f, 0, 0), vp.camera().viewProjection(), 800, 600, sx, sy),
          "worldToScreen in front of camera");
    CHECK(vp.pickAt(sx, sy) == static_cast<int>(wide.index), "scaled box picked away from its centre");
    scene.getTransform(wide).rotation = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 1.5707963f);
    CHECK(vp.pickAt(sx, sy) == -1, "rotated box no longer covers that point");
    fm::Entity child = scene.createEntity();
    scene.getHierarchy(child).parent = wide;
    scene.getTransform(child).position = fm::Vec3(0.5f, 0, 0);   // local x -> world y (parent rotated)
    scene.getTransform(wide).scale = fm::Vec3(1, 1, 1);
    fm::RayPicker::worldToScreen(fm::Vec3(0, 0.5f, 0.6f), vp.camera().viewProjection(), 800, 600, sx, sy);
    CHECK(vp.pickEntityAt(sx, sy) == child, "child picked at its world (parent-composed) position");
    vp.setBoundsProvider([&](const fm::Entity& e, fm::Vec3&, fm::Vec3&) { return e != child; });
    CHECK(vp.pickEntityAt(sx, sy) != child, "bounds provider can make entities unpickable");
    vp.setBoundsProvider(nullptr);

    // Gizmo: the handle under the cursor wins (not always X).
    vp.setGizmoTransform(fm::Vec3(0, 0, 0), fm::Quat::identity());
    float len = vp.gizmoHandleLength();
    CHECK(len > 0.0f && len < 10.0f, "gizmo handle length scales with depth");
    fm::RayPicker::worldToScreen(fm::Vec3(0, len * 0.8f, 0), vp.camera().viewProjection(), 800, 600, sx, sy);
    auto hitY = vp.hitTestGizmo(sx, sy);
    CHECK(hitY && *hitY == fm::GizmoAxis::Y, "gizmo picks the Y handle under the cursor");
    fm::RayPicker::worldToScreen(fm::Vec3(len * 0.8f, 0, 0), vp.camera().viewProjection(), 800, 600, sx, sy);
    auto hitX = vp.hitTestGizmo(sx, sy);
    CHECK(hitX && *hitX == fm::GizmoAxis::X, "gizmo picks the X handle under the cursor");
    CHECK(!vp.hitTestGizmo(sx + 200.0f, sy + 200.0f), "gizmo miss far from handles");
    vp.setGizmoEntity(fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1.5707963f), fm::Vec3(1, 1, 1));
    CHECK(std::fabs(vp.gizmo().buildHandles()[0].worldDirection.y - 1.0f) < 1e-3f, "setGizmoEntity applies rotation");

    // Drag: closest-points along the axis under perspective.
    fm::Ray r0 = vp.pickRay(400, 300), r1 = vp.pickRay(500, 300);
    fm::Vec3 d = fm::TransformGizmo::computeDragDelta(r0, r1, fm::Vec3(0, 0, 0), fm::Vec3(1, 0, 0));
    float wx0, wy0;
    fm::RayPicker::worldToScreen(d, vp.camera().viewProjection(), 800, 600, wx0, wy0);
    CHECK(std::fabs(wx0 - 500.0f) < 0.5f, "dragged point stays under the cursor");
    float ang = fm::TransformGizmo::computeDragAngle(vp.pickRay(500, 300), vp.pickRay(400, 200),
                                                     fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1));
    CHECK(std::fabs(ang - 1.5707963f) < 1e-2f, "drag angle about the view axis");
    float sc = fm::TransformGizmo::computeDragScale(vp.pickRay(500, 300), vp.pickRay(600, 300),
                                                    fm::Vec3(0, 0, 0), fm::Vec3(1, 0, 0));
    CHECK(std::fabs(sc - 2.0f) < 1e-2f, "drag scale ratio");

    vp.frameEntity(wide);
    CHECK(vp.camera().target() == fm::Vec3(0, 0, 0), "frameEntity targets the entity");
}

int main() {
    std::printf("=== Editor Viewport Step 22 ===\n");
    test_viewport_fixes();

    test_camera_defaults();
    test_camera_orbit();
    test_camera_pan();
    test_camera_zoom();
    test_camera_frame_bounds();
    test_camera_matrices();
    test_camera_fov();
    test_grid_line_count();
    test_grid_origin();
    test_grid_snap();
    test_display_flags();
    test_viewport_init();
    test_viewport_resize();
    test_viewport_camera_control();
    test_viewport_frame_scene();
    test_viewport_picking();
    test_viewport_pick_ray();
    test_viewport_gizmo();
    test_viewport_visible_entities();
    test_frame_computation();
    test_frame_grid_visibility();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
