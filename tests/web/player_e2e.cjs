// FM Engine — exported game end-to-end: the real fm_player serves an exported game, the player
// page (index.html + js/player.js) runs in jsdom against it with the real C++ engine (Wasm),
// starts the main scene and reports "ready" to fm_player, which exits 0 with the report.
//
//   FM_GAME_EXE=<exported game executable> NODE_PATH=... node tests/web/player_e2e.cjs
//
// jsdom has no GPU: WebGL2 is a recording stub (as in ui_smoke.cjs). Everything else is real:
// the HTTP server + token, game/fmgame.json, project import, game.play, ticks, physics, report.
'use strict';
const { spawn } = require('child_process');
const { JSDOM, VirtualConsole } = require('jsdom');

const exe = process.env.FM_GAME_EXE;
if (!exe) { console.error('set FM_GAME_EXE to an exported game executable'); process.exit(2); }
const GHA = !!process.env.GITHUB_ACTIONS;
let pass = 0, fail = 0;
const ok = (c, m) => {
  if (c) { pass++; return; }
  fail++; console.log('FAIL', m);
  if (GHA) console.log('::error title=player_e2e::' + String(m).replace(/\r?\n/g, ' | ').slice(0, 900));
};

function fakeGl() {
  const cache = {};
  return new Proxy({}, { get(_, k) {
    if (k in cache) return cache[k];
    if (k === 'getShaderParameter' || k === 'getProgramParameter') return cache[k] = (p, q) => (q === cache.ACTIVE_UNIFORMS ? 0 : true);
    if (k === 'getUniformLocation') return cache[k] = () => ({});
    if (k === 'getAttribLocation') return cache[k] = () => 0;
    return cache[k] = function () { return {}; };
  }, set(_, k, v) { cache[k] = v; return true; } });
}

(async () => {
  const child = spawn(exe, ['--serve-only', '--smoke', '120', '--probe', 'Ball'], { stdio: ['ignore', 'pipe', 'pipe'] });
  let out = '', err = '';
  child.stderr.on('data', (d) => { err += d; });
  const exited = new Promise((res) => child.on('exit', (code) => res(code)));
  const url = await new Promise((res, rej) => {
    const t = setTimeout(() => rej(new Error('fm_player printed no URL; stderr: ' + err)), 15000);
    child.stdout.on('data', (d) => {
      out += d;
      const m = out.match(/^(http:\/\/127\.0\.0\.1:\d+\/\?fmplayer=[0-9a-f]+[^\s]*)$/m);
      if (m) { clearTimeout(t); res(m[1]); }
    });
  });
  ok(/fmprobe=Ball/.test(url), 'url carries the probe: ' + url);

  const pageErrors = [];
  const vc = new VirtualConsole();
  vc.on('jsdomError', (e) => pageErrors.push(String(e && (e.stack || e.message) || e)));
  vc.on('error', (...a) => pageErrors.push(a.join(' ')));
  vc.on('log', (...a) => { if (process.env.VERBOSE) console.log('[page]', ...a); });
  const dom = await JSDOM.fromURL(url, {
    runScripts: 'dangerously', resources: 'usable', pretendToBeVisual: true, virtualConsole: vc,
    beforeParse(w) {
      w.fetch = (u, o) => fetch(new URL(String(u), w.location.href), o);
      w.WebAssembly = WebAssembly; w.TextEncoder = TextEncoder; w.TextDecoder = TextDecoder; w.crypto = globalThis.crypto;
      w.HTMLCanvasElement.prototype.getContext = function () { return (this._gl = this._gl || fakeGl()); };
      w.HTMLElement.prototype.setPointerCapture = () => {};
    },
  });
  const code = await Promise.race([exited, new Promise((r) => setTimeout(() => r('timeout'), 130000))]);
  const w = dom.window;
  const state = w.FM_PLAYER || {};
  ok(code === 0, 'fm_player exit code 0 (got ' + code + '); stderr: ' + err.slice(-800) + ' page: ' + pageErrors.join(' | ').slice(0, 800) + ' state.error: ' + state.error);
  const line = out.trim().split(/\r?\n/).pop();
  let rep = {};
  try { rep = JSON.parse(line); } catch (e) { ok(false, 'report is not JSON: ' + line); }
  ok(rep.event === 'ready', 'ready report: ' + line);
  ok(rep.name === (process.env.FM_GAME_NAME || 'FM Export Smoke'), 'game name from fmgame.json: ' + rep.name);
  ok(rep.playState === 'playing', 'main scene playing: ' + rep.playState);
  ok(rep.frames >= 60, 'frames rendered: ' + rep.frames);
  ok(rep.gameCamera === true, 'game camera active');
  ok(rep.draws >= 2, 'draw calls recorded by the C++ RHI: ' + rep.draws);
  ok(rep.probe && rep.probe.runtime && Array.isArray(rep.probe.position) && rep.probe.position[1] < 2.5,
    'physics ran: Ball fell from y=3 to ' + JSON.stringify(rep.probe && rep.probe.position));
  ok(!state.error, 'no player error: ' + state.error);
  ok(w.document.title === rep.name, 'window title is the game name');
  if (child.exitCode === null) child.kill();
  w.close();
  console.log(`player_e2e: ${pass} passed, ${fail} failed`);
  process.exit(fail ? 1 : 0);
})().catch((e) => {
  console.log('FATAL', e && e.stack || e);
  if (GHA) console.log('::error title=player_e2e::FATAL ' + String(e && e.stack || e).replace(/\r?\n/g, ' | ').slice(0, 900));
  process.exit(1);
});
