# Step 16 — Clear Screen, Camera Matrices, Triangle Render

**Phase 4: Render Hardware Interface**

## What was added

**Camera matrices (`engine/core/Math.h`)**
- `Mat4::lookAt(eye, target, up)` — right-handed view matrix.
- `Mat4::perspective(fovY, aspect, near, far)` — right-handed
  perspective projection matrix.

**RHI interface extensions (`engine/rhi/RHI.h`)**
- `RHIPipeline::setViewProjection(const Mat4&)` — sets the
  view-projection matrix used by the pipeline's shader.
- `RHICommandList::setClearColor(const Vec4&)` — sets the color used
  to clear the render target at `begin()`.

**WebGPU backend (`engine/rhi/webgpu/WebGPUBackend.{h,cpp}`)**
- Default WGSL shader now binds a `mat4x4<f32>` uniform (binding 0) and
  transforms vertex positions by the view-projection matrix.
- `WebGPUPipeline` owns a uniform buffer (64 bytes) + bind group for the
  view-projection; `setViewProjection` uploads the 16 column-major
  floats via `wgpuQueueWriteBuffer`.
- Pipeline creation now builds: uniform buffer, bind-group layout,
  pipeline layout, and bind group, attached to the render pipeline.
- `WebGPUCommandList` stores a clear color (default black), applies it
  in `begin()`, and `setPipeline` binds the pipeline's uniform group via
  `wgpuRenderPassEncoderSetBindGroup`.

## Verification

- `/tmp/step16_test.cpp` — fake WebGPU stubs record calls; drives the
  backend through the RHI. All checks passed (exit 0):
  - async device creation
  - camera matrices (lookAt + perspective) are sane
  - pipeline created, view-projection set and uploaded to the uniform
    buffer (16 floats verified)
  - triangle vertex buffer (3 verts × float3) uploaded via map/unmap
  - clear color (0.1, 0.2, 0.3, 1) applied at begin
  - bind group set with pipeline, 1 draw recorded (3 vertices)
- CMake build (`FMEngineWebGPU` + `fm_engine_demo`) clean, demo exits 0.

## Notes

- The render target is the backend's offscreen texture (Step 15); the
  clear + draw path is exercised end-to-end through the RHI.
- Camera math is engine-side (Math.h); the RHI carries the resulting
  matrix to the backend, which uploads it to the GPU.

## Status

Step 16 complete. Phase 4 continues with Step 17 (material/shader
system, lighting, shadow mapping foundation).
