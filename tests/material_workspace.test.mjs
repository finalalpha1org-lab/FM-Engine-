import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const H = require('../web-preview/js/env-mat-helpers.js');

function avgChan(buf, ch = 0) {
  let s = 0;
  const n = buf.length / 4;
  for (let i = ch; i < buf.length; i += 4) s += buf[i];
  return s / n;
}

test('CHANNEL_KEYS and normalizeLayerChannels cover all 7 PBR channels safely', () => {
  assert.deepEqual(
    H.CHANNEL_KEYS,
    ['color', 'metal', 'rough', 'normal', 'height', 'alpha', 'emissive']
  );
  assert.ok(H.LAYER_PATTERNS.includes('decal'));
  assert.ok(H.BLEND_MODES.includes('linear_burn'));

  const def = H.normalizeLayerChannels({});
  assert.equal(def.color, true);
  assert.equal(def.rough, true);
  assert.equal(def.metal, true);
  assert.equal(def.normal, true);
  assert.equal(def.height, true);
  assert.equal(def.alpha, true);
  assert.equal(def.emissive, false);

  const custom = H.normalizeLayerChannels({
    channels: { color: false, rough: true, metal: false, emissive: true },
  });
  assert.equal(custom.color, false);
  assert.equal(custom.rough, true);
  assert.equal(custom.metal, false);
  assert.equal(custom.emissive, true);
});

test('channel routing, fill, emissive, and linear_burn work without corrupting base maps', () => {
  const mat = H.createMaterial('clean_pbr', 'mat_rt', 'Routing Test');
  mat.baseColor = [0.6, 0.6, 0.6];
  mat.roughness = 0.2;
  mat.metallic = 0.0;
  mat.layers = [
    {
      id: 'l_base',
      name: 'Base',
      pattern: 'solid',
      blendMode: 'normal',
      enabled: true,
      opacity: 1.0,
      fill: 1.0,
      color: [0.6, 0.6, 0.6],
      roughness: 0.2,
      metallic: 0.0,
      channels: { color: true, metal: true, rough: true, normal: true, height: true, alpha: false, emissive: false },
    },
  ];
  const baseMaps = H.synthesizeMaterialMaps(mat, 16);

  // Add a second layer routed ONLY to roughness + emissive (color disabled)
  mat.layers.push({
    id: 'l_coat',
    name: 'Roughness Emissive Only',
    pattern: 'solid',
    blendMode: 'normal',
    enabled: true,
    opacity: 1.0,
    fill: 1.0,
    color: [0.95, 0.05, 0.05],
    roughness: 0.9,
    metallic: 1.0,
    channels: { color: false, metal: false, rough: true, normal: false, height: false, alpha: false, emissive: true },
  });
  const routedMaps = H.synthesizeMaterialMaps(mat, 16);

  // Color & metallic should remain unchanged because color/metal chips are off
  assert.ok(Math.abs(avgChan(routedMaps.albedo, 0) - avgChan(baseMaps.albedo, 0)) < 1.5);
  assert.ok(Math.abs(avgChan(routedMaps.metallic, 0) - avgChan(baseMaps.metallic, 0)) < 1.5);
  // Roughness & emissive should reflect the routed layer
  assert.ok(avgChan(routedMaps.roughness, 0) > avgChan(baseMaps.roughness, 0) + 100);
  assert.ok(avgChan(routedMaps.emissive, 0) > avgChan(baseMaps.emissive, 0) + 80);

  // Fill = 0.25 reduces roughness delta vs Fill = 1.0
  mat.layers[1].fill = 0.25;
  const lowFillMaps = H.synthesizeMaterialMaps(mat, 16);
  assert.ok(avgChan(lowFillMaps.roughness, 0) < avgChan(routedMaps.roughness, 0) - 50);

  // Linear burn darkens albedo compared to normal blend
  mat.layers[1].fill = 1.0;
  mat.layers[1].channels = { color: true, metal: false, rough: false, normal: false, height: false, alpha: false, emissive: false };
  mat.layers[1].color = [0.7, 0.7, 0.7];
  mat.layers[1].blendMode = 'normal';
  const normalMaps = H.synthesizeMaterialMaps(mat, 16);
  mat.layers[1].blendMode = 'linear_burn';
  const burnMaps = H.synthesizeMaterialMaps(mat, 16);
  assert.ok(avgChan(burnMaps.albedo, 0) < avgChan(normalMaps.albedo, 0) - 20);
});

test('solo, maskInvert, reversed order, and decal layer execute cleanly in Node', () => {
  const mat = H.createMaterial('mossy_brick', 'mat_ord', 'Order Test');
  mat.layers.push({
    id: 'l_decal',
    name: 'Label Decal',
    kind: 'decal',
    pattern: 'decal',
    text: 'FM 01',
    enabled: true,
    opacity: 0.85,
    color: [0.9, 0.9, 0.1],
    channels: { color: true, metal: false, rough: true, normal: false, height: false, alpha: false, emissive: false },
  });

  // Normal vs reversed order must both synthesize valid finite buffers (including emissive)
  const forward = H.synthesizeMaterialMaps(mat, 16);
  const reversedMat = { ...mat, layers: [...mat.layers].reverse() };
  const reversed = H.synthesizeMaterialMaps(reversedMat, 16);

  for (const key of ['albedo', 'normal', 'roughness', 'metallic', 'ao', 'heightMap', 'emissive']) {
    assert.equal(forward[key].length, 16 * 16 * 4);
    assert.equal(reversed[key].length, 16 * 16 * 4);
    assert.ok(Number.isFinite(avgChan(forward[key], 0)));
    assert.ok(Number.isFinite(avgChan(reversed[key], 0)));
  }

  // Solo isolates the targeted layer
  const soloMat = {
    ...mat,
    layers: [
      { id: 'a', pattern: 'solid', enabled: true, opacity: 1, color: [0.1, 0.1, 0.9], solo: false },
      { id: 'b', pattern: 'solid', enabled: true, opacity: 1, color: [0.95, 0.05, 0.05], solo: true },
    ],
  };
  const soloMaps = H.synthesizeMaterialMaps(soloMat, 16);
  assert.ok(avgChan(soloMaps.albedo, 0) > 200, 'Solo layer red should dominate');
  assert.ok(avgChan(soloMaps.albedo, 2) < 30, 'Non-solo blue layer should be excluded');

  // maskEnabled = false vs maskInvert = true with checker mask on solid layer
  const maskBase = {
    ...mat,
    baseColor: [0.0, 0.0, 0.0],
    layers: [
      { id: 'm1', pattern: 'solid', maskType: 'checker', enabled: true, opacity: 1, color: [1, 1, 1], maskEnabled: false, maskInvert: false, scale: 4 },
    ],
  };
  const unmasked = H.synthesizeMaterialMaps(maskBase, 16);
  assert.ok(avgChan(unmasked.albedo, 0) > 240, 'Disabled mask should apply layer solidly');

  maskBase.layers[0].maskEnabled = true;
  const maskedA = H.synthesizeMaterialMaps(maskBase, 16);
  maskBase.layers[0].maskInvert = true;
  const maskedB = H.synthesizeMaterialMaps(maskBase, 16);
  assert.notEqual(maskedA.albedo[0], maskedB.albedo[0], 'Inverting mask must invert pixel output');
});
