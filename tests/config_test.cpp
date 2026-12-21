// ============================================================================
// FM Engine — Config System Test (Step 27g)
// ----------------------------------------------------------------------------
// Tests the ConfigManager: set/get, typed accessors, defaults, merge,
// removal, query, and JSON load/save roundtrip.
// ============================================================================

#include "core/Config.h"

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

static void test_set_get() {
    SECTION("Config: Set & Get");
    fm::ConfigManager cfg;

    cfg.setBool("render.vsync", true);
    cfg.setInt("render.resolution", 1920);
    cfg.setFloat("render.fov", 75.0f);
    cfg.setString("audio.device", "OpenAL");

    bool vsync = false;
    int res = 0;
    float fov = 0.0f;
    std::string dev;

    CHECK(cfg.getBool("render.vsync", vsync) && vsync == true, "getBool retrieves value");
    CHECK(cfg.getInt("render.resolution", res) && res == 1920, "getInt retrieves value");
    CHECK(cfg.getFloat("render.fov", fov) && fov == 75.0f, "getFloat retrieves value");
    CHECK(cfg.getString("audio.device", dev) && dev == "OpenAL", "getString retrieves value");
}

static void test_get_missing() {
    SECTION("Config: Get Missing Key");
    fm::ConfigManager cfg;

    bool val = false;
    CHECK(!cfg.getBool("nonexistent", val), "getBool on missing key returns false");
    CHECK(cfg.get("nonexistent") == nullptr, "get on missing key returns nullptr");
    CHECK(!cfg.has("nonexistent"), "has on missing key returns false");
}

static void test_get_or_default() {
    SECTION("Config: GetOr Default");
    fm::ConfigManager cfg;

    // Missing key returns default.
    CHECK(cfg.getOr("missing.int", 100) == 100, "getOr returns default for missing key");
    CHECK(cfg.getOr("missing.float", 1.5f) == 1.5f, "getOr float returns default for missing");
    CHECK(cfg.getOr("missing.bool", true) == true, "getOr bool returns default for missing");
    CHECK(cfg.getOr("missing.str", std::string("def")) == "def", "getOr string returns default for missing");

    // Present key returns stored value.
    cfg.setInt("present.int", 42);
    CHECK(cfg.getOr("present.int", 100) == 42, "getOr returns stored value");
}

static void test_type_mismatch() {
    SECTION("Config: Type Mismatch");
    fm::ConfigManager cfg;
    cfg.setInt("value", 42);

    bool b = false;
    CHECK(!cfg.getBool("value", b), "getBool on int value returns false");

    int i = 0;
    CHECK(cfg.getInt("value", i) && i == 42, "getInt on int value works");

    float f = 0.0f;
    CHECK(!cfg.getFloat("value", f), "getFloat on int value returns false");
}

static void test_remove() {
    SECTION("Config: Remove");
    fm::ConfigManager cfg;
    cfg.setInt("key1", 1);
    cfg.setInt("key2", 2);

    CHECK(cfg.has("key1"), "key1 exists before remove");
    bool removed = cfg.remove("key1");
    CHECK(removed, "remove returns true");
    CHECK(!cfg.has("key1"), "key1 gone after remove");
    CHECK(cfg.has("key2"), "key2 still present");

    removed = cfg.remove("key1");
    CHECK(!removed, "remove nonexistent returns false");
}

static void test_clear() {
    SECTION("Config: Clear");
    fm::ConfigManager cfg;
    cfg.setInt("a", 1);
    cfg.setInt("b", 2);
    CHECK(cfg.count() == 2, "2 values before clear");
    cfg.clear();
    CHECK(cfg.count() == 0, "0 values after clear");
}

static void test_query() {
    SECTION("Config: Query");
    fm::ConfigManager cfg;
    cfg.setInt("a", 1);
    cfg.setInt("b", 2);
    cfg.setInt("c", 3);

    CHECK(cfg.count() == 3, "count = 3");
    auto keys = cfg.keys();
    CHECK(keys.size() == 3, "keys() returns 3 entries");
    bool hasA = false, hasB = false, hasC = false;
    for (const auto& k : keys) {
        if (k == "a") hasA = true;
        if (k == "b") hasB = true;
        if (k == "c") hasC = true;
    }
    CHECK(hasA && hasB && hasC, "keys contain a, b, c");
}

static void test_merge() {
    SECTION("Config: Merge");
    fm::ConfigManager a;
    a.setInt("shared", 1);
    a.setInt("onlyA", 100);

    fm::ConfigManager b;
    b.setInt("shared", 2);
    b.setInt("onlyB", 200);

    a.merge(b);

    CHECK(a.getOr("shared", 0) == 2, "Merge overwrites shared key");
    CHECK(a.getOr("onlyA", 0) == 100, "onlyA preserved after merge");
    CHECK(a.getOr("onlyB", 0) == 200, "onlyB added after merge");
    CHECK(a.count() == 3, "3 values after merge");
}

static void test_json_roundtrip() {
    SECTION("Config: JSON Roundtrip");
    fm::ConfigManager cfg;
    cfg.setBool("flag", true);
    cfg.setInt("count", 42);
    cfg.setFloat("ratio", 0.75f);
    cfg.setString("name", "engine");

    std::string json = cfg.saveToJson();
    CHECK(!json.empty(), "saveToJson produces non-empty string");

    fm::ConfigManager loaded;
    bool ok = loaded.loadFromJson(json);
    CHECK(ok, "loadFromJson succeeds");

    CHECK(loaded.getOr("flag", false) == true, "Bool roundtrip");
    CHECK(loaded.getOr("count", 0) == 42, "Int roundtrip");
    CHECK(loaded.getOr("ratio", 0.0f) == 0.75f, "Float roundtrip");
    CHECK(loaded.getOr("name", std::string()) == "engine", "String roundtrip");
}

static void test_load_invalid_json() {
    SECTION("Config: Load Invalid JSON");
    fm::ConfigManager cfg;
    bool ok = cfg.loadFromJson("not json {{{");
    CHECK(!ok, "loadFromJson fails on invalid JSON");

    ok = cfg.loadFromJson("[1,2,3]");
    CHECK(!ok, "loadFromJson fails on non-object JSON");
}

static void test_multiple_instances() {
    SECTION("Config: Multiple Instances");
    fm::ConfigManager a, b;
    a.setInt("key", 1);
    b.setInt("key", 2);
    CHECK(a.getOr("key", 0) == 1, "Instance A has its own value");
    CHECK(b.getOr("key", 0) == 2, "Instance B has its own value");
}

int main() {
    std::printf("=== Config System Step 27g ===\n");

    test_set_get();
    test_get_missing();
    test_get_or_default();
    test_type_mismatch();
    test_remove();
    test_clear();
    test_query();
    test_merge();
    test_json_roundtrip();
    test_load_invalid_json();
    test_multiple_instances();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
