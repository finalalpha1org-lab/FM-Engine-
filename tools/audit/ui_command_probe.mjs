// Audit (read-only): sends every editor command id that web-preview/js/*.js issues to the real
// C++ Wasm editor and lists the ones C++ rejects as "unknown command" (UI with no engine behind it).
// Usage: bash web-preview/build-wasm.sh && node tools/audit/ui_command_probe.mjs
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const WEB = ROOT + '/web-preview/';
globalThis.fetch = async (url) => { const b = fs.readFileSync(WEB + url); return { ok: true, status: 200, arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) }; };
await import(WEB + 'js/abi.js');
await import(WEB + 'js/wasm.js');
const ids = new Set();
for (const f of fs.readdirSync(WEB + 'js')) {
  if (!f.endsWith('.js') || f === 'engine-core.js') continue;  // engine-core.js is the JS fallback engine
  const src = fs.readFileSync(WEB + 'js/' + f, 'utf8');
  for (const m of src.matchAll(/(?:command|cmd|run|exec)\(\s*'([a-z0-9_]+\.[a-z0-9_.]+)'/g)) ids.add(m[1]);
}
const ed = await FMWasm.load(FM_ABI.singleFile, {});
ed.projectNew('Probe');
const root = ed.command('scene.create_root', { type: 'Node3D', name: 'W' });
const node = ed.command('node.create', { type: 'MeshInstance3D', name: 'M', parent: root.id });
const unknown = [];
for (const id of [...ids].sort()) {
  if (/^(project\.(new|open)|scene\.(open|new)|game\.(play|stop)|node\.delete)$/.test(id)) continue;
  const r = ed.command(id, { id: node.id });
  if (!r.ok && /unknown command/.test(r.error || '')) unknown.push(id);
}
const settings = ['rendering/backend', 'physics/3d/backend'].filter((k) => !ed.command('project.set', { key: k, value: 'x' }).ok);
console.log(JSON.stringify({ probed: ids.size, unknownCommands: unknown, rejectedProjectSettings: settings }, null, 2));
process.exit(unknown.length || settings.length ? 1 : 0);
