# Step 11 — ECS: Entity ID & Component Storage Layout (engine/ecs)

**Status:** Done
**Phase:** 3 — Data-Oriented ECS & Scene Model

## What was done
- Added `engine/ecs/Entity.h`:
  - `Entity` — a lightweight ID: slot index + generation counter. The
    generation makes stale references safe (a destroyed entity's handle
    never aliases a recycled slot).
  - `EntityManager` — creates/destroys entities, recycles slots with an
    incremented generation, tracks liveness (`isAlive()`, `aliveCount()`).
  - `ComponentStorage<T>` — flat, dense component storage for one
    component type: parallel (entity, component) vectors, entity->slot
    lookup map, `add()`/`remove()` (swap-remove keeps storage dense),
    `has()`/`get()`/`size()`, and `forEach()` for cache-friendly
    iteration over all components.
- Exposed `engine/ecs` as an include directory on `FMEngineCore` in
  `CMakeLists.txt`.

## Verification
- ECS test (temporary, in /tmp): entity creation, generation-based slot
  recycling (stale handle no longer aliases), component add/has/get,
  forEach iteration, and dense remove all behave correctly (exit 0).
- Fixed during testing: `nullEntity` was declared before the `Entity`
  struct — moved after the definition.
- CMake configure + build + demo run: OK (no regression).
