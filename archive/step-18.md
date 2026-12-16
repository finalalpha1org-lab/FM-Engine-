# Step 18 — AAA Rendering Plan (Incremental)

**Phase 4: Render Hardware Interface**

## What this step is

Step 18 is a **planning** step: produce the incremental roadmap for
growing the renderer toward AAA quality. No new rendering code — the
deliverable is a concrete, ordered plan that each future feature step
follows.

## Deliverable

**`engine/rhi/RENDERING_PLAN.md`** — the AAA rendering plan, covering
four tracks:

1. **PBR Materials** — extend `Material` (metalness, roughness,
   textures), Cook-Torrance BRDF shader, texture/sampler resource
   abstraction, IBL/environment lighting.
2. **Post-Processing** — full-screen pass framework, then tone mapping
   (correctness baseline), then bloom/DoF/TAA etc.
3. **Culling & LOD** — frustum culling, occlusion culling (depth
   prepass / Hi-Z), LOD groups, HLOD/impostors.
4. **Asset Streaming** — async loading queue, mipmap texture streaming,
   mesh/scene chunk streaming tied to `SceneFormat`.

Each track lists incremental sub-steps and the RHI impact. Priority
ordering: PBR → post-processing → culling/LOD → asset streaming.

## Guiding principle

Every feature flows through the **RHI**, so backend changes (or a new
Vulkan backend) never touch engine render code. The four tracks are
independent and can advance in parallel.

## Verification

- Build regression: CMake configures + builds clean; `fm_engine_demo`
  exits 0 (planning step adds no code, but the engine must stay
  healthy).

## Status

Step 18 complete. **Phase 4 (Render Hardware Interface) is now
complete** — the RHI abstraction, WebGPU backend, and the AAA rendering
plan are all in place. Rendering feature implementation continues in
later phases as the engine grows.
