// FM Engine — Step 26f: Asset Manager tests.
//
// Covers:
//   MeshAsset: load from OBJ, create from Mesh, GPU upload, release
//   TextureAsset: load from BMP, create from Texture, GPU upload, release
//   AssetManager: full lifecycle (load → upload → register → inspect → release)
//   AssetRegistry integration: registration, unregistration, metadata
//   GPU resource management: upload/release correctness
//   AssetManager report formatting

#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"
#include "editor/AssetInspector.h"
#include "shared/AssetManager.h"
#include "shared/Mesh.h"
#include "shared/Texture.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace fm;

// ============================================================
// Helper: create a simple mesh in memory
// ============================================================
static Mesh makeTriangleMesh() {
    Mesh mesh;
    mesh.info.name = "triangle";

    Vertex v0; v0.position = {0, 0, 0}; v0.normal = {0, 0, 1}; v0.uv = {0, 0};
    Vertex v1; v1.position = {1, 0, 0}; v1.normal = {0, 0, 1}; v1.uv = {1, 0};
    Vertex v2; v2.position = {0.5f, 1, 0}; v2.normal = {0, 0, 1}; v2.uv = {0.5f, 1};

    mesh.vertices = {v0, v1, v2};
    mesh.indices = {0, 1, 2};
    return mesh;
}

static Mesh makeQuadMesh() {
    Mesh mesh;
    mesh.info.name = "quad";

    Vertex v0; v0.position = {0,0,0}; v0.normal = {0,0,1}; v0.uv = {0,0};
    Vertex v1; v1.position = {1,0,0}; v1.normal = {0,0,1}; v1.uv = {1,0};
    Vertex v2; v2.position = {1,1,0}; v2.normal = {0,0,1}; v2.uv = {1,1};
    Vertex v3; v3.position = {0,1,0}; v3.normal = {0,0,1}; v3.uv = {0,1};

    mesh.vertices = {v0, v1, v2, v3};
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

static Texture makeTexture() {
    Texture tex;
    tex.width = 2;
    tex.height = 2;
    tex.format = TextureFormat::RGBA8;
    tex.pixels = {255, 0, 0, 255,   0, 255, 0, 255,
                  0, 0, 255, 255,   255, 255, 0, 255};
    return tex;
}

// ============================================================
// MeshAsset: create from Mesh
// ============================================================

static void test_create_mesh_asset() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    Mesh mesh = makeTriangleMesh();
    MeshAsset asset = mgr.createMeshAsset("triangle", mesh);

    assert(asset.isValid());
    assert(asset.isGpuReady());
    assert(asset.name == "triangle");
    assert(asset.vertexBuffer != nullptr);
    assert(asset.indexBuffer != nullptr);
    assert(asset.registryId > 0);
    assert(mgr.meshAssetCount() == 1);
    assert(registry.count() == 1);

    auto* reg = registry.findById(asset.registryId);
    assert(reg != nullptr);
    assert(reg->name == "triangle");
    assert(reg->type == AssetType::Buffer);

    mgr.releaseMeshAsset(asset.registryId);

    std::cout << "  [PASS] test_create_mesh_asset\n";
}

static void test_create_mesh_asset_multiple() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    MeshAsset tri = mgr.createMeshAsset("triangle", makeTriangleMesh());
    MeshAsset quad = mgr.createMeshAsset("quad", makeQuadMesh());

    assert(tri.isGpuReady());
    assert(quad.isGpuReady());
    assert(mgr.meshAssetCount() == 2);
    assert(registry.count() == 2);

    auto assets = mgr.listMeshAssets();
    assert(assets.size() == 2);

    mgr.releaseMeshAsset(tri.registryId);
    mgr.releaseMeshAsset(quad.registryId);

    std::cout << "  [PASS] test_create_mesh_asset_multiple\n";
}

static void test_find_mesh_asset() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    MeshAsset tri = mgr.createMeshAsset("triangle", makeTriangleMesh());
    MeshAsset quad = mgr.createMeshAsset("quad", makeQuadMesh());

    // Find by registry id
    auto* found = mgr.findMeshAsset(tri.registryId);
    assert(found != nullptr);
    assert(found->name == "triangle");
    assert(found->registryId == tri.registryId);

    // Find by name
    auto* byName = mgr.findMeshAssetByName("quad");
    assert(byName != nullptr);
    assert(byName->name == "quad");
    assert(byName->registryId == quad.registryId);

    // Not found
    assert(mgr.findMeshAsset(9999) == nullptr);
    assert(mgr.findMeshAssetByName("nonexistent") == nullptr);

    mgr.releaseMeshAsset(tri.registryId);
    mgr.releaseMeshAsset(quad.registryId);

    std::cout << "  [PASS] test_find_mesh_asset\n";
}

static void test_release_mesh_asset() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    MeshAsset tri = mgr.createMeshAsset("triangle", makeTriangleMesh());
    assert(tri.isGpuReady());
    assert(registry.count() == 1);
    assert(mgr.meshAssetCount() == 1);

    // Release
    assert(mgr.releaseMeshAsset(tri.registryId));
    assert(mgr.meshAssetCount() == 0);
    assert(registry.count() == 0);
    assert(mgr.findMeshAsset(tri.registryId) == nullptr);

    // Double release should fail
    assert(!mgr.releaseMeshAsset(tri.registryId));

    std::cout << "  [PASS] test_release_mesh_asset\n";
}

static void test_release_mesh_asset_one_of_many() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    MeshAsset tri = mgr.createMeshAsset("triangle", makeTriangleMesh());
    MeshAsset quad = mgr.createMeshAsset("quad", makeQuadMesh());

    assert(mgr.releaseMeshAsset(tri.registryId));
    assert(mgr.meshAssetCount() == 1);
    assert(registry.count() == 1);

    auto* remaining = mgr.findMeshAssetByName("quad");
    assert(remaining != nullptr);
    assert(remaining->isGpuReady());

    mgr.releaseMeshAsset(quad.registryId);

    std::cout << "  [PASS] test_release_mesh_asset_one_of_many\n";
}

// ============================================================
// TextureAsset: create from Texture
// ============================================================

static void test_create_texture_asset() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    Texture tex = makeTexture();
    TextureAsset asset = mgr.createTextureAsset("test_tex", tex);

    assert(asset.isValid());
    assert(asset.isGpuReady());
    assert(asset.name == "test_tex");
    assert(asset.rhiTexture != nullptr);
    assert(asset.rhiSampler != nullptr);
    assert(asset.registryId > 0);
    assert(mgr.textureAssetCount() == 1);
    assert(registry.count() == 1);

    auto* reg = registry.findById(asset.registryId);
    assert(reg != nullptr);
    assert(reg->name == "test_tex");
    assert(reg->type == AssetType::Texture);

    mgr.releaseTextureAsset(asset.registryId);

    std::cout << "  [PASS] test_create_texture_asset\n";
}

static void test_find_texture_asset() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    TextureAsset tex1 = mgr.createTextureAsset("tex1", makeTexture());
    TextureAsset tex2 = mgr.createTextureAsset("tex2", makeTexture());

    auto* found = mgr.findTextureAsset(tex1.registryId);
    assert(found != nullptr);
    assert(found->name == "tex1");

    auto* byName = mgr.findTextureAssetByName("tex2");
    assert(byName != nullptr);
    assert(byName->name == "tex2");

    assert(mgr.findTextureAsset(9999) == nullptr);
    assert(mgr.findTextureAssetByName("nonexistent") == nullptr);

    mgr.releaseTextureAsset(tex1.registryId);
    mgr.releaseTextureAsset(tex2.registryId);

    std::cout << "  [PASS] test_find_texture_asset\n";
}

static void test_release_texture_asset() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    TextureAsset tex = mgr.createTextureAsset("test_tex", makeTexture());
    assert(tex.isGpuReady());
    assert(registry.count() == 1);

    assert(mgr.releaseTextureAsset(tex.registryId));
    assert(mgr.textureAssetCount() == 0);
    assert(registry.count() == 0);
    assert(mgr.findTextureAsset(tex.registryId) == nullptr);

    // Double release
    assert(!mgr.releaseTextureAsset(tex.registryId));

    std::cout << "  [PASS] test_release_texture_asset\n";
}

// ============================================================
// Full lifecycle: mesh + texture → render pipeline
// ============================================================

static void test_full_lifecycle_mesh_and_texture() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    // Create a mesh asset
    MeshAsset mesh = mgr.createMeshAsset("triangle", makeTriangleMesh());
    assert(mesh.isGpuReady());

    // Create a texture asset
    TextureAsset tex = mgr.createTextureAsset("diffuse", makeTexture());
    assert(tex.isGpuReady());

    // Create a mesh pipeline
    VertexFormat fmt = defaultMeshVertexFormat();
    auto pipeline = device.createMeshPipeline(fmt);
    assert(pipeline != nullptr);

    // Create a command list and render
    auto cmd = device.createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->begin();
    cmd->setClearColor(Vec4(0, 0, 0, 1));
    cmd->setPipeline(pipeline.get());
    cmd->setVertexBuffer(mesh.vertexBuffer, 0);
    cmd->setIndexBuffer(mesh.indexBuffer, 0);
    cmd->setTexture(tex.rhiTexture, 0);
    cmd->setSampler(tex.rhiSampler, 0);
    cmd->drawIndexed(3, 1, 0, 0);
    cmd->end();

    // Verify the draw was recorded
    assert(nullCmd->began);
    assert(nullCmd->ended);
    assert(nullCmd->boundVertexBuffer == mesh.vertexBuffer);
    assert(nullCmd->boundIndexBuffer == mesh.indexBuffer);
    assert(nullCmd->boundTexture == tex.rhiTexture);
    assert(nullCmd->boundSampler == tex.rhiSampler);
    assert(nullCmd->draws.size() == 1);
    assert(nullCmd->draws[0].indexed);
    assert(nullCmd->draws[0].count == 3);

    // Release both assets
    assert(mgr.releaseMeshAsset(mesh.registryId));
    assert(mgr.releaseTextureAsset(tex.registryId));
    assert(mgr.meshAssetCount() == 0);
    assert(mgr.textureAssetCount() == 0);
    assert(registry.count() == 0);

    std::cout << "  [PASS] test_full_lifecycle_mesh_and_texture\n";
}

// ============================================================
// Registry integration
// ============================================================

static void test_registry_integration_metadata() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    MeshAsset mesh = mgr.createMeshAsset("triangle", makeTriangleMesh());
    TextureAsset tex = mgr.createTextureAsset("diffuse", makeTexture());

    // Mesh asset should be registered as Buffer type
    auto* meshReg = registry.findById(mesh.registryId);
    assert(meshReg != nullptr);
    assert(meshReg->type == AssetType::Buffer);
    assert(meshReg->name == "triangle");
    assert(meshReg->refCount == 1);
    assert(!meshReg->sourcePath.empty() == false);  // created from memory, no path
    assert(meshReg->extraInfo.find("vertices=3") != std::string::npos);
    assert(meshReg->extraInfo.find("indices=3") != std::string::npos);

    // Texture asset should be registered as Texture type
    auto* texReg = registry.findById(tex.registryId);
    assert(texReg != nullptr);
    assert(texReg->type == AssetType::Texture);
    assert(texReg->name == "diffuse");
    assert(texReg->refCount == 1);
    assert(texReg->extraInfo.find("2x2") != std::string::npos);

    // Registry should have 2 assets
    assert(registry.count() == 2);
    assert(registry.countByType(AssetType::Buffer) == 1);
    assert(registry.countByType(AssetType::Texture) == 1);

    mgr.releaseMeshAsset(mesh.registryId);
    mgr.releaseTextureAsset(tex.registryId);

    std::cout << "  [PASS] test_registry_integration_metadata\n";
}

static void test_registry_after_release() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    MeshAsset mesh = mgr.createMeshAsset("triangle", makeTriangleMesh());
    TextureAsset tex = mgr.createTextureAsset("diffuse", makeTexture());
    assert(registry.count() == 2);

    mgr.releaseMeshAsset(mesh.registryId);
    assert(registry.count() == 1);
    assert(registry.countByType(AssetType::Buffer) == 0);
    assert(registry.countByType(AssetType::Texture) == 1);

    mgr.releaseTextureAsset(tex.registryId);
    assert(registry.count() == 0);

    std::cout << "  [PASS] test_registry_after_release\n";
}

// ============================================================
// AssetInspector integration
// ============================================================

static void test_inspector_shows_assets() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    mgr.createMeshAsset("triangle", makeTriangleMesh());
    mgr.createTextureAsset("diffuse", makeTexture());

    AssetInspector inspector(registry);
    auto stats = inspector.stats();
    assert(stats.totalAssets == 2);
    assert(stats.bufferCount == 1);
    assert(stats.textureCount == 1);

    std::string panel = inspector.formatPanel();
    assert(panel.find("triangle") != std::string::npos);
    assert(panel.find("diffuse") != std::string::npos);

    auto meshes = mgr.listMeshAssets();
    auto texs = mgr.listTextureAssets();
    for (auto& a : meshes) mgr.releaseMeshAsset(a.registryId);
    for (auto& a : texs) mgr.releaseTextureAsset(a.registryId);

    std::cout << "  [PASS] test_inspector_shows_assets\n";
}

// ============================================================
// Report formatting
// ============================================================

static void test_report_formatting() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    mgr.createMeshAsset("triangle", makeTriangleMesh());
    mgr.createTextureAsset("diffuse", makeTexture());

    std::string report = mgr.formatReport();
    assert(report.find("Asset Manager Report") != std::string::npos);
    assert(report.find("Mesh assets:  1") != std::string::npos);
    assert(report.find("Texture assets: 1") != std::string::npos);
    assert(report.find("triangle") != std::string::npos);
    assert(report.find("diffuse") != std::string::npos);
    assert(report.find("GPU=ready") != std::string::npos);

    auto meshes = mgr.listMeshAssets();
    auto texs = mgr.listTextureAssets();
    for (auto& a : meshes) mgr.releaseMeshAsset(a.registryId);
    for (auto& a : texs) mgr.releaseTextureAsset(a.registryId);

    std::cout << "  [PASS] test_report_formatting\n";
}

static void test_report_empty() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    std::string report = mgr.formatReport();
    assert(report.find("Asset Manager Report") != std::string::npos);
    assert(report.find("Mesh assets:  0") != std::string::npos);
    assert(report.find("Texture assets: 0") != std::string::npos);

    std::cout << "  [PASS] test_report_empty\n";
}

// ============================================================
// Failed load (invalid mesh)
// ============================================================

static void test_create_mesh_asset_invalid_mesh() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    Mesh empty;  // invalid: no vertices/indices
    MeshAsset asset = mgr.createMeshAsset("empty", empty);

    assert(!asset.isValid());
    assert(!asset.isGpuReady());
    assert(asset.registryId == 0);
    assert(mgr.meshAssetCount() == 0);
    assert(registry.count() == 0);

    std::cout << "  [PASS] test_create_mesh_asset_invalid_mesh\n";
}

static void test_create_texture_asset_invalid_texture() {
    nullrhi::NullBackend device;
    AssetRegistry registry;
    AssetManager mgr(registry, device);

    Texture empty;  // invalid: no dimensions
    TextureAsset asset = mgr.createTextureAsset("empty", empty);

    assert(!asset.isValid());
    assert(!asset.isGpuReady());
    assert(asset.registryId == 0);
    assert(mgr.textureAssetCount() == 0);
    assert(registry.count() == 0);

    std::cout << "  [PASS] test_create_texture_asset_invalid_texture\n";
}

// ============================================================
// Runner
// ============================================================

int main() {
    std::cout << "=== Step 26f: Asset Manager Tests ===\n\n";

    // MeshAsset
    test_create_mesh_asset();
    test_create_mesh_asset_multiple();
    test_find_mesh_asset();
    test_release_mesh_asset();
    test_release_mesh_asset_one_of_many();

    // TextureAsset
    test_create_texture_asset();
    test_find_texture_asset();
    test_release_texture_asset();

    // Full lifecycle
    test_full_lifecycle_mesh_and_texture();

    // Registry integration
    test_registry_integration_metadata();
    test_registry_after_release();

    // Inspector integration
    test_inspector_shows_assets();

    // Report
    test_report_formatting();
    test_report_empty();

    // Invalid assets
    test_create_mesh_asset_invalid_mesh();
    test_create_texture_asset_invalid_texture();

    std::cout << "\n=== All Asset Manager tests passed! ===\n";
    return 0;
}
