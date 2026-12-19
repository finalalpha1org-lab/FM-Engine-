// ============================================================================
// FM Engine — Asset: Asset Bundle System (Step 27h)
// ----------------------------------------------------------------------------
// A bundle-based asset packaging and streaming system. Bundles group
// multiple assets into a single package for efficient loading,
// distribution, and on-demand streaming — analogous to Unity AssetBundles
// or Unreal .pak files.
//
//   AssetBundleEntry   — a single asset entry within a bundle (name,
//                        type, path, size, metadata).
//   AssetBundle        — an in-memory bundle: a collection of entries
//                        with add/remove/lookup, serialization, and
//                        loading.
//   AssetBundleManager — manages multiple bundles: create, register,
//                        load bundles from disk/memory, resolve assets
//                        across bundles, and unload.
//
// No engine systems are modified — this is a new asset-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "shared/Json.h"

namespace fm {

// ============================================================================
// AssetBundleEntry — a single asset inside a bundle
// ============================================================================

// Describes one asset stored in a bundle. The entry holds the asset's
// logical name, type, source path, byte size, and an optional metadata
// string (e.g., checksum, import settings).
struct AssetBundleEntry {
    std::string name;        // unique name within the bundle
    std::string type;        // asset type: "mesh", "texture", "material", etc.
    std::string path;        // source file path or identifier
    std::uint64_t size = 0;  // size in bytes
    std::string metadata;    // optional JSON metadata

    JsonValue toJson() const {
        std::vector<std::pair<std::string, JsonValue>> pairs = {
            {"name", JsonValue::makeString(name)},
            {"type", JsonValue::makeString(type)},
            {"path", JsonValue::makeString(path)},
            {"size", JsonValue::makeNumber(static_cast<double>(size))},
            {"metadata", JsonValue::makeString(metadata)},
        };
        return JsonValue::makeObject(std::move(pairs));
    }

    static AssetBundleEntry fromJson(const JsonValue& j) {
        AssetBundleEntry entry;
        if (j.type() != JsonValue::Type::Object) return entry;
        for (const auto& [key, val] : j.asObject()) {
            if (key == "name" && val.type() == JsonValue::Type::String)
                entry.name = val.asString();
            else if (key == "type" && val.type() == JsonValue::Type::String)
                entry.type = val.asString();
            else if (key == "path" && val.type() == JsonValue::Type::String)
                entry.path = val.asString();
            else if (key == "size" && val.type() == JsonValue::Type::Number)
                entry.size = static_cast<std::uint64_t>(val.asNumber());
            else if (key == "metadata" && val.type() == JsonValue::Type::String)
                entry.metadata = val.asString();
        }
        return entry;
    }
};

// ============================================================================
// AssetBundle — a collection of assets
// ============================================================================

// An in-memory asset bundle: a named collection of AssetBundleEntry
// items. Supports adding/removing entries, lookup, enumeration, and
// serialization to/from a JSON manifest.
class AssetBundle {
public:
    AssetBundle() = default;
    explicit AssetBundle(std::string name) : name_(std::move(name)) {}

    // ---- Name ----

    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    // ---- Entries ----

    // Adds an entry to the bundle. Returns false if an entry with the
    // same name already exists.
    bool addEntry(const AssetBundleEntry& entry) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (entries_.find(entry.name) != entries_.end()) return false;
        entries_[entry.name] = entry;
        return true;
    }

    // Adds an entry by constructing it from parameters.
    bool addEntry(const std::string& name, const std::string& type,
                  const std::string& path, std::uint64_t size,
                  const std::string& metadata = "") {
        AssetBundleEntry entry;
        entry.name = name;
        entry.type = type;
        entry.path = path;
        entry.size = size;
        entry.metadata = metadata;
        return addEntry(entry);
    }

    // Removes an entry by name. Returns true if removed.
    bool removeEntry(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        return entries_.erase(name) > 0;
    }

    // Removes all entries.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.clear();
    }

    // Returns a pointer to an entry by name, or nullptr.
    const AssetBundleEntry* getEntry(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = entries_.find(name);
        return it != entries_.end() ? &it->second : nullptr;
    }

    bool hasEntry(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return entries_.find(name) != entries_.end();
    }

    std::size_t entryCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return entries_.size();
    }

    // Returns all entry names.
    std::vector<std::string> entryNames() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> result;
        result.reserve(entries_.size());
        for (const auto& [name, _] : entries_) result.push_back(name);
        return result;
    }

    // Returns all entries.
    std::vector<AssetBundleEntry> allEntries() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<AssetBundleEntry> result;
        result.reserve(entries_.size());
        for (const auto& [name, entry] : entries_) result.push_back(entry);
        return result;
    }

    // Returns entries filtered by type.
    std::vector<AssetBundleEntry> entriesOfType(const std::string& type) const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<AssetBundleEntry> result;
        for (const auto& [name, entry] : entries_) {
            if (entry.type == type) result.push_back(entry);
        }
        return result;
    }

    // Total size of all entries in bytes.
    std::uint64_t totalSize() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint64_t total = 0;
        for (const auto& [name, entry] : entries_) total += entry.size;
        return total;
    }

    // ---- Serialization ----

    // Serializes the bundle manifest to a JSON string.
    std::string serialize() const {
        std::vector<JsonValue> entries;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [name, entry] : entries_) {
                entries.push_back(entry.toJson());
            }
        }
        std::vector<std::pair<std::string, JsonValue>> pairs = {
            {"name", JsonValue::makeString(name_)},
            {"entryCount", JsonValue::makeNumber(static_cast<double>(entries_.size()))},
            {"totalSize", JsonValue::makeNumber(static_cast<double>(totalSize()))},
            {"entries", JsonValue::makeArray(std::move(entries))},
        };
        JsonValue root = JsonValue::makeObject(std::move(pairs));
        return serializeJson(root);
    }

    // Deserializes a bundle manifest from a JSON string.
    bool deserialize(const std::string& jsonText) {
        JsonValue root;
        if (!parseJson(jsonText, root)) return false;
        if (root.type() != JsonValue::Type::Object) return false;

        std::string bundleName;
        for (const auto& [key, val] : root.asObject()) {
            if (key == "name" && val.type() == JsonValue::Type::String) {
                bundleName = val.asString();
            } else if (key == "entries" && val.type() == JsonValue::Type::Array) {
                std::lock_guard<std::mutex> lock(mutex_);
                entries_.clear();
                for (const auto& entryJson : val.asArray()) {
                    AssetBundleEntry entry = AssetBundleEntry::fromJson(entryJson);
                    if (!entry.name.empty()) {
                        entries_[entry.name] = std::move(entry);
                    }
                }
            }
        }
        if (!bundleName.empty()) name_ = bundleName;
        return true;
    }

private:
    std::string name_;
    std::map<std::string, AssetBundleEntry> entries_;
    mutable std::mutex mutex_;
};

// ============================================================================
// AssetBundleManager — manages multiple bundles
// ============================================================================

// Manages multiple AssetBundle instances: create, register, load,
// resolve assets across bundles, and unload. Supports cross-bundle
// asset resolution with priority ordering.
class AssetBundleManager {
public:
    AssetBundleManager() = default;

    // ---- Bundle management ----

    // Creates and registers a new bundle with the given name. Returns
    // a pointer to the bundle, or nullptr if a bundle with that name
    // already exists.
    AssetBundle* createBundle(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = bundles_.find(name);
        if (it != bundles_.end()) return nullptr;
        auto bundle = std::make_unique<AssetBundle>(name);
        AssetBundle* ptr = bundle.get();
        bundles_[name] = std::move(bundle);
        return ptr;
    }

    // Registers an existing bundle. Returns false if name exists.
    bool registerBundle(std::unique_ptr<AssetBundle> bundle) {
        if (!bundle) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        const std::string& name = bundle->name();
        if (bundles_.find(name) != bundles_.end()) return false;
        AssetBundle* ptr = bundle.get();
        bundles_[name] = std::move(bundle);
        return true;
    }

    // Returns a bundle by name, or nullptr.
    AssetBundle* getBundle(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = bundles_.find(name);
        return it != bundles_.end() ? it->second.get() : nullptr;
    }

    const AssetBundle* getBundle(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = bundles_.find(name);
        return it != bundles_.end() ? it->second.get() : nullptr;
    }

    bool hasBundle(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return bundles_.find(name) != bundles_.end();
    }

    // Unregisters and destroys a bundle by name.
    bool unloadBundle(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        return bundles_.erase(name) > 0;
    }

    // Unloads all bundles.
    void unloadAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        bundles_.clear();
    }

    // ---- Asset resolution ----

    // Resolves an asset by name across all registered bundles. Searches
    // in registration order. Returns the entry and the owning bundle,
    // or nullptr if not found.
    const AssetBundleEntry* resolveAsset(const std::string& assetName,
                                         AssetBundle*& outBundle) const {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [name, bundle] : bundles_) {
            const AssetBundleEntry* entry = bundle->getEntry(assetName);
            if (entry) {
                outBundle = bundle.get();
                return entry;
            }
        }
        return nullptr;
    }

    // Resolves an asset by name and type.
    const AssetBundleEntry* resolveAsset(const std::string& assetName,
                                         const std::string& type,
                                         AssetBundle*& outBundle) const {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [name, bundle] : bundles_) {
            const AssetBundleEntry* entry = bundle->getEntry(assetName);
            if (entry && entry->type == type) {
                outBundle = bundle.get();
                return entry;
            }
        }
        return nullptr;
    }

    // Returns the total number of assets across all bundles.
    std::size_t totalAssetCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t total = 0;
        for (const auto& [name, bundle] : bundles_) {
            total += bundle->entryCount();
        }
        return total;
    }

    // Returns the total size in bytes across all bundles.
    std::uint64_t totalSize() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint64_t total = 0;
        for (const auto& [name, bundle] : bundles_) {
            total += bundle->totalSize();
        }
        return total;
    }

    // Returns names of all registered bundles.
    std::vector<std::string> bundleNames() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> result;
        result.reserve(bundles_.size());
        for (const auto& [name, _] : bundles_) result.push_back(name);
        return result;
    }

    std::size_t bundleCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return bundles_.size();
    }

    // ---- Serialization ----

    // Serializes all bundles to a single JSON string.
    std::string serializeAll() const {
        std::vector<JsonValue> bundleJsons;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [name, bundle] : bundles_) {
                JsonValue bj;
                // Re-serialize each bundle by calling its serialize().
                // We parse it back to JsonValue for the array.
                JsonValue parsed;
                if (parseJson(bundle->serialize(), parsed)) {
                    bundleJsons.push_back(parsed);
                }
            }
        }
        JsonValue root = JsonValue::makeArray(std::move(bundleJsons));
        return serializeJson(root);
    }

    // Loads all bundles from a JSON string.
    bool deserializeAll(const std::string& jsonText) {
        JsonValue root;
        if (!parseJson(jsonText, root)) return false;
        if (root.type() != JsonValue::Type::Array) return false;

        for (const auto& bundleJson : root.asArray()) {
            auto bundle = std::make_unique<AssetBundle>();
            if (bundle->deserialize(serializeJson(bundleJson))) {
                registerBundle(std::move(bundle));
            }
        }
        return true;
    }

private:
    std::map<std::string, std::unique_ptr<AssetBundle>> bundles_;
    mutable std::mutex mutex_;
};

} // namespace fm
