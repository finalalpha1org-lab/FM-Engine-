// ============================================================================
// FM Engine — Ray Tracing System Tests (Step 29x)
// ============================================================================
#include "../engine/rendering/RayTracing.h"
#include "../engine/rendering/Frustum.h"
#include "../engine/core/Math.h"

#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>

using namespace fm;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_pass; } \
    else { ++g_fail; printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_pass; } \
    else { ++g_fail; printf("  [FAIL] %s:%d: %s (%.6f) vs %s (%.6f)\n", \
        __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

// ---- Config ----
static void test_config() {
    printf("-- Config --\n");
    RayTracingConfig cfg;
    CHECK(cfg.method == RayTracingMethod::BVH);
    CHECK(cfg.maxBounces == 3);
    CHECK_NEAR(cfg.maxDistance, 1000.0f, 0.00001f);
    CHECK(cfg.enabled == true);

    cfg.method = RayTracingMethod::Naive;
    cfg.maxBounces = 5;
    cfg.maxDistance = 500.0f;
    cfg.enabled = false;
    CHECK(cfg.method == RayTracingMethod::Naive);
    CHECK(cfg.maxBounces == 5);
    CHECK_NEAR(cfg.maxDistance, 500.0f, 0.00001f);
    CHECK(cfg.enabled == false);

    RayTracingRenderer r(cfg);
    CHECK(r.method() == RayTracingMethod::Naive);
    CHECK(r.maxBounces() == 5);
    CHECK_NEAR(r.maxDistance(), 500.0f, 0.00001f);
    CHECK(r.isEnabled() == false);

    // setConfig
    RayTracingConfig cfg2;
    cfg2.method = RayTracingMethod::BVH;
    cfg2.maxBounces = 2;
    cfg2.maxDistance = 2000.0f;
    cfg2.enabled = true;
    r.setConfig(cfg2);
    CHECK(r.method() == RayTracingMethod::BVH);
    CHECK(r.maxBounces() == 2);
    CHECK_NEAR(r.maxDistance(), 2000.0f, 0.00001f);
    CHECK(r.isEnabled() == true);
}

// ---- Clamp ----
static void test_clamp() {
    printf("-- Clamp --\n");
    CHECK(RayTracingRenderer::clampMaxBounces(0) == 0);
    CHECK(RayTracingRenderer::clampMaxBounces(3) == 3);
    CHECK(RayTracingRenderer::clampMaxBounces(8) == 8);
    CHECK(RayTracingRenderer::clampMaxBounces(10) == 8);
    CHECK(RayTracingRenderer::clampMaxBounces(-1) == 0);

    CHECK_NEAR(RayTracingRenderer::clampMaxDistance(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampMaxDistance(1000.0f), 1000.0f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampMaxDistance(100000.0f), 100000.0f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampMaxDistance(200000.0f), 100000.0f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampMaxDistance(-10.0f), 0.0f, 0.00001f);

    CHECK_NEAR(RayTracingRenderer::clampChannel(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampChannel(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampChannel(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampChannel(1.5f), 1.0f, 0.00001f);
    CHECK_NEAR(RayTracingRenderer::clampChannel(-0.5f), 0.0f, 0.00001f);
}

// ---- Ray struct ----
static void test_ray() {
    printf("-- Ray --\n");
    Ray ray;
    CHECK_NEAR(ray.origin.x, 0.0f, 0.00001f);
    CHECK_NEAR(ray.origin.y, 0.0f, 0.00001f);
    CHECK_NEAR(ray.origin.z, 0.0f, 0.00001f);
    CHECK_NEAR(ray.direction.x, 0.0f, 0.00001f);
    CHECK_NEAR(ray.direction.y, 0.0f, 0.00001f);
    CHECK_NEAR(ray.direction.z, -1.0f, 0.00001f);
    CHECK_NEAR(ray.maxDistance, 1000.0f, 0.00001f);

    // Constructed ray normalizes direction.
    Ray ray2(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 2.0f));
    CHECK_NEAR(ray2.direction.z, 1.0f, 0.00001f);

    // pointAt
    Ray ray3(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f));
    Vec3 p = ray3.pointAt(5.0f);
    CHECK_NEAR(p.x, 5.0f, 0.00001f);
    CHECK_NEAR(p.y, 0.0f, 0.00001f);
    CHECK_NEAR(p.z, 0.0f, 0.00001f);
}

// ---- Ray-AABB ----
static void test_ray_aabb() {
    printf("-- Ray AABB --\n");

    // Ray origin inside box: should hit at exit point.
    AABB box1(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));
    Ray ray1(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t1 = 0.0f;
    bool hit1 = RayTracingRenderer::rayAABB(ray1, box1, t1);
    CHECK(hit1 == true);
    CHECK_NEAR(t1, 1.0f, 0.00001f);

    // Ray origin outside, hits front face.
    Ray ray2(Vec3(0.0f, 0.0f, -5.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t2 = 0.0f;
    bool hit2 = RayTracingRenderer::rayAABB(ray2, box1, t2);
    CHECK(hit2 == true);
    CHECK_NEAR(t2, 4.0f, 0.00001f);

    // Ray misses (parallel, off to the side).
    Ray ray3(Vec3(5.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t3 = 0.0f;
    bool hit3 = RayTracingRenderer::rayAABB(ray3, box1, t3);
    CHECK(hit3 == false);

    // Ray pointing away from box.
    Ray ray4(Vec3(5.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f));
    float t4 = 0.0f;
    bool hit4 = RayTracingRenderer::rayAABB(ray4, box1, t4);
    CHECK(hit4 == false);

    // Ray hits corner.
    AABB box2(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f));
    Ray ray5(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));
    float t5 = 0.0f;
    bool hit5 = RayTracingRenderer::rayAABB(ray5, box2, t5);
    CHECK(hit5 == true);
    // t = 1/sqrt(3) ≈ 0.57735
    CHECK_NEAR(t5, 1.732051f, 0.01f);

    // Ray along X axis.
    AABB box3(Vec3(10.0f, 0.0f, 0.0f), Vec3(20.0f, 1.0f, 1.0f));
    Ray ray6(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f));
    float t6 = 0.0f;
    bool hit6 = RayTracingRenderer::rayAABB(ray6, box3, t6);
    CHECK(hit6 == true);
    CHECK_NEAR(t6, 10.0f, 0.00001f);
}

// ---- Ray-Sphere ----
static void test_ray_sphere() {
    printf("-- Ray Sphere --\n");

    // Ray hits sphere at origin, radius 1, ray from -5 going +Z.
    Vec3 center(0.0f, 0.0f, 0.0f);
    float radius = 1.0f;
    Ray ray1(Vec3(0.0f, 0.0f, -5.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t1 = 0.0f;
    bool hit1 = RayTracingRenderer::raySphere(ray1, center, radius, t1);
    CHECK(hit1 == true);
    CHECK_NEAR(t1, 4.0f, 0.00001f);

    // Ray misses sphere (off to the side).
    Ray ray2(Vec3(5.0f, 0.0f, -5.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t2 = 0.0f;
    bool hit2 = RayTracingRenderer::raySphere(ray2, center, radius, t2);
    CHECK(hit2 == false);

    // Ray pointing away from sphere.
    Ray ray3(Vec3(0.0f, 0.0f, 5.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t3 = 0.0f;
    bool hit3 = RayTracingRenderer::raySphere(ray3, center, radius, t3);
    CHECK(hit3 == false);

    // Ray origin inside sphere.
    Ray ray4(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t4 = 0.0f;
    bool hit4 = RayTracingRenderer::raySphere(ray4, center, radius, t4);
    CHECK(hit4 == true);
    CHECK_NEAR(t4, 1.0f, 0.00001f);

    // Ray tangent to sphere.
    Ray ray5(Vec3(1.0f, 0.0f, -1.0f), Vec3(0.0f, 0.0f, 1.0f));
    float t5 = 0.0f;
    bool hit5 = RayTracingRenderer::raySphere(ray5, center, radius, t5);
    CHECK(hit5 == true);
    CHECK_NEAR(t5, 1.0f, 0.00001f);
}

// ---- Ray-Triangle (Möller–Trumbore) ----
static void test_ray_triangle() {
    printf("-- Ray Triangle --\n");

    // Triangle in XZ plane at y=0: (0,0,0), (1,0,0), (0,0,1).
    Vec3 v0(0.0f, 0.0f, 0.0f);
    Vec3 v1(1.0f, 0.0f, 0.0f);
    Vec3 v2(0.0f, 0.0f, 1.0f);

    // Ray from (0.5, 1, 0.5) going down (-Y).
    Ray ray1(Vec3(0.5f, 1.0f, 0.5f), Vec3(0.0f, -1.0f, 0.0f));
    float t1 = 0.0f, u1 = 0.0f, v1v = 0.0f;
    bool hit1 = RayTracingRenderer::rayTriangle(ray1, v0, v1, v2, t1, u1, v1v);
    CHECK(hit1 == true);
    CHECK_NEAR(t1, 1.0f, 0.00001f);

    // Ray from above, misses triangle.
    Ray ray2(Vec3(2.0f, 1.0f, 2.0f), Vec3(0.0f, -1.0f, 0.0f));
    float t2 = 0.0f, u2 = 0.0f, v2v = 0.0f;
    bool hit2 = RayTracingRenderer::rayTriangle(ray2, v0, v1, v2, t2, u2, v2v);
    CHECK(hit2 == false);

    // Ray from below (two-sided: back face also hits).
    Ray ray3(Vec3(0.5f, -1.0f, 0.5f), Vec3(0.0f, 1.0f, 0.0f));
    float t3 = 0.0f, u3 = 0.0f, v3v = 0.0f;
    bool hit3 = RayTracingRenderer::rayTriangle(ray3, v0, v1, v2, t3, u3, v3v);
    CHECK(hit3 == true);
    CHECK_NEAR(t3, 1.0f, 0.00001f);

    // Ray hitting edge.
    Ray ray4(Vec3(1.0f, 1.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));
    float t4 = 0.0f, u4 = 0.0f, v4v = 0.0f;
    bool hit4 = RayTracingRenderer::rayTriangle(ray4, v0, v1, v2, t4, u4, v4v);
    CHECK(hit4 == true);
    CHECK_NEAR(t4, 1.0f, 0.00001f);
}

// ---- RayTracingObject ----
static void test_object() {
    printf("-- RayTracingObject --\n");

    // Triangle object.
    RayTracingObject tri;
    tri.type = RayTracingPrimitiveType::Triangle;
    tri.v0 = Vec3(0.0f, 0.0f, 0.0f);
    tri.v1 = Vec3(1.0f, 0.0f, 0.0f);
    tri.v2 = Vec3(0.0f, 0.0f, 1.0f);
    tri.color = Vec3(0.5f, 0.25f, 0.75f);

    AABB triBox = tri.computeAABB();
    CHECK_NEAR(triBox.min.x, 0.0f, 0.00001f);
    CHECK_NEAR(triBox.min.y, 0.0f, 0.00001f);
    CHECK_NEAR(triBox.min.z, 0.0f, 0.00001f);
    CHECK_NEAR(triBox.max.x, 1.0f, 0.00001f);
    CHECK_NEAR(triBox.max.z, 1.0f, 0.00001f);

    // Sphere object.
    RayTracingObject sph;
    sph.type = RayTracingPrimitiveType::Sphere;
    sph.center = Vec3(2.0f, 3.0f, 4.0f);
    sph.radius = 0.5f;
    sph.color = Vec3(1.0f, 0.0f, 0.0f);

    AABB sphBox = sph.computeAABB();
    CHECK_NEAR(sphBox.min.x, 1.5f, 0.00001f);
    CHECK_NEAR(sphBox.min.y, 2.5f, 0.00001f);
    CHECK_NEAR(sphBox.min.z, 3.5f, 0.00001f);
    CHECK_NEAR(sphBox.max.x, 2.5f, 0.00001f);
    CHECK_NEAR(sphBox.max.y, 3.5f, 0.00001f);
    CHECK_NEAR(sphBox.max.z, 4.5f, 0.00001f);
}

// ---- RayTracingScene ----
static void test_scene() {
    printf("-- RayTracingScene --\n");

    RayTracingScene scene;
    CHECK(scene.objectCount() == 0);

    RayTracingObject obj1;
    obj1.type = RayTracingPrimitiveType::Triangle;
    obj1.v0 = Vec3(0.0f, 0.0f, 0.0f);
    obj1.v1 = Vec3(1.0f, 0.0f, 0.0f);
    obj1.v2 = Vec3(0.0f, 0.0f, 1.0f);
    scene.addObject(obj1);
    CHECK(scene.objectCount() == 1);

    RayTracingObject obj2;
    obj2.type = RayTracingPrimitiveType::Sphere;
    obj2.center = Vec3(5.0f, 5.0f, 5.0f);
    obj2.radius = 1.0f;
    scene.addObject(obj2);
    CHECK(scene.objectCount() == 2);

    // World bounds should include both objects.
    CHECK_NEAR(scene.worldBounds.min.x, 0.0f, 0.00001f);
    CHECK_NEAR(scene.worldBounds.max.x, 6.0f, 0.00001f);

    scene.clear();
    CHECK(scene.objectCount() == 0);
}

// ---- intersectObject: Triangle ----
static void test_intersect_triangle() {
    printf("-- Intersect Triangle --\n");

    RayTracingObject tri;
    tri.type = RayTracingPrimitiveType::Triangle;
    tri.v0 = Vec3(0.0f, 0.0f, 0.0f);
    tri.v1 = Vec3(1.0f, 0.0f, 0.0f);
    tri.v2 = Vec3(0.0f, 0.0f, 1.0f);
    tri.color = Vec3(0.5f, 0.5f, 0.5f);

    Ray ray(Vec3(0.5f, 1.0f, 0.5f), Vec3(0.0f, -1.0f, 0.0f));
    RayHit hit;
    bool result = RayTracingRenderer::intersectObject(ray, tri, 100.0f, hit);

    CHECK(result == true);
    CHECK(hit.hit == true);
    CHECK_NEAR(hit.distance, 1.0f, 0.00001f);
    CHECK_NEAR(hit.point.x, 0.5f, 0.00001f);
    CHECK_NEAR(hit.point.y, 0.0f, 0.00001f);
    CHECK_NEAR(hit.point.z, 0.5f, 0.00001f);
    // Normal is flipped to face the ray (points up +Y after flipping).
    CHECK_NEAR(hit.normal.y, 1.0f, 0.0001f);
    CHECK(hit.frontFace == false);
    CHECK_NEAR(hit.color.x, 0.5f, 0.00001f);
}

// ---- intersectObject: Sphere ----
static void test_intersect_sphere() {
    printf("-- Intersect Sphere --\n");

    RayTracingObject sph;
    sph.type = RayTracingPrimitiveType::Sphere;
    sph.center = Vec3(0.0f, 0.0f, 0.0f);
    sph.radius = 1.0f;
    sph.color = Vec3(0.8f, 0.3f, 0.2f);

    Ray ray(Vec3(0.0f, 0.0f, -5.0f), Vec3(0.0f, 0.0f, 1.0f));
    RayHit hit;
    bool result = RayTracingRenderer::intersectObject(ray, sph, 100.0f, hit);

    CHECK(result == true);
    CHECK(hit.hit == true);
    CHECK_NEAR(hit.distance, 4.0f, 0.00001f);
    // Hit point at z = -1 (front of sphere).
    CHECK_NEAR(hit.point.z, -1.0f, 0.00001f);
    // Normal should point toward the ray (i.e., -Z direction).
    CHECK_NEAR(hit.normal.z, -1.0f, 0.0001f);
    CHECK(hit.frontFace == true);
    CHECK_NEAR(hit.color.x, 0.8f, 0.00001f);
}

// ---- BVH build ----
static void test_bvh_build() {
    printf("-- BVH Build --\n");

    std::vector<RayTracingObject> objects;
    // Add several triangles and spheres.
    for (int i = 0; i < 8; ++i) {
        RayTracingObject tri;
        tri.type = RayTracingPrimitiveType::Triangle;
        tri.v0 = Vec3(static_cast<float>(i), 0.0f, 0.0f);
        tri.v1 = Vec3(static_cast<float>(i) + 1.0f, 0.0f, 0.0f);
        tri.v2 = Vec3(static_cast<float>(i), 0.0f, 1.0f);
        tri.color = Vec3(0.5f, 0.5f, 0.5f);
        objects.push_back(tri);
    }

    RayTracingObject sph;
    sph.type = RayTracingPrimitiveType::Sphere;
    sph.center = Vec3(4.0f, 2.0f, 0.0f);
    sph.radius = 0.5f;
    objects.push_back(sph);

    std::vector<RayTracingRenderer::BVHNode> bvh = RayTracingRenderer::buildBVH(objects);

    // BVH should have at least one node.
    CHECK(!bvh.empty());
    // Root node should be interior (not leaf) for > 2 objects.
    CHECK(bvh[0].isLeaf == false);

    // All object indices should be reachable.
    int totalIndices = 0;
    for (const auto& node : bvh) {
        if (node.isLeaf) {
            totalIndices += static_cast<int>(node.objectIndices.size());
        }
    }
    CHECK(totalIndices == 9);  // 8 triangles + 1 sphere
}

// ---- BVH traversal ----
static void test_bvh_traverse() {
    printf("-- BVH Traverse --\n");

    std::vector<RayTracingObject> objects;
    // Ground plane triangle.
    RayTracingObject ground;
    ground.type = RayTracingPrimitiveType::Triangle;
    ground.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    ground.color = Vec3(0.2f, 0.6f, 0.2f);
    objects.push_back(ground);

    // A sphere.
    RayTracingObject sph;
    sph.type = RayTracingPrimitiveType::Sphere;
    sph.center = Vec3(0.0f, 2.0f, 0.0f);
    sph.radius = 1.0f;
    sph.color = Vec3(1.0f, 0.0f, 0.0f);
    objects.push_back(sph);

    std::vector<RayTracingRenderer::BVHNode> bvh = RayTracingRenderer::buildBVH(objects);

    // Ray hitting the sphere.
    Ray ray1(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));
    RayHit hit1;
    bool result1 = RayTracingRenderer::traverseBVH(ray1, objects, bvh, 0, 100.0f, hit1);
    CHECK(result1 == true);
    CHECK(hit1.hit == true);
    CHECK_NEAR(hit1.distance, 2.0f, 0.001f);  // 5 - 3 = 2 (to sphere top at y=3)
    CHECK_NEAR(hit1.color.x, 1.0f, 0.0001f);  // sphere color

    // Ray hitting the ground.
    Ray ray2(Vec3(0.0f, 5.0f, 5.0f), Vec3(0.0f, -1.0f, 0.0f));
    RayHit hit2;
    bool result2 = RayTracingRenderer::traverseBVH(ray2, objects, bvh, 0, 100.0f, hit2);
    CHECK(result2 == true);
    CHECK(hit2.hit == true);
    CHECK_NEAR(hit2.color.x, 0.2f, 0.0001f);  // ground color
}

// ---- Shade Diffuse ----
static void test_shade_diffuse() {
    printf("-- Shade Diffuse --\n");

    RayHit hit;
    hit.hit = true;
    hit.point = Vec3(0.0f, 0.0f, 0.0f);
    hit.normal = Vec3(0.0f, 1.0f, 0.0f);
    hit.color = Vec3(0.5f, 0.5f, 0.5f);

    Vec3 lightPos(0.0f, 10.0f, 0.0f);
    Vec3 lightColor(1.0f, 1.0f, 1.0f);

    // Light directly above: full diffuse.
    Vec3 shaded1 = RayTracingRenderer::shadeDiffuse(hit, lightPos, lightColor, 0.1f);
    // ambient = 0.5 * 0.1 = 0.05, diffuse = 0.5 * 1.0 * 1.0 * atten
    // atten = 1/(1 + 0.01 * 100) = 1/2 = 0.5
    // diffuse = 0.5 * 0.5 = 0.25
    // total = 0.05 + 0.25 = 0.3
    CHECK_NEAR(shaded1.x, 0.3f, 0.001f);

    // Light from the side: no diffuse (dot = 0).
    Vec3 lightPos2(10.0f, 0.0f, 0.0f);
    Vec3 shaded2 = RayTracingRenderer::shadeDiffuse(hit, lightPos2, lightColor, 0.1f);
    // Only ambient: 0.5 * 0.1 = 0.05
    CHECK_NEAR(shaded2.x, 0.05f, 0.001f);
}

// ---- traceRay: primary hit ----
static void test_trace_ray_primary() {
    printf("-- TraceRay Primary --\n");

    RayTracingConfig cfg;
    cfg.method = RayTracingMethod::BVH;
    cfg.maxBounces = 0;
    cfg.maxDistance = 100.0f;
    RayTracingRenderer r(cfg);

    RayTracingScene scene;
    RayTracingObject ground;
    ground.type = RayTracingPrimitiveType::Triangle;
    ground.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    ground.color = Vec3(0.3f, 0.6f, 0.9f);
    scene.addObject(ground);

    RayTracingInput input;
    input.ray = Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));
    input.lightPosition = Vec3(0.0f, 10.0f, 0.0f);
    input.lightColor = Vec3(1.0f, 1.0f, 1.0f);
    input.ambientStrength = 0.2f;

    RayTracingResult result = r.traceRay(input, scene);
    CHECK(result.valid == true);
    CHECK(result.primaryHit.hit == true);
    CHECK_NEAR(result.primaryHit.distance, 5.0f, 0.01f);
    CHECK_NEAR(result.primaryHit.color.x, 0.3f, 0.0001f);
    CHECK(result.bouncesUsed == 0);
}

// ---- traceRay: no hit ----
static void test_trace_ray_no_hit() {
    printf("-- TraceRay No Hit --\n");

    RayTracingConfig cfg;
    cfg.maxBounces = 0;
    RayTracingRenderer r(cfg);

    RayTracingScene scene;
    RayTracingObject ground;
    ground.type = RayTracingPrimitiveType::Triangle;
    ground.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    scene.addObject(ground);

    RayTracingInput input;
    // Ray pointing away from the ground.
    input.ray = Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));

    RayTracingResult result = r.traceRay(input, scene);
    CHECK(result.valid == true);
    CHECK(result.primaryHit.hit == false);
    CHECK_NEAR(result.color.x, 0.0f, 0.0001f);
}

// ---- traceRay: reflection ----
static void test_trace_ray_reflection() {
    printf("-- TraceRay Reflection --\n");

    RayTracingConfig cfg;
    cfg.method = RayTracingMethod::BVH;
    cfg.maxBounces = 1;
    cfg.maxDistance = 100.0f;
    RayTracingRenderer r(cfg);

    RayTracingScene scene;
    // Mirror-like floor.
    RayTracingObject floor;
    floor.type = RayTracingPrimitiveType::Triangle;
    floor.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    floor.v1 = Vec3(10.0f, 0.0f, 10.0f);
    floor.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    floor.color = Vec3(0.5f, 0.5f, 0.5f);
    scene.addObject(floor);

    // A sphere above the floor.
    RayTracingObject sph;
    sph.type = RayTracingPrimitiveType::Sphere;
    sph.center = Vec3(0.0f, 3.0f, 0.0f);
    sph.radius = 1.0f;
    sph.color = Vec3(1.0f, 0.2f, 0.1f);
    scene.addObject(sph);

    RayTracingInput input;
    // Ray pointing down at floor, should reflect and hit sphere.
    input.ray = Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));
    input.lightPosition = Vec3(0.0f, 10.0f, 0.0f);
    input.lightColor = Vec3(1.0f, 1.0f, 1.0f);
    input.ambientStrength = 0.1f;

    RayTracingResult result = r.traceRay(input, scene);
    CHECK(result.valid == true);
    CHECK(result.primaryHit.hit == true);
    // Primary hit should be the sphere (closer than floor).
    CHECK_NEAR(result.primaryHit.color.x, 1.0f, 0.0001f);
    // Reflection bounce should have been used.
    CHECK(result.bouncesUsed >= 1);
}

// ---- traceRay: disabled ----
static void test_trace_ray_disabled() {
    printf("-- TraceRay Disabled --\n");

    RayTracingConfig cfg;
    cfg.enabled = false;
    RayTracingRenderer r(cfg);

    RayTracingScene scene;
    RayTracingObject ground;
    ground.type = RayTracingPrimitiveType::Triangle;
    ground.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    scene.addObject(ground);

    RayTracingInput input;
    input.ray = Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));

    RayTracingResult result = r.traceRay(input, scene);
    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.0f, 0.0001f);
}

// ---- traceRay: naive vs BVH ----
static void test_trace_ray_naive_vs_bvh() {
    printf("-- TraceRay Naive vs BVH --\n");

    RayTracingScene scene;
    // Add a ground plane quad (two triangles).
    RayTracingObject ground1;
    ground1.type = RayTracingPrimitiveType::Triangle;
    ground1.v0 = Vec3(-10.0f, 0.0f, -10.0f);
    ground1.v1 = Vec3(10.0f, 0.0f, -10.0f);
    ground1.v2 = Vec3(10.0f, 0.0f, 10.0f);
    ground1.color = Vec3(0.5f, 0.5f, 0.5f);
    scene.addObject(ground1);
    RayTracingObject ground2;
    ground2.type = RayTracingPrimitiveType::Triangle;
    ground2.v0 = Vec3(-10.0f, 0.0f, -10.0f);
    ground2.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground2.v2 = Vec3(-10.0f, 0.0f, 10.0f);
    ground2.color = Vec3(0.5f, 0.5f, 0.5f);
    scene.addObject(ground2);

    RayTracingInput input;
    input.ray = Ray(Vec3(0.5f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));
    input.lightPosition = Vec3(0.0f, 10.0f, 0.0f);
    input.lightColor = Vec3(1.0f, 1.0f, 1.0f);
    input.ambientStrength = 0.2f;

    RayTracingConfig cfgBVH;
    cfgBVH.method = RayTracingMethod::BVH;
    cfgBVH.maxBounces = 0;
    RayTracingRenderer rBVH(cfgBVH);

    RayTracingConfig cfgNaive;
    cfgNaive.method = RayTracingMethod::Naive;
    cfgNaive.maxBounces = 0;
    RayTracingRenderer rNaive(cfgNaive);

    RayTracingResult resultBVH = rBVH.traceRay(input, scene);
    RayTracingResult resultNaive = rNaive.traceRay(input, scene);

    CHECK(resultBVH.valid == true);
    CHECK(resultNaive.valid == true);
    CHECK(resultBVH.primaryHit.hit == true);
    CHECK(resultNaive.primaryHit.hit == true);
    // Both should find the same hit distance.
    CHECK_NEAR(resultBVH.primaryHit.distance, resultNaive.primaryHit.distance, 0.0001f);
    CHECK_NEAR(resultBVH.color.x, resultNaive.color.x, 0.0001f);
}

// ---- traceRay: empty scene ----
static void test_trace_ray_empty_scene() {
    printf("-- TraceRay Empty Scene --\n");

    RayTracingRenderer r;
    RayTracingScene scene;  // empty

    RayTracingInput input;
    input.ray = Ray(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f));

    RayTracingResult result = r.traceRay(input, scene);
    CHECK(result.valid == true);
    CHECK(result.primaryHit.hit == false);
    CHECK_NEAR(result.color.x, 0.0f, 0.0001f);
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    printf("-- applyToBuffer --\n");

    RayTracingConfig cfg;
    cfg.maxBounces = 0;
    RayTracingRenderer r(cfg);

    RayTracingScene scene;
    RayTracingObject ground;
    ground.type = RayTracingPrimitiveType::Triangle;
    ground.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    ground.color = Vec3(0.3f, 0.6f, 0.9f);
    scene.addObject(ground);

    std::vector<RayTracingInput> inputs;
    // 3 rays: hitting ground, missing, hitting ground.
    inputs.push_back({Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f)),
                      Vec3(0.0f, 10.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f), 0.2f});
    inputs.push_back({Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f)),
                      Vec3(0.0f, 10.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f), 0.2f});
    inputs.push_back({Ray(Vec3(0.0f, 5.0f, 5.0f), Vec3(0.0f, -1.0f, 0.0f)),
                      Vec3(0.0f, 10.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f), 0.2f});

    std::vector<Vec3> out;
    r.applyToBuffer(inputs, scene, out);

    CHECK(out.size() == 3);
    // Ray 1: hits ground → non-zero color.
    CHECK(out[0].x > 0.0f);
    CHECK(out[0].y > 0.0f);
    // Ray 2: misses → black.
    CHECK_NEAR(out[1].x, 0.0f, 0.0001f);
    // Ray 3: hits ground → non-zero color.
    CHECK(out[2].x > 0.0f);
}

// ---- Accessors ----
static void test_accessors() {
    printf("-- Accessors --\n");
    RayTracingRenderer r;

    CHECK(r.method() == RayTracingMethod::BVH);
    CHECK(r.maxBounces() == 3);
    CHECK_NEAR(r.maxDistance(), 1000.0f, 0.00001f);
    CHECK(r.isEnabled() == true);

    r.setMethod(RayTracingMethod::Naive);
    CHECK(r.method() == RayTracingMethod::Naive);

    r.setMaxBounces(5);
    CHECK(r.maxBounces() == 5);

    r.setMaxBounces(10);
    CHECK(r.maxBounces() == 8);

    r.setMaxBounces(-1);
    CHECK(r.maxBounces() == 0);

    r.setMaxDistance(500.0f);
    CHECK_NEAR(r.maxDistance(), 500.0f, 0.00001f);

    r.setMaxDistance(200000.0f);
    CHECK_NEAR(r.maxDistance(), 100000.0f, 0.00001f);

    r.setEnabled(false);
    CHECK(r.isEnabled() == false);

    r.setEnabled(true);
    CHECK(r.isEnabled() == true);
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    printf("-- Full Pipeline --\n");

    RayTracingRenderer r1;

    // Build a scene with ground + sphere.
    RayTracingScene scene;
    RayTracingObject ground;
    ground.type = RayTracingPrimitiveType::Triangle;
    ground.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    ground.color = Vec3(0.2f, 0.5f, 0.8f);
    scene.addObject(ground);

    RayTracingObject sph;
    sph.type = RayTracingPrimitiveType::Sphere;
    sph.center = Vec3(0.0f, 2.0f, 0.0f);
    sph.radius = 1.0f;
    sph.color = Vec3(1.0f, 0.3f, 0.1f);
    scene.addObject(sph);

    // Ray hitting sphere.
    RayTracingInput input;
    input.ray = Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));
    input.lightPosition = Vec3(0.0f, 10.0f, 0.0f);
    input.lightColor = Vec3(1.0f, 1.0f, 1.0f);
    input.ambientStrength = 0.15f;

    RayTracingResult result = r1.traceRay(input, scene);
    CHECK(result.valid == true);
    CHECK(result.primaryHit.hit == true);
    CHECK_NEAR(result.primaryHit.color.x, 1.0f, 0.0001f);
    CHECK(result.color.x > 0.0f);
    CHECK(result.color.y > 0.0f);
    CHECK(result.color.z > 0.0f);

    // Toggle off → black.
    r1.setEnabled(false);
    RayTracingResult result2 = r1.traceRay(input, scene);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 0.0f, 0.0001f);

    // Re-enable with reflection.
    r1.setEnabled(true);
    r1.setMaxBounces(2);
    RayTracingResult result3 = r1.traceRay(input, scene);
    CHECK(result3.valid == true);
    CHECK(result3.primaryHit.hit == true);

    // Full buffer passthrough when disabled.
    r1.setEnabled(false);
    std::vector<RayTracingInput> inputs;
    for (int i = 0; i < 4; ++i) {
        inputs.push_back({Ray(Vec3(static_cast<float>(i), 5.0f, 5.0f),
                             Vec3(0.0f, -1.0f, 0.0f)),
                         Vec3(0.0f, 10.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f), 0.2f});
    }
    std::vector<Vec3> out;
    r1.applyToBuffer(inputs, scene, out);
    CHECK(out.size() == 4);
    for (int i = 0; i < 4; ++i) {
        CHECK_NEAR(out[i].x, 0.0f, 0.0001f);
        CHECK_NEAR(out[i].y, 0.0f, 0.0001f);
        CHECK_NEAR(out[i].z, 0.0f, 0.0001f);
    }

    // Full buffer with tracing.
    r1.setEnabled(true);
    r1.setMaxBounces(0);
    std::vector<Vec3> out2;
    r1.applyToBuffer(inputs, scene, out2);
    CHECK(out2.size() == 4);
    // All rays should hit ground (non-zero color).
    for (int i = 0; i < 4; ++i) {
        CHECK(out2[i].x > 0.0f);
    }
}

// ---- Determinism ----
static void test_determinism() {
    printf("-- Determinism --\n");

    RayTracingRenderer r;

    RayTracingScene scene;
    RayTracingObject ground;
    ground.type = RayTracingPrimitiveType::Triangle;
    ground.v0 = Vec3(-10.0f, 0.0f, 10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, 10.0f);
    ground.v2 = Vec3(-10.0f, 0.0f, -10.0f);
    ground.color = Vec3(0.3f, 0.6f, 0.9f);
    scene.addObject(ground);

    RayTracingObject sph;
    sph.type = RayTracingPrimitiveType::Sphere;
    sph.center = Vec3(0.0f, 2.0f, 0.0f);
    sph.radius = 1.0f;
    sph.color = Vec3(1.0f, 0.2f, 0.1f);
    scene.addObject(sph);

    RayTracingInput input;
    input.ray = Ray(Vec3(0.0f, 5.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f));
    input.lightPosition = Vec3(0.0f, 10.0f, 0.0f);
    input.lightColor = Vec3(1.0f, 1.0f, 1.0f);
    input.ambientStrength = 0.2f;

    RayTracingResult r1 = r.traceRay(input, scene);
    RayTracingResult r2 = r.traceRay(input, scene);

    CHECK_NEAR(r1.color.x, r2.color.x, 0.0001f);
    CHECK_NEAR(r1.color.y, r2.color.y, 0.0001f);
    CHECK_NEAR(r1.color.z, r2.color.z, 0.0001f);
    CHECK_NEAR(r1.primaryHit.distance, r2.primaryHit.distance, 0.0001f);
    CHECK_NEAR(r1.totalDistance, r2.totalDistance, 0.0001f);
    CHECK(r1.bouncesUsed == r2.bouncesUsed);

    // applyToBuffer determinism
    std::vector<RayTracingInput> inputs;
    for (int i = 0; i < 4; ++i) {
        inputs.push_back({Ray(Vec3(static_cast<float>(i), 5.0f, 5.0f),
                             Vec3(0.0f, -1.0f, 0.0f)),
                         Vec3(0.0f, 10.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f), 0.2f});
    }
    std::vector<Vec3> out1, out2;
    r.applyToBuffer(inputs, scene, out1);
    r.applyToBuffer(inputs, scene, out2);
    for (int i = 0; i < 4; ++i) {
        CHECK_NEAR(out1[i].x, out2[i].x, 0.0001f);
        CHECK_NEAR(out1[i].y, out2[i].y, 0.0001f);
        CHECK_NEAR(out1[i].z, out2[i].z, 0.0001f);
    }
}

int main() {
    printf("=== Ray Tracing System Tests (Step 29x) ===\n\n");

    test_config();
    test_clamp();
    test_ray();
    test_ray_aabb();
    test_ray_sphere();
    test_ray_triangle();
    test_object();
    test_scene();
    test_intersect_triangle();
    test_intersect_sphere();
    test_bvh_build();
    test_bvh_traverse();
    test_shade_diffuse();
    test_trace_ray_primary();
    test_trace_ray_no_hit();
    test_trace_ray_reflection();
    test_trace_ray_disabled();
    test_trace_ray_naive_vs_bvh();
    test_trace_ray_empty_scene();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();
    test_determinism();

    printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
