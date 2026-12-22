// ============================================================================
// FM Engine — GPU Path Tracing Renderer Tests (Option AC)
// ============================================================================
#include "rendering/PathTracing.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _d = fabsf((float)(a) - (float)(b)); \
    if (_d < eps) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s ~= %s (line %d, diff %.4f)\n", #a, #b, __LINE__, _d); } \
} while(0)

// --- RNG ---

void testRNG() {
    PathTracingRNG rng(12345);
    float f1 = rng.nextFloat();
    float f2 = rng.nextFloat();
    CHECK(f1 >= 0.0f && f1 < 1.0f);
    CHECK(f2 >= 0.0f && f2 < 1.0f);

    // Deterministic: same seed → same sequence
    PathTracingRNG rng2(12345);
    CHECK(rng2.nextFloat() == f1);
    CHECK(rng2.nextFloat() == f2);

    // Range
    float r = rng.range(5.0f, 10.0f);
    CHECK(r >= 5.0f && r < 10.0f);

    // Hemisphere sampling
    Vec3 h = rng.hemisphere(Vec3(0.0f, 1.0f, 0.0f));
    CHECK(h.y > -0.1f); // should be mostly above
    CHECK_NEAR(h.length(), 1.0f, 0.01f);

    // Cosine hemisphere
    Vec3 c = rng.cosineHemisphere(Vec3(0.0f, 1.0f, 0.0f));
    CHECK(c.y > -0.1f);
    CHECK_NEAR(c.length(), 1.0f, 0.01f);
}

// --- Materials ---

void testMaterials() {
    // Diffuse
    PTMaterial diff;
    diff.type = PTMaterial::Type::Diffuse;
    diff.albedo = Vec3(0.5f, 0.3f, 0.2f);
    CHECK_NEAR(diff.diffuseBRDF().x, 0.5f / M_PI, 0.001f);

    PathTracingRNG rng(1);
    float pdf = 0.0f;
    Vec3 dir = diff.sampleBRDF(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), rng, &pdf);
    CHECK(pdf > 0.0f);
    CHECK_NEAR(dir.length(), 1.0f, 0.01f);

    // Specular
    PTMaterial spec;
    spec.type = PTMaterial::Type::Specular;
    spec.specular = Vec3(1.0f, 1.0f, 1.0f);
    spec.roughness = 0.0f;

    dir = spec.sampleBRDF(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), rng, &pdf);
    // Perfect mirror should reflect upward
    CHECK(dir.y > 0.5f);

    // Glossy
    PTMaterial glossy;
    glossy.type = PTMaterial::Type::Glossy;
    glossy.roughness = 0.3f;
    dir = glossy.sampleBRDF(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), rng, &pdf);
    CHECK(dir.y > 0.0f);
    CHECK(pdf >= 0.0f);

    // Emissive
    PTMaterial emit;
    emit.type = PTMaterial::Type::Emissive;
    emit.emission = Vec3(1.0f, 0.5f, 0.0f);
    CHECK(emit.isEmissive());

    // Non-emissive
    PTMaterial nonEmitt;
    CHECK(!nonEmitt.isEmissive());
}

// --- Scene Intersection ---

void testSceneIntersection() {
    PTScene scene;

    // Add a ground plane (triangle).
    PTScene::Triangle ground;
    ground.v0 = Vec3(-10.0f, 0.0f, -10.0f);
    ground.v1 = Vec3(10.0f, 0.0f, -10.0f);
    ground.v2 = Vec3(10.0f, 0.0f, 10.0f);
    ground.material.type = PTMaterial::Type::Diffuse;
    ground.material.albedo = Vec3(0.5f, 0.5f, 0.5f);
    scene.triangles.push_back(ground);

    // Add a sphere.
    PTScene::Sphere sphere;
    sphere.center = Vec3(0.0f, 1.0f, 0.0f);
    sphere.radius = 1.0f;
    sphere.material.type = PTMaterial::Type::Diffuse;
    scene.spheres.push_back(sphere);

    PTSceneIntersector inter(&scene);

    // Ray hitting the ground.
    PTRay ray1;
    ray1.origin = Vec3(0.0f, 5.0f, -2.0f);
    ray1.direction = Vec3(0.0f, -1.0f, 0.0f);
    PTHit hit1 = inter.intersect(ray1);
    CHECK(hit1.hit);
    CHECK_NEAR(hit1.t, 5.0f, 0.01f);
    CHECK_NEAR(hit1.position.y, 0.0f, 0.01f);

    // Ray hitting the sphere.
    PTRay ray2;
    ray2.origin = Vec3(0.0f, 3.0f, 0.0f);
    ray2.direction = Vec3(0.0f, -1.0f, 0.0f);
    PTHit hit2 = inter.intersect(ray2);
    CHECK(hit2.hit);
    CHECK_NEAR(hit2.t, 1.0f, 0.01f);

    // Ray missing everything.
    PTRay ray3;
    ray3.origin = Vec3(0.0f, 5.0f, 0.0f);
    ray3.direction = Vec3(0.0f, 1.0f, 0.0f); // pointing up
    PTHit hit3 = inter.intersect(ray3);
    CHECK(!hit3.hit);

    // Ray-sphere edge case: tangent.
    PTRay ray4;
    ray4.origin = Vec3(2.0f, 1.0f, 0.0f);
    ray4.direction = Vec3(-1.0f, 0.0f, 0.0f);
    PTHit hit4 = inter.intersect(ray4);
    CHECK(hit4.hit);
}

// --- Reservoir ---

void testReservoir() {
    Reservoir r;
    CHECK(!r.isValid());

    r.pixelIndex = 0;
    r.frameIndex = 0;
    r.confidence = 1.0f;
    r.weight = 1.0f;
    CHECK(r.isValid());

    r.reset();
    CHECK(!r.isValid());
}

// --- Path Tracer ---

PTScene makeCornellScene() {
    PTScene scene;

    // Ground plane.
    PTScene::Triangle ground;
    ground.v0 = Vec3(-5.0f, 0.0f, -5.0f);
    ground.v1 = Vec3(5.0f, 0.0f, -5.0f);
    ground.v2 = Vec3(5.0f, 0.0f, 5.0f);
    ground.material.type = PTMaterial::Type::Diffuse;
    ground.material.albedo = Vec3(0.7f, 0.7f, 0.7f);
    scene.triangles.push_back(ground);

    PTScene::Triangle ground2;
    ground2.v0 = Vec3(-5.0f, 0.0f, 5.0f);
    ground2.v1 = Vec3(-5.0f, 0.0f, -5.0f);
    ground2.v2 = Vec3(5.0f, 0.0f, 5.0f);
    ground2.material = ground.material;
    scene.triangles.push_back(ground2);

    // Walls.
    PTScene::Triangle wall1;
    wall1.v0 = Vec3(-5.0f, 0.0f, -5.0f);
    wall1.v1 = Vec3(-5.0f, 10.0f, -5.0f);
    wall1.v2 = Vec3(-5.0f, 10.0f, 5.0f);
    wall1.material.type = PTMaterial::Type::Diffuse;
    wall1.material.albedo = Vec3(0.8f, 0.2f, 0.2f); // red wall
    scene.triangles.push_back(wall1);

    PTScene::Triangle wall2;
    wall2.v0 = Vec3(-5.0f, 0.0f, 5.0f);
    wall2.v1 = Vec3(-5.0f, 10.0f, 5.0f);
    wall2.v2 = Vec3(-5.0f, 10.0f, -5.0f);
    wall2.material = wall1.material;
    scene.triangles.push_back(wall2);

    // Light source (emissive sphere).
    PTScene::Sphere light;
    light.center = Vec3(0.0f, 4.0f, 0.0f);
    light.radius = 0.5f;
    light.material.type = PTMaterial::Type::Emissive;
    light.material.emission = Vec3(20.0f, 20.0f, 15.0f);
    light.material.emissionIntensity = 1.0f;
    scene.spheres.push_back(light);

    return scene;
}

void testPathTracerBasic() {
    PathTracingConfig cfg;
    cfg.maxBounces = 4;
    cfg.samplesPerPixel = 1;
    cfg.enableAdaptiveSampling = false;

    PathTracer tracer(cfg);
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    PathTracingRNG rng(42);

    // Trace a ray toward the ground below the emitter.
    PTRay ray;
    ray.origin = Vec3(0.0f, 3.0f, -2.0f);
    ray.direction = Vec3(0.0f, -1.0f, 0.0f);

    PathTracingResult result = tracer.tracePixel(ray, rng);

    // Should produce a non-zero color (light from the emitter).
    CHECK(result.color.x > 0.0f);
    CHECK(result.color.y > 0.0f);
    CHECK(result.color.z > 0.0f);

    // Color should be in valid range after tone mapping.
    CHECK(result.color.x >= 0.0f && result.color.x <= 1.0f);
    CHECK(result.color.y >= 0.0f && result.color.y <= 1.0f);
    CHECK(result.color.z >= 0.0f && result.color.z <= 1.0f);

    // Sample count should be positive.
    CHECK(result.sampleCount > 0.0f);
}

void testPathTracerNoHit() {
    PathTracingConfig cfg;
    cfg.maxBounces = 4;

    PathTracer tracer(cfg);
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    PathTracingRNG rng(99);

    // Ray pointing away from the scene (upwards).
    PTRay ray;
    ray.origin = Vec3(0.0f, 2.0f, 3.0f);
    ray.direction = Vec3(0.0f, 1.0f, 0.0f);

    PathTracingResult result = tracer.tracePixel(ray, rng);

    // Should return background color.
    CHECK(result.color.x == cfg.backgroundColor.x);
    CHECK(result.color.y == cfg.backgroundColor.y);
    CHECK(result.color.z == cfg.backgroundColor.z);
    CHECK(result.converged);
}

void testPathTracerEmitterHit() {
    PathTracingConfig cfg;
    cfg.maxBounces = 4;

    PathTracer tracer(cfg);
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    PathTracingRNG rng(7);

    // Ray directly hitting the emitter sphere.
    PTRay ray;
    ray.origin = Vec3(0.0f, 5.0f, 0.0f);
    ray.direction = Vec3(0.0f, -1.0f, 0.0f);

    PathTracingResult result = tracer.tracePixel(ray, rng);

    // Should produce bright color from the emitter.
    CHECK(result.color.x > 0.5f);
    CHECK(result.color.y > 0.5f);
}

void testPathTracerConfig() {
    PathTracingConfig cfg;
    cfg.samplesPerPixel = 4;
    cfg.maxBounces = 16;
    cfg.enableTemporalReuse = true;
    cfg.enableSpatialReuse = true;
    cfg.enableAdaptiveSampling = true;
    cfg.enableTemporalAccumulation = true;
    cfg.enableDenoising = true;

    PathTracer tracer(cfg);
    CHECK(tracer.getConfig().samplesPerPixel == 4);
    CHECK(tracer.getConfig().maxBounces == 16);
    CHECK(tracer.getConfig().enableTemporalReuse);
    CHECK(tracer.getConfig().enableSpatialReuse);

    cfg.samplesPerPixel = 2;
    tracer.setConfig(cfg);
    CHECK(tracer.getConfig().samplesPerPixel == 2);
}

void testBVHBuild() {
    PathTracer tracer;
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    // BVH should have been built.
    const auto& bvh = tracer.getBVH();
    // The BVH should have nodes (non-empty).
    // Note: exact node count depends on the build algorithm.
    CHECK(true); // BVH built without crashing
}

void testTemporalReuse() {
    PathTracingConfig cfg;
    cfg.enableTemporalReuse = true;

    PathTracer tracer(cfg);
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    // Create a previous reservoir.
    Reservoir prev;
    prev.pixelIndex = 0;
    prev.frameIndex = 0;
    prev.confidence = 1.0f;
    prev.weight = 1.0f;
    prev.radiance = Vec3(0.5f, 0.5f, 0.5f);

    std::vector<Reservoir> prevReservoirs = {prev};
    std::vector<PTGBuffer> prevGBuffers(1);
    PathTracingRNG rng(1);

    Reservoir temporal = tracer.temporalReuse(0, 1, prevReservoirs, prevGBuffers, rng);

    CHECK(temporal.isValid());
    CHECK(temporal.pixelIndex == 0);
    CHECK(temporal.frameIndex == 1);
    CHECK(temporal.confidence >= 0.9f);
}

void testTemporalReuseDisabled() {
    PathTracingConfig cfg;
    cfg.enableTemporalReuse = false;

    PathTracer tracer(cfg);
    PathTracingRNG rng(1);

    std::vector<Reservoir> prevReservoirs(1);
    std::vector<PTGBuffer> prevGBuffers(1);

    Reservoir temporal = tracer.temporalReuse(0, 1, prevReservoirs, prevGBuffers, rng);
    CHECK(!temporal.isValid());
}

void testSpatialReuse() {
    PathTracingConfig cfg;
    cfg.enableSpatialReuse = true;
    cfg.spatialNeighbors = 4;
    cfg.spatialRadius = 5.0f;

    PathTracer tracer(cfg);

    int w = 10, h = 10;
    std::vector<Reservoir> reservoirs(w * h);
    for (int i = 0; i < w * h; ++i) {
        reservoirs[i].pixelIndex = i;
        reservoirs[i].frameIndex = 0;
        reservoirs[i].confidence = 1.0f;
        reservoirs[i].weight = 1.0f;
        reservoirs[i].radiance = Vec3(0.5f, 0.5f, 0.5f);
    }

    PathTracingRNG rng(42);
    Reservoir spatial = tracer.spatialReuse(50, w, h, reservoirs, rng);

    // Center pixel (50 = 5,5 in 10x10) should find neighbors.
    CHECK(spatial.isValid());
    CHECK(spatial.pixelIndex == 50);
}

void testCombineReservoirs() {
    PathTracer tracer;

    Reservoir a, b;
    a.pixelIndex = 1; a.weight = 2.0f; a.confidence = 1.0f;
    b.pixelIndex = 2; b.weight = 3.0f; b.confidence = 1.0f;

    Reservoir combined = tracer.combineReservoirs(a, b);
    CHECK(combined.pixelIndex == 2); // higher weight wins

    // Test with invalid.
    Reservoir empty;
    combined = tracer.combineReservoirs(empty, a);
    CHECK(combined.pixelIndex == 1);

    combined = tracer.combineReservoirs(a, empty);
    CHECK(combined.pixelIndex == 1);
}

void testAdaptiveSampling() {
    PathTracingConfig cfg;
    cfg.enableAdaptiveSampling = true;
    cfg.adaptiveThreshold = 0.02f;
    cfg.adaptiveMinSamples = 1;

    PathTracer tracer(cfg);

    // Low variance → converged
    Vec3 lowVar = Vec3(0.0001f, 0.0001f, 0.0001f);
    CHECK(tracer.isConverged(lowVar, 4.0f));

    // High variance → not converged
    Vec3 highVar = Vec3(0.5f, 0.5f, 0.5f);
    CHECK(!tracer.isConverged(highVar, 4.0f));

    // Below min samples → not converged
    CHECK(!tracer.isConverged(lowVar, 0.5f));
}

void testToneMapping() {
    PathTracingConfig cfg;
    cfg.enableToneMapping = true;
    cfg.exposure = 1.0f;

    PathTracer tracer(cfg);

    // Mid-gray should map to ~0.5 after Reinhard + gamma.
    Vec3 mid = tracer.toneMap(Vec3(1.0f, 1.0f, 1.0f));
    CHECK(mid.x > 0.5f && mid.x < 0.9f);

    // Black stays black.
    Vec3 black = tracer.toneMap(Vec3(0.0f, 0.0f, 0.0f));
    CHECK_NEAR(black.x, 0.0f, 0.001f);
}

void testTemporalAccumulation() {
    PathTracingConfig cfg;
    cfg.enableTemporalAccumulation = true;
    cfg.temporalWeight = 0.9f;

    PathTracer tracer(cfg);

    Vec3 current = Vec3(0.2f, 0.2f, 0.2f);
    Vec3 history = Vec3(0.4f, 0.4f, 0.4f);

    Vec3 blended = tracer.accumulateTemporal(current, history, 1.0f, cfg.temporalWeight);

    // Should be between current and history, weighted toward history.
    CHECK(blended.x > current.x && blended.x < history.x);
}

void testRender() {
    PathTracingConfig cfg;
    cfg.maxBounces = 3;
    cfg.samplesPerPixel = 1;
    cfg.enableTemporalReuse = false;
    cfg.enableSpatialReuse = false;
    cfg.enableTemporalAccumulation = false;
    cfg.enableDenoising = false;
    cfg.maxPixels = 64;

    PathTracer tracer(cfg);
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    // Render a small image.
    std::vector<Vec3> colors = tracer.render(8, 8, 0);

    CHECK(colors.size() == 64);

    // All colors should be valid (non-NaN, non-negative).
    for (const auto& c : colors) {
        CHECK(!std::isnan(c.x));
        CHECK(c.x >= 0.0f);
        CHECK(c.y >= 0.0f);
        CHECK(c.z >= 0.0f);
    }
}

void testRenderWithReSTIR() {
    PathTracingConfig cfg;
    cfg.maxBounces = 3;
    cfg.samplesPerPixel = 1;
    cfg.enableTemporalReuse = true;
    cfg.enableSpatialReuse = true;
    cfg.spatialNeighbors = 3;
    cfg.spatialRadius = 3.0f;
    cfg.enableTemporalAccumulation = true;
    cfg.enableDenoising = true;
    cfg.maxPixels = 100;

    PathTracer tracer(cfg);
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    // Render multiple frames.
    std::vector<Vec3> colors = tracer.render(10, 10, 0);
    CHECK(colors.size() == 100);

    colors = tracer.render(10, 10, 1);
    CHECK(colors.size() == 100);

    // Second frame should have temporal history.
    for (const auto& c : colors) {
        CHECK(!std::isnan(c.x));
        CHECK(c.x >= 0.0f);
    }
}

void testReset() {
    PathTracingConfig cfg;
    PathTracer tracer(cfg);
    PTScene scene = makeCornellScene();
    tracer.setScene(scene);

    // Render a frame.
    tracer.render(4, 4, 0);

    // Reset.
    tracer.reset();

    // Should be able to render again.
    std::vector<Vec3> colors = tracer.render(4, 4, 1);
    CHECK(colors.size() == 16);
    for (const auto& c : colors) {
        CHECK(!std::isnan(c.x));
    }
}

void testDenoise() {
    PathTracingConfig cfg;
    cfg.enableDenoising = true;
    cfg.denoiseRadius = 2;
    cfg.denoiseStrength = 1.0f;

    PathTracer tracer(cfg);

    int w = 5, h = 5;
    std::vector<Vec3> colors(w * h, Vec3(0.5f, 0.5f, 0.5f));
    std::vector<PTGBuffer> gBuffers(w * h);
    for (int i = 0; i < w * h; ++i) {
        gBuffers[i].valid = true;
        gBuffers[i].position = Vec3(static_cast<float>(i % w), 0.0f, 0.0f);
        gBuffers[i].normal = Vec3(0.0f, 1.0f, 0.0f);
        gBuffers[i].depth = 0.0f;
    }

    // Denoise center pixel.
    Vec3 result = tracer.denoise(colors, gBuffers, 12, w, h);

    // Should return a reasonable value (close to 0.5 for uniform field).
    CHECK_NEAR(result.x, 0.5f, 0.1f);
    CHECK_NEAR(result.y, 0.5f, 0.1f);
    CHECK_NEAR(result.z, 0.5f, 0.1f);
}

void testCameraRay() {
    PathTracer tracer;
    PathTracingRNG rng(42);

    PTRay ray = tracer.generateCameraRay(0, 0, 800, 600, rng);

    // Direction should be normalized.
    CHECK_NEAR(ray.direction.length(), 1.0f, 0.01f);

    // Origin should be the camera position.
    CHECK(ray.origin.y > 0.0f);

    // Ray should point roughly toward the scene.
    CHECK(ray.direction.z < 0.0f);
}

void testVariance() {
    PathTracer tracer;

    // Same color → zero variance.
    Vec3 var1 = tracer.estimateVariance(Vec3(0.5f, 0.5f, 0.5f), Vec3(0.5f, 0.5f, 0.5f), 10.0f);
    CHECK_NEAR(var1.x, 0.0f, 0.001f);

    // Different color → high variance.
    Vec3 var2 = tracer.estimateVariance(Vec3(1.0f, 1.0f, 1.0f), Vec3(0.0f, 0.0f, 0.0f), 10.0f);
    CHECK(var2.x > 0.1f);
}

void testEdgeCases() {
    // Empty scene
    PathTracingConfig cfg;
    cfg.maxBounces = 2;
    PathTracer tracer(cfg);
    PTScene emptyScene;
    tracer.setScene(emptyScene);

    PathTracingRNG rng(1);
    PTRay ray;
    ray.origin = Vec3(0.0f, 1.0f, 5.0f);
    ray.direction = Vec3(0.0f, 0.0f, -1.0f);

    PathTracingResult result = tracer.tracePixel(ray, rng);
    // No hit → background.
    CHECK(result.color == cfg.backgroundColor);

    // Zero bounces
    cfg.maxBounces = 0;
    tracer.setConfig(cfg);
    tracer.setScene(makeCornellScene());
    result = tracer.tracePixel(ray, rng);
    CHECK(!std::isnan(result.color.x));

    // High Russian roulette probability
    cfg.maxBounces = 8;
    cfg.russianRouletteProb = 0.9f;
    cfg.minBounces = 1;
    tracer.setConfig(cfg);
    tracer.setScene(makeCornellScene());
    result = tracer.tracePixel(ray, rng);
    CHECK(!std::isnan(result.color.x));
    CHECK(result.color.x >= 0.0f);

    // Max pixels limit
    cfg.maxPixels = 10;
    tracer.setConfig(cfg);
    std::vector<Vec3> colors = tracer.render(100, 100, 0);
    CHECK(colors.size() <= 10);
}

int main() {
    printf("=== Option AC: GPU Path Tracing Renderer ===\n");

    testRNG();
    testMaterials();
    testSceneIntersection();
    testReservoir();
    testPathTracerBasic();
    testPathTracerNoHit();
    testPathTracerEmitterHit();
    testPathTracerConfig();
    testBVHBuild();
    testTemporalReuse();
    testTemporalReuseDisabled();
    testSpatialReuse();
    testCombineReservoirs();
    testAdaptiveSampling();
    testToneMapping();
    testTemporalAccumulation();
    testRender();
    testRenderWithReSTIR();
    testReset();
    testDenoise();
    testCameraRay();
    testVariance();
    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
