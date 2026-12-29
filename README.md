# FM Engine

A high-performance game engine built in C++20, porting and extending
techniques from the [Godot Engine](https://godotengine.org) (MIT-licensed).

## Overview

FM Engine is a modular, cross-platform game engine featuring:

- **Core**: Math, memory, job system, logging, engine loop
- **ECS**: Entities, scenes, transforms, animators
- **Animation**: Animation clips, blending, skinning, tweening
- **Rendering**: Deferred renderer, PBR materials, compute shaders,
  image-based lighting (IBL), terrain, particle systems, sprites,
  shadows, post-processing
- **Physics**: 3D rigid body dynamics (SAT + GJK/EPA), 2D physics
  (SAT + sequential impulses), character controller, joints,
  3D colliders (sphere, box, capsule, cylinder, convex hull,
  concave polygon/trimesh, heightmap), 2D shapes
  (circle, rectangle, capsule, segment, convex/concave polygon)
- **Audio**: Audio playback, WAV loading
- **Scripting**: Flow-based scripting, native scripting
- **Editor**: Scene, hierarchy, material, physics, script inspectors
- **Platform**: Window, input, file system, image processing
- **RHI**: Abstract rendering interface with Null, OpenGL, Vulkan,
  and WebGPU backends

## Project Structure

```
engine/
  core/         Math, memory, job system, logging, engine loop, Image
  ecs/          Entity, scene, transform, camera, animator
  animation/    Animation clips, blender, skinning, Tween
  rendering/    Deferred renderer, PBR, IBL, terrain, particles,
                Camera2D, post-processing, shadow maps
  physics/      Physics (3D), Physics2D, Area2D, character, joints
  audio/        Audio engine, WAV loader
  scripting/    Flow scripting, native scripting
  platform/     Window, input, InputMap, file system
  editor/       Scene/hierarchy/material/physics/script inspectors
  asset/        Asset streaming, world streaming
  rhi/          Rendering abstraction (Null/OpenGL/Vulkan/WebGPU)
tests/          Standalone test suite (ASan/UBSan verified)
```

## Building

```bash
git submodule update --init --depth 1   # third_party: MaterialCraft, TextureCraft, craft-fonts, webview
cmake -B build
cmake --build build
ctest --test-dir build
```

C++20 (`CMAKE_CXX_STANDARD 20`) with GCC 11+, Clang 14+, MSVC 2022 or AppleClang 15+.

The test suite is verified with AddressSanitizer and UndefinedBehaviorSanitizer.

## Web Editor Preview

A Godot-style editor (Project Manager → Editor → Run) driven entirely by the
C++ engine compiled to WebAssembly. Build the Wasm module, then serve
`web-preview/` over HTTP:

```bash
pip install ziglang==0.14.1        # or activate emsdk and set FM_WASM_TOOLCHAIN=emcc
web-preview/build-wasm.sh          # -> web-preview/wasm/fm_editor.wasm
python3 -m http.server 8000 --directory web-preview
```

Open `http://localhost:8000`. Scene editing, undo/redo, `.fm` save/load,
physics and FM Script all run in C++. There is no JavaScript fallback: if the
Wasm module is missing or fails validation the page shows the error. See
[docs/WEB_EDITOR.md](docs/WEB_EDITOR.md).

### Texture Paint / Material Nodes (the real TextureCraft + MaterialCraft)

**Materials → Texture Paint** runs **TextureCraft 0.7.4** and **Materials → Material Nodes** runs
**MaterialCraft 0.5.0** inside the editor: the projects' official, unmodified web builds
(MIT OR Apache-2.0), committed in `web-preview/craft/` — nothing to download. They need a browser
with WebGPU (current Chrome / Edge / Safari) or at least WebGL2.

Exports made in the apps (File → Export…) are written into the project
(`res://textures/texturecraft/`, `res://materials/materialcraft/`) and, with **Apply maps to
material** on, turned into an FM material that is applied to the selected mesh: the export zip
or single maps are sorted into texture sets and PBR channels by name (`Name_BaseColor.png`,
`Name_Normal.png`/`NormalDX`, `Name_Roughness`, `Name_Metallic`, `Name_AO`, `Name_Height`,
`Name_Emissive`, `Name_Opacity`, packed `ORM` / `OcclusionRoughnessMetallic`, Unity `MaskMap`).
The material keeps the file links (`mat.source.set`) and reloads the maps when the project opens
(`web-preview/js/craft-material-link.js`).

```bash
tools/setup-craft.sh            # app sources in third_party/ (submodules) + web build check
tools/setup-craft.sh --native   # also compile the PC apps (Rust/cargo); log: build/craft-build.log
tools/verify-craft-web.sh       # committed web builds == official release zips, byte for byte
```

## Desktop Suite (fm_editor + MaterialCraft + TextureCraft)

`fm_editor` is the desktop editor: a native window (webview/webview, MIT) showing the editor
above, served from disk on 127.0.0.1 by a small C++20 host (`desktop/`). Texture Paint / Material
Nodes run the apps inside the window as above; **Open PC app** in their bar starts the
**MaterialCraft** and **TextureCraft** PC apps that ship in the same folder, built from
their pinned stable sources in `third_party/` (git submodules, MIT OR Apache-2.0) — nothing is
downloaded at run time:

```
FM-Engine/
  fm_editor(.exe)      start here
  fm_engine(.exe)      engine runtime
  editor/              editor UI + C++ engine (Wasm)
  templates/           game export: windows/ linux/ macos/ fm_player, android/, ios/
  MaterialCraft/       materialcraft(.exe) + materialcraft-cli(.exe)   v0.5.0
  TextureCraft/        texturecraft(.exe)  + texturecraft-cli(.exe)    v0.7.4
```

One click starts the real app with `--control <port>` and a per-launch token, so FM can drive
it over its own JSON-lines control channel; project files are handed over through
`Documents/FM Engine/Craft/<App>/`, and files saved there are imported back into the project.
TextureCraft cooks MaterialCraft materials with the bundled `materialcraft-cli`.

Build it locally (needs Rust stable and, on Linux, `libwebkit2gtk-4.1-dev`):

```bash
tools/build-craft-apps.sh dist/FM-Engine          # cargo build --release --locked, both apps
cmake -B build && cmake --build build --target fm_editor
```

GitHub Actions → **FM Engine Suite (desktop .exe)** builds the whole folder for Windows (.zip
with `fm_editor.exe`), Linux and macOS and attaches it to releases.

## Game Export (Web, Windows, Linux, macOS, Android, iOS)

**Project → Export Game** (Ctrl+E) exports the open project. Every export ships the same runtime:
the FM game player (`web-preview/player.html` + `js/player.js`) running **the C++ engine compiled
to WebAssembly** (`wasm/fm_engine.js`, the module the editor uses) on the exported project
(`game/project.fm`, plus `game/fmgame.json`). Only the host differs:

| Platform | Output | Host (open source / system) |
|---|---|---|
| Web / HTML5 | `<Game>_web.zip` (index.html at the root: itch.io, any static host) | the browser |
| Windows | `<Game>.exe` + `data/` | `fm_player` template, webview/webview (MIT) → WebView2 |
| Linux | `<Game>` + `data/` | `fm_player`, webview → WebKitGTK 4.1 |
| macOS | `<Game>.app` (Apple silicon + Intel, ad-hoc signed on a Mac) | `fm_player`, webview → WKWebView |
| Android | Gradle project + `<Game>.apk` | `export/android` (system WebView; Gradle + Android SDK + JDK 17 build it) |
| iOS / iPadOS | CMake/Xcode project + `.app` (Simulator) or signed `.ipa` | `export/ios` (WKWebView; Xcode builds it on a Mac) |

The web build is assembled in the editor itself (also on GitHub Pages). Native builds run through
`fm_editor` (`desktop/GameExporter.h`), which ships the templates in `templates/` and drives the
platform toolchains — from the Export dialog or the command line:

```bash
fm_editor --export windows --project MyGame.fm --name "My Game"           # -> Documents/FM Engine/Exports/My-Game-windows/
fm_editor --export android --project MyGame.fm --app-id com.studio.mygame  # Gradle project + debug APK (or --keystore ...)
fm_editor --export ios --project MyGame.fm --ios-sdk iphoneos --ios-team ABCDE12345   # on a Mac with Xcode
```

GitHub Actions → **Game Export** exports one sample game for all six platforms and *runs* each
export — in a real window on Windows / Linux (Xvfb) / macOS, on an Android emulator and on an iOS
Simulator — and requires the game to report that its main scene is playing, frames are rendered
and physics moved the ball (`tools/ci/check_player_report.py`). iPhone device builds and Play
Store releases need your own Apple team / Android keystore; consoles are not exported (their SDKs
are under NDA).

## Licensing

### Godot-Derived Code (MIT)

Code ported from the Godot Engine is released under the **MIT License**
(see [LICENSE](LICENSE)). This includes:

- `engine/animation/Tween.h` — from Godot's `core/tween.h`
- `engine/rendering/Camera2D.h` — from Godot's `scene/2d/camera_2d.h`
- `engine/physics/Area2D.h` — from Godot's `scene/2d/area_2d.h`
- `engine/core/Image.h` — from Godot's `core/io/image.h`
- `engine/platform/InputMap.h` — from Godot's `scene/input/input_map.h`
- `engine/physics/Physics.h` / `Physics2D.h` — physics algorithms
  derived from Godot's `godot_physics_2d` / `godot_physics_3d`
  (which derive from Chipmunk2D, also MIT-licensed)

**Attribution**: The Godot Engine copyright notice must be preserved in
all distributions of this software. The [LICENSE](LICENSE) file contains
the full MIT text with both Godot and FM Engine copyright notices.

### FM Engine Original Code

Original FM Engine code (not derived from Godot) is available under
a **dual license**:

1. **FM Engine Commercial License** — for commercial use, game
   development, and selling games built with this engine. Contact the
   copyright holder for a commercial license agreement.

2. **MIT License** — for non-commercial use, education, and research.
   The same MIT terms as above apply.

**What this means for developers:**

- You can use FM Engine for free for non-commercial projects (hobby,
  education, open-source games).
- To sell games or use the engine commercially, obtain a commercial
  license.
- Godot-derived code is always available under MIT — you may use,
  modify, and redistribute it freely, with attribution.
- No copyleft obligations: unlike GPL-licensed engines, FM Engine does
  not require you to open-source your game code.

### Third-Party Dependencies

- **Chipmunk2D** (MIT) — physics algorithms used in 2D physics
- **Godot Engine** (MIT) — source of many ported algorithms and systems

## Roadmap

See [ROADMAP.md](ROADMAP.md) for the step-by-step development plan.

## Architecture

See [ARCHITECTURE.md](ARCHITECTURE.md) for design principles and
[GOAL.md](GOAL.md) for the project's vision.
