# Step 12 — TransformComponent & Hierarchy (engine/ecs)

**Status:** Done
**Phase:** 3 — Data-Oriented ECS & Scene Model

## What was done
- Added `engine/ecs/Transform.h`:
  - `Transform` component — `Position` (Vec3), `Rotation` (Quat),
    `Scale` (Vec3), plus `toMatrix()` which builds the classic TRS
    world-transform matrix (translation * rotation * scale) from the
    core math types.
  - `Hierarchy` component — `parent` entity handle (defaults to
    `nullEntity` = no parent), providing scene parenting support.

## Verification
- Transform test (temporary, in /tmp):
  - translation only: origin -> (10, 0, 0) ✓
  - translation + scale: (1,0,0) -> (12, 0, 0) ✓
  - translation + 90° Z rotation: (1,0,0) -> (10, 1, 0) ✓
  - hierarchy: child parent handle matches, root defaults to no parent ✓
- CMake build + demo run: OK (no regression).
