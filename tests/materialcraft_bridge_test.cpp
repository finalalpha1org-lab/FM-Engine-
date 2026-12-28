// MaterialCraft bridge — native C++ integration test.
// Links the real MaterialCraft engine (Rust static library from tools/build-materialcraft-bridge.sh
// native) and drives it through engine/material/MaterialCraftBridge.h:
//   node catalog -> build a graph with MaterialCraft commands -> cook -> material maps ->
//   LayeredMaterial::source -> C++ bake, plus .mcraft / .mcmat round trips.
// Built and run by CI (.github/workflows/web-preview.yml, job materialcraft-bridge).
#define FM_WITH_MATERIALCRAFT 1
#include "../engine/material/MaterialCraftBridge.h"

#include <cstdio>
#include <iostream>
#include <string>

static int g_pass = 0, g_fail = 0;
static void check(bool c, const std::string& what) {
    if (c) { ++g_pass; } else { ++g_fail; std::cout << "FAIL: " << what << "\n"; }
}

using namespace fm;
namespace mc = fm::materialcraft;

static double num(const JsonValue* v, double def = -1) { return v && v->type() == JsonValue::Type::Number ? v->asNumber() : def; }

int main() {
    check(fm_materialcraft_abi() == FM_MATERIALCRAFT_ABI, "bridge ABI matches the header");

    std::string err;
    JsonValue info = mc::call("bridge.info", "", err);
    check(err.empty() && info.find("materialcraft"), "bridge.info: " + err);
    if (const JsonValue* v = info.find("materialcraft")) std::cout << "MaterialCraft " << v->asString() << "\n";

    // The atomic sample package: a real MaterialCraft graph with material outputs.
    JsonValue s = mc::call("session.new", "{\"sample\":true}", err);
    const JsonValue* graph = s.find("graph");
    const JsonValue* nodes = graph ? graph->find("nodes") : nullptr;
    check(err.empty() && nodes && !nodes->asArray().empty(), "sample session has nodes: " + err);
    std::cout << "sample graph: " << (nodes ? nodes->asArray().size() : 0) << " nodes\n";

    JsonValue lib = mc::call("library.list", "{}", err);
    const std::string libText = serializeJson(lib);
    check(err.empty() && libText.find("\"uniform\"") != std::string::npos, "library.list has the uniform node: " + err);

    // Add a node through MaterialCraft's own command, then inspect it.
    JsonValue added = mc::call("command.run", "{\"id\":\"graph.node.add\",\"params\":{\"def\":\"uniform\",\"at\":[0,400]}}", err);
    check(err.empty(), "graph.node.add uniform: " + err);
    JsonValue after = mc::call("session.inspect", "{}", err);
    const JsonValue* n2 = after.find("graph") ? after.find("graph")->find("nodes") : nullptr;
    check(n2 && nodes && n2->asArray().size() == nodes->asArray().size() + 1, "node count grew by one");

    JsonValue undo = mc::call("command.run", "{\"id\":\"edit.undo\"}", err);
    check(err.empty(), "edit.undo: " + err);

    JsonValue bad = mc::call("command.run", "{\"id\":\"no.such.command\"}", err);
    check(!err.empty(), "unknown command reports an error");
    err.clear();

    // Node preview pixels.
    if (nodes && !nodes->asArray().empty()) {
        const double first = num(nodes->asArray()[0].find("id"));
        mc::Pack img = mc::nodeImage(std::uint64_t(first), 0, 64);
        if (img.ok) {
            auto e = img.entries();
            check(e.size() == 1 && e[0].length == 64u * 64u * 4u, "node preview is 64x64 RGBA8");
        } else {
            std::cout << "note: first node has no image output (" << img.error << ")\n";
        }
    }

    // Material maps -> LayeredMaterial source -> C++ bake.
    LayeredMaterial m;
    m.id = "mc";
    const int applied = mc::applyMaterialMaps(m, "res://materials/materialcraft/Sample.mcraft", 0, 64, err);
    check(applied > 0, "material maps applied: " + err);
    std::cout << "applied " << applied << " channels:";
    for (const auto& kv : m.source.planes) std::cout << " " << kv.first;
    std::cout << "\n";
    check(m.layerCount() == 0 && m.source.size == 64, "source-backed material (no layers, 64 px)");
    BakedMaterialMaps b = m.bakeChannels(64, 64);
    if (m.source.has("baseColor")) {
        const std::vector<std::uint8_t>& bc = m.source.planes.at("baseColor");
        check(b.albedo.data()[0] == bc[0] && b.albedo.data()[1] == bc[1] && b.albedo.data()[2] == bc[2],
              "C++ bake albedo == MaterialCraft baseColor texel");
    }

    // .mcraft round trip.
    mc::Pack saved = mc::save("Sample");
    auto se = saved.entries();
    check(saved.ok && se.size() == 1 && se[0].length > 4 && se[0].data[0] == 'P' && se[0].data[1] == 'K', ".mcraft is a zip: " + saved.error);
    if (saved.ok && !se.empty()) {
        std::vector<std::uint8_t> bytes(se[0].data, se[0].data + se[0].length);
        JsonValue reopened = mc::open("Sample.mcraft", bytes, err);
        check(err.empty() && reopened.find("graph"), "reopen .mcraft: " + err);
    }

    // .mcmat (TextureCraft smart material).
    mc::Pack mat = mc::material(-1);
    check(mat.ok && !mat.entries().empty() && mat.entries()[0].length > 0, ".mcmat published: " + mat.error);

    // Encoded PNG export.
    mc::Pack files = mc::exportFiles("{\"format\":\"png\",\"size\":64}");
    bool png = files.ok && !files.entries().empty();
    for (const auto& e : files.entries()) png = png && e.length > 8 && e.data[1] == 'P' && e.data[2] == 'N' && e.data[3] == 'G';
    check(png, "PNG export: " + files.error);

    std::cout << "materialcraft_bridge_test: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}
