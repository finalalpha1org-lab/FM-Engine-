// ============================================================================
// FM Engine — web editor boot without a C++ Wasm module (jsdom)
// The C++ editor (wasm/fm_engine.js) is the only engine: when it cannot be
// loaded, the page must show the exact loader error and must NOT start the
// JS engine (engine-core.js / FMJsEngine) in its place.
// Run: npm install --no-save jsdom@24 fake-indexeddb@6 && node tests/web/boot_no_fallback.cjs
// ============================================================================
const fs = require('fs');
const path = require('path');
const { JSDOM } = require('jsdom');
const { indexedDB } = require('fake-indexeddb');
const ROOT = path.resolve(__dirname, '../../web-preview') + '/';
const rawHtml = fs.readFileSync(ROOT + 'index.html', 'utf8');
const pageScripts = [...rawHtml.matchAll(/<script src="js\/([^"?]+)(?:\?[^"]*)?"><\/script>/g)].map((m) => m[1]);
const html = rawHtml.replace(/<script src="[^"]+"><\/script>/g, '');
let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log('FAIL', m); } };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// One fresh page per scenario. `wasmBody(url)` returns the bytes served for
// wasm/fm_engine.js, or null for HTTP 404.
async function bootWith(name, wasmBody) {
  const dom = new JSDOM(html, { runScripts: 'outside-only', pretendToBeVisual: true, url: 'http://localhost:8080/' });
  const w = dom.window, d = w.document;
  const errors = [];
  w.console.error = (...a) => errors.push(a.join(' '));
  w.console.warn = () => {};
  w.indexedDB = indexedDB;
  w.WebAssembly = WebAssembly; w.TextEncoder = TextEncoder; w.TextDecoder = TextDecoder; w.crypto = globalThis.crypto;
  w.fetch = async (url) => {
    const u = String(url).split('?')[0];
    const b = u.startsWith('wasm/') ? wasmBody(u) : fs.readFileSync(ROOT + u);
    if (b === null) return { ok: false, status: 404, statusText: 'Not Found', text: async () => '', arrayBuffer: async () => new ArrayBuffer(0) };
    return { ok: true, status: 200, text: async () => b.toString('utf8'), json: async () => JSON.parse(b.toString('utf8')), arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength) };
  };
  w.HTMLCanvasElement.prototype.getContext = () => new Proxy({}, { get: () => () => ({}) });
  let jsEngineCreated = false;
  for (const f of pageScripts) {
    w.eval(fs.readFileSync(ROOT + 'js/' + f, 'utf8'));
    // Trap any attempt to start the JS engine in place of the C++ editor.
    if (f === 'engine-core.js' && w.FMJsEngine) {
      const real = w.FMJsEngine.create;
      w.FMJsEngine.create = (...a) => { jsEngineCreated = true; return real(...a); };
    }
  }
  const $ = (id) => d.getElementById(id);
  const t0 = Date.now();
  while (Date.now() - t0 < 15000 && $('boot-error').hidden && $('pm').hidden) await sleep(20);
  const res = {
    errorShown: !$('boot-error').hidden,
    errorText: $('boot-error').textContent,
    log: $('boot-log').textContent,
    status: $('boot-status').textContent,
    pmHidden: $('pm').hidden,
    editorHidden: $('editor').hidden,
    jsEngineCreated,
  };
  w.close();
  console.log('[' + name + '] ' + res.errorText.split('\n')[0]);
  return res;
}

(async () => {
  const single = fs.existsSync(ROOT + 'wasm/fm_engine.js') ? fs.readFileSync(ROOT + 'wasm/fm_engine.js') : null;

  // 1. Module missing (fresh clone, build-wasm.sh never run).
  let r = await bootWith('missing', () => null);
  ok(r.errorShown, 'missing: boot error shown');
  ok(/C\+\+ Wasm module failed to load \(wasm\/fm_engine\.js\)/.test(r.errorText), 'missing: names the module URL: ' + r.errorText.slice(0, 200));
  ok(/HTTP 404|404/.test(r.errorText), 'missing: exact loader reason (HTTP status): ' + r.errorText.slice(0, 200));
  ok(/build-wasm\.sh/.test(r.log), 'missing: build command shown in the loader log');
  ok(r.pmHidden && r.editorHidden, 'missing: Project Manager and editor stay hidden');
  ok(!r.jsEngineCreated, 'missing: JS engine was NOT started as a fallback');
  ok(!/open-source web host/i.test(r.log), 'missing: no "open-source web host" fallback message');

  // 2. Stale module built for another ABI (a checked header field: jsdom has no
  //    crypto.subtle, so the sha256 check is skipped there).
  if (single) {
    const bad = Buffer.from(single.toString('utf8').replace(/"abi":\d+/, '"abi":1'), 'utf8');
    r = await bootWith('stale-abi', () => bad);
    ok(r.errorShown && /failed to load/.test(r.errorText) && /built for ABI 1/.test(r.errorText), 'stale ABI: exact error shown: ' + r.errorText.slice(0, 200));
    ok(r.pmHidden && r.editorHidden && !r.jsEngineCreated, 'stale ABI: no editor, no JS engine');

    // 3. Control: the real module still boots into the Project Manager.
    r = await bootWith('real', () => single);
    ok(!r.errorShown && !r.pmHidden, 'real module: boots to the Project Manager: ' + r.errorText.slice(0, 200));
    ok(!r.jsEngineCreated, 'real module: JS engine not used');
  } else {
    console.log('note: wasm/fm_engine.js not built — corrupt/real scenarios skipped');
  }
  console.log(pass + ' passed ' + fail + ' failed');
  process.exit(fail ? 1 : 0);
})().catch((e) => { console.log('FATAL', e && e.stack || e); process.exit(1); });
