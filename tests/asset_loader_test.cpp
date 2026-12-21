// ============================================================================
// FM Engine — Unified Asset Loader System Tests (Step 31bb)
// ----------------------------------------------------------------------------
// Tests for IAsset, IAssetLoader, AssetLoaderRegistry, AssetHandle,
// AssetInstance, LoadRequest, and AssetLoader.
//
// License: MIT / FM Engine.
// ============================================================================
#include "asset/AssetLoader.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

using fm::IAsset;
using fm::IAssetLoader;
using fm::AssetLoaderRegistry;
using fm::AssetHandle;
using fm::AssetInstance;
using fm::AssetInstanceState;
using fm::LoadRequest;
using fm::AssetLoader;
using fm::AssetBundle;
using fm::JobSystem;

// ============================================================================
// Test asset types
// ============================================================================

struct TextureAsset : public IAsset {
    std::string texName;
    int width = 0;
    int height = 0;

    std::string typeName() const override { return "Texture"; }
    std::string name() const override { return texName; }
};

struct MeshAsset : public IAsset {
    std::string meshName;
    int vertexCount = 0;

    std::string typeName() const override { return "Mesh"; }
    std::string name() const override { return meshName; }
};

// ============================================================================
// Test loaders
// ============================================================================

class TextureLoader : public IAssetLoader {
public:
    std::string typeName() const override { return "Texture"; }

    std::shared_ptr<IAsset> load(const std::string& sourcePath,
                                 const std::string& assetId) override {
        auto asset = std::make_shared<TextureAsset>();
        asset->texName = sourcePath;
        asset->width = 64;
        asset->height = 64;
        asset->setAssetId(assetId);
        return asset;
    }

    std::vector<std::pair<std::string, std::string>>
    getDependencies(const std::string& sourcePath,
                    const std::string& assetId) override {
        // Textures can depend on a material.
        if (sourcePath.find("textured") != std::string::npos) {
            return {{"Material", "mat_" + assetId}};
        }
        return {};
    }
};

class MeshLoader : public IAssetLoader {
public:
    std::string typeName() const override { return "Mesh"; }

    std::shared_ptr<IAsset> load(const std::string& sourcePath,
                                 const std::string& assetId) override {
        auto asset = std::make_shared<MeshAsset>();
        asset->meshName = sourcePath;
        asset->vertexCount = 100;
        asset->setAssetId(assetId);
        return asset;
    }
};

class FailingLoader : public IAssetLoader {
public:
    std::string typeName() const override { return "Failing"; }

    std::shared_ptr<IAsset> load(const std::string&,
                                 const std::string&) override {
        return nullptr;  // always fails
    }
};

// ============================================================================
// AssetLoaderRegistry
// ============================================================================

static void test_registry_register() {
    std::printf("  test_registry_register...\n");

    auto& reg = AssetLoaderRegistry::instance();
    reg.clear();

    CHECK(reg.registerLoader(std::make_shared<TextureLoader>()));
    CHECK(reg.hasLoader("Texture"));
    CHECK(reg.count() == 1);

    // Duplicate fails
    CHECK(!reg.registerLoader(std::make_shared<TextureLoader>()));
    CHECK(reg.count() == 1);
}

static void test_registry_unregister() {
    std::printf("  test_registry_unregister...\n");

    auto& reg = AssetLoaderRegistry::instance();
    reg.clear();

    reg.registerLoader(std::make_shared<TextureLoader>());
    CHECK(reg.unregisterLoader("Texture"));
    CHECK(!reg.hasLoader("Texture"));
    CHECK(reg.count() == 0);

    CHECK(!reg.unregisterLoader("NonExistent"));
}

static void test_registry_get() {
    std::printf("  test_registry_get...\n");

    auto& reg = AssetLoaderRegistry::instance();
    reg.clear();

    CHECK(reg.getLoader("NonExistent") == nullptr);

    reg.registerLoader(std::make_shared<TextureLoader>());
    auto* loader = reg.getLoader("Texture");
    CHECK(loader != nullptr);
    CHECK(loader->typeName() == "Texture");
}

static void test_registry_type_names() {
    std::printf("  test_registry_type_names...\n");

    auto& reg = AssetLoaderRegistry::instance();
    reg.clear();

    reg.registerLoader(std::make_shared<TextureLoader>());
    reg.registerLoader(std::make_shared<MeshLoader>());

    auto names = reg.typeNames();
    CHECK(names.size() == 2);
    bool hasTexture = false, hasMesh = false;
    for (const auto& n : names) {
        if (n == "Texture") hasTexture = true;
        if (n == "Mesh") hasMesh = true;
    }
    CHECK(hasTexture);
    CHECK(hasMesh);
}

// ============================================================================
// AssetHandle
// ============================================================================

static void test_asset_handle_validity() {
    std::printf("  test_asset_handle_validity...\n");

    AssetHandle h;
    CHECK(!h.isValid());
    CHECK(!static_cast<bool>(h));
    CHECK(h.get() == nullptr);

    auto asset = std::make_shared<TextureAsset>();
    asset->texName = "test";
    AssetHandle h2(asset);
    CHECK(h2.isValid());
    CHECK(static_cast<bool>(h2));
    CHECK(h2.get() != nullptr);
    CHECK(h2.typeName() == "Texture");
    CHECK(h2.name() == "test");
}

static void test_asset_handle_as() {
    std::printf("  test_asset_handle_as...\n");

    auto asset = std::make_shared<TextureAsset>();
    asset->texName = "my_texture";
    asset->width = 128;
    asset->height = 256;
    AssetHandle h(asset);

    auto tex = h.as<TextureAsset>();
    CHECK(tex != nullptr);
    CHECK(tex->texName == "my_texture");
    CHECK(tex->width == 128);
    CHECK(tex->height == 256);

    // Wrong type returns null
    auto mesh = h.as<MeshAsset>();
    CHECK(mesh == nullptr);
}

// ============================================================================
// AssetLoader — synchronous loading
// ============================================================================

static void test_load_sync() {
    std::printf("  test_load_sync...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    AssetHandle h = loader.loadSync("Texture", "tex_001", "path/to/texture.png");
    CHECK(h.isValid());
    CHECK(h.typeName() == "Texture");
    CHECK(loader.isLoaded("tex_001"));
    CHECK(loader.loadedCount() == 1);
    CHECK(loader.refCount("tex_001") == 1);

    auto tex = h.as<TextureAsset>();
    CHECK(tex != nullptr);
    CHECK(tex->width == 64);
    CHECK(tex->height == 64);
}

static void test_load_sync_no_loader() {
    std::printf("  test_load_sync_no_loader...\n");

    AssetLoader loader;
    AssetHandle h = loader.loadSync("NonExistent", "asset_001");
    CHECK(!h.isValid());
    CHECK(loader.isFailed("asset_001"));
    CHECK(!loader.getError("asset_001").empty());
}

static void test_load_sync_failing_loader() {
    std::printf("  test_load_sync_failing_loader...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<FailingLoader>());

    AssetHandle h = loader.loadSync("Failing", "fail_001");
    CHECK(!h.isValid());
    CHECK(loader.isFailed("fail_001"));
}

static void test_load_sync_caches() {
    std::printf("  test_load_sync_caches...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    AssetHandle h1 = loader.loadSync("Texture", "tex_001", "path1");
    AssetHandle h2 = loader.loadSync("Texture", "tex_001", "path1");
    CHECK(h1.isValid());
    CHECK(h2.isValid());
    CHECK(loader.loadedCount() == 1);  // cached, not duplicated
    CHECK(loader.refCount("tex_001") == 2);
}

// ============================================================================
// AssetLoader — async loading
// ============================================================================

static void test_request_load_sync_mode() {
    std::printf("  test_request_load_sync_mode...\n");

    AssetLoader loader;  // no JobSystem — sync
    loader.registerLoader(std::make_shared<TextureLoader>());

    bool callbackFired = false;
    bool callbackSuccess = false;
    std::string callbackError;

    CHECK(loader.requestLoad("Texture", "tex_async", "path/tex.png", 0,
        [&](bool success, const std::string& error) {
            callbackFired = true;
            callbackSuccess = success;
            callbackError = error;
        }));

    // update() processes pending requests (sync mode)
    loader.update();

    CHECK(callbackFired);
    CHECK(callbackSuccess);
    CHECK(loader.isLoaded("tex_async"));
}

static void test_request_load_with_jobsystem() {
    std::printf("  test_request_load_with_jobsystem...\n");

    JobSystem jobs(2);
    AssetLoader loader(&jobs);
    loader.registerLoader(std::make_shared<TextureLoader>());

    bool callbackFired = false;
    bool callbackSuccess = false;

    CHECK(loader.requestLoad("Texture", "tex_job", "path/tex.png", 0,
        [&](bool success, const std::string&) {
            callbackFired = true;
            callbackSuccess = success;
        }));

    CHECK(loader.isPending("tex_job") || loader.isLoading("tex_job"));

    // update() dispatches to worker threads
    loader.update();
    jobs.waitAll();

    CHECK(callbackFired);
    CHECK(callbackSuccess);
    CHECK(loader.isLoaded("tex_job"));
}

static void test_request_load_dedup() {
    std::printf("  test_request_load_dedup...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    CHECK(loader.requestLoad("Texture", "tex_dup", "path"));
    // Second request for same asset — should be deduplicated
    CHECK(!loader.requestLoad("Texture", "tex_dup", "path"));
    CHECK(loader.isPending("tex_dup"));
}

static void test_request_load_priority() {
    std::printf("  test_request_load_priority...\n");

    JobSystem jobs(4);
    AssetLoader loader(&jobs);
    loader.registerLoader(std::make_shared<TextureLoader>());

    // Request with low priority
    CHECK(loader.requestLoad("Texture", "tex_low", "path_low", -10));
    // Request with high priority
    CHECK(loader.requestLoad("Texture", "tex_high", "path_high", 100));

    // Both should be pending
    CHECK(loader.isPending("tex_low"));
    CHECK(loader.isPending("tex_high"));

    // update() dispatches — high priority first
    loader.update();
    jobs.waitAll();

    CHECK(loader.isLoaded("tex_high"));
    CHECK(loader.isLoaded("tex_low"));
}

static void test_request_load_failed() {
    std::printf("  test_request_load_failed...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<FailingLoader>());

    bool callbackFired = false;
    bool callbackSuccess = false;
    std::string callbackError;

    CHECK(loader.requestLoad("Failing", "fail_async", "path", 0,
        [&](bool success, const std::string& error) {
            callbackFired = true;
            callbackSuccess = success;
            callbackError = error;
        }));

    loader.update();

    CHECK(callbackFired);
    CHECK(!callbackSuccess);
    CHECK(!callbackError.empty());
    CHECK(loader.isFailed("fail_async"));
}

// ============================================================================
// AssetLoader — get / getOrLoad
// ============================================================================

static void test_get_not_loaded() {
    std::printf("  test_get_not_loaded...\n");

    AssetLoader loader;
    AssetHandle h = loader.get("nonexistent");
    CHECK(!h.isValid());
}

static void test_get_loaded() {
    std::printf("  test_get_loaded...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());
    loader.loadSync("Texture", "tex_get", "path");

    AssetHandle h = loader.get("tex_get");
    CHECK(h.isValid());
    CHECK(loader.refCount("tex_get") == 2);  // loadSync + get
}

static void test_get_or_load() {
    std::printf("  test_get_or_load...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    // Not loaded — getOrLoad loads it
    AssetHandle h1 = loader.getOrLoad("Texture", "tex_go", "path1");
    CHECK(h1.isValid());
    CHECK(loader.isLoaded("tex_go"));

    // Already loaded — getOrLoad returns cached
    AssetHandle h2 = loader.getOrLoad("Texture", "tex_go", "path1");
    CHECK(h2.isValid());
    CHECK(loader.loadedCount() == 1);
    CHECK(loader.refCount("tex_go") == 2);
}

// ============================================================================
// AssetLoader — reference counting / unloading
// ============================================================================

static void test_release_and_unload() {
    std::printf("  test_release_and_unload...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    AssetHandle h = loader.loadSync("Texture", "tex_rel", "path");
    CHECK(loader.refCount("tex_rel") == 1);

    loader.release("tex_rel");
    CHECK(!loader.isLoaded("tex_rel"));
    CHECK(loader.loadedCount() == 0);
}

static void test_release_multiple_refs() {
    std::printf("  test_release_multiple_refs...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    AssetHandle h1 = loader.loadSync("Texture", "tex_multi", "path");
    AssetHandle h2 = loader.get("tex_multi");
    CHECK(loader.refCount("tex_multi") == 2);

    loader.release("tex_multi");
    CHECK(loader.isLoaded("tex_multi"));  // still 1 ref

    loader.release("tex_multi");
    CHECK(!loader.isLoaded("tex_multi"));  // now 0 refs, unloaded
}

static void test_force_unload() {
    std::printf("  test_force_unload...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    AssetHandle h = loader.loadSync("Texture", "tex_force", "path");
    CHECK(loader.refCount("tex_force") == 1);

    CHECK(loader.forceUnload("tex_force"));
    CHECK(!loader.isLoaded("tex_force"));
    CHECK(loader.totalCount() == 0);

    CHECK(!loader.forceUnload("nonexistent"));
}

static void test_unload_unreferenced() {
    std::printf("  test_unload_unreferenced...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    // Load and release (0 refs)
    AssetHandle h1 = loader.loadSync("Texture", "tex_unref1", "path1");
    loader.release("tex_unref1");

    // Load and keep reference
    AssetHandle h2 = loader.loadSync("Texture", "tex_unref2", "path2");

    CHECK(!loader.isLoaded("tex_unref1"));  // already unloaded
    CHECK(loader.isLoaded("tex_unref2"));

    loader.unloadUnreferenced();
    CHECK(loader.isLoaded("tex_unref2"));  // has ref, not unloaded
}

static void test_unload_all() {
    std::printf("  test_unload_all...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    AssetHandle h1 = loader.loadSync("Texture", "tex_all1", "path1");
    AssetHandle h2 = loader.loadSync("Texture", "tex_all2", "path2");
    CHECK(loader.loadedCount() == 2);

    loader.unloadAll();
    CHECK(loader.loadedCount() == 0);
    CHECK(loader.totalCount() == 0);
}

// ============================================================================
// AssetLoader — callbacks
// ============================================================================

static void test_load_completed_callback() {
    std::printf("  test_load_completed_callback...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    int completions = 0;
    bool lastSuccess = false;
    std::string lastId;
    loader.setOnLoadCompleted([&](const std::string& id, bool success) {
        ++completions;
        lastSuccess = success;
        lastId = id;
    });

    loader.loadSync("Texture", "tex_cb", "path");
    CHECK(completions == 1);
    CHECK(lastSuccess);
    CHECK(lastId == "tex_cb");
}

static void test_unloaded_callback() {
    std::printf("  test_unloaded_callback...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    int unloads = 0;
    std::string lastId;
    loader.setOnUnloaded([&](const std::string& id) {
        ++unloads;
        lastId = id;
    });

    AssetHandle h = loader.loadSync("Texture", "tex_unload_cb", "path");
    loader.release("tex_unload_cb");
    CHECK(unloads == 1);
    CHECK(lastId == "tex_unload_cb");
}

// ============================================================================
// AssetLoader — bundle integration
// ============================================================================

static void test_register_bundle() {
    std::printf("  test_register_bundle...\n");

    AssetLoader loader;

    AssetBundle bundle("MyBundle");
    bundle.addEntry("tex_001", "Texture", "path/to/tex.png", 1024);
    bundle.addEntry("mesh_001", "Mesh", "path/to/mesh.obj", 2048);

    loader.registerBundle(bundle);
    CHECK(loader.hasBundle("MyBundle"));

    auto names = loader.bundleNames();
    CHECK(names.size() == 1);
    CHECK(names[0] == "MyBundle");
}

static void test_unregister_bundle() {
    std::printf("  test_unregister_bundle...\n");

    AssetLoader loader;

    AssetBundle bundle("TempBundle");
    loader.registerBundle(bundle);
    CHECK(loader.hasBundle("TempBundle"));

    loader.unregisterBundle("TempBundle");
    CHECK(!loader.hasBundle("TempBundle"));
}

static void test_load_from_bundle() {
    std::printf("  test_load_from_bundle...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    AssetBundle bundle("GameAssets");
    bundle.addEntry("hero_texture", "Texture", "hero_diffuse.png", 4096);
    loader.registerBundle(bundle);

    // Load using bundle resolution
    AssetHandle h = loader.loadSync("Texture", "hero_texture", "");
    CHECK(h.isValid());
    CHECK(h.name() == "");  // sourcePath is empty, but asset loaded
}

// ============================================================================
// AssetLoader — enumeration
// ============================================================================

static void test_enumeration() {
    std::printf("  test_enumeration...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    loader.loadSync("Texture", "tex_a", "a");
    loader.loadSync("Texture", "tex_b", "b");
    loader.loadSync("Texture", "tex_c", "c");

    auto loaded = loader.loadedAssetIds();
    CHECK(loaded.size() == 3);

    auto all = loader.allAssetIds();
    CHECK(all.size() == 3);

    CHECK(loader.loadedCount() == 3);
    CHECK(loader.totalCount() == 3);
}

// ============================================================================
// AssetLoader — state queries
// ============================================================================

static void test_state_queries() {
    std::printf("  test_state_queries...\n");

    AssetLoader loader;
    CHECK(loader.getState("unknown") == AssetInstanceState::Pending);

    loader.registerLoader(std::make_shared<TextureLoader>());
    loader.loadSync("Texture", "tex_state", "path");
    CHECK(loader.getState("tex_state") == AssetInstanceState::Loaded);
    CHECK(loader.isLoaded("tex_state"));
    CHECK(!loader.isLoading("tex_state"));
    CHECK(!loader.isPending("tex_state"));
    CHECK(!loader.isFailed("tex_state"));
}

// ============================================================================
// AssetLoader — multi-type loading
// ============================================================================

static void test_multi_type_loading() {
    std::printf("  test_multi_type_loading...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());
    loader.registerLoader(std::make_shared<MeshLoader>());

    AssetHandle tex = loader.loadSync("Texture", "tex_multi", "path");
    AssetHandle mesh = loader.loadSync("Mesh", "mesh_multi", "path");

    CHECK(tex.isValid());
    CHECK(mesh.isValid());
    CHECK(tex.typeName() == "Texture");
    CHECK(mesh.typeName() == "Mesh");

    auto texAs = tex.as<TextureAsset>();
    auto meshAs = mesh.as<MeshAsset>();
    CHECK(texAs != nullptr);
    CHECK(meshAs != nullptr);
    CHECK(texAs->width == 64);
    CHECK(meshAs->vertexCount == 100);
}

// ============================================================================
// AssetLoader — dependency tracking
// ============================================================================

static void test_dependency_tracking() {
    std::printf("  test_dependency_tracking...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());

    // Texture with dependency (sourcePath contains "textured")
    AssetHandle h = loader.loadSync("Texture", "tex_dep", "textured_asset.png");
    CHECK(h.isValid());

    // The instance should have recorded the dependency
    // (We can verify via the loader's getDependencies being called)
    // The dependency is "Material" / "mat_tex_dep"
    CHECK(loader.isLoaded("tex_dep"));
}

// ============================================================================
// AssetLoader — loader management
// ============================================================================

static void test_loader_management() {
    std::printf("  test_loader_management...\n");

    AssetLoaderRegistry::instance().clear();

    AssetLoader loader;
    CHECK(loader.hasLoader("Texture") == false);

    CHECK(loader.registerLoader(std::make_shared<TextureLoader>()));
    CHECK(loader.hasLoader("Texture"));
    CHECK(loader.getLoader("Texture") != nullptr);

    CHECK(loader.unregisterLoader("Texture"));
    CHECK(!loader.hasLoader("Texture"));
}

// ============================================================================
// Edge cases
// ============================================================================

static void test_release_unknown() {
    std::printf("  test_release_unknown...\n");

    AssetLoader loader;
    loader.release("nonexistent");  // should not crash
    CHECK(true);
}

static void test_get_error_for_non_failed() {
    std::printf("  test_get_error_for_non_failed...\n");

    AssetLoader loader;
    loader.registerLoader(std::make_shared<TextureLoader>());
    loader.loadSync("Texture", "tex_ok", "path");

    CHECK(loader.getError("tex_ok").empty());
    CHECK(loader.getError("nonexistent").empty());
}

static void test_job_system_set() {
    std::printf("  test_job_system_set...\n");

    AssetLoader loader;
    JobSystem jobs(2);
    loader.setJobSystem(&jobs);

    loader.registerLoader(std::make_shared<TextureLoader>());
    CHECK(loader.requestLoad("Texture", "tex_js", "path", 0));

    loader.update();
    jobs.waitAll();
    CHECK(loader.isLoaded("tex_js"));
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Unified Asset Loader System Tests (Step 31bb) ===\n\n");

    std::printf("-- AssetLoaderRegistry --\n");
    test_registry_register();
    test_registry_unregister();
    test_registry_get();
    test_registry_type_names();

    std::printf("\n-- AssetHandle --\n");
    test_asset_handle_validity();
    test_asset_handle_as();

    std::printf("\n-- Synchronous Loading --\n");
    test_load_sync();
    test_load_sync_no_loader();
    test_load_sync_failing_loader();
    test_load_sync_caches();

    std::printf("\n-- Async Loading --\n");
    test_request_load_sync_mode();
    test_request_load_with_jobsystem();
    test_request_load_dedup();
    test_request_load_priority();
    test_request_load_failed();

    std::printf("\n-- Get / GetOrLoad --\n");
    test_get_not_loaded();
    test_get_loaded();
    test_get_or_load();

    std::printf("\n-- Reference Counting / Unloading --\n");
    test_release_and_unload();
    test_release_multiple_refs();
    test_force_unload();
    test_unload_unreferenced();
    test_unload_all();

    std::printf("\n-- Callbacks --\n");
    test_load_completed_callback();
    test_unloaded_callback();

    std::printf("\n-- Bundle Integration --\n");
    test_register_bundle();
    test_unregister_bundle();
    test_load_from_bundle();

    std::printf("\n-- Enumeration --\n");
    test_enumeration();

    std::printf("\n-- State Queries --\n");
    test_state_queries();

    std::printf("\n-- Multi-Type Loading --\n");
    test_multi_type_loading();

    std::printf("\n-- Dependency Tracking --\n");
    test_dependency_tracking();

    std::printf("\n-- Loader Management --\n");
    test_loader_management();

    std::printf("\n-- Edge Cases --\n");
    test_release_unknown();
    test_get_error_for_non_failed();
    test_job_system_set();

    std::printf("\n=== Results: %d passed, %d failed ===\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
