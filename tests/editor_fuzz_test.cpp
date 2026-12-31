// FM Engine — editor/ABI fuzz test (Phase 1, finding A-01).
//
// The browser and desktop editors run the C++ engine as wasm32-wasi without C++ exceptions: any
// exception that escapes C++ traps the page ("unreachable") and loses unsaved work. This test
// drives every input surface the Wasm ABI exposes (web_main.cpp) through WebEditorHost with
// generated and mutated inputs and FAILS if any C++ exception escapes, any call hangs, or the
// editor's own outputs stop being valid JSON:
//
//   - every command id dispatched by WebEditorHost (extracted from engine/editor/WebEditor.h, so new
//     commands are fuzzed automatically) with random / type-confused / extreme arguments
//   - node.set_property with every property key the host understands
//   - FM Script sources (grammar-based + mutations: huge literals, truncation, garbage bytes)
//   - scene / project containers (mutated exports, mutated JSON payloads re-packed with valid headers)
//   - JSON parser (random bytes, deep nesting, huge numbers)
//   - tick / pointer / wheel / key events with NaN, inf, negative and huge values
//   - play mode (game.play + ticks + game.stop) and RHI frame recording (WebGL2 command stream)
//
//   FM_FUZZ_ITERS (default 4000)  FM_FUZZ_SEED (default 20261231)
//
// Native builds have exceptions, so an escaped exception is caught here and reported with the input
// that produced it; that same input would trap the Wasm build.

#include "editor/WebEditor.h"
#include "editor/WebRenderPass.h"
#include "rhi/webgl2/WebGL2CommandStream.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <memory>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifndef FM_SOURCE_DIR
#define FM_SOURCE_DIR "."
#endif

using fm::web::WebEditorHost;

namespace {

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 1) {}
    std::uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    int range(int n) { return n <= 0 ? 0 : int(next() % std::uint64_t(n)); }
    bool chance(int pct) { return range(100) < pct; }
    double unit() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
};

int gFail = 0, gOps = 0, gHangs = 0;
// Hang budget per call. main() raises it to 4x the slowest normal operation measured on
// this machine (see the calibration there), never below 3000 ms.
double gHangMs = 3000.0;
std::string gWhere;

void failure(const std::string& what, const std::string& op, const std::string& input) {
    ++gFail;
    if (gFail <= 25) {
        std::string in = input.size() > 400 ? input.substr(0, 400) + "...(" + std::to_string(input.size()) + " bytes)" : input;
        for (char& c : in) if (static_cast<unsigned char>(c) < 32 && c != '\n') c = '?';
        std::printf("FAIL [%s] %s: %s\n    input: %s\n", gWhere.c_str(), op.c_str(), what.c_str(), in.c_str());
    }
}

// Runs fn; reports escaped exceptions and calls slower than the hang budget (gHangMs).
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
    if (ms > gHangMs) {
        ++gHangs;
        failure("call took " + std::to_string(int(ms)) + " ms (hang budget " + std::to_string(int(gHangMs)) + " ms)", op, input);
    }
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
    for (auto it = std::sregex_iterator(src.begin(), src.end(), re); it != std::sregex_iterator(); ++it)
        out.insert((*it)[1].str());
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

const char* kExtremeNumbers[] = {"0", "-0", "1", "-1", "2147483647", "-2147483648", "4294967296", "9007199254740993",
                                 "1e308", "-1e308", "1e-320", "1e400", "-1e400", "0.5", "3.4028236e38", "1e39",
                                 "18446744073709551616", "123456789012345678901234567890"};

struct Gen {
    Rng& r;
    const std::vector<std::string>& keys;
    const std::vector<std::string>& types;
    std::vector<std::uint64_t> ids;
    std::vector<std::string> strings{"", "res://", "res://a.fms", "res://scenes/main.fm", "res://../x", "/etc/passwd",
                                     "Node3D", "MeshInstance3D", "box", "sphere", "left", "+x", "position", "script",
                                     "water.size", "fluid.reset", "mat_default", "\xff\xfe", "\xc3\x28", "a\nb"};

    std::string number() {
        switch (r.range(5)) {
            case 0: return kExtremeNumbers[r.range(int(sizeof kExtremeNumbers / sizeof *kExtremeNumbers))];
            case 1: { std::string d = "1"; const int n = 1 + r.range(500); for (int i = 0; i < n; ++i) d += char('0' + r.range(10)); return d; }
            case 2: return std::to_string(r.range(2000) - 1000);
            case 3: return ids.empty() ? "1" : std::to_string(ids[std::size_t(r.range(int(ids.size())))]);
            default: { char b[64]; std::snprintf(b, sizeof b, "%.9g", (r.unit() - 0.5) * std::pow(10.0, r.range(12))); return b; }
        }
    }
    std::string string() {
        switch (r.range(5)) {
            case 0: return jsonStr(strings[std::size_t(r.range(int(strings.size())))]);
            case 1: return jsonStr(types.empty() ? "Node" : types[std::size_t(r.range(int(types.size())))]);
            case 2: { std::string s; const int n = r.range(40); for (int i = 0; i < n; ++i) s += char(32 + r.range(95)); return jsonStr(s); }
            case 3: return jsonStr(std::string(std::size_t(r.range(5000)), 'x'));
            default: return jsonStr(keys.empty() ? "k" : keys[std::size_t(r.range(int(keys.size())))]);
        }
    }
    std::string value(int depth = 0) {
        const int k = depth > 3 ? r.range(5) : r.range(8);
        switch (k) {
            case 0: case 1: return number();
            case 2: case 3: return string();
            case 4: return r.chance(50) ? "true" : (r.chance(50) ? "false" : "null");
            case 5: { std::string a = "["; const int n = r.range(5); for (int i = 0; i < n; ++i) { if (i) a += ","; a += value(depth + 1); } return a + "]"; }
            case 6: return object(depth + 1);
            default: return "[" + number() + "," + number() + "," + number() + "]";
        }
    }
    std::string object(int depth = 0) {
        std::string o = "{";
        const int n = r.range(6);
        for (int i = 0; i < n; ++i) {
            if (i) o += ",";
            o += jsonStr(keys.empty() ? "id" : keys[std::size_t(r.range(int(keys.size())))]) + ":" + value(depth);
        }
        return o + "}";
    }
};

const char* kScriptSeeds[] = {
    "func update(dt)\n  set r rotate(0, dt, 0)\n  return 0\nend\n",
    "func start()\n  set x 1\n  repeat 3\n    set x x + 1\n  end\n  print x\nend\n",
    "func f(a, b)\n  if a > b then\n    return a\n  elif a == b then\n    return 0\n  else\n    return b\n  end\nend\n",
    "func g()\n  set arr array(1, 2, 3)\n  for i from 0 to length(arr)\n    print arr[i]\n  end\nend\n",
    "class Enemy extends Node\n  func update(dt)\n    switch 1\n    case 1\n      print \"one\"\n    default\n      print \"other\"\n    end\n  end\nend\n",
    "func w()\n  set i 0\n  while i < 10\n    set i i + 1\n    if i == 5 then\n      break\n    end\n  end\nend\n",
};
const char* kScriptTokens[] = {"func", "end", "set", "if", "then", "else", "elif", "repeat", "while", "for", "from", "to",
                               "return", "print", "array", "length", "class", "extends", "new", "switch", "case",
                               "default", "and", "or", "not", "true", "false", "break", "continue", "delta", "(", ")",
                               "[", "]", ",", "+", "-", "*", "/", "%", "==", "!=", "<", ">", "=", "!", ".", "\"s\"",
                               "\"", "x", "y", "dt", "self", "\n", "\n", "  ", "0", "1", "3.5", "-2", "1e5", "0.",
                               "100000000000000000000000000000000000000000000000000"};

std::string mutate(Rng& r, std::string s) {
    const int n = 1 + r.range(4);
    for (int k = 0; k < n && !s.empty(); ++k) {
        const std::size_t p = std::size_t(r.range(int(s.size())));
        switch (r.range(7)) {
            case 0: s.erase(p, std::size_t(1 + r.range(8))); break;
            case 1: s.insert(p, 1, char(r.range(256))); break;
            case 2: s[p] = char(r.range(256)); break;
            case 3: s = s.substr(0, p); break;
            case 4: s.insert(p, std::string(std::size_t(1 + r.range(400)), char('0' + r.range(10)))); break;
            case 5: s.insert(p, s.substr(p, std::size_t(r.range(64)))); break;
            default: s.insert(p, kScriptTokens[r.range(int(sizeof kScriptTokens / sizeof *kScriptTokens))]); break;
        }
    }
    return s;
}

std::string script(Rng& r) {
    if (r.chance(60)) return mutate(r, kScriptSeeds[r.range(int(sizeof kScriptSeeds / sizeof *kScriptSeeds))]);
    std::string s;
    const int n = r.range(80);
    for (int i = 0; i < n; ++i) { s += kScriptTokens[r.range(int(sizeof kScriptTokens / sizeof *kScriptTokens))]; s += ' '; }
    return s;
}

bool validJson(const std::string& s) { fm::JsonValue v; return fm::parseJson(s, v); }

std::vector<std::uint64_t> nodeIds(WebEditorHost& h) {
    std::vector<std::uint64_t> ids;
    fm::JsonValue v;
    if (!fm::parseJson(h.snapshot(), v)) return ids;
    if (const fm::JsonValue* n = v.find("nodes"))
        for (const auto& x : n->asArray())
            if (const fm::JsonValue* id = x.find("id")) ids.push_back(std::uint64_t(id->asNumber()));
    return ids;
}

void renderFrame(WebEditorHost& h, int w, int ht) {
    const int draws = h.renderPrepare(w, ht);
    fm::webgl2::CommandStream cs;
    fm::webgl2::StreamPipeline pm(fm::webgl2::PipelineKind::LitMesh), pl(fm::webgl2::PipelineKind::Lines),
        po(fm::webgl2::PipelineKind::Overlay);
    fm::webgl2::StreamBuffer lines(fm::webgl2::kLines, 0), overlay(fm::webgl2::kOverlay, 0);
    std::vector<std::unique_ptr<fm::webgl2::StreamBuffer>> vb, ib, views;
    for (int i = 0; i < h.meshCount(); ++i) {
        vb.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshVertexBase + i, 0));
        ib.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshIndexBase + i, 0));
    }
    for (int i = 0; i < std::max(0, draws); ++i)
        views.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kDraws, 0, std::uint32_t(i * WebEditorHost::kDrawStride * 4)));
    fm::web::WebFrameBindings b;
    b.meshVertices = [&](int i) -> fm::RHIBuffer* { return i >= 0 && std::size_t(i) < vb.size() ? vb[std::size_t(i)].get() : nullptr; };
    b.meshIndices = [&](int i) -> fm::RHIBuffer* { return i >= 0 && std::size_t(i) < ib.size() ? ib[std::size_t(i)].get() : nullptr; };
    b.drawRecord = [&](int i) -> fm::RHIBuffer* { return i >= 0 && std::size_t(i) < views.size() ? views[std::size_t(i)].get() : nullptr; };
    b.lines = &lines;
    b.overlay = &overlay;
    b.meshPipeline = &pm;
    b.linePipeline = &pl;
    b.overlayPipeline = &po;
    fm::web::recordEditorFrame(h, cs, b);
}

}  // namespace

int main() {
    const char* itersEnv = std::getenv("FM_FUZZ_ITERS");
    const char* seedEnv = std::getenv("FM_FUZZ_SEED");
    const int iters = itersEnv ? std::max(1, std::atoi(itersEnv)) : 4000;
    const std::uint64_t seed = seedEnv ? std::strtoull(seedEnv, nullptr, 10) : 20261231ull;
    Rng r(seed);

    const std::string src = readSource("engine/editor/WebEditor.h");
    if (src.empty()) { std::printf("FAIL: cannot read engine/editor/WebEditor.h (run from the repo root or set FM_SOURCE_DIR)\n"); return 1; }
    std::vector<std::string> commands = extract(src, R"(id == "([a-z0-9_]+\.[a-z0-9_.]+)\")");
    for (const auto& p : extract(src, R"(id\.rfind\("([a-z0-9_]+\.)\", 0\) == 0)")) commands.push_back(p + "x");
    std::vector<std::string> keys = extract(src, R"(\ba\.(?:str|num|has|get|id|boolean|vec3|integer)\("([A-Za-z0-9_./]+)\")");
    std::vector<std::string> props = extract(src, R"(key == "([A-Za-z0-9_./]+)\")");
    for (const auto& p : extract(src, R"(key\.rfind\("([a-z0-9_]+\.)\", 0\))")) props.push_back(p + "size");
    for (const char* k : {"water.windSpeed", "water.grid", "water.fftResolution", "fluid.particleCount", "fluid.size", "script", "mesh", "name"})
        props.push_back(k);
    // Node types straight from the editor's own catalog (Create New Node dialog).
    std::vector<std::string> types;
    for (const auto& t : fm::web::nodeTypes()) types.emplace_back(t.type);
    std::printf("editor fuzz: seed %llu, %d iterations, %zu commands, %zu argument keys, %zu property keys, %zu node types\n",
                static_cast<unsigned long long>(seed), iters, commands.size(), keys.size(), props.size(), types.size());
    if (commands.size() < 80 || keys.size() < 30 || types.size() < 20) {
        std::printf("FAIL: extraction found too few commands/keys/types — the fuzzer would not cover the editor\n");
        return 1;
    }

    auto host = std::make_unique<WebEditorHost>();
    Gen g{r, keys, types, {}};
    auto seedScene = [&](WebEditorHost& h) {
        h.projectNew("Fuzz");
        h.executeCommand("scene.create_root", R"({"type":"Node3D","name":"World"})");
        const char* kinds[] = {"MeshInstance3D", "RigidBody3D", "StaticBody3D", "Camera3D", "DirectionalLight3D",
                               "Water3D", "FluidVolume3D", "Node2D", "Sprite2D", "Label"};
        for (const char* k : kinds) h.executeCommand("node.create", std::string(R"({"type":")") + k + R"("})");
    };
    seedScene(*host);
    {
        // Calibrate the hang budget on this machine. The seeded scene's play op (Water3D
        // ocean FFT + FluidVolume3D SPH for 5 ticks) and a full-HD render are the heaviest
        // normal operations: ~1.5 s under ASan -O0 locally, and slower on loaded CI runners,
        // so a fixed 3000 ms budget failed at random (A-13). A call is a hang when it takes
        // more than 4x the slowest of these; exceptions and invalid JSON fail exactly as before.
        WebEditorHost& h = *host;
        double slowest = 0.0;
        for (int k = 0; k < 2; ++k) {
            auto t0 = std::chrono::steady_clock::now();
            h.executeCommand("game.play", "{}");
            for (int i = 0; i < 5; ++i) h.tick(1.0f / 60.0f);
            renderFrame(h, 320, 200);
            h.executeCommand("game.stop", "{}");
            slowest = std::max(slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            t0 = std::chrono::steady_clock::now();
            renderFrame(h, 1920, 1080);
            slowest = std::max(slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        gHangMs = std::max(3000.0, 4.0 * slowest);
        std::printf("editor fuzz: slowest normal operation %.0f ms -> hang budget %.0f ms\n", slowest, gHangMs);
    }
    std::string lastScene = host->sceneExport(), lastProject = host->projectExport();

    for (int it = 0; it < iters; ++it) {
        gWhere = "iter " + std::to_string(it) + " seed " + std::to_string(seed);
        WebEditorHost& h = *host;
        if (it % 50 == 0) g.ids = nodeIds(h);
        const int op = r.range(100);
        if (op < 40) {  // any command with generated arguments
            const std::string& id = commands[std::size_t(r.range(int(commands.size())))];
            if (id == "project.new" || id == "project.open") continue;  // reset handled below
            const std::string args = r.chance(5) ? std::string("[1,2]") : g.object();
            guarded("command " + id, args, [&] { const std::string out = h.executeCommand(id, args); if (!validJson(out)) failure("command result is not JSON", id, out); });
        } else if (op < 55) {  // set_property with real keys
            const std::string key = props[std::size_t(r.range(int(props.size())))];
            const std::string id = g.ids.empty() ? "1" : std::to_string(g.ids[std::size_t(r.range(int(g.ids.size())))]);
            const std::string value = key == "script" ? jsonStr(script(r)) : g.value();
            const std::string args = "{\"id\":" + id + ",\"key\":" + jsonStr(key) + ",\"value\":" + value + "}";
            guarded("node.set_property " + key, args, [&] { h.executeCommand("node.set_property", args); });
        } else if (op < 67) {  // FM Script
            const std::string s = script(r);
            const std::string args = "{\"source\":" + jsonStr(s) + "}";
            guarded("script.compile", s, [&] { h.executeCommand("script.compile", args); });
        } else if (op < 73) {  // scene import (mutated container or mutated JSON payload)
            std::string data;
            if (r.chance(50)) data = mutate(r, lastScene);
            else data = fm::web::packContainer(fm::web::kSceneMagic, mutate(r, h.sceneJson()));
            guarded("sceneImport", data, [&] { std::string err; h.sceneImport(data, "", err); });
        } else if (op < 76) {  // project import
            std::string data = r.chance(50) ? mutate(r, lastProject) : lastProject;
            guarded("projectImport", data, [&] { std::string err; h.projectImport(data, err); });
        } else if (op < 80) {  // JSON parser
            std::string j = r.chance(30) ? std::string(std::size_t(r.range(3000)), '[') : mutate(r, g.object());
            guarded("parseJson", j, [&] { fm::JsonValue v; fm::parseJson(j, v); });
        } else if (op < 88) {  // input events and time
            const float vals[] = {0.0f, 1.0f / 60.0f, -1.0f, 1e9f, std::numeric_limits<float>::quiet_NaN(),
                                  std::numeric_limits<float>::infinity(), 0.1f};
            const float a = vals[r.range(7)], b = vals[r.range(7)];
            guarded("events", std::to_string(a) + "," + std::to_string(b), [&] {
                h.tick(a);
                h.pointer(r.range(4) - 1, b * 100.0f, a * 100.0f, r.range(5) - 1, r.range(16));
                h.wheel(a, b, r.chance(50) ? 1.0f : -1.0f);
                h.key(r.range(400) - 50, r.chance(50));
                h.resize(r.range(5000) - 100, r.range(5000) - 100);
            });
        } else if (op < 93) {  // play mode
            guarded("play", "", [&] {
                h.executeCommand("game.play", "{}");
                for (int k = 0; k < 5; ++k) h.tick(1.0f / 60.0f);
                renderFrame(h, 320, 200);
                h.executeCommand("game.stop", "{}");
            });
        } else if (op < 97) {  // render
            guarded("render", "", [&] { renderFrame(h, 1 + r.range(1920), 1 + r.range(1080)); });
        } else {  // invariants + occasional reset
            guarded("invariants", "", [&] {
                if (!validJson(h.snapshot())) failure("snapshot is not JSON", "snapshot", "");
                if (!validJson(h.sceneJson())) failure("sceneJson is not JSON", "sceneJson", "");
                lastScene = h.sceneExport();
                lastProject = h.projectExport();
            });
            if (r.chance(30)) { host = std::make_unique<WebEditorHost>(); seedScene(*host); g.ids.clear(); }
        }
    }
    std::printf("editor fuzz: %d operations, %d failures (%d hangs)\n", gOps, gFail, gHangs);
    std::printf("Passed: %d, Failed: %d\n", gOps - gFail, gFail);
    return gFail == 0 ? 0 : 1;
}
