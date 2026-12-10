# Step 07 — Fixed-Timestep EngineLoop / Clock (engine/core)

**Status:** Done

## What was done
- Added `engine/core/EngineLoop.h` (header-only, `fm` namespace): a
  reusable timekeeping core that is independent of any engine body.
  - Delta time and elapsed time measurement (steady clock)
  - Frame counter and shutdown flag (start / tick / stop / shouldRun)
  - Fixed-timestep update loop: time accumulator + max frame time clamp
    (lag spikes cannot run more than maxFrameTime / fixedStep steps at once)
  - Fixed-step callback (`setFixedUpdateCallback`) and fixed-step counter
  - Configurable fixed step (default 1/60 = 60 Hz) and max frame time
    (default 0.25 s)
- Refactored `engine/core/FMEngine.h`: the engine body now owns an
  `fm::EngineLoop` and delegates all timing state and fixed-step logic to
  it. The public API is unchanged, so `main.cpp` needed no changes.

## Verification
- EngineLoop test (temporary, in /tmp): 10 frames at ~25 ms -> 13 fixed
  steps; 500 ms spike tick clamped to exactly 15 fixed steps; callback
  calls match total fixed steps; last fixed delta = 0.0166667 s (1/60);
  delta/elapsed time and stop() behave correctly (exit 0).
- CMake build + demo run: OK — demo output is unchanged after the
  refactor (exit 0).
