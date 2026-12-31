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

## 3. The renderer and physics selectors do nothing in the C++ editor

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

## 5. Plan for the remaining A-02 work

1. **Jolt as an optional built-in C++ backend** (user decision: keep Jolt). Source in
   `third_party/Jolt/` (MIT, pinned release). Behind `FM_ENABLE_JOLT` (CMake option,
   and a `build-wasm.sh` switch); everything must build and pass with it off. Expose it
   through the FM physics API (`PhysicsBackend` interface, `PhysicsWorld`,
   `PhysicsBody`, `CollisionSystem`, `Backends/JoltPhysicsBackend`), reusing
   `IPhysicsWorld` instead of adding a second parallel interface. Add the C++ project
   setting `physics/3d/backend`, with values from C++ (`fm`, plus `jolt` only when
   compiled in), and a Project Settings selector fed from that list. Test separately
   on native and Wasm.
2. **Three.js, Babylon.js, Rapier, npm `jolt-physics`, `engine-core.js`:** unreachable
   from the C++ editor (section 2). They will be removed only after the user decides
   (see the open question in the milestone report). Note that `main` `76b5da6` just
   added `tests/playable_runtime.test.mjs`, which tests `FMJsEngine` directly.
3. **WebGL2 renderer** (`web-preview/js/renderer.js`, executes the C++ RHI command
   stream): kept as the Web target.
