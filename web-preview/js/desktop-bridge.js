// FM Engine — desktop bridge (only active inside the fm_editor desktop window).
//
// fm_editor serves this editor on 127.0.0.1 and opens it as /?fmdesktop=<token>. The token
// authorises the native API (/__fm/*, desktop/DesktopApi.h) that launches the bundled
// MaterialCraft / TextureCraft PC apps and moves files between them and the project.
// In a normal browser `window.FMDesktop` is null and nothing here runs.
(function (global) {
  'use strict';

  function tokenFrom(loc) {
    try {
      const q = new URLSearchParams(loc.search || '');
      const t = q.get('fmdesktop');
      if (t && /^[0-9a-f]{64}$/.test(t)) {
        try { global.sessionStorage.setItem('fmdesktop', t); } catch (_) { /* storage disabled */ }
        return t;
      }
      const s = global.sessionStorage && global.sessionStorage.getItem('fmdesktop');
      return s && /^[0-9a-f]{64}$/.test(s) ? s : null;
    } catch (_) {
      return null;
    }
  }

  function toBase64(bytes) {
    let s = '';
    for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
    return btoa(s);
  }

  function fromBase64(b64) {
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  function create(token, fetchImpl) {
    const doFetch = fetchImpl || ((...a) => global.fetch(...a));

    // Every call resolves to the server's JSON ({ok, ...}); transport failures become {ok:false, error}.
    async function call(method, path, body) {
      try {
        const r = await doFetch(path, {
          method,
          headers: Object.assign({ 'X-FM-Token': token }, body !== undefined ? { 'Content-Type': 'application/json' } : {}),
          body: body !== undefined ? JSON.stringify(body) : undefined,
          cache: 'no-store',
        });
        const text = await r.text();
        try { return JSON.parse(text); } catch (_) { return { ok: false, error: 'HTTP ' + r.status + ': ' + text.slice(0, 200) }; }
      } catch (e) {
        return { ok: false, error: 'desktop host unreachable: ' + (e && e.message ? e.message : e) };
      }
    }

    return {
      token,
      info: () => call('GET', '/__fm/info'),
      // open(app) | open(app, {file}) | open(app, {name, bytes}) — bytes are handed over as a file.
      open: (app, opts) => {
        const o = opts || {};
        const body = { app };
        if (o.file) body.file = o.file;
        if (o.bytes) { body.name = o.name; body.base64 = toBase64(o.bytes); }
        return call('POST', '/__fm/craft/open', body);
      },
      rpc: (app, method, params) => call('POST', '/__fm/craft/rpc', { app, method, params: params || {} }),
      files: (app) => call('GET', '/__fm/craft/files?app=' + encodeURIComponent(app)),
      read: async (app, name) => {
        const r = await call('GET', '/__fm/craft/read?app=' + encodeURIComponent(app) + '&name=' + encodeURIComponent(name));
        if (r.ok) r.bytes = fromBase64(r.base64);
        return r;
      },
      openUrl: (url) => call('POST', '/__fm/open-url', { url }),
      // Game export (desktop/GameExporter.h): info -> platforms + template availability;
      // exportGame(opts, onStep) starts the job and resolves to its result {ok, error, output, artifact, notes}.
      exportInfo: () => call('GET', '/__fm/export/info'),
      exportGame: async (opts, onStep, pollMs) => {
        const body = Object.assign({}, opts);
        if (body.bytes) { body.base64 = toBase64(body.bytes); delete body.bytes; }
        const start = await call('POST', '/__fm/export', body);
        if (!start.ok) return start;
        let seen = 0;
        for (;;) {
          const st = await call('GET', '/__fm/export/status?job=' + start.job);
          if (!st.ok) return st;
          if (onStep) for (; seen < st.steps.length; seen++) onStep(st.steps[seen]);
          if (st.done) return st.result;
          await new Promise((r) => setTimeout(r, pollMs || 400));
        }
      },
    };
  }

  const token = global.location ? tokenFrom(global.location) : null;
  global.FMDesktop = token ? create(token) : null;
  global.FMDesktopBridge = { create, tokenFrom, toBase64, fromBase64 };
})(typeof window !== 'undefined' ? window : globalThis);
