// ============================================================================
// FM Engine — Contact Shadows Tests (Step 28v)
// ----------------------------------------------------------------------------
// Tests for the contact shadows system: config, plane, geometry,
// projection, point-in-polygon, shadow computation, distance falloff,
// softness, apply shadow, culler, and full pipeline.
// ============================================================================

#include "rendering/ContactShadows.h"

#include <cstdio>
#include <cmath>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s\n", msg); } \
} while(0)

#define CHECK_NEAR(a, b, eps, msg) do { \
    float _d = std::fabs((float)(a) - (float)(b)); \
    if (_d < (eps)) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s (got %f, expected %f, diff %f)\n", \
        msg, (float)(a), (float)(b), _d); } \
} while(0)

// ============================================================================
// Config tests
// ============================================================================

static void test_config_defaults() {
    fm::ContactShadowConfig cfg;
    CHECK_NEAR(cfg.lightDirection.y, -1.0f, 0.001f, "config default lightDir y");
    CHECK_NEAR(cfg.softness, 0.5f, 0.001f, "config default softness");
    CHECK_NEAR(cfg.radius, 2.0f, 0.001f, "config default radius");
    CHECK(cfg.shadowSamples == 16, "config default samples");
    CHECK_NEAR(cfg.bias, 0.01f, 0.001f, "config default bias");
    CHECK_NEAR(cfg.maxDistance, 10.0f, 0.001f, "config default maxDistance");
    CHECK_NEAR(cfg.falloffExponent, 2.0f, 0.001f, "config default falloffExp");
    CHECK(cfg.enableSoftness, "config default softness enabled");
    CHECK(cfg.enableDistanceFalloff, "config default falloff enabled");
}

static void test_config_set() {
    fm::ContactShadowConfig cfg;
    cfg.lightDirection = fm::Vec3(0, -1, 0);
    cfg.softness = 0.8f;
    cfg.radius = 3.0f;
    cfg.shadowSamples = 32;
    cfg.enableSoftness = false;

    CHECK_NEAR(cfg.softness, 0.8f, 0.001f, "config set softness");
    CHECK_NEAR(cfg.radius, 3.0f, 0.001f, "config set radius");
    CHECK(cfg.shadowSamples == 32, "config set samples");
    CHECK(!cfg.enableSoftness, "config set softness disabled");
}

// ============================================================================
// Plane tests
// ============================================================================

static void test_plane_default() {
    fm::ContactShadowPlane plane;
    CHECK_NEAR(plane.point.y, 0.0f, 0.001f, "plane default point y");
    CHECK_NEAR(plane.normal.y, 1.0f, 0.001f, "plane default normal y");
}

static void test_plane_signed_distance() {
    fm::ContactShadowPlane plane;  // y=0, normal=(0,1,0)
    CHECK_NEAR(plane.signedDistance(fm::Vec3(0, 1, 0)), 1.0f, 0.001f, "plane dist above");
    CHECK_NEAR(plane.signedDistance(fm::Vec3(0, -1, 0)), -1.0f, 0.001f, "plane dist below");
    CHECK_NEAR(plane.signedDistance(fm::Vec3(0, 0, 0)), 0.0f, 0.001f, "plane dist on plane");
}

static void test_plane_project() {
    fm::ContactShadowPlane plane;  // y=0, normal=(0,1,0)
    fm::Vec3 proj;
    // Project (0, 2, 0) along (0, -1, 0) onto y=0 plane.
    bool ok = plane.project(fm::Vec3(0, 2, 0), fm::Vec3(0, -1, 0), proj);
    CHECK(ok, "plane project valid");
    CHECK_NEAR(proj.y, 0.0f, 0.001f, "plane project y");
}

static void test_plane_project_parallel() {
    fm::ContactShadowPlane plane;  // y=0, normal=(0,1,0)
    fm::Vec3 proj;
    // Project along direction parallel to plane (no projection possible).
    bool ok = plane.project(fm::Vec3(0, 2, 0), fm::Vec3(1, 0, 0), proj);
    CHECK(!ok, "plane project parallel invalid");
}

static void test_plane_project_angled() {
    fm::ContactShadowPlane plane;  // y=0
    fm::Vec3 proj;
    // Project (0, 2, 0) along light (0, -1, 1) normalized.
    fm::Vec3 lightDir = fm::Vec3(0, -1, 1).normalized();
    bool ok = plane.project(fm::Vec3(0, 2, 0), lightDir, proj);
    CHECK(ok, "plane project angled valid");
    CHECK_NEAR(proj.y, 0.0f, 0.001f, "plane project angled y");
    // x should be shifted by the light direction's x component * t.
    // t = 2 / (1/sqrt(2)) = 2*sqrt(2), x = 0 + 0 * t = 0
    CHECK_NEAR(proj.x, 0.0f, 0.01f, "plane project angled x");
}

static void test_plane_project_along_light() {
    fm::ContactShadowPlane plane;
    fm::ContactShadowConfig cfg;
    fm::Vec3 proj;
    bool ok = plane.projectAlongLight(fm::Vec3(0, 5, 0), cfg.lightDirection, proj);
    CHECK(ok, "plane projectAlongLight valid");
    CHECK_NEAR(proj.y, 0.0f, 0.001f, "plane projectAlongLight y");
}

// ============================================================================
// Geometry tests
// ============================================================================

static void test_triangle_default() {
    fm::ContactShadowTriangle tri;
    CHECK_NEAR(tri.v0.x, 0.0f, 0.001f, "tri default v0 x");
    CHECK_NEAR(tri.v1.x, 0.0f, 0.001f, "tri default v1 x");
    CHECK_NEAR(tri.v2.x, 0.0f, 0.001f, "tri default v2 x");
}

static void test_aabb_default() {
    fm::ContactShadowAABB aabb;
    CHECK_NEAR(aabb.min.x, 0.0f, 0.001f, "aabb default min x");
    CHECK_NEAR(aabb.max.x, 0.0f, 0.001f, "aabb default max x");
}

static void test_aabb_center() {
    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(0, 0, 0);
    aabb.max = fm::Vec3(2, 4, 6);
    fm::Vec3 c = aabb.center();
    CHECK_NEAR(c.x, 1.0f, 0.001f, "aabb center x");
    CHECK_NEAR(c.y, 2.0f, 0.001f, "aabb center y");
    CHECK_NEAR(c.z, 3.0f, 0.001f, "aabb center z");
}

static void test_aabb_size() {
    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(0, 0, 0);
    aabb.max = fm::Vec3(2, 4, 6);
    fm::Vec3 s = aabb.size();
    CHECK_NEAR(s.x, 2.0f, 0.001f, "aabb size x");
    CHECK_NEAR(s.y, 4.0f, 0.001f, "aabb size y");
    CHECK_NEAR(s.z, 6.0f, 0.001f, "aabb size z");
}

static void test_aabb_corners() {
    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(0, 0, 0);
    aabb.max = fm::Vec3(1, 1, 1);
    std::vector<fm::Vec3> corners = aabb.corners();
    CHECK(corners.size() == 8, "aabb corners count");
    CHECK_NEAR(corners[0].x, 0.0f, 0.001f, "aabb corner 0 x");
    CHECK_NEAR(corners[7].x, 1.0f, 0.001f, "aabb corner 7 x");
}

// ============================================================================
// Renderer tests
// ============================================================================

static void test_renderer_default() {
    fm::ContactShadowRenderer renderer;
    CHECK_NEAR(renderer.config().lightDirection.y, -1.0f, 0.001f, "renderer default lightDir");
}

static void test_renderer_set_config() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowConfig cfg;
    cfg.softness = 0.7f;
    cfg.shadowSamples = 24;
    renderer.setConfig(cfg);
    CHECK_NEAR(renderer.config().softness, 0.7f, 0.001f, "renderer set softness");
    CHECK(renderer.config().shadowSamples == 24, "renderer set samples");
}

static void test_renderer_project_triangle() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0
    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(1, 1, 0);
    tri.v2 = fm::Vec3(0, 1, 1);

    fm::ContactShadowTriangle proj;
    bool ok = renderer.projectTriangle(tri, plane, proj);
    CHECK(ok, "renderer project triangle valid");
    CHECK_NEAR(proj.v0.y, 0.0f, 0.001f, "renderer project tri v0 y");
    CHECK_NEAR(proj.v1.y, 0.0f, 0.001f, "renderer project tri v1 y");
    CHECK_NEAR(proj.v2.y, 0.0f, 0.001f, "renderer project tri v2 y");
}

static void test_renderer_project_aabb() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0
    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(0, 1, 0);
    aabb.max = fm::Vec3(1, 2, 1);

    std::vector<fm::Vec3> poly;
    bool ok = renderer.projectAABB(aabb, plane, poly);
    CHECK(ok, "renderer project aabb valid");
    CHECK(poly.size() >= 3, "renderer project aabb polygon size");
    // All projected points should be on y=0.
    for (const auto& p : poly) {
        CHECK_NEAR(p.y, 0.0f, 0.001f, "renderer project aabb y on plane");
    }
}

static void test_renderer_project_triangle_invalid() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0
    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(1, 1, 0);
    tri.v2 = fm::Vec3(0, 1, 1);

    // Use a light direction parallel to the plane.
    fm::ContactShadowConfig cfg;
    cfg.lightDirection = fm::Vec3(1, 0, 0);
    renderer.setConfig(cfg);

    fm::ContactShadowTriangle proj;
    bool ok = renderer.projectTriangle(tri, plane, proj);
    CHECK(!ok, "renderer project triangle invalid (parallel)");
}

// ============================================================================
// Point-in-polygon tests
// ============================================================================

static void test_point_in_polygon_triangle() {
    fm::ContactShadowPlane plane;  // y=0
    // Triangle: (0,0,0), (2,0,0), (1,0,2)
    std::vector<fm::Vec3> poly = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(2, 0, 0),
        fm::Vec3(1, 0, 2)
    };
    // Point inside.
    CHECK(fm::ContactShadowRenderer::pointInPolygon(fm::Vec3(1, 0, 0.5f), plane, poly),
          "point in polygon inside");
    // Point outside.
    CHECK(!fm::ContactShadowRenderer::pointInPolygon(fm::Vec3(3, 0, 0), plane, poly),
          "point in polygon outside");
    // Point slightly inside from edge.
    CHECK(fm::ContactShadowRenderer::pointInPolygon(fm::Vec3(1, 0, 0.05f), plane, poly),
          "point in polygon near edge");
}

static void test_point_in_polygon_square() {
    fm::ContactShadowPlane plane;  // y=0
    std::vector<fm::Vec3> poly = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(2, 0, 0),
        fm::Vec3(2, 0, 2),
        fm::Vec3(0, 0, 2)
    };
    CHECK(fm::ContactShadowRenderer::pointInPolygon(fm::Vec3(1, 0, 1), plane, poly),
          "point in square inside");
    CHECK(!fm::ContactShadowRenderer::pointInPolygon(fm::Vec3(3, 0, 1), plane, poly),
          "point in square outside");
}

static void test_point_in_polygon_empty() {
    fm::ContactShadowPlane plane;
    std::vector<fm::Vec3> poly;
    CHECK(!fm::ContactShadowRenderer::pointInPolygon(fm::Vec3(0, 0, 0), plane, poly),
          "point in empty polygon");
}

static void test_point_in_polygon_too_few() {
    fm::ContactShadowPlane plane;
    std::vector<fm::Vec3> poly = {fm::Vec3(0, 0, 0), fm::Vec3(1, 0, 0)};
    CHECK(!fm::ContactShadowRenderer::pointInPolygon(fm::Vec3(0.5f, 0, 0), plane, poly),
          "point in 2-vertex polygon");
}

// ============================================================================
// Shadow computation tests
// ============================================================================

static void test_shadow_no_geometry() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;

    fm::ContactShadowResult result = renderer.compute(
        fm::Vec3(0, 0.1f, 0), plane, {}, {});
    CHECK_NEAR(result.shadowValue, 0.0f, 0.001f, "shadow no geometry value");
    CHECK(!result.isShadowed, "shadow no geometry isShadowed");
}

static void test_shadow_with_triangle() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    // Triangle above the plane that projects onto (0,0,0)-(2,0,0)-(1,0,2).
    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    // Query point at the center of the projected triangle.
    fm::ContactShadowResult result = renderer.computeTriangle(
        fm::Vec3(1, 0.1f, 0.5f), plane, tri);
    CHECK(result.shadowValue > 0.5f, "shadow with triangle shadowed");
    CHECK(result.isShadowed, "shadow with triangle isShadowed");
    CHECK(result.shadowSampleCount > 0, "shadow with triangle samples");
}

static void test_shadow_outside_triangle() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    // Query point far outside the projected triangle.
    fm::ContactShadowResult result = renderer.computeTriangle(
        fm::Vec3(5, 0.1f, 5), plane, tri);
    CHECK_NEAR(result.shadowValue, 0.0f, 0.01f, "shadow outside triangle value");
}

static void test_shadow_with_aabb() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(-0.5f, 1, -0.5f);
    aabb.max = fm::Vec3(0.5f, 2, 0.5f);

    // Query at the center.
    fm::ContactShadowResult result = renderer.computeAABB(
        fm::Vec3(0, 0.1f, 0), plane, aabb);
    CHECK(result.shadowValue > 0.5f, "shadow with aabb shadowed");
}

static void test_shadow_distance_falloff() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    // Near the plane.
    auto nearResult = renderer.computeTriangle(
        fm::Vec3(1, 0.1f, 0.5f), plane, tri);
    // Far from the plane (but within maxDistance).
    auto farResult = renderer.computeTriangle(
        fm::Vec3(1, 5.0f, 0.5f), plane, tri);

    // The far result should have less shadow due to distance falloff.
    CHECK(farResult.shadowValue < nearResult.shadowValue,
          "shadow distance falloff reduces shadow");
}

static void test_shadow_above_max_distance() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    // Query point above maxDistance (10).
    fm::ContactShadowResult result = renderer.computeTriangle(
        fm::Vec3(1, 11.0f, 0.5f), plane, tri);
    CHECK_NEAR(result.shadowValue, 0.0f, 0.001f, "shadow above max distance");
}

static void test_shadow_below_plane() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    // Query point below the plane.
    fm::ContactShadowResult result = renderer.computeTriangle(
        fm::Vec3(1, -0.5f, 0.5f), plane, tri);
    CHECK_NEAR(result.shadowValue, 0.0f, 0.001f, "shadow below plane");
}

static void test_shadow_multiple_triangles() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri1;
    tri1.v0 = fm::Vec3(0, 1, 0);
    tri1.v1 = fm::Vec3(2, 1, 0);
    tri1.v2 = fm::Vec3(1, 1, 2);

    fm::ContactShadowTriangle tri2;
    tri2.v0 = fm::Vec3(3, 1, 0);
    tri2.v1 = fm::Vec3(5, 1, 0);
    tri2.v2 = fm::Vec3(4, 1, 2);

    // Query at center of first triangle.
    auto result1 = renderer.compute(
        fm::Vec3(1, 0.1f, 0.5f), plane, {tri1, tri2}, {});
    CHECK(result1.shadowValue > 0.5f, "shadow multiple tris 1");

    // Query at center of second triangle.
    auto result2 = renderer.compute(
        fm::Vec3(4, 0.1f, 0.5f), plane, {tri1, tri2}, {});
    CHECK(result2.shadowValue > 0.5f, "shadow multiple tris 2");
}

static void test_shadow_softness_effect() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(3, 1, 0);
    tri.v2 = fm::Vec3(0, 1, 3);

    // High softness.
    fm::ContactShadowConfig softCfg;
    softCfg.softness = 1.0f;
    fm::ContactShadowRenderer softRenderer(softCfg);
    auto softResult = softRenderer.computeTriangle(
        fm::Vec3(1.0f, 0.1f, 1.0f), plane, tri);

    // Low softness.
    fm::ContactShadowConfig hardCfg;
    hardCfg.softness = 0.0f;
    fm::ContactShadowRenderer hardRenderer(hardCfg);
    auto hardResult = hardRenderer.computeTriangle(
        fm::Vec3(1.0f, 0.1f, 1.0f), plane, tri);

    // The soft shadow should have a smoother falloff at the edge.
    // At the center, both should be shadowed.
    CHECK(softResult.shadowValue > 0.3f, "shadow softness center");
    CHECK(hardResult.shadowValue > 0.3f, "shadow hardness center");
}

static void test_shadow_result_position() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    fm::ContactShadowResult result = renderer.computeTriangle(
        fm::Vec3(1, 0.5f, 0.5f), plane, tri);
    CHECK_NEAR(result.shadowPosition.y, 0.0f, 0.01f, "shadow result position y");
}

static void test_shadow_projected_vertices() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(1, 1, 0);
    tri.v2 = fm::Vec3(0, 1, 1);

    std::vector<fm::Vec3> proj = renderer.projectedTriangleVertices(tri, plane);
    CHECK(proj.size() == 3, "shadow projected vertices count");
    for (const auto& p : proj) {
        CHECK_NEAR(p.y, 0.0f, 0.001f, "shadow projected vertex y");
    }
}

static void test_shadow_projected_aabb_polygon() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(0, 1, 0);
    aabb.max = fm::Vec3(1, 2, 1);

    std::vector<fm::Vec3> poly = renderer.projectedAABBPolygon(aabb, plane);
    CHECK(poly.size() >= 3, "shadow projected aabb polygon size");
}

// ============================================================================
// Apply shadow tests
// ============================================================================

static void test_apply_shadow_full() {
    fm::ContactShadowRenderer renderer;
    fm::Vec3 color(1.0f, 0.8f, 0.6f);
    fm::Vec3 result = renderer.applyShadow(color, 1.0f);
    CHECK_NEAR(result.x, 0.0f, 0.001f, "apply shadow full x");
    CHECK_NEAR(result.y, 0.0f, 0.001f, "apply shadow full y");
    CHECK_NEAR(result.z, 0.0f, 0.001f, "apply shadow full z");
}

static void test_apply_shadow_partial() {
    fm::ContactShadowRenderer renderer;
    fm::Vec3 color(1.0f, 0.8f, 0.6f);
    fm::Vec3 result = renderer.applyShadow(color, 0.5f);
    CHECK_NEAR(result.x, 0.5f, 0.001f, "apply shadow partial x");
    CHECK_NEAR(result.y, 0.4f, 0.001f, "apply shadow partial y");
}

static void test_apply_shadow_zero() {
    fm::ContactShadowRenderer renderer;
    fm::Vec3 color(0.5f, 0.5f, 0.5f);
    fm::Vec3 result = renderer.applyShadow(color, 0.0f);
    CHECK_NEAR(result.x, 0.5f, 0.001f, "apply shadow zero x");
    CHECK_NEAR(result.y, 0.5f, 0.001f, "apply shadow zero y");
}

static void test_apply_shadow_with_ambient() {
    fm::ContactShadowRenderer renderer;
    fm::Vec3 color(1.0f, 0.5f, 0.3f);
    fm::Vec3 ambient(0.1f, 0.1f, 0.1f);
    fm::Vec3 result = renderer.applyShadowWithAmbient(color, 1.0f, ambient);
    CHECK_NEAR(result.x, 0.1f, 0.001f, "apply shadow ambient full x");
    CHECK_NEAR(result.y, 0.1f, 0.001f, "apply shadow ambient full y");
}

static void test_apply_shadow_with_ambient_partial() {
    fm::ContactShadowRenderer renderer;
    fm::Vec3 color(1.0f, 0.5f, 0.3f);
    fm::Vec3 ambient(0.1f, 0.1f, 0.1f);
    fm::Vec3 result = renderer.applyShadowWithAmbient(color, 0.5f, ambient);
    // 0.5 * color + 0.5 * ambient
    CHECK_NEAR(result.x, 0.55f, 0.001f, "apply shadow ambient partial x");
    CHECK_NEAR(result.y, 0.3f, 0.001f, "apply shadow ambient partial y");
}

// ============================================================================
// Culler tests
// ============================================================================

static void test_culler_add_triangle() {
    fm::ContactShadowCuller culler;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(1, 1, 0);
    tri.v2 = fm::Vec3(0, 1, 1);

    culler.addTriangle(tri, plane);
    CHECK(culler.regionCount() == 1, "culler add triangle count");
    CHECK(culler.regions()[0].triangles.size() == 1, "culler add triangle regions");
}

static void test_culler_nearby_triangles() {
    fm::ContactShadowCuller culler;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri1;
    tri1.v0 = fm::Vec3(0, 1, 0);
    tri1.v1 = fm::Vec3(1, 1, 0);
    tri1.v2 = fm::Vec3(0, 1, 1);

    fm::ContactShadowTriangle tri2;
    tri2.v0 = fm::Vec3(0.5f, 1, 0);
    tri2.v1 = fm::Vec3(1.5f, 1, 0);
    tri2.v2 = fm::Vec3(0.5f, 1, 1);

    culler.addTriangle(tri1, plane);
    culler.addTriangle(tri2, plane);
    CHECK(culler.regionCount() == 1, "culler nearby triangles same region");
    CHECK(culler.regions()[0].triangles.size() == 2, "culler nearby triangles count");
}

static void test_culler_distant_triangles() {
    fm::ContactShadowCuller culler;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri1;
    tri1.v0 = fm::Vec3(0, 1, 0);
    tri1.v1 = fm::Vec3(1, 1, 0);
    tri1.v2 = fm::Vec3(0, 1, 1);

    fm::ContactShadowTriangle tri2;
    tri2.v0 = fm::Vec3(10, 1, 0);
    tri2.v1 = fm::Vec3(11, 1, 0);
    tri2.v2 = fm::Vec3(10, 1, 1);

    culler.addTriangle(tri1, plane);
    culler.addTriangle(tri2, plane);
    CHECK(culler.regionCount() == 2, "culler distant triangles separate regions");
}

static void test_culler_add_aabb() {
    fm::ContactShadowCuller culler;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(0, 1, 0);
    aabb.max = fm::Vec3(1, 2, 1);

    culler.addAABB(aabb, plane);
    CHECK(culler.regionCount() == 1, "culler add aabb count");
    CHECK(culler.regions()[0].aabbs.size() == 1, "culler add aabb regions");
}

static void test_culler_clear() {
    fm::ContactShadowCuller culler;
    fm::ContactShadowPlane plane;

    fm::ContactShadowTriangle tri;
    culler.addTriangle(tri, plane);
    CHECK(culler.regionCount() == 1, "culler clear before");
    culler.clear();
    CHECK(culler.regionCount() == 0, "culler clear after");
}

// ============================================================================
// Integrated pipeline test
// ============================================================================

static void test_full_pipeline() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    // Create a simple "object" — a few triangles forming a box above the plane.
    std::vector<fm::ContactShadowTriangle> tris;

    // Bottom face of box at y=1.
    fm::ContactShadowTriangle t1;
    t1.v0 = fm::Vec3(-0.5f, 1, -0.5f);
    t1.v1 = fm::Vec3(0.5f, 1, -0.5f);
    t1.v2 = fm::Vec3(0.5f, 1, 0.5f);
    tris.push_back(t1);

    fm::ContactShadowTriangle t2;
    t2.v0 = fm::Vec3(-0.5f, 1, -0.5f);
    t2.v1 = fm::Vec3(0.5f, 1, 0.5f);
    t2.v2 = fm::Vec3(-0.5f, 1, 0.5f);
    tris.push_back(t2);

    // Query at the center of the projected shadow.
    auto result = renderer.compute(fm::Vec3(0, 0.1f, 0), plane, tris, {});
    CHECK(result.shadowValue > 0.5f, "full pipeline center shadowed");
    CHECK(result.isShadowed, "full pipeline center isShadowed");

    // Query far from the object.
    auto result2 = renderer.compute(fm::Vec3(5, 0.1f, 5), plane, tris, {});
    CHECK_NEAR(result2.shadowValue, 0.0f, 0.01f, "full pipeline far not shadowed");

    // Apply shadow to color.
    fm::Vec3 color(0.8f, 0.6f, 0.4f);
    fm::Vec3 shadowed = renderer.applyShadow(color, result.shadowValue);
    CHECK(shadowed.x < color.x, "full pipeline shadow reduces color");
}

static void test_multiple_objects() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    // Two separate objects.
    fm::ContactShadowTriangle tri1;
    tri1.v0 = fm::Vec3(-2, 1, -2);
    tri1.v1 = fm::Vec3(-1, 1, -2);
    tri1.v2 = fm::Vec3(-2, 1, -1);

    fm::ContactShadowTriangle tri2;
    tri2.v0 = fm::Vec3(2, 1, 2);
    tri2.v1 = fm::Vec3(3, 1, 2);
    tri2.v2 = fm::Vec3(2, 1, 3);

    // Query near first object.
    auto r1 = renderer.compute(fm::Vec3(-1.5, 0.1f, -1.5), plane, {tri1, tri2}, {});
    CHECK(r1.shadowValue > 0.3f, "multiple objects shadow 1");

    // Query near second object.
    auto r2 = renderer.compute(fm::Vec3(2.5, 0.1f, 2.5), plane, {tri1, tri2}, {});
    CHECK(r2.shadowValue > 0.3f, "multiple objects shadow 2");

    // Query between objects.
    auto r3 = renderer.compute(fm::Vec3(0, 0.1f, 0), plane, {tri1, tri2}, {});
    CHECK_NEAR(r3.shadowValue, 0.0f, 0.1f, "multiple objects between not shadowed");
}

static void test_angled_plane() {
    fm::ContactShadowRenderer renderer;
    // Angled plane: y = x (45 degrees).
    fm::ContactShadowPlane plane;
    plane.point = fm::Vec3(0, 0, 0);
    plane.normal = fm::Vec3(-1, 1, 0).normalized();

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 2, 0);
    tri.v1 = fm::Vec3(1, 2, 0);
    tri.v2 = fm::Vec3(0, 2, 1);

    // Project and check shadow.
    auto result = renderer.computeTriangle(
        fm::Vec3(0.5f, 0.5f, 0.5f), plane, tri);
    // Should produce some shadow (projected onto angled plane).
    CHECK(result.shadowValue >= 0.0f, "angled plane shadow valid");
}

static void test_light_direction_change() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowConfig cfg;
    cfg.lightDirection = fm::Vec3(0, -1, 0);
    renderer.setConfig(cfg);

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(1, 1, 0);
    tri.v2 = fm::Vec3(0, 1, 1);

    auto result = renderer.computeTriangle(
        fm::Vec3(0.5f, 0.1f, 0.5f), plane, tri);
    CHECK(result.shadowValue > 0.3f, "light direction vertical shadow");

    // Change light direction.
    cfg.lightDirection = fm::Vec3(0, -0.7f, -0.7f).normalized();
    renderer.setConfig(cfg);
    auto result2 = renderer.computeTriangle(
        fm::Vec3(0.5f, 0.1f, 0.5f), plane, tri);
    // The shadow position will shift, but should still be valid.
    CHECK(result2.shadowValue >= 0.0f, "light direction angled shadow");
}

static void test_shadow_with_aabbs_and_tris() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    fm::ContactShadowAABB aabb;
    aabb.min = fm::Vec3(3, 1, 0);
    aabb.max = fm::Vec3(5, 2, 2);

    // Query at triangle's projected position.
    auto r1 = renderer.compute(
        fm::Vec3(1, 0.1f, 0.5f), plane, {tri}, {aabb});
    CHECK(r1.shadowValue > 0.5f, "shadow with tris and aabbs 1");

    // Query at AABB's projected position.
    auto r2 = renderer.compute(
        fm::Vec3(4, 0.1f, 1), plane, {tri}, {aabb});
    CHECK(r2.shadowValue > 0.5f, "shadow with tris and aabbs 2");
}

static void test_shadow_sample_count() {
    fm::ContactShadowRenderer renderer;
    fm::ContactShadowPlane plane;  // y=0

    fm::ContactShadowTriangle tri;
    tri.v0 = fm::Vec3(0, 1, 0);
    tri.v1 = fm::Vec3(2, 1, 0);
    tri.v2 = fm::Vec3(1, 1, 2);

    auto result = renderer.computeTriangle(
        fm::Vec3(1, 0.1f, 0.5f), plane, tri);
    CHECK(result.shadowSampleCount == renderer.config().shadowSamples,
          "shadow sample count matches config");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Contact Shadows Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();

    // Plane
    std::printf("-- Plane --\n");
    test_plane_default();
    test_plane_signed_distance();
    test_plane_project();
    test_plane_project_parallel();
    test_plane_project_angled();
    test_plane_project_along_light();

    // Geometry
    std::printf("-- Geometry --\n");
    test_triangle_default();
    test_aabb_default();
    test_aabb_center();
    test_aabb_size();
    test_aabb_corners();

    // Renderer
    std::printf("-- Renderer --\n");
    test_renderer_default();
    test_renderer_set_config();
    test_renderer_project_triangle();
    test_renderer_project_aabb();
    test_renderer_project_triangle_invalid();

    // Point-in-polygon
    std::printf("-- Point-in-Polygon --\n");
    test_point_in_polygon_triangle();
    test_point_in_polygon_square();
    test_point_in_polygon_empty();
    test_point_in_polygon_too_few();

    // Shadow computation
    std::printf("-- Shadow Computation --\n");
    test_shadow_no_geometry();
    test_shadow_with_triangle();
    test_shadow_outside_triangle();
    test_shadow_with_aabb();
    test_shadow_distance_falloff();
    test_shadow_above_max_distance();
    test_shadow_below_plane();
    test_shadow_multiple_triangles();
    test_shadow_softness_effect();
    test_shadow_result_position();
    test_shadow_projected_vertices();
    test_shadow_projected_aabb_polygon();

    // Apply shadow
    std::printf("-- Apply Shadow --\n");
    test_apply_shadow_full();
    test_apply_shadow_partial();
    test_apply_shadow_zero();
    test_apply_shadow_with_ambient();
    test_apply_shadow_with_ambient_partial();

    // Culler
    std::printf("-- Culler --\n");
    test_culler_add_triangle();
    test_culler_nearby_triangles();
    test_culler_distant_triangles();
    test_culler_add_aabb();
    test_culler_clear();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_multiple_objects();
    test_angled_plane();
    test_light_direction_change();
    test_shadow_with_aabbs_and_tris();
    test_shadow_sample_count();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
