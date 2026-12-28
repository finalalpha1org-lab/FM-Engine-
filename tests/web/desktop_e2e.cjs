// ============================================================================
// FM Engine — desktop editor end-to-end test (real fm_editor server + real craft-apps.js UI).
//
// Starts the native desktop host (fm_editor --serve-only, desktop/*.h) from a temporary suite
// folder laid out like a release:  suite/fm_editor  +  suite/MaterialCraft/materialcraft
// where "materialcraft" is tests/desktop/fake_craft_app (a stand-in that speaks the real apps'
// --control JSON-lines protocol). Then drives web-preview/js/desktop-bridge.js + craft-apps.js in
// jsdom over real HTTP: panel shows the bundled app, "Open in MaterialCraft" hands a project file
// to the app, an authenticated control request reaches it, and a file saved into the hand-off
// folder is imported into the project automatically.
//
// Run: FM_EDITOR=build/fm_editor FAKE_CRAFT=build/fake_craft_app node tests/web/desktop_e2e.cjs
// ============================================================================
const fs = require('fs');
const os = require('os');
const path = require('path');
const { spawn } = require('child_process');
const { JSDOM } = require('jsdom');

// FM_WEB: the directory fm_editor serves (CI: the packaged suite's editor/, which has the wasm).
const WEB = path.resolve(process.env.FM_WEB || path.join(__dirname, '../../web-preview'));
const editorBin = process.env.FM_EDITOR, fakeBin = process.env.FAKE_CRAFT;
if (!editorBin || !fakeBin) { console.error('set FM_EDITOR and FAKE_CRAFT'); process.exit(2); }

let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log('FAIL', m); } };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, what, ms = 8000) {
  const t0 = Date.now();
  while (Date.now() - t0 < ms) { if (await fn()) return true; await sleep(50); }
  ok(false, 'timeout: ' + what);
  return false;
}

(async () => {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'fm-desk-'));
  const suite = path.join(tmp, 'suite'), home = path.join(tmp, 'home');
  fs.mkdirSync(path.join(suite, 'MaterialCraft'), { recursive: true });
  fs.mkdirSync(path.join(home, 'Documents'), { recursive: true });
  const exe = process.platform === 'win32' ? '.exe' : '';
  fs.copyFileSync(editorBin, path.join(suite, 'fm_editor' + exe));
  fs.copyFileSync(fakeBin, path.join(suite, 'MaterialCraft', 'materialcraft' + exe));
  fs.chmodSync(path.join(suite, 'fm_editor' + exe), 0o755);
  fs.chmodSync(path.join(suite, 'MaterialCraft', 'materialcraft' + exe), 0o755);

  const child = spawn(path.join(suite, 'fm_editor' + exe), ['--serve-only', '--web', WEB], {
    env: Object.assign({}, process.env, { HOME: home, USERPROFILE: home }),
    stdio: ['ignore', 'pipe', 'inherit'],
  });
  let url = '';
  child.stdout.on('data', (b) => { url += b.toString(); });
  await until(() => /\n/.test(url), 'fm_editor prints its URL');
  url = url.trim().split('\n')[0];
  ok(/^http:\/\/127\.0\.0\.1:\d+\/\?fmdesktop=[0-9a-f]{64}$/.test(url), 'loopback URL with token: ' + url);
  const origin = new URL(url).origin;

  try {
    // The editor page itself is served by the native host.
    const page = await fetch(url);
    ok(page.status === 200 && /<html/i.test(await page.text()), 'index.html served by fm_editor');
    const wasm = await fetch(origin + '/wasm/fm_engine.js');
    ok(wasm.status === 200 && /javascript/.test(wasm.headers.get('content-type')), 'C++ engine module served');
    const denied = await fetch(origin + '/__fm/info');
    ok(denied.status === 403, 'native API refuses requests without the token');

    const dom = new JSDOM('<!doctype html><div id="craftappws"></div>', { runScripts: 'outside-only', pretendToBeVisual: true, url });
    const w = dom.window, d = w.document;
    w.fetch = (u, o) => fetch(new URL(u, origin).toString(), o);
    w.eval(fs.readFileSync(path.join(WEB, 'js/desktop-bridge.js'), 'utf8'));
    ok(!!w.FMDesktop && w.FMDesktop.token.length === 64, 'FMDesktop active inside the desktop window');
    const info = await w.FMDesktop.info();
    ok(info.ok && info.desktop && info.apps.length === 2, 'info over HTTP');
    ok(info.apps[0].found && /MaterialCraft[\\/]materialcraft/.test(info.apps[0].path), 'bundled MaterialCraft found');
    ok(!info.apps[1].found, 'TextureCraft absent in this suite');

    w.eval(fs.readFileSync(path.join(WEB, 'js/craft-apps.js'), 'utf8'));
    const toasts = [], imported = [];
    const projectBytes = new TextEncoder().encode('{"mcraft":1}');
    const host = w.FMCraftApps.create(d.getElementById('craftappws'), {
      desktop: w.FMDesktop,
      onToast: (m) => toasts.push(m),
      importFile: (p, bytes) => { imported.push([p, bytes.length]); return { ok: true }; },
      listProjectFiles: () => ['res://materials/Bricks.mcraft', 'res://scenes/main.fm'],
      readProjectFile: (p) => { if (p !== 'res://materials/Bricks.mcraft') throw new Error('unexpected ' + p); return projectBytes; },
    });

    // The official web builds (web-preview/craft/, committed) are served by fm_editor with the right types.
    const man = await (await fetch(origin + '/craft/manifest.json')).json();
    ok(man.texturecraft && man.materialcraft, 'craft manifest served: ' + Object.keys(man));
    for (const app of ['texturecraft', 'materialcraft']) {
      const dir = path.join(WEB, 'craft', app);
      const wasmFile = fs.readdirSync(dir).find((f) => f.endsWith('_bg.wasm'));
      const rw = await fetch(origin + '/craft/' + app + '/' + wasmFile);
      const body = Buffer.from(await rw.arrayBuffer());
      // The release .wasm holds gzip bytes its own loader inflates (DecompressionStream, see the
      // build's HOSTING.md): it must be served exactly as stored, without Content-Encoding.
      ok(rw.status === 200 && rw.headers.get('content-type') === 'application/wasm' && !rw.headers.get('content-encoding') &&
        body.length === fs.statSync(path.join(dir, wasmFile)).size && body[0] === 0x1f && body[1] === 0x8b,
        app + ' wasm served as application/wasm (' + rw.status + ' ' + rw.headers.get('content-type') + ' ' + body.length + ' bytes, magic ' + body.subarray(0, 4).toString('hex') + ')');
      const ri = await fetch(origin + '/craft/' + man[app].entry);
      ok(ri.status === 200 && /text\/html/.test(ri.headers.get('content-type')), app + ' index.html served');
    }

    // Texture Paint: TextureCraft runs inside the editor window; "Open PC app" switches to the PC app.
    host.show('texturecraft');
    await until(() => d.querySelector('iframe[title="TextureCraft"]'), 'TextureCraft embedded in fm_editor');
    ok(d.querySelector('iframe[title="TextureCraft"]').getAttribute('src') === 'craft/' + man.texturecraft.entry, 'embedded TextureCraft frame');
    const pcBtn = () => [...d.querySelectorAll('.craft-bar button')].find((b) => b.textContent === 'Open PC app');
    ok(!!pcBtn(), 'Open PC app button offered in the desktop window');
    pcBtn().click();
    await until(() => /was not found beside FM Engine/.test(d.body.textContent), 'texturecraft missing panel');
    ok(/TextureCraft[\\/]texturecraft/.test(d.body.textContent), 'missing panel lists the exact paths searched');
    const back = [...d.querySelectorAll('.craft-bar button')].find((b) => /^Back to TextureCraft in FM$/.test(b.textContent));
    ok(!!back, 'back-to-embedded button');
    back.click();
    await until(() => d.querySelector('iframe[title="TextureCraft"]') && !d.querySelector('iframe[title="TextureCraft"]').hidden && !/was not found/.test(d.body.textContent), 'back to embedded TextureCraft');

    host.show('materialcraft');
    await until(() => d.querySelector('iframe[title="MaterialCraft"]') && pcBtn(), 'MaterialCraft embedded in fm_editor');
    pcBtn().click();
    await until(() => /MaterialCraft — PC app/.test(d.body.textContent) && d.querySelector('.craft-desk select'), 'materialcraft panel');
    const opts = [...d.querySelectorAll('.craft-desk select option')].map((o) => o.value);
    ok(opts.length === 1 && opts[0] === 'res://materials/Bricks.mcraft', 'only files MaterialCraft opens are offered');
    const openBtn = [...d.querySelectorAll('.craft-desk button')].find((b) => b.textContent === 'Open in MaterialCraft');
    openBtn.click();
    await until(() => toasts.some((t) => /^Opened MaterialCraft with /.test(t)), 'open toast');
    const handed = path.join(home, 'Documents', 'FM Engine', 'Craft', 'MaterialCraft', 'Bricks.mcraft');
    ok(fs.existsSync(handed) && fs.readFileSync(handed, 'utf8') === '{"mcraft":1}', 'project file handed to the app folder');

    const r = await w.FMDesktop.rpc('materialcraft', 'session.inspect', {});
    ok(r.ok && r.reply && r.reply.result && r.reply.result.path === handed, 'authenticated control request reached the launched app: ' + JSON.stringify(r));

    // A file saved from the app into the hand-off folder is imported automatically (poll 3 s).
    fs.writeFileSync(path.join(path.dirname(handed), 'Bricks_maps.zip'), Buffer.alloc(1234, 7));
    await until(() => imported.some(([p]) => p === 'res://materials/materialcraft/Bricks_maps.zip'), 'auto import of a new hand-off file', 10000);
    ok(imported.find(([p]) => p.endsWith('Bricks_maps.zip'))[1] === 1234, 'imported bytes intact');
    ok(!imported.some(([p]) => p.endsWith('Bricks.mcraft')), 'files present before the panel opened are not re-imported');
    host.stop();

    // Game export through the native exporter (/__fm/export, desktop/GameExporter.h).
    const exInfo = await w.FMDesktop.exportInfo();
    ok(exInfo.ok && exInfo.platforms.length === 6 && exInfo.platforms.find((p) => p.id === 'web').available, 'export info: ' + JSON.stringify(exInfo).slice(0, 300));
    const fmBytes = new Uint8Array([...'FMPROJ'].map((c) => c.charCodeAt(0)).concat([1, 2, 3]));
    const steps = [];
    const res = await w.FMDesktop.exportGame({ platform: 'web', name: 'Desk Game', bytes: fmBytes }, (st) => steps.push(st), 50);
    const outDir = path.join(home, 'Documents', 'FM Engine', 'Exports', 'Desk-Game-web');
    ok(res && res.ok && res.artifact === path.join(outDir, 'index.html'), 'native web export: ' + JSON.stringify(res));
    ok(steps.some((st) => /game bundle/.test(st)), 'export progress steps: ' + steps.join(' | '));
    ok(fs.existsSync(path.join(outDir, 'wasm', 'fm_engine.js')) && fs.readFileSync(path.join(outDir, 'game', 'project.fm')).subarray(0, 6).toString() === 'FMPROJ',
      'exported bundle has the engine + project');
    const bad = await w.FMDesktop.exportGame({ platform: 'web', name: 'X', bytes: new Uint8Array([1, 2, 3, 4, 5, 6]) }, null, 50);
    ok(bad && !bad.ok && /FMPROJ/.test(bad.error), 'export of a non-project refused: ' + JSON.stringify(bad));
    if (process.env.FM_PLAYER) {
      // Host desktop export with the real fm_player template beside fm_editor.
      fs.copyFileSync(process.env.FM_PLAYER, path.join(suite, 'fm_player' + exe));
      fs.chmodSync(path.join(suite, 'fm_player' + exe), 0o755);
      const plat = process.platform === 'win32' ? 'windows' : process.platform === 'darwin' ? 'macos' : 'linux';
      const r2 = await w.FMDesktop.exportGame({ platform: plat, name: 'Desk Game', bytes: fmBytes }, null, 50);
      ok(r2 && r2.ok && fs.existsSync(r2.artifact), 'native ' + plat + ' export: ' + JSON.stringify(r2));
    }
  } finally {
    child.kill('SIGTERM');
    await sleep(200);
    fs.rmSync(tmp, { recursive: true, force: true });
  }
  console.log(`desktop_e2e: ${pass} passed, ${fail} failed`);
  process.exit(fail ? 1 : 0);
})().catch((e) => { console.error(e); process.exit(1); });
