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
#include "editor/WebRenderPass.h"
#include "rhi/null/NullBackend.h"
#include "rhi/webgl2/WebGL2CommandStream.h"
#include "scripting/ClassDB.h"
#include "scripting/ScriptServer.h"
#include "asset/GLTFLoader.h"
#include "asset/ImageLoader.h"
#include "animation/AnimationClip.h"
#if defined(FM_WEBAUDIO)
#include "audio/AudioMixer.h"
#endif

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// ABI version of this C interface. Bump on any breaking change to an export
// signature or buffer layout; web-preview/js/abi.js must carry the same
// number and the loader refuses a module whose version differs.
//   1 — editor ABI (fm_editor_*) + legacy fm_engine_* viewport ABI
//   2 — + scene/selection/command exports, RHI command stream, picking,
//         dock layout, script/asset/animation/audio subsystem groups
#define FM_ENGINE_ABI_VERSION 5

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

// ---- RHI state (see engine/editor/WebRenderPass.h) ----
// Stream objects for the WebGL2 executor; the mesh-library buffers mirror
// the JS-side GPU buffers by id.
struct RhiState {
    fm::webgl2::CommandStream stream;
    fm::webgl2::StreamPipeline mesh{fm::webgl2::PipelineKind::LitMesh};
    fm::webgl2::StreamPipeline line{fm::webgl2::PipelineKind::Lines};
    fm::webgl2::StreamPipeline overlay{fm::webgl2::PipelineKind::Overlay};
    fm::webgl2::StreamPipeline particle{fm::webgl2::PipelineKind::Particles};
    fm::webgl2::StreamBuffer particles{fm::webgl2::kParticles, 0};
    fm::webgl2::StreamBuffer lines{fm::webgl2::kLines, 0};
    fm::webgl2::StreamBuffer overlayBuf{fm::webgl2::kOverlay, 0};
    std::vector<std::unique_ptr<fm::webgl2::StreamBuffer>> meshVB, meshIB, drawViews;
    bool ok = true;
};
std::unique_ptr<RhiState> g_rhi;

RhiState& rhi() {
    if (!g_rhi) {
        g_rhi = std::make_unique<RhiState>();
        auto& h = host();
        for (int i = 0; i < h.meshCount(); ++i) {
            const auto* m = h.mesh(i);
            g_rhi->meshVB.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshVertexBase + i, m->vertices.size() * 4));
            g_rhi->meshIB.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshIndexBase + i, m->indices.size() * 4));
        }
    }
    return *g_rhi;
}

// Last command result (JSON) for exports that return a plain status.
bool commandOk(const std::string& json) {
    fm::JsonValue v;
    if (!fm::parseJson(json, v)) return false;
    const fm::JsonValue* ok = v.find("ok");
    return ok && ok->type() == fm::JsonValue::Type::Bool && ok->asBool();
}
std::string jsonString(const std::string& s) { return fm::serializeJson(fm::JsonValue::makeString(s)); }
std::string idStr(double id) { return std::to_string(static_cast<unsigned long long>(id < 0 ? 0 : id)); }
std::string vecStr(const float* v) {
    return "[" + fm::serializeJson(fm::JsonValue::makeNumber(v[0])) + "," + fm::serializeJson(fm::JsonValue::makeNumber(v[1])) + "," +
           fm::serializeJson(fm::JsonValue::makeNumber(v[2])) + "]";
}
// Runs an editor command, leaves its JSON result in the out buffer and
// returns 1 if it succeeded.
int runCommand(const std::string& id, const std::string& args) {
    std::string r = host().executeCommand(id, args);
    bool ok = commandOk(r);
    out(std::move(r));
    return ok ? 1 : 0;
}

// ---- animation clips (AnimationClip / sampleClip) ----
std::vector<fm::AnimationClip> g_clips;
// Highest bone index the animation ABI accepts. sampleClip() allocates one
// pose per bone up to the requested index, so an unchecked index from JS
// (e.g. INT_MAX) threw std::bad_alloc, which traps the exception-less Wasm
// module. 65535 matches the 16-bit joint indices glTF skins can address.
constexpr int kMaxAnimBone = 65535;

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
// ABI v3: C++ bake of a LayeredMaterial -> 5 RGBA8 planes (albedo, normal, roughness, metallic, ao)
// of size*size each in the out buffer. Returns the byte count (0 = unknown material).
FM_EXPORT("fm_editor_material_bake")
int fm_editor_material_bake(const char* id, int idLen, int size) { return out(host().materialBakeRGBA(str(id, idLen), size)); }
// ABI v4: upload one MaterialSource plane (MaterialCraft node graph / TextureCraft maps, raw RGBA8
// side*side*4 bytes) into a material declared with mat.source.set. 1 = ok; 0 = error text in out.
FM_EXPORT("fm_editor_material_set_source")
int fm_editor_material_set_source(const char* id, int idLen, const char* channel, int channelLen, int side,
                                  const unsigned char* rgba, int len) {
    const std::string e = host().materialSetSourcePlane(str(id, idLen), str(channel, channelLen), side,
                                                        rgba, len > 0 ? std::size_t(len) : 0);
    out(e);
    return e.empty() ? 1 : 0;
}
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
// ABI v5: FluidVolume3D particles (SPHFluid3D) — kParticleStride floats each.
FM_EXPORT("fm_editor_particle_ptr") const float* fm_editor_particle_ptr() { return host().particleBuffer(); }
FM_EXPORT("fm_editor_particle_count") int fm_editor_particle_count() { return host().particleCount(); }
FM_EXPORT("fm_editor_layout")
int fm_editor_layout() {
    using H = fm::web::WebEditorHost;
    return out("{\"camera\":" + std::to_string(H::kCameraFloats) + ",\"draw\":" + std::to_string(H::kDrawStride) +
               ",\"line\":" + std::to_string(H::kLineStride) + ",\"particle\":" + std::to_string(H::kParticleStride) + "}");
}

FM_EXPORT("fm_editor_mesh_count") int fm_editor_mesh_count() { return host().meshCount(); }
// ABI v5: generated meshes — bump on any change / per slot.
FM_EXPORT("fm_editor_mesh_library_revision") int fm_editor_mesh_library_revision() { return int(host().meshLibraryRevision()); }
FM_EXPORT("fm_editor_mesh_revision") int fm_editor_mesh_revision(int i) { return int(host().meshRevision(i)); }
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
FM_EXPORT("fm_engine_shutdown") void fm_engine_shutdown() { g_rhi.reset(); g_host.reset(); g_out.clear(); g_frames = 0; g_clips.clear(); }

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

// ============================================================================
// ABI v2 — versioning
// ============================================================================
FM_EXPORT("fm_engine_abi_version") int fm_engine_abi_version() { return FM_ENGINE_ABI_VERSION; }
FM_EXPORT("fm_engine_abi_manifest")
int fm_engine_abi_manifest() {
    fm::web::JsonWriter w;
    w.beginObject().kv("abi", FM_ENGINE_ABI_VERSION).kv("editor", fm::web::WebEditorHost::version());
#if defined(__EMSCRIPTEN__)
    w.kv("toolchain", "emcc " __clang_version__);
#elif defined(__clang__)
    w.kv("toolchain", "clang " __clang_version__);
#else
    w.kv("toolchain", "gcc " __VERSION__);
#endif
    w.kv("rhi", "webgl2-command-stream");
#if defined(FM_WEBAUDIO)
    w.kv("webaudio", true);
#else
    w.kv("webaudio", false);
#endif
    w.endObject();
    return out(w.str());
}

// ============================================================================
// ABI v2 — scene / hierarchy / selection / commands. All state is C++:
// these are the WebEditorHost commands (undoable through HierarchyEditor).
// Status-returning calls leave the command's JSON result in the out buffer.
// Node ids are passed as double (exact up to 2^53) to avoid BigInt in JS.
// ============================================================================
FM_EXPORT("fm_get_scene_snapshot") int fm_get_scene_snapshot() { return out(host().snapshot()); }
FM_EXPORT("fm_execute_command")
int fm_execute_command(const char* id, int idLen, const char* args, int argsLen) {
    return fm_editor_command(id, idLen, args, argsLen);
}
FM_EXPORT("fm_select_entity") int fm_select_entity(double id) { return runCommand("node.select", "{\"id\":" + idStr(id) + "}"); }
// Any of pos / rotDeg (Euler YXZ, degrees) / scale may be null = unchanged.
FM_EXPORT("fm_set_transform")
int fm_set_transform(double id, const float* pos, const float* rotDeg, const float* scale) {
    std::string a = "{\"id\":" + idStr(id);
    if (pos) a += ",\"position\":" + vecStr(pos);
    if (rotDeg) a += ",\"rotation\":" + vecStr(rotDeg);
    if (scale) a += ",\"scale\":" + vecStr(scale);
    return runCommand("node.set_transform", a + "}");
}
// Creates a node; parent 0 = the scene root (or a new root if the scene is
// empty). Returns the new id, or 0 (error JSON in the out buffer).
FM_EXPORT("fm_engine_create_entity")
double fm_engine_create_entity(const char* type, int typeLen, const char* name, int nameLen, double parent) {
    auto& h = host();
    const bool empty = h.snapshot().find("\"nodes\":[]") != std::string::npos;
    std::string a = "{\"type\":" + jsonString(str(type, typeLen)) + ",\"name\":" + jsonString(str(name, nameLen));
    if (!empty && parent > 0) a += ",\"parent\":" + idStr(parent);
    std::string r = h.executeCommand(empty ? "scene.create_root" : "node.create", a + "}");
    fm::JsonValue v;
    double id = 0;
    if (commandOk(r) && fm::parseJson(r, v))
        if (const fm::JsonValue* i = v.find("id")) id = i->asNumber();
    out(std::move(r));
    return id;
}
FM_EXPORT("fm_engine_delete_entity") int fm_engine_delete_entity(double id) { return runCommand("node.delete", "{\"id\":" + idStr(id) + "}"); }
FM_EXPORT("fm_engine_rename_entity")
int fm_engine_rename_entity(double id, const char* name, int len) {
    return runCommand("node.rename", "{\"id\":" + idStr(id) + ",\"name\":" + jsonString(str(name, len)) + "}");
}
FM_EXPORT("fm_engine_reparent_entity")
int fm_engine_reparent_entity(double id, double parent, int keepGlobal) {
    return runCommand("node.reparent", "{\"id\":" + idStr(id) + ",\"parent\":" + idStr(parent) +
                                           ",\"keepGlobal\":" + (keepGlobal ? "true" : "false") + "}");
}
FM_EXPORT("fm_engine_undo") int fm_engine_undo() { return runCommand("edit.undo", "{}"); }
FM_EXPORT("fm_engine_redo") int fm_engine_redo() { return runCommand("edit.redo", "{}"); }
FM_EXPORT("fm_engine_get_selection") double fm_engine_get_selection() { return double(host().selection()); }
// Node id at hierarchy index (the order fm_engine_get_entity_* use).
FM_EXPORT("fm_engine_get_entity_id") double fm_engine_get_entity_id(int index) {
    fm::Entity e = legacyEntity(index);
    return e.isValid() ? double(host().uidOf(e)) : 0.0;
}
// World matrix of a node by id; returns 0 if the id is unknown.
FM_EXPORT("fm_engine_get_entity_world_matrix") int fm_engine_get_entity_world_matrix(double id, float* o) {
    fm::Entity e = host().entityOf(static_cast<std::uint64_t>(id));
    if (!e.isValid() || !host().scene().isAlive(e)) return 0;
    copyMat(host().scene().worldMatrix(e), o);
    return 1;
}

// ============================================================================
// ABI v2 — viewport picking + RHI command stream (WebGL2 executor)
// ============================================================================
// Node id under viewport pixel (x, y) of the last fm_editor_render size;
// 0 = nothing. Does not change the selection.
FM_EXPORT("fm_engine_pick") double fm_engine_pick(float x, float y) { return double(host().pickAt(x, y)); }

// Records the frame prepared by the last fm_editor_render through the RHI
// (WebRenderPass -> webgl2::CommandStream). Returns the stream length in
// uint32 words; 0 means recording failed.
FM_EXPORT("fm_editor_rhi_record")
int fm_editor_rhi_record() {
    auto& h = host();
    auto& r = rhi();
    r.stream.reset();
    // Generated meshes (Water3D, procedural nodes) grow the mesh library.
    while (int(r.meshVB.size()) < h.meshCount()) {
        const std::uint32_t i = std::uint32_t(r.meshVB.size());
        r.meshVB.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshVertexBase + i, 0));
        r.meshIB.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshIndexBase + i, 0));
    }
    const int draws = h.drawCount();
    while (int(r.drawViews.size()) < draws)
        r.drawViews.push_back(std::make_unique<fm::webgl2::StreamBuffer>(
            fm::webgl2::kDraws, 0, std::uint32_t(r.drawViews.size() * fm::web::WebEditorHost::kDrawStride * 4)));
    fm::web::WebFrameBindings b;
    b.meshVertices = [&](int i) { return static_cast<fm::RHIBuffer*>(r.meshVB[std::size_t(i)].get()); };
    b.meshIndices = [&](int i) { return static_cast<fm::RHIBuffer*>(r.meshIB[std::size_t(i)].get()); };
    b.drawRecord = [&](int i) { return static_cast<fm::RHIBuffer*>(r.drawViews[std::size_t(i)].get()); };
    b.lines = &r.lines;
    b.overlay = &r.overlayBuf;
    b.meshPipeline = &r.mesh;
    b.linePipeline = &r.line;
    b.overlayPipeline = &r.overlay;
    b.particles = &r.particles;
    b.particlePipeline = &r.particle;
    r.ok = fm::web::recordEditorFrame(h, r.stream, b);
    return r.ok ? int(r.stream.words().size()) : 0;
}
FM_EXPORT("fm_editor_rhi_stream_ptr") const std::uint32_t* fm_editor_rhi_stream_ptr() { return rhi().stream.words().data(); }
FM_EXPORT("fm_editor_rhi_stats")
int fm_editor_rhi_stats() {
    const auto& s = rhi().stream.stats();
    fm::web::JsonWriter w;
    w.beginObject().kv("backend", "webgl2-command-stream").kv("ok", rhi().ok).kv("words", static_cast<unsigned long long>(rhi().stream.words().size()))
        .kv("draws", s.draws).kv("indexedDraws", s.indexedDraws).kv("indices", static_cast<unsigned long long>(s.indices))
        .kv("vertices", static_cast<unsigned long long>(s.vertices)).kv("pipelineBinds", s.pipelineBinds).kv("unsupported", s.unsupported)
        .endObject();
    return out(w.str());
}
// Records the same frame through the Null RHI backend (engine/rhi/null)
// and reports what it captured — a cross-check of the RHI recording that
// does not depend on the browser.
FM_EXPORT("fm_editor_rhi_null_check")
int fm_editor_rhi_null_check() {
    auto& h = host();
    auto dev = fm::createDefaultBackend(fm::BackendType::Null);
    auto cl = dev->createCommandList();
    auto mesh = dev->createPipeline(), line = dev->createPipeline(), ov = dev->createPipeline(), part = dev->createPipeline();
    auto particles = dev->createBuffer(std::size_t(h.particleCount()) * fm::web::WebEditorHost::kParticleStride * 4 + 4);
    auto lines = dev->createBuffer(std::size_t(h.lineVertexCount()) * 28 + 4);
    auto overlay = dev->createBuffer(std::size_t(h.overlayVertexCount()) * 28 + 4);
    auto records = dev->createBuffer(std::size_t(h.drawCount()) * fm::web::WebEditorHost::kDrawStride * 4 + 4);
    std::vector<std::unique_ptr<fm::RHIBuffer>> vb, ib;
    for (int i = 0; i < h.meshCount(); ++i) {
        const auto* m = h.mesh(i);
        vb.push_back(dev->createBuffer(m->vertices.size() * 4));
        vb.back()->upload(m->vertices.data(), m->vertices.size() * 4);
        ib.push_back(dev->createBuffer(m->indices.size() * 4));
        ib.back()->upload(m->indices.data(), m->indices.size() * 4);
    }
    fm::web::WebFrameBindings b;
    b.meshVertices = [&](int i) { return vb[std::size_t(i)].get(); };
    b.meshIndices = [&](int i) { return ib[std::size_t(i)].get(); };
    b.drawRecord = [&](int) { return records.get(); };
    b.lines = lines.get();
    b.overlay = overlay.get();
    b.meshPipeline = mesh.get();
    b.linePipeline = line.get();
    b.overlayPipeline = ov.get();
    b.particles = particles.get();
    b.particlePipeline = part.get();
    bool ok = fm::web::recordEditorFrame(h, *cl, b);
    auto* ncl = dynamic_cast<fm::nullrhi::NullCommandList*>(cl.get());
    unsigned indexed = 0, plain = 0;
    unsigned long long indices = 0;
    if (ncl)
        for (const auto& d : ncl->draws) {
            if (d.indexed) { ++indexed; indices += d.count; } else ++plain;
        }
    fm::web::JsonWriter w;
    w.beginObject().kv("backend", "null").kv("ok", ok && ncl && ncl->began && ncl->ended).kv("indexedDraws", indexed).kv("draws", plain)
        .kv("indices", indices).endObject();
    return out(w.str());
}

// ============================================================================
// ABI v2 — dock layout (PanelLayout / SessionSerializer, engine/editor/Studio.h)
// The browser persists fm_editor_layout_get() in localStorage and hands it
// back with fm_editor_layout_set(); C++ owns the layout.
// ============================================================================
FM_EXPORT("fm_editor_layout_get") int fm_editor_layout_get() { return out(host().layoutJson()); }
FM_EXPORT("fm_editor_layout_set") int fm_editor_layout_set(const char* p, int n) {
    return host().setLayoutJson(str(p, n)) ? 1 : 0;
}
FM_EXPORT("fm_editor_layout_reset") void fm_editor_layout_reset() { host().executeCommand("panel.reset", "{}"); }
FM_EXPORT("fm_editor_session_json") int fm_editor_session_json() { return out(host().sessionJson()); }

// ============================================================================
// ABI v2 — scripting (FM Script via ScriptInspector/ScriptInterpreter,
// ClassDB, ScriptServer)
// ============================================================================
// Compiles FM Script source; JSON {ok, errors:[{line,message}], functions}.
FM_EXPORT("fm_engine_script_check")
int fm_engine_script_check(const char* src, int len) {
    return out(host().executeCommand("script.compile", "{\"source\":" + jsonString(str(src, len)) + "}"));
}
// Loads source into a fresh interpreter, runs top-level code, then calls
// `fn` (if non-empty) with no arguments. JSON {ok, result, output, errors}.
FM_EXPORT("fm_engine_script_run")
int fm_engine_script_run(const char* src, int len, const char* fn, int fnLen) {
    fm::ScriptInterpreter si;
    si.setCaptureOutput(true);
    si.setMaxSteps(1000000);
    bool ok = si.load(str(src, len)) && si.run();
    fm::ScriptValue result;
    const std::string f = str(fn, fnLen);
    if (ok && !f.empty()) {
        if (!si.hasFunction(f)) ok = false;
        else result = si.call(f, {}, &ok);
    }
    fm::web::JsonWriter w;
    w.beginObject().kv("ok", ok).kv("result", result.toString());
    w.key("output").beginArray();
    for (const auto& l : si.output()) w.value(l);
    w.endArray();
    w.key("errors").beginArray();
    for (const auto& e : si.errors()) w.beginObject().kv("line", static_cast<unsigned long long>(e.line)).kv("message", e.message).endObject();
    if (ok == false && si.errors().empty() && !f.empty() && !si.hasFunction(f))
        w.beginObject().kv("line", 0).kv("message", "no function '" + f + "'").endObject();
    w.endArray();
    w.endObject();
    return out(w.str());
}
// ClassDB + ScriptServer registries: {classdb:[{name,base,properties,methods}], scriptServer:[names]}.
FM_EXPORT("fm_engine_script_classes")
int fm_engine_script_classes() {
    auto& db = fm::ClassDB::getInstance();
    fm::web::JsonWriter w;
    w.beginObject().key("classdb").beginArray();
    for (const auto& name : db.getClassNames()) {
        const fm::ClassInfo* ci = db.getClass(name);
        w.beginObject().kv("name", name).kv("base", db.getBaseClass(name));
        w.kv("properties", static_cast<unsigned long long>(ci ? ci->properties.size() : 0));
        w.kv("methods", static_cast<unsigned long long>(ci ? ci->methods.size() : 0)).endObject();
    }
    w.endArray();
    w.key("scriptServer").beginArray();
    for (const auto& n : fm::ScriptServer::getInstance().getScriptClassNames()) w.value(n);
    w.endArray();
    w.endObject();
    return out(w.str());
}

// ============================================================================
// ABI v2 — asset loading (GLTFLoader, ImageLoader, project file system)
// ============================================================================
// Imports bytes into the project file system at a res:// path (registered
// in the AssetRegistry; shows up in the FileSystem dock). 1 = ok.
FM_EXPORT("fm_engine_load_file")
int fm_engine_load_file(const char* path, int pathLen, const char* data, int len) {
    return runCommand("fs.write", "{\"path\":" + jsonString(str(path, pathLen)) + ",\"base64\":\"" +
                                      fm::web::base64Encode(str(data, len)) + "\"}");
}
// Parses a .glb / embedded .gltf; JSON summary of what the loader produced.
FM_EXPORT("fm_engine_load_gltf")
int fm_engine_load_gltf(const std::uint8_t* data, int len) {
    fm::GLTFModel model;
    bool ok = data && len > 0 && fm::GLTFLoader::loadMemory(data, std::size_t(len), "", model);
    fm::web::JsonWriter w;
    w.beginObject().kv("ok", ok);
    if (!ok) w.kv("error", "GLTFLoader could not parse the data (expected .glb or .gltf with embedded buffers)");
    w.key("meshes").beginArray();
    for (const auto& m : model.meshes)
        w.beginObject().kv("name", m.name).kv("vertices", static_cast<unsigned long long>(m.vertices.size()))
            .kv("indices", static_cast<unsigned long long>(m.indices.size())).endObject();
    w.endArray();
    w.kv("nodes", static_cast<unsigned long long>(model.nodes.size()));
    w.kv("materials", static_cast<unsigned long long>(model.materials.size()));
    w.kv("animations", static_cast<unsigned long long>(model.animationClips.size()));
    w.key("aabbMin").vec3(fm::Vec3(model.aabbMin[0], model.aabbMin[1], model.aabbMin[2]));
    w.key("aabbMax").vec3(fm::Vec3(model.aabbMax[0], model.aabbMax[1], model.aabbMax[2]));
    w.endObject();
    return out(w.str());
}
// Decodes PNG / JPG / BMP / TGA; JSON {ok, width, height, channels}.
FM_EXPORT("fm_engine_load_image")
int fm_engine_load_image(const std::uint8_t* data, int len) {
    fm::Image img;
    bool ok = data && len > 0 && fm::ImageLoader::loadMemory(data, std::size_t(len), img);
    fm::web::JsonWriter w;
    w.beginObject().kv("ok", ok);
    if (ok) w.kv("width", img.width()).kv("height", img.height()).kv("channels", img.channels());
    else w.kv("error", "ImageLoader could not decode the data (PNG, JPG, BMP, TGA)");
    w.endObject();
    return out(w.str());
}

// ============================================================================
// ABI v2 — animation (AnimationClip + sampleClip)
// ============================================================================
// Creates an empty clip; returns its id (1-based).
FM_EXPORT("fm_engine_anim_clip_create")
int fm_engine_anim_clip_create(const char* name, int len) {
    fm::AnimationClip c;
    c.name = str(name, len);
    g_clips.push_back(std::move(c));
    return int(g_clips.size());
}
FM_EXPORT("fm_engine_anim_clip_count") int fm_engine_anim_clip_count() { return int(g_clips.size()); }
// Adds a position(+uniform scale 1, identity rotation) key to bone `bone`.
FM_EXPORT("fm_engine_anim_add_key")
int fm_engine_anim_add_key(int clip, int bone, float time, float x, float y, float z) {
    if (clip < 1 || clip > int(g_clips.size()) || bone < 0 || bone > kMaxAnimBone || !(time >= 0.0f)) return 0;
    auto& c = g_clips[std::size_t(clip - 1)];
    fm::AnimationTrack* t = nullptr;
    for (auto& tr : c.tracks) if (tr.boneIndex == bone) t = &tr;
    if (!t) { c.tracks.push_back({}); t = &c.tracks.back(); t->boneIndex = bone; }
    fm::AnimKeyframe k;
    k.time = time;
    k.position = fm::Vec3(x, y, z);
    t->addKeyframe(k);
    c.computeDuration();
    return 1;
}
// Samples bone `bone` at `time`; writes position xyz to o. 1 = animated.
FM_EXPORT("fm_engine_anim_sample")
int fm_engine_anim_sample(int clip, int bone, float time, float* o) {
    if (clip < 1 || clip > int(g_clips.size()) || bone < 0 || bone > kMaxAnimBone || !o) return 0;
    auto poses = fm::sampleClip(g_clips[std::size_t(clip - 1)], std::size_t(bone) + 1, time);
    const auto& p = poses[std::size_t(bone)];
    o[0] = p.position.x; o[1] = p.position.y; o[2] = p.position.z;
    return p.animated ? 1 : 0;
}
FM_EXPORT("fm_engine_anim_clip_info")
int fm_engine_anim_clip_info(int clip) {
    if (clip < 1 || clip > int(g_clips.size())) return out("{\"ok\":false,\"error\":\"no clip " + std::to_string(clip) + "\"}");
    const auto& c = g_clips[std::size_t(clip - 1)];
    std::size_t keys = 0;
    for (const auto& t : c.tracks) keys += t.keyframes.size();
    fm::web::JsonWriter w;
    w.beginObject().kv("ok", true).kv("name", c.name).kv("duration", c.effectiveDuration())
        .kv("tracks", static_cast<unsigned long long>(c.tracks.size())).kv("keys", static_cast<unsigned long long>(keys)).endObject();
    return out(w.str());
}

// ============================================================================
// ABI v2 — audio (AudioMixer). Compiled only with -DFM_WEBAUDIO (the web
// build defines it; WebAudio output itself is not wired yet — see
// docs/web/WEB_EDITOR_ARCHITECTURE.md). fm_engine_audio_available() is
// always exported so the page can tell which build it got.
// ============================================================================
#if defined(FM_WEBAUDIO)
namespace {
fm::AudioMixer& mixer() {
    static fm::AudioMixer m;
    return m;
}
} // namespace
FM_EXPORT("fm_engine_audio_available") int fm_engine_audio_available() { return 1; }
// Creates a bus (parent 0 = top level); returns its id, 0 if the name exists.
FM_EXPORT("fm_engine_audio_bus_create")
int fm_engine_audio_bus_create(const char* name, int len, int parent) {
    const std::string n = str(name, len);
    return int(parent > 0 ? mixer().createChildBus(std::uint32_t(parent), n) : mixer().createBus(n));
}
FM_EXPORT("fm_engine_audio_bus_set_volume") int fm_engine_audio_bus_set_volume(int id, float v) {
    fm::AudioBus* b = mixer().getBus(std::uint32_t(id));
    if (!b) return 0;
    b->setVolume(v);
    return 1;
}
FM_EXPORT("fm_engine_audio_bus_set_mute") int fm_engine_audio_bus_set_mute(int id, int m) {
    fm::AudioBus* b = mixer().getBus(std::uint32_t(id));
    if (!b) return 0;
    b->setMute(m != 0);
    return 1;
}
// Effective gain of a bus (volume x parents, 0 when muted / not soloed).
FM_EXPORT("fm_engine_audio_bus_gain") float fm_engine_audio_bus_gain(int id) { return mixer().busGain(std::uint32_t(id)); }
FM_EXPORT("fm_engine_audio_buses")
int fm_engine_audio_buses() {
    fm::web::JsonWriter w;
    w.beginArray();
    for (const auto& n : mixer().busNames()) {
        const fm::AudioBus* b = mixer().getBusByName(n);
        w.beginObject().kv("name", n).kv("volume", b ? b->volume() : 0.0f).kv("muted", b ? b->muted() : false).endObject();
    }
    w.endArray();
    return out(w.str());
}
#else
FM_EXPORT("fm_engine_audio_available") int fm_engine_audio_available() { return 0; }
#endif

#if !defined(__wasm__) && !defined(FM_WEB_MAIN_NO_MAIN)
// Native build (CI syntax/link check): exercise the ABI once. Tests that
// include this file (tests/wasm_abi_fuzz_test.cpp) define FM_WEB_MAIN_NO_MAIN.
int main() {
    fm_engine_init();
    fm_editor_project_new("Native", 6);
    return fm_editor_snapshot() > 0 ? 0 : 1;
}
#endif
