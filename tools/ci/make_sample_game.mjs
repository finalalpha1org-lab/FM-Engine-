#!/usr/bin/env node
// FM Engine — builds the export smoke-test game with the real C++ engine (web-preview/wasm).
//
//   node tools/ci/make_sample_game.mjs <out.fm> [web-dir]
//
// Scene res://main.fm: a floor (StaticBody3D), a ball (RigidBody3D, FM Script) that falls under
// physics, a camera and a light. Export smoke tests start the exported game and check, through
// the player's ready report (?fmprobe=Ball), that the ball has fallen: the engine really ran.
import fs from 'fs';
import path from 'path';
import { fileURLToPath, pathToFileURL } from 'url';
import { webcrypto } from 'crypto';

const out = process.argv[2];
if (!out) { console.error('usage: make_sample_game.mjs <out.fm> [web-dir]'); process.exit(2); }
const WEB = path.resolve(process.argv[3] || path.join(path.dirname(fileURLToPath(import.meta.url)), '../../web-preview')) + '/';
if (!globalThis.crypto) globalThis.crypto = webcrypto;
globalThis.fetch = async (url) => {
  const b = fs.readFileSync(WEB + url);
  return { ok: true, status: 200, text: async () => b.toString('utf8'), arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) };
};
// file:// URLs: a bare absolute path (C:\...) is not an importable specifier on Windows.
await import(pathToFileURL(WEB + 'js/abi.js').href);
await import(pathToFileURL(WEB + 'js/wasm.js').href);

const ed = await globalThis.FMWasm.load('wasm/fm_engine.js', { onStdout: () => {}, onStderr: () => {} });
const must = (r, what) => { if (!r || !r.ok) { console.error('make_sample_game: ' + what + ' failed: ' + JSON.stringify(r)); process.exit(1); } return r; };
ed.projectNew('FM Export Smoke');
const root = must(ed.command('scene.create_root', { type: 'Node3D', name: 'World' }), 'root');
const floor = must(ed.command('node.create', { type: 'StaticBody3D', name: 'Floor', parent: root.id, position: [0, -0.5, 0] }), 'floor');
must(ed.command('node.set_transform', { id: floor.id, scale: [10, 1, 10] }), 'floor scale');
const ball = must(ed.command('node.create', { type: 'RigidBody3D', name: 'Ball', parent: root.id, position: [0, 3, 0] }), 'ball');
must(ed.command('node.create', { type: 'Camera3D', name: 'Cam', parent: root.id, position: [0, 2, 8] }), 'camera');
must(ed.command('node.create', { type: 'DirectionalLight3D', name: 'Sun', parent: root.id }), 'light');
must(ed.command('node.set_property', { id: ball.id, key: 'script', value: 'func update(dt)\n  set r rotate(0, dt, 0)\n  return 0\nend\n' }), 'script');
must(ed.command('scene.save_as', { path: 'res://main.fm' }), 'save');
// The exported game must start: verify with the same engine before writing it.
must(ed.command('game.play'), 'game.play');
for (let i = 0; i < 60; i++) ed.tick(1 / 60);
ed.command('node.select', { id: ball.id });
const y = ed.snapshot().inspector.position[1];
if (!(y < 2.5)) { console.error('make_sample_game: the ball did not fall (y=' + y + ')'); process.exit(1); }
must(ed.command('game.stop'), 'game.stop');
const bytes = ed.projectExport();
fs.mkdirSync(path.dirname(path.resolve(out)), { recursive: true });
fs.writeFileSync(out, bytes);
console.log('make_sample_game: ' + out + ' (' + bytes.length + ' bytes; ball fell to y=' + y.toFixed(2) + ' in 1 s)');
