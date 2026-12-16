# Step 17 — Material/Shader System, Lighting, Shadow Mapping Foundation

**Phase 4: Render Hardware Interface**

## What was added

**Material system (`engine/rhi/Material.h`)**
- `Material` struct — a surface's visual parameters. Foundation: a
  base (albedo) color. Grows in later steps (PBR, textures, etc.).

**Lighting (`engine/rhi/Lighting.h`)**
- `DirectionalLight` — direction + color (no distance falloff).
- `PointLight` — position + color + range + attenuation (distance
  falloff).
- `SceneLights` — ambient + one directional + one point light.
- `LightingUniforms` + `packLighting()` — flat byte layout matching
  the shader's uniform struct.

**RHI interface extensions (`engine/rhi/RHI.h`)**
- `RHIPipeline::setMaterial(const Material&)` — sets the shader's
  base color.
- `RHIPipeline::setLighting(const SceneLights&)` — sets the shader's
  lighting.

**WebGPU backend (`engine/rhi/webgpu/WebGPUBackend.{h,cpp}`)**
- Default WGSL shader upgraded to a **lit shader**: ambient +
  directional + point lighting (with distance falloff), modulated by
  the material base color, with a basic shadow-map test.
- Uniform block expanded to 240 bytes (60 floats): view-projection,
  shadow matrix, base color, ambient, directional (dir + color),
  point (position + color + params). Written via `wgpuQueueWriteBuffer`.
- `WebGPUPipeline` now owns a **shadow-map depth texture** (Depth24Plus,
  512×512) + view + linear sampler, and a **depth-only pipeline**
  (depth write enabled, no color target) for the shadow pass.
- Bind group layout extended to 3 bindings: 0 = uniforms, 1 = shadow
  depth texture, 2 = sampler.
- `WebGPUPipeline::setShadowMatrix()` sets the light view-projection.
- `WebGPUPipeline::renderShadowMap(geometry, vertexCount)` renders the
  geometry's depth from the light's perspective into the shadow map.

## Verification

- `/tmp/step17_test.cpp` — fake WebGPU stubs drive the backend through
  the RHI. All checks passed (exit 0):
  - async device creation
  - main + shadow (depth-only) pipelines created
  - material (base color 0.8, 0.3, 0.2), lighting (directional +
    point), shadow matrix set
  - uniform block verified: vp, shadowMat, baseColor, dirDir, point
    range all uploaded at correct offsets
  - shadow map depth pass rendered (depth-only render pass)
  - main render pass: clear color applied, lit draw with shadow
    sampling recorded
- CMake build (`FMEngineWebGPU` + `fm_engine_demo`) clean, demo exits 0.

## Notes

- Shadow mapping is the foundation: a depth pass fills the shadow map
  from the light's view; the lit shader samples it and applies a simple
  shadow factor. Tighter shadows (PCF, bias, cascades) come in later
  steps.
- Lighting math lives in the shader; the engine supplies the packed
  uniforms.

## Status

Step 17 complete. Phase 4 continues with Step 18 (AAA rendering feature
planning: PBR, post-processing, culling/LOD, asset streaming).
