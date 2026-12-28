// FM Engine — game player (web-preview/player.html).
//
// The runtime of every exported game: Web/HTML5 as is, and inside the native shells
// (fm_player on Windows / Linux / macOS, the Android WebView app, the iOS WKWebView app).
// The C++ engine (wasm/fm_engine.js, the same module the editor runs) imports the exported
// project (game/project.fm), starts the main scene (game.play) and records every frame through
// its RHI; js/renderer.js replays the WebGL2 command stream. There is no JavaScript game engine
// and no fallback: any failure is shown verbatim and reported to the native host.
//
// game/fmgame.json: {"format":"fm-game-1","name","project":"project.fm","version",...}
//
// Host reports (one JSON object, `{"event":"ready"|"error", ...}`):
//   fm_player (desktop)  POST /__fm/player/report  (header X-FM-Token from ?fmplayer=<token>)
//   Android              window.FMAndroid.report(json)          (@JavascriptInterface)
//   iOS                  webkit.messageHandlers.fmPlayer.postMessage(json)
//   all                  console line "FM_PLAYER_READY {json}" / "FM_PLAYER_ERROR {json}"
(function (global) {
  'use strict';

  const READY_FRAMES = 60;

  function query(name) {
    try { return new URLSearchParams(global.location.search).get(name); } catch (_) { return null; }
  }

  function report(event, data) {
    const msg = Object.assign({ event }, data);
    const json = JSON.stringify(msg);
    try { (event === 'ready' ? console.log : console.error)('FM_PLAYER_' + event.toUpperCase() + ' ' + json); } catch (_) { /* no console */ }
    try { if (global.FMAndroid && typeof global.FMAndroid.report === 'function') global.FMAndroid.report(json); } catch (_) { /* host gone */ }
    try {
      const h = global.webkit && global.webkit.messageHandlers && global.webkit.messageHandlers.fmPlayer;
      if (h) h.postMessage(json);
    } catch (_) { /* host gone */ }
    const token = query('fmplayer');
    if (token && typeof global.fetch === 'function') {
      global.fetch('/__fm/player/report', { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-FM-Token': token }, body: json })
        .catch(() => {});
    }
  }

  async function fetchOk(url) {
    let r;
    try { r = await global.fetch(url, { cache: 'no-cache' }); } catch (e) { throw new Error('Could not fetch ' + url + ': ' + (e && e.message ? e.message : e)); }
    if (!r.ok) throw new Error(url + ' returned HTTP ' + r.status);
    return r;
  }

  // Starts the game. opts: {canvas, base ('' = page dir), onStatus(text), onError(message), wasmUrl}
  async function start(opts) {
    const o = opts || {};
    const base = o.base || '';
    const canvas = o.canvas;
    const status = o.onStatus || (() => {});
    const state = { frames: 0, ready: false, error: null, name: '', startedMs: Date.now() };
    global.FM_PLAYER = state;

    status('Reading game/fmgame.json');
    const cfgText = await (await fetchOk(base + 'game/fmgame.json')).text();
    let cfg;
    try { cfg = JSON.parse(cfgText); } catch (e) { throw new Error('game/fmgame.json is not valid JSON: ' + e.message); }
    if (cfg.format !== 'fm-game-1') throw new Error('game/fmgame.json: unknown format ' + JSON.stringify(cfg.format) + ' (expected "fm-game-1")');
    state.name = String(cfg.name || 'FM Game');
    if (global.document) global.document.title = state.name;

    const ed = await global.FMWasm.load(base + (o.wasmUrl || 'wasm/fm_engine.js'), {
      onProgress: (m) => status(m),
      onStdout: (l) => console.log('[game]', l),
      onStderr: (l) => console.warn('[game]', l),
    });
    state.engine = ed;

    const projectFile = String(cfg.project || 'project.fm');
    if (!/^[\w.-]+\.fm$/.test(projectFile)) throw new Error('game/fmgame.json: bad project file name ' + JSON.stringify(projectFile));
    status('Loading ' + projectFile);
    const bytes = new Uint8Array(await (await fetchOk(base + 'game/' + projectFile)).arrayBuffer());
    const imp = ed.projectImport(bytes);
    if (!imp.ok) throw new Error('The engine could not load game/' + projectFile + ': ' + imp.error);
    const play = ed.command('game.play');  // the project's main scene (Project Settings)
    if (!play.ok) throw new Error('The engine could not start the game: ' + play.error);
    ed.command('mode.game');

    const renderer = new global.FMRenderer.Renderer(canvas);
    renderer.uploadMeshes(ed.meshes());

    // Input: keyboard (DOM keyCode, as in the editor), pointer / touch, wheel.
    const keyTarget = global;
    keyTarget.addEventListener('keydown', (e) => {
      if (e.key === 'F11') {
        // Fullscreen toggle (browser, WebView2, WebKitGTK; WKWebView where element fullscreen is enabled).
        e.preventDefault();
        const d = global.document;
        if (d.fullscreenElement) { if (d.exitFullscreen) d.exitFullscreen().catch(() => {}); }
        else if (d.documentElement.requestFullscreen) d.documentElement.requestFullscreen().catch(() => {});
        return;
      }
      if (e.key === 'F12') return;
      ed.key(e.keyCode, true);
      if (e.key.startsWith('Arrow') || e.key === ' ' || e.key === 'Tab') e.preventDefault();
    });
    keyTarget.addEventListener('keyup', (e) => ed.key(e.keyCode, false));
    global.addEventListener('blur', () => { for (let c = 8; c < 223; c++) ed.key(c, false); });
    const mods = (e) => (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.metaKey ? 8 : 0);
    const pos = (e) => {
      const r = canvas.getBoundingClientRect();
      const dpr = canvas.width / Math.max(1, r.width);
      return [(e.clientX - r.left) * dpr, (e.clientY - r.top) * dpr];
    };
    canvas.addEventListener('pointerdown', (e) => { const [x, y] = pos(e); try { canvas.setPointerCapture(e.pointerId); } catch (_) { /* jsdom */ } ed.pointer(0, x, y, e.button, mods(e)); canvas.focus(); });
    canvas.addEventListener('pointermove', (e) => { const [x, y] = pos(e); ed.pointer(1, x, y, e.button < 0 ? 0 : e.button, mods(e)); });
    canvas.addEventListener('pointerup', (e) => { const [x, y] = pos(e); ed.pointer(2, x, y, e.button, mods(e)); });
    canvas.addEventListener('wheel', (e) => { const [x, y] = pos(e); ed.wheel(x, y, e.deltaY < 0 ? 1 : -1); e.preventDefault(); }, { passive: false });
    canvas.addEventListener('contextmenu', (e) => e.preventDefault());

    let last = 0;
    const frame = (now) => {
      if (state.error) return;
      try {
        const dt = last ? Math.min(0.1, Math.max(0, (now - last) / 1000)) : 1 / 60;
        last = now;
        ed.tick(dt);
        const { w, h } = renderer.fit();
        const f = ed.render(w, h);
        // f's arrays view engine memory: read what the report needs before the next engine call.
        const draws = f.drawCount, gameCamera = f.camera[51] === 2;
        renderer.draw(f, null);
        state.frames++;
        if (!state.ready && state.frames >= READY_FRAMES) {
          state.ready = true;
          const snap = ed.snapshot();
          const info = {
            name: state.name, frames: state.frames, playState: snap.playState, nodes: snap.nodes.length,
            draws, gameCamera, width: w, height: h,
            runTime: snap.runTime, ms: Date.now() - state.startedMs,
          };
          // Optional probe (smoke tests): ?fmprobe=<node name> reports that node's runtime position.
          const probe = query('fmprobe') || cfg.probe;
          if (probe) {
            const n = snap.nodes.find((x) => x.name === probe);
            if (n) {
              ed.command('node.select', { id: n.id });
              const s2 = ed.snapshot();
              info.probe = { name: probe, position: s2.inspector && s2.inspector.position, runtime: !!(s2.inspector && s2.inspector.runtime) };
              ed.command('node.select', { id: 0 });
            } else {
              info.probe = { name: probe, missing: true };
            }
          }
          state.info = info;
          status('');
          report('ready', info);
          if (o.onReady) o.onReady(info);
        }
      } catch (e) {
        fail(e, o);
        return;
      }
      global.requestAnimationFrame(frame);
    };
    global.requestAnimationFrame(frame);
    return state;
  }

  function fail(e, o) {
    const message = (e && e.message) ? e.message : String(e);
    if (global.FM_PLAYER) global.FM_PLAYER.error = message;
    report('error', { message });
    if (o && o.onError) o.onError(message);
  }

  global.FMPlayer = { start, report, READY_FRAMES };

  // Page boot (player.html).
  const doc = global.document;
  if (doc && doc.getElementById('game') && !global.FM_PLAYER_NO_AUTOSTART) {
    const statusEl = doc.getElementById('fm-status');
    const errEl = doc.getElementById('fm-error');
    const opts = {
      canvas: doc.getElementById('game'),
      onStatus: (t) => { if (statusEl) { statusEl.textContent = t; statusEl.hidden = !t; } },
      onError: (m) => {
        if (statusEl) statusEl.hidden = true;
        if (errEl) { errEl.querySelector('pre').textContent = 'The game stopped:\n\n' + m; errEl.hidden = false; }
      },
    };
    start(opts).catch((e) => fail(e, opts));
  }
})(typeof window !== 'undefined' ? window : globalThis);
