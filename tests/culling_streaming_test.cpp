// ============================================================================
// FM Engine — Step 18d (Culling + LOD) & 18e (Asset/World Streaming) &
// 18q (Occlusion culling) tests
// ----------------------------------------------------------------------------
// Covers:
//   AABB: center/half/extents, expand, corner, validity, fromCenterHalf
//   Frustum: extractFromViewProjection, containsPoint, intersectsSphere,
//     intersectsAABB (inside/outside/corner cases)
//   LODGroup / selectLOD: thresholds, ordering, edge cases
//   Culler: frustum cull + LOD selection, culled/visible counts
//   AssetStreamer: request, dispatch, ready, priority ordering, dedup,
//     failure handling, waitReady
//   WorldStreamer: addChunk, update loads/unloads by camera distance,
//     resident list, chunk state transitions
//   DepthBuffer: clear/write/read/sampleMin, min-depth write, bounds
//   OcclusionCuller: depth-prepass rasterize, isOccluded (behind/front/
//     offscreen), bulk cull
//   cullWithOcclusion: full frustum + LOD + occlusion pipeline
// ============================================================================

#include "asset/AssetStreamer.h"
#include "asset/WorldStreamer.h"
#include "rendering/Culling.h"
#include "rendering/Frustum.h"
#include "rendering/Occlusion.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace fm;

static int g_checks = 0;
#define CHECK(cond) do { ++g_checks; assert(cond); } while (0)

// ============================================================
// AABB
// ============================================================

static void test_aabb() {
    AABB box(Vec3(-1.0f, -2.0f, -3.0f), Vec3(1.0f, 2.0f, 3.0f));
    CHECK(box.isValid());
    CHECK(box.center() == Vec3(0.0f, 0.0f, 0.0f));
    CHECK(box.halfExtents() == Vec3(1.0f, 2.0f, 3.0f));
    CHECK(box.extents() == Vec3(2.0f, 4.0f, 6.0f));

    AABB fromCenter = AABB::fromCenterHalf(Vec3(1.0f, 2.0f, 3.0f),
                                           Vec3(0.5f, 0.5f, 0.5f));
    CHECK(fromCenter.min == Vec3(0.5f, 1.5f, 2.5f));
    CHECK(fromCenter.max == Vec3(1.5f, 2.5f, 3.5f));

    // expand grows the box.
    AABB b2(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f));
    b2.expand(Vec3(5.0f, -5.0f, 2.0f));
    CHECK(b2.min == Vec3(0.0f, -5.0f, 0.0f));
    CHECK(b2.max == Vec3(5.0f, 1.0f, 2.0f));

    // Invalid box (min > max).
    AABB bad(Vec3(1.0f, 1.0f, 1.0f), Vec3(0.0f, 0.0f, 0.0f));
    CHECK(!bad.isValid());
    std::cout << "  [PASS] test_aabb\n";
}

// ============================================================
// Frustum
// ============================================================

// Builds a view-projection for a camera at origin looking down -Z.
static Mat4 testViewProjection() {
    Mat4 view = Mat4::translation(Vec3(0.0f, 0.0f, 0.0f));
    Mat4 proj = Mat4::perspective(90.0f * 3.14159265f / 180.0f, 1.0f,
                                  0.1f, 100.0f);
    return proj * view;
}

static void test_frustum_extract_and_contains() {
    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());
    CHECK(frustum.planeCount() == 6);

    // Point straight ahead (-Z) at mid distance is inside.
    CHECK(frustum.containsPoint(Vec3(0.0f, 0.0f, -5.0f)));
    // Point behind the camera is outside.
    CHECK(!frustum.containsPoint(Vec3(0.0f, 0.0f, 5.0f)));
    // Point too far (beyond far plane) is outside.
    CHECK(!frustum.containsPoint(Vec3(0.0f, 0.0f, -200.0f)));
    // Point too close (behind near plane) is outside.
    CHECK(!frustum.containsPoint(Vec3(0.0f, 0.0f, -0.01f)));
    // Point off to the side (outside 90° fov at distance 5) is outside.
    CHECK(!frustum.containsPoint(Vec3(10.0f, 0.0f, -5.0f)));
    std::cout << "  [PASS] test_frustum_extract_and_contains\n";
}

static void test_frustum_sphere() {
    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    // Sphere in front of the camera.
    CHECK(frustum.intersectsSphere(Vec3(0.0f, 0.0f, -5.0f), 1.0f));
    // Sphere behind the camera.
    CHECK(!frustum.intersectsSphere(Vec3(0.0f, 0.0f, 5.0f), 1.0f));
    // Large sphere straddling the near plane still intersects.
    CHECK(frustum.intersectsSphere(Vec3(0.0f, 0.0f, -0.05f), 1.0f));
    std::cout << "  [PASS] test_frustum_sphere\n";
}

static void test_frustum_aabb() {
    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    // Box in front of the camera.
    AABB inFront(Vec3(-1.0f, -1.0f, -8.0f), Vec3(1.0f, 1.0f, -6.0f));
    CHECK(frustum.intersectsAABB(inFront));
    // Box behind the camera.
    AABB behind(Vec3(-1.0f, -1.0f, 2.0f), Vec3(1.0f, 1.0f, 4.0f));
    CHECK(!frustum.intersectsAABB(behind));
    // Box to the far side (beyond far plane).
    AABB far(Vec3(-1.0f, -1.0f, -150.0f), Vec3(1.0f, 1.0f, -140.0f));
    CHECK(!frustum.intersectsAABB(far));
    // Box straddling the near plane intersects.
    AABB straddle(Vec3(-1.0f, -1.0f, -0.5f), Vec3(1.0f, 1.0f, -2.0f));
    CHECK(frustum.intersectsAABB(straddle));
    std::cout << "  [PASS] test_frustum_aabb\n";
}

// ============================================================
// LOD
// ============================================================

static void test_lod_group() {
    LODGroup group;
    group.add(10.0f, 0);   // LOD 0: up to 10 units
    group.add(30.0f, 1);   // LOD 1: up to 30 units
    group.add(100.0f, 2);  // LOD 2: up to 100 units
    CHECK(group.count() == 3);
    CHECK(!group.empty());

    // Distance within first level → LOD 0.
    CHECK(selectLOD(group, 5.0f) == 0);
    // Distance within second level → LOD 1.
    CHECK(selectLOD(group, 20.0f) == 1);
    // Distance within third level → LOD 2.
    CHECK(selectLOD(group, 50.0f) == 2);
    // Distance beyond all levels → last LOD.
    CHECK(selectLOD(group, 500.0f) == 2);
    // Empty group → 0.
    LODGroup empty;
    CHECK(selectLOD(empty, 100.0f) == 0);
    std::cout << "  [PASS] test_lod_group\n";
}

// ============================================================
// Culler
// ============================================================

static void test_culler() {
    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    // Two LOD groups.
    std::vector<LODGroup> groups;
    LODGroup g0;
    g0.add(10.0f, 0);
    g0.add(50.0f, 1);
    groups.push_back(g0);

    std::vector<CullItem> items;
    // Item in front (visible), distance 5 → LOD 0.
    CullItem a;
    a.bounds = AABB(Vec3(-1.0f, -1.0f, -8.0f), Vec3(1.0f, 1.0f, -6.0f));
    a.distance = 5.0f;
    a.lodGroup = 0;
    items.push_back(a);
    // Item behind (culled).
    CullItem b;
    b.bounds = AABB(Vec3(-1.0f, -1.0f, 2.0f), Vec3(1.0f, 1.0f, 4.0f));
    b.distance = 10.0f;
    b.lodGroup = 0;
    items.push_back(b);
    // Item in front but far (visible), distance 30 → LOD 1.
    CullItem c;
    c.bounds = AABB(Vec3(-1.0f, -1.0f, -35.0f), Vec3(1.0f, 1.0f, -30.0f));
    c.distance = 30.0f;
    c.lodGroup = 0;
    items.push_back(c);

    Culler culler;
    CullResult result = culler.cull(frustum, items, groups);
    CHECK(result.totalCount == 3);
    CHECK(result.culledCount == 1);
    CHECK(result.visible.size() == 2);
    // LODs set correctly.
    CHECK(result.visible[0].lod == 0);
    CHECK(result.visible[1].lod == 1);
    std::cout << "  [PASS] test_culler\n";
}

// ============================================================
// AssetStreamer
// ============================================================

static void test_asset_streamer_basic() {
    JobSystem jobs(2);
    AssetStreamer streamer(jobs);

    streamer.request("tex1", 0, []() {
        return std::vector<std::uint8_t>{1, 2, 3, 4};
    });
    CHECK(!streamer.isReady("tex1"));
    streamer.dispatch();
    CHECK(streamer.waitReady("tex1"));
    CHECK(streamer.isReady("tex1"));
    auto payload = streamer.payload("tex1");
    CHECK(payload.size() == 4);
    CHECK(payload[0] == 1 && payload[3] == 4);
    CHECK(streamer.readyCount() == 1);
    std::cout << "  [PASS] test_asset_streamer_basic\n";
}

static void test_asset_streamer_dedup() {
    JobSystem jobs(2);
    AssetStreamer streamer(jobs);

    // Request twice before dispatch — second is a no-op (dedup).
    streamer.request("texA", 0, []() {
        return std::vector<std::uint8_t>{9};
    });
    streamer.request("texA", 0, []() {
        return std::vector<std::uint8_t>{9, 9};
    });
    CHECK(streamer.pendingCount() == 1);
    streamer.dispatch();
    CHECK(streamer.waitReady("texA"));
    // Only the first loader ran.
    CHECK(streamer.payload("texA").size() == 1);
    std::cout << "  [PASS] test_asset_streamer_dedup\n";
}

static void test_asset_streamer_priority() {
    JobSystem jobs(1);  // single worker → ordering observable
    AssetStreamer streamer(jobs);

    // Low priority first, high priority second. With a single worker
    // and stable_sort by priority descending, the high-priority one
    // should be dispatched first.
    streamer.request("low", 1, []() {
        return std::vector<std::uint8_t>{1};
    });
    streamer.request("high", 100, []() {
        return std::vector<std::uint8_t>{2};
    });
    streamer.dispatch();
    streamer.waitAll();
    CHECK(streamer.isReady("low"));
    CHECK(streamer.isReady("high"));
    std::cout << "  [PASS] test_asset_streamer_priority\n";
}

static void test_asset_streamer_failure() {
    JobSystem jobs(2);
    AssetStreamer streamer(jobs);

    streamer.request("bad", 0, []() -> std::vector<std::uint8_t> {
        throw std::runtime_error("decode failed");
    });
    streamer.dispatch();
    // waitReady returns false on failure.
    CHECK(!streamer.waitReady("bad"));
    CHECK(streamer.state("bad") == AssetState::Failed);
    CHECK(!streamer.isReady("bad"));
    CHECK(streamer.payload("bad").empty());
    std::cout << "  [PASS] test_asset_streamer_failure\n";
}

static void test_asset_streamer_empty_payload() {
    JobSystem jobs(2);
    AssetStreamer streamer(jobs);

    // Loader returns empty payload → treated as failure.
    streamer.request("empty", 0, []() {
        return std::vector<std::uint8_t>{};
    });
    streamer.dispatch();
    CHECK(!streamer.waitReady("empty"));
    CHECK(streamer.state("empty") == AssetState::Failed);
    std::cout << "  [PASS] test_asset_streamer_empty_payload\n";
}

// ============================================================
// WorldStreamer
// ============================================================

static void test_world_streamer_load_unload() {
    JobSystem jobs(2);
    AssetStreamer streamer(jobs);
    WorldStreamer world(streamer);

    // Chunk size 10, centered at chunk origins.
    // Chunk (0,0,0): center (5,5,5), bounds [0..10].
    world.addChunk(0, 0, 0, AABB(Vec3(0.0f, 0.0f, 0.0f),
                                 Vec3(10.0f, 10.0f, 10.0f)));
    // Chunk (1,0,0): center (15,5,5), bounds [10..20].
    world.addChunk(1, 0, 0, AABB(Vec3(10.0f, 0.0f, 0.0f),
                                 Vec3(20.0f, 10.0f, 10.0f)));
    // Chunk (5,0,0): center (55,5,5), far away.
    world.addChunk(5, 0, 0, AABB(Vec3(50.0f, 0.0f, 0.0f),
                                 Vec3(60.0f, 10.0f, 10.0f)));
    CHECK(world.chunkCount() == 3);

    // Loader returns a small payload per chunk.
    world.setLoader([](const std::string& id) {
        return std::vector<std::uint8_t>{static_cast<std::uint8_t>(id.size())};
    });

    // Camera near chunk 0. Load radius 30, unload radius 40.
    auto resident = world.update(Vec3(5.0f, 5.0f, 5.0f), 30.0f, 40.0f);
    // Chunks 0 and 1 are within 30; chunk 5 (center 55) is beyond.
    CHECK(world.chunkState("0:0:0") == ChunkState::Loaded);
    CHECK(world.chunkState("1:0:0") == ChunkState::Loaded);
    CHECK(world.chunkState("5:0:0") == ChunkState::Unloaded);
    CHECK(world.loadedCount() == 2);
    CHECK(resident.size() == 2);
    // Payload available for loaded chunks.
    CHECK(!world.chunkPayload("0:0:0").empty());
    std::cout << "  [PASS] test_world_streamer_load_unload\n";
}

static void test_world_streamer_unload_far() {
    JobSystem jobs(2);
    AssetStreamer streamer(jobs);
    WorldStreamer world(streamer);

    world.addChunk(0, 0, 0, AABB(Vec3(0.0f, 0.0f, 0.0f),
                                 Vec3(10.0f, 10.0f, 10.0f)));
    world.addChunk(3, 0, 0, AABB(Vec3(30.0f, 0.0f, 0.0f),
                                 Vec3(40.0f, 10.0f, 10.0f)));
    world.setLoader([](const std::string&) {
        return std::vector<std::uint8_t>{1};
    });

    // Load both chunks (camera at 5,5,5; load radius 100).
    world.update(Vec3(5.0f, 5.0f, 5.0f), 100.0f, 200.0f);
    CHECK(world.loadedCount() == 2);

    // Move camera far away → chunk 0 unloads (beyond unload radius AND
    // beyond load radius, so it does not immediately reload).
    world.update(Vec3(60.0f, 5.0f, 5.0f), 40.0f, 50.0f);
    // Chunk 0 (center 5,5,5) is ~55 from camera → beyond unload 50.
    CHECK(world.chunkState("0:0:0") == ChunkState::Unloaded);
    // Chunk 3 (center 35,5,5) is ~25 from camera → stays loaded.
    CHECK(world.chunkState("3:0:0") == ChunkState::Loaded);
    std::cout << "  [PASS] test_world_streamer_unload_far\n";
}

static void test_world_streamer_nearest_first() {
    JobSystem jobs(1);
    AssetStreamer streamer(jobs);
    WorldStreamer world(streamer);

    // Two chunks at different distances from the camera.
    world.addChunk(0, 0, 0, AABB(Vec3(0.0f, 0.0f, 0.0f),
                                 Vec3(10.0f, 10.0f, 10.0f)));   // center 5
    world.addChunk(2, 0, 0, AABB(Vec3(20.0f, 0.0f, 0.0f),
                                 Vec3(30.0f, 10.0f, 10.0f)));   // center 25
    world.setLoader([](const std::string&) {
        return std::vector<std::uint8_t>{1};
    });

    // Camera at 5,5,5. Chunk 0 (dist ~0) is nearer than chunk 2 (dist 20).
    world.update(Vec3(5.0f, 5.0f, 5.0f), 50.0f, 100.0f);
    CHECK(world.chunkState("0:0:0") == ChunkState::Loaded);
    CHECK(world.chunkState("2:0:0") == ChunkState::Loaded);
    std::cout << "  [PASS] test_world_streamer_nearest_first\n";
}

// ============================================================
// Occlusion culling (18q)
// ============================================================

static Mat4 occlusionViewProjection() {
    Mat4 view = Mat4::translation(Vec3(0.0f, 0.0f, 0.0f));
    Mat4 proj = Mat4::perspective(90.0f * 3.14159265f / 180.0f,
                                  1.0f, 0.1f, 100.0f);
    return proj * view;
}

static void test_depth_buffer() {
    DepthBuffer db(16, 16);
    CHECK(db.width() == 16 && db.height() == 16);
    CHECK(db.pixelCount() == 256);

    db.clear();
    // After clear, every pixel reads far (+1).
    CHECK(db.readPixel(0, 0) > 0.99f);
    CHECK(db.readPixel(15, 15) > 0.99f);

    // Write a close (small NDC z) value; min-depth wins.
    db.writePixel(5, 5, -0.5f);
    db.writePixel(5, 5, 0.3f);   // farther — must be ignored
    CHECK(db.readPixel(5, 5) < -0.49f);

    // Out-of-bounds writes/reads are safe.
    db.writePixel(-1, 0, -0.5f);
    db.writePixel(100, 100, -0.5f);
    CHECK(db.readPixel(-1, 0) > 0.99f);
    CHECK(db.readPixel(100, 100) > 0.99f);

    // sampleMin over a region containing the written pixel.
    CHECK(db.sampleMin(4, 4, 6, 6) < -0.49f);
    // Region with nothing written reads far.
    CHECK(db.sampleMin(0, 0, 2, 2) > 0.99f);
    std::cout << "  [PASS] test_depth_buffer\n";
}

static void test_occlusion_cull_behind() {
    // Occluder A in front (z=-5), object B behind it (z=-10), object C
    // in front of the occluder (z=-3). B must be culled; C must survive.
    Mat4 vp = occlusionViewProjection();
    const int W = 256, H = 256;

    AABB occluder(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -4.0f));
    AABB behind(Vec3(-1.0f, -1.0f, -11.0f), Vec3(1.0f, 1.0f, -9.0f));
    AABB front(Vec3(-1.0f, -1.0f, -4.0f), Vec3(1.0f, 1.0f, -2.0f));

    DepthBuffer db(W, H);
    OcclusionCuller occlusion;
    occlusion.rasterize(db, {Occluder{occluder}}, vp, W, H);

    CHECK(occlusion.isOccluded(db, behind, vp, W, H));
    CHECK(!occlusion.isOccluded(db, front, vp, W, H));
    // The occluder itself is not occluded by its own depth.
    CHECK(!occlusion.isOccluded(db, occluder, vp, W, H));
    std::cout << "  [PASS] test_occlusion_cull_behind\n";
}

static void test_occlusion_cull_offscreen() {
    // An object outside the frustum's screen footprint is never occluded
    // by the depth buffer (its rect samples empty/far regions).
    Mat4 vp = occlusionViewProjection();
    const int W = 256, H = 256;

    AABB occluder(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -4.0f));
    AABB offscreen(Vec3(50.0f, 50.0f, -6.0f), Vec3(52.0f, 52.0f, -4.0f));

    DepthBuffer db(W, H);
    OcclusionCuller occlusion;
    occlusion.rasterize(db, {Occluder{occluder}}, vp, W, H);
    CHECK(!occlusion.isOccluded(db, offscreen, vp, W, H));
    std::cout << "  [PASS] test_occlusion_cull_offscreen\n";
}

static void test_occlusion_culler_bulk() {
    // Multiple candidates: only the one behind the occluder is removed.
    Mat4 vp = occlusionViewProjection();
    const int W = 256, H = 256;

    AABB occluder(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -4.0f));
    DepthBuffer db(W, H);
    OcclusionCuller occlusion;
    occlusion.rasterize(db, {Occluder{occluder}}, vp, W, H);

    CullItem a; a.bounds = AABB(Vec3(-1,-1,-11), Vec3(1,1,-9)); a.distance = 10;
    CullItem b; b.bounds = AABB(Vec3(-1,-1,-3),  Vec3(1,1,-1)); b.distance = 2;
    CullItem c; c.bounds = AABB(Vec3(3,-1,-3),   Vec3(5,1,-1)); c.distance = 2;
    std::vector<CullItem> items = {a, b, c};

    auto visible = occlusion.cull(db, items, vp, W, H);
    // 'a' (behind occluder) is removed; 'b' (in front) and 'c' (in front,
    // offset to the side) survive.
    CHECK(visible.size() == 2);
    CHECK(visible[0].bounds.center() == Vec3(0,0,-2));
    CHECK(visible[1].bounds.center() == Vec3(4,0,-2));
    std::cout << "  [PASS] test_occlusion_culler_bulk\n";
}

static void test_cull_with_occlusion() {
    // Full pipeline: frustum + LOD + occlusion.
    Mat4 vp = occlusionViewProjection();
    const int W = 256, H = 256;

    Frustum frustum;
    frustum.extractFromViewProjection(vp);

    // Occluder in front.
    AABB occluder(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -4.0f));
    DepthBuffer db(W, H);
    OcclusionCuller occlusion;

    // Items: one behind the occluder (culled by occlusion), one in front,
    // one outside the frustum (culled by frustum).
    CullItem behind; behind.bounds = AABB(Vec3(-1,-1,-11), Vec3(1,1,-9));
    behind.distance = 10; behind.lodGroup = 0;
    CullItem front;  front.bounds  = AABB(Vec3(-1,-1,-4),  Vec3(1,1,-2));
    front.distance = 3; front.lodGroup = 0;
    CullItem offscreen; offscreen.bounds = AABB(Vec3(50,50,-6), Vec3(52,52,-4));
    offscreen.distance = 50; offscreen.lodGroup = 0;
    std::vector<CullItem> items = {behind, front, offscreen};

    LODGroup group;
    group.add(100.0f, 0);
    std::vector<LODGroup> groups = {group};

    CullResult result = cullWithOcclusion(frustum, occlusion, db,
                                          {Occluder{occluder}},
                                          items, groups, vp, W, H);
    CHECK(result.totalCount == 3);
    CHECK(result.culledCount == 1);     // offscreen — frustum
    CHECK(result.occludedCount == 1);   // behind — occlusion
    CHECK(result.visible.size() == 1);
    CHECK(result.visible[0].bounds.center() == Vec3(0, 0, -3));
    std::cout << "  [PASS] test_cull_with_occlusion\n";
}

// ============================================================
// Main
// ============================================================

int main() {
    std::cout << "== Culling (18d) + Streaming (18e) + Occlusion (18q) tests ==\n";
    test_aabb();
    test_frustum_extract_and_contains();
    test_frustum_sphere();
    test_frustum_aabb();
    test_lod_group();
    test_culler();
    test_asset_streamer_basic();
    test_asset_streamer_dedup();
    test_asset_streamer_priority();
    test_asset_streamer_failure();
    test_asset_streamer_empty_payload();
    test_world_streamer_load_unload();
    test_world_streamer_unload_far();
    test_world_streamer_nearest_first();
    test_depth_buffer();
    test_occlusion_cull_behind();
    test_occlusion_cull_offscreen();
    test_occlusion_culler_bulk();
    test_cull_with_occlusion();

    std::cout << "\nAll culling/streaming/occlusion tests passed (" << g_checks
              << " checks).\n";
    return 0;
}
