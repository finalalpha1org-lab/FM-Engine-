// ============================================================================
// FM Engine — BVH Ray Tracing Acceleration Structure Tests (Option B)
// ----------------------------------------------------------------------------
// Tests for BVHPrimitive, BVHAccelerationStructure, and RayTracingPipeline.
//
// License: MIT / FM Engine.
// ============================================================================
#include "rendering/BVHRayTracing.h"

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
// Test: BVHPrimitive triangle bounds
// ============================================================================
static void test_primitive_triangle_bounds() {
    BVHPrimitive p;
    p.type = BVHPrimitive::Type::Triangle;
    p.v0 = Vec3(0, 0, 0);
    p.v1 = Vec3(10, 0, 0);
    p.v2 = Vec3(0, 10, 0);
    p.computeBounds();

    CHECK_NEAR(p.bounds.min.x, 0.0f, 0.001f);
    CHECK_NEAR(p.bounds.max.x, 10.0f, 0.001f);
    CHECK_NEAR(p.bounds.min.y, 0.0f, 0.001f);
    CHECK_NEAR(p.bounds.max.y, 10.0f, 0.001f);
    CHECK_NEAR(p.bounds.min.z, 0.0f, 0.001f);
    CHECK_NEAR(p.bounds.max.z, 0.0f, 0.001f);
}

// ============================================================================
// Test: BVHPrimitive sphere bounds
// ============================================================================
static void test_primitive_sphere_bounds() {
    BVHPrimitive p;
    p.type = BVHPrimitive::Type::Sphere;
    p.sphereCenter = Vec3(5, 5, 5);
    p.sphereRadius = 2.0f;
    p.computeBounds();

    CHECK_NEAR(p.bounds.min.x, 3.0f, 0.001f);
    CHECK_NEAR(p.bounds.max.x, 7.0f, 0.001f);
    CHECK_NEAR(p.bounds.min.y, 3.0f, 0.001f);
    CHECK_NEAR(p.bounds.max.y, 7.0f, 0.001f);
}

// ============================================================================
// Test: BVHPrimitive triangle intersection
// ============================================================================
static void test_primitive_triangle_intersect() {
    BVHPrimitive p;
    p.type = BVHPrimitive::Type::Triangle;
    p.v0 = Vec3(0, 0, 0);
    p.v1 = Vec3(10, 0, 0);
    p.v2 = Vec3(0, 10, 0);

    // Ray from above, hitting the triangle.
    float t;
    float u, v;
    CHECK(p.intersectTriangle(Vec3(5, 5, 1), Vec3(0, 0, -1), t, u, v));
    CHECK_NEAR(t, 1.0f, 0.01f);

    // Ray missing the triangle.
    CHECK(!p.intersectTriangle(Vec3(20, 20, 1), Vec3(0, 0, -1), t, u, v));
}

// ============================================================================
// Test: BVHPrimitive sphere intersection
// ============================================================================
static void test_primitive_sphere_intersect() {
    BVHPrimitive p;
    p.type = BVHPrimitive::Type::Sphere;
    p.sphereCenter = Vec3(10, 0, 0);
    p.sphereRadius = 2.0f;

    float t;
    // Ray from origin toward sphere.
    CHECK(p.intersectSphere(Vec3(0, 0, 0), Vec3(1, 0, 0), t));
    CHECK_NEAR(t, 8.0f, 0.01f);

    // Ray missing the sphere.
    CHECK(!p.intersectSphere(Vec3(0, 50, 0), Vec3(1, 0, 0), t));
}

// ============================================================================
// Test: BVHPrimitive compute normal
// ============================================================================
static void test_primitive_normal() {
    // Triangle in XY plane.
    BVHPrimitive p;
    p.type = BVHPrimitive::Type::Triangle;
    p.v0 = Vec3(0, 0, 0);
    p.v1 = Vec3(10, 0, 0);
    p.v2 = Vec3(0, 10, 0);
    Vec3 n = p.computeNormal(Vec3(5, 5, 0));
    CHECK_NEAR(n.z, 1.0f, 0.01f);

    // Sphere normal.
    BVHPrimitive s;
    s.type = BVHPrimitive::Type::Sphere;
    s.sphereCenter = Vec3(0, 0, 0);
    s.sphereRadius = 1.0f;
    Vec3 sn = s.computeNormal(Vec3(1, 0, 0));
    CHECK_NEAR(sn.x, 1.0f, 0.01f);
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
    std::vector<BVHPrimitive> prims(1);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(0, 0, 0);
    prims[0].v1 = Vec3(10, 0, 0);
    prims[0].v2 = Vec3(0, 10, 0);
    prims[0].computeBounds();

    std::size_t count = bvh.build(prims);
    CHECK(count > 0);
    CHECK(bvh.primitiveCount() == 1);
    CHECK(bvh.nodeCount() >= 1);
}

// ============================================================================
// Test: BVH build multiple primitives
// ============================================================================
static void test_bvh_multiple() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims;
    for (int i = 0; i < 20; ++i) {
        BVHPrimitive p;
        p.type = BVHPrimitive::Type::Triangle;
        p.v0 = Vec3(i * 2, 0, 0);
        p.v1 = Vec3(i * 2 + 10, 0, 0);
        p.v2 = Vec3(i * 2, 10, 0);
        p.computeBounds();
        prims.push_back(p);
    }

    std::size_t count = bvh.build(prims);
    CHECK(count > 0);
    CHECK(bvh.primitiveCount() == 20);
    CHECK(bvh.nodeCount() > 1); // should have interior nodes

    std::string s = bvh.stats();
    CHECK(s.find("BVH Stats") != std::string::npos);
    CHECK(s.find("Primitives: 20") != std::string::npos);
}

// ============================================================================
// Test: BVH trace hit
// ============================================================================
static void test_bvh_trace_hit() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims(1);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(0, 0, 0);
    prims[0].v1 = Vec3(10, 0, 0);
    prims[0].v2 = Vec3(0, 10, 0);
    prims[0].computeBounds();
    bvh.build(prims);

    RayHit hit;
    // Ray from above hitting the triangle.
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
    std::vector<BVHPrimitive> prims(1);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(0, 0, 0);
    prims[0].v1 = Vec3(10, 0, 0);
    prims[0].v2 = Vec3(0, 10, 0);
    prims[0].computeBounds();
    bvh.build(prims);

    RayHit hit;
    // Ray going away from the triangle.
    CHECK(!bvh.trace(Vec3(5, 5, 1), Vec3(0, 0, 1), 100.0f, hit));
    CHECK(!hit.hit);
}

// ============================================================================
// Test: BVH trace multiple primitives — nearest hit
// ============================================================================
static void test_bvh_trace_nearest() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims(2);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(0, 0, 0);
    prims[0].v1 = Vec3(10, 0, 0);
    prims[0].v2 = Vec3(0, 10, 0);
    prims[0].computeBounds();

    prims[1].type = BVHPrimitive::Type::Triangle;
    prims[1].v0 = Vec3(0, 0, 5);
    prims[1].v1 = Vec3(10, 0, 5);
    prims[1].v2 = Vec3(0, 10, 5);
    prims[1].computeBounds();

    bvh.build(prims);

    RayHit hit;
    // Ray from z=10 going down — should hit primitive 1 (closer).
    CHECK(bvh.trace(Vec3(5, 5, 10), Vec3(0, 0, -1), 100.0f, hit));
    CHECK(hit.objectIndex == 1);
    CHECK_NEAR(hit.distance, 5.0f, 0.01f);
}

// ============================================================================
// Test: BVH trace with sphere
// ============================================================================
static void test_bvh_trace_sphere() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims(1);
    prims[0].type = BVHPrimitive::Type::Sphere;
    prims[0].sphereCenter = Vec3(10, 0, 0);
    prims[0].sphereRadius = 2.0f;
    prims[0].computeBounds();
    bvh.build(prims);

    RayHit hit;
    CHECK(bvh.trace(Vec3(0, 0, 0), Vec3(1, 0, 0), 100.0f, hit));
    CHECK(hit.hit);
    CHECK_NEAR(hit.distance, 8.0f, 0.01f);
}

// ============================================================================
// Test: BVH traceAll
// ============================================================================
static void test_bvh_trace_all() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims(2);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(0, 0, 0);
    prims[0].v1 = Vec3(10, 0, 0);
    prims[0].v2 = Vec3(0, 10, 0);
    prims[0].computeBounds();

    prims[1].type = BVHPrimitive::Type::Triangle;
    prims[1].v0 = Vec3(0, 0, 5);
    prims[1].v1 = Vec3(10, 0, 5);
    prims[1].v2 = Vec3(0, 10, 5);
    prims[1].computeBounds();

    bvh.build(prims);

    std::vector<RayHit> hits;
    std::size_t count = bvh.traceAll(Vec3(5, 5, 10), Vec3(0, 0, -1), 100.0f, hits);
    CHECK(count == 2);
    CHECK(hits.size() == 2);
}

// ============================================================================
// Test: BVH bounds
// ============================================================================
static void test_bvh_bounds() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims(2);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(-5, -5, 0);
    prims[0].v1 = Vec3(5, -5, 0);
    prims[0].v2 = Vec3(0, 5, 0);
    prims[0].computeBounds();

    prims[1].type = BVHPrimitive::Type::Triangle;
    prims[1].v0 = Vec3(-5, -5, 10);
    prims[1].v1 = Vec3(5, -5, 10);
    prims[1].v2 = Vec3(0, 5, 10);
    prims[1].computeBounds();

    bvh.build(prims);

    AABB b = bvh.bounds();
    CHECK_NEAR(b.min.x, -5.0f, 0.01f);
    CHECK_NEAR(b.max.x, 5.0f, 0.01f);
    CHECK_NEAR(b.min.y, -5.0f, 0.01f);
    CHECK_NEAR(b.max.y, 5.0f, 0.01f);
    CHECK_NEAR(b.min.z, 0.0f, 0.01f);
    CHECK_NEAR(b.max.z, 10.0f, 0.01f);
}

// ============================================================================
// Test: BVH clear
// ============================================================================
static void test_bvh_clear() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims(1);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(0, 0, 0);
    prims[0].v1 = Vec3(10, 0, 0);
    prims[0].v2 = Vec3(0, 10, 0);
    prims[0].computeBounds();
    bvh.build(prims);
    CHECK(bvh.nodeCount() > 0);

    bvh.clear();
    CHECK(bvh.nodeCount() == 0);
    CHECK(bvh.primitiveCount() == 0);
}

// ============================================================================
// Test: RayTracingPipeline reflection
// ============================================================================
static void test_pipeline_reflection() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims;

    // Floor triangle.
    BVHPrimitive floor;
    floor.type = BVHPrimitive::Type::Triangle;
    floor.v0 = Vec3(-10, 0, 0);
    floor.v1 = Vec3(10, 0, 0);
    floor.v2 = Vec3(-10, 20, 0);
    floor.color = Vec3(0.5, 0.5, 0.5);
    floor.computeBounds();
    prims.push_back(floor);

    // Wall (for reflection).
    BVHPrimitive wall;
    wall.type = BVHPrimitive::Type::Triangle;
    wall.v0 = Vec3(10, 0, 0);
    wall.v1 = Vec3(10, 0, 20);
    wall.v2 = Vec3(10, 20, 20);
    wall.color = Vec3(1, 0, 0);
    wall.computeBounds();
    prims.push_back(wall);

    bvh.build(prims);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);
    pipeline.setMaxBounces(2);

    RayHit hit;
    Vec3 color = pipeline.castReflection(
        Vec3(0, 5, 5), Vec3(0, 0, -1), 100.0f, 0, hit);

    CHECK(hit.hit);
    CHECK(color.x >= 0.0f);
    CHECK(color.y >= 0.0f);
    CHECK(color.z >= 0.0f);
}

// ============================================================================
// Test: RayTracingPipeline shadow
// ============================================================================
static void test_pipeline_shadow() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims;

    BVHPrimitive floor;
    floor.type = BVHPrimitive::Type::Triangle;
    floor.v0 = Vec3(-10, 0, 0);
    floor.v1 = Vec3(10, 0, 0);
    floor.v2 = Vec3(-10, 20, 0);
    floor.computeBounds();
    prims.push_back(floor);

    BVHPrimitive occluder;
    occluder.type = BVHPrimitive::Type::Triangle;
    occluder.v0 = Vec3(0, 5, 4);
    occluder.v1 = Vec3(2, 5, 4);
    occluder.v2 = Vec3(1, 5, 6);
    occluder.computeBounds();
    prims.push_back(occluder);

    bvh.build(prims);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);

    // Point in shadow of occluder.
    bool shadowed = pipeline.castShadow(
        Vec3(1, 0, 5), Vec3(0, 1, 0), 100.0f);
    CHECK(shadowed);

    // Point not in shadow.
    bool notShadowed = pipeline.castShadow(
        Vec3(-5, 0, 5), Vec3(0, 1, 0), 100.0f);
    CHECK(!notShadowed);
}

// ============================================================================
// Test: RayTracingPipeline AO
// ============================================================================
static void test_pipeline_ao() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims;

    BVHPrimitive floor;
    floor.type = BVHPrimitive::Type::Triangle;
    floor.v0 = Vec3(-10, 0, 0);
    floor.v1 = Vec3(10, 0, 0);
    floor.v2 = Vec3(-10, 20, 0);
    floor.computeBounds();
    prims.push_back(floor);

    bvh.build(prims);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);

    // Point on the floor — should have some AO from the floor itself.
    float ao = pipeline.computeAO(Vec3(0, 0.1, 0), Vec3(0, 1, 0), 8, 0.5f);
    CHECK(ao >= 0.0f && ao <= 1.0f);
}

// ============================================================================
// Test: RayTracingPipeline tracePrimary
// ============================================================================
static void test_pipeline_trace_primary() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims;

    BVHPrimitive floor;
    floor.type = BVHPrimitive::Type::Triangle;
    floor.v0 = Vec3(-10, 0, 0);
    floor.v1 = Vec3(10, 0, 0);
    floor.v2 = Vec3(-10, 20, 0);
    floor.color = Vec3(0.5, 0.5, 0.5);
    floor.computeBounds();
    prims.push_back(floor);

    bvh.build(prims);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);

    RayHit hit;
    Vec3 color = pipeline.tracePrimary(
        Vec3(0, 5, 5), Vec3(0, 0, -1), 100.0f, hit);

    CHECK(hit.hit);
    CHECK(color.x >= 0.0f);
    CHECK(color.x <= 1.5f); // can exceed 1 with reflections
}

// ============================================================================
// Test: RayTracingPipeline stats
// ============================================================================
static void test_pipeline_stats() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims(1);
    prims[0].type = BVHPrimitive::Type::Triangle;
    prims[0].v0 = Vec3(0, 0, 0);
    prims[0].v1 = Vec3(10, 0, 0);
    prims[0].v2 = Vec3(0, 10, 0);
    prims[0].computeBounds();
    bvh.build(prims);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);

    std::string s = pipeline.stats();
    CHECK(s.find("Ray Tracing Pipeline Stats") != std::string::npos);
    CHECK(s.find("BVH:        attached") != std::string::npos);
}

// ============================================================================
// Test: RayTracingPipeline without BVH
// ============================================================================
static void test_pipeline_no_bvh() {
    RayTracingPipeline pipeline;
    pipeline.setBVH(nullptr);

    RayHit hit;
    CHECK(!pipeline.castShadow(Vec3(0, 0, 0), Vec3(0, 1, 0), 100.0f));

    float ao = pipeline.computeAO(Vec3(0, 0, 0), Vec3(0, 1, 0));
    CHECK_NEAR(ao, 1.0f, 0.001f);

    Vec3 color = pipeline.tracePrimary(Vec3(0, 0, 0), Vec3(0, 0, -1), 100.0f, hit);
    CHECK_NEAR(color.x, 0.0f, 0.001f);
}

// ============================================================================
// Test: Full pipeline — scene with multiple objects
// ============================================================================
static void test_full_pipeline() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims;

    // Floor.
    BVHPrimitive floor;
    floor.type = BVHPrimitive::Type::Triangle;
    floor.v0 = Vec3(-20, 0, 0);
    floor.v1 = Vec3(20, 0, 0);
    floor.v2 = Vec3(-20, 40, 0);
    floor.color = Vec3(0.3, 0.3, 0.3);
    floor.computeBounds();
    prims.push_back(floor);

    // Wall 1.
    BVHPrimitive wall1;
    wall1.type = BVHPrimitive::Type::Triangle;
    wall1.v0 = Vec3(-20, 0, 0);
    wall1.v1 = Vec3(-20, 0, 40);
    wall1.v2 = Vec3(-20, 20, 40);
    wall1.color = Vec3(0.2, 0.4, 0.6);
    wall1.computeBounds();
    prims.push_back(wall1);

    // Wall 2.
    BVHPrimitive wall2;
    wall2.type = BVHPrimitive::Type::Triangle;
    wall2.v0 = Vec3(20, 0, 0);
    wall2.v1 = Vec3(20, 0, 40);
    wall2.v2 = Vec3(20, 20, 40);
    wall2.color = Vec3(0.6, 0.4, 0.2);
    wall2.computeBounds();
    prims.push_back(wall2);

    // Sphere in the middle.
    BVHPrimitive sphere;
    sphere.type = BVHPrimitive::Type::Sphere;
    sphere.sphereCenter = Vec3(0, 5, 20);
    sphere.sphereRadius = 3.0f;
    sphere.color = Vec3(0.8, 0.8, 0.8);
    sphere.computeBounds();
    prims.push_back(sphere);

    std::size_t nodeCount = bvh.build(prims);
    CHECK(nodeCount > 0);
    CHECK(bvh.primitiveCount() == 4);

    RayTracingPipeline pipeline;
    pipeline.setBVH(&bvh);
    pipeline.setMaxBounces(2);

    // Ray hitting the sphere.
    RayHit hit;
    Vec3 rayDir(0, -0.5f, -1);
    float rlen = std::sqrt(rayDir.x * rayDir.x + rayDir.y * rayDir.y + rayDir.z * rayDir.z);
    rayDir = rayDir / rlen;
    Vec3 color = pipeline.tracePrimary(
        Vec3(0, 10, 30), rayDir, 100.0f, hit);
    CHECK(hit.hit);
    CHECK(color.x >= 0.0f);

    // Ray hitting the floor.
    RayHit hit2;
    Vec3 color2 = pipeline.tracePrimary(
        Vec3(0, 5, 10), Vec3(0, 0, -1), 100.0f, hit2);
    CHECK(hit2.hit);

    // Stats.
    std::string s = bvh.stats();
    CHECK(s.find("Primitives: 4") != std::string::npos);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> prims;
    for (int i = 0; i < 50; ++i) {
        BVHPrimitive p;
        p.type = BVHPrimitive::Type::Triangle;
        p.v0 = Vec3(i * 2, 0, 0);
        p.v1 = Vec3(i * 2 + 10, 0, 0);
        p.v2 = Vec3(i * 2, 10, 0);
        p.computeBounds();
        prims.push_back(p);
    }
    bvh.build(prims);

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
    test_primitive_triangle_bounds();
    test_primitive_sphere_bounds();
    test_primitive_triangle_intersect();
    test_primitive_sphere_intersect();
    test_primitive_normal();
    test_bvh_empty();
    test_bvh_single();
    test_bvh_multiple();
    test_bvh_trace_hit();
    test_bvh_trace_miss();
    test_bvh_trace_nearest();
    test_bvh_trace_sphere();
    test_bvh_trace_all();
    test_bvh_bounds();
    test_bvh_clear();
    test_pipeline_reflection();
    test_pipeline_shadow();
    test_pipeline_ao();
    test_pipeline_trace_primary();
    test_pipeline_stats();
    test_pipeline_no_bvh();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
