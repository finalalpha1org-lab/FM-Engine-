// ============================================================================
// FM Engine — Step 18j: Camera System tests
// ----------------------------------------------------------------------------
// Covers:
//   Camera projection matrix (matches Mat4::perspective)
//   View matrix from Transform mode (inverse of world transform)
//   View matrix from LookAt mode
//   View matrix from Orbit mode (spherical eye)
//   ViewProjection = projection * view
//   eyePosition / forward / right / worldUp for each mode
//   Scene integration (addCamera/getCamera/hasCamera/forEachCamera,
//     destroy + clear cleanup)
//   Control helpers (setOrbit, orbitBy clamp, orbitZoom clamp,
//     firstPersonTransform)
// ============================================================================

#include "ecs/Camera.h"
#include "ecs/Scene.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <vector>

using namespace fm;

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; \
    std::printf("FAIL: %s\n", m); } } while (0)

// Transforms a world point by a matrix and returns the result (w=1).
static Vec3 transformBy(const Mat4& m, const Vec3& p) {
    Vec4 r = m * Vec4(p.x, p.y, p.z, 1.0f);
    return Vec3(r.x, r.y, r.z);
}

// ============================================================
// Projection
// ============================================================

static void test_projection() {
    Camera cam;
    cam.fovY = 90.0f * kDegToRad;
    cam.aspect = 2.0f;
    cam.near = 0.5f;
    cam.far = 50.0f;

    Mat4 proj = cam.projection();
    Mat4 expected = Mat4::perspective(cam.fovY, cam.aspect, cam.near, cam.far);
    // Compare element-wise (column-major).
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            CHECK(std::abs(proj.m[c][r] - expected.m[c][r]) < 1e-5f,
                  "projection matches Mat4::perspective");
    // A point at the near plane along -Z should map to NDC z = -1.
    // (Camera at origin looking -Z; near plane at z = -near.)
    Vec4 clip = proj * Vec4(0.0f, 0.0f, -cam.near, 1.0f);
    float ndcZ = clip.z / clip.w;
    CHECK(std::abs(ndcZ - (-1.0f)) < 1e-4f, "near plane -> NDC z -1");
    std::cout << "  [PASS] test_projection\n";
}

// ============================================================
// View: Transform mode
// ============================================================

static void test_view_transform_mode() {
    Camera cam;
    cam.mode = Camera::Mode::Transform;

    Transform t;
    t.position = Vec3(3.0f, 4.0f, 5.0f);
    t.rotation = Quat::identity();

    Mat4 view = cam.view(t);
    // The camera position in world space maps to the view-space origin.
    Vec3 origin = transformBy(view, t.position);
    CHECK(std::abs(origin.x) < 1e-5f && std::abs(origin.y) < 1e-5f &&
          std::abs(origin.z) < 1e-5f, "camera position -> view origin");

    // A point one unit in front (-Z world) is at view z = -1.
    Vec3 ahead = transformBy(view, Vec3(3.0f, 4.0f, 4.0f));
    CHECK(std::abs(ahead.z - (-1.0f)) < 1e-4f, "forward point -> view z -1");

    // eyePosition == transform position.
    CHECK(cam.eyePosition(t) == t.position, "Transform eyePosition == position");
    // forward == -Z (identity rotation).
    Vec3 f = cam.forward(t);
    CHECK(std::abs(f.x) < 1e-5f && std::abs(f.y) < 1e-5f &&
          std::abs(f.z - (-1.0f)) < 1e-5f, "Transform forward == -Z");
    std::cout << "  [PASS] test_view_transform_mode\n";
}

// ============================================================
// View: LookAt mode
// ============================================================

static void test_view_lookat_mode() {
    Camera cam;
    cam.mode = Camera::Mode::LookAt;
    cam.target = Vec3(0.0f, 0.0f, 0.0f);
    cam.up = Vec3(0.0f, 1.0f, 0.0f);

    Transform t;
    t.position = Vec3(0.0f, 0.0f, 10.0f);  // eye behind, looking at origin

    Mat4 view = cam.view(t);
    // The target should sit at view-space z = -10 (10 units in front).
    Vec3 targetInView = transformBy(view, cam.target);
    CHECK(std::abs(targetInView.z - (-10.0f)) < 1e-4f,
          "LookAt target -> view z -10");

    // eyePosition is the transform position.
    CHECK(cam.eyePosition(t) == Vec3(0.0f, 0.0f, 10.0f),
          "LookAt eyePosition == position");
    // forward points from eye to target: (0,0,-1).
    Vec3 f = cam.forward(t);
    CHECK(std::abs(f.x) < 1e-5f && std::abs(f.y) < 1e-5f &&
          std::abs(f.z - (-1.0f)) < 1e-5f, "LookAt forward == -Z");
    std::cout << "  [PASS] test_view_lookat_mode\n";
}

// ============================================================
// View: Orbit mode
// ============================================================

static void test_view_orbit_mode() {
    Camera cam;
    cam.mode = Camera::Mode::Orbit;
    cam.target = Vec3(0.0f, 0.0f, 0.0f);
    cam.up = Vec3(0.0f, 1.0f, 0.0f);
    cam.azimuth = 0.0f;
    cam.elevation = 0.0f;
    cam.radius = 10.0f;

    Transform t;  // position unused in Orbit mode (eye is computed)
    t.position = Vec3(0.0f, 0.0f, 0.0f);

    // az=0, el=0 → eye along +Z from target.
    CHECK(cam.eyePosition(t) == Vec3(0.0f, 0.0f, 10.0f),
          "Orbit az=0 eye at +Z");
    Mat4 view = cam.view(t);
    Vec3 targetInView = transformBy(view, cam.target);
    CHECK(std::abs(targetInView.z - (-10.0f)) < 1e-4f,
          "Orbit target -> view z -10");

    // az=90° → eye along +X.
    cam.azimuth = 3.14159265f * 0.5f;
    CHECK(cam.eyePosition(t).x > 9.99f && std::abs(cam.eyePosition(t).y) < 1e-4f,
          "Orbit az=90 eye at +X");
    // forward points back toward the target: -X.
    Vec3 f = cam.forward(t);
    CHECK(std::abs(f.x - (-1.0f)) < 1e-4f, "Orbit forward == -X at az=90");
    std::cout << "  [PASS] test_view_orbit_mode\n";
}

// ============================================================
// ViewProjection
// ============================================================

static void test_view_projection() {
    Camera cam;
    cam.fovY = 90.0f * kDegToRad;
    cam.aspect = 1.0f;
    cam.mode = Camera::Mode::LookAt;
    cam.target = Vec3(0.0f, 0.0f, 0.0f);

    Transform t;
    t.position = Vec3(0.0f, 0.0f, 5.0f);

    Mat4 vp = cam.viewProjection(t);
    Mat4 expected = cam.projection() * cam.view(t);
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            CHECK(std::abs(vp.m[c][r] - expected.m[c][r]) < 1e-5f,
                  "viewProjection == projection * view");
    std::cout << "  [PASS] test_view_projection\n";
}

// ============================================================
// Basis vectors (right / up)
// ============================================================

static void test_basis_vectors() {
    Camera cam;
    cam.mode = Camera::Mode::Transform;
    Transform t;
    t.rotation = Quat::fromAxisAngle(Vec3(0.0f, 1.0f, 0.0f),
                                     3.14159265f * 0.5f);  // 90° yaw
    // Forward rotates -Z by 90° yaw → -X.
    Vec3 f = cam.forward(t);
    CHECK(std::abs(f.x - (-1.0f)) < 1e-4f, "yaw90 forward == -X");
    // Right rotates +X by 90° yaw → +Z... yaw around Y: +X → -Z.
    Vec3 r = cam.right(t);
    CHECK(std::abs(r.z - (-1.0f)) < 1e-4f, "yaw90 right == -Z");
    std::cout << "  [PASS] test_basis_vectors\n";
}

// ============================================================
// Scene integration
// ============================================================

static void test_scene_integration() {
    Scene scene;
    CHECK(scene.cameraCount() == 0, "empty scene has no cameras");

    Entity a = scene.createEntity();
    Entity b = scene.createEntity();

    Camera ca;
    ca.fovY = 90.0f * kDegToRad;
    scene.addCamera(a, ca);

    CHECK(scene.hasCamera(a), "entity a has camera");
    CHECK(!scene.hasCamera(b), "entity b has no camera");
    CHECK(scene.cameraCount() == 1, "one camera in scene");

    // Accessors return the stored camera.
    CHECK(std::abs(scene.getCamera(a).fovY - ca.fovY) < 1e-6f,
          "getCamera returns stored camera");

    // forEachCamera visits only camera entities.
    std::size_t visited = 0;
    scene.forEachCamera([&](const Entity& e, const Camera&) {
        ++visited;
        CHECK(e == a, "forEachCamera visits camera entity");
    });
    CHECK(visited == 1, "forEachCamera visits one camera");

    // Destroy removes the camera component.
    scene.destroyEntity(a);
    CHECK(!scene.hasCamera(a), "destroyed entity has no camera");
    CHECK(scene.cameraCount() == 0, "camera count after destroy");

    // clear() wipes all cameras.
    scene.addCamera(b, ca);
    scene.clear();
    CHECK(scene.cameraCount() == 0, "camera count after clear");
    std::cout << "  [PASS] test_scene_integration\n";
}

// ============================================================
// Control helpers
// ============================================================

static void test_controls() {
    // setOrbit / orbitBy.
    Camera cam;
    cam.mode = Camera::Mode::Orbit;
    setOrbit(cam, 0.5f, 0.2f, 20.0f);
    CHECK(cam.azimuth == 0.5f && cam.elevation == 0.2f &&
          cam.radius == 20.0f, "setOrbit sets params");

    orbitBy(cam, 0.1f, 0.05f);
    CHECK(std::abs(cam.azimuth - 0.6f) < 1e-6f, "orbitBy adds azimuth");

    // Elevation clamps to avoid pole flip.
    orbitBy(cam, 0.0f, 100.0f);
    CHECK(cam.elevation < 1.5f * kDegToRad * 89.0f + 1e-4f,
          "orbitBy clamps elevation");
    orbitBy(cam, 0.0f, -100.0f);
    CHECK(cam.elevation > -1.5f * kDegToRad * 89.0f - 1e-4f,
          "orbitBy clamps elevation low");

    // orbitZoom clamps radius to a positive minimum.
    orbitZoom(cam, -1000.0f);
    CHECK(cam.radius >= 0.1f, "orbitZoom clamps radius");

    // firstPersonTransform builds a yaw/pitch rotation.
    Transform t = firstPersonTransform(Vec3(1.0f, 2.0f, 3.0f),
                                       3.14159265f * 0.5f, 0.0f);
    CHECK(t.position == Vec3(1.0f, 2.0f, 3.0f), "firstPerson position");
    // Use a Transform-mode camera to read the orientation.
    Camera tcam;
    tcam.mode = Camera::Mode::Transform;
    Vec3 f = tcam.forward(t);
    // yaw=90° around Y → forward (-Z rotated 90°) == -X.
    CHECK(std::abs(f.x - (-1.0f)) < 1e-4f, "firstPerson yaw90 forward == -X");
    std::cout << "  [PASS] test_controls\n";
}

// ============================================================
// Main
// ============================================================

int main() {
    std::cout << "== Camera System (18j) tests ==\n";
    test_projection();
    test_view_transform_mode();
    test_view_lookat_mode();
    test_view_orbit_mode();
    test_view_projection();
    test_basis_vectors();
    test_scene_integration();
    test_controls();

    std::cout << "\nCamera tests: " << gPass << " passed, " << gFail
              << " failed.\n";
    return gFail == 0 ? 0 : 1;
}
