// FM Engine — built-in TextureCraft / MaterialCraft hosting (Materials workspace).
//
// TextureCraft (layered PBR texture painting) and MaterialCraft (node-based
// procedural materials) are pure-Rust apps by the ArtCraft team, MIT OR
// Apache-2.0. Their official web builds (egui + wgpu, WebGPU with WebGL2
// fallback) are fetched at deploy time by tools/fetch-craft-web.sh into
// ./craft/<app>/ and embedded here same-origin.
//
// Bridge: both apps export files through a temporary <a download href="blob:">
// click (TextureCraft web_files::download, MaterialCraft via rfd). Because the
// iframe is same-origin, the host wraps HTMLAnchorElement.prototype.click
// inside the frame, reads the blob and hands it to the engine (C++ fs.write
// into res://) — the browser download still happens unless "Send exports to
// project" is on.
//
// No mock: when a bundle is not installed the panel states exactly what is
// missing and how to install it.
(function (global) {
  'use strict';

  const APPS = {
    texturepaint: {
      title: 'Texture Paint',
      dir: 'texturecraft',
      blurb: 'Layered PBR texture painting: brushes, fill layers, smart masks, map export.',
      repo: 'https://github.com/storytold/texturecraft',
      importDir: 'res://textures/texturepaint/',
    },
    materialnodes: {
      title: 'Material Nodes',
      dir: 'materialcraft',
      blurb: 'Node-based procedural materials (Material Maker / Designer style graphs).',
      repo: 'https://github.com/storytold/materialcraft',
      importDir: 'res://materials/materialnodes/',
    },
  };

  function el(tag, attrs, ...kids) {
    const n = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === undefined || v === null || v === false) continue;
      if (k === 'text') n.textContent = v;
      else if (k.startsWith('on')) n.addEventListener(k.slice(2), v);
      else n.setAttribute(k, v === true ? '' : v);
    }
    for (const c of kids.flat()) if (c) n.append(c);
    return n;
  }

  function safeName(name) {
    const base = String(name || 'export.bin').split(/[\\/]/).pop();
    return base.replace(/[^A-Za-z0-9._-]+/g, '_') || 'export.bin';
  }

  // Wraps anchor.click() in the frame's realm so blob downloads reach the engine.
  function installBridge(frameWin, onFile, shouldSuppress) {
    if (!frameWin || frameWin.__fmCraftBridge) return false;
    const proto = frameWin.HTMLAnchorElement && frameWin.HTMLAnchorElement.prototype;
    if (!proto) return false;
    const nativeClick = proto.click;
    proto.click = function () {
      const href = String(this.href || '');
      if (this.download && href.startsWith('blob:')) {
        const name = this.download;
        // Read before the app revokes the URL (it keeps it alive ~10 s).
        frameWin.fetch(href).then((r) => r.arrayBuffer()).then((buf) => onFile(name, new Uint8Array(buf)))
          .catch((e) => onFile(name, null, e));
        if (shouldSuppress()) return undefined;
      }
      return nativeClick.call(this);
    };
    frameWin.__fmCraftBridge = true;
    return true;
  }

  function create(hostEl, api) {
    let active = 'texturecraft';
    let manifest = null;
    let manifestError = '';
    let sendToProject = true;
    const frames = {};      // app -> iframe (kept alive across tab switches)
    const received = [];    // recent imports (shown in the status strip)

    async function loadManifest() {
      try {
        const r = await fetch(api.baseUrl ? api.baseUrl + 'craft/manifest.json' : 'craft/manifest.json', { cache: 'no-cache' });
        if (!r.ok) throw new Error('craft/manifest.json: HTTP ' + r.status);
        manifest = await r.json();
        manifestError = '';
      } catch (e) {
        manifest = {};
        manifestError = String(e && e.message ? e.message : e);
      }
      render();
    }

    function onFile(app, name, bytes, err) {
      if (!bytes) { api.onToast(APPS[app].title + ' export "' + name + '" could not be read: ' + (err && err.message ? err.message : err)); return; }
      if (!sendToProject) return;
      const path = APPS[app].importDir + safeName(name);
      const r = api.importFile(path, bytes);
      if (r && r.ok) {
        received.unshift({ app, path, size: bytes.length });
        received.length = Math.min(received.length, 6);
        api.onToast('Imported ' + path + ' (' + bytes.length + ' bytes) from ' + APPS[app].title);
        render();
      } else {
        api.onToast(APPS[app].title + ' → project failed: ' + (r && r.error ? r.error : 'unknown error'));
      }
    }

    function frameFor(app, entry, dir) {
      let f = frames[app];
      if (f) return f;
      const subDir = dir || APPS[app].dir;
      f = el('iframe', {
        class: 'craft-frame',
        title: APPS[app].title,
        src: (api.baseUrl || '') + 'craft/' + subDir + '/' + entry,
        allow: 'clipboard-read; clipboard-write; fullscreen',
      });
      f.addEventListener('load', () => {
        try {
          installBridge(f.contentWindow, (n, b, e) => onFile(app, n, b, e), () => sendToProject);
        } catch (e) {
          api.onToast(APPS[app].title + ': export bridge unavailable (' + e.message + ')');
        }
      });
      frames[app] = f;
      return f;
    }

    function missingPanel(app) {
      const info = APPS[app];
      const why = manifestError ? manifestError : (info.title + ' is not listed in craft/manifest.json');
      return el('div', { class: 'craft-missing' },
        el('h3', { text: info.title + ' web build is not installed in this deployment' }),
        el('p', { class: 'mono', text: why }),
        el('p', { text: 'Install the official release build (pinned + SHA-256 verified) and reload:' }),
        el('pre', { class: 'mono', text: 'tools/fetch-craft-web.sh ' + app }),
        el('p', {}, 'Source & licence (MIT OR Apache-2.0): ', el('a', { href: info.repo, target: '_blank', rel: 'noopener', text: info.repo })));
    }

    // Persistent nodes: iframes live in `stage` and are only shown/hidden
    // (re-parenting an iframe reloads the app and loses unsaved work).
    const barSlot = el('div', { class: 'craft-barslot' });
    const stage = el('div', { class: 'craft-stage' });
    const msgSlot = el('div', { class: 'craft-msgslot' });
    const statusSlot = el('div', { class: 'craft-statusslot' });
    stage.append(msgSlot);
    hostEl.replaceChildren(barSlot, stage, statusSlot);

    function render() {
      if (hostEl.hidden) return;
      const info = APPS[active];
      const m = manifest && manifest[info.dir];
      barSlot.replaceChildren(el('div', { class: 'craft-bar' },
        el('span', { class: 'craft-title', text: info.title + (m ? ' ' + m.version : '') }),
        el('span', { class: 'dim grow', text: info.blurb }),
        el('label', { class: 'craft-toggle', title: 'Write files exported by ' + info.title + ' into ' + info.importDir },
          el('input', { type: 'checkbox', checked: sendToProject, onchange: (e) => { sendToProject = e.target.checked; } }),
          ' Send exports to project'),
        m ? el('button', { text: 'Open in new tab', onclick: () => global.open((api.baseUrl || '') + 'craft/' + m.dir + '/' + m.entry, '_blank', 'noopener') }) : null));
      if (m) {
        const f = frameFor(active, m.entry, info.dir);
        if (f.parentNode !== stage) stage.append(f);
      }
      for (const [app, f] of Object.entries(frames)) f.hidden = app !== active || !m;
      msgSlot.hidden = !!m;
      msgSlot.replaceChildren(manifest === null ? el('div', { class: 'craft-missing', text: 'Loading craft/manifest.json…' }) : (m ? '' : missingPanel(active)));
      statusSlot.replaceChildren(received.length
        ? el('div', { class: 'craft-status mono' }, received.map((r) => el('span', { text: '✓ ' + r.path + ' (' + r.size + ' B)' })))
        : '');
    }

    return {
      show(app) {
        if (APPS[app]) active = app;
        if (manifest === null) loadManifest(); else render();
      },
      render,
      get active() { return active; },
      // exposed for tests
      _installBridge: installBridge,
      _onFile: onFile,
    };
  }

  global.FMCraftHost = { create, APPS };
})(typeof window !== 'undefined' ? window : globalThis);
