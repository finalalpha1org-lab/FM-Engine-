# Phase 1 / A-02 — Web architecture and dependency audit

Branch `arena/6d94accc-fm-engine`, measured on `27194bf` (`main` `76b5da6` merged).
Every claim below was checked with a command or test on that tree. Nothing has been
deleted yet: this document is the evidence for each keep/remove decision.

## 1. JS fallback engine: removed from boot (done)

`web-preview/js/main.js` `boot()` used to catch *any* Wasm loader error and silently
start `FMJsEngine` (`engine-core.js`, 4,938 lines) instead. The loader log showed only
"Native C++ Wasm module not found (…). Starting FM Engine open-source web host…".

The fallback is now gone. If `wasm/fm_engine.js` cannot be loaded, the page:

- shows the exact `FMWasm.load` error in `#boot-error`: HTTP status, ABI mismatch,
  sha256 mismatch, truncation, or invalid payload;
- writes the build command (`bash web-preview/build-wasm.sh`) to the loader log;
- keeps the Project Manager and editor hidden.

`tests/web/boot_no_fallback.cjs` (CI job `build`, step "Boot without the Wasm module")
covers three cases: missing module (HTTP 404), stale module (ABI 1 vs 5), and the
real module.

| Run | Result |
|---|---|
| New `main.js` | 11 passed / 0 failed |
| Old `main.js` (control) | 2 passed / 9 failed: the JS engine started, the Project Manager opened, and no error was shown |

## 2. What each web dependency is used for

The vendor bundle (`src-web/vendor-entry.js` → `web-preview/vendor/`, committed, 21 MB)
exposes five entry points on `window.FMVendor`.

| Entry point | Package | Bundle size | Called from | Reachable with the C++ editor? |
|---|---|---:|---|---|
| `mountCodeMirror` | `@codemirror/*` 6 | in `vendor-entry.js` (368 KB) | `main.js:2823` script editor | **Yes.** Keep (user decision). |
| `createZipArchive` | `jszip` 3 | ~98 KB chunk | `main.js:2896` material → PBR ZIP export | **Yes.** Keep. |
| `createThreeRenderer` | `three` 0.188 | 745 KB chunk + `src-web/renderers/three-adapter.js` (1,035 lines) | `main.js:2776` `switchRenderer('three')` | **No.** `main.js:2750` forces `fm-rhi` unless `ed.isJsFallback` |
| `createBabylonRenderer` | `@babylonjs/core` 9 | 4.98 MB chunk + `babylon-adapter.js` (747 lines) | `main.js:2779` `switchRenderer('babylon')` | **No.** Same guard. |
| `createPhysicsAdapter('jolt')` | `jolt-physics` 1.1 (JS/Wasm build) | 4.02 MB chunk + `jolt-adapter.js` (150 lines) | `main.js:3036` → `ed.setPhysicsAdapterFactory` | **No.** Only `FMJsEngine` has `setPhysicsAdapterFactory` (`engine-core.js:4926`). |
| `createPhysicsAdapter('rapier')` | `@dimforge/rapier3d-compat` 0.21 | 4.34 MB chunk + `rapier-adapter.js` (126 lines) | same | **No.** Same. |

No other HTML page, the player (`js/player.js`), the desktop shell or the exporter
references `engine-core.js`, `FMJsEngine`, Three.js, Babylon.js, Rapier or the npm
Jolt build.

## 3. The renderer and physics selectors did nothing in the C++ editor (physics: fixed in section 5)

Probed against the built `fm_editor.wasm` (ABI 5) through the real loader:

```
project.set physics/3d/backend = jolt   -> {"ok":false,"error":"unknown project setting 'physics/3d/backend'"}
project.set physics/3d/backend = rapier -> {"ok":false,"error":"unknown project setting 'physics/3d/backend'"}
project.set rendering/backend  = three  -> {"ok":false,"error":"unknown project setting 'rendering/backend'"}
C++ physics settings: physics/3d/default_gravity, physics/common/physics_ticks_per_second
```

- **New Project dialog** (`index.html:910`): "Physics Engine: Jolt Physics WASM / Rapier
  3D WASM / FM Reference Physics". The value is sent to C++ (`main.js:385`), which
  rejects it.
- **Viewport toolbar** (`index.html:758`): `sel-physics` Jolt / Rapier / FM Ref, and the
  renderer selector FM RHI / Babylon.js. Neither has any effect.
- **Play mode** always runs `fm::PhysicsWorld` (`WebEditor.h:4816`, `runWorld_`).

These are fake controls in the sense of the Phase 0 register. The Jolt C++ backend
below makes the physics selector real. The renderer selector should list only
backends that C++ can actually drive.

## 4. C++ physics today

| File | State |
|---|---|
| `engine/physics/Physics.h` (2,361 lines) | `fm::PhysicsWorld`: the only solver used by the editor, the player and the tests |
| `engine/physics/IPhysicsWorld.h` (224 lines) | Abstract world interface ("custom, Jolt, Rapier"). `CustomPhysicsWorld` delegates to `PhysicsWorld`. Used only by `tests/physics_backend_test.cpp`. |
| `engine/physics/BulletBackend.h` | `-DFM_ENABLE_BULLET` stub adapter. Bullet is never vendored or linked. Used only by `tests/lua_bullet_stub_test.cpp`. |
| `third_party/` | no Jolt source |

## 5. Jolt Physics integration (done, A-02 step 2)

### Layout

| Path | Role |
|---|---|
| `third_party/Jolt/` | Jolt Physics v5.7.0, the `Jolt/` directory plus `LICENSE` (MIT). One upstream edit: `Core/Core.h` also selects `JPH_PLATFORM_WASM` for `__wasi__`. |
| `engine/physics/api/PhysicsBackend.h` | `fm::physics::PhysicsBackend`, the interface each solver implements (bodies, shapes, step, raycast, contact pairs) |
| `engine/physics/api/CollisionSystem.h` | per-step contact pairs -> `body_entered` / `body_exited` events, the same for every backend |
| `engine/physics/api/PhysicsWorld.h` | facade: `availableBackends()`, `defaultBackend()`, `create(id)` (no silent fallback), `step()`, `PhysicsBody` handle |
| `engine/physics/Backends/FMPhysicsBackend.h` | `"fm"`: the existing `fm::PhysicsWorld`, always compiled |
| `engine/physics/Backends/JoltPhysicsBackend.{h,cpp}` | `"jolt"`: only with `FM_ENABLE_JOLT=1`; thread pool on desktop, single-threaded job system on the Web |

`IPhysicsWorld` was not extended: its `body(id)` returns `fm::RigidBody*`, which only the
FM solver can provide.

### Switch: `FM_ENABLE_JOLT` (default 1 / ON)

| Build | How | Without Jolt |
|---|---|---|
| CMake | `option(FM_ENABLE_JOLT ON)` -> `fm_jolt` static library + `fm_physics_backends` interface target | `-DFM_ENABLE_JOLT=OFF` |
| Wasm | `web-preview/build-wasm.sh` (zig objects cached in `wasm/obj/jolt/`; `JobSystemThreadPool.cpp`, `Compute/{DX12,VK,MTL}`, `Renderer/` not compiled) | `FM_ENABLE_JOLT=0` |
| ASan tests | `tools/ci/web_cpp_tests.sh` (Jolt built once by `tools/ci/build_jolt.sh`) | `FM_ENABLE_JOLT=0` |
| CI | `web-preview.yml` `cpp-tests` matrix `jolt: [1, 0]` | |

### Project setting `physics/3d/backend`

- New projects use `defaultBackend()`: `jolt` when compiled in, otherwise `fm`.
- Older project files have no key and load as `fm`, so their behaviour does not change.
- `fm-ref` is an alias of `fm`. Unknown or not-compiled ids are rejected with the list of
  available backends.
- A project file that names a backend the build lacks keeps that choice, logs a warning,
  and **Run fails** with `cannot run: …`. FM never switches solver silently.
- Both selectors (New Project, viewport toolbar) are filled from
  `snapshot().physicsBackends`. Rapier is no longer offered.

### Bugs found and fixed while testing both backends on the same scenarios

1. **FM boxes fell through the floor** unless they sat above the floor's centre
   (pre-existing, `fm::PhysicsWorld`). `obbOBB` put the contact point at the midpoint of
   the two box centres. With an offset that lever arm is off-normal, so each impulse spun
   the box until it tipped through. It now uses the centroid of the corners inside the
   other box. The same function tested `a2 x b2` twice and never `a2 x b1`; fixed.
   Probe at x = 1, 2, 3, -5, 5: before, y ≈ -16 after 2 s; after, y = 0.489. The 400-box
   pile went from 396 bodies below the floor to 41 (a dense 4-layer pile in a 10×10 area
   still loses some bodies with the FM solver, but none with Jolt).
2. **False `body_exited`** when an FM body fell asleep on a static floor. Pairs were kept
   only if both bodies slept; static bodies now count as at rest.
3. **`step(dt <= 0)` / NaN dt, non-finite impulse/velocity/position** in the FM backend
   moved time backwards or produced NaN; they are now rejected.
4. Jolt backend: members allocated before `RegisterDefaultAllocator()` (segfault); the
   object-vs-broadphase table built before the layers were configured (nothing collided);
   8 MB temp allocator without fallback (abort on the 400-body pile); Jolt's default
   `max(a,b)` restitution made a box bounce off a bouncy floor, unlike FM's `min` rule.
   Jolt now uses FM's `min` combine rule for friction and restitution.

FM physics regression check (unchanged failures before/after): `physics_correctness_test`
30/2, `physics_stability_test` 23/1 (the same pre-existing "force cleared on wake" checks),
`physics_hardening_test` all pass, `physics_cone_joint_test` 27/0, `physics_backend_test` 50/0.

## 6. Plan for the remaining A-02 work

1. *(done, section 5)* **Jolt as an optional built-in C++ backend** (user decision: keep Jolt). Source in
   `third_party/Jolt/` (MIT, pinned release). Behind `FM_ENABLE_JOLT` (CMake option,
   and a `build-wasm.sh` switch); everything must build and pass with it off. Expose it
   through the FM physics API (`PhysicsBackend` interface, `PhysicsWorld`,
   `PhysicsBody`, `CollisionSystem`, `Backends/JoltPhysicsBackend`). Add the C++ project
   setting `physics/3d/backend`, with values from C++ (`fm`, plus `jolt` only when
   compiled in), and a Project Settings selector fed from that list. Test separately
   on native and Wasm.
2. **Three.js, Babylon.js, Rapier, npm `jolt-physics`, `engine-core.js`:** unreachable
   from the C++ editor (section 2). They will be removed only after the user decides
   (see the open question in the milestone report). Note that `main` `76b5da6` just
   added `tests/playable_runtime.test.mjs`, which tests `FMJsEngine` directly.
3. **WebGL2 renderer** (`web-preview/js/renderer.js`, executes the C++ RHI command
   stream): kept as the Web target.
