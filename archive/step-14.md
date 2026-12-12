# Step 14 — Render Hardware Interface (engine/rhi)

**Status:** Done
**Phase:** 4 — Render Hardware Interface (RHI) & Rendering Pipeline

## What was done
- Added `engine/rhi/RHI.h`: the abstract Render Hardware Interface —
  the engine renders only through this interface; concrete backends
  (Vulkan, DX12, WebGPU, ...) will implement it.
  - `RHIDevice` — creates GPU resources (buffers, shaders, pipelines,
    command lists)
  - `RHIBuffer` — GPU-side buffer (size, map/unmap for CPU writes)
  - `RShader` — compiled shader program (isValid)
  - `RHIPipeline` — render pipeline (vertex format, shader stages,
    fixed-function state)
  - `RHICommandList` — command recording (begin/end, setPipeline,
    setVertexBuffer, draw)
- Exposed `engine/rhi` as an include directory on `FMEngineCore`.

## Verification
- RHI test (temporary, in /tmp): a `FakeDevice` backend implements the
  full interface; buffers/shaders/pipelines/command lists are created,
  a command list records two draw calls with correct vertex counts
  (exit 0).
- CMake build + demo run: OK (no regression).
