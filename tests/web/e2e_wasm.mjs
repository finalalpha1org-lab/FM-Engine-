// ============================================================================
// FM Engine — web editor Wasm end-to-end test (Node >= 20, no browser)
// Loads web-preview/wasm/fm_editor.wasm through the real browser loader
// (web-preview/js/wasm.js) and drives the C ABI: project, nodes, scripts,
// render buffers, picking, .fm save/load + CRC, play/stop, legacy ABI.
// Run: web-preview/build-wasm.sh && node tests/web/e2e_wasm.mjs
// ============================================================================
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
const WEB = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../web-preview') + '/';
globalThis.fetch = async (url) => { const b = fs.readFileSync(WEB + url); return { ok: true, status: 200, arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) }; };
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
const ed = await FMWasm.load('wasm/fm_editor.wasm', { onStdout: (l) => stdout.push(l), onStderr: (l) => stdout.push('E:' + l) });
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
const meshes = ed.meshes(); ok(meshes.length === 6 && meshes[0].vertices.length === 36 * 6, 'meshes');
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
// legacy ABI still works
const x = ed.x; ok(x.fm_engine_get_entity_count() === 5, 'legacy entity count');
// strict errors
ok(!ed.command('node.create', { type: 'Nope' }).ok, 'strict type');
ok(!ed.command('bogus.cmd').ok, 'strict cmd');
// timings
let st = performance.now(); for (let i = 0; i < 50; i++) ed.snapshot(); const snapMs = (performance.now() - st) / 50;
console.log('frame tick+render ms', per.toFixed(2), 'snapshot ms', snapMs.toFixed(2), 'wasm stdout lines', stdout.length);
console.log(pass, 'passed', fail, 'failed');
process.exit(fail ? 1 : 0);
