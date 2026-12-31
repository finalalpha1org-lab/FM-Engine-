# FM Engine audit

> **Current baseline: [PHASE0_AUDIT.md](PHASE0_AUDIT.md)** (revision `f609990` = `main` `c332864` + PR #60).
> It re-checks every finding of the earlier audit below. `data/` has been regenerated for that revision.


This folder holds an evidence-backed audit of the repository and a proposed target
structure and roadmap. Nothing in `engine/`, `shared/` or the build was moved or
rewritten as part of the audit. The roadmap waits for approval.

| Document | Contents |
|---|---|
| [PHASE0_AUDIT.md](PHASE0_AUDIT.md) | **Current.** What actually ships (PC = webview + Wasm), module evidence matrix, full build + test run, UI-wiring probe, licensing, dead-code candidates, findings A-01…A-16, Phase 1 proposal |
| [AUDIT.md](AUDIT.md) | *(superseded, `c4a998f`)* Inventory, build and test status, dependencies and provenance, domain benchmark matrix, findings F-01…F-36 |
| [TARGET_STRUCTURE_AND_ROADMAP.md](TARGET_STRUCTURE_AND_ROADMAP.md) | Target layout, layer rules, current-to-target mapping, phases 0–6 with gates, benchmarks, decisions D-1…D-7 |
| [REFERENCES.md](REFERENCES.md) | Every external reference with release, commit, licence and URL |
| [data/files.csv](data/files.csv) | One row per engine/shared file (363): responsibility, tests, provenance, domain, benchmark references, stub markers |
| [data/module_deps.csv](data/module_deps.csv) | Module-to-module include edges |
| [data/duplicates.csv](data/duplicates.csv) | Top-level type names defined in more than one header |
| [data/summary.json](data/summary.json) | Totals, cycles, layer violations, orphan and untested files |
| [data/cmake_build.txt](data/cmake_build.txt) | Result of building every CMake target and running every test program (Phase 0) |

## Headline numbers (earlier audit, `c4a998f` — see PHASE0_AUDIT.md for current values)

| Measure | Value |
|---|---|
| Engine + shared | 351 files, 159,918 lines (324 headers, 27 `.cpp`) |
| Tests | 261 programs, about 126,800 lines |
| Single-command ASan+UBSan sweep | 253 / 261 exit 0 (about 33,300 passing assertions) |
| CMake | configure fails on `main`; once patched, 116 / 226 executables link and all 116 pass |
| Module include cycle | 12 modules + `shared/` in one strongly connected component |
| Duplicate top-level type names | 40 |
| GPU backends that compile and link against a real API | 0 of 3 |
| OS window implementations | 0 |
| Files claiming to be "ported from" proprietary engines | 22 |

## Reproduce

```bash
# 1. Per-file inventory, dependency graph, duplicates (standard library only)
python3 tools/audit/inventory.py

# 2. CMake configure (shows F-01); CMake + Ninja are available from PyPI
python3 -m venv /tmp/cmv && /tmp/cmv/bin/pip install cmake ninja
/tmp/cmv/bin/cmake -S . -B /tmp/b -G Ninja

# 3. Single-command sanitizer sweep, the method behind the 253/261 figure.
#    Build every non-GPU engine .cpp into libfm.a with every include root,
#    then build and run each tests/*.cpp against it:
INCS="-I . -I engine -I engine/core -I engine/ecs -I engine/physics -I engine/audio \
 -I engine/platform -I engine/rendering -I engine/animation -I engine/editor -I engine/debug \
 -I engine/media -I engine/asset -I engine/scripting -I engine/rhi -I shared -I third_party"
FLAGS="-std=c++20 -O0 -fsanitize=address,undefined -fno-omit-frame-pointer -pthread -w"
#    (for f in engine/**/*.cpp minus rhi/{vulkan,opengl,webgpu}: g++ $FLAGS $INCS -c ...; ar rcs libfm.a *.o)
#    for t in tests/*.cpp: g++ $FLAGS $INCS $t libfm.a -o t && ASAN_OPTIONS=detect_leaks=0 ./t

# 4. GPU backend compile checks
git clone --depth 1 https://github.com/KhronosGroup/Vulkan-Headers /tmp/Vulkan-Headers
g++ -std=c++20 -fsyntax-only $INCS -I/tmp/Vulkan-Headers/include engine/rhi/vulkan/VulkanBackend.cpp
```

The environment was Debian 12, GCC 12.2, 2 cores and 4 GB of RAM, with no GPU or audio device.
