# Step 08 — Window Interface (engine/platform)

**Status:** Done
**Phase:** 2 — Platform & Windowing Abstraction

## What was done
- Added `engine/platform/Window.h`: an abstract `fm::Window` interface
  defining the window lifecycle hooks:
  - `create(width, height, title)` — create + show, returns success
  - `destroy()` — destroy and release backend resources
  - `isOpen()` — window still open?
  - `pollEvents()` — process pending OS events (input, resize, close)
  - `getWidth()` / `getHeight()` — current size in pixels
- The engine talks to windows only through this interface; concrete
  backends (native PC, Web, ...) will implement it later. No backend
  dependency is introduced by this step.
- Exposed `engine/platform` as an include directory in `CMakeLists.txt`
  (added alongside `engine/core` on `FMEngineCore`).

## Verification
- Window test (temporary, in /tmp): a `FakeWindow` backend implements the
  interface; create(800, 600) succeeds, isOpen/size/pollEvents/destroy
  behave correctly (exit 0).
- CMake configure + build + demo run: OK (no regression).
