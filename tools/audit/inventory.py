#!/usr/bin/env python3
"""FM Engine repository inventory (audit tooling, read-only).

Walks every tracked source file under engine/, shared/, tests/ and the root
entry points, resolves #include "..." edges the way the build does (file dir,
then the include roots used by CMakeLists.txt / the test sweep), and writes:

  docs/audit/data/files.csv          one row per engine/shared file
  docs/audit/data/module_deps.csv    module -> module include counts
  docs/audit/data/duplicates.csv     same fm:: type defined in several files
  docs/audit/data/summary.json       totals used by the audit report

Columns in files.csv:
  path, module, lines, kind (h/cpp), responsibility (first comment line),
  included_by (direct, engine+shared), tests_direct, tests_transitive,
  provenance (references named in comments), in_cmake (.cpp listed in a
  library target), godot_ref (Godot path named in the header, if any)

Usage: python3 tools/audit/inventory.py   (run from the repository root)
No network, no build; standard library only.
"""
import collections
import csv
import json
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
os.chdir(ROOT)

INCLUDE_ROOTS = [".", "engine", "engine/core", "engine/ecs", "engine/physics", "engine/audio",
                 "engine/platform", "engine/rendering", "engine/animation", "engine/editor",
                 "engine/debug", "engine/media", "engine/asset", "engine/scripting", "engine/rhi",
                 "shared", "third_party", "engine/ui", "engine/ai", "engine/math",
                 "engine/navigation", "engine/gameplay", "engine/world", "engine/material"]
SRC_EXT = (".h", ".hpp", ".cpp", ".c", ".inc")
REFS = ["Godot", "Unreal", "Unity", "Bevy", "O3DE", "Ogre", "Stride", "Bullet", "Jolt", "Box2D",
        "Chipmunk", "PhysX", "Havok", "Chaos", "miniaudio", "stb_image", "tinygltf", "cgltf", "EnTT",
        "flecs", "Recast", "Detour", "Lua", "imgui", "FMOD", "Wwise", "Filament", "bgfx", "Dawn", "wgpu",
        "FidelityFX", "DLSS", "Source engine", "Mirror"]

files = subprocess.run(["git", "ls-files", "-z"], capture_output=True, text=True, check=True).stdout.split("\0")
files = [f for f in files if f and f.endswith(SRC_EXT) and not f.startswith(("third_party/", "archive/"))]
fileset = set(files)
# Quoted and angle-bracket includes; angle includes count only when they
# resolve to a repository file (e.g. <core/OS.h>), never for system headers.
INC_RE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.M)


def module_of(p):
    parts = p.split("/")
    if parts[0] == "engine" and len(parts) > 2:
        return "engine/" + parts[1]
    if parts[0] in ("shared", "tests", "web-preview", "tools"):
        return parts[0]
    return "root"


text = {}
for f in files:
    with open(f, encoding="utf-8", errors="replace") as fh:
        text[f] = fh.read()


def resolve(src, inc):
    cands = [os.path.normpath(os.path.join(os.path.dirname(src), inc))]
    cands += [os.path.normpath(os.path.join(r, inc)) for r in INCLUDE_ROOTS]
    for c in cands:
        if c in fileset:
            return c
    return None


edges = collections.defaultdict(set)
unresolved = collections.Counter()
for f in files:
    for inc in INC_RE.findall(text[f]):
        r = resolve(f, inc)
        if r:
            edges[f].add(r)
        elif "/" in inc and not inc.startswith(("webgpu", "vulkan", "GL/", "glad", "sys/", "netinet/",
                                                 "arpa/", "net/", "linux/", "mach", "android/",
                                                 "emscripten", "wasi/", "CoreFoundation", "AudioToolbox")) \
                and inc.split("/")[0] in ("engine", "shared", "core", "ecs", "rendering", "editor", "physics",
                                          "audio", "platform", "rhi", "scripting", "animation", "asset"):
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
test_files = [f for f in files if f.startswith("tests/") and f.endswith(".cpp")]
entry_files = [f for f in files if f in ("main.cpp", "web_main.cpp")] + \
    [f for f in files if f.startswith("web-preview/") and f.endswith(".cpp")]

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
# A .cpp is exercised when a test reaches its same-stem header (the test then
# links the implementation): credit it with that header's counts.
for f in files:
    if f.endswith(".cpp") and f.startswith(("engine/", "shared/")):
        h = f[:-4] + ".h"
        if h in fileset:
            tests_direct[f] = max(tests_direct[f], tests_direct[h])
            tests_trans[f] = max(tests_trans[f], tests_trans[h])
# .cpp files listed in test targets of CMakeLists.txt are linked by those tests.
_cm = open("CMakeLists.txt", encoding="utf-8").read()
for f in files:
    if f.endswith(".cpp") and f.startswith(("engine/", "shared/")) and tests_trans[f] == 0:
        n = sum(1 for blk in re.findall(r"add_executable\(\s*\w+([^)]*)\)", _cm)
                if "tests/" in blk and f in blk)
        if n:
            tests_trans[f] = n
reach_entry = set()
for e in entry_files:
    reach_entry |= closure(e)

cmake = open("CMakeLists.txt", encoding="utf-8").read()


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


# Domain -> benchmark references (see docs/audit/REFERENCES.md for versions,
# commits and licences). First matching rule wins; patterns match the path.
DOMAINS = [
    (r"engine/debug/|Profil|DebugConsole|DebugVisualizer|Logger|MemoryProfiler", "diagnostics",
     "Tracy v0.15.1; spdlog; Godot core/os + editor debugger"),
    (r"engine/rhi/|ShaderPipeline|Compute\.h|ComputeScheduler", "rhi",
     "Godot servers/rendering/rendering_device + drivers/vulkan; Dawn/wgpu-native (WebGPU); VMA; UE RHI/RDG docs"),
    (r"Text|SDF|Font", "text",
     "Godot modules/text_server_adv (HarfBuzz+ICU+FreeType); msdfgen; HarfBuzz"),
    (r"Sprite|Tilemap|Camera2D|Light2D|OrthoCamera|Skeleton2D|Physics2D|Area2D|2D", "2d",
     "Godot scene/2d + servers/rendering/renderer_canvas; Box2D v3 (2D physics); Bevy bevy_sprite"),
    (r"Particle|Fluid|Hair|Cloth", "vfx-sim",
     "Godot GPUParticles3D; O3DE OpenParticleSystem/NvCloth gems; Jolt soft bodies"),
    (r"Terrain|Water|Weather|ProceduralSky|Environment|Fog|Volumetric", "world-render",
     "O3DE Terrain/SkyAtmosphere gems; Godot Environment/Sky; Filament IBL"),
    (r"Upscal|TemporalAA", "upscaling",
     "AMD FidelityFX SDK (FSR, MIT); NVIDIA Streamline (DLSS, proprietary SDK); Godot FSR2 port"),
    (r"engine/navigation/", "navigation",
     "Recast/Detour v1.6.0; Godot modules/navigation_3d"),
    (r"engine/world/|WorldPartition|Streaming", "world",
     "UE World Partition docs; O3DE Prefab/Streamer gems"),
    (r"engine/rendering/|engine/material/|MaterialGraph|MaterialInspector", "render-3d",
     "Godot servers/rendering/renderer_rd; Filament; Bevy bevy_pbr/bevy_core_pipeline; meshoptimizer (LOD); UE RDG + Unity SRP docs"),
    (r"engine/physics/|SceneQuery|Vehicle|Ragdoll|Chaos", "physics",
     "Jolt Physics v5.7.0; Godot modules/jolt_physics + godot_physics_3d; Bullet3 (legacy)"),
    (r"engine/audio/|engine/media/", "audio",
     "miniaudio 0.11.26; Godot servers/audio; O3DE MiniAudio gem"),
    (r"engine/animation/|Animator", "animation",
     "Godot scene/animation (AnimationMixer/Tree); Bevy bevy_animation; O3DE EMotionFX"),
    (r"engine/ecs/|Archetype", "ecs",
     "EnTT v4.0.0; flecs v4.2.0; Bevy bevy_ecs; Unity Entities archetype/chunk docs"),
    (r"Net|Replication|Server|HTTP|IP\.h|IPAddress|StreamPeer|Socket|WebSocket", "network",
     "Godot core/io + modules/multiplayer + enet; GameNetworkingSockets; O3DE AzNetworking"),
    (r"engine/asset/|shared/|Image|Resource|Loader|Bundle|GLTF|Mesh|Texture", "assets",
     "cgltf/fastgltf; stb_image; KTX-Software/basis_universal; Godot modules/gltf; Unity Asset Database docs"),
    (r"engine/scripting/|Flow|Script", "scripting",
     "Luau; Godot modules/gdscript + visual_shader; O3DE ScriptCanvas; UE Blueprint docs"),
    (r"engine/editor/|Inspector|Gizmo|Studio|ImGui|Hierarchy|DocData|DocTool", "editor",
     "Godot editor/; Dear ImGui v1.93.1 (tools UI); O3DE AzToolsFramework"),
    (r"engine/platform/|Input|Window|MIDI|OS\.h|FileAccess|DirAccess|Thread\.h|PlatformPath", "platform",
     "SDL3 3.4.22; Godot platform/ + drivers/unix|windows + core/input; Bevy bevy_winit/bevy_input"),
    (r"engine/ui/|UI", "ui",
     "Godot scene/gui; Bevy bevy_ui; Dear ImGui (tools only)"),
    (r"engine/gameplay/|engine/ai/", "gameplay",
     "UE Gameplay Framework docs; Godot scene tree; O3DE GameState/LmbrCentral"),
    (r"engine/core/|engine/math/", "core",
     "Godot core/ (variant, object, templates, math); O3DE AzCore; Bevy bevy_math/bevy_reflect"),
]


def domain_of(p):
    for pat, dom, refs in DOMAINS:
        if re.search(pat, p):
            return dom, refs
    return "other", ""


GODOT_PATH = re.compile(r"\b((?:core|scene|servers|modules|drivers|editor|main|platform)/[\w/]+\.(?:h|cpp))")

STUB_RE = re.compile(r"in a (?:full|real) implementation|placeholder|simplif|\bstub|TODO|FIXME|not implemented|not supported|for now", re.I)
os.makedirs("docs/audit/data", exist_ok=True)
rows = []
for f in sorted(src_files):
    src = text[f]
    gp = GODOT_PATH.findall(src[:6000]) if "godot" in src[:6000].lower() else []
    rows.append({
        "path": f, "module": module_of(f), "lines": src.count("\n"),
        "kind": os.path.splitext(f)[1][1:], "responsibility": responsibility(src),
        "included_by": included_by[f], "tests_direct": tests_direct[f],
        "tests_transitive": tests_trans[f], "reached_by_entry": int(f in reach_entry),
        "provenance": provenance(src),
        "in_cmake": ("" if not f.endswith(".cpp") else int(f in cmake)),
        "godot_ref": ";".join(sorted(set(gp))[:3]),
        "domain": domain_of(f)[0],
        "benchmark_refs": domain_of(f)[1],
        "stub_markers": len(STUB_RE.findall(src)),
    })
with open("docs/audit/data/files.csv", "w", newline="", encoding="utf-8") as fh:
    w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
    w.writeheader()
    w.writerows(rows)

# Module dependency matrix
mdeps = collections.Counter()
for f in src_files:
    for m in edges.get(f, ()):
        a, b = module_of(f), module_of(m)
        if a != b and b != "tests":
            mdeps[(a, b)] += 1
with open("docs/audit/data/module_deps.csv", "w", newline="", encoding="utf-8") as fh:
    w = csv.writer(fh)
    w.writerow(["from", "to", "include_edges"])
    for (a, b), n in sorted(mdeps.items()):
        w.writerow([a, b, n])

# Module-level cycles (strongly connected components, Tarjan)
graph = collections.defaultdict(set)
for (a, b) in mdeps:
    graph[a].add(b)
index, low, on, stack, sccs, counter = {}, {}, set(), [], [], [0]


def strong(v):
    index[v] = low[v] = counter[0]
    counter[0] += 1
    stack.append(v)
    on.add(v)
    for w2 in graph[v]:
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
for v in list(graph):
    if v not in index:
        strong(v)

# Duplicate fm:: type definitions (struct/class/enum with a body)
DEF_RE = re.compile(r"^\s*(?:struct|class|enum\s+class|enum)\s+(?:alignas\(\d+\)\s+)?([A-Z]\w+)\s*(?:final\s*)?(?::[^;{]*)?\{", re.M)
defs = collections.defaultdict(set)
for f in src_files:
    if not f.endswith((".h", ".hpp")):
        continue
    src = text[f]
    # Top-level definitions only, approximated by zero indentation.
    for m in DEF_RE.finditer(src):
        # skip nested definitions: indentation > 4 spaces is treated as nested
        line = src[src.rfind("\n", 0, m.start()) + 1:m.end()]
        indent = len(line) - len(line.lstrip(" "))
        if indent == 0:
            defs[m.group(1)].add(f)
dups = {k: sorted(v) for k, v in defs.items() if len(v) > 1}
with open("docs/audit/data/duplicates.csv", "w", newline="", encoding="utf-8") as fh:
    w = csv.writer(fh)
    w.writerow(["type", "count", "files"])
    for k, v in sorted(dups.items(), key=lambda kv: (-len(kv[1]), kv[0])):
        w.writerow([k, len(v), " ".join(v)])

# Upward-layer violations: core/math depending on higher layers
LOW = {"engine/core", "engine/math"}
HIGH = {"engine/editor", "engine/rendering", "engine/gameplay", "engine/ui", "engine/scripting",
        "engine/animation", "engine/physics", "engine/audio", "engine/world", "engine/ai"}
violations = sorted([(a, b, n) for (a, b), n in mdeps.items() if a in LOW and b in HIGH])
viol_files = []
for f in src_files:
    if module_of(f) in LOW:
        for m in sorted(edges.get(f, ())):
            if module_of(m) in HIGH:
                viol_files.append([f, m])

untested = [r["path"] for r in rows if r["tests_transitive"] == 0]
orphans = [r["path"] for r in rows if r["tests_transitive"] == 0 and r["included_by"] == 0 and not r["reached_by_entry"]]
prov = collections.Counter()
for r in rows:
    for p in r["provenance"].split(";"):
        if p:
            prov[p] += 1
summary = {
    "engine_shared_files": len(src_files),
    "engine_shared_lines": sum(r["lines"] for r in rows),
    "test_files": len(test_files),
    "headers": sum(1 for r in rows if r["kind"] in ("h", "hpp")),
    "cpp": sum(1 for r in rows if r["kind"] == "cpp"),
    "cpp_not_in_cmake": [r["path"] for r in rows if r["in_cmake"] == 0],
    "untested_files": untested,
    "orphan_files": orphans,
    "module_cycles": sccs,
    "layer_violations": violations,
    "layer_violation_files": viol_files,
    "duplicate_type_count": len(dups),
    "unresolved_includes": [f"{a}: {b}" for (a, b) in sorted(unresolved)][:200],
    "provenance_mentions": dict(prov.most_common()),
    "reached_by_entry_points": len(reach_entry & set(src_files)),
}
with open("docs/audit/data/summary.json", "w", encoding="utf-8") as fh:
    json.dump(summary, fh, indent=1)
print(json.dumps({k: (v if not isinstance(v, list) else len(v)) for k, v in summary.items()
                  if k != "provenance_mentions"}, indent=1))
print("cycles:", sccs)
print("layer violations:", violations)
