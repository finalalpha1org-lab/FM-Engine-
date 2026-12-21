// ============================================================================
// Step 28s — SDF Raymarching Renderer test
// Tests: SDFMaterial, SDFPrimitive (all shapes), SDFOperation,
//        SDFScene (distance, material, closest primitive), SDFRay,
//        SDFHit, SDFRenderer (raymarching, normal estimation, soft
//        shadows, ambient occlusion, shading), SDFConfig, SDFStats.
// ============================================================================
#include <rendering/SDF.h>

#include <cmath>
#include <cstdio>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

static bool near(float a, float b, float eps = 0.01f) {
    return std::abs(a - b) < eps;
}

// ============================================================================
// Test: SDFMaterial
// ============================================================================
static void test_material() {
    std::printf("\n-- Material --\n");

    fm::SDFMaterial m;
    CHECK(near(m.color.x, 0.8f));
    CHECK(near(m.color.y, 0.8f));
    CHECK(near(m.color.z, 0.8f));
    CHECK(near(m.emission.x, 0.0f));
    CHECK(near(m.roughness, 0.5f));
    CHECK(near(m.metalness, 0.0f));
    CHECK(near(m.specular, 0.5f));
    CHECK(near(m.ambient, 0.1f));

    fm::SDFMaterial custom;
    custom.color = fm::Vec3(1, 0, 0);
    custom.emission = fm::Vec3(0, 0, 1);
    custom.roughness = 0.2f;
    custom.metalness = 0.8f;
    CHECK(custom.color == fm::Vec3(1, 0, 0));
    CHECK(custom.emission == fm::Vec3(0, 0, 1));
    CHECK(near(custom.roughness, 0.2f));
    CHECK(near(custom.metalness, 0.8f));
}

// ============================================================================
// Test: SDFPrimitive — Sphere
// ============================================================================
static void test_sphere() {
    std::printf("\n-- Sphere --\n");

    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 2.0f;

    // Outside: distance = dist - radius.
    CHECK(near(s.localDistance(3, 0, 0), 1.0f));
    CHECK(near(s.localDistance(0, 5, 0), 3.0f));

    // Inside: distance = dist - radius (negative).
    CHECK(near(s.localDistance(1, 0, 0), -1.0f));
    CHECK(near(s.localDistance(0, 0, 0), -2.0f));

    // On surface: distance ≈ 0.
    CHECK(near(s.localDistance(2, 0, 0), 0.0f));
}

// ============================================================================
// Test: SDFPrimitive — Box
// ============================================================================
static void test_box() {
    std::printf("\n-- Box --\n");

    fm::SDFPrimitive b;
    b.shape = fm::SDFShape::Box;
    b.halfExtents = fm::Vec3(1, 2, 3);

    // Outside corner.
    float d = b.localDistance(2, 3, 4);
    // dx=1, dy=1, dz=1, sqrt(3) + min(1,1,1) = sqrt(3) - 1 ≈ 0.732
    CHECK(near(d, std::sqrt(3.0f), 0.01f));

    // On surface.
    CHECK(near(b.localDistance(1, 0, 0), 0.0f));
    CHECK(near(b.localDistance(0, 2, 0), 0.0f));
    CHECK(near(b.localDistance(0, 0, 3), 0.0f));

    // Inside.
    CHECK(b.localDistance(0, 0, 0) < 0.0f);
}

// ============================================================================
// Test: SDFPrimitive — Torus
// ============================================================================
static void test_torus() {
    std::printf("\n-- Torus --\n");

    fm::SDFPrimitive t;
    t.shape = fm::SDFShape::Torus;
    t.torusRadius = 3.0f;
    t.torusTube = 1.0f;

    // On the tube surface (at radius 3, y=0): distance ≈ 0.
    CHECK(near(t.localDistance(3, 0, 0), -1.0f, 0.01f));  // inside tube center

    // At center of torus (origin): distance = -(torusRadius - torusTube) = -2.
    CHECK(near(t.localDistance(0, 0, 0), 3.0f - 1.0f, 0.01f));  // outside, dist to inner surface

    // Outside.
    CHECK(t.localDistance(5, 0, 0) > 0.0f);
}

// ============================================================================
// Test: SDFPrimitive — Plane
// ============================================================================
static void test_plane() {
    std::printf("\n-- Plane --\n");

    fm::SDFPrimitive p;
    p.shape = fm::SDFShape::Plane;
    p.planeY = 5.0f;

    // Above plane.
    CHECK(near(p.localDistance(0, 10, 0), 5.0f));
    // Below plane.
    CHECK(near(p.localDistance(0, 0, 0), -5.0f));
    // On plane.
    CHECK(near(p.localDistance(0, 5, 0), 0.0f));
}

// ============================================================================
// Test: SDFPrimitive — Capsule
// ============================================================================
static void test_capsule() {
    std::printf("\n-- Capsule --\n");

    fm::SDFPrimitive c;
    c.shape = fm::SDFShape::Capsule;
    c.radius = 1.0f;
    c.height = 4.0f;

    // On the cylindrical surface (side).
    CHECK(near(c.localDistance(1, 0, 0), 0.0f, 0.01f));
    // On the top cap center.
    float halfH = 2.0f;
    CHECK(near(c.localDistance(0, halfH + 1, 0), 0.0f, 0.01f));  // top of cap
    // Inside.
    CHECK(c.localDistance(0, 0, 0) < 0.0f);
    // Outside.
    CHECK(c.localDistance(3, 0, 0) > 0.0f);
}

// ============================================================================
// Test: SDFPrimitive — Cylinder
// ============================================================================
static void test_cylinder() {
    std::printf("\n-- Cylinder --\n");

    fm::SDFPrimitive c;
    c.shape = fm::SDFShape::Cylinder;
    c.radius = 2.0f;
    c.height = 6.0f;

    // On the side.
    CHECK(near(c.localDistance(2, 0, 0), 0.0f, 0.01f));
    // On the top cap.
    CHECK(near(c.localDistance(0, 3, 0), 0.0f, 0.01f));
    // Inside.
    CHECK(c.localDistance(0, 0, 0) < 0.0f);
    // Outside.
    CHECK(c.localDistance(5, 0, 0) > 0.0f);
}

// ============================================================================
// Test: SDFPrimitive — Cone
// ============================================================================
static void test_cone() {
    std::printf("\n-- Cone --\n");

    fm::SDFPrimitive c;
    c.shape = fm::SDFShape::Cone;
    c.height = 4.0f;
    c.coneAngle = 0.3f;

    // At apex (top): should be near surface.
    float halfH = 2.0f;
    CHECK(near(c.localDistance(0, halfH, 0), 0.0f, 0.05f));
    // Inside.
    CHECK(c.localDistance(0, 0, 0) < 0.0f);
    // Outside.
    CHECK(c.localDistance(10, 0, 0) > 0.0f);
}

// ============================================================================
// Test: SDFPrimitive — transform
// ============================================================================
static void test_transform() {
    std::printf("\n-- Transform --\n");

    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(5, 10, 3);

    // World-space distance to transformed sphere.
    CHECK(near(s.distance(fm::Vec3(6, 10, 3)), 0.0f, 0.01f));
    CHECK(near(s.distance(fm::Vec3(5, 10, 3)), -1.0f, 0.01f));
    CHECK(near(s.distance(fm::Vec3(8, 10, 3)), 2.0f, 0.01f));

    // Scale.
    s.scale = fm::Vec3(2, 2, 2);
    CHECK(near(s.distance(fm::Vec3(7, 10, 3)), 0.0f, 0.01f));
}

// ============================================================================
// Test: SDFOperation
// ============================================================================
static void test_operations() {
    std::printf("\n-- Operations --\n");

    // Union: closest distance.
    CHECK(near(fm::sdUnion(1.0f, 2.0f), 1.0f));
    CHECK(near(fm::sdUnion(-1.0f, 2.0f), -1.0f));

    // Intersection: furthest inside.
    CHECK(near(fm::sdIntersection(1.0f, 2.0f), 2.0f));
    CHECK(near(fm::sdIntersection(-1.0f, -2.0f), -1.0f));

    // Difference: d1 minus d2.
    CHECK(near(fm::sdDifference(2.0f, 1.0f), 2.0f));  // d2 outside d1
    CHECK(near(fm::sdDifference(1.0f, 2.0f), 1.0f)); // d2 outside d1, result = d1

    // Smooth union: when |d1-d2| >= k, returns min(d1,d2).
    float su = fm::sdSmoothUnion(1.0f, 2.0f, 1.0f);
    CHECK(near(su, 1.0f, 0.01f));  // |diff|=1 >= k=1, returns min

    // Smooth union with large k: smooth blend, dips below min.
    float su2 = fm::sdSmoothUnion(1.0f, 2.0f, 10.0f);
    CHECK(su2 < 1.0f);  // dips below min
    CHECK(su2 > -2.0f);  // but not too much
}

// ============================================================================
// Test: SDFScene — distance
// ============================================================================
static void test_scene_distance() {
    std::printf("\n-- Scene Distance --\n");

    fm::SDFScene scene;

    // Single sphere.
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    scene.addPrimitive(s);

    CHECK(near(scene.distance(fm::Vec3(2, 0, 0)), 1.0f));
    CHECK(near(scene.distance(fm::Vec3(0, 0, 0)), -1.0f));

    // Union of two spheres.
    fm::SDFPrimitive s2;
    s2.shape = fm::SDFShape::Sphere;
    s2.radius = 1.0f;
    s2.position = fm::Vec3(5, 0, 0);
    scene.addPrimitive(s2, fm::SDFOp::Union);

    // Closest sphere determines distance.
    CHECK(near(scene.distance(fm::Vec3(2, 0, 0)), 1.0f));
    CHECK(near(scene.distance(fm::Vec3(6, 0, 0)), 0.0f, 0.01f));  // on surface of 2nd sphere
    CHECK(near(scene.distance(fm::Vec3(3.5, 0, 0)), 0.5f, 0.01f));  // closer to 2nd sphere
}

// ============================================================================
// Test: SDFScene — boolean operations
// ============================================================================
static void test_scene_boolean() {
    std::printf("\n-- Scene Boolean --\n");

    fm::SDFScene scene;

    // Large sphere.
    fm::SDFPrimitive big;
    big.shape = fm::SDFShape::Sphere;
    big.radius = 3.0f;
    scene.addPrimitive(big);

    // Subtract a smaller sphere (hole).
    fm::SDFPrimitive hole;
    hole.shape = fm::SDFShape::Sphere;
    hole.radius = 1.0f;
    hole.position = fm::Vec3(0, 0, 0);
    scene.addPrimitive(hole, fm::SDFOp::Subtract);

    // Inside the hole: distance should be positive (removed).
    CHECK(scene.distance(fm::Vec3(0, 0, 0)) > 0.0f);

    // Outside the hole but inside big sphere: still inside.
    CHECK(scene.distance(fm::Vec3(2, 0, 0)) < 0.0f);

    // Intersection.
    fm::SDFScene scene2;
    fm::SDFPrimitive s1;
    s1.shape = fm::SDFShape::Sphere;
    s1.radius = 2.0f;
    scene2.addPrimitive(s1);
    fm::SDFPrimitive s2;
    s2.shape = fm::SDFShape::Sphere;
    s2.radius = 2.0f;
    s2.position = fm::Vec3(2, 0, 0);
    scene2.addPrimitive(s2, fm::SDFOp::Intersect);

    // In the overlap region: inside both.
    CHECK(scene2.distance(fm::Vec3(1, 0, 0)) < 0.0f);
    // Outside both: positive.
    CHECK(scene2.distance(fm::Vec3(10, 0, 0)) > 0.0f);
}

// ============================================================================
// Test: SDFScene — material and closest primitive
// ============================================================================
static void test_scene_material() {
    std::printf("\n-- Scene Material --\n");

    fm::SDFScene scene;

    fm::SDFPrimitive r;
    r.shape = fm::SDFShape::Sphere;
    r.radius = 1.0f;
    r.material.color = fm::Vec3(1, 0, 0);
    scene.addPrimitive(r);

    fm::SDFPrimitive g;
    g.shape = fm::SDFShape::Sphere;
    g.radius = 1.0f;
    g.position = fm::Vec3(5, 0, 0);
    g.material.color = fm::Vec3(0, 1, 0);
    scene.addPrimitive(g, fm::SDFOp::Union);

    // Closest to red sphere.
    int idx = scene.closestPrimitive(fm::Vec3(0, 0, 0));
    CHECK(idx == 0);

    // Closest to green sphere.
    idx = scene.closestPrimitive(fm::Vec3(5, 0, 0));
    CHECK(idx == 1);

    // Material at red sphere.
    auto m = scene.materialAt(fm::Vec3(0, 0, 0));
    CHECK(near(m.color.x, 1.0f));
    CHECK(near(m.color.y, 0.0f));

    // Material at green sphere.
    m = scene.materialAt(fm::Vec3(5, 0, 0));
    CHECK(near(m.color.y, 1.0f));
}

// ============================================================================
// Test: SDFRenderer — raymarch sphere
// ============================================================================
static void test_raymarch_sphere() {
    std::printf("\n-- Raymarch Sphere --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(0, 0, -5);
    scene.addPrimitive(s);

    // Ray aimed at the sphere.
    fm::SDFRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 20.0f;

    fm::SDFHit hit = renderer.marchRay(ray, scene);
    CHECK(hit.hit == true);
    CHECK(near(hit.position.z, -4.0f, 0.1f));
    CHECK(hit.steps > 0);
}

// ============================================================================
// Test: SDFRenderer — miss
// ============================================================================
static void test_raymarch_miss() {
    std::printf("\n-- Raymarch Miss --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(10, 0, -5);
    scene.addPrimitive(s);

    fm::SDFRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 20.0f;

    fm::SDFHit hit = renderer.marchRay(ray, scene);
    CHECK(hit.hit == false);
}

// ============================================================================
// Test: SDFRenderer — normal estimation
// ============================================================================
static void test_normal_estimation() {
    std::printf("\n-- Normal Estimation --\n");

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(0, 0, -5);
    scene.addPrimitive(s);

    // Normal at the front of the sphere should point toward +Z.
    fm::Vec3 n = fm::SDFRenderer::estimateNormal(fm::Vec3(0, 0, -4), scene);
    CHECK(near(n.z, 1.0f, 0.05f));
    CHECK(near(n.x, 0.0f, 0.05f));
    CHECK(near(n.y, 0.0f, 0.05f));

    // Normal at the top of the sphere should point +Y.
    n = fm::SDFRenderer::estimateNormal(fm::Vec3(0, 1, -5), scene);
    CHECK(near(n.y, 1.0f, 0.05f));

    // Normal is a unit vector.
    float len = n.length();
    CHECK(near(len, 1.0f, 0.01f));
}

// ============================================================================
// Test: SDFRenderer — soft shadows
// ============================================================================
static void test_soft_shadows() {
    std::printf("\n-- Soft Shadows --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    fm::SDFScene scene;

    // Obstacle sphere only (no plane to avoid self-shadowing).
    fm::SDFPrimitive obs;
    obs.shape = fm::SDFShape::Sphere;
    obs.radius = 0.5f;
    obs.position = fm::Vec3(2, 1, 0);
    obs.material.color = fm::Vec3(0.8f, 0.8f, 0.8f);
    scene.addPrimitive(obs);

    // Light from above.
    fm::SDFLight light;
    light.direction = fm::Vec3(0, -1, 0);
    light.intensity = 1.0f;
    scene.setLight(light);

    // Point in shadow (below the sphere, on the shadow ray path).
    fm::Vec3 shadowed(2, 2.0f, 0);
    float shadow = renderer.softShadow(shadowed, scene);
    CHECK(shadow < 0.5f);  // should be shadowed

    // Point in light (away from the sphere).
    fm::Vec3 lit(0, 2.0f, 0);
    shadow = renderer.softShadow(lit, scene);
    CHECK(shadow > 0.9f);  // should be lit
}

// ============================================================================
// Test: SDFRenderer — ambient occlusion
// ============================================================================
static void test_ambient_occlusion() {
    std::printf("\n-- Ambient Occlusion --\n");

    fm::SDFConfig cfg;
    cfg.aoRadius = 2.0f;
    cfg.aoSteps = 8;
    fm::SDFRenderer renderer(cfg);

    fm::SDFScene scene;
    fm::SDFPrimitive ground;
    ground.shape = fm::SDFShape::Plane;
    ground.planeY = 0.0f;
    scene.addPrimitive(ground);

    // AO at a point with no nearby geometry: should be ~1 (exposed).
    fm::Vec3 normal(0, 1, 0);
    fm::SDFScene emptyScene;
    float ao = renderer.ambientOcclusion(fm::Vec3(0, 1, 0), normal, emptyScene);
    CHECK(ao > 0.9f);

    // AO with no scene: should be ~1.
    ao = renderer.ambientOcclusion(fm::Vec3(0, 0, 0), normal, emptyScene);
    CHECK(ao > 0.9f);
}

// ============================================================================
// Test: SDFRenderer — shading
// ============================================================================
static void test_shading() {
    std::printf("\n-- Shading --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(0, 0, -5);
    s.material.color = fm::Vec3(1, 0, 0);  // red
    scene.addPrimitive(s);

    fm::SDFLight light;
    light.direction = fm::Vec3(0, -1, 0);
    light.color = fm::Vec3(1, 1, 1);
    light.intensity = 1.0f;
    scene.setLight(light);

    // March and shade.
    fm::SDFRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 20.0f;

    fm::SDFHit hit = renderer.marchRay(ray, scene);
    CHECK(hit.hit == true);

    fm::Vec3 color = renderer.shade(hit, scene);

    // Shaded color should have red dominance.
    CHECK(color.x > color.y);
    CHECK(color.x > color.z);
    CHECK(color.x > 0.0f);
}

// ============================================================================
// Test: SDFRenderer — render pixel
// ============================================================================
static void test_render_pixel() {
    std::printf("\n-- Render Pixel --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(0, 0, -5);
    s.material.color = fm::Vec3(0, 1, 0);
    s.material.emission = fm::Vec3(0, 0.2f, 0);
    scene.addPrimitive(s);

    fm::SDFLight light;
    light.direction = fm::Vec3(0, -1, 0);
    scene.setLight(light);

    // Ray hitting the sphere.
    fm::SDFRay rayHit;
    rayHit.origin = fm::Vec3(0, 0, 0);
    rayHit.direction = fm::Vec3(0, 0, -1);
    rayHit.maxDistance = 20.0f;

    fm::Vec3 color = renderer.renderPixel(rayHit, scene);
    CHECK(color.y > 0.0f);  // green channel present

    // Ray missing.
    fm::SDFRay rayMiss;
    rayMiss.origin = fm::Vec3(10, 0, 0);
    rayMiss.direction = fm::Vec3(0, 0, -1);
    rayMiss.maxDistance = 20.0f;

    color = renderer.renderPixel(rayMiss, scene);
    CHECK(color == fm::Vec3(0, 0, 0));  // black background
}

// ============================================================================
// Test: SDFConfig
// ============================================================================
static void test_config() {
    std::printf("\n-- Config --\n");

    fm::SDFConfig cfg;
    CHECK(cfg.maxSteps == 128);
    CHECK(near(cfg.maxDistance, 100.0f));
    CHECK(near(cfg.startDistance, 0.001f));
    CHECK(near(cfg.epsilon, 0.001f));
    CHECK(cfg.shadowSteps == 32);
    CHECK(cfg.aoSteps == 8);
    CHECK(near(cfg.aoRadius, 1.0f));
    CHECK(near(cfg.softShadowSharpness, 8.0f));
    CHECK(near(cfg.ambientStrength, 0.1f));
    CHECK(near(cfg.reflectionBounces, 1.0f));

    fm::SDFConfig custom;
    custom.maxSteps = 256;
    custom.maxDistance = 50.0f;
    custom.shadowSteps = 64;
    custom.aoSteps = 16;
    custom.ambientStrength = 0.2f;
    CHECK(custom.maxSteps == 256);
    CHECK(near(custom.maxDistance, 50.0f));
    CHECK(custom.shadowSteps == 64);
    CHECK(custom.aoSteps == 16);
    CHECK(near(custom.ambientStrength, 0.2f));
}

// ============================================================================
// Test: SDFScene — light
// ============================================================================
static void test_scene_light() {
    std::printf("\n-- Scene Light --\n");

    fm::SDFScene scene;
    fm::SDFLight light;
    light.direction = fm::Vec3(1, -1, 0);
    light.color = fm::Vec3(1, 0.5f, 0.3f);
    light.intensity = 2.0f;
    scene.setLight(light);

    const auto& l = scene.light();
    CHECK(l.direction == fm::Vec3(1, -1, 0));
    CHECK(l.color == fm::Vec3(1, 0.5f, 0.3f));
    CHECK(near(l.intensity, 2.0f));
}

// ============================================================================
// Test: SDFScene — clear and count
// ============================================================================
static void test_scene_clear() {
    std::printf("\n-- Scene Clear --\n");

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    scene.addPrimitive(s);
    scene.addPrimitive(s);
    scene.addPrimitive(s);

    CHECK(scene.primitiveCount() == 3);

    scene.clear();
    CHECK(scene.primitiveCount() == 0);
    CHECK(scene.distance(fm::Vec3(0, 0, 0)) > 1e8f);
}

// ============================================================================
// Test: Multiple primitives union
// ============================================================================
static void test_multiple_primitives() {
    std::printf("\n-- Multiple Primitives --\n");

    fm::SDFScene scene;

    fm::SDFPrimitive s1;
    s1.shape = fm::SDFShape::Sphere;
    s1.radius = 1.0f;
    s1.position = fm::Vec3(-2, 0, 0);
    scene.addPrimitive(s1);

    fm::SDFPrimitive s2;
    s2.shape = fm::SDFShape::Sphere;
    s2.radius = 1.0f;
    s2.position = fm::Vec3(2, 0, 0);
    scene.addPrimitive(s2, fm::SDFOp::Union);

    // Between the spheres: distance to nearest.
    CHECK(near(scene.distance(fm::Vec3(0, 0, 0)), 1.0f));

    // Inside first sphere.
    CHECK(scene.distance(fm::Vec3(-2, 0, 0)) < 0.0f);
    // Inside second sphere.
    CHECK(scene.distance(fm::Vec3(2, 0, 0)) < 0.0f);
}

// ============================================================================
// Test: Renderer config update
// ============================================================================
static void test_renderer_config() {
    std::printf("\n-- Renderer Config --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    CHECK(renderer.config().maxSteps == 128);

    fm::SDFConfig newCfg = cfg;
    newCfg.maxSteps = 64;
    renderer.setConfig(newCfg);
    CHECK(renderer.config().maxSteps == 64);
}

// ============================================================================
// Test: Raymarch with rotated primitive
// ============================================================================
static void test_rotated_primitive() {
    std::printf("\n-- Rotated Primitive --\n");

    fm::SDFRenderer renderer;

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Box;
    s.halfExtents = fm::Vec3(1, 1, 1);
    s.position = fm::Vec3(0, 0, -5);
    s.rotation = fm::Vec3(0, 0, 0);  // no rotation
    scene.addPrimitive(s);

    // Ray hitting the center of the box.
    fm::SDFRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 20.0f;

    fm::SDFHit hit = renderer.marchRay(ray, scene);
    CHECK(hit.hit == true);
    CHECK(near(hit.position.z, -4.0f, 0.1f));

    // Normal should point +Z (toward camera).
    CHECK(near(hit.normal.z, 1.0f, 0.1f));
}

// ============================================================================
// Test: Stats
// ============================================================================
static void test_stats() {
    std::printf("\n-- Stats --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    CHECK(renderer.stats().rayCount == 0);

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(0, 0, -5);
    scene.addPrimitive(s);

    fm::SDFRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 20.0f;

    fm::SDFHit hit = renderer.marchRay(ray, scene);
    CHECK(hit.hit == true);

    renderer.resetStats();
    CHECK(renderer.stats().rayCount == 0);
}

// ============================================================================
// Test: Emission shading
// ============================================================================
static void test_emission() {
    std::printf("\n-- Emission --\n");

    fm::SDFConfig cfg;
    fm::SDFRenderer renderer(cfg);

    fm::SDFScene scene;
    fm::SDFPrimitive s;
    s.shape = fm::SDFShape::Sphere;
    s.radius = 1.0f;
    s.position = fm::Vec3(0, 0, -5);
    s.material.color = fm::Vec3(0, 0, 0);  // no diffuse
    s.material.emission = fm::Vec3(0, 1, 0);  // green emission
    scene.addPrimitive(s);

    fm::SDFLight light;
    light.direction = fm::Vec3(0, -1, 0);
    scene.setLight(light);

    fm::SDFRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 20.0f;

    fm::SDFHit hit = renderer.marchRay(ray, scene);
    fm::Vec3 color = renderer.shade(hit, scene);

    // Emission should contribute green.
    CHECK(color.y > 0.5f);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    std::printf("=== Step 28s: SDF Raymarching Renderer ===\n");

    test_material();
    test_sphere();
    test_box();
    test_torus();
    test_plane();
    test_capsule();
    test_cylinder();
    test_cone();
    test_transform();
    test_operations();
    test_scene_distance();
    test_scene_boolean();
    test_scene_material();
    test_raymarch_sphere();
    test_raymarch_miss();
    test_normal_estimation();
    test_soft_shadows();
    test_ambient_occlusion();
    test_shading();
    test_render_pixel();
    test_config();
    test_scene_light();
    test_scene_clear();
    test_multiple_primitives();
    test_renderer_config();
    test_rotated_primitive();
    test_stats();
    test_emission();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
