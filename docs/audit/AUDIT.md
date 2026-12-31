# FM Engine — Phase 0 Refreshed Audit Report

- **Date:** 2026-12-30 (refreshes the 2026-12-25 `c4a998f` baseline)
- **Scope:** Read-only audit of all **359** `engine/` + `shared/` source files (**165,482 lines**), **267** C++ test files, **8** JS unit test files, `desktop/`, `CMakeLists.txt`, `.github/workflows/`, `LICENSE`, `THIRD_PARTY_NOTICES.md`, and `web-preview/` UI wiring.
- **Engine/source changes made:** **None.** Only audit tooling (`tools/audit/inventory.py`) and generated audit reports under `docs/audit/` were refreshed.
- **Reproduce & CI Gate:** `python3 tools/audit/inventory.py --write-baseline --check` (pure Python stdlib; works with or without `.git`).

Related reports generated in this audit:
- [`EVIDENCE_MATRIX.md`](EVIDENCE_MATRIX.md) — per-file status (`Implemented & verified` / `Implemented, not verified` / `Partially implemented` / `Stub / placeholder` / `Duplicate / obsolete`), severity, impact, and acceptance gates (full 359-row CSV: [`data/evidence_matrix.csv`](data/evidence_matrix.csv)).
- [`LICENSING_MAP.md`](LICENSING_MAP.md) — proprietary FM vs. Godot MIT vs. MaterialCraft/TextureCraft dual MIT/Apache-2.0 vs. 22 flagged `"ported from"` proprietary-engine claims (full CSV: [`data/licensing_inventory.csv`](data/licensing_inventory.csv)).
- [`UI_WIRING_AUDIT.md`](UI_WIRING_AUDIT.md) — live HTML control ID & `cmd()` parity audit between `web-preview/`, `engine/editor/WebEditor.h`, and `web-preview/js/engine-core.js`.
- Raw machine data: [`data/summary.json`](data/summary.json), [`data/ctest_gap.json`](data/ctest_gap.json), [`data/files.csv`](data/files.csv), [`data/duplicates.csv`](data/duplicates.csv), [`data/module_deps.csv`](data/module_deps.csv).

---

## 1. Current Baseline Metrics (Live)

| Metric | 2026-12-25 Audit | 2026-12-30 Live | Status |
|---|---:|---:|---|
| C++ standard (`CMakeLists.txt`) | C++17 | **C++20** | Improved |
| `engine/` + `shared/` source files | 351 (159,918 L) | **359 (165,482 L)** | Grown (`332 .h`, `27 .cpp`) |
| `desktop/` host files | — | **8** | New (`webview` wrappers + exporter) |
| C++ test sources (`tests/*.cpp`) | 261 | **267** | Grown |
| CMake `add_executable` targets | 227 | **233** | 0 duplicate names |
| Test files missing from `CMakeLists.txt` | 38 | **38** | Open (F-04) |
| CTest `add_test()` registrations | 2 | **4** (`enable_testing()` added) | Open (F-04) |
| Invalid `fm_engine_core` links | 61 | **0** | Fixed |
| Inline `-fsanitize` lines in `CMakeLists.txt` | ~92 targets | **216 lines** | Open (F-05) |
| `.cpp` files missing from CMake | 1 | **1** (`engine/rendering/PrimitiveMeshes.cpp`) | Open |
| Module dependency cycles (SCC) | 1 (12 modules) | **1 (13 modules)** *(includes `engine/material`)* | Open (F-20) |
| Upward layer include edges | 2 (reported) | **15** *(core/math + shared → higher layers)* | Open (F-20) |
| Duplicate top-level type names | 40 | **41** | Open (F-21) |
| Duplicate header basenames | 2 | **2** (`SaveSystem.h`, `Texture.h`) | Open (F-23) |
| `AudioDecoder` MP3 / OGG / FLAC stubs | Returned `true` (silent) | **Safely return `false`** | Fixed honesty; codec decode still open (F-13) |
| Root `ROADMAP.md\u2060` invisible char | Present | **Removed** *(only `Rule 1.md` has space)* | Improved |
| `tools/audit/inventory.py --check` | Missing | **Implemented & working** | Fixed |

---

## 2. Prioritized Findings (Current Revision)

### P0 / S1 — Release & Architecture Blockers

1. **RHI & WebGL2 parity gaps**
   - `engine/rhi/webgpu/WebGPUBackend.cpp` (1,205 lines): `TODO(18o)` for compute pipelines (line 595), compute buffer binding (1182), compute texture binding (1186), and compute dispatch (1201), plus 10 `return nullptr` paths.
   - `engine/rhi/webgl2/WebGL2CommandStream.h` (229 lines): marks `setScissor`, non-default `setRenderTarget`, `setTexture`, `setSampler`, `setComputeBuffer`, `setComputeTexture`, and `dispatch` as `OP_UNSUPPORTED`.
   - `engine/rhi/opengl/OpenGLBackend.{h,cpp}` and `engine/rhi/vulkan/VulkanBackend.{h,cpp}` remain experimental and excluded from the default build/CI.
2. **No native OS window / GPU / audio runtime**
   - `desktop/fm_editor_main.cpp` and `desktop/fm_player_main.cpp` use `webview/webview 0.12.0` over loopback HTTP (`127.0.0.1`) to host the WebAssembly engine and web UI.
   - Zero OS window API calls (`SDL_Init`, `glfwInit`, `CreateWindowEx`, `XOpenDisplay`, `wl_display_connect`, `NSWindow`) exist in `engine/`, `desktop/`, `main.cpp`, or `web_main.cpp`.
   - `engine/platform/Window.h` (35 lines) remains an abstract interface with zero implementations.
3. **CTest & CMake gap**
   - `FMEngineCore` is still an `INTERFACE` library with no compiled module boundary.
   - Only **4 / 267** C++ test files are registered via `add_test()` (`desktop_editor_test`, `fluid_simulation_test`, `materialcraft_bridge_test`, `path_tracing_test`), and **38** test files are not referenced in `CMakeLists.txt` at all (full list in [`data/ctest_gap.json`](data/ctest_gap.json)).
   - `engine/rendering/PrimitiveMeshes.cpp` is not listed in `CMakeLists.txt`.
4. **Licensing & provenance conflict (legal review required)**
   - Root `LICENSE` mixes full permissive MIT (which permits commercial use) with a conflicting dual-license sentence restricting original FM code to commercial/non-commercial terms.
   - `THIRD_PARTY_NOTICES.md` ends with a blanket statement that users may freely use/modify/distribute FM Engine under open-source terms.
   - **22** source files contain `"ported from"` comments naming proprietary engines (Unreal/Unity/Chaos/Wwise/FMOD); **141** files mention Godot while `LICENSE` lists only **7**. See [`LICENSING_MAP.md`](LICENSING_MAP.md).
5. **CI workflow gap (`Game Export` iOS Simulator)**
   - Per workflow inspection (`.github/workflows/game-export.yml` + `tools/ci/ios_smoke.sh`), the iOS job uses a 60-minute timeout and polls `xcrun simctl launch --console-pty` for up to 150 seconds, with fallback to unified logs; cancellations should be isolated in CI logs without blocking Phase 1 CMake/Core work.

### P1 / S2 — Core Architecture, Parity & Maintainability

- **Single 13-module include cycle** (`animation`, `asset`, `audio`, `core`, `ecs`, `editor`, `material`, `physics`, `platform`, `rendering`, `rhi`, `scripting`, `shared`).
- **15 upward include edges** from `engine/core` (11 edges) and `shared/` (4 edges) into higher modules.
- **41 duplicate top-level type names** (including `JobSystem`, `AABB`, `Entity`/`EntityHash`/`ComponentStorage`, `AudioSource`) and **2 duplicate header basenames** (`SaveSystem.h`, `Texture.h`).
- **Monolithic headers**: `engine/editor/WebEditor.h` (4,019 lines) and `engine/scripting/Flow.h` (3,959 lines).
- **WASM runtime constraints**: `engine/core/WasmCompat.h` makes `NoOpMutex` / `NoOpLockGuard` no-ops (single-threaded Wasm), and C++ exceptions remain unsupported.
- **Web Editor C++ vs. JS command parity**: 8 JS `cmd()` calls are missing from `engine/editor/WebEditor.h`, and `mat.source.set` is missing from `web-preview/js/engine-core.js` (see [`UI_WIRING_AUDIT.md`](UI_WIRING_AUDIT.md)).
- **Audio codec decoding**: `decodeMP3`, `decodeOGG`, and `decodeFLAC` now honestly return `false`, but still lack real PCM decoding (planned via `miniaudio` / `stb_vorbis`).

---

## 3. Upward Layer Violation Edges (15 Verified)

| From | Includes (Upward) |
|---|---|
| `engine/core/Config.h` | `shared/Json.h` |
| `engine/core/ConfigFile.h` | `engine/platform/FileSystem.h` |
| `engine/core/EventSystem.h` | `engine/ecs/Entity.h`, `engine/platform/Input.h` |
| `engine/core/FMEngine.h` | `engine/audio/Audio.h` |
| `engine/core/NetworkReplication.h` | `engine/ecs/ECS.h` |
| `engine/core/PackedScene.h` | `engine/ecs/Scene.h`, `shared/SceneFormat.h` |
| `engine/core/ReplicationGraph.h` | `engine/rendering/Frustum.h` |
| `engine/core/SaveSystem.h` | `shared/Json.h` |
| `engine/core/SceneManagerSystem.h` | `engine/ecs/SceneManager.h` |
| `shared/AssetManager.h` | `engine/editor/AssetInspector.h`, `engine/rendering/MaterialNodes.h`, `engine/scripting/Flow.h` |
| `shared/SceneFormat.h` | `engine/ecs/Scene.h` |

---

## 4. Recommended Next Execution Phase

**Phase 1 — CMake & Core Boundaries** (following approved `implementation_plan.md`):
1. Centralize sanitizers in `cmake/FMSanitizers.cmake` and add `CMakePresets.json`.
2. Register all **267** C++ tests in CTest (including the **38** missing files) and add `engine/rendering/PrimitiveMeshes.cpp` to its library target.
3. Convert `FMEngineCore` from an `INTERFACE` target into layered compiled static libraries (`foundation`, `jobs`, `platform`, `rhi`, `assets`, `servers`, `scene`, `scripting`, `editor`).
4. Break the **15** upward include edges and consolidate the duplicate types (`JobSystem`, `ECS`, `AABB`, `AudioSource`, `SaveSystem.h`, `Texture.h`).
5. Run `python3 tools/audit/inventory.py --check` as a blocking CI gate (once legal provenance items and CTest registrations are cleared).

---

## 5. Limits of This Audit

- File-level evidence classification checks transitive test reachability, stub/TODO markers, duplicate definitions, and spot-checked semantics of critical files (`WebGPUBackend.cpp`, `WebGL2CommandStream.h`, `AudioDecoder.h`, `WasmCompat.h`, `fm_editor_main.cpp`, `fm_player_main.cpp`, `CMakeLists.txt`).
- Full GPU/audio hardware execution is unavailable in this sandbox; GPU/audio parity must be validated in Phase 2/3 CI using software renderers (SwiftShader/lavapipe) and offline PCM comparisons.
- Provenance findings are engineering classifications, **not legal advice**.
