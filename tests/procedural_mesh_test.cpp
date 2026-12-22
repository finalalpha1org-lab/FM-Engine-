// ============================================================================
// Option K: Procedural Mesh Generation — Tests
// ============================================================================

#include "rendering/ProceduralMesh.h"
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

int main() {
    ProceduralMeshConfig cfg;
    cfg.noiseSeed = 42;
    cfg.smoothNormals = true;
    cfg.generateUVs = true;

    ProceduralMesh gen(cfg);

    // ---- ValueNoise ----
    ValueNoise noise(12345);

    // Noise is deterministic.
    float n1 = noise.noise2D(1.5f, 2.5f);
    float n2 = noise.noise2D(1.5f, 2.5f);
    CHECK(n1 == n2);
    CHECK(n1 >= 0.0f && n1 <= 1.0f);

    // FBM is in [0, 1].
    float fbm = noise.fbm2D(1.0f, 2.0f, 4, 0.5f, 2.0f);
    CHECK(fbm >= 0.0f && fbm <= 1.0f);

    // Different seeds produce different noise.
    ValueNoise noise2(99999);
    float n3 = noise2.noise2D(1.5f, 2.5f);
    CHECK(n3 != n1);

    // Smoothstep.
    CHECK(std::abs(ValueNoise::smoothstep(0.0f) - 0.0f) < 1e-5f);
    CHECK(std::abs(ValueNoise::smoothstep(0.5f) - 0.5f) < 1e-5f);
    CHECK(std::abs(ValueNoise::smoothstep(1.0f) - 1.0f) < 1e-5f);

    // ---- Triangulation: ear clipping ----
    // Triangulate a square.
    std::vector<Vec2> square = {
        Vec2(0, 0), Vec2(1, 0), Vec2(1, 1), Vec2(0, 1)
    };
    auto tris = gen.triangulatePolygon(square);
    CHECK(tris.size() == 6);  // 2 triangles.
    CHECK(tris.size() % 3 == 0);

    // Triangulate a pentagon.
    std::vector<Vec2> pentagon;
    for (int i = 0; i < 5; ++i) {
        float angle = static_cast<float>(i) / 5 * 2.0f * static_cast<float>(M_PI);
        pentagon.push_back(Vec2(std::cos(angle), std::sin(angle)));
    }
    auto pentTris = gen.triangulatePolygon(pentagon);
    CHECK(pentTris.size() == 9);  // 3 triangles for a pentagon.

    // Triangulate a triangle.
    std::vector<Vec2> tri = {Vec2(0,0), Vec2(1,0), Vec2(0,1)};
    auto triTris = gen.triangulatePolygon(tri);
    CHECK(triTris.size() == 3);

    // Triangulate empty / degenerate.
    CHECK(gen.triangulatePolygon({}).empty());
    CHECK(gen.triangulatePolygon({Vec2(0,0), Vec2(1,0)}).empty());

    // Point in triangle.
    CHECK(ProceduralMesh::pointInTriangle(Vec2(0.25f, 0.25f),
                                          Vec2(0,0), Vec2(1,0), Vec2(0,1)));
    CHECK(!ProceduralMesh::pointInTriangle(Vec2(1.5f, 0.5f),
                                           Vec2(0,0), Vec2(1,0), Vec2(0,1)));

    // ---- Grid mesh ----
    Mesh grid = gen.generateGrid(10.0f, 10.0f, 4, 4);
    CHECK(grid.vertexCount() == 25);  // 5x5 grid.
    CHECK(grid.triangleCount() == 32);  // 4x4x2.
    CHECK(grid.positions.size() == 25);
    grid.computeBounds();
    CHECK(std::abs(grid.bounds.min.x - (-5.0f)) < 1e-5f);
    CHECK(std::abs(grid.bounds.max.x - 5.0f) < 1e-5f);
    CHECK(std::abs(grid.bounds.min.z - (-5.0f)) < 1e-5f);
    CHECK(std::abs(grid.bounds.max.z - 5.0f) < 1e-5f);

    // Grid with displacement.
    auto disp = [](float x, float z) { return std::sin(x) * std::cos(z); };
    Mesh gridDisp = gen.generateGrid(10.0f, 10.0f, 4, 4, disp);
    CHECK(gridDisp.vertexCount() == 25);
    // Center vertex should have y = sin(0)*cos(0) = 0.
    int centerIdx = 2 * 5 + 2;  // (2,2) in a 5x5 grid.
    CHECK(std::abs(gridDisp.positions[centerIdx].y) < 1e-5f);
    // Corner vertex: x=-5, z=-5, y = sin(-5)*cos(-5).
    int cornerIdx = 0;
    float expectedY = std::sin(-5.0f) * std::cos(-5.0f);
    CHECK(std::abs(gridDisp.positions[cornerIdx].y - expectedY) < 1e-5f);

    // ---- Box mesh ----
    Mesh box = gen.generateBox(Vec3(2, 4, 6));
    CHECK(box.vertexCount() == 8);
    CHECK(box.triangleCount() == 12);  // 6 faces * 2 tris.
    box.computeBounds();
    CHECK(std::abs(box.bounds.min.x - (-1.0f)) < 1e-5f);
    CHECK(std::abs(box.bounds.max.x - 1.0f) < 1e-5f);
    CHECK(std::abs(box.bounds.min.y - (-2.0f)) < 1e-5f);
    CHECK(std::abs(box.bounds.max.y - 2.0f) < 1e-5f);
    CHECK(std::abs(box.bounds.min.z - (-3.0f)) < 1e-5f);
    CHECK(std::abs(box.bounds.max.z - 3.0f) < 1e-5f);

    // ---- Sphere mesh ----
    Mesh sphere = gen.generateSphere(1.0f, 8, 12);
    CHECK(sphere.vertexCount() == 9 * 13);  // 9 rows * 13 cols.
    CHECK(sphere.triangleCount() == 8 * 12 * 2);  // 8*12 quads * 2.
    sphere.computeBounds();
    // Bounding box should be roughly [-1, 1] in all axes.
    CHECK(std::abs(sphere.bounds.min.x - (-1.0f)) < 0.1f);
    CHECK(std::abs(sphere.bounds.max.x - 1.0f) < 0.1f);
    CHECK(std::abs(sphere.bounds.min.y - (-1.0f)) < 0.1f);
    CHECK(std::abs(sphere.bounds.max.y - 1.0f) < 0.1f);

    // ---- Cylinder mesh ----
    Mesh cyl = gen.generateCylinder(1.0f, 1.0f, 2.0f, 8);
    CHECK(cyl.vertexCount() == 1 + 9 + 1 + 9);  // 2 centers + 9+9 ring verts.
    CHECK(cyl.triangleCount() > 0);
    cyl.computeBounds();
    CHECK(std::abs(cyl.bounds.min.y - (-1.0f)) < 1e-5f);
    CHECK(std::abs(cyl.bounds.max.y - 1.0f) < 1e-5f);

    // ---- Torus mesh ----
    Mesh torus = gen.generateTorus(2.0f, 0.5f, 8, 6);
    CHECK(torus.vertexCount() == 9 * 7);  // 9 major * 7 minor.
    CHECK(torus.triangleCount() == 8 * 6 * 2);
    torus.computeBounds();
    CHECK(torus.bounds.min.x < -2.0f);
    CHECK(torus.bounds.max.x > 2.0f);

    // ---- Extrusion ----
    // Extrude a square into a 3D block.
    std::vector<Vec2> sq = {Vec2(-1,-1), Vec2(1,-1), Vec2(1,1), Vec2(-1,1)};
    Mesh extruded = gen.extrude2D(sq, 2.0f);
    // 4 bottom + 4 top = 8 vertices.
    CHECK(extruded.vertexCount() == 8);
    // 2 tris (bottom) + 2 tris (top) + 4 quads * 2 (sides) = 12 tris.
    CHECK(extruded.triangleCount() == 12);
    extruded.computeBounds();
    CHECK(std::abs(extruded.bounds.min.z) < 1e-5f);
    CHECK(std::abs(extruded.bounds.max.z - 2.0f) < 1e-5f);

    // Extrude a triangle.
    std::vector<Vec2> triPoly = {Vec2(0,0), Vec2(2,0), Vec2(1,2)};
    Mesh extrudedTri = gen.extrude2D(triPoly, 1.0f);
    CHECK(extrudedTri.vertexCount() == 6);
    CHECK(extrudedTri.triangleCount() == 8);

    // ---- Noise displacement ----
    Mesh displaced = gen.generateGrid(10.0f, 10.0f, 10, 10);
    float originalY = displaced.positions[0].y;
    gen.displaceWithNoise(displaced, 2.0f, 1.0f, 4);
    // Some vertices should have been displaced (Y changed).
    bool someDisplaced = false;
    for (const auto& p : displaced.positions) {
        if (std::abs(p.y - originalY) > 1e-5f) {
            someDisplaced = true;
            break;
        }
    }
    CHECK(someDisplaced);

    // ---- Terrain generation ----
    Mesh terrain = gen.generateTerrain(100.0f, 100.0f, 20, 20);
    CHECK(terrain.vertexCount() == 21 * 21);
    CHECK(terrain.triangleCount() == 20 * 20 * 2);
    terrain.computeBounds();
    // Terrain should have variation in Y (noise).
    float minY = terrain.bounds.min.y;
    float maxY = terrain.bounds.max.y;
    CHECK(maxY > minY);  // Non-flat terrain.

    // Terrain with custom height function.
    auto flatHeight = [](float, float) { return 5.0f; };
    Mesh flatTerrain = gen.generateTerrain(10.0f, 10.0f, 4, 4, flatHeight);
    flatTerrain.computeBounds();
    CHECK(std::abs(flatTerrain.bounds.min.y - 5.0f) < 1e-5f);
    CHECK(std::abs(flatTerrain.bounds.max.y - 5.0f) < 1e-5f);

    // ---- LOD generation ----
    LODGenerator lodGen(cfg);

    // Generate LOD levels from the terrain.
    auto lodLevels = lodGen.generateLevels(terrain, 3, 50);
    CHECK(lodLevels.size() == 3);
    CHECK(lodLevels[0].level == 0);
    CHECK(lodLevels[0].triangleCount == terrain.triangleCount());
    CHECK(lodLevels[1].level == 1);
    CHECK(lodLevels[2].level == 2);

    // Lower LOD levels should have fewer triangles.
    CHECK(lodLevels[2].triangleCount <= lodLevels[1].triangleCount);
    CHECK(lodLevels[1].triangleCount <= lodLevels[0].triangleCount);

    // LOD thresholds should decrease for lower levels.
    CHECK(lodLevels[0].screenSizeThreshold > lodLevels[1].screenSizeThreshold);
    CHECK(lodLevels[1].screenSizeThreshold > lodLevels[2].screenSizeThreshold);

    // Select LOD based on screen size.
    int selectedLod = LODGenerator::selectLODLevel(lodLevels, 1.0f);
    CHECK(selectedLod == 0);  // Full screen = highest detail.

    selectedLod = LODGenerator::selectLODLevel(lodLevels, 0.0f);
    CHECK(selectedLod == 2);  // Below all thresholds = lowest detail.

    selectedLod = LODGenerator::selectLODLevel(lodLevels, 0.5f);
    CHECK(selectedLod >= 0 && selectedLod <= 2);

    // LOD with 1 level.
    auto lod1 = lodGen.generateLevels(terrain, 1);
    CHECK(lod1.size() == 1);
    CHECK(lod1[0].level == 0);

    // ---- Determinism ----
    // Same seed → same mesh.
    ProceduralMesh genA(cfg);
    ProceduralMesh genB(cfg);
    Mesh meshA = genA.generateSphere(1.0f, 8, 8);
    Mesh meshB = genB.generateSphere(1.0f, 8, 8);
    CHECK(meshA.vertexCount() == meshB.vertexCount());
    CHECK(meshA.triangleCount() == meshB.triangleCount());
    for (std::size_t i = 0; i < meshA.positions.size(); ++i) {
        if (std::abs(meshA.positions[i].x - meshB.positions[i].x) > 1e-5f) {
            CHECK(false);
            break;
        }
    }

    // ---- UV generation ----
    ProceduralMeshConfig uvCfg;
    uvCfg.generateUVs = true;
    uvCfg.smoothNormals = false;
    ProceduralMesh uvGen(uvCfg);
    Mesh uvMesh = uvGen.generateGrid(10.0f, 10.0f, 2, 2);
    CHECK(uvMesh.uvs.size() == uvMesh.vertexCount());

    ProceduralMeshConfig noUvCfg;
    noUvCfg.generateUVs = false;
    noUvCfg.smoothNormals = false;
    ProceduralMesh noUvGen(noUvCfg);
    Mesh noUvMesh = noUvGen.generateGrid(10.0f, 10.0f, 2, 2);
    CHECK(noUvMesh.uvs.empty());

    std::printf("\n=== Option K: Procedural Mesh Generation ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
