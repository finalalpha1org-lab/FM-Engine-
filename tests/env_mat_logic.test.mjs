import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const H = require('../web-preview/js/env-mat-helpers.js');

test('Environment presets and GI bounce calculation behave consistently', () => {
  const env = H.createDefaultEnvironment('clear_day');
  assert.equal(env.skyEnabled, true);
  assert.equal(env.skyPreset, 'clear_day');

  H.applyEnvPreset(env, 'sunset');
  assert.equal(env.skyPreset, 'sunset');
  assert.equal(env.giMode, 'sdfgi');
  assert.ok(env.horizonColor[0] > 0.85, 'Sunset horizon should be warm orange-red');

  const g1 = H.evaluateGIKernel({ ...env, giBounces: 1, giMode: 'voxel_gi' });
  const g4 = H.evaluateGIKernel({ ...env, giBounces: 4, giMode: 'voxel_gi' });
  assert.ok(g4.totalIndirectEnergy > g1.totalIndirectEnergy, 'More GI bounces must increase indirect energy');

  const gOff = H.evaluateGIKernel({ ...env, giMode: 'disabled' });
  assert.equal(gOff.totalIndirectEnergy, 0);

  const sDir = H.sunDirectionFromAngles(45, 90);
  assert.ok(Math.abs(sDir[1] - Math.SQRT1_2) < 1e-3);
});

test('TextureCraft / MaterialCraft layered PBR synthesis produces valid maps, WGSL, and PNG exports', () => {
  const mat = H.createMaterial('mossy_brick', 'mat_moss', 'Mossy Brick');
  assert.equal(mat.layers.length, 3);
  const maps = H.synthesizeMaterialMaps(mat, 32);
  assert.equal(maps.width, 32);
  assert.equal(maps.albedo.length, 32 * 32 * 4);
  assert.equal(maps.normal.length, 32 * 32 * 4);

  let avgNz = 0;
  for (let i = 2; i < maps.normal.length; i += 4) avgNz += maps.normal[i];
  avgNz /= (32 * 32);
  assert.ok(avgNz > 180, 'Normal map Z should point predominantly toward +Z');

  const solidMat = H.createMaterial('clean_pbr', 'mat_s', 'Solid');
  solidMat.layers[0].pattern = 'solid';
  const solidMaps = H.synthesizeMaterialMaps(solidMat, 32);
  let diff = 0;
  for (let i = 0; i < 32 * 32 * 4; i += 4) {
    diff += Math.abs(maps.albedo[i] - solidMaps.albedo[i]);
  }
  assert.ok(diff > 100);

  const wgsl = H.emitMaterialWgsl(mat);
  assert.ok(wgsl.includes('eval_pbr_surface'));
  assert.ok(wgsl.includes('Surface Moss'));

  const pkg = H.buildPbrExportFiles(mat, 16);
  assert.ok(pkg['mossy_brick.mcmat'].includes('Mossy Brick'));
  const png = pkg['mossy_brick_albedo.png'];
  assert.equal(png[0], 137);
  assert.equal(png[1], 80);
  assert.equal(png[2], 78);
  assert.equal(png[3], 71);
});
