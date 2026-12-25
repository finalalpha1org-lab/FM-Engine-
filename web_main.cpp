// ============================================================================
// FM Engine — Web Editor Wasm bridge
// ----------------------------------------------------------------------------
// A thin C ABI over one fm::web::WebEditorHost (engine/editor/WebEditor.h).
// The whole editor — scene tree, undo/redo, inspector data, .fm scene and
// project files, gizmos, picking, play mode, physics and FM Script — runs in
// C++. The browser (web-preview/js/) only draws the buffers this module
// fills and forwards input; it keeps no editor state of its own.
//
// Build output is a standalone WASI *reactor* module (no main):
//   zig c++ -target wasm32-wasi -mexec-model=reactor     (primary)
//   emcc -sSTANDALONE_WASM --no-entry                    (alternative)
// Both export the same raw names (export_name below) plus `memory` and
// `_initialize`; see web-preview/build-wasm.sh.
//
// Strings cross the boundary as UTF-8 (ptr, len):
//   in : JS writes into a block from fm_alloc(n) and frees it with fm_free.
//   out: functions returning a length leave the bytes in a module-owned
//        buffer readable at fm_out_ptr() until the next string-returning
//        call. Binary results (.fm files) use the same buffer.
// Command results / snapshots are JSON; render buffers are float arrays
// whose layouts are documented in web-preview/js/renderer.js and in
// WebEditorHost (kCameraFloats / kDrawStride / kLineStride).
// ============================================================================

#include "editor/WebEditor.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#if defined(__wasm__)
#define FM_EXPORT(name) extern "C" __attribute__((export_name(name), used))
#else
#define FM_EXPORT(name) extern "C" __attribute__((used))
#endif

namespace {

std::unique_ptr<fm::web::WebEditorHost> g_host;
std::string g_out;
float g_fps = 0.0f, g_frameMs = 0.0f;
std::uint32_t g_frames = 0;

fm::web::WebEditorHost& host() {
    if (!g_host) g_host = std::make_unique<fm::web::WebEditorHost>();
    return *g_host;
}

std::string str(const char* p, int n) {
    return (p && n > 0) ? std::string(p, static_cast<std::size_t>(n)) : std::string();
}

int out(std::string s) {
    g_out = std::move(s);
    return static_cast<int>(g_out.size());
}

// Legacy helpers: node order = the hierarchy order shown in the editor.
fm::Entity legacyEntity(int index) {
    auto& h = host();
    fm::JsonValue snap;
    if (index < 0 || !fm::parseJson(h.snapshot(), snap)) return fm::nullEntity;
    const fm::JsonValue* nodes = snap.find("nodes");
    if (!nodes || nodes->type() != fm::JsonValue::Type::Array || index >= int(nodes->asArray().size())) return fm::nullEntity;
    const fm::JsonValue* id = nodes->asArray()[std::size_t(index)].find("id");
    return id ? h.entityOf(std::uint64_t(id->asNumber())) : fm::nullEntity;
}

void copyMat(const fm::Mat4& m, float* dst) {
    if (!dst) return;
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) dst[c * 4 + r] = m.m[c][r];
}

} // namespace

// ---- memory / strings --------------------------------------------------------
FM_EXPORT("fm_alloc") void* fm_alloc(int n) { return std::malloc(n > 0 ? std::size_t(n) : 1); }
FM_EXPORT("fm_free") void fm_free(void* p) { std::free(p); }
FM_EXPORT("fm_out_ptr") const char* fm_out_ptr() { return g_out.data(); }
FM_EXPORT("fm_out_len") int fm_out_len() { return static_cast<int>(g_out.size()); }

// ---- editor -------------------------------------------------------------------
FM_EXPORT("fm_editor_version") int fm_editor_version() { return out(fm::web::WebEditorHost::version()); }
FM_EXPORT("fm_editor_state_version") double fm_editor_state_version() { return double(host().stateVersion()); }
FM_EXPORT("fm_editor_playing") int fm_editor_playing() { return host().playing() ? 1 : 0; }

FM_EXPORT("fm_editor_command")
int fm_editor_command(const char* id, int idLen, const char* args, int argsLen) {
    return out(host().executeCommand(str(id, idLen), argsLen > 0 ? str(args, argsLen) : std::string("{}")));
}
FM_EXPORT("fm_editor_snapshot") int fm_editor_snapshot() { return out(host().snapshot()); }
FM_EXPORT("fm_editor_palette") int fm_editor_palette() { return out(host().paletteJson()); }
FM_EXPORT("fm_editor_drain_log") int fm_editor_drain_log() { return out(host().drainLog()); }

FM_EXPORT("fm_editor_project_new")
void fm_editor_project_new(const char* name, int len) { host().projectNew(str(name, len)); }
FM_EXPORT("fm_editor_project_export") int fm_editor_project_export() { return out(host().projectExport()); }
// Returns 1 on success; on failure 0 and the error text is in the out buffer.
FM_EXPORT("fm_editor_project_import")
int fm_editor_project_import(const char* data, int len) {
    std::string err;
    bool ok = host().projectImport(str(data, len), err);
    out(ok ? std::string() : err);
    return ok ? 1 : 0;
}
FM_EXPORT("fm_editor_scene_export") int fm_editor_scene_export() { return out(host().sceneExport()); }
FM_EXPORT("fm_editor_scene_import")
int fm_editor_scene_import(const char* data, int len, const char* path, int pathLen) {
    std::string err;
    bool ok = host().sceneImport(str(data, len), str(path, pathLen), err);
    out(ok ? std::string() : err);
    return ok ? 1 : 0;
}

// ---- frame / input --------------------------------------------------------------
FM_EXPORT("fm_editor_tick") void fm_editor_tick(float dt) { host().tick(dt); ++g_frames; }
FM_EXPORT("fm_editor_pointer")
int fm_editor_pointer(int kind, float x, float y, int button, int mods) {
    return host().pointer(kind, x, y, button, mods) ? 1 : 0;
}
FM_EXPORT("fm_editor_wheel") void fm_editor_wheel(float x, float y, float delta) { host().wheel(x, y, delta); }
FM_EXPORT("fm_editor_key") void fm_editor_key(int code, int down) { host().key(code, down != 0); }

// ---- render buffers ---------------------------------------------------------------
FM_EXPORT("fm_editor_render") int fm_editor_render(int w, int h) { return host().renderPrepare(w, h); }
FM_EXPORT("fm_editor_camera_ptr") const float* fm_editor_camera_ptr() { return host().cameraBuffer(); }
FM_EXPORT("fm_editor_draw_ptr") const float* fm_editor_draw_ptr() { return host().drawBuffer(); }
FM_EXPORT("fm_editor_draw_count") int fm_editor_draw_count() { return host().drawCount(); }
FM_EXPORT("fm_editor_line_ptr") const float* fm_editor_line_ptr() { return host().lineBuffer(); }
FM_EXPORT("fm_editor_line_count") int fm_editor_line_count() { return host().lineVertexCount(); }
FM_EXPORT("fm_editor_overlay_ptr") const float* fm_editor_overlay_ptr() { return host().overlayBuffer(); }
FM_EXPORT("fm_editor_overlay_count") int fm_editor_overlay_count() { return host().overlayVertexCount(); }
FM_EXPORT("fm_editor_layout")
int fm_editor_layout() {
    using H = fm::web::WebEditorHost;
    return out("{\"camera\":" + std::to_string(H::kCameraFloats) + ",\"draw\":" + std::to_string(H::kDrawStride) +
               ",\"line\":" + std::to_string(H::kLineStride) + "}");
}

FM_EXPORT("fm_editor_mesh_count") int fm_editor_mesh_count() { return host().meshCount(); }
FM_EXPORT("fm_editor_mesh_name")
int fm_editor_mesh_name(int i) {
    const auto* m = host().mesh(i);
    return out(m ? m->name : std::string());
}
FM_EXPORT("fm_editor_mesh_vertices") const float* fm_editor_mesh_vertices(int i) {
    const auto* m = host().mesh(i);
    return m ? m->vertices.data() : nullptr;
}
FM_EXPORT("fm_editor_mesh_vertex_count") int fm_editor_mesh_vertex_count(int i) {
    const auto* m = host().mesh(i);
    return m ? int(m->vertexCount()) : 0;
}
FM_EXPORT("fm_editor_mesh_indices") const std::uint32_t* fm_editor_mesh_indices(int i) {
    const auto* m = host().mesh(i);
    return m ? m->indices.data() : nullptr;
}
FM_EXPORT("fm_editor_mesh_index_count") int fm_editor_mesh_index_count(int i) {
    const auto* m = host().mesh(i);
    return m ? int(m->indices.size()) : 0;
}

// ============================================================================
// Legacy fm_engine_* ABI (pre-editor preview). Kept so existing embedders
// keep linking; every call now operates on the same editor host.
// ============================================================================
FM_EXPORT("fm_engine_init") void fm_engine_init() { host(); }
FM_EXPORT("fm_engine_tick") void fm_engine_tick(float dt) { fm_editor_tick(dt); }
FM_EXPORT("fm_engine_shutdown") void fm_engine_shutdown() { g_host.reset(); g_out.clear(); g_frames = 0; }

FM_EXPORT("fm_engine_set_rotation") void fm_engine_set_rotation(float x, float y) {
    auto& c = host().session().viewport().camera();
    c.setOrbit(y, x, c.distance());
}
FM_EXPORT("fm_engine_set_zoom") void fm_engine_set_zoom(float z) {
    auto& c = host().session().viewport().camera();
    c.setOrbit(c.yaw(), c.pitch(), z);
}
FM_EXPORT("fm_engine_set_camera") void fm_engine_set_camera(float x, float y, float z) {
    host().session().viewport().camera().setTarget(fm::Vec3(x, y, z));
}
FM_EXPORT("fm_engine_get_view_matrix") void fm_engine_get_view_matrix(float* o) {
    copyMat(host().session().viewport().camera().view(), o);
}
FM_EXPORT("fm_engine_get_proj_matrix") void fm_engine_get_proj_matrix(float aspect, float* o) {
    const auto& c = host().session().viewport().camera();
    copyMat(fm::Mat4::perspective(c.fov() * 3.14159265f / 180.0f, aspect > 0.0f ? aspect : 1.0f, c.nearPlane(), c.farPlane()), o);
}
FM_EXPORT("fm_engine_get_entity_matrix") void fm_engine_get_entity_matrix(int index, float* o) {
    fm::Entity e = legacyEntity(index);
    copyMat(e.isValid() ? host().scene().worldMatrix(e) : fm::Mat4::identity(), o);
}
FM_EXPORT("fm_engine_get_entity_count") int fm_engine_get_entity_count() { return int(host().scene().entityCount()); }
FM_EXPORT("fm_engine_get_entity_position") void fm_engine_get_entity_position(int index, float* o) {
    if (!o) return;
    fm::Entity e = legacyEntity(index);
    fm::Vec3 p = e.isValid() ? host().scene().getTransform(e).position : fm::Vec3(0, 0, 0);
    o[0] = p.x; o[1] = p.y; o[2] = p.z;
}
FM_EXPORT("fm_engine_set_entity_position") void fm_engine_set_entity_position(int index, float x, float y, float z) {
    fm::Entity e = legacyEntity(index);
    if (!e.isValid()) return;
    std::uint64_t uid = host().uidOf(e);
    host().executeCommand("node.set_transform", "{\"id\":" + std::to_string(uid) + ",\"position\":[" +
                                                    fm::serializeJson(fm::JsonValue::makeNumber(x)) + "," +
                                                    fm::serializeJson(fm::JsonValue::makeNumber(y)) + "," +
                                                    fm::serializeJson(fm::JsonValue::makeNumber(z)) + "]}");
}
FM_EXPORT("fm_engine_get_stats") void fm_engine_get_stats(float* o) {
    if (!o) return;
    auto& h = host();
    o[0] = g_fps;
    o[1] = g_frameMs;
    o[2] = float(g_frames);
    int tris = 0;
    const float* d = h.drawBuffer();
    for (int i = 0; i < h.drawCount(); ++i) {
        const auto* m = h.mesh(int(d[i * fm::web::WebEditorHost::kDrawStride + 20]));
        if (m) tris += int(m->indices.size() / 3);
    }
    o[3] = float(tris);
    o[4] = float(h.drawCount());
    o[5] = float(h.scene().entityCount());
    o[6] = 0.0f;
}
FM_EXPORT("fm_engine_set_fps") void fm_engine_set_fps(float fps, float frameMs) { g_fps = fps; g_frameMs = frameMs; }
FM_EXPORT("fm_engine_get_engine_version") const char* fm_engine_get_engine_version(char* buf, int len) {
    const char* ver = fm::web::WebEditorHost::version();
    if (buf && len > 0) {
        int i = 0;
        for (; i < len - 1 && ver[i] != '\0'; ++i) buf[i] = ver[i];
        buf[i] = '\0';
    }
    return ver;
}
FM_EXPORT("fm_engine_is_initialized") int fm_engine_is_initialized() { return g_host ? 1 : 0; }
FM_EXPORT("fm_engine_webgpu_available") int fm_engine_webgpu_available() { return 0; }

#if !defined(__wasm__)
// Native build (CI syntax/link check): exercise the ABI once.
int main() {
    fm_engine_init();
    fm_editor_project_new("Native", 6);
    return fm_editor_snapshot() > 0 ? 0 : 1;
}
#endif
