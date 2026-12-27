# Third-Party Notices

This repository and its web editor include or reference the following open-source projects:

## Web Editor Runtime & Build Dependencies (npm)

- **Three.js** (`three`) — MIT License — https://github.com/mrdoob/three.js
- **Babylon.js** (`@babylonjs/core`) — Apache License 2.0 — https://github.com/BabylonJS/Babylon.js
- **Jolt Physics (WASM)** (`jolt-physics`) — MIT License — https://github.com/jrouwe/JoltPhysics
- **Rapier 3D (WASM)** (`@dimforge/rapier3d-compat`) — Apache License 2.0 — https://github.com/dimforge/rapier.js
- **CodeMirror 6** (`@codemirror/*`, `@lezer/highlight`) — MIT License — https://github.com/codemirror/dev
- **Express** (`express`) — MIT License — https://github.com/expressjs/express
- **esbuild** (`esbuild`) — MIT License — https://github.com/evanw/esbuild

## Native C++ Engine Third-Party Headers & Referenced Patterns

- **WebGPU Headers** (`webgpu-headers`) — BSD 3-Clause License — https://github.com/webgpu-native/webgpu-headers
- **Godot Engine** (architectural & editor UX patterns, referenced) — MIT License — https://github.com/godotengine/godot
- **tinygltf** (referenced glTF loader conventions) — MIT License — https://github.com/syoyo/tinygltf
- **stb** (referenced image decoding conventions) — MIT License / Public Domain — https://github.com/nothings/stb
- **OpenAL / Audio concepts** (referenced spatial audio concepts) — MIT / LGPL patterns

## Built-in Material Tools (embedded, fetched at deploy time — not committed)

`tools/fetch-craft-web.sh` downloads the official prebuilt web releases (pinned version +
GitHub-published SHA-256) into `web-preview/craft/<app>/`, together with each project's
`LICENSE-MIT`, `LICENSE-APACHE`, `NOTICE` and `ATTRIBUTION.md`. The FM editor embeds them
unmodified in the Materials workspace (same-origin iframe; exports are routed into the
project file system).

- **TextureCraft** 0.7.4 — MIT License OR Apache License 2.0 (at your option) —
  Copyright (c) 2026 ArtCraft Team and the TextureCraft contributors —
  https://github.com/storytold/texturecraft. Bundled third-party material is listed in its
  `NOTICE` / `ATTRIBUTION.md` (e.g. Poly Haven "Studio Small 09" HDR, CC0-1.0).
- **MaterialCraft** 0.5.0 — MIT License OR Apache License 2.0 (at your option) —
  Copyright (c) 2026 ArtCraft Team and the MaterialCraft contributors —
  https://github.com/storytold/materialcraft. Third-party material: see its `NOTICE` /
  `ATTRIBUTION.md`.
- **Built-in engines (source builds).** `tools/build-craft-bridge.sh` compiles FM's own bridge
  crates (`tools/materialcraft-bridge`, `tools/texturecraft-bridge`, MIT OR Apache-2.0, written
  for FM Engine) *inside* the MaterialCraft v0.5.0 (`c913d46dd0d0`) and TextureCraft v0.7.4
  (`a9bcffc905db`) workspaces. This links their unmodified headless engine crates
  (`materialcraft-engine`, `texturecraft-engine` and dependencies) into
  `web-preview/wasm/<app>/fm_<app>_bg.wasm` (web editor Node Graph / TextureCraft stack) and
  `build/<app>-bridge/libfm_<app>_bridge.a` (native, `-DFM_WITH_MATERIALCRAFT=ON`). The build
  copies each project's `LICENSE*`, `NOTICE` and `ATTRIBUTION.md` next to the wasm. The
  licences of their Rust dependencies are the ones recorded in each project's `Cargo.lock` /
  `NOTICE` (the same set their own web releases ship).
- The ArtCraft name, wordmark and logos are trademarks of the ArtCraft Team and are **not**
  covered by the licences above; FM Engine uses the product names only to identify the
  embedded tools and ships none of their logos.
- **Material Maker** (RodZill4, MIT, https://github.com/RodZill4/material-maker) — design
  reference only for the C++ layered material / node concepts in
  `engine/material/LayeredMaterial.h` and `engine/rendering/MaterialNodes.h`; no code copied.

## Vendored sources (git submodules in `third_party/`, compiled into the desktop suite)

| Path | Project | Pin | Licence |
|---|---|---|---|
| `third_party/materialcraft` | MaterialCraft (ArtCraft Team) | v0.5.0 `c913d46dd0d0` | MIT OR Apache-2.0 (+ `NOTICE`, `ATTRIBUTION.md`) |
| `third_party/texturecraft` | TextureCraft (ArtCraft Team) | v0.7.4 `a9bcffc905db` | MIT OR Apache-2.0 (+ `NOTICE`, `ATTRIBUTION.md`) |
| `third_party/craft-fonts` | craft-fonts (fonts the two UIs embed) | `c1db6d1a8ed7` | SIL Open Font License 1.1 per family (`fonts/*/OFL.txt`) |
| `third_party/webview` | webview/webview (fm_editor's window) | 0.12.0 `3ab4b5d72243` | MIT (Copyright (c) 2017 Serge Zaitsev, (c) 2022 Steffen André Langnes) |

- `tools/build-craft-apps.sh` builds the unmodified MaterialCraft / TextureCraft desktop apps and
  CLIs (`cargo build --release --locked`, their own `Cargo.lock`) into `MaterialCraft/` and
  `TextureCraft/` beside `fm_editor`. Each folder's `docs/` carries the project's `README.md`,
  `LICENSE-MIT`, `LICENSE-APACHE`, `NOTICE`, `ATTRIBUTION.md`, the `OFL-<family>.txt` font notices
  and `SOURCE.txt` (repository + commit). The Rust dependencies' licences are those recorded in
  each project's `Cargo.lock` / `NOTICE` — the same set the official releases ship.
- On Windows `fm_editor` uses the Microsoft Edge WebView2 Runtime installed with Windows; the
  WebView2 SDK headers (`Microsoft.Web.WebView2` NuGet package 1.0.1150.38, under the licence shipped in that package) are used at build
  time only, through webview's CMake.
- FM Engine starts the craft apps as separate programs and talks to them only through their
  documented command line and `--control` JSON-lines interface; their code is not modified.

All trademarks and copyrights remain the property of their respective owners.
