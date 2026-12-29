// FM Engine — the real TextureCraft / MaterialCraft apps in the Materials workspace
// (tabs "Texture Paint" = TextureCraft, "Material Nodes" = MaterialCraft; global FMCraftApps).
//
// Both the browser and the fm_editor desktop window embed the apps' official web builds inside
// the editor (below). In fm_editor the bar also offers "Open PC app": the native apps vendored in
// third_party/ and shipped beside fm_editor (MaterialCraft/, TextureCraft/), driven over
// --control, with the files they save imported from the hand-off folder.
//
// Every export that reaches the project is passed to api.onExported (craft-material-link.js),
// which turns texture maps into an FM material and applies it.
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
    texturecraft: {
      title: 'TextureCraft',
      blurb: 'Layered PBR texture painting: brushes, fill layers, smart masks, map export.',
      repo: 'https://github.com/storytold/texturecraft',
      importDir: 'res://textures/texturecraft/',
      // Files the PC app opens from the command line (texturecraft [project.tcraft | mesh]).
      opens: /\.(tcraft|glb|gltf|obj|fbx|ply|stl)$/i,
    },
    materialcraft: {
      title: 'MaterialCraft',
      blurb: 'Node-based procedural materials (Material Maker / Designer style graphs).',
      repo: 'https://github.com/storytold/materialcraft',
      importDir: 'res://materials/materialcraft/',
      opens: /\.(mcraft|sbs)$/i,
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
    let applyMaterials = true;  // exported maps -> FM material (api.onExported)
    const frames = {};      // app -> iframe (kept alive across tab switches)
    const received = [];    // recent imports (shown in the status strip)
    // Desktop (fm_editor): the bundled PC apps are available on request (per app).
    const desktop = api.desktop || null;
    const pcMode = {};      // app -> true while the PC app panel is shown instead of the embedded app
    let deskInfo = null;    // /__fm/info reply
    const handoff = {};     // app -> {dir, files, error}
    const seen = {};        // app -> Map(name -> "size:age-bucket") already imported or present at start
    let pollTimer = null;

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
        if (applyMaterials && api.onExported) {
          Promise.resolve().then(() => api.onExported(app, path, bytes))
            .catch((e) => api.onToast(APPS[app].title + ' → material failed: ' + (e && e.message ? e.message : e)));
        }
      } else {
        api.onToast(APPS[app].title + ' → project failed: ' + (r && r.error ? r.error : 'unknown error'));
      }
    }

    function frameFor(app, entry) {
      let f = frames[app];
      if (f) return f;
      f = el('iframe', {
        class: 'craft-frame',
        title: APPS[app].title,
        src: (api.baseUrl || '') + 'craft/' + entry,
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

    // ---- Desktop mode -------------------------------------------------------------------
    async function deskRefresh(autoImport) {
      if (!deskInfo) deskInfo = await desktop.info();
      const r = await desktop.files(active);
      const app = active;
      handoff[app] = r.ok ? { dir: r.dir, files: r.files, error: '' } : { dir: '', files: [], error: r.error };
      if (r.ok) {
        const first = !seen[app];
        if (first) seen[app] = new Map();
        for (const f of r.files) {
          const key = f.size + ':' + Math.floor(f.ageSeconds / 2);
          const prev = seen[app].get(f.name);
          // A file saved after the panel opened (new name, or a newer write) is imported automatically.
          const fresh = !first && prev === undefined ? true : (prev !== undefined && prev.split(':')[0] !== String(f.size));
          seen[app].set(f.name, key);
          if (autoImport && sendToProject && fresh) await deskImport(app, f.name);
        }
      }
      render();
    }

    async function deskImport(app, name) {
      const r = await desktop.read(app, name);
      if (!r.ok) { api.onToast(APPS[app].title + ': ' + r.error); return; }
      onFile(app, name, r.bytes);
    }

    async function deskOpen(app, projectPath) {
      let r;
      if (projectPath) {
        let bytes;
        try { bytes = api.readProjectFile(projectPath); } catch (e) { api.onToast('Cannot read ' + projectPath + ': ' + e.message); return; }
        r = await desktop.open(app, { name: safeName(projectPath), bytes });
        // The file we just handed over is not an export: never import it back.
        if (r.ok) { if (!seen[app]) seen[app] = new Map(); seen[app].set(safeName(projectPath), bytes.length + ':0'); }
      } else {
        r = await desktop.open(app);
      }
      if (r.ok) api.onToast('Opened ' + APPS[app].title + (r.file ? ' with ' + r.file : '') + ' (pid ' + r.pid + ')');
      else api.onToast(APPS[app].title + ': ' + r.error);
      deskInfo = await desktop.info();
      render();
    }

    function desktopPanel(app) {
      const info = APPS[app];
      const d = deskInfo && deskInfo.ok ? deskInfo.apps.find((a) => a.id === app) : null;
      const h = handoff[app];
      if (!deskInfo) return el('div', { class: 'craft-missing', text: 'Asking the desktop host about ' + info.title + '…' });
      if (!deskInfo.ok) return el('div', { class: 'craft-missing' }, el('h3', { text: 'Desktop host error' }), el('p', { class: 'mono', text: deskInfo.error }));
      const projectFiles = api.listProjectFiles ? api.listProjectFiles().filter((p) => info.opens.test(p)) : [];
      let pick = projectFiles[0] || '';
      return el('div', { class: 'craft-desk' },
        el('h3', { text: info.title + ' — PC app (bundled with FM Engine)' }),
        d && d.found
          ? el('p', { class: 'mono dim', text: d.path + (d.running ? '  ·  running (control port ' + d.port + ')' : '') })
          : el('div', { class: 'craft-missing' },
            el('p', { text: info.title + ' was not found beside FM Engine. Looked in:' }),
            el('pre', { class: 'mono', text: d ? d.candidates.join('\n') : '?' }),
            el('p', { text: 'Release builds include it; for a source build run tools/build-craft-apps.sh.' })),
        el('div', { class: 'craft-desk-actions' },
          el('button', { class: 'primary', text: 'Open ' + info.title, disabled: !(d && d.found), onclick: () => deskOpen(app) }),
          projectFiles.length
            ? el('span', { class: 'craft-desk-pick' },
              el('select', { onchange: (e) => { pick = e.target.value; } }, projectFiles.map((p) => el('option', { value: p, text: p }))),
              el('button', { text: 'Open in ' + info.title, disabled: !(d && d.found), onclick: () => deskOpen(app, pick) }))
            : null),
        el('h4', { text: 'Hand-off folder' }),
        el('p', { class: 'dim', text: 'Save or export from ' + info.title + ' into this folder; new files are imported into ' + info.importDir +
          (sendToProject ? ' automatically.' : ' when you click Import.') }),
        el('pre', { class: 'mono', text: (h && h.dir) || (deskInfo.workDir + '/' + info.title) }),
        h && h.error ? el('p', { class: 'mono', text: h.error }) : null,
        h && h.files.length
          ? el('table', { class: 'craft-desk-files' }, h.files.map((f) => el('tr', {},
            el('td', { class: 'mono', text: f.name }),
            el('td', { class: 'dim', text: f.size + ' B' }),
            el('td', {}, el('button', { text: 'Import', onclick: () => deskImport(app, f.name) })))))
          : el('p', { class: 'dim', text: 'No files yet.' }),
        el('button', { text: 'Refresh', onclick: () => deskRefresh(false) }));
    }

    function ensurePoll() {
      // Hand-off folder polling (PC apps): only while a PC app panel is on screen.
      if (!pollTimer) pollTimer = setInterval(() => { if (!hostEl.hidden && pcMode[active]) deskRefresh(true); }, 3000);
    }

    function render() {
      if (hostEl.hidden) return;
      const info = APPS[active];
      const applyToggle = el('label', { class: 'craft-toggle', title: 'Turn exported texture maps (Name_BaseColor.png, Name_Normal.png, Name_ORM.png, … or the export zip) into an FM material and apply it to the selected node' },
        el('input', { type: 'checkbox', checked: applyMaterials, onchange: (e) => { applyMaterials = e.target.checked; } }),
        ' Apply maps to material');
      if (desktop && pcMode[active]) {
        barSlot.replaceChildren(el('div', { class: 'craft-bar' },
          el('span', { class: 'craft-title', text: info.title + ' (PC)' }),
          el('span', { class: 'dim grow', text: info.blurb }),
          el('label', { class: 'craft-toggle', title: 'Import files saved into the hand-off folder into ' + info.importDir },
            el('input', { type: 'checkbox', checked: sendToProject, onchange: (e) => { sendToProject = e.target.checked; render(); } }),
            ' Import hand-off files'),
          applyToggle,
          el('button', { text: 'Back to ' + info.title + ' in FM', title: 'Show the app inside the editor again', onclick: () => { pcMode[active] = false; render(); } })));
        for (const f of Object.values(frames)) f.hidden = true;
        msgSlot.hidden = false;
        msgSlot.replaceChildren(desktopPanel(active));
        statusSlot.replaceChildren(received.length
          ? el('div', { class: 'craft-status mono' }, received.map((r) => el('span', { text: '✓ ' + r.path + ' (' + r.size + ' B)' })))
          : '');
        return;
      }
      const m = manifest && manifest[active];
      barSlot.replaceChildren(el('div', { class: 'craft-bar' },
        el('span', { class: 'craft-title', text: info.title + (m ? ' ' + m.version : '') }),
        el('span', { class: 'dim grow', text: info.blurb }),
        el('label', { class: 'craft-toggle', title: 'Write files exported by ' + info.title + ' into ' + info.importDir },
          el('input', { type: 'checkbox', checked: sendToProject, onchange: (e) => { sendToProject = e.target.checked; } }),
          ' Send exports to project'),
        applyToggle,
        desktop
          ? el('button', { text: 'Open PC app', title: 'Run the bundled ' + info.title + ' PC app in its own window (files come back through the hand-off folder)',
            onclick: () => { pcMode[active] = true; deskRefresh(false); ensurePoll(); render(); } })
          : (m ? el('button', { text: 'Open in new tab', onclick: () => global.open((api.baseUrl || '') + 'craft/' + m.entry, '_blank', 'noopener') }) : null)));
      if (m) {
        const f = frameFor(active, m.entry);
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
        if (desktop && pcMode[active]) {
          deskRefresh(false);
          ensurePoll();
          return;
        }
        if (manifest === null) loadManifest(); else render();
      },
      // fm_editor: switch an app between "inside FM" (web build) and its PC app window.
      setPcMode(app, on) { if (APPS[app]) pcMode[app] = !!on && !!desktop; this.show(app); },
      get pcMode() { return !!pcMode[active]; },
      render,
      get active() { return active; },
      // exposed for tests
      _installBridge: installBridge,
      _onFile: onFile,
      _deskRefresh: deskRefresh,
      _deskOpen: deskOpen,
      stop() { if (pollTimer) clearInterval(pollTimer); pollTimer = null; },
    };
  }

  global.FMCraftApps = { create, APPS };
})(typeof window !== 'undefined' ? window : globalThis);
