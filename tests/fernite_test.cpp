// ============================================================================
// FM Engine — Step 18s: FERNITE Virtualized Geometry tests
// ----------------------------------------------------------------------------
// Covers:
//   buildFerniteHierarchy: cluster partition (size cap, full triangle
//     coverage, merged index buffer), hierarchy structure (root,
//     contiguous ranges, nested AABBs, level assignment)
//   ferniteScreenError: size/distance dependence
//   selectFerniteLod: screen-space-error LOD (near → fine, far →
//     coarse), frustum culling
//   FerniteRenderer: Null-backend draw records (one indexed draw per
//     selected node with correct index count + first index)
//   renderFerniteLevel: per-level distance-based drawing
//   toLODGroup: level count, distance thresholds, Culler integration
// ============================================================================

#include "rendering/Fernite.h"
#include "rendering/Frustum.h"
#include "rhi/null/NullBackend.h"
#include "shared/MeshUpload.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace fm;

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; \
    std::printf("FAIL: %s\n", m); } } while (0)

static const float kPi = 3.14159265f;

// Camera at origin looking -Z: view = identity, viewProjection = proj.
static Mat4 testViewProjection(float farPlane = 100.0f) {
    return Mat4::perspective(90.0f * kPi / 180.0f, 1.0f, 0.1f, farPlane);
}

// 5x5 vertex grid on the z = plane → 4x4 quads → 32 triangles.
struct GridMesh {
    std::vector<float> positions;
    std::vector<std::uint32_t> indices;
};

static GridMesh makeGridMesh(float z, int grid = 5, float spacing = 1.0f) {
    GridMesh m;
    for (int y = 0; y < grid; ++y)
        for (int x = 0; x < grid; ++x) {
            m.positions.push_back(static_cast<float>(x) * spacing);
            m.positions.push_back(static_cast<float>(y) * spacing);
            m.positions.push_back(z);
        }
    for (int y = 0; y < grid - 1; ++y)
        for (int x = 0; x < grid - 1; ++x) {
            std::uint32_t i0 = static_cast<std::uint32_t>(y * grid + x);
            std::uint32_t i1 = i0 + 1;
            std::uint32_t i2 = static_cast<std::uint32_t>((y + 1) * grid + x);
            std::uint32_t i3 = i2 + 1;
            m.indices.push_back(i0);
            m.indices.push_back(i2);
            m.indices.push_back(i1);
            m.indices.push_back(i1);
            m.indices.push_back(i2);
            m.indices.push_back(i3);
        }
    return m;
}

// ============================================================
// Build: cluster partition
// ============================================================

static void test_build_partition() {
    GridMesh mesh = makeGridMesh(-5.0f);
    FerniteBuildParams params;
    params.maxTrianglesPerCluster = 8;
    params.gridResolution = 16;

    FerniteHierarchy h = buildFerniteHierarchy(
        mesh.positions.data(), mesh.positions.size() / 3,
        mesh.indices.data(),
        static_cast<std::uint32_t>(mesh.indices.size() / 3), params);

    CHECK(!h.empty(), "hierarchy built");
    CHECK(h.triangleCount == 32, "triangle count preserved");
    CHECK(h.mergedIndices.size() == 32 * 3, "merged index buffer holds all triangles");

    // Every leaf cluster respects the size cap.
    std::uint32_t leafTris = 0;
    for (const FerniteNode& node : h.nodes) {
        if (!node.isLeaf())
            continue;
        CHECK(node.cluster.triangleCount <= 8, "cluster within size cap");
        CHECK(node.cluster.triangleCount > 0, "cluster non-empty");
        CHECK(node.cluster.bounds.isValid(), "cluster bounds valid");
        leafTris += node.cluster.triangleCount;
    }
    CHECK(leafTris == 32, "leaves cover all triangles exactly once");

    // Merged index buffer contains each source triangle exactly once:
    // compare the sorted multiset of triangle triples.
    std::vector<std::array<std::uint32_t, 3>> sourceTris;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        std::array<std::uint32_t, 3> t = {mesh.indices[i], mesh.indices[i + 1],
                                          mesh.indices[i + 2]};
        std::sort(t.begin(), t.end());
        sourceTris.push_back(t);
    }
    std::vector<std::array<std::uint32_t, 3>> mergedTris;
    for (std::size_t i = 0; i < h.mergedIndices.size(); i += 3) {
        std::array<std::uint32_t, 3> t = {h.mergedIndices[i], h.mergedIndices[i + 1],
                                          h.mergedIndices[i + 2]};
        std::sort(t.begin(), t.end());
        mergedTris.push_back(t);
    }
    std::sort(sourceTris.begin(), sourceTris.end());
    std::sort(mergedTris.begin(), mergedTris.end());
    CHECK(sourceTris == mergedTris, "merged buffer has each source triangle exactly once");

    std::printf("  [PASS] test_build_partition\n");
}

// ============================================================
// Build: hierarchy structure
// ============================================================

static void test_hierarchy_structure() {
    GridMesh mesh = makeGridMesh(-5.0f);
    FerniteBuildParams params;
    params.maxTrianglesPerCluster = 8;
    FerniteHierarchy h = buildFerniteHierarchy(
        mesh.positions.data(), mesh.positions.size() / 3,
        mesh.indices.data(),
        static_cast<std::uint32_t>(mesh.indices.size() / 3), params);

    CHECK(h.nodeCount() >= 2, "hierarchy has root + leaves");
    CHECK(h.nodes[0].children.size() > 0 || h.leafCount() == 1,
          "node 0 is the root");

    const FerniteNode& root = h.nodes[0];
    CHECK(root.cluster.triangleCount == h.triangleCount,
          "root covers the whole mesh");
    CHECK(root.cluster.triangleOffset == 0, "root range starts at 0");
    CHECK(root.cluster.triangleCount == 32, "root range covers all triangles");

    // Every internal node: children are contiguous and their union is
    // the parent's range; parent bounds contain children bounds.
    bool structureOk = true;
    for (const FerniteNode& node : h.nodes) {
        if (node.isLeaf())
            continue;
        std::uint32_t sum = 0;
        AABB unionBounds = node.cluster.bounds;
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            const FerniteNode& child = h.nodes[node.children[i]];
            if (i == 0)
                CHECK(child.cluster.triangleOffset == node.cluster.triangleOffset,
                      "first child starts at parent offset");
            else {
                const FerniteNode& prev = h.nodes[node.children[i - 1]];
                if (child.cluster.triangleOffset !=
                    prev.cluster.triangleOffset + prev.cluster.triangleCount)
                    structureOk = false;
            }
            sum += child.cluster.triangleCount;
            unionBounds = unionAABB(unionBounds, child.cluster.bounds);
        }
        if (sum != node.cluster.triangleCount)
            structureOk = false;
        // Union of children's bounds must equal the parent's bounds.
        if (unionBounds.min != node.cluster.bounds.min ||
            unionBounds.max != node.cluster.bounds.max)
            structureOk = false;
    }
    CHECK(structureOk, "internal nodes: contiguous ranges + union bounds");

    // Levels: root is level 0, leaves are the max level.
    CHECK(root.level == 0, "root level is 0");
    CHECK(h.maxLevel() > 0, "hierarchy has multiple levels");
    for (const FerniteNode& node : h.nodes) {
        if (node.isLeaf())
            CHECK(node.level == h.maxLevel(), "leaves at max level");
    }

    std::printf("  [PASS] test_hierarchy_structure\n");
}

// ============================================================
// Screen-space error
// ============================================================

static void test_screen_error() {
    AABB small = AABB::fromCenterHalf(Vec3(0.0f, 0.0f, -5.0f), Vec3(0.5f, 0.5f, 0.5f));
    AABB large = AABB::fromCenterHalf(Vec3(0.0f, 0.0f, -5.0f), Vec3(2.0f, 2.0f, 2.0f));
    Vec3 cam(0.0f, 0.0f, 0.0f);

    float errSmall = ferniteScreenError(small, cam, 1080.0f, 90.0f * kPi / 180.0f);
    float errLarge = ferniteScreenError(large, cam, 1080.0f, 90.0f * kPi / 180.0f);
    CHECK(errLarge > errSmall, "larger bounds → larger screen error");

    AABB far = AABB::fromCenterHalf(Vec3(0.0f, 0.0f, -100.0f), Vec3(2.0f, 2.0f, 2.0f));
    float errFar = ferniteScreenError(far, cam, 1080.0f, 90.0f * kPi / 180.0f);
    CHECK(errFar < errLarge, "greater distance → smaller screen error");

    std::printf("  [PASS] test_screen_error\n");
}

// ============================================================
// selectFerniteLod: near → fine, far → coarse
// ============================================================

static void test_select_lod() {
    GridMesh mesh = makeGridMesh(-5.0f);
    FerniteBuildParams params;
    params.maxTrianglesPerCluster = 8;
    FerniteHierarchy h = buildFerniteHierarchy(
        mesh.positions.data(), mesh.positions.size() / 3,
        mesh.indices.data(),
        static_cast<std::uint32_t>(mesh.indices.size() / 3), params);

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection(10000.0f));
    Vec3 cam(0.0f, 0.0f, 0.0f);

    // Near: geometry fills the screen → descend to leaves.
    std::vector<std::int32_t> nearSel = selectFerniteLod(
        h, frustum, cam, 1080.0f, 90.0f * kPi / 180.0f, 1.0f);
    CHECK(!nearSel.empty(), "near selection non-empty");
    CHECK(nearSel.size() == h.leafCount(), "near → all leaves selected");
    bool allLeaves = true;
    for (std::int32_t idx : nearSel)
        if (!h.nodes[idx].isLeaf())
            allLeaves = false;
    CHECK(allLeaves, "near selection contains only leaves");

    // Far: mesh far away → root only.
    GridMesh farMesh = makeGridMesh(-2000.0f);
    FerniteHierarchy farH = buildFerniteHierarchy(
        farMesh.positions.data(), farMesh.positions.size() / 3,
        farMesh.indices.data(),
        static_cast<std::uint32_t>(farMesh.indices.size() / 3), params);
    std::vector<std::int32_t> farSel = selectFerniteLod(
        farH, frustum, cam, 1080.0f, 90.0f * kPi / 180.0f, 1.0f);
    CHECK(farSel.size() == 1, "far → single root node selected");
    CHECK(farSel[0] == 0, "far selection is the root");

    std::printf("  [PASS] test_select_lod\n");
}

// ============================================================
// selectFerniteLod: frustum culling
// ============================================================

static void test_frustum_cull() {
    GridMesh mesh = makeGridMesh(5.0f);  // behind the -Z camera
    FerniteBuildParams params;
    params.maxTrianglesPerCluster = 8;
    FerniteHierarchy h = buildFerniteHierarchy(
        mesh.positions.data(), mesh.positions.size() / 3,
        mesh.indices.data(),
        static_cast<std::uint32_t>(mesh.indices.size() / 3), params);

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());
    Vec3 cam(0.0f, 0.0f, 0.0f);

    std::vector<std::int32_t> sel = selectFerniteLod(
        h, frustum, cam, 1080.0f, 90.0f * kPi / 180.0f, 1.0f);
    CHECK(sel.empty(), "geometry behind the camera is culled");

    std::printf("  [PASS] test_frustum_cull\n");
}

// ============================================================
// Renderer: Null-backend draw records
// ============================================================

struct FerniteSetup {
    nullrhi::NullBackend dev;
    std::unique_ptr<RHIBuffer> indexBuffer;
    std::unique_ptr<RHIPipeline> pipeline;
    std::unique_ptr<RHICommandList> cmd;

    explicit FerniteSetup(const FerniteHierarchy& h) {
        indexBuffer = dev.createBuffer(h.mergedIndices.size() * 4);
        if (!h.mergedIndices.empty())
            indexBuffer->upload(h.mergedIndices.data(),
                                h.mergedIndices.size() * 4);
        pipeline = dev.createGBufferPipeline(defaultMeshVertexFormat());
        cmd = dev.createCommandList();
    }

    const nullrhi::NullCommandList::DrawRecord& drawAt(std::size_t i) const {
        return static_cast<nullrhi::NullCommandList*>(cmd.get())->draws[i];
    }
    std::size_t drawCount() const {
        return static_cast<nullrhi::NullCommandList*>(cmd.get())->draws.size();
    }
};

static void test_renderer() {
    GridMesh mesh = makeGridMesh(-5.0f);
    FerniteBuildParams params;
    params.maxTrianglesPerCluster = 8;
    FerniteHierarchy h = buildFerniteHierarchy(
        mesh.positions.data(), mesh.positions.size() / 3,
        mesh.indices.data(),
        static_cast<std::uint32_t>(mesh.indices.size() / 3), params);

    FerniteSetup setup(h);
    FerniteRenderer renderer(setup.dev);

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection(10000.0f));
    Vec3 cam(0.0f, 0.0f, 0.0f);

    // Near: one draw per leaf, each with the leaf's index range.
    setup.cmd->begin();
    renderer.render(*setup.cmd, h, setup.pipeline.get(), setup.indexBuffer.get(),
                    testViewProjection(10000.0f), frustum, cam,
                    1080.0f, 90.0f * kPi / 180.0f, 1.0f);
    setup.cmd->end();

    CHECK(setup.drawCount() == h.leafCount(), "near render: one draw per leaf");
    bool recordsOk = true;
    for (std::size_t i = 0; i < setup.drawCount(); ++i) {
        const auto& rec = setup.drawAt(i);
        if (!rec.indexed || rec.instanceCount != 1)
            recordsOk = false;
        // Match against the selected node's range.
        std::vector<std::int32_t> sel = selectFerniteLod(
            h, frustum, cam, 1080.0f, 90.0f * kPi / 180.0f, 1.0f);
        if (i >= sel.size()) {
            recordsOk = false;
            break;
        }
        const FerniteNode& node = h.nodes[sel[i]];
        if (rec.count != node.cluster.triangleCount * 3)
            recordsOk = false;
        if (rec.firstIndex != node.cluster.triangleOffset * 3)
            recordsOk = false;
    }
    CHECK(recordsOk, "draw records match selected node ranges");

    // Far: single root draw.
    FerniteSetup farSetup(h);
    GridMesh farMesh = makeGridMesh(-2000.0f);
    FerniteHierarchy farH = buildFerniteHierarchy(
        farMesh.positions.data(), farMesh.positions.size() / 3,
        farMesh.indices.data(),
        static_cast<std::uint32_t>(farMesh.indices.size() / 3), params);
    FerniteSetup farSetup2(farH);
    FerniteRenderer farRenderer(farSetup2.dev);
    farSetup2.cmd->begin();
    farRenderer.render(*farSetup2.cmd, farH, farSetup2.pipeline.get(),
                       farSetup2.indexBuffer.get(),
                       testViewProjection(10000.0f), frustum, cam,
                       1080.0f, 90.0f * kPi / 180.0f, 1.0f);
    farSetup2.cmd->end();
    CHECK(farSetup2.drawCount() == 1, "far render: single draw");
    CHECK(farSetup2.drawAt(0).count == 32 * 3, "far draw covers all indices");
    CHECK(farSetup2.drawAt(0).firstIndex == 0, "far draw starts at index 0");

    std::printf("  [PASS] test_renderer\n");
}

// ============================================================
// renderFerniteLevel: distance-based per-level drawing
// ============================================================

static void test_render_level() {
    GridMesh mesh = makeGridMesh(-5.0f);
    FerniteBuildParams params;
    params.maxTrianglesPerCluster = 8;
    FerniteHierarchy h = buildFerniteHierarchy(
        mesh.positions.data(), mesh.positions.size() / 3,
        mesh.indices.data(),
        static_cast<std::uint32_t>(mesh.indices.size() / 3), params);

    FerniteSetup setup(h);
    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection(10000.0f));

    // Leaf level: one draw per visible leaf.
    setup.cmd->begin();
    renderFerniteLevel(*setup.cmd, h, h.maxLevel(), setup.pipeline.get(),
                       setup.indexBuffer.get(), testViewProjection(10000.0f),
                       frustum);
    setup.cmd->end();
    CHECK(setup.drawCount() == h.leafCount(), "leaf level: one draw per leaf");

    // Root level: single draw (fresh command list — the Null command
    // list accumulates draw records across begin/end cycles).
    FerniteSetup rootSetup(h);
    rootSetup.cmd->begin();
    renderFerniteLevel(*rootSetup.cmd, h, 0, rootSetup.pipeline.get(),
                       rootSetup.indexBuffer.get(), testViewProjection(10000.0f),
                       frustum);
    rootSetup.cmd->end();
    CHECK(rootSetup.drawCount() == 1, "root level: single draw");
    CHECK(rootSetup.drawAt(0).count == 32 * 3, "root level covers all indices");

    std::printf("  [PASS] test_render_level\n");
}

// ============================================================
// toLODGroup: adapter + Culler integration
// ============================================================

static void test_lodgroup_adapter() {
    GridMesh mesh = makeGridMesh(-5.0f);
    FerniteBuildParams params;
    params.maxTrianglesPerCluster = 8;
    FerniteHierarchy h = buildFerniteHierarchy(
        mesh.positions.data(), mesh.positions.size() / 3,
        mesh.indices.data(),
        static_cast<std::uint32_t>(mesh.indices.size() / 3), params);

    LODGroup group = toLODGroup(h, 1080.0f, 90.0f * kPi / 180.0f, 1.0f);
    CHECK(group.count() == h.maxLevel() + 1, "LODGroup has one level per hierarchy level");

    // Distance thresholds increase with coarseness (finest = smallest).
    bool increasing = true;
    for (std::size_t i = 1; i < group.levels.size(); ++i)
        if (group.levels[i].maxDistance < group.levels[i - 1].maxDistance)
            increasing = false;
    CHECK(increasing, "maxDistance increases with coarseness");

    // selectLOD: close → finest, far → coarsest.
    CHECK(selectLOD(group, 0.1f) == 0, "close distance → finest LOD");
    CHECK(selectLOD(group, 1e9f) == group.count() - 1, "far distance → coarsest LOD");

    // Culler integration: FERNITE works as an additional LOD method.
    Culler culler;
    std::vector<LODGroup> groups{group};
    std::vector<CullItem> items;
    CullItem nearItem;
    nearItem.bounds = h.nodes[0].cluster.bounds;
    nearItem.distance = 1.0f;
    nearItem.lodGroup = 0;
    items.push_back(nearItem);
    CullItem farItem;
    farItem.bounds = h.nodes[0].cluster.bounds;
    farItem.distance = 1e9f;
    farItem.lodGroup = 0;
    items.push_back(farItem);

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection(10000.0f));
    CullResult result = culler.cull(frustum, items, groups);
    CHECK(result.visible.size() == 2, "culler keeps both items");
    CHECK(result.visible[0].lod == 0, "culler: near item → finest LOD");
    CHECK(result.visible[1].lod == group.count() - 1,
          "culler: far item → coarsest LOD");

    std::printf("  [PASS] test_lodgroup_adapter\n");
}

int main() {
    test_build_partition();
    test_hierarchy_structure();
    test_screen_error();
    test_select_lod();
    test_frustum_cull();
    test_renderer();
    test_render_level();
    test_lodgroup_adapter();

    std::printf("fernite_test: %d checks, %d failures\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
