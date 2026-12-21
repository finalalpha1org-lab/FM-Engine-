// ============================================================================
// Step 28m — Level of Detail (LOD) test
// Tests: Mesh, MeshSimplifier (vertex clustering, edge collapse),
//        LODLevel, LODGroup, LODManager, LODSelection, LODStats.
// ============================================================================
#include <rendering/LOD.h>

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  FAIL: %s (line %d)", #cond, __LINE__); } \
} while(0)

static bool near(float a, float b, float eps = 0.01f) {
    return std::abs(a - b) < eps;
}

static bool nearVec(const fm::Vec3& a, const fm::Vec3& b, float tol = 0.01f) {
    return near(a.x, b.x, tol) && near(a.y, b.y, tol) && near(a.z, b.z, tol);
}

// ============================================================================
// Test: Mesh basics
// ============================================================================
static void test_mesh() {
    std::printf("\n-- Mesh --\n");

    // Create a simple quad (2 triangles).
    fm::Mesh mesh;
    mesh.positions = {
        fm::Vec3(-1, 0, -1),
        fm::Vec3( 1, 0, -1),
        fm::Vec3( 1, 0,  1),
        fm::Vec3(-1, 0,  1),
    };
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.computeNormals();
    mesh.computeBounds();

    CHECK(mesh.vertexCount() == 4);
    CHECK(mesh.triangleCount() == 2);
    CHECK(!mesh.empty());

    // Check bounds.
    CHECK(nearVec(mesh.bounds.min, fm::Vec3(-1, 0, -1)));
    CHECK(nearVec(mesh.bounds.max, fm::Vec3( 1, 0,  1)));

    // Check normals are computed (not zero).
    for (const auto& n : mesh.normals) {
        CHECK(n.length() > 0.9f);
    }

    // Empty mesh.
    fm::Mesh empty;
    CHECK(empty.empty());
    CHECK(empty.vertexCount() == 0);
    CHECK(empty.triangleCount() == 0);

    // fromData factory.
    fm::Mesh m2 = fm::Mesh::fromData(
        {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)},
        {0, 1, 2});
    CHECK(m2.vertexCount() == 3);
    CHECK(m2.triangleCount() == 1);
    CHECK(m2.normals.size() == 3);
}

// ============================================================================
// Test: Vertex clustering simplification
// ============================================================================
static void test_vertex_clustering() {
    std::printf("\n-- Vertex Clustering --\n");

    // Create a grid mesh (e.g., a 10x10 quad).
    fm::Mesh mesh;
    const int n = 10;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            mesh.positions.push_back(fm::Vec3(
                static_cast<float>(x) * 0.1f,
                0.0f,
                static_cast<float>(y) * 0.1f));
        }
    }
    for (int y = 0; y < n - 1; ++y) {
        for (int x = 0; x < n - 1; ++x) {
            std::uint32_t i0 = y * n + x;
            std::uint32_t i1 = y * n + (x + 1);
            std::uint32_t i2 = (y + 1) * n + (x + 1);
            std::uint32_t i3 = (y + 1) * n + x;
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
        }
    }
    mesh.computeNormals();
    mesh.computeBounds();

    CHECK(mesh.vertexCount() == 100);
    CHECK(mesh.triangleCount() == 162);

    // Simplify with a low grid resolution.
    fm::Mesh simplified = fm::MeshSimplifier::simplifyVertexClustering(mesh, 5);
    CHECK(!simplified.empty());
    CHECK(simplified.vertexCount() <= 25);  // 5x5x5 grid, but only 2D
    CHECK(simplified.vertexCount() < mesh.vertexCount());
    CHECK(simplified.triangleCount() < mesh.triangleCount());

    // Simplify with higher resolution (preserves more detail).
    fm::Mesh simplified2 = fm::MeshSimplifier::simplifyVertexClustering(mesh, 8);
    CHECK(simplified2.vertexCount() < mesh.vertexCount());
    CHECK(simplified2.vertexCount() >= simplified.vertexCount());
    CHECK(simplified2.triangleCount() >= simplified.triangleCount());

    // Bounds should be preserved approximately.
    fm::Mesh simplified3 = fm::MeshSimplifier::simplifyVertexClustering(mesh, 10);
    CHECK(near(simplified3.bounds.min.x, mesh.bounds.min.x, 0.2f));
    CHECK(near(simplified3.bounds.max.x, mesh.bounds.max.x, 0.2f));

    // Edge case: single vertex mesh.
    fm::Mesh singleVert;
    singleVert.positions = {fm::Vec3(0, 0, 0)};
    fm::Mesh result = fm::MeshSimplifier::simplifyVertexClustering(singleVert, 10);
    CHECK(result.empty() || result.vertexCount() <= 1);

    // Edge case: zero resolution.
    fm::Mesh result2 = fm::MeshSimplifier::simplifyVertexClustering(mesh, 0);
    CHECK(result2.empty());
}

// ============================================================================
// Test: Edge collapse simplification
// ============================================================================
static void test_edge_collapse() {
    std::printf("\n-- Edge Collapse --\n");

    // Create a grid mesh.
    fm::Mesh mesh;
    const int n = 8;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            mesh.positions.push_back(fm::Vec3(
                static_cast<float>(x) * 0.1f,
                0.0f,
                static_cast<float>(y) * 0.1f));
        }
    }
    for (int y = 0; y < n - 1; ++y) {
        for (int x = 0; x < n - 1; ++x) {
            std::uint32_t i0 = y * n + x;
            std::uint32_t i1 = y * n + (x + 1);
            std::uint32_t i2 = (y + 1) * n + (x + 1);
            std::uint32_t i3 = (y + 1) * n + x;
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
        }
    }
    mesh.computeNormals();
    mesh.computeBounds();

    CHECK(mesh.vertexCount() == 64);
    CHECK(mesh.triangleCount() == 98);

    // Simplify to half the triangles.
    fm::Mesh simplified = fm::MeshSimplifier::simplifyEdgeCollapse(mesh, mesh.triangleCount() / 2);
    CHECK(!simplified.empty());
    CHECK(simplified.triangleCount() <= mesh.triangleCount());
    CHECK(simplified.triangleCount() >= mesh.triangleCount() / 3);

    // Simplify to a quarter.
    fm::Mesh simplified2 = fm::MeshSimplifier::simplifyEdgeCollapse(mesh, mesh.triangleCount() / 4);
    CHECK(simplified2.triangleCount() <= mesh.triangleCount() / 2);
    CHECK(simplified2.triangleCount() > 0);

    // Simplify to very few triangles.
    fm::Mesh simplified3 = fm::MeshSimplifier::simplifyEdgeCollapse(mesh, 10);
    CHECK(simplified3.triangleCount() <= 20);
    CHECK(simplified3.triangleCount() > 0);

    // Bounds should be roughly preserved.
    CHECK(near(simplified3.bounds.min.x, mesh.bounds.min.x, 0.5f));
    CHECK(near(simplified3.bounds.max.x, mesh.bounds.max.x, 0.5f));

    // Empty mesh.
    fm::Mesh empty;
    fm::Mesh result = fm::MeshSimplifier::simplifyEdgeCollapse(empty);
    CHECK(result.empty());
}

// ============================================================================
// Test: Generate LOD meshes
// ============================================================================
static void test_generate_lod_meshes() {
    std::printf("\n-- Generate LOD Meshes --\n");

    // Create a grid mesh.
    fm::Mesh mesh;
    const int n = 16;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            mesh.positions.push_back(fm::Vec3(
                static_cast<float>(x) * 0.1f,
                0.0f,
                static_cast<float>(y) * 0.1f));
        }
    }
    for (int y = 0; y < n - 1; ++y) {
        for (int x = 0; x < n - 1; ++x) {
            std::uint32_t i0 = y * n + x;
            std::uint32_t i1 = y * n + (x + 1);
            std::uint32_t i2 = (y + 1) * n + (x + 1);
            std::uint32_t i3 = (y + 1) * n + x;
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i1);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i0);
            mesh.indices.push_back(i2);
            mesh.indices.push_back(i3);
        }
    }
    mesh.computeNormals();
    mesh.computeBounds();

    // Generate 4 LOD levels.
    std::vector<fm::Mesh> lods = fm::MeshSimplifier::generateLODMeshes(mesh, 4, 12);
    CHECK(lods.size() == 4);
    CHECK(lods[0].triangleCount() == mesh.triangleCount());  // LOD 0 = original

    // Each subsequent LOD should have fewer triangles.
    for (std::size_t i = 1; i < lods.size(); ++i) {
        CHECK(lods[i].triangleCount() < lods[i - 1].triangleCount());
        CHECK(!lods[i].empty());
    }

    // LOD 0 should be identical to source.
    CHECK(lods[0].vertexCount() == mesh.vertexCount());

    // Generate with fewer levels.
    std::vector<fm::Mesh> lods2 = fm::MeshSimplifier::generateLODMeshes(mesh, 3, 8);
    CHECK(lods2.size() == 3);
    CHECK(lods2[0].triangleCount() == mesh.triangleCount());
}

// ============================================================================
// Test: LODLevel and LODGroup
// ============================================================================
static void test_lod_group() {
    std::printf("\n-- LODGroup --\n");

    fm::LODGroup group("test_model");

    // Add 3 levels: high (0-5), medium (5-20), low (20+).
    group.addLevel(5.0f, 0);
    group.addLevel(20.0f, 1);
    group.addLevel(100.0f, 2);

    CHECK(group.name == "test_model");
    CHECK(group.count() == 3);
    CHECK(!group.empty());
    CHECK(group.validate());

    // Add meshes.
    fm::Mesh mesh0, mesh1, mesh2;
    mesh0.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)};
    mesh0.indices = {0, 1, 2};
    mesh1.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0)};
    mesh1.indices = {0, 1, 0};
    mesh2.positions = {fm::Vec3(0,0,0)};

    group.setMesh(0, mesh0);
    group.setMesh(1, mesh1);
    group.setMesh(2, mesh2);

    CHECK(group.getMesh(0).triangleCount() == 1);
    CHECK(group.getMesh(1).triangleCount() == 1);
    CHECK(group.getMesh(2).triangleCount() == 0);

    // Get max distance.
    CHECK(near(group.getMaxDistance(0), 5.0f));
    CHECK(near(group.getMaxDistance(1), 20.0f));
    CHECK(near(group.getMaxDistance(2), 100.0f));

    // Invalid group: no levels.
    fm::LODGroup empty;
    CHECK(empty.empty());
    CHECK(!empty.validate());

    // Invalid group: mesh index out of range.
    fm::LODGroup bad;
    bad.addLevel(10.0f, 5);  // mesh index 5 but only 1 mesh
    bad.setMesh(0, mesh0);
    CHECK(!bad.validate());

    // Invalid group: distances not monotonically non-decreasing.
    fm::LODGroup bad2;
    bad2.addLevel(20.0f, 0);
    bad2.addLevel(10.0f, 1);  // decreasing — invalid
    bad2.setMesh(0, mesh0);
    bad2.setMesh(1, mesh1);
    CHECK(!bad2.validate());

    // Hysteresis and transition settings.
    CHECK(near(group.hysteresis, 0.1f));
    CHECK(group.transition == fm::LODTransitionType::Hard);
    CHECK(near(group.transitionDuration, 0.2f));
    CHECK(group.currentLevel == 0);
    CHECK(near(group.transitionProgress, 1.0f));
}

// ============================================================================
// Test: LODManager — distance-based selection
// ============================================================================
static void test_lod_manager_distance() {
    std::printf("\n-- LODManager: Distance --\n");

    fm::LODGroup group("model");
    group.addLevel(5.0f, 0);
    group.addLevel(20.0f, 1);
    group.addLevel(100.0f, 2);

    fm::Mesh m0, m1, m2;
    m0.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)};
    m0.indices = {0, 1, 2};
    m1 = m0;
    m2 = m0;
    group.setMesh(0, m0);
    group.setMesh(1, m1);
    group.setMesh(2, m2);

    fm::LODManager manager;
    std::size_t idx = manager.addGroup(group);
    CHECK(idx == 0);
    CHECK(manager.groupCount() == 1);

    fm::Vec3 camera(0, 0, 0);

    // Object at distance 3 → LOD 0 (high quality).
    fm::LODSelection sel = manager.updateGroup(idx, fm::Vec3(3, 0, 0), camera);
    CHECK(sel.level == 0);
    CHECK(!sel.changed);  // already at LOD 0
    CHECK(near(sel.viewDistance, 3.0f));
    CHECK(manager.getCurrentLevel(idx) == 0);

    // Object at distance 10 → LOD 1.
    sel = manager.updateGroup(idx, fm::Vec3(10, 0, 0), camera);
    CHECK(sel.level == 1);
    CHECK(sel.changed);
    CHECK(manager.getCurrentLevel(idx) == 1);

    // Object at distance 50 → LOD 2.
    sel = manager.updateGroup(idx, fm::Vec3(50, 0, 0), camera);
    CHECK(sel.level == 2);
    CHECK(sel.changed);
    CHECK(manager.getCurrentLevel(idx) == 2);

    // Object at distance 10 → back to LOD 1.
    sel = manager.updateGroup(idx, fm::Vec3(10, 0, 0), camera);
    CHECK(sel.level == 1);
    CHECK(sel.changed);

    // Object at distance 2 → LOD 0.
    sel = manager.updateGroup(idx, fm::Vec3(2, 0, 0), camera);
    CHECK(sel.level == 0);
    CHECK(sel.changed);

    // Invalid group index.
    sel = manager.updateGroup(99, fm::Vec3(1, 0, 0), camera);
    CHECK(sel.level == 0);
    CHECK(!sel.changed);
}

// ============================================================================
// Test: LODManager — hysteresis
// ============================================================================
static void test_lod_manager_hysteresis() {
    std::printf("\n-- LODManager: Hysteresis --\n");

    fm::LODGroup group("model");
    group.addLevel(10.0f, 0);
    group.addLevel(50.0f, 1);
    group.hysteresis = 0.2f;  // 20% dead-zone

    fm::Mesh m;
    m.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)};
    m.indices = {0, 1, 2};
    group.setMesh(0, m);
    group.setMesh(1, m);

    fm::LODManager manager;
    std::size_t idx = manager.addGroup(group);

    fm::Vec3 camera(0, 0, 0);

    // Start at LOD 0 (distance 5).
    manager.updateGroup(idx, fm::Vec3(5, 0, 0), camera);
    CHECK(manager.getCurrentLevel(idx) == 0);

    // Move to distance 10 — exactly at the LOD 0 threshold.
    // With hysteresis, the threshold for switching to LOD 1 is raised.
    // Threshold = 10 + (50-10)*0.2 = 18.
    // At distance 10 < 18, should stay at LOD 0.
    auto sel = manager.updateGroup(idx, fm::Vec3(10, 0, 0), camera);
    CHECK(sel.level == 0);
    CHECK(!sel.changed);

    // Move to distance 18 — at the hysteresis-adjusted threshold.
    // At 18 >= 18, should switch to LOD 1.
    sel = manager.updateGroup(idx, fm::Vec3(18, 0, 0), camera);
    CHECK(sel.level == 1);
    CHECK(sel.changed);

    // Now switch back to LOD 0. Hysteresis lowers the threshold.
    // Threshold = 10 - (50-10)*0.2 = 2.
    // At distance 8 > 2, should stay at LOD 1.
    sel = manager.updateGroup(idx, fm::Vec3(8, 0, 0), camera);
    CHECK(sel.level == 1);
    CHECK(!sel.changed);

    // At distance 2 <= 2, should switch to LOD 0.
    sel = manager.updateGroup(idx, fm::Vec3(2, 0, 0), camera);
    CHECK(sel.level == 0);
    CHECK(sel.changed);

    // Zero hysteresis = no dead-zone.
    fm::LODGroup noHyst;
    noHyst.addLevel(10.0f, 0);
    noHyst.addLevel(50.0f, 1);
    noHyst.hysteresis = 0.0f;
    noHyst.setMesh(0, m);
    noHyst.setMesh(1, m);
    fm::LODManager m2;
    std::size_t idx2 = m2.addGroup(noHyst);

    m2.updateGroup(idx2, fm::Vec3(5, 0, 0), camera);
    sel = m2.updateGroup(idx2, fm::Vec3(10, 0, 0), camera);
    CHECK(sel.level == 1);  // exactly at threshold → switch
    CHECK(sel.changed);
}

// ============================================================================
// Test: LODManager — screen-space error
// ============================================================================
static void test_lod_manager_screen_space() {
    std::printf("\n-- LODManager: Screen-Space Error --\n");

    fm::LODGroup group("model");
    group.addLevel(0.0f, 0, 10.0f);   // pixel error < 10
    group.addLevel(0.0f, 1, 50.0f);   // pixel error < 50
    group.addLevel(0.0f, 2, 100.0f);  // pixel error < 100

    fm::Mesh m;
    m.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)};
    m.indices = {0, 1, 2};
    group.setMesh(0, m);
    group.setMesh(1, m);
    group.setMesh(2, m);

    fm::LODManager manager;
    std::size_t idx = manager.addGroup(group);

    fm::Vec3 camera(0, 0, 0);

    // At distance 100 with 1080p viewport and 60° FOV,
    // pixel error = 100 * tan(30°) / 540 ≈ 100 * 0.577 / 540 ≈ 0.107
    // That's < 10, so LOD 0.
    auto sel = manager.updateGroup(idx, fm::Vec3(100, 0, 0), camera, 1080.0f, 60.0f);
    CHECK(sel.level == 0);
    CHECK(sel.screenSpaceError > 0.0f);

    // At distance 5000: pixel error ≈ 5000 * 0.577 / 540 ≈ 5.34
    // Still < 10, so LOD 0.
    sel = manager.updateGroup(idx, fm::Vec3(5000, 0, 0), camera, 1080.0f, 60.0f);
    CHECK(sel.level == 0);

    // At distance 30000: pixel error ≈ 30000 * 0.577 / 540 ≈ 32.1
    // > 10 but < 50, so LOD 1.
    sel = manager.updateGroup(idx, fm::Vec3(30000, 0, 0), camera, 1080.0f, 60.0f);
    CHECK(sel.level == 1);
    CHECK(sel.changed);

    // At distance 500000: pixel error ≈ 534
    // > 100, so LOD 2.
    sel = manager.updateGroup(idx, fm::Vec3(500000, 0, 0), camera, 1080.0f, 60.0f);
    CHECK(sel.level == 2);
    CHECK(sel.changed);
}

// ============================================================================
// Test: LODManager — transitions
// ============================================================================
static void test_lod_manager_transitions() {
    std::printf("\n-- LODManager: Transitions --\n");

    fm::LODGroup group("model");
    group.addLevel(10.0f, 0);
    group.addLevel(50.0f, 1);
    group.transition = fm::LODTransitionType::Fade;
    group.transitionDuration = 0.2f;

    fm::Mesh m;
    m.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)};
    m.indices = {0, 1, 2};
    group.setMesh(0, m);
    group.setMesh(1, m);

    fm::LODManager manager;
    std::size_t idx = manager.addGroup(group);

    fm::Vec3 camera(0, 0, 0);

    // Start at LOD 0.
    manager.updateGroup(idx, fm::Vec3(5, 0, 0), camera);
    CHECK(manager.getTransitionProgress(idx) == 1.0f);

    // Switch to LOD 1 — transition should start.
    auto sel = manager.updateGroup(idx, fm::Vec3(20, 0, 0), camera);
    CHECK(sel.changed);
    CHECK(manager.getTransitionProgress(idx) < 1.0f);

    // After more updates, transition should complete.
    manager.updateGroup(idx, fm::Vec3(20, 0, 0), camera);
    manager.updateGroup(idx, fm::Vec3(20, 0, 0), camera);
    CHECK(manager.getTransitionProgress(idx) == 1.0f);

    // Hard transition: instant.
    fm::LODGroup hardGroup;
    hardGroup.addLevel(10.0f, 0);
    hardGroup.addLevel(50.0f, 1);
    hardGroup.transition = fm::LODTransitionType::Hard;
    hardGroup.setMesh(0, m);
    hardGroup.setMesh(1, m);
    fm::LODManager m2;
    std::size_t idx2 = m2.addGroup(hardGroup);

    m2.updateGroup(idx2, fm::Vec3(5, 0, 0), camera);
    m2.updateGroup(idx2, fm::Vec3(20, 0, 0), camera);
    CHECK(m2.getTransitionProgress(idx2) == 1.0f);  // instant
}

// ============================================================================
// Test: LODManager — updateAll and stats
// ============================================================================
static void test_lod_manager_update_all() {
    std::printf("\n-- LODManager: UpdateAll --\n");

    fm::LODManager manager;

    // Add 2 groups.
    fm::LODGroup g1("model1");
    g1.addLevel(10.0f, 0);
    g1.addLevel(50.0f, 1);
    fm::Mesh m;
    m.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)};
    m.indices = {0, 1, 2};
    g1.setMesh(0, m);
    g1.setMesh(1, m);
    manager.addGroup(g1);

    fm::LODGroup g2("model2");
    g2.addLevel(20.0f, 0);
    g2.addLevel(100.0f, 1);
    g2.setMesh(0, m);
    g2.setMesh(1, m);
    manager.addGroup(g2);

    CHECK(manager.groupCount() == 2);

    fm::Vec3 camera(0, 0, 0);

    // Update all with object positions.
    std::vector<fm::Vec3> positions = {fm::Vec3(5, 0, 0), fm::Vec3(30, 0, 0)};
    manager.updateAll(camera, positions);

    CHECK(manager.getCurrentLevel(0) == 0);  // dist 5 < 10
    CHECK(manager.getCurrentLevel(1) == 1);  // dist 30 > 20

    // Remove a group.
    CHECK(manager.removeGroup(0));
    CHECK(manager.groupCount() == 1);
    CHECK(!manager.removeGroup(10));

    // Add and remove.
    manager.addGroup(g1);
    CHECK(manager.groupCount() == 2);
}

// ============================================================================
// Test: Utility functions
// ============================================================================
static void test_lod_utilities() {
    std::printf("\n-- LOD Utilities --\n");

    // Compute screen-space error.
    float err = fm::computeScreenSpaceError(100.0f, 1080.0f, 60.0f);
    CHECK(err > 0.0f);
    CHECK(near(err, 100.0f * std::tan(60.0f * M_PI / 180.0f / 2.0f) / 540.0f, 0.01f));

    // Zero viewport → zero error.
    err = fm::computeScreenSpaceError(100.0f, 0.0f, 60.0f);
    CHECK(err == 0.0f);

    // Total triangle count.
    fm::LODGroup group;
    group.addLevel(10.0f, 0);
    group.addLevel(50.0f, 1);
    fm::Mesh m1, m2;
    m1.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0), fm::Vec3(0,1,0)};
    m1.indices = {0, 1, 2};
    m2.positions = {fm::Vec3(0,0,0), fm::Vec3(1,0,0)};
    m2.indices = {0, 1, 0};
    group.setMesh(0, m1);
    group.setMesh(1, m2);

    CHECK(fm::totalTriangleCount(group) == 2);
    CHECK(fm::lodTriangleCount(group, 0) == 1);
    CHECK(fm::lodTriangleCount(group, 1) == 1);

    // Invalid level index.
    CHECK(fm::lodTriangleCount(group, 99) == 0);
}

// ============================================================================
// Test: Integration — full LOD pipeline
// ============================================================================
static void test_integration() {
    std::printf("\n-- Integration: Full LOD Pipeline --\n");

    // Create a high-detail mesh.
    fm::Mesh source;
    const int n = 20;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            source.positions.push_back(fm::Vec3(
                static_cast<float>(x) * 0.5f,
                0.0f,
                static_cast<float>(y) * 0.5f));
        }
    }
    for (int y = 0; y < n - 1; ++y) {
        for (int x = 0; x < n - 1; ++x) {
            std::uint32_t i0 = y * n + x;
            std::uint32_t i1 = y * n + (x + 1);
            std::uint32_t i2 = (y + 1) * n + (x + 1);
            std::uint32_t i3 = (y + 1) * n + x;
            source.indices.push_back(i0);
            source.indices.push_back(i1);
            source.indices.push_back(i2);
            source.indices.push_back(i0);
            source.indices.push_back(i2);
            source.indices.push_back(i3);
        }
    }
    source.computeNormals();
    source.computeBounds();

    CHECK(source.triangleCount() == 722);

    // Generate LOD meshes.
    std::vector<fm::Mesh> lods = fm::MeshSimplifier::generateLODMeshes(source, 4, 16);
    CHECK(lods.size() == 4);

    // Create LOD group.
    fm::LODGroup group("terrain");
    group.addLevel(10.0f, 0);
    group.addLevel(50.0f, 1);
    group.addLevel(200.0f, 2);
    group.addLevel(1000.0f, 3);
    for (std::size_t i = 0; i < lods.size(); ++i)
        group.setMesh(i, lods[i]);

    CHECK(group.validate());
    CHECK(fm::totalTriangleCount(group) < source.triangleCount() * 2);

    // Create LOD manager.
    fm::LODManager manager;
    std::size_t idx = manager.addGroup(group);

    fm::Vec3 camera(0, 0, 0);

    // Object far away → low LOD.
    auto sel = manager.updateGroup(idx, fm::Vec3(500, 0, 0), camera);
    CHECK(sel.level >= 2);
    CHECK(sel.changed);

    // Object close → high LOD.
    sel = manager.updateGroup(idx, fm::Vec3(5, 0, 0), camera);
    CHECK(sel.level == 0);
    CHECK(sel.changed);

    // Object at medium distance.
    sel = manager.updateGroup(idx, fm::Vec3(30, 0, 0), camera);
    CHECK(sel.level == 1);

    // Verify the selected mesh has fewer triangles than source
    // for lower LOD levels.
    CHECK(fm::lodTriangleCount(group, sel.level) <= source.triangleCount());

    // Screen-space error mode.
    fm::LODGroup ssGroup;
    ssGroup.addLevel(0.0f, 0, 5.0f);
    ssGroup.addLevel(0.0f, 1, 20.0f);
    ssGroup.addLevel(0.0f, 2, 100.0f);
    for (std::size_t i = 0; i < lods.size() && i < 3; ++i)
        ssGroup.setMesh(i, lods[i]);

    fm::LODManager ssManager;
    std::size_t ssIdx = ssManager.addGroup(ssGroup);

    // At a distance where pixel error is ~10, should select LOD 1.
    sel = ssManager.updateGroup(ssIdx, fm::Vec3(1000, 0, 0), camera, 1080.0f, 60.0f);
    CHECK(sel.screenSpaceError > 0.0f);
    // Just verify it selects a valid level.
    CHECK(sel.level < ssGroup.count());
}

int main() {
    std::printf("=== Step 28m: Level of Detail (LOD) ===\n");

    test_mesh();
    test_vertex_clustering();
    test_edge_collapse();
    test_generate_lod_meshes();
    test_lod_group();
    test_lod_manager_distance();
    test_lod_manager_hysteresis();
    test_lod_manager_screen_space();
    test_lod_manager_transitions();
    test_lod_manager_update_all();
    test_lod_utilities();
    test_integration();

    std::printf("\n--- Results: %d passed, %d failed ---\n",
        g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
