import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const GE = require('../web-preview/js/material-graph-engine.js');
const H = require('../web-preview/js/env-mat-helpers.js');
const CS = require('../web-preview/js/craft-shared.js');

test('All Material Graph presets evaluate cleanly to RGBA8 PBR maps', () => {
  const presets = Object.keys(GE.GRAPH_PRESETS);
  assert.equal(presets.length, 13, `Expected 13 material graph templates, got ${presets.length}`);
  for (const presetId of presets) {
    const g = GE.createGraph(presetId);
    assert.ok(g.nodes.some((n) => n.kind === 'OutputPBR'), `Preset ${presetId} must contain OutputPBR`);
    const maps = GE.evaluateGraph(g, 32, { includePreviews: true });
    assert.equal(maps.size, 32);
    assert.equal(maps.width, 32);
    assert.equal(maps.height, 32);
    assert.equal(maps.albedo.length, 32 * 32 * 4);
    assert.equal(maps.normal.length, 32 * 32 * 4);
    assert.equal(maps.roughness.length, 32 * 32 * 4);
    assert.equal(maps.metallic.length, 32 * 32 * 4);
    assert.equal(maps.ao.length, 32 * 32 * 4);
    assert.equal(maps.heightMap.length, 32 * 32 * 4);
    assert.equal(maps.emissive.length, 32 * 32 * 4);

    let avgNz = 0;
    for (let i = 2; i < maps.normal.length; i += 4) avgNz += maps.normal[i];
    avgNz /= (32 * 32);
    assert.ok(avgNz > 180, `Preset ${presetId} normal Z average should point outward (got ${avgNz})`);

    assert.ok(maps.nodePreviews, `Preset ${presetId} should include node preview thumbnails`);
    assert.ok(Object.keys(maps.nodePreviews).length >= g.nodes.length - 1);
  }
});

test('Material Graph node add, param edit, wire, cycle rejection, disconnect, and remove work properly', () => {
  const g = GE.createGraph('clean_pbr');
  const outNode = g.nodes.find((n) => n.kind === 'OutputPBR');
  assert.ok(outNode);
  assert.equal(GE.removeNode(g, outNode.id), false, 'OutputPBR must not be deletable');

  const n1 = GE.addNode(g, 'SolidColor', 20, 20);
  n1.params.color = [0.9, 0.1, 0.1];
  const n2 = GE.addNode(g, 'Invert', 160, 20);
  const w1 = GE.connectWire(g, n1.id, 'color', n2.id, 'in');
  assert.equal(w1.ok, true);
  assert.equal(GE.wouldCreateCycle(g.wires, n2.id, n1.id), true, 'Reverse wire must be flagged as cycle');
  const cycleRes = GE.connectWire(g, n2.id, 'out', n1.id, 'in');
  assert.equal(cycleRes.ok, false, 'Cycle connection must be rejected');

  // Wire red SolidColor -> OutputPBR.albedo and verify rendered albedo changes
  const wRed = GE.connectWire(g, n1.id, 'color', outNode.id, 'albedo');
  assert.equal(wRed.ok, true);
  const redMaps = GE.evaluateGraph(g, 16, { includePreviews: false });
  assert.ok(redMaps.albedo[0] > 200 && redMaps.albedo[1] < 45, 'Red SolidColor should drive output albedo');

  // Change node parameter -> output must change immediately
  n1.params.color = [0.1, 0.85, 0.2];
  const greenMaps = GE.evaluateGraph(g, 16, { includePreviews: false });
  assert.ok(greenMaps.albedo[1] > 180 && greenMaps.albedo[0] < 45, 'Updating node color must update output pixels');

  // Disconnect and delete node cleanly removes wires
  GE.disconnectWire(g, outNode.id, 'albedo');
  assert.equal(g.wires.some((w) => w.to === outNode.id && w.in === 'albedo'), false);
  assert.equal(GE.removeNode(g, n1.id), true);
  assert.equal(g.nodes.some((n) => n.id === n1.id), false);
  assert.equal(g.wires.some((w) => w.from === n1.id || w.to === n1.id), false);

  const wgsl = GE.emitGraphWgsl(g, 'Test Graph');
  assert.ok(wgsl.includes('eval_material_graph'));
});

test('env-mat-helpers exposes .size and builds valid sized PNG exports from pre-synthesized maps', () => {
  const mat = H.createMaterial('mossy_brick', 'mat_export_test', 'Brick Test');
  const maps = H.synthesizeMaterialMaps(mat, 32);
  assert.equal(maps.size, 32);
  assert.equal(maps.width, 32);
  assert.equal(maps.height, 32);

  // Passing maps object directly must NOT collapse to 8x8 PNG
  const pkgFromMaps = H.buildPbrExportFiles(mat, maps);
  const png = pkgFromMaps['brick_test_albedo.png'];
  assert.equal(png[0], 137);
  assert.equal(png[1], 80);
  // Read IHDR width/height (bytes 16..23 big-endian)
  const w = (png[16] << 24) | (png[17] << 16) | (png[18] << 8) | png[19];
  const h = (png[20] << 24) | (png[21] << 16) | (png[22] << 8) | png[23];
  assert.equal(w, 32, 'Exported PNG width should match passed maps (32, not 8)');
  assert.equal(h, 32, 'Exported PNG height should match passed maps (32, not 8)');
});

test('MaterialCraft 36 nodes, content-addressed cache, histogram, and 32 TextureCraft blend modes work cleanly', () => {
  const kinds = Object.keys(GE.NODE_DEFS);
  assert.equal(kinds.length, 36, `Expected 36 node definitions, got ${kinds.length}`);
  assert.equal(GE.BLEND_MODES.length, 32, `Expected 32 TextureCraft blend modes, got ${GE.BLEND_MODES.length}`);

  const hist = GE.computeHistogramBins(new Uint8Array([255, 0, 0, 255, 0, 255, 0, 255]), 16);
  assert.equal(hist.r[15], 1);
  assert.equal(hist.g[15], 1);
  assert.equal(hist.r[0], 1);

  // Exact W3C SoftLight from TextureCraft blend.rs
  assert.ok(Math.abs(GE.blendCh('soft_light', 0.25, 0.3) - (0.25 - 0.4 * 0.25 * 0.75)) < 1e-5, 'SoftLight dark W3C formula');
  assert.ok(Math.abs(GE.blendCh('soft_light', 0.5, 0.7) - (0.5 + 0.4 * (Math.sqrt(0.5) - 0.5))) < 1e-5, 'SoftLight light W3C formula');

  for (const mode of GE.BLEND_MODES) {
    const [r, g, b] = GE.blendRgb32(mode, 0.35, 0.55, 0.75, 0.65, 0.25, 0.45, 0.7, 12345);
    assert.ok(r >= 0 && r <= 1 && g >= 0 && g <= 1 && b >= 0 && b <= 1, `Blend mode ${mode} out of [0,1]`);
  }

  // Exact HistogramScan boundary guards from TextureCraft histogram_scan.rs
  const hsZero = GE.evaluateGraph({
    nodes: [
      { id: 'c', kind: 'SolidColor', params: { color: [1, 1, 1] } },
      { id: 'hs', kind: 'HistogramScan', params: { position: 0.0, contrast: 1.0 } },
      { id: 'out', kind: 'OutputPBR', params: { albedo: [0.5, 0.5, 0.5], roughness: 0.5, metallic: 0 } },
    ],
    wires: [
      { from: 'c', out: 'out', to: 'hs', in: 'in' },
      { from: 'hs', out: 'out', to: 'out', in: 'albedo' },
    ],
  }, 8, { includePreviews: false });
  assert.equal(hsZero.albedo[0], 0, 'HistogramScan position=0 must output black');

  const hsOne = GE.evaluateGraph({
    nodes: [
      { id: 'c', kind: 'SolidColor', params: { color: [0, 0, 0] } },
      { id: 'hs', kind: 'HistogramScan', params: { position: 1.0, contrast: 1.0 } },
      { id: 'out', kind: 'OutputPBR', params: { albedo: [0.5, 0.5, 0.5], roughness: 0.5, metallic: 0 } },
    ],
    wires: [
      { from: 'c', out: 'out', to: 'hs', in: 'in' },
      { from: 'hs', out: 'out', to: 'out', in: 'albedo' },
    ],
  }, 8, { includePreviews: false });
  assert.equal(hsOne.albedo[0], 255, 'HistogramScan position=1 must output white');

  GE.clearCache();
  const graph = {
    nodes: [
      { id: 'b', kind: 'Brick', params: { scaleX: 4, scaleY: 4, mortar: 0.08, seed: 7 } },
      { id: 'n', kind: 'FBMNoise', params: { scale: 4, octaves: 3, gain: 0.5, seed: 19 } },
      { id: 'w', kind: 'Warp', params: { intensity: 0.08 } },
      { id: 'dw', kind: 'DirectionalWarp', params: { intensity: 0.06, angle: 45 } },
      { id: 'bl', kind: 'Blur', params: { radius: 1 } },
      { id: 'sh', kind: 'Sharpen', params: { intensity: 0.8 } },
      { id: 'em', kind: 'Emboss', params: { intensity: 4.0, angle: 45 } },
      { id: 't2', kind: 'Transform2D', params: { scale: 1.5, offsetX: 0.1, offsetY: 0.0, angle: 30 } },
      { id: 'hs', kind: 'HistogramScan', params: { position: 0.5, contrast: 0.7 } },
      { id: 'hb', kind: 'HeightBlend', params: { offset: 0.0, contrast: 0.2 } },
      { id: 'nrm', kind: 'NormalFromHeight', params: { intensity: 1.8, directx: true } },
      { id: 'ao', kind: 'AOFromHeight', params: { depth: 1.2 } },
      { id: 'out', kind: 'OutputPBR', params: { albedo: [0.7, 0.3, 0.2], roughness: 0.6, metallic: 0.1 } },
    ],
    wires: [
      { from: 'b', out: 'out', to: 'w', in: 'in' },
      { from: 'n', out: 'out', to: 'w', in: 'warp' },
      { from: 'w', out: 'out', to: 'dw', in: 'in' },
      { from: 'n', out: 'out', to: 'dw', in: 'warp' },
      { from: 'dw', out: 'out', to: 'bl', in: 'in' },
      { from: 'bl', out: 'out', to: 'sh', in: 'in' },
      { from: 'sh', out: 'out', to: 'em', in: 'in' },
      { from: 'n', out: 'out', to: 'em', in: 'warp' },
      { from: 'em', out: 'out', to: 't2', in: 'in' },
      { from: 't2', out: 'out', to: 'hs', in: 'in' },
      { from: 'hs', out: 'out', to: 'hb', in: 'a' },
      { from: 'n', out: 'out', to: 'hb', in: 'b' },
      { from: 'hb', out: 'out', to: 'nrm', in: 'in' },
      { from: 'hb', out: 'out', to: 'ao', in: 'in' },
      { from: 'hb', out: 'out', to: 'out', in: 'height' },
      { from: 'nrm', out: 'out', to: 'out', in: 'normal' },
      { from: 'ao', out: 'out', to: 'out', in: 'ao' },
      { from: 'hs', out: 'out', to: 'out', in: 'albedo' },
    ],
  };

  const cook1 = GE.evaluateGraph(graph, 16, { includePreviews: false });
  assert.ok(cook1.nodesCooked > 0, 'Initial cook must evaluate nodes');
  const cook2 = GE.evaluateGraph(graph, 16, { includePreviews: false });
  assert.ok(cook2.cacheHits > 0 && cook2.nodesCooked === 0, 'Repeat cook must hit content-addressed cache');

  const wgsl = GE.emitGraphWgsl(graph, 'MaterialCraft Full');
  assert.ok(
    wgsl.includes('fm_warp') && wgsl.includes('fm_blur') &&
    wgsl.includes('fm_sharpen') && wgsl.includes('fm_emboss') &&
    wgsl.includes('fm_normal_from_height')
  );
});

test('8 newly added MaterialCraft nodes evaluate cleanly and emit WGSL helpers', () => {
  const added = ['Shape', 'TileGenerator', 'HSL', 'GrayscaleConversion', 'Curve', 'DirectionalBlur', 'Distance', 'GradientDynamic'];
  for (const kind of added) {
    assert.ok(GE.NODE_DEFS[kind], `Missing NODE_DEFS.${kind}`);
  }
  const g = {
    nodes: [
      { id: 'sh', kind: 'Shape', params: { shape: 'polygon', scale: 0.7, sides: 6 } },
      { id: 'tg', kind: 'TileGenerator', params: { xAmount: 3, yAmount: 3, gap: 0.08 } },
      { id: 'hsl', kind: 'HSL', params: { hue: 0.15, saturation: 1.2, lightness: 0.05 } },
      { id: 'gs', kind: 'GrayscaleConversion', params: { r: 0.3, g: 0.59, b: 0.11 } },
      { id: 'cv', kind: 'Curve', params: { low: 0.1, mid: 0.65, high: 0.95 } },
      { id: 'db', kind: 'DirectionalBlur', params: { angle: 45, radius: 1 } },
      { id: 'ds', kind: 'Distance', params: { threshold: 0.5, range: 0.4 } },
      { id: 'gd', kind: 'GradientDynamic', params: { contrast: 1.1 } },
      { id: 'ed', kind: 'EdgeDamage', params: { width: 0.15, strength: 0.6 } },
      { id: 'sb', kind: 'SlopeBlur', params: { intensity: 0.04, samples: 4 } },
      { id: 'cs', kind: 'ChannelShuffle', params: { rSrc: 1, gSrc: 2, bSrc: 0 } },
      { id: 'out', kind: 'OutputPBR', params: { albedo: [0.5, 0.5, 0.5], roughness: 0.5, metallic: 0 } },
    ],
    wires: [
      { from: 'sh', out: 'out', to: 'ds', in: 'in' },
      { from: 'ds', out: 'out', to: 'db', in: 'in' },
      { from: 'db', out: 'out', to: 'cv', in: 'in' },
      { from: 'tg', out: 'out', to: 'hsl', in: 'in' },
      { from: 'hsl', out: 'out', to: 'cs', in: 'in' },
      { from: 'cs', out: 'out', to: 'gs', in: 'in' },
      { from: 'gs', out: 'out', to: 'gd', in: 'in' },
      { from: 'cv', out: 'out', to: 'gd', in: 'grad' },
      { from: 'gd', out: 'out', to: 'ed', in: 'in' },
      { from: 'ed', out: 'out', to: 'sb', in: 'in' },
      { from: 'cv', out: 'out', to: 'sb', in: 'slope' },
      { from: 'sb', out: 'out', to: 'out', in: 'albedo' },
      { from: 'cv', out: 'out', to: 'out', in: 'height' },
    ],
  };
  const maps = GE.evaluateGraph(g, 16, { includePreviews: true });
  assert.equal(maps.albedo.length, 16 * 16 * 4);
  assert.equal(maps.heightMap.length, 16 * 16 * 4);

  const wgsl = GE.emitGraphWgsl(g, 'MaterialCraft 36 Nodes');
  for (const sym of ['fm_shape_', 'fm_tile_generator', 'fm_hsl', 'fm_grayscale_', 'fm_curve', 'fm_directional_blur', 'fm_distance_field', 'fm_gradient_dynamic', 'fm_edge_damage', 'fm_slope_blur', 'fm_channel_shuffle']) {
    assert.ok(wgsl.includes(sym), `WGSL missing helper ${sym}`);
  }
});

test('craft-shared exposes 21 brush alphas, 17 presets with jFlow, and combineCoverage', () => {
  assert.equal(CS.ALPHA_SHAPES.length, 21, `Expected 21 alpha shapes, got ${CS.ALPHA_SHAPES.length}`);
  assert.equal(CS.BRUSH_PRESETS.length, 17, `Expected 17 brush presets, got ${CS.BRUSH_PRESETS.length}`);
  for (const p of CS.BRUSH_PRESETS) {
    assert.equal(typeof p.jFlow, 'number', `Preset ${p.id} missing numeric jFlow`);
  }
  assert.ok(Math.abs(CS.combineCoverage(0.4, 0.5, 'normal') - 0.7) < 1e-6);
  assert.ok(Math.abs(CS.combineCoverage(0.4, 0.5, 'lighten') - 0.5) < 1e-6);
  assert.ok(Math.abs(CS.combineCoverage(0.4, 0.8, 'add') - 1.0) < 1e-6);

  for (const a of CS.ALPHA_SHAPES) {
    const v = CS.sampleBrushAlpha(a.id, 0.0, 0.0, 0.8, 7, false, 0.0);
    assert.ok(Number.isFinite(v) && v >= 0 && v <= 1, `Alpha ${a.id} center sample out of [0,1]: ${v}`);
  }
  const base = CS.sampleBrushAlpha('soft_round', 0.25, 0.25, 0.5, 1, false, 0.0);
  const inv = CS.sampleBrushAlpha('soft_round', 0.25, 0.25, 0.5, 1, true, 0.0);
  assert.ok(Math.abs((base + inv) - 1.0) < 1e-5, 'alphaInvert should invert coverage');
});

