// TextureCraft / MaterialCraft exports → FM materials (web-preview/js/craft-material-link.js).
// Pure parts + the full onExport/rehydrate path against the real C++ engine (wasm/fm_engine.js).
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { createRequire } from 'node:module';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { webcrypto } from 'node:crypto';

const require = createRequire(import.meta.url);
const L = require('../web-preview/js/craft-material-link.js');
const pm = require('../web-preview/js/pm-helpers.js');
const WEB = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../web-preview') + '/';

test('classifyMap: channel tokens, packed maps, set names', () => {
  const c = (n) => { const r = L.classifyMap(n); return r && [r.set, r.takes.map((t) => t.join(':')).join(',')]; };
  assert.deepEqual(c('Wood_BaseColor.png'), ['Wood', 'baseColor:rgb']);
  assert.deepEqual(c('Wood_Base_Color.png'), ['Wood', 'baseColor:rgb']);
  assert.deepEqual(c('wood-albedo.jpg'), ['wood', 'baseColor:rgb']);
  assert.deepEqual(c('Rock_Normal.png'), ['Rock', 'normal:rgb']);
  assert.deepEqual(c('Rock_NormalDX.png'), ['Rock', 'normal:dx']);
  assert.deepEqual(c('Rock_Normal_DirectX.png'), ['Rock', 'normal:dx']);
  assert.deepEqual(c('Rock_Roughness.png'), ['Rock', 'roughness:r']);
  assert.deepEqual(c('Rock_Glossiness.png'), ['Rock', 'roughness:1-r']);
  assert.deepEqual(c('Metal_Metalness.png'), ['Metal', 'metallic:r']);
  assert.deepEqual(c('Metal_AO.png'), ['Metal', 'ambientOcclusion:r']);
  assert.deepEqual(c('Metal_AmbientOcclusion.png'), ['Metal', 'ambientOcclusion:r']);
  assert.deepEqual(c('Metal_Height.png'), ['Metal', 'height:r']);
  assert.deepEqual(c('Metal_Emissive.png'), ['Metal', 'emissive:rgb']);
  assert.deepEqual(c('Metal_Opacity.png'), ['Metal', 'opacity:r']);
  assert.deepEqual(c('Set1_OcclusionRoughnessMetallic.png'), ['Set1', 'ambientOcclusion:r,roughness:g,metallic:b']);
  assert.deepEqual(c('T_Wall_ORM.png'), ['T_Wall', 'ambientOcclusion:r,roughness:g,metallic:b']);
  assert.deepEqual(c('Wall_MaskMap.png'), ['Wall', 'metallic:r,ambientOcclusion:g,roughness:1-a']);
  assert.deepEqual(c('Wall_MetallicSmoothness.png'), ['Wall', 'metallic:r,roughness:1-a']);
  assert.deepEqual(c('materialBaseColor.png'), ['material', 'baseColor:rgb']);
  assert.equal(L.classifyMap('notes.txt'), null);
  assert.equal(L.classifyMap('Wood.png'), null);
  assert.equal(L.classifyMap('Wood_shader_parameters.json'), null);
});

test('planSets groups texture sets and prefers dedicated maps over packed ones', () => {
  const p = L.planSets([
    { path: 'res://t/A_BaseColor.png' }, { path: 'res://t/A_ORM.png' }, { path: 'res://t/A_Roughness.png' },
    { path: 'res://t/B_Normal.png' }, { path: 'res://t/readme.txt' },
  ]);
  assert.deepEqual(p.skipped, ['res://t/readme.txt']);
  const a = p.sets.find((s) => s.name === 'A');
  assert.equal(a.channels.roughness.path, 'res://t/A_Roughness.png');
  assert.equal(a.channels.roughness.take, 'r');
  assert.equal(a.channels.metallic.take, 'b');
  assert.equal(a.channels.ambientOcclusion.path, 'res://t/A_ORM.png');
  assert.deepEqual(Object.keys(p.sets.find((s) => s.name === 'B').channels), ['normal']);
  assert.equal(L.fileRef('res://x.png', 'g'), 'res://x.png#g');
  assert.equal(L.fileRef('res://x.png', 'rgb'), 'res://x.png');
  assert.deepEqual(L.parseFileRef('res://x.png#1-a'), { path: 'res://x.png', take: '1-a' });
});

test('takePlane / resample', () => {
  const px = Uint8Array.from([10, 20, 30, 40]);
  assert.deepEqual([...L.takePlane(px, 'rgb')], [10, 20, 30, 255]);
  assert.deepEqual([...L.takePlane(px, 'dx')], [10, 235, 30, 255]);
  assert.deepEqual([...L.takePlane(px, 'g')], [20, 20, 20, 255]);
  assert.deepEqual([...L.takePlane(px, '1-a')], [215, 215, 215, 255]);
  const big = new Uint8Array(4 * 4 * 4).fill(200);
  const s = L.resample(big, 4, 4, 2);
  assert.equal(s.length, 16);
  assert.ok(s.every((v) => v === 200));
  assert.equal(L.planeSide(4096, 2048), 1024);
  assert.equal(L.planeSide(300, 300), 256);
  assert.equal(L.planeSide(8, 8), 16);
});

// Zip with deflate + stored entries (as TextureCraft's zip_files writes).
function makeZip(files) {
  const chunks = [], central = [];
  let off = 0;
  const enc = new TextEncoder();
  for (const [name, data, deflate] of files) {
    const nb = enc.encode(name);
    const body = deflate ? zlib.deflateRawSync(data) : data;
    const crc = pm.crc32(data);
    const h = Buffer.alloc(30); h.writeUInt32LE(0x04034b50, 0); h.writeUInt16LE(20, 4); h.writeUInt16LE(deflate ? 8 : 0, 8);
    h.writeUInt32LE(crc, 14); h.writeUInt32LE(body.length, 18); h.writeUInt32LE(data.length, 22); h.writeUInt16LE(nb.length, 26);
    chunks.push(h, nb, body);
    const c = Buffer.alloc(46); c.writeUInt32LE(0x02014b50, 0); c.writeUInt16LE(20, 4); c.writeUInt16LE(20, 6); c.writeUInt16LE(deflate ? 8 : 0, 10);
    c.writeUInt32LE(crc, 16); c.writeUInt32LE(body.length, 20); c.writeUInt32LE(data.length, 24); c.writeUInt16LE(nb.length, 28); c.writeUInt32LE(off, 42);
    central.push(c, nb);
    off += 30 + nb.length + body.length;
  }
  const cd = Buffer.concat(central);
  const end = Buffer.alloc(22); end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(files.length, 8); end.writeUInt16LE(files.length, 10);
  end.writeUInt32LE(cd.length, 12); end.writeUInt32LE(off, 16);
  return new Uint8Array(Buffer.concat([...chunks, cd, end]));
}
const inflateRaw = async (b) => new Uint8Array(zlib.inflateRawSync(b));

test('readZip: deflate + stored entries, directories skipped', async () => {
  const z = makeZip([['dir/', new Uint8Array(0), false], ['dir/A_BaseColor.png', new Uint8Array(1000).fill(7), true], ['A_Normal.png', Uint8Array.from([1, 2, 3]), false]]);
  const out = await L.readZip(z, inflateRaw);
  assert.deepEqual(out.map((e) => e.path), ['dir/A_BaseColor.png', 'A_Normal.png']);
  assert.equal(out[0].bytes.length, 1000);
  assert.equal(out[0].bytes[999], 7);
  await assert.rejects(L.readZip(z, null), /DecompressionStream/);
  await assert.rejects(L.readZip(new Uint8Array(30), inflateRaw), /not a zip/);
});

// Fake "image files": 8-byte header (w, h as uint32) + RGBA; the browser uses createImageBitmap.
function img(w, h, rgba) { const b = new Uint8Array(8 + w * h * 4); new DataView(b.buffer).setUint32(0, w, true); new DataView(b.buffer).setUint32(4, h, true); for (let i = 0; i < w * h; i++) b.set(rgba, 8 + i * 4); return b; }
const decodeImage = async (bytes) => { const dv = new DataView(bytes.buffer, bytes.byteOffset); const w = dv.getUint32(0, true), h = dv.getUint32(4, true); return { width: w, height: h, rgba: bytes.subarray(8) }; };

test('onExport + rehydrate against the real C++ engine (Wasm)', async (t) => {
  if (!fs.existsSync(WEB + 'wasm/fm_engine.js')) { t.skip('wasm/fm_engine.js not built'); return; }
  if (!globalThis.crypto) globalThis.crypto = webcrypto;
  const realFetch = globalThis.fetch;
  globalThis.fetch = async (url) => { const b = fs.readFileSync(WEB + url); return { ok: true, status: 200, text: async () => b.toString('utf8'), arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) }; };
  await import(pathToFileURL(WEB + 'js/abi.js').href);
  await import(pathToFileURL(WEB + 'js/wasm.js').href);
  const ed = await globalThis.FMWasm.load('wasm/fm_engine.js', { onStdout: () => {}, onStderr: () => {} });
  globalThis.fetch = realFetch;
  ed.projectNew('Craft Link');
  const root = ed.command('scene.create_root', { type: 'Node3D', name: 'World' });
  const box = ed.command('node.create', { type: 'MeshInstance3D', name: 'Box', parent: root.id });
  assert.ok(box.ok, JSON.stringify(box));
  ed.command('node.select', { id: box.id });

  const toasts = [];
  const b64 = (u8) => Buffer.from(u8).toString('base64');
  const api = {
    cmd: (id, a) => ed.command(id, a || {}),
    getSnapshot: () => ed.snapshot(),
    setSourcePlane: (id, ch, side, rgba) => ed.materialSetSource(id, ch, side, rgba),
    writeFile: (p, bytes) => ed.command('fs.write', { path: p, base64: b64(bytes) }),
    readFile: (p) => { const r = ed.command('fs.read', { path: p, base64: true }); if (!r.ok) throw new Error(r.error); return new Uint8Array(Buffer.from(r.base64, 'base64')); },
    refresh: () => {},
    toast: (m) => toasts.push(m),
    decodeImage,
    inflateRaw,
    applyToSelection: () => true,
    selectionName: () => 'Box',
  };
  const link = L.create(api);
  const write = (p, b) => { const r = api.writeFile(p, b); assert.ok(r.ok, JSON.stringify(r)); };

  // TextureCraft "glTF PBR Metal Roughness" style zip: base colour + normal (DirectX) + packed ORM, 64 px.
  const zip = makeZip([
    ['Crate_BaseColor.png', img(64, 64, [200, 40, 20, 255]), true],
    ['Crate_NormalDX.png', img(64, 64, [128, 100, 255, 255]), true],
    ['Crate_OcclusionRoughnessMetallic.png', img(64, 64, [255, 90, 230, 255]), false],
    ['Crate_shader_parameters.json', new TextEncoder().encode('{}'), true],
  ]);
  write('res://textures/texturecraft/Crate_textures.zip', zip);
  const res = await link.onExport('texturecraft', 'res://textures/texturecraft/Crate_textures.zip', zip);
  assert.equal(res.sets.length, 1, JSON.stringify(res));
  const s0 = res.sets[0];
  assert.equal(s0.created, true);
  assert.equal(s0.side, 64);
  assert.deepEqual(s0.failed, []);
  assert.deepEqual(s0.used.sort(), ['ambientOcclusion', 'baseColor', 'metallic', 'normal', 'roughness']);
  assert.equal(s0.applied, 'Box');

  let snap = ed.snapshot();
  let m = snap.materials.find((x) => x.id === s0.material);
  assert.equal(m.name, 'Crate (TextureCraft)');
  assert.equal(m.source.kind, 'texturecraft');
  assert.equal(m.source.document, 'res://textures/texturecraft/Crate');
  assert.equal(m.source.size, 64);
  assert.deepEqual([...m.source.loaded].sort(), ['ambientOcclusion', 'baseColor', 'metallic', 'normal', 'roughness']);
  assert.equal(m.source.files.roughness, 'res://textures/texturecraft/Crate_OcclusionRoughnessMetallic.png#g');
  assert.equal(m.source.files.normal, 'res://textures/texturecraft/Crate_NormalDX.png#dx');
  assert.ok(snap.files.some((f) => f.path === 'res://textures/texturecraft/Crate_BaseColor.png'), 'zip entries written into the project');
  // The material really uses the maps: C++ bake returns the exported colour / packed channels.
  const bake = ed.materialBake(s0.material, 16);
  assert.ok(Math.abs(bake.albedo[0] - 200) <= 3 && Math.abs(bake.albedo[1] - 40) <= 3, 'albedo from BaseColor: ' + bake.albedo.slice(0, 4));
  assert.ok(Math.abs(bake.roughness[0] - 90) <= 3, 'roughness from ORM.g: ' + bake.roughness[0]);
  assert.ok(Math.abs(bake.metallic[0] - 230) <= 3, 'metallic from ORM.b: ' + bake.metallic[0]);
  // Applied to the selected node.
  ed.command('node.select', { id: box.id });
  assert.equal(ed.snapshot().inspector.materialId, s0.material);

  // A later single-map export of the same set updates the same material (keeps the other channels).
  const h = img(64, 64, [77, 77, 77, 255]);
  write('res://textures/texturecraft/Crate_Height.png', h);
  const res2 = await link.onExport('texturecraft', 'res://textures/texturecraft/Crate_Height.png', h);
  assert.equal(res2.sets[0].material, s0.material);
  assert.equal(res2.sets[0].created, false);
  m = ed.snapshot().materials.find((x) => x.id === s0.material);
  assert.ok(m.source.loaded.includes('height') && m.source.loaded.includes('baseColor'), JSON.stringify(m.source));
  assert.equal(Object.keys(m.source.files).length, 6);

  // Save + reload the project: planes are runtime data → rehydrate re-decodes the linked files.
  const exp = ed.projectExport ? ed.projectExport() : null;
  if (exp) {
    const r = ed.projectImport(exp);
    assert.ok(r.ok, JSON.stringify(r));
    m = ed.snapshot().materials.find((x) => x.name === 'Crate (TextureCraft)');
    assert.ok(m, 'material survives save/load');
    assert.deepEqual(m.source.loaded, [], 'planes are not saved');
    const link2 = L.create(api);
    const done = await link2.rehydrate();
    assert.equal(done.length, 1, JSON.stringify(done));
    assert.deepEqual(done[0].failed, []);
    m = ed.snapshot().materials.find((x) => x.id === m.id);
    assert.equal(m.source.loaded.length, 6, JSON.stringify(m.source));
    const bake2 = ed.materialBake(m.id, 16);
    assert.ok(Math.abs(bake2.roughness[0] - 90) <= 3, 'roughness after reload: ' + bake2.roughness[0]);
    assert.deepEqual(await link2.rehydrate(), [], 'no second pass');
  } else {
    t.diagnostic('engine has no projectExport(); reload part skipped');
  }

  // Images without a channel token: nothing linked, the user is told how to name maps.
  const odd = img(8, 8, [1, 2, 3, 255]);
  const res3 = await link.onExport('materialcraft', 'res://materials/materialcraft/thing.png', odd);
  assert.equal(res3.sets.length, 0);
  assert.ok(toasts.some((x) => /no PBR channel recognised/.test(x)), toasts.join(' | '));
});
