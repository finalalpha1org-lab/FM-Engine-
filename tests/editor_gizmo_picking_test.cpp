// ============================================================================
// FM Engine — Editor Gizmos & Viewport Picking Test (Step 22a)
// ----------------------------------------------------------------------------
// Tests RayPicker (screen-to-ray unproject, ray-AABB intersection, picking),
// GizmoHandle (projection, hit-testing), and TransformGizmo (handle building,
// hit-testing, drag delta computation, axis snapping).
// ============================================================================

#include "editor/Gizmo.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace fm;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

int main() {
    std::printf("=== Editor Gizmos & Picking 22a ===\n");

    // ---- Ray unprojection ----
    SECTION("Ray Unprojection");

    // Identity view-projection: world == clip space.
    fm::Mat4 identityVP = fm::Mat4::identity();

    // Center of a 800x600 viewport → NDC (0, 0) → world (0, 0, 0) at z=0.5.
    Ray centerRay = fm::RayPicker::screenToRay(400, 300, 800, 600, identityVP);
    CHECK(std::abs(centerRay.origin.x) < 0.001f, "Center ray origin.x ≈ 0");
    CHECK(std::abs(centerRay.origin.y) < 0.001f, "Center ray origin.y ≈ 0");
    CHECK(centerRay.direction.length() > 0.9f, "Center ray direction is normalized");

    // Top-left corner → NDC (-1, +1).
    Ray tlRay = fm::RayPicker::screenToRay(0, 0, 800, 600, identityVP);
    CHECK(tlRay.origin.x < -0.5f, "Top-left ray origin.x < -0.5");
    CHECK(tlRay.origin.y > 0.5f, "Top-left ray origin.y > 0.5");

    // Bottom-right corner → NDC (+1, -1).
    Ray brRay = fm::RayPicker::screenToRay(800, 600, 800, 600, identityVP);
    CHECK(brRay.origin.x > 0.5f, "Bottom-right ray origin.x > 0.5");
    CHECK(brRay.origin.y < -0.5f, "Bottom-right ray origin.y < -0.5");

    // Direct unproject test.
    Vec3 worldPoint = fm::RayPicker::unproject(0.0f, 0.0f, 0.5f, identityVP);
    CHECK(std::abs(worldPoint.z - 0.5f) < 0.001f, "Unproject z=0.5 → z=0.5");

    // ---- Ray-AABB intersection ----
    SECTION("Ray-AABB Intersection");

    fm::AABB box;
    box.min = fm::Vec3(-1.0f, -1.0f, -1.0f);
    box.max = fm::Vec3(1.0f, 1.0f, 1.0f);

    // Ray hitting the box from the front.
    fm::Ray hitRay;
    hitRay.origin = fm::Vec3(0.0f, 0.0f, 5.0f);
    hitRay.direction = fm::Vec3(0.0f, 0.0f, -1.0f);
    auto hit = fm::RayPicker::rayAABB(hitRay, box);
    CHECK(hit.has_value(), "Ray hits box from front");
    if (hit) CHECK(std::abs(*hit - 4.0f) < 0.001f, "Hit distance is 4.0");

    // Ray missing the box (offset in X).
    fm::Ray missRay;
    missRay.origin = fm::Vec3(5.0f, 0.0f, 5.0f);
    missRay.direction = fm::Vec3(0.0f, 0.0f, -1.0f);
    auto miss = fm::RayPicker::rayAABB(missRay, box);
    CHECK(!miss.has_value(), "Ray misses offset box");

    // Ray hitting from below.
    fm::Ray belowRay;
    belowRay.origin = fm::Vec3(0.0f, -5.0f, 0.0f);
    belowRay.direction = fm::Vec3(0.0f, 1.0f, 0.0f);
    auto belowHit = fm::RayPicker::rayAABB(belowRay, box);
    CHECK(belowHit.has_value(), "Ray hits box from below");

    // Ray hitting from the side.
    fm::Ray sideRay;
    sideRay.origin = fm::Vec3(5.0f, 0.0f, 0.0f);
    sideRay.direction = fm::Vec3(-1.0f, 0.0f, 0.0f);
    auto sideHit = fm::RayPicker::rayAABB(sideRay, box);
    CHECK(sideHit.has_value(), "Ray hits box from side");
    if (sideHit) CHECK(std::abs(*sideHit - 4.0f) < 0.001f, "Side hit distance is 4.0");

    // ---- Pick closest ----
    SECTION("Pick Closest");

    std::vector<fm::AABB> boxes(3);
    boxes[0].min = fm::Vec3(-5, -5, -5); boxes[0].max = fm::Vec3(-4, -4, -4);
    boxes[1].min = fm::Vec3(-1, -1, -1); boxes[1].max = fm::Vec3(1, 1, 1);
    boxes[2].min = fm::Vec3(4, 4, 4);   boxes[2].max = fm::Vec3(5, 5, 5);

    // Ray that hits box 1 (the center one) first.
    fm::Ray pickRay;
    pickRay.origin = fm::Vec3(0.0f, 0.0f, 10.0f);
    pickRay.direction = fm::Vec3(0.0f, 0.0f, -1.0f);
    int picked = fm::RayPicker::pickClosest(pickRay, boxes);
    CHECK(picked == 1, "Picks center box (index 1)");

    // Ray that hits box 0.
    fm::Ray leftRay;
    leftRay.origin = fm::Vec3(-4.5f, -4.5f, 10.0f);
    leftRay.direction = fm::Vec3(0.0f, 0.0f, -1.0f);
    picked = fm::RayPicker::pickClosest(leftRay, boxes);
    CHECK(picked == 0, "Picks left box (index 0)");

    // Ray that misses everything.
    fm::Ray missPickRay;
    missPickRay.origin = fm::Vec3(10.0f, 10.0f, 10.0f);
    missPickRay.direction = fm::Vec3(1.0f, 1.0f, 1.0f);
    picked = fm::RayPicker::pickClosest(missPickRay, boxes);
    CHECK(picked == -1, "Misses all boxes (returns -1)");

    // ---- Transform AABB ----
    SECTION("Transform AABB");

    fm::Transform t;
    t.position = fm::Vec3(5.0f, 0.0f, 0.0f);
    t.scale = fm::Vec3(2.0f, 1.0f, 1.0f);
    fm::AABB tbox = fm::RayPicker::transformAABB(t);
    CHECK(std::abs(tbox.min.x - 3.0f) < 0.001f, "Transform AABB min.x is 3.0");
    CHECK(std::abs(tbox.max.x - 7.0f) < 0.001f, "Transform AABB max.x is 7.0");
    CHECK(std::abs(tbox.min.y - -1.0f) < 0.001f, "Transform AABB min.y is -1.0");
    CHECK(std::abs(tbox.max.y - 1.0f) < 0.001f, "Transform AABB max.y is 1.0");

    // ---- GizmoHandle projection ----
    SECTION("GizmoHandle Projection");

    fm::GizmoHandle h;
    h.axis = fm::GizmoAxis::X;
    h.worldPosition = fm::Vec3(0.0f, 0.0f, 0.0f);
    h.worldDirection = fm::Vec3(1.0f, 0.0f, 0.0f);
    h.length = 2.0f;

    auto proj = h.project(identityVP);
    CHECK(proj.has_value(), "Handle projects with identity VP");
    if (proj) {
        CHECK(std::abs(proj->first.x - 0.0f) < 0.001f, "Handle start.x ≈ 0");
        CHECK(std::abs(proj->second.x - 2.0f) < 0.001f, "Handle end.x ≈ 2.0");
    }

    // ---- GizmoHandle hit-testing ----
    SECTION("GizmoHandle Hit-Testing");

    // Handle along X at origin, length 2.
    // A point on the handle should hit.
    CHECK(h.hitTest(fm::Vec3(1.0f, 0.0f, 0.0f), identityVP, 0.05f),
          "Point on X handle hits");

    // A point off the handle should miss.
    CHECK(!h.hitTest(fm::Vec3(1.0f, 2.0f, 0.0f), identityVP, 0.05f),
          "Point off X handle misses");

    // ---- TransformGizmo ----
    SECTION("TransformGizmo");

    fm::TransformGizmo gizmo(fm::TransformGizmo::Mode::Translate);
    gizmo.setPosition(fm::Vec3(3.0f, 4.0f, 5.0f));
    CHECK(gizmo.position() == fm::Vec3(3.0f, 4.0f, 5.0f), "Gizmo position set");

    // Build handles.
    auto handles = gizmo.buildHandles(1.0f);
    CHECK(handles.size() == 3, "Gizmo has 3 handles");
    CHECK(handles[0].axis == fm::GizmoAxis::X, "Handle 0 is X axis");
    CHECK(handles[1].axis == fm::GizmoAxis::Y, "Handle 1 is Y axis");
    CHECK(handles[2].axis == fm::GizmoAxis::Z, "Handle 2 is Z axis");

    CHECK(handles[0].worldPosition == fm::Vec3(3.0f, 4.0f, 5.0f),
          "All handles share gizmo position");
    CHECK(handles[0].worldDirection == fm::Vec3(1.0f, 0.0f, 0.0f),
          "X handle direction is (1,0,0)");
    CHECK(handles[1].worldDirection == fm::Vec3(0.0f, 1.0f, 0.0f),
          "Y handle direction is (0,1,0)");
    CHECK(handles[2].worldDirection == fm::Vec3(0.0f, 0.0f, 1.0f),
          "Z handle direction is (0,0,1)");

    // ---- Gizmo hit-testing ----
    SECTION("Gizmo Hit-Testing");

    // Hit the X handle (at position + 0.5 * X direction).
    fm::Vec3 xHandleMid = fm::Vec3(3.0f, 4.0f, 5.0f) + fm::Vec3(0.5f, 0.0f, 0.0f);
    auto hitAxis = gizmo.hitTest(xHandleMid, identityVP, 0.05f, 1.0f);
    CHECK(hitAxis.has_value(), "X handle midpoint is hit");
    if (hitAxis) CHECK(*hitAxis == fm::GizmoAxis::X, "Hit axis is X");

    // Hit the Y handle.
    fm::Vec3 yHandleMid = fm::Vec3(3.0f, 4.0f, 5.0f) + fm::Vec3(0.0f, 0.5f, 0.0f);
    hitAxis = gizmo.hitTest(yHandleMid, identityVP, 0.05f, 1.0f);
    CHECK(hitAxis.has_value(), "Y handle midpoint is hit");
    if (hitAxis) CHECK(*hitAxis == fm::GizmoAxis::Y, "Hit axis is Y");

    // Hit the Z handle. Under identity VP (no perspective), the Z handle
    // projects to a degenerate segment in NDC (only z changes, x/y are
    // constant), so the Y handle catches the midpoint. Use a perspective
    // VP to properly differentiate the Z axis on screen.
    fm::Camera cam;
    cam.fovY = 60.0f * 3.14159265f / 180.0f;
    cam.aspect = 1.0f;
    cam.near = 0.1f;
    cam.far = 100.0f;
    fm::Transform camTransform;
    camTransform.position = fm::Vec3(6.0f, 5.0f, 9.0f);
    camTransform.lookAt(fm::Vec3(3.0f, 4.0f, 5.0f));
    fm::Mat4 perspVP = cam.viewProjection(camTransform);

    fm::Vec3 zHandleMidWorld = fm::Vec3(3.0f, 4.0f, 5.0f) + fm::Vec3(0.0f, 0.0f, 1.5f);
    fm::Vec4 zClip = perspVP * fm::Vec4(zHandleMidWorld.x, zHandleMidWorld.y,
                                        zHandleMidWorld.z, 1.0f);
    fm::Vec3 zHandleMidNDC(zClip.x / zClip.w, zClip.y / zClip.w, zClip.z / zClip.w);
    hitAxis = gizmo.hitTest(zHandleMidNDC, perspVP, 0.15f, 3.0f);
    CHECK(hitAxis.has_value(), "Z handle midpoint is hit (perspective VP)");
    if (hitAxis) CHECK(*hitAxis == fm::GizmoAxis::Z, "Hit axis is Z");

    // Miss all handles.
    hitAxis = gizmo.hitTest(fm::Vec3(10.0f, 10.0f, 10.0f), identityVP, 0.05f, 1.0f);
    CHECK(!hitAxis.has_value(), "Far point misses all handles");

    // ---- Gizmo rotation ----
    SECTION("Gizmo Rotation");

    gizmo.setRotation(fm::Quat::fromAxisAngle(fm::Vec3(0.0f, 1.0f, 0.0f),
                                              3.14159265f * 0.5f));  // 90° Y
    auto rotatedHandles = gizmo.buildHandles(1.0f);
    // After 90° Y rotation: X axis → Z, Z axis → -X.
    CHECK(std::abs(rotatedHandles[0].worldDirection.x) < 0.001f,
          "Rotated X handle has ~0 x component");
    CHECK(std::abs(rotatedHandles[0].worldDirection.z - 1.0f) < 0.001f ||
          std::abs(rotatedHandles[0].worldDirection.z + 1.0f) < 0.001f,
          "Rotated X handle points along Z");

    // ---- Drag delta computation ----
    SECTION("Drag Delta");

    // Two rays along -Z, offset in X. Drag along X should give X delta.
    fm::Ray ray0, ray1;
    ray0.origin = fm::Vec3(0.0f, 0.0f, 5.0f);
    ray0.direction = fm::Vec3(0.0f, 0.0f, -1.0f);
    ray1.origin = fm::Vec3(2.0f, 0.0f, 5.0f);
    ray1.direction = fm::Vec3(0.0f, 0.0f, -1.0f);

    fm::Vec3 deltaX = fm::TransformGizmo::computeDragDelta(ray0, ray1,
                                                           fm::GizmoAxis::X);
    CHECK(std::abs(deltaX.x - 2.0f) < 0.001f, "Drag delta X is 2.0");
    CHECK(std::abs(deltaX.y) < 0.001f, "Drag delta X has ~0 y");
    CHECK(std::abs(deltaX.z) < 0.001f, "Drag delta X has ~0 z");

    // Same rays, drag along Y should give ~0 (rays are parallel to Y axis).
    fm::Vec3 deltaY = fm::TransformGizmo::computeDragDelta(ray0, ray1,
                                                           fm::GizmoAxis::Y);
    CHECK(std::abs(deltaY.y) < 0.001f, "Drag delta Y is ~0 (rays parallel to Y)");

    // ---- Snap to axis ----
    SECTION("Snap to Axis");

    fm::Vec3 delta(1.0f, 2.0f, 3.0f);
    fm::Vec3 snappedX = fm::TransformGizmo::snapToAxis(delta, fm::GizmoAxis::X);
    CHECK(std::abs(snappedX.x - 1.0f) < 0.001f, "Snapped X keeps x=1.0");
    CHECK(std::abs(snappedX.y) < 0.001f, "Snapped X removes y");
    CHECK(std::abs(snappedX.z) < 0.001f, "Snapped X removes z");

    fm::Vec3 snappedY = fm::TransformGizmo::snapToAxis(delta, fm::GizmoAxis::Y);
    CHECK(std::abs(snappedY.x) < 0.001f, "Snapped Y removes x");
    CHECK(std::abs(snappedY.y - 2.0f) < 0.001f, "Snapped Y keeps y=2.0");
    CHECK(std::abs(snappedY.z) < 0.001f, "Snapped Y removes z");

    fm::Vec3 snappedZ = fm::TransformGizmo::snapToAxis(delta, fm::GizmoAxis::Z);
    CHECK(std::abs(snappedZ.x) < 0.001f, "Snapped Z removes x");
    CHECK(std::abs(snappedZ.y) < 0.001f, "Snapped Z removes y");
    CHECK(std::abs(snappedZ.z - 3.0f) < 0.001f, "Snapped Z keeps z=3.0");

    // ---- Gizmo AABB ----
    SECTION("Gizmo AABB");

    fm::TransformGizmo gizmo2;
    gizmo2.setPosition(fm::Vec3(0.0f, 0.0f, 0.0f));
    fm::AABB gbox = gizmo2.gizmoAABB(1.0f);
    CHECK(std::abs(gbox.min.x - -1.0f) < 0.001f, "Gizmo AABB min.x is -1");
    CHECK(std::abs(gbox.max.x - 1.0f) < 0.001f, "Gizmo AABB max.x is 1");

    // ---- Axis direction / name helpers ----
    SECTION("Axis Helpers");

    CHECK(fm::gizmoAxisDirection(fm::GizmoAxis::X) == fm::Vec3(1, 0, 0),
          "X axis direction is (1,0,0)");
    CHECK(fm::gizmoAxisDirection(fm::GizmoAxis::Y) == fm::Vec3(0, 1, 0),
          "Y axis direction is (0,1,0)");
    CHECK(fm::gizmoAxisDirection(fm::GizmoAxis::Z) == fm::Vec3(0, 0, 1),
          "Z axis direction is (0,0,1)");
    CHECK(std::string(fm::gizmoAxisName(fm::GizmoAxis::X)) == "X",
          "X axis name is 'X'");
    CHECK(std::string(fm::gizmoAxisName(fm::GizmoAxis::Y)) == "Y",
          "Y axis name is 'Y'");
    CHECK(std::string(fm::gizmoAxisName(fm::GizmoAxis::Z)) == "Z",
          "Z axis name is 'Z'");

    // ---- Mode switching ----
    SECTION("Mode Switching");

    fm::TransformGizmo gizmo3(fm::TransformGizmo::Mode::Translate);
    CHECK(gizmo3.mode() == fm::TransformGizmo::Mode::Translate,
          "Default mode is Translate");
    gizmo3.setMode(fm::TransformGizmo::Mode::Rotate);
    CHECK(gizmo3.mode() == fm::TransformGizmo::Mode::Rotate,
          "Mode switched to Rotate");
    gizmo3.setMode(fm::TransformGizmo::Mode::Scale);
    CHECK(gizmo3.mode() == fm::TransformGizmo::Mode::Scale,
          "Mode switched to Scale");

    // ---- Summary ----
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
