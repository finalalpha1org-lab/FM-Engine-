# Step 20 Convex-Hull Add-on — Physics: arbitrary convex collision (GJK)

**Status:** COMPLETE · **Merged:** PR #11 → `origin/main` tip `469de79` · **Branch:** `arena/6d94accc-fm-engine`

## What was built

Filled the last physics gap before the audio step: **convex hull colliders**
for arbitrary convex polyhedra, built from scratch (no external library), per
the user's directive to build the physics engine ourselves and add every
remaining feature. All work in `engine/physics/Physics.h`.

### Collider + broadphase
- `Collider::Type::ConvexHull` + `std::vector<fm::Vec3> hullVertices`
  (local-space vertices). AABB branch in `computeAABB` (min/max over world
  vertices). `shapeInertia` hull branch (vertex-mass model); `estimateRadius`
  hull branch (max vertex length, for CCD).

### Support mapping
- `shapeSupport(center, orient, collider, dir)` — unified world-space extreme
  point for Sphere / Box / Capsule / ConvexHull (farthest vertex along `dir`).
  The single support function GJK iterates over.

### GJK detection
- `closestPointOnTriangle(P,A,B,C,&feat)` — closest point + feature code.
- `gjkReduce(simplex,&dir)` — reduces the simplex to the closest feature.
  **Bug fixed & verified:** the 2-point segment keeps BOTH endpoints (closest
  feature) so the simplex grows correctly; vertex-overwrite in edge-CA
  reduction fixed.
- `gjkCollide(sa,sb,&simplex)` — GJK iteration (dir = -closest point) up to
  64 iters; returns false when the origin is enclosed. Debug prints removed.

### Penetration estimation
- Replaced fragile incremental EPA polytope management (winding/duplication
  bugs) with **`sampledPenetration`**: samples supporting planes of the
  Minkowski difference over a Fibonacci sphere (180 dirs) + local hill-climb
  refinement. The penetration normal minimizes `h(n) = (sa(n) - sb(-n))·n`;
  depth = that minimum. **Underestimates** depth → safe, no energy injection.

### Contact point (the critical fix)
- `shapeExtremeCentroid(center,orient,col,dir)` = **projection of the body
  center onto the shape's support plane** along the normal. The lever arm
  (point − center) is parallel to the normal, so a normal impulse applied
  here produces **zero torque**. This eliminated the contact-point-as-corner /
  off-center-face-centroid energy injection that made dynamic hulls gain
  unbounded angular velocity and fall through.
- `convexContact(ca,oa,colA,cb,ob,colB,&out)` sets `out.normal = nM`
  (A→B), `out.depth`, and `out.point` = midpoint of the two projections.

### Queries
- `rayConvexHull(...)` — slab AABB t-range + binary-search entry via GJK
  point-in-hull. `raycast()` ConvexHull branch.
- `detect()` routes hull pairs to `convexContact` (before analytic SAT pairs);
  `raycast()` routes to `rayConvexHull`.

## Bugs found & fixed during development
1. **GJK 2-point collapse** — `gjkReduce` collapsed a 2-point segment to 1
   point each iteration → simplex never grew → shapes fell through. Fixed:
   keep both segment endpoints. Verified via `/tmp/dbgh.cpp`.
2. **Normal sign inversion** — `epaPenetration` contact points and
   `convexContact` normal were inverted. Fixed: `outPA=sa(nM)`,
   `outPB=sb(-nM)`, `out.normal=nM`. Verified normal `(0,1,0)` correct.
3. **EPA face management** — incremental convex-polytope expansion produced
   duplicated faces and never converged (wrong normal/depth for hull-sphere).
   Replaced with the robust `sampledPenetration` estimator.
4. **Contact-point-as-corner energy injection** — contact point was a box
   corner / off-center face centroid → off-center torque → unbounded angular
   velocity + fall-through. Fixed with the projection-based contact point
   (zero-torque lever arm). This was the root cause of all dynamic-hull
   instability.

## Verification
- **Convex-hull test: 10/10 PASS** — hull rests on box, hull-vs-hull
  separation, hull rests on sphere, raycast hit/miss/distance, no false
  collision when separated.
- **Step 21 physics (hardening): 9/9 PASS** — collision filtering, warm-start
  12-box stack, substep stiff spring, AABB query, contact events, mask fall-through.
- **Step 20 regression: 32/32 PASS** — rotation, OBB/SAT, kinematic, compound,
  raycast, sphereCast, CCD, sleeping, joints, character, cloth, vehicle, debug, ECS.
- CMake Release build clean; `fm_engine_demo` exit 0.

## Lessons
- GJK's 2-point reduction must keep the **closest feature** (both segment
  endpoints), not collapse to one point — otherwise the simplex cannot grow.
- Incremental EPA polytope expansion is fragile (winding, duplication,
  non-convergence). A **sampled supporting-plane estimator** with local
  refinement is robust and, by underestimating depth, never injects energy.
- For stable resting contacts, the contact point must lie on the line through
  the COM parallel to the normal. **Projecting the COM onto the support plane**
  guarantees a zero-torque lever arm for any convex shape — far more robust
  than face centroids or support vertices, which produce off-center torque.
- Hull code is strictly guarded behind `if (type == ConvexHull)`, so the
  existing sphere/box/capsule SAT paths are provably unaffected.
