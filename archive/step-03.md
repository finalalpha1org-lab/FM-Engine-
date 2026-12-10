# Step 03 — Logger (engine/core)

**Status:** Done

## What was done
- Added `engine/core/Logger.h` (header-only, in the core layer):
  - `LogLevel` enum with 5 severities: `Trace`, `Info`, `Warn`, `Error`, `Fatal`.
  - `log(level, message)` — prints `[LEVEL] message` to the console.
  - `logf(level, format, args...)` — same, but replaces each `{}` in the
    format string with the given arguments (C++17-compatible formatting).
  - `setLevel(level)` / `level()` — minimum-level filtering; the default
    level is `Info`, so `Trace` messages are hidden unless raised.
- Wired the engine body (`engine/core/FMEngine.h`) to the Logger: its private
  `log()` now prints through `Logger` as `[INFO] [FM Engine] ...` instead of
  raw `std::cout`.

## Verification
- `cmake --build build` — rebuilt OK (no warnings), demo still runs (exit 0).
- Logger test (temporary, in /tmp):
  - Default level hides `Trace`; all 5 levels print correct tags.
  - `setLevel(Warn)` correctly hides `Info` and shows `Warn`.
  - `logf` formatting works: `Frame 7: delta 0.0167s, fixed steps 3`.
