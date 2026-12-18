# Step 06 — Custom Memory Allocators (engine/core)

**Status:** Done

## What was done
- Added `engine/core/Memory.h` (header-only, `fm` namespace) with two
  allocators:
  - `LinearAllocator` — allocates from a single contiguous buffer using a
    bump pointer. Fastest possible allocation; `reset()` frees everything
    at once and optionally resizes the buffer. Aligned allocation
    (default: `alignof(std::max_align_t)`).
  - `ArenaAllocator` — allocates from multiple fixed-size chunks; a new
    chunk is added automatically when the current one is full.
    `reset()` frees all chunks at once. Aligned allocation, and a single
    allocation larger than a chunk returns nullptr.
- Both expose `used()` for tracking; the LinearAllocator also exposes
  `capacity()` / `free()`, the ArenaAllocator `chunkCount()`.

## Verification
- Memory test (temporary, in /tmp):
  - LinearAllocator: 3 allocations (100 + 200 + 64) = used 364; distinct
    pointers; 16-byte aligned allocation verified; capacity 1024, free 660;
    reset clears used to 0 and memory is reusable.
  - ArenaAllocator (256-byte chunks): 10 allocations of 64 bytes =
    used 640 across exactly 3 chunks; reset clears everything.
- `cmake --build build` + demo run: OK (no regression).
