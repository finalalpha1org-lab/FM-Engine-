# Phase 1 · A-01 — untrusted input must never trap the Wasm editor

Status: **done** (this milestone). Register entry: `PHASE0_AUDIT.md` §11, A-01 (S0).

`fm_editor.wasm` is built without C++ exceptions. Any `throw` that is not caught,
any out-of-bounds access, and any failed huge allocation (`std::bad_alloc`) aborts
the whole module. The page stops responding and the unsaved scene is lost. A-01 was
reported for number literals. Fuzzing the whole C ABI turned up the same failure
mode in the animation exports and the asset loaders, so all of them are fixed here.

## What was fixed

| # | Input path | Failure before | Fix |
|---|---|---|---|
| 1 | FM Script number literal (`Script.h` lexer/parser) | 400-digit literal → `std::stof` throws `out_of_range` → **trap** | `core/NumberParse.h` (`from_chars`, no throws); compile error *"number literal out of range (largest allowed is about 3.4e38)"* |
| 2 | JSON numbers (`core/JSON.h`) | `1e999` → `std::stod` throws → **trap** | int64 → double → *"Number out of range"*; underflow → 0 |
| 3 | `JSONValue::as_int/as_int64` | `static_cast<int>(1e300)` is UB (x86: INT_MIN) | saturating; NaN → 0 |
| 4 | `JSONValue::dump` of NaN / inf | emitted `nan` / `inf` (invalid JSON); int64 cast UB | emits `null` (same as `JSON.stringify`) |
| 5 | `CVarRegistry::importConfig` (`EngineLoop.h`) | `std::stod` on project-file text | `parseDouble`; bad values skipped |
| 6 | `EditorState::deserialize` (`Editor.h`) | `std::stod` / `std::stoi` | non-throwing; malformed snapshot rejected, state untouched |
| 7 | Animation exports (`web_main.cpp`) | bone index 2³⁰ → `sampleClip` allocates per bone → `std::bad_alloc` → **trap** | bones > 65535 rejected (glTF joints are 16-bit) |
| 8 | JPEG (`ImageLoader.h`) | hand-written decoder: **7 heap-buffer-overflows** under ASan on truncated files; also rejected *every* real JPEG (4:2:0, 4:4:4, grayscale, progressive) | **stb_image v2.34** vendored unmodified in `third_party/stb` (JPEG only) |
| 9 | BMP | `width * 3` signed int overflow (UBSan); `size_t` math wraps on wasm32 | 64-bit math, width > 0, top-down BMPs supported, 16384 px / 2²⁶ px cap |
| 10 | TGA | `65535 × 65535 × 4` overflows wasm32 `size_t` | 64-bit math, same caps, 8-bit grayscale accepted |
| 11 | zlib inflate (PNG) | output limit checked only *between* blocks: a 6.5 KB block → 1 MB+ (unbounded) | limit checked inside the block and for stored blocks; FDICT rejected (old code "skipped" a checksum as if it were a length) |
| 12 | PNG | `expected` size computed in `size_t` (wraps on wasm32); 2²⁸ px budget = 1 GiB RGBA on a 4 GiB address space | 64-bit math; 2²⁶ px budget on 32-bit targets |
| 13 | glTF / GLB (`GLTFLoader.h`) | negative `byteOffset` → **heap-buffer-overflow**; `count` 2·10⁹ → 24 GB allocation → **OOM**; `count` −1 → `std::length_error`; short NORMAL/UV/COLOR accessors over-read; unaligned `reinterpret_cast` reads; GLB chunk length wrap on wasm32 | validated accessor range before allocating (64-bit, stride ≥ element, count bounded by buffer); `memcpy` reads; short attributes dropped; `bufferView.byteOffset` defaults to 0 (spec) |

## Tests added

| Test | What it does | Registered |
|---|---|---|
| `tests/number_parse_test.cpp` | helpers, locale independence, FM Script and JSON overflow, `importConfig`, `deserialize` (81 checks) | CTest + `web_cpp_tests.sh` |
| `tests/editor_fuzz_test.cpp` | `WebEditorHost` command/JSON fuzz | CTest + `web_cpp_tests.sh` |
| `tests/wasm_abi_fuzz_test.cpp` | compiles `web_main.cpp` unchanged and fuzzes every C export (96 commands, 514 node types, NaN/inf/huge args); JPEG, PNG, BMP, TGA and both GLB byte orders as seeds | CTest + `web_cpp_tests.sh` |
| `tests/asset_loader_fuzz_test.cpp` | every case in the table above plus a mutation fuzz of 7 image seeds and 3 glTF seeds | CTest + `web_cpp_tests.sh` |
| `tests/web/e2e_wasm.mjs` | the *built* `fm_editor.wasm`: huge literals, JPEG decode + truncations + header bomb, BMP overflow, bad glTF | e2e |

`tools/ci/web_cpp_tests.sh` now **fails a test on any sanitizer report**. UBSan
`runtime error:` lines used to pass, because UBSan does not change the exit code.
CI runs it with `FM_FUZZ_ITERS=1500`; raise the value locally for a deeper run.

## Evidence

- **Control run.** `asset_loader_fuzz_test` built against the HEAD (`bab8a9b`) loaders
  aborts with 7 × `heap-buffer-overflow` in `loadJPG` (`ImageLoader.h:738-781`), the
  UBSan `ImageLoader.h:137:27 signed integer overflow: 1375731713 * 3`, and an escaped
  `std::length_error` from the glTF path.
- **Same test after the fix:** 43/43 checks pass. 9 seeds × 20,000 inputs per format
  (1.8 M inputs) under ASan + UBSan gave 0 reports. The slowest decode took 11 ms.
- **JPEG accuracy** (mean absolute error vs. the source pixels): 4:2:0 1.75, 4:4:4
  0.93, grayscale 0.40, progressive 2.48. Before the fix, all four were rejected.
- **`web_cpp_tests.sh`** (ASan + UBSan, sanitizer gate on): 19/19, including
  `wasm_abi_fuzz_test` 1465 operations / 0 failures and `editor_fuzz_test` 1500 / 0.
- **Native ABI fuzz:** seeds 20261231 and 1–8 × 6000 → 0 failures.
- **Wasm:** `fm_editor.wasm` 2,621,713 bytes (sha256 `3348f755…`), ABI 5. `e2e_wasm`
  194 passed / 0 failed, up from 188.
- `npm run lint`: 16/0.
- **CMake + Ninja (`-j1`, full configure):** 84/84 build steps for the affected
  targets. The only failures are the 4 known A-13 link errors (`pbr_gbuffer_test`,
  `anim_layers_test`, `godot_core_test`, `project_manager_test`), which existed before
  this change. The new `fm_web_runtime_objs` OBJECT library compiles `web_main.cpp`
  once for the 4 web tests, instead of once per test (that ran out of memory at `-j2`).
- **CTest:** `ctest -R 'number_parse|editor_fuzz|wasm_abi|asset_loader'` 4/4 passed.
- **Relinked tests:** 51 existing test executables were relinked by this change. 50
  pass. `audio_gltf_port_test` passes 74 and fails 3: its stale codec checks at lines
  287, 310 and 354 also fail on `bab8a9b`.
- **Native `web_main.cpp`** built with `g++ -std=c++20` and its own `main()`: exit 0.

## Decisions and open items

- **stb_image** was vendored instead of patching the old decoder. The old decoder
  had no bounds checks and no chroma subsampling support. stb is fuzzed upstream and
  public domain / MIT. Only the JPEG part is compiled (`STBI_ONLY_JPEG`, static, no
  stdio). Licence notice: `THIRD_PARTY_NOTICES.md`, `third_party/stb/LICENSE`.
- **`ComponentStorage::get` (`ecs/Entity.h`) still uses `lookup_.at`.** Its contract
  is "caller checks `has()`". Both fuzzers drive every command with random and stale
  IDs and never reached it. A silent fallback object would hide bugs, so the contract
  stays.
- **New finding (not fixed here; it changes behaviour, not safety):** `loadGLB` reads
  the GLB header and chunk lengths as *big-endian*. The glTF spec says little-endian,
  so real `.glb` exports (Blender, etc.) are rejected. The existing tests build
  big-endian files. To fix: read little-endian, update the three tests and the fuzz
  seed. A multi-primitive mesh also keeps only its last primitive.
- **TGA** is recognised only with the TGA 2.0 footer. That is existing behaviour and
  is unchanged.
