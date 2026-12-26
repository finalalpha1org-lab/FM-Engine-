// ============================================================================
// FM Engine — web editor UI (web-preview/js/main.js)
// ----------------------------------------------------------------------------
// Godot-style editor shell over the C++ editor host (engine/editor/WebEditor.h)
// compiled to WebAssembly. Flow: Project Manager -> Editor -> Run.
//
// Rules this file follows:
//   * All editor state lives in C++. Panels are re-rendered from
//     FMEditor.snapshot() whenever the C++ state version changes; user
//     actions become FMEditor.command(id, args) calls. The dock layout
//     (zone, tab order, active tab, visibility, zone size / collapse) is
//     C++ PanelLayout state too; localStorage only persists its serialized
//     form. The only JS-side state is presentation (tree fold state, the
//     floating window position, dialog contents).
//   * The viewport is drawn by replaying the RHI command stream C++ records
//     (renderer.js is the WebGL2 executor).
//   * Projects are persisted as the .fm container C++ produces
//     (projectExport) in IndexedDB; JS never parses or edits them.
//   * No fallback: if the module fails to load or traps, the error is shown
//     and the editor stops.
// ============================================================================
(function () {
  'use strict';

  const WASM_URL = FM_ABI.singleFile;   // wasm/fm_engine.js (single file)
  const LAYOUT_KEY = 'fm.editor.layout.v1';
  const ZONES = ['left', 'right', 'bottom', 'float'];
  const DEFAULT_SIZE = { left: 260, right: 310, bottom: 190, float: 320 };
  const MIN_SIZE = 120;
  const $ = (id) => document.getElementById(id);
  function h(tag, attrs, ...kids) {
    const e = document.createElement(tag);
    if (attrs) for (const k in attrs) {
      const v = attrs[k];
      if (v === undefined || v === null || v === false) continue;
      if (k === 'class') e.className = v;
      else if (k === 'text') e.textContent = v;
      else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
      else if (k === 'dataset') Object.assign(e.dataset, v);
      else e.setAttribute(k, v === true ? '' : v);
    }
    for (const c of kids.flat()) if (c !== null && c !== undefined && c !== false) e.append(c.nodeType ? c : document.createTextNode(String(c)));
    return e;
  }

  let ed = null;           // FMWasm.FMEditor
  let renderer = null;     // FMRenderer.Renderer
  let snap = null;         // last snapshot from C++
  let snapVersion = -1;
  let project = null;      // {id, name} of the open project record
  let running = false;     // editor frame loop active
  let dead = false;        // module trapped -> stop everything
  const ui = {
    collapsed: new Set(), treeFilter: '',
    script: null,          // {kind:'node', id} | {kind:'file', path}
    scriptDirty: false, palette: [], logCount: 0, runFromPM: false,
  };

  // ---------------------------------------------------------------- errors
  // Loader console (boot screen Output drawer): every load step and the
  // exact error text. On failure nothing else is rendered.
  function bootLog(level, text) {
    const l = $('boot-log');
    if (!l) return;
    l.append(h('div', { class: 'l ' + level }, h('span', { class: 'src', text: '[loader] ' }), text));
    l.scrollTop = l.scrollHeight;
  }
  function fatal(err) {
    dead = true;
    running = false;
    const msg = (err && err.stack) ? String(err.stack) : String(err);
    bootLog('error', (err && err.message) ? err.message : msg);
    $('pm').hidden = true;
    $('editor').hidden = true;
    $('boot').hidden = false;
    $('boot-status').textContent = 'The FM editor stopped.';
    const box = $('boot-error');
    box.hidden = false;
    box.textContent = msg;
    console.error(err);
  }
  let toastTimer = 0;
  function toast(msg) {
    const t = $('toast');
    t.textContent = msg;
    t.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { t.hidden = true; }, 4500);
  }
  // Every call into C++ goes through guard(): a trap is fatal.
  function guard(fn) {
    return function () {
      if (dead) return undefined;
      try { return fn.apply(this, arguments); } catch (e) { fatal(e); return undefined; }
    };
  }

  // ---------------------------------------------------------------- storage
  const Store = {
    db: null,
    open() {
      return new Promise((res, rej) => {
        if (!('indexedDB' in window)) { rej(new Error('IndexedDB is not available; projects cannot be stored.')); return; }
        const r = indexedDB.open('fm-engine-projects', 1);
        r.onupgradeneeded = () => r.result.createObjectStore('projects', { keyPath: 'id' });
        r.onsuccess = () => { this.db = r.result; res(); };
        r.onerror = () => rej(r.error);
      });
    },
    tx(mode, fn) {
      return new Promise((res, rej) => {
        const t = this.db.transaction('projects', mode);
        const req = fn(t.objectStore('projects'));
        t.oncomplete = () => res(req ? req.result : undefined);
        t.onerror = () => rej(t.error);
      });
    },
    all() { return this.tx('readonly', (s) => s.getAll()); },
    get(id) { return this.tx('readonly', (s) => s.get(id)); },
    put(rec) { return this.tx('readwrite', (s) => s.put(rec)); },
    del(id) { return this.tx('readwrite', (s) => s.delete(id)); },
  };
  const newId = () => 'p' + Date.now().toString(36) + Math.random().toString(36).slice(2, 8);
  function download(bytes, name) {
    const a = h('a', { href: URL.createObjectURL(new Blob([bytes], { type: 'application/octet-stream' })), download: name });
    document.body.append(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
  }
  const safeFile = (s) => (s || 'project').replace(/[^A-Za-z0-9._-]+/g, '_');

  // ---------------------------------------------------------------- dialogs
  function prompt(title, label, value) {
    return new Promise((resolve) => {
      const d = $('dlg-prompt');
      $('prompt-title').textContent = title;
      $('prompt-label').textContent = label || '';
      $('prompt-err').textContent = '';
      const inp = $('prompt-input');
      inp.value = value || '';
      const done = (v) => { d.close(); cleanup(); resolve(v); };
      const ok = () => { const v = inp.value.trim(); if (!v) { $('prompt-err').textContent = 'A value is required.'; return; } done(v); };
      const cancel = () => done(null);
      const key = (e) => { if (e.key === 'Enter') { e.preventDefault(); ok(); } };
      const cleanup = () => { $('prompt-ok').removeEventListener('click', ok); $('prompt-cancel').removeEventListener('click', cancel); inp.removeEventListener('keydown', key); d.removeEventListener('cancel', cancel); };
      $('prompt-ok').addEventListener('click', ok);
      $('prompt-cancel').addEventListener('click', cancel);
      inp.addEventListener('keydown', key);
      d.addEventListener('cancel', cancel);
      d.showModal();
      inp.focus();
      inp.select();
    });
  }

  // ================================================================ PROJECT MANAGER
  let pmSel = null;
  async function showPM() {
    running = false;
    project = null;
    $('boot').hidden = true;
    $('editor').hidden = true;
    $('pm').hidden = false;
    $('pm-version').textContent = ed.version();
    await renderPM();
  }
  async function renderPM() {
    const list = $('pm-list');
    const filter = $('pm-filter').value.trim().toLowerCase();
    const all = (await Store.all()).sort((a, b) => b.modified - a.modified);
    list.replaceChildren();
    const shown = all.filter((p) => !filter || p.name.toLowerCase().includes(filter));
    if (!shown.length) {
      list.append(h('div', { class: 'empty' }, all.length ? 'No project matches the filter.' : 'No projects yet. Create a new project or import an .fm project file.'));
    }
    for (const p of shown) {
      list.append(h('div', {
        class: 'proj' + (p.id === pmSel ? ' sel' : ''),
        onclick: () => { pmSel = p.id; renderPM(); },
        ondblclick: () => openProject(p.id, false),
      }, h('div', { class: 'ico' }, p.name.slice(0, 1).toUpperCase()),
        h('div', null, h('div', { class: 'name' }, p.name),
          h('div', { class: 'meta' }, 'Modified ' + new Date(p.modified).toLocaleString() + ' · ' + (p.bytes.byteLength / 1024).toFixed(1) + ' KB'))));
    }
    const has = shown.some((p) => p.id === pmSel);
    for (const id of ['pm-edit', 'pm-run', 'pm-rename', 'pm-export', 'pm-remove']) $(id).disabled = !has;
  }
  const pmNew = guard(async function () {
    const name = await prompt('Create New Project', 'Project Name:', 'New Game Project');
    if (!name) return;
    ed.projectNew(name);
    const id = newId();
    await Store.put({ id, name, modified: Date.now(), bytes: ed.projectExport() });
    pmSel = id;
    await openProject(id, false);
  });
  const pmImport = guard(async function (file) {
    const bytes = new Uint8Array(await file.arrayBuffer());
    const r = ed.projectImport(bytes);
    if (!r.ok) { toast('Import failed: ' + r.error); return; }
    const s = ed.snapshot();
    const id = newId();
    await Store.put({ id, name: s.project.name || file.name, modified: Date.now(), bytes });
    pmSel = id;
    await renderPM();
  });
  const openProject = guard(async function (id, run) {
    const rec = await Store.get(id);
    if (!rec) { toast('Project not found.'); return; }
    const r = ed.projectImport(rec.bytes);
    if (!r.ok) { toast('Cannot open "' + rec.name + '": ' + r.error); return; }
    project = { id: rec.id, name: rec.name };
    ui.script = null;
    ui.scriptDirty = false;
    ui.collapsed.clear();
    ui.runFromPM = !!run;
    applySavedLayout();   // the user's dock layout wins over the project's
    $('pane-output').replaceChildren();
    ui.logCount = 0;
    showEditor();
    refresh(true);
    if (run) {
      const res = ed.command('game.play');
      if (!res.ok) { toast('Cannot run: ' + res.error); ui.runFromPM = false; }
      else ed.command('mode.game');
      refresh();
    }
  });

  // ================================================================ EDITOR
  function showEditor() {
    $('pm').hidden = true;
    $('boot').hidden = true;
    $('editor').hidden = false;
    snapVersion = -1;
    ui.palette = ed.palette();
    if (!running) { running = true; lastT = performance.now(); requestAnimationFrame(frame); }
  }
  // Persist the project: C++ produces the .fm bytes, IndexedDB stores them.
  const saveProject = guard(async function () {
    if (!project) return false;
    if (snap && snap.nodes.length && snap.dirty) {
      let r;
      if (snap.scenePath) r = ed.command('scene.save');
      else {
        const root = snap.nodes[0].name.replace(/[^A-Za-z0-9_-]+/g, '_').toLowerCase() || 'main';
        const path = await prompt('Save Scene As', 'Path inside the project:', 'res://' + root + '.fm');
        if (!path) return false;
        r = ed.command('scene.save_as', { path });
      }
      if (!r.ok) { toast(r.error); refresh(); return false; }
    }
    const s = ed.snapshot();
    const bytes = ed.projectExport();
    project.name = s.project.name || project.name;
    await Store.put({ id: project.id, name: project.name, modified: Date.now(), bytes });
    refresh();
    return true;
  });

  // ---- commands ----
  const cmd = guard(function (id, args, opts) {
    const r = ed.command(id, args);
    if (!r.ok && !(opts && opts.quiet)) toast(r.error);
    refresh();
    return r;
  });
  // Running shows the Game workspace (the Camera3D view), like Godot's
  // embedded game view; F8 / Stop returns to where the user was.
  let modeBeforePlay = null;
  function play(id) {
    const before = snap ? snap.mode : '3d';
    const r = cmd(id);
    if (r && r.ok) {
      if (before !== 'game') modeBeforePlay = before;
      cmd('mode.game');
      $('vp').focus();
    }
    return r;
  }
  function stop() {
    const r = cmd('game.stop');
    if (r && r.ok && modeBeforePlay && !ui.runFromPM) { cmd('mode.' + modeBeforePlay); modeBeforePlay = null; }
    if (ui.runFromPM) { ui.runFromPM = false; quitToPM(); }
    return r;
  }

  // ---- snapshot -> panels ----
  function refresh(force) {
    if (dead || !ed) return;
    const v = ed.stateVersion();
    if (!force && v === snapVersion) return;
    snapVersion = v;
    snap = ed.snapshot();
    renderAll();
  }
  function renderAll() {
    renderTop();
    renderTree();
    renderFS();
    renderRight();
    renderScriptWS();
    renderDebugger();
    renderStatus();
    renderLayout();
  }

  // ---------------------------------------------------------------- top bar / menus
  const MENUS = [
    ['Scene', [
      ['New Scene', 'Ctrl+N', () => cmd('scene.new')],
      ['Open Scene…', 'Ctrl+O', () => openScenePicker()],
      ['Save Scene', 'Ctrl+S', () => saveProject()],
      ['Save Scene As…', 'Ctrl+Shift+S', () => saveSceneAs()],
      null,
      ['Undo', 'Ctrl+Z', () => cmd('edit.undo')],
      ['Redo', 'Ctrl+Shift+Z', () => cmd('edit.redo')],
      null,
      ['Close Scene', '', () => cmd('scene.close')],
    ]],
    ['Project', [
      ['Project Settings…', '', () => openSettings()],
      ['Rename Project…', '', () => renameProject()],
      ['Export Project (.fm)…', '', () => exportProject()],
      null,
      ['Quit to Project List', 'Ctrl+Shift+Q', () => quitToPM()],
    ]],
    ['Debug', [
      ['Run Project', 'F5', () => play('game.play')],
      ['Run Current Scene', 'F6', () => play('game.play_current')],
      ['Pause / Resume', 'F7', () => cmd('game.pause')],
      ['Step Frame', '', () => cmd('game.step')],
      ['Stop', 'F8', () => stop()],
    ]],
    ['Editor', [
      ['Command Palette…', 'Ctrl+Shift+P', () => openPalette()],
      null,
      ['Panels ▸ Scene', '', () => layoutCmd('panel.toggle', { name: 'hierarchy' })],
      ['Panels ▸ FileSystem', '', () => layoutCmd('panel.toggle', { name: 'assets' })],
      ['Panels ▸ Inspector', '', () => layoutCmd('panel.toggle', { name: 'inspector' })],
      ['Panels ▸ Node', '', () => layoutCmd('panel.toggle', { name: 'node' })],
      ['Panels ▸ History', '', () => layoutCmd('panel.toggle', { name: 'history' })],
      ['Panels ▸ Output', '', () => layoutCmd('panel.toggle', { name: 'output' })],
      ['Panels ▸ Debugger', '', () => layoutCmd('panel.toggle', { name: 'debugger' })],
      ['Panels ▸ Profiler', '', () => layoutCmd('panel.toggle', { name: 'profiler' })],
      null,
      ['Reset Layout', '', () => layoutCmd('panel.reset')],
    ]],
    ['Help', [
      ['FM Script quick reference', '', () => showHelp()],
      ['About FM Engine', '', () => toast(ed.version())],
    ]],
  ];
  function buildMenus() {
    const bar = $('menus');
    bar.replaceChildren();
    for (const [title, items] of MENUS) {
      const drop = h('div', { class: 'drop' });
      for (const it of items) {
        if (!it) { drop.append(h('div', { class: 'sep' })); continue; }
        drop.append(h('div', { class: 'mi', onclick: (e) => { e.stopPropagation(); closeMenus(); it[2](); } }, h('span', null, it[0]), h('span', { class: 'k' }, it[1])));
      }
      const m = h('div', { class: 'menu' }, h('div', { class: 'mbtn', text: title }), drop);
      m.firstChild.addEventListener('click', (e) => {
        e.stopPropagation();
        const open = m.classList.contains('open');
        closeMenus();
        if (!open) m.classList.add('open');
      });
      m.firstChild.addEventListener('mouseenter', () => { if (bar.querySelector('.menu.open') && !m.classList.contains('open')) { closeMenus(); m.classList.add('open'); } });
      bar.append(m);
    }
    document.addEventListener('click', closeMenus);
  }
  function closeMenus() { for (const m of document.querySelectorAll('.menu.open')) m.classList.remove('open'); }

  function renderTop() {
    for (const b of document.querySelectorAll('#modes button')) b.classList.toggle('on', b.dataset.mode === snap.mode);
    for (const b of document.querySelectorAll('[data-tool]')) b.classList.toggle('on', b.dataset.tool === snap.tool);
    $('tool-local').classList.toggle('on', snap.localSpace);
    $('tool-snap').classList.toggle('on', snap.snap);
    $('view-persp').textContent = snap.camera.ortho ? 'Orthogonal' : 'Perspective';
    $('view-persp').disabled = snap.mode === '2d';
    $('view-grid').classList.toggle('on', snap.display.grid);
    const ps = snap.playState;
    $('run-play').classList.toggle('on', ps !== 'stopped');
    $('run-pause').classList.toggle('on', ps === 'paused');
    $('run-pause').disabled = ps === 'stopped';
    $('run-stop').disabled = ps === 'stopped';
    $('scene-title').textContent = snap.sceneTitle + (snap.dirty ? '(*)' : '');
    document.title = (snap.dirty ? '* ' : '') + snap.sceneTitle + ' - ' + snap.project.name + ' - FM Engine';
    const script = snap.mode === 'script';
    $('vpwrap').hidden = script;
    $('vptools').hidden = script || snap.mode === 'game';
    $('scriptws').hidden = !script;
    $('vpempty').hidden = !(snap.nodes.length === 0 && snap.mode !== 'game' && !script);
    $('vp-hint').textContent = snap.mode === 'game'
      ? (ps === 'stopped' ? 'Game view — press F5/F6 to run' : 'Game running — keyboard goes to scripts')
      : 'MMB/RMB orbit · Shift pan · wheel zoom';
  }

  // ---------------------------------------------------------------- scene tree
  const TYPE_ICON = {
    Node: ['tnode', '○'], Node3D: ['t3d', '◈'], MeshInstance3D: ['t3d', '▣'], StaticBody3D: ['tphys', 'S'],
    RigidBody3D: ['tphys', 'R'], Camera3D: ['tcam', '◉'], DirectionalLight3D: ['tlight', '☀'], Node2D: ['t2d', '◇'], Sprite2D: ['t2d', '▤'],
  };
  const icon = (type) => { const t = TYPE_ICON[type] || ['tnode', '?']; return h('span', { class: 'tico ' + t[0], text: t[1] }); };
  let dragId = 0;
  function renderTree() {
    const tree = $('tree');
    const scrollTop = tree.scrollTop;
    tree.replaceChildren();
    const f = ui.treeFilter.toLowerCase();
    const hiddenUnder = [];
    for (const n of snap.nodes) {
      while (hiddenUnder.length && hiddenUnder[hiddenUnder.length - 1] >= n.depth) hiddenUnder.pop();
      if (!f && hiddenUnder.length) continue;
      if (ui.collapsed.has(n.id) && n.children) hiddenUnder.push(n.depth);
      if (f && !n.name.toLowerCase().includes(f)) continue;
      const fold = n.children ? h('span', {
        class: 'dim', style: 'width:12px;display:inline-block', text: ui.collapsed.has(n.id) ? '▸' : '▾',
        onclick: (e) => { e.stopPropagation(); ui.collapsed.has(n.id) ? ui.collapsed.delete(n.id) : ui.collapsed.add(n.id); renderTree(); },
      }) : h('span', { style: 'width:12px;display:inline-block' });
      const row = h('div', {
        class: 'n' + (n.id === snap.selection ? ' sel' : ''), draggable: n.depth > 0 ? 'true' : null,
        style: 'padding-left:' + (6 + (f ? 0 : n.depth * 14)) + 'px', title: n.type,
        onclick: () => cmd('node.select', { id: n.id }),
        ondblclick: () => renameNode(n.id, n.name),
        ondragstart: (e) => { dragId = n.id; e.dataTransfer.setData('text/plain', String(n.id)); },
        ondragover: (e) => { if (dragId && dragId !== n.id) { e.preventDefault(); row.classList.add('drop'); } },
        ondragleave: () => row.classList.remove('drop'),
        ondrop: (e) => { e.preventDefault(); row.classList.remove('drop'); const id = dragId; dragId = 0; if (id && id !== n.id) cmd('node.reparent', { id, parent: n.id }); },
      }, fold, icon(n.type), h('span', { text: n.name }),
        n.script ? h('span', { class: 'badge', title: 'Open script', text: '✎', onclick: (e) => { e.stopPropagation(); openNodeScript(n.id); } }) : null,
        n.signals ? h('span', { class: 'badge', title: n.signals + ' signal connection(s)', text: '⇢' + n.signals, onclick: (e) => { e.stopPropagation(); cmd('node.select', { id: n.id }); setRPane('node'); } }) : null,
        n.groups ? h('span', { class: 'badge', title: 'In ' + n.groups + ' group(s)', text: '▦' }) : null,
        n.type !== 'Node' ? h('span', {
          class: 'eye', title: 'Toggle visibility', text: n.visible ? '👁' : '◌',
          onclick: (e) => { e.stopPropagation(); cmd('node.set_property', { id: n.id, key: 'visible', value: !n.visible }); },
        }) : null);
      tree.append(row);
    }
    tree.scrollTop = scrollTop;
    const sel = snap.selection !== 0;
    $('tree-dup').disabled = !sel || snap.playState !== 'stopped';
    $('tree-del').disabled = !sel || snap.playState !== 'stopped';
    $('tree-add').disabled = snap.playState !== 'stopped';
  }
  async function renameNode(id, name) {
    const v = await prompt('Rename Node', 'New name:', name);
    if (v && v !== name) cmd('node.rename', { id, name: v });
  }

  // ---------------------------------------------------------------- create node dialog
  let createSel = null, createMode = 'child';
  function openCreate(mode, preset) {
    createMode = mode;
    createSel = preset || null;
    $('create-search').value = '';
    $('create-err').textContent = '';
    renderCreateList();
    $('dlg-create').showModal();
    $('create-search').focus();
  }
  function renderCreateList() {
    const list = $('create-list');
    const q = $('create-search').value.trim().toLowerCase();
    list.replaceChildren();
    const types = snap.nodeTypes.filter((t) => !q || t.type.toLowerCase().includes(q));
    if (!types.some((t) => t.type === createSel)) createSel = types.length ? types[0].type : null;
    const depth = (t) => { let d = 0; for (let b = t.base; b; b = (snap.nodeTypes.find((x) => x.type === b) || {}).base) ++d; return d; };
    for (const t of types) {
      list.append(h('div', {
        class: 'pi' + (t.type === createSel ? ' sel' : ''), style: 'padding-left:' + (8 + (q ? 0 : depth(t) * 14)) + 'px',
        onclick: () => { createSel = t.type; renderCreateList(); }, ondblclick: () => { createSel = t.type; doCreate(); },
      }, icon(t.type), h('span', { text: t.type }), h('span', { class: 'cat', text: t.category })));
    }
    const info = snap.nodeTypes.find((t) => t.type === createSel);
    $('create-desc').textContent = info ? info.description : '';
    $('create-ok').disabled = !createSel;
  }
  function doCreate() {
    if (!createSel) return;
    const r = createMode === 'root' ? ed.command('scene.create_root', { type: createSel }) : ed.command('node.create', { type: createSel });
    if (!r.ok) { $('create-err').textContent = r.error; return; }
    $('dlg-create').close();
    refresh();
  }

  // ---------------------------------------------------------------- filesystem dock
  function renderFS() {
    const fs = $('fs');
    fs.replaceChildren();
    const entries = snap.files.slice().sort((a, b) => a.path.localeCompare(b.path));
    fs.append(h('div', { class: 'n', style: 'padding-left:6px' }, h('span', { class: 'tico tnode', text: '▾' }), h('span', { text: 'res://' })));
    for (const f of entries) {
      const rel = f.path.slice(6).replace(/\/$/, '');
      const depth = rel.split('/').length;
      const name = rel.split('/').pop();
      const isScene = /\.fm$/.test(f.path);
      const isText = /\.(fms|txt|md|json|cfg|gd)$/i.test(f.path);
      const main = snap.project.settings['application/run/main_scene'] === f.path;
      fs.append(h('div', {
        class: 'n' + (f.path === snap.selectedFile ? ' sel' : ''), style: 'padding-left:' + (6 + depth * 14) + 'px', title: f.dir ? f.path : f.path + ' · ' + f.type + ' · ' + f.size + ' bytes',
        onclick: () => cmd('fs.select', { path: f.path }),
        ondblclick: () => { if (isScene) openScene(f.path); else if (isText) openFileScript(f.path); },
      }, h('span', { class: 'tico ' + (f.dir ? 'tlight' : isScene ? 't3d' : 'tnode'), text: f.dir ? '▸' : isScene ? '◈' : '≡' }),
        h('span', { text: name }), main ? h('span', { class: 'badge', text: 'main' }) : null,
        f.dir ? null : h('span', { class: 'ty', text: f.type })));
    }
    const has = !!snap.selectedFile;
    $('fs-delete').disabled = !has;
    $('fs-rename').disabled = !has;
  }
  async function openScene(path) {
    if (snap.dirty && !window.confirm('The current scene has unsaved changes. Open "' + path + '" anyway?')) return;
    cmd('scene.open', { path });
  }
  async function openScenePicker() {
    const scenes = snap.files.filter((f) => !f.dir && /\.fm$/.test(f.path)).map((f) => f.path);
    if (!scenes.length) { toast('This project has no saved scenes yet.'); return; }
    const p = await prompt('Open Scene', 'Scenes: ' + scenes.join(', '), scenes[0]);
    if (p) openScene(p);
  }
  async function saveSceneAs() {
    if (!snap.nodes.length) { toast('Nothing to save: the scene is empty.'); return; }
    const p = await prompt('Save Scene As', 'Path inside the project:', snap.scenePath || 'res://scene.fm');
    if (!p) return;
    const r = cmd('scene.save_as', { path: p });
    if (r && r.ok) saveProject();
  }
  function b64(bytes) {
    let s = '';
    for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
    return btoa(s);
  }
  const importFiles = guard(async function (files) {
    const dir = snap.selectedFile && snap.selectedFile.endsWith('/') ? snap.selectedFile : 'res://';
    for (const file of files) {
      const bytes = new Uint8Array(await file.arrayBuffer());
      const path = dir + file.name.replace(/[^A-Za-z0-9._-]+/g, '_');
      const isScene = /\.fm$/i.test(file.name);
      let r;
      if (isScene) {
        // Validate through C++ (magic + CRC) by writing then opening.
        r = ed.command('fs.write', { path, base64: b64(bytes) });
      } else if (/\.(fms|txt|md|json|cfg|gd)$/i.test(file.name)) {
        r = ed.command('fs.write', { path, text: new TextDecoder().decode(bytes) });
      } else {
        r = ed.command('fs.write', { path, base64: b64(bytes) });
      }
      if (!r.ok) toast(file.name + ': ' + r.error);
    }
    refresh();
  });

  // ---------------------------------------------------------------- right dock
  // Tabs are C++ layout state: activating one is a command.
  function setRPane(p) { layoutCmd('panel.activate', { name: p }); }
  function renderRight() {
    if (shown('inspector')) renderInspector();
    if (shown('node')) renderNodeTab();
    if (shown('history')) renderHistory();
  }

  const fmt = (v) => (Math.round(v * 1000) / 1000).toString();
  const toHex = (c) => '#' + c.map((x) => Math.max(0, Math.min(255, Math.round(x * 255))).toString(16).padStart(2, '0')).join('');
  const fromHex = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16) / 255);
  function vecInput(values, onCommit) {
    const inputs = values.map((v) => h('input', { type: 'text', value: fmt(v), class: 'mono' }));
    const commit = () => {
      const nums = inputs.map((i) => Number(i.value));
      if (nums.some((n) => !Number.isFinite(n))) { toast('Enter numbers only.'); inputs.forEach((i, k) => { i.value = fmt(values[k]); }); return; }
      if (nums.some((n, k) => n !== values[k])) onCommit(nums);
    };
    for (const i of inputs) {
      i.addEventListener('change', commit);
      i.addEventListener('keydown', (e) => { if (e.key === 'Enter') i.blur(); });
    }
    return h('div', { class: 'vec' }, inputs);
  }
  function numInput(value, step, onCommit) {
    const i = h('input', { type: 'number', value: fmt(value), step: String(step) });
    i.addEventListener('change', () => { const n = Number(i.value); if (Number.isFinite(n) && n !== value) onCommit(n); else i.value = fmt(value); });
    i.addEventListener('keydown', (e) => { if (e.key === 'Enter') i.blur(); });
    return i;
  }
  const prop = (label, input) => h('div', { class: 'prop' }, h('label', { text: label, title: label }), input);

  function renderInspector() {
    const box = $('rpane-inspector');
    const insp = snap.inspector;
    // Do not rebuild under the user's cursor while they edit the same node.
    if (box.contains(document.activeElement) && insp && box.dataset.key === insp.kind + ':' + (insp.id || insp.path)) return;
    box.dataset.key = insp ? insp.kind + ':' + (insp.id || insp.path) : '';
    box.replaceChildren();
    if (!insp) { box.append(h('div', { class: 'insp dim' }, 'Select a node in the Scene dock (or a file in the FileSystem dock) to edit it.')); return; }
    const p = h('div', { class: 'insp' });
    box.append(p);
    if (insp.kind === 'file') {
      p.append(h('div', { class: 'hdr' }, h('span', { class: 'tico tnode', text: '≡' }), insp.path),
        prop('Type', h('span', { text: insp.type })), prop('Size', h('span', { text: insp.size + ' bytes' })),
        prop('Asset ID', h('span', { class: 'mono', text: String(insp.assetId) })), prop('References', h('span', { text: String(insp.refCount) })));
      if (/\.fm$/.test(insp.path)) {
        p.append(h('div', { class: 'row', style: 'margin-top:6px' }, h('button', { onclick: () => openScene(insp.path) }, 'Open Scene'),
          h('button', { onclick: () => cmd('project.set', { key: 'application/run/main_scene', value: insp.path }) }, 'Set as Main Scene')));
      }
      if (insp.text) p.append(h('pre', { class: 'mono', style: 'margin-top:6px;background:#1a1e25;padding:6px;border-radius:3px;max-height:300px;overflow:auto;white-space:pre-wrap' }, insp.text));
      return;
    }
    const id = insp.id;
    const has = (t) => insp.inherits.includes(t);
    const editable = snap.playState === 'stopped';
    const set = (key, value) => cmd('node.set_property', { id, key, value });
    const nameIn = h('input', { type: 'text', value: insp.name });
    nameIn.addEventListener('change', () => { if (nameIn.value && nameIn.value !== insp.name) cmd('node.rename', { id, name: nameIn.value }); });
    nameIn.addEventListener('keydown', (e) => { if (e.key === 'Enter') nameIn.blur(); });
    p.append(h('div', { class: 'hdr' }, icon(insp.type), h('span', { class: 'grow', text: insp.type }), h('span', { class: 'dim', style: 'font-size:11px', text: insp.inherits.slice(1).join(' < ') })));
    p.append(prop('Name', nameIn));
    if (has('Node3D') || has('Node2D')) {
      const vis = h('input', { type: 'checkbox' });
      vis.checked = insp.visible;
      vis.addEventListener('change', () => set('visible', vis.checked));
      p.append(h('div', { class: 'sect', text: has('Node3D') ? 'Node3D · Transform' : 'Node2D · Transform' }));
      p.append(prop('Position', vecInput(insp.position, (v) => cmd('node.set_transform', { id, position: v }))));
      p.append(prop('Rotation °', vecInput(insp.rotation, (v) => cmd('node.set_transform', { id, rotation: v }))));
      p.append(prop('Scale', vecInput(insp.scale, (v) => cmd('node.set_transform', { id, scale: v }))));
      p.append(prop('Visible', vis));
    }
    const meshTypes = ['MeshInstance3D', 'StaticBody3D', 'RigidBody3D', 'Sprite2D'];
    if (meshTypes.some(has)) {
      p.append(h('div', { class: 'sect', text: has('Sprite2D') ? 'Sprite2D' : 'Mesh' }));
      if (!has('Sprite2D')) {
        const sel = h('select', null, h('option', { value: '', text: '<empty>' }), snap.meshes.filter((m) => m !== 'quad').map((m) => h('option', { value: m, text: m })));
        sel.value = insp.mesh;
        sel.addEventListener('change', () => set('mesh', sel.value));
        p.append(prop('Mesh', sel));
      }
      const col = h('input', { type: 'color', value: toHex(insp.color) });
      col.addEventListener('change', () => set('color', fromHex(col.value)));
      p.append(prop(has('Sprite2D') ? 'Modulate' : 'Albedo', col));
    }
    if (has('StaticBody3D') || has('RigidBody3D')) {
      p.append(h('div', { class: 'sect', text: 'Physics' }));
      if (has('RigidBody3D')) p.append(prop('Mass (kg)', numInput(insp.mass, 0.1, (v) => set('mass', v))));
      p.append(prop('Friction', numInput(insp.friction, 0.05, (v) => set('friction', v))));
      p.append(prop('Bounce', numInput(insp.restitution, 0.05, (v) => set('restitution', v))));
    }
    if (has('Camera3D')) {
      p.append(h('div', { class: 'sect', text: 'Camera3D' }));
      p.append(prop('FOV °', numInput(insp.fov, 1, (v) => set('fov', v))));
    }
    if (has('DirectionalLight3D')) {
      p.append(h('div', { class: 'sect', text: 'Light' }));
      const col = h('input', { type: 'color', value: toHex(insp.color) });
      col.addEventListener('change', () => set('color', fromHex(col.value)));
      p.append(prop('Color', col), prop('Energy', numInput(insp.energy, 0.1, (v) => set('energy', v))));
    }
    p.append(h('div', { class: 'sect', text: 'Script' }));
    if (insp.script) {
      const st = insp.scriptStats || { functions: 0, compiled: false };
      p.append(prop('Status', h('span', { class: insp.scriptErrors.length ? 'err' : 'ok', text: insp.scriptErrors.length ? insp.scriptErrors.length + ' error(s)' : 'OK · ' + st.functions + ' function(s)' })));
      for (const e of insp.scriptErrors.slice(0, 4)) p.append(h('div', { class: 'err mono', style: 'font-size:11px', text: 'line ' + e.line + ': ' + e.message }));
      p.append(h('div', { class: 'row' }, h('button', { onclick: () => openNodeScript(id) }, 'Edit Script'), h('button', { disabled: !editable, onclick: () => set('script', '') }, 'Detach')));
    } else {
      p.append(h('div', { class: 'row' }, h('button', { disabled: !editable, onclick: () => attachScript(id, insp) }, 'Attach Script…')));
    }
    if (insp.runtime) {
      p.append(h('div', { class: 'sect', text: 'Runtime (PhysicsWorld body #' + insp.runtime.body + ')' }));
      p.append(prop('Velocity', h('span', { class: 'mono', text: insp.runtime.velocity.map(fmt).join(', ') })));
      p.append(prop('Angular', h('span', { class: 'mono', text: insp.runtime.angularVelocity.map(fmt).join(', ') })));
      p.append(prop('Sleeping', h('span', { text: insp.runtime.sleeping ? 'yes' : 'no' })));
    }
    for (const el of p.querySelectorAll('input,select,button')) if (!editable && !el.closest('.row')) el.disabled = true;
  }

  function scriptTemplate(insp) {
    const physics = insp.inherits.includes('RigidBody3D');
    return '# ' + insp.name + ' (' + insp.type + ')\n' +
      '# update(dt) runs every frame while the game is running.\n' +
      'func update(dt)\n' +
      (physics ? '  if key("space") then\n    set r impulse(0, 0.4, 0)\n  end\n' : '  set r rotate(0, dt, 0)\n') +
      '  return 0\nend\n';
  }
  function attachScript(id, insp) { cmd('node.set_property', { id, key: 'script', value: scriptTemplate(insp) }); openNodeScript(id); }

  function renderNodeTab() {
    const box = $('rpane-node');
    box.replaceChildren();
    const insp = snap.inspector;
    if (!insp || insp.kind !== 'node') { box.append(h('div', { class: 'insp dim' }, 'Select a node to see its signals and groups.')); return; }
    const editable = snap.playState === 'stopped';
    const p = h('div', { class: 'insp' });
    box.append(p);
    p.append(h('div', { class: 'sect', text: 'Signals' }));
    for (const s of insp.signals) {
      const conns = insp.connections.filter((c) => c.signal === s);
      p.append(h('div', { class: 'sig' }, h('div', { class: 'row' }, h('span', { class: 'grow mono', text: s + '()' }),
        h('button', { class: 'icon', disabled: !editable, title: 'Connect…', onclick: () => openConnect(insp, s) }, '⇢'))));
      for (const c of conns) {
        p.append(h('div', { class: 'conn' }, h('span', { class: 'grow mono', text: '→ ' + c.targetName + ' :: ' + c.method + '()' }),
          h('button', { class: 'icon', disabled: !editable, title: 'Disconnect', onclick: () => cmd('node.disconnect', { id: insp.id, signal: c.signal, target: c.target, method: c.method }) }, '✕')));
      }
    }
    p.append(h('div', { class: 'sect', text: 'Groups' }));
    const gIn = h('input', { type: 'text', placeholder: 'group name', class: 'grow' });
    const add = () => { if (gIn.value.trim()) cmd('node.add_group', { id: insp.id, group: gIn.value.trim() }); };
    gIn.addEventListener('keydown', (e) => { if (e.key === 'Enter') add(); });
    p.append(h('div', { class: 'row' }, gIn, h('button', { disabled: !editable, onclick: add }, 'Add')));
    p.append(h('div', { class: 'chips' }, insp.groups.map((g) => h('span', { class: 'chip' }, g,
      h('button', { disabled: !editable, title: 'Remove from group', onclick: () => cmd('node.remove_group', { id: insp.id, group: g }) }, '✕')))));
  }
  let connectState = null;
  function openConnect(insp, signal) {
    connectState = { id: insp.id, signal, target: snap.nodes.length ? snap.nodes[0].id : 0 };
    $('connect-from').textContent = 'From ' + insp.name + ' · signal ' + signal + '()';
    $('connect-err').textContent = '';
    const list = $('connect-list');
    const draw = () => {
      list.replaceChildren();
      for (const n of snap.nodes) {
        list.append(h('div', {
          class: 'pi' + (n.id === connectState.target ? ' sel' : ''), style: 'padding-left:' + (8 + n.depth * 14) + 'px',
          onclick: () => { connectState.target = n.id; $('connect-method').value = '_on_' + insp.name.replace(/\W/g, '_') + '_' + signal; draw(); },
        }, icon(n.type), h('span', { text: n.name }), n.script ? h('span', { class: 'cat', text: 'script' }) : null));
      }
    };
    $('connect-method').value = '_on_' + insp.name.replace(/\W/g, '_') + '_' + signal;
    draw();
    $('dlg-connect').showModal();
  }
  function doConnect() {
    const s = connectState;
    const r = ed.command('node.connect', { id: s.id, signal: s.signal, target: s.target, method: $('connect-method').value.trim() });
    if (!r.ok) { $('connect-err').textContent = r.error; return; }
    $('dlg-connect').close();
    refresh();
  }

  function renderHistory() {
    const box = $('rpane-history');
    box.replaceChildren();
    const undo = snap.history.undo, redo = snap.history.redo;
    const total = undo.length + redo.length;
    const go = (i) => { if (i !== undo.length) cmd('edit.history_goto', { index: i }); };
    box.append(h('div', { class: 'h' + (undo.length === 0 ? ' cur' : ''), onclick: () => go(0) }, '[Scene loaded]'));
    undo.forEach((label, i) => box.append(h('div', { class: 'h' + (i === undo.length - 1 ? ' cur' : ''), onclick: () => go(i + 1), text: label })));
    // redo labels are oldest-first from the C++ side: the next redo is the last one.
    redo.slice().reverse().forEach((label, k) => box.append(h('div', { class: 'h redo', onclick: () => go(undo.length + k + 1), text: label })));
    if (!total) box.append(h('div', { class: 'insp dim' }, 'No actions yet.'));
  }

  // ---------------------------------------------------------------- script workspace
  function openNodeScript(id) {
    if (!confirmDropScript()) return;
    ui.script = { kind: 'node', id };
    ui.scriptDirty = false;
    loadScriptText();
    if (snap.selection !== id) ed.command('node.select', { id });
    cmd('mode.script');
  }
  function openFileScript(path) {
    if (!confirmDropScript()) return;
    ui.script = { kind: 'file', path };
    ui.scriptDirty = false;
    loadScriptText();
    cmd('mode.script');
  }
  function confirmDropScript() { return !ui.scriptDirty || window.confirm('Discard unapplied script changes?'); }
  function scriptSource() {
    if (!ui.script) return null;
    if (ui.script.kind === 'node') {
      if (snap.inspector && snap.inspector.kind === 'node' && snap.inspector.id === ui.script.id) return snap.inspector.script;
      const s = ed.snapshot();  // selection moved: read through C++ again
      return s.inspector && s.inspector.id === ui.script.id ? s.inspector.script : null;
    }
    // fs.read has no side effects (fs.select would clear the node selection).
    const r = ed.command('fs.read', { path: ui.script.path }, { quiet: true });
    return r.ok && typeof r.text === 'string' ? r.text : null;
  }
  function loadScriptText() {
    const src = scriptSource();
    $('code').value = src || '';
    updateGutter([]);
    checkScript();
  }
  function renderScriptWS() {
    if (snap.mode !== 'script') return;
    const list = $('scriptlist');
    list.replaceChildren(h('div', { class: 'dim', style: 'padding:4px 10px;font-size:11px', text: 'NODE SCRIPTS' }));
    for (const n of snap.nodes) {
      if (!n.script) continue;
      const on = ui.script && ui.script.kind === 'node' && ui.script.id === n.id;
      list.append(h('div', { class: 'it' + (on ? ' on' : ''), onclick: () => openNodeScript(n.id) }, icon(n.type), ' ', n.name));
    }
    list.append(h('div', { class: 'dim', style: 'padding:8px 10px 4px;font-size:11px', text: 'FILES' }));
    for (const f of snap.files) {
      if (f.dir || !/\.(fms|txt|md|json|cfg|gd)$/i.test(f.path)) continue;
      const on = ui.script && ui.script.kind === 'file' && ui.script.path === f.path;
      list.append(h('div', { class: 'it' + (on ? ' on' : ''), onclick: () => openFileScript(f.path) }, '≡ ', f.path.slice(6)));
    }
    if (!ui.script && snap.inspector && snap.inspector.kind === 'node' && snap.inspector.script) {
      ui.script = { kind: 'node', id: snap.inspector.id };
      loadScriptText();
    }
    let label = 'No script selected — attach one from the Inspector, or create a file in the FileSystem dock.';
    if (ui.script && ui.script.kind === 'node') {
      const n = snap.nodes.find((x) => x.id === ui.script.id);
      label = n ? n.name + ' (' + n.type + ')' + (ui.scriptDirty ? ' (*)' : '') : 'node was deleted';
      if (!n) ui.script = null;
    } else if (ui.script) label = ui.script.path + (ui.scriptDirty ? ' (*)' : '');
    $('script-target').textContent = label;
    $('code').disabled = !ui.script;
    $('script-apply').disabled = !ui.script || snap.playState !== 'stopped';
  }
  function updateGutter(errors) {
    const lines = $('code').value.split('\n').length;
    const bad = new Set(errors.map((e) => e.line));
    const g = $('gutter');
    g.replaceChildren();
    for (let i = 1; i <= lines; ++i) g.append(h('div', { class: bad.has(i) ? 'bad' : null, text: String(i) }));
    g.scrollTop = $('code').scrollTop;
  }
  let checkTimer = 0;
  const checkScript = guard(function () {
    const src = $('code').value;
    const box = $('scripterrs');
    if (!ui.script || ui.script.kind !== 'node' || !src.trim()) { box.replaceChildren(); updateGutter([]); return; }
    pumpLog();  // flush real Output lines first
    const r = ed.command('script.compile', { source: src });
    ed.drainLog();  // live-check diagnostics are shown inline, not in Output
    box.replaceChildren();
    if (!r.ok) { box.append(h('div', { class: 'err', text: r.error })); return; }
    if (!r.errors.length) box.append(h('div', { class: 'ok', text: 'No errors · functions: ' + (r.functions.join(', ') || '(none)') }));
    for (const e of r.errors) box.append(h('div', { class: 'err', text: 'line ' + e.line + ': ' + e.message }));
    updateGutter(r.errors);
  });
  function applyScript() {
    if (!ui.script) return;
    const src = $('code').value;
    const r = ui.script.kind === 'node'
      ? cmd('node.set_property', { id: ui.script.id, key: 'script', value: src })
      : cmd('script.save_file', { path: ui.script.path, source: src });
    if (r && r.ok) { ui.scriptDirty = false; renderScriptWS(); }
  }

  // ---------------------------------------------------------------- bottom panel
  function setBPane(p) { layoutCmd('panel.activate', { name: p }); }
  function pumpLog() {
    const lines = ed.drainLog();
    if (!lines.length) return;
    const out = $('pane-output');
    const stick = out.scrollTop + out.clientHeight >= out.scrollHeight - 4;
    for (const l of lines) {
      out.append(h('div', { class: 'l ' + l.level }, h('span', { class: 'src', text: '[' + l.source + '] ' }), l.text));
      ui.logCount++;
    }
    while (out.childElementCount > 2000) out.firstChild.remove();
    if (stick) out.scrollTop = out.scrollHeight;
  }
  function renderDebugger() {
    if (!snap) return;
    if (shown('debugger')) {
      const s = snap.stats;
      $('pane-debugger').textContent =
        'State: ' + snap.playState + (snap.playState !== 'stopped' ? '   time ' + snap.runTime.toFixed(2) + ' s' : '') + '\n' +
        'Nodes: ' + s.nodes + '   Draw calls: ' + s.draws + '   Physics bodies: ' + s.bodies + '   Scripts: ' + s.scripts + '\n' +
        'Undo steps: ' + s.undo + '   FPS: ' + (s.fps || 0).toFixed(1) + '\n' +
        'Physics: ' + snap.physicsDebug + '\n' +
        (renderer ? 'Renderer (RHI → WebGL2 stream): ' + renderer.stats.draws + ' meshes, ' + renderer.stats.triangles + ' triangles, ' +
          renderer.stats.lines + ' lines, ' + (renderer.stats.glDraws || 0) + ' GL draws, ' + (renderer.stats.words || 0) + ' stream words' : '');
    }
    if (shown('profiler')) {
      $('pane-profiler').textContent = snap.profiler || '(no samples yet)';
    }
  }
  function renderStatus() {
    $('st-engine').textContent = snap.engine;
    $('st-scene').textContent = (snap.scenePath || 'unsaved scene') + ' · ' + snap.project.name;
    $('st-stats').textContent = snap.stats.nodes + ' nodes · ' + snap.stats.draws + ' draws';
    $('st-play').textContent = snap.playState === 'stopped' ? '' : snap.playState.toUpperCase();
    $('st-play').className = snap.playState === 'playing' ? 'ok' : 'warn';
  }
  // ---------------------------------------------------------------- dock layout
  // Everything here renders C++ PanelLayout state (snap.layout / snap.docks)
  // and turns user gestures into panel.* commands.
  const zoneEl = (zone) => document.querySelector('.zone[data-zone="' + zone + '"]');
  const panelSection = (name) => document.querySelector('section.panel[data-panel="' + name + '"]');
  const layoutEntry = (name) => snap && snap.layout.find((q) => q.name === name);
  // True if the panel's content is on screen (visible, front tab, zone open).
  function shown(name) {
    const p = layoutEntry(name);
    if (!p || !p.visible || !p.active || ZONES.indexOf(p.dock) < 0) return false;
    const g = snap.docks && snap.docks[p.dock];
    return !(g && g.collapsed);
  }
  function persistLayout() {
    try { localStorage.setItem(LAYOUT_KEY, ed.layoutGet()); } catch (e) { toast('Layout not saved: ' + e.message); }
  }
  function applySavedLayout() {
    let saved = null;
    try { saved = localStorage.getItem(LAYOUT_KEY); } catch (_) { saved = null; }
    if (!saved) return;
    if (!ed.layoutSet(saved)) {
      try { localStorage.removeItem(LAYOUT_KEY); } catch (_) { /* ignore */ }
      toast('Saved panel layout was invalid and has been reset.');
    }
  }
  function layoutCmd(id, args) {
    const r = cmd(id, args);
    if (r && r.ok) persistLayout();
    return r;
  }
  function dockActive(from, to) {
    const p = snap.layout.find((q) => q.dock === from && q.visible && q.active);
    if (p) layoutCmd('panel.move', { name: p.name, dock: to });
  }
  const collapseIcon = (zone, c) => zone === 'left' ? (c ? '»' : '«') : zone === 'right' ? (c ? '«' : '»') : (c ? '▴' : '▾');
  function renderLayout() {
    const store = $('panel-store');
    for (const zone of ZONES) {
      const z = zoneEl(zone);
      const panels = snap.layout.filter((p) => p.dock === zone && p.visible).sort((a, b) => a.order - b.order);
      const geo = (snap.docks && snap.docks[zone]) || { size: 0, collapsed: false };
      const tabs = panels.map((p) => h('div', {
        class: 'tab' + (p.active ? ' on' : ''), draggable: 'true', dataset: { name: p.name },
        title: 'Drag to another dock, or onto the viewport to float it',
        onclick: () => { if (!p.active) layoutCmd('panel.activate', { name: p.name }); },
        ondragstart: (e) => startPanelDrag(e, p.name), ondragend: endPanelDrag,
      }, p.display, h('span', {
        class: 'x', text: '✕', title: 'Close (reopen from Editor ▸ Panels)',
        onclick: (e) => { e.stopPropagation(); layoutCmd('panel.toggle', { name: p.name, visible: false }); },
      })));
      const btns = zone === 'float'
        ? [['◧', 'Dock left', 'left'], ['◨', 'Dock right', 'right'], ['⬓', 'Dock bottom', 'bottom']].map(([t, title, to]) =>
          h('button', { class: 'zbtn', text: t, title, onclick: () => dockActive('float', to) }))
        : [h('button', { class: 'zbtn zpop', text: '⧉', title: 'Pop out the active panel (floating window)', onclick: () => dockActive(zone, 'float') }),
          h('button', { class: 'zbtn zcol', text: collapseIcon(zone, geo.collapsed), title: geo.collapsed ? 'Expand' : 'Collapse',
            onclick: () => layoutCmd('panel.dock', { dock: zone, collapsed: !geo.collapsed }) })];
      z.querySelector('.ztabs').replaceChildren(...tabs, h('div', { class: 'zgrow' }), ...btns);
      const body = z.querySelector('.zbody');
      for (const p of panels) {
        const sec = panelSection(p.name);
        if (!sec) continue;
        if (sec.parentNode !== body) body.append(sec);
        sec.hidden = !p.active;
      }
      for (const sec of [...body.children]) if (!panels.some((p) => p.name === sec.dataset.panel)) store.append(sec);
      z.hidden = panels.length === 0;
      z.classList.toggle('collapsed', !!geo.collapsed);
      const size = Math.max(MIN_SIZE, geo.size || DEFAULT_SIZE[zone]);
      if (zone === 'bottom') z.style.height = geo.collapsed ? '' : size + 'px';
      else z.style.width = geo.collapsed ? '' : size + 'px';
      const sp = document.querySelector('.splitter[data-zone="' + zone + '"]');
      if (sp) sp.hidden = z.hidden || !!geo.collapsed;
    }
    // Closed panels and panels without a web dock wait in the store.
    for (const p of snap.layout) {
      const sec = panelSection(p.name);
      if (sec && (!p.visible || ZONES.indexOf(p.dock) < 0) && sec.parentNode !== store) store.append(sec);
    }
  }
  // ---- drag a tab to dock / float it ----
  let dragPanel = null;
  function startPanelDrag(e, name) {
    dragPanel = name;
    try { e.dataTransfer.setData('text/plain', 'fm-panel:' + name); e.dataTransfer.effectAllowed = 'move'; } catch (_) { /* jsdom */ }
  }
  function clearDropMarks() {
    for (const el of document.querySelectorAll('.droptarget, .dropbefore')) el.classList.remove('droptarget', 'dropbefore');
  }
  function endPanelDrag() { dragPanel = null; clearDropMarks(); }
  // The visible tab the drop lands in front of (null = append).
  function tabBefore(z, x, target) {
    if (!z.querySelector('.ztabs').contains(target)) return null;
    for (const t of z.querySelectorAll('.ztabs .tab')) {
      if (t.dataset.name === dragPanel) continue;
      const r = t.getBoundingClientRect();
      if (x < r.left + r.width / 2) return t;
    }
    return null;
  }
  function bindDocking() {
    for (const z of document.querySelectorAll('.zone')) {
      const zone = z.dataset.zone;
      z.addEventListener('dragover', (e) => {
        if (!dragPanel) return;
        e.preventDefault();
        clearDropMarks();
        z.classList.add('droptarget');
        const t = tabBefore(z, e.clientX, e.target);
        if (t) t.classList.add('dropbefore');
      });
      z.addEventListener('dragleave', (e) => { if (!z.contains(e.relatedTarget)) z.classList.remove('droptarget'); });
      z.addEventListener('drop', (e) => {
        if (!dragPanel) return;
        e.preventDefault();
        const name = dragPanel, t = tabBefore(z, e.clientX, e.target);
        endPanelDrag();
        layoutCmd('panel.move', t ? { name, dock: zone, before: t.dataset.name } : { name, dock: zone });
      });
    }
    const vp = $('vpwrap');
    vp.addEventListener('dragover', (e) => { if (!dragPanel) return; e.preventDefault(); clearDropMarks(); vp.classList.add('droptarget'); });
    vp.addEventListener('dragleave', () => vp.classList.remove('droptarget'));
    vp.addEventListener('drop', (e) => {
      if (!dragPanel) return;
      e.preventDefault();
      const name = dragPanel;
      endPanelDrag();
      layoutCmd('panel.move', { name, dock: 'float' });
    });
    // Splitters: live resize, commit the size to C++ on release.
    for (const sp of document.querySelectorAll('.splitter')) {
      const zone = sp.dataset.zone;
      sp.addEventListener('pointerdown', (e) => {
        const z = zoneEl(zone);
        if (z.hidden || z.classList.contains('collapsed')) return;
        e.preventDefault();
        sp.setPointerCapture(e.pointerId);
        sp.classList.add('drag');
        const r = z.getBoundingClientRect(), ws = $('workspace').getBoundingClientRect();
        let size = zone === 'bottom' ? r.height : r.width;
        const move = (ev) => {
          size = zone === 'left' ? ev.clientX - r.left : zone === 'right' ? r.right - ev.clientX : r.bottom - ev.clientY;
          const max = Math.max(MIN_SIZE, (zone === 'bottom' ? ws.height : ws.width) * 0.7);
          size = Math.max(MIN_SIZE, Math.min(max, size));
          if (zone === 'bottom') z.style.height = size + 'px'; else z.style.width = size + 'px';
        };
        const up = () => {
          sp.removeEventListener('pointermove', move);
          sp.removeEventListener('pointerup', up);
          sp.removeEventListener('pointercancel', up);
          sp.classList.remove('drag');
          layoutCmd('panel.dock', { dock: zone, size: Math.round(size) });
        };
        sp.addEventListener('pointermove', move);
        sp.addEventListener('pointerup', up);
        sp.addEventListener('pointercancel', up);
      });
      sp.addEventListener('dblclick', () => {
        const g = (snap.docks && snap.docks[zone]) || {};
        layoutCmd('panel.dock', { dock: zone, collapsed: !g.collapsed });
      });
    }
    // Floating window: drag by its tab strip (position is presentation only).
    const fz = zoneEl('float'), strip = fz.querySelector('.ztabs');
    strip.addEventListener('pointerdown', (e) => {
      if (e.target !== strip && !e.target.classList.contains('zgrow')) return;
      const ws = $('workspace').getBoundingClientRect(), r = fz.getBoundingClientRect();
      const dx = e.clientX - r.left, dy = e.clientY - r.top;
      strip.setPointerCapture(e.pointerId);
      const move = (ev) => {
        fz.style.right = 'auto';
        fz.style.left = Math.max(0, Math.min(ws.width - 80, ev.clientX - ws.left - dx)) + 'px';
        fz.style.top = Math.max(0, Math.min(ws.height - 30, ev.clientY - ws.top - dy)) + 'px';
      };
      const up = () => { strip.removeEventListener('pointermove', move); strip.removeEventListener('pointerup', up); };
      strip.addEventListener('pointermove', move);
      strip.addEventListener('pointerup', up);
    });
  }

  // ---------------------------------------------------------------- palette / settings / misc
  function openPalette() {
    ui.palette = ed.palette();
    $('palette-search').value = '';
    $('palette-err').textContent = '';
    drawPalette();
    $('dlg-palette').showModal();
    $('palette-search').focus();
  }
  let paletteSel = 0;
  function drawPalette() {
    const q = $('palette-search').value.trim().toLowerCase();
    const items = ui.palette.filter((c) => !q || (c.label + ' ' + c.id + ' ' + c.category).toLowerCase().includes(q)).slice(0, 200);
    paletteSel = Math.max(0, Math.min(paletteSel, items.length - 1));
    const list = $('palette-list');
    list.replaceChildren();
    items.forEach((c, i) => list.append(h('div', { class: 'pi' + (i === paletteSel ? ' sel' : ''), onclick: () => runPalette(c) },
      h('span', { text: c.label }), h('span', { class: 'cat', text: c.category + ' · ' + c.id }))));
    list._items = items;
  }
  function runPalette(c) {
    const r = ed.command(c.id);
    if (!r.ok) { $('palette-err').textContent = r.error; return; }
    $('dlg-palette').close();
    refresh();
  }
  function openSettings() {
    const body = $('settings-body');
    body.replaceChildren();
    const s = snap.project.settings;
    const row = (key, input) => body.append(h('div', { class: 'prop', style: 'grid-template-columns:260px 1fr' }, h('label', { class: 'mono', text: key }), input));
    for (const key of Object.keys(s)) {
      const v = s[key];
      let input;
      if (Array.isArray(v)) {
        input = h('input', { type: 'color', value: toHex(v) });
        input.addEventListener('change', () => setSetting(key, fromHex(input.value)));
      } else if (typeof v === 'number') {
        input = numInput(v, 0.1, (n) => setSetting(key, n));
      } else {
        input = h('input', { type: 'text', value: v });
        input.addEventListener('change', () => setSetting(key, input.value));
      }
      row(key, input);
    }
    body.append(h('div', { class: 'derr', id: 'settings-err' }));
    $('dlg-settings').showModal();
  }
  function setSetting(key, value) {
    const r = ed.command('project.set', { key, value });
    $('settings-err').textContent = r.ok ? '' : r.error;
    refresh();
  }
  async function renameProject() {
    const n = await prompt('Rename Project', 'Project name:', snap.project.name);
    if (n) cmd('project.rename', { name: n });
  }
  const exportProject = guard(function () { download(ed.projectExport(), safeFile(snap.project.name) + '.fm'); });
  async function quitToPM() {
    if (snap && snap.playState !== 'stopped') { ed.command('game.stop'); refresh(); }
    if (snap && snap.dirty && !window.confirm('Save changes to the project before closing?\nOK = save, Cancel = discard')) { await showPM(); return; }
    if (snap && snap.dirty) { const ok = await saveProject(); if (!ok) return; }
    else if (project) await saveProject();
    await showPM();
  }
  function showHelp() {
    const lines = [
      'FM Script — node scripts run in C++ (ScriptInterpreter) while the game runs.',
      'func update(dt) … end        called every frame',
      'Top-level statements         run once when the game starts (like _ready)',
      'set x 5 / set v x + 1        variables and expressions',
      'if a > b then … elif … else … end · while c … end · for i from 0 to 9 … end',
      'Natives: translate(x,y,z) rotate(x,y,z) set_velocity(x,y,z) impulse(x,y,z)',
      '         pos_x() pos_y() pos_z() time() key("space"|"left"|"a"…) emit("signal")',
      'Natives return a value: use them in expressions, e.g. set r translate(0, 0, dt)',
      'Signals: body_entered / body_exited (physics bodies), ready; connect them in the Node dock.',
    ];
    const out = $('pane-output');
    for (const l of lines) out.append(h('div', { class: 'l' }, h('span', { class: 'src', text: '[help] ' }), l));
    setBPane('output');
    out.scrollTop = out.scrollHeight;
  }

  // ---------------------------------------------------------------- viewport loop
  let lastT = 0, fpsAcc = 0, fpsN = 0, lastLog = 0, lastSnap = 0;
  function frame(now) {
    if (!running || dead) return;
    try {
      const dt = Math.min(0.1, Math.max(0, (now - lastT) / 1000));
      lastT = now;
      ed.tick(dt);
      fpsAcc += dt; fpsN++;
      if (snap && snap.mode !== 'script') {
        const { w, h: hh } = renderer.fit();
        const f = ed.render(w, hh);
        renderer.draw(f);
        drawNavGizmo(f.camera);
        if (fpsAcc > 0.5) {
          $('vpinfo').textContent = (snap.mode === 'game' ? 'Game' : snap.camera.ortho || snap.mode === '2d' ? 'Orthogonal' : 'Perspective') +
            ' · ' + (fpsN / fpsAcc).toFixed(0) + ' FPS · ' + renderer.stats.draws + ' meshes';
          fpsAcc = 0; fpsN = 0;
        }
      }
      if (now - lastLog > 100) { pumpLog(); lastLog = now; }
      // Running games change state every frame; throttle panel refreshes.
      const playing = snap && snap.playState === 'playing';
      if (!playing || now - lastSnap > 200) { refresh(); lastSnap = now; }
    } catch (e) { fatal(e); return; }
    requestAnimationFrame(frame);
  }

  // Navigation gizmo from the view matrix columns in the camera buffer.
  const AXES = [['x', '#f0505a'], ['y', '#8ad94e'], ['z', '#4f8ff0']];
  let navHits = [];
  function drawNavGizmo(cam) {
    const c = $('navgizmo');
    if (!snap || snap.mode === 'game' || snap.mode === '2d') { c.hidden = true; return; }
    c.hidden = false;
    const g = c.getContext('2d');
    const S = c.width, R = S * 0.36, cx = S / 2, cy = S / 2;
    g.clearRect(0, 0, S, S);
    g.fillStyle = '#ffffff10';
    g.beginPath(); g.arc(cx, cy, S / 2 - 2, 0, Math.PI * 2); g.fill();
    const items = [];
    AXES.forEach(([n, col], i) => {
      // view-space image of world axis i = column i of the view matrix
      const vx = cam[i * 4], vy = cam[i * 4 + 1], vz = cam[i * 4 + 2];
      items.push({ name: '+' + n, col, x: cx + vx * R, y: cy - vy * R, z: vz, pos: true });
      items.push({ name: '-' + n, col, x: cx - vx * R, y: cy + vy * R, z: -vz, pos: false });
    });
    items.sort((a, b) => a.z - b.z);
    navHits = items;
    for (const it of items) {
      if (it.pos) { g.strokeStyle = it.col; g.lineWidth = 4; g.beginPath(); g.moveTo(cx, cy); g.lineTo(it.x, it.y); g.stroke(); }
      g.fillStyle = it.pos ? it.col : it.col + '66';
      g.beginPath(); g.arc(it.x, it.y, it.pos ? 15 : 11, 0, Math.PI * 2); g.fill();
      if (it.pos) { g.fillStyle = '#111'; g.font = 'bold 18px system-ui'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.fillText(it.name[1].toUpperCase(), it.x, it.y + 1); }
    }
  }

  // ---------------------------------------------------------------- input
  const mods = (e) => (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.metaKey ? 8 : 0);
  function vpCoords(e) {
    const r = $('vp').getBoundingClientRect();
    const dpr = $('vp').width / Math.max(1, r.width);
    return [(e.clientX - r.left) * dpr, (e.clientY - r.top) * dpr];
  }
  function bindViewport() {
    const vp = $('vp');
    vp.addEventListener('contextmenu', (e) => e.preventDefault());
    vp.addEventListener('pointerdown', guard((e) => {
      vp.focus();
      vp.setPointerCapture(e.pointerId);
      const [x, y] = vpCoords(e);
      if (ed.pointer(0, x, y, e.button, mods(e))) refresh();
    }));
    vp.addEventListener('pointermove', guard((e) => {
      const [x, y] = vpCoords(e);
      ed.pointer(1, x, y, e.button < 0 ? 0 : e.button, mods(e));
    }));
    vp.addEventListener('pointerup', guard((e) => {
      const [x, y] = vpCoords(e);
      if (ed.pointer(2, x, y, e.button, mods(e))) refresh();
    }));
    vp.addEventListener('wheel', guard((e) => {
      e.preventDefault();
      const [x, y] = vpCoords(e);
      ed.wheel(x, y, e.deltaY > 0 ? 1 : -1);
    }), { passive: false });
    $('navgizmo').addEventListener('click', (e) => {
      const r = e.target.getBoundingClientRect();
      const sx = (e.clientX - r.left) * (e.target.width / r.width), sy = (e.clientY - r.top) * (e.target.height / r.height);
      let best = null, bd = 1e9;
      for (const it of navHits) { const d = Math.hypot(it.x - sx, it.y - sy); if (d < bd) { bd = d; best = it; } }
      if (best && bd < 22) cmd('view.align', { axis: best.name });
    });
  }

  function typingTarget(e) {
    const t = e.target;
    return t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' || t.isContentEditable);
  }
  function bindKeys() {
    window.addEventListener('keydown', guard((e) => {
      if ($('editor').hidden || document.querySelector('dialog[open]')) return;
      const k = e.key, ctrl = e.ctrlKey || e.metaKey;
      // Running game owns the keyboard (except F-keys) while the viewport has focus.
      const gameKeys = snap && snap.playState === 'playing' && document.activeElement === $('vp');
      if (k === 'F5') { e.preventDefault(); play('game.play'); return; }
      if (k === 'F6') { e.preventDefault(); play('game.play_current'); return; }
      if (k === 'F7') { e.preventDefault(); cmd('game.pause'); return; }
      if (k === 'F8') { e.preventDefault(); stop(); return; }
      if (gameKeys) { ed.key(e.keyCode, true); if (k.startsWith('Arrow') || k === ' ') e.preventDefault(); return; }
      if (ctrl && e.shiftKey && k.toLowerCase() === 'p') { e.preventDefault(); openPalette(); return; }
      if (ctrl && k.toLowerCase() === 's') {
        e.preventDefault();
        if (snap.mode === 'script' && ui.script) applyScript(); else if (e.shiftKey) saveSceneAs(); else saveProject();
        return;
      }
      if (typingTarget(e)) return;
      if (ctrl && k.toLowerCase() === 'z') { e.preventDefault(); cmd(e.shiftKey ? 'edit.redo' : 'edit.undo'); return; }
      if (ctrl && k.toLowerCase() === 'y') { e.preventDefault(); cmd('edit.redo'); return; }
      if (ctrl && k.toLowerCase() === 'n') { e.preventDefault(); cmd('scene.new'); return; }
      if (ctrl && k.toLowerCase() === 'o') { e.preventDefault(); openScenePicker(); return; }
      if (ctrl && k.toLowerCase() === 'a') { e.preventDefault(); openCreate(snap.nodes.length ? 'child' : 'root'); return; }
      if (ctrl && k.toLowerCase() === 'd' && snap.selection) { e.preventDefault(); cmd('node.duplicate', { id: snap.selection }); return; }
      if (ctrl && e.shiftKey && k.toLowerCase() === 'q') { e.preventDefault(); quitToPM(); return; }
      if (ctrl) return;
      if ((k === 'Delete' || k === 'Backspace') && snap.selection) { e.preventDefault(); cmd('node.delete', { id: snap.selection }); return; }
      if (k === 'F2' && snap.selection) { const n = snap.nodes.find((x) => x.id === snap.selection); if (n) renameNode(n.id, n.name); return; }
      if (snap.mode === 'script' || snap.mode === 'game') return;
      const tool = { q: 'select', w: 'move', e: 'rotate', r: 'scale' }[k.toLowerCase()];
      if (tool) { cmd('tool.' + tool); return; }
      if (k.toLowerCase() === 't') { cmd('tool.local_space'); return; }
      if (k.toLowerCase() === 'y') { cmd('tool.snap'); return; }
      if (k.toLowerCase() === 'f') { cmd('view.focus'); return; }
      if (e.code === 'Numpad5') { cmd('view.ortho'); return; }
      const align = { Numpad1: e.ctrlKey ? '-z' : '+z', Numpad3: '+x', Numpad7: '+y' }[e.code];
      if (align) cmd('view.align', { axis: align });
    }));
    window.addEventListener('keyup', guard((e) => { if (ed && snap && snap.playState !== 'stopped') ed.key(e.keyCode, false); }));
    window.addEventListener('blur', guard(() => {
      if (!ed) return;
      for (const c of [32, 37, 38, 39, 40, ...Array.from({ length: 26 }, (_, i) => 65 + i)]) ed.key(c, false);
    }));
  }

  // ---------------------------------------------------------------- wiring
  function bindUI() {
    $('pm-new').addEventListener('click', () => pmNew());
    $('pm-import').addEventListener('click', () => $('pm-import-file').click());
    $('pm-import-file').addEventListener('change', (e) => { const f = e.target.files[0]; e.target.value = ''; if (f) pmImport(f); });
    $('pm-edit').addEventListener('click', () => pmSel && openProject(pmSel, false));
    $('pm-run').addEventListener('click', () => pmSel && openProject(pmSel, true));
    $('pm-filter').addEventListener('input', () => renderPM());
    $('pm-rename').addEventListener('click', guard(async () => {
      const rec = await Store.get(pmSel);
      const n = rec && await prompt('Rename Project', 'Project name:', rec.name);
      if (!n) return;
      // The name lives in the .fm payload: rename through C++ and re-export.
      const r = ed.projectImport(rec.bytes);
      if (!r.ok) { toast(r.error); return; }
      const res = ed.command('project.rename', { name: n });
      if (!res.ok) { toast(res.error); return; }
      await Store.put({ id: rec.id, name: n, modified: Date.now(), bytes: ed.projectExport() });
      renderPM();
    }));
    $('pm-export').addEventListener('click', guard(async () => { const rec = await Store.get(pmSel); if (rec) download(rec.bytes, safeFile(rec.name) + '.fm'); }));
    $('pm-remove').addEventListener('click', guard(async () => {
      const rec = await Store.get(pmSel);
      if (rec && window.confirm('Remove "' + rec.name + '" from this browser? This cannot be undone.')) { await Store.del(rec.id); pmSel = null; renderPM(); }
    }));

    for (const b of document.querySelectorAll('#modes button')) b.addEventListener('click', () => cmd('mode.' + b.dataset.mode));
    for (const b of document.querySelectorAll('[data-tool]')) b.addEventListener('click', () => cmd('tool.' + b.dataset.tool));
    $('tool-local').addEventListener('click', () => cmd('tool.local_space'));
    $('tool-snap').addEventListener('click', () => cmd('tool.snap'));
    $('view-persp').addEventListener('click', () => cmd('view.ortho'));
    $('view-grid').addEventListener('click', () => cmd('viewport.toggle_grid'));
    $('view-focus').addEventListener('click', () => cmd('view.focus'));
    $('run-play').addEventListener('click', () => play('game.play'));
    $('run-current').addEventListener('click', () => play('game.play_current'));
    $('run-pause').addEventListener('click', () => cmd('game.pause'));
    $('run-stop').addEventListener('click', () => stop());
    for (const b of document.querySelectorAll('[data-root]')) {
      b.addEventListener('click', () => (b.dataset.root === 'Node' ? openCreate('root', 'Node') : cmd('scene.create_root', { type: b.dataset.root })));
    }

    $('tree-add').addEventListener('click', () => openCreate(snap.nodes.length ? 'child' : 'root'));
    $('tree-dup').addEventListener('click', () => snap.selection && cmd('node.duplicate', { id: snap.selection }));
    $('tree-del').addEventListener('click', () => snap.selection && cmd('node.delete', { id: snap.selection }));
    $('tree-filter').addEventListener('input', (e) => { ui.treeFilter = e.target.value; renderTree(); });

    $('fs-mkdir').addEventListener('click', async () => { const p = await prompt('Create Folder', 'Folder path:', 'res://new_folder'); if (p) cmd('fs.mkdir', { path: p }); });
    $('fs-newscript').addEventListener('click', async () => {
      const p = await prompt('Create Script File', 'File path:', 'res://script.fms');
      if (!p) return;
      const r = cmd('fs.write', { path: p, text: '# FM Script\nfunc update(dt)\n  return 0\nend\n' });
      if (r && r.ok) openFileScript(p);
    });
    $('fs-import').addEventListener('click', () => $('fs-import-file').click());
    $('fs-import-file').addEventListener('change', (e) => { const fl = [...e.target.files]; e.target.value = ''; if (fl.length) importFiles(fl); });
    $('fs-delete').addEventListener('click', () => { const p = snap.selectedFile; if (p && window.confirm('Delete ' + p + '?')) cmd('fs.delete', { path: p }); });
    $('fs-rename').addEventListener('click', async () => { const p = snap.selectedFile; const n = p && await prompt('Rename / Move', 'New path:', p); if (n && n !== p) cmd('fs.rename', { from: p, to: n }); });

    $('log-clear').addEventListener('click', () => { $('pane-output').replaceChildren(); });

    $('create-search').addEventListener('input', renderCreateList);
    $('create-search').addEventListener('keydown', (e) => { if (e.key === 'Enter') doCreate(); });
    $('create-ok').addEventListener('click', doCreate);
    $('create-cancel').addEventListener('click', () => $('dlg-create').close());
    $('connect-ok').addEventListener('click', guard(doConnect));
    $('connect-cancel').addEventListener('click', () => $('dlg-connect').close());
    $('settings-close').addEventListener('click', () => $('dlg-settings').close());
    $('palette-search').addEventListener('input', () => { paletteSel = 0; drawPalette(); });
    $('palette-search').addEventListener('keydown', (e) => {
      const items = $('palette-list')._items || [];
      if (e.key === 'ArrowDown') { paletteSel++; drawPalette(); e.preventDefault(); }
      else if (e.key === 'ArrowUp') { paletteSel--; drawPalette(); e.preventDefault(); }
      else if (e.key === 'Enter' && items[paletteSel]) guard(runPalette)(items[paletteSel]);
    });

    const code = $('code');
    code.addEventListener('input', () => {
      ui.scriptDirty = true;
      updateGutter([]);
      clearTimeout(checkTimer);
      checkTimer = setTimeout(checkScript, 350);
      $('script-target').textContent = $('script-target').textContent.replace(/( \(\*\))?$/, ' (*)');
    });
    code.addEventListener('scroll', () => { $('gutter').scrollTop = code.scrollTop; });
    code.addEventListener('keydown', (e) => {
      if (e.key === 'Tab') {
        e.preventDefault();
        const s = code.selectionStart;
        code.setRangeText('  ', s, code.selectionEnd, 'end');
        code.dispatchEvent(new Event('input'));
      }
    });
    $('script-apply').addEventListener('click', applyScript);
    $('script-check').addEventListener('click', checkScript);
    window.addEventListener('beforeunload', (e) => { if (snap && snap.dirty && !$('editor').hidden) { e.preventDefault(); e.returnValue = ''; } });
  }

  // ---------------------------------------------------------------- boot
  async function boot() {
    try {
      ed = await FMWasm.load(WASM_URL, {
        onProgress: (m) => { $('boot-status').textContent = m; bootLog('info', m); },
        onStdout: (l) => console.log('[fm]', l),
        onStderr: (l) => console.warn('[fm]', l),
      });
      const man = ed.abiManifest();
      bootLog('info', 'C++ module: ABI ' + man.abi + ', ' + man.editor + ', ' + man.toolchain + ', RHI ' + man.rhi + ', WebAudio ' + man.webaudio);
      renderer = new FMRenderer.Renderer($('vp'));
      renderer.uploadMeshes(ed.meshes());
      applySavedLayout();
      bindDocking();
      await Store.open();
      buildMenus();
      bindUI();
      bindViewport();
      bindKeys();
      await showPM();
    } catch (e) {
      fatal(e);
    }
  }
  window.addEventListener('error', (e) => { if (ed && !dead) fatal(e.error || e.message); });
  window.addEventListener('unhandledrejection', (e) => { if (!dead) fatal(e.reason); });
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', boot); else boot();
})();
