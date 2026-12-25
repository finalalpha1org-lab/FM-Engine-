# FM Engine: proposed target structure and staged roadmap

**Status: proposal.** Nothing here has been applied. Each phase starts only after
explicit approval, and every move or change has to pass the gates listed for it.

The evidence for every problem this proposal addresses is in [AUDIT.md](AUDIT.md),
and the reference versions and licences are in [REFERENCES.md](REFERENCES.md).

## 1. Design principles (and where each comes from)

1. **Layers with enforced, acyclic dependencies.** Sources:
   - Godot separates `core/` from `servers/`, then `scene/`, then `editor/`. `core` never includes a server.
   - UE modules declare their public and private dependencies, and the build compiles only what is in the dependency chain ([UE Modules](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-modules)).
   - FM's own `Rule 1.md` already demands this.
   - The rule is enforced by the build and by CI, not by convention (fixes F-20).
2. **Every module has a public API and a private implementation.** Headers go in
   `include/fm/<module>/` and implementation in `src/`. This follows UE's Public/Private
   folders and O3DE's `Code/Framework/*`.
   - One include style: `#include <fm/<module>/X.h>`. This removes the 15 include roots
     and the duplicate-basename ambiguity (F-22, F-23).
3. **Features are optional modules.** Gameplay systems, AI, weather, dialogue and similar
   become opt-in feature modules, like O3DE **Gems** or Bevy plugins.
   - The core runtime stays small and testable.
4. **Use mature open-source projects for commodity layers.** This follows your standing
   instruction. Godot 4.8 itself ships `modules/jolt_physics`, `meshoptimizer`,
   `basis_universal`, `msdfgen`, `freetype`, `text_server_adv`, `enet`, `glslang` and others.
   - FM writes its own code where it adds value: the API, editor UX, FM Script/Flow,
     scene model and tooling.
   - FM wraps libraries for windowing, GPU access, physics solvers, codecs, font shaping
     and navmesh building.
5. **Claims are only made against gates.** A roadmap item becomes "Complete" only when
   its acceptance test runs in CI, and on a GPU or audio device when the feature needs one.
   - Performance claims need a published, reproducible benchmark (§5).

## 2. Target directory structure

```text
FM-Engine/
├── CMakeLists.txt                 thin: project, options, add_subdirectory(...)
├── CMakePresets.json              dev / asan / tsan / release / wasm / mingw presets
├── cmake/
│   ├── FMModule.cmake             fm_add_module(NAME LAYER DEPENDS ...) + layer check
│   ├── FMDependencies.cmake       FetchContent pinned by commit SHA, FM_WITH_<LIB> options
│   ├── FMSanitizers.cmake         one place for ASan/UBSan/TSan (replaces 92 per-target flags)
│   └── toolchains/                zig-mingw, zig-wasi, emscripten
├── engine/
│   ├── foundation/   L0  containers, strings, math, memory, hashing, errors, logging,
│   │                     reflection (ClassDB/Variant/PropertyInfo), serialization (JSON/XML),
│   │                     os/ fs/ thread/ time/ (Godot drivers/unix+windows ports), io/ (sockets, IP)
│   ├── jobs/         L0  one job system (replaces JobSystem.h + ThreadPool.h + WorkerThreadPool.h)
│   ├── platform/     L1  Window, Input, Gamepad, Clipboard API
│   │   └── backends/ sdl3/  web/  headless/
│   ├── rhi/          L1  device/queue/buffer/texture/pipeline API
│   │   └── backends/ null/  webgpu/ (Dawn | wgpu-native)  [vulkan/ later, only with CI]
│   ├── assets/       L2  formats (absorbs shared/), import pipeline, GUID + artifact cache
│   │   └── importers/ gltf/ (fastgltf) image/ (stb, PNG port) ktx/ fbx/ (ufbx) audio/
│   ├── servers/      L2  low-level runtime services (Godot "servers")
│   │   ├── render/       frame graph, materials, passes, culling, LOD (uses rhi)
│   │   ├── physics/      FM physics API; backends/ jolt/ box2d/ reference/ (current FM solver)
│   │   ├── audio/        FM mixer/bus/DSP API; backends/ miniaudio/
│   │   ├── navigation/   FM nav API; backends/ recast/
│   │   ├── text/         FreeType + HarfBuzz + msdfgen
│   │   └── net/          transport (GameNetworkingSockets | ENet) + FM replication/RPC
│   ├── scene/        L3  the single ECS, scene graph, transforms, prefabs, 2D/3D nodes,
│   │                     animation, UI widgets, camera
│   ├── scripting/    L3  FM Script (compiler/VM), FM Flow, ClassDB bindings; optional luau/
│   ├── features/     L4  opt-in modules ("gems"): ai/ gameplay/ dialogue/ inventory/ quests/
│   │                     combat/ weather/ world_partition/ vfx/ terrain/ cloth/ ...
│   └── editor/       L5  editor core (undo, selection, inspectors, gizmos, docs)
│       └── hosts/    web/ (WebEditorHost)  native/ (Dear ImGui on SDL3 + WebGPU)
├── apps/
│   ├── fm_player/                 native runtime (replaces main.cpp)
│   ├── fm_editor_web/             web_main.cpp + Wasm build
│   └── fm_doctool/                tools/fm_doctool.cpp
├── web/                           was web-preview/ (loader, WebGL2/WebGPU canvas, UI)
├── third_party/                   only what cannot be fetched; each folder has LICENSE + VERSION
├── tests/
│   ├── unit/<module>/             doctest, registered with CTest, labelled by module
│   ├── integration/               cross-module and end-to-end scenarios
│   ├── fuzz/                      parsers: JSON, PNG/JPEG, glTF, IPAddress, scene files
│   ├── bench/                     reproducible benchmarks (§5)
│   └── web/                       Node e2e + UI smoke (unchanged)
├── docs/
│   ├── architecture/  adr/        layer rules, ADRs for each dependency choice
│   ├── audit/                     this audit (regenerated by tools/audit/inventory.py)
│   ├── ports/                     GODOT_DRIVERS_PORT.md and other port matrices
│   └── api/                       generated class reference
├── tools/audit/                   inventory.py (+ --check mode used by CI)
├── LICENSE                        one clear licence (after legal review, F-30)
├── THIRD_PARTY_NOTICES.md         generated from third_party/*/LICENSE + port list
├── CODEOWNERS                     owners per engine/<module>
└── ROADMAP.md                     renamed without the U+2060 character
```

### Layer rule

A module in layer *n* may depend only on modules in layers *0…n−1*. The only exception
is that `features/*` modules may depend on other features when the dependency is
declared. Cycles fail the build.

`fm_add_module()` records `LAYER` and `DEPENDS`. A configure-time check, plus
`inventory.py --check` in CI, rejects:
- upward or undeclared includes;
- any strongly connected component of more than one module;
- duplicate top-level type names inside `namespace fm`.

## 3. Mapping from the current tree (summary)

The [per-file mapping](data/files.csv) (`domain` column) is the detailed input. Each move
uses `git mv` so history is kept. During the move, the old path keeps a one-line
forwarding header until all callers have migrated.

| Current | Target | Notes |
|---|---|---|
| `engine/core/{Array,Dictionary,Callable,StringName,StringBuilder,StringBuffer,NodePath,PackedArrays,RefCounted,MagicEnum,Math,Memory,ObjectPool,Hashing,ErrorList,Assert,Curve,Regex,XMLParser,JSON,Marshalls,Reflection,PropertyInfo,MethodInfo,MessageQueue,SignalSystem,Logger,LoggerSinks,SyslogLogger,Profiling,Time,Timer,version,authors,license}` | `foundation/` | Godot `core/` equivalents |
| `engine/core/{OS,FileAccess*,DirAccess,PlatformPath,Thread,WasmCompat}` | `foundation/os`, `foundation/fs`, `foundation/thread` | Godot `drivers/unix` + `drivers/windows` ports |
| `engine/core/{NetSocket,IP,IPAddress,StreamPeer,HTTPClient}` | `foundation/io` | Plain I/O, no engine dependencies |
| `engine/core/{JobSystem,ThreadPool,WorkerThreadPool}` + `engine/ecs/ParallelScheduler.h` | `jobs/` | Merge into one implementation (F-21) |
| `engine/core/{Networking,NetworkingRPC*,Netcode,NetworkTransports,NetworkReplication,ReplicationGraph,DedicatedServer}` | `servers/net/` | Moving them out of core removes the core-to-ecs/rendering edges (F-20, F-24) |
| `engine/core/{Image,Resource,PackedScene,TypedSerializer,ConfigFile,Config}` + `shared/*` + `engine/asset/*` | `assets/` | `shared/AssetManager.h` loses its includes of editor, rendering and scripting |
| `engine/core/{EventSystem,SceneManagerSystem,SaveSystem,UndoRedo,UndoRedoSystem,Localization,HotReload,DebugConsole,MemoryProfiler,ScriptBacktrace,DocData,Engine,EngineLoop,FMEngine,TestIsolation}` | split between `scene/`, `editor/`, `features/`, `apps/` | Merge the two save systems and the two undo/redo systems |
| `engine/math/*` | `foundation/math` | |
| `engine/platform/*` | `platform/` (+ `backends/sdl3` new) | `Window.h` gets real backends |
| `engine/rhi/*` | `rhi/` | Vulkan and OpenGL move to `rhi/backends/experimental/` and are excluded from the default build until they compile in CI |
| `engine/rendering/*`, `engine/material/*`, `engine/debug/RenderDoc.h` | `servers/render/` (pipeline, passes, materials); post-effects become passes in the frame graph; 2D drawing goes to `servers/render/canvas` | The roughly 25 one-effect headers (Sepia, Invert, Scanlines…) collapse into a post-process pass library |
| `engine/rendering/{Terrain*,Water,Weather*,GPUFluid*,Hair,*Particle*}` | `features/{terrain,water,weather,vfx}` | Optional modules |
| `engine/rendering/{Text*,SDF*}` | `servers/text/` | |
| `engine/physics/*` | `servers/physics/` (API, `backends/reference` = current solver); `ChaosPhysics`, `RagdollDestruction`, `Cloth*`, `SoftBody`, `Vehicle*` → `features/` | `BulletBackend.h` is removed or replaced by a `jolt/` backend |
| `engine/audio/*`, `engine/media/*` | `servers/audio/` (+ `backends/miniaudio`); `MusicSystem`, `AudioOcclusionSystem` → `features/` | `Audio.h` and `Audio3D.h` duplicates merged |
| `engine/ecs/*` | `scene/ecs` | Keep **one** ECS (decision D-3) |
| `engine/animation/*` | `scene/animation` | |
| `engine/navigation/*` | `servers/navigation/` | |
| `engine/ui/*` | `scene/ui` | |
| `engine/scripting/*` | `scripting/` | `LuaBridge.h` is removed or replaced by `luau/` |
| `engine/ai/*`, `engine/gameplay/*`, `engine/world/*` | `features/*` | |
| `engine/editor/*` | `editor/` (`WebEditor.h` → `editor/hosts/web`) | `ImGui.h` is replaced by Dear ImGui in `hosts/native` |
| `main.cpp`, `web_main.cpp`, `tools/fm_doctool.cpp` | `apps/*` | |
| `web-preview/` | `web/` | |
| `archive/step-*.md`, `docs/classes`, `docs/api` | `docs/archive`, `docs/api` | |

## 4. Phased roadmap with measurable gates

Every phase ends with a tagged release candidate. A gate is a command that CI runs. A
gate is never a statement in a document.

### Phase 0: honest baseline (about 1–2 weeks)

Work:
- Fix F-01 and F-02: duplicate targets, misplaced options, `fm_engine_core`.
- Add `enable_testing()` and register **all** 261 tests with CTest, including the 38 that are missing (F-04).
- Centralise the sanitizer flags (F-05).
- Fix the 4 build failures and the 2 physics failures, or mark them as known failures with an issue each (F-06).
- `AudioDecoder` returns `ERR_UNAVAILABLE` for codecs it cannot decode (F-13).
- Rename `ROADMAP.md⁠` and fix the README build instructions (F-35).
- Relabel roadmap items to the "Model / CPU reference / GPU / Shipped" scale (F-12, F-25).
- Provenance:
  - Write `THIRD_PARTY_NOTICES.md`.
  - Give every ported file a header stating the source, commit and licence.
  - Replace "ported from Unreal/Unity" with an accurate statement after the author confirms it (F-31 to F-33).
  - Pin `webgpu-headers` (F-34).
  - Legal review of the LICENSE wording (F-30).
- Add a native CI workflow: Linux GCC and Clang with ASan+UBSan, a TSan job, a Windows MinGW compile, and macOS.

Gates:
- `cmake --preset asan && cmake --build --preset asan && ctest --preset asan` passes on Linux in CI, with **every** test registered. Known failures may not exceed the agreed list.
- The Windows and macOS compile jobs are green.
- `tools/audit/inventory.py --check` runs in CI, initially reporting only.
- No file claims a proprietary engine as its source; a notices file exists for every ported component.

### Phase 1: module boundaries without behaviour change (about 3–4 weeks)

Work:
- Add `fm_add_module()`. Turn each target directory from §2 into a real static library (header-only modules stay INTERFACE) with PUBLIC include directories.
- Move files as in §3, one module per PR, with forwarding headers.
- Break the cycle edges listed in AUDIT §3.1.
- Remove the duplicate types: one ECS, one job system, one `AABB`, one `Error`, one save system, one undo system (F-21).
- Port tests to doctest gradually. Old binaries keep running until they are ported.
- Add `CODEOWNERS`.

Gates:
- `inventory.py --check` **fails CI** on any module cycle, upward include or duplicate top-level `fm::` type name.
- The test pass count is greater than or equal to the phase 0 baseline, with assertion counts per suite unchanged or higher.
- The public headers of each module compile standalone (a `-fsyntax-only` loop in CI).
- Clean and incremental build times are recorded, and later phases may not regress them by more than 10%.

### Phase 2: a real native runtime on open-source foundations (about 4–6 weeks)

Work:
- `platform/backends/sdl3`: window, events, gamepad. Import GameControllerDB with zlib attribution and treat the file as untrusted input.
- `rhi/backends/webgpu` linked against Dawn or wgpu-native (decision D-1).
- Shaders written in WGSL or Slang.
- `servers/audio/backends/miniaudio` for device output and decoding.
- `apps/fm_player` opens a window, clears the screen, draws a glTF mesh and plays a sound.
- Add Tracy behind `FM_WITH_TRACY`.
- Start the benchmark harness (§5).

Gates:
- In CI on Linux, `fm_player --headless-frames 120` runs in a virtual display with Mesa/lavapipe or SwiftShader and produces a frame. That frame matches a golden image within PSNR ≥ 40 dB.
- Audio: an offline render of a test scene matches golden PCM within −60 dBFS RMS error, using miniaudio's null backend.
- The Wasm editor still passes e2e and UI smoke.

### Phase 3: rendering parity, step by step (about 8–12 weeks)

Work:
- Build the frame graph on the RHI, modelled on UE RDG's setup and execute timelines, transient aliasing and pass culling.
- Build the Forward+ PBR path, porting shading models from Filament or Godot `renderer_rd` (both permissive).
- Add cascaded shadows, IBL, tonemapping, TAA and FSR (FidelityFX SDK MIT components).
- Add meshoptimizer for LODs and meshlets, and KTX2/basis textures.
- Every existing CPU-model feature (SSAO, SSR, VSM, GI, …) becomes either a GPU pass with a golden-image test, or stays labelled "model".

Gates:
- glTF-Sample-Assets scenes render with golden images in CI.
- Frame-time budgets on a reference GPU are published (§5).
- No "Complete" label without a GPU test.

### Phase 4: simulation and content (about 6–8 weeks)

Work:
- Add the `servers/physics/backends/jolt` and `box2d` backends behind FM's API. The current FM solver becomes the reference oracle in tests.
- Add Recast/Detour.
- Add FreeType, HarfBuzz and msdfgen.
- Build the import pipeline: GUID sidecar files, an artifact cache and dependency-tracked reimport, following the Unity Asset Database concept.
- Add the fastgltf and ufbx importers.

Gates:
- Physics conformance suite: the same scenes on the reference and Jolt backends stay within tolerance, and determinism is checked by hashing states across 2 runs and 2 thread counts.
- Importers are fuzzed for 10 minutes each in CI with no crashes.
- Reimporting after a source change touches only dependent artifacts.

### Phase 5: editor and scripting maturity (about 6–8 weeks)

Work:
- Build a native editor host with Dear ImGui on SDL3 and WebGPU, sharing editor core with the web host.
- Add an FM Script debugger protocol, hot reload and sandbox limits.
- Optionally add Luau (decision D-4).

Gates:
- The editor workflow e2e suite runs against both hosts.
- Script fuzzing (compiler and VM) for 10 minutes in CI with no crashes or sanitizer reports.

### Phase 6: networking, platforms, scale (ongoing)

Work:
- Add the GameNetworkingSockets or ENet transport. FM replication moves onto it, with soak tests.
- Add Android, iOS and console feasibility studies.
- Wire world partition to real asset streaming.

Gates:
- Netcode soak test: 1 hour, 64 simulated clients, with packet loss and latency injection. No desync, and bandwidth is reported.

## 5. Benchmarks and acceptance criteria for "best" claims

"World's best" stays an aspiration until it is measured. Proposed suite (`tests/bench/`),
run nightly on fixed hardware with results committed as CSV:

| Area | Benchmark | Compared against |
|---|---|---|
| Physics | 1k, 10k and 50k mixed bodies; step time p50/p99; stack stability | Jolt PerformanceTest scenes, Godot Jolt module |
| Rendering | Sponza and Bistro frame time at 1080p and 4K; draw-call and triangle throughput | Godot 4.8 Forward+, Filament samples |
| ECS | Create, iterate and destroy 1M entities; query throughput | EnTT and flecs benchmarks |
| Assets | Import and load time for glTF sample models; memory use | fastgltf and cgltf benchmarks |
| Editor | Command latency p95; save/load of a 10k-node scene | Godot editor equivalent operations |
| Startup | Cold start to first frame | Godot export template |

A claim like "faster than X" requires the same hardware, a published configuration,
3 or more runs, and the script checked into `tests/bench/`.

## 6. Migration safety rules

1. **Behaviour preservation:**
   - Move files before refactoring them, never both in one PR.
   - The test count and assertion count must not drop.
   - Golden outputs (images, PCM, scene JSON) must not change unless the change is intentional and reviewed.
2. **Every PR:**
   - CI is green on Linux ASan+UBSan, TSan (where relevant), Windows compile, macOS compile and the Wasm e2e.
   - `inventory.py --check` passes.
   - The licence header and notices are updated for any new or ported code.
3. **Dependencies:**
   - Fetched with a pinned commit SHA.
   - Optional through `FM_WITH_<LIB>`.
   - One ADR in `docs/adr/` per dependency, covering why, the licence and how to remove it.
   - Proprietary SDKs (Streamline/DLSS, Wwise, FMOD) are only ever optional plugins outside the default build.
4. **Forwarding headers** live for at most one phase, and are then deleted in a dedicated PR.

## 7. Decisions needed from you

| ID | Decision | Options (recommendation first) |
|---|---|---|
| D-1 | Native GPU API | WebGPU via **Dawn** (Chrome's implementation, BSD-3) / wgpu-native (Rust toolchain needed) / continue hand-written Vulkan |
| D-2 | Platform layer | **SDL3** / GLFW plus separate input and audio / hand-written per OS |
| D-3 | ECS | Keep and harden **`ArchetypeStore`** and delete the other two / adopt EnTT / adopt flecs |
| D-4 | General scripting | **FM Script + FM Flow only** for now / add Luau |
| D-5 | Licence | Get legal advice on the dual-licence wording before the first public release (required) |
| D-6 | Test framework | **doctest** (header-only, fast) / Catch2 / GoogleTest |
| D-7 | Start phase 0 now? | Phase 0 changes the build and the docs only; engine behaviour is unchanged |
