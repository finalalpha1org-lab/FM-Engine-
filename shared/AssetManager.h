// ============================================================================
// FM Engine — Asset Manager (Step 26f)
// ----------------------------------------------------------------------------
// Bridges the AssetRegistry (editor-side tracking) with the RHI resource
// pipeline (Steps 26b/c/d/e). Loads mesh and texture assets from disk,
// uploads them to GPU buffers/textures via the RHI, registers them in
// the AssetRegistry, and manages their full lifecycle:
//
//   Load file → Create RHI resource → Upload GPU data → Register asset
//   → Inspector shows metadata → Release RHI resource → Unregister asset
//
// This is an editor-side facility — it does not modify existing engine
// systems. It composes the existing AssetRegistry, fm::Mesh/fm::Texture
// loaders, and the RHI device.
//
// ============================================================================
#pragma once

#include "rhi/RHI.h"
#include "editor/AssetInspector.h"
#include "rendering/MaterialNodes.h"
#include "scripting/Flow.h"
#include "platform/FileSystem.h"
#include "shared/Mesh.h"
#include "shared/Texture.h"
#include "shared/MeshUpload.h"
#include "shared/TextureUpload.h"

#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// MeshAsset — a mesh asset with CPU data + RHI GPU resources
// ============================================================================
struct MeshAsset {
    uint32_t registryId = 0;        // AssetRegistry id
    std::string name;
    std::string sourcePath;

    // CPU-side mesh data (source data, kept for reloading)
    Mesh mesh;

    // RHI GPU resources (nullptr if not uploaded or released)
    RHIBuffer* vertexBuffer = nullptr;
    RHIBuffer* indexBuffer = nullptr;
    bool gpuUploaded = false;

    bool isValid() const {
        return mesh.isValid();
    }

    bool isGpuReady() const {
        return gpuUploaded && vertexBuffer && indexBuffer;
    }
};

// ============================================================================
// TextureAsset — a texture asset with CPU data + RHI GPU resource
// ============================================================================
struct TextureAsset {
    uint32_t registryId = 0;        // AssetRegistry id
    std::string name;
    std::string sourcePath;

    // CPU-side texture data (source data, kept for reloading)
    Texture texture;

    // RHI GPU resource (nullptr if not uploaded or released)
    RHITexture* rhiTexture = nullptr;
    RHISampler* rhiSampler = nullptr;
    bool gpuUploaded = false;

    bool isValid() const {
        return texture.isValid();
    }

    bool isGpuReady() const {
        return gpuUploaded && rhiTexture;
    }
};

// ============================================================================
// MaterialAsset — a material graph asset (Step 18f, slice 2)
// ============================================================================
// A material graph (FlowGraph of material nodes) plus its baked PBR
// result and generated WGSL. Materials are CPU-baked (no GPU resource
// ownership), so this asset holds the graph JSON, the PBRMaterial
// snapshot, and the emitted shader source.
struct MaterialAsset {
    uint32_t registryId = 0;        // AssetRegistry id
    std::string name;
    std::string sourcePath;

    // Serialized material graph (FlowGraph JSON) — the source of truth.
    std::string graphJson;

    // Baked PBR result (snapshot from the last bake).
    PBRMaterial material;

    // Generated WGSL shader source.
    std::string wgslSource;

    bool isValid() const {
        return !graphJson.empty();
    }

    // Returns the graph deserialized into a FlowGraph. Returns false if
    // the graph JSON is invalid.
    bool toGraph(FlowGraph& out) const {
        return out.deserialize(graphJson);
    }
};

// ============================================================================
// AssetManager — lifecycle manager for mesh, texture, and material assets
// ============================================================================
class AssetManager {
public:
    AssetManager(AssetRegistry& registry, RHIDevice& device)
        : registry_(&registry), device_(&device) {}

    AssetManager() : registry_(nullptr), device_(nullptr) {}

    AssetRegistry& registry() const { return *registry_; }
    RHIDevice& device() const { return *device_; }

    // ---- Mesh asset lifecycle ----

    // Loads an OBJ file, uploads to GPU, and registers in the registry.
    // Returns the MeshAsset, or an invalid one on failure.
    MeshAsset loadMeshAsset(const std::string& filePath) {
        MeshAsset asset;
        asset.name = filePath;
        asset.sourcePath = filePath;

        // Load mesh from disk.
        if (!mesh::loadObjFile(filePath, asset.mesh)) {
            return asset;  // invalid mesh
        }

        // Pack and upload to GPU.
        PackedMeshData data;
        if (!meshupload::packMesh(asset.mesh, data)) {
            return asset;
        }

        auto buffers = meshupload::uploadMesh(*device_, data);
        asset.vertexBuffer = buffers.first;
        asset.indexBuffer = buffers.second;
        asset.gpuUploaded = (asset.vertexBuffer && asset.indexBuffer);

        if (!asset.gpuUploaded) {
            return asset;  // upload failed
        }

        // Register in the asset registry.
        std::string extra = "vertices=" + std::to_string(asset.mesh.vertices.size()) +
                            " indices=" + std::to_string(asset.mesh.indices.size());
        asset.registryId = registry_->registerAsset(
            asset.name, AssetType::Buffer, data.vertexData.size(),
            asset.sourcePath, extra);

        meshAssets_[asset.registryId] = asset;
        return asset;
    }

    // Creates a mesh asset from an already-loaded Mesh (no disk I/O).
    // Useful for procedural meshes or in-memory meshes.
    MeshAsset createMeshAsset(const std::string& name,
                              const Mesh& mesh) {
        MeshAsset asset;
        asset.name = name;
        asset.mesh = mesh;

        // Pack and upload to GPU.
        PackedMeshData data;
        if (!meshupload::packMesh(asset.mesh, data)) {
            return asset;
        }

        auto buffers = meshupload::uploadMesh(*device_, data);
        asset.vertexBuffer = buffers.first;
        asset.indexBuffer = buffers.second;
        asset.gpuUploaded = (asset.vertexBuffer && asset.indexBuffer);

        if (!asset.gpuUploaded) {
            return asset;
        }

        std::string extra = "vertices=" + std::to_string(mesh.vertices.size()) +
                            " indices=" + std::to_string(mesh.indices.size());
        asset.registryId = registry_->registerAsset(
            asset.name, AssetType::Buffer, data.vertexData.size(),
            "" /* no source path */, extra);

        meshAssets_[asset.registryId] = asset;
        return asset;
    }

    // Releases GPU resources for a mesh asset and unregisters it.
    bool releaseMeshAsset(uint32_t registryId) {
        auto it = meshAssets_.find(registryId);
        if (it == meshAssets_.end()) return false;

        auto& asset = it->second;
        if (asset.vertexBuffer) {
            delete asset.vertexBuffer;
            asset.vertexBuffer = nullptr;
        }
        if (asset.indexBuffer) {
            delete asset.indexBuffer;
            asset.indexBuffer = nullptr;
        }
        asset.gpuUploaded = false;

        registry_->unregisterAsset(registryId);
        meshAssets_.erase(it);
        return true;
    }

    // Looks up a mesh asset by registry id.
    MeshAsset* findMeshAsset(uint32_t registryId) {
        auto it = meshAssets_.find(registryId);
        return it == meshAssets_.end() ? nullptr : &it->second;
    }

    // Looks up a mesh asset by name.
    MeshAsset* findMeshAssetByName(const std::string& name) {
        auto* meta = registry_->findByName(name);
        if (!meta) return nullptr;
        return findMeshAsset(meta->id);
    }

    // Lists all mesh assets.
    std::vector<MeshAsset> listMeshAssets() const {
        std::vector<MeshAsset> out;
        out.reserve(meshAssets_.size());
        for (const auto& [id, asset] : meshAssets_) {
            out.push_back(asset);
        }
        return out;
    }

    // ---- Texture asset lifecycle ----

    // Loads a BMP file, uploads to GPU, and registers in the registry.
    TextureAsset loadTextureAsset(const std::string& filePath) {
        TextureAsset asset;
        asset.name = filePath;
        asset.sourcePath = filePath;

        // Load texture from disk.
        if (!tex::loadBmpFile(filePath, asset.texture)) {
            return asset;  // invalid texture
        }

        // Upload to GPU.
        asset.rhiTexture = texupload::uploadTexture(*device_, asset.texture);
        if (asset.rhiTexture) {
            asset.rhiSampler = texupload::createSampler(*device_);
            asset.gpuUploaded = true;
        }

        if (!asset.gpuUploaded) {
            return asset;  // upload failed
        }

        std::string extra = "format=" +
                            std::to_string(static_cast<int>(asset.texture.format)) +
                            " " + std::to_string(asset.texture.width) + "x" +
                            std::to_string(asset.texture.height);
        asset.registryId = registry_->registerAsset(
            asset.name, AssetType::Texture,
            asset.texture.pixels.size(), asset.sourcePath, extra);

        textureAssets_[asset.registryId] = asset;
        return asset;
    }

    // Creates a texture asset from an already-loaded Texture.
    TextureAsset createTextureAsset(const std::string& name,
                                    const Texture& texture) {
        TextureAsset asset;
        asset.name = name;
        asset.texture = texture;

        asset.rhiTexture = texupload::uploadTexture(*device_, texture);
        if (asset.rhiTexture) {
            asset.rhiSampler = texupload::createSampler(*device_);
            asset.gpuUploaded = true;
        }

        if (!asset.gpuUploaded) {
            return asset;
        }

        std::string extra = "format=" +
                            std::to_string(static_cast<int>(texture.format)) +
                            " " + std::to_string(texture.width) + "x" +
                            std::to_string(texture.height);
        asset.registryId = registry_->registerAsset(
            asset.name, AssetType::Texture, texture.pixels.size(),
            "" /* no source path */, extra);

        textureAssets_[asset.registryId] = asset;
        return asset;
    }

    // Releases GPU resources for a texture asset and unregisters it.
    bool releaseTextureAsset(uint32_t registryId) {
        auto it = textureAssets_.find(registryId);
        if (it == textureAssets_.end()) return false;

        auto& asset = it->second;
        if (asset.rhiTexture) {
            delete asset.rhiTexture;
            asset.rhiTexture = nullptr;
        }
        if (asset.rhiSampler) {
            delete asset.rhiSampler;
            asset.rhiSampler = nullptr;
        }
        asset.gpuUploaded = false;

        registry_->unregisterAsset(registryId);
        textureAssets_.erase(it);
        return true;
    }

    // Looks up a texture asset by registry id.
    TextureAsset* findTextureAsset(uint32_t registryId) {
        auto it = textureAssets_.find(registryId);
        return it == textureAssets_.end() ? nullptr : &it->second;
    }

    // Looks up a texture asset by name.
    TextureAsset* findTextureAssetByName(const std::string& name) {
        auto* meta = registry_->findByName(name);
        if (!meta) return nullptr;
        return findTextureAsset(meta->id);
    }

    // Lists all texture assets.
    std::vector<TextureAsset> listTextureAssets() const {
        std::vector<TextureAsset> out;
        out.reserve(textureAssets_.size());
        for (const auto& [id, asset] : textureAssets_) {
            out.push_back(asset);
        }
        return out;
    }

    // ---- Material asset lifecycle (Step 18f, slice 2) ----

    // Creates a material asset from a material FlowGraph: bakes the
    // graph, emits the WGSL shader, and registers in the registry.
    // Materials are CPU-baked (no GPU resources owned).
    MaterialAsset createMaterialAsset(const std::string& name,
                                       FlowGraph& graph) {
        MaterialAsset asset;
        asset.name = name;
        asset.graphJson = graph.serialize();

        // Bake + emit WGSL (both are pure CPU operations).
        asset.material = bakeMaterial(graph);
        asset.wgslSource = emitMaterialShader(graph);

        std::string extra = "materials graph nodes=" +
                            std::to_string(graph.nodeCount()) +
                            " wires=" + std::to_string(graph.wireCount());
        asset.registryId = registry_->registerAsset(
            asset.name, AssetType::Material, asset.graphJson.size(),
            "" /* no source path */, extra);

        materialAssets_[asset.registryId] = asset;
        return asset;
    }

    // Creates a material asset from an already-serialized graph JSON
    // (e.g. loaded from disk). Bakes and emits on construction.
    MaterialAsset createMaterialAssetFromJson(const std::string& name,
                                               const std::string& graphJson) {
        MaterialAsset asset;
        asset.name = name;
        asset.graphJson = graphJson;

        FlowGraph graph;
        if (graph.deserialize(graphJson)) {
            asset.material = bakeMaterial(graph);
            asset.wgslSource = emitMaterialShader(graph);
        }

        std::string extra = "material graph loaded from JSON";
        asset.registryId = registry_->registerAsset(
            asset.name, AssetType::Material, asset.graphJson.size(),
            "" /* no source path */, extra);

        materialAssets_[asset.registryId] = asset;
        return asset;
    }

    // Releases (unregisters) a material asset. Materials own no GPU
    // resources, so release is purely registry + map cleanup.
    bool releaseMaterialAsset(uint32_t registryId) {
        auto it = materialAssets_.find(registryId);
        if (it == materialAssets_.end()) return false;
        registry_->unregisterAsset(registryId);
        materialAssets_.erase(it);
        return true;
    }

    // Looks up a material asset by registry id.
    MaterialAsset* findMaterialAsset(uint32_t registryId) {
        auto it = materialAssets_.find(registryId);
        return it == materialAssets_.end() ? nullptr : &it->second;
    }

    // Looks up a material asset by name.
    MaterialAsset* findMaterialAssetByName(const std::string& name) {
        auto* meta = registry_->findByName(name);
        if (!meta) return nullptr;
        return findMaterialAsset(meta->id);
    }

    // Lists all material assets.
    std::vector<MaterialAsset> listMaterialAssets() const {
        std::vector<MaterialAsset> out;
        out.reserve(materialAssets_.size());
        for (const auto& [id, asset] : materialAssets_) {
            out.push_back(asset);
        }
        return out;
    }

    std::size_t materialAssetCount() const { return materialAssets_.size(); }

    // ---- Material export / import (JSON file) ----

    // Exports a material asset to a JSON file. The file contains the
    // serialized graph, the baked PBR values, and the WGSL source.
    // Returns true on success.
    bool exportMaterialAsset(uint32_t registryId,
                             const std::string& filePath) {
        auto* asset = findMaterialAsset(registryId);
        if (!asset) return false;

        JsonValue root = JsonValue::makeObject({
            {"format", JsonValue::makeString("fm-material")},
            {"version", JsonValue::makeNumber(1)},
            {"name", JsonValue::makeString(asset->name)},
            {"graph", JsonValue::makeString(asset->graphJson)},
            {"material", JsonValue::makeObject({
                {"albedo", JsonValue::makeArray({
                    JsonValue::makeNumber(asset->material.albedo.x),
                    JsonValue::makeNumber(asset->material.albedo.y),
                    JsonValue::makeNumber(asset->material.albedo.z),
                    JsonValue::makeNumber(asset->material.albedo.w)})},
                {"metallic", JsonValue::makeNumber(asset->material.metallic)},
                {"roughness", JsonValue::makeNumber(asset->material.roughness)},
                {"normalScale", JsonValue::makeNumber(asset->material.normalScale)},
                {"ao", JsonValue::makeNumber(asset->material.ao)},
            })},
            {"wgsl", JsonValue::makeString(asset->wgslSource)},
        });

        return FileSystem::writeFile(filePath, serializeJson(root));
    }

    // Imports a material asset from a JSON file exported by
    // exportMaterialAsset. Returns the asset, or an invalid one on
    // failure. The asset is registered in the registry.
    MaterialAsset importMaterialAsset(const std::string& filePath) {
        MaterialAsset asset;
        std::string text = FileSystem::readFile(filePath);
        if (text.empty()) return asset;

        JsonValue root;
        if (!parseJson(text, root)) return asset;

        auto* format = root.find("format");
        if (!format || format->asString() != "fm-material") return asset;
        auto* name = root.find("name");
        auto* graph = root.find("graph");
        if (!name || !graph) return asset;

        asset.name = name->asString();
        asset.graphJson = graph->asString();

        // Re-bake from the graph to ensure consistency.
        FlowGraph g;
        if (g.deserialize(asset.graphJson)) {
            asset.material = bakeMaterial(g);
            asset.wgslSource = emitMaterialShader(g);
        }

        std::string extra = "material imported from " + filePath;
        asset.registryId = registry_->registerAsset(
            asset.name, AssetType::Material, asset.graphJson.size(),
            filePath, extra);
        materialAssets_[asset.registryId] = asset;
        return asset;
    }

    // ---- Aggregate stats ----

    std::size_t meshAssetCount() const { return meshAssets_.size(); }
    std::size_t textureAssetCount() const { return textureAssets_.size(); }

    // ---- Text report ----

    std::string formatReport() const {
        std::string out;
        out += "=== Asset Manager Report ===\n";
        out += "Mesh assets:  " + std::to_string(meshAssets_.size()) + "\n";
        out += "Texture assets: " + std::to_string(textureAssets_.size()) + "\n";
        out += "Material assets: " + std::to_string(materialAssets_.size()) + "\n";

        if (!meshAssets_.empty()) {
            out += "\nMesh Assets:\n";
            for (const auto& [id, asset] : meshAssets_) {
                out += "  [id=" + std::to_string(id) + "] " + asset.name;
                out += " GPU=" + std::string(asset.isGpuReady() ? "ready" : "no");
                out += " verts=" + std::to_string(asset.mesh.vertices.size());
                out += " idx=" + std::to_string(asset.mesh.indices.size());
                out += "\n";
            }
        }

        if (!textureAssets_.empty()) {
            out += "\nTexture Assets:\n";
            for (const auto& [id, asset] : textureAssets_) {
                out += "  [id=" + std::to_string(id) + "] " + asset.name;
                out += " GPU=" + std::string(asset.isGpuReady() ? "ready" : "no");
                out += " " + std::to_string(asset.texture.width) + "x" +
                       std::to_string(asset.texture.height);
                out += "\n";
            }
        }

        if (!materialAssets_.empty()) {
            out += "\nMaterial Assets:\n";
            for (const auto& [id, asset] : materialAssets_) {
                out += "  [id=" + std::to_string(id) + "] " + asset.name;
                out += " nodes=" + std::to_string(countGraphNodes(asset.graphJson));
                out += " wgsl=" + std::to_string(asset.wgslSource.size()) + "b";
                out += " metallic=" + trimNum(asset.material.metallic);
                out += " roughness=" + trimNum(asset.material.roughness);
                out += "\n";
            }
        }

        return out;
    }

private:
    // Counts nodes in a serialized graph JSON (best-effort, for reports).
    static int countGraphNodes(const std::string& graphJson) {
        JsonValue root;
        if (!parseJson(graphJson, root)) return 0;
        auto* nodes = root.find("nodes");
        if (!nodes || nodes->type() != JsonValue::Type::Array) return 0;
        return static_cast<int>(nodes->asArray().size());
    }

    static std::string trimNum(double v) {
        std::ostringstream os;
        os.setf(std::ios::fixed);
        os.precision(3);
        os << v;
        return os.str();
    }

    AssetRegistry* registry_ = nullptr;
    RHIDevice* device_ = nullptr;

    std::unordered_map<uint32_t, MeshAsset> meshAssets_;
    std::unordered_map<uint32_t, TextureAsset> textureAssets_;
    std::unordered_map<uint32_t, MaterialAsset> materialAssets_;
};

} // namespace fm
