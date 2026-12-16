# Step 20 — Physics: real-world-grade expansion

**Status:** COMPLETE · **Branch:** `arena/6d94accc-fm-engine` · **Phase:** 5

## What was built

The physics engine expanded from a linear-motion core (Step 19) into a
full real-world-grade 3D physics system, per the user's request to make it
AAAA-capable ("as if you cloned the whole real world") rather than a simple
game-physics stub. No external dependency (still from-scratch).

### Core — `engine/physics/Physics.h`
- **Full 3D rigid-body dynamics**: linear + angular motion, torque, angular
  velocity, orientation via quaternions.
- **Inertia tensors**: exact shape formulas (sphere, box, capsule — capsule
  derived from cylinder + two hemispheres with parallel-axis theorem).
  Compound bodies sum shape inertias.
- **Optimization**: local diagonal inverse inertia + a quaternion "rotate
  trick" — the world inertia matrix is never built per step.
- **Colliders**: Sphere, Box (now an **oriented box / OBB**), Capsule (axis
  follows body orientation). **Compound colliders** (many shapes per body).
- **Broadphase**: uniform spatial grid over combined body AABBs, deduped.
- **Narrowphase via SAT**: sphere-sphere, sphere-OBB, **OBB-OBB** (15 axes),
  capsule-sphere, capsule-capsule, capsule-OBB — all orientation-aware.
- **Resolution**: impulse-based with full angular response, restitution,
  Coulomb friction clamp, split positional correction (slop + bias); two
  passes for stacking.
- **Kinematic bodies** (user-driven, push dynamic bodies).
- **Continuous Collision Detection (CCD)**: per-body displacement is clamped
  by a sweep raycast during integration — no tunneling at high speed.
- **Body sleeping** for large-scene performance (a resting body in continuous
  contact no longer resets its own sleep timer).
- **Queries**: `raycast` (sphere/OBB/capsule, with body exclusion),
  `sphereCast`.
- **Fixed-timestep** `update()` accumulator.

### Constraints — `engine/physics/Constraints.h`
- `PointJoint` / `FixedJoint`, `HingeJoint`, `SliderJoint`, `SpringDamper`
  (Baumgarte position correction + spring/damper forces).

### Character controller — `engine/physics/CharacterController.h`
- Kinematic capsule character: walk, jump, gravity, grounded detection via
  downward raycast, collides with the world.

### Soft bodies / cloth — `engine/physics/SoftBody.h`
- Position-Based Dynamics (PBD): particles + distance constraints.
  `makeCloth()` builds a pinned-top cloth grid; gravity + world collision.

### Raycast vehicle — `engine/physics/Vehicle.h`
- Suspension rays per wheel, spring/damper forces, drive + steering torques.

### Debug visualization — `engine/physics/Debug.h`
- `PhysicsDebugData::collect()` produces renderable wireframe geometry
  (colliders + AABBs) with body-state colors; renderer-agnostic.

### ECS bridge — `engine/physics/PhysicsScene.h`
- Maps entities ↔ physics bodies, syncs transforms both ways
  (physics → render for dynamic, script/anim → physics for kinematic/static).

### Supporting
- `engine/core/Math.h`: added `Vec3::operator*=` / `operator/=`.

## Verification

Headless test (`/tmp/step20_test.cpp`, **27 checks, all PASS**, exit 0):

1. rotation: torque → angular velocity; orientation stays normalized
2. OBB: rotated boxes stack and separate
3. kinematic: moving kinematic body pushes dynamic sphere
4. compound: dual-sphere body rests on ground
5-10. raycast: hits box (correct distance/point), misses, hits sphere, hits capsule
11-12. CCD: fast sphere stops at the wall (no tunneling), moved forward
13. sleeping: resting body goes to sleep
14. joint: point joint pulls bodies back together
15. spring: spring-damper pulls to rest length
16-19. character: grounded, moves horizontally, stays grounded, jumps
20-21. softbody: cloth stays coherent under gravity, pinned top row anchored
22-23. vehicle: chassis does not sink through floor, settles near ground
24-25. debug: collects shapes, includes box and sphere
26-27. ecs: transform synced from physics, body mapping tracked

Full CMake build clean; `fm_engine_demo` runs and exits 0.

## Notes / lessons

- **Contact normal convention** (A→B) must be consistent across every
  narrowphase case; sphere-OBB returns box→sphere and must be flipped for the
  sphere-is-A ordering.
- **OBB-OBB contact point**: the support-vertex midpoint lands on a far corner
  when the normal is axis-aligned (dir·axis==0 treated as positive), which
  produced a huge, bogus `rB` and a useless impulse. Using the midpoint of the
  box centers fixes stacking (contact-relative vector parallel to the normal →
  no spurious torque). Exact manifold clipping is a later sub-step.
- **CCD must clamp displacement during integration**, not run after it —
  otherwise the body tunnels before the sweep can stop it. The sweep raycast
  must exclude the body itself (it would otherwise hit its own collider first).
- **Sleeping**: wake a sleeping body only when the *other* body is moving;
  otherwise continuous resting contact resets the sleep timer forever.
- **Ray-vs-OBB normal** points against the ray (outward surface normal), not
  along it — critical for suspension/vehicle force direction.
- **Raycast vehicle**: a sphere chassis is far more stable on landing than a
  box (which digs in on a corner and launches under a stiff suspension). Wheel
  local Y must be set so the wheel touches the ground at the chassis rest
  height, otherwise the suspension is compressed at rest and constantly
  launches the chassis.
