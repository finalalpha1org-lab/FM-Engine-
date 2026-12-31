#!/usr/bin/env python3
"""FM Engine repository inventory & CI architectural check (read-only).

Walks every source file under engine/, shared/, desktop/, tests/ and root entry
points (uses `git ls-files` when inside a git checkout, with a safe filesystem
walk fallback), resolves #include edges, analyses CMake/CTest gaps, duplicate
types/basenames, upward layer violations, provenance/licensing categories, and
per-file evidence status, and writes:

  docs/audit/data/files.csv                one row per engine/shared file
  docs/audit/data/evidence_matrix.csv      per-file status, severity & test gate
  docs/audit/data/licensing_inventory.csv  per-file ownership/license category
  docs/audit/data/module_deps.csv          module -> module include counts
  docs/audit/data/duplicates.csv           same top-level type in several files
  docs/audit/data/ctest_gap.json           exact CMake vs CTest coverage gap
  docs/audit/data/summary.json             totals used by audit reports

Flags:
  --check            Run architectural & compliance gates; exit 1 on violations.
  --write-baseline   Write refreshed data files under docs/audit/data/ (default
                     when --check is not passed).

Usage:
  python3 tools/audit/inventory.py
  python3 tools/audit/inventory.py --check
  python3 tools/audit/inventory.py --write-baseline --check

No network, no build; Python standard library only.
"""
import argparse
import collections
import csv
import json
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
os.chdir(ROOT)

INCLUDE_ROOTS = [
    ".", "engine", "engine/core", "engine/ecs", "engine/physics", "engine/audio",
    "engine/platform", "engine/rendering", "engine/animation", "engine/editor",
    "engine/debug", "engine/media", "engine/asset", "engine/scripting", "engine/rhi",
    "shared", "third_party", "engine/ui", "engine/ai", "engine/math",
    "engine/navigation", "engine/gameplay", "engine/world", "engine/material",
]
SRC_EXT = (".h", ".hpp", ".cpp", ".c", ".inc")
SKIP_DIRS = {".git", "node_modules", "build", "third_party", "archive", ".aistudio", ".playwright-cli", "public", "dist"}
REFS = [
    "Godot", "Unreal", "Unity", "Bevy", "O3DE", "Ogre", "Stride", "Bullet", "Jolt", "Box2D",
    "Chipmunk", "PhysX", "Havok", "Chaos", "miniaudio", "stb_image", "tinygltf", "cgltf", "EnTT",
    "flecs", "Recast", "Detour", "Lua", "imgui", "FMOD", "Wwise", "Filament", "bgfx", "Dawn", "wgpu",
    "FidelityFX", "DLSS", "Source engine", "Mirror", "TextureCraft", "MaterialCraft", "Material Maker",
]
PROP_RE = re.compile(r"ported\s+from\s+[^\n.]{0,60}(?:unreal|unity|chaos|wwise|fmod)", re.I)
CRAFT_RE = re.compile(r"\b(texturecraft|materialcraft|material\s*maker)\b", re.I)
OSS_PORT_RE = re.compile(r"\b(tinygltf|stb_image|miniaudio|nlohmann|glm|magic_enum|bs::thread_pool|entt|imgui)\b", re.I)
INC_RE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.M)
GODOT_PATH = re.compile(r"\b((?:core|scene|servers|modules|drivers|editor|main|platform)/[\w/]+\.(?:h|cpp))")
STUB_RE = re.compile(
    r"in a (?:full|real) implementation|placeholder|simplif|\bstub\b|TODO|FIXME|not (?:yet )?implemented|not supported|for now|OP_UNSUPPORTED",
    re.I,
)
DEF_RE = re.compile(
    r"^\s*(?:struct|class|enum\s+class|enum)\s+(?:alignas\(\d+\)\s+)?([A-Z]\w+)\s*(?:final\s*)?(?::[^;{]*)?\{",
    re.M,
)


def list_repo_files():
    """Return tracked source paths using git when available, else os.walk."""
    if os.path.isdir(os.path.join(ROOT, ".git")):
        try:
            out = subprocess.run(
                ["git", "ls-files", "-z"],
                capture_output=True, text=True, check=True,
            ).stdout.split("\0")
            return [f for f in out if f and f.endswith(SRC_EXT) and not f.startswith(("third_party/", "archive/"))]
        except Exception:
            pass
    found = []
    for dirpath, dirnames, filenames in os.walk("."):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        rel_dir = os.path.relpath(dirpath, ".")
        for fn in sorted(filenames):
            if fn.endswith(SRC_EXT):
                rel = fn if rel_dir == "." else os.path.normpath(os.path.join(rel_dir, fn)).replace("\\", "/")
                if not rel.startswith(("third_party/", "archive/")):
                    found.append(rel)
    return sorted(found)


def module_of(p):
    parts = p.split("/")
    if parts[0] == "engine" and len(parts) > 2:
        return "engine/" + parts[1]
    if parts[0] in ("shared", "desktop", "tests", "web-preview", "tools"):
        return parts[0]
    return "root"


def responsibility(src):
    for line in src.splitlines()[:40]:
        s = line.strip().lstrip("/*! ").strip()
        if not s or set(s) <= set("=-─*#") or s.startswith(("#pragma", "#include", "#ifndef", "#define")):
            continue
        s = re.sub(r"^FM Engine\s*[—–-]+\s*", "", s)
        return s[:110]
    return ""


def provenance(src):
    head = src[:6000]
    found = [r for r in REFS if re.search(r"\b" + re.escape(r) + r"\b", head, re.I)]
    return ";".join(found)


def license_category(path, src):
    head = src[:6000]
    if PROP_RE.search(head):
        return "FLAGGED_PROPRIETARY_CLAIM"
    if "godot" in head.lower() and re.search(r"ported\s+from|derived\s+from|godot\s+engine", head, re.I):
        return "GODOT_MIT_DERIVED"
    if CRAFT_RE.search(head) or path.startswith("engine/material/") and ("Bridge" in path or "MaterialGraph" in path or "TexturePaint" in path):
        return "CRAFT_DUAL_MIT_APACHE"
    if OSS_PORT_RE.search(head) and re.search(r"port|adapt|inspired|derived", head, re.I):
        return "PERMISSIVE_OSS_PORT"
    if "godot" in head.lower():
        return "FM_ORIGINAL_WITH_GODOT_REF"
    return "FM_ORIGINAL_PROPRIETARY_CANDIDATE"


DOMAINS = [
    (r"engine/debug/|Profil|DebugConsole|DebugVisualizer|Logger|MemoryProfiler", "diagnostics",
     "Tracy v0.15.1; spdlog; Godot core/os + editor debugger"),
    (r"engine/rhi/|ShaderPipeline|Compute\.h|ComputeScheduler", "rhi",
     "Godot RenderingDevice + Vulkan; Dawn/wgpu-native (WebGPU); UE RHI/RDG docs"),
    (r"Text|SDF|Font", "text",
     "Godot text_server_adv (HarfBuzz+ICU+FreeType); msdfgen"),
    (r"Sprite|Tilemap|Camera2D|Light2D|OrthoCamera|Skeleton2D|Physics2D|Area2D|2D", "2d",
     "Godot scene/2d + renderer_canvas; Box2D v3"),
    (r"Particle|Fluid|Hair|Cloth", "vfx-sim",
     "Godot GPUParticles3D; O3DE OpenParticleSystem; Jolt soft bodies"),
    (r"Terrain|Water|Weather|ProceduralSky|Environment|Fog|Volumetric", "world-render",
     "O3DE Terrain/SkyAtmosphere; Godot Environment/Sky; Filament IBL"),
    (r"Upscal|TemporalAA", "upscaling",
     "AMD FidelityFX SDK (FSR, MIT); NVIDIA Streamline (optional plugin)"),
    (r"engine/navigation/", "navigation",
     "Recast/Detour v1.6.0; Godot navigation_3d"),
    (r"engine/world/|WorldPartition|Streaming", "world",
     "UE World Partition docs; O3DE Prefab/Streamer"),
    (r"engine/rendering/|engine/material/|MaterialGraph|MaterialInspector", "render-3d",
     "Godot renderer_rd; Filament; Bevy bevy_pbr; meshoptimizer"),
    (r"engine/physics/|SceneQuery|Vehicle|Ragdoll|Chaos", "physics",
     "Jolt Physics v5.7.0; Godot jolt_physics; Box2D v3"),
    (r"engine/audio/|engine/media/", "audio",
     "miniaudio 0.11.26; Godot servers/audio"),
    (r"engine/animation/|Animator", "animation",
     "Godot AnimationMixer/Tree; Bevy bevy_animation"),
    (r"engine/ecs/|Archetype", "ecs",
     "EnTT v4.0.0; flecs v4.2.0; Bevy bevy_ecs"),
    (r"Net|Replication|Server|HTTP|IP\.h|IPAddress|StreamPeer|Socket|WebSocket", "network",
     "Godot core/io + enet; GameNetworkingSockets"),
    (r"engine/asset/|shared/|Image|Resource|Loader|Bundle|GLTF|Mesh|Texture", "assets",
     "fastgltf/cgltf; stb_image; KTX-Software/basis_universal"),
    (r"engine/scripting/|Flow|Script", "scripting",
     "Luau; Godot GDScript + visual_shader; UE Blueprint docs"),
    (r"engine/editor/|Inspector|Gizmo|Studio|ImGui|Hierarchy|DocData|DocTool", "editor",
     "Godot editor/; Dear ImGui v1.93.1"),
    (r"engine/platform/|Input|Window|MIDI|OS\.h|FileAccess|DirAccess|Thread\.h|PlatformPath", "platform",
     "SDL3 3.4.22; Godot platform/ + drivers"),
    (r"engine/ui/|UI", "ui",
     "Godot scene/gui; Bevy bevy_ui"),
    (r"engine/gameplay/|engine/ai/", "gameplay",
     "UE Gameplay Framework docs; Godot scene tree"),
    (r"engine/core/|engine/math/", "core",
     "Godot core/; O3DE AzCore; Bevy bevy_math"),
]


def domain_of(p):
    for pat, dom, refs in DOMAINS:
        if re.search(pat, p):
            return dom, refs
    return "other", ""


def classify_evidence(path, tests_trans, included_by, reached_entry, stub_count, is_dup, src):
    """Classify each file into the 6 standard Phase 0 audit buckets."""
    if path in (
        "engine/ecs/ECS.h", "engine/ecs/Entity.h",
        "engine/core/ThreadPool.h", "engine/core/JobSystem.h",
        "engine/audio/Audio3D.h", "engine/audio/Audio3D.cpp",
        "engine/core/SaveSystem.h",
    ):
        return "Duplicate / obsolete", "S2", "Consolidate duplicate API/type definitions to eliminate ODR risk"
    if path == "engine/platform/Window.h":
        return "Stub / placeholder", "S1", "Abstract interface with no native OS window backend (adopt SDL3)"
    if path in ("engine/rhi/opengl/OpenGLBackend.cpp", "engine/rhi/opengl/OpenGLBackend.h",
                "engine/rhi/vulkan/VulkanBackend.cpp", "engine/rhi/vulkan/VulkanBackend.h"):
        return "Stub / placeholder", "S1", "Experimental GPU backend unbuilt in default CI"
    if path == "engine/rhi/webgpu/WebGPUBackend.cpp":
        return "Partially implemented", "S1", "Compute pipeline/bindings/dispatch TODOs and null-return stubs"
    if path == "engine/rhi/webgl2/WebGL2CommandStream.h":
        return "Partially implemented", "S1", "Scissor, non-default RT, texture, sampler, compute marked OP_UNSUPPORTED"
    if path == "engine/audio/AudioDecoder.h":
        return "Partially implemented", "S2", "WAV/AIFF implemented; MP3/OGG/FLAC safely return false until miniaudio"
    if path == "engine/core/WasmCompat.h":
        return "Partially implemented", "S2", "Single-threaded NoOpMutex shim; document thread/exception contract"
    if path == "engine/editor/WebEditor.h":
        return "Partially implemented", "S2", "4,019-line monolith; missing 8 JS animation/flow/grid commands"
    if is_dup and tests_trans == 0:
        return "Duplicate / obsolete", "S2", "Duplicate definition and zero transitive test coverage"
    if tests_trans == 0 and included_by == 0 and not reached_entry:
        return "Stub / placeholder", "S2", "Orphan file not included, tested, or reached by entry points"
    if tests_trans == 0:
        return "Implemented, not verified", "S2", "No test transitively exercises this module"
    if stub_count >= 4 or re.search(r"TODO\(18o\)|OP_UNSUPPORTED", src):
        return "Partially implemented", "S2", f"Contains {stub_count} stub/TODO/unsupported markers"
    return "Implemented & verified", "S3", "Exercised by test corpus; keep covered under CTest"


def run_audit(write_baseline=True, run_check=False):
    files = list_repo_files()
    fileset = set(files)
    text = {}
    for f in files:
        with open(f, encoding="utf-8", errors="replace") as fh:
            text[f] = fh.read()

    def resolve(src, inc):
        cands = [os.path.normpath(os.path.join(os.path.dirname(src), inc))]
        cands += [os.path.normpath(os.path.join(r, inc)) for r in INCLUDE_ROOTS]
        for c in cands:
            c_norm = c.replace("\\", "/")
            if c_norm in fileset:
                return c_norm
        return None

    edges = collections.defaultdict(set)
    unresolved = collections.Counter()
    for f in files:
        for inc in INC_RE.findall(text[f]):
            r = resolve(f, inc)
            if r:
                edges[f].add(r)
            elif "/" in inc and not inc.startswith((
                "webgpu", "vulkan", "GL/", "glad", "sys/", "netinet/", "arpa/", "net/",
                "linux/", "mach", "android/", "emscripten", "wasi/", "CoreFoundation",
                "AudioToolbox", "webview",
            )) and inc.split("/")[0] in (
                "engine", "shared", "core", "ecs", "rendering", "editor", "physics",
                "audio", "platform", "rhi", "scripting", "animation", "asset",
            ):
                unresolved[(f, inc)] += 1

    def closure(start):
        seen, stack = set(), [start]
        while stack:
            n = stack.pop()
            for m in edges.get(n, ()):
                if m not in seen:
                    seen.add(m)
                    stack.append(m)
        return seen

    src_files = [f for f in files if f.startswith(("engine/", "shared/"))]
    desktop_files = [f for f in files if f.startswith("desktop/")]
    test_files = [f for f in files if f.startswith("tests/") and f.endswith(".cpp")]
    entry_files = [f for f in files if f in ("main.cpp", "web_main.cpp") or f.startswith("desktop/fm_")]

    cmake = open("CMakeLists.txt", encoding="utf-8").read()
    cmake_exes = sorted(set(re.findall(r"add_executable\(\s*([A-Za-z0-9_]+)", cmake)))
    ctest_names = sorted(set(re.findall(r"add_test\(\s*NAME\s+([A-Za-z0-9_]+)", cmake)))
    dup_exes = sorted(k for k, v in collections.Counter(re.findall(r"add_executable\(\s*([A-Za-z0-9_]+)", cmake)).items() if v > 1)
    tests_not_in_cmake = sorted(t for t in test_files if t not in cmake)
    cxx_std_m = re.search(r"set\(CMAKE_CXX_STANDARD\s+(\d+)\)", cmake)
    cxx_std = cxx_std_m.group(1) if cxx_std_m else "unknown"
    fm_core_refs = cmake.count("fm_engine_core")
    sanitize_lines = sum(1 for ln in cmake.splitlines() if "-fsanitize" in ln)
    enable_testing = "enable_testing()" in cmake

    included_by = collections.Counter()
    for f in src_files:
        for m in edges.get(f, ()):
            included_by[m] += 1

    tests_direct = collections.Counter()
    tests_trans = collections.Counter()
    for t in test_files:
        for m in edges.get(t, ()):
            tests_direct[m] += 1
        for m in closure(t):
            tests_trans[m] += 1

    for f in src_files:
        if f.endswith(".cpp"):
            h = f[:-4] + ".h"
            if h in fileset:
                tests_direct[f] = max(tests_direct[f], tests_direct[h])
                tests_trans[f] = max(tests_trans[f], tests_trans[h])
            if tests_trans[f] == 0:
                n = sum(1 for blk in re.findall(r"add_executable\(\s*\w+([^)]*)\)", cmake)
                        if "tests/" in blk and f in blk)
                if n:
                    tests_trans[f] = n

    reach_entry = set()
    for e in entry_files:
        reach_entry |= closure(e)

    # Duplicate header basenames inside engine/ + shared/
    by_base = collections.defaultdict(list)
    for f in src_files:
        if f.endswith((".h", ".hpp")):
            by_base[os.path.basename(f)].append(f)
    dup_basenames = {k: sorted(v) for k, v in sorted(by_base.items()) if len(v) > 1}

    # Duplicate top-level types
    defs = collections.defaultdict(set)
    for f in src_files:
        if not f.endswith((".h", ".hpp")):
            continue
        src = text[f]
        for m in DEF_RE.finditer(src):
            line = src[src.rfind("\n", 0, m.start()) + 1:m.end()]
            if len(line) - len(line.lstrip(" ")) == 0:
                defs[m.group(1)].add(f)
    dups = {k: sorted(v) for k, v in defs.items() if len(v) > 1}
    dup_files = {fp for fps in dups.values() for fp in fps}

    # Module dependency matrix & Tarjan SCC cycle detection
    mdeps = collections.Counter()
    for f in src_files:
        for m in edges.get(f, ()):
            a, b = module_of(f), module_of(m)
            if a != b and b not in ("tests", "desktop", "root"):
                mdeps[(a, b)] += 1

    graph = collections.defaultdict(set)
    for (a, b) in mdeps:
        graph[a].add(b)
    index, low, on, stack, sccs, counter = {}, {}, set(), [], [], [0]

    def strong(v):
        index[v] = low[v] = counter[0]
        counter[0] += 1
        stack.append(v)
        on.add(v)
        for w2 in sorted(graph[v]):
            if w2 not in index:
                strong(w2)
                low[v] = min(low[v], low[w2])
            elif w2 in on:
                low[v] = min(low[v], index[w2])
        if low[v] == index[v]:
            comp = []
            while True:
                x = stack.pop()
                on.discard(x)
                comp.append(x)
                if x == v:
                    break
            if len(comp) > 1:
                sccs.append(sorted(comp))

    sys.setrecursionlimit(10000)
    for v in sorted(graph):
        if v not in index:
            strong(v)

    # Upward layer violations: core/math depending on higher modules, or shared on editor/rendering/scripting
    LOW = {"engine/core", "engine/math"}
    HIGH = {
        "engine/editor", "engine/rendering", "engine/gameplay", "engine/ui",
        "engine/scripting", "engine/animation", "engine/physics", "engine/audio",
        "engine/world", "engine/ai", "engine/ecs", "engine/platform", "shared",
    }
    violations = sorted((a, b, n) for (a, b), n in mdeps.items() if a in LOW and b in HIGH)
    viol_files = []
    for f in sorted(src_files):
        mf = module_of(f)
        for m in sorted(edges.get(f, ())):
            mm = module_of(m)
            if mf in LOW and mm in HIGH:
                viol_files.append([f, m])
            elif mf == "shared" and mm in {"engine/editor", "engine/rendering", "engine/scripting", "engine/ecs"}:
                viol_files.append([f, m])

    rows, ev_rows, lic_rows = [], [], []
    status_counts = collections.Counter()
    lic_counts = collections.Counter()
    prov = collections.Counter()

    for f in sorted(src_files):
        src = text[f]
        gp = GODOT_PATH.findall(src[:6000]) if "godot" in src[:6000].lower() else []
        stubs = len(STUB_RE.findall(src))
        pv = provenance(src)
        for p in pv.split(";"):
            if p:
                prov[p] += 1
        dom, brefs = domain_of(f)
        in_cm = "" if not f.endswith(".cpp") else int(f in cmake)
        rows.append({
            "path": f, "module": module_of(f), "lines": src.count("\n"),
            "kind": os.path.splitext(f)[1][1:], "responsibility": responsibility(src),
            "included_by": included_by[f], "tests_direct": tests_direct[f],
            "tests_transitive": tests_trans[f], "reached_by_entry": int(f in reach_entry),
            "provenance": pv, "in_cmake": in_cm,
            "godot_ref": ";".join(sorted(set(gp))[:3]),
            "domain": dom, "benchmark_refs": brefs, "stub_markers": stubs,
        })
        st, sev, note = classify_evidence(
            f, tests_trans[f], included_by[f], f in reach_entry, stubs, f in dup_files, src
        )
        status_counts[st] += 1
        accept = (
            f"CTest unit test + {dom} smoke check"
            if st != "Implemented & verified" else "Maintain in CTest matrix"
        )
        ev_rows.append({
            "path": f, "module": module_of(f), "lines": src.count("\n"),
            "status": st, "severity": sev, "stub_markers": stubs,
            "tests_transitive": tests_trans[f], "impact_note": note, "acceptance_gate": accept,
        })
        lc = license_category(f, src)
        lic_counts[lc] += 1
        lic_rows.append({
            "path": f, "module": module_of(f), "category": lc,
            "godot_ref": ";".join(sorted(set(gp))[:3]),
            "provenance": pv,
            "needs_legal_review": int(lc in ("FLAGGED_PROPRIETARY_CLAIM", "GODOT_MIT_DERIVED")),
        })

    untested = [r["path"] for r in rows if r["tests_transitive"] == 0]
    orphans = [r["path"] for r in rows if r["tests_transitive"] == 0 and r["included_by"] == 0 and not r["reached_by_entry"]]
    cpp_not_in_cmake = [r["path"] for r in rows if r["in_cmake"] == 0]
    prop_flagged = [r["path"] for r in lic_rows if r["category"] == "FLAGGED_PROPRIETARY_CLAIM"]

    ctest_gap = {
        "cxx_standard": cxx_std,
        "enable_testing": enable_testing,
        "cmake_executable_targets": len(cmake_exes),
        "duplicate_executable_targets": dup_exes,
        "fm_engine_core_refs": fm_core_refs,
        "sanitize_flag_lines": sanitize_lines,
        "tests_cpp_total": len(test_files),
        "tests_not_in_cmake_count": len(tests_not_in_cmake),
        "tests_not_in_cmake": tests_not_in_cmake,
        "ctest_registered_count": len(ctest_names),
        "ctest_registered": ctest_names,
    }

    summary = {
        "engine_shared_files": len(src_files),
        "engine_shared_lines": sum(r["lines"] for r in rows),
        "desktop_files": len(desktop_files),
        "test_files": len(test_files),
        "headers": sum(1 for r in rows if r["kind"] in ("h", "hpp")),
        "cpp": sum(1 for r in rows if r["kind"] == "cpp"),
        "cpp_not_in_cmake": cpp_not_in_cmake,
        "untested_files": untested,
        "orphan_files": orphans,
        "module_cycles": sccs,
        "layer_violations": violations,
        "layer_violation_files": viol_files,
        "duplicate_type_count": len(dups),
        "duplicate_header_basenames": dup_basenames,
        "unresolved_includes": [f"{a}: {b}" for (a, b) in sorted(unresolved)][:200],
        "evidence_status_counts": dict(status_counts.most_common()),
        "licensing_category_counts": dict(lic_counts.most_common()),
        "proprietary_ported_flagged_count": len(prop_flagged),
        "provenance_mentions": dict(prov.most_common()),
        "reached_by_entry_points": len(reach_entry & set(src_files)),
        "ctest_registered_count": len(ctest_names),
        "tests_not_in_cmake_count": len(tests_not_in_cmake),
        "cmake_executable_targets": len(cmake_exes),
        "cxx_standard": cxx_std,
    }

    if write_baseline:
        os.makedirs("docs/audit/data", exist_ok=True)
        for out_path, data in [
            ("docs/audit/data/files.csv", rows),
            ("docs/audit/data/evidence_matrix.csv", ev_rows),
            ("docs/audit/data/licensing_inventory.csv", lic_rows),
        ]:
            with open(out_path, "w", newline="", encoding="utf-8") as fh:
                w = csv.DictWriter(fh, fieldnames=list(data[0].keys()))
                w.writeheader()
                w.writerows(data)
        with open("docs/audit/data/module_deps.csv", "w", newline="", encoding="utf-8") as fh:
            w = csv.writer(fh)
            w.writerow(["from", "to", "include_edges"])
            for (a, b), n in sorted(mdeps.items()):
                w.writerow([a, b, n])
        with open("docs/audit/data/duplicates.csv", "w", newline="", encoding="utf-8") as fh:
            w = csv.writer(fh)
            w.writerow(["type", "count", "files"])
            for k, v in sorted(dups.items(), key=lambda kv: (-len(kv[1]), kv[0])):
                w.writerow([k, len(v), " ".join(v)])
        with open("docs/audit/data/ctest_gap.json", "w", encoding="utf-8") as fh:
            json.dump(ctest_gap, fh, indent=2)
        with open("docs/audit/data/summary.json", "w", encoding="utf-8") as fh:
            json.dump(summary, fh, indent=2)

    print(json.dumps({
        "engine_shared_files": summary["engine_shared_files"],
        "engine_shared_lines": summary["engine_shared_lines"],
        "headers": summary["headers"],
        "cpp": summary["cpp"],
        "cxx_standard": cxx_std,
        "test_files": len(test_files),
        "cmake_executable_targets": len(cmake_exes),
        "ctest_registered_count": len(ctest_names),
        "tests_not_in_cmake_count": len(tests_not_in_cmake),
        "sanitize_flag_lines": sanitize_lines,
        "module_cycle_count": len(sccs),
        "layer_violation_edges": len(viol_files),
        "duplicate_type_count": len(dups),
        "duplicate_header_basenames": dup_basenames,
        "proprietary_ported_flagged_count": len(prop_flagged),
        "cpp_not_in_cmake": cpp_not_in_cmake,
        "evidence_status_counts": summary["evidence_status_counts"],
        "licensing_category_counts": summary["licensing_category_counts"],
    }, indent=2))

    if run_check:
        failures = []
        if sccs:
            failures.append(f"MODULE_CYCLES: {len(sccs)} strongly connected component(s): {sccs}")
        if viol_files:
            failures.append(f"UPWARD_INCLUDES: {len(viol_files)} core/math/shared upward include edge(s)")
        if dups:
            failures.append(f"DUPLICATE_TYPES: {len(dups)} top-level type name(s) defined in multiple headers")
        if dup_basenames:
            failures.append(f"DUPLICATE_HEADER_BASENAMES: {list(dup_basenames.keys())}")
        if cpp_not_in_cmake:
            failures.append(f"CPP_NOT_IN_CMAKE: {cpp_not_in_cmake}")
        if tests_not_in_cmake:
            failures.append(f"TESTS_NOT_IN_CMAKE: {len(tests_not_in_cmake)} test file(s)")
        if len(ctest_names) < len(test_files):
            failures.append(f"CTEST_UNREGISTERED: {len(ctest_names)}/{len(test_files)} C++ tests registered via add_test()")
        if prop_flagged:
            failures.append(f"PROPRIETARY_PORTED_CLAIMS: {len(prop_flagged)} file(s) claim 'ported from' proprietary engines")
        if dup_exes:
            failures.append(f"DUPLICATE_CMAKE_TARGETS: {dup_exes}")
        if fm_core_refs:
            failures.append(f"INVALID_FM_ENGINE_CORE_REFS: {fm_core_refs}")
        if failures:
            print("\n=== AUDIT CHECK FAILED ===")
            for f in failures:
                print("  [FAIL]", f)
            return 1
        print("\n=== AUDIT CHECK PASSED ===")
    return 0


def main():
    p = argparse.ArgumentParser(description="FM Engine Phase 0 repository inventory and architectural CI gate.")
    p.add_argument("--check", action="store_true", help="Fail with exit code 1 if architectural/compliance gates fail.")
    p.add_argument("--write-baseline", action="store_true", help="Write refreshed CSV/JSON baselines under docs/audit/data/.")
    args = p.parse_args()
    write = args.write_baseline or (not args.check)
    sys.exit(run_audit(write_baseline=write, run_check=args.check))


if __name__ == "__main__":
    main()
