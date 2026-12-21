# Step 04 — Assert & Error-Handling Macros (engine/core)

**Status:** Done

## What was done
- Added `engine/core/Assert.h` (header-only, integrated with `Logger`):
  - `FM_ASSERT(condition, message)` — debug-only assertion. On failure it
    logs `[ERROR]` with the expression, message, and file:line, then aborts.
    Compiled out in release builds (when `NDEBUG` is defined).
  - `FM_CHECK(condition, message)` — same failure handling, but always
    active in debug and release builds (for critical invariants).
  - `FM_ABORT(message)` — unconditional fatal stop with a logged message.
  - All failures are reported through the core `Logger` and the program is
    terminated via `std::abort()`.
- Fixed during testing: `std::abort()` does not flush streams, so
  `assertFail()` now flushes `std::cout` first — otherwise the failure
  message could be lost on abort.

## Verification
- Passing `FM_ASSERT` + `FM_CHECK` in a normal build: exit 0, "All checks passed".
- Same test compiled with `-DNDEBUG`: still exit 0 — `FM_ASSERT` compiled
  out, `FM_CHECK` still active.
- Failing `FM_ASSERT`: logs
  `[ERROR] Assertion failed: 1 + 1 == 3 "math is broken" at ...:5` and aborts (exit 134).
- `FM_ABORT`: logs `[ERROR] Assertion failed: false "cannot open required scene file" ...` and aborts (exit 134).
- `cmake -S . -B build && cmake --build build`: builds OK; demo runs OK (exit 0).
