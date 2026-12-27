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
- **Material Maker** (`RodZill4/material-maker`, MIT License, https://github.com/RodZill4/material-maker) — design reference and node graph UX patterns for procedural material generation.
- **Native Desktop & Web Engines**: `engine/material/TexturePaintEngine.h`, `engine/material/MaterialGraphEngine.h`, and `engine/material/LayeredMaterial.h` power the native C++ engine, while `web-preview/js/craft-host.js` and `web-preview/js/material-graph-engine.js` power the matching zero-download Web editor.

## License Summary
All integrated and referenced open-source components adhere to their respective MIT, Apache 2.0, BSD 3-Clause, or Zlib licenses. Users and developers are free to use, modify, and distribute FM Engine and its compiled standalone `.exe` binaries in accordance with these open-source terms.

All trademarks and copyrights remain the property of their respective owners.

