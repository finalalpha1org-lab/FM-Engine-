# Phase 3 / 4 — Web dependency audit and `engine-core.js` migration assessment

Measured on branch `arena/6d94accc-fm-engine` at `55c6945` (tree of PR #60 + `d7ee65c` + `55c6945`).
Audit only: **nothing was removed**. Every removal below needs explicit approval.

Method: repo-wide `git grep`; esbuild rebuild of the vendor bundle with a metafile (byte-identical
to the committed `web-preview/vendor/`, 1075/1075 files) and its import-graph closure; a jsdom run
of the real `index.html` + real C++ Wasm module with spies on every `window.FMVendor` entry point
and on `FMJsEngine.create` (`.arena/vendor_reach_probe.cjs`, not committed); the
`playable_runtime` scenarios replayed against the C++ module (`.arena/cpp_starter_probe.mjs`).

## 1. Runtime map (what actually runs today)

```
index.html
 ├─ classic scripts: abi.js, wasm.js, material-graph-engine.js, env-mat-helpers.js,
 │   engine-core.js (294,130 B: parsed, defines window.FMJsEngine, never instantiated),
 │   pm-helpers.js, editor-2d.js, flow-editor.js, material-editor.js, craft-*.js,
 │   texturecraft/materialcraft-studio.js, desktop-bridge.js, renderer.js, main.js
 ├─ module: vendor/vendor-entry.js  → window.FMVendor
 │   ├─ static  : CodeMirror 6 (boot chunk, 368,672 B)        USED  (mountCodeMirror)
 │   ├─ dynamic : jszip      97,952 B                          USED  (createZipArchive, web export)
 │   ├─ dynamic : three     745,042 B                          unreachable
 │   ├─ dynamic : babylon 8,292,968 B (964 files)              unreachable
 │   ├─ dynamic : rapier  4,337,149 B                          unreachable
 │   └─ dynamic : jolt-physics (npm) 4,019,010 B               unreachable
 └─ main.js boot(): ed = await FMWasm.load(wasm/fm_engine.js)   ← the C++ editor, the only engine
        renderer : switchRenderer() forces 'fm-rhi' unless ed.isJsFallback (main.js:2779);
                   isJsFallback exists only on FMJsEngine (engine-core.js:4846)
        physics  : C++ backends "jolt" (third_party/Jolt 5.7.0, default) and "fm";
                   vendor.createPhysicsAdapter is wired only if ed.setPhysicsAdapterFactory
                   exists (main.js:3069) — only FMJsEngine has it

player.html (exported games, player-files.json): abi.js, wasm.js, material-graph-engine.js,
    env-mat-helpers.js, renderer.js, player.js, wasm/fm_engine.js — no vendor, no engine-core.js.
desktop fm_editor: fm-suite.yml:98 stages web-preview/js AND web-preview/vendor (21 MB) into editor/.
```

Probe result (jsdom, real Wasm, New Project → renderer toolbar three/babylon/fm-rhi/three → physics
jolt/fm → Play/Stop): the only vendor call is `mountCodeMirror()`; `createThreeRenderer`,
`createBabylonRenderer`, `createPhysicsAdapter` and `FMJsEngine.create` were **never called**;
the "Open-source stack ready: Three.js, Babylon.js, Jolt Physics WASM, Rapier…" boot line never
appears. `tests/web/boot_no_fallback.cjs` (in CI) already asserts the JS engine is never created.

## 2. Dependency usage matrix

| Dependency | Version | Shipped | References (source) | Tests / CI | Status | If removed |
|---|---|---|---|---|---|---|
| **three** | 0.188.0 | vendor chunk 745 KB; also in desktop editor package | `package.json`, `bun.lock`, `src-web/vendor-entry.js`, `src-web/renderers/three-adapter.js` (1035 lines), `THIRD_PARTY_NOTICES.md:7`; option labels `index.html:754,903`, meta `index.html:7,9`; `'three'` defaults `main.js:306,388,406,474,2620,3097`, `pm-helpers.js:83`, `ProjectManager.h:36,47,74-104,152` | strings only: `pm_logic.test.mjs:10-45`, `project_manager_test.cpp:23-24`; no test loads Three | **Obsolete** (unreachable with the C++ editor) | Nothing functional. Must update: vendor-entry + rebuild, UI options, `'three'` defaults (→ `fm-rhi`) in JS and `ProjectManager.h`, the 2 tests, notices. Saved projects with `rendering/backend = three` already render with FM RHI; keep reading the value and map it. |
| **@babylonjs/core** | 9.40.0 | 964 files / 8.29 MB (+8 orphan chunks) | `package.json`, `bun.lock`, `vendor-entry.js`, `babylon-adapter.js` (747 lines), notices:8, `index.html:756,904` | none | **Obsolete** | Same as three. Largest win: −964 files. |
| **@dimforge/rapier3d-compat** | 0.21.0 | 4.34 MB chunk | `package.json`, `bun.lock`, `vendor-entry.js`, `rapier-adapter.js` (126 lines), notices:10, meta `index.html:7,9`, text `WebEditor.h:476` ("Jolt/Rapier/FM"), stale comments `IPhysicsWorld.h:4,114,216-217` | `ui_smoke.cjs:81` asserts *no* rapier option; `physics_backends_test:240` treats "rapier" as an invalid id | **Obsolete** — Jolt (native) + fm cover the physics API; C++ never offered rapier | Nothing. Fix the texts/comments. |
| **jolt-physics** (npm) | 1.1.2 (Emscripten build of JoltPhysics, MIT) | 4.02 MB chunk | `package.json`, `bun.lock`, `vendor-entry.js`, `jolt-adapter.js` (150 lines), notices:9, docs | none | **Obsolete, duplicate** of the native Jolt 5.7.0 compiled into `fm_engine.js` (`third_party/Jolt`, `FM_ENABLE_JOLT`) | Nothing. **Not** `third_party/Jolt/` — that stays. |
| **jszip** | 3.10.2 | 98 KB chunk | `vendor-entry.js`, `main.js:2925` | — | **Active** (web ZIP export) | Web "export .zip" breaks. Keep. |
| **CodeMirror 6** | (boot chunk) | 369 KB | `mountCodeMirror` ×2 | ui_smoke uses the textarea path | **Active** | Keep (user constraint). |
| **esbuild** | 0.28.2 | dev only | `scripts/build-vendor.mjs` (`npm run build`) | no workflow runs `build-vendor`; vendor is committed | build tool | Needed to rebuild vendor after any change. |
| **engine-core.js** | 4,938 lines | 294 KB, loaded on every editor boot; also in desktop editor | `index.html:981`; `package.json` lint `node --check`; `boot_no_fallback.cjs:41-43` (spy, optional: `&& w.FMJsEngine`); `ui_smoke.cjs` evals all page scripts; `playable_runtime.test.mjs`; `tools/audit/ui_command_probe.mjs` skips it | `playable_runtime.test.mjs` is **not run** by lint or any workflow | **Dead code at runtime**, kept as a test subject | Editor: nothing (no caller of `FMJsEngine`, `packFM`, `unpackFM`, `compileScript` outside the file). Lost: the JS-only starter arena game and its 3 tests (see §4). |

Workflows: no workflow installs three/babylon/rapier/jolt-physics or runs `build-vendor`;
`web-preview.yml:252-253` copies `vendor/` to Pages, `fm-suite.yml:98` copies it into the desktop
editor. `server.js:62` only serves `/vendor/*` as static files.

## 3. Misleading UI / text found

1. **Renderer dropdown shows a renderer that is not running.** `sel-renderer` / `np-renderer` offer
   Three.js / Babylon.js; `refresh()` displays the project value (`main.js:672-674`) while
   `switchRenderer()` always renders with FM RHI (`main.js:2779`). Probe: toolbar set to
   "babylon" stays displayed as "babylon" with FM RHI rendering. Also observed: New Project with
   renderer = babylon opens with the toolbar on "three".
2. `index.html:7,9` meta/og description: "powered by Three.js, Babylon.js, Jolt Physics, Rapier 3D…".
3. `main.js:3071` boot line lists Three.js/Babylon.js/Rapier — unreachable with the C++ editor.
4. `WebEditor.h:476` RigidBody3D description "simulated by Jolt/Rapier/FM physics".
5. `IPhysicsWorld.h:4,114,216-217` stale comments.
6. Default renderer `'three'` in `ProjectManager.h` templates and `pm-helpers.js:83` labels.

## 4. `tests/playable_runtime.test.mjs` / `FMJsEngine` (Phase 4)

Added in `76b5da6`; runs `material-graph-engine.js`, `env-mat-helpers.js`, `engine-core.js` in a
`node:vm` context and drives `FMJsEngine.create()`. Local: 3/3 pass. **Not in any CI path.**

What it covers — all of it JS-only behaviour that the shipped editor does not run:

| Test | JS API used | C++ module today |
|---|---|---|
| starter_3d has 7 PBR materials on arena geometry (Ground, ArenaWallNorth, PillarLeft/Right, JumpPlatform, Player, WoodCrate, SteelCrate, GoalOrb) | `projectNewWithTemplate`, `snapshot().materials`, `getRenderScene()` | `project.new_template starter_3d`: 6 nodes (Main, SunLight, WorldEnv, MainCamera, Ground, Player), 6 materials; 7 of the 9 arena nodes do not exist; no `getRenderScene` |
| Player W/Space move + jump, grounded, spawn crate, Stop restores | `key`, `tick`, `playerGrounded`, `spawnRuntimeCrate`, `drainGameEvents`, `game.play/stop` | `game.play/stop`, `tick`, `key` exist; Player (CharacterBody3D) has no built-in controller; no `playerGrounded`, `spawnRuntimeCrate`, `drainGameEvents` |
| GoalOrb pickup +100, orb relocates, `resetPlay` | `setTransformLive`, `playScore`, `resetPlay` | none of these exist |

The JS engine hard-codes this game in the engine itself (`engine-core.js` ~2252-3445: player
controller, push-out collision, respawn, orb pickup, score, events). C++ already has the generic
pieces to express it as **content** instead: FM script `key()` (`WebEditor.h:4994`) and
`set velocity`, Flow `OnKeyPressed` / `keyDown` (`WebEditor.h:4455`), CharacterBody3D signals
`grounded_changed`/`jumped`, `body_entered`, CharacterController.h, physics backends jolt/fm.

**Assessment:** migration is feasible without losing functionality, but it is feature work, not a
test rewrite, and must not be done by special-casing this demo inside C++:
1. C++ `starter_3d` template: add the arena nodes and the 7th (emissive) material as template data.
2. Player controller as an FM script (or Flow) asset shipped with the template, using existing
   `key()`/velocity; verify CharacterBody3D grounding/jump on both backends (jolt, fm).
3. GoalOrb pickup/score via Area/`body_entered` + script state; relocation in script.
4. Runtime spawn and reset: use existing scene commands during play if sufficient, otherwise a
   small generic command — decide after step 1-3.
5. Port the 3 tests to the Wasm module (style of `tests/web/e2e_wasm.mjs`) and add them to CI.
6. Only then remove `engine-core.js` (script tag, lint entry, `boot_no_fallback` spy, test).

Until step 5, `engine-core.js` should stay (user constraint) as the behavioural spec, but it need
not be loaded by `index.html`; dropping only the `<script>` tag is independently safe (no caller).

## 5. Recommended removal order (each step separately approved, with CI)

1. Text fixes (§3 items 2-5) and make the renderer selector truthful (only `fm-rhi`, or disable
   the others with "not available in the C++ editor"); map legacy `three`/`babylon` settings to
   `fm-rhi` on load; change `'three'` defaults. Update `pm_logic.test.mjs`, `project_manager_test`.
2. Remove Rapier + npm jolt-physics: `vendor-entry.js` exports, `src-web/physics/*`,
   `package.json`, `bun.lock`, notices lines 9-10; rebuild vendor. −8.36 MB.
3. Remove Three + Babylon the same way (`src-web/renderers/*`). −9.04 MB, −965 files.
4. Stop loading `engine-core.js` in `index.html` (keep the file + test).
5. §4 migration, then remove `engine-core.js`.

Risks: saved projects carry `rendering/backend = three|babylon` (keep accepting the value);
`THIRD_PARTY_NOTICES.md` must stay in sync with what ships (licence terms unchanged); the desktop
editor package shrinks accordingly (fm-suite.yml copies `vendor/`); vendor rebuild must be
reproducible (`npm run build`, esbuild 0.28.2).
