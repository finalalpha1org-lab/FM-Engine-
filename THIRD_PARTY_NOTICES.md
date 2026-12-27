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
- **Material Maker** (RodZill4, MIT License, https://github.com/RodZill4/material-maker) — design reference and node graph patterns for procedural material generation.
- **FM Engine Built-in Texture Paint & Material Nodes**: Integrated natively into the editor workspace, providing complete PBR texture painting, brushes, layers, and procedural node graphs for Web and PC platforms without requiring external downloads.

## License Summary
All integrated and referenced open-source components adhere to their respective MIT, Apache 2.0, BSD 3-Clause, or Zlib licenses. Users and developers are free to use, modify, and distribute FM Engine and its compiled standalone `.exe` binaries in accordance with these open-source terms.

All trademarks and copyrights remain the property of their respective owners.

