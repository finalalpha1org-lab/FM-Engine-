# FM Engine — Development Roadmap

## Rules for Every Step
- Complete **ONE step at a time**.
- Keep each step small, clean, and testable/verifiable.
- After completing a step, mark `[x]` here and add a short log in `archive/step-XX.md`.

---

## Phase 1: Foundation & Core Architecture (C++)
- [x] **Step 01:** Create `GOAL.md` and `ARCHITECTURE.md` with layer boundaries and agent rules.
- [x] **Step 02:** Add CMake build skeleton and directory structure (`engine/core`, `engine/platform`, `engine/rhi`, `engine/ecs`, `engine/physics`, `editor`, `shared`, `archive`).
- [x] **Step 03:** Implement `Logger` (`engine/core`) — severity levels (`Trace`, `Info`, `Warn`, `Error`, `Fatal`) and formatted console output.
- [x] **Step 04:** Implement `Assert` & error-handling macros (`engine/core`) integrated with `Logger`.
- [x] **Step 05:** Implement core `Math` types (`Vec2`, `Vec3`, `Vec4`, `Mat4`, `Quat`) in `engine/core`.
- [x] **Step 06:** Implement custom `Memory` allocators (e.g., Linear/Arena allocator) in `engine/core`.
- [x] **Step 07:** Implement fixed-timestep `EngineLoop` / `Clock` (delta time, frame counter, shutdown flag) in `engine/core`.

## Phase 2: Platform & Windowing Abstraction
- [x] **Step 08:** Define `Window` interface and lifecycle hooks in `engine/platform`.
- [x] **Step 09:** Define `Input` state system (keyboard, mouse/touch, action mapping) in `engine/platform`.
- [x] **Step 10:** Implement `FileSystem` read/write/exists utilities in `engine/platform`.

## Phase 3: Data-Oriented ECS & Scene Model
- [x] **Step 11:** Design `Entity` ID and `Component` storage layout in `engine/ecs`.
- [x] **Step 12:** Implement `TransformComponent` (`Position`, `Rotation`, `Scale`) and hierarchy/parenting support.
- [x] **Step 13:** Implement `Scene` container (create/destroy entities, query components, serialize/deserialize JSON in `shared/`).

## Phase 4: Render Hardware Interface (RHI) & Rendering Pipeline
- [x] **Step 14:** Design abstract `RHI` interface (`Device`, `Buffer`, `Shader`, `Pipeline`, `CommandList`) in `engine/rhi`.
- [x] **Step 15:** Choose and integrate first graphics backend (e.g., **WebGPU** for Web/cross-platform preview or **Vulkan** for Native PC).
- [x] **Step 16:** Render a clear screen, camera matrices, and a basic 3D mesh/triangle through the `RHI`.
- [x] **Step 17:** Add material/shader system, directional/point lighting, and shadow mapping foundation.
- [x] **Step 18:** Plan AAA rendering features incrementally (PBR materials, post-processing, culling/LOD, asset streaming).

## Phase 5: Physics, Audio, Scripting & Editor
- [x] **Step 19:** Integrate or build `Physics` step (`RigidBody`, `Collider`, broad/narrow collision) in `engine/physics`.
- [x] **Step 20:** Expand physics to real-world grade — full 3D rotation + inertia, OBB/SAT collision, kinematic bodies, compound colliders, raycast/queries, CCD, sleeping, constraints/joints, character controller, soft bodies/cloth (PBD), raycast vehicle, debug viz, ECS bridge in `engine/physics`. *Hardening add-on:* collision filtering (groups+masks), warm-started accumulated-impulse solver, configurable solver iterations + substepping, AABB spatial query, and contact events/listener. *Convex-hull add-on:* `ConvexHull` collider type with GJK detection + sampled supporting-plane penetration estimation, projection-based torque-free contact points, `rayConvexHull`, and full inertia/AABB support — closes the last physics gap (arbitrary convex-polyhedron collision, built from scratch).
- [ ] **Step 21:** Add `Audio` subsystem interface and basic playback.
- [ ] **Step 22:** Add gameplay scripting/visual graph layer on top of C++ core & ECS.
- [ ] **Step 23:** Build `FM Studio` Editor UI (Viewport, Hierarchy, Inspector, Asset Browser) synced with `shared/` scene format.

## Phase 6: Production Hardening & AAAA Scaling
- [ ] **Step 23:** Multi-threading / Job system for ECS, rendering command recording, and asset loading.
- [ ] **Step 24:** Profiling, memory/GPU budget tracking, packaging/cook pipeline, and release builds.
