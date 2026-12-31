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
const rawHtml = fs.readFileSync(ROOT + 'index.html', 'utf8');
// Classic scripts, in page order (the ES-module vendor bundle is optional and not run here).
const pageScripts = [...rawHtml.matchAll(/<script src="js\/([^"?]+)(?:\?[^"]*)?"><\/script>/g)].map((m) => m[1]);
let html = rawHtml.replace(/<script src="[^"]+"><\/script>/g, '');
const dom = new JSDOM(html, { runScripts: 'outside-only', pretendToBeVisual: true, url: 'http://localhost:8080/' });
const w = dom.window, d = w.document;
let pass = 0, fail = 0; const ok = (c, m) => { if (c) pass++; else { fail++; console.log('FAIL', m); } };
const errors = [];
w.addEventListener('error', (e) => errors.push(String(e.error || e.message)));
w.console.error = (...a) => errors.push(a.join(' '));
w.indexedDB = indexedDB;
w.WebAssembly = WebAssembly; w.TextEncoder = TextEncoder; w.TextDecoder = TextDecoder; w.crypto = globalThis.crypto;
w.fetch = async (url) => { const b = fs.readFileSync(ROOT + url); return { ok: true, status: 200, text: async () => b.toString('utf8'), json: async () => JSON.parse(b.toString('utf8')), arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) }; };
w.confirm = () => true;
w.HTMLDialogElement.prototype.showModal = function () { this.open = true; };
w.HTMLDialogElement.prototype.close = function () { this.open = false; this.dispatchEvent(new w.Event('close')); };
w.HTMLElement.prototype.setPointerCapture = () => {};
w.URL.createObjectURL = () => 'blob:x'; w.URL.revokeObjectURL = () => {};
// jsdom has no image decoder: every bitmap is 32x32 (pixels come from getImageData above).
w.createImageBitmap = async () => ({ width: 32, height: 32, close() {} });
// Fake WebGL2 + 2D contexts that record calls.
const glCalls = {};
function fakeCtx() {
  const cache = {};
  return new Proxy({}, { get(_, k) {
    if (k in cache) return cache[k];
    if (k === 'getShaderParameter') return cache[k] = () => true;
    if (k === 'createImageData') return cache[k] = (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) });
    // Decoded "images" (craft exports): a solid colour chosen by the test via w.__decodeRGBA.
    if (k === 'getImageData') return cache[k] = (x, y, w, h) => { const data = new Uint8ClampedArray(w * h * 4); const c = globalThis.__decodeRGBA || [128, 128, 128, 255]; for (let i = 0; i < w * h; i++) data.set(c, i * 4); return { width: w, height: h, data }; };
    if (k === 'getProgramParameter') return cache[k] = (p, q) => (q === cache.ACTIVE_UNIFORMS ? 0 : true);
    return cache[k] = function () { glCalls[k] = (glCalls[k] || 0) + 1; return {}; };
  }, set(_, k, v) { cache[k] = v; return true; } });
}
w.HTMLCanvasElement.prototype.getContext = function (t) { return (this._ctx = this._ctx || fakeCtx()); };
// jsdom has no canvas backend: data URLs are a fixed 1x1 PNG.
w.HTMLCanvasElement.prototype.toDataURL = function () { return 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg=='; };
ok(pageScripts.includes('abi.js') && pageScripts.includes('wasm.js') && pageScripts[pageScripts.length - 1] === 'main.js', 'page scripts: ' + pageScripts.join(' '));
for (const f of pageScripts) w.eval(fs.readFileSync(ROOT + 'js/' + f, 'utf8'));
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
  await until(() => !$('pm').hidden || !$('boot-error').hidden, 'boot', 30000);
  ok($('boot-error').hidden, 'no boot error: ' + $('boot-error').textContent.slice(0, 300));
  // First boot seeds one starter project (main.js); then create an empty 3D project
  // through the template dialog.
  await until(() => /My First 3D Project/.test($('pm-list').textContent), 'seeded project list');
  click($('pm-new')); await until(() => $('dlg-newproj').open, 'new project dialog');
  const tplCards = [...d.querySelectorAll('#np-templates .tpl-card')];
  ok(tplCards.length >= 3, 'templates listed from C++: ' + tplCards.length);
  const emptyCard = tplCards.find((c) => /Empty 3D/i.test(c.textContent));
  ok(!!emptyCard, 'empty 3D template card');
  click(emptyCard);
  { // Physics engine choices come from the C++ module (snapshot().physicsBackends), not HTML.
    const opts = [...$('np-physics').options].map((o) => o.value);
    ok(opts.includes('jolt') && opts.includes('fm') && !opts.includes('rapier'), 'new-project physics options from C++: ' + opts);
    ok($('np-physics').value === 'jolt', 'new projects default to Jolt: ' + $('np-physics').value);
    $('np-physics').value = 'fm';  // pick the non-default one: the choice must reach C++
  }
  $('np-name').value = 'Test Game';
  click($('np-ok'));
  await until(() => !$('editor').hidden, 'editor shown');
  {
    const opts = [...$('sel-physics').options].map((o) => o.value);
    ok(opts.join() === [...$('np-physics').options].map((o) => o.value).join(), 'toolbar physics options from C++: ' + opts);
    ok($('sel-physics').value === 'fm', 'new-project physics choice applied in C++: ' + $('sel-physics').value);
    $('sel-physics').value = 'jolt'; $('sel-physics').dispatchEvent(new w.Event('change')); await sleep(30);
    // refresh() re-reads the value from the C++ snapshot, so this is the project setting.
    ok($('sel-physics').value === 'jolt', 'toolbar switches the project backend (C++ setting): ' + $('sel-physics').value);
  }
  // main.js opens straight into the workspace (no blocking root card); the
  // root buttons stay available inside it.
  ok(treeNames().length === 0 && !!d.querySelector('[data-root="Node3D"]'), 'empty scene, root buttons present');
  { // Scene/Project menus must draw above the 2D/3D bar and scene tabs (iOS Safari overlap fix)
    const cs = (el) => w.getComputedStyle(el);
    const top = $('topbar'), drop = d.querySelector('#menus .menu .drop');
    ok(cs(top).position === 'relative' && Number(cs(top).zIndex) >= 200, 'top bar is a raised stacking context: ' + cs(top).position + ' z=' + cs(top).zIndex);
    ok(!!drop && Number(cs(drop).zIndex) > Number(cs(top).zIndex) && /translateZ/.test(cs(drop).transform), 'menu dropdown has its own raised layer: z=' + (drop && cs(drop).zIndex));
    const m0 = d.querySelector('#menus .menu');
    m0.firstChild.dispatchEvent(new w.MouseEvent('click', { bubbles: true }));
    ok(m0.classList.contains('open') && cs(drop).display === 'block', 'Scene menu opens');
    d.body.dispatchEvent(new w.MouseEvent('click', { bubbles: true }));
  }
  click(d.querySelector('[data-root="Node3D"]')); await sleep(30);
  ok(treeNames().length === 1 && $('vpempty').hidden, 'root created: ' + treeNames());
  // Add a RigidBody3D through the Create dialog
  click($('tree-add')); await until(() => $('dlg-create').open, 'create dlg');
  $('create-search').value = 'rigidbody3d'; $('create-search').dispatchEvent(new w.Event('input'));
  const hits = [...d.querySelectorAll('#create-list .pi')];
  ok(hits.length >= 1 && hits.length < 5 && /RigidBody3D/.test(hits[0].textContent) && hits[0].classList.contains('sel'), 'search filters node types: ' + hits.map((e) => e.textContent).join(' | '));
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
  const sigBtn = [...d.querySelectorAll('#rpane-node .sig')].find((s) => /body_entered/.test(s.textContent)).querySelector('button[title^="Connect"]');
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
  ok(zoneTabs('left').join() === 'hierarchy,assets' && zoneTabs('right').join() === 'inspector,environment,node,history' &&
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
  // Materials workspace: C++ material maker + built-in TextureCraft / MaterialCraft tabs
  click(d.querySelector('[data-mode="materials"]')); await sleep(60);
  ok(!$('matbar').hidden && !$('materialws').hidden && $('craftws').hidden && $('craftappws').hidden, 'materials: layered editor shown');
  await until(() => d.querySelectorAll('#materialws .mc-presets button').length > 0, 'material editor rendered');
  ok([...d.querySelectorAll('.mc-presets button')].map((b) => b.textContent).includes('Brick'), 'preset buttons labelled');
  const layersBefore = d.querySelectorAll('.mc-layer').length;
  click([...d.querySelectorAll('#materialws button')].find((b) => /^\+ (Add )?Layer$/.test(b.textContent))); await sleep(40);
  ok(d.querySelectorAll('.mc-layer').length === layersBefore + 1, 'add layer via C++ mat.layer.add');
  // Texture Paint / Material Nodes = the real TextureCraft / MaterialCraft (official web builds,
  // committed in web-preview/craft/) embedded in the editor.
  ok(!d.querySelector('[data-mattab="texturecraft"]') && !d.querySelector('[data-mattab="materialcraft"]'), 'no separate "app" tabs');
  const manifest = JSON.parse(fs.readFileSync(ROOT + 'craft/manifest.json', 'utf8'));
  ok(manifest.texturecraft && manifest.materialcraft && fs.existsSync(ROOT + 'craft/' + manifest.texturecraft.entry) && fs.existsSync(ROOT + 'craft/' + manifest.materialcraft.entry), 'craft builds committed: ' + Object.keys(manifest));
  click(d.querySelector('[data-mattab="texturepaint"]'));
  await until(() => !$('craftappws').hidden && $('craftws').hidden && $('materialws').hidden && d.querySelector('#craftappws iframe[title="TextureCraft"]'), 'Texture Paint -> TextureCraft embedded');
  const tcFrame = d.querySelector('#craftappws iframe[title="TextureCraft"]');
  ok(tcFrame.getAttribute('src') === 'craft/' + manifest.texturecraft.entry, 'TextureCraft frame src: ' + tcFrame.getAttribute('src'));
  ok(/TextureCraft/.test(d.querySelector('#craftappws .craft-bar').textContent) && /Apply maps to material/.test($('craftappws').textContent), 'TextureCraft bar + auto-apply toggle');
  ok(!d.querySelector('#craftappws .craft-missing'), 'no missing-bundle panel');
  click(d.querySelector('[data-mattab="materialnodes"]'));
  await until(() => !$('craftappws').hidden && $('craftws').hidden && d.querySelector('#craftappws iframe[title="MaterialCraft"]') && !d.querySelector('#craftappws iframe[title="MaterialCraft"]').hidden, 'Material Nodes -> MaterialCraft embedded');
  ok(d.querySelector('#craftappws iframe[title="MaterialCraft"]').getAttribute('src') === 'craft/' + manifest.materialcraft.entry, 'MaterialCraft frame src');
  ok(d.querySelector('#craftappws iframe[title="TextureCraft"]') === tcFrame, 'TextureCraft frame kept alive across tabs');
  // Export from inside the app -> res:// -> FM material applied to the selected mesh.
  // The bridge wraps <a download>.click() in the frame (what both apps' web downloads do).
  click([...d.querySelectorAll('.mi')].find((m) => /Add Cube/.test(m.textContent))); await sleep(40);
  click(d.querySelector('[data-mode="materials"]')); await sleep(30);
  click(d.querySelector('[data-mattab="texturepaint"]')); await sleep(30);
  const fw = tcFrame.contentWindow;
  ok(!!fw, 'TextureCraft frame window');
  const exportOk = await (async () => {
    if (!fw) return false;
    tcFrame.dispatchEvent(new w.Event('load'));   // jsdom does not load the build; install the bridge now
    const pm = w.FMPMHelpers;
    // Stored zip like TextureCraft's "<project>_textures.zip" (bytes only matter for the file names here).
    const zip = pm.createStoredZip({ 'Crate_BaseColor.png': 'png-a', 'Crate_Normal.png': 'png-b', 'Crate_OcclusionRoughnessMetallic.png': 'png-c' });
    fw.fetch = async () => ({ arrayBuffer: async () => zip.buffer.slice(zip.byteOffset, zip.byteOffset + zip.byteLength) });
    globalThis.__decodeRGBA = [200, 40, 20, 255];
    const a = fw.document.createElement('a');
    a.download = 'Crate_textures.zip'; a.href = 'blob:http://localhost:8080/abc';
    a.click();
    return until(() => /material "Crate" \(new\)/.test($('toast').textContent), 'export -> material toast', 6000);
  })();
  ok(exportOk, 'TextureCraft export -> material: ' + $('toast').textContent);
  ok(/baseColor/.test($('toast').textContent) && /roughness/.test($('toast').textContent) && /applied to Cube/.test($('toast').textContent), 'maps linked + applied to the cube: ' + $('toast').textContent);
  click(d.querySelector('[data-mattab="layered"]')); await sleep(40);
  ok(/Crate \(TextureCraft\)/.test($('materialws').textContent), 'new material listed in the material editor');
  // Remove the helper cube again (the persisted-scene check below expects root + Ball).
  click(d.querySelector('[data-mode="3d"]')); await sleep(30);
  key('Delete'); await sleep(40);
  ok(!treeNames().some((n) => /Cube/.test(n)), 'helper cube deleted: ' + treeNames());
  click(d.querySelector('[data-mode="materials"]')); await sleep(30);
  ok(!d.querySelector('[data-mattab="mcnodes"]') && !$('mcnodews'), 'no separate "Node Graph (MaterialCraft)" tab');
  ok([...d.querySelectorAll('#matbar [data-mattab]')].map((b) => b.dataset.mattab).join(',') === 'layered,texturepaint,materialnodes', 'material tabs: FM Layered, Texture Paint, Material Nodes');
  click(d.querySelector('[data-mattab="layered"]')); await sleep(30);
  ok(!$('materialws').hidden && $('craftws').hidden && $('craftappws').hidden, 'back to layered editor');
  click(d.querySelector('[data-mode="3d"]')); await sleep(30);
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
  // Export Game dialog: six platforms; Web builds a playable zip (player + C++ engine + project).
  {
    let zipBytes = null;
    const realZip = w.FMPMHelpers.createStoredZip;
    w.FMPMHelpers.createStoredZip = (files, date) => (zipBytes = realZip(files, date));
    click([...d.querySelectorAll('.mi')].find((m) => /Export Game \(/.test(m.textContent))); await sleep(20);
    ok($('dlg-export-game').open, 'export dialog opens from the Project menu');
    const tiles = [...d.querySelectorAll('#export-platforms-grid .tpl-card')].map((b) => b.getAttribute('data-platform'));
    ok(tiles.join() === 'web,windows,linux,macos,android,ios', 'export platforms: ' + tiles);
    ok($('export-game-name').value === 'Test Game' && $('export-app-id').value === 'com.fmengine.testgame', 'title + package id prefilled: ' + $('export-app-id').value);
    click(d.querySelector('#export-platforms-grid [data-platform=windows]')); await sleep(10);
    ok($('export-start-btn').disabled && /desktop app/.test($('export-platform-hint').textContent), 'native export in the browser: disabled with the reason');
    click(d.querySelector('#export-platforms-grid [data-platform=android]')); await sleep(10);
    ok(!$('export-mobile-row').hidden && $('export-desktop-row').hidden, 'mobile options for Android');
    click(d.querySelector('#export-platforms-grid [data-platform=web]')); await sleep(10);
    ok(!$('export-start-btn').disabled, 'web export enabled');
    $('export-app-id').value = 'bad id'; click($('export-start-btn')); await sleep(10);
    ok(/reverse-DNS/.test($('export-err').textContent), 'invalid package id refused');
    $('export-app-id').value = 'com.studio.testgame';
    click($('export-start-btn'));
    await until(() => /Done:/.test($('export-log').textContent) || $('export-err').textContent, 'web export finished');
    ok(!$('export-err').textContent, 'web export error: ' + $('export-err').textContent);
    const files = zipBytes ? w.FMPMHelpers.readStoredZip(zipBytes) : {};
    const names = Object.keys(files).sort();
    ok(['game/fmgame.json', 'game/project.fm', 'index.html', 'js/player.js', 'js/renderer.js', 'js/wasm.js', 'wasm/fm_engine.js'].every((n) => names.includes(n)), 'web zip contents: ' + names);
    const cfg = files['game/fmgame.json'] ? JSON.parse(new TextDecoder().decode(files['game/fmgame.json'])) : {};
    ok(cfg.format === 'fm-game-1' && cfg.name === 'Test Game' && cfg.appId === 'com.studio.testgame', 'fmgame.json: ' + JSON.stringify(cfg));
    ok(files['game/project.fm'] && String.fromCharCode(...files['game/project.fm'].subarray(0, 6)) === 'FMPROJ', 'project.fm is the C++ project archive');
    ok(files['index.html'] && /js\/player\.js/.test(new TextDecoder().decode(files['index.html'])), 'index.html is the game player');
    w.FMPMHelpers.createStoredZip = realZip;
    click($('export-cancel')); await sleep(10);
    ok(!$('dlg-export-game').open, 'export dialog closes');
  }
  // Quit to PM, project listed, then Run from PM
  click([...d.querySelectorAll('.mi')].find((m) => /Quit to Project List/.test(m.textContent)));
  // The material edit above made the project dirty: Quit asks, "Save & Exit".
  await until(() => $('dlg-confirm').open && /Save/.test($('confirm-ok').textContent), 'save-changes prompt on quit');
  click($('confirm-ok'));
  await until(() => !$('pm').hidden, 'back to PM');
  const testProj = () => [...d.querySelectorAll('.proj')].find((p) => /Test Game/.test(p.textContent));
  await until(() => d.querySelectorAll('.proj').length === 2 && !!testProj(), 'project listed (seed + Test Game)');
  click(testProj()); await sleep(30);
  click($('pm-run')); await until(() => !$('editor').hidden, 'editor for run');
  await sleep(150);
  ok(/PLAYING/.test($('st-play').textContent), 'run from project manager: ' + $('st-play').textContent + ' ' + $('toast').textContent);
  key('F8'); await until(() => !$('pm').hidden, 'F8 returns to PM');
  // Reopen and verify persistence through IndexedDB (.fm from C++)
  dbl(testProj()); await until(() => !$('editor').hidden, 'reopen');
  await sleep(50);
  ok(treeNames().length === 2 && treeNames()[1].includes('Ball'), 'persisted scene: ' + treeNames());
  ok($('boot-error').hidden, 'still alive');
  ok(errors.length === 0, 'no JS errors: ' + errors.slice(0, 3).join(' | '));
  console.log(pass, 'passed', fail, 'failed');
  process.exit(fail ? 1 : 0);
})().catch((e) => { console.log('HARNESS ERROR', e); process.exit(2); });
