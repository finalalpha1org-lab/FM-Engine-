# FM Engine — Phase 0 Evidence Matrix

Generated from live workspace scan on **2026-12-30** via `tools/audit/inventory.py`.  
Full per-file CSV covering all **359** `engine/` and `shared/` source files: [`data/evidence_matrix.csv`](data/evidence_matrix.csv).

## 1. Status Summary (359 `engine/` + `shared/` files)

| Audit Status | File Count | Meaning |
|---|---:|---|
| `Implemented & verified` | **327** | Transitively exercised by C++ test sources with low stub density *(note: CPU-side coverage only; GPU/audio runtime parity tracked separately)* |
| `Partially implemented` | **19** | Working core logic present, but explicit TODOs, unsupported ops, single-thread shims, or missing commands remain |
| `Duplicate / obsolete` | **7** | Parallel/duplicate definitions causing ODR risk or dead replacement |
| `Stub / placeholder` | **5** | Interface-only, experimental unbuilt backend, or unreachable orphan |
| `Implemented, not verified` | **1** | Code exists and compiles, but zero tests transitively reach it |

## 2. All Non-Verified, Partial, Stub & Duplicate Files (32 Items)

| Sev | Status | File | Lines | Stubs | Impact & Action | Acceptance Gate |
|---|---|---|---:|---:|---|---|
| **S1** | `Stub / placeholder` | `engine/platform/Window.h` | 35 | 0 | Abstract interface with zero native OS window implementation | SDL3 backend opens window & handles events in CI |
| **S1** | `Stub / placeholder` | `engine/rhi/opengl/OpenGLBackend.cpp` | 488 | 12 | Experimental GPU backend unbuilt in default CI | Move to experimental or pass headless GL CI build |
| **S1** | `Stub / placeholder` | `engine/rhi/opengl/OpenGLBackend.h` | 327 | 0 | Companion header for unbuilt OpenGL backend | Standalone `-fsyntax-only` + GL CI build |
| **S1** | `Stub / placeholder` | `engine/rhi/vulkan/VulkanBackend.cpp` | 895 | 15 | Experimental GPU backend unbuilt in default CI | Move to experimental or pass Vulkan-Headers CI build |
| **S1** | `Stub / placeholder` | `engine/rhi/vulkan/VulkanBackend.h` | 366 | 0 | Companion header for unbuilt Vulkan backend | Standalone `-fsyntax-only` + Vulkan CI build |
| **S1** | `Partially implemented` | `engine/rhi/webgpu/WebGPUBackend.cpp` | 1,205 | 9 | `TODO(18o)` compute pipeline, buffer/texture binding, dispatch; 10 `return nullptr` paths | Dawn/wgpu link + compute & golden-frame CI test |
| **S1** | `Partially implemented` | `engine/rhi/webgl2/WebGL2CommandStream.h` | 229 | 3 | `OP_UNSUPPORTED` on scissor, non-default RT, texture, sampler, compute buffer/texture, dispatch | Capability flags + explicit error diagnostics |
| **S2** | `Duplicate / obsolete` | `engine/audio/Audio3D.cpp` | 498 | 1 | Conflicts with header-only `Audio.h` (`AudioSource` duplicate) | Consolidate into single audio server module |
| **S2** | `Duplicate / obsolete` | `engine/audio/Audio3D.h` | 775 | 5 | Parallel 3D audio API; disabled in `CMakeLists.txt` | Remove or merge callers into unified audio API |
| **S2** | `Duplicate / obsolete` | `engine/core/JobSystem.h` | 214 | 0 | Duplicate `JobSystem` class with `ThreadPool.h` | Merge into single `jobs/` module |
| **S2** | `Duplicate / obsolete` | `engine/core/ThreadPool.h` | 278 | 0 | Duplicate `JobSystem` class with `JobSystem.h` | Merge into single `jobs/` module |
| **S2** | `Duplicate / obsolete` | `engine/core/SaveSystem.h` | 250 | 0 | Duplicate basename with `engine/gameplay/SaveSystem.h`; orphan | Remove or merge into single save service |
| **S2** | `Duplicate / obsolete` | `engine/ecs/ECS.h` | 473 | 0 | Duplicate `Entity`, `EntityHash`, `ComponentStorage` with `Entity.h` | Standardize on one ECS implementation |
| **S2** | `Duplicate / obsolete` | `engine/ecs/Entity.h` | 165 | 0 | Duplicate `Entity`, `EntityHash`, `ComponentStorage` with `ECS.h` | Standardize on one ECS implementation |
| **S2** | `Implemented, not verified` | `engine/core/FMEngine.h` | 117 | 0 | Only used by console demo; no test transitively exercises it | Add headless engine lifecycle smoke test in CTest |
| **S2** | `Partially implemented` | `engine/audio/AudioDecoder.h` | 730 | 8 | WAV/AIFF implemented; MP3/OGG/FLAC safely return `false` (no PCM decode) | Adopt `miniaudio` + offline PCM golden test |
| **S2** | `Partially implemented` | `engine/core/WasmCompat.h` | 35 | 0 | Single-threaded `NoOpMutex`/`NoOpLockGuard`; no WASM exceptions | Document thread/error contract; parity tests |
| **S2** | `Partially implemented` | `engine/editor/WebEditor.h` | 4,019 | 2 | Monolithic header; missing 8 JS `cmd()` handlers (see `UI_WIRING_AUDIT.md`) | Split into sub-headers + wire/disable missing commands |
| **S2** | `Partially implemented` | `engine/scripting/Flow.h` | 3,959 | 8 | Large monolith with 8 stub/simplified markers | Split runtime/graph/codegen + CTest fuzz suite |
| **S2** | `Partially implemented` | `engine/asset/ImageLoader.h` | 877 | 5 | 5 stub/simplified markers (progressive JPEG / format gaps) | Adopt `stb_image`/`fastgltf` + fuzzer |
| **S2** | `Partially implemented` | `engine/asset/PNGDriver.h` | 795 | 4 | 4 stub/simplified markers | Cross-check edge cases in CTest + fuzzer |
| **S2** | `Partially implemented` | `engine/audio/AudioDriver.h` | 1,011 | 8 | 8 stub/TODO markers; no live native device output | Connect to `miniaudio` backend |
| **S2** | `Partially implemented` | `engine/core/DirAccess.h` | 1,207 | 7 | 7 stub/TODO markers | Cross-OS filesystem CTest matrix |
| **S2** | `Partially implemented` | `engine/core/HTTPClient.h` | 203 | 6 | 6 stub/TODO markers | Unit tests + TLS/platform adapter decision |
| **S2** | `Partially implemented` | `engine/core/Localization.h` | 877 | 10 | 10 stub/TODO markers | Trim or move to optional feature module |
| **S2** | `Partially implemented` | `engine/core/NodePath.h` | 205 | 11 | 11 stub/TODO markers | Edge-case unit test coverage |
| **S2** | `Partially implemented` | `engine/core/PlatformPath.h` | 421 | 7 | 7 stub/TODO markers | Windows/macOS/Linux/WASM path tests |
| **S2** | `Partially implemented` | `engine/gameplay/DialogueSystem.h` | 729 | 4 | 4 stub/TODO markers | Move to optional feature module |
| **S2** | `Partially implemented` | `engine/rendering/LOD.h` | 779 | 20 | 20 stub/simplified markers; no GPU meshlet path | Adopt `meshoptimizer` in Phase 3 |
| **S2** | `Partially implemented` | `engine/rendering/PathTracing.h` | 1,018 | 7 | 7 stub/TODO markers; CPU model only | Label as CPU model until GPU pass exists |
| **S2** | `Partially implemented` | `engine/rendering/ProceduralMesh.h` | 805 | 13 | 13 stub/TODO markers | Unit tests + normal/tangent checks |
| **S2** | `Partially implemented` | `engine/ui/UIControls.h` | 659 | 4 | 4 stub/TODO markers | Tie to real text/font server in Phase 2/3 |

## 3. Desktop & Build Gaps Affecting Evidence

- **38 C++ test files** are not listed in `CMakeLists.txt` (exact list in [`data/ctest_gap.json`](data/ctest_gap.json)).
- **263 / 267** C++ test files are not registered via `add_test()` (only 4 run under `ctest`).
- **`desktop/fm_editor_main.cpp`** & **`desktop/fm_player_main.cpp`** are verified `webview/webview` wrappers hosting the WASM engine over loopback HTTP, **not** native GPU/audio renderers.
