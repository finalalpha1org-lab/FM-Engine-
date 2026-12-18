# Step 10 — FileSystem Utilities (engine/platform)

**Status:** Done
**Phase:** 2 — Platform & Windowing Abstraction

## What was done
- Added `engine/platform/FileSystem.h`: a `fm::FileSystem` class with
  static utility methods built on the C++17 standard filesystem library:
  - `exists(path)` — whether a file/directory exists
  - `readFile(path)` — reads the whole file into a string; empty string
    if it cannot be opened
  - `writeFile(path, content)` — writes content to a file (overwriting);
    returns success. Writes to existing directories (it does not create
    parent directories — callers ensure the directory exists).

## Verification
- FileSystem test (temporary, in /tmp): writing a file, exists before/
  after, read-back content match, and reading a missing file returning an
  empty string all behave correctly (exit 0).
- CMake build + demo run: OK (no regression).

**Phase 2 (Steps 08-10) is now complete.**
