// FM Engine — Wasm C ABI fuzz test (Phase 1, finding A-01).
//
// tests/editor_fuzz_test.cpp drives WebEditorHost directly. This test goes one layer out and
// drives the *exported C ABI itself* — web_main.cpp is compiled into this binary unchanged — the
// way the browser (web-preview/js/wasm.js) and the desktop webview call it: valid buffers from
// fm_alloc, but arbitrary contents, lengths, ids, indices and float values (NaN, inf, huge).
//
// The Wasm module has no C++ exceptions, so this test FAILS when:
//   - any C++ exception escapes an export (it would trap the page),
//   - any export takes longer than the hang budget,
//   - a returned pointer/count pair is inconsistent (every element is read, so ASan in
//     tools/ci/web_cpp_tests.sh flags out-of-bounds buffers),
//   - fm_out_len() disagrees with the length an export returned,
//   - a JSON-returning export produces invalid JSON.
//
//   FM_FUZZ_ITERS (default 3000)  FM_FUZZ_SEED (default 20261231)

#define FM_WEB_MAIN_NO_MAIN 1
#ifndef FM_WEBAUDIO
#define FM_WEBAUDIO 1  // same as web-preview/build-wasm.sh
#endif
#include "web_main.cpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <regex>
#include <set>
#include <sstream>

#ifndef FM_SOURCE_DIR
#define FM_SOURCE_DIR "."
#endif

namespace abifuzz {

#include "image_jpeg_fixtures.inc"

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 7) {}
    std::uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    int range(int n) { return n <= 0 ? 0 : int(next() % std::uint64_t(n)); }
    bool chance(int pct) { return range(100) < pct; }
    double unit() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
};

int gFail = 0, gOps = 0;
std::string gWhere;

void failure(const std::string& what, const std::string& op, const std::string& input = std::string()) {
    ++gFail;
    if (gFail > 25) return;
    std::string in = input.size() > 300 ? input.substr(0, 300) + "...(" + std::to_string(input.size()) + " bytes)" : input;
    for (char& c : in) if (static_cast<unsigned char>(c) < 32 && c != '\n') c = '?';
    std::printf("FAIL [%s] %s: %s%s%s\n", gWhere.c_str(), op.c_str(), what.c_str(), in.empty() ? "" : "\n    input: ", in.c_str());
}

template <class Fn> void guarded(const std::string& op, const std::string& input, Fn fn) {
    ++gOps;
    const auto t0 = std::chrono::steady_clock::now();
    try {
        fn();
    } catch (const std::exception& e) {
        failure(std::string("escaped C++ exception: ") + e.what(), op, input);
    } catch (...) {
        failure("escaped non-std exception", op, input);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (ms > 3000.0) failure("export took " + std::to_string(int(ms)) + " ms (hang budget 3000 ms)", op, input);
}

std::string outStr() { return std::string(fm_out_ptr(), std::size_t(fm_out_len())); }
bool validJson(const std::string& s) { fm::JsonValue v; return fm::parseJson(s, v); }

// Export returned `n` = length of the out buffer.
void checkOut(int n, const char* op, bool json) {
    if (n != fm_out_len()) failure("returned length " + std::to_string(n) + " != fm_out_len " + std::to_string(fm_out_len()), op);
    if (json && !validJson(outStr())) failure("invalid JSON output", op, outStr());
}

// Reads every element of an exported buffer (ASan turns an inconsistent count into a report).
template <class T> double touch(const T* p, long long n, const char* op) {
    if (n < 0) { failure("negative element count " + std::to_string(n), op); return 0; }
    if (n > 0 && !p) { failure("null pointer with count " + std::to_string(n), op); return 0; }
    double sum = 0;
    for (long long i = 0; i < n; ++i) sum += double(p[i]);
    return sum;
}

std::string readSource(const std::string& rel) {
    for (const std::string& base : {std::string(FM_SOURCE_DIR), std::string(".")}) {
        std::ifstream f(base + "/" + rel, std::ios::binary);
        if (f) { std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
    }
    return std::string();
}

std::vector<std::string> extract(const std::string& src, const std::string& pattern) {
    std::set<std::string> out;
    const std::regex re(pattern);
    for (auto it = std::sregex_iterator(src.begin(), src.end(), re); it != std::sregex_iterator(); ++it) out.insert((*it)[1].str());
    return std::vector<std::string>(out.begin(), out.end());
}

std::string jsonStr(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += char(c); }
        else if (c < 32) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += char(c);
    }
    return o + "\"";
}

float fval(Rng& r) {
    static const float kSpecial[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.016f, 1e-30f, 1e30f, -1e30f, 3.4e38f, -3.4e38f,
                                     std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
                                     std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::denorm_min()};
    if (r.chance(35)) return kSpecial[r.range(int(sizeof kSpecial / sizeof *kSpecial))];
    return float((r.unit() - 0.5) * std::pow(10.0, r.range(6)));
}
double dval(Rng& r, const std::vector<double>& ids) {
    static const double kSpecial[] = {0.0, -1.0, 1.0, 2.0, 4294967296.0, 9007199254740993.0, 1e300, -1e300,
                                      std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()};
    if (!ids.empty() && r.chance(60)) return ids[std::size_t(r.range(int(ids.size())))];
    return kSpecial[r.range(int(sizeof kSpecial / sizeof *kSpecial))];
}
int ival(Rng& r, int typical) {
    static const int kSpecial[] = {0, -1, 1, 2, 7, 255, 65536, 1 << 30, std::numeric_limits<int>::max(), std::numeric_limits<int>::min()};
    if (r.chance(30)) return kSpecial[r.range(int(sizeof kSpecial / sizeof *kSpecial))];
    return r.range(typical + 3) - 1;
}
std::string bytes(Rng& r, int maxLen) {
    std::string s(std::size_t(r.range(maxLen + 1)), '\0');
    for (char& c : s) c = char(r.range(256));
    return s;
}
std::string mutate(Rng& r, std::string s) {
    const int n = 1 + r.range(6);
    for (int k = 0; k < n && !s.empty(); ++k) {
        const std::size_t p = std::size_t(r.range(int(s.size())));
        switch (r.range(6)) {
            case 0: s.erase(p, std::size_t(1 + r.range(16))); break;
            case 1: s.insert(p, 1, char(r.range(256))); break;
            case 2: s[p] = char(r.range(256)); break;
            case 3: s.resize(p); break;
            case 4: s.insert(p, std::string(std::size_t(1 + r.range(300)), char('0' + r.range(10)))); break;
            default: s.insert(p, s.substr(p, std::size_t(r.range(64)))); break;
        }
    }
    return s;
}

// Minimal valid headers to start mutations from (the decoders' early-out paths are boring).
std::string minimalPng() {
    static const unsigned char k[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 1, 0, 0, 0, 1,
                                      8, 6, 0, 0, 0, 0x1F, 0x15, 0xC4, 0x89, 0, 0, 0, 13, 'I', 'D', 'A', 'T', 0x78, 0x9C, 0x63, 0x60,
                                      0x60, 0x60, 0xF8, 0x0F, 0x00, 0x01, 0x04, 0x01, 0x00, 0x5F, 0x0E, 0x2B, 0x17, 0, 0, 0, 0,
                                      'I', 'E', 'N', 'D', 0xAE, 0x42, 0x60, 0x82};
    return std::string(reinterpret_cast<const char*>(k), sizeof k);
}
std::string minimalBmp() {
    std::string b(58, '\0');
    b[0] = 'B'; b[1] = 'M'; b[2] = 58; b[10] = 54; b[14] = 40; b[18] = 1; b[22] = 1; b[26] = 1; b[28] = 24;
    return b;
}
std::string minimalTga() {
    std::string t(18 + 4, '\0');
    t[2] = 2; t[12] = 1; t[14] = 1; t[16] = 32;
    // TGA 2.0 footer — without it ImageLoader::loadMemory never reaches loadTGA.
    t += std::string(8, '\0') + "TRUEVISION-XFILE." + std::string(1, '\0');
    return t;
}
// be: big-endian header / chunk lengths — what GLTFLoader::loadGLB reads today
// (the spec says little-endian; both are seeded so the deep path is reached).
std::string minimalGlb(bool be) {
    std::string json = "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":36}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
                       "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]}],"
                       "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    while (json.size() % 4) json += ' ';
    std::string bin(36, '\0');
    const float v[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    std::memcpy(&bin[0], v, 36);
    auto u32 = [be](std::string& s, std::uint32_t x) { for (int i = 0; i < 4; ++i) s += char((x >> (be ? 8 * (3 - i) : 8 * i)) & 0xFF); };
    std::string g;
    g += "glTF";
    u32(g, 2);
    u32(g, std::uint32_t(12 + 8 + json.size() + 8 + bin.size()));
    u32(g, std::uint32_t(json.size())); g += "JSON"; g += json;
    u32(g, std::uint32_t(bin.size())); g += std::string("BIN\0", 4); g += bin;
    return g;
}

std::string jpegSeed(Rng& r) {
    switch (r.range(4)) {
        case 0: return std::string(reinterpret_cast<const char*>(k_jpg420), sizeof k_jpg420);
        case 1: return std::string(reinterpret_cast<const char*>(k_jpg444), sizeof k_jpg444);
        case 2: return std::string(reinterpret_cast<const char*>(k_jpggray), sizeof k_jpggray);
        default: return std::string(reinterpret_cast<const char*>(k_jpgprog), sizeof k_jpgprog);
    }
}

const char* kScripts[] = {
    "func answer()\n  return 6 * 7\nend\n",
    "func update(dt)\n  set r rotate(0, dt, 0)\n  return 0\nend\n",
    "func loop()\n  set i 0\n  while i < 100000000\n    set i i + 1\n  end\n  return i\nend\n",
    "func rec(n)\n  return rec(n + 1)\nend\n",
    "func f()\n  set a array(1, 2, 3)\n  return a[5]\nend\n",
    "func g()\n  return 1 / 0\nend\n",
};

std::vector<double> nodeIds() {
    std::vector<double> ids;
    fm_get_scene_snapshot();
    fm::JsonValue v;
    if (!fm::parseJson(outStr(), v)) return ids;
    if (const fm::JsonValue* n = v.find("nodes"))
        for (const auto& x : n->asArray())
            if (const fm::JsonValue* id = x.find("id")) ids.push_back(id->asNumber());
    return ids;
}

}  // namespace abifuzz

int main() {
    using namespace abifuzz;
    const char* itersEnv = std::getenv("FM_FUZZ_ITERS");
    const char* seedEnv = std::getenv("FM_FUZZ_SEED");
    const int iters = itersEnv ? std::max(1, std::atoi(itersEnv)) : 3000;
    const std::uint64_t seed = seedEnv ? std::strtoull(seedEnv, nullptr, 10) : 20261231ull;
    Rng r(seed);

    const std::string src = readSource("engine/editor/WebEditor.h");
    std::vector<std::string> commands = extract(src, R"(id == "([a-z0-9_]+\.[a-z0-9_.]+)\")");
    std::vector<std::string> keys = extract(src, R"(\ba\.(?:str|num|has|get|id|boolean|vec3|integer)\("([A-Za-z0-9_./]+)\")");
    std::vector<std::string> types;
    for (const auto& t : fm::web::nodeTypes()) types.emplace_back(t.type);
    std::printf("wasm ABI fuzz: seed %llu, %d iterations, %zu commands, %zu argument keys, %zu node types\n",
                static_cast<unsigned long long>(seed), iters, commands.size(), keys.size(), types.size());
    if (commands.size() < 80 || keys.size() < 30 || types.size() < 20) {
        std::printf("FAIL: extraction found too few commands/keys/types (run from the repo root or define FM_SOURCE_DIR)\n");
        return 1;
    }

    auto args = [&](const std::vector<double>& ids) {
        std::string o = "{";
        const int n = r.range(6);
        for (int i = 0; i < n; ++i) {
            if (i) o += ",";
            o += jsonStr(keys[std::size_t(r.range(int(keys.size())))]) + ":";
            switch (r.range(6)) {
                case 0: { char b[64]; std::snprintf(b, sizeof b, "%.17g", dval(r, ids)); o += std::isfinite(std::atof(b)) ? b : "1e400"; break; }
                case 1: o += jsonStr(types[std::size_t(r.range(int(types.size())))]); break;
                case 2: o += "[" + std::to_string(fval(r)) + ",1,2]"; break;
                case 3: o += r.chance(50) ? "true" : "null"; break;
                case 4: o += jsonStr(bytes(r, 20)); break;
                default: o += std::to_string(ival(r, 10)); break;
            }
        }
        return o + "}";
    };

    // Seed a scene through the legacy ABI so ids / meshes / draws exist.
    fm_engine_init();
    fm_editor_project_new("Fuzz", 4);
    fm_engine_create_entity("Node3D", 6, "World", 5, 0);
    for (const char* t : {"MeshInstance3D", "RigidBody3D", "Camera3D", "DirectionalLight3D", "Water3D", "FluidVolume3D"})
        fm_engine_create_entity(t, int(std::strlen(t)), t, int(std::strlen(t)), 0);

    std::vector<double> ids = nodeIds();
    std::string lastProject, lastScene, lastLayout;
    for (int it = 0; it < iters; ++it) {
        gWhere = "iter " + std::to_string(it) + " seed " + std::to_string(seed);
        if (it % 25 == 0) ids = nodeIds();
        const int op = r.range(34);
        switch (op) {
            case 0: case 1: case 2: {
                const std::string id = r.chance(92) ? commands[std::size_t(r.range(int(commands.size())))] : std::string(bytes(r, 12));
                const std::string a = r.chance(90) ? args(ids) : bytes(r, 64);
                guarded("fm_editor_command " + id, a, [&] { checkOut(fm_editor_command(id.data(), int(id.size()), a.data(), int(a.size())), id.c_str(), true); });
                break;
            }
            case 3: guarded("snapshot/palette/log", "", [&] {
                        checkOut(fm_editor_snapshot(), "fm_editor_snapshot", true);
                        checkOut(fm_editor_palette(), "fm_editor_palette", true);
                        checkOut(fm_editor_drain_log(), "fm_editor_drain_log", false);
                        checkOut(fm_editor_version(), "fm_editor_version", false);
                        checkOut(fm_editor_layout(), "fm_editor_layout", true);
                        checkOut(fm_engine_abi_manifest(), "fm_engine_abi_manifest", true);
                        fm_editor_state_version(); fm_editor_playing();
                    }); break;
            case 4: guarded("project export/import", "", [&] {
                        checkOut(fm_editor_project_export(), "fm_editor_project_export", false);
                        lastProject = outStr();
                        std::string in = r.chance(70) ? mutate(r, lastProject) : (r.chance(50) ? lastProject : bytes(r, 200));
                        const int ok = fm_editor_project_import(in.data(), int(in.size()));
                        if (ok != 1 && fm_out_len() == 0) failure("project import failed without an error message", "fm_editor_project_import", in);
                    }); break;
            case 5: guarded("scene export/import", "", [&] {
                        checkOut(fm_editor_scene_export(), "fm_editor_scene_export", false);
                        lastScene = outStr();
                        std::string in = r.chance(70) ? mutate(r, lastScene) : bytes(r, 200);
                        const std::string path = r.chance(50) ? "res://scenes/f.fm" : bytes(r, 16);
                        const int ok = fm_editor_scene_import(in.data(), int(in.size()), path.data(), int(path.size()));
                        if (ok != 1 && fm_out_len() == 0) failure("scene import failed without an error message", "fm_editor_scene_import", in);
                    }); break;
            case 6: {
                const std::string name = r.chance(70) ? std::string("Fuzz") : bytes(r, 40);
                guarded("fm_editor_project_new", name, [&] { fm_editor_project_new(name.data(), int(name.size())); });
                ids = nodeIds();
                break;
            }
            case 7: guarded("material bake/source", "", [&] {
                        const std::string mid = r.chance(70) ? std::string("mat_default") : bytes(r, 10);
                        const int n = fm_editor_material_bake(mid.data(), int(mid.size()), ival(r, 64));
                        checkOut(n, "fm_editor_material_bake", false);
                        const std::string ch = r.chance(60) ? std::string(r.chance(50) ? "albedo" : "normal") : bytes(r, 8);
                        const int side = r.chance(50) ? 4 : ival(r, 16);
                        std::string px = r.chance(50) && side > 0 && side <= 64 ? std::string(std::size_t(side * side * 4), '\x7f') : bytes(r, 100);
                        fm_editor_material_set_source(mid.data(), int(mid.size()), ch.data(), int(ch.size()), side,
                                                      reinterpret_cast<const unsigned char*>(px.data()), int(px.size()));
                    }); break;
            case 8: case 9: guarded("tick/input", "", [&] {
                        fm_editor_tick(r.chance(80) ? 0.016f : fval(r));
                        fm_editor_pointer(ival(r, 4), fval(r), fval(r), ival(r, 3), ival(r, 8));
                        fm_editor_wheel(fval(r), fval(r), fval(r));
                        fm_editor_key(ival(r, 300), ival(r, 2));
                        fm_engine_tick(r.chance(80) ? 0.016f : fval(r));
                    }); break;
            case 10: case 11: guarded("render buffers", "", [&] {
                        const int w = r.chance(80) ? 320 + r.range(1600) : ival(r, 4096), h = r.chance(80) ? 240 + r.range(900) : ival(r, 4096);
                        const int draws = fm_editor_render(w, h);
                        using H = fm::web::WebEditorHost;
                        if (draws != fm_editor_draw_count()) failure("render() != draw_count", "fm_editor_render");
                        touch(fm_editor_camera_ptr(), H::kCameraFloats, "camera");
                        touch(fm_editor_draw_ptr(), (long long)fm_editor_draw_count() * H::kDrawStride, "draws");
                        touch(fm_editor_line_ptr(), (long long)fm_editor_line_count() * H::kLineStride, "lines");
                        touch(fm_editor_overlay_ptr(), (long long)fm_editor_overlay_count() * H::kLineStride, "overlay");
                        touch(fm_editor_particle_ptr(), (long long)fm_editor_particle_count() * H::kParticleStride, "particles");
                        float stats[8];
                        fm_engine_get_stats(stats);
                    }); break;
            case 12: guarded("mesh library", "", [&] {
                        const int n = fm_editor_mesh_count();
                        fm_editor_mesh_library_revision();
                        for (int k = 0; k < 3; ++k) {
                            const int i = r.chance(70) ? r.range(n + 1) : ival(r, n);
                            fm_editor_mesh_revision(i);
                            checkOut(fm_editor_mesh_name(i), "fm_editor_mesh_name", false);
                            touch(fm_editor_mesh_vertices(i), (long long)fm_editor_mesh_vertex_count(i) * 6, "mesh vertices");
                            const long long ic = fm_editor_mesh_index_count(i);
                            const std::uint32_t* idx = fm_editor_mesh_indices(i);
                            touch(idx, ic, "mesh indices");
                            const long long vc = fm_editor_mesh_vertex_count(i);
                            for (long long q = 0; q < ic; ++q)
                                if (idx[q] >= std::uint64_t(vc)) { failure("index " + std::to_string(idx[q]) + " >= vertex count " + std::to_string(vc), "mesh indices"); break; }
                        }
                    }); break;
            case 13: guarded("legacy camera", "", [&] {
                        fm_engine_set_rotation(fval(r), fval(r));
                        fm_engine_set_zoom(fval(r));
                        fm_engine_set_camera(fval(r), fval(r), fval(r));
                        float m[16];
                        fm_engine_get_view_matrix(m);
                        fm_engine_get_proj_matrix(fval(r), m);
                        fm_engine_get_view_matrix(nullptr);
                        fm_engine_get_proj_matrix(1.0f, nullptr);
                    }); break;
            case 14: guarded("legacy entities", "", [&] {
                        float m[16];
                        const int n = fm_engine_get_entity_count();
                        const int i = r.chance(70) ? r.range(n + 2) - 1 : ival(r, n);
                        fm_engine_get_entity_matrix(i, m);
                        fm_engine_get_entity_matrix(i, nullptr);
                        fm_engine_get_entity_position(i, m);
                        fm_engine_set_entity_position(i, fval(r), fval(r), fval(r));
                        fm_engine_get_entity_id(i);
                        fm_engine_get_entity_world_matrix(dval(r, ids), m);
                        fm_engine_get_entity_world_matrix(dval(r, ids), nullptr);
                    }); break;
            case 15: guarded("version buffer", "", [&] {
                        char buf[96];
                        const int len = r.range(97) - 1;
                        fm_engine_get_engine_version(buf, len);
                        fm_engine_get_engine_version(nullptr, 10);
                        fm_engine_is_initialized(); fm_engine_webgpu_available(); fm_engine_abi_version(); fm_engine_set_fps(fval(r), fval(r));
                    }); break;
            case 16: case 17: guarded("legacy node ops", "", [&] {
                        const double id = dval(r, ids);
                        float v[3] = {fval(r), fval(r), fval(r)};
                        switch (r.range(7)) {
                            case 0: checkOut(fm_select_entity(id) ? fm_out_len() : fm_out_len(), "fm_select_entity", true); break;
                            case 1: fm_set_transform(id, r.chance(70) ? v : nullptr, r.chance(50) ? v : nullptr, r.chance(50) ? v : nullptr); break;
                            case 2: {
                                const std::string t = r.chance(85) ? types[std::size_t(r.range(int(types.size())))] : bytes(r, 12);
                                const std::string nm = r.chance(80) ? std::string("N") : bytes(r, 30);
                                fm_engine_create_entity(t.data(), int(t.size()), nm.data(), int(nm.size()), dval(r, ids));
                                ids = nodeIds();
                                break;
                            }
                            case 3: fm_engine_delete_entity(id); ids = nodeIds(); break;
                            case 4: { const std::string nm = bytes(r, 30); fm_engine_rename_entity(id, nm.data(), int(nm.size())); break; }
                            case 5: fm_engine_reparent_entity(id, dval(r, ids), ival(r, 2)); break;
                            default: if (r.chance(50)) fm_engine_undo(); else fm_engine_redo(); ids = nodeIds(); break;
                        }
                        fm_engine_get_selection();
                        fm_engine_pick(fval(r), fval(r));
                        checkOut(fm_get_scene_snapshot(), "fm_get_scene_snapshot", true);
                    }); break;
            case 18: case 19: guarded("rhi record", "", [&] {
                        fm_editor_render(r.chance(85) ? 640 : ival(r, 2048), r.chance(85) ? 360 : ival(r, 2048));
                        const int words = fm_editor_rhi_record();
                        touch(fm_editor_rhi_stream_ptr(), words, "rhi stream");
                        checkOut(fm_editor_rhi_stats(), "fm_editor_rhi_stats", true);
                        checkOut(fm_editor_rhi_null_check(), "fm_editor_rhi_null_check", true);
                    }); break;
            case 20: guarded("layout", "", [&] {
                        checkOut(fm_editor_layout_get(), "fm_editor_layout_get", false);
                        lastLayout = outStr();
                        std::string in = r.chance(70) ? mutate(r, lastLayout) : bytes(r, 100);
                        fm_editor_layout_set(in.data(), int(in.size()));
                        if (r.chance(20)) fm_editor_layout_reset();
                        checkOut(fm_editor_session_json(), "fm_editor_session_json", false);
                    }); break;
            case 21: case 22: {
                std::string s = kScripts[r.range(int(sizeof kScripts / sizeof *kScripts))];
                if (r.chance(70)) s = mutate(r, s);
                const std::string fn = r.chance(70) ? std::string(r.chance(50) ? "answer" : "f") : bytes(r, 8);
                guarded("script check/run", s, [&] {
                    checkOut(fm_engine_script_check(s.data(), int(s.size())), "fm_engine_script_check", true);
                    checkOut(fm_engine_script_run(s.data(), int(s.size()), fn.data(), int(fn.size())), "fm_engine_script_run", true);
                });
                break;
            }
            case 23: guarded("script classes", "", [&] { checkOut(fm_engine_script_classes(), "fm_engine_script_classes", true); }); break;
            case 24: {
                const std::string path = r.chance(60) ? "res://data/f" + std::to_string(r.range(5)) + ".bin" : bytes(r, 30);
                const std::string data = bytes(r, 300);
                guarded("fm_engine_load_file", path, [&] { fm_engine_load_file(path.data(), int(path.size()), data.data(), int(data.size())); });
                break;
            }
            case 25: case 26: {
                std::string g = r.chance(80) ? mutate(r, minimalGlb(r.chance(50))) : bytes(r, 300);
                guarded("fm_engine_load_gltf", g, [&] {
                    checkOut(fm_engine_load_gltf(reinterpret_cast<const std::uint8_t*>(g.data()), int(g.size())), "fm_engine_load_gltf", true);
                });
                break;
            }
            case 27: case 28: {
                const int which = r.range(6);
                std::string im = which == 0 ? minimalPng() : which == 1 ? minimalBmp() : which == 2 ? minimalTga()
                               : which == 3 ? jpegSeed(r) : which == 4 ? jpegSeed(r) : bytes(r, 200);
                if (r.chance(85)) im = mutate(r, im);
                guarded("fm_engine_load_image", im, [&] {
                    checkOut(fm_engine_load_image(reinterpret_cast<const std::uint8_t*>(im.data()), int(im.size())), "fm_engine_load_image", true);
                });
                break;
            }
            case 29: case 30: guarded("animation", "", [&] {
                        if (fm_engine_anim_clip_count() < 50 && r.chance(30)) { const std::string nm = bytes(r, 20); fm_engine_anim_clip_create(nm.data(), int(nm.size())); }
                        const int n = fm_engine_anim_clip_count();
                        const int clip = r.chance(80) ? r.range(n + 2) : ival(r, n);
                        const int bone = r.chance(50) ? r.range(8) : (r.chance(50) ? kMaxAnimBone + r.range(3) - 1 : ival(r, 8));
                        fm_engine_anim_add_key(clip, bone, r.chance(70) ? float(r.range(10)) * 0.25f : fval(r), fval(r), fval(r), fval(r));
                        float o[3];
                        fm_engine_anim_sample(clip, bone, fval(r), o);
                        fm_engine_anim_sample(clip, bone, 0.5f, nullptr);
                        checkOut(fm_engine_anim_clip_info(clip), "fm_engine_anim_clip_info", true);
                    }); break;
            case 31: guarded("audio", "", [&] {
                        if (fm_engine_audio_available()) {
                            const std::string nm = r.chance(60) ? "bus" + std::to_string(r.range(6)) : bytes(r, 10);
                            const int id = fm_engine_audio_bus_create(nm.data(), int(nm.size()), r.chance(60) ? 0 : ival(r, 8));
                            const int target = r.chance(60) ? id : ival(r, 8);
                            fm_engine_audio_bus_set_volume(target, fval(r));
                            fm_engine_audio_bus_set_mute(target, ival(r, 2));
                            fm_engine_audio_bus_gain(target);
                            checkOut(fm_engine_audio_buses(), "fm_engine_audio_buses", true);
                        }
                    }); break;
            case 32: guarded("alloc", "", [&] {
                        void* p = fm_alloc(r.chance(50) ? r.range(4096) : ival(r, 64));
                        fm_free(p);
                    }); break;
            default:
                if (r.chance(15)) {
                    guarded("shutdown/re-init", "", [&] {
                        fm_engine_shutdown();
                        fm_engine_init();
                        fm_editor_project_new("Fuzz", 4);
                        fm_engine_create_entity("Node3D", 6, "World", 5, 0);
                        fm_engine_create_entity("MeshInstance3D", 14, "M", 1, 0);
                    });
                    ids = nodeIds();
                }
                break;
        }
    }

    std::printf("wasm ABI fuzz: %d operations, %d failures\n", gOps, gFail);
    std::printf("Passed: %d, Failed: %d\n", gOps - gFail < 0 ? 0 : gOps - gFail, gFail);
    return gFail == 0 ? 0 : 1;
}
