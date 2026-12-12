# Step 15 — WebGPU Backend (First Graphics Backend)

**Phase 4: Render Hardware Interface**

## What was chosen

After comparing the options, **WebGPU** was selected as the first RHI
backend (over OpenGL, WebGL, Vulkan, and Filament):

- **WebGPU** — modern low-level GPU API, native to browsers, same
  programming model as Vulkan. Matches the project's Web workflow and
  lets a Vulkan backend be added later behind the same RHI.
- **OpenGL / WebGL** — legacy; no modern GPU features, not suitable for
  an AAAA-capable engine core.
- **Vulkan** — strong for Native PC, but heavier to integrate first and
  not browser-native. Deferred to a later backend.
- **Filament** — not an API but a complete rendering engine; adopting
  it would replace the engine's renderer rather than implement the RHI.

## What was added

- **`third_party/webgpu-headers/`** — vendored WebGPU C API headers
  (from `webgpu-native/webgpu-headers`).
- **`engine/rhi/webgpu/WebGPUBackend.h`** + **`WebGPUBackend.cpp`** —
  concrete RHI implementation over the WebGPU C API:
  - `WebGPUBackend : RHIDevice` — owns instance/adapter/device, creates
    buffers, shaders, pipelines, command lists; async device creation
    via `createAsync()`.
  - `WebGPUBuffer : RHIBuffer` — GPU buffer with `map()`/`unmap()`.
  - `WebGPUShader : RShader` — WGSL shader module.
  - `WebGPUPipeline : RHIPipeline` — render pipeline (default shader,
    float3 position layout, triangle topology, RGBA8Unorm target).
  - `WebGPUCommandList : RHICommandList` — command encoder + render
    pass against an offscreen render target; `begin/end`,
    `setPipeline/setVertexBuffer/draw`.
- **`CMakeLists.txt`** — new `FMEngineWebGPU` static library exposing
  the WebGPU backend; include dirs for `engine/rhi/webgpu` and
  `third_party/webgpu-headers`.

## Verification

- `/tmp/webgpu_test.cpp` — fake WebGPU C API stubs drive the backend
  through the RHI interface. All checks passed (exit 0):
  - async device creation → backend ready
  - buffer size 1024, map/unmap
  - shader valid, pipeline valid
  - command list begin/end, 2 draws recorded (last = 3 vertices)
- CMake build (`FMEngineWebGPU` + `fm_engine_demo`) clean, demo exits 0.

## Notes

- The backend is compile-verified against the real WebGPU headers; the
  runtime test uses stub `wgpu*` implementations (no real GPU in this
  environment). Real WebGPU runtime (e.g. Dawn/native or a browser)
  will execute the same calls.
- Fixed during the step: `WGPUTextureUsage_RenderAttachment` and
  `WGPUColorWriteMask_All` enum names; device callback `userdata1`
  plumbing in `createAsync`.

## Status

Step 15 complete. Phase 4 continues with Step 16 (clear screen, camera
matrices, basic mesh/triangle through the RHI).
