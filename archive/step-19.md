# Step 19 — Physics (from-scratch real-time rigid body engine)

**Status:** COMPLETE · **Branch:** `arena/6d94accc-fm-engine` · **Phase:** 5 (Physics, Audio, Scripting & Editor)

## What was built

A from-scratch, real-time rigid-body physics engine in `engine/physics/Physics.h`
(header-only, no external dependency — per the user's decision to build our own
rather than adopt Jolt Physics).

### Core pieces

- **`Collider`** — shapes: `Sphere`, `Box` (AABB, half-extents), `Capsule`
  (vertical, local-Y axis). Each collider computes its world-space AABB and
  exposes a cheap AABB-overlap test.
- **`RigidBody`** — position, velocity, accumulated force, mass / invMass,
  static flag, restitution + Coulomb friction, `applyForce`, `applyImpulse`,
  `clearForces`.
- **`PhysicsWorld`** — gravity, body creation/removal/lookup, `step(dt)` and a
  fixed-timestep `update(delta, fixedDt)` driver with accumulator (clamps
  per-frame steps to avoid spiral-of-death).

### Collision pipeline

- **Broadphase:** uniform spatial grid over world-space AABBs; bodies are
  bucketed into cells they overlap, candidate pairs are collected per cell and
  deduped (sorted + unique).
- **Narrowphase** (`phys::detect`): sphere-sphere, sphere-box, box-box,
  capsule-sphere, capsule-capsule, capsule-box.
  - capsule-box uses a per-axis closest-point clamp of the segment against the
    box slabs (handles both outside approach and segment-through-box).
- **Resolution** (`phys::resolveContact`): impulse-based with restitution
  (min of both bodies), tangential Coulomb friction clamp, and split
  positional correction with slop + bias. Two resolution passes per step for
  stacking stability.
- **Integration:** semi-implicit Euler (velocity then position).

### v1 scope

Linear motion only — no torque / angular velocity yet. The collision and
integration core is complete and the API is designed so rotation / inertia can
be layered on in a later sub-step without changing the shape.

## Supporting change

- `engine/core/Math.h`: added `Vec3::operator+=` / `operator-=` (needed by the
  integration and resolution code).
- `CMakeLists.txt`: added `engine/physics` to the `FMEngineCore` include path.

## Verification

Headless test (`/tmp/step19_test.cpp`, 21 checks, **all PASS**, exit 0):

1. gravity integration (velocity + position after 1 s)
2. sphere rests on static box (correct rest height, velocity → 0)
3. restitution bounce (moves back up, never falls through)
4. friction (horizontal velocity decays, stays on surface)
5. head-on equal-mass spheres swap velocities (e = 1) and separate
6. broadphase: sphere lands on the correct box among 144 boxes
7. capsule rests on ground at correct height, velocity settles
8. box-box stacking (lower on ground, upper on lower)
9. fixed-timestep accumulator with variable frame deltas (no tunneling)
10. `applyForce` / `applyImpulse` produce correct velocity changes

Full CMake build clean; `fm_engine_demo` runs and exits 0.

## Notes / lessons

- Contact-normal convention: normal points **A → B**. `sphereBox` returns a
  box→sphere normal, so the `detect()` dispatch must flip it for the
  sphere-is-A ordering (and not for box-is-A). Getting this backwards caused
  resting bodies to be treated as "separating" and fall through — the first
  test run caught it.
- Inside-box push-out normals point away from the face being exited (resolution
  moves A by `-normal`).
- capsule-capsule closest points: sample each endpoint against the other
  segment and track which side the winner came from to keep the A→B direction.
