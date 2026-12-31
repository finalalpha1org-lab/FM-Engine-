# FM Engine — Editor UI Wiring & C++/JS Command Parity Audit

Live read-only verification performed on **2026-12-30** across `web-preview/index.html`, `web-preview/js/*.js`, `engine/editor/WebEditor.h`, and `web-preview/js/engine-core.js`.

## 1. HTML Controls & Workspace Attributes

| Check | Total | Unwired / Missing | Status |
|---|---:|---:|---|
| Control IDs (`<button>`, `<select>`, `<input>`) | **83** | **0** | Clean |
| `data-mattab` (`layered`, `materialcraft`, `texturepaint`) | **3** | **0** | Clean |
| `data-qpanel` (quick dock toggles) | **6** | **0** | Clean |
| `data-tool` (transform gizmo modes) | **4** | **0** | Clean |

## 2. `cmd()` Parity: Web JS UI vs. C++ Wasm Host vs. JS Host

Out of **64** unique `cmd("...")` calls issued across `web-preview/js/*.js`:

### Missing from C++ `engine/editor/WebEditor.h` (8 Commands)

| Command | Impact on Real Wasm Host | Action (Phase 1/2) |
|---|---|---|
| `anim.clip_create` | Animation clip creation falls back / no-ops on native Wasm host | Implement in `WebEditor.h` or disable until wired |
| `anim.keyframe` | Keyframing transforms missing in C++ Wasm command router | Implement in `WebEditor.h` |
| `anim.play` | Animation playback toggle missing in C++ Wasm router | Implement in `WebEditor.h` |
| `anim.seek` | Timeline scrubbing missing in C++ Wasm router | Implement in `WebEditor.h` |
| `anim.select` | Active clip selection missing in C++ Wasm router | Implement in `WebEditor.h` |
| `mode.flow` | Flow workspace switch missing in C++ Wasm router | Add `mode.flow` command handler |
| `node.emit_signal` | Manual signal emission missing in C++ Wasm router | Wire to `SignalSystem` or guard cleanly |
| `viewport.toggle_grid` | Grid toggle command missing in C++ Wasm router | Wire to viewport display flag in `WebEditor.h` |

### Missing from JS `web-preview/js/engine-core.js` (1 Real Command)

| Command | Notes |
|---|---|
| `mat.source.set` | Present in `WebEditor.h`; add matching handler in JS host for parity |
| `mode.` / `tool.` | Dynamic prefix concatenations (`"mode." + m`, `"tool." + t`) — false positives in static scan |

## 3. UI Quality Notes for Phase 2/4

- Every Material workspace tab (`FM Layered | MaterialCraft | TextureCraft`) uses the single unified Expand → Minimize (`Escape`) focus bar with zero duplicate inner `Expand` buttons.
- `engine/editor/WebEditor.h` is currently **4,019 lines**; splitting command dispatch into per-domain modules (`scene`, `materials`, `animation`, `scripting`, `layout`) during Phase 1 will make C++/JS parity automatically testable.
