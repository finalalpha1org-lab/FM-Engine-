// ============================================================================
// FM Engine — built-in MaterialCraft / TextureCraft engines, real wasm (Node >= 20)
//
// Loads the bridge wasm produced by tools/build-craft-bridge.sh <app> web (the
// MaterialCraft v0.5.0 / TextureCraft v0.7.4 engines compiled from source) through
// the editor's real loaders (web-preview/js/{materialcraft,texturecraft}-bridge.js),
// drives the engines' own command tables, moves a MaterialCraft material into a
// TextureCraft smart-material layer, and installs both engines' maps into the C++
// FM editor (fm_engine.js, ABI 5) where LayeredMaterial bakes them.
//
// Usage: node tests/web/craft_bridge_wasm.mjs [materialcraft] [texturecraft]
//   (default: every app with web-preview/wasm/<app>/manifest.json; an app named on
//    the command line must exist). No test doubles: a missing bridge is a failure.
// ============================================================================
import fs from 'fs';
import os from 'os';
import path from 'path';
import crypto from 'crypto';
import { fileURLToPath, pathToFileURL } from 'url';

if (!globalThis.crypto || !globalThis.crypto.subtle) globalThis.crypto = crypto.webcrypto;
const WEB = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../web-preview') + '/';
const GHA = !!process.env.GITHUB_ACTIONS;
let pass = 0, fail = 0;
const ok = (c, m) => {
  if (c) { pass++; return; }
  fail++; console.log('FAIL', m);
  if (GHA) console.log('::error title=craft_bridge_wasm::' + String(m).replace(/\r?\n/g, ' | ').slice(0, 900));
};
const fatal = (e) => { ok(false, 'FATAL ' + (e && e.stack || e)); console.log(`craft_bridge_wasm: ${pass} passed, ${fail} failed`); process.exit(1); };
process.on('uncaughtException', fatal);
process.on('unhandledRejection', fatal);
const throws = (fn) => { try { fn(); return ''; } catch (e) { return e.message || String(e); } };

const ALL = ['materialcraft', 'texturecraft'];
const asked = process.argv.slice(2);
for (const a of asked) if (!ALL.includes(a)) fatal(new Error('unknown app ' + a));
const apps = asked.length ? asked : ALL.filter((a) => fs.existsSync(WEB + 'wasm/' + a + '/manifest.json'));
if (!apps.length) fatal(new Error('no craft bridge in web-preview/wasm/<app>/ — run tools/build-craft-bridge.sh <app> web'));

// The browser loaders fetch relative URLs; serve them from web-preview/.
globalThis.fetch = async (url) => {
  const file = WEB + String(url).replace(/^\.?\//, '');
  if (!fs.existsSync(file)) return { ok: false, status: 404 };
  const b = fs.readFileSync(file);
  return { ok: true, status: 200, json: async () => JSON.parse(b.toString('utf8')),
    arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) };
};

async function loadBridge(app) {
  const dir = WEB + 'wasm/' + app + '/';
  const manifest = JSON.parse(fs.readFileSync(dir + 'manifest.json', 'utf8'));
  ok(manifest.app === app && manifest.bridgeAbi === 1, app + ' manifest ' + JSON.stringify(manifest));
  const wasm = fs.readFileSync(dir + manifest.wasm);
  ok(wasm.length === manifest.bytes, app + ' wasm size matches manifest');
  ok(crypto.createHash('sha256').update(wasm).digest('hex') === manifest.sha256, app + ' wasm sha256 matches manifest');
  for (const f of ['LICENSE-MIT', 'LICENSE-APACHE', 'NOTICE']) ok(fs.existsSync(dir + f), app + ' ships ' + f);
  // wasm-bindgen --target web emits an ES module named .js (browsers load it with import());
  // Node needs the .mjs extension. The wasm bytes are passed explicitly, so the copy's location
  // does not matter.
  const esm = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'fm-' + app + '-')), 'fm_' + app + '.mjs');
  fs.copyFileSync(dir + 'fm_' + app + '.js', esm);
  const mod = await import(pathToFileURL(esm).href);
  await mod.default({ module_or_path: wasm });
  await import(pathToFileURL(WEB + 'js/' + app + '-bridge.js').href);
  const api = app === 'materialcraft' ? globalThis.FMMaterialCraft : globalThis.FMTextureCraft;
  // The browser path of the same loader (fetch manifest → import → instantiate) must agree.
  return api.fromModule(mod, manifest);
}

// C++ FM editor (ABI 5): the consumer of both engines' maps.
let ed = null;
async function editor() {
  if (ed) return ed;
  await import(WEB + 'js/abi.js');
  await import(WEB + 'js/wasm.js');
  ed = await FMWasm.load(FM_ABI.singleFile, { onStdout: () => {}, onStderr: () => {} });
  ed.projectNew('CraftBridges');
  return ed;
}
async function installMaps(kind, maps, label) {
  const e = await editor();
  const m = e.command('mat.new', { name: label });
  ok(m.ok, label + ': mat.new');
  ok(e.command('mat.source.set', { id: m.id, kind, document: 'res://materials/' + kind + '/' + label + '.' + (kind === 'materialcraft' ? 'mcraft' : 'tcraft'), graph: 0 }).ok, label + ': mat.source.set');
  const used = [], skipped = [];
  for (const p of maps) {
    const err = throws(() => e.materialSetSource(m.id, p.channel, p.width, p.rgba));
    (err ? skipped : used).push(err ? p.channel + ': ' + err : p.channel);
  }
  ok(used.includes('baseColor'), label + ': C++ accepted baseColor (used ' + used.join(',') + '; skipped ' + skipped.join('; ') + ')');
  const base = maps.find((p) => p.channel === 'baseColor');
  const bake = e.materialBake(m.id, base.width);
  ok(bake.albedo[0] === base.rgba[0] && bake.albedo[1] === base.rgba[1] && bake.albedo[2] === base.rgba[2],
    label + ': C++ LayeredMaterial bake = engine baseColor texel 0 (' + [...bake.albedo.subarray(0, 3)] + ' vs ' + [...base.rgba.subarray(0, 3)] + ')');
  const snap = e.snapshot().materials.find((x) => x.id === m.id);
  ok(snap.source && snap.source.kind === kind && snap.source.loaded.includes('baseColor'), label + ': snapshot source');
  console.log(label + ': installed ' + used.join(', ') + (skipped.length ? ' | not FM channels: ' + skipped.join('; ') : ''));
}

let mcmat = null, mcCooked = null;

if (apps.includes('materialcraft')) {
  const mc = await loadBridge('materialcraft');
  ok(/^0\.5\./.test(mc.info.materialcraft), 'MaterialCraft engine version ' + mc.info.materialcraft);
  const lib = mc.library();
  ok(Array.isArray(lib) && lib.length > 20 && lib.every((d) => d.id && d.category), 'library.list: ' + lib.length + ' node definitions');
  mc.newSession(true);
  let s = mc.inspect();
  // inspect::session: `graph` is the open graph (nodes = array); `graphs[]` is a summary (nodes = count).
  const nodes0 = s.graph && Array.isArray(s.graph.nodes) ? s.graph.nodes : [];
  ok(nodes0.length > 0 && s.graphs[s.openGraph].nodes === nodes0.length, 'sample graph has nodes (' + nodes0.length + ')');
  const def = lib.find((d) => d.id === 'uniform');
  ok(!!def, 'library has the uniform generator');
  const added = mc.run('graph.node.add', { def: def.id, at: [40, 40] });
  ok(added && added.id !== undefined, 'graph.node.add ' + def.id + ' -> ' + JSON.stringify(added));
  const img = mc.nodeImage(added.id, 0, 32);
  ok(img.width === 32 && img.height === 32 && img.rgba.length === 32 * 32 * 4, 'node_image RGBA8 32x32 from the real cook');
  ok(mc.run('edit.undo', {}) !== undefined, 'edit.undo');
  // The atomic sample has no material outputs; MaterialCraft's own "Material outputs" template
  // (file.new template pbr) has baseColor/normal/roughness/metallic/height/AO output nodes.
  const created = mc.run('file.new', { template: 'pbr', size: 256, name: 'FM_PBR' });
  s = mc.inspect();
  ok(s.graph && s.graph.nodes.filter((n) => n.def === 'output').length >= 6, 'file.new pbr -> output nodes (' + JSON.stringify(created).slice(0, 200) + ')');
  const maps = mc.materialMaps(64);
  ok(maps.length > 0 && maps.every((p) => p.rgba.length === p.width * p.height * 4), 'material_maps: ' + maps.map((p) => p.channel).join(','));
  const saved = mc.save('bridge');
  ok(saved.bytes[0] === 0x50 && saved.bytes[1] === 0x4b, '.mcraft is a zip (' + saved.bytes.length + ' B)');
  const reopened = mc.open('bridge.mcraft', saved.bytes);
  ok(reopened !== undefined, 'open .mcraft');
  // Reopening a package opens its first graph (the atomic sample): address FM_PBR by index.
  const graphsNow = mc.inspect().graphs;
  const pbrIndex = graphsNow.findIndex((g) => /FM_PBR/.test(g.name + ' ' + g.path));
  ok(pbrIndex >= 0, 'reopened package lists FM_PBR: ' + graphsNow.map((g) => g.index + ':' + g.name + '(' + g.nodes + ')').join(', '));
  mcmat = mc.material(pbrIndex);
  ok(/\.mcmat$/.test(mcmat.name) && mcmat.bytes.length > 0, 'publish ' + mcmat.name);
  // MaterialCraft's own exporter (profile maps): encoded maps + report{maps, material} for TextureCraft.
  mcCooked = mc.exportContainer({ profile: 'maps', size: 256, graph: pbrIndex });
  const cookedFiles = mc.exportFiles({ profile: 'maps', size: 256, graph: pbrIndex });
  ok(cookedFiles.report.maps.some((m) => m.usage === 'baseColor') && cookedFiles.report.material && cookedFiles.report.material.name,
    'export profile maps: ' + cookedFiles.report.maps.map((m) => m.usage + ':' + m.file).join(', '));
  ok(/no\.such|unknown/i.test(throws(() => mc.run('no.such.command', {}))), 'unknown command -> exact engine error');
  if (maps.some((p) => p.channel === 'baseColor')) await installMaps('materialcraft', maps, 'MC sample');
  else ok(false, 'MaterialCraft sample graph produced no baseColor map');
}

if (apps.includes('texturecraft')) {
  const tc = await loadBridge('texturecraft');
  ok(/^0\.7\./.test(tc.info.texturecraft), 'TextureCraft engine version ' + tc.info.texturecraft);
  let s = tc.newProject({ mesh: 'plane', resolution: 256, name: 'FM' });
  ok(s.projectOpen === true && s.mesh && s.mesh.triangles > 0, 'session.new plane: ' + JSON.stringify(s.mesh));
  const n0 = s.layers.length;
  tc.run('layer.add.paint', {});
  s = tc.inspect();
  ok(s.layers.length === n0 + 1, 'layer.add.paint (' + n0 + ' -> ' + s.layers.length + ')');
  const top = s.layers[0];
  tc.run('layer.visible', { layer: top.id, visible: false });
  ok(tc.inspect().layers.find((l) => l.id === top.id).visible === false, 'layer.visible');
  tc.batch([{ id: 'layer.select', params: { layer: top.id } }, { id: 'layer.remove', params: {} }]);
  ok(tc.inspect().layers.length === n0, 'layer.select + layer.remove');
  tc.run('edit.undo', {});
  ok(tc.inspect().layers.length === n0 + 1, 'edit.undo restores the layer');
  if (mcmat) {
    // In the browser TextureCraft cannot run materialcraft-cli: opening .mcmat states exactly that.
    ok(/materialcraft-cli/.test(throws(() => tc.open(mcmat.name, mcmat.bytes))), 'tc.open(.mcmat) on wasm -> exact materialcraft-cli error');
    // MaterialCraft cooks; TextureCraft installs the cooked maps as a smart-material fill layer.
    const r = tc.addCookedMaterial(mcCooked, mcmat.bytes);
    s = tc.inspect();
    ok(r && r.kind === 'material' && s.layers.length === n0 + 2, 'MaterialCraft maps -> TextureCraft smart-material layer: ' + JSON.stringify({ kind: r && r.kind, layer: r && r.layer, layers: s.layers.length }));
  }
  const { maps, warnings } = tc.textureMaps(0, 128);
  ok(maps.length > 0 && maps.every((p) => p.width === 128 && p.rgba.length === 128 * 128 * 4), 'texture_maps 128: ' + maps.map((p) => p.channel).join(',') + (warnings.length ? ' warnings ' + warnings.join('; ') : ''));
  const proj = tc.save();
  const again = tc.open('fm.tcraft', proj);
  ok(again.kind === 'project', '.tcraft save -> open round trip');
  ok(/no\.such|unknown/i.test(throws(() => tc.run('no.such.command', {}))), 'unknown command -> exact engine error');
  await installMaps('texturecraft', maps, 'TC stack');
}

console.log(`craft_bridge_wasm (${apps.join(', ')}): ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
