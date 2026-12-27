// ============================================================================
// FM Engine — built-in MaterialCraft node graph + TextureCraft stack UI test
// (jsdom + the real C++ Wasm editor).
//
// Drives web-preview/js/mc-node-editor.js through its UI: library -> add node, wire ports,
// edit parameters, undo, delete, save .mcraft into the C++ project, "Apply to material"
// (MaterialCraft maps -> mat.source.set + ABI v4 plane uploads -> C++ bake), then the
// TextureCraft panel: load, add the graph as a smart-material fill layer, apply its maps.
//
// The two Rust bridges are replaced by TEST DOUBLES below that speak the same wasm-bindgen ABI
// (fmc_* / ftc_*, FMB1 containers). The real bridges are covered by `cargo test` and
// tests/materialcraft_bridge_test.cpp in CI (job craft-bridges). The C++ side is the real module.
// Run: npm install --no-save jsdom@24 && node tests/web/mc_node_editor_test.cjs
// ============================================================================
const fs = require('fs');
const path = require('path');
const { JSDOM } = require('jsdom');
const WEB = path.resolve(__dirname, '../../web-preview') + '/';

const dom = new JSDOM('<!doctype html><div id="host" style="display:flex"></div>', { runScripts: 'outside-only', pretendToBeVisual: true, url: 'http://localhost:8080/' });
const w = dom.window, d = w.document;
let pass = 0, fail = 0; const ok = (c, m) => { if (c) pass++; else { fail++; console.log('FAIL', m); } };
w.WebAssembly = WebAssembly; w.TextEncoder = TextEncoder; w.TextDecoder = TextDecoder; w.crypto = globalThis.crypto;
w.fetch = async (url) => { const b = fs.readFileSync(WEB + url); return { ok: true, status: 200, arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) }; };
w.HTMLCanvasElement.prototype.getContext = () => ({ createImageData: (cw, ch) => ({ width: cw, height: ch, data: new Uint8ClampedArray(cw * ch * 4) }), putImageData() {} });
w.HTMLCanvasElement.prototype.toDataURL = () => 'data:image/png;base64,';
for (const f of ['abi.js', 'wasm.js', 'materialcraft-bridge.js', 'texturecraft-bridge.js', 'mc-node-editor.js']) w.eval(fs.readFileSync(WEB + 'js/' + f, 'utf8'));

// ---- FMB1 helper (same layout as the Rust bridges) -------------------------------------------
function fmb1(header, chunks) {
  const entries = []; let off = 0;
  for (const [meta, bytes] of chunks) { entries.push(Object.assign({}, meta, { offset: off, length: bytes.length })); off += bytes.length; }
  const json = Buffer.from(JSON.stringify(Object.assign({ ok: true, entries }, header)));
  const out = new Uint8Array(8 + json.length + off);
  out.set([0x46, 0x4d, 0x42, 0x31]); new DataView(out.buffer).setUint32(4, json.length, true); out.set(json, 8);
  let p = 8 + json.length; for (const [, b] of chunks) { out.set(b, p); p += b.length; }
  return out;
}
const solid = (n, rgba) => { const a = new Uint8Array(n * n * 4); for (let i = 0; i < n * n; i++) a.set(rgba, i * 4); return a; };

// ---- MaterialCraft bridge TEST DOUBLE (fmc_* ABI) --------------------------------------------
const LIB = [
  { id: 'uniform', label: 'Uniform Color', category: 'Generators', inputs: [], outputs: [{ id: 'output' }], params: [{ id: 'color', label: 'Color', default: { t: 'color', v: [0.5, 0.5, 0.5, 1] } }, { id: 'amount', label: 'Amount', default: { t: 'float', v: 0.5 }, min: 0, max: 1 }] },
  { id: 'blend', label: 'Blend', category: 'Filters', inputs: [{ id: 'a' }, { id: 'b' }], outputs: [{ id: 'output' }], params: [{ id: 'mode', label: 'Mode', default: { t: 'enum', v: 0 }, options: ['Mix', 'Add'] }] },
  { id: 'output', label: 'Output', category: 'Outputs', inputs: [{ id: 'input' }], outputs: [], params: [] },
];
const mcLog = [];
function makeMc() {
  let next = 3, history = [];
  let g = { index: 0, name: 'Test Graph', size: [256, 256], nodes: [], connections: [] };
  const node = (id, def, pos) => { const L = LIB.find((x) => x.id === def); return { id, def, label: L.label, pos, params: {}, inputs: L.inputs.map((p) => p.id), outputs: L.outputs.map((p) => p.id), disabled: false, cooked: { ms: 1, mean: 0.5, size: [256, 256] } }; };
  const reset = (sample) => { next = 3; history = []; g = { index: 0, name: 'Test Graph', size: [256, 256], nodes: sample ? [node(1, 'uniform', [0, 0]), node(2, 'output', [260, 0])] : [], connections: sample ? [{ from: 1, fromPort: 'output', to: 2, toPort: 'input' }] : [] }; };
  reset(true);
  const snap = () => JSON.parse(JSON.stringify(g));
  const commands = {
    'graph.node.add': (p) => { history.push(snap()); const n = node(next++, p.def, p.at || [0, 0]); g.nodes.push(n); if (p.connectFrom) g.connections.push({ from: p.connectFrom.node, fromPort: p.connectFrom.port, to: n.id, toPort: n.inputs[0] }); return { id: n.id }; },
    'graph.connect': (p) => { history.push(snap()); g.connections = g.connections.filter((c) => !(c.to === p.to && c.toPort === p.toPort)); g.connections.push({ from: p.from, fromPort: p.fromPort, to: p.to, toPort: p.toPort }); return null; },
    'graph.wire.delete': (p) => { history.push(snap()); for (const x of p.wires) g.connections = g.connections.filter((c) => !(c.to === x.to && c.toPort === x.toPort)); return null; },
    'graph.node.param': (p) => { history.push(snap()); const n = g.nodes.find((x) => x.id === p.id); if (!n) throw new Error('`graph.node.param`: no node ' + p.id); const def = LIB.find((x) => x.id === n.def).params.find((x) => x.id === p.param); n.params[p.param] = { t: def.default.t, v: p.value }; return null; },
    'graph.select': () => null,
    'graph.node.move': (p) => { history.push(snap()); for (const id of p.ids) g.nodes.find((x) => x.id === id).pos = p.to; return null; },
    'graph.node.disable': (p) => { history.push(snap()); for (const id of p.ids) g.nodes.find((x) => x.id === id).disabled = p.disabled; return null; },
    'edit.delete': (p) => { history.push(snap()); g.nodes = g.nodes.filter((n) => !p.ids.includes(n.id)); g.connections = g.connections.filter((c) => !p.ids.includes(c.from) && !p.ids.includes(c.to)); return null; },
    'edit.undo': () => { if (!history.length) throw new Error('`edit.undo` is not available: nothing to undo'); g = history.pop(); return null; },
    'edit.redo': () => { throw new Error('`edit.redo` is not available: nothing to redo'); },
  };
  const run = (id, params) => { mcLog.push(id); const f = commands[id]; if (!f) throw new Error('unknown command `' + id + '`'); return f(params || {}); };
  const reply = (fn) => { try { return JSON.stringify({ ok: true, result: fn() }); } catch (e) { return JSON.stringify({ ok: false, error: e.message }); } };
  return {
    fmc_abi: () => 1,
    fmc_call: (method, pj) => reply(() => {
      const p = pj ? JSON.parse(pj) : {};
      switch (method) {
        case 'bridge.info': return { bridgeAbi: 1, materialcraft: '0.5.0' };
        case 'library.list': return LIB;
        case 'session.new': reset(!!p.sample); return { graph: snap() };
        case 'session.inspect': return { graph: snap() };
        case 'command.run': return run(p.id, p.params);
        case 'command.batch': { const results = []; for (const [i, s] of p.steps.entries()) { try { results.push(run(s.id, s.params)); } catch (e) { return { completed: i, results, failed: { index: i, id: s.id, error: e.message } }; } } return { completed: results.length, results, failed: null }; }
        default: throw new Error('unknown method `' + method + '`');
      }
    }),
    fmc_open: (name, bytes) => reply(() => { if (bytes[0] !== 0x50) throw new Error('not a package'); reset(true); g.name = name; return { graph: snap() }; }),
    fmc_save: (name) => fmb1({}, [[{ name: name + '.mcraft', kind: 'mcraft' }, new Uint8Array([0x50, 0x4b, 3, 4, 1, 2])]]),
    fmc_material: () => fmb1({}, [[{ name: 'Test Graph.mcmat', kind: 'mcmat', graph: 0 }, new Uint8Array([0x4d, 0x43, 0x4d, 0x41, 9])]]),
    fmc_node_image: (id, port, size) => fmb1({}, [[{ node: id, port, width: size, height: size, format: 'rgba8' }, solid(size, [9, 9, 9, 255])]]),
    fmc_material_maps: (size) => fmb1({}, [
      [{ channel: 'baseColor', width: size, height: size }, solid(size, [200, 50, 25, 255])],
      [{ channel: 'roughness', width: size, height: size }, solid(size, [77, 77, 77, 255])],
      [{ channel: 'scattering', width: size, height: size }, solid(size, [1, 1, 1, 255])],   // not an FM channel: must be reported, not dropped silently
    ]),
    fmc_export: (params) => {
      const p = JSON.parse(params || '{}');
      if (p.profile !== 'maps') return fmb1({}, []);
      const png = new Uint8Array([0x89, 0x50, 0x4e, 0x47]);
      return fmb1({ report: { material: { name: g.name, graph: g.name, parameters: [], inputs: [], presets: [] },
        maps: [{ identifier: 'basecolor', usage: 'baseColor', file: g.name + '_basecolor.png', size: [p.size, p.size] }] } },
        [[{ name: g.name + '_basecolor.png' }, png]]);
    },
  };
}

// ---- TextureCraft bridge TEST DOUBLE (ftc_* ABI) ---------------------------------------------
function makeTc() {
  let layers = [], nextId = 1, mesh = 'builtin:plane';
  const inspect = () => ({ projectOpen: true, project: 'FM Material', mesh: { source: mesh }, activeTextureSet: 0, selectedLayer: layers.length ? layers[layers.length - 1].id : null, layers: layers.slice().reverse() });
  const reply = (fn) => { try { return JSON.stringify({ ok: true, result: fn() }); } catch (e) { return JSON.stringify({ ok: false, error: e.message }); } };
  const run = (id, p) => {
    if (id === 'layer.add.paint') { layers.push({ id: nextId++, name: 'Layer ' + nextId, kind: 'Paint', visible: true }); return null; }
    if (id === 'layer.visible') { layers.find((l) => l.id === p.layer).visible = p.visible; return null; }
    if (id === 'layer.select' || id === 'edit.undo') return null;
    if (id === 'layer.remove') { layers.pop(); return null; }
    throw new Error('unknown command `' + id + '`');
  };
  return {
    ftc_abi: () => 1,
    ftc_call: (method, pj) => reply(() => {
      const p = pj ? JSON.parse(pj) : {};
      if (method === 'bridge.info') return { bridgeAbi: 1, texturecraft: '0.7.4' };
      if (method === 'session.new') { layers = [{ id: nextId++, name: 'Layer 1', kind: 'Paint', visible: true }]; mesh = 'builtin:' + (p.mesh || 'plane'); return inspect(); }
      if (method === 'session.inspect') return inspect();
      if (method === 'command.run') return run(p.id, p.params || {});
      if (method === 'command.batch') { for (const s of p.steps) run(s.id, s.params || {}); return { completed: p.steps.length, results: [], failed: null }; }
      throw new Error('unknown method');
    }),
    ftc_add_cooked_material: (container, source) => reply(() => {
      const n = new DataView(container.buffer, container.byteOffset).getUint32(4, true);
      const h = JSON.parse(Buffer.from(container.subarray(8, 8 + n)).toString());
      if (!h.ok || !h.report || !h.report.maps.some((m) => m.usage === 'baseColor')) throw new Error('bad cooked container');
      if (!(source && source.length)) throw new Error('no .mcmat source');
      layers.push({ id: nextId++, name: h.report.material.name, kind: 'Fill', visible: true });
      return { kind: 'material', session: inspect() };
    }),
    ftc_open: (name) => reply(() => { if (!/\.mcmat$/.test(name)) throw new Error('unsupported'); layers.push({ id: nextId++, name: name.replace(/\.mcmat$/, ''), kind: 'Fill', visible: true }); return { kind: 'material', session: inspect() }; }),
    ftc_save: () => fmb1({}, [[{ kind: 'tcraft' }, new Uint8Array([0x54, 0x43, 1])]]),
    ftc_texture_maps: (set, size) => fmb1({ warnings: [] }, [
      [{ channel: 'baseColor', width: size, height: size }, solid(size, [10, 120, 240, 255])],
      [{ channel: 'normal', width: size, height: size }, solid(size, [128, 128, 255, 255])],
    ]),
    ftc_export: () => fmb1({}, []),
  };
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const until = async (f, what) => { for (let i = 0; i < 200; i++) { if (f()) return true; await sleep(10); } ok(false, 'timeout: ' + what); return false; };
const click = (el) => el.dispatchEvent(new w.MouseEvent('click', { bubbles: true }));
const btn = (root, text) => [...root.querySelectorAll('button')].find((b) => b.textContent === text);

(async () => {
  const ed = await w.FMWasm.load(w.FM_ABI.singleFile, {});
  ed.projectNew('Nodes');
  const mat = ed.command('mat.new', { name: 'Brick' });
  ok(mat.ok, 'C++ material');
  ed.command('mat.select', { id: mat.id });
  const toasts = [];
  const host = d.getElementById('host');
  const b64 = (bytes) => Buffer.from(bytes).toString('base64');
  const editor = w.FMMaterialCraftNodes.create(host, {
    loadBridge: async () => w.FMMaterialCraft.fromModule(makeMc(), {}),
    loadTextureCraft: async () => w.FMTextureCraft.fromModule(makeTc(), {}),
    getSnapshot: () => ed.snapshot(),
    cmd: (id, args) => ed.command(id, args),
    refresh: () => {},
    onToast: (m) => toasts.push(m),
    setSourcePlane: (id, ch, side, rgba) => ed.materialSetSource(id, ch, side, rgba),
    writeFile: (p, bytes) => ed.command('fs.write', { path: p, base64: b64(bytes) }),
    readFile: (p) => { const r = ed.command('fs.read', { path: p, base64: true }); if (!r.ok) throw new Error(r.error); return new Uint8Array(Buffer.from(r.base64, 'base64')); },
  });
  editor.show();
  await until(() => host.querySelectorAll('.mcn-node').length === 2, 'sample graph rendered');
  ok(host.querySelectorAll('.mcn-wire').length === 1, 'sample wire rendered');
  ok(host.querySelector('.mcn-title').textContent.includes('0.5.0'), 'MaterialCraft version shown');
  ok(host.querySelectorAll('.mcn-libitem').length === LIB.length, 'library lists the bridge catalog');
  ok(host.querySelector('.mcn-thumb img'), 'node thumbnail from fmc_node_image');

  // add a node from the library, with node 1 selected -> wired in automatically
  host.querySelector('.mcn-node[data-node="1"]').dispatchEvent(new w.MouseEvent('pointerdown', { bubbles: true }));
  click([...host.querySelectorAll('.mcn-libitem')].find((x) => x.textContent === 'Blend'));
  ok(host.querySelectorAll('.mcn-node').length === 3 && mcLog.includes('graph.node.add'), 'graph.node.add from the library');
  ok(host.querySelectorAll('.mcn-wire').length === 2, 'connectFrom wired the selected output into the new node');
  ok(host.querySelector('.mcn-node.sel').dataset.node === '3', 'new node selected');

  // parameters of the selected node: enum select -> graph.node.param
  const sel = host.querySelector('.mcn-props select');
  ok(sel && sel.options.length === 2, 'enum parameter rendered as options');
  sel.value = '1'; sel.dispatchEvent(new w.Event('change', { bubbles: true }));
  ok(mcLog.includes('graph.node.param'), 'graph.node.param sent');
  ok(host.querySelector('.mcn-props select').value === '1', 'parameter reflects MaterialCraft state');

  // wire: drag from Blend.output to Output.input (elementFromPoint stubbed: jsdom has no layout)
  const outDot = host.querySelector('.mcn-node[data-node="3"] .mcn-port.out');
  outDot.dispatchEvent(new w.MouseEvent('pointerdown', { bubbles: true, clientX: 10, clientY: 10 }));
  d.elementFromPoint = () => host.querySelector('.mcn-node[data-node="2"] .mcn-port.in');
  w.dispatchEvent(new w.MouseEvent('pointerup', { clientX: 300, clientY: 20 }));
  ok(mcLog.includes('graph.connect'), 'graph.connect from a port drag');

  // Alt+click on an input disconnects
  host.querySelector('.mcn-node[data-node="2"] .mcn-port.in').dispatchEvent(new w.MouseEvent('click', { bubbles: true, altKey: true }));
  ok(mcLog.includes('graph.wire.delete'), 'graph.wire.delete on Alt+click');

  // node drag -> graph.select + graph.node.move (one batch)
  const head = host.querySelector('.mcn-node[data-node="3"] .mcn-head');
  head.dispatchEvent(new w.MouseEvent('pointerdown', { bubbles: true, clientX: 0, clientY: 0 }));
  w.dispatchEvent(new w.MouseEvent('pointermove', { clientX: 40, clientY: 25 }));
  w.dispatchEvent(new w.MouseEvent('pointerup', { clientX: 40, clientY: 25 }));
  ok(mcLog.includes('graph.node.move'), 'graph.node.move after drag');

  // keyboard: Delete removes the selected node, Ctrl+Z restores it
  const stage = host.querySelector('.mcn-stage');
  host.querySelector('.mcn-node[data-node="3"]').dispatchEvent(new w.MouseEvent('pointerdown', { bubbles: true }));
  stage.dispatchEvent(new w.KeyboardEvent('keydown', { key: 'Delete', bubbles: true }));
  ok(host.querySelectorAll('.mcn-node').length === 2, 'edit.delete on Delete');
  stage.dispatchEvent(new w.KeyboardEvent('keydown', { key: 'z', ctrlKey: true, bubbles: true }));
  ok(host.querySelectorAll('.mcn-node').length === 3, 'edit.undo on Ctrl+Z');

  // errors are reported exactly
  click(btn(host, 'Redo'));
  ok(toasts.some((t) => /nothing to redo/.test(t)), 'MaterialCraft error surfaced: ' + toasts[toasts.length - 1]);

  // Apply to material: save .mcraft into the C++ project, upload planes, C++ bake uses them
  click(btn(host, 'Apply to material'));
  let s = ed.snapshot();
  const m = s.materials.find((x) => x.id === mat.id);
  ok(m.source && m.source.kind === 'materialcraft' && /\.mcraft$/.test(m.source.document), 'mat.source.set by Apply');
  ok(s.files.some((f) => f.path === m.source.document), '.mcraft saved into the project');
  ok(m.source.loaded.includes('baseColor') && m.source.loaded.includes('roughness'), 'planes uploaded: ' + JSON.stringify(m.source.loaded));
  ok(toasts.some((t) => /skipped scattering/.test(t)), 'non-FM channel reported, not silently dropped');
  const bake = ed.materialBake(mat.id, 8);
  ok(bake.albedo[0] === 200 && bake.albedo[1] === 50 && bake.roughness[0] === 77, 'C++ bake == MaterialCraft maps');

  // Publish .mcmat
  click(btn(host, 'Publish .mcmat'));
  ok(ed.snapshot().files.some((f) => /\.mcmat$/.test(f.path)), '.mcmat published into the project');

  // re-open the saved .mcraft from the project (fs.read base64 -> fmc_open)
  const openSel = host.querySelector('.mcn-bar select');
  const docOpt = [...openSel.options].find((o) => /\.mcraft$/.test(o.value));
  ok(!!docOpt, 'project .mcraft listed');
  openSel.value = docOpt.value; openSel.dispatchEvent(new w.Event('change', { bubbles: true }));
  ok(toasts.some((t) => /^Opened res:\/\//.test(t)), 'opened from the project');

  // ---- TextureCraft panel ----
  click(btn(host, 'Load TextureCraft engine'));
  await until(() => /TextureCraft layers 0\.7\.4/.test(host.querySelector('.mcn-tc').textContent), 'TextureCraft loaded');
  ok(host.querySelectorAll('.mcn-tclayer').length === 1, 'TextureCraft stack listed');
  click(btn(host, '+ Graph as fill layer'));
  ok(host.querySelectorAll('.mcn-tclayer').length === 2 && /Fill/.test(host.querySelector('.mcn-tc').textContent), 'MaterialCraft graph added as a TextureCraft fill layer');
  click(btn(host, '+ Paint layer'));
  ok(host.querySelectorAll('.mcn-tclayer').length === 3, 'layer.add.paint');
  click(host.querySelector('.mcn-tclayer button'));
  ok(host.querySelectorAll('.mcn-tclayer').length === 2, 'layer.select + layer.remove');
  click(btn(host, 'Apply TextureCraft maps'));
  s = ed.snapshot();
  const m2 = s.materials.find((x) => x.id === mat.id);
  ok(m2.source.kind === 'texturecraft' && /\.tcraft$/.test(m2.source.document) && s.files.some((f) => f.path === m2.source.document), 'TextureCraft maps -> source + .tcraft saved');
  const bake2 = ed.materialBake(mat.id, 8);
  ok(bake2.albedo[0] === 10 && bake2.albedo[2] === 240, 'C++ bake == TextureCraft composite');

  console.log(pass, 'passed', fail, 'failed');
  process.exit(fail ? 1 : 0);
})().catch((e) => { console.log('FATAL', e && e.stack || e); process.exit(1); });
