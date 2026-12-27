# FM Engine repository audit

- **Audited revision:** `c4a998f` on branch `arena/6d94accc-fm-engine`. That is `main` (`5035cfd`) plus PR #53.
- **Date:** 2026-12-25.
- **Scope:** every tracked file under `engine/`, `shared/`, `tests/` and `third_party/`, plus the root entry points, build files, CI and the top-level docs.
- **Changes made:** none to engine sources or build files. This is an audit only; the restructuring in [TARGET_STRUCTURE_AND_ROADMAP.md](TARGET_STRUCTURE_AND_ROADMAP.md) waits for approval.

**How to read this report.** Every finding has an ID (`F-xx`), the evidence behind it, and the command or file that reproduces it.

**Per-file trace.** [`data/files.csv`](data/files.csv) has one row for each of the 351 engine/shared files. Each row lists:
- responsibility (the first comment line of the file);
- direct and transitive test coverage;
- whether an entry point reaches it;
- provenance claims and the Godot path it names;
- domain and benchmark references;
- the stub-marker count.

It is produced by [`tools/audit/inventory.py`](../../tools/audit/inventory.py), which uses only the standard library and makes no network calls.

**Reference versions, commits and licences** are listed in [REFERENCES.md](REFERENCES.md).

---

## 1. Executive summary

FM Engine is a large, fast-growing C++17 codebase:

- **Size:** 351 engine/shared files with 159,918 lines, and 261 test programs with about 126,800 lines.
- **History:** 366 commits between 2026-12-05 and 2026-12-25 from one GitHub account.
- **Test results:** in a single-command ASan+UBSan build, most test programs pass (253 of 261 exit 0, about 33,000 passing assertions).
- **CPU-side algorithms:** much of this code is real and tested, for example:
  - core containers, file/OS/thread drivers and sockets;
  - PNG and baseline JPEG decoding, glTF parsing;
  - GJK/EPA physics, animation sampling;
  - the FM Script compiler/VM and FM Flow graphs;
  - the web editor.

The repository's claims run well ahead of what is shipped:

1. **The documented build does not work.** `cmake -B build` fails at configure time on `main` (F-01). With those errors patched, many targets still fail to compile or link (F-02, F-03). `ctest` would run 2 tests (F-04). CI builds only the web preview (F-05).
2. **There is no native runtime that draws or plays sound.**
   - No OS window code exists (F-10).
   - The Vulkan backend does not compile (85 errors), the OpenGL backend does not compile, and the WebGPU backend is never linked to an implementation (F-11).
   - MP3, OGG and FLAC "decoders" return success without producing samples (F-13).
   - The only pixels on screen come from a 271-line WebGL2 renderer in JavaScript, fed by the C++ engine compiled to Wasm.
3. **Many headline features are data models, not working renderers.** Examples are "DLSS/FSR (Complete)", "Virtual Shadow Maps (Complete)" and "Global Illumination". They are CPU planning structures with no GPU execution path (F-12).
4. **The architecture is one big cycle.**
   - 12 of the 20 engine modules plus `shared/` form a single include cycle (F-20).
   - 40 type names have more than one top-level definition, including two ECS implementations and two `fm::AABB` (F-21).
   - The code is 92% header-only, with no public/private API boundary (F-22).
5. **Provenance needs attention before any release.** The issues are not proof of infringement, but they must be resolved (F-30 to F-34):
   - The licence text is internally inconsistent.
   - 22 files say they are "ported from" Unreal or Unity, which are proprietary, and label the result MIT.
   - Godot attribution lists 7 files, while 133 files reference Godot.

**Recommendation.** Stop adding features. Run [phases 0–2 of the roadmap](TARGET_STRUCTURE_AND_ROADMAP.md#4-phased-roadmap-with-measurable-gates) first, in this order:
1. A green, honest build and CI.
2. Licence and provenance clean-up.
3. A real native window, input, GPU and audio path built on mature open-source libraries: SDL3, WebGPU via Dawn or wgpu-native, Jolt, miniaudio and others.

After that, restructure into layered modules with enforced dependencies.

---

## 2. Inventory

### 2.1 Layout

| Area | Files | Lines | Notes |
|---|---:|---:|---|
| `engine/` | 345 (324 `.h`, 27 `.cpp`, 1 `.md`, …) | 158,133 | 20 module folders (table below) |
| `shared/` | 7 | 1,904 | Json, SceneFormat, Mesh/Texture formats, AssetManager |
| `tests/` | 264 (261 `.cpp`) | 126,754 | One executable per file; plus `tests/web/` (Node e2e) |
| `third_party/` | 43 | 24,152 | Only `webgpu-headers` (BSD-3), vendored without a pinned upstream commit |
| `docs/` | 154 | 5,554 | 149 generated class/API pages + 4 hand-written docs |
| `web-preview/` | 7 | 2,347 | Wasm loader, WebGL2 renderer, editor UI, build script |
| root | `main.cpp` (62-line console demo), `web_main.cpp` (Wasm C ABI), README, ARCHITECTURE, GOAL, `ROADMAP.md⁠`, `Rule 1.md`, LICENSE, CMakeLists.txt (1,644 lines) | | See F-35 for the file names |

Size of each engine module, as classified by [`data/files.csv`](data/files.csv):

| Module | Files | Lines | Module | Files | Lines |
|---|---:|---:|---|---:|---:|
| rendering | 99 | 41,053 | editor | 19 | 12,739 |
| core | 80 | 29,276 | ecs | 10 | 3,780 |
| scripting | 14 | 12,371 | physics | 18 | 9,150 |
| animation | 25 | 10,246 | audio | 14 | 7,507 |
| gameplay | 11 | 6,871 | rhi | 16 | 6,324 |
| asset | 8 | 4,460 | platform | 10 | 2,730 |
| ai | 4 | 2,325 | ui | 5 | 2,372 |
| navigation | 3 | 1,908 | math | 3 | 1,862 |
| material | 2 | 1,179 | world | 1 | 993 |
| debug | 2 | 709 | media | 1 | 159 |

### 2.2 Build configuration

- `CMakeLists.txt` set C++17 at audit time (C++20 since 2026-12-27). `FMEngineCore` is an **INTERFACE** library: no sources, and include directories for only 9 of the 20 modules.
- The optional OpenGL and Vulkan libraries are OFF by default. `FMEngineWebGPU` is built unconditionally.
- There are 227 `add_executable` targets: 225 tests, `fm_engine_demo` and `fm_doctool`.
- There is no `enable_testing()`. Only 2 `add_test` calls exist.
- 38 test sources are not listed in CMake at all. Examples are `web_editor_test`, `json_test`, `physics_correctness_test` and `hierarchy_editor_test`.

### 2.3 Validation status (reproduced in this audit)

| Check | Result | Reproduce |
|---|---|---|
| CMake configure on `main` (`5035cfd`) | **Fails**, 3 errors | `cmake -S . -B build` (CMake 4.5.1 from PyPI) |
| CMake build of all targets, with the 3 configure errors patched in a scratch copy | **116 / 226 executables link, and all 116 pass. 111 targets fail** (§2.4) | `ninja -k 0` |
| Single-command ASan+UBSan sweep (all 261 tests, every include root, `libfm.a` from every non-GPU `.cpp`) | **253 / 261 exit 0**, about 33,300 passing assertions | `/tmp/sweep.sh`; method in [README](README.md#reproduce) |
| Sweep: build failures | `audio_3d_engine_test` (`Audio3DSpatializer` missing; `engine/audio/Audio3D.cpp` does not compile); `prefab_roundtrip_test` and `scene_inspector_test` (`Scene::Prefab::components` removed); `webgpu_backend_test` (include path) | logs `log/<test>.build` |
| Sweep: assertion failures | `physics_correctness_test` 30/2 and `physics_stability_test` 23/1, all "force cleared on wake" | `log/<test>.out` |
| Sweep: skipped as known | `api_polish_test`, `cross_asset_workflow_test` | — |
| Vulkan backend against real Vulkan-Headers (`b32b336`) | **85 compile errors**: `vkDestroyPhysicalDevice` and `VkRenderPipeline` do not exist; out-of-namespace definitions | `g++ -fsyntax-only -I Vulkan-Headers/include engine/rhi/vulkan/VulkanBackend.cpp` |
| OpenGL backend | No `GL/gl.h` on Linux. Against mingw GL headers: **20 errors**, namespace mismatch plus GL > 1.1 calls with no loader | `zig c++ -target x86_64-windows-gnu -fsyntax-only …` |
| WebGPU backend | Compiles syntax-only against the vendored headers. **Never linked** to Dawn or wgpu-native; no test runs it | — |
| Network/IP/syslog port (this branch) | 325/0 under ASan+UBSan and TSan. Windows, macOS and wasm32-wasi cross-builds pass | `tests/net_socket_test.cpp` |
| Web editor (Wasm) | CI green (run 51819351965): e2e 27/0, UI smoke 33/0 | `.github/workflows/web-preview.yml` |

### 2.4 CMake build results (patched copy)

- **Setup:** the 3 configure errors (F-01) were patched in a scratch copy, then `ninja -k 0` built every target. Details and per-category target lists are in [`data/cmake_build.txt`](data/cmake_build.txt).
- **Linked:** 116 of 226 executables linked, and all 116 ran with exit code 0.
- **Failed:** 111 targets, for these causes:

| Failure cause | Targets | Example |
|---|---:|---|
| Header not found: `FMEngineCore` exposes 9 of the 20 module roots and not the repo root | 89 | `shared/Json.h` (24 targets), `shared/MeshUpload.h`, `rendering/SubViewport.h` |
| Undefined reference: the implementation `.cpp` is not listed in the target | 15 | `fm::sampleClip(...)` in `anim_layers_test` |
| `-lfm_engine_core`: the target is never defined (F-02) | 6 | `ray_tracing_test`, `save_system_test` |
| Real C++ error | 1 | `audio_3d_engine_test`: `Audio3DSpatializer` |

The FMEngineWebGPU library is among the failures, so everything that links it fails too.

**Conclusion.** The CMake build and the sweep disagree on 110 targets, and the cause is build configuration, not engine code. Real per-module static libraries with PUBLIC include directories (roadmap phase 1) fix the first three causes structurally.

---

## 3. Dependencies, ownership, public API, provenance

### 3.1 Module dependency graph

The data is in [`data/module_deps.csv`](data/module_deps.csv); strongly connected components are computed by `inventory.py`.

- **One strongly connected component holds 12 modules:** `animation, asset, audio, core, ecs, editor, physics, platform, rendering, rhi, scripting, shared`. Any one of them can reach any other through includes.
- **The edges that close the cycle (F-20):**
  - `shared/AssetManager.h` includes `editor/AssetInspector.h`, `rendering/MaterialNodes.h` and `scripting/Flow.h`. Data formats depend on the editor.
  - `engine/core/EventSystem.h` includes `ecs/Entity.h` and `platform/Input.h`.
  - `engine/core/NetworkReplication.h` includes `ecs/ECS.h`.
  - `engine/core/FMEngine.h` includes `audio/Audio.h`.
  - `engine/core/ReplicationGraph.h` includes `rendering/Frustum.h`.
  - `engine/core/Config.h` and `SaveSystem.h` include `shared/Json.h`.
  - `engine/ecs/Animator.h` includes `animation/AnimationClip.h` and `Skeleton.h`.
- This contradicts the project's own `Rule 1.md` ("engine/core must remain independent") and the layered plan in `ARCHITECTURE.md`.

### 3.2 Ownership and public API

- **Ownership:** one GitHub account wrote all 52 merged PRs. There is no CODEOWNERS file and no per-module owner.
- **Public API:**
  - There are no export or visibility macros. In 92% of files implementation and interface share one header, and `detail` namespaces are the only "private" marker.
  - `engine/core/version.h` exists, but there is no API or ABI versioning policy.
- **Include roots:** 15 or more include roots are in use, in three styles: `../x.h` (162), `dir/x.h` (139) and bare `x.h` (88). Duplicate basenames make bare includes ambiguous: `SaveSystem.h` exists in both `core/` and `gameplay/`, and `Texture.h` in both `rendering/` and `shared/` (F-23).

### 3.3 Third-party code and licence provenance

| Item | Evidence | Assessment |
|---|---|---|
| `third_party/webgpu-headers` | BSD-3 LICENSE present; no upstream commit or version recorded | Pin it, and record it in a notices file (F-34) |
| Godot-derived code | 133 files mention Godot; 151 say "Ported from…"; only 4 cite a commit. LICENSE/README list 7 files | MIT requires the notice to travel with substantial portions. An attribution list per file, with the Godot commit, is needed (F-31) |
| "Ported from" Unreal / Unity / FMOD / Wwise / Chaos | 22 files, e.g. `core/DedicatedServer.h:28`, `core/ReplicationGraph.h:20`, `physics/ChaosPhysics.h:20`, `scripting/ScriptVM.h:21`, `world/WorldPartition.h:23`; several say "License: MIT (ported from Unreal / Unity …)" | These engines' sources are proprietary. If only concepts were used, the wording is wrong and must change to "design informed by public documentation of …". If code was derived, it cannot be MIT-licensed. An authorship statement for each file is required (F-32) |
| "Ported from" tinygltf / miniaudio / stb_image | `asset/GLTFLoader.h:4`, `audio/AudioDecoder.h:5`, `asset/ImageLoader.h` | Permissive licences (MIT; MIT-0/PD; PD/MIT), but notices should still be recorded (F-33) |
| Root LICENSE | MIT text plus: original code is "FM Engine Commercial License for commercial use, or MIT for non-commercial use" | MIT has no non-commercial restriction, so the dual-licence statement contradicts the licence it cites. This needs legal review; it is not legal advice (F-30) |

---

## 4. Domain benchmark matrix

**How the references were chosen.** For each domain, one or more open-source implementations that are mature and permissively licensed, plus the official Unity/Unreal documentation for the matching concept. Versions and commits are in [REFERENCES.md](REFERENCES.md).

**What FM ships** is judged from code reading, the stub-marker scan in `files.csv`, the tests, and the compile checks in §2.3.

**Key to the Recommendation column:**
- **Adopt:** depend on the library.
- **Wrap:** keep FM's API on top of the library.
- **Keep:** FM's code is adequate; harden it.
- **Port:** translate the algorithm under its licence.

| Domain (FM files / lines) | What FM ships (evidence) | Reference behaviour | Gap | Recommendation |
|---|---|---|---|---|
| **Platform: window, input, gamepad** (18 / 8.6k) | `platform/Window.h` is an abstract interface only; no OS backend exists anywhere (no X11/Wayland/Win32/Cocoa/SDL/GLFW call). InputMap, rebinder, recorder and MIDI parser are tested on the CPU. OS, File, Dir and Thread drivers are ported from Godot and tested on POSIX, with Win32 compile checks | SDL3 3.4.22 covers windows, events, gamepads (GameControllerDB) and audio devices on all desktop, mobile and web platforms. Godot `platform/*`; Bevy `bevy_winit`/`bevy_gilrs` | No way to open a window or read a real device | **Adopt SDL3** as the native platform layer behind `Window`/`Input`. Keep the Godot-ported OS/File/Thread code |
| **RHI** (16 / 6.5k) | Null backend works. Vulkan: 85 compile errors. OpenGL: does not compile, no loader. WebGPU: syntax-clean but never linked. ShaderPipeline holds GLSL/WGSL strings and has no compiler | Dawn and wgpu-native implement WebGPU over D3D12, Vulkan and Metal. Godot `RenderingDevice` plus `drivers/vulkan` (with VMA). UE RHI/RDG docs | No working GPU path on any native platform | **Adopt WebGPU via Dawn or wgpu-native** as the single native backend. Generate shaders with Slang or Tint/Naga. Retire the hand-written GL and VK backends until they have owners and CI |
| **3D rendering** (65 / 27.9k) | Deferred G-buffer, PBR, IBL, shadows, SSAO, TAA, SSR, GI, VSM, path tracing, GPU-driven culling and LOD are mostly CPU data structures with CPU tests. Upscaling.h names DLSS/FSR, but the only filter implemented is bilinear | Godot `renderer_rd` (Forward+/Mobile), Filament (PBR), Bevy `bevy_pbr`/`bevy_solari`. UE RDG (setup/execute, transient aliasing, pass culling). Unity SRP (deferred submission) | No shader runs on a GPU, so the "Complete" status is unsupported (F-12) | **Wrap** a real frame graph on the WebGPU RHI. Port Filament or Godot shading models (both permissive). Use meshoptimizer for LOD and meshlets. Use the FidelityFX SDK (MIT parts) for FSR; DLSS only as an optional Streamline plugin |
| **2D** (15 / 4.6k) | Sprites, tilemap, Camera2D, Light2D, Skeleton2D and the Physics2D port from Godot are tested on the CPU; drawing exists only in the web preview | Godot `scene/2d` + `renderer_canvas`; Box2D v3.2 | No GPU batching on native | **Keep** the scene logic. **Adopt Box2D v3** for 2D physics and keep the Godot-API facade |
| **Physics** (15 / 6.7k) | SAT, GJK/EPA, sequential impulses, joints and character controller. Broadphase, sleeping and CCD exist. 2 sweep failures (wake/force). "Chaos" destruction and cloth are simplified CPU models | Jolt 5.7 (multithreaded, deterministic, used by Godot's `modules/jolt_physics`); Box2D v3 | Scale, stability and determinism are unproven; no benchmarks | **Adopt Jolt** behind FM's `PhysicsServer`-style API. Keep FM's solver as a reference and test oracle |
| **Audio** (15 / 7.7k) | Mixer, DSP, 3D attenuation, voice manager, music system, WAV decode. MP3/OGG/FLAC only parse headers and return `true` with no samples (F-13). There is no device output | miniaudio 0.11.26 (devices on every platform, MP3/FLAC/WAV decoding, node graph); Godot `servers/audio`; O3DE MiniAudio gem | No sound on native; decoders report false success | **Adopt miniaudio** for devices and decoding, plus stb_vorbis or libopus for OGG. Keep FM's mixer/bus API on top |
| **Assets & formats** (15 / 6.5k) | PNG (full, cross-checked against pypng/Pillow), baseline JPEG (progressive rejected), glTF/GLB parser, `.fm` scene JSON. No importer cache, GUIDs or dependency tracking | cgltf/fastgltf, stb_image, KTX/basis_universal, ufbx. Unity Asset Database (source asset to artifact, GUID in sidecar metadata, dependency-tracked reimport) | No import pipeline, compressed textures or FBX | **Adopt** fastgltf (or cgltf), stb_image and KTX/basis. **Build** an import pipeline with GUID sidecars and an artifact cache |
| **ECS** (9 / 3.7k) | Two parallel ECS implementations, `ecs/ECS.h` and `ecs/Entity.h`, both define `Entity`, `ComponentStorage` and `EntityHash`. There is also `ArchetypeStore.h` | EnTT 4.0 / flecs 4.2 (archetype or sparse-set storage, queries, observers); Bevy `bevy_ecs` scheduling; Unity Entities (16 KiB chunks per archetype) | Duplication and ODR risk; no scheduling model | **Pick one.** Either adopt EnTT or flecs, or keep `ArchetypeStore` and delete the others after migrating callers |
| **Animation** (25 / 9.7k) | Clips, the AnimationPlayer port from Godot, blend trees, state machines, IK, retargeting, motion matching and compression, tested on the CPU | Godot `AnimationMixer`/`AnimationTree`; Bevy `bevy_animation`; O3DE EMotionFX/MotionMatching | GPU skinning exists only on the data side | **Keep and harden.** Add golden-pose tests against glTF sample models |
| **Scripting** (16 / 13.9k) | FM Script compiler/VM and FM Flow visual graphs (functions, macros, structs) are extensively tested. A Lua "bridge" is a stub | Luau 0.751 (sandboxed, typed, fast); Godot GDScript and visual scripting history; UE Blueprints docs; O3DE ScriptCanvas | No debugger protocol, hot reload or sandbox limits on native | **Keep** FM Script and FM Flow. **Adopt Luau** if a general-purpose language is needed, instead of maintaining a third VM |
| **Editor** (16 / 11.4k) | Web editor (C++ to Wasm) works end to end: Project Manager, Editor, Run, undo, save/load. Native inspectors are models only, and `ImGui.h` is an FM-written immediate-mode layer | Godot `editor/`; Dear ImGui 1.93; O3DE AzToolsFramework | No native editor window | **Adopt Dear ImGui** for native tools once SDL3 and WebGPU exist. Keep the web editor as the primary UX |
| **Networking** (15 / 6.7k) | NetSocket, IP and IPAddress are Godot ports, fuzzed and TSan-clean. UDP/TCP transports, RPC, replication graph and dedicated server are data and logic models | GameNetworkingSockets 1.6.1 and ENet (reliability, encryption, NAT); Godot `modules/multiplayer`; O3DE AzNetworking/Multiplayer | No encryption or congestion control; replication is unproven at scale | **Adopt** GameNetworkingSockets or ENet for transport. Keep FM replication on top |
| **Text & UI** (13 / 6.3k) | A TextServer facade, SDF text and UI canvas/widgets. No TrueType parsing, shaping or bidi | Godot `text_server_adv` (HarfBuzz + ICU + FreeType); msdfgen; Bevy `bevy_ui` | Cannot render real fonts | **Adopt** FreeType, HarfBuzz and msdfgen |
| **Navigation** (3 / 1.9k) | Grid/graph A*, a navmesh agent and steering | Recast/Detour 1.6 (voxelised navmesh build, crowds); Godot `navigation_3d` | No navmesh generation from geometry | **Adopt** Recast/Detour |
| **Diagnostics** (8 / 3.1k) | Logger sinks, memory profiler, debug console, RenderDoc hooks (models only) | Tracy 0.15 (frame/zone/GPU profiler); spdlog | No real profiler integration | **Adopt** Tracy (optional build flag) |
| **World streaming** (1 / 1.0k) | A WorldPartition grid model with tests | UE World Partition (single persistent level, grid cells streamed by distance from sources); O3DE prefabs and streamer | No asset I/O behind it | **Keep** the model and connect it to the asset pipeline after phase 4 |
| **Testing & CI** | 252/261 tests define their own `CHECK` macro. No framework, registration, timeouts or tags. CI runs only the web jobs. No benchmarks (F-07) | doctest/Catch2/GoogleTest; UE Automation tiers (unit/feature/smoke, smoke under 1 s) | No regression gate for native code | **Adopt doctest** (header-only, MIT) gradually and register everything with CTest. Add a native CI matrix and a benchmark suite |

---

## 5. Findings: gaps, duplication, unsupported claims, risks

Severity: **S1** blocks a credible release, **S2** major, **S3** moderate.

| ID | Sev | Finding | Evidence | Fix (phase) |
|---|---|---|---|---|
| F-01 | S1 | CMake configure fails on `main` | `CMakeLists.txt:447` duplicate `noise_math_test`; `:1069` duplicate `save_system_test`; `:1438` `target_compile_options` before `add_executable(fluid_simulation_test)` | Phase 0 |
| F-02 | S1 | 61 `target_link_libraries(... fm_engine_core)` reference a target that does not exist, so CMake treats it as `-lfm_engine_core` | `grep -c fm_engine_core CMakeLists.txt` | Phase 0 |
| F-03 | S1 | Two different "builds": the ad-hoc sweep (all include roots, all `.cpp` files) passes 253/261, while CMake's INTERFACE target exposes 9 roots and per-test `.cpp` lists, so 111 targets fail (89 headers, 15 missing `.cpp`, 6 `fm_engine_core`, 1 real error) | §2.3, §2.4 | Phase 0–1 (real static libraries per module) |
| F-04 | S1 | `ctest` runs nothing useful: no `enable_testing()`, 2 `add_test`, 38 tests not in CMake | §2.2 | Phase 0 |
| F-05 | S1 | Native code has no CI. Sanitizer flags are hard-coded in 92 targets; 14 compile with `-fsanitize` but do not link with it; `FM_ASAN` is used inconsistently | `.github/workflows/web-preview.yml`; CMakeLists | Phase 0 |
| F-06 | S2 | 4 tests do not build and 2 fail (§2.3). `engine/audio/Audio3D.cpp` does not compile | sweep logs | Phase 0 |
| F-07 | S2 | No performance benchmarks exist, so any "high-performance" or "best" claim is unmeasured | `git grep -li benchmark tests` finds 0 | Phase 2 |
| F-08 | S3 | 252 hand-rolled test macros, no shared harness, no per-test timeouts | §4 Testing row | Phase 1 |
| F-10 | S1 | No native window or presentation; `Window.h` has no implementation; `main.cpp` is a 62-line console demo | `git grep` for OS window APIs finds 0 | Phase 2 |
| F-11 | S1 | GPU backends: Vulkan does not compile (85 errors), OpenGL does not compile, WebGPU is unlinked | §2.3 | Phase 2 |
| F-12 | S2 | Roadmap says "Complete" for features with no GPU execution (DLSS/FSR, VSM, GI, GPU-driven rendering, ray tracing) | `ROADMAP.md⁠` lines 439–760; `rendering/Upscaling.h:50-60` | Phase 0 (relabel), phase 3 (implement) |
| F-13 | S2 | `AudioDecoder::decodeMP3/OGG/FLAC` return `true` after parsing headers, with no PCM. Callers cannot tell that decoding failed | `audio/AudioDecoder.h:358-480` ("A full Vorbis decoder is ~1500 lines; we parse the structure") | Phase 0 (return an error), phase 2 (miniaudio) |
| F-14 | S3 | 239 stub or placeholder markers in 87 files ("in a full implementation", "placeholder", "simplified", "TODO") | `stub_markers` column of `files.csv` | Ongoing |
| F-20 | S2 | One include cycle across 12 modules; `core` depends on ecs, platform, audio, rendering and shared | §3.1 | Phase 1 |
| F-21 | S2 | 40 type names defined at top level in several headers: two ECS (`ECS.h`/`Entity.h`), two `JobSystem`, two `fm::AABB` (`editor/Gizmo.h`, `rendering/Frustum.h`; an ODR violation if both are linked), 4× `Error`, `AudioSource` (`Audio.h`/`Audio3D.h`), `Joint`, cloth types, BVH types | [`data/duplicates.csv`](data/duplicates.csv) | Phase 1 |
| F-22 | S2 | 92% header-only (324 `.h`, 27 `.cpp`) with no API boundary, so compile time and ODR risk grow with every feature | §3.2 | Phase 1 |
| F-23 | S3 | Three include styles, 15+ include roots, duplicate basenames (`SaveSystem.h`, `Texture.h`) | §3.2 | Phase 1 |
| F-24 | S2 | `engine/core` (80 files) is a grab-bag: networking, replication, dedicated server, save system, localization, HTTP, debug console | `ls engine/core` | Phase 1 |
| F-25 | S2 | Growth outpaces review: about 287k lines of engine and tests in 20 days from one account; the roadmap is ticked "Complete" without acceptance tests | `git log` | Phase 0 (gates) |
| F-30 | S1 | The LICENSE dual-licence statement contradicts the MIT text it cites | `LICENSE` lines 26–33; README "Licensing" | Phase 0 (legal review) |
| F-31 | S2 | Godot attribution is incomplete: 7 files listed vs 133 referencing Godot; 4 cite a commit | §3.3 | Phase 0 |
| F-32 | S1 | 22 files claim to be "ported from" proprietary engines and label the result MIT | §3.3 | Phase 0 |
| F-33 | S3 | Permissive-licence ports (tinygltf, miniaudio, stb) have no notices | §3.3 | Phase 0 |
| F-34 | S3 | The vendored `webgpu-headers` are not pinned | §3.3 | Phase 0 |
| F-35 | S3 | `ROADMAP.md` contains an invisible U+2060 character (`ROADMAP.md\u2060`), so README's link is broken; `Rule 1.md` has a space in its name | `git ls-files \| od -c` | Phase 0 |
| F-36 | S3 | 7 files no test reaches: `platform/Window.h`, `core/SaveSystem.h`, `core/FMEngine.h` (used only by `main.cpp`), and the GL/VK backend `.h`/`.cpp`. 4 of them are orphans: not included, not tested, not reached by any entry point | `summary.json` | Phase 1 |

### Strengths to preserve

- Large CPU-side test corpus: 253 passing programs, about 33k assertions under ASan+UBSan.
- Godot-faithful ports with documented fixes, and fuzz/TSan evidence for the recent driver work (`docs/GODOT_DRIVERS_PORT.md`).
- A working end-to-end web editor: C++ compiled to Wasm, CI-tested with e2e and UI smoke tests, and no JS fallback.
- An FM Script/Flow toolchain with extensive tests.
- PNG/inflate implementation cross-validated against independent tools.

### Limits of this audit

- **What "line-by-line" means here:** each file is traced to its responsibility, tests, dependencies, provenance claims and the domain reference; the stub-marker and compile checks are automated.
- **Spot checks only:** semantic review was done on the files cited in this report. A full semantic review of all 160k lines against each reference is the job of each domain phase in the roadmap.
- **No GPU or audio hardware** is available in the sandbox, so GPU and audio claims were judged by code and compile checks, not by running them.
- **No legal advice:** the licence findings identify inconsistencies that a qualified reviewer should resolve.
