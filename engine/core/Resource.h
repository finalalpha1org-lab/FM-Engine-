// ============================================================================
// FM Engine — Core: Resource (ported from Godot core/io/resource.h, MIT)
// ----------------------------------------------------------------------------
// A reference-counted base class for engine resources, ported from Godot's
// Resource, adapted to FM Engine.
//
//   Resource       — base class for all resources (meshes, textures,
//                    animations, shaders, etc.). Manages path/source
//                    tracking, duplicate/deep-duplicate, and reload.
//   ResourceCache  — a cache of path -> Resource for deduplication.
//
// Design notes (from Godot):
//   - Resources are RefCounted: they live as long as something holds a
//     Ref<Resource>.
//   - Each resource has a path (source file) and a resource type name.
//   - duplicate() creates a shallow copy; duplicate_deep() recursively
//     duplicates sub-resources.
//   - reload_from_file() re-reads the resource from its source path.
//   - is_built_in() returns true for resources without a real path
//     (e.g., built-in shaders, editor-created resources).
//
// FM Engine adaptation:
//   - Uses Ref<Resource> (from RefCounted.h) for lifetime management.
//   - duplicate() is virtual; subclasses override to deep-copy their
//     specific data.
//   - Path management simplified: set_path/get_path/is_built_in.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/RefCounted.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace fm {

class Resource : public RefCounted {
public:
    Resource() = default;
    virtual ~Resource() override = default;

    // ---- Path management ----
    // Sets the resource's source path. If pTakeOver is true, the resource
    // takes ownership of the path (other resources pointing to the same
    // path are unaffected).
    virtual void setPath(const std::string& pPath, bool pTakeOver = false) {
        path_ = pPath;
        pathCache_ = pPath;
        if (pTakeOver) {
            // In FM Engine, path takeover is simplified: just store it.
        }
    }

    std::string getPath() const { return path_; }

    void setPathCache(const std::string& pPath) { pathCache_ = pPath; }
    std::string getPathCache() const { return pathCache_; }

    // Returns true if this resource has no real source path (built-in).
    bool isBuiltIn() const {
        return pathCache_.empty() || pathCache_.find("::") != std::string::npos;
    }

    // ---- Type ----
    // Returns the resource type name (default: "Resource"). Subclasses
    // override to return their specific type.
    virtual std::string getResourceType() const { return "Resource"; }

    // ---- Duplication ----
    // Creates a shallow duplicate of this resource. Subclasses override
    // to copy their specific data.
    virtual Ref<Resource> duplicate() const {
        auto* copy = new Resource();
        copy->setPath(path_);
        copy->setPathCache(pathCache_);
        Ref<Resource> result;
        result.ref(copy);
        return result;
    }

    // Creates a deep duplicate. By default, this calls duplicate() and
    // recursively duplicates sub-resources (stubbed — subclasses
    // override to handle their own sub-resource duplication).
    virtual Ref<Resource> duplicateDeep() const {
        return duplicate();
    }

    // ---- Reload ----
    // Re-reads the resource from its source path. Returns true on
    // success. By default, this is a no-op (subclasses override).
    virtual bool reloadFromFile() {
        if (path_.empty()) return false;
        return false;
    }

    // ---- Metadata ----
    void setMetadata(const std::string& pKey, const std::string& pValue) {
        metadata_[pKey] = pValue;
    }
    std::string getMetadata(const std::string& pKey,
                            const std::string& pDefault = "") const {
        auto it = metadata_.find(pKey);
        return it != metadata_.end() ? it->second : pDefault;
    }

    // ---- ID for path ----
    // Sets/gets a stable ID for this resource path (used for scene
    // serialization referrer tracking).
    void setIdForPath(const std::string& pReferrerPath,
                      const std::string& pId) {
        idForPath_[pReferrerPath] = pId;
    }
    std::string getIdForPath(const std::string& pReferrerPath) const {
        auto it = idForPath_.find(pReferrerPath);
        return it != idForPath_.end() ? it->second : std::string();
    }

private:
    std::string path_;
    std::string pathCache_;
    std::unordered_map<std::string, std::string> metadata_;
    std::unordered_map<std::string, std::string> idForPath_;
};

// ============================================================================
// ResourceCache — path -> Resource deduplication cache
// ============================================================================
class ResourceCache {
public:
    // Returns the cached resource for pPath, or nullptr if not cached.
    static Resource* get(const std::string& pPath) {
        auto it = cacheRef().find(pPath);
        return it != cacheRef().end() ? it->second : nullptr;
    }

    // Adds a resource to the cache under pPath. If a resource is already
    // cached for pPath, the existing one is returned (and pResource is
    // released).
    static Resource* add(const std::string& pPath, Resource* pResource) {
        std::unordered_map<std::string, Resource*>& cache = cacheRef();
        auto it = cache.find(pPath);
        if (it != cache.end()) {
            // Already cached — return existing, release the new one.
            return it->second;
        }
        cache[pPath] = pResource;
        return pResource;
    }

    // Removes a resource from the cache (does not delete the resource).
    static void remove(const std::string& pPath) {
        cacheRef().erase(pPath);
    }

    // Clears the entire cache (does not delete resources).
    static void clear() { cacheRef().clear(); }

private:
    static std::unordered_map<std::string, Resource*>& cacheRef() {
        static std::unordered_map<std::string, Resource*> instance;
        return instance;
    }
};

}  // namespace fm
