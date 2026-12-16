# AAA Rendering Plan (Incremental)

**Phase 4: Render Hardware Interface — Step 18**

This document is the incremental plan for growing the renderer toward
AAA quality. Each feature is broken into small, verifiable steps that
plug into the existing `RHI` abstraction and the WebGPU backend. The
principle: **every feature flows through the RHI**, so a backend change
or a second backend (Vulkan) never touches engine render code.

Current render state (Steps 14–17): abstract RHI, WebGPU backend, clear
+ camera + triangle, material/lighting, shadow-map foundation.

---

## 1. PBR Materials

**Goal:** physically based shading so surfaces react to light like real
materials (metals, dielectrics, roughness/roughness-driven reflections).

**Incremental steps:**
1. **Material data model** — extend `Material` with metalness,
   roughness, and an optional albedo texture reference. Keep `baseColor`
   as the albedo fallback.
2. **PBR shader** — replace the unlit/lit shader with a Cook-Torrance
   BRDF: diffuse (Lambert/Oren-Nayar) + specular (GGX distribution,
   Smith geometry, Fresnel). Lighting inputs stay the same
   (`SceneLights`), so this is a shader-level change.
3. **Texture bindings** — add texture bindings (albedo, normal,
   metallic/roughness, ambient-occlusion) to the pipeline's bind group
   and a `Texture`/`Sampler` resource abstraction over the RHI.
4. **Lighting upgrade** — add more light types (spot, area) and an
   environment/irradiance term for image-based lighting (IBL).

**RHI impact:** minimal interface growth — `Material` gains fields;
pipeline gains texture-binding helpers. Backend supplies textures +
samplers.

## 2. Post-Processing

**Goal:** screen-space effects applied after the main render pass.

**Incremental steps:**
1. **Post-process framework** — a chain of full-screen passes. Each
   pass renders a fullscreen triangle sampling the previous result.
   Add a `PostProcessor` concept over the RHI (creates a render target
   texture pair + runs a pass).
2. **Basic effects** — tone mapping (ACES), gamma correction,
   color grading. These are the correctness baseline (output looks
   right on any display).
3. **Quality effects** — bloom, motion blur, depth of field,
   chromatic aberration. Each is one pass added to the chain.
4. **Advanced** — temporal anti-aliasing (TAA), dithering, vignette,
   color grading lookup tables (LUTs).

**RHI impact:** add render-target + fullscreen-quad primitives to the
RHI (or a `PostProcess` helper on the backend). Chain composition is
engine-side.

## 3. Culling & LOD

**Goal:** skip drawing what the camera cannot see, and simplify
geometry at distance, to hit frame budgets at AAA scale.

**Incremental steps:**
1. **Frustum culling** — compute the camera frustum from the
   view-projection matrix; cull meshes outside it. Integrate with the
   ECS `Scene` (cull per entity/mesh).
2. **Occlusion culling** — use the depth buffer / hierarchical Z
   (Hi-Z) to cull occluded objects. Start with a simple depth-prepass
   cull; Hi-Z traversal comes later.
3. **LOD (Level of Detail)** — multi-resolution mesh variants selected
   by distance/screen size. Define a `LODGroup` concept; the renderer
   picks the active LOD per frame.
4. **HLOD / impostors** — for very distant or large clusters.

**RHI impact:** culling is engine-side (uses camera + scene data); the
RHI only needs to support the depth prepass. LOD is a scene/mesh data
concern.

## 4. Asset Streaming

**Goal:** load textures/meshes/shaders on demand without stalling the
frame, at AAA scene sizes.

**Incremental steps:**
1. **Async loading** — a loading queue + thread pool (ties into the
   Phase 6 job system) that decodes assets off the render thread.
   Resources upload to the GPU when ready.
2. **Texture streaming** — mipmap-based streaming: stream the highest
   mip needed first, refine lower mips over time. Bind placeholder
   textures until real data arrives.
3. **Mesh streaming** — chunk the scene; stream chunk visibility from
   the culling step and load only visible chunks.
4. **Scene streaming** — tie into the `SceneFormat` (JSON) from Phase
   3: stream scene tiles/regions and append to the live `Scene`.

**RHI impact:** add async resource-creation helpers to the backend
(create buffer/texture/shader from a loaded asset, then bind). Engine
coordinates the queue.

---

## Priority & ordering

1. **PBR materials** — biggest visual quality lever; foundation for
   everything else (textures, IBL).
2. **Post-processing** — tone mapping first (correctness), then effects.
3. **Culling & LOD** — performance; becomes critical as scene size
   grows.
4. **Asset streaming** — scale; builds on async + the job system.

Each of the four tracks is independent and can be advanced incrementally
without blocking the others, because all of them go through the RHI.

## Status

Plan complete (Step 18). Phase 4 concludes here; rendering feature
implementation continues in later phases as the engine grows.
