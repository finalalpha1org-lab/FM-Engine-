// ============================================================================
// FM Engine — Terrain Rendering Tests (Step 18n)
// ----------------------------------------------------------------------------
// Verifies:
//   1. Heightfield: heightAt sampling, determinism, custom functions.
//   2. Chunk mesh generation: vertex/triangle counts, index validity,
//      normals (finite differences), UVs, AABB.
//   3. LOD: resolution scaling per level, chunk counts at each LOD.
//   4. Culling integration: Culler + LODGroup select LOD by distance
//      and cull chunks outside the frustum.
//   5. TerrainRenderer: indexed draw path through the Null backend.
// ============================================================================

#include "ecs/Camera.h"
#include "ecs/Transform.h"
#include "rendering/Culling.h"
#include "rendering/Frustum.h"
#include "rendering/Terrain.h"
#include "rendering/TerrainRenderer.h"
#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_failures;                                                   \
            std::printf("FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg);     \
        }                                                                   \
    } while (0)

#define CHECK_NEAR(a, b, eps, msg)                                          \
    do {                                                                    \
        ++g_checks;                                                         \
        double d = std::abs(static_cast<double>(a) -                        \
                            static_cast<double>(b));                         \
        if (d > (eps)) {                                                    \
            ++g_failures;                                                   \
            std::printf("FAIL [%s:%d]: %s (got %f, want %f)\n", __FILE__,  \
                        __LINE__, msg, (double)(a), (double)(b));          \
        }                                                                   \
    } while (0)

using namespace fm;

// ---------------------------------------------------------------------------
// 1. Heightfield
// ---------------------------------------------------------------------------
static void testHeightfield() {
    std::printf("== Heightfield ==\n");

    TerrainConfig cfg;
    cfg.chunkSize = 16;
    cfg.worldSize = 100.0f;
    cfg.chunksX = 2;
    cfg.chunksZ = 2;
    cfg.height = TerrainConfig::defaultHeight(42);
    Terrain terrain(cfg);

    CHECK(terrain.valid(), "terrain valid");
    CHECK(terrain.chunkCountX() == 2 && terrain.chunkCountZ() == 2,
          "chunk grid 2x2");

    // Determinism: same position always samples the same height.
    float h1 = terrain.heightAt(30.0f, 40.0f);
    float h2 = terrain.heightAt(30.0f, 40.0f);
    CHECK(h1 == h2, "heightAt is deterministic");
    CHECK(h1 >= 0.0f && h1 <= cfg.amplitude, "height within amplitude");

    // Different positions give different heights (noise varies).
    float h3 = terrain.heightAt(30.0f, 120.0f);
    CHECK(h3 != h1, "height varies with position");

    // Different seed → different heightfield.
    TerrainConfig cfg2 = cfg;
    cfg2.height = TerrainConfig::defaultHeight(99);
    Terrain terrain2(cfg2);
    CHECK(terrain2.heightAt(30.0f, 40.0f) != h1,
          "different seed → different height");

    // Custom height function.
    TerrainConfig cfg3 = cfg;
    cfg3.height = [](float x, float z) { return x + z; };
    Terrain terrain3(cfg3);
    CHECK_NEAR(terrain3.heightAt(3.0f, 4.0f), 7.0f, 1e-5f,
               "custom height function");
    CHECK_NEAR(terrain3.heightAt(0.0f, 0.0f), 0.0f, 1e-5f,
               "custom height at origin");

    // Default (no height set) falls back to the default function.
    TerrainConfig cfg4 = cfg;
    cfg4.height = nullptr;
    Terrain terrain4(cfg4);
    CHECK(terrain4.heightAt(1.0f, 1.0f) == terrain.heightAt(1.0f, 1.0f),
          "null height falls back to default");
}

// ---------------------------------------------------------------------------
// 2. Chunk mesh generation
// ---------------------------------------------------------------------------
static void testChunkMesh() {
    std::printf("== Chunk Mesh ==\n");

    TerrainConfig cfg;
    cfg.chunkSize = 16;   // 16 cells → 17x17 vertices
    cfg.worldSize = 100.0f;
    cfg.chunksX = 2;
    cfg.chunksZ = 2;
    cfg.height = [](float x, float z) { return 5.0f; };  // flat plane
    Terrain terrain(cfg);

    TerrainChunk chunk = terrain.buildChunk(0, 0, 0);
    CHECK(chunk.gridX == 0 && chunk.gridZ == 0 && chunk.lod == 0,
          "chunk identity");
    CHECK(chunk.vertexCount() == 17 * 17, "vertex count = (res+1)^2");
    CHECK(chunk.indexCount() == 16 * 16 * 6, "index count = res^2 * 6");

    // Flat height → all vertices at y = 5, normals point straight up.
    bool flat = true;
    for (const Vertex& v : chunk.vertices) {
        if (std::abs(v.position.y - 5.0f) > 1e-5f)
            flat = false;
        if (std::abs(v.normal.y - 1.0f) > 1e-5f)
            flat = false;
    }
    CHECK(flat, "flat terrain: heights and up normals");

    // Positions span the chunk's world footprint.
    CHECK_NEAR(chunk.vertices[0].position.x, 0.0f, 1e-5f, "chunk origin x");
    CHECK_NEAR(chunk.vertices[0].position.z, 0.0f, 1e-5f, "chunk origin z");
    CHECK_NEAR(chunk.vertices[16].position.x, 100.0f, 1e-4f,
               "chunk far edge x");
    CHECK_NEAR(chunk.vertices[272].position.z, 100.0f, 1e-4f,
               "chunk far edge z");

    // UVs cover [0,1] and map grid indices to UV space.
    CHECK_NEAR(chunk.vertices[0].uv.x, 0.0f, 1e-5f, "uv origin x");
    CHECK_NEAR(chunk.vertices[16].uv.x, 1.0f, 1e-5f, "uv far x");
    CHECK_NEAR(chunk.vertices[272].uv.y, 1.0f, 1e-5f, "uv far y");

    // Indices reference valid vertices and form valid triangles.
    bool indicesOk = true;
    for (std::uint32_t idx : chunk.indices) {
        if (idx >= chunk.vertices.size())
            indicesOk = false;
    }
    CHECK(indicesOk, "all indices within vertex range");
    CHECK(chunk.indices.size() % 3 == 0, "indices are triangle groups");

    // AABB covers the chunk footprint.
    CHECK(chunk.bounds.isValid(), "chunk AABB valid");
    CHECK_NEAR(chunk.bounds.min.x, 0.0f, 1e-4f, "AABB min x");
    CHECK_NEAR(chunk.bounds.max.x, 100.0f, 1e-4f, "AABB max x");
    CHECK_NEAR(chunk.bounds.min.y, 5.0f, 1e-4f, "AABB min y");
    CHECK_NEAR(chunk.bounds.max.y, 5.0f, 1e-4f, "AABB max y (flat)");

    // Inclined plane: height = x → normals tilt toward -x.
    cfg.height = [](float x, float z) { return x * 0.5f; };
    Terrain sloped(cfg);
    TerrainChunk slopeChunk = sloped.buildChunk(0, 0, 0);
    // At the center, the surface gradient is (0.5, 0): the normal is
    // normalize(-0.5, 1, 0) ≈ (-0.447, 0.894, 0).
    const Vertex& center = slopeChunk.vertices[8 * 17 + 8];
    CHECK_NEAR(center.normal.x, -0.4472136f, 1e-4f, "slope: normal.x");
    CHECK_NEAR(center.normal.y, 0.8944272f, 1e-4f, "slope: normal.y");
    CHECK_NEAR(center.normal.length(), 1.0f, 1e-5f, "normal normalized");
    // Heights follow the plane: h = 0.5 * x.
    CHECK_NEAR(center.position.y, 0.5f * center.position.x, 1e-4f,
               "slope: vertex height matches plane");

    // Invalid chunk position → empty mesh.
    TerrainChunk bad = terrain.buildChunk(-1, 0, 0);
    CHECK(bad.vertices.empty(), "negative gridX → empty mesh");
    bad = terrain.buildChunk(0, 5, 0);
    CHECK(bad.vertices.empty(), "out-of-range gridZ → empty mesh");
}

// ---------------------------------------------------------------------------
// 3. LOD
// ---------------------------------------------------------------------------
static void testTerrainLOD() {
    std::printf("== Terrain LOD ==\n");

    TerrainConfig cfg;
    cfg.chunkSize = 32;
    cfg.worldSize = 100.0f;
    cfg.chunksX = 2;
    cfg.chunksZ = 2;
    cfg.height = [](float x, float z) { return 1.0f; };
    Terrain terrain(cfg);

    // Resolution scales: 32 >> lod.
    CHECK(terrain.resolutionForLOD(0) == 32, "LOD0 resolution");
    CHECK(terrain.resolutionForLOD(1) == 16, "LOD1 resolution");
    CHECK(terrain.resolutionForLOD(2) == 8, "LOD2 resolution");
    CHECK(terrain.resolutionForLOD(3) == 4, "LOD3 resolution");
    CHECK(terrain.resolutionForLOD(-1) == 32, "negative LOD clamps to 0");
    CHECK(terrain.resolutionForLOD(10) == 1, "deep LOD clamps to 1 cell");

    // Vertex counts shrink with LOD: (res+1)^2 per chunk.
    TerrainChunk lod0 = terrain.buildChunk(0, 0, 0);
    TerrainChunk lod1 = terrain.buildChunk(0, 0, 1);
    TerrainChunk lod2 = terrain.buildChunk(0, 0, 2);
    CHECK(lod0.vertexCount() == 33 * 33, "LOD0 vertex count");
    CHECK(lod1.vertexCount() == 17 * 17, "LOD1 vertex count");
    CHECK(lod2.vertexCount() == 9 * 9, "LOD2 vertex count");
    CHECK(lod1.vertexCount() < lod0.vertexCount(),
          "LOD1 has fewer vertices than LOD0");
    CHECK(lod2.vertexCount() < lod1.vertexCount(),
          "LOD2 has fewer vertices than LOD1");

    // Triangle counts scale with the square of the resolution.
    CHECK(lod0.indexCount() == 32 * 32 * 6, "LOD0 triangle count");
    CHECK(lod1.indexCount() == 16 * 16 * 6, "LOD1 triangle count");

    // Chunks still cover the same world footprint at every LOD.
    CHECK_NEAR(lod0.bounds.max.x, 100.0f, 1e-4f, "LOD0 footprint x");
    CHECK_NEAR(lod1.bounds.max.x, 100.0f, 1e-4f, "LOD1 footprint x");
    CHECK_NEAR(lod2.bounds.max.x, 100.0f, 1e-4f, "LOD2 footprint x");

    // buildAllChunks produces one chunk per grid cell.
    std::vector<TerrainChunk> all = terrain.buildAllChunks(0);
    CHECK(all.size() == 4, "buildAllChunks: 4 chunks for 2x2 grid");
    CHECK(all[0].gridX == 0 && all[0].gridZ == 0, "chunk order (0,0) first");
    CHECK(all[3].gridX == 1 && all[3].gridZ == 1, "chunk order (1,1) last");
}

// ---------------------------------------------------------------------------
// 4. Culling + LOD integration (18d Culler)
// ---------------------------------------------------------------------------
static void testCullingIntegration() {
    std::printf("== Culling + LOD ==\n");

    TerrainConfig cfg;
    cfg.chunkSize = 8;
    cfg.worldSize = 100.0f;
    cfg.chunksX = 3;
    cfg.chunksZ = 3;
    cfg.height = [](float x, float z) { return 0.0f; };
    Terrain terrain(cfg);

    // LODGroup: 3 levels with distance thresholds. Chunk distances
    // from the overhead camera range ~200 (center) to ~245 (corners).
    LODGroup group;
    group.add(250.0f, 0);   // LOD 0: nearest
    group.add(300.0f, 1);   // LOD 1: middle
    group.add(10000.0f, 2); // LOD 2: far

    // Build cull items for every chunk: AABB, distance, lodGroup.
    Vec3 camPos(150.0f, 200.0f, 150.0f);
    Vec3 camTarget(150.0f, 0.0f, 150.0f);  // looking down at the terrain
    std::vector<CullItem> items;
    terrain.forEachChunkGrid([&](int gx, int gz) {
        TerrainChunk chunk = terrain.buildChunk(gx, gz, 0);
        CullItem item;
        item.bounds = chunk.bounds;
        Vec3 c = chunk.bounds.center();
        item.distance = (c - camPos).length();
        item.lodGroup = 0;
        items.push_back(item);
    });
    CHECK(items.size() == 9, "9 cull items");

    // Perspective camera looking down at the terrain from above;
    // fov 90° from height 200 covers the whole 300x300 terrain.
    Camera cam;
    cam.mode = Camera::Mode::LookAt;
    cam.fovY = 90.0f * 0.01745329252f;
    cam.aspect = 1.0f;
    cam.near = 1.0f;
    cam.far = 10000.0f;
    cam.target = camTarget;
    // Looking straight down: up must not be parallel to the view axis.
    cam.up = Vec3(1.0f, 0.0f, 0.0f);
    Transform t;
    t.position = camPos;
    Mat4 vp = cam.viewProjection(t);

    Frustum frustum;
    frustum.extractFromViewProjection(vp);

    Culler culler;
    CullResult result = culler.cull(frustum, items, {group});

    CHECK(result.totalCount == 9, "cull total count");
    CHECK(result.culledCount == 0, "all chunks inside frustum");
    CHECK(result.visible.size() == 9, "all chunks visible");

    // LOD selection by distance: the center chunk (distance ~200,
    // within the 250 threshold) → LOD 0.
    bool foundCenter = false;
    for (const CullItem& item : result.visible) {
        Vec3 c = item.bounds.center();
        if (std::abs(c.x - 150.0f) < 1.0f && std::abs(c.z - 150.0f) < 1.0f) {
            foundCenter = true;
            CHECK(item.lod == 0, "nearest chunk → LOD 0");
        }
    }
    CHECK(foundCenter, "center chunk found");

    // A far camera (5000 units up) → chunks get the last LOD.
    Vec3 farEye(150.0f, 5000.0f, 150.0f);
    cam.far = 100000.0f;
    cam.up = Vec3(1.0f, 0.0f, 0.0f);
    Transform farT;
    farT.position = farEye;
    Frustum farFrustum;
    farFrustum.extractFromViewProjection(cam.viewProjection(farT));
    cam.far = 10000.0f;

    std::vector<CullItem> farItems = items;
    for (CullItem& item : farItems) {
        Vec3 c = item.bounds.center();
        item.distance = (c - farEye).length();
    }
    CullResult farResult = culler.cull(farFrustum, farItems, {group});
    bool allFarLOD = true;
    for (const CullItem& item : farResult.visible) {
        if (item.lod != 2)
            allFarLOD = false;
    }
    CHECK(farResult.visible.size() == 9, "far camera sees all chunks");
    CHECK(allFarLOD, "far chunks → last LOD");

    // A camera looking away from the terrain (in +Z, terrain is at
    // z < 5000 behind it) culls every chunk.
    Vec3 awayEye(150.0f, 200.0f, 5000.0f);
    Vec3 awayTarget(150.0f, 0.0f, 6000.0f);
    cam.target = awayTarget;
    cam.up = Vec3(0.0f, 1.0f, 0.0f);
    Transform behind;
    behind.position = awayEye;
    Frustum behindFrustum;
    behindFrustum.extractFromViewProjection(cam.viewProjection(behind));
    cam.target = camTarget;
    cam.up = Vec3(1.0f, 0.0f, 0.0f);

    std::vector<CullItem> behindItems = items;
    for (CullItem& item : behindItems) {
        Vec3 c = item.bounds.center();
        item.distance = (c - awayEye).length();
    }
    CullResult behindResult = culler.cull(behindFrustum, behindItems, {group});
    CHECK(behindResult.visible.empty(),
          "chunks behind camera are culled");
    CHECK(behindResult.culledCount == 9, "all 9 chunks culled");
}

// ---------------------------------------------------------------------------
// 5. TerrainRenderer (Null backend draw path)
// ---------------------------------------------------------------------------
static void testTerrainRenderer() {
    std::printf("== TerrainRenderer ==\n");

    nullrhi::NullBackend device;

    TerrainConfig cfg;
    cfg.chunkSize = 8;
    cfg.worldSize = 50.0f;
    cfg.chunksX = 2;
    cfg.chunksZ = 2;
    cfg.height = [](float x, float z) { return 2.0f; };
    Terrain terrain(cfg);

    std::vector<TerrainChunk> chunks = terrain.buildAllChunks(1);
    CHECK(chunks.size() == 4, "4 chunks for render");

    std::unique_ptr<RHIPipeline> pipeline = device.createPipeline();
    CHECK(pipeline != nullptr, "pipeline created");

    TerrainDrawItem item;
    item.chunks = &chunks;
    item.pipeline = pipeline.get();

    std::unique_ptr<RHICommandList> cmd = device.createCommandList();
    CHECK(cmd != nullptr, "command list created");
    cmd->begin();

    TerrainRenderer renderer(device);
    renderer.render(*cmd, item, Mat4::identity());

    cmd->end();

    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    CHECK(nullCmd != nullptr, "command list is NullCommandList");
    CHECK(nullCmd->draws.size() == 4, "one draw per chunk");
    CHECK(nullCmd->draws[0].indexed, "chunk draws are indexed");
    // Each chunk at LOD1 with chunkSize 8 → res 4 → 4*4*6 = 96 indices.
    const std::uint32_t expectedIndices =
        static_cast<std::uint32_t>(chunks[0].indexCount());
    CHECK(expectedIndices == 4 * 4 * 6, "LOD1 chunk has 96 indices");
    CHECK(nullCmd->draws[0].count == expectedIndices,
          "draw records the chunk's index count");
    CHECK(nullCmd->draws[3].count == expectedIndices,
          "all chunks draw their full index set");

    // Empty chunk list → no draws.
    std::vector<TerrainChunk> none;
    TerrainDrawItem emptyItem = item;
    emptyItem.chunks = &none;
    std::unique_ptr<RHICommandList> cmd2 = device.createCommandList();
    cmd2->begin();
    renderer.render(*cmd2, emptyItem, Mat4::identity());
    cmd2->end();
    auto* nullCmd2 = dynamic_cast<nullrhi::NullCommandList*>(cmd2.get());
    CHECK(nullCmd2->draws.empty(), "empty chunk list → no draws");

    // No pipeline → no draws.
    TerrainDrawItem noPipeline = item;
    noPipeline.pipeline = nullptr;
    std::unique_ptr<RHICommandList> cmd3 = device.createCommandList();
    cmd3->begin();
    renderer.render(*cmd3, noPipeline, Mat4::identity());
    cmd3->end();
    auto* nullCmd3 = dynamic_cast<nullrhi::NullCommandList*>(cmd3.get());
    CHECK(nullCmd3->draws.empty(), "missing pipeline → no draws");
}

int main() {
    testHeightfield();
    testChunkMesh();
    testTerrainLOD();
    testCullingIntegration();
    testTerrainRenderer();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("ALL TERRAIN TESTS PASSED\n");
        return 0;
    }
    std::printf("TERRAIN TESTS FAILED\n");
    return 1;
}
