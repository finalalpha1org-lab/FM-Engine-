// ============================================================================
// FM Engine — Scene Query / Raycast System Tests (Step 31ll)
// ----------------------------------------------------------------------------
// Tests for QueryShape, QueryLayer, SceneQueryObject, QueryHit,
// and SceneQueryManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "physics/SceneQuery.h"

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

static void resetMgr(SceneQueryManager& mgr) {
    mgr.clear();
}

// ============================================================================
// Test: QueryShape factory methods
// ============================================================================
static void test_query_shape_factories() {
    auto s = QueryShape::sphere(2.0f);
    CHECK(s.type == QueryShapeType::Sphere);
    CHECK_NEAR(s.radius, 2.0f, 0.001f);

    auto b = QueryShape::box(Vec3(1, 2, 3));
    CHECK(b.type == QueryShapeType::Box);
    CHECK_NEAR(b.halfExtents.x, 1.0f, 0.001f);
    CHECK_NEAR(b.halfExtents.y, 2.0f, 0.001f);
    CHECK_NEAR(b.halfExtents.z, 3.0f, 0.001f);

    auto c = QueryShape::capsule(0.5f, 1.0f);
    CHECK(c.type == QueryShapeType::Capsule);
    CHECK_NEAR(c.capsuleRadius, 0.5f, 0.001f);
    CHECK_NEAR(c.capsuleHalfHeight, 1.0f, 0.001f);
}

// ============================================================================
// Test: QueryShape AABB computation
// ============================================================================
static void test_query_shape_aabb() {
    QueryShape s = QueryShape::sphere(1.0f);
    AABB aabb = s.computeAABB(Vec3(0, 0, 0), Quat(0, 0, 0, 1));
    CHECK_NEAR(aabb.min.x, -1.0f, 0.01f);
    CHECK_NEAR(aabb.max.x, 1.0f, 0.01f);

    QueryShape b = QueryShape::box(Vec3(2, 3, 4));
    AABB bbox = b.computeAABB(Vec3(0, 0, 0), Quat(0, 0, 0, 1));
    CHECK_NEAR(bbox.min.y, -3.0f, 0.01f);
    CHECK_NEAR(bbox.max.z, 4.0f, 0.01f);
}

// ============================================================================
// Test: Layer mask
// ============================================================================
static void test_layer_mask() {
    CHECK(layerMaskContains(QueryLayer_All, QueryLayer_Static));
    CHECK(layerMaskContains(QueryLayer_All, QueryLayer_Default));
    CHECK(layerMaskContains(QueryLayer_Static | QueryLayer_Dynamic, QueryLayer_Static));
    CHECK(layerMaskContains(QueryLayer_Static | QueryLayer_Dynamic, QueryLayer_Dynamic));
    CHECK(!layerMaskContains(QueryLayer_Static, QueryLayer_Dynamic));
    CHECK(!layerMaskContains(QueryLayer_None, QueryLayer_Default));
}

// ============================================================================
// Test: SceneQueryObject basics
// ============================================================================
static void test_object_basics() {
    SceneQueryObject obj(1, "sphere", QueryShape::sphere(1.0f), Vec3(5, 0, 0));
    obj.layers = QueryLayer_Static;
    obj.tag = "wall";

    CHECK(obj.id == 1);
    CHECK(obj.name == "sphere");
    CHECK_NEAR(obj.position.x, 5.0f, 0.001f);
    CHECK(obj.enabled);
    CHECK(obj.matchesLayers(QueryLayer_Static));
    CHECK(!obj.matchesLayers(QueryLayer_Dynamic));

    AABB wb = obj.worldBounds();
    CHECK_NEAR(wb.min.x, 4.0f, 0.01f);
    CHECK_NEAR(wb.max.x, 6.0f, 0.01f);
}

// ============================================================================
// Test: Object AABB overlap
// ============================================================================
static void test_object_aabb_overlap() {
    SceneQueryObject obj(1, "box", QueryShape::box(Vec3(1, 1, 1)), Vec3(0, 0, 0));
    AABB overlap = AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2));
    CHECK(obj.intersectsAABB(overlap));

    AABB far = AABB::fromCenterHalf(Vec3(10, 10, 10), Vec3(1, 1, 1));
    CHECK(!obj.intersectsAABB(far));
}

// ============================================================================
// Test: Manager add/remove/get
// ============================================================================
static void test_manager_objects() {
    SceneQueryManager mgr;
    CHECK(mgr.objectCount() == 0);

    SceneQueryObject obj(0, "a", QueryShape::sphere(1.0f), Vec3(0, 0, 0));
    std::uint32_t id = mgr.addObject(obj);
    CHECK(id > 0);
    CHECK(mgr.objectCount() == 1);
    CHECK(mgr.getObject(id) != nullptr);
    CHECK(mgr.getObject(id)->name == "a");

    // Remove.
    CHECK(mgr.removeObject(id));
    CHECK(mgr.objectCount() == 0);
    CHECK(mgr.getObject(id) == nullptr);
    CHECK(!mgr.removeObject(id));
}

// ============================================================================
// Test: Manager enable/disable
// ============================================================================
static void test_manager_enable_disable() {
    SceneQueryManager mgr;
    SceneQueryObject obj(0, "a", QueryShape::sphere(1.0f), Vec3(0, 0, 0));
    std::uint32_t id = mgr.addObject(obj);

    mgr.setObjectEnabled(id, false);
    CHECK(mgr.getObject(id)->enabled == false);

    mgr.setObjectEnabled(id, true);
    CHECK(mgr.getObject(id)->enabled == true);
}

// ============================================================================
// Test: Raycast against sphere
// ============================================================================
static void test_raycast_sphere() {
    SceneQueryManager mgr;
    SceneQueryObject sphere(0, "target", QueryShape::sphere(1.0f), Vec3(0, 0, 10));
    std::uint32_t id = mgr.addObject(sphere);

    // Ray from origin pointing +Z.
    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hit.hit);
    CHECK(hit.objectId == id);
    CHECK_NEAR(hit.distance, 9.0f, 0.01f);
    CHECK_NEAR(hit.point.z, 9.0f, 0.01f);
}

// ============================================================================
// Test: Raycast miss
// ============================================================================
static void test_raycast_miss() {
    SceneQueryManager mgr;
    SceneQueryObject sphere(0, "far", QueryShape::sphere(1.0f), Vec3(10, 10, 10));
    mgr.addObject(sphere);

    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(!hit.hit);
}

// ============================================================================
// Test: Raycast against box
// ============================================================================
static void test_raycast_box() {
    SceneQueryManager mgr;
    SceneQueryObject box(0, "wall", QueryShape::box(Vec3(1, 1, 1)), Vec3(0, 0, 10));
    std::uint32_t id = mgr.addObject(box);

    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hit.hit);
    CHECK(hit.objectId == id);
    CHECK_NEAR(hit.distance, 9.0f, 0.01f);
}

// ============================================================================
// Test: Raycast against capsule
// ============================================================================
static void test_raycast_capsule() {
    SceneQueryManager mgr;
    SceneQueryObject cap(0, "cap", QueryShape::capsule(0.5f, 2.0f), Vec3(0, 0, 10));
    std::uint32_t id = mgr.addObject(cap);

    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hit.hit);
    CHECK(hit.objectId == id);
}

// ============================================================================
// Test: Raycast with max distance
// ============================================================================
static void test_raycast_max_distance() {
    SceneQueryManager mgr;
    SceneQueryObject sphere(0, "far", QueryShape::sphere(1.0f), Vec3(0, 0, 20));
    mgr.addObject(sphere);

    // Ray with max distance 10 — should miss.
    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1), 10.0f);
    CHECK(!hit.hit);

    // Ray with no max distance — should hit.
    hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hit.hit);
}

// ============================================================================
// Test: Raycast with exclude
// ============================================================================
static void test_raycast_exclude() {
    SceneQueryManager mgr;
    SceneQueryObject sphere(0, "target", QueryShape::sphere(1.0f), Vec3(0, 0, 10));
    std::uint32_t id = mgr.addObject(sphere);

    // Without exclude — hit.
    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hit.hit);

    // With exclude — miss.
    hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1), 1e30f, QueryLayer_All, id);
    CHECK(!hit.hit);
}

// ============================================================================
// Test: Raycast with layer mask
// ============================================================================
static void test_raycast_layer_mask() {
    SceneQueryManager mgr;

    SceneQueryObject staticObj(0, "static", QueryShape::sphere(1.0f), Vec3(0, 0, 10));
    staticObj.layers = QueryLayer_Static;
    mgr.addObject(staticObj);

    SceneQueryObject dynObj(0, "dyn", QueryShape::sphere(1.0f), Vec3(0, 2, 10));
    dynObj.layers = QueryLayer_Dynamic;
    mgr.addObject(dynObj);

    // Query static only.
    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1), 1e30f, QueryLayer_Static);
    CHECK(hit.hit);
    CHECK(hit.objectName == "static");

    // Query dynamic only — ray toward (0, 2, 10).
    hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 2, 10).normalized(), 1e30f, QueryLayer_Dynamic);
    CHECK(hit.hit);
    CHECK(hit.objectName == "dyn");

    // Query all — should hit static (closer).
    hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1), 1e30f, QueryLayer_All);
    CHECK(hit.hit);
    CHECK(hit.objectName == "static");
}

// ============================================================================
// Test: Raycast disabled object
// ============================================================================
static void test_raycast_disabled() {
    SceneQueryManager mgr;
    SceneQueryObject sphere(0, "off", QueryShape::sphere(1.0f), Vec3(0, 0, 10));
    std::uint32_t id = mgr.addObject(sphere);
    mgr.setObjectEnabled(id, false);

    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(!hit.hit);
}

// ============================================================================
// Test: Raycast all hits
// ============================================================================
static void test_raycast_all() {
    SceneQueryManager mgr;

    SceneQueryObject s1(0, "near", QueryShape::sphere(1.0f), Vec3(0, 0, 10));
    mgr.addObject(s1);

    SceneQueryObject s2(0, "far", QueryShape::sphere(1.0f), Vec3(0, 0, 20));
    mgr.addObject(s2);

    SceneQueryObject s3(0, "side", QueryShape::sphere(1.0f), Vec3(0, 5, 15));
    mgr.addObject(s3);

    auto hits = mgr.raycastAll(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hits.size() >= 2);
    // Sorted by distance — first should be the nearest.
    CHECK(hits[0].objectName == "near");
    CHECK(hits[0].distance <= hits[1].distance);
}

// ============================================================================
// Test: Sphere cast
// ============================================================================
static void test_sphere_cast() {
    SceneQueryManager mgr;
    SceneQueryObject sphere(0, "target", QueryShape::sphere(1.0f), Vec3(0, 0, 10));
    std::uint32_t id = mgr.addObject(sphere);

    // Sweep a sphere along +Z.
    QueryHit hit = mgr.sphereCast(Vec3(0, 0, 0), 0.5f, Vec3(0, 0, 1));
    CHECK(hit.hit);
    CHECK(hit.objectId == id);
}

// ============================================================================
// Test: Overlap sphere
// ============================================================================
static void test_overlap_sphere() {
    SceneQueryManager mgr;

    SceneQueryObject near(0, "near", QueryShape::sphere(1.0f), Vec3(0, 0, 5));
    mgr.addObject(near);

    SceneQueryObject far(0, "far", QueryShape::sphere(1.0f), Vec3(0, 0, 20));
    mgr.addObject(far);

    auto hits = mgr.overlapSphere(Vec3(0, 0, 0), 10.0f);
    CHECK(hits.size() == 1);
    CHECK(hits[0].objectName == "near");
}

// ============================================================================
// Test: Overlap box
// ============================================================================
static void test_overlap_box() {
    SceneQueryManager mgr;

    SceneQueryObject inside(0, "in", QueryShape::sphere(1.0f), Vec3(0, 0, 0));
    mgr.addObject(inside);

    SceneQueryObject outside(0, "out", QueryShape::sphere(1.0f), Vec3(20, 20, 20));
    mgr.addObject(outside);

    AABB query = AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(5, 5, 5));
    auto hits = mgr.overlapBox(query);
    CHECK(hits.size() == 1);
    CHECK(hits[0].objectName == "in");
}

// ============================================================================
// Test: Overlap capsule
// ============================================================================
static void test_overlap_capsule() {
    SceneQueryManager mgr;

    SceneQueryObject inside(0, "in", QueryShape::sphere(1.0f), Vec3(0, 0, 0));
    mgr.addObject(inside);

    SceneQueryObject far(0, "far", QueryShape::sphere(1.0f), Vec3(30, 0, 0));
    mgr.addObject(far);

    auto hits = mgr.overlapCapsule(Vec3(0, 0, 0), 1.0f, 5.0f);
    CHECK(hits.size() == 1);
    CHECK(hits[0].objectName == "in");
}

// ============================================================================
// Test: Closest point
// ============================================================================
static void test_closest_point() {
    SceneQueryManager mgr;

    SceneQueryObject near(0, "near", QueryShape::sphere(1.0f), Vec3(0, 0, 5));
    mgr.addObject(near);

    SceneQueryObject far(0, "far", QueryShape::sphere(1.0f), Vec3(0, 0, 30));
    mgr.addObject(far);

    QueryHit hit = mgr.closestPoint(Vec3(0, 0, 0));
    CHECK(hit.hit);
    CHECK(hit.objectName == "near");
    CHECK_NEAR(hit.distance, 5.0f, 0.01f);
}

// ============================================================================
// Test: Raycast against mesh
// ============================================================================
static void test_raycast_mesh() {
    SceneQueryManager mgr;

    // Create a simple triangle mesh (a quad as two triangles) at z=10.
    std::vector<Vec3> verts = {
        Vec3(-1, -1, 10),
        Vec3(1, -1, 10),
        Vec3(1, 1, 10),
        Vec3(-1, 1, 10)
    };
    std::vector<std::array<int, 3>> tris = {
        {0, 1, 2},
        {0, 2, 3}
    };
    QueryShape mesh = QueryShape::mesh(verts, tris);
    SceneQueryObject obj(0, "mesh", mesh, Vec3(0, 0, 0));
    std::uint32_t id = mgr.addObject(obj);

    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hit.hit);
    CHECK(hit.objectId == id);
    CHECK_NEAR(hit.distance, 10.0f, 0.01f);
}

// ============================================================================
// Test: Multiple objects, closest hit
// ============================================================================
static void test_multiple_closest() {
    SceneQueryManager mgr;

    SceneQueryObject far(0, "far", QueryShape::sphere(1.0f), Vec3(0, 0, 30));
    mgr.addObject(far);

    SceneQueryObject mid(0, "mid", QueryShape::sphere(1.0f), Vec3(0, 0, 20));
    mgr.addObject(mid);

    SceneQueryObject near(0, "near", QueryShape::sphere(1.0f), Vec3(0, 0, 10));
    mgr.addObject(near);

    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
    CHECK(hit.hit);
    CHECK(hit.objectName == "near");
    CHECK_NEAR(hit.distance, 9.0f, 0.01f);
}

// ============================================================================
// Test: Manager stats
// ============================================================================
static void test_manager_stats() {
    SceneQueryManager mgr;

    mgr.addObject(SceneQueryObject(0, "s1", QueryShape::sphere(1.0f), Vec3(0, 0, 0)));
    mgr.addObject(SceneQueryObject(0, "b1", QueryShape::box(Vec3(1, 1, 1)), Vec3(0, 0, 0)));
    mgr.addObject(SceneQueryObject(0, "c1", QueryShape::capsule(0.5f, 1.0f), Vec3(0, 0, 0)));

    std::string s = mgr.stats();
    CHECK(s.find("Scene Query Stats") != std::string::npos);
    CHECK(s.find("3") != std::string::npos);
    CHECK(s.find("Sphere:") != std::string::npos);
    CHECK(s.find("Box:") != std::string::npos);
    CHECK(s.find("Capsule:") != std::string::npos);
}

// ============================================================================
// Test: Full pipeline — scene with multiple shapes and queries
// ============================================================================
static void test_full_pipeline() {
    SceneQueryManager mgr;

    // Build a scene: walls (static), enemies (dynamic), triggers.
    SceneQueryObject wall1(0, "wall1", QueryShape::box(Vec3(5, 5, 1)), Vec3(0, 0, -10));
    wall1.layers = QueryLayer_Static;
    wall1.tag = "wall";
    mgr.addObject(wall1);

    SceneQueryObject wall2(0, "wall2", QueryShape::box(Vec3(5, 5, 1)), Vec3(0, 0, 10));
    wall2.layers = QueryLayer_Static;
    wall2.tag = "wall";
    mgr.addObject(wall2);

    SceneQueryObject enemy(0, "enemy", QueryShape::sphere(1.0f), Vec3(0, 0, 0));
    enemy.layers = QueryLayer_Dynamic;
    enemy.tag = "enemy";
    std::uint32_t enemyId = mgr.addObject(enemy);

    SceneQueryObject trigger(0, "trigger", QueryShape::sphere(3.0f), Vec3(0, 0, 0));
    trigger.layers = QueryLayer_Trigger;
    trigger.tag = "trigger";
    mgr.addObject(trigger);

    CHECK(mgr.objectCount() == 4);

    // Raycast toward wall1 — should hit static.
    QueryHit hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, -1), 1e30f, QueryLayer_Static);
    CHECK(hit.hit);
    CHECK(hit.objectName == "wall1");
    CHECK(hit.tag == "wall");

    // Raycast toward enemy — should hit dynamic.
    hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1), 1e30f, QueryLayer_Dynamic);
    CHECK(hit.hit);
    CHECK(hit.objectName == "enemy");

    // Overlap sphere around origin — should hit enemy and trigger.
    auto overlaps = mgr.overlapSphere(Vec3(0, 0, 0), 5.0f, QueryLayer_All);
    CHECK(overlaps.size() >= 2);

    // Overlap with trigger layer only.
    auto triggers = mgr.overlapSphere(Vec3(0, 0, 0), 5.0f, QueryLayer_Trigger);
    CHECK(triggers.size() == 1);
    CHECK(triggers[0].tag == "trigger");

    // Remove enemy and verify it no longer appears.
    mgr.removeObject(enemyId);
    hit = mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1), 1e30f, QueryLayer_Dynamic);
    CHECK(!hit.hit);

    // Stats.
    std::string s = mgr.stats();
    CHECK(s.find("3") != std::string::npos);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    SceneQueryManager mgr;

    for (int i = 0; i < 20; ++i) {
        SceneQueryObject obj(0, "t" + std::to_string(i),
                             QueryShape::sphere(1.0f),
                             Vec3(i * 2.0f, 0, 10));
        mgr.addObject(obj);
    }

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&mgr]() {
            for (int i = 0; i < 50; ++i) {
                mgr.raycast(Vec3(0, 0, 0), Vec3(0, 0, 1));
                mgr.overlapSphere(Vec3(0, 0, 0), 100.0f);
                mgr.stats();
            }
        });
    }
    for (auto& t : threads) t.join();

    CHECK(mgr.objectCount() == 20);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    test_query_shape_factories();
    test_query_shape_aabb();
    test_layer_mask();
    test_object_basics();
    test_object_aabb_overlap();
    test_manager_objects();
    test_manager_enable_disable();
    test_raycast_sphere();
    test_raycast_miss();
    test_raycast_box();
    test_raycast_capsule();
    test_raycast_max_distance();
    test_raycast_exclude();
    test_raycast_layer_mask();
    test_raycast_disabled();
    test_raycast_all();
    test_sphere_cast();
    test_overlap_sphere();
    test_overlap_box();
    test_overlap_capsule();
    test_closest_point();
    test_raycast_mesh();
    test_multiple_closest();
    test_manager_stats();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
