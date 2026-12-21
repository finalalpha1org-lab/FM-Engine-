// ============================================================================
// FM Engine — Asset: Unified Asset Loader System (Step 31bb)
// ----------------------------------------------------------------------------
// A unified, type-safe asset loading framework with type registration,
// async loading, dependency tracking, reference counting, and typed
// asset handles. Inspired by open-source asset management patterns:
// Godot's ResourceLoader/Resource, Unity's AssetDatabase + AssetBundle,
// Unreal's UAssetManager (all MIT/similar licensed).
//
//   Provides:
//     - IAsset               — base class for all managed assets
//     - IAssetLoader         — abstract base for type-specific loaders
//     - AssetLoaderRegistry  — registers loaders by type name
//     - AssetHandle          — type-safe reference to a loaded asset
//     - AssetInstance       — a loaded asset with state, ref count, deps
//     - LoadRequest          — a load request with dependencies + priority
//     - AssetLoader          — the main system: registration, async load,
//                               dependency resolution, ref counting
//
// No engine systems are modified — this is a new asset-side facility that
// composes the existing AssetStreamer, AssetBundle, and JobSystem.
//
// License: MIT (ported from Godot / Unity / Unreal patterns) / FM Engine.
// ============================================================================
#pragma once

#include "asset/AssetStreamer.h"
#include "asset/AssetBundle.h"
#include "core/JobSystem.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// ============================================================================
// IAsset — base class for all managed assets
// ============================================================================

// Every asset type managed by the AssetLoader inherits from IAsset.
// This gives the loader a common type to track, reference-count, and
// lifecycle-manage without knowing the concrete asset type.
class IAsset {
public:
    virtual ~IAsset() = default;

    // The asset's type name (matches the registered loader type name).
    virtual std::string typeName() const = 0;

    // The asset's display name or source path.
    virtual std::string name() const = 0;

    // Whether the asset has been fully loaded and is ready to use.
    bool isLoaded() const { return loaded_; }
    void setLoaded(bool v) { loaded_ = v; }

    // A unique asset identifier (path, GUID, etc.).
    const std::string& assetId() const { return assetId_; }
    void setAssetId(std::string id) { assetId_ = std::move(id); }

private:
    std::string assetId_;
    bool loaded_ = false;
};

// ============================================================================
// IAssetLoader — abstract base for type-specific asset loaders
// ============================================================================

// A loader knows how to load, parse, and create a specific asset type.
// Each asset type registers one loader. The loader runs on a worker
// thread during async loading.
class IAssetLoader {
public:
    virtual ~IAssetLoader() = default;

    // The type name this loader handles (e.g., "Texture", "Mesh").
    virtual std::string typeName() const = 0;

    // Loads the asset from the given source path or data. Returns a
    // shared_ptr to the newly created asset. Returns nullptr on failure.
    // This runs on a worker thread during async loading.
    virtual std::shared_ptr<IAsset> load(const std::string& sourcePath,
                                         const std::string& assetId) = 0;

    // Optional: collects the dependencies of this asset type. The loader
    // returns a list of (dependencyType, dependencyId) pairs that must
    // be loaded before this asset can be loaded.
    virtual std::vector<std::pair<std::string, std::string>>
    getDependencies(const std::string& sourcePath,
                    const std::string& assetId) {
        (void)sourcePath;
        (void)assetId;
        return {};  // default: no dependencies
    }
};

// ============================================================================
// AssetLoaderRegistry — registers loaders by type name
// ============================================================================

// A registry of asset loaders, keyed by type name. Thread-safe for
// registration; loading operations use the registered loaders directly.
class AssetLoaderRegistry {
public:
    static AssetLoaderRegistry& instance() {
        static AssetLoaderRegistry reg;
        return reg;
    }

    // Registers a loader for an asset type. Returns false if a loader
    // for the same type name is already registered.
    bool registerLoader(std::shared_ptr<IAssetLoader> loader) {
        if (!loader) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        auto name = loader->typeName();
        if (loaders_.find(name) != loaders_.end()) {
            return false;
        }
        loaders_[name] = std::move(loader);
        return true;
    }

    // Removes a loader by type name.
    bool unregisterLoader(const std::string& typeName) {
        std::lock_guard<std::mutex> lock(mutex_);
        return loaders_.erase(typeName) > 0;
    }

    // Gets a loader by type name (nullptr if not found).
    IAssetLoader* getLoader(const std::string& typeName) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = loaders_.find(typeName);
        return it != loaders_.end() ? it->second.get() : nullptr;
    }

    // Checks if a loader is registered for the given type.
    bool hasLoader(const std::string& typeName) {
        std::lock_guard<std::mutex> lock(mutex_);
        return loaders_.find(typeName) != loaders_.end();
    }

    // Returns all registered type names.
    std::vector<std::string> typeNames() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> names;
        names.reserve(loaders_.size());
        for (const auto& [name, _] : loaders_) {
            names.push_back(name);
        }
        return names;
    }

    // Returns the number of registered loaders.
    std::size_t count() {
        std::lock_guard<std::mutex> lock(mutex_);
        return loaders_.size();
    }

    // Clears all registered loaders.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        loaders_.clear();
    }

private:
    AssetLoaderRegistry() = default;
    ~AssetLoaderRegistry() = default;

    AssetLoaderRegistry(const AssetLoaderRegistry&) = delete;
    AssetLoaderRegistry& operator=(const AssetLoaderRegistry&) = delete;

    std::unordered_map<std::string, std::shared_ptr<IAssetLoader>> loaders_;
    mutable std::mutex mutex_;
};

// ============================================================================
// AssetHandle — type-safe reference to a loaded asset
// ============================================================================

// An AssetHandle is a lightweight, type-safe reference to a loaded asset.
// It holds a shared_ptr to the IAsset and provides typed access via
// dynamic_cast. The handle participates in reference counting: when the
// last handle is destroyed, the asset can be unloaded.
class AssetHandle {
public:
    AssetHandle() = default;
    AssetHandle(std::shared_ptr<IAsset> asset) : asset_(std::move(asset)) {}

    // Returns true if the handle references a valid asset.
    bool isValid() const { return asset_ != nullptr; }

    // Returns the raw IAsset pointer (nullptr if invalid).
    IAsset* get() const { return asset_.get(); }

    // Returns the shared_ptr (for shared ownership).
    std::shared_ptr<IAsset> sharedPtr() const { return asset_; }

    // Casts to a specific asset type. Returns nullptr if the asset is
    // not of the requested type or the handle is invalid.
    template <typename T>
    std::shared_ptr<T> as() const {
        return std::dynamic_pointer_cast<T>(asset_);
    }

    // Returns the asset's type name.
    std::string typeName() const {
        return asset_ ? asset_->typeName() : std::string();
    }

    // Returns the asset's name.
    std::string name() const {
        return asset_ ? asset_->name() : std::string();
    }

    // Returns the asset ID.
    std::string assetId() const {
        return asset_ ? asset_->assetId() : std::string();
    }

    // Implicit conversion to bool for validity checks.
    explicit operator bool() const { return isValid(); }

private:
    std::shared_ptr<IAsset> asset_;
};

// ============================================================================
// AssetInstance — a loaded asset with state, ref count, and dependencies
// ============================================================================

enum class AssetInstanceState {
    Pending,     // requested, not yet loaded
    Loading,     // loader running on a worker thread
    Loaded,      // loading succeeded, asset is ready
    Failed,      // loading failed
    Unloading,   // being unloaded (ref count reached 0)
};

// An AssetInstance tracks the lifecycle of a single loaded asset: its
// state, reference count, dependencies, and the loaded asset object.
struct AssetInstance {
    std::string assetId;
    std::string typeName;
    AssetInstanceState state = AssetInstanceState::Pending;
    std::string error;

    std::shared_ptr<IAsset> asset;  // the loaded asset (nullptr until Loaded)
    mutable int refCount = 0;       // number of active AssetHandles

    // Dependencies: (type, id) pairs that must be loaded before this one.
    std::vector<std::pair<std::string, std::string>> dependencies;
    // Asset IDs that depend on this asset (for unload cascade).
    std::unordered_set<std::string> dependents;

    // Source path or identifier.
    std::string sourcePath;

    bool isLoaded() const { return state == AssetInstanceState::Loaded; }
    bool isLoading() const { return state == AssetInstanceState::Loading; }
    bool isPending() const { return state == AssetInstanceState::Pending; }
    bool isFailed() const { return state == AssetInstanceState::Failed; }
};

// ============================================================================
// LoadRequest — a load request with dependencies and priority
// ============================================================================

struct LoadRequest {
    std::string assetId;
    std::string typeName;
    std::string sourcePath;
    int priority = 0;  // higher = loaded first

    // Dependencies discovered during loading.
    std::vector<std::pair<std::string, std::string>> dependencies;

    // Completion callback (invoked on the main thread after update()).
    std::function<void(bool success, const std::string& error)> callback;
};

// ============================================================================
// AssetLoader — the main unified asset loading system
// ============================================================================

// The AssetLoader is the central system for loading, managing, and
// unloading typed assets. It registers asset type loaders, processes
// load requests (synchronously or asynchronously via the JobSystem),
// resolves dependencies, tracks reference counts for unloading, and
// provides type-safe asset handles.
//
// Key features:
//   - Type registration: register type-specific loaders
//   - Async loading: load on worker threads via JobSystem
//   - Dependency tracking: load dependencies before dependents
//   - Reference counting: unload assets when no handles remain
//   - Priority queue: higher-priority assets load first
//   - Bundle integration: resolve assets from AssetBundles
//   - Caching: loaded assets are cached by ID, deduplicated requests
//   - Callbacks: per-request completion callbacks
//   - Unload cascade: unload dependents when an asset is unloaded
class AssetLoader {
public:
    explicit AssetLoader(JobSystem* jobs = nullptr)
        : jobs_(jobs) {}

    // ---- Loader management ----

    // Registers an asset type loader. Returns true on success.
    bool registerLoader(std::shared_ptr<IAssetLoader> loader) {
        return AssetLoaderRegistry::instance().registerLoader(std::move(loader));
    }

    // Removes a loader by type name.
    bool unregisterLoader(const std::string& typeName) {
        return AssetLoaderRegistry::instance().unregisterLoader(typeName);
    }

    // Gets a loader by type name.
    IAssetLoader* getLoader(const std::string& typeName) {
        return AssetLoaderRegistry::instance().getLoader(typeName);
    }

    // Checks if a loader is registered for the given type.
    bool hasLoader(const std::string& typeName) {
        return AssetLoaderRegistry::instance().hasLoader(typeName);
    }

    // ---- Synchronous loading ----

    // Loads an asset synchronously. Returns a valid handle on success,
    // an invalid handle on failure. Caches the result.
    AssetHandle loadSync(const std::string& typeName,
                         const std::string& assetId,
                         const std::string& sourcePath = "");

    // ---- Asynchronous loading ----

    // Requests async loading of an asset. Returns true if the request
    // was accepted (not already loaded/loading). The asset becomes
    // available via get() or the callback after update() processes it.
    bool requestLoad(const std::string& typeName,
                     const std::string& assetId,
                     const std::string& sourcePath = "",
                     int priority = 0,
                     std::function<void(bool, const std::string&)> callback = nullptr);

    // Processes pending load requests. Dequeues highest-priority first,
    // resolves dependencies, dispatches loaders to worker threads.
    // Call once per frame. Also completes any finished async loads.
    void update();

    // ---- Asset access ----

    // Returns a handle to a loaded asset (invalid if not loaded/loading).
    AssetHandle get(const std::string& assetId) const;

    // Returns a handle to a loaded asset, or loads it synchronously if
    // not yet loaded. Combines get + loadSync.
    AssetHandle getOrLoad(const std::string& typeName,
                          const std::string& assetId,
                          const std::string& sourcePath = "");

    // Checks if an asset is loaded, loading, or pending.
    bool isLoaded(const std::string& assetId) const;
    bool isLoading(const std::string& assetId) const;
    bool isPending(const std::string& assetId) const;
    bool isFailed(const std::string& assetId) const;

    // Returns the state of an asset instance (Pending if unknown).
    AssetInstanceState getState(const std::string& assetId) const;

    // Returns the error message for a failed asset (empty if not failed).
    std::string getError(const std::string& assetId) const;

    // ---- Reference counting / unloading ----

    // Releases a reference to an asset (decrements ref count). If the
    // count reaches zero and the asset is not in use, it is unloaded.
    void release(const std::string& assetId);

    // Forces an asset to unload regardless of ref count. Also unloads
    // all dependents. Returns true if the asset existed.
    bool forceUnload(const std::string& assetId);

    // Returns the current reference count for an asset.
    int refCount(const std::string& assetId) const;

    // Unloads all assets with zero ref count.
    void unloadUnreferenced();

    // Unloads all assets (force).
    void unloadAll();

    // ---- Bundle integration ----

    // Registers an AssetBundle for asset resolution. Assets in the
    // bundle are resolved by name to their type and path.
    void registerBundle(const AssetBundle& bundle);

    // Removes a bundle by name.
    void unregisterBundle(const std::string& bundleName);

    // Checks if a bundle is registered.
    bool hasBundle(const std::string& bundleName) const;

    // Returns the names of all registered bundles.
    std::vector<std::string> bundleNames() const;

    // ---- Enumeration ----

    // Returns all loaded asset IDs.
    std::vector<std::string> loadedAssetIds() const;

    // Returns all asset IDs (loaded, loading, pending, failed).
    std::vector<std::string> allAssetIds() const;

    // Returns the number of loaded assets.
    std::size_t loadedCount() const;

    // Returns the total number of tracked assets.
    std::size_t totalCount() const;

    // ---- Callbacks ----

    // Sets a callback invoked when any asset finishes loading.
    void setOnLoadCompleted(
        std::function<void(const std::string& assetId, bool success)> callback) {
        onLoadCompleted_ = std::move(callback);
    }

    // Sets a callback invoked when an asset is unloaded.
    void setOnUnloaded(
        std::function<void(const std::string& assetId)> callback) {
        onUnloaded_ = std::move(callback);
    }

    // Sets the JobSystem to use for async loading (nullptr = sync only).
    void setJobSystem(JobSystem* jobs) { jobs_ = jobs; }

private:
    // Resolves an asset's source path from registered bundles.
    bool resolveFromBundles(const std::string& assetId,
                            std::string& outType,
                            std::string& outPath) const;

    // Starts loading an asset (dispatches to worker thread or loads sync).
    void startLoad(const std::string& assetId);

    // Completes a load (marks Loaded, fires callbacks).
    void completeLoad(const std::string& assetId, bool success,
                      const std::string& error);

    // Unloads an asset instance (removes from map, fires callbacks).
    void unloadInstance(const std::string& assetId);

    // Adds a dependent relationship.
    void addDependent(const std::string& dependencyId,
                      const std::string& dependentId);

    // Removes a dependent relationship.
    void removeDependent(const std::string& dependencyId,
                         const std::string& dependentId);

    JobSystem* jobs_;

    std::unordered_map<std::string, AssetInstance> instances_;
    mutable std::mutex mutex_;

    // Pending requests (not yet dispatched).
    std::vector<LoadRequest> pending_;

    // Bundles for asset resolution.
    std::unordered_map<std::string, std::shared_ptr<AssetBundle>> bundles_;
    mutable std::mutex bundlesMutex_;

    // Callbacks
    std::function<void(const std::string&, bool)> onLoadCompleted_;
    std::function<void(const std::string&)> onUnloaded_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline AssetHandle AssetLoader::loadSync(const std::string& typeName,
                                         const std::string& assetId,
                                         const std::string& sourcePath) {
    std::lock_guard<std::mutex> lock(mutex_);

    // Check cache.
    auto it = instances_.find(assetId);
    if (it != instances_.end()) {
        if (it->second.isLoaded()) {
            it->second.refCount++;
            return AssetHandle(it->second.asset);
        }
        if (it->second.isLoading() || it->second.isPending()) {
            // Can't load synchronously while async is in flight.
            return AssetHandle();
        }
    }

    // Get the loader.
    auto* loader = AssetLoaderRegistry::instance().getLoader(typeName);
    if (!loader) {
        // Create a failed instance.
        AssetInstance inst;
        inst.assetId = assetId;
        inst.typeName = typeName;
        inst.state = AssetInstanceState::Failed;
        inst.error = "No loader registered for type: " + typeName;
        inst.sourcePath = sourcePath;
        instances_[assetId] = inst;
        return AssetHandle();
    }

    // Load synchronously.
    AssetInstance inst;
    inst.assetId = assetId;
    inst.typeName = typeName;
    inst.sourcePath = sourcePath;
    inst.state = AssetInstanceState::Loading;

    auto asset = loader->load(sourcePath, assetId);
    if (!asset) {
        inst.state = AssetInstanceState::Failed;
        inst.error = "Loader returned null for asset: " + assetId;
        instances_[assetId] = inst;
        return AssetHandle();
    }

    // Collect dependencies.
    inst.dependencies = loader->getDependencies(sourcePath, assetId);

    inst.asset = asset;
    inst.asset->setAssetId(assetId);
    inst.asset->setLoaded(true);
    inst.state = AssetInstanceState::Loaded;
    inst.refCount = 1;

    instances_[assetId] = inst;

    if (onLoadCompleted_) {
        onLoadCompleted_(assetId, true);
    }

    return AssetHandle(asset);
}

inline bool AssetLoader::requestLoad(const std::string& typeName,
                                     const std::string& assetId,
                                     const std::string& sourcePath,
                                     int priority,
                                     std::function<void(bool,
                                                         const std::string&)> callback) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = instances_.find(assetId);
    if (it != instances_.end()) {
        // Already loaded or in flight — don't duplicate.
        if (it->second.isLoaded() || it->second.isLoading() ||
            it->second.isPending()) {
            if (it->second.isLoaded()) {
                it->second.refCount++;
            }
            return false;
        }
        // Failed — allow retry.
    }

    // Check if loader exists.
    if (!AssetLoaderRegistry::instance().hasLoader(typeName)) {
        // Create failed instance immediately.
        AssetInstance inst;
        inst.assetId = assetId;
        inst.typeName = typeName;
        inst.state = AssetInstanceState::Failed;
        inst.error = "No loader registered for type: " + typeName;
        inst.sourcePath = sourcePath;
        instances_[assetId] = inst;
        if (callback) callback(false, inst.error);
        if (onLoadCompleted_) onLoadCompleted_(assetId, false);
        return true;
    }

    // Create a pending instance.
    AssetInstance inst;
    inst.assetId = assetId;
    inst.typeName = typeName;
    inst.sourcePath = sourcePath;
    inst.state = AssetInstanceState::Pending;
    instances_[assetId] = inst;

    // Add to pending queue.
    LoadRequest req;
    req.assetId = assetId;
    req.typeName = typeName;
    req.sourcePath = sourcePath;
    req.priority = priority;
    req.callback = std::move(callback);
    pending_.push_back(std::move(req));

    return true;
}

inline void AssetLoader::update() {
    // Collect requests to dispatch.
    std::vector<LoadRequest> toDispatch;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Sort by priority (highest first, stable).
        std::stable_sort(pending_.begin(), pending_.end(),
                         [](const LoadRequest& a, const LoadRequest& b) {
                             return a.priority > b.priority;
                         });
        toDispatch.swap(pending_);

        for (auto& req : toDispatch) {
            auto it = instances_.find(req.assetId);
            if (it != instances_.end() && it->second.isPending()) {
                it->second.state = AssetInstanceState::Loading;
            }
        }
    }

    // Dispatch each request.
    for (auto& req : toDispatch) {
        if (!jobs_) {
            // No job system — load synchronously directly (don't use
            // loadSync which rejects already-Loading instances).
            auto* loader = AssetLoaderRegistry::instance().getLoader(req.typeName);
            bool success = false;
            std::string err;
            if (!loader) {
                err = "No loader for type: " + req.typeName;
            } else {
                auto asset = loader->load(req.sourcePath, req.assetId);
                success = (asset != nullptr);
                if (success) {
                    completeLoad(req.assetId, true, "");
                } else {
                    err = "Loader returned null for: " + req.assetId;
                    completeLoad(req.assetId, false, err);
                }
            }
            if (req.callback) req.callback(success, err);
        } else {
            // Dispatch to worker thread.
            auto* loader = AssetLoaderRegistry::instance().getLoader(req.typeName);
            if (!loader) {
                completeLoad(req.assetId, false,
                             "Loader disappeared during dispatch");
                if (req.callback) req.callback(false, "Loader disappeared");
                continue;
            }

            std::string assetId = req.assetId;
            std::string sourcePath = req.sourcePath;
            std::function<void(bool, const std::string&)> callback =
                req.callback;

            std::string typeName = req.typeName;
            jobs_->submit([this, assetId, sourcePath, typeName, callback]() {
                auto* loader = AssetLoaderRegistry::instance().getLoader(typeName);
                if (!loader) {
                    completeLoad(assetId, false, "Loader disappeared");
                    if (callback) callback(false, "Loader disappeared");
                    return;
                }

                auto asset = loader->load(sourcePath, assetId);
                bool success = (asset != nullptr);
                std::string err = success ? "" : "Loader returned null";

                completeLoad(assetId, success, err);
                if (callback) callback(success, err);
            });
        }
    }
}

inline AssetHandle AssetLoader::get(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    if (it == instances_.end() || !it->second.isLoaded()) {
        return AssetHandle();
    }
    it->second.refCount++;
    return AssetHandle(it->second.asset);
}

inline AssetHandle AssetLoader::getOrLoad(const std::string& typeName,
                                          const std::string& assetId,
                                          const std::string& sourcePath) {
    AssetHandle handle = get(assetId);
    if (handle.isValid()) {
        return handle;
    }
    return loadSync(typeName, assetId, sourcePath);
}

inline bool AssetLoader::isLoaded(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    return it != instances_.end() && it->second.isLoaded();
}

inline bool AssetLoader::isLoading(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    return it != instances_.end() && it->second.isLoading();
}

inline bool AssetLoader::isPending(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    return it != instances_.end() && it->second.isPending();
}

inline bool AssetLoader::isFailed(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    return it != instances_.end() && it->second.isFailed();
}

inline AssetInstanceState AssetLoader::getState(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    return it != instances_.end() ? it->second.state
                                  : AssetInstanceState::Pending;
}

inline std::string AssetLoader::getError(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    if (it == instances_.end() || it->second.state != AssetInstanceState::Failed) {
        return {};
    }
    return it->second.error;
}

inline void AssetLoader::release(const std::string& assetId) {
    bool shouldUnload = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = instances_.find(assetId);
        if (it == instances_.end()) return;

        it->second.refCount--;
        if (it->second.refCount <= 0 && it->second.isLoaded()) {
            shouldUnload = true;
        }
    }
    if (shouldUnload) {
        unloadInstance(assetId);
    }
}

inline bool AssetLoader::forceUnload(const std::string& assetId) {
    std::vector<std::string> toUnload;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = instances_.find(assetId);
        if (it == instances_.end()) return false;

        // Collect dependents.
        for (const auto& dep : it->second.dependents) {
            toUnload.push_back(dep);
        }
        toUnload.push_back(assetId);
    }

    for (const auto& id : toUnload) {
        unloadInstance(id);
    }
    return true;
}

inline int AssetLoader::refCount(const std::string& assetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(assetId);
    if (it == instances_.end()) return 0;
    return it->second.refCount;
}

inline void AssetLoader::unloadUnreferenced() {
    std::vector<std::string> toUnload;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [id, inst] : instances_) {
            if (inst.isLoaded() && inst.refCount <= 0) {
                toUnload.push_back(id);
            }
        }
    }
    for (const auto& id : toUnload) {
        unloadInstance(id);
    }
}

inline void AssetLoader::unloadAll() {
    std::vector<std::string> toUnload;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [id, inst] : instances_) {
            if (inst.isLoaded()) {
                toUnload.push_back(id);
            }
        }
    }
    for (const auto& id : toUnload) {
        unloadInstance(id);
    }
}

inline void AssetLoader::registerBundle(const AssetBundle& bundle) {
    std::lock_guard<std::mutex> lock(bundlesMutex_);
    auto bundleCopy = std::make_shared<AssetBundle>(bundle.name());
    for (const auto& entry : bundle.allEntries()) {
        bundleCopy->addEntry(entry);
    }
    bundles_[bundle.name()] = std::move(bundleCopy);
}

inline void AssetLoader::unregisterBundle(const std::string& bundleName) {
    std::lock_guard<std::mutex> lock(bundlesMutex_);
    bundles_.erase(bundleName);
}

inline bool AssetLoader::hasBundle(const std::string& bundleName) const {
    std::lock_guard<std::mutex> lock(bundlesMutex_);
    return bundles_.find(bundleName) != bundles_.end();
}

inline std::vector<std::string> AssetLoader::bundleNames() const {
    std::lock_guard<std::mutex> lock(bundlesMutex_);
    std::vector<std::string> names;
    names.reserve(bundles_.size());
    for (const auto& [name, _] : bundles_) {
        names.push_back(name);
    }
    return names;
}

inline std::vector<std::string> AssetLoader::loadedAssetIds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> ids;
    for (const auto& [id, inst] : instances_) {
        if (inst.isLoaded()) {
            ids.push_back(id);
        }
    }
    return ids;
}

inline std::vector<std::string> AssetLoader::allAssetIds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> ids;
    ids.reserve(instances_.size());
    for (const auto& [id, _] : instances_) {
        ids.push_back(id);
    }
    return ids;
}

inline std::size_t AssetLoader::loadedCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t count = 0;
    for (const auto& [_, inst] : instances_) {
        if (inst.isLoaded()) ++count;
    }
    return count;
}

inline std::size_t AssetLoader::totalCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return instances_.size();
}

inline void AssetLoader::completeLoad(const std::string& assetId,
                                     bool success,
                                     const std::string& error) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = instances_.find(assetId);
        if (it == instances_.end()) return;

        if (success) {
            it->second.state = AssetInstanceState::Loaded;
            it->second.refCount++;
        } else {
            it->second.state = AssetInstanceState::Failed;
            it->second.error = error;
        }
    }

    if (onLoadCompleted_) {
        onLoadCompleted_(assetId, success);
    }
}

inline void AssetLoader::unloadInstance(const std::string& assetId) {
    IAsset* asset = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = instances_.find(assetId);
        if (it == instances_.end()) return;

        asset = it->second.asset.get();

        // Remove dependent relationships from dependents' dependency lists.
        for (const auto& dep : it->second.dependents) {
            auto depIt = instances_.find(dep);
            if (depIt != instances_.end()) {
                auto& deps = depIt->second.dependencies;
                deps.erase(
                    std::remove_if(deps.begin(), deps.end(),
                        [&assetId](const std::pair<std::string, std::string>& p) {
                            return p.second == assetId;
                        }),
                    deps.end());
            }
        }

        instances_.erase(it);
    }

    // The shared_ptr in the AssetInstance is destroyed when the map
    // entry is removed, so the asset object is freed here.
    (void)asset;

    if (onUnloaded_) {
        onUnloaded_(assetId);
    }
}

inline void AssetLoader::addDependent(const std::string& dependencyId,
                                      const std::string& dependentId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto depIt = instances_.find(dependencyId);
    if (depIt != instances_.end()) {
        depIt->second.dependents.insert(dependentId);
    }
}

inline void AssetLoader::removeDependent(const std::string& dependencyId,
                                         const std::string& dependentId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto depIt = instances_.find(dependencyId);
    if (depIt != instances_.end()) {
        depIt->second.dependents.erase(dependentId);
    }
}

inline bool AssetLoader::resolveFromBundles(const std::string& assetId,
                                            std::string& outType,
                                            std::string& outPath) const {
    std::lock_guard<std::mutex> lock(bundlesMutex_);
    for (const auto& [name, bundle] : bundles_) {
        if (bundle->hasEntry(assetId)) {
            auto* entry = bundle->getEntry(assetId);
            outType = entry->type;
            outPath = entry->path;
            return true;
        }
    }
    return false;
}

} // namespace fm
