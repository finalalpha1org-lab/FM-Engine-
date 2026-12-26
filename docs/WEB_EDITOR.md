# FM Engine — Web Editor (C++ → WebAssembly)

The browser editor in `web-preview/` is a Godot-style editor whose **entire
state and logic run in C++** (`engine/editor/WebEditor.h`) compiled to one
WebAssembly module. The JavaScript only draws buffers that C++ fills and
forwards input. There is no JS editor model, no mock data and no fallback:
if the module fails to load, or traps while running, the page shows the error
and stops.

```
Project Manager ──► Editor (2D · 3D · Script · Game) ──► Run (F5 / F6)
      │                       │
 IndexedDB: .fm bytes   fm::web::WebEditorHost  ◄── web_main.cpp (C ABI)
 produced by C++        Scene · HierarchyEditor · Viewport · Gizmo
                        EditorSession (Studio) · PhysicsWorld · ScriptInterpreter
```

## Files

| Path | Role |
|---|---|
| `engine/editor/WebEditor.h` | `fm::web::WebEditorHost`: commands, snapshot JSON, `.fm` files, render buffers, gizmo/picking, play mode (physics + FM Script + signals) |
| `engine/rendering/PrimitiveMeshes.{h,cpp}` | Unit meshes drawn by the renderer: box, sphere, cylinder, plane, torus, quad (ids 0–5) |
| `web_main.cpp` | Thin `extern "C"` ABI over one host (`fm_editor_*`), plus the legacy `fm_engine_*` exports (now backed by the host) |
| `web-preview/build-wasm.sh` | Builds `web-preview/wasm/fm_editor.wasm` with zig (primary) or emcc (`FM_WASM_TOOLCHAIN=emcc`) and checks the exports |
| `web-preview/wasi/` | `fm_wasi_compat.h` (single-threaded mutex shim), `fm_wasi_runtime.cpp` (zig only: `__cxa_*` stubs that trap) |
| `web-preview/js/wasm.js` | Strict loader: minimal WASI imports, import/export/layout validation, `FMEditor` API |
| `web-preview/js/renderer.js` | WebGL2 renderer; the buffer layouts are documented at the top of the file |
| `web-preview/js/main.js` | UI: Project Manager, docks, inspector, script editor, dialogs, input |
| `tests/web_editor_test.cpp` | Native C++ test of the host (ASan/UBSan) |
| `tests/web/e2e_wasm.mjs` | Node test of the built module through the real loader |
| `tests/web/ui_smoke.cjs` | jsdom test of the real page against the real module |

## Build, run, test

```bash
pip install ziglang==0.14.1          # or: eval "$(emsdk env)" + FM_WASM_TOOLCHAIN=emcc
web-preview/build-wasm.sh            # -> web-preview/wasm/fm_editor.wasm (~1 MB, stripped)
cd web-preview && python3 -m http.server 8080 --bind 0.0.0.0

node tests/web/e2e_wasm.mjs
npm install --no-save jsdom@24 fake-indexeddb@6 && node tests/web/ui_smoke.cjs
```

`--debug` builds `-O0 -g` without stripping. CI (`.github/workflows/web-preview.yml`)
runs the native host test and `tests/json_test.cpp`, builds with zig, runs both JS tests, and deploys
`index.html`, `js/` and `wasm/fm_editor.wasm` to Pages. An emcc build runs as a
non-blocking job.

## C ABI (web_main.cpp)

Strings are UTF-8 `(ptr, len)`. Inputs go into `fm_alloc`'d memory. Functions
that return a length leave their result at `fm_out_ptr()` until the next
string-returning call.

| Export | Meaning |
|---|---|
| `fm_alloc(n)`, `fm_free(p)`, `fm_out_ptr()`, `fm_out_len()` | memory + result buffer |
| `fm_editor_command(id, idLen, args, argsLen)` | run a command → JSON `{ok, error?, …}` |
| `fm_editor_snapshot()` / `fm_editor_state_version()` | full UI state JSON / change counter |
| `fm_editor_palette()` / `fm_editor_drain_log()` | command list / new log lines `[{seq,level,source,text}]` |
| `fm_editor_project_new/export/import`, `fm_editor_scene_export/import` | `.fm` containers (import returns 0 + error text on failure) |
| `fm_editor_tick(dt)`, `fm_editor_pointer(kind,x,y,button,mods)`, `fm_editor_wheel`, `fm_editor_key(code, down)` | frame + input (kind 0 down / 1 move / 2 up; mods bit 0 shift, 1 ctrl, 2 alt, 3 meta) |
| `fm_editor_render(w,h)` + `*_ptr` / `*_count` | fill the render buffers |
| `fm_editor_layout()` | `{"camera":64,"draw":24,"line":7}`; the loader refuses a mismatch |
| `fm_editor_mesh_*` | mesh library (interleaved position+normal, uint32 indices) |
| `fm_engine_*` (17) | legacy preview ABI, now operating on the editor host |

## Commands

`scene.new/open/save/save_as/close/create_root` ·
`node.create/delete/rename/reparent/duplicate/select/set_transform/set_property/add_group/remove_group/connect/disconnect` ·
`edit.undo/redo/history_goto{index}` · `mode.2d/3d/script/game` ·
`tool.select/move/rotate/scale/local_space/snap` · `view.align{axis}/ortho/focus` ·
`game.play/play_current/pause/step/stop` · `script.compile/save_file` ·
`project.set{key,value}/rename` · `fs.write{path,text|base64}/delete/rename/mkdir/select` · `fs.read{path}` (side-effect free, returns `text`) ·
`panel.toggle{name,visible?}`. Studio palette ids (`viewport.toggle_grid`, …)
are forwarded to `EditorSession`. Bad arguments, unknown ids and edits made
while the game runs return `ok:false` with a reason, which is also logged.

## `.fm` files

A 20-byte header: 8-byte magic (`FMSCENE\0` or `FMPROJ\0\0`), then
little-endian `u32 version = 1`, `u32 payload length` and `u32 CRC-32` (zlib
polynomial). The JSON payload follows (`fm-scene` / `fm-project`). Importing
rejects a bad magic, truncation, a CRC mismatch, or a project file opened as a
scene, each with a specific error. A project holds its settings, every
`res://` file (binary files as base64), and the open scene.

## Runtime (Play)

On Play the host snapshots the scene and builds a `PhysicsWorld` from
StaticBody3D/RigidBody3D nodes; gravity and tick rate come from Project
Settings. Each node script gets its own `ScriptInterpreter`:
- Top-level statements run once at start (like `_ready`).
- `update(dt)` runs every frame.
- Natives: `translate`, `rotate`, `set_velocity`, `impulse`, `pos_x/y/z`, `time`, `key`, `emit`.
- Signals: `ready`, plus `body_entered` / `body_exited` from `PhysicsWorld::onContact`
  (diffed per step, so sleeping pairs stay "in contact"). Signals call the
  connected method on the target node's script.

Runtime errors are logged as `Node:line: message`, and that script stops.
Stop restores the edit-time scene exactly; nodes created by scripts are removed.

## FM Script parser change

`Parser` (engine/scripting/Script.h) used to accept a missing `end`, a
missing `)` and unparsable statements inside blocks without any error. The
editor would have shown such scripts as valid. These now report errors with
line numbers ("missing 'end' for func 'f' opened at line 1",
"expected statement, got wibble"). `scripting_class_switch_for_test`
contained `return item getValue`, which used to compile silently to
`return item;`. FM Script has no method-call syntax, so the test now uses
valid code and checks that the old form is reported.

## JSON number output (shared/Json.h)

`serializeJson` used to write every number with 6 significant digits, so
1234567.25 became `1.23457e+06` and ids/hashes above 10^6 were corrupted on
save. It now writes integers up to 2^53 exactly, writes other doubles with the
shortest exactly-round-tripping text, and writes fractions that are exactly
floats with the shortest text that reads back as the same float (`0.1f` stays
`0.1`). `\u` escapes (incl. surrogate pairs) are decoded and control
characters escaped. Covered by `tests/json_test.cpp` (37 checks, 60k
randomized round trips); all 35 tests that use Json.h pass.

## Portrait screens

The editor is landscape only: `@media (orientation: portrait)` covers the UI
with a "rotate your device" hint (the engine keeps running underneath).

## Known limitations

- Exceptions are not supported in the zig Wasm build. A C++ `throw` traps;
  the page then shows the error and stops.
- Single-threaded: nothing in the editor path uses threads (the mutex
  shim makes locks no-ops).
- Signals: only the listed node signals exist. Script methods are called
  with no arguments.
- The emcc path is built and end-to-end tested in CI (non-blocking job);
  emcc is not available in the development sandbox. Besides WASI, an emcc
  build imports `env.emscripten_notify_memory_growth` and `env._tzset_js`;
  the loader implements the latter as UTC, matching the zig/WASI build.
