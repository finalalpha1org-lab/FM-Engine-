# FM Engine

A high-performance game engine built in C++17, porting and extending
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
cmake -B build
cmake --build build
ctest --test-dir build
```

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
