// ============================================================================
// FM Engine — web editor UI smoke test (jsdom + real Wasm module)
// Runs web-preview/index.html + js/*.js in jsdom against the real
// single-file module wasm/fm_engine.js (WebGL is a recording stub, IndexedDB
// is fake-indexeddb) and clicks through Project Manager -> Editor -> Run,
// including the dock layout (tab drag/dock, pop-out, collapse, close,
// reset) backed by C++ PanelLayout and persisted in localStorage.
// Run: npm install --no-save jsdom@24 fake-indexeddb@6 && node tests/web/ui_smoke.cjs
// ============================================================================
const fs = require('fs');
const path = require('path');
const { JSDOM } = require('jsdom');
const { indexedDB } = require('fake-indexeddb');
const ROOT = path.resolve(__dirname, '../../web-preview') + '/';
let html = fs.readFileSync(ROOT + 'index.html', 'utf8').replace(/<script src="[^"]+"><\/script>/g, '');
const dom = new JSDOM(html, { runScripts: 'outside-only', pretendToBeVisual: true, url: 'http://localhost:8080/' });
const w = dom.window, d = w.document;
let pass = 0, fail = 0; const ok = (c, m) => { if (c) pass++; else { fail++; console.log('FAIL', m); } };
const errors = [];
w.addEventListener('error', (e) => errors.push(String(e.error || e.message)));
w.console.error = (...a) => errors.push(a.join(' '));
w.indexedDB = indexedDB;
w.WebAssembly = WebAssembly; w.TextEncoder = TextEncoder; w.TextDecoder = TextDecoder; w.crypto = globalThis.crypto;
w.fetch = async (url) => { const b = fs.readFileSync(ROOT + url); return { ok: true, status: 200, text: async () => b.toString('utf8'), arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) }; };
w.confirm = () => true;
w.HTMLDialogElement.prototype.showModal = function () { this.open = true; };
w.HTMLDialogElement.prototype.close = function () { this.open = false; this.dispatchEvent(new w.Event('close')); };
w.HTMLElement.prototype.setPointerCapture = () => {};
w.URL.createObjectURL = () => 'blob:x'; w.URL.revokeObjectURL = () => {};
// Fake WebGL2 + 2D contexts that record calls.
const glCalls = {};
function fakeCtx() {
  const cache = {};
  return new Proxy({}, { get(_, k) {
    if (k in cache) return cache[k];
    if (k === 'getShaderParameter') return cache[k] = () => true;
    if (k === 'getProgramParameter') return cache[k] = (p, q) => (q === cache.ACTIVE_UNIFORMS ? 0 : true);
    return cache[k] = function () { glCalls[k] = (glCalls[k] || 0) + 1; return {}; };
  }, set(_, k, v) { cache[k] = v; return true; } });
}
w.HTMLCanvasElement.prototype.getContext = function (t) { return (this._ctx = this._ctx || fakeCtx()); };
for (const f of ['abi.js', 'wasm.js', 'renderer.js', 'main.js']) w.eval(fs.readFileSync(ROOT + 'js/' + f, 'utf8'));
const $ = (id) => d.getElementById(id);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, m, t = 4000) { const s = Date.now(); while (Date.now() - s < t) { if (fn()) return true; await sleep(20); } ok(false, 'timeout: ' + m); return false; }
const click = (el) => el.dispatchEvent(new w.MouseEvent('click', { bubbles: true }));
const dbl = (el) => el.dispatchEvent(new w.MouseEvent('dblclick', { bubbles: true }));
const key = (k, o = {}) => w.dispatchEvent(new w.KeyboardEvent('keydown', Object.assign({ key: k, bubbles: true }, o)));
async function answerPrompt(v) { await until(() => $('dlg-prompt').open, 'prompt'); $('prompt-input').value = v; click($('prompt-ok')); await sleep(30); }
const tab = (name) => d.querySelector('.zone .ztabs .tab[data-name="' + name + '"]');
const zoneOf = (name) => { const t = tab(name); return t ? t.closest('.zone').dataset.zone : null; };
const zoneTabs = (z) => [...d.querySelectorAll('.zone[data-zone="' + z + '"] .ztabs .tab')].map((t) => t.dataset.name);
const fire = (el, type) => el.dispatchEvent(new w.Event(type, { bubbles: true }));
const treeNames = () => [...d.querySelectorAll('#tree .n')].map((n) => n.textContent);

(async () => {
  await until(() => !$('pm').hidden || !$('boot-error').hidden, 'boot');
  ok($('boot-error').hidden, 'no boot error: ' + $('boot-error').textContent.slice(0, 300));
  await until(() => /No projects yet/.test($('pm-list').textContent), 'empty project list');
  click($('pm-new')); await answerPrompt('Test Game');
  await until(() => !$('editor').hidden, 'editor shown');
  ok(!$('vpempty').hidden, 'create-root card visible');
  click(d.querySelector('[data-root="Node3D"]')); await sleep(30);
  ok(treeNames().length === 1 && $('vpempty').hidden, 'root created: ' + treeNames());
  // Add a RigidBody3D through the Create dialog
  click($('tree-add')); await until(() => $('dlg-create').open, 'create dlg');
  $('create-search').value = 'rigid'; $('create-search').dispatchEvent(new w.Event('input'));
  ok(d.querySelectorAll('#create-list .pi').length === 1, 'search filters node types');
  click($('create-ok')); await sleep(30);
  ok(!$('dlg-create').open && treeNames().length === 2, 'rigid body added: ' + treeNames());
  ok(/RigidBody3D/.test($('rpane-inspector').textContent) && /Mass/.test($('rpane-inspector').textContent), 'inspector shows rigid body');
  // Edit position Y via inspector
  const pos = d.querySelectorAll('#rpane-inspector .vec')[0].querySelectorAll('input');
  pos[1].value = '4'; pos[1].dispatchEvent(new w.Event('change'));
  await sleep(30);
  ok(d.querySelectorAll('#rpane-inspector .vec')[0].querySelectorAll('input')[1].value === '4', 'position committed via C++');
  // History tab lists actions; undo via Ctrl+Z
  click(tab('history'));
  ok(d.querySelectorAll('#rpane-history .h').length >= 4, 'history entries: ' + $('rpane-history').textContent);
  const histBefore = d.querySelector('#rpane-history .h.cur').textContent;
  key('z', { ctrlKey: true }); await sleep(30);
  ok(d.querySelector('#rpane-history .h.cur').textContent !== histBefore && d.querySelectorAll('#rpane-history .h.redo').length === 1, 'Ctrl+Z undid one step');
  key('z', { ctrlKey: true, shiftKey: true }); await sleep(30);
  ok(d.querySelectorAll('#rpane-history .h.redo').length === 0, 'Ctrl+Shift+Z redid it');
  click(tab('inspector'));
  // Rename via double click
  dbl(d.querySelectorAll('#tree .n')[1]); await answerPrompt('Ball');
  ok(treeNames()[1].includes('Ball'), 'renamed: ' + treeNames());
  // Node tab: connect body_entered to root
  click(tab('node'));
  ok(/body_entered/.test($('rpane-node').textContent), 'signals listed');
  const sigBtn = [...d.querySelectorAll('#rpane-node .sig')].find((s) => /body_entered/.test(s.textContent)).querySelector('button');
  click(sigBtn); await until(() => $('dlg-connect').open, 'connect dlg');
  click($('connect-ok')); await sleep(30);
  ok(!$('dlg-connect').open && /→/.test($('rpane-node').textContent), 'signal connected');
  click(tab('inspector'));
  // Attach script -> script workspace
  const attach = [...d.querySelectorAll('#rpane-inspector button')].find((b) => /Attach Script/.test(b.textContent));
  click(attach); await sleep(50);
  ok(!$('scriptws').hidden && /func update/.test($('code').value), 'script workspace with template');
  $('code').value = 'func update(dt)\n  wibble\n'; $('code').dispatchEvent(new w.Event('input'));
  await sleep(500);
  ok(/line 2/.test($('scripterrs').textContent) && /missing 'end'/.test($('scripterrs').textContent), 'live errors: ' + $('scripterrs').textContent);
  ok(d.querySelector('#gutter .bad') !== null, 'gutter marks bad line');
  $('code').value = 'func update(dt)\n  set r rotate(0, dt, 0)\n  return 0\nend\n'; $('code').dispatchEvent(new w.Event('input'));
  click($('script-apply')); await sleep(30);
  ok(!/\(\*\)/.test($('script-target').textContent), 'script applied');
  click(d.querySelector('[data-mode="3d"]')); await sleep(30);
  ok($('scriptws').hidden && !$('vpwrap').hidden, 'back to 3D');
  // Save (Ctrl+S) -> prompt for path
  key('s', { ctrlKey: true }); await answerPrompt('res://main.fm'); await sleep(100);
  ok(!/\(\*\)/.test($('scene-title').textContent) && /main\.fm/.test($('scene-title').textContent), 'saved: ' + $('scene-title').textContent);
  ok(/main\.fm/.test($('fs').textContent) && /main/.test($('fs').textContent), 'filesystem shows scene');
  // New script file -> opened through the side-effect-free fs.read (node selection survives)
  const selBefore = d.querySelector('#tree .n.sel') && d.querySelector('#tree .n.sel').textContent;
  click($('fs-newscript')); await answerPrompt('res://util.fms'); await sleep(60);
  ok(!$('scriptws').hidden && /func update/.test($('code').value), 'file script opened via fs.read');
  const selAfter = d.querySelector('#tree .n.sel') && d.querySelector('#tree .n.sel').textContent;
  ok(selBefore && selBefore === selAfter, 'node selection kept: ' + selBefore + ' / ' + selAfter);
  click(d.querySelector('[data-mode="3d"]')); await sleep(30);
  // Play / stop
  click($('run-current')); await sleep(200);
  ok(d.querySelector('[data-mode="game"]').classList.contains('on') && /PLAYING/.test($('st-play').textContent), 'playing in game view');
  ok(glCalls.drawElements > 0, 'renderer drew meshes: ' + glCalls.drawElements);
  click($('run-stop')); await sleep(60);
  ok(d.querySelector('[data-mode="3d"]').classList.contains('on') && $('st-play').textContent === '', 'stopped, back to 3D');
  // Output panel received log lines from C++
  await sleep(150);
  ok(d.querySelectorAll('#pane-output .l').length > 0, 'output log lines');
  // ---- Dock layout (C++ PanelLayout; localStorage persistence) ----
  ok(zoneTabs('left').join() === 'hierarchy,assets' && zoneTabs('right').join() === 'inspector,node,history' &&
     zoneTabs('bottom').join() === 'output,debugger,profiler', 'default zones: ' + zoneTabs('left') + ' | ' + zoneTabs('right') + ' | ' + zoneTabs('bottom'));
  ok(d.querySelector('.zone[data-zone="float"]').hidden, 'no floating window by default');
  // Drag the FileSystem tab onto the right dock's tab strip.
  fire(tab('assets'), 'dragstart');
  const rightStrip = d.querySelector('.zone[data-zone="right"] .ztabs');
  fire(rightStrip, 'dragover'); fire(rightStrip, 'drop'); await sleep(30);
  ok(zoneOf('assets') === 'right' && tab('assets').classList.contains('on'), 'dragged FileSystem to right dock: ' + zoneTabs('right'));
  ok(d.querySelector('.zone[data-zone="right"] .zbody section[data-panel="assets"]') && !d.querySelector('section[data-panel="assets"]').hidden, 'panel content moved with its tab');
  ok(/"dock":"right"/.test(w.localStorage.getItem('fm.editor.layout.v1')), 'layout persisted to localStorage');
  // Pop out (float) the active right panel, then dock it back left.
  click(d.querySelector('.zone[data-zone="right"] .zpop')); await sleep(30);
  ok(zoneOf('assets') === 'float' && !d.querySelector('.zone[data-zone="float"]').hidden, 'popped out to floating window');
  click([...d.querySelectorAll('.zone[data-zone="float"] .zbtn')].find((b) => b.title === 'Dock left')); await sleep(30);
  ok(zoneOf('assets') === 'left' && d.querySelector('.zone[data-zone="float"]').hidden, 'docked back left');
  // Drop a tab on the viewport -> floating.
  fire(tab('profiler'), 'dragstart'); fire($('vpwrap'), 'dragover'); fire($('vpwrap'), 'drop'); await sleep(30);
  ok(zoneOf('profiler') === 'float', 'drop on viewport floats the panel');
  // Collapse the left dock by double-clicking its splitter.
  fire(d.querySelector('.splitter[data-zone="left"]'), 'dblclick'); await sleep(30);
  ok(d.querySelector('.zone[data-zone="left"]').classList.contains('collapsed'), 'left dock collapsed');
  ok(/"left":\{"size":260,"collapsed":true\}/.test(w.localStorage.getItem('fm.editor.layout.v1')), 'collapse persisted: ' + w.localStorage.getItem('fm.editor.layout.v1').slice(0, 120));
  click(d.querySelector('.zone[data-zone="left"] .zcol')); await sleep(30);
  ok(!d.querySelector('.zone[data-zone="left"]').classList.contains('collapsed'), 'left dock expanded');
  // Close a tab, reopen from the Editor menu, then reset the layout.
  click(tab('debugger').querySelector('.x')); await sleep(30);
  ok(!tab('debugger'), 'debugger tab closed');
  click([...d.querySelectorAll('.mi')].find((m) => /Panels ▸ Debugger/.test(m.textContent))); await sleep(30);
  ok(zoneOf('debugger') === 'bottom', 'debugger reopened');
  click([...d.querySelectorAll('.mi')].find((m) => /Reset Layout/.test(m.textContent))); await sleep(30);
  ok(zoneOf('profiler') === 'bottom' && zoneTabs('left').join() === 'hierarchy,assets', 'reset layout');
  // Palette
  key('P', { ctrlKey: true, shiftKey: true }); await until(() => $('dlg-palette').open, 'palette');
  $('palette-search').value = 'toggle grid'; $('palette-search').dispatchEvent(new w.Event('input'));
  ok(d.querySelectorAll('#palette-list .pi').length >= 1, 'palette filter');
  $('palette-search').dispatchEvent(new w.KeyboardEvent('keydown', { key: 'Enter' })); await sleep(30);
  ok(!$('dlg-palette').open && !$('view-grid').classList.contains('on'), 'palette command ran (grid off)');
  // Project settings dialog
  click([...d.querySelectorAll('.mi')].find((m) => /Project Settings/.test(m.textContent))); await sleep(20);
  ok($('dlg-settings').open && /default_gravity/.test($('settings-body').textContent), 'settings dialog');
  click($('settings-close'));
  // Quit to PM, project listed, then Run from PM
  click([...d.querySelectorAll('.mi')].find((m) => /Quit to Project List/.test(m.textContent)));
  await until(() => !$('pm').hidden, 'back to PM');
  await until(() => d.querySelectorAll('.proj').length === 1, 'project listed');
  click(d.querySelector('.proj')); await sleep(30);
  click($('pm-run')); await until(() => !$('editor').hidden, 'editor for run');
  await sleep(150);
  ok(/PLAYING/.test($('st-play').textContent), 'run from project manager: ' + $('st-play').textContent + ' ' + $('toast').textContent);
  key('F8'); await until(() => !$('pm').hidden, 'F8 returns to PM');
  // Reopen and verify persistence through IndexedDB (.fm from C++)
  dbl(d.querySelector('.proj')); await until(() => !$('editor').hidden, 'reopen');
  await sleep(50);
  ok(treeNames().length === 2 && treeNames()[1].includes('Ball'), 'persisted scene: ' + treeNames());
  ok($('boot-error').hidden, 'still alive');
  ok(errors.length === 0, 'no JS errors: ' + errors.slice(0, 3).join(' | '));
  console.log(pass, 'passed', fail, 'failed');
  process.exit(fail ? 1 : 0);
})().catch((e) => { console.log('HARNESS ERROR', e); process.exit(2); });
