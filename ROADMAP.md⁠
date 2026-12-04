# FM Engine — Development Roadmap

## Rules for Every Step
- Complete **ONE step at a time**.
- Keep each step small, clean, and testable/verifiable.
- After completing a step, mark `[x]` here and add a short log in `archive/step-XX.md`.

---

## Phase 1: Foundation & Core Architecture (C++)
- [x] **Step 01:** Create `GOAL.md` and `ARCHITECTURE.md` with layer boundaries and agent rules.
- [ ] **Step 02:** Add CMake build skeleton and directory structure (`engine/core`, `engine/platform`, `engine/rhi`, `engine/ecs`, `engine/physics`, `editor`, `shared`, `archive`).
- [ ] **Step 03:** Implement `Logger` (`engine/core`) — severity levels (`Trace`, `Info`, `Warn`, `Error`, `Fatal`) and formatted console output.
- [ ] **Step 04:** Implement `Assert` & error-handling macros (`engine/core`) integrated with `Logger`.
- [ ] **Step 05:** Implement core `Math` types (`Vec2`, `Vec3`, `Vec4`, `Mat4`, `Quat`) in `engine/core`.
- [ ] **Step 06:** Implement custom `Memory` allocators (e.g., Linear/Arena allocator) in `engine/core`.
- [ ] **Step 07:** Implement fixed-timestep `EngineLoop` / `Clock` (delta time, frame counter, shutdown flag) in `engine/core`.

## Phase 2: Platform & Windowing Abstraction
- [ ] **Step 08:** Define `Window` interface and lifecycle hooks in `engine/platform`.
- [ ] **Step 09:** Define `Input` state system (keyboard, mouse/touch, action mapping) in `engine/platform`.
- [ ] **Step 10:** Implement `FileSystem` read/write/exists utilities in `engine/platform`.

## Phase 3: Data-Oriented ECS & Scene Model
- [ ] **Step 11:** Design `Entity` ID and `Component` storage layout in `engine/ecs`.
- [ ] **Step 12:** Implement `TransformComponent` (`Position`, `Rotation`, `Scale`) and hierarchy/parenting support.
- [ ] **Step 13:** Implement `Scene` container (create/destroy entities, query components, serialize/deserialize JSON in `shared/`).

## Phase 4: Render Hardware Interface (RHI) & Rendering Pipeline
- [ ] **Step 14:** Design abstract `RHI` interface (`Device`, `Buffer`, `Shader`, `Pipeline`, `CommandList`) in `engine/rhi`.
- [ ] **Step 15:** Choose and integrate first graphics backend (e.g., **WebGPU** for Web/cross-platform preview or **Vulkan** for Native PC).
- [ ] **Step 16:** Render a clear screen, camera matrices, and a basic 3D mesh/triangle through the `RHI`.
- [ ] **Step 17:** Add material/shader system, directional/point lighting, and shadow mapping foundation.
- [ ] **Step 18:** Plan AAA rendering features incrementally (PBR materials, post-processing, culling/LOD, asset streaming).

## Phase 5: Physics, Audio, Scripting & Editor
- [ ] **Step 19:** Integrate or build `Physics` step (`RigidBody`, `Collider`, broad/narrow collision) in `engine/physics`.
- [ ] **Step 20:** Add `Audio` subsystem interface and basic playback.
- [ ] **Step 21:** Add gameplay scripting/visual graph layer on top of C++ core & ECS.
- [ ] **Step 22:** Build `FM Studio` Editor UI (Viewport, Hierarchy, Inspector, Asset Browser) synced with `shared/` scene format.

## Phase 6: Production Hardening & AAAA Scaling
- [ ] **Step 23:** Multi-threading / Job system for ECS, rendering command recording, and asset loading.
- [ ] **Step 24:** Profiling, memory/GPU budget tracking, packaging/cook pipeline, and release builds.
