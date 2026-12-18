// ============================================================================
// FM Engine — Editor: Asset / Resource Inspector (Step 24l)
// ----------------------------------------------------------------------------
// Unified asset/resource management for the editor: a registry that tracks
// all engine-owned resources (audio clips, scenes, physics worlds, flow
// graphs, script programs, and custom assets), plus an inspector that
// provides a unified view with type filtering, reference counting, and
// a formatPanel text report.
//
// This is a NEW editor-side facility — it does not modify any existing
// engine system. Assets are tracked by the editor through type-erased
// handles; the registry owns metadata (name, type, size, ref count)
// while the actual resource data lives in the respective systems.
//
//   AssetRegistry        — register/unregister, type indexing, lookup,
//                          lifetime management, ref counting.
//   AssetInspector       — unified asset list, asset detail, type
//                          filtering, formatPanel.
//   AssetReferenceTracker — reference counting and dependency tracking.
// ============================================================================
#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <cstdio>
#include <algorithm>

namespace fm {

// ============================================================================
// Asset types (editor-side classification)
// ============================================================================
enum class AssetType {
    Unknown,
    AudioClip,
    Scene,
    PhysicsWorld,
    FlowGraph,
    ScriptProgram,
    Texture,
    Buffer,
    Shader,
    Material,
    Custom,
};

inline std::string assetTypeName(AssetType t) {
    switch (t) {
        case AssetType::AudioClip:   return "AudioClip";
        case AssetType::Scene:       return "Scene";
        case AssetType::PhysicsWorld: return "PhysicsWorld";
        case AssetType::FlowGraph:   return "FlowGraph";
        case AssetType::ScriptProgram: return "ScriptProgram";
        case AssetType::Texture:     return "Texture";
        case AssetType::Buffer:      return "Buffer";
        case AssetType::Shader:      return "Shader";
        case AssetType::Material:    return "Material";
        case AssetType::Custom:      return "Custom";
        case AssetType::Unknown:     return "Unknown";
    }
    return "Unknown";
}

inline AssetType assetTypeFromString(const std::string& s) {
    if (s == "AudioClip") return AssetType::AudioClip;
    if (s == "Scene") return AssetType::Scene;
    if (s == "PhysicsWorld") return AssetType::PhysicsWorld;
    if (s == "FlowGraph") return AssetType::FlowGraph;
    if (s == "ScriptProgram") return AssetType::ScriptProgram;
    if (s == "Texture") return AssetType::Texture;
    if (s == "Buffer") return AssetType::Buffer;
    if (s == "Shader") return AssetType::Shader;
    if (s == "Material") return AssetType::Material;
    if (s == "Custom") return AssetType::Custom;
    return AssetType::Unknown;
}

// ============================================================================
// Asset metadata
// ============================================================================
struct AssetMeta {
    uint32_t id = 0;
    std::string name;
    AssetType type = AssetType::Unknown;
    std::size_t size = 0;          // approximate size in bytes
    std::string sourcePath;        // origin path or description
    int refCount = 0;              // reference count
    std::string extraInfo;         // type-specific details
};

// ============================================================================
// AssetRegistry — register, track, and manage assets
// ============================================================================
class AssetRegistry {
public:
    AssetRegistry() {
        nextId_ = 1;
    }

    // Register a new asset. Returns the asset id.
    uint32_t registerAsset(const std::string& name, AssetType type,
                           std::size_t size = 0,
                           const std::string& sourcePath = "",
                           const std::string& extraInfo = "") {
        AssetMeta meta;
        meta.id = nextId_++;
        meta.name = name;
        meta.type = type;
        meta.size = size;
        meta.sourcePath = sourcePath;
        meta.refCount = 1;  // initial registration counts as one ref
        meta.extraInfo = extraInfo;

        assets_[meta.id] = std::move(meta);
        byName_[name] = meta.id;
        byType_[type].push_back(meta.id);
        return assets_[meta.id].id;
    }

    // Register a raw pointer as a tracked asset (type-erased).
    // The registry does NOT own the pointer — the owner keeps it alive.
    uint32_t trackPointer(const std::string& name, AssetType type,
                          void* ptr, std::size_t size = 0,
                          const std::string& sourcePath = "",
                          const std::string& extraInfo = "") {
        uint32_t id = registerAsset(name, type, size, sourcePath, extraInfo);
        pointers_[id] = ptr;
        return id;
    }

    // Unregister (remove) an asset.
    bool unregisterAsset(uint32_t id) {
        auto it = assets_.find(id);
        if (it == assets_.end()) return false;

        // Remove from byName.
        byName_.erase(it->second.name);

        // Remove from byType.
        auto& typeList = byType_[it->second.type];
        typeList.erase(
            std::remove(typeList.begin(), typeList.end(), id),
            typeList.end());
        if (typeList.empty()) byType_.erase(it->second.type);

        // Remove pointer.
        pointers_.erase(id);

        // Remove asset.
        assets_.erase(it);
        return true;
    }

    // Lookup by id.
    const AssetMeta* findById(uint32_t id) const {
        auto it = assets_.find(id);
        return it == assets_.end() ? nullptr : &it->second;
    }

    // Lookup by name.
    const AssetMeta* findByName(const std::string& name) const {
        auto it = byName_.find(name);
        if (it == byName_.end()) return nullptr;
        return findById(it->second);
    }

    // Increment reference count.
    bool addRef(uint32_t id) {
        auto it = assets_.find(id);
        if (it == assets_.end()) return false;
        ++it->second.refCount;
        return true;
    }

    // Decrement reference count. Returns true if the asset was released
    // (refCount reached 0). Does NOT auto-unregister — caller decides.
    bool release(uint32_t id) {
        auto it = assets_.find(id);
        if (it == assets_.end()) return false;
        if (it->second.refCount > 0) --it->second.refCount;
        return it->second.refCount == 0;
    }

    // Get pointer (for type-erased tracking).
    void* pointer(uint32_t id) const {
        auto it = pointers_.find(id);
        return it == pointers_.end() ? nullptr : it->second;
    }

    // List all assets.
    std::vector<AssetMeta> listAssets() const {
        std::vector<AssetMeta> out;
        out.reserve(assets_.size());
        for (const auto& [id, meta] : assets_) {
            out.push_back(meta);
        }
        std::sort(out.begin(), out.end(),
                  [](const AssetMeta& a, const AssetMeta& b) {
                      return a.id < b.id;
                  });
        return out;
    }

    // List assets of a specific type.
    std::vector<AssetMeta> listByType(AssetType type) const {
        std::vector<AssetMeta> out;
        auto it = byType_.find(type);
        if (it == byType_.end()) return out;
        for (uint32_t id : it->second) {
            auto assetIt = assets_.find(id);
            if (assetIt != assets_.end()) {
                out.push_back(assetIt->second);
            }
        }
        std::sort(out.begin(), out.end(),
                  [](const AssetMeta& a, const AssetMeta& b) {
                      return a.id < b.id;
                  });
        return out;
    }

    // List asset names.
    std::vector<std::string> listNames() const {
        std::vector<std::string> out;
        out.reserve(assets_.size());
        for (const auto& [id, meta] : assets_) {
            out.push_back(meta.name);
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    // Count assets (total or by type).
    std::size_t count() const { return assets_.size(); }
    std::size_t countByType(AssetType type) const {
        auto it = byType_.find(type);
        return it == byType_.end() ? 0 : it->second.size();
    }

    // Total size of all tracked assets.
    std::size_t totalSize() const {
        std::size_t total = 0;
        for (const auto& [id, meta] : assets_) {
            total += meta.size;
        }
        return total;
    }

    // Check if an asset exists.
    bool hasAsset(uint32_t id) const { return assets_.find(id) != assets_.end(); }
    bool hasAssetByName(const std::string& name) const {
        return byName_.find(name) != byName_.end();
    }

    // Rename an asset.
    bool renameAsset(uint32_t id, const std::string& newName) {
        auto it = assets_.find(id);
        if (it == assets_.end()) return false;
        byName_.erase(it->second.name);
        it->second.name = newName;
        byName_[newName] = id;
        return true;
    }

    // Update extra info.
    bool updateExtraInfo(uint32_t id, const std::string& info) {
        auto it = assets_.find(id);
        if (it == assets_.end()) return false;
        it->second.extraInfo = info;
        return true;
    }

private:
    uint32_t nextId_ = 1;
    std::unordered_map<uint32_t, AssetMeta> assets_;
    std::unordered_map<std::string, uint32_t> byName_;
    std::unordered_map<AssetType, std::vector<uint32_t>> byType_;
    std::unordered_map<uint32_t, void*> pointers_;
};

// ============================================================================
// AssetInspector — unified view of the registry
// ============================================================================
class AssetInspector {
public:
    explicit AssetInspector(AssetRegistry& registry) : registry_(&registry) {}
    AssetInspector() : registry_(nullptr) {}

    AssetRegistry& registry() const { return *registry_; }

    // ---- Asset listing ----

    std::vector<AssetMeta> listAssets() const {
        if (!registry_) return {};
        return registry_->listAssets();
    }

    std::vector<AssetMeta> listByType(AssetType type) const {
        if (!registry_) return {};
        return registry_->listByType(type);
    }

    const AssetMeta* getAsset(uint32_t id) const {
        if (!registry_) return nullptr;
        return registry_->findById(id);
    }

    const AssetMeta* getAssetByName(const std::string& name) const {
        if (!registry_) return nullptr;
        return registry_->findByName(name);
    }

    // ---- Aggregate stats ----

    struct AssetStats {
        int totalAssets = 0;
        std::size_t totalSize = 0;
        std::size_t audioCount = 0;
        std::size_t sceneCount = 0;
        std::size_t physicsCount = 0;
        std::size_t flowCount = 0;
        std::size_t scriptCount = 0;
        std::size_t textureCount = 0;
        std::size_t bufferCount = 0;
        std::size_t shaderCount = 0;
        std::size_t customCount = 0;
    };

    AssetStats stats() const {
        AssetStats s;
        if (!registry_) return s;
        s.totalAssets = static_cast<int>(registry_->count());
        s.totalSize = registry_->totalSize();
        s.audioCount = registry_->countByType(AssetType::AudioClip);
        s.sceneCount = registry_->countByType(AssetType::Scene);
        s.physicsCount = registry_->countByType(AssetType::PhysicsWorld);
        s.flowCount = registry_->countByType(AssetType::FlowGraph);
        s.scriptCount = registry_->countByType(AssetType::ScriptProgram);
        s.textureCount = registry_->countByType(AssetType::Texture);
        s.bufferCount = registry_->countByType(AssetType::Buffer);
        s.shaderCount = registry_->countByType(AssetType::Shader);
        s.customCount = registry_->countByType(AssetType::Custom);
        return s;
    }

    // ---- Type filtering ----

    // Get all unique asset types present in the registry.
    std::vector<AssetType> availableTypes() const {
        std::vector<AssetType> out;
        if (!registry_) return out;
        for (AssetType t : {AssetType::AudioClip, AssetType::Scene,
                            AssetType::PhysicsWorld, AssetType::FlowGraph,
                            AssetType::ScriptProgram, AssetType::Texture,
                            AssetType::Buffer, AssetType::Shader,
                            AssetType::Custom}) {
            if (registry_->countByType(t) > 0) {
                out.push_back(t);
            }
        }
        return out;
    }

    // ---- Text panel ----

    std::string formatPanel() const {
        std::string out;
        if (!registry_) {
            out += "=== Assets (null registry) ===\n";
            return out;
        }
        auto s = stats();
        out += "=== Asset Registry ===\n";
        out += "Total assets: " + std::to_string(s.totalAssets) +
               "  Size: " + std::to_string(s.totalSize) + " bytes\n";
        out += "AudioClip: " + std::to_string(s.audioCount) +
               "  Scene: " + std::to_string(s.sceneCount) +
               "  PhysicsWorld: " + std::to_string(s.physicsCount) + "\n";
        out += "FlowGraph: " + std::to_string(s.flowCount) +
               "  ScriptProgram: " + std::to_string(s.scriptCount) +
               "  Texture: " + std::to_string(s.textureCount) + "\n";
        out += "Buffer: " + std::to_string(s.bufferCount) +
               "  Shader: " + std::to_string(s.shaderCount) +
               "  Custom: " + std::to_string(s.customCount) + "\n";

        auto assets = listAssets();
        if (!assets.empty()) {
            out += "\nAssets:\n";
            for (const auto& a : assets) {
                out += "  [" + std::to_string(a.id) + "] " + a.name +
                       " (" + assetTypeName(a.type) + ")" +
                       " size=" + std::to_string(a.size) +
                       " refs=" + std::to_string(a.refCount);
                if (!a.sourcePath.empty()) {
                    out += "  src=" + a.sourcePath;
                }
                out += "\n";
                if (!a.extraInfo.empty()) {
                    out += "      " + a.extraInfo + "\n";
                }
            }
        }
        return out;
    }

private:
    AssetRegistry* registry_ = nullptr;
};

// ============================================================================
// AssetReferenceTracker — reference counting and dependency tracking
// ============================================================================
class AssetReferenceTracker {
public:
    explicit AssetReferenceTracker(AssetRegistry& registry)
        : registry_(&registry) {}
    AssetReferenceTracker() : registry_(nullptr) {}

    AssetRegistry& registry() const { return *registry_; }

    // Add a reference from one asset to another (dependency).
    bool addReference(uint32_t fromId, uint32_t toId) {
        if (!registry_) return false;
        if (!registry_->hasAsset(fromId) || !registry_->hasAsset(toId)) return false;
        refs_[fromId].insert(toId);
        registry_->addRef(toId);
        return true;
    }

    // Remove a reference.
    bool removeReference(uint32_t fromId, uint32_t toId) {
        if (!registry_) return false;
        auto it = refs_.find(fromId);
        if (it == refs_.end()) return false;
        if (it->second.erase(toId) > 0) {
            registry_->release(toId);
            return true;
        }
        return false;
    }

    // Get all assets that `fromId` references.
    std::vector<uint32_t> getReferences(uint32_t fromId) const {
        auto it = refs_.find(fromId);
        if (it == refs_.end()) return {};
        std::vector<uint32_t> out(it->second.begin(), it->second.end());
        std::sort(out.begin(), out.end());
        return out;
    }

    // Get all assets that reference `toId` (reverse lookup).
    std::vector<uint32_t> getReferencedBy(uint32_t toId) const {
        std::vector<uint32_t> out;
        for (const auto& [fromId, targets] : refs_) {
            if (targets.find(toId) != targets.end()) {
                out.push_back(fromId);
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    // Check if `fromId` references `toId`.
    bool hasReference(uint32_t fromId, uint32_t toId) const {
        auto it = refs_.find(fromId);
        return it != refs_.end() && it->second.find(toId) != it->second.end();
    }

    // Count total references from an asset.
    int referenceCount(uint32_t fromId) const {
        auto it = refs_.find(fromId);
        return it == refs_.end() ? 0 : static_cast<int>(it->second.size());
    }

    // Get a text report of all references.
    std::string formatReport() const {
        std::string out;
        if (!registry_) {
            out += "=== References (null registry) ===\n";
            return out;
        }
        out += "=== Asset References ===\n";
        if (refs_.empty()) {
            out += "No references.\n";
            return out;
        }
        for (const auto& [fromId, targets] : refs_) {
            if (targets.empty()) continue;
            auto* from = registry_->findById(fromId);
            out += "  ";
            if (from) out += from->name + " (";
            else out += "asset " + std::to_string(fromId) + " (";
            out += std::to_string(fromId) + ") -> ";
            for (uint32_t toId : targets) {
                auto* to = registry_->findById(toId);
                out += std::to_string(toId);
                if (to) out += ":" + to->name;
                out += " ";
            }
            out += "\n";
        }
        return out;
    }

private:
    AssetRegistry* registry_ = nullptr;
    std::unordered_map<uint32_t, std::unordered_set<uint32_t>> refs_;
};

} // namespace fm
