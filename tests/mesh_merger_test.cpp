// ============================================================================
// Option T: Mesh Merging & Batching — Tests
// ============================================================================

#include "rendering/MeshMerger.h"
#include "core/Assert.h"

#include <cstdio>
#include <cmath>

using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

// Helper to create a simple quad mesh.
Mesh makeQuad(float x, float y, float z, float size = 1.0f) {
    Mesh m;
    float s = size;
    m.positions = {
        Vec3(x, y, z),
        Vec3(x + s, y, z),
        Vec3(x + s, y + s, z),
        Vec3(x, y + s, z),
    };
    m.normals = {
        Vec3(0.0f, 0.0f, 1.0f),
        Vec3(0.0f, 0.0f, 1.0f),
        Vec3(0.0f, 0.0f, 1.0f),
        Vec3(0.0f, 0.0f, 1.0f),
    };
    m.uvs = {
        Vec2(0.0f, 0.0f),
        Vec2(1.0f, 0.0f),
        Vec2(1.0f, 1.0f),
        Vec2(0.0f, 1.0f),
    };
    m.indices = {0, 1, 2, 0, 2, 3};
    m.computeBounds();
    return m;
}

// Helper to create a cube mesh.
Mesh makeCube(float x, float y, float z, float size = 1.0f) {
    Mesh m;
    float s = size;
    // 24 vertices (4 per face), 36 indices (6 faces × 2 triangles × 3).
    // Front face
    m.positions = {
        Vec3(x, y, z), Vec3(x+s, y, z), Vec3(x+s, y+s, z), Vec3(x, y+s, z),
        Vec3(x, y, z+s), Vec3(x+s, y, z+s), Vec3(x+s, y+s, z+s), Vec3(x, y+s, z+s),
        Vec3(x, y, z), Vec3(x, y+s, z), Vec3(x, y+s, z+s), Vec3(x, y, z+s),
        Vec3(x+s, y, z), Vec3(x+s, y+s, z), Vec3(x+s, y+s, z+s), Vec3(x+s, y, z+s),
        Vec3(x, y+s, z), Vec3(x+s, y+s, z), Vec3(x+s, y+s, z+s), Vec3(x, y+s, z+s),
        Vec3(x, y, z+s), Vec3(x+s, y, z+s), Vec3(x+s, y, z), Vec3(x, y, z),
    };
    m.normals.resize(24);
    for (int i = 0; i < 24; ++i) m.normals[i] = Vec3(0.0f, 0.0f, 1.0f);
    m.uvs.resize(24);
    for (int i = 0; i < 24; ++i) m.uvs[i] = Vec2(0.0f, 0.0f);
    m.indices = {
        0, 1, 2, 0, 2, 3,       // front
        4, 5, 6, 4, 6, 7,       // back
        8, 9, 10, 8, 10, 11,    // left
        12, 13, 14, 12, 14, 15, // right
        16, 17, 18, 16, 18, 19, // top
        20, 21, 22, 20, 22, 23, // bottom
    };
    m.computeBounds();
    return m;
}

int main() {
    // ---- MergeConfig ----
    MergeConfig config;
    CHECK(config.weldTolerance == 0.001f);
    CHECK(config.applyTransforms == true);
    CHECK(config.weldVertices == true);
    CHECK(config.reorderForCache == false);

    // ---- VertexWelder ----
    // Create a mesh with duplicate vertices.
    Mesh dupMesh;
    dupMesh.positions = {
        Vec3(0.0f, 0.0f, 0.0f),
        Vec3(1.0f, 0.0f, 0.0f),
        Vec3(1.0f, 1.0f, 0.0f),
        Vec3(0.0f, 0.0f, 0.0f),  // duplicate of vertex 0
        Vec3(1.0f, 1.0f, 0.0f),  // duplicate of vertex 2
    };
    dupMesh.indices = {0, 1, 2, 3, 4, 1};

    Mesh welded = VertexWelder::weld(dupMesh, 0.001f);
    CHECK(welded.vertexCount() == 3);  // 2 duplicates removed
    CHECK(welded.triangleCount() == 2);  // Same triangle count

    // Weld with larger tolerance should merge more.
    Mesh closeMesh;
    closeMesh.positions = {
        Vec3(0.0f, 0.0f, 0.0f),
        Vec3(0.0005f, 0.0f, 0.0f),  // close to vertex 0
        Vec3(1.0f, 1.0f, 0.0f),
    };
    closeMesh.indices = {0, 1, 2};

    Mesh weldedClose = VertexWelder::weld(closeMesh, 0.001f);
    CHECK(weldedClose.vertexCount() == 2);  // vertices 0 and 1 merged

    // Unique vertex count.
    CHECK(VertexWelder::uniqueVertexCount(dupMesh, 0.001f) == 3);
    CHECK(VertexWelder::uniqueVertexCount(welded, 0.001f) == 3);

    // ---- MeshMerger ----
    // Merge two quads.
    Mesh quad1 = makeQuad(0.0f, 0.0f, 0.0f, 1.0f);
    Mesh quad2 = makeQuad(2.0f, 0.0f, 0.0f, 1.0f);

    std::vector<MeshMerger::InputMesh> inputs;
    MeshMerger::InputMesh im1;
    im1.mesh = quad1;
    im1.materialId = 1;
    inputs.push_back(im1);

    MeshMerger::InputMesh im2;
    im2.mesh = quad2;
    im2.materialId = 1;
    inputs.push_back(im2);

    MergeConfig noWeld;
    noWeld.weldVertices = false;

    MergedMesh merged = MeshMerger::merge(inputs, noWeld);

    CHECK(!merged.empty());
    CHECK(merged.totalVertices() == 8);  // 4 + 4
    CHECK(merged.totalTriangles() == 4);  // 2 + 2
    CHECK(merged.subMeshCount() == 2);

    // Check sub-mesh ranges.
    CHECK(merged.subMeshAt(0).vertexStart == 0);
    CHECK(merged.subMeshAt(0).vertexCount == 4);
    CHECK(merged.subMeshAt(0).materialId == 1);
    CHECK(merged.subMeshAt(1).vertexStart == 4);
    CHECK(merged.subMeshAt(1).vertexCount == 4);

    // Check that indices are properly offset.
    // First triangle of quad2 should reference vertices 4, 5, 6.
    CHECK(merged.mesh.indices[6] == 4);  // First index of second quad's first triangle

    // ---- Merge with welding ----
    // Merge two quads that share an edge (duplicate vertices).
    Mesh sharedQuad1;
    sharedQuad1.positions = {
        Vec3(0.0f, 0.0f, 0.0f),
        Vec3(1.0f, 0.0f, 0.0f),
        Vec3(1.0f, 1.0f, 0.0f),
        Vec3(0.0f, 1.0f, 0.0f),
    };
    sharedQuad1.indices = {0, 1, 2, 0, 2, 3};

    Mesh sharedQuad2;
    sharedQuad2.positions = {
        Vec3(1.0f, 0.0f, 0.0f),    // shared with quad1 vertex 1
        Vec3(2.0f, 0.0f, 0.0f),
        Vec3(2.0f, 1.0f, 0.0f),
        Vec3(1.0f, 1.0f, 0.0f),    // shared with quad1 vertex 2
    };
    sharedQuad2.indices = {0, 1, 2, 0, 2, 3};

    std::vector<MeshMerger::InputMesh> sharedInputs;
    MeshMerger::InputMesh sm1; sm1.mesh = sharedQuad1; sharedInputs.push_back(sm1);
    MeshMerger::InputMesh sm2; sm2.mesh = sharedQuad2; sharedInputs.push_back(sm2);

    MergeConfig weldConfig;
    weldConfig.weldVertices = true;

    MergedMesh weldedMerged = MeshMerger::merge(sharedInputs, weldConfig);

    // With welding, shared vertices should be deduplicated.
    CHECK(weldedMerged.totalVertices() < 8);  // Should be less than 8
    CHECK(weldedMerged.totalTriangles() == 4);  // Same triangles

    // ---- Merge with transforms ----
    Mesh quad3 = makeQuad(0.0f, 0.0f, 0.0f, 1.0f);

    std::vector<MeshMerger::InputMesh> transformInputs;
    MeshMerger::InputMesh ti;
    ti.mesh = quad3;
    ti.transform = Mat4::translation(Vec3(10.0f, 0.0f, 0.0f));
    transformInputs.push_back(ti);

    MergeConfig transformConfig;
    transformConfig.weldVertices = false;
    transformConfig.applyTransforms = true;

    MergedMesh transformed = MeshMerger::merge(transformInputs, transformConfig);

    // After translation by (10, 0, 0), first vertex should be at (10, 0, 0).
    CHECK(std::abs(transformed.mesh.positions[0].x - 10.0f) < 1e-5f);

    // ---- Merge without transforms ----
    MergeConfig noTransformConfig;
    noTransformConfig.weldVertices = false;
    noTransformConfig.applyTransforms = false;

    std::vector<MeshMerger::InputMesh> noTransformInputs;
    MeshMerger::InputMesh nti;
    nti.mesh = quad3;
    nti.transform = Mat4::translation(Vec3(10.0f, 0.0f, 0.0f));
    noTransformInputs.push_back(nti);

    MergedMesh noTransformed = MeshMerger::merge(noTransformInputs, noTransformConfig);

    // Without transform, first vertex should still be at (0, 0, 0).
    CHECK(std::abs(noTransformed.mesh.positions[0].x - 0.0f) < 1e-5f);

    // ---- Split merged mesh ----
    std::vector<Mesh> splitMeshes = MeshMerger::split(merged);
    CHECK(splitMeshes.size() == 2);
    CHECK(splitMeshes[0].vertexCount() == 4);
    CHECK(splitMeshes[0].triangleCount() == 2);
    CHECK(splitMeshes[1].vertexCount() == 4);

    // Split with welded merged mesh.
    std::vector<Mesh> splitWelded = MeshMerger::split(weldedMerged);
    CHECK(splitWelded.size() == 2);

    // ---- Merge stats ----
    MeshMerger::MergeStats stats = MeshMerger::computeStats(inputs, merged);
    CHECK(stats.inputMeshes == 2);
    CHECK(stats.outputVertices == 8);
    CHECK(stats.outputTriangles == 4);
    CHECK(stats.totalInputVertices == 8);
    CHECK(stats.totalInputTriangles == 4);
    CHECK(std::abs(stats.vertexReduction) < 0.01f);  // No reduction without welding

    // Stats with welding.
    MeshMerger::MergeStats weldStats =
        MeshMerger::computeStats(sharedInputs, weldedMerged);
    CHECK(weldStats.vertexReduction > 0.0f);  // Should have reduction

    // ---- Merge simple (no sub-meshes) ----
    std::vector<Mesh> simpleMeshes = {quad1, quad2};
    Mesh simpleMerged = MeshMerger::mergeSimple(simpleMeshes, {}, noWeld);
    CHECK(simpleMerged.vertexCount() == 8);
    CHECK(simpleMerged.triangleCount() == 4);

    // ---- Vertex cache optimization ----
    // Create a mesh with known vertex access pattern.
    Mesh cacheMesh;
    cacheMesh.positions = {
        Vec3(0.0f, 0.0f, 0.0f),
        Vec3(1.0f, 0.0f, 0.0f),
        Vec3(1.0f, 1.0f, 0.0f),
        Vec3(0.0f, 1.0f, 0.0f),
    };
    cacheMesh.indices = {0, 1, 2, 0, 2, 3};

    // Measure cache hit ratio before reordering.
    float beforeRatio = VertexCacheOptimizer::cacheHitRatio(
        cacheMesh.indices, 16);

    // Reorder.
    std::vector<std::uint32_t> reordered = VertexCacheOptimizer::reorder(
        cacheMesh.positions, cacheMesh.indices, 16);

    // Measure cache hit ratio after reordering.
    float afterRatio = VertexCacheOptimizer::cacheHitRatio(
        reordered, 16);

    // After optimization, hit ratio should be >= before.
    CHECK(afterRatio >= beforeRatio);

    // Reordered mesh should have the same triangles (just reordered).
    CHECK(reordered.size() == cacheMesh.indices.size());

    // ---- Merge with vertex cache reordering ----
    MergeConfig cacheConfig;
    cacheConfig.weldVertices = false;
    cacheConfig.reorderForCache = true;
    cacheConfig.maxCacheSize = 16;

    MergedMesh cacheMerged = MeshMerger::merge(inputs, cacheConfig);
    CHECK(cacheMerged.totalTriangles() == 4);
    CHECK(cacheMerged.totalVertices() == 8);

    // ---- MeshBatcher ----
    // Create meshes with different material IDs.
    std::vector<MeshMerger::InputMesh> batchInputs;
    MeshMerger::InputMesh bm1; bm1.mesh = makeQuad(0.0f, 0.0f, 0.0f); bm1.materialId = 1;
    MeshMerger::InputMesh bm2; bm2.mesh = makeQuad(2.0f, 0.0f, 0.0f); bm2.materialId = 1;
    MeshMerger::InputMesh bm3; bm3.mesh = makeCube(0.0f, 0.0f, 0.0f); bm3.materialId = 2;
    MeshMerger::InputMesh bm4; bm4.mesh = makeQuad(4.0f, 0.0f, 0.0f); bm4.materialId = 2;
    batchInputs.push_back(bm1);
    batchInputs.push_back(bm2);
    batchInputs.push_back(bm3);
    batchInputs.push_back(bm4);

    // Batch by material.
    MergeConfig batchConfig;
    batchConfig.weldVertices = false;

    auto batches = MeshBatcher::batchByMaterial(batchInputs, batchConfig);
    CHECK(batches.size() == 2);  // 2 material groups

    // Material 1 batch: 2 quads → 8 vertices, 4 triangles.
    CHECK(batches[0].materialId == 1);
    CHECK(batches[0].merged.totalVertices() == 8);
    CHECK(batches[0].merged.totalTriangles() == 4);

    // Material 2 batch: cube + quad → 24 + 4 = 28 vertices.
    bool foundMat2 = false;
    for (const auto& bg : batches) {
        if (bg.materialId == 2) {
            foundMat2 = true;
            CHECK(bg.merged.totalVertices() == 28);
            CHECK(bg.merged.totalTriangles() == 14);  // 12 (cube) + 2 (quad)
        }
    }
    CHECK(foundMat2);

    // Batch by material + atlas.
    batchInputs[0].atlasId = 1;
    batchInputs[1].atlasId = 2;
    batchInputs[2].atlasId = 1;
    batchInputs[3].atlasId = 2;

    auto batchesAtlas = MeshBatcher::batchByMaterialAtlas(batchInputs, batchConfig);
    CHECK(batchesAtlas.size() == 4);  // 4 unique (material, atlas) pairs

    // Batch by atlas only.
    auto batchesAtlasOnly = MeshBatcher::batchByAtlas(batchInputs, batchConfig);
    CHECK(batchesAtlasOnly.size() == 2);  // 2 atlas groups

    // ---- Merge multiple cubes ----
    std::vector<MeshMerger::InputMesh> cubeInputs;
    for (int i = 0; i < 5; ++i) {
        MeshMerger::InputMesh ci;
        ci.mesh = makeCube(
            static_cast<float>(i) * 3.0f, 0.0f, 0.0f, 1.0f);
        ci.materialId = 1;
        cubeInputs.push_back(ci);
    }

    MergedMesh cubes = MeshMerger::merge(cubeInputs, batchConfig);
    CHECK(cubes.totalVertices() == 5 * 24);  // 120
    CHECK(cubes.totalTriangles() == 5 * 12);  // 60
    CHECK(cubes.subMeshCount() == 5);

    // ---- Split and verify ----
    std::vector<Mesh> cubeSplits = MeshMerger::split(cubes);
    CHECK(cubeSplits.size() == 5);
    CHECK(cubeSplits[0].vertexCount() == 24);
    CHECK(cubeSplits[0].triangleCount() == 12);

    // ---- Bounds ----
    CHECK(merged.bounds.min.x <= 0.0f);
    CHECK(merged.bounds.max.x >= 3.0f);

    // ---- Empty merge ----
    std::vector<MeshMerger::InputMesh> emptyInputs;
    MergedMesh emptyMerged = MeshMerger::merge(emptyInputs, batchConfig);
    CHECK(emptyMerged.empty());

    // ---- Single mesh merge ----
    std::vector<MeshMerger::InputMesh> singleInput;
    MeshMerger::InputMesh si;
    si.mesh = quad1;
    singleInput.push_back(si);

    MergedMesh singleMerged = MeshMerger::merge(singleInput, batchConfig);
    CHECK(!singleMerged.empty());
    CHECK(singleMerged.totalVertices() == 4);
    CHECK(singleMerged.subMeshCount() == 1);

    std::printf("\n=== Option T: Mesh Merging & Batching ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
