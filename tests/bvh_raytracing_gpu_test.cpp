// ============================================================================
// FM Engine — BVH Ray Tracing Acceleration Structure (GPU) Tests (Option B)
// ----------------------------------------------------------------------------
// Tests for BVHTriangle, BVHNodeGPU, BVHAccelerationStructure,
// RayTraversal, PBRMaterial, LightSource, and RayTracingPipeline.
//
// License: MIT / FM Engine.
// ============================================================================
#include "rendering/BVHRayTracingGPU.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

using namespace fm;

// ============================================================================
// Test: BVHTriangle derived data
// ============================================================================
static void test_triangle_derived() {
    BVHTriangle t;
    t.v0 = Vec3(0, 0, 0);
    t.v1 = Vec3(10, 0, 0);
    t.v2 = Vec3(0, 10, 0);
    t.computeDerived();

    // Normal should be (0, 0, 1) (triangle in XY plane).
    CHECK_NEAR(t.normal.z, 1.0f, 0.01f);
    // Centroid at (10/3, 10/3, 0).
    CHECK_NEAR(t.centroid.x, 3.333f, 0.01f);
    CHECK_NEAR(t.centroid.y, 3.333f, 0.01f);
    // Area = 0.5 * 10 * 10 = 50.
    CHECK_NEAR(t.area, 50.0f, 0.01f);
}

// ============================================================================
// Test: BVHTriangle intersection
// ============================================================================
static void test_triangle_intersect() {
    BVHTriangle t;
    t.v0 = Vec3(0, 0, 0);
    t.v1 = Vec3(10, 0, 0);
    t.v2 = Vec3(0, 10, 0);

    float tHit, u, v;
    // Ray from above hitting the triangle.
    CHECK(t.intersect(Vec3(5, 5, 1), Vec3(0, 0, -1), tHit, u, v));
    CHECK_NEAR(tHit, 1.0f, 0.01f);

    // Ray missing.
    CHECK(!t.intersect(Vec3(20, 20, 1), Vec3(0, 0, -1), tHit, u, v));
}

// ============================================================================
// Test: BVHTriangle bounds
// ============================================================================
static void test_triangle_bounds() {
    BVHTriangle t;
    t.v0 = Vec3(-5, -5, 0);
    t.v1 = Vec3(5, -5, 0);
    t.v2 = Vec3(0, 5, 0);
    AABB b = t.computeBounds();

    CHECK_NEAR(b.min.x, -5.0f, 0.01f);
    CHECK_NEAR(b.max.x, 5.0f, 0.01f);
    CHECK_NEAR(b.min.y, -5.0f, 0.01f);
    CHECK_NEAR(b.max.y, 5.0f, 0.01f);
    CHECK_NEAR(b.min.z, 0.0f, 0.01f);
    CHECK_NEAR(b.max.z, 0.0f, 0.01f);
}

// ============================================================================
// Test: BVHNodeGPU size
// ============================================================================
static void test_node_gpu_size() {
    // BVHNodeGPU should be 64 bytes for GPU alignment.
    CHECK(sizeof(BVHNodeGPU) == 64);
}

// ============================================================================
// Test: BVH build empty
// ============================================================================
static void test_bvh_empty() {
    BVHAccelerationStructure bvh;
    std::size_t count = bvh.build({});
    CHECK(count == 0);
    CHECK(bvh.nodeCount() == 0);
    CHECK(bvh.primitiveCount() == 0);
}

// ============================================================================
// Test: BVH build single triangle
// ============================================================================
static void test_bvh_single() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();

    std::size_t count = bvh.build(tris);
    CHECK(count > 0);
    CHECK(bvh.primitiveCount() == 1);
    CHECK(bvh.nodeCount() >= 1);
}

// ============================================================================
// Test: BVH build multiple triangles
// ============================================================================
static void test_bvh_multiple() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris;
    for (int i = 0; i < 50; ++i) {
        BVHTriangle t;
        t.v0 = Vec3(i * 2, 0, 0);
        t.v1 = Vec3(i * 2 + 10, 0, 0);
        t.v2 = Vec3(i * 2, 10, 0);
        t.computeDerived();
        tris.push_back(t);
    }

    std::size_t count = bvh.build(tris);
    CHECK(count > 0);
    CHECK(bvh.primitiveCount() == 50);
    CHECK(bvh.nodeCount() > 1);

    std::string s = bvh.stats();
    CHECK(s.find("BVH (GPU) Stats") != std::string::npos);
    CHECK(s.find("Triangles:     50") != std::string::npos);
}

// ============================================================================
// Test: BVH trace hit
// ============================================================================
static void test_bvh_trace_hit() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();
    bvh.build(tris);

    RayHit hit;
    CHECK(bvh.trace(Vec3(5, 5, 1), Vec3(0, 0, -1), 100.0f, hit));
    CHECK(hit.hit);
    CHECK_NEAR(hit.distance, 1.0f, 0.01f);
    CHECK(hit.objectIndex == 0);
}

// ============================================================================
// Test: BVH trace miss
// ============================================================================
static void test_bvh_trace_miss() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();
    bvh.build(tris);

    RayHit hit;
    CHECK(!bvh.trace(Vec3(5, 5, 1), Vec3(0, 0, 1), 100.0f, hit));
    CHECK(!hit.hit);
}

// ============================================================================
// Test: BVH trace nearest
// ============================================================================
static void test_bvh_trace_nearest() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(2);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();

    tris[1].v0 = Vec3(0, 0, 5);
    tris[1].v1 = Vec3(10, 0, 5);
    tris[1].v2 = Vec3(0, 10, 5);
    tris[1].computeDerived();

    bvh.build(tris);

    RayHit hit;
    CHECK(bvh.trace(Vec3(5, 5, 10), Vec3(0, 0, -1), 100.0f, hit));
    CHECK(hit.objectIndex == 1);
    CHECK_NEAR(hit.distance, 5.0f, 0.01f);
}

// ============================================================================
// Test: BVH traceAll
// ============================================================================
static void test_bvh_trace_all() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(2);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();

    tris[1].v0 = Vec3(0, 0, 5);
    tris[1].v1 = Vec3(10, 0, 5);
    tris[1].v2 = Vec3(0, 10, 5);
    tris[1].computeDerived();

    bvh.build(tris);

    std::vector<RayHit> hits;
    std::size_t count = bvh.traceAll(Vec3(5, 5, 10), Vec3(0, 0, -1), 100.0f, hits);
    CHECK(count == 2);
    CHECK(hits.size() == 2);
}

// ============================================================================
// Test: BVH GPU buffers
// ============================================================================
static void test_bvh_gpu_buffers() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(1, 0, 0);
    tris[0].v2 = Vec3(0, 1, 0);
    tris[0].computeDerived();
    bvh.build(tris);

    // Vertex buffer should have 9 floats (3 verts × 3 coords).
    CHECK(bvh.vertexBuffer().size() == 9);
    // Index buffer should have 3 indices.
    CHECK(bvh.indexBuffer().size() == 3);
    // Node buffer should have at least 1 node.
    CHECK(bvh.nodeBuffer().size() >= 1);
}

// ============================================================================
// Test: BVH clear
// ============================================================================
static void test_bvh_clear() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();
    bvh.build(tris);
    CHECK(bvh.nodeCount() > 0);

    bvh.clear();
    CHECK(bvh.nodeCount() == 0);
    CHECK(bvh.primitiveCount() == 0);
}

// ============================================================================
// Test: RayTraversal basic
// ============================================================================
static void test_traversal_basic() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();
    bvh.build(tris);

    RayTraversal trav;
    trav.setBVH(&bvh);
    trav.setMode(RayTraversal::Mode::ClosestHit);

    RayHit hit;
    CHECK(trav.traceClosest(Vec3(5, 5, 1), Vec3(0, 0, -1), 100.0f, hit));
    CHECK(hit.hit);
}

// ============================================================================
// Test: RayTraversal any hit
// ============================================================================
static void test_traversal_any() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();
    bvh.build(tris);

    RayTraversal trav;
    trav.setBVH(&bvh);
    trav.setMode(RayTraversal::Mode::AnyHit);

    CHECK(trav.traceAny(Vec3(5, 5, 1), Vec3(0, 0, -1), 100.0f));
    CHECK(!trav.traceAny(Vec3(5, 5, 1), Vec3(0, 0, 1), 100.0f));
}

// ============================================================================
// Test: RayTraversal stats
// ============================================================================
static void test_traversal_stats() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris(1);
    tris[0].v0 = Vec3(0, 0, 0);
    tris[0].v1 = Vec3(10, 0, 0);
    tris[0].v2 = Vec3(0, 10, 0);
    tris[0].computeDerived();
    bvh.build(tris);

    RayTraversal trav;
    trav.setBVH(&bvh);

    std::string s = trav.stats();
    CHECK(s.find("Ray Traversal Stats") != std::string::npos);
    CHECK(s.find("BVH:        attached") != std::string::npos);
}

// ============================================================================
// Test: RayTraversal no BVH
// ============================================================================
static void test_traversal_no_bvh() {
    RayTraversal trav;
    RayHit hit;
    CHECK(!trav.traceClosest(Vec3(0, 0, 0), Vec3(0, 0, -1), 100.0f, hit));
    CHECK(!trav.traceAny(Vec3(0, 0, 0), Vec3(0, 0, -1), 100.0f));
}

// ============================================================================
// Test: PBRMaterial
// ============================================================================
static void test_pbr_material() {
    PBRMaterial m;
    m.name = "test";
    m.albedo = Vec3(0.8, 0.2, 0.1);
    m.metallic = 0.5f;
    m.roughness = 0.3f;

    std::string s = m.stats();
    CHECK(s.find("test") != std::string::npos);
    CHECK(s.find("0.8") != std::string::npos);
}

// ============================================================================
// Test: LightSource
// ============================================================================
static void test_light_directional() {
    LightSource light;
    light.type = LightSource::Type::Directional;
    light.direction = Vec3(0, -1, 0);
    light.color = Vec3(1, 1, 1);
    light.intensity = 2.0f;

    Vec3 dir;
    float intensity;
    light.computeLightVector(Vec3(0, 0, 0), dir, intensity);

    CHECK_NEAR(dir.y, 1.0f, 0.01f);
    CHECK_NEAR(intensity, 2.0f, 0.01f);
}

// ============================================================================
// Test: LightSource point
// ============================================================================
static void test_light_point() {
    LightSource light;
    light.type = LightSource::Type::Point;
    light.position = Vec3(10, 0, 0);
    light.color = Vec3(1, 1, 1);
    light.intensity = 10.0f;
    light.radius = 5.0f;

    Vec3 dir;
    float intensity;
    light.computeLightVector(Vec3(0, 0, 0), dir, intensity);

    CHECK_NEAR(dir.x, 1.0f, 0.01f);
    // Intensity = 10 / (1 + 10/5) = 10 / 3.
    CHECK_NEAR(intensity, 3.333f, 0.01f);
}

// ============================================================================
// Test: LightSource spot
// ============================================================================
static void test_light_spot() {
    LightSource light;
    light.type = LightSource::Type::Spot;
    light.position = Vec3(0, 10, 0);
    light.direction = Vec3(0, -1, 0);
    light.color = Vec3(1, 1, 1);
    light.intensity = 5.0f;
    light.spotAngle = 0.5f; // 45 degrees
    light.radius = 10.0f;

    Vec3 dir;
    float intensity;
    // Point directly below — within cone.
    light.computeLightVector(Vec3(0, 0, 0), dir, intensity);
    CHECK(intensity > 0.0f);

    // Point outside cone.
    light.computeLightVector(Vec3(20, 0, 0), dir, intensity);
    CHECK(intensity == 0.0f);
}

// ============================================================================
// Test: Pipeline with BVH
// ============================================================================
static void test_pipeline_trace() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris;

    // Floor in XY plane (z=0).
    BVHTriangle floor;
    floor.v0 = Vec3(-10, -10, 0);
    floor.v1 = Vec3(10, -10, 0);
    floor.v2 = Vec3(-10, 10, 0);
    floor.computeDerived();
    tris.push_back(floor);

    bvh.build(tris);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);
    pipeline.setMaxBounces(2);

    // Add a light.
    LightSource light;
    light.type = LightSource::Type::Directional;
    light.direction = Vec3(0, -1, 0);
    light.color = Vec3(1, 1, 1);
    light.intensity = 1.0f;
    pipeline.addLight(light);

    RayHit hit;
    Vec3 color = pipeline.tracePrimaryRay(
        Vec3(0, 0, 5), Vec3(0, 0, -1), 100.0f, hit);

    CHECK(hit.hit);
    CHECK(color.x >= 0.0f);
    CHECK(color.x <= 2.0f);
}

// ============================================================================
// Test: Pipeline materials
// ============================================================================
static void test_pipeline_materials() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris;

    BVHTriangle floor;
    floor.v0 = Vec3(-10, -10, 0);
    floor.v1 = Vec3(10, -10, 0);
    floor.v2 = Vec3(-10, 10, 0);
    floor.materialId = 0;
    floor.computeDerived();
    tris.push_back(floor);

    bvh.build(tris);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);

    PBRMaterial mat;
    mat.name = "floor";
    mat.albedo = Vec3(0.5, 0.5, 0.5);
    mat.metallic = 0.0f;
    mat.roughness = 0.5f;
    pipeline.addMaterial(mat);

    CHECK(pipeline.materialCount() == 1);
    CHECK(pipeline.getMaterial(0) != nullptr);
    CHECK(pipeline.getMaterial(0)->name == "floor");

    std::string s = pipeline.stats();
    CHECK(s.find("Ray Tracing Pipeline (GPU) Stats") != std::string::npos);
    CHECK(s.find("Materials:     1") != std::string::npos);
}

// ============================================================================
// Test: Pipeline shadow
// ============================================================================
static void test_pipeline_shadow() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris;

    // Floor.
    BVHTriangle floor;
    floor.v0 = Vec3(-10, -10, 0);
    floor.v1 = Vec3(10, -10, 0);
    floor.v2 = Vec3(-10, 10, 0);
    floor.computeDerived();
    tris.push_back(floor);

    // Occluder above the floor.
    BVHTriangle occluder;
    occluder.v0 = Vec3(-2, 0, 2);
    occluder.v1 = Vec3(2, 0, 2);
    occluder.v2 = Vec3(0, 4, 2);
    occluder.computeDerived();
    tris.push_back(occluder);

    bvh.build(tris);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);
    pipeline.setShadowSamples(1);

    // Point in shadow of occluder (ray goes +Z, occluder at z=2).
    CHECK(pipeline.castShadow(Vec3(0, 0, 0), Vec3(0, 0, 1), 100.0f));

    // Point not in shadow.
    CHECK(!pipeline.castShadow(Vec3(10, 0, 0), Vec3(0, 0, 1), 100.0f));
}

// ============================================================================
// Test: Pipeline AO
// ============================================================================
static void test_pipeline_ao() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris;

    BVHTriangle floor;
    floor.v0 = Vec3(-10, -10, 0);
    floor.v1 = Vec3(10, -10, 0);
    floor.v2 = Vec3(-10, 10, 0);
    floor.computeDerived();
    tris.push_back(floor);

    bvh.build(tris);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);
    pipeline.setAOSamples(8);

    // Point on the floor — AO should be in [0, 1].
    float ao = pipeline.computeAO(Vec3(0, 0.1, 0), Vec3(0, 1, 0), 0.5f);
    CHECK(ao >= 0.0f && ao <= 1.0f);
}

// ============================================================================
// Test: Pipeline no BVH
// ============================================================================
static void test_pipeline_no_bvh() {
    RayTracingPipeline pipeline;
    pipeline.setBVH(nullptr);

    RayHit hit;
    Vec3 color = pipeline.tracePrimaryRay(Vec3(0, 0, 0), Vec3(0, 0, -1), 100.0f, hit);
    CHECK(!hit.hit);
    CHECK(color.x >= 0.0f);
}

// ============================================================================
// Test: Full pipeline — scene with floor, walls, sphere, lights, materials
// ============================================================================
static void test_full_pipeline() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris;

    // Floor.
    BVHTriangle floor;
    floor.v0 = Vec3(-20, -20, 0);
    floor.v1 = Vec3(20, -20, 0);
    floor.v2 = Vec3(-20, 20, 0);
    floor.materialId = 0;
    floor.computeDerived();
    tris.push_back(floor);

    // Back wall at z=-10.
    BVHTriangle wall;
    wall.v0 = Vec3(-20, -20, -10);
    wall.v1 = Vec3(20, -20, -10);
    wall.v2 = Vec3(-20, 20, -10);
    wall.materialId = 1;
    wall.computeDerived();
    tris.push_back(wall);

    // Left wall.
    BVHTriangle leftWall;
    leftWall.v0 = Vec3(-20, -20, 0);
    leftWall.v1 = Vec3(-20, -20, -10);
    leftWall.v2 = Vec3(-20, 20, -10);
    leftWall.materialId = 1;
    leftWall.computeDerived();
    tris.push_back(leftWall);

    bvh.build(tris);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);
    pipeline.setMaxBounces(2);
    pipeline.setShadowSamples(2);
    pipeline.setAOSamples(8);

    // Materials.
    PBRMaterial floorMat;
    floorMat.name = "floor";
    floorMat.albedo = Vec3(0.6, 0.5, 0.4);
    floorMat.roughness = 0.7f;
    pipeline.addMaterial(floorMat);

    PBRMaterial wallMat;
    wallMat.name = "wall";
    wallMat.albedo = Vec3(0.8, 0.8, 0.8);
    wallMat.roughness = 0.5f;
    pipeline.addMaterial(wallMat);

    // Lights.
    LightSource sun;
    sun.type = LightSource::Type::Directional;
    sun.direction = Vec3(0, -1, 0);
    sun.color = Vec3(1, 0.95, 0.9f);
    sun.intensity = 2.0f;
    pipeline.addLight(sun);

    LightSource fill;
    fill.type = LightSource::Type::Directional;
    fill.direction = Vec3(0, -0.5f, 0.5f);
    fill.color = Vec3(0.5, 0.5, 0.6f);
    fill.intensity = 0.5f;
    pipeline.addLight(fill);

    // Trace primary ray hitting the floor.
    RayHit hit;
    Vec3 color = pipeline.tracePrimaryRay(
        Vec3(0, -5, 10), Vec3(0, 0, -1), 100.0f, hit);
    CHECK(hit.hit);
    CHECK(color.x >= 0.0f);
    CHECK(color.x <= 5.0f);

    // Trace primary ray — should hit the floor (closest surface).
    RayHit hit2;
    Vec3 color2 = pipeline.tracePrimaryRay(
        Vec3(0, -5, 15), Vec3(0, 0, -1), 100.0f, hit2);
    CHECK(hit2.hit);
    CHECK(color2.x >= 0.0f);

    // Stats.
    std::string s = pipeline.stats();
    CHECK(s.find("Ray Tracing Pipeline (GPU) Stats") != std::string::npos);
    CHECK(s.find("Materials:     2") != std::string::npos);
    CHECK(s.find("Lights:        2") != std::string::npos);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    BVHAccelerationStructure bvh;
    std::vector<BVHTriangle> tris;
    for (int i = 0; i < 50; ++i) {
        BVHTriangle t;
        t.v0 = Vec3(i * 2, 0, 0);
        t.v1 = Vec3(i * 2 + 10, 0, 0);
        t.v2 = Vec3(i * 2, 10, 0);
        t.computeDerived();
        tris.push_back(t);
    }
    bvh.build(tris);

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&bvh]() {
            for (int i = 0; i < 50; ++i) {
                RayHit hit;
                bvh.trace(Vec3(5, 5, 5), Vec3(0, 0, -1), 100.0f, hit);
                bvh.stats();
            }
        });
    }
    for (auto& t : threads) t.join();

    CHECK(bvh.primitiveCount() == 50);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    test_triangle_derived();
    test_triangle_intersect();
    test_triangle_bounds();
    test_node_gpu_size();
    test_bvh_empty();
    test_bvh_single();
    test_bvh_multiple();
    test_bvh_trace_hit();
    test_bvh_trace_miss();
    test_bvh_trace_nearest();
    test_bvh_trace_all();
    test_bvh_gpu_buffers();
    test_bvh_clear();
    test_traversal_basic();
    test_traversal_any();
    test_traversal_stats();
    test_traversal_no_bvh();
    test_pbr_material();
    test_light_directional();
    test_light_point();
    test_light_spot();
    test_pipeline_trace();
    test_pipeline_materials();
    test_pipeline_shadow();
    test_pipeline_ao();
    test_pipeline_no_bvh();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
