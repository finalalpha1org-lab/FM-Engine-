// ============================================================================
// Step 28n — Decal System test
// Tests: Decal, DecalProjector (clipping), DecalRenderer, DecalManager,
//        DecalRenderStats, utility functions.
// ============================================================================
#include <rendering/Decal.h>

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

static bool near(float a, float b, float eps = 0.01f) {
    return std::abs(a - b) < eps;
}

static bool nearVec(const fm::Vec3& a, const fm::Vec3& b, float tol = 0.01f) {
    return near(a.x, b.x, tol) && near(a.y, b.y, tol) && near(a.z, b.z, tol);
}

// ============================================================================
// Test: Decal basics
// ============================================================================
static void test_decal() {
    std::printf("\n-- Decal --\n");

    fm::Decal decal;
    CHECK(decal.position == fm::Vec3(0, 0, 0));
    CHECK(decal.rotation.w == 1.0f);
    CHECK(decal.size == fm::Vec3(1, 1, 1));
    CHECK(decal.type == fm::DecalType::Box);
    CHECK(decal.color == fm::Vec4(1, 1, 1, 1));
    CHECK(decal.faceSurface == true);
    CHECK(decal.enabled == true);
    CHECK(decal.textureId == 0);
    CHECK(near(decal.fadeProgress, 1.0f));
    CHECK(decal.fadingOut == false);
    CHECK(decal.boundsValid == false);
    CHECK(decal.empty() == false);

    // Set properties.
    decal.position = fm::Vec3(1, 2, 3);
    decal.size = fm::Vec3(2, 3, 4);
    decal.color = fm::Vec4(0.5f, 0.5f, 0.5f, 0.8f);
    decal.textureId = 42;
    decal.enabled = false;
    CHECK(decal.empty() == true);
    CHECK(decal.textureId == 42);
    CHECK(near(decal.color.w, 0.8f));

    // computeBounds with identity rotation.
    decal.enabled = true;
    decal.position = fm::Vec3(0, 0, 0);
    decal.size = fm::Vec3(1, 1, 1);
    decal.computeBounds();
    CHECK(decal.boundsValid == true);
    CHECK(nearVec(decal.bounds.min, fm::Vec3(-1, -1, -1)));
    CHECK(nearVec(decal.bounds.max, fm::Vec3(1, 1, 1)));

    // computeBounds with offset position.
    decal.position = fm::Vec3(5, 0, 0);
    decal.computeBounds();
    CHECK(nearVec(decal.bounds.min, fm::Vec3(4, -1, -1)));
    CHECK(nearVec(decal.bounds.max, fm::Vec3(6, 1, 1)));

    // computeBounds with non-uniform size.
    decal.position = fm::Vec3(0, 0, 0);
    decal.size = fm::Vec3(2, 3, 4);
    decal.computeBounds();
    CHECK(nearVec(decal.bounds.min, fm::Vec3(-2, -3, -4)));
    CHECK(nearVec(decal.bounds.max, fm::Vec3(2, 3, 4)));
}

// ============================================================================
// Test: DecalProjector — point containment
// ============================================================================
static void test_projector_contains() {
    std::printf("\n-- Projector: Contains --\n");

    fm::Decal decal;
    decal.position = fm::Vec3(0, 0, 0);
    decal.size = fm::Vec3(1, 1, 1);

    fm::DecalProjector proj;
    proj.setDecal(decal);

    // Point at center.
    CHECK(proj.containsPoint(fm::Vec3(0, 0, 0)));
    // Point on boundary.
    CHECK(proj.containsPoint(fm::Vec3(1, 0, 0)));
    CHECK(proj.containsPoint(fm::Vec3(-1, 0, 0)));
    // Point outside.
    CHECK(!proj.containsPoint(fm::Vec3(2, 0, 0)));
    CHECK(!proj.containsPoint(fm::Vec3(0, 2, 0)));
    CHECK(!proj.containsPoint(fm::Vec3(0, 0, 2)));

    // Decal with offset position.
    decal.position = fm::Vec3(5, 5, 5);
    decal.computeBounds();
    proj.setDecal(decal);
    CHECK(proj.containsPoint(fm::Vec3(5, 5, 5)));
    CHECK(proj.containsPoint(fm::Vec3(6, 5, 5)));
    CHECK(!proj.containsPoint(fm::Vec3(7, 5, 5)));
    CHECK(!proj.containsPoint(fm::Vec3(3, 3, 3)));

    // Decal with rotation (90° around Y).
    decal.position = fm::Vec3(0, 0, 0);
    decal.size = fm::Vec3(1, 1, 1);
    decal.rotation = fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), 1.5707963f);
    proj.setDecal(decal);
    // After 90° Y rotation, local X axis points to world -Z, local Z to world X.
    CHECK(proj.containsPoint(fm::Vec3(0, 0, 0)));
    CHECK(proj.containsPoint(fm::Vec3(0, 0, 1)));  // was local X=1 → world -Z? Actually:
    // Rotation 90° around Y: local (1,0,0) → world (0,0,-1)
    // So local x=1 maps to world z=-1. Point (0,0,-1) is inside.
    CHECK(proj.containsPoint(fm::Vec3(0, 0, -1)));
    CHECK(!proj.containsPoint(fm::Vec3(0, 0, 2)));
}

// ============================================================================
// Test: DecalProjector — AABB intersection
// ============================================================================
static void test_projector_aabb() {
    std::printf("\n-- Projector: AABB --\n");

    fm::Decal decal;
    decal.position = fm::Vec3(0, 0, 0);
    decal.size = fm::Vec3(1, 1, 1);

    fm::DecalProjector proj;
    proj.setDecal(decal);

    // AABB fully inside decal.
    fm::AABB inside(fm::Vec3(-0.5f, -0.5f, -0.5f), fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK(proj.intersectsAABB(inside));

    // AABB fully outside.
    fm::AABB outside(fm::Vec3(5, 5, 5), fm::Vec3(6, 6, 6));
    CHECK(!proj.intersectsAABB(outside));

    // AABB partially overlapping.
    fm::AABB overlap(fm::Vec3(0.5f, -0.5f, -0.5f), fm::Vec3(2.0f, 0.5f, 0.5f));
    CHECK(proj.intersectsAABB(overlap));

    // AABB touching boundary.
    fm::AABB touch(fm::Vec3(1, 0, 0), fm::Vec3(2, 1, 1));
    CHECK(proj.intersectsAABB(touch));
}

// ============================================================================
// Test: DecalProjector — triangle clipping
// ============================================================================
static void test_projector_clip() {
    std::printf("\n-- Projector: Clip --\n");

    fm::Decal decal;
    decal.position = fm::Vec3(0, 0, 0);
    decal.size = fm::Vec3(1, 1, 1);

    fm::DecalProjector proj;
    proj.setDecal(decal);

    // Triangle fully inside the box.
    auto tri1 = proj.clipTriangle(
        fm::Vec3(0, 0, 0), fm::Vec3(0.5f, 0, 0), fm::Vec3(0, 0.5f, 0));
    CHECK(tri1.size() == 1);
    if (!tri1.empty()) {
        CHECK(nearVec(tri1[0].v0, fm::Vec3(0, 0, 0)));
        CHECK(near(tri1[0].uv0.x, 0.5f));
        CHECK(near(tri1[0].uv0.y, 0.5f));
    }

    // Triangle fully outside the box.
    auto tri2 = proj.clipTriangle(
        fm::Vec3(5, 5, 5), fm::Vec3(5, 5, 6), fm::Vec3(5, 6, 5));
    CHECK(tri2.empty());

    // Triangle partially clipped (one vertex inside, two outside).
    auto tri3 = proj.clipTriangle(
        fm::Vec3(0, 0, 0), fm::Vec3(2, 0, 0), fm::Vec3(0, 2, 0));
    CHECK(!tri3.empty());
    CHECK(tri3.size() >= 1);

    // Triangle crossing through the box.
    auto tri4 = proj.clipTriangle(
        fm::Vec3(-2, 0, 0), fm::Vec3(2, 0, 0), fm::Vec3(0, 0.5f, 0));
    CHECK(!tri4.empty());
    // The clipped triangles should have vertices near the box boundary.

    // Triangle with all three vertices on the boundary.
    auto tri5 = proj.clipTriangle(
        fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(-1, 0, 0));
    CHECK(!tri5.empty());

    // UV coordinates should be in [0, 1] range for clipped triangles.
    for (const auto& tri : tri3) {
        CHECK(tri.uv0.x >= -0.01f && tri.uv0.x <= 1.01f);
        CHECK(tri.uv0.y >= -0.01f && tri.uv0.y <= 1.01f);
        CHECK(tri.uv1.x >= -0.01f && tri.uv1.x <= 1.01f);
        CHECK(tri.uv2.x >= -0.01f && tri.uv2.x <= 1.01f);
    }
}

// ============================================================================
// Test: DecalRenderer — add/remove/clear
// ============================================================================
static void test_renderer_add_remove() {
    std::printf("\n-- Renderer: Add/Remove --\n");

    fm::DecalRenderer renderer(4);
    CHECK(renderer.maxDecals() == 4);
    CHECK(renderer.count() == 0);

    // Add decals.
    fm::Decal d1;
    d1.position = fm::Vec3(0, 0, 0);
    auto id1 = renderer.addDecal(d1);
    CHECK(id1 != 0);
    CHECK(renderer.count() == 1);

    fm::Decal d2;
    d2.position = fm::Vec3(1, 0, 0);
    auto id2 = renderer.addDecal(d2);
    CHECK(id2 != 0);
    CHECK(id2 != id1);
    CHECK(renderer.count() == 2);

    // Get by ID.
    auto* got = renderer.getDecal(id1);
    CHECK(got != nullptr);
    CHECK(got != nullptr && got->position == fm::Vec3(0, 0, 0));

    // Remove by ID.
    CHECK(renderer.removeDecal(id1));
    CHECK(renderer.count() == 1);
    CHECK(renderer.getDecal(id1) == nullptr);

    // Remove non-existent.
    CHECK(!renderer.removeDecal(9999));

    // Add up to max.
    fm::Decal d3, d4, d5;
    renderer.addDecal(d3);
    renderer.addDecal(d4);
    CHECK(renderer.count() == 3);
    renderer.addDecal(d5);
    CHECK(renderer.count() == 4);
    // Pool full.
    auto id6 = renderer.addDecal(d5);
    CHECK(id6 == 0);
    CHECK(renderer.count() == 4);

    // Clear.
    renderer.clear();
    CHECK(renderer.count() == 0);
}

// ============================================================================
// Test: DecalRenderer — sort and cull
// ============================================================================
static void test_renderer_sort_cull() {
    std::printf("\n-- Renderer: Sort/Cull --\n");

    fm::DecalRenderer renderer(10);

    fm::Decal d1, d2, d3;
    d1.position = fm::Vec3(10, 10, 0);  // farthest, off-axis
    d2.position = fm::Vec3(5, 5, 0);    // middle, off-axis
    d3.position = fm::Vec3(1, 0, 0);    // nearest, on-axis (visible)

    auto id1 = renderer.addDecal(d1);
    auto id2 = renderer.addDecal(d2);
    auto id3 = renderer.addDecal(d3);

    // Sort back-to-front (farthest first).
    renderer.sortByDistance(fm::Vec3(0, 0, 0));
    const auto& decals = renderer.decals();
    CHECK(decals.size() == 3);
    CHECK(decals[0].id == id1);  // farthest first
    CHECK(decals[1].id == id2);
    CHECK(decals[2].id == id3);  // nearest last

    // Cull with a frustum that only sees decals near the origin.
    fm::Frustum frustum;
    // Build a frustum from a perspective matrix looking along +X.
    fm::Mat4 vp = fm::Mat4::perspective(60.0f * 3.14159f / 180.0f,
                                        1.0f, 0.1f, 100.0f) *
                  fm::Mat4::lookAt(fm::Vec3(0, 0, 0), fm::Vec3(1, 0, 0),
                                   fm::Vec3(0, 1, 0));
    frustum.extractFromViewProjection(vp);

    // Decal at x=1 should be in frustum, x=5 and x=10 should be culled.
    auto culled = renderer.cullFrustum(frustum);
    CHECK(culled == 2);
    CHECK(renderer.count() == 1);
    CHECK(renderer.decals()[0].id == id3);
}

// ============================================================================
// Test: DecalRenderer — fade
// ============================================================================
static void test_renderer_fade() {
    std::printf("\n-- Renderer: Fade --\n");

    fm::DecalRenderer renderer(10);

    fm::Decal d;
    d.position = fm::Vec3(0, 0, 0);
    auto id = renderer.addDecal(d);

    CHECK(near(renderer.getDecal(id)->fadeProgress, 1.0f));

    // Start fading out.
    renderer.fadeOut(id);
    CHECK(renderer.getDecal(id)->fadingOut == true);

    // Update fade.
    renderer.updateFade(0.3f);
    CHECK(near(renderer.getDecal(id)->fadeProgress, 0.7f));

    renderer.updateFade(0.4f);
    CHECK(near(renderer.getDecal(id)->fadeProgress, 0.3f));

    // Fade to zero.
    renderer.updateFade(0.5f);
    CHECK(near(renderer.getDecal(id)->fadeProgress, 0.0f));

    // Fading below zero stays at zero.
    renderer.updateFade(1.0f);
    CHECK(near(renderer.getDecal(id)->fadeProgress, 0.0f));

    // Fade out on non-existent ID does nothing.
    renderer.fadeOut(9999);
}

// ============================================================================
// Test: DecalRenderer — projectScene
// ============================================================================
static void test_renderer_project() {
    std::printf("\n-- Renderer: ProjectScene --\n");

    fm::DecalRenderer renderer(10);

    // Create a decal at origin, size 2.
    fm::Decal d;
    d.position = fm::Vec3(0, 0, 0);
    d.size = fm::Vec3(2, 2, 2);
    auto id = renderer.addDecal(d);

    // Scene triangles: one inside, one outside, one crossing.
    std::vector<std::array<fm::Vec3, 3>> triangles = {
        // Inside the decal box.
        {fm::Vec3(0, 0, 0), fm::Vec3(0.5f, 0, 0), fm::Vec3(0, 0.5f, 0)},
        // Outside the decal box.
        {fm::Vec3(10, 10, 10), fm::Vec3(10, 10, 11), fm::Vec3(10, 11, 10)},
        // Crossing through the box.
        {fm::Vec3(-5, 0, 0), fm::Vec3(5, 0, 0), fm::Vec3(0, 0.5f, 0)},
    };

    auto result = renderer.projectScene(triangles, fm::Vec3(0, 0, 0));
    CHECK(result.size() == 1);
    CHECK(result[0].decalId == id);
    // Should have clipped triangles from the inside and crossing triangles.
    CHECK(result[0].triangles.size() >= 1);

    // Add a second decal far away — should not produce geometry for
    // these triangles.
    fm::Decal d2;
    d2.position = fm::Vec3(100, 100, 100);
    d2.size = fm::Vec3(1, 1, 1);
    auto id2 = renderer.addDecal(d2);

    auto result2 = renderer.projectScene(triangles, fm::Vec3(0, 0, 0));
    // Only the first decal should produce geometry.
    CHECK(result2.size() == 1);
    CHECK(result2[0].decalId == id);

    // With a decal at the far position and triangles there.
    std::vector<std::array<fm::Vec3, 3>> farTris = {
        {fm::Vec3(100, 100, 100), fm::Vec3(100.5f, 100, 100),
         fm::Vec3(100, 100.5f, 100)},
    };
    auto result3 = renderer.projectScene(farTris, fm::Vec3(0, 0, 0));
    CHECK(result3.size() == 1);
    CHECK(result3[0].decalId == id2);
}

// ============================================================================
// Test: DecalRenderer — stats
// ============================================================================
static void test_renderer_stats() {
    std::printf("\n-- Renderer: Stats --\n");

    fm::DecalRenderer renderer(5);

    auto stats = renderer.computeStats();
    CHECK(stats.totalDecals == 0);
    CHECK(stats.visibleDecals == 0);
    CHECK(stats.culledDecals == 0);
    CHECK(stats.maxDecals == 5);

    // Add enabled and disabled decals.
    fm::Decal d1, d2;
    d1.enabled = true;
    d2.enabled = false;
    renderer.addDecal(d1);
    renderer.addDecal(d2);

    stats = renderer.computeStats();
    CHECK(stats.totalDecals == 2);
    CHECK(stats.visibleDecals == 1);
    CHECK(stats.culledDecals == 1);

    // Add a fading-out decal.
    fm::Decal d3;
    d3.fadingOut = true;
    d3.fadeProgress = 0.0f;
    renderer.addDecal(d3);

    stats = renderer.computeStats();
    CHECK(stats.totalDecals == 3);
    CHECK(stats.visibleDecals == 1);
    CHECK(stats.culledDecals == 2);
}

// ============================================================================
// Test: DecalManager
// ============================================================================
static void test_manager() {
    std::printf("\n-- Manager --\n");

    fm::DecalManager manager(10);

    // Add decals.
    fm::Decal d1, d2;
    d1.position = fm::Vec3(0, 0, 0);
    d2.position = fm::Vec3(3, 0, 0);
    auto id1 = manager.addDecal(d1);
    auto id2 = manager.addDecal(d2);
    CHECK(id1 != 0);
    CHECK(id2 != 0);
    CHECK(manager.count() == 2);

    // Remove.
    CHECK(manager.removeDecal(id1));
    CHECK(manager.count() == 1);

    // Get.
    CHECK(manager.getDecal(id2) != nullptr);
    CHECK(manager.getDecal(id1) == nullptr);

    // Clear.
    manager.clear();
    CHECK(manager.count() == 0);

    // Stats.
    fm::Decal d3;
    manager.addDecal(d3);
    auto stats = manager.stats();
    CHECK(stats.totalDecals == 1);
    CHECK(stats.visibleDecals == 1);
}

// ============================================================================
// Test: DecalManager — update with frustum
// ============================================================================
static void test_manager_update() {
    std::printf("\n-- Manager: Update --\n");

    fm::DecalManager manager(10);

    fm::Decal d1, d2;
    d1.position = fm::Vec3(0, 0, 0);     // near camera
    d2.position = fm::Vec3(50, 0, 0);    // far from camera
    auto id1 = manager.addDecal(d1);
    auto id2 = manager.addDecal(d2);

    // Build a frustum looking along +X.
    fm::Mat4 vp = fm::Mat4::perspective(60.0f * 3.14159f / 180.0f,
                                        1.0f, 0.1f, 20.0f) *
                  fm::Mat4::lookAt(fm::Vec3(0, 0, 0), fm::Vec3(1, 0, 0),
                                   fm::Vec3(0, 1, 0));
    fm::Frustum frustum;
    frustum.extractFromViewProjection(vp);

    // Update: d2 should be culled.
    auto culled = manager.update(fm::Vec3(0, 0, 0), frustum, 0.016f);
    CHECK(culled == 1);
    CHECK(manager.count() == 1);
    CHECK(manager.getDecal(id1) != nullptr);
    CHECK(manager.getDecal(id2) == nullptr);
}

// ============================================================================
// Test: DecalManager — render
// ============================================================================
static void test_manager_render() {
    std::printf("\n-- Manager: Render --\n");

    fm::DecalManager manager(10);

    fm::Decal d;
    d.position = fm::Vec3(0, 0, 0);
    d.size = fm::Vec3(2, 2, 2);
    auto id = manager.addDecal(d);

    std::vector<std::array<fm::Vec3, 3>> tris = {
        {fm::Vec3(0, 0, 0), fm::Vec3(0.5f, 0, 0), fm::Vec3(0, 0.5f, 0)},
        {fm::Vec3(10, 10, 10), fm::Vec3(10, 10, 11), fm::Vec3(10, 11, 10)},
    };

    auto result = manager.render(tris, fm::Vec3(0, 0, 0));
    CHECK(result.size() == 1);
    CHECK(result[0].decalId == id);
    CHECK(!result[0].triangles.empty());
}

// ============================================================================
// Test: Utility functions
// ============================================================================
static void test_utilities() {
    std::printf("\n-- Utilities --\n");

    fm::DecalRenderer renderer(10);

    // totalDecalTriangles with empty geometry.
    std::vector<fm::DecalRenderer::DecalGeometry> empty;
    CHECK(fm::totalDecalTriangles(empty) == 0);

    // Add geometry manually.
    fm::DecalRenderer::DecalGeometry g1;
    g1.decalId = 1;
    g1.triangles.push_back(fm::ClippedTriangle{});
    g1.triangles.push_back(fm::ClippedTriangle{});

    fm::DecalRenderer::DecalGeometry g2;
    g2.decalId = 2;
    g2.triangles.push_back(fm::ClippedTriangle{});

    std::vector<fm::DecalRenderer::DecalGeometry> geo = {g1, g2};
    CHECK(fm::totalDecalTriangles(geo) == 3);

    // nearestDecalToPoint.
    fm::DecalManager mgr(10);
    fm::Decal d1, d2;
    d1.position = fm::Vec3(0, 0, 0);
    d2.position = fm::Vec3(10, 0, 0);
    auto id1 = mgr.addDecal(d1);
    auto id2 = mgr.addDecal(d2);

    CHECK(fm::nearestDecalToPoint(mgr, fm::Vec3(1, 0, 0)) == id1);
    CHECK(fm::nearestDecalToPoint(mgr, fm::Vec3(9, 0, 0)) == id2);

    // No decals → 0.
    fm::DecalManager emptyMgr(10);
    CHECK(fm::nearestDecalToPoint(emptyMgr, fm::Vec3(0, 0, 0)) == 0);
}

// ============================================================================
// Test: Integration — full decal pipeline
// ============================================================================
static void test_integration() {
    std::printf("\n-- Integration --\n");

    fm::DecalManager manager(50);

    // Create a grid of decals on a wall (z = 0 plane).
    std::vector<std::uint32_t> ids;
    for (int y = 0; y < 5; ++y) {
        for (int x = 0; x < 5; ++x) {
            fm::Decal d;
            d.position = fm::Vec3(
                static_cast<float>(x) * 1.0f,
                static_cast<float>(y) * 1.0f,
                0.0f);
            d.size = fm::Vec3(0.4f, 0.4f, 0.1f);
            d.color = fm::Vec4(1, 0, 0, 0.8f);
            auto id = manager.addDecal(d);
            if (id != 0)
                ids.push_back(id);
        }
    }
    CHECK(manager.count() == 25);

    // Build a frustum looking at the wall from z = 10.
    fm::Mat4 vp = fm::Mat4::perspective(70.0f * 3.14159f / 180.0f,
                                        1.0f, 0.1f, 50.0f) *
                  fm::Mat4::lookAt(fm::Vec3(2, 2, 10), fm::Vec3(2, 2, 0),
                                   fm::Vec3(0, 1, 0));
    fm::Frustum frustum;
    frustum.extractFromViewProjection(vp);

    // Update: some decals may be culled, some visible.
    auto culled = manager.update(fm::Vec3(2, 2, 10), frustum, 0.016f);
    CHECK(culled <= 25);
    CHECK(manager.count() + culled == 25);

    // Render against wall geometry.
    std::vector<std::array<fm::Vec3, 3>> wallTris;
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            wallTris.push_back({
                fm::Vec3(x * 1.0f, y * 1.0f, 0.0f),
                fm::Vec3((x + 1) * 1.0f, y * 1.0f, 0.0f),
                fm::Vec3((x + 1) * 1.0f, (y + 1) * 1.0f, 0.0f),
            });
            wallTris.push_back({
                fm::Vec3(x * 1.0f, y * 1.0f, 0.0f),
                fm::Vec3((x + 1) * 1.0f, (y + 1) * 1.0f, 0.0f),
                fm::Vec3(x * 1.0f, (y + 1) * 1.0f, 0.0f),
            });
        }
    }

    auto result = manager.render(wallTris, fm::Vec3(2, 2, 10));
    CHECK(result.size() > 0);
    CHECK(result.size() <= manager.count());

    // Verify each decal's clipped triangles have valid UVs.
    for (const auto& geo : result) {
        CHECK(geo.triangles.size() > 0);
        for (const auto& tri : geo.triangles) {
            CHECK(tri.uv0.x >= -0.01f && tri.uv0.x <= 1.01f);
            CHECK(tri.uv0.y >= -0.01f && tri.uv0.y <= 1.01f);
        }
    }

    // Total triangle count.
    auto totalTris = fm::totalDecalTriangles(result);
    CHECK(totalTris > 0);

    // Fade out all decals and verify they disappear.
    for (auto id : ids)
        manager.renderer().fadeOut(id);

    // Fast-forward fade.
    for (int i = 0; i < 100; ++i)
        manager.renderer().updateFade(0.1f);

    auto result2 = manager.render(wallTris, fm::Vec3(2, 2, 10));
    CHECK(result2.empty());

    auto stats = manager.stats();
    CHECK(stats.visibleDecals == 0);
}

int main() {
    std::printf("=== Step 28n: Decal System ===\n");

    test_decal();
    test_projector_contains();
    test_projector_aabb();
    test_projector_clip();
    test_renderer_add_remove();
    test_renderer_sort_cull();
    test_renderer_fade();
    test_renderer_project();
    test_renderer_stats();
    test_manager();
    test_manager_update();
    test_manager_render();
    test_utilities();
    test_integration();

    std::printf("\n--- Results: %d passed, %d failed ---\n",
        g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
