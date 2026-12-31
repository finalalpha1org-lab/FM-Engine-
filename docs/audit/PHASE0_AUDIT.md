# FM Engine — Phase 0 audit (evidence baseline)

| | |
|---|---|
| **Audited revision** | branch `arena/6d94accc-fm-engine` @ `f609990` = `main` (`c332864`, PR #59) + 3 commits of PR #60 (Flow/LayeredMaterial, SPH fluid, FFT ocean) |
| **Rule** | Audit → Architecture fix → Core → Systems → UI → PC/Web parity → Testing → Release |
| **Changes made by this audit** | **none to engine, editor, build or CI code.** Added: this report, three read-only audit tools in `tools/audit/`, refreshed `docs/audit/data/*` (output of `tools/audit/inventory.py`). Nothing was deleted. |
| **Supersedes** | [`AUDIT.md`](AUDIT.md) (`c4a998f`, 39 commits behind `main`). Its F-xx findings are re-checked in §9. |

Every number below has a command that reproduces it (§11). "Verified" means it was run in this audit, not
copied from a document.

---

## 1. Executive summary — the ten facts that matter

1. **PC is not a native engine today.** `fm_editor` and exported games (`fm_player`) are C++ *hosts* that
   serve the web UI on 127.0.0.1 and show it in a system webview (WebView2 / WKWebView / WebKitGTK). The engine
   inside them is the **same Wasm module** as the browser build, rendered by the **JavaScript WebGL2**
   renderer (`web-preview/js/renderer.js`). There is no native window, swapchain or GPU backend in any shipped
   binary (`desktop/fm_player_main.cpp:3-14`, `desktop/fm_editor_main.cpp:5`).
2. **The shipped product uses 28 % of the engine.** The Wasm editor/player compiles **76 of 363**
   engine/shared files (**47,940 of 168,718 lines**). Deferred/PBR G-buffer, IBL, ray tracing, GI, Vulkan,
   OpenGL, Chaos, cloth, vehicles, networking, AI, navigation, UI canvas, world partition, etc. are reached only
   by their own tests (§4).
3. **Native GPU backends do not work.** Vulkan: **85 compile errors**; OpenGL: **57 compile errors** (checked
   against the official Khronos headers). WebGPU compiles but **nothing links it** and it has no
   Dawn/wgpu-native implementation; its compute path is TODO (`WebGPUBackend.cpp:595,1182,1186,1201`).
   `platform/Window.h` is a 35-line interface with **no implementation anywhere**.
4. **A JavaScript fallback engine still ships**, against the standing rule "no JS fallback; a Wasm failure must
   show the exact error". If the Wasm load fails, `main.js:3026-3030` silently boots `engine-core.js`
   (4,576 lines, `isJsFallback: true`) with Three.js/Babylon/Jolt/Rapier — 1,075 generated vendor files that are
   loaded on every page start (`index.html:998`) even when the C++ editor runs. Added in `96d0f3a` (2026-12-26).
5. **UI wired to nothing (verified at runtime against the real Wasm build).** C++ answers *unknown command* for
   7 commands the UI sends: the whole **Animation panel** (`anim.play`, `anim.seek`, `anim.keyframe`,
   `anim.clip_create`, `anim.select`), **Emit test signal** (`node.emit_signal`) and the **script debugger**
   (`script.debug`). The **Renderer** and **Physics** dropdowns are fake in the C++ editor: C++ rejects both
   settings (the red lines in the Output panel) and `main.js:2750` forces `fm-rhi` regardless of the choice.
6. **A one-line script crashes the editor.** A 400-digit number literal in FM Script makes `std::stof` throw;
   the Wasm build has no exceptions, so the page traps (`unreachable`) and unsaved work is lost
   (`scripting/Script.h:327,339,970,1025,1316,1322,1338`; same pattern in `core/JSON.h:458`).
7. **Most tests are healthy but CI runs almost none of them.** This audit built every CMake target and ran every
   test program: **231/235 targets build, 224/225 CMake test programs pass** (when run from the repo root),
   and 25/31 tests that are not in CMake pass. But CI runs **15 C++ test programs + `desktop_editor_test`**, CTest
   knows **6** (main: 4), and **~250 test programs run nowhere** — which is how 4 of them silently stopped
   compiling (§5).
8. **Architecture debt is unchanged since the last audit:** one include cycle across **13 modules**;
   `core` includes `audio` and `rendering`; **32 type names are defined twice in the same `fm` namespace**
   (e.g. two `fm::AABB`, two `fm::JobSystem`, two `fm::Entity`, two `fm::Vec3`) — ODR violations waiting to
   happen; `FMEngineCore` is an `INTERFACE` target; `WebEditor.h` is 5,124 lines.
9. **Licensing is the biggest non-technical risk.** `LICENSE` grants MIT to everyone and then says original
   files are "commercial-licence for commercial use, MIT for non-commercial" — a contradiction (MIT already
   permits commercial use). 67 files say they are ported/derived from Godot while `LICENSE` lists 7 and none
   cites a Godot commit; **20 files say "ported from Unreal / Unity / FMOD / Frostbite / Chaos"**; the deployed
   web editor ships Three.js/Babylon bundles without their notices (§7). Needs a lawyer before any change.
10. **Not everything is bad.** CMake now configures and builds (old audit: configure failed, 111 targets broken);
    the desktop server is well hardened (loopback, Host check, per-launch token, path validation); PC/Web parity
    of the *editor* is automatic because both run the same module; Windows/Linux/macOS/Android/iOS export jobs
    succeed when GitHub has runner capacity.

---

## 2. Your preliminary findings — checked

| # | Claim (from the request) | Verdict | Evidence |
|---|---|---|---|
| 1 | `main` latest commit `c332864` | ✅ | `git log -1 origin/main` |
| 2 | 2,099 files, 94 directories | ≈ | 2,103 tracked paths, 98 dirs on `main` (difference = 4 submodule gitlinks) |
| 3 | engine 353, shared 7, tests 278, test .cpp 267, web-preview 1,151, third_party 43 | ✅ | `git ls-tree -r origin/main` (third_party = 43 files + 4 gitlinks) |
| 4 | 233 CMake executables, 4 CTest tests | ✅ | `main`: 233 / 4 (this branch: 235 / 6) |
| 5 | `FMEngineCore` is `INTERFACE` | ✅ | `CMakeLists.txt:73` |
| 6 | OpenGL/Vulkan optional, WebGPU separate | ✅ and worse | GL 57 errors, VK 85 errors, WebGPU unlinked (§3) |
| 7 | Old audit at `c4a998f`, 39 commits behind | ✅ | `git rev-list --count c4a998f..origin/main` = 39 |
| 8 | `inventory.py --check` promised but missing | ✅ | no `--check` in `tools/audit/inventory.py`; not referenced by any workflow |
| 9 | `ROADMAP.md` missing | ✅ | deleted in `4f6d810` / `9067d2b` (2026-12-26); README:216 still links it |
| 10 | Web build single-threaded, mutex no-op | ✅ | `build-wasm.sh:55`, `web-preview/wasi/fm_wasi_compat.h` |
| 11 | No Wasm exceptions | ✅ and exploitable | `docs/WEB_EDITOR.md:134`; crash reproduced (§1.6) |
| 12 | WebGPU compute TODOs / `return nullptr` | ✅ | 14 markers in `WebGPUBackend.cpp` |
| 13 | WebGL2 stream: texture/sampler/compute unsupported | ✅ | `WebGL2CommandStream.h:167-191` |
| 14 | Audio MP3/Vorbis/FLAC incomplete | ✅ (changed) | they now **return false** honestly (`AudioDecoder.h:358,431,464`) — no fake success any more, but no decoding either |
| 15 | Game Export failed because iOS was cancelled | ✅ cause found | "job was not acquired by Runner … macOS arm64 capacity"; iOS succeeded in 5 of the last 13 runs |
| 16 | LICENSE vs README dual licence contradiction | ✅ | `LICENSE:24-33`, `README.md:166-208` |
| 17 | 40 duplicate type definitions | ✅ (42, 32 real) | 42 names; **32 in the same namespace** (`tools/audit/ns_duplicates.py`) |
| 18 | Include cycle | ✅ | one SCC of 13 modules |
| 19 | WebEditor.h 4,020 lines | ✅ | 4,019 on `main`, 5,124 on this branch |

---

## 3. What actually runs — architecture as built

```
Browser ──► index.html ─► js/main.js ─► FMWasm (js/wasm.js) ─► fm_engine.js/.wasm (C++20, wasm32-wasi, zig)
                │                               │                      └─ WebEditorHost (WebEditor.h) + 76 engine files
                │                               └─ frame: RHI command stream ─► js/renderer.js (WebGL2, JS shaders)
                └─ vendor/vendor-entry.js (Three, Babylon, Jolt, Rapier) — used only by the JS fallback

fm_editor / fm_player (C++20 native) ─► DesktopServer 127.0.0.1 ─► system webview ─► the same page + same Wasm
                                      ├─ CraftLauncher (MaterialCraft / TextureCraft desktop apps)
                                      └─ GameExporter (web / windows / linux / macos / android / ios)
```

| Layer | In the shipped product | Status |
|---|---|---|
| Engine core in the editor/player | Wasm module (same bytes on PC and Web) | works; single-threaded; no exceptions |
| Renderer | `renderer.js` WebGL2 (JS) replaying the C++ RHI stream | works; forward PBR + water/particles; no textures/samplers in the stream |
| Native renderer (Deferred, IBL, RT, GI) | not linked | library code + unit tests only |
| Native GPU backends | none | VK/GL don't compile; WebGPU unlinked; no window |
| Physics in play mode | `physics/Physics.h` (custom) via `PhysicsScene.h` | works for Static/Rigid bodies; Bullet adapter is a stub that would crash (`BulletBackend.h:42` passes null dispatcher/broadphase/solver) |
| Audio | WebAudio export group (`AudioMixer.cpp`) | WAV/AIFF/CAF/VOC/RAW decode; MP3/OGG/FLAC unsupported |
| Desktop host | native C++ | solid (server hardening, process launch, exporter) |

**Consequence for the goal "PC native C++ engine + Web via Wasm, one core":** the *one core* half is true
(same C++ in both). The *native* half does not exist yet: a native platform layer (window, input, GPU device,
threads, exceptions) has to be built, and the renderer has to move from JS into the C++ RHI.

---

## 4. Module evidence matrix

"Used by shipped product" = compiled into the Wasm editor/player (`tools/audit/product_reach.sh`).
"Covered by CI" = included by a test program that a workflow runs. "Reached by any test" = included by any test file.

| Module | Files | Lines | Used by shipped editor/player | Covered by CI tests | Reached by any test file | Stub markers |
|---|---:|---:|---:|---:|---:|---:|
| rendering | 101 | 42,279 | 12 (6,508 lines) | 10 | 101 | 64 |
| core | 80 | 29,276 | 5 (2,454 lines) | 5 | 78 | 60 |
| editor | 23 | 16,481 | 19 (15,325 lines) | 19 | 23 | 9 |
| scripting | 15 | 13,346 | 11 (11,149 lines) | 11 | 15 | 12 |
| animation | 25 | 10,246 | 3 (337 lines) | 4 | 25 | 7 |
| physics | 18 | 9,150 | 3 (2,812 lines) | 3 | 18 | 6 |
| audio | 14 | 7,505 | 3 (1,242 lines) | 3 | 14 | 23 |
| gameplay | 11 | 6,871 | 0 | 0 | 11 | 6 |
| rhi | 16 | 6,557 | 8 (1,923 lines) | 8 | 12 | 25 |
| asset | 8 | 4,460 | 3 (2,495 lines) | 1 | 8 | 10 |
| material | 6 | 3,805 | 2 (2,200 lines) | 3 | 6 | 0 |
| ecs | 10 | 3,780 | 5 (998 lines) | 5 | 10 | 0 |
| platform | 10 | 2,730 | 0 | 1 | 9 | 0 |
| ui | 5 | 2,372 | 0 | 0 | 5 | 4 |
| ai | 4 | 2,325 | 0 | 0 | 4 | 1 |
| navigation | 3 | 1,908 | 0 | 0 | 3 | 3 |
| shared | 7 | 1,904 | 2 (497 lines) | 6 | 7 | 1 |
| math | 3 | 1,862 | 0 | 0 | 3 | 0 |
| world | 1 | 993 | 0 | 0 | 1 | 0 |
| debug | 2 | 709 | 0 | 0 | 2 | 0 |
| media | 1 | 159 | 0 | 0 | 1 | 0 |
| **Total** | **363** | **168,718** | **76 (47,940 lines, 28 %)** | **79** | **356** | **231** |

Per-file detail (responsibility, includers, test reach, provenance, stub count): [`data/files.csv`](data/files.csv).

Status vocabulary used from here on:

| Status | Meaning | Count of files (approx.) |
|---|---|---|
| Implemented & verified in product | compiled into the shipped module **and** covered by CI tests | ~76 |
| Implemented, unit-tested, not in product | builds and its tests pass, but no editor/player path reaches it | ~280 |
| Stub / non-functional | does not compile, cannot work, or only parses | VK/GL backends, WebGPU compute, `Window.h`, `BulletBackend.h`, MP3/OGG/FLAC decode |
| Untested & unreached | no test, no product path | `core/SaveSystem.h`, `platform/Window.h`, `rhi/opengl/*`, `rhi/vulkan/*`, `core/FMEngine.h` (console demo only) |

---

## 5. Build and test reality (all run in this audit)

| Check | Result |
|---|---|
| `cmake -S . -B /tmp/fmb -G Ninja` (Debug, `-O0`, sanitizers off) | configures ✅ |
| `ninja -k 0` — 235 executable targets | **231 build, 4 fail** — all four are missing `.cpp` files in the target's source list, not code errors: `pbr_gbuffer_test` (NullBackend.cpp), `anim_layers_test` (AnimationClip.cpp), `godot_core_test` (AnimationPlayer impl), `project_manager_test` (PrimitiveMeshes.cpp) |
| Run all 225 built test programs (timeout 180 s) | **224 pass, 1 fails** when run from the repo root. `audio_gltf_port_test` fails 3 checks that still expect MP3/OGG/FLAC to "succeed" on header-only data — stale test, decoder is now honest |
| … run from the build directory | 3 more fail (`full_audit_test`, `script_test`, `fm_script_v2_test`) — they use repo-relative paths; CTest would need `WORKING_DIRECTORY` |
| 31 test files in neither CMake nor CI (built with the CI flags) | **25 pass, 4 don't compile, 2 fail.** `api_polish_test`, `cross_asset_workflow_test`, `prefab_roundtrip_test`, `scene_inspector_test` use `Scene::Prefab::components`, which no longer exists. `physics_correctness_test` / `physics_stability_test` assert that a force applied to a sleeping body is discarded; the engine applies it (Godot/Jolt/Box2D semantics) — the tests encode the wrong spec |
| What CI runs | `tools/ci/web_cpp_tests.sh` (15 programs, ASan+UBSan) + `desktop_editor_test` + JS: `e2e_wasm`, `ui_smoke`, lint, `desktop_e2e`, player/export smoke tests |
| CTest | 6 tests registered (main: 4); `ctest` is not run except `-R desktop_editor_test` |
| Benchmarks | **0** benchmark programs; no performance regression gate |
| Test harness | 257 files define their own `CHECK` macro; no shared harness, no per-test timeout |
| Sanitizer flags | hard-coded `-fsanitize` in 218 places in `CMakeLists.txt` |

Latest CI on `main` (`c332864`) and this branch (`f609990`): Web Preview ✅, FM Engine Suite ✅, Desktop
Binaries ✅, Game Export ❌ only because macOS-arm64/iOS jobs were never picked up by a runner.

---

## 6. UI ↔ engine wiring (runtime probe against the real Wasm build)

`node tools/audit/ui_command_probe.mjs` sends all 77 command ids that the editor UI issues to the C++ editor:

| UI control | Command | C++ answer | Source |
|---|---|---|---|
| Animation → clip list | `anim.select` | unknown command | `main.js:2656` |
| Animation → New clip | `anim.clip_create` | unknown command | `main.js:2659` |
| Animation → ▶ Play | `anim.play` | unknown command | `main.js:2661` |
| Animation → Key | `anim.keyframe` | unknown command | `main.js:2663-2664` |
| Animation → scrub bar | `anim.seek` | unknown command | `main.js:2666` |
| Signals → Emit test signal | `node.emit_signal` | unknown command | `main.js:1488` |
| Script → Debug | `script.debug` | unknown command | `main.js:1718,2732` |
| Toolbar → Renderer (Three.js / Babylon / FM RHI) | `project.set rendering/backend` | "unknown project setting"; choice ignored (`main.js:2750`) | `main.js:384,2652` |
| Toolbar → Physics (Jolt / Rapier) | `project.set physics/3d/backend` | "unknown project setting"; C++ always uses its own solver | `main.js:385,2655` |

The other 70 commands reach real C++ handlers. The C++ engine *does* have animation (`animation/*`,
`fm_engine_anim_*` exports in `web_main.cpp:639+`) — it is simply not connected to the editor command layer.

---

## 7. Licensing and provenance (needs legal review — no change made)

| ID | Finding | Evidence |
|---|---|---|
| L-1 | `LICENSE` is MIT for everything, then says original files are commercial-licence for commercial use and MIT for non-commercial. MIT already permits commercial use, so the restriction is unenforceable as written. | `LICENSE:1-33`, `README.md:186-206` |
| L-2 | 67 files say they are ported/derived from Godot; `LICENSE`/README list 7; 0 cite a Godot version or commit. | `git grep -l -iE "(ported|derived|adapted) (from|of) .{0,30}Godot" engine shared` |
| L-3 | 20 files say "ported from" Unreal, Unity, FMOD, Frostbite, Chaos, Source engine (proprietary code cannot be ported under MIT). Most look like clean-room re-implementations with misleading comments — the comments themselves are the risk. | list in §11 command 7 |
| L-4 | The deployed web editor and exported web games ship Three.js / Babylon.js / Jolt / Rapier / CodeMirror bundles; the generated vendor chunks carry no licence headers and no notices file is deployed with them. Desktop exports do copy `LICENSE` + webview licence (`fm-suite.yml:223-235`). | `web-preview/vendor/chunks/*`, `web-preview.yml` |
| L-5 | `third_party/webgpu-headers` is vendored without a pinned commit; the four other submodules are pinned. | `git submodule status` |
| L-6 | Ports done in PR #60 (SebLague Fluid-Sim, GodotOceanWaves) carry the full MIT text in the file header and a row in `REFERENCES.md`. This is the pattern to apply everywhere. | `engine/rendering/SPHFluid3D.h`, `OceanFFT.h` |

Proposed structure (to be confirmed by a lawyer before implementation): SPDX header in every file
(`LicenseRef-FM-Proprietary` for original FM code, `MIT` + upstream copyright for ported code), a generated
`LICENSES/` folder + machine-readable manifest, `THIRD_PARTY_NOTICES` shipped inside every export (web
included), and the 20 "ported from <proprietary engine>" comments rewritten to "design reference only" after
confirming no code was copied.

---

## 8. Dead, duplicate and obsolete code — candidates only (nothing deleted)

| Candidate | Size | Evidence it is unused / broken | Recommendation |
|---|---|---|---|
| `web-preview/js/engine-core.js` (JS fallback engine) | 4,576 lines | only reachable when Wasm fails (`main.js:3027`); violates the no-fallback rule | remove the fallback path, show the exact Wasm error |
| `web-preview/vendor/` + `src-web/` (Three/Babylon renderers, Jolt/Rapier adapters) | 1,075 + 6 files | Three/Babylon/Jolt/Rapier are used only by the JS fallback and the fake renderer/physics dropdowns, yet loaded on every start. **CodeMirror 6 in the same bundle is used by the C++ editor's script panel** (`main.js:2823`) | split the bundle: keep CodeMirror, remove the rest with the fallback |
| `web-preview/js/materialcraft-studio.js`, `texturecraft-studio.js` | 2,471 lines | globals never referenced; not in any test; superseded by the official craft Wasm builds | remove |
| `engine/rhi/vulkan/*`, `engine/rhi/opengl/*` | 2,076 lines | do not compile, not linked, no tests | rewrite in Phase 4 (not "fix in place") |
| `engine/physics/BulletBackend.h` | 86 lines | never enabled; would crash if enabled | remove or replace with a real Jolt backend in Phase 5 |
| 32 same-namespace duplicate types | — | `tools/audit/ns_duplicates.py` | merge in Phase 1 (one owner per type) |
| `engine/ecs/ECS.h` vs `ecs/Entity.h`, `core/JobSystem.h` vs `core/ThreadPool.h`, `core/SaveSystem.h` vs `gameplay/SaveSystem.h`, `rendering/Texture.h` vs `shared/Texture.h` | — | parallel implementations of the same concept | pick one per pair in Phase 1–2 |
| JS material graph engine (`material-graph-engine.js`, 1,768 lines) alongside C++ `MaterialGraphEngine.h` | — | two implementations of one feature → parity risk | verify which one the editor uses; keep C++ |
| `tools/ci/__pycache__/*.pyc` (3 files, committed) | — | build artefacts | remove + ignore |
| `public/assets/aistudio/*.png` | 10 files, 5.4 MB | referenced by nothing | move to `docs/` if they are design references |
| `main.cpp`, `core/FMEngine.h` | 62 + 117 lines | console demo; `fm_engine_demo` is the only CI desktop "engine" binary | replace with a real native player in Phase 3 |
| Broken links/naming: README → `ROADMAP.md`; `Rule 1.md` (space in name); `metadata.json` (AI-studio manifest) | — | — | fix in Phase 1 |

---

## 9. Old findings (`AUDIT.md`, `c4a998f`) — current status

| ID | Old finding | Now |
|---|---|---|
| F-01 | CMake configure fails | ✅ fixed — configures and builds |
| F-02 | 61 links to non-existent `fm_engine_core` | ✅ fixed (0 occurrences) |
| F-03 | 111 CMake targets fail | ✅ mostly fixed — 4 fail (missing `.cpp` in source lists) |
| F-04 | `ctest` runs nothing useful | ❌ still true (6 tests registered) |
| F-05 | native code has no CI; sanitizer flags hard-coded | ◐ desktop host + 15 web-runtime tests in CI; 218 hard-coded `-fsanitize` |
| F-06 | 4 tests don't build, 2 fail | ◐ now 4 don't build (other 4), 1 + 2 fail (§5) |
| F-07 | no benchmarks | ❌ still 0 |
| F-08 | 252 hand-rolled test macros | ❌ 257 |
| F-10 | no native window/presentation | ❌ still none; desktop uses a webview |
| F-11 | VK doesn't compile, GL doesn't compile, WebGPU unlinked | ❌ unchanged (85 / 57 errors) |
| F-12 | "Complete" claims without GPU execution | ◐ ROADMAP deleted; README still claims Window, OpenGL/Vulkan RHI, Deferred renderer |
| F-13 | MP3/OGG/FLAC return true without PCM | ✅ now return false (honest); decoding still missing |
| F-14 | 239 stub markers in 87 files | ◐ 231 in the inventory scan (181 by a stricter grep) |
| F-20 | include cycle across 12 modules | ❌ now 13 modules |
| F-21 | 40 duplicate type names | ❌ 42 names, 32 real same-namespace clashes |
| F-22 | 92 % header-only | ❌ 336 `.h` / 27 `.cpp` |
| F-24 | `engine/core` grab-bag | ❌ 80 files (networking, replication, HTTP, save, localization…) |
| F-30 | LICENSE contradiction | ❌ unchanged (L-1) |
| F-31 | incomplete Godot attribution | ❌ 67 claims vs 7 listed (L-2) |
| F-32 | "ported from" proprietary engines | ❌ 20 files (L-3) |
| F-33 | tinygltf/miniaudio/stb ports without notices | ◐ THIRD_PARTY_NOTICES lists them as "referenced conventions" |
| F-34 | webgpu-headers not pinned | ❌ unchanged (L-5) |
| F-35 | ROADMAP U+2060 / `Rule 1.md` | ◐ ROADMAP deleted (README link now dead); `Rule 1.md` unchanged |
| F-36 | untested/orphan files | ❌ same 7 untested, 4 orphans |

---

## 10. Findings register (new IDs, severity S0 = data loss/crash … S3 = hygiene)

| ID | Sev | Finding | Acceptance test for the fix |
|---|---|---|---|
| A-01 | S0 | Number literal overflow in FM Script / JSON traps the Wasm editor (`Script.h:327…`, `JSON.h:458`) | fuzz test: 10k random scripts + `.fm` files never trap; overflow reports a compile error |
| A-02 | S1 | JS fallback engine boots silently when Wasm fails (`main.js:3026`) | Wasm load failure shows the exact error; `engine-core.js` and vendor not loaded |
| A-03 | S1 | 7 UI commands unknown to C++; renderer/physics dropdowns fake | `ui_command_probe.mjs` exits 0; every visible control has an e2e test |
| A-04 | S1 | No native platform layer / GPU path on PC (§3) | `fm_player` opens a native window and renders a test scene through a C++ GPU backend on Win/Linux/macOS CI with a pixel check |
| A-05 | S1 | ~250 test programs run in no CI; 4 rotted unnoticed | every test file is a CTest target; CI runs `ctest` on Linux (ASan) + Windows + macOS + Wasm |
| A-06 | S1 | Licence contradiction + provenance claims (L-1…L-4) | legal sign-off; SPDX on 100 % of files; notices inside every export |
| A-07 | S2 | 13-module include cycle; core → audio/rendering | `inventory.py --check` fails CI on any cycle/upward include |
| A-08 | S2 | 32 same-namespace duplicate types (ODR) | `ns_duplicates.py` reports 0 |
| A-09 | S2 | Vulkan/OpenGL backends don't compile; WebGPU unlinked; WebGL2 stream lacks textures/samplers | one backend renders the reference scene natively; stream supports textures |
| A-10 | S2 | 72 % of engine code not used by any product | each module either has a product entry point + e2e test or is marked experimental |
| A-11 | S2 | Single-threaded Wasm; no exceptions | decision: Emscripten/wasm threads + exceptions (or `-fno-exceptions` everywhere with error codes) |
| A-12 | S2 | Bullet adapter would crash; physics tests disagree with engine on wake semantics | real backend or removal; tests encode the agreed spec |
| A-13 | S3 | 4 CMake targets miss `.cpp` files; 3 tests depend on cwd; 1 stale audio test | all 235 targets build; tests pass from any cwd |
| A-14 | S3 | `WebEditor.h` 5,124 lines; `Flow.h` 3,973; `Physics.h` 2,361 | split by responsibility in Phase 1 |
| A-15 | S3 | No benchmarks; no shared test harness | benchmark suite with stored baselines; one harness |
| A-16 | S3 | Dead/duplicate files in §8; committed `.pyc`; broken README link | §8 list resolved |

---

## 11. Reproduce

```bash
# 1 inventory, cycles, duplicates (writes docs/audit/data/*)
python3 tools/audit/inventory.py && python3 tools/audit/ns_duplicates.py
# 2 what the shipped product compiles
bash tools/audit/product_reach.sh
# 3 UI commands that C++ does not implement (needs the Wasm build)
bash web-preview/build-wasm.sh && node tools/audit/ui_command_probe.mjs
# 4 full CMake build + run every test program from the repo root
cmake -S . -B /tmp/fmb -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-O0 -g0" -DFM_TEST_SANITIZERS=OFF -DFM_BUILD_DESKTOP_EDITOR=OFF
ninja -C /tmp/fmb -k 0
for t in $(find /tmp/fmb -maxdepth 1 -type f -executable); do timeout 180 $t >/dev/null 2>&1 || echo "FAIL $t"; done
# 5 GPU backends against the Khronos headers
git clone --depth 1 https://github.com/KhronosGroup/Vulkan-Headers /tmp/vkh
g++ -std=c++20 -fsyntax-only -I . -I engine -I engine/core -I engine/rhi -I shared -I/tmp/vkh/include -DFM_ENABLE_VULKAN engine/rhi/vulkan/VulkanBackend.cpp 2>&1 | grep -c error   # 85
# 6 the FM Script crash: script.compile with a 400-digit literal -> RuntimeError: unreachable
# 7 provenance claims
git grep -n -iE "(ported|port of|derived|adapted|based) (from|on) .{0,40}(Unreal|Unity|PhysX|Havok|Frostbite|CryEngine|UE5|UE4|Lumen|Nanite|Wwise|FMOD)" -- engine shared
```

---

## 12. Proposed next phase (Phase 1) — waiting for approval

Ordered by risk; each item ends with its acceptance test from §10. No deletions without a per-item approval.

1. **Safety first (S0/S1, small):** A-01 crash fix + fuzz test; A-02 remove the silent JS fallback (show the
   exact error); A-13 make all 235 targets build and every test pass from any cwd.
2. **Make tests count:** A-05 — register every test with CTest, one shared harness, run `ctest` in CI on
   Linux/Windows/macOS and the Wasm suite; add `inventory.py --check` (report-only first).
3. **UI honesty:** A-03 — wire the Animation panel, signals and debugger to the existing C++ systems, or hide
   them until wired; remove the fake renderer/physics dropdowns (they belong to the JS fallback).
4. **Licensing:** A-06 — prepare the SPDX/manifest change set for legal review (no licence text changes until
   approved).
5. **Architecture plan:** A-07/A-08/A-14 — module boundaries, real static libraries per module, one owner per
   duplicated type; written as a migration plan with per-step tests before code moves.
6. **Native PC decision (A-04/A-09/A-11):** choose the native stack — e.g. SDL3 (zlib) for window/input +
   one GPU path (WebGPU via Dawn/wgpu-native so the same C++ RHI drives native *and* browser WebGPU, with
   WebGL2 as the browser fallback) — before writing renderer code.
