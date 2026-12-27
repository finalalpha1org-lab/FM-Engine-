// ============================================================================
// FM Engine — MaterialCraft bridge (C++ side)
// ----------------------------------------------------------------------------
// MaterialCraft (https://github.com/storytold/materialcraft, MIT OR Apache-2.0) is a pure-Rust
// node-based material tool. tools/materialcraft-bridge links its headless engine into a static
// library with a C ABI (fm_materialcraft.h); this header wraps that ABI for the C++ engine:
//
//   * JSON calls straight into MaterialCraft's command table (library.list, graph.node.add,
//     graph.connect, graph.node.param, edit.undo, ...).
//   * FMB1 containers (node previews, material maps, .mcraft / .mcmat bytes) unpacked safely.
//   * applyMaterialMaps(): cooked material channels -> LayeredMaterial::source.
//
// Build: tools/build-materialcraft-bridge.sh native, then compile with -DFM_WITH_MATERIALCRAFT
// and link build/materialcraft-bridge/libfm_materialcraft_bridge.a (+ -lpthread -ldl -lm).
// ============================================================================
#pragma once

#if defined(FM_WITH_MATERIALCRAFT)

#include "LayeredMaterial.h"
#include "../../shared/Json.h"
#include "../../tools/materialcraft-bridge/include/fm_materialcraft.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fm {
namespace materialcraft {

// One decoded FMB1 container.
struct Pack {
    bool ok = false;
    std::string error;
    JsonValue header;
    std::vector<std::uint8_t> payload;

    struct Entry {
        const JsonValue* meta = nullptr;
        const std::uint8_t* data = nullptr;
        std::size_t length = 0;
    };

    std::vector<Entry> entries() const {
        std::vector<Entry> out;
        const JsonValue* list = header.find("entries");
        if (!list || list->type() != JsonValue::Type::Array) return out;
        for (const auto& e : list->asArray()) {
            const JsonValue* off = e.find("offset");
            const JsonValue* len = e.find("length");
            if (!off || !len || off->type() != JsonValue::Type::Number || len->type() != JsonValue::Type::Number) continue;
            const double o = off->asNumber(), l = len->asNumber();
            if (o < 0 || l < 0 || o + l > double(payload.size())) continue;  // never read past the payload
            out.push_back({&e, payload.data() + std::size_t(o), std::size_t(l)});
        }
        return out;
    }
};

inline Pack unpack(FmcBuffer buffer) {
    Pack p;
    if (!buffer.data || buffer.len < 8 || std::memcmp(buffer.data, "FMB1", 4) != 0) {
        p.error = "bridge returned no FMB1 container";
        fm_materialcraft_buffer_free(buffer);
        return p;
    }
    std::uint32_t n = 0;
    for (int i = 0; i < 4; ++i) n |= std::uint32_t(buffer.data[4 + i]) << (8 * i);
    if (std::size_t(n) > buffer.len - 8) {
        p.error = "truncated FMB1 header";
        fm_materialcraft_buffer_free(buffer);
        return p;
    }
    const std::string text(reinterpret_cast<const char*>(buffer.data + 8), n);
    p.payload.assign(buffer.data + 8 + n, buffer.data + buffer.len);
    fm_materialcraft_buffer_free(buffer);
    if (!parseJson(text, p.header)) { p.error = "bad FMB1 header (not JSON)"; return p; }
    const JsonValue* ok = p.header.find("ok");
    p.ok = ok && ok->type() == JsonValue::Type::Bool && ok->asBool();
    if (!p.ok) {
        const JsonValue* e = p.header.find("error");
        p.error = e && e->type() == JsonValue::Type::String ? e->asString() : std::string("bridge call failed");
    }
    return p;
}

// JSON call; returns `result` or sets `err` to MaterialCraft's exact message.
inline JsonValue call(const std::string& method, const std::string& paramsJson, std::string& err) {
    char* raw = fm_materialcraft_call(method.c_str(), paramsJson.c_str());
    if (!raw) { err = "bridge returned NULL"; return JsonValue(); }
    const std::string text(raw);
    fm_materialcraft_string_free(raw);
    JsonValue v;
    if (!parseJson(text, v)) { err = "bridge reply is not JSON: " + text.substr(0, 200); return JsonValue(); }
    const JsonValue* ok = v.find("ok");
    if (!ok || ok->type() != JsonValue::Type::Bool || !ok->asBool()) {
        const JsonValue* e = v.find("error");
        err = e && e->type() == JsonValue::Type::String ? e->asString() : std::string("bridge call failed");
        return JsonValue();
    }
    err.clear();
    const JsonValue* r = v.find("result");
    return r ? *r : JsonValue();
}

inline JsonValue open(const std::string& name, const std::vector<std::uint8_t>& bytes, std::string& err) {
    char* raw = fm_materialcraft_open(name.c_str(), bytes.data(), bytes.size());
    if (!raw) { err = "bridge returned NULL"; return JsonValue(); }
    const std::string text(raw);
    fm_materialcraft_string_free(raw);
    JsonValue v;
    if (!parseJson(text, v)) { err = "bridge reply is not JSON: " + text.substr(0, 200); return JsonValue(); }
    const JsonValue* ok = v.find("ok");
    if (!ok || !ok->asBool()) {
        const JsonValue* e = v.find("error");
        err = e ? e->asString() : std::string("open failed");
        return JsonValue();
    }
    err.clear();
    const JsonValue* r = v.find("result");
    return r ? *r : JsonValue();
}

inline Pack save(const std::string& name) { return unpack(fm_materialcraft_save(name.c_str())); }
inline Pack material(int graph = -1) { return unpack(fm_materialcraft_material(graph)); }
inline Pack nodeImage(std::uint64_t node, std::uint32_t port, std::uint32_t size) {
    return unpack(fm_materialcraft_node_image(node, port, size));
}
inline Pack materialMaps(std::uint32_t size) { return unpack(fm_materialcraft_material_maps(size)); }
inline Pack exportFiles(const std::string& paramsJson) { return unpack(fm_materialcraft_export(paramsJson.c_str())); }

// Cooks the open graph and installs every assigned material channel as `m.source` planes.
// Returns the number of channels applied (0 with `err` set on failure).
inline int applyMaterialMaps(LayeredMaterial& m, const std::string& document, int graph, int size, std::string& err) {
    Pack p = materialMaps(std::uint32_t(size));
    if (!p.ok) { err = p.error; return 0; }
    MaterialSource next;
    next.kind = "materialcraft";
    next.document = document;
    next.graph = graph;
    next.files = m.source.document == document ? m.source.files : std::map<std::string, std::string>{};
    int applied = 0;
    for (const auto& e : p.entries()) {
        const JsonValue* ch = e.meta->find("channel");
        const JsonValue* w = e.meta->find("width");
        if (!ch || !w || ch->type() != JsonValue::Type::String) continue;
        if (!MaterialSource::isKnownChannel(ch->asString())) continue;  // e.g. scattering: not used by FM yet
        if (next.setPlane(ch->asString(), int(w->asNumber()), e.data, e.length)) ++applied;
    }
    if (applied == 0) { err = "the MaterialCraft graph has no assigned material outputs"; return 0; }
    m.source = std::move(next);
    m.clearLayers();
    ++m.version;
    err.clear();
    return applied;
}

}  // namespace materialcraft
}  // namespace fm

#endif  // FM_WITH_MATERIALCRAFT
