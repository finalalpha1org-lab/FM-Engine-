// ============================================================================
// FM Engine — Asset Bundle Test (Step 27h)
// ----------------------------------------------------------------------------
// Tests the AssetBundle, AssetBundleEntry, and AssetBundleManager:
// entry management, bundle serialization, cross-bundle resolution,
// and bulk serialization.
// ============================================================================

#include "asset/AssetBundle.h"

#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// ---- AssetBundleEntry ----

static void test_entry_defaults() {
    SECTION("AssetBundleEntry: Defaults");
    fm::AssetBundleEntry entry;
    CHECK(entry.name.empty(), "Default name empty");
    CHECK(entry.type.empty(), "Default type empty");
    CHECK(entry.size == 0, "Default size 0");
    CHECK(entry.metadata.empty(), "Default metadata empty");
}

static void test_entry_json_roundtrip() {
    SECTION("AssetBundleEntry: JSON Roundtrip");
    fm::AssetBundleEntry entry;
    entry.name = "hero_mesh";
    entry.type = "mesh";
    entry.path = "assets/hero.fbx";
    entry.size = 1234567;
    entry.metadata = "{\"lod\":3}";

    fm::JsonValue j = entry.toJson();
    CHECK(j.type() == fm::JsonValue::Type::Object, "toJson produces object");

    fm::AssetBundleEntry decoded = fm::AssetBundleEntry::fromJson(j);
    CHECK(decoded.name == "hero_mesh", "Name roundtrip");
    CHECK(decoded.type == "mesh", "Type roundtrip");
    CHECK(decoded.path == "assets/hero.fbx", "Path roundtrip");
    CHECK(decoded.size == 1234567, "Size roundtrip");
    CHECK(decoded.metadata == "{\"lod\":3}", "Metadata roundtrip");
}

static void test_entry_from_non_object() {
    SECTION("AssetBundleEntry: From Non-Object");
    fm::JsonValue j = fm::JsonValue::makeNumber(42.0);
    fm::AssetBundleEntry entry = fm::AssetBundleEntry::fromJson(j);
    CHECK(entry.name.empty(), "Non-object produces empty entry");
}

// ---- AssetBundle ----

static void test_bundle_create() {
    SECTION("AssetBundle: Create");
    fm::AssetBundle bundle("level1");
    CHECK(bundle.name() == "level1", "Name set on construction");
    CHECK(bundle.entryCount() == 0, "Empty bundle has 0 entries");
}

static void test_bundle_add_entry() {
    SECTION("AssetBundle: Add Entry");
    fm::AssetBundle bundle("test");
    bool ok = bundle.addEntry("texture1", "texture", "assets/t1.png", 1024);
    CHECK(ok, "addEntry succeeds");
    CHECK(bundle.entryCount() == 1, "1 entry added");

    // Duplicate name should fail.
    ok = bundle.addEntry("texture1", "texture", "assets/t1.png", 1024);
    CHECK(!ok, "Duplicate addEntry fails");
    CHECK(bundle.entryCount() == 1, "Still 1 entry after duplicate");
}

static void test_bundle_get_entry() {
    SECTION("AssetBundle: Get Entry");
    fm::AssetBundle bundle("test");
    bundle.addEntry("mesh1", "mesh", "assets/m1.fbx", 50000);

    const fm::AssetBundleEntry* entry = bundle.getEntry("mesh1");
    CHECK(entry != nullptr, "getEntry finds entry");
    CHECK(entry->name == "mesh1", "Entry name correct");
    CHECK(entry->type == "mesh", "Entry type correct");

    CHECK(bundle.getEntry("nonexistent") == nullptr, "getEntry nonexistent returns nullptr");
    CHECK(bundle.hasEntry("mesh1"), "hasEntry returns true for existing");
    CHECK(!bundle.hasEntry("nonexistent"), "hasEntry returns false for missing");
}

static void test_bundle_remove_entry() {
    SECTION("AssetBundle: Remove Entry");
    fm::AssetBundle bundle("test");
    bundle.addEntry("a", "mesh", "a.fbx", 100);
    bundle.addEntry("b", "texture", "b.png", 200);

    CHECK(bundle.removeEntry("a"), "Remove returns true");
    CHECK(!bundle.hasEntry("a"), "Entry a removed");
    CHECK(bundle.hasEntry("b"), "Entry b still present");
    CHECK(!bundle.removeEntry("a"), "Remove nonexistent returns false");
}

static void test_bundle_clear() {
    SECTION("AssetBundle: Clear");
    fm::AssetBundle bundle("test");
    bundle.addEntry("a", "mesh", "a.fbx", 100);
    bundle.addEntry("b", "texture", "b.png", 200);
    bundle.clear();
    CHECK(bundle.entryCount() == 0, "0 entries after clear");
}

static void test_bundle_entry_names() {
    SECTION("AssetBundle: Entry Names");
    fm::AssetBundle bundle("test");
    bundle.addEntry("a", "mesh", "a.fbx", 100);
    bundle.addEntry("b", "texture", "b.png", 200);
    bundle.addEntry("c", "mesh", "c.fbx", 300);

    auto names = bundle.entryNames();
    CHECK(names.size() == 3, "3 entry names");
    bool hasA = false, hasB = false, hasC = false;
    for (const auto& n : names) {
        if (n == "a") hasA = true;
        if (n == "b") hasB = true;
        if (n == "c") hasC = true;
    }
    CHECK(hasA && hasB && hasC, "All names present");
}

static void test_bundle_all_entries() {
    SECTION("AssetBundle: All Entries");
    fm::AssetBundle bundle("test");
    bundle.addEntry("a", "mesh", "a.fbx", 100);
    bundle.addEntry("b", "texture", "b.png", 200);

    auto entries = bundle.allEntries();
    CHECK(entries.size() == 2, "2 entries returned");
}

static void test_bundle_entries_of_type() {
    SECTION("AssetBundle: Entries Of Type");
    fm::AssetBundle bundle("test");
    bundle.addEntry("mesh1", "mesh", "m1.fbx", 100);
    bundle.addEntry("tex1", "texture", "t1.png", 200);
    bundle.addEntry("mesh2", "mesh", "m2.fbx", 300);
    bundle.addEntry("mat1", "material", "mat1.fm", 400);

    auto meshes = bundle.entriesOfType("mesh");
    CHECK(meshes.size() == 2, "2 mesh entries");
    auto textures = bundle.entriesOfType("texture");
    CHECK(textures.size() == 1, "1 texture entry");
    auto mats = bundle.entriesOfType("material");
    CHECK(mats.size() == 1, "1 material entry");
    auto none = bundle.entriesOfType("audio");
    CHECK(none.empty(), "0 audio entries");
}

static void test_bundle_total_size() {
    SECTION("AssetBundle: Total Size");
    fm::AssetBundle bundle("test");
    bundle.addEntry("a", "mesh", "a.fbx", 1000);
    bundle.addEntry("b", "texture", "b.png", 2000);
    bundle.addEntry("c", "material", "c.fm", 3000);

    CHECK(bundle.totalSize() == 6000, "Total size = 6000");
}

static void test_bundle_serialize() {
    SECTION("AssetBundle: Serialize");
    fm::AssetBundle bundle("level1");
    bundle.addEntry("mesh1", "mesh", "assets/m1.fbx", 50000);
    bundle.addEntry("tex1", "texture", "assets/t1.png", 1024);

    std::string json = bundle.serialize();
    CHECK(!json.empty(), "serialize produces non-empty string");

    // Deserialize into a new bundle.
    fm::AssetBundle loaded;
    bool ok = loaded.deserialize(json);
    CHECK(ok, "deserialize succeeds");
    CHECK(loaded.name() == "level1", "Bundle name restored");
    CHECK(loaded.entryCount() == 2, "2 entries restored");

    const auto* entry = loaded.getEntry("mesh1");
    CHECK(entry != nullptr && entry->type == "mesh", "Mesh entry restored");
    CHECK(entry->size == 50000, "Mesh size restored");
}

static void test_bundle_deserialize_invalid() {
    SECTION("AssetBundle: Deserialize Invalid");
    fm::AssetBundle bundle("test");
    CHECK(!bundle.deserialize("invalid"), "Deserialize invalid JSON fails");

    fm::JsonValue j = fm::JsonValue::makeArray({});
    std::string arrJson = fm::serializeJson(j);
    CHECK(!bundle.deserialize(arrJson), "Deserialize non-object JSON fails");
}

static void test_bundle_rename() {
    SECTION("AssetBundle: Rename");
    fm::AssetBundle bundle("old");
    bundle.setName("new");
    CHECK(bundle.name() == "new", "Name updated");
}

// ---- AssetBundleManager ----

static void test_manager_create_bundle() {
    SECTION("AssetBundleManager: Create Bundle");
    fm::AssetBundleManager mgr;
    fm::AssetBundle* bundle = mgr.createBundle("level1");
    CHECK(bundle != nullptr, "createBundle returns valid pointer");
    CHECK(bundle->name() == "level1", "Bundle has correct name");
    CHECK(mgr.hasBundle("level1"), "hasBundle returns true");

    // Duplicate should fail.
    fm::AssetBundle* dup = mgr.createBundle("level1");
    CHECK(dup == nullptr, "Duplicate createBundle returns nullptr");
}

static void test_manager_get_bundle() {
    SECTION("AssetBundleManager: Get Bundle");
    fm::AssetBundleManager mgr;
    mgr.createBundle("level1");
    mgr.createBundle("level2");

    fm::AssetBundle* b1 = mgr.getBundle("level1");
    CHECK(b1 != nullptr, "getBundle finds level1");
    fm::AssetBundle* b2 = mgr.getBundle("level2");
    CHECK(b2 != nullptr, "getBundle finds level2");
    CHECK(mgr.getBundle("nonexistent") == nullptr, "getBundle nonexistent returns nullptr");
}

static void test_manager_unload_bundle() {
    SECTION("AssetBundleManager: Unload Bundle");
    fm::AssetBundleManager mgr;
    mgr.createBundle("level1");
    mgr.createBundle("level2");

    CHECK(mgr.unloadBundle("level1"), "unloadBundle returns true");
    CHECK(!mgr.hasBundle("level1"), "Bundle level1 unloaded");
    CHECK(mgr.hasBundle("level2"), "Bundle level2 still present");
    CHECK(!mgr.unloadBundle("level1"), "Unload nonexistent returns false");
}

static void test_manager_unload_all() {
    SECTION("AssetBundleManager: Unload All");
    fm::AssetBundleManager mgr;
    mgr.createBundle("a");
    mgr.createBundle("b");
    mgr.unloadAll();
    CHECK(mgr.bundleCount() == 0, "0 bundles after unloadAll");
}

static void test_manager_resolve_asset() {
    SECTION("AssetBundleManager: Resolve Asset");
    fm::AssetBundleManager mgr;
    fm::AssetBundle* b1 = mgr.createBundle("level1");
    b1->addEntry("mesh1", "mesh", "assets/m1.fbx", 50000);
    fm::AssetBundle* b2 = mgr.createBundle("level2");
    b2->addEntry("mesh2", "mesh", "assets/m2.fbx", 60000);
    b2->addEntry("tex1", "texture", "assets/t1.png", 1024);

    fm::AssetBundle* foundBundle = nullptr;
    const fm::AssetBundleEntry* entry = mgr.resolveAsset("mesh1", foundBundle);
    CHECK(entry != nullptr, "resolveAsset finds mesh1");
    CHECK(foundBundle == b1, "mesh1 resolved from correct bundle");

    entry = mgr.resolveAsset("mesh2", foundBundle);
    CHECK(entry != nullptr, "resolveAsset finds mesh2");
    CHECK(foundBundle == b2, "mesh2 resolved from correct bundle");

    entry = mgr.resolveAsset("nonexistent", foundBundle);
    CHECK(entry == nullptr, "resolveAsset nonexistent returns nullptr");
}

static void test_manager_resolve_with_type() {
    SECTION("AssetBundleManager: Resolve With Type");
    fm::AssetBundleManager mgr;
    fm::AssetBundle* b1 = mgr.createBundle("level1");
    b1->addEntry("asset1", "mesh", "a1.fbx", 100);
    b1->addEntry("asset1", "texture", "a1.png", 200); // Same name, different type in same bundle? No, names must be unique per bundle.

    // Use different names to avoid duplicate.
    fm::AssetBundleManager mgr2;
    fm::AssetBundle* b2 = mgr2.createBundle("level1");
    b2->addEntry("mesh_a", "mesh", "ma.fbx", 100);
    b2->addEntry("tex_a", "texture", "ta.png", 200);

    fm::AssetBundle* foundBundle = nullptr;
    const fm::AssetBundleEntry* entry = mgr2.resolveAsset("tex_a", "texture", foundBundle);
    CHECK(entry != nullptr, "resolveAsset with type finds texture");
    CHECK(entry->type == "texture", "Resolved entry has correct type");

    entry = mgr2.resolveAsset("tex_a", "mesh", foundBundle);
    CHECK(entry == nullptr, "resolveAsset with wrong type returns nullptr");
}

static void test_manager_counts() {
    SECTION("AssetBundleManager: Counts");
    fm::AssetBundleManager mgr;
    CHECK(mgr.bundleCount() == 0, "0 bundles initially");
    CHECK(mgr.totalAssetCount() == 0, "0 assets initially");
    CHECK(mgr.totalSize() == 0, "0 size initially");

    fm::AssetBundle* b1 = mgr.createBundle("level1");
    b1->addEntry("a", "mesh", "a.fbx", 1000);
    b1->addEntry("b", "texture", "b.png", 2000);

    fm::AssetBundle* b2 = mgr.createBundle("level2");
    b2->addEntry("c", "mesh", "c.fbx", 3000);

    CHECK(mgr.bundleCount() == 2, "2 bundles");
    CHECK(mgr.totalAssetCount() == 3, "3 total assets");
    CHECK(mgr.totalSize() == 6000, "Total size = 6000");
}

static void test_manager_bundle_names() {
    SECTION("AssetBundleManager: Bundle Names");
    fm::AssetBundleManager mgr;
    mgr.createBundle("a");
    mgr.createBundle("b");
    mgr.createBundle("c");

    auto names = mgr.bundleNames();
    CHECK(names.size() == 3, "3 bundle names");
    bool hasA = false, hasB = false, hasC = false;
    for (const auto& n : names) {
        if (n == "a") hasA = true;
        if (n == "b") hasB = true;
        if (n == "c") hasC = true;
    }
    CHECK(hasA && hasB && hasC, "All names present");
}

static void test_manager_register_bundle() {
    SECTION("AssetBundleManager: Register Bundle");
    fm::AssetBundleManager mgr;
    auto bundle = std::make_unique<fm::AssetBundle>("registered");
    bundle->addEntry("x", "mesh", "x.fbx", 100);

    bool ok = mgr.registerBundle(std::move(bundle));
    CHECK(ok, "registerBundle succeeds");
    CHECK(mgr.hasBundle("registered"), "Registered bundle found");
    CHECK(mgr.getBundle("registered")->entryCount() == 1, "Registered bundle has entry");

    // Duplicate should fail.
    auto dup = std::make_unique<fm::AssetBundle>("registered");
    CHECK(!mgr.registerBundle(std::move(dup)), "Duplicate registerBundle fails");
}

static void test_manager_serialize_all() {
    SECTION("AssetBundleManager: Serialize All");
    fm::AssetBundleManager mgr;
    fm::AssetBundle* b1 = mgr.createBundle("level1");
    b1->addEntry("mesh1", "mesh", "m1.fbx", 50000);
    fm::AssetBundle* b2 = mgr.createBundle("level2");
    b2->addEntry("tex1", "texture", "t1.png", 1024);

    std::string json = mgr.serializeAll();
    CHECK(!json.empty(), "serializeAll produces non-empty string");

    fm::AssetBundleManager loaded;
    bool ok = loaded.deserializeAll(json);
    CHECK(ok, "deserializeAll succeeds");
    CHECK(loaded.bundleCount() == 2, "2 bundles loaded");
    CHECK(loaded.totalAssetCount() == 2, "2 assets loaded");

    const fm::AssetBundleEntry* entry = loaded.getBundle("level1")->getEntry("mesh1");
    CHECK(entry != nullptr && entry->size == 50000, "Mesh entry restored from bulk");
}

static void test_manager_deserialize_invalid() {
    SECTION("AssetBundleManager: Deserialize Invalid");
    fm::AssetBundleManager mgr;
    CHECK(!mgr.deserializeAll("invalid"), "deserializeAll invalid JSON fails");

    fm::JsonValue j = fm::JsonValue::makeObject({});
    std::string objJson = fm::serializeJson(j);
    CHECK(!mgr.deserializeAll(objJson), "deserializeAll non-array JSON fails");
}

int main() {
    std::printf("=== Asset Bundle Step 27h ===\n");

    test_entry_defaults();
    test_entry_json_roundtrip();
    test_entry_from_non_object();
    test_bundle_create();
    test_bundle_add_entry();
    test_bundle_get_entry();
    test_bundle_remove_entry();
    test_bundle_clear();
    test_bundle_entry_names();
    test_bundle_all_entries();
    test_bundle_entries_of_type();
    test_bundle_total_size();
    test_bundle_serialize();
    test_bundle_deserialize_invalid();
    test_bundle_rename();
    test_manager_create_bundle();
    test_manager_get_bundle();
    test_manager_unload_bundle();
    test_manager_unload_all();
    test_manager_resolve_asset();
    test_manager_resolve_with_type();
    test_manager_counts();
    test_manager_bundle_names();
    test_manager_register_bundle();
    test_manager_serialize_all();
    test_manager_deserialize_invalid();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
