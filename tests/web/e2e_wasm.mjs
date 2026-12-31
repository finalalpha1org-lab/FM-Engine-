// ============================================================================
// FM Engine — web editor Wasm end-to-end test (Node >= 20, no browser)
// Loads web-preview/wasm/fm_engine.js (single-file module) through the real
// browser loader (web-preview/js/abi.js + wasm.js) and drives the C ABI:
// project, nodes, scripts, render buffers, picking, .fm save/load + CRC,
// play/stop, legacy ABI, and ABI v2 (versioning, strict loader failures,
// scene/selection/command exports, RHI command stream executed by the
// WebGL2 renderer against a recording GL, Null-RHI cross-check, dock
// layout + SessionSerializer, script / asset / animation / audio groups).
// Run: web-preview/build-wasm.sh && node tests/web/e2e_wasm.mjs
// ============================================================================
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { webcrypto } from 'crypto';

// Browsers always expose WebCrypto; Node < 19 (e.g. the emsdk image) only via
// the crypto module. The loader's sha256 check needs crypto.subtle.
if (!globalThis.crypto || !globalThis.crypto.subtle) globalThis.crypto = webcrypto;
const WEB = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../web-preview') + '/';
globalThis.fetch = async (url) => { const b = fs.readFileSync(WEB + url); return { ok: true, status: 200, arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) }; };
await import(WEB + 'js/abi.js');
await import(WEB + 'js/wasm.js');
await import(WEB + 'js/renderer.js');
// On GitHub Actions, failures are also emitted as ::error:: annotations so
// they are readable through the checks API without downloading logs.
const GHA = !!process.env.GITHUB_ACTIONS;
const annotate = (m) => { if (GHA) console.log('::error title=e2e_wasm::' + String(m).replace(/\r?\n/g, ' | ').slice(0, 900)); };
const fatalExit = (e) => { console.log('FATAL', e && e.stack || e); annotate('FATAL ' + (e && e.stack || e)); process.exit(1); };
process.on('uncaughtException', fatalExit);
process.on('unhandledRejection', fatalExit);
let pass = 0, fail = 0; const ok = (c, m) => { if (c) pass++; else { fail++; console.log('FAIL', m); annotate('FAIL ' + m); } };
const stdout = [];
const t0 = performance.now();
const ed = await FMWasm.load(FM_ABI.singleFile, { onStdout: (l) => stdout.push(l), onStderr: (l) => stdout.push('E:' + l) });
console.log('load ms', (performance.now() - t0).toFixed(0), ed.version());
ed.projectNew('E2E');
let s = ed.snapshot();
ok(s.project.name === 'E2E' && s.nodes.length === 0, 'new project empty');
const root = ed.command('scene.create_root', { type: 'Node3D', name: 'World' }); ok(root.ok, 'root');
const fl = ed.command('node.create', { type: 'StaticBody3D', name: 'Floor', parent: root.id, position: [0, -0.5, 0] });
ed.command('node.set_transform', { id: fl.id, scale: [10, 1, 10] });
const ball = ed.command('node.create', { type: 'RigidBody3D', name: 'Ball', parent: root.id, position: [0, 3, 0] });
ed.command('node.create', { type: 'Camera3D', name: 'Cam', parent: root.id, position: [0, 2, 8] });
ed.command('node.create', { type: 'DirectionalLight3D', name: 'Sun', parent: root.id });
const sc = ed.command('node.set_property', { id: ball.id, key: 'script', value: 'func update(dt)\n  set r rotate(0, dt, 0)\n  return 0\nend\n' });
ok(sc.ok, 'script set');
s = ed.snapshot(); ok(s.nodes.length === 5, '5 nodes ' + s.nodes.length);
ok(s.inspector.scriptErrors.length === 0, 'script ok');
const bad = ed.command('script.compile', { source: 'func f(\n' });
ok(bad.ok && bad.errors.length >= 1, 'compile errors reported ' + JSON.stringify(bad.errors));
// A-01 regression: a 400-digit literal used to make std::stof throw, which traps the
// exception-less Wasm module. It must now come back as an exact compile error, and the
// module must keep working afterwards.
const huge = '4'.repeat(400);
for (const src of [`func update(dt)\n  set r ${huge}\nend\n`, `func update(dt)\n  repeat ${huge}\n    print 1\n  end\nend\n`,
                   `func update(dt)\n  set position 0 -${huge} 0\nend\n`]) {
    const big = ed.command('script.compile', { source: src });
    ok(big.ok && big.errors.some((e) => /number literal out of range/.test(e.message || e)), 'huge literal -> exact error ' + JSON.stringify(big).slice(0, 300));
}
const bigSet = ed.command('node.set_property', { id: ball.id, key: 'script', value: `func update(dt)\n  set r ${huge}\nend\n` });
ok(bigSet && typeof bigSet === 'object', 'set_property with huge literal returns');
ed.command('node.select', { id: ball.id });
{ const ins = ed.snapshot().inspector; ok(ins.scriptErrors.some((e) => /number literal out of range/.test(e.message || e)), 'inspector shows exact literal error ' + JSON.stringify(bigSet).slice(0, 200) + ' ' + JSON.stringify(ins).slice(0, 400)); }
ok(ed.command('node.set_property', { id: ball.id, key: 'script', value: 'func update(dt)\n  set r rotate(0, dt, 0)\n  return 0\nend\n' }).ok &&
   ed.snapshot().inspector.scriptErrors.length === 0, 'module alive after huge literal; script restored');
const meshes = ed.meshes(); ok(meshes.length >= 6 && meshes[0].vertices.length === 36 * 6, 'meshes');
let f = ed.render(1280, 720);
ok(f.drawCount === 2 && f.camera.length === 64 && f.camera[52] === 1280, 'render buffers ' + f.drawCount);
ok(f.lineCount > 0 && f.lineCount % 2 === 0, 'lines');
// mesh ids valid
for (let i = 0; i < f.drawCount; i++) ok(f.draws[i * 24 + 20] < meshes.length, 'mesh id');
// pointer pick: center of screen after focusing the ball
ed.command('node.select', { id: ball.id }); ed.command('view.focus'); ed.command('node.select', { id: 0 });
f = ed.render(1280, 720);
ed.pointer(0, 640, 360, 0, 0); ed.pointer(2, 640, 360, 0, 0);
ok(ed.snapshot().selection === ball.id, 'click selects focused ball');
// save + project export/import
const sv = ed.command('scene.save_as', { path: 'res://main.fm' }); ok(sv.ok, 'save');
const proj = ed.projectExport();
ok(String.fromCharCode(...proj.slice(0, 6)) === 'FMPROJ', 'project magic');
ed.projectNew('Other');
const imp = ed.projectImport(proj); ok(imp.ok, 'import ' + imp.error);
s = ed.snapshot(); ok(s.project.name === 'E2E' && s.nodes.length === 5 && s.scenePath === 'res://main.fm', 'restored');
const corrupt = proj.slice(); corrupt[corrupt.length - 3] ^= 1;
const ci = ed.projectImport(corrupt); ok(!ci.ok && /CRC/.test(ci.error), 'crc error: ' + ci.error);
// play
ok(ed.command('game.play').ok, 'play main scene');
ed.command('mode.game');
const ballId = ed.snapshot().nodes.find((n) => n.name === 'Ball').id;
const y0 = ed.snapshot().nodes.length;
let ft = performance.now();
for (let i = 0; i < 120; i++) { ed.tick(1 / 60); ed.render(1280, 720); }
const per = (performance.now() - ft) / 120;
ed.command('node.select', { id: ballId });
s = ed.snapshot();
ok(s.inspector.position[1] < 2.0, 'ball fell to ' + s.inspector.position[1]);
ok(s.inspector.runtime && s.playState === 'playing', 'runtime');
f = ed.render(1280, 720); ok(f.camera[51] === 2, 'game camera mode');
ok(ed.command('game.stop').ok, 'stop');
ok(Math.abs(ed.snapshot().inspector.position[1] - 3) < 1e-5, 'restored after stop');
const log = ed.drainLog(); ok(Array.isArray(log) && log.length > 0, 'log lines ' + log.length);
// physics backends inside the real Wasm module (FM_ENABLE_JOLT decides the list)
{
  const ps = ed.snapshot();
  const ids = ps.physicsBackends.map((b) => b.id);
  const expectJolt = process.env.FM_ENABLE_JOLT !== '0';
  ok(ids.includes('fm'), 'fm backend in wasm: ' + ids.join(','));
  ok(ids.includes('jolt') === expectJolt, (expectJolt ? 'jolt compiled into wasm' : 'no jolt in wasm') + ': ' + ids.join(','));
  ok(ps.physicsBackendDefault === (expectJolt ? 'jolt' : 'fm'), 'default backend ' + ps.physicsBackendDefault);
  const bad = ed.command('project.set', { key: 'physics/3d/backend', value: 'rapier' });
  ok(!bad.ok && /not available in this build/.test(bad.error), 'rapier rejected: ' + bad.error);
  for (const id of ids) {
    ok(ed.command('project.set', { key: 'physics/3d/backend', value: id }).ok, 'select ' + id);
    ok(ed.command('game.play').ok, 'play with ' + id);
    ok(ed.snapshot().physicsBackendActive === id, 'active backend ' + ed.snapshot().physicsBackendActive);
    for (let i = 0; i < 180; i++) ed.tick(1 / 60);
    ed.command('node.select', { id: ballId });
    const p = ed.snapshot().inspector.position;
    console.log('  wasm backend ' + id + ': ball y after 3 s = ' + p[1].toFixed(3) + ', ' + ed.snapshot().physicsDebug);
    ok(Number.isFinite(p[1]) && p[1] < 2.0, id + ': ball fell ' + p[1]);
    ok(ed.command('game.stop').ok, 'stop ' + id);
  }
  ed.command('project.set', { key: 'physics/3d/backend', value: ps.physicsBackendDefault });
}
// legacy ABI still works
const x = ed.x; ok(x.fm_engine_get_entity_count() === 5, 'legacy entity count');
// ============================ ABI v2 ======================================
ok(ed.abiVersion() === FM_ABI.version && ed.abiManifest().abi === FM_ABI.version, 'abi version ' + ed.abiVersion());
console.log('manifest', JSON.stringify(ed.abiManifest()));
const enc = new TextEncoder();
const withStr = (str, fn) => ed._withStr(str, fn);
const withBytes = (b, fn) => ed._withBytes(b, fn);
const outJson = (n) => JSON.parse(ed._outStr(n));
const f32 = (vals) => { const p = x.fm_alloc(vals.length * 4); new Float32Array(x.memory.buffer, p, vals.length).set(vals); return p; };
const readF = (p, n) => Array.from(new Float32Array(x.memory.buffer, p, n));
// --- entity count / transforms: legacy index API == id API == snapshot == draw records
s = ed.snapshot();
const count = x.fm_engine_get_entity_count();
ok(count === s.nodes.length, 'entity count ' + count + ' == snapshot nodes ' + s.nodes.length);
const mp = x.fm_alloc(64), mp2 = x.fm_alloc(64);
const worldT = [];
for (let i = 0; i < count; i++) {
  const id = x.fm_engine_get_entity_id(i);
  ok(id === s.nodes[i].id, 'entity id at ' + i);
  x.fm_engine_get_entity_matrix(i, mp);
  ok(x.fm_engine_get_entity_world_matrix(id, mp2) === 1, 'world matrix by id');
  const a = readF(mp, 16), b = readF(mp2, 16);
  ok(a.every((v, k) => v === b[k]), 'index/id matrices equal for ' + s.nodes[i].name);
  worldT.push(a.slice(12, 15));
}
f = ed.render(1280, 720);
for (let i = 0; i < f.drawCount; i++) {
  const t = Array.from(f.draws.subarray(i * 24 + 12, i * 24 + 15));
  ok(worldT.some((w) => w.every((v, k) => Math.abs(v - t[k]) < 1e-5)), 'draw ' + i + ' transform matches an entity world matrix');
}
// --- RHI command stream (C++ RHI recording) vs Null backend vs WebGL2 executor
ed.command('mode.3d'); ed.command('tool.move'); x.fm_select_entity(ball.id);
f = ed.render(1280, 720);
ok(f.lineCount > 0 && f.overlayCount > 0, 'editor frame has grid lines + gizmo overlay');
const rs = ed.rhiStats(), nc = ed.rhiNullCheck();
ok(rs.ok && rs.indexedDraws === f.drawCount, 'rhi stream indexed draws ' + rs.indexedDraws + ' == drawCount ' + f.drawCount);
ok(rs.draws === (f.lineCount > 0 ? 1 : 0) + (f.overlayCount > 0 ? 1 : 0), 'rhi line/overlay draws ' + rs.draws);
ok(rs.unsupported === 0, 'no unsupported RHI calls');
ok(nc.ok && nc.indexedDraws === rs.indexedDraws && nc.draws === rs.draws && nc.indices === rs.indices, 'null backend agrees ' + JSON.stringify(nc));
const glCalls = {};
function fakeCtx() {
  const cache = {};
  return new Proxy({}, { get(_, k) {
    if (k in cache) return cache[k];
    if (k === 'getShaderParameter') return cache[k] = () => true;
    if (k === 'getProgramParameter') return cache[k] = (p, q) => (q === cache.ACTIVE_UNIFORMS ? 0 : true);
    return cache[k] = function () { glCalls[k] = (glCalls[k] || 0) + 1; return {}; };
  } });
}
const canvas = { clientWidth: 1280, clientHeight: 720, width: 0, height: 0, getContext: () => (canvas._c = canvas._c || fakeCtx()) };
globalThis.devicePixelRatio = 1;
const rr = new FMRenderer.Renderer(canvas);
rr.uploadMeshes(ed.meshes());
f = ed.render(1280, 720);
rr.draw(f);
ok(glCalls.drawElements === f.drawCount && rr.stats.draws === f.drawCount, 'webgl2 executor drawElements ' + glCalls.drawElements + ' == ' + f.drawCount);
ok((glCalls.drawArrays || 0) === rs.draws, 'webgl2 executor drawArrays ' + glCalls.drawArrays);
const badStream = { ...f, stream: new Uint32Array([1, 77, 2]), streamF: new Float32Array(3) };
let threw = ''; try { rr.draw(badStream); } catch (e) { threw = e.message; }
ok(/unknown op 77/.test(threw), 'executor rejects unknown op: ' + threw);
console.log('rhi', JSON.stringify(rs), 'stream words', f.stream.length);
// --- picking (pure query) + selection from C++
ed.command('node.select', { id: ball.id }); ed.command('view.focus'); x.fm_select_entity(0);
f = ed.render(1280, 720);
ok(x.fm_engine_pick(640, 360) === ball.id && x.fm_engine_get_selection() === 0, 'pick returns ball without selecting');
ok(x.fm_engine_pick(2, 2) === 0, 'pick empty corner');
ok(x.fm_select_entity(ball.id) === 1 && ed.snapshot().selection === ball.id, 'fm_select_entity');
ok(x.fm_select_entity(987654) === 0 && /no node/.test(outJson(x.fm_out_len()).error), 'select unknown id fails with error');
// --- transforms + hierarchy edits + undo/redo through exports
const pp = f32([1, 2, 3]), rp = f32([0, 90, 0]);
ok(x.fm_set_transform(ball.id, pp, rp, 0) === 1, 'fm_set_transform');
s = ed.snapshot(); ok(s.inspector.position.join() === '1,2,3' && Math.abs(s.inspector.rotation[1] - 90) < 1e-3, 'transform applied ' + s.inspector.position + ' / ' + s.inspector.rotation);
ok(x.fm_engine_undo() === 1 && ed.snapshot().inspector.position[1] === 3, 'undo transform');
ok(x.fm_engine_redo() === 1 && ed.snapshot().inspector.position[1] === 2, 'redo transform');
const boxId = withStr('MeshInstance3D', (tp, tl) => withStr('Crate', (np, nl) => x.fm_engine_create_entity(tp, tl, np, nl, root.id)));
ok(boxId > 0 && ed.snapshot().nodes.some((n) => n.id === boxId && n.name === 'Crate'), 'create entity ' + boxId);
ok(withStr('Crate2', (np, nl) => x.fm_engine_rename_entity(boxId, np, nl)) === 1 && ed.snapshot().nodes.find((n) => n.id === boxId).name === 'Crate2', 'rename');
ok(withStr('bad/name', (np, nl) => x.fm_engine_rename_entity(boxId, np, nl)) === 0, 'rename rejects invalid name');
ok(x.fm_engine_reparent_entity(boxId, ball.id, 1) === 1 && ed.snapshot().nodes.find((n) => n.id === boxId).depth === 2, 'reparent under Ball');
ok(x.fm_engine_get_entity_count() === 6, 'count after create');
ok(x.fm_engine_delete_entity(boxId) === 1 && x.fm_engine_get_entity_count() === 5, 'delete');
ok(x.fm_engine_undo() === 1 && x.fm_engine_get_entity_count() === 6, 'undo delete');
ok(x.fm_engine_delete_entity(boxId) === 1, 'delete again');
const ex = withStr('node.rename', (ip, il) => withStr(JSON.stringify({ id: ball.id, name: 'Ball' }), (ap, al) => outJson(x.fm_execute_command(ip, il, ap, al))));
ok(ex.ok, 'fm_execute_command');
const gs = outJson(x.fm_get_scene_snapshot()); ok(gs.nodes.length === 5 && gs.selection === ed.snapshot().selection, 'fm_get_scene_snapshot ' + gs.nodes.length);
// --- dock layout (PanelLayout) + SessionSerializer + persistence string
s = ed.snapshot();
const dockOf = (n) => s.layout.find((p) => p.name === n);
ok(dockOf('hierarchy').dock === 'left' && dockOf('inspector').dock === 'right' && dockOf('output').dock === 'bottom', 'default docks');
ok(['left', 'right', 'bottom'].every((z) => s.layout.filter((p) => p.dock === z && p.active).length === 1), 'one active tab per zone');
ok(ed.command('panel.move', { name: 'assets', dock: 'right', before: 'inspector' }).ok, 'move assets right');
s = ed.snapshot();
const right = s.layout.filter((p) => p.dock === 'right').map((p) => p.name);
ok(right[0] === 'assets' && dockOf('assets').active && !dockOf('inspector').active, 'assets first + active in right: ' + right);
ok(s.layout.filter((p) => p.dock === 'left' && p.active).length === 1, 'left still has an active tab');
ok(ed.command('panel.dock', { dock: 'left', size: 333 }).ok && ed.snapshot().docks.left.size === 333, 'dock size');
ok(ed.command('panel.dock', { dock: 'bottom', collapsed: true }).ok && ed.snapshot().docks.bottom.collapsed === true, 'collapse bottom');
ok(!ed.command('panel.move', { name: 'assets', dock: 'nowhere' }).ok, 'bad dock rejected');
ok(!ed.command('panel.dock', { dock: 'left', size: -5 }).ok, 'bad size rejected');
const savedLayout = ed.layoutGet();
ok(/"docks":\{/.test(savedLayout) && /"dock":"right"/.test(savedLayout), 'layout string has docks');
ok(ed.sessionJson().layout.panels.some((p) => p.name === 'assets' && p.dock === 'right'), 'SessionSerializer carries layout');
ed.layoutReset();
s = ed.snapshot(); ok(dockOf('assets').dock === 'left' && s.docks.left.size === 260 && !s.docks.bottom.collapsed, 'reset layout');
ok(ed.layoutSet(savedLayout), 'layoutSet');
s = ed.snapshot(); ok(dockOf('assets').dock === 'right' && s.docks.left.size === 333 && s.docks.bottom.collapsed, 'layout restored from string');
ok(!ed.layoutSet('not a layout'), 'layoutSet rejects garbage');
ok(ed.snapshot().layout.length === s.layout.length, 'garbage keeps layout');
const projL = ed.projectExport(); ed.layoutReset(); ok(ed.projectImport(projL).ok && ed.snapshot().layout.find((p) => p.name === 'assets').dock === 'right', 'layout saved in project');
ed.layoutReset();
// --- scripting
const sc1 = outJson(withStr('func answer()\n  return 6 * 7\nend\n', (p1, l1) => withStr('answer', (p2, l2) => x.fm_engine_script_run(p1, l1, p2, l2))));
ok(sc1.ok && parseFloat(sc1.result) === 42, 'script run ' + JSON.stringify(sc1));
const sc2 = outJson(withStr('func f(\n', (p1, l1) => x.fm_engine_script_check(p1, l1)));
ok(sc2.ok && sc2.errors.length >= 1, 'script check errors');
const cls = outJson(x.fm_engine_script_classes()); ok(cls.classdb.some((c) => c.name === 'Object') && Array.isArray(cls.scriptServer), 'ClassDB classes ' + cls.classdb.length);
// --- assets
ok(withStr('res://data/hello.txt', (pp2, pl) => withBytes(enc.encode('hi'), (dp, dl) => x.fm_engine_load_file(pp2, pl, dp, dl))) === 1, 'load_file');
ok(ed.snapshot().files.some((fl2) => fl2.path === 'res://data/hello.txt' && fl2.size === 2), 'file in FileSystem dock');
const geo = new Uint8Array(44);
new Float32Array(geo.buffer, 0, 9).set([0, 0, 0, 1, 0, 0, 0, 1, 0]);
new Uint16Array(geo.buffer, 36, 3).set([0, 1, 2]);
const gltf = { asset: { version: '2.0' }, scene: 0, scenes: [{ nodes: [0] }], nodes: [{ mesh: 0, name: 'TriNode' }],
  meshes: [{ name: 'Tri', primitives: [{ attributes: { POSITION: 0 }, indices: 1 }] }],
  buffers: [{ byteLength: 44, uri: 'data:application/octet-stream;base64,' + Buffer.from(geo).toString('base64') }],
  bufferViews: [{ buffer: 0, byteOffset: 0, byteLength: 36 }, { buffer: 0, byteOffset: 36, byteLength: 6 }],
  accessors: [{ bufferView: 0, componentType: 5126, count: 3, type: 'VEC3', min: [0, 0, 0], max: [1, 1, 0] },
    { bufferView: 1, componentType: 5123, count: 3, type: 'SCALAR' }] };
const gl1 = outJson(withBytes(enc.encode(JSON.stringify(gltf)), (dp, dl) => x.fm_engine_load_gltf(dp, dl)));
ok(gl1.ok && gl1.meshes.length === 1 && gl1.meshes[0].vertices === 3 && gl1.meshes[0].indices === 3 && gl1.nodes === 1, 'gltf ' + JSON.stringify(gl1));
ok(!outJson(withBytes(enc.encode('nope'), (dp, dl) => x.fm_engine_load_gltf(dp, dl))).ok, 'gltf garbage rejected');
const bmp = new Uint8Array(70), dv = new DataView(bmp.buffer);
bmp[0] = 66; bmp[1] = 77; dv.setUint32(2, 70, true); dv.setUint32(10, 54, true); dv.setUint32(14, 40, true);
dv.setInt32(18, 2, true); dv.setInt32(22, 2, true); dv.setUint16(26, 1, true); dv.setUint16(28, 24, true); dv.setUint32(34, 16, true);
const img = outJson(withBytes(bmp, (dp, dl) => x.fm_engine_load_image(dp, dl)));
ok(img.ok && img.width === 2 && img.height === 2, 'bmp ' + JSON.stringify(img));
// A-01: JPEG is stb_image now (the old decoder rejected every real JPEG and over-read on bad ones).
// Same 16x16 fixtures as tests/image_jpeg_fixtures.inc (4:2:0 baseline, progressive).
for (const [name, b64] of [['jpeg 4:2:0', '/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAMCAgICAgMCAgIDAwMDBAYEBAQEBAgGBgUGCQgKCgkICQkKDA8MCgsOCwkJDRENDg8QEBEQCgwSExIQEw8QEBD/2wBDAQMDAwQDBAgEBAgQCwkLEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBD/wAARCAAQABADASIAAhEBAxEB/8QAHwAAAQUBAQEBAQEAAAAAAAAAAAECAwQFBgcICQoL/8QAtRAAAgEDAwIEAwUFBAQAAAF9AQIDAAQRBRIhMUEGE1FhByJxFDKBkaEII0KxwRVS0fAkM2JyggkKFhcYGRolJicoKSo0NTY3ODk6Q0RFRkdISUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZmqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi4+Tl5ufo6erx8vP09fb3+Pn6/8QAHwEAAwEBAQEBAQEBAQAAAAAAAAECAwQFBgcICQoL/8QAtREAAgECBAQDBAcFBAQAAQJ3AAECAxEEBSExBhJBUQdhcRMiMoEIFEKRobHBCSMzUvAVYnLRChYkNOEl8RcYGRomJygpKjU2Nzg5OkNERUZHSElKU1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6goOEhYaHiImKkpOUlZaXmJmaoqOkpaanqKmqsrO0tba3uLm6wsPExcbHyMnK0tPU1dbX2Nna4uPk5ebn6Onq8vP09fb3+Pn6/9oADAMBAAIRAxEAPwD5V8KfCn7n+jfpXs3hP4U/c/0b9K9i8J/Cn7n+jenavZvCnwp+5/o36V18Q+IG/vk+D3ij/D9/t1P/2Q=='],
                           ['jpeg progressive', '/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAMCAgICAgMCAgIDAwMDBAYEBAQEBAgGBgUGCQgKCgkICQkKDA8MCgsOCwkJDRENDg8QEBEQCgwSExIQEw8QEBD/2wBDAQMDAwQDBAgEBAgQCwkLEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBD/wgARCAAQABADASIAAhEBAxEB/8QAFQABAQAAAAAAAAAAAAAAAAAABgf/xAAVAQEBAAAAAAAAAAAAAAAAAAABA//aAAwDAQACEAMQAAABlTNizqf/xAAWEAADAAAAAAAAAAAAAAAAAAAABAX/2gAIAQEAAQUCVlCkoUlCso//xAAXEQEAAwAAAAAAAAAAAAAAAAAGACEy/9oACAEDAQE/AR6jNz//xAAXEQADAQAAAAAAAAAAAAAAAAAABQZh/9oACAECAQE/AWFBp//EABUQAQEAAAAAAAAAAAAAAAAAAAAy/9oACAEBAAY/ApSlL//EABUQAQEAAAAAAAAAAAAAAAAAAAAx/9oACAEBAAE/IZkSJM//2gAMAwEAAgADAAAAEAv/xAAWEQADAAAAAAAAAAAAAAAAAAAAQaH/2gAIAQMBAT8Qms//xAAVEQEBAAAAAAAAAAAAAAAAAAAAMf/aAAgBAgEBPxCz/8QAFxABAQEBAAAAAAAAAAAAAAAAAPFBof/aAAgBAQABPxCWhuHiW//Z']]) {
  const jpg = new Uint8Array(Buffer.from(b64, 'base64'));
  const r = outJson(withBytes(jpg, (dp, dl) => x.fm_engine_load_image(dp, dl)));
  ok(r.ok && r.width === 16 && r.height === 16 && r.channels === 3, name + ' ' + JSON.stringify(r));
  let survived = 0;  // every truncation and a header bomb must return an error, not trap
  for (let n = 0; n < jpg.length; n += 7) { outJson(withBytes(jpg.subarray(0, n), (dp, dl) => x.fm_engine_load_image(dp, dl))); survived++; }
  const bomb = jpg.slice();
  for (let i = 0; i + 8 < bomb.length; i++) if (bomb[i] === 0xFF && (bomb[i + 1] === 0xC0 || bomb[i + 1] === 0xC2)) { bomb.set([0xFF, 0xDC, 0xFF, 0xDC], i + 5); break; }
  ok(survived > 0 && !outJson(withBytes(bomb, (dp, dl) => x.fm_engine_load_image(dp, dl))).ok, name + ': truncations + 65500x65500 header handled');
}
const bigBmp = bmp.slice(); new DataView(bigBmp.buffer).setInt32(18, 1375731713, true);
ok(!outJson(withBytes(bigBmp, (dp, dl) => x.fm_engine_load_image(dp, dl))).ok, 'bmp width 1375731713 rejected');
const negGltf = JSON.parse(JSON.stringify(gltf)); negGltf.bufferViews[0].byteOffset = -4; negGltf.accessors[0].count = 2000000000;
const gl2 = outJson(withBytes(enc.encode(JSON.stringify(negGltf)), (dp, dl) => x.fm_engine_load_gltf(dp, dl)));
ok(gl2.meshes.every((m) => m.vertices === 0), 'gltf negative offset / huge count -> no geometry, no trap ' + JSON.stringify(gl2));
// --- animation
const clip = withStr('Bounce', (np, nl) => x.fm_engine_anim_clip_create(np, nl));
ok(clip === 1 && x.fm_engine_anim_add_key(clip, 0, 0, 0, 0, 0) === 1 && x.fm_engine_anim_add_key(clip, 0, 2, 0, 4, 0) === 1, 'anim keys');
const ap = x.fm_alloc(12);
ok(x.fm_engine_anim_sample(clip, 0, 1, ap) === 1 && Math.abs(readF(ap, 3)[1] - 2) < 1e-5, 'anim sample midpoint ' + readF(ap, 3));
const ci2 = outJson(x.fm_engine_anim_clip_info(clip)); ok(ci2.ok && ci2.duration === 2 && ci2.keys === 2, 'clip info ' + JSON.stringify(ci2));
ok(x.fm_engine_anim_add_key(99, 0, 0, 0, 0, 0) === 0, 'anim bad clip');
// --- audio (FM_WEBAUDIO build)
ok(x.fm_engine_audio_available() === 1, 'webaudio group compiled in');
const bus = withStr('Music', (np, nl) => x.fm_engine_audio_bus_create(np, nl, 0));
ok(bus > 0 && x.fm_engine_audio_bus_set_volume(bus, 0.5) === 1, 'audio bus');
ok(Math.abs(x.fm_engine_audio_bus_gain(bus) - 0.5) < 1e-6, 'bus gain ' + x.fm_engine_audio_bus_gain(bus));
ok(x.fm_engine_audio_bus_set_mute(bus, 1) === 1 && x.fm_engine_audio_bus_gain(bus) === 0, 'muted gain 0');
ok(outJson(x.fm_engine_audio_buses()).some((b) => b.name === 'Music' && b.muted), 'bus list');
x.fm_free(mp); x.fm_free(mp2); x.fm_free(pp); x.fm_free(rp); x.fm_free(ap);
// --- strict loader: every failure is an exact error, nothing renders
const realFetch = globalThis.fetch;
const single = fs.readFileSync(WEB + FM_ABI.singleFile, 'utf8');
const serve = (map) => { globalThis.fetch = async (url) => (url in map
  ? { ok: true, status: 200, text: async () => map[url], arrayBuffer: async () => (typeof map[url] === 'string' ? new TextEncoder().encode(map[url]).buffer : map[url]) }
  : { ok: false, status: 404 }); };
const loadErr = async (url) => { try { await FMWasm.load(url); return 'loaded'; } catch (e) { return e.message; } };
serve({});
ok(/HTTP 404/.test(await loadErr('wasm/fm_engine.js')), 'missing module -> HTTP 404 error');
serve({ 'wasm/empty.wasm': new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0]).buffer });
const emptyErr = await loadErr('wasm/empty.wasm');
ok(/missing \d+ export\(s\).*fm_engine_abi_version/.test(emptyErr), 'missing exports listed: ' + emptyErr.slice(0, 120));
serve({ 'wasm/bad.wasm': new Uint8Array([0, 97, 115, 109, 9, 9]).buffer });
ok(/not a valid WebAssembly module/.test(await loadErr('wasm/bad.wasm')), 'compile error reported');
const mid = single.indexOf('"wasm":"') + 5000;
const flipped = single.slice(0, mid) + (single[mid] === 'A' ? 'B' : 'A') + single.slice(mid + 1);
serve({ 'wasm/fm_engine.js': flipped });
ok(/sha256 mismatch/.test(await loadErr('wasm/fm_engine.js')), 'corrupt single file -> sha256 mismatch');
serve({ 'wasm/fm_engine.js': single.replace('"abi":' + FM_ABI.version, '"abi":1') });
ok(/built for ABI 1/.test(await loadErr('wasm/fm_engine.js')), 'ABI mismatch reported');
serve({ 'wasm/fm_engine.js': 'console.log(1)' });
ok(/payload not found/.test(await loadErr('wasm/fm_engine.js')), 'not a single file');
globalThis.fetch = realFetch;
// material maker (ABI v3): C++ LayeredMaterial commands + bake
{
  const sm = ed.snapshot();
  ok(Array.isArray(sm.materials) && sm.materials.length >= 1, 'materials in snapshot');
  ok(Array.isArray(sm.materialPatterns) && sm.materialPatterns.includes('brick') && sm.materialPatterns.includes('checker'), 'pattern list from C++');
  const m0 = sm.materials.find((m) => m.id === sm.activeMaterialId);
  ok(m0 && typeof m0.version === 'number' && typeof m0.preset === 'string' && m0.uvScale > 0, 'material carries version/preset/uvScale');
  const v0 = m0.version;
  ok(ed.command('mat.update', { id: m0.id, uvScale: 2, aoStrength: 0.5, emissive: [1, 0, 0], emissiveEnergy: 1.5 }).ok, 'mat.update');
  let m1 = ed.snapshot().materials.find((m) => m.id === m0.id);
  ok(m1.uvScale === 2 && m1.aoStrength === 0.5 && m1.emissive[0] === 1 && m1.version > v0, 'mat.update applied + version bumped');
  const add = ed.command('mat.layer.add', { id: m0.id, name: 'Rust', pattern: 'worley', color: [0.6, 0.3, 0.1], scale: 6, maskType: 'edge_wear' });
  ok(add.ok && typeof add.layerId === 'string', 'mat.layer.add returns layerId');
  m1 = ed.snapshot().materials.find((m) => m.id === m0.id);
  const L = m1.layers.find((l) => l.id === add.layerId);
  ok(L && L.pattern === 'voronoi' && L.uvScale === 6 && Math.abs(L.baseColor[0] - 0.6) < 1e-6 && L.maskType === 'edge_wear', 'aliases (worley/scale/color) mapped to C++ fields');
  ok(ed.command('mat.layer.update', { id: m0.id, layerId: add.layerId, patch: { enabled: false, blend: 'multiply', opacity: 2 } }).ok, 'mat.layer.update by layerId');
  const L2 = ed.snapshot().materials.find((m) => m.id === m0.id).layers.find((l) => l.id === add.layerId);
  ok(L2.visible === false && L2.blendMode === 'multiply' && L2.opacity === 1, 'patch aliases + clamping');
  ok(ed.command('mat.layer.update', { id: m0.id, index: 0, patch: { roughness: 0.25 } }).ok, 'mat.layer.update by index');
  ok(!ed.command('mat.layer.update', { id: m0.id, index: 99, patch: {} }).ok, 'bad layer index rejected');
  ok(ed.command('mat.layer.move', { id: m0.id, layerId: add.layerId, dir: -1 }).ok, 'mat.layer.move dir');
  const bake = ed.materialBake(m0.id, 32);
  ok(bake.size === 32 && bake.albedo.length === 32 * 32 * 4 && bake.ao.length === 32 * 32 * 4, 'C++ bake 5 RGBA planes');
  let lum = 0; for (let i = 0; i < bake.albedo.length; i += 4) lum += bake.albedo[i] + bake.albedo[i + 1] + bake.albedo[i + 2];
  ok(lum > 0 && bake.normal[2] > 127, 'bake has albedo + upward normals');
  let threw = false; try { ed.materialBake('nope', 32); } catch (e) { threw = /unknown material/.test(e.message); }
  ok(threw, 'bake of unknown material throws exact error');
  const wg = ed.command('mat.wgsl', { id: m0.id });
  ok(wg.ok && /fn /.test(wg.wgsl), 'mat.wgsl from C++ MaterialNodes');
  ok(ed.command('mat.layer.remove', { id: m0.id, layerId: add.layerId }).ok, 'mat.layer.remove');
  {
    // Draw record slot 23 = 1 + index of the node's material in snapshot().materials.
    const mesh = ed.snapshot().nodes.find((n) => n.type === 'StaticBody3D' || n.type === 'RigidBody3D');
    const ap = mesh ? ed.command('mat.apply', { id: m0.id, nodeId: mesh.id }) : { error: 'no mesh node' };
    ok(ap.ok, 'mat.apply to a mesh node ' + (ap.error || ''));
    const mats = ed.snapshot().materials;
    const fr = ed.render(640, 360);
    let slot = 0;
    for (let i = 0; i < fr.drawCount; i++) slot = Math.max(slot, fr.draws[i * 24 + 23]);
    ok(slot > 0 && mats[slot - 1] && mats[slot - 1].id === m0.id, 'draw record carries the material slot (' + slot + ')');
  }
  const nm = ed.command('mat.new', { name: 'Tmp', preset: 'brushed_steel' });
  ok(nm.ok && nm.id && ed.snapshot().materials.find((m) => m.id === nm.id).preset === 'brushed_steel', 'mat.new returns id + preset');
  ok(ed.command('mat.delete', { id: nm.id }).ok && !ed.snapshot().materials.some((m) => m.id === nm.id), 'mat.delete');
  // ABI v4: MaterialCraft / TextureCraft maps as the material source (C++ LayeredMaterial)
  ok(ed.abiManifest().abi === 5 && typeof x.fm_editor_material_set_source === 'function' && typeof x.fm_editor_particle_ptr === 'function', 'ABI v5 exports');
  const srcMat = ed.command('mat.new', { name: 'MC Source' });
  const srcPx = new Uint8Array(16 * 16 * 4);
  for (let i = 0; i < 256; i++) srcPx.set([30, 160, 90, 255], i * 4);
  let srcErr = ''; try { ed.materialSetSource(srcMat.id, 'baseColor', 16, srcPx); } catch (e) { srcErr = e.message; }
  ok(/mat\.source\.set/.test(srcErr), 'plane before mat.source.set -> exact C++ error: ' + srcErr);
  ok(ed.command('mat.source.set', { id: srcMat.id, kind: 'materialcraft', document: 'res://materials/materialcraft/E2E.mcraft', graph: 0 }).ok, 'mat.source.set');
  ok(ed.materialSetSource(srcMat.id, 'baseColor', 16, srcPx) === true, 'plane upload');
  srcErr = ''; try { ed.materialSetSource(srcMat.id, 'baseColor', 16, srcPx.subarray(0, 100)); } catch (e) { srcErr = e.message; }
  ok(/16x16 RGBA8|bytes/.test(srcErr), 'short plane rejected with the exact reason: ' + srcErr);
  const srcBake = ed.materialBake(srcMat.id, 16);
  ok(srcBake.albedo[0] === 30 && srcBake.albedo[1] === 160 && srcBake.albedo[2] === 90, 'C++ bake uses the uploaded MaterialCraft plane');
  const srcSnap = ed.snapshot().materials.find((m) => m.id === srcMat.id);
  ok(srcSnap.source && srcSnap.source.kind === 'materialcraft' && srcSnap.layers.length === 0 && srcSnap.source.loaded.includes('baseColor'), 'snapshot shows the source + loaded planes');
  ok(ed.command('mat.source.clear', { id: srcMat.id }).ok && !ed.snapshot().materials.find((m) => m.id === srcMat.id).source, 'mat.source.clear');
  const fsw = ed.command('fs.write', { path: 'res://materials/materialcraft/e2e.mcraft', base64: 'UEsDBA==' });
  ok(fsw.ok && ed.command('fs.read', { path: 'res://materials/materialcraft/e2e.mcraft', base64: true }).base64 === 'UEsDBA==', 'fs.read base64');
}
// ---- FM Flow (Orchestrator-style blueprint) through the real wasm ----
{
  ok(ed.command('mode.flow').ok && ed.snapshot().mode === 'flow', 'mode.flow accepted (was "unknown mode")');
  const cat = ed.command('flow.catalog');
  ok(cat.ok && cat.catalog.nodes.length >= 100 && cat.catalog.categories.length >= 10, 'flow catalog: ' + (cat.catalog ? cat.catalog.nodes.length : 0) + ' nodes');
  ok(ed.command('flow.new', { preset: 'Empty', path: 'res://e2e.flow' }).ok, 'flow.new');
  const ev = ed.command('flow.add', { type: 'OnReady', x: 0, y: 0 }).id;
  const loop = ed.command('flow.add', { type: 'ForLoop', x: 200, y: 0 }).id;
  const pr = ed.command('flow.add', { type: 'ExecPrint', x: 400, y: 0 }).id;
  ok(ev > 0 && loop > 0 && pr > 0, 'flow.add');
  ok(ed.command('flow.connect', { from: ev, fromPin: 0, to: loop, toPin: 0 }).ok, 'exec wire');
  ok(ed.command('flow.connect', { from: loop, fromPin: 0, to: pr, toPin: 0 }).ok, 'loop body wire');
  ok(!ed.command('flow.connect', { from: ev, fromPin: 0, to: pr, toPin: 1 }).ok, 'exec -> data refused');
  ok(ed.command('flow.set', { id: loop, pin: 'last', value: 2 }).ok, 'flow.set');
  const run = ed.command('flow.run', { event: 'Ready' });
  ok(run.ok && run.trace && run.trace[String(pr)] === 3, 'flow.run traces 3 loop iterations');
  const grp = ed.command('flow.group.collapse', { ids: [loop, pr], name: 'Body' });
  ok(grp.ok && grp.flow.groups.some((g) => g.name === 'Body'), 'node group collapse');
  const run2 = ed.command('flow.run', { event: 'Ready' });
  ok(run2.ok && run2.log.length === run.log.length, 'grouped graph runs the same');
  ok(ed.command('flow.group.expand', { id: grp.id }).ok, 'node group expand');
  ok(ed.command('flow.undo').ok && ed.command('flow.state').flow.canRedo, 'flow undo/redo');
  ok(ed.command('flow.save', { path: 'res://e2e.flow' }).ok && ed.command('fs.read', { path: 'res://e2e.flow' }).ok, 'flow.save writes the file');
  ed.command('mode.3d');
}
// ---- FM Layered PBR: C++ presets / masks / variation ----
{
  const snap = ed.snapshot();
  ok(['ceramic_tiles', 'oak_planks', 'cobblestone_path', 'rusty_iron', 'cliff_rock', 'denim_fabric', 'sci_fi_hex'].every((p) => snap.materialPresets.includes(p)), 'new layered presets in snapshot');
  ok(['tiles', 'planks', 'hexagons', 'cracks', 'rock', 'rust', 'cobblestone', 'fabric'].every((p) => snap.materialPatterns.includes(p)), 'new layered patterns in snapshot');
  ok(snap.materialMasks.includes('height') && snap.materialMasks.includes('edge_wear'), 'masks in snapshot');
  const m = ed.command('mat.new', { name: 'E2E Tiles' });
  ok(ed.command('mat.preset', { id: m.id, preset: 'ceramic_tiles' }).ok, 'mat.preset ceramic_tiles');
  const lm = ed.snapshot().materials.find((x) => x.id === m.id);
  ok(lm.layers.length >= 2 && lm.layers[0].pattern === 'tiles', 'preset layers');
  ok(ed.command('mat.layer.update', { id: m.id, layerId: lm.layers[0].id, patch: { variation: 0.75 } }).ok, 'variation patch');
  ok(Math.abs(ed.snapshot().materials.find((x) => x.id === m.id).layers[0].variation - 0.75) < 1e-6, 'variation stored');
  const t0 = performance.now();
  const b = ed.materialBake(m.id, 256);
  const ms = performance.now() - t0;
  ok(b.size === 256 && b.albedo.length === 256 * 256 * 4 && b.normal.length === 256 * 256 * 4, '256px C++ viewport bake (' + ms.toFixed(0) + ' ms)');
  let seam = 0, inner = 0;
  for (let y = 0; y < 256; y++) {
    seam += Math.abs(b.albedo[(y * 256 + 255) * 4] - b.albedo[(y * 256) * 4]);
    inner += Math.abs(b.albedo[(y * 256 + 128) * 4] - b.albedo[(y * 256 + 127) * 4]);
  }
  ok(seam <= inner * 2.5 + 512, 'bake tiles seamlessly (seam ' + seam + ' vs inner ' + inner + ')');
}
// ---- FluidVolume3D: C++ SPH (SPHFluid3D) in wasm -> particle buffer -> RHI particle pass ----
{
  const tank = ed.command('node.create', { type: 'FluidVolume3D', name: 'Tank', position: [0, 2, 0] });
  ok(tank.ok, 'FluidVolume3D created');
  ok(ed.command('node.set_property', { id: tank.id, key: 'fluid.particles', value: 2000 }).ok, 'fluid.particles');
  const bad = ed.command('node.set_property', { id: tank.id, key: 'fluid.nope', value: 1 });
  ok(!bad.ok && /unknown fluid property/.test(bad.error), 'unknown fluid key -> exact error: ' + bad.error);
  const t0 = performance.now();
  for (let i = 0; i < 120; i++) ed.tick(1 / 60);
  const fluidMs = (performance.now() - t0) / 120;
  const fr = ed.render(640, 360);
  ok(fr.particleCount >= 2000 && fr.particles.length === fr.particleCount * 8, 'particle buffer (' + fr.particleCount + ' records)');
  let finite = true, minY = 1e9, maxY = -1e9;
  for (let i = 0; i < fr.particleCount; i++) {
    for (let k = 0; k < 8; k++) finite = finite && Number.isFinite(fr.particles[i * 8 + k]);
    minY = Math.min(minY, fr.particles[i * 8 + 1]); maxY = Math.max(maxY, fr.particles[i * 8 + 1]);
  }
  // container: centre y=2, size y=2.5 -> [0.75, 3.25]; the fluid has fallen to the floor
  ok(finite && minY >= 0.74 && maxY <= 3.26, 'particles finite + inside the container (y ' + minY.toFixed(2) + '..' + maxY.toFixed(2) + ')');
  ok(minY < 0.9, 'fluid settled on the container floor');
  // the RHI stream carries PIPELINE(3) -> VERTEX_BUF(0, 4) -> ... -> DRAW(4, n)
  const s = fr.stream;
  let found = false;
  for (let i = 0; i + 3 < s.length; i++) if (s[i] === 5 && s[i + 1] === 3 && s[i + 2] === 8 && s[i + 4] === 4) { found = true; break; }
  ok(found, 'RHI stream has the particle pipeline + buffer');
  ed.command('node.select', { id: tank.id });
  const insp = ed.snapshot().inspector;
  ok(insp.fluid && insp.fluid.particles === 2000 && insp.fluidStats.particles === 2000 && insp.fluidStats.frames >= 120, 'inspector fluid settings + stats');
  ok(ed.command('fluid.reset', { id: tank.id }).ok && ed.snapshot().inspector.fluidStats.frames === 0, 'fluid.reset');
  console.log('fluid: 2000 particles, ' + fluidMs.toFixed(2) + ' ms per editor tick (wasm, 3 substeps + foam)');
  ok(ed.command('node.delete', { id: tank.id }).ok, 'delete fluid');
  ed.tick(1 / 60);
  ok(ed.render(640, 360).particleCount === 0, 'no particles after delete');
}
// ---- Water3D: C++ FFT ocean -> generated mesh slot -> frame.meshUpdates ----
{
  const n0 = x.fm_editor_mesh_count();
  ed.render(640, 360);  // settle mesh revisions
  const sea = ed.command('node.create', { type: 'Water3D', name: 'Sea' });
  ok(sea.ok, 'Water3D created');
  ed.tick(1 / 60);
  let fr = ed.render(640, 360);
  const up = (fr.meshUpdates || []).find((m) => m.index === n0);
  ok(up && up.name === 'ocean' && up.vertices.length === 129 * 129 * 6 && up.indices.length === 128 * 128 * 6, 'ocean mesh arrives as a mesh update');
  let draw = false;
  for (let i = 0; i < fr.drawCount; i++) if (fr.draws[i * 24 + 20] === n0 && fr.draws[i * 24 + 22] === 2) draw = true;
  ok(draw, 'ocean draw record uses water shading');
  const t0 = performance.now();
  for (let i = 0; i < 30; i++) { ed.tick(1 / 60); fr = ed.render(640, 360); }
  const oceanMs = (performance.now() - t0) / 30;
  ok(fr.meshUpdates && fr.meshUpdates.length === 1 && fr.meshUpdates[0].index === n0, 'only the animated ocean re-uploads each frame');
  fr = ed.render(640, 360);
  ok(!fr.meshUpdates, 'no updates without changes');
  console.log('ocean: 3 cascades 64^2 + 129^2 mesh, ' + oceanMs.toFixed(2) + ' ms per tick+render (wasm)');
  ok(ed.command('node.delete', { id: sea.id }).ok, 'delete ocean');
}
// strict errors
ok(!ed.command('node.create', { type: 'Nope' }).ok, 'strict type');
ok(!ed.command('bogus.cmd').ok, 'strict cmd');
// timings
let st = performance.now(); for (let i = 0; i < 50; i++) ed.snapshot(); const snapMs = (performance.now() - st) / 50;
console.log('frame tick+render ms', per.toFixed(2), 'snapshot ms', snapMs.toFixed(2), 'wasm stdout lines', stdout.length);
console.log(pass, 'passed', fail, 'failed');
process.exit(fail ? 1 : 0);
