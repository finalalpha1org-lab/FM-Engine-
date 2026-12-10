# Step 05 — Core Math Types (engine/core)

**Status:** Done

## What was done
- Added `engine/core/Math.h` (header-only, `fm` namespace) with:
  - `Vec2`, `Vec3`, `Vec4` — +, -, scalar * /, dot, length/lengthSq,
    normalized(), lerp(); Vec3 also has cross().
  - `Mat4` — column-major 4x4 matrix: identity(), translation(), scale(),
    rotation(Quat), matrix multiplication, Vec4 transform,
    transformPoint() (w=1) and transformDirection() (w=0).
  - `Quat` — identity(), fromAxisAngle(), multiplication, conjugate(),
    normalized(), rotate(Vec3).
- Fixed during testing: transformPoint/transformDirection returned a Vec4
  where Vec3 was declared; added Quat operator/ needed by normalized().

## Verification
- Math test (temporary, in /tmp): all operations verified against expected
  values —
  - Vec2 length (3,4) = 5, normalized (0.6, 0.8)
  - Vec3 cross (1,0,0)x(0,1,0) = (0,0,1), dot (1,2,3).(4,5,6) = 32
  - Mat4 translation of (1,1,1) by (10,20,30) = (11,21,31); direction
    transform ignores translation
  - Mat4 (T*S) applied to (1,1,1) = (12,2,2)
  - Quat 90deg around Z rotates (1,0,0) to (0,1,0); Mat4::rotation(q)
    matches Quat::rotate exactly.
- `cmake --build build` + demo run: OK (no regression).
