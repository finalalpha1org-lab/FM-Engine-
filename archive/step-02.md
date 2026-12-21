# Step 02 — CMake Build Skeleton & Directory Structure

**Status:** Done

## What was done
- Created the full directory structure from `ARCHITECTURE.md`:
  - `engine/core`, `engine/platform`, `engine/rhi`, `engine/ecs`, `engine/physics`
  - `editor`, `shared`, `archive`
- Added root `CMakeLists.txt` (build skeleton):
  - C++17, Release default, no compiler extensions
  - `FMEngineCore` INTERFACE library exposing `engine/core` as an include dir
    (later modules plug in here as real libraries)
  - `fm_engine_demo` executable from `main.cpp`, linked against `FMEngineCore`
- Moved `FMEngine.h` (engine body) from repo root into `engine/core/` with
  `git mv` so history is preserved; `main.cpp` stays at root as the demo app.

## Verification
- `cmake -S . -B build` — configured OK
- `cmake --build build` — built OK (no warnings)
- `./build/fm_engine_demo` — ran OK (exit 0): engine body with delta time +
  fixed timestep (60 Hz, max frame time clamp) works through the CMake build.
