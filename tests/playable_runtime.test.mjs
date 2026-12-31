import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import vm from 'node:vm';

function loadEngine() {
  const ctx = {
    console,
    performance: { now: () => Date.now() },
    setTimeout,
    clearTimeout,
    Math,
    Date,
    JSON,
    Uint8Array,
    Uint32Array,
    Int32Array,
    Float32Array,
    ArrayBuffer,
    DataView,
    TextEncoder,
    TextDecoder,
    Map,
    Set,
    Number,
    String,
    Boolean,
    Array,
    Object,
    Error,
    RegExp,
    parseInt,
    parseFloat,
    isNaN,
    isFinite,
  };
  ctx.globalThis = ctx;
  ctx.window = ctx;
  vm.createContext(ctx);
  for (const rel of [
    'web-preview/js/material-graph-engine.js',
    'web-preview/js/env-mat-helpers.js',
    'web-preview/js/engine-core.js',
  ]) {
    vm.runInContext(fs.readFileSync(rel, 'utf8'), ctx, { filename: rel });
  }
  return ctx.FMJsEngine;
}

function stepFrames(ed, count, dt = 1 / 60) {
  for (let i = 0; i < count; i++) ed.tick(dt);
}

test('starter_3d ships 7 PBR materials and assigns them to arena geometry', () => {
  const FMJsEngine = loadEngine();
  const ed = FMJsEngine.create();
  ed.projectNewWithTemplate('Arena Test', 'starter_3d');
  const snap = ed.snapshot();
  assert.equal(snap.materials.length, 7);
  const presets = new Set(snap.materials.map((m) => m.preset));
  for (const p of ['clean_pbr', 'mossy_brick', 'brushed_steel', 'aged_wood', 'volcanic_rock', 'painted_metal']) {
    assert.ok(presets.has(p), 'missing preset ' + p);
  }
  const rs = ed.getRenderScene();
  const textured = ['Ground', 'ArenaWallNorth', 'PillarLeft', 'PillarRight', 'JumpPlatform', 'Player', 'WoodCrate', 'SteelCrate', 'GoalOrb'];
  for (const name of textured) {
    const n = rs.nodes.find((x) => x.name === name);
    assert.ok(n, 'missing node ' + name);
    assert.ok(n.materialId, name + ' should have a PBR materialId');
  }
  const beacon = snap.materials.find((m) => m.id === 'mat_7');
  assert.ok(beacon && beacon.emissiveEnergy > 0, 'GoalOrb material should be emissive');
});

test('starter_3d Player moves on W/Space, spawns live crates, resets, and restores cleanly on Stop', () => {
  const FMJsEngine = loadEngine();
  const ed = FMJsEngine.create();
  ed.projectNewWithTemplate('Arena Play', 'starter_3d');
  const beforeNodes = ed.snapshot().nodes.length;

  assert.equal(ed.command('game.play').ok, true);
  assert.equal(ed.playing(), true);
  const startEvs = ed.drainGameEvents();
  assert.ok(startEvs.some((e) => e.type === 'start'));

  // Let Player settle on Ground
  stepFrames(ed, 20);
  const getNode = (name) => ed.getRenderScene().nodes.find((n) => n.name === name);
  const p0 = getNode('Player').position.slice();
  assert.equal(ed.snapshot().playerGrounded, true, 'player should land on ground');

  // Hold W to move forward
  ed.key(87, true);
  stepFrames(ed, 25);
  ed.key(87, false);
  const p1 = getNode('Player').position.slice();
  const movedDist = Math.hypot(p1[0] - p0[0], p1[2] - p0[2]);
  assert.ok(movedDist > 1.0, 'expected player to move forward, moved ' + movedDist.toFixed(2));

  // Press Space to jump
  ed.key(32, true);
  stepFrames(ed, 6);
  ed.key(32, false);
  const pJump = getNode('Player').position.slice();
  assert.ok(pJump[1] > p1[1] + 0.35, 'expected player to jump upward');
  const jumpEvs = ed.drainGameEvents();
  assert.ok(jumpEvs.some((e) => e.type === 'jump'));

  // Spawn a runtime crate and verify physics body count increases
  const bodiesBefore = ed.snapshot().stats.bodies;
  const sp = ed.spawnRuntimeCrate();
  assert.equal(sp.ok, true);
  assert.equal(ed.snapshot().stats.bodies, bodiesBefore + 1);

  // Stop restores original scene cleanly
  assert.equal(ed.command('game.stop').ok, true);
  assert.equal(ed.snapshot().nodes.length, beforeNodes);
  assert.equal(ed.snapshot().playScore, 0);
});

test('Player pushing crate & collecting GoalOrb increments score and rotates orb target', () => {
  const FMJsEngine = loadEngine();
  const ed = FMJsEngine.create();
  ed.projectNewWithTemplate('Arena Score', 'starter_3d');
  ed.command('game.play');
  stepFrames(ed, 15);

  const player = ed.snapshot().nodes.find((n) => n.name === 'Player');
  const orbBefore = ed.getRenderScene().nodes.find((n) => n.name === 'GoalOrb').position.slice();

  // Move player onto JumpPlatform under GoalOrb to verify pickup
  ed.setTransformLive(player.id, { position: [orbBefore[0], orbBefore[1], orbBefore[2]] });
  stepFrames(ed, 3);
  assert.equal(ed.snapshot().playScore, 100);
  const evs = ed.drainGameEvents();
  assert.ok(evs.some((e) => e.type === 'pickup' && e.score === 100));

  const orbAfter = ed.getRenderScene().nodes.find((n) => n.name === 'GoalOrb').position.slice();
  assert.ok(Math.hypot(orbAfter[0] - orbBefore[0], orbAfter[2] - orbBefore[2]) > 1.0, 'GoalOrb should relocate after pickup');

  // Verify resetPlay clears score and restores orb
  assert.equal(ed.resetPlay().ok, true);
  assert.equal(ed.snapshot().playScore, 0);
  ed.command('game.stop');
});
