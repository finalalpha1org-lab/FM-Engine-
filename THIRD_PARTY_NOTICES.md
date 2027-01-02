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
- **stb_image** v2.34 (vendored, unmodified: `third_party/stb/stb_image.h`, commit `21866938dc82`) — Public Domain (Unlicense) OR MIT License, at your option — Copyright (c) 2017 Sean Barrett — https://github.com/nothings/stb. Compiled into the engine and `fm_editor.wasm` as the JPEG decoder (`engine/asset/ImageLoader.h`); full text in `third_party/stb/LICENSE`.
- **stb_vorbis** v1.25 (vendored, unmodified: `third_party/stb/stb_vorbis.c`, commit `21866938dc82`). Public Domain (Unlicense) OR MIT License, at your option. Copyright (c) 2017 Sean Barrett. https://github.com/nothings/stb. It is the Ogg Vorbis decoder of `fm::AudioDecoder`, compiled only in `engine/audio/AudioCodecs.cpp`.
- **dr_mp3** v0.7.4 and **dr_flac** v0.13.4 (vendored: `third_party/dr_libs/`, tags `mp3-0.7.4` and `flac-0.13.4`). Public Domain (Unlicense) OR MIT No Attribution, at your option. Copyright 2020 David Reid. https://github.com/mackron/dr_libs. They are the MP3 and FLAC decoders of `fm::AudioDecoder`, compiled only in `engine/audio/AudioCodecs.cpp`. `dr_mp3.h` is unmodified. `dr_flac.h` carries one FM change: the signed-overflow fix from PR mackron/dr_libs#360, kept verbatim as `third_party/dr_libs/fm-pr360-prediction-overflow.diff` and documented in `third_party/dr_libs/README.md`. Full licence text: `third_party/dr_libs/LICENSE`.
- **OpenAL / Audio concepts** (referenced spatial audio concepts) — MIT / LGPL patterns

## Built-in Material Tools (Direct C++20 & Web JS Source Ports — Zero Runtime Downloads)

FM Engine includes built-in **Texture Paint** and **Material Nodes** tools directly inside the Materials workspace (zero iframes, zero runtime downloads, instant open). Core algorithms are translated directly into `engine/material/` (C++20) and `web-preview/js/` (JavaScript) under their permissive dual licenses:

- **TextureCraft** (`storytold/texturecraft`) — MIT License OR Apache License 2.0 (at your option) —
  Copyright (c) 2026 ArtCraft Team and the TextureCraft contributors —
  https://github.com/storytold/texturecraft.
  Ported algorithms: 32 blend modes & W3C luminance/soft-light (`crates/core/src/blend.rs`),
  7 procedural `BrushAlpha` shapes & falloff (`crates/paint/src/brush.rs`), all 17 brush presets
  (`crates/paint/src/presets.rs`), and exact `HistogramScan` math & edge guards (`crates/compose/src/histogram_scan.rs`).
- **MaterialCraft** (`storytold/materialcraft`) — MIT License OR Apache License 2.0 (at your option) —
  Copyright (c) 2026 ArtCraft Team and the MaterialCraft contributors —
  https://github.com/storytold/materialcraft.
  Ported algorithms: OpenGL/DirectX backward-difference `NormalFromHeight` (`crates/nodes/src/atomic/normal.rs`),
  4-neighbor Laplacian `Sharpen` (`crates/nodes/src/atomic/sharpen.rs`), directional relief `Emboss`
  (`crates/nodes/src/atomic/emboss.rs`), and content-addressed LRU DAG cook caching (25 node types).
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
- **Material Maker** (`RodZill4/material-maker`, MIT License, https://github.com/RodZill4/material-maker) — design reference and node graph UX patterns for procedural material generation.
- **Native Desktop & Web Engines**: `engine/material/TexturePaintEngine.h`, `engine/material/MaterialGraphEngine.h`, and `engine/material/LayeredMaterial.h` power the native C++ engine, while `web-preview/js/craft-host.js` and `web-preview/js/material-graph-engine.js` power the matching zero-download Web editor.

## Vendored sources (git submodules in `third_party/`, compiled into the desktop suite)

| Path | Project | Pin | Licence |
|---|---|---|---|
| `third_party/materialcraft` | MaterialCraft (ArtCraft Team) | v0.5.0 `c913d46dd0d0` | MIT OR Apache-2.0 (+ `NOTICE`, `ATTRIBUTION.md`) |
| `third_party/texturecraft` | TextureCraft (ArtCraft Team) | v0.7.4 `a9bcffc905db` | MIT OR Apache-2.0 (+ `NOTICE`, `ATTRIBUTION.md`) |
| `third_party/craft-fonts` | craft-fonts (fonts the two UIs embed) | `c1db6d1a8ed7` | SIL Open Font License 1.1 per family (`fonts/*/OFL.txt`) |
| `third_party/webview` | webview/webview (fm_editor's window) | 0.12.0 `3ab4b5d72243` | MIT (Copyright (c) 2017 Serge Zaitsev, (c) 2022 Steffen André Langnes) |


### Vendored source (copied into the repository, compiled into the engine)

| Path | Project | Version | Licence |
|---|---|---|---|
| `third_party/Jolt` | Jolt Physics (Jorrit Rouwe), `Jolt/` directory of the release | v5.7.0 (tarball sha256 `9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc`) | MIT — Copyright 2021 Jorrit Rouwe (`third_party/Jolt/LICENSE`) |

- Jolt is the optional `"jolt"` backend of FM's physics API (`engine/physics/api/`,
  `engine/physics/Backends/JoltPhysicsBackend.cpp`). It is compiled when `FM_ENABLE_JOLT` is on
  (default: CMake option, `web-preview/build-wasm.sh`, `tools/ci/web_cpp_tests.sh`). With it off,
  no Jolt code is built or shipped.
- FM changes to the upstream files: `Jolt/Core/Core.h` also selects `JPH_PLATFORM_WASM` for
  `__wasi__` (marked `// FM Engine: WASI`). The single-threaded WASI shims are FM's own headers
  in `web-preview/wasi/`, force-included only for the Wasm build. `Jolt/Compute/{DX12,VK,MTL}` and
  `Jolt/Renderer` are vendored but not compiled.
- Any binary that contains Jolt (the web editor module and Jolt-enabled desktop builds) must carry
  the MIT notice in `third_party/Jolt/LICENSE`.

- `tools/build-craft-apps.sh` builds the unmodified MaterialCraft / TextureCraft desktop apps and
  CLIs (`cargo build --release --locked`, their own `Cargo.lock`) into `MaterialCraft/` and
  `TextureCraft/` beside `fm_editor`. Each folder's `docs/` carries the project's `README.md`,
  `LICENSE-MIT`, `LICENSE-APACHE`, `NOTICE`, `ATTRIBUTION.md`, the `OFL-<family>.txt` font notices
  and `SOURCE.txt` (repository + commit). The Rust dependencies' licences are those recorded in
  each project's `Cargo.lock` / `NOTICE` — the same set the official releases ship.
- The **Texture Paint / Material Nodes** tabs (`web-preview/js/craft-apps.js`, browser and fm_editor)
  embed the projects' official, unmodified web builds — TextureCraft 0.7.4 and MaterialCraft 0.5.0
  (MIT OR Apache-2.0) — committed in `web-preview/craft/` with everything the release zips carry
  (`LICENSE-MIT`, `LICENSE-APACHE`, `NOTICE`, `ATTRIBUTION.md`, the `OFL-*.txt` font licences and
  MaterialCraft's `sbs/resources/` licences: GUST font licence, LPPL-1.3c, blue-noise, Hosek-Wilkie,
  Nick Rose). `tools/verify-craft-web.sh` (run in CI) checks them byte for byte against the GitHub
  release zips pinned by SHA-256 in `tools/fetch-craft-web.sh`. The ArtCraft names and logos are
  trademarks of their owners and are not licensed by these terms.
- On Windows `fm_editor` uses the Microsoft Edge WebView2 Runtime installed with Windows; the
  WebView2 SDK headers (`Microsoft.Web.WebView2` NuGet package 1.0.1150.38, under the licence shipped in that package) are used at build
  time only, through webview's CMake.
- **Game export** (`desktop/GameExporter.h`, `templates/`): exported desktop games are `fm_player`
  (FM Engine code + webview/webview, MIT — its licence is copied into every export's `licenses/`)
  plus the game bundle (FM Engine's player + engine). The Android template (`export/android`) uses
  only the Android SDK / Android Gradle Plugin (Apache-2.0) at build time and the system WebView at
  run time; the iOS template (`export/ios`) uses Apple's UIKit / WebKit frameworks. No third-party
  code is compiled into exported mobile games. CI-only tools: reactivecircus/android-emulator-runner
  (Apache-2.0), gradle/actions (MIT), actions/setup-java (MIT).
- FM Engine starts the craft apps as separate programs and talks to them only through their
  documented command line and `--control` JSON-lines interface; their code is not modified.

## License Summary
All integrated and referenced open-source components adhere to their respective MIT, MIT-0 / Unlicense (dr_libs, stb), Apache 2.0, BSD 3-Clause, Zlib or (fonts) SIL Open Font License 1.1 licenses. Users and developers are free to use, modify, and distribute FM Engine and its compiled standalone `.exe` binaries in accordance with these open-source terms.

All trademarks and copyrights remain the property of their respective owners.

