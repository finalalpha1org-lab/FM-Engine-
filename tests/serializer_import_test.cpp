// FM Engine test: TypedSerializer (Esoterica pattern) + ImportPipeline
// (Godot/Defold import-pipeline-with-cache pattern).
#include <asset/ImportPipeline.h>
#include <core/TypedSerializer.h>

#include <cstdio>
#include <cstdlib>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

// ---- TypedSerializer ----

struct PlayerState {
    int hp = 0;
    float health = 0.0f;
    std::string name;
};

static void testTypedSerializer() {
    fm::TypedSerializer serializer;

    auto pair = fm::TypedSerializer::makePair<PlayerState>(
        [](const fm::JSONValue& json, PlayerState& out) {
            out.hp = json.get("hp", 0);
            out.health = static_cast<float>(json.get("health", 0.0));
            out.name = json.get("name", std::string());
            return true;
        },
        [](const PlayerState& in) {
            fm::JSONValue obj;
            obj.set("hp", in.hp);
            obj.set("health", in.health);
            obj.set("name", in.name);
            return obj;
        });
    serializer.registerType<PlayerState>(pair.first, pair.second);

    PlayerState original;
    original.hp = 42;
    original.health = 99.5f;
    original.name = "hero";

    fm::JSONValue json = serializer.serialize(original);
    CHECK(json.is_object(), "serialized to object");
    CHECK(json.find("hp") != nullptr && json.find("hp")->as_int() == 42,
          "hp serialized");
    CHECK(json.find("name") != nullptr &&
          json.find("name")->as_string() == "hero", "name serialized");

    PlayerState restored;
    CHECK(serializer.deserialize(json, restored), "deserialize succeeds");
    CHECK(restored.hp == 42, "hp round-trips");
    CHECK(restored.health == 99.5f, "health round-trips");
    CHECK(restored.name == "hero", "name round-trips");

    // Unregistered type fails safely.
    struct Unregistered { int x; };
    fm::JSONValue nullJson = serializer.serialize(Unregistered{1});
    CHECK(nullJson.is_null(), "unregistered serialize -> null");
    Unregistered u{0};
    CHECK(!serializer.deserialize(json, u), "unregistered deserialize -> false");
}

// ---- ImportPipeline ----

static void testImportPipeline() {
    fm::ImportPipeline pipeline;
    CHECK(!pipeline.hasImporter("txt"), "no txt importer yet");

    pipeline.registerImporter("txt", [](const fm::ImportContext& ctx) {
        fm::ImportedAsset asset;
        asset.type = "text";
        fm::JSONValue data;
        data.set("source", ctx.sourcePath);
        data.set("content", "imported-by-test");
        asset.data = data;
        return asset;
    });
    CHECK(pipeline.hasImporter("txt"), "txt importer registered");

    const std::string path = "/tmp/fm_engine_import_test.txt";
    std::remove(path.c_str());
    std::remove((path + ".import.json").c_str());

    // First import: runs importer, writes cache.
    fm::ImportedAsset first = pipeline.import(path);
    CHECK(first.type == "text", "first import type");
    CHECK(!pipeline.lastCacheHit(), "first import is not a cache hit");
    CHECK(first.data.find("content") != nullptr, "imported data present");

    // Second import: cache hit (file unchanged).
    fm::ImportedAsset second = pipeline.import(path);
    CHECK(pipeline.lastCacheHit(), "second import is a cache hit");
    CHECK(second.type == "text", "cached import type");

    // Modify the file: hash changes -> re-import.
    {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        std::fputs("modified content", f);
        std::fclose(f);
    }
    fm::ImportedAsset third = pipeline.import(path);
    CHECK(!pipeline.lastCacheHit(), "modified file re-imports");

    // Unknown extension: no importer -> empty result.
    fm::ImportedAsset unknown = pipeline.import("/tmp/fm_engine_unknown.xyz");
    CHECK(unknown.type.empty(), "unknown extension -> empty type");

    // Cleanup.
    std::remove(path.c_str());
    std::remove((path + ".import.json").c_str());
}

int main() {
    testTypedSerializer();
    testImportPipeline();
    std::printf("\nSerializer + ImportPipeline test: %d passed, %d failed\n",
                gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
