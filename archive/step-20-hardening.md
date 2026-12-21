# Step 20 Hardening Add-on — Physics: AAAA-grade solver features

Builds on the Step 20 real-world-grade physics core. Adds the features that
push the engine from "good" to **superior (AAAA) real-world simulation**,
addressing the user's request to make it feel like real-world physics and to
add everything remaining.

## New features (`engine/physics/Physics.h`)

### 1. Collision filtering (groups + masks)
- `RigidBody::collisionGroup` + `collisionMask` (uint32 bitmasks).
- `RigidBody::canCollideWith(other)` — two-way check: collides only when
  `other.group & this.mask` **and** `this.group & other.mask`.
- Applied in the solver loop, so masked bodies pass through each other.
- Use cases: player vs enemy layers, trigger volumes, character vs physics.

### 2. Warm-started accumulated-impulse solver
- `Manifold` struct: per-contact-pair accumulated normal impulse + accumulated
  friction impulse (world space), keyed by normalized body-pair id in
  `manifolds_` (`unordered_map<uint64_t, Manifold>`).
- `resolveContact(...)` now takes a `Manifold&` + `warmStart` flag. Warm start
  applies last frame's accumulated impulses **once** (first solver pass), so
  resting contacts and stacks converge faster and stay stable.
- **Critical detail:** warm start must run only on the first solver pass, not
  every pass — otherwise the impulse is double-applied and the stack explodes.

### 3. Configurable velocity-solver iterations
- `setSolverIterations(n)`, default **8** (was a hardcoded 2 passes).
- Tall stacks need more passes; this is the standard engine knob. The 12-box
  stack test only stabilizes at ≥8 iterations.

### 4. Controlled impulse unloading (fixes landing bounce)
- Accumulated normal impulse unloads only when **clearly separating**
  (`vn > unloadThreshold`, default 0.5). Near-rest it only grows, so a loaded
  stack keeps the impulse that counteracts gravity and stays supported.
- `setUnloadThreshold(v)`. Without this, a hard landing accumulates a huge
  impulse that the next frame's warm start over-applies, launching the body
  into a bounce cycle and breaking sleeping.

### 5. Substepping
- `setSubsteps(n)`: split each step into N sub-steps for stiff systems
  (stiff springs, dense stacks, fast collisions). Each sub-step integrates,
  broadphases, narrowphases, and resolves.

### 6. AABB spatial query
- `queryAABB(min, max)` returns body ids whose combined AABB overlaps the box.
- Cheap broadphase filter for gameplay queries (inventory, triggers, picks).

### 7. Contact events / listener
- `PhysicsWorld::onContact` — `std::function<void(RigidBody&, RigidBody&, const Contact&)>`.
- Fired once per pair per substep (first solver pass). Gameplay hooks:
  footsteps, weapon impacts, trigger sounds.

## Verification
- **step21 physics test: 12/12 PASS** — collision filtering (3 checks),
  warm-start 12-box stack stable, substep stiff spring stable, AABB query
  (2 checks), contact event on landing, filter mask=0 falls through ground.
- **step20 regression test: 27/27 PASS** — all prior physics features intact
  (rotation, OBB, kinematic, compound, raycast, CCD, sleeping, joints,
  character, cloth, vehicle, debug, ECS).
- CMake Release build clean; `fm_engine_demo` exit 0.

## Lessons
- Warm starting must apply accumulated impulses **once per step** (first pass
  only); applying every pass double-counts and destabilizes stacks.
- Accumulated normal impulse must be allowed to **unload** on hard landings,
  but **only above a separating-velocity threshold** — otherwise resting
  contacts bounce and sleeping breaks; below the threshold, maintain it so
  loaded stacks stay supported.
- Tall stacks are the canonical reason engines expose a **configurable solver
  iteration count**; 2 passes is not enough, 8 is. Make it tunable.
- Collision filtering is essential for real games (layered collision) and is
  cheap to add at the pair-test stage.
