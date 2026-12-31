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

  let ed = null;           // FMWasm.FMEditor | FMJsEngine
  let renderer = null;     // FMRenderer.Renderer | FMThreeRenderer | FMBabylonRenderer
  let rendererKind = 'fm-rhi';
  let rendererSwitching = false;
  const failedRenderers = new Set();
  let navBound = false;
  let lastFrameErr = '';
  let cmEditor = null;     // CodeMirror 6 wrapper
  let flowEditor = null;   // FMFlowEditor instance
  let editor2D = null;     // Dedicated FM2DEditor Canvas 2D workspace
  let materialEditor = null; // FMMaterialEditor workstation
  let craftHost = null;      // FMCraftHost: built-in Texture Paint / Material Nodes studios
  let craftApps = null;      // FMCraftApps: the real TextureCraft / MaterialCraft apps (Texture Paint / Material Nodes tabs)
  let craftLink = null;      // FMCraftLink: app exports -> FM materials (craft-material-link.js)
  // Materials tab -> real app embedded in #craftappws.
  const CRAFT_TAB_APP = { texturepaint: 'texturecraft', materialnodes: 'materialcraft' };
  let matTab = 'layered';    // Materials sub-tab (view only): layered | texturepaint | materialnodes
  let snap = null;         // last snapshot from engine
  let snapVersion = -1;
  let project = null;      // {id, name} of the open project record
  let running = false;     // editor frame loop active
  let dead = false;        // module trapped -> stop everything
  const ui = {
    collapsed: new Set(), treeFilter: '',
    script: null,          // {kind:'node', id} | {kind:'file', path}
    scriptDirty: false, palette: [], logCount: 0, runFromPM: false,
  };
  const getCodeValue = () => cmEditor ? cmEditor.getValue() : $('code').value;
  const setCodeValue = (s) => { if (cmEditor) cmEditor.setValue(s); $('code').value = s || ''; };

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

  function confirmDialog(title, message, okLabel, danger) {
    return new Promise((resolve) => {
      const d = $('dlg-confirm');
      if (!d) { resolve(true); return; }
      $('confirm-title').textContent = title || 'Confirm Action';
      $('confirm-msg').textContent = message || '';
      const okBtn = $('confirm-ok');
      const cancelBtn = $('confirm-cancel');
      okBtn.textContent = okLabel || 'Confirm';
      okBtn.className = danger ? 'delbtn' : 'primary';
      const done = (val) => {
        if (d.open) d.close();
        cleanup();
        resolve(val);
      };
      const onOk = () => done(true);
      const onCancel = () => done(false);
      const cleanup = () => {
        okBtn.removeEventListener('click', onOk);
        cancelBtn.removeEventListener('click', onCancel);
        d.removeEventListener('cancel', onCancel);
      };
      okBtn.addEventListener('click', onOk);
      cancelBtn.addEventListener('click', onCancel);
      d.addEventListener('cancel', onCancel);
      d.showModal();
      okBtn.focus();
    });
  }

  // ================================================================ PROJECT MANAGER
  let pmSel = null;
  let pmCat = 'all';
  let pmSort = 'recent';

  function pmTemplates() {
    if (ed && typeof ed.templates === 'function') return ed.templates();
    const res = ed && ed.command ? ed.command('project.templates') : null;
    if (res && res.ok && Array.isArray(res.templates)) return res.templates;
    return [
      { id: 'empty_3d', name: 'Empty 3D Scene', category: '3D', description: 'Clean 3D workspace with Main root, SunLight, and MainCamera.', mode: '3d' },
      { id: 'starter_3d', name: '3D Action Starter', category: '3D', description: '3D stage with WorldEnvironment atmospheric sky + bloom, ground, player, and crate.', mode: '3d' },
      { id: 'platformer_2d', name: '2D Game Starter', category: '2D', description: '2D workspace with Camera2D, Player, Ground, and Goal Area2D.', mode: '2d' },
      { id: 'ui_showcase', name: 'UI App / Menu', category: 'UI', description: 'Control UI menu canvas with Panel, Label, Button, Slider, and ProgressBar.', mode: '2d' },
    ];
  }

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
    const filter = $('pm-filter').value;
    const all = await Store.all();
    const tpls = pmTemplates();
    const shown = FMPMHelpers.filterAndSortProjects(all, { filter, category: pmCat, sortMode: pmSort });
    list.replaceChildren();
    if (!shown.length) {
      list.append(h('div', { class: 'empty' }, all.length ? 'No saved project matches your filter.' : 'No projects yet. Click "+ New Project…" or import an .fm file.'));
    }
    for (const p of shown) {
      const cat = FMPMHelpers.templateCategory(p.templateId);
      const icoClass = 'ico' + (cat === '2D' ? ' cat-2d' : cat === 'UI' ? ' cat-ui' : '');
      const starBtn = h('button', {
        type: 'button',
        class: 'pm-star' + (p.starred ? ' on' : ''),
        title: p.starred ? 'Unstar project' : 'Star project',
        'aria-label': (p.starred ? 'Unstar ' : 'Star ') + p.name,
        onclick: guard(async (e) => {
          e.stopPropagation();
          p.starred = !p.starred;
          await Store.put(p);
          await renderPM();
        }),
      }, p.starred ? '★' : '☆');
      list.append(h('div', {
        class: 'proj' + (p.id === pmSel ? ' sel' : ''),
        role: 'option',
        'aria-selected': p.id === pmSel ? 'true' : 'false',
        tabindex: 0,
        onclick: () => { pmSel = p.id; renderPM(); },
        ondblclick: () => openProject(p.id, false),
        onkeydown: (e) => { if (e.key === 'Enter') { e.preventDefault(); openProject(p.id, false); } },
      },
      h('div', { class: icoClass }, cat),
      h('div', { class: 'proj-info' },
        h('div', { class: 'name' }, p.name),
        h('div', { class: 'meta' }, FMPMHelpers.formatProjectMeta(p, tpls))),
      starBtn));
    }
    const has = shown.some((p) => p.id === pmSel);
    for (const id of ['pm-edit', 'pm-run', 'pm-dup', 'pm-rename', 'pm-export-dialog', 'pm-export', 'pm-export-zip', 'pm-remove']) {
      if ($(id)) $(id).disabled = !has;
    }
  }


  // Physics backend <select>s list what the C++ runtime was compiled with
  // (snapshot().physicsBackends: "fm" always, "jolt" when FM_ENABLE_JOLT=1).
  // No hard-coded options, so the UI never offers a backend that does not exist.
  function fillPhysicsSelect(sel, snap, value) {
    if (!sel || !snap || !Array.isArray(snap.physicsBackends)) return;
    const ids = snap.physicsBackends.map((b) => b.id).join(',');
    const known = snap.physicsBackends.some((b) => b.id === value);
    const key = ids + (known ? '' : '|' + value);
    if (sel.dataset.backends !== key) {
      const opts = snap.physicsBackends.map((b) => h('option', { value: b.id, title: b.description }, b.name));
      // A project may ask for a backend this build lacks (e.g. "jolt" with
      // FM_ENABLE_JOLT=0). Show that instead of pretending it is another one.
      if (!known && value) opts.push(h('option', { value, disabled: true }, value + ' (not in this build)'));
      sel.replaceChildren(...opts);
      sel.dataset.backends = key;
    }
    sel.value = value;
  }
  function openNewProjectDialog() {
    return new Promise((resolve) => {
      const dlg = $('dlg-newproj');
      const nameIn = $('np-name');
      const grid = $('np-templates');
      const renSel = $('np-renderer');
      const phySel = $('np-physics');
      const err = $('np-err');
      const tpls = pmTemplates();
      let picked = tpls[1] ? tpls[1].id : tpls[0].id;
      nameIn.value = 'New Game Project';
      renSel.value = ed && ed.isJsFallback ? 'three' : 'fm-rhi';
      const snap0 = ed.snapshot();
      fillPhysicsSelect(phySel, snap0, snap0.physicsBackendDefault);
      err.textContent = '';

      const drawCards = () => {
        grid.replaceChildren();
        for (const t of tpls) {
          grid.append(h('button', {
            type: 'button',
            class: 'tpl-card' + (t.id === picked ? ' on' : ''),
            onclick: () => { picked = t.id; drawCards(); },
          },
          h('div', { class: 'tpl-cat' }, t.category),
          h('div', { class: 'tpl-title' }, t.name),
          h('div', { class: 'tpl-desc' }, t.description)));
        }
      };
      drawCards();

      const done = (res) => { cleanup(); dlg.close(); resolve(res); };
      const submit = () => {
        const name = nameIn.value.trim();
        if (!name) { err.textContent = 'Project name is required.'; nameIn.focus(); return; }
        done({ name, templateId: picked, renderer: renSel.value, physics: phySel.value });
      };
      const cancel = () => done(null);
      const onKey = (e) => { if (e.key === 'Enter') { e.preventDefault(); submit(); } };
      const cleanup = () => {
        $('np-ok').removeEventListener('click', submit);
        $('np-cancel').removeEventListener('click', cancel);
        nameIn.removeEventListener('keydown', onKey);
        dlg.removeEventListener('cancel', cancel);
      };
      $('np-ok').addEventListener('click', submit);
      $('np-cancel').addEventListener('click', cancel);
      nameIn.addEventListener('keydown', onKey);
      dlg.addEventListener('cancel', cancel);
      dlg.showModal();
      nameIn.focus();
      nameIn.select();
    });
  }

  const pmNew = guard(async function () {
    const spec = await openNewProjectDialog();
    if (!spec) return;
    if (ed.projectNewWithTemplate) {
      ed.projectNewWithTemplate(spec.name, spec.templateId, { renderer: spec.renderer, physics: spec.physics });
    } else {
      const made = ed.command('project.new_template', { name: spec.name, templateId: spec.templateId });
      if (!made.ok) { toast('Cannot create project: ' + made.error); return; }
      const phy = ed.command('project.set', { key: 'physics/3d/backend', value: spec.physics });
      if (!phy.ok) toast('Physics backend: ' + phy.error);
    }
    spec.physics = ed.snapshot().project.settings['physics/3d/backend'] || spec.physics;
    const id = newId();
    const rec = {
      id,
      name: spec.name,
      templateId: spec.templateId,
      renderer: spec.renderer,
      physics: spec.physics,
      starred: false,
      modified: Date.now(),
      bytes: ed.projectExport(),
    };
    await Store.put(rec);
    pmSel = id;
    await openProject(id, false);
  });

  const pmImport = guard(async function (file) {
    const bytes = new Uint8Array(await file.arrayBuffer());
    const r = ed.projectImport(bytes);
    if (!r.ok) { toast('Import failed: ' + r.error); return; }
    const s = ed.snapshot();
    const id = newId();
    await Store.put({
      id,
      name: s.project.name || file.name,
      templateId: (s.project.settings && s.project.settings['application/config/template']) || 'empty_3d',
      renderer: (s.project.settings && s.project.settings['rendering/backend']) || 'three',
      physics: (s.project.settings && s.project.settings['physics/3d/backend']) || '',
      starred: false,
      modified: Date.now(),
      bytes,
    });
    pmSel = id;
    await renderPM();
  });

  const openProject = guard(async function (id, run) {
    const rec = await Store.get(id);
    if (!rec) { toast('Project not found.'); return; }
    const r = ed.projectImport(rec.bytes);
    if (!r.ok) { toast('Cannot open "' + rec.name + '": ' + r.error); return; }
    const s = ed.snapshot();
    const tplId = rec.templateId || (s.project.settings && s.project.settings['application/config/template']) || 'empty_3d';
    const tpl = pmTemplates().find((t) => t.id === tplId);
    const renBackend = rec.renderer || (s.project.settings && s.project.settings['rendering/backend']) || (ed.isJsFallback ? 'three' : 'fm-rhi');
    ed.command('project.set', { key: 'rendering/backend', value: renBackend });
    // physics/3d/backend comes from the project file itself (C++ validates it on
    // load). The Project Manager record is only a cache and may hold stale ids
    // ("rapier") written by the old JS engine, so it is not applied.
    if (tpl && tpl.mode && !run) ed.command('mode.' + tpl.mode);

    project = {
      id: rec.id,
      name: rec.name,
      templateId: tplId,
      renderer: renBackend,
      physics: (s.project.settings && s.project.settings['physics/3d/backend']) || '',
      starred: !!rec.starred,
    };
    ui.script = null;
    ui.scriptDirty = false;
    ui.collapsed.clear();
    ui.runFromPM = !!run;
    applySavedLayout();
    $('pane-output').replaceChildren();
    ui.logCount = 0;

    let hasSavedLayout = false;
    try { hasSavedLayout = !!localStorage.getItem(LAYOUT_KEY); } catch (_) { /* ignore */ }
    if (!hasSavedLayout && window.innerHeight > window.innerWidth) {
      ed.command('panel.dock', { dock: 'left', collapsed: false });
      ed.command('panel.dock', { dock: 'right', collapsed: true });
      ed.command('panel.dock', { dock: 'bottom', collapsed: true });
    }

    showEditor();
    refresh(true);
    await switchRenderer(renBackend);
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
  // Persist the project: C++ / Engine produces the .fm bytes, IndexedDB stores them + metadata.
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
    project.renderer = (s.project.settings && s.project.settings['rendering/backend']) || project.renderer || 'three';
    project.physics = (s.project.settings && s.project.settings['physics/3d/backend']) || project.physics || '';
    await Store.put({
      id: project.id,
      name: project.name,
      templateId: project.templateId || (s.project.settings && s.project.settings['application/config/template']) || 'empty_3d',
      renderer: project.renderer,
      physics: project.physics,
      starred: !!project.starred,
      modified: Date.now(),
      bytes,
    });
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
    // Materials linked to exported maps: planes are runtime data, decode them again after a load.
    if (craftLink) craftLink.rehydrate().catch((e) => toast('Material maps: ' + (e && e.message ? e.message : e)));
  }
  function renderAll() {
    renderTop();
    renderTree();
    renderFS();
    renderRight();
    renderScriptWS();
    if (materialEditor && snap && snap.mode === 'materials' && matTab === 'layered') materialEditor.render();
    renderDebugger();
    renderAnimationPanel();
    renderStatus();
    renderLayout();
    if (editor2D && snap && snap.mode === '2d') editor2D.schedule();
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
      ['Add Cube', '', () => addPrimitiveMesh('box', 'Cube')],
      ['Add Sphere', '', () => addPrimitiveMesh('sphere', 'Sphere')],
      ['Add Quad Sphere', '', () => addPrimitiveMesh('quadsphere', 'QuadSphere')],
      ['Add Cylinder', '', () => addPrimitiveMesh('cylinder', 'Cylinder')],
      ['Add Cone', '', () => addPrimitiveMesh('cone', 'Cone')],
      ['Add Pyramid', '', () => addPrimitiveMesh('pyramid', 'Pyramid')],
      ['Add Capsule', '', () => addPrimitiveMesh('capsule', 'Capsule')],
      ['Add Plane', '', () => addPrimitiveMesh('plane', 'Plane')],
      ['Add Torus', '', () => addPrimitiveMesh('torus', 'Torus')],
      null,
      ['Close Scene', '', () => cmd('scene.close')],
    ]],
    ['Project', [
      ['Project Settings…', '', () => openSettings()],
      ['Rename Project…', '', () => renameProject()],
      ['Export Game (Web / Windows / Linux / macOS / Android / iOS)…', 'Ctrl+E', () => openExportGameDialog()],
      ['Export Project (.fm)…', '', () => exportProject()],
      ['Export Web Game (.zip)…', '', () => exportProjectZip()],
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
      ['Panels ▸ Environment', '', () => layoutCmd('panel.toggle', { name: 'environment' })],
      ['Panels ▸ Node', '', () => layoutCmd('panel.toggle', { name: 'node' })],
      ['Panels ▸ History', '', () => layoutCmd('panel.toggle', { name: 'history' })],
      ['Panels ▸ Output', '', () => layoutCmd('panel.toggle', { name: 'output' })],
      ['Panels ▸ Debugger', '', () => layoutCmd('panel.toggle', { name: 'debugger' })],
      ['Panels ▸ Profiler', '', () => layoutCmd('panel.toggle', { name: 'profiler' })],
      ['Panels ▸ Animation', '', () => layoutCmd('panel.toggle', { name: 'animation' })],
      null,
      ['Layout ▸ Default', '', () => layoutCmd('layout.preset', { name: 'default' })],
      ['Layout ▸ Lookdev (3D + Env)', '', () => layoutCmd('layout.preset', { name: 'lookdev' })],
      ['Layout ▸ Wide Viewport', '', () => layoutCmd('layout.preset', { name: 'wide' })],
      ['Layout ▸ Compact Side', '', () => layoutCmd('layout.preset', { name: 'compact' })],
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
    const flow = snap.mode === 'flow';
    const mats = snap.mode === 'materials';
    const is2d = snap.mode === '2d';
    $('vpwrap').hidden = script || flow || mats || is2d;
    $('vp2dwrap').hidden = !is2d;
    $('vptools').hidden = script || flow || mats || is2d || snap.mode === 'game';
    $('scriptws').hidden = !script;
    $('flowws').hidden = !flow;
    if ($('materialws')) $('materialws').hidden = !mats || matTab !== 'layered';
    if ($('matbar')) $('matbar').hidden = !mats;
    // Texture Paint / Material Nodes run the real TextureCraft / MaterialCraft apps inside the editor
    // (the older JS studios in #craftws are no longer shown).
    if ($('craftws')) $('craftws').hidden = true;
    if ($('craftappws')) {
      const app = CRAFT_TAB_APP[matTab];
      $('craftappws').hidden = !mats || !app;
      if (mats && app && craftApps) craftApps.show(app);
    }
    if (flow && flowEditor && !ui.flowShown) requestAnimationFrame(() => flowEditor.render());
    ui.flowShown = flow;
    if (mats && materialEditor && matTab === 'layered') requestAnimationFrame(() => materialEditor.render());
    if (is2d && editor2D) {
      editor2D.setShowGrid(snap.display.grid);
      editor2D.setTool(snap.tool);
      editor2D.setSnap(snap.snap);
      editor2D.schedule();
    }
    if ($('sel-renderer') && snap.project && snap.project.settings['rendering/backend']) {
      const wantBackend = snap.project.settings['rendering/backend'];
      $('sel-renderer').value = failedRenderers.has(wantBackend) ? rendererKind : wantBackend;
      if (wantBackend !== rendererKind && ed.isJsFallback && !rendererSwitching && !failedRenderers.has(wantBackend)) {
        switchRenderer(wantBackend);
      }
    }
    if ($('sel-physics') && snap.project && snap.project.settings['physics/3d/backend']) {
      fillPhysicsSelect($('sel-physics'), snap, snap.project.settings['physics/3d/backend']);
      const active = snap.physicsBackendActive;
      $('sel-physics').title = '3D physics backend' + (active ? ' (running: ' + active + ')' : '');
    }
    for (const b of document.querySelectorAll('[data-qpanel]')) {
      b.classList.toggle('on', shown(b.dataset.qpanel));
    }
    // Always open straight into the 3D/2D workspace without blocking root-node modal cards.
    $('vpempty').hidden = true;
    $('vp-hint').textContent = snap.mode === 'game'
      ? (ps === 'stopped' ? 'Game view — F5/F6 to run' : 'Game running')
      : 'RMB/Drag orbit · Wheel zoom';
  }

  // ---------------------------------------------------------------- scene tree
  const TYPE_ICON = {
    Node: ['tnode', '○'],
    Timer: ['tnode', '⏱'],
    AnimationPlayer: ['tnode', '▶'],
    AnimationTree: ['tnode', '⑂'],
    Tween: ['tnode', '∿'],
    AudioStreamPlayer: ['tnode', '♪'],
    VideoPlayer: ['tnode', '▷'],
    SubViewport: ['tnode', '◫'],
    WorldEnvironment: ['tlight', '◑'],
    DialogueNode: ['tcam', '❝'],
    QuestNode: ['tlight', '★'],
    CombatNode: ['t3d', '⚔'],
    Node3D: ['t3d', '◈'],
    MeshInstance3D: ['t3d', '▣'],
    StaticBody3D: ['tphys', 'S'],
    RigidBody3D: ['tphys', 'R'],
    CharacterBody3D: ['tphys', 'C'],
    Area3D: ['tphys', 'A'],
    CollisionShape3D: ['tphys', '◇'],
    SoftBody3D: ['tphys', '≈'],
    VehicleBody3D: ['tphys', 'V'],
    Joint3D: ['tphys', '⚯'],
    RayCast3D: ['tphys', '↗'],
    Camera3D: ['tcam', '◉'],
    DirectionalLight3D: ['tlight', '☀'],
    PointLight3D: ['tlight', '✦'],
    SpotLight3D: ['tlight', '▲'],
    AudioStreamPlayer3D: ['t2d', '♪'],
    AudioListener3D: ['t2d', '◎'],
    GPUParticles3D: ['tcam', '✳'],
    Terrain3D: ['tphys', '⛰'],
    Decal: ['t3d', '◩'],
    NavigationAgent3D: ['tphys', '➤'],
    Skeleton3D: ['t3d', '☍'],
    Water3D: ['t2d', '〰'],
    Node2D: ['t2d', '◇'],
    Sprite2D: ['t2d', '▤'],
    AnimatedSprite2D: ['t2d', '▦'],
    TileMap2D: ['t2d', '⊞'],
    StaticBody2D: ['tphys', 's'],
    RigidBody2D: ['tphys', 'r'],
    CharacterBody2D: ['tphys', 'c'],
    Area2D: ['tphys', 'a'],
    CollisionShape2D: ['tphys', '□'],
    Joint2D: ['tphys', '⚯'],
    Camera2D: ['tcam', '◎'],
    PointLight2D: ['tlight', '✦'],
    DirectionalLight2D: ['tlight', '☀'],
    LightOccluder2D: ['t2d', '◪'],
    Skeleton2D: ['t2d', '☍'],
    CPUParticles2D: ['tcam', '✳'],
    NavigationAgent2D: ['tphys', '➤'],
    Control: ['tphys', '▭'],
    CanvasLayer: ['tphys', '❐'],
    Panel: ['tphys', '▢'],
    Label: ['tphys', 'T'],
    Button: ['tphys', 'B'],
    CheckBox: ['tphys', '☑'],
    HSlider: ['tphys', '━'],
    LineEdit: ['tphys', 'I'],
    OptionButton: ['tphys', '▾'],
    HScrollBar: ['tphys', '↔'],
  };
  const CAT_ICON = {
    Core: ['tnode', '○'],
    Other: ['tnode', '◈'],
    World: ['tlight', '◐'],
    Net: ['tcam', '⇄'],
    Anim: ['tcam', '▶'],
    Audio: ['t2d', '♪'],
    Gameplay: ['t3d', '⚔'],
    AI: ['tcam', '◎'],
    XR: ['t3d', '◫'],
    '3D': ['t3d', '◈'],
    Physics: ['tphys', '▣'],
    '2D': ['t2d', '◇'],
    UI: ['tphys', '▭'],
  };
  const icon = (type) => {
    let t = TYPE_ICON[type];
    if (!t && snap && snap.nodeTypes) {
      const info = snap.nodeTypes.find((x) => x.type === type);
      if (info && CAT_ICON[info.category]) t = CAT_ICON[info.category];
    }
    if (!t) t = ['tnode', '○'];
    return h('span', { class: 'tico ' + t[0], text: t[1] });
  };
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
        }) : null,
        (n.id === snap.selection && snap.playState === 'stopped') ? h('button', {
          class: 'delbtn', title: 'Delete ' + n.name, text: '🗑',
          onclick: (e) => { e.stopPropagation(); cmd('node.delete', { id: n.id }); },
        }) : null);
      tree.append(row);
    }
    if (!snap.nodes.length) {
      tree.append(h('div', { class: 'dim', style: 'padding:12px 10px;font-size:12px' }, 'No nodes in scene. Tap ＋ above to add a node.'));
    }
    tree.scrollTop = scrollTop;
    const sel = snap.selection !== 0;
    const canEdit = snap.playState === 'stopped';
    $('tree-dup').disabled = !sel || !canEdit;
    $('tree-del').disabled = !sel || !canEdit;
    if ($('qbtn-del-node')) $('qbtn-del-node').disabled = !sel || !canEdit;
    $('tree-add').disabled = !canEdit;
  }
  async function renameNode(id, name) {
    const v = await prompt('Rename Node', 'New name:', name);
    if (v && v !== name) cmd('node.rename', { id, name: v });
  }

  // ---------------------------------------------------------------- create node dialog
  const CREATE_GROUPS = [
    ['All', 'All'],
    ['3D', '3D Nodes'],
    ['2D', '2D (+ UI)'],
    ['Other', 'Other Nodes'],
  ];
  let createSel = null, createMode = 'child', createGroup = 'All', createCat = 'All';
  function renderCreateGroups() {
    const bar = $('create-groups');
    if (!bar) return;
    bar.replaceChildren();
    for (const [id, label] of CREATE_GROUPS) {
      bar.append(h('button', {
        class: id === createGroup ? 'on' : '',
        text: label,
        onclick: () => { createGroup = id; createCat = 'All'; renderCreateGroups(); renderCreateCats(); renderCreateList(); },
      }));
    }
  }
  function renderCreateCats() {
    const bar = $('create-cats');
    if (!bar) return;
    bar.replaceChildren();
    const pool = createGroup === 'All' ? snap.nodeTypes : snap.nodeTypes.filter((t) => (t.group || 'Other') === createGroup);
    const cats = ['All', ...new Set(pool.map((t) => t.category))];
    if (!cats.includes(createCat)) createCat = 'All';
    for (const c of cats) {
      bar.append(h('button', {
        class: c === createCat ? 'on' : '',
        text: c,
        onclick: () => { createCat = c; renderCreateCats(); renderCreateList(); },
      }));
    }
  }
  function openCreate(mode, preset) {
    createMode = mode;
    createSel = preset || null;
    createGroup = snap && snap.mode === '2d' ? '2D' : snap && snap.mode === '3d' ? '3D' : 'All';
    createCat = 'All';
    $('create-search').value = '';
    $('create-err').textContent = '';
    renderCreateGroups();
    renderCreateCats();
    renderCreateList();
    $('dlg-create').showModal();
    $('create-search').focus();
  }
  function renderCreateList() {
    const list = $('create-list');
    const q = $('create-search').value.trim().toLowerCase();
    list.replaceChildren();
    const types = snap.nodeTypes.filter((t) => {
      if (createGroup !== 'All' && (t.group || 'Other') !== createGroup) return false;
      if (createCat !== 'All' && t.category !== createCat) return false;
      return !q ||
        t.type.toLowerCase().includes(q) ||
        (t.category || '').toLowerCase().includes(q) ||
        (t.group || '').toLowerCase().includes(q) ||
        (t.description || '').toLowerCase().includes(q);
    });
    const cnt = $('create-count');
    if (cnt) cnt.textContent = types.length + ' / ' + snap.nodeTypes.length + ' nodes';
    if (!types.some((t) => t.type === createSel)) createSel = types.length ? types[0].type : null;
    const flat = !!(q || createCat !== 'All' || createGroup !== 'All');
    const depth = (t) => { let d = 0; for (let b = t.base; b; b = (snap.nodeTypes.find((x) => x.type === b) || {}).base) ++d; return d; };
    for (const t of types) {
      const grpTag = (t.group === '2D' && t.category === 'UI') ? '2D · UI' : (t.category + ' · ' + (t.group || 'Other'));
      list.append(h('div', {
        class: 'pi' + (t.type === createSel ? ' sel' : ''), style: 'padding-left:' + (8 + (flat ? 0 : depth(t) * 14)) + 'px',
        onclick: () => { createSel = t.type; renderCreateList(); }, ondblclick: () => { createSel = t.type; doCreate(); },
      }, icon(t.type), h('span', { text: t.type }), h('span', { class: 'cat', text: grpTag })));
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
  const MESH_COLORS = {
    box: [0.35, 0.65, 0.92],
    sphere: [0.92, 0.45, 0.38],
    quadsphere: [0.68, 0.50, 0.94],
    cylinder: [0.38, 0.80, 0.62],
    cone: [0.94, 0.72, 0.32],
    pyramid: [0.92, 0.58, 0.28],
    capsule: [0.42, 0.82, 0.88],
    plane: [0.48, 0.56, 0.66],
    torus: [0.45, 0.86, 0.66],
  };
  function addPrimitiveMesh(mesh, label) {
    if (!ed || !snap) return;
    if (snap.mode === '2d' || snap.mode === 'script' || snap.mode === 'flow') cmd('mode.3d');
    const rootId = snap.nodes.length ? snap.nodes[0].id : 0;
    const count = snap.nodes.filter((n) => n.type === 'MeshInstance3D').length;
    const off = (count % 5) * 0.45 - 0.45;
    const r = ed.command('node.create', {
      type: 'MeshInstance3D',
      name: label || mesh,
      parent: rootId,
      mesh,
      position: [Math.round(off * 100) / 100, mesh === 'plane' ? 0.05 : 1.0, 0],
      color: MESH_COLORS[mesh] || [0.62, 0.76, 0.92],
    });
    if (r && r.ok) {
      refresh();
      toast('Added ' + (label || mesh));
    } else if (r && r.error) {
      toast(r.error);
    }
  }

  // ---------------------------------------------------------------- filesystem dock
  function renderFS() {
    const fs = $('fs');
    const st = fs.scrollTop, sl = fs.scrollLeft;
    fs.replaceChildren();
    const entries = snap.files.slice().sort((a, b) => a.path.localeCompare(b.path));
    fs.append(h('div', { class: 'n', style: 'padding-left:6px' }, h('span', { class: 'tico tnode', text: '▾' }), h('span', { text: 'res://' })));
    for (const f of entries) {
      const rel = f.path.slice(6).replace(/\/$/, '');
      const depth = rel.split('/').length;
      const name = rel.split('/').pop();
      const isScene = /\.fm$/.test(f.path);
      const isFlow = /\.flow$/i.test(f.path);
      const isGltf = /\.(glb|gltf)$/i.test(f.path);
      const isText = /\.(fms|txt|md|json|cfg|gd)$/i.test(f.path);
      const main = snap.project.settings['application/run/main_scene'] === f.path;
      fs.append(h('div', {
        class: 'n' + (f.path === snap.selectedFile ? ' sel' : ''), style: 'padding-left:' + (6 + depth * 14) + 'px', title: f.dir ? f.path : f.path + ' · ' + f.type + ' · ' + f.size + ' bytes',
        onclick: () => cmd('fs.select', { path: f.path }),
        ondblclick: () => {
          if (isScene) openScene(f.path);
          else if (isFlow) openFlowFile(f.path);
          else if (isGltf) cmd('node.create', { type: 'MeshInstance3D', name: name.replace(/\.(glb|gltf)$/i, ''), gltfPath: f.path, position: [0, 0, 0] });
          else if (isText) openFileScript(f.path);
        },
      }, h('span', { class: 'tico ' + (f.dir ? 'tlight' : isScene ? 't3d' : isFlow ? 'tcam' : isGltf ? 'tphys' : 'tnode'), text: f.dir ? '▸' : isScene ? '◈' : isFlow ? '☍' : isGltf ? '⬡' : '≡' }),
        h('span', { text: name }), main ? h('span', { class: 'badge', text: 'main' }) : null,
        f.dir ? null : h('span', { class: 'ty', text: f.type })));
    }
    const has = !!snap.selectedFile;
    $('fs-delete').disabled = !has;
    $('fs-rename').disabled = !has;
    fs.scrollTop = st;
    fs.scrollLeft = sl;
  }
  async function openScene(path) {
    if (snap.dirty && !(await confirmDialog('Unsaved Scene', 'The current scene has unsaved changes. Open "' + path + '" anyway?', 'Open'))) return;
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
        // Validate through engine (magic + CRC) by writing then opening.
        r = ed.command('fs.write', { path, base64: b64(bytes) });
      } else if (/\.(fms|txt|md|json|cfg|gd|flow)$/i.test(file.name)) {
        r = ed.command('fs.write', { path, text: new TextDecoder().decode(bytes) });
      } else {
        r = ed.command('fs.write', { path, base64: b64(bytes) });
      }
      if (!r.ok) toast(file.name + ': ' + r.error);
      else if (/\.(glb|gltf)$/i.test(file.name)) {
        ed.command('node.create', { type: 'MeshInstance3D', name: file.name.replace(/\.(glb|gltf)$/i, ''), gltfPath: path, position: [0, 0, 0] });
        toast('Imported glTF model as MeshInstance3D: ' + file.name);
      }
    }
    refresh();
  });

  // ---------------------------------------------------------------- right dock
  // Tabs are C++ layout state: activating one is a command.
  function setRPane(p) { layoutCmd('panel.activate', { name: p }); }
  function renderRight() {
    if (shown('inspector')) renderInspector();
    if (shown('environment')) renderEnvironmentTab();
    if (shown('node')) renderNodeTab();
    if (shown('history')) renderHistory();
  }

  function formatGiMetrics(gi) {
    const g = gi || {};
    return [
      ['Mode', String(g.mode || 'ibl').toUpperCase()],
      ['Bounces', String(g.bounces ?? 2)],
      ['Indirect', Number(g.totalIndirectEnergy ?? 0).toFixed(2) + 'x'],
      ['Gain', '+' + Number(g.bounceGain ?? 0).toFixed(2)],
    ];
  }

  function renderEnvironmentTab(forceRebuild) {
    const box = $('rpane-environment');
    if (!box) return;
    const env = snap.env || snap.environment;
    if (!env) {
      box.replaceChildren(h('div', { class: 'insp dim' }, 'Environment system unavailable.'));
      return;
    }
    const gi = (env && env.gi) || snap.giSummary || {};
    // Keep metrics fresh even while dragging sliders
    const metricsEl = $('env-metrics-box');
    if (metricsEl && !forceRebuild && box.contains(document.activeElement)) {
      metricsEl.replaceChildren(...formatGiMetrics(gi).map(([k, v]) => h('div', null, h('span', { class: 'dim', text: k + ': ' }), h('strong', { text: v }))));
      return;
    }
    const st = box.scrollTop, sl = box.scrollLeft;
    box.replaceChildren();
    const p = h('div', { class: 'insp' });
    box.append(p);
    queueMicrotask(() => { box.scrollTop = st; box.scrollLeft = sl; });

    const editable = snap.playState === 'stopped';
    const setEnv = (patch) => cmd('env.set', patch);
    const applyPreset = (preset) => {
      cmd('env.preset', { preset });
      renderEnvironmentTab(true);
    };

    p.append(
      h('div', { class: 'hdr' },
        h('span', { class: 'tico tlight', text: '◑' }),
        h('span', { class: 'grow', text: 'Environment · Sky & GI' }),
        h('button', {
          text: 'Sync Sun',
          title: 'Sync sun angles & color to scene DirectionalLight3D',
          disabled: !editable,
          onclick: () => { cmd('env.sync_sun'); toast('Synced Environment Sun to DirectionalLight3D'); },
        })
      ),
      h('div', { class: 'env-presets' },
        [
          ['studio', 'Studio Dark'],
          ['clear_day', 'Clear Day'],
          ['sunset', 'Sunset'],
          ['night', 'Night'],
          ['overcast', 'Overcast'],
          ['custom', 'Custom'],
        ].map(([id, lbl]) => h('button', {
          class: env.skyPreset === id ? 'on' : '',
          text: lbl,
          onclick: () => applyPreset(id),
        }))
      )
    );

    const skyChk = h('input', { type: 'checkbox' });
    skyChk.checked = !!env.skyEnabled;
    skyChk.addEventListener('change', () => setEnv({ skyEnabled: skyChk.checked }));
    const colPick = (val, key) => {
      const c = h('input', { type: 'color', value: toHex(val) });
      c.addEventListener('input', () => setEnv({ [key]: fromHex(c.value) }));
      return c;
    };
    const rangeRow = (label, val, min, max, step, key) => {
      const numLbl = h('span', { class: 'mono dim', style: 'min-width:36px;text-align:right;font-size:11px', text: Number(val).toFixed(step < 0.05 ? 3 : 2) });
      const rng = h('input', { type: 'range', class: 'grow', min: String(min), max: String(max), step: String(step), value: String(val) });
      rng.addEventListener('input', () => {
        const v = Number(rng.value);
        numLbl.textContent = v.toFixed(step < 0.05 ? 3 : 2);
        setEnv({ [key]: v });
      });
      return prop(label, h('div', { class: 'row' }, rng, numLbl));
    };

    p.append(
      h('div', { class: 'sect', text: 'Sky Dome & Atmosphere' }),
      prop('Sky Enabled', skyChk),
      prop('Zenith Color', colPick(env.zenithColor, 'zenithColor')),
      prop('Horizon Color', colPick(env.horizonColor, 'horizonColor')),
      prop('Ground Color', colPick(env.groundColor, 'groundColor')),
      rangeRow('Rayleigh', env.rayleigh ?? 1.6, 0.1, 4.0, 0.05, 'rayleigh'),
      rangeRow('Mie Scatter', env.mie ?? 0.008, 0.0, 0.05, 0.002, 'mie'),
      rangeRow('Mie G (Halo)', env.mieG ?? 0.82, 0.1, 0.96, 0.02, 'mieG')
    );

    p.append(
      h('div', { class: 'sect', text: 'Direct Sun Light' }),
      prop('Sun Color', colPick(env.sunColor, 'sunColor')),
      rangeRow('Elevation °', env.sunElevation ?? 28, -20, 90, 1, 'sunElevation'),
      rangeRow('Azimuth °', env.sunAzimuth ?? 145, -180, 180, 2, 'sunAzimuth'),
      rangeRow('Sun Energy', env.sunEnergy ?? 1.6, 0, 5, 0.05, 'sunEnergy')
    );

    const cldChk = h('input', { type: 'checkbox' });
    cldChk.checked = !!env.cloudsEnabled;
    cldChk.addEventListener('change', () => setEnv({ cloudsEnabled: cldChk.checked }));
    p.append(
      h('div', { class: 'sect', text: 'Clouds & Weather' }),
      prop('FBM Clouds', cldChk),
      rangeRow('Coverage', env.cloudCoverage ?? 0.42, 0.05, 0.95, 0.02, 'cloudCoverage'),
      rangeRow('Density', env.cloudDensity ?? 0.65, 0, 1, 0.02, 'cloudDensity'),
      rangeRow('Wind Speed', env.cloudSpeed ?? 1.0, 0, 4, 0.1, 'cloudSpeed')
    );

    const giSel = h('select', null,
      h('option', { value: 'disabled', text: 'Disabled (Flat Ambient)' }),
      h('option', { value: 'ibl', text: 'IBL + Hemisphere Fill' }),
      h('option', { value: 'voxel_gi', text: 'Voxel GI Multi-Bounce' }),
      h('option', { value: 'sdfgi', text: 'SDFGI (Godot Realtime GI)' }),
      h('option', { value: 'path_tracing', text: 'Path Tracing (Bounces + SPP)' })
    );
    giSel.value = env.giMode || 'ibl';
    giSel.addEventListener('change', () => { setEnv({ giMode: giSel.value }); renderEnvironmentTab(true); });

    const denoiserChk = h('input', { type: 'checkbox' });
    denoiserChk.checked = !!env.ptDenoiser;
    denoiserChk.addEventListener('change', () => setEnv({ ptDenoiser: denoiserChk.checked }));

    p.append(
      h('div', { class: 'sect', text: 'Global Illumination & Path Tracing' }),
      prop('GI Solver', giSel),
      rangeRow('Light Bounces', env.giBounces ?? 2, 1, 8, 1, 'giBounces'),
      rangeRow('GI Intensity', env.giIntensity ?? 1.0, 0, 3, 0.05, 'giIntensity'),
      rangeRow('PT Samples/Px', env.ptSamplesPerPixel ?? 4, 1, 16, 1, 'ptSamplesPerPixel'),
      prop('PT Denoiser', denoiserChk),
      h('div', { class: 'row', style: 'margin:4px 0' },
        h('button', {
          class: 'primary grow',
          text: '☀ Bake GI Probes / Bounces',
          onclick: () => { cmd('env.bake_gi'); toast('Baked GI (' + (env.giBounces || 2) + ' bounces · ' + (env.giMode || 'ibl') + ')'); renderEnvironmentTab(true); },
        })
      ),
      h('div', { class: 'env-metrics', id: 'env-metrics-box' },
        formatGiMetrics(gi).map(([k, v]) => h('div', null, h('span', { class: 'dim', text: k + ': ' }), h('strong', { text: v })))
      )
    );

    const tmSel = h('select', null,
      h('option', { value: 'aces', text: 'ACES Filmic' }),
      h('option', { value: 'agx', text: 'AgX' }),
      h('option', { value: 'neutral', text: 'Khronos PBR Neutral' }),
      h('option', { value: 'reinhard', text: 'Reinhard' }),
      h('option', { value: 'linear', text: 'Linear (Raw)' })
    );
    tmSel.value = env.tonemap || 'aces';
    tmSel.addEventListener('change', () => setEnv({ tonemap: tmSel.value }));

    p.append(
      h('div', { class: 'sect', text: 'Tonemap, Fog & Post-Process' }),
      prop('Tonemapper', tmSel),
      rangeRow('Exposure', env.exposure ?? 1.08, 0.2, 3.0, 0.05, 'exposure'),
      rangeRow('Bloom', env.bloomIntensity ?? 0.25, 0, 2.5, 0.05, 'bloomIntensity'),
      rangeRow('Fog Density', env.fogDensity ?? 0, 0, 0.08, 0.002, 'fogDensity'),
      prop('Fog Color', colPick(env.fogColor, 'fogColor')),
      rangeRow('Vignette', env.vignette ?? 0, 0, 1, 0.02, 'vignette')
    );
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
    const st = box.scrollTop, sl = box.scrollLeft;
    box.replaceChildren();
    if (!insp) { box.append(h('div', { class: 'insp dim' }, 'Select a node in the Scene dock (or a file in the FileSystem dock) to edit it.')); return; }
    const p = h('div', { class: 'insp' });
    box.append(p);
    queueMicrotask(() => { box.scrollTop = st; box.scrollLeft = sl; });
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
    p.append(h('div', { class: 'hdr' }, icon(insp.type), h('span', { class: 'grow', text: insp.type }),
      h('span', { class: 'dim', style: 'font-size:11px', text: insp.inherits.slice(1).join(' < ') }),
      editable ? h('button', { class: 'delbtn', title: 'Delete node (Del)', text: '🗑 Delete', onclick: () => cmd('node.delete', { id }) }) : null));
    p.append(prop('Name', nameIn));
    if (has('Node3D') || has('Node2D') || has('Control') || has('CanvasLayer')) {
      const vis = h('input', { type: 'checkbox' });
      vis.checked = insp.visible;
      vis.addEventListener('change', () => set('visible', vis.checked));
      p.append(h('div', { class: 'sect', text: has('Node3D') ? 'Node3D · Transform' : (has('Control') || has('CanvasLayer')) ? insp.type + ' · 2D Transform' : 'Node2D · Transform' }));
      p.append(prop('Position', vecInput(insp.position, (v) => cmd('node.set_transform', { id, position: v }))));
      p.append(prop('Rotation °', vecInput(insp.rotation, (v) => cmd('node.set_transform', { id, rotation: v }))));
      p.append(prop('Scale', vecInput(insp.scale, (v) => cmd('node.set_transform', { id, scale: v }))));
      p.append(prop('Visible', vis));
    }
    const MESH_3D = ['box', 'sphere', 'quadsphere', 'cylinder', 'cone', 'pyramid', 'capsule', 'plane', 'torus'];
    const SHAPE_2D = [['quad', 'Rectangle'], ['triangle', 'Triangle'], ['circle', 'Circle'], ['polygon', 'Hexagon'], ['star', 'Star'], ['diamond', 'Diamond']];
    const COLLIDER_3D = ['box', 'sphere', 'capsule', 'cylinder', 'cone'];
    const COLLIDER_2D = ['rect', 'circle', 'capsule'];
    const meshTypes = ['MeshInstance3D', 'StaticMesh3D', 'MultiMeshInstance3D', 'InstancedFoliage3D', 'Sprite3D', 'AnimatedSprite3D', 'Billboard3D', 'Portal3D', 'SubViewport3D', 'PlanarReflection3D', 'Label3D', 'CSGBox3D', 'CSGSphere3D', 'CSGCylinder3D', 'CSGTorus3D', 'CSGPolygon3D', 'CSGMesh3D', 'StaticBody3D', 'RigidBody3D', 'CharacterBody3D', 'AnimatableBody3D', 'SoftBody3D', 'Cloth3D', 'VehicleBody3D', 'VehicleWheel3D', 'Destructible3D', 'Terrain3D', 'Water3D', 'Decal', 'Sprite2D', 'AnimatedSprite2D'];
    if (meshTypes.some(has)) {
      p.append(h('div', { class: 'sect', text: has('Sprite2D') ? 'Sprite2D · Shape' : 'Mesh' }));
      if (has('Sprite2D')) {
        const sel = h('select', null, SHAPE_2D.map(([v, label]) => h('option', { value: v, text: label })));
        sel.value = insp.mesh || 'quad';
        sel.addEventListener('change', () => set('mesh', sel.value));
        p.append(prop('Shape', sel));
      } else {
        const sel = h('select', null, h('option', { value: '', text: '<empty>' }), MESH_3D.map((m) => h('option', { value: m, text: m })));
        sel.value = insp.mesh;
        sel.addEventListener('change', () => set('mesh', sel.value));
        p.append(prop('Mesh', sel));
        if (Array.isArray(snap.materials) && snap.materials.length) {
          const msel = h('select', null,
            h('option', { value: '', text: '<Default Albedo>' }),
            snap.materials.map((m) => h('option', { value: m.id, text: m.name }))
          );
          msel.value = insp.materialId || '';
          msel.addEventListener('change', () => set('materialId', msel.value));
          p.append(prop('Material', msel));
        }
      }
      const col = h('input', { type: 'color', value: toHex(insp.color) });
      col.addEventListener('change', () => set('color', fromHex(col.value)));
      p.append(prop(has('Sprite2D') ? 'Modulate' : 'Albedo', col));
      if (!has('Sprite2D')) {
        p.append(h('div', { class: 'row', style: 'margin-top:2px' },
          h('button', {
            onclick: () => {
              if (insp.materialId) cmd('mat.select', { id: insp.materialId });
              cmd('mode.materials');
            },
          }, 'Open in Material Maker')));
      }
    }
    if (has('CollisionShape3D') || has('Area3D')) {
      p.append(h('div', { class: 'sect', text: has('CollisionShape3D') ? 'CollisionShape3D' : 'Area3D' }));
      const sel = h('select', null, COLLIDER_3D.map((s) => h('option', { value: s, text: s })));
      sel.value = insp.shape || 'box';
      sel.addEventListener('change', () => set('shape', sel.value));
      p.append(prop('Shape', sel));
    }
    if (has('CollisionShape2D') || has('Area2D')) {
      p.append(h('div', { class: 'sect', text: has('CollisionShape2D') ? 'CollisionShape2D' : 'Area2D' }));
      const sel = h('select', null, COLLIDER_2D.map((s) => h('option', { value: s, text: s })));
      sel.value = insp.shape || 'rect';
      sel.addEventListener('change', () => set('shape', sel.value));
      p.append(prop('Shape', sel));
    }
    if (has('StaticBody3D') || has('RigidBody3D') || has('CharacterBody3D') || has('AnimatableBody3D') || has('VehicleBody3D') || has('SoftBody3D') || has('Cloth3D') || has('Destructible3D') || has('StaticBody2D') || has('RigidBody2D') || has('CharacterBody2D') || has('AnimatableBody2D')) {
      p.append(h('div', { class: 'sect', text: 'Physics' }));
      if (has('RigidBody3D') || has('RigidBody2D') || has('VehicleBody3D') || has('Destructible3D')) p.append(prop('Mass (kg)', numInput(insp.mass, 0.1, (v) => set('mass', v))));
      p.append(prop('Friction', numInput(insp.friction, 0.05, (v) => set('friction', v))));
      p.append(prop('Bounce', numInput(insp.restitution, 0.05, (v) => set('restitution', v))));
    }
    if (has('Camera3D')) {
      p.append(h('div', { class: 'sect', text: 'Camera3D' }));
      p.append(prop('FOV °', numInput(insp.fov, 1, (v) => set('fov', v))));
    }
    if (has('Camera2D')) {
      p.append(h('div', { class: 'sect', text: 'Camera2D' }));
      p.append(prop('Zoom', numInput(insp.zoom ?? 1.0, 0.1, (v) => set('zoom', Math.max(0.1, v)))));
    }
    if (has('DirectionalLight3D') || has('PointLight3D') || has('SpotLight3D') || has('PointLight2D') || has('DirectionalLight2D')) {
      p.append(h('div', { class: 'sect', text: 'Light' }));
      const col = h('input', { type: 'color', value: toHex(insp.color) });
      col.addEventListener('change', () => set('color', fromHex(col.value)));
      p.append(prop('Color', col), prop('Energy', numInput(insp.energy, 0.1, (v) => set('energy', v))));
    }
    if (has('WorldEnvironment') || insp.type === 'ProceduralSkyNode' || insp.type === 'WeatherEnvironment') {
      p.append(h('div', { class: 'sect', text: 'Environment · Sky & Post' }));
      const skySel = h('select', null,
        h('option', { value: 'studio', text: 'Studio Dark (IBL)' }),
        h('option', { value: 'clear_day', text: 'Clear Atmospheric Day' }),
        h('option', { value: 'sunset', text: 'Golden Sunset' }),
        h('option', { value: 'night', text: 'Midnight Sky' }));
      skySel.value = insp.skyPreset || 'studio';
      skySel.addEventListener('change', () => set('skyPreset', skySel.value));
      p.append(
        prop('Sky Preset', skySel),
        prop('Sun Elevation °', numInput(insp.sunElevation ?? 28, 2, (v) => set('sunElevation', Math.max(-20, Math.min(90, v))))),
        prop('Bloom', numInput(insp.bloomIntensity ?? 0.25, 0.05, (v) => set('bloomIntensity', Math.max(0, Math.min(3, v))))),
        prop('Exposure', numInput(insp.exposure ?? 1.08, 0.05, (v) => set('exposure', Math.max(0.2, Math.min(3, v))))),
        prop('Fog Density', numInput(insp.fogDensity ?? 0, 0.002, (v) => set('fogDensity', Math.max(0, Math.min(0.08, v)))))
      );
    }
    if (insp.type === 'Water3D' && insp.water) {
      // C++ OceanFFT (GodotOceanWaves port): every value goes through node.set_property.
      const wa = insp.water, ws = insp.waterStats || {};
      const wset = (k, v) => set('water.' + k, v);
      const wcol = h('input', { type: 'color', value: toHex(insp.color) });
      wcol.addEventListener('change', () => set('color', fromHex(wcol.value)));
      const sim = h('input', { type: 'checkbox' }); sim.checked = !!wa.simulate;
      sim.addEventListener('change', () => wset('simulate', sim.checked));
      p.append(h('div', { class: 'sect', text: 'Ocean · FFT (GodotOceanWaves port)' }));
      p.append(
        prop('Animate in Editor', sim),
        prop('Water Color', wcol),
        prop('Size (m)', numInput(wa.size, 5, (v) => wset('size', v))),
        prop('Mesh Grid', numInput(wa.grid, 16, (v) => wset('grid', Math.round(v)))),
        prop('FFT Resolution', numInput(wa.fftResolution, 0, (v) => wset('fftResolution', Math.round(v)))),
        prop('Wind Speed m/s', numInput(wa.windSpeed, 0.5, (v) => wset('windSpeed', v))),
        prop('Wind Direction °', numInput(wa.windDirection, 5, (v) => wset('windDirection', v))),
        prop('Fetch km', numInput(wa.fetch, 10, (v) => wset('fetch', v))),
        prop('Depth m', numInput(wa.depth, 1, (v) => wset('depth', v))),
        prop('Swell', numInput(wa.swell, 0.05, (v) => wset('swell', v))),
        prop('Spread', numInput(wa.spread, 0.05, (v) => wset('spread', v))),
        prop('Detail', numInput(wa.detail, 0.05, (v) => wset('detail', v))),
        prop('Choppiness', numInput(wa.choppiness, 0.05, (v) => wset('choppiness', v))),
        prop('Whitecap', numInput(wa.whitecap, 0.05, (v) => wset('whitecap', v))),
        prop('Foam Amount', numInput(wa.foamAmount, 0.25, (v) => wset('foamAmount', v))),
        prop('Time Scale', numInput(wa.timeScale, 0.05, (v) => wset('timeScale', v))),
        h('div', { class: 'fluid-stats', text: (ws.vertices || 0) + ' vertices · 3 cascades · ' + (ws.stepMs || 0).toFixed(1) + ' ms/step' }));
    }
    if (insp.type === 'FluidVolume3D' && insp.fluid) {
      // C++ SPHFluid3D (double-density SPH, foam); every value goes through node.set_property.
      const fl = insp.fluid, fs = insp.fluidStats || {};
      const fset = (k, v) => set('fluid.' + k, v);
      const check = (val, k) => { const c = h('input', { type: 'checkbox' }); c.checked = !!val; c.addEventListener('change', () => fset(k, c.checked)); return c; };
      p.append(h('div', { class: 'sect', text: 'Fluid · SPH (SebLague Fluid-Sim port)' }));
      p.append(
        prop('Simulate in Editor', check(fl.simulate, 'simulate')),
        prop('Particles', numInput(fl.particles, 100, (v) => fset('particles', Math.round(v)))),
        prop('Box Size', vecInput(fl.size, (v) => fset('size', v))),
        prop('Smoothing Radius', numInput(fl.smoothingRadius, 0.01, (v) => fset('smoothingRadius', v))),
        prop('Target Density', numInput(fl.targetDensity, 10, (v) => fset('targetDensity', v))),
        prop('Pressure', numInput(fl.pressure, 4, (v) => fset('pressure', v))),
        prop('Near Pressure', numInput(fl.nearPressure, 0.05, (v) => fset('nearPressure', v))),
        prop('Viscosity', numInput(fl.viscosity, 0.0005, (v) => fset('viscosity', v))),
        prop('Gravity', numInput(fl.gravity, 0.5, (v) => fset('gravity', v))),
        prop('Wall Damping', numInput(fl.damping, 0.01, (v) => fset('damping', v))),
        prop('Iterations / Frame', numInput(fl.iterations, 1, (v) => fset('iterations', Math.round(v)))),
        prop('Time Scale', numInput(fl.timeScale, 0.05, (v) => fset('timeScale', v))),
        prop('Particle Scale', numInput(fl.particleScale, 0.05, (v) => fset('particleScale', v))),
        prop('Foam & Spray', check(fl.foam, 'foam')),
        h('div', { class: 'fluid-stats', id: 'fluid-stats', text: (fs.particles || 0) + ' particles · ' + (fs.foam || 0) + ' foam · avg density ' +
          (fs.averageDensity || 0).toFixed(0) + ' · ' + (fs.stepMs || 0).toFixed(1) + ' ms/step' }),
        h('button', { text: 'Reset Simulation', onclick: () => cmd('fluid.reset', { id }) }));
    }
    if (has('Timer')) {
      const os = h('input', { type: 'checkbox' }); os.checked = !!insp.oneShot;
      os.addEventListener('change', () => set('oneShot', os.checked));
      const au = h('input', { type: 'checkbox' }); au.checked = insp.autostart !== false;
      au.addEventListener('change', () => set('autostart', au.checked));
      p.append(h('div', { class: 'sect', text: 'Timer' }));
      p.append(prop('Wait Time (s)', numInput(insp.waitTime ?? 1.0, 0.1, (v) => set('waitTime', Math.max(0.01, v)))));
      p.append(prop('One Shot', os), prop('Autostart', au));
    }
    if (has('CombatNode')) {
      p.append(h('div', { class: 'sect', text: 'CombatNode' }));
      p.append(prop('Health', numInput(insp.health ?? 100, 1, (v) => set('health', v))));
      p.append(prop('Max Health', numInput(insp.maxHealth ?? 100, 1, (v) => set('maxHealth', Math.max(1, v)))));
    }
    if (has('Label') || has('RichTextLabel') || has('FloatingTextUI') || has('Label3D') || has('Button') || has('CheckBox') || has('RadioButton') || has('ToggleSwitch') || has('LineEdit') || has('TextEdit') || has('CodeEdit')) {
      const txtIn = h('input', { type: 'text', value: insp.text || '' });
      txtIn.addEventListener('change', () => set('text', txtIn.value));
      p.append(h('div', { class: 'sect', text: insp.type }));
      p.append(prop('Text', txtIn));
    }
    if (has('HSlider') || has('VSlider') || has('HScrollBar') || has('VScrollBar') || has('SpinBox') || has('ProgressBar') || has('HealthBarUI')) {
      p.append(h('div', { class: 'sect', text: insp.type }));
      p.append(prop('Value', numInput(insp.value ?? 0.5, 0.05, (v) => set('value', v))));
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
    p.append(h('div', { class: 'sect', text: 'FM Flow (blueprint)' }));
    if (insp.flow) {
      p.append(prop('Graph', h('span', { class: 'mono', text: insp.flow })));
      p.append(h('div', { class: 'row' }, h('button', { onclick: () => openFlowFile(insp.flow) }, 'Edit Flow'), h('button', { disabled: !editable, onclick: () => set('flow', '') }, 'Detach')));
    } else {
      p.append(h('div', { class: 'row' }, h('button', { disabled: !editable, onclick: () => { cmd('mode.flow'); toast('Build the graph, then press “Attach to node”'); } }, 'Attach Flow…')));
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

  let sigFilter = '';
  const sigCollapsed = new Set();
  function renderNodeTab() {
    const box = $('rpane-node');
    const st = box.scrollTop, sl = box.scrollLeft;
    box.replaceChildren();
    const insp = snap.inspector;
    if (!insp || insp.kind !== 'node') { box.append(h('div', { class: 'insp dim' }, 'Select a node to see its signals and groups.')); return; }
    const editable = snap.playState === 'stopped';
    const p = h('div', { class: 'insp' });
    box.append(p);
    queueMicrotask(() => { box.scrollTop = st; box.scrollLeft = sl; });
    p.append(h('div', { class: 'sect', text: 'Signals (' + insp.signals.length + ')' }));
    const sSearch = h('input', { type: 'text', placeholder: 'Filter signals…', value: sigFilter, style: 'width:100%;margin-bottom:6px' });
    sSearch.addEventListener('input', () => { sigFilter = sSearch.value; renderNodeTab(); const el = box.querySelector('input'); if (el) { el.focus({ preventScroll: true }); el.setSelectionRange(sigFilter.length, sigFilter.length); } });
    p.append(sSearch);
    const q = sigFilter.trim().toLowerCase();
    const groups = (insp.signalGroups && insp.signalGroups.length)
      ? insp.signalGroups
      : [{ source: insp.type, category: 'Signals', group: 'Other', signals: insp.signals }];
    for (const grp of groups.slice().reverse()) {
      const list = grp.signals.filter((s) => !q || s.toLowerCase().includes(q) || grp.source.toLowerCase().includes(q) || (grp.category || '').toLowerCase().includes(q));
      if (!list.length) continue;
      const gKey = grp.source;
      const isClosed = !q && sigCollapsed.has(gKey);
      const body = h('div', { class: 'sig-grp-b' });
      if (!isClosed) {
        for (const s of list) {
          const conns = insp.connections.filter((c) => c.signal === s);
          body.append(h('div', { class: 'sig' }, h('div', { class: 'row' }, h('span', { class: 'grow mono', text: s + '()' }),
            h('button', { class: 'icon', title: 'Emit test signal', onclick: () => { cmd('node.emit_signal', { id: insp.id, signal: s }); toast('Emitted ' + s + '()'); } }, '⚡'),
            h('button', { class: 'icon', disabled: !editable, title: 'Connect…', onclick: () => openConnect(insp, s) }, '⇢'))));
          for (const c of conns) {
            body.append(h('div', { class: 'conn' }, h('span', { class: 'grow mono', text: '→ ' + c.targetName + ' :: ' + c.method + '()' }),
              h('button', { class: 'icon', disabled: !editable, title: 'Disconnect', onclick: () => cmd('node.disconnect', { id: insp.id, signal: c.signal, target: c.target, method: c.method }) }, '✕')));
          }
        }
      }
      const hdr = h('div', {
        class: 'sig-grp-h',
        onclick: () => { sigCollapsed.has(gKey) ? sigCollapsed.delete(gKey) : sigCollapsed.add(gKey); renderNodeTab(); },
      }, h('span', { text: isClosed ? '▸' : '▾' }), icon(grp.source), h('span', { text: grp.source }), h('span', { class: 'cat', text: grp.category + ' · ' + list.length }));
      p.append(h('div', { class: 'sig-grp' }, hdr, isClosed ? null : body));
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
    const st = box.scrollTop;
    box.replaceChildren();
    const undo = snap.history.undo, redo = snap.history.redo;
    const total = undo.length + redo.length;
    const go = (i) => { if (i !== undo.length) cmd('edit.history_goto', { index: i }); };
    box.append(h('div', { class: 'h' + (undo.length === 0 ? ' cur' : ''), onclick: () => go(0) }, '[Scene loaded]'));
    undo.forEach((label, i) => box.append(h('div', { class: 'h' + (i === undo.length - 1 ? ' cur' : ''), onclick: () => go(i + 1), text: label })));
    // redo labels are oldest-first from the C++ side: the next redo is the last one.
    redo.slice().reverse().forEach((label, k) => box.append(h('div', { class: 'h redo', onclick: () => go(undo.length + k + 1), text: label })));
    if (!total) box.append(h('div', { class: 'insp dim' }, 'No actions yet.'));
    box.scrollTop = st;
  }

  // ---------------------------------------------------------------- script workspace
  async function openNodeScript(id) {
    if (!(await confirmDropScript())) return;
    ui.script = { kind: 'node', id };
    ui.scriptDirty = false;
    loadScriptText();
    if (snap.selection !== id) ed.command('node.select', { id });
    cmd('mode.script');
  }
  async function openFileScript(path) {
    if (!(await confirmDropScript())) return;
    ui.script = { kind: 'file', path };
    ui.scriptDirty = false;
    loadScriptText();
    cmd('mode.script');
  }
  async function confirmDropScript() {
    return !ui.scriptDirty || await confirmDialog('Unsaved Script', 'Discard unapplied script changes?', 'Discard', true);
  }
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
    setCodeValue(src || '');
    updateGutter([]);
    checkScript();
  }
  function renderScriptWS() {
    if (snap.mode !== 'script') return;
    const list = $('scriptlist');
    const st = list.scrollTop, sl = list.scrollLeft;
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
    list.scrollTop = st;
    list.scrollLeft = sl;
    if (!ui.script && snap.inspector && snap.inspector.kind === 'node' && snap.inspector.script) {
      ui.script = { kind: 'node', id: snap.inspector.id };
      loadScriptText();
    }
    let label = 'New FM Script (tap "+ New" or start typing)';
    if (ui.script && ui.script.kind === 'node') {
      const n = snap.nodes.find((x) => x.id === ui.script.id);
      label = n ? n.name + ' (' + n.type + ')' + (ui.scriptDirty ? ' (*)' : '') : 'node was deleted';
      if (!n) ui.script = null;
    } else if (ui.script) label = ui.script.path + (ui.scriptDirty ? ' (*)' : '');
    $('script-target').textContent = label;
    // Never lock the editor read-only so users (especially on mobile) can always tap and type immediately.
    $('code').disabled = false;
    if (cmEditor) cmEditor.setReadOnly(false);
    $('script-apply').disabled = snap.playState !== 'stopped';
  }
  function ensureActiveScript() {
    if (ui.script) return true;
    const selId = snap && snap.selection;
    if (selId) {
      ui.script = { kind: 'node', id: selId };
    } else {
      const path = 'res://scripts/main.fms';
      cmd('fs.write', { path, text: getCodeValue() || '' });
      ui.script = { kind: 'file', path };
    }
    ui.scriptDirty = true;
    renderScriptWS();
    return true;
  }
  async function createNewScript() {
    if (!(await confirmDropScript())) return;
    const selId = snap && snap.selection;
    if (selId) {
      ui.script = { kind: 'node', id: selId };
      ui.scriptDirty = true;
      const starter = 'when ready\n  say "Ready!"\nend\n';
      setCodeValue(starter);
      renderScriptWS();
      checkScript();
      if (cmEditor) cmEditor.focus(); else $('code').focus();
      return;
    }
    const path = 'res://scripts/script_' + (Date.now() % 10000) + '.fms';
    const starter = 'when ready\n  say "Ready!"\nend\n';
    const r = cmd('fs.write', { path, text: starter });
    if (r && r.ok) await openFileScript(path);
    if (cmEditor) cmEditor.focus(); else $('code').focus();
  }
  function jumpToScriptLine(lineNo) {
    if (cmEditor && cmEditor.goToLine) { cmEditor.goToLine(lineNo); return; }
    const ta = $('code');
    const lines = ta.value.split('\n');
    const idx = Math.max(0, Math.min(lines.length - 1, (lineNo || 1) - 1));
    let pos = 0;
    for (let i = 0; i < idx; i++) pos += lines[i].length + 1;
    ta.focus();
    ta.setSelectionRange(pos, pos + lines[idx].length);
  }
  function updateGutter(errors) {
    if (cmEditor) { cmEditor.setErrors(errors); return; }
    const lines = $('code').value.split('\n').length;
    const bad = new Set(errors.filter((e) => e.severity !== 'warning').map((e) => e.line));
    const warn = new Set(errors.filter((e) => e.severity === 'warning').map((e) => e.line));
    const g = $('gutter');
    g.replaceChildren();
    for (let i = 1; i <= lines; ++i) {
      g.append(h('div', { class: bad.has(i) ? 'bad' : warn.has(i) ? 'warn' : null, text: String(i) }));
    }
    g.scrollTop = $('code').scrollTop;
  }
  let checkTimer = 0;
  let dbgSession = null;
  let dbgIndex = -1;
  function stopDebugger() {
    dbgSession = null;
    dbgIndex = -1;
    if (cmEditor && cmEditor.setDebugLine) cmEditor.setDebugLine(0);
    if ($('script-step')) $('script-step').hidden = true;
    if ($('script-stopdbg')) $('script-stopdbg').hidden = true;
  }
  function renderDebugState() {
    const box = $('scripterrs');
    if (!dbgSession) return;
    box.replaceChildren();
    if (dbgSession.runtimeError) {
      const re = dbgSession.runtimeError;
      box.append(h('div', { class: 'err', text: `RUNTIME ERROR line ${re.line}: ${re.message}`, onclick: () => jumpToScriptLine(re.line) }));
    }
    const step = dbgSession.trace[dbgIndex];
    if (step) {
      if (cmEditor && cmEditor.setDebugLine) cmEditor.setDebugLine(step.line);
      const varsTxt = Object.entries(step.locals || {}).concat(Object.entries(step.globals || {}))
        .map(([k, v]) => `${k}=${JSON.stringify(v)}`).join(', ');
      box.append(h('div', {
        class: 'dbg',
        text: `Step ${dbgIndex + 1}/${dbgSession.trace.length} · line ${step.line} · fn: ${step.fn}` +
          (step.hitBP ? ' [BREAKPOINT]' : '') +
          `\nStack: ${(step.stack || []).join(' → ')}` +
          `\nVars: ${varsTxt || '(none)'}` +
          (dbgSession.output.length ? `\nOutput: ${dbgSession.output.join(' | ')}` : ''),
      }));
    } else if (dbgSession.output.length) {
      box.append(h('div', { class: 'dbg', text: 'Output: ' + dbgSession.output.join(' | ') }));
    } else {
      box.append(h('div', { class: 'ok', text: 'Debug finished (0 steps).' }));
    }
  }
  function runScriptDebug() {
    const src = getCodeValue();
    if (!src.trim()) { toast('Write some FM Script first'); return; }
    const bps = (cmEditor && cmEditor.getBreakpoints) ? cmEditor.getBreakpoints() : [];
    const r = ed.command('script.debug', { source: src, breakpoints: bps });
    const box = $('scripterrs');
    if (!r || !r.ok) {
      stopDebugger();
      const diags = [...(r && r.errors ? r.errors : []), ...(r && r.warnings ? r.warnings : [])];
      updateGutter(diags);
      box.replaceChildren();
      if (r && r.errors) for (const e of r.errors) box.append(h('div', { class: 'err', text: `line ${e.line}:${e.col || 1} ERROR: ${e.message}`, onclick: () => jumpToScriptLine(e.line) }));
      if (r && r.runtimeError) box.append(h('div', { class: 'err', text: `line ${r.runtimeError.line} RUNTIME: ${r.runtimeError.message}`, onclick: () => jumpToScriptLine(r.runtimeError.line) }));
      return;
    }
    dbgSession = r;
    const bpIdx = r.trace.findIndex((s) => s.hitBP);
    dbgIndex = r.trace.length ? (bpIdx >= 0 ? bpIdx : 0) : -1;
    if ($('script-step')) $('script-step').hidden = r.trace.length <= 1;
    if ($('script-stopdbg')) $('script-stopdbg').hidden = false;
    updateGutter([...(r.errors || []), ...(r.warnings || [])]);
    renderDebugState();
  }
  function stepDebugger() {
    if (!dbgSession || !dbgSession.trace.length) return;
    if (dbgIndex < dbgSession.trace.length - 1) dbgIndex++;
    else dbgIndex = 0;
    renderDebugState();
  }
  const checkScript = guard(function () {
    const src = getCodeValue();
    const box = $('scripterrs');
    if (!src.trim()) { box.replaceChildren(); updateGutter([]); return; }
    pumpLog();
    const r = ed.command('script.compile', { source: src });
    ed.drainLog();
    box.replaceChildren();
    if (!r.ok) { box.append(h('div', { class: 'err', text: r.error })); return; }
    const errs = r.errors || [];
    const warns = r.warnings || [];
    if (!errs.length && !warns.length) {
      box.append(h('div', { class: 'ok', text: 'OK · 0 errors, 0 warnings · functions: ' + ((r.functions || []).join(', ') || '(none)') }));
    }
    for (const e of errs) {
      box.append(h('div', { class: 'err', text: `line ${e.line}:${e.col || 1} ERROR: ${e.message}`, onclick: () => jumpToScriptLine(e.line) }));
    }
    for (const w of warns) {
      box.append(h('div', { class: 'warn', text: `line ${w.line}:${w.col || 1} WARN: ${w.message}`, onclick: () => jumpToScriptLine(w.line) }));
    }
    updateGutter([...errs, ...warns]);
  });
  function applyScript() {
    ensureActiveScript();
    const src = getCodeValue();
    const r = ui.script.kind === 'node'
      ? cmd('node.set_property', { id: ui.script.id, key: 'script', value: src })
      : cmd('script.save_file', { path: ui.script.path, source: src });
    if (r && r.ok) { ui.scriptDirty = false; renderScriptWS(); checkScript(); }
  }
  function openFlowFile(path) {
    cmd('mode.flow');
    if (flowEditor) flowEditor.load(path);
  }
  function renderAnimationPanel() {
    if (!snap || !shown('animation')) return;
    const clips = snap.animClips || [];
    const ap = snap.animPreview || { clipIndex: 0, time: 0, playing: false };
    const sel = $('anim-clip');
    sel.replaceChildren(...clips.map((c, i) => h('option', { value: String(i), text: c.name + ' (' + c.length + 's)' })));
    sel.value = String(ap.clipIndex || 0);
    const clip = clips[ap.clipIndex || 0];
    $('anim-scrub').max = String(clip ? clip.length : 4);
    $('anim-scrub').value = String(ap.time || 0);
    $('anim-time').textContent = (ap.time || 0).toFixed(2) + 's';
    $('anim-play').textContent = ap.playing ? '❚❚ Pause' : '▶ Play';
    const pane = $('pane-animation');
    pane.replaceChildren();
    if (!clip || !clip.tracks.length) {
      pane.append(h('div', { class: 'dim', text: 'Select a node, scrub time, and click "◆ Key Transform" to record animation keyframes.' }));
      return;
    }
    for (const tr of clip.tracks) {
      pane.append(h('div', { class: 'row', style: 'padding:2px 0;border-bottom:1px solid #ffffff0d' },
        h('span', { class: 'mono', style: 'min-width:180px', text: tr.nodeName + '.' + tr.prop }),
        h('span', { class: 'dim', text: tr.keys.map((k) => '◆ ' + k.t.toFixed(2) + 's').join('  ') })));
    }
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
      const isNarrow = window.innerWidth <= 820 || window.innerHeight > window.innerWidth;
      const ztabsEl = z.querySelector('.ztabs');
      const tabSig = (geo.collapsed ? 'C' : 'O') + ':' + (isNarrow ? 'N' : 'W') + ':' +
        panels.map((p) => p.name + (p.active ? '*' : '') + '|' + p.display).join(',');
      if (ztabsEl.dataset.sig !== tabSig) {
        const zsl = ztabsEl.scrollLeft;
        const tabs = panels.map((p) => h('div', {
          class: 'tab' + (p.active && !geo.collapsed ? ' on' : ''), draggable: 'true', dataset: { name: p.name },
          title: geo.collapsed ? 'Tap to expand ' + p.display : 'Drag to another dock, or onto the viewport to float it',
          onclick: () => {
            if (geo.collapsed || !p.active) layoutCmd('panel.activate', { name: p.name });
            else if (isNarrow && zone !== 'float') layoutCmd('panel.dock', { dock: zone, collapsed: true });
          },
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
        ztabsEl.replaceChildren(...tabs, h('div', { class: 'zgrow' }), ...btns);
        ztabsEl.dataset.sig = tabSig;
        ztabsEl.scrollLeft = zsl;
      }
      const body = z.querySelector('.zbody');
      for (const p of panels) {
        const sec = panelSection(p.name);
        if (!sec) continue;
        if (sec.parentNode !== body) body.append(sec);
        const wantHidden = !p.active;
        if (sec.hidden !== wantHidden) sec.hidden = wantHidden;
      }
      for (const sec of [...body.children]) if (!panels.some((p) => p.name === sec.dataset.panel)) store.append(sec);
      const wantZHidden = panels.length === 0;
      if (z.hidden !== wantZHidden) z.hidden = wantZHidden;
      z.classList.toggle('collapsed', !!geo.collapsed);
      const size = Math.max(MIN_SIZE, geo.size || DEFAULT_SIZE[zone]);
      if (zone === 'bottom') {
        const wantH = geo.collapsed ? '' : size + 'px';
        if (z.style.width !== '') z.style.width = '';
        if (z.style.height !== wantH) z.style.height = wantH;
      } else {
        const wantW = geo.collapsed ? '' : size + 'px';
        if (z.style.height !== '') z.style.height = '';
        if (z.style.width !== wantW) z.style.width = wantW;
      }
      const sp = document.querySelector('.splitter[data-zone="' + zone + '"]');
      if (sp) {
        const wantSpHidden = z.hidden || !!geo.collapsed;
        if (sp.hidden !== wantSpHidden) sp.hidden = wantSpHidden;
      }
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
  // ---------------------------------------------------------------- game export
  // The game player (player.html, js/player.js) + the C++ engine (wasm/fm_engine.js), listed in
  // player-files.json, fetched from this editor's own origin.
  async function loadPlayerFiles() {
    const get = async (path) => {
      let r;
      try { r = await fetch(path, { cache: 'no-cache' }); } catch (e) { throw new Error('cannot fetch ' + path + ': ' + (e && e.message ? e.message : e)); }
      if (!r.ok) throw new Error(path + ' returned HTTP ' + r.status);
      return new Uint8Array(await r.arrayBuffer());
    };
    const list = JSON.parse(new TextDecoder().decode(await get('player-files.json')));
    if (list.format !== 'fm-player-files-1' || !Array.isArray(list.files)) throw new Error('player-files.json: unknown format');
    const files = {};
    for (const f of list.files) files[f] = await get(f);
    return { entry: await get(list.entry), files };
  }
  function exportMeta() {
    const s = ed.snapshot();
    return { name: s.project.name || (project && project.name) || 'FM Game', bytes: ed.projectExport() };
  }
  // Web / HTML5: a zip with index.html at the root (itch.io, any static host).
  async function buildWebGameZip(meta, opts) {
    const player = await loadPlayerFiles();
    const files = FMPMHelpers.buildGameBundleFiles(Object.assign({ name: meta.name, fmBytes: meta.bytes, player }, opts || {}));
    return FMPMHelpers.createStoredZip(files);
  }
  const exportProjectZip = async function (recOverride) {
    try {
      const meta = recOverride && recOverride.bytes ? { name: recOverride.name || 'FM Game', bytes: recOverride.bytes } : guard(exportMeta)();
      if (!meta) return;
      const zip = await buildWebGameZip(meta);
      download(zip, safeFile(meta.name) + '_web.zip');
      toast('Exported ' + meta.name + ' (Web / HTML5, ' + (zip.length / 1048576).toFixed(1) + ' MB)');
    } catch (e) {
      toast('Web export failed: ' + (e && e.message ? e.message : e));
    }
  };

  function openExportGameDialog() {
    const dlg = $('dlg-export-game');
    const grid = $('export-platforms-grid');
    const nameIn = $('export-game-name'), idIn = $('export-app-id'), verIn = $('export-version');
    const resSel = $('export-resolution'), oriSel = $('export-orientation'), buildChk = $('export-build');
    const iosSel = $('export-ios-sdk'), teamIn = $('export-ios-team');
    const hint = $('export-platform-hint'), err = $('export-err'), log = $('export-log'), startBtn = $('export-start-btn');
    const s = ed.snapshot();
    const desktop = window.FMDesktop;
    let picked = 'web', busy = false, nativeInfo = null;
    nameIn.value = s.project.name || 'FM Game';
    idIn.value = FMPMHelpers.defaultAppId(nameIn.value);
    err.textContent = '';
    log.textContent = '';
    log.hidden = true;

    const availability = (p) => {
      if (!p.native) return { ok: true };
      if (!desktop) return { ok: false, reason: 'Native ' + p.name + ' export runs in the FM Engine desktop app (fm_editor from the FM Engine suite): it ships the player templates and drives the platform build tools. Here in the browser you can export Web / HTML5.' };
      const n = nativeInfo && nativeInfo.platforms && nativeInfo.platforms.find((x) => x.id === p.id);
      if (nativeInfo && n && !n.available) return { ok: false, reason: n.reason };
      return { ok: true };
    };
    const draw = () => {
      grid.replaceChildren();
      for (const p of FMPMHelpers.EXPORT_PLATFORMS) {
        const av = availability(p);
        grid.append(h('button', {
          type: 'button', 'data-platform': p.id,
          class: 'tpl-card' + (p.id === picked ? ' on' : '') + (av.ok ? '' : ' dim'),
          onclick: () => { if (!busy) { picked = p.id; draw(); } },
        }, h('div', { class: 'tpl-cat' }, p.icon + ' ' + (p.native ? 'native' : 'browser')), h('div', { class: 'tpl-title' }, p.name), h('div', { class: 'tpl-desc' }, p.desc)));
      }
      const p = FMPMHelpers.EXPORT_PLATFORMS.find((x) => x.id === picked);
      const av = availability(p);
      const mobile = picked === 'android' || picked === 'ios';
      $('export-mobile-row').hidden = !mobile;
      $('export-ios-row').hidden = picked !== 'ios';
      $('export-desktop-row').hidden = mobile;
      hint.textContent = av.ok ? (p.native && nativeInfo ? 'Output: ' + nativeInfo.outDir : p.desc) : av.reason;
      startBtn.disabled = busy || !av.ok;
      startBtn.textContent = picked === 'web' ? 'Export Web Game (.zip)' : 'Export ' + p.name;
    };
    draw();
    if (desktop) {
      desktop.exportInfo().then((info) => { if (info && info.ok) { nativeInfo = info; draw(); } });
    }

    const close = () => { if (!busy) { cleanup(); dlg.close(); } };
    const start = async () => {
      err.textContent = '';
      const appId = idIn.value.trim(), name = nameIn.value.trim();
      if (!name) { err.textContent = 'The game title is required.'; return; }
      if (!FMPMHelpers.validAppId(appId)) { err.textContent = 'Package ID must be reverse-DNS, e.g. com.studio.game (letters, digits, _).'; return; }
      const [width, height] = resSel.value.split('x').map(Number);
      const meta = guard(exportMeta)();
      if (!meta) return;
      const opts = { name, appId, version: verIn.value.trim() || '1.0.0', width, height, orientation: oriSel.value };
      busy = true; draw();
      log.hidden = false;
      log.textContent = 'Exporting ' + name + ' for ' + picked + '…\n';
      try {
        if (picked === 'web') {
          const zip = await buildWebGameZip(meta, opts);
          download(zip, safeFile(name) + '_web.zip');
          log.textContent += 'Done: ' + safeFile(name) + '_web.zip (' + (zip.length / 1048576).toFixed(1) + ' MB). Upload it to itch.io or any static web host.\n';
        } else {
          const res = await desktop.exportGame(Object.assign({ platform: picked, bytes: meta.bytes, build: buildChk.checked, iosSdk: iosSel.value, iosTeam: teamIn.value.trim() }, opts),
            (step) => { log.textContent += step + '\n'; log.scrollTop = log.scrollHeight; });
          if (!res || !res.ok) {
            err.textContent = 'Export failed: ' + (res ? res.error : 'no result');
            if (res && res.artifact) log.textContent += 'Project written to ' + res.artifact + '\n';
          } else {
            log.textContent += 'Done: ' + res.artifact + '\n' + (res.notes || []).map((n) => '• ' + n).join('\n') + '\n';
            toast('Exported ' + name + ' → ' + res.artifact);
          }
        }
      } catch (e) {
        err.textContent = 'Export failed: ' + (e && e.message ? e.message : e);
      } finally {
        busy = false; draw();
      }
    };
    const onName = () => { idIn.value = FMPMHelpers.defaultAppId(nameIn.value); };
    const cleanup = () => {
      startBtn.removeEventListener('click', start);
      $('export-cancel').removeEventListener('click', close);
      nameIn.removeEventListener('input', onName);
      dlg.removeEventListener('cancel', onCancel);
    };
    const onCancel = (e) => { if (busy) e.preventDefault(); else cleanup(); };
    startBtn.addEventListener('click', start);
    $('export-cancel').addEventListener('click', close);
    nameIn.addEventListener('input', onName);
    dlg.addEventListener('cancel', onCancel);
    dlg.showModal();
  }
  async function quitToPM() {
    if (snap && snap.playState !== 'stopped') { ed.command('game.stop'); refresh(); }
    if (snap && snap.dirty) {
      const save = await confirmDialog('Save Changes?', 'Save changes to the project before closing?\nCancel discards unsaved scene edits.', 'Save & Exit');
      if (!save) { await showPM(); return; }
      const ok = await saveProject();
      if (!ok) return;
    } else if (project) {
      await saveProject();
    }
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
  let lastFluidStats = 0;
  function frame(now) {
    if (!running || dead) return;
    try {
      const dt = Math.min(0.1, Math.max(0, (now - lastT) / 1000));
      lastT = now;
      ed.tick(dt);
      fpsAcc += dt; fpsN++;
      if (snap && snap.mode !== 'script' && snap.mode !== 'flow' && snap.mode !== 'materials' && snap.mode !== '2d' && renderer && !rendererSwitching) {
        const { w, h: hh } = renderer.fit();
        const f = ed.render(w, hh);
        const rs = ed.getRenderScene ? ed.getRenderScene() : null;
        if ((rendererKind === 'three' || rendererKind === 'babylon') && rs && renderer.drawScene) {
          renderer.drawScene(rs);
        } else if (renderer.draw) {
          // The C++ editor has no JS scene mirror: draws carry their material slot, the
          // material list + environment come from the latest C++ snapshot.
          renderer.draw(f, rs || (snap ? { materials: snap.materials || [], env: snap.env || snap.environment || null } : null));
        }
        drawNavGizmo(f.camera);
        if (fpsAcc > 0.5) {
          const toolLbl = snap.mode === 'game' ? '' : ' · ' + String(snap.tool || 'move').toUpperCase();
          $('vpinfo').textContent = (snap.mode === 'game' ? 'Game' : snap.camera.ortho ? 'Orthogonal' : 'Perspective') +
            toolLbl + ' · ' + (renderer.stats.backend || 'RHI WebGL2') +
            ' · ' + (fpsN / fpsAcc).toFixed(0) + ' FPS · ' + renderer.stats.draws + ' meshes';
          fpsAcc = 0; fpsN = 0;
        }
      }
      if (now - lastFluidStats > 500) {
        lastFluidStats = now;
        const fsEl = document.getElementById('fluid-stats');
        if (fsEl && snap && snap.inspector && snap.inspector.type === 'FluidVolume3D') {
          const st = ed.command('fluid.stats', { id: snap.inspector.id });
          fsEl.textContent = st.ok
            ? st.particles + ' particles · ' + st.foam + ' foam · avg density ' + st.averageDensity.toFixed(0) + ' · ' + st.stepMs.toFixed(1) + ' ms/step'
            : st.error;
        }
      }
      if (now - lastLog > 100) { pumpLog(); lastLog = now; }
      // Running games change state every frame; throttle panel refreshes.
      const playing = snap && (snap.playState === 'playing' || (snap.animPreview && snap.animPreview.playing));
      if (!playing || now - lastSnap > 200) { refresh(); lastSnap = now; }
    } catch (e) {
      const msg = (e && e.message) ? e.message : String(e);
      if (msg !== lastFrameErr) {
        lastFrameErr = msg;
        console.error('[fm-frame]', e);
        toast('Viewport error: ' + msg);
        const out = $('pane-output');
        if (out) out.append(h('div', { class: 'l error' }, h('span', { class: 'src', text: '[viewport] ' }), msg));
      }
    }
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
    const activePointers = new Map();
    let pinchPrev = null;
    let multiTouchActive = false;
    let singleStart = null;
    let singleMoved = false;
    let prevSingle = null;

    const getPinch = () => {
      const arr = Array.from(activePointers.values());
      const a = arr[0], b = arr[1];
      return {
        dist: Math.max(1, Math.hypot(b.x - a.x, b.y - a.y)),
        midX: (a.x + b.x) * 0.5,
        midY: (a.y + b.y) * 0.5,
      };
    };
    const getDpr = () => {
      const r = vp.getBoundingClientRect();
      return vp.width / Math.max(1, r.width);
    };

    let gizmoOwnsPointer = false;
    vp.addEventListener('contextmenu', (e) => e.preventDefault());
    vp.addEventListener('pointerdown', guard((e) => {
      vp.focus({ preventScroll: true });
      // If a 3D gizmo handle is under this pointer/touch, let TransformControls/GizmoManager own the drag completely.
      if (e.button === 0 && renderer && ((renderer.isGizmoDragging && renderer.isGizmoDragging()) || (renderer.isGizmoHit && renderer.isGizmoHit(e.clientX, e.clientY)))) {
        gizmoOwnsPointer = true;
        activePointers.clear();
        singleStart = null;
        singleMoved = false;
        pinchPrev = null;
        return;
      }
      gizmoOwnsPointer = false;
      try { vp.setPointerCapture(e.pointerId); } catch (_) { /* ignore */ }
      const [x, y] = vpCoords(e);
      activePointers.set(e.pointerId, { x, y });

      if (activePointers.size === 2) {
        multiTouchActive = true;
        singleMoved = true;
        pinchPrev = getPinch();
        ed.pointer(2, x, y, 0, mods(e));
        return;
      }
      if (activePointers.size > 2) return;

      multiTouchActive = false;
      singleMoved = false;
      singleStart = { x, y, button: e.button, pointerType: e.pointerType, mods: mods(e) };
      prevSingle = { x, y };
      if (e.button === 1 || e.button === 2) {
        if (ed.pointer(0, x, y, e.button, mods(e))) refresh();
      }
    }));

    vp.addEventListener('pointermove', guard((e) => {
      if (gizmoOwnsPointer || (renderer && renderer.isGizmoDragging && renderer.isGizmoDragging())) return;
      const pt = activePointers.get(e.pointerId);
      const [x, y] = vpCoords(e);
      if (pt) { pt.x = x; pt.y = y; }
      const dpr = Math.max(0.5, getDpr());

      if (activePointers.size >= 2) {
        const cur = getPinch();
        if (pinchPrev) {
          const dx = (cur.midX - pinchPrev.midX) / dpr;
          const dy = (cur.midY - pinchPrev.midY) / dpr;
          if (Math.abs(dx) > 0.05 || Math.abs(dy) > 0.05) {
            if (ed.panBy) ed.panBy(dx, dy);
          }
          if (Math.abs(cur.dist - pinchPrev.dist) > 0.3) {
            const factor = pinchPrev.dist / Math.max(1, cur.dist);
            if (ed.zoomBy) ed.zoomBy(factor);
            else ed.wheel(cur.midX, cur.midY, factor > 1 ? 1 : -1);
          }
        }
        pinchPrev = cur;
        return;
      }

      if (!singleStart || multiTouchActive) return;

      if (singleStart.pointerType === 'touch' || singleStart.button === 0) {
        const thr = singleStart.pointerType === 'touch' ? 6 * dpr : 5 * dpr;
        if (!singleMoved && Math.hypot(x - singleStart.x, y - singleStart.y) > thr) {
          singleMoved = true;
          if (!ed.orbitBy) ed.pointer(0, singleStart.x, singleStart.y, 1, singleStart.mods);
        }
        if (singleMoved && prevSingle) {
          const dx = (x - prevSingle.x) / dpr;
          const dy = (y - prevSingle.y) / dpr;
          if (ed.orbitBy) ed.orbitBy(dx, dy);
          else ed.pointer(1, x, y, 1, singleStart.mods);
        }
        prevSingle = { x, y };
      } else {
        ed.pointer(1, x, y, singleStart.button, mods(e));
      }
    }));

    const endPtr = guard((e) => {
      if (gizmoOwnsPointer) {
        gizmoOwnsPointer = false;
        refresh();
        return;
      }
      const [x, y] = vpCoords(e);
      if (activePointers.size === 1 && singleStart && !multiTouchActive && !singleMoved && e.type === 'pointerup' && (singleStart.pointerType === 'touch' || singleStart.button === 0)) {
        if (ed.pointer(0, x, y, 0, singleStart.mods)) refresh();
        ed.pointer(2, x, y, 0, singleStart.mods);
      } else if (singleStart && (singleStart.button === 1 || singleStart.button === 2)) {
        ed.pointer(2, x, y, singleStart.button, mods(e));
      } else if (singleMoved && !ed.orbitBy) {
        ed.pointer(2, x, y, 1, singleStart ? singleStart.mods : 0);
      }
      activePointers.delete(e.pointerId);
      if (activePointers.size < 2) pinchPrev = null;
      if (activePointers.size === 0) {
        multiTouchActive = false;
        singleStart = null;
        singleMoved = false;
        prevSingle = null;
      } else if (activePointers.size === 1 && multiTouchActive) {
        const rem = Array.from(activePointers.values())[0];
        prevSingle = { x: rem.x, y: rem.y };
      }
      try { vp.releasePointerCapture(e.pointerId); } catch (_) { /* ignore */ }
    });
    vp.addEventListener('pointerup', endPtr);
    vp.addEventListener('pointercancel', endPtr);

    vp.addEventListener('wheel', guard((e) => {
      e.preventDefault();
      const [x, y] = vpCoords(e);
      if (ed.zoomBy) ed.zoomBy(Math.exp(e.deltaY * 0.0014));
      else ed.wheel(x, y, e.deltaY > 0 ? 1 : -1);
    }), { passive: false });
    if (!navBound) {
      navBound = true;
      $('navgizmo').addEventListener('click', (e) => {
        const r = e.target.getBoundingClientRect();
        const sx = (e.clientX - r.left) * (e.target.width / Math.max(1, r.width));
        const sy = (e.clientY - r.top) * (e.target.height / Math.max(1, r.height));
        let best = null, bd = 1e9;
        for (const it of navHits) { const d = Math.hypot(it.x - sx, it.y - sy); if (d < bd) { bd = d; best = it; } }
        if (best && bd < 22) cmd('view.align', { axis: best.name });
      });
    }
  }

  function typingTarget(e) {
    const t = e.target;
    if (!t) return false;
    if (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' || t.isContentEditable) return true;
    return !!(t.closest && (t.closest('.cm-editor') || t.closest('.cm-content')));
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
      if (ctrl && !e.shiftKey && k.toLowerCase() === 'e') { e.preventDefault(); openExportGameDialog(); return; }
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
      if (snap.mode === 'script' || snap.mode === 'flow' || snap.mode === 'materials' || snap.mode === 'game') return;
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
    for (const b of document.querySelectorAll('#pm-cats button')) {
      b.addEventListener('click', () => {
        pmCat = b.dataset.cat || 'all';
        for (const q of document.querySelectorAll('#pm-cats button')) q.classList.toggle('on', q === b);
        renderPM();
      });
    }
    $('pm-sort').addEventListener('change', (e) => { pmSort = e.target.value || 'recent'; renderPM(); });
    $('pm-dup').addEventListener('click', guard(async () => {
      const rec = await Store.get(pmSel);
      if (!rec) return;
      const r = ed.projectImport(rec.bytes);
      if (!r.ok) { toast(r.error); return; }
      const newName = rec.name + ' Copy';
      ed.command('project.rename', { name: newName });
      const id = newId();
      await Store.put({
        id,
        name: newName,
        templateId: rec.templateId || 'empty_3d',
        renderer: rec.renderer || 'three',
        physics: rec.physics || '',
        starred: false,
        modified: Date.now(),
        bytes: ed.projectExport(),
      });
      pmSel = id;
      renderPM();
    }));
    $('pm-rename').addEventListener('click', guard(async () => {
      const rec = await Store.get(pmSel);
      const n = rec && await prompt('Rename Project', 'Project name:', rec.name);
      if (!n) return;
      const r = ed.projectImport(rec.bytes);
      if (!r.ok) { toast(r.error); return; }
      const res = ed.command('project.rename', { name: n });
      if (!res.ok) { toast(res.error); return; }
      await Store.put(Object.assign({}, rec, { name: n, modified: Date.now(), bytes: ed.projectExport() }));
      renderPM();
    }));
    $('pm-export').addEventListener('click', guard(async () => { const rec = await Store.get(pmSel); if (rec) download(rec.bytes, safeFile(rec.name) + '.fm'); }));
    $('pm-export-zip').addEventListener('click', guard(async () => { const rec = await Store.get(pmSel); if (rec) await exportProjectZip(rec); }));
    $('pm-remove').addEventListener('click', guard(async () => {
      const rec = await Store.get(pmSel);
      if (rec && await confirmDialog('Remove Project', 'Remove "' + rec.name + '" from this browser? This cannot be undone.', 'Remove', true)) {
        await Store.del(rec.id);
        pmSel = null;
        await renderPM();
        toast('Removed "' + rec.name + '"');
      }
    }));

    for (const b of document.querySelectorAll('#modes button')) b.addEventListener('click', () => cmd('mode.' + b.dataset.mode));
    for (const b of document.querySelectorAll('[data-tool]')) b.addEventListener('click', () => cmd('tool.' + b.dataset.tool));
    $('tool-local').addEventListener('click', () => cmd('tool.local_space'));
    $('tool-snap').addEventListener('click', () => cmd('tool.snap'));
    $('view-persp').addEventListener('click', () => cmd('view.ortho'));
    $('view-grid').addEventListener('click', () => cmd('viewport.toggle_grid'));
    $('view-focus').addEventListener('click', () => cmd('view.focus'));
    $('sel-add-mesh').addEventListener('change', (e) => {
      const mesh = e.target.value;
      if (!mesh) return;
      const lbl = e.target.options[e.target.selectedIndex].textContent;
      addPrimitiveMesh(mesh, lbl);
      e.target.value = '';
    });
    $('qbtn-add-node').addEventListener('click', () => openCreate(snap.nodes.length ? 'child' : 'root'));
    if ($('qbtn-del-node')) $('qbtn-del-node').addEventListener('click', () => snap.selection && cmd('node.delete', { id: snap.selection }));
    for (const b of document.querySelectorAll('[data-qpanel]')) {
      b.addEventListener('click', () => {
        const name = b.dataset.qpanel;
        const entry = layoutEntry(name);
        if (!entry) return;
        if (shown(name)) layoutCmd('panel.dock', { dock: entry.dock, collapsed: true });
        else layoutCmd('panel.activate', { name });
      });
    }
    $('sel-renderer').addEventListener('change', (e) => {
      const val = e.target.value;
      cmd('project.set', { key: 'rendering/backend', value: val });
      switchRenderer(val);
    });
    // A rejected id is reported by C++ (toast) and refresh() puts the select back
    // to the project's real value. A change while running applies on the next run.
    $('sel-physics').addEventListener('change', (e) => cmd('project.set', { key: 'physics/3d/backend', value: e.target.value }));
    $('anim-clip').addEventListener('change', (e) => cmd('anim.select', { index: Number(e.target.value) }));
    $('anim-new').addEventListener('click', async () => {
      const name = await prompt('New Animation Clip', 'Clip name:', 'NewClip');
      if (name) cmd('anim.clip_create', { name, length: 2.0 });
    });
    $('anim-play').addEventListener('click', () => cmd('anim.play'));
    $('anim-key').addEventListener('click', () => {
      cmd('anim.keyframe', { prop: 'position' });
      cmd('anim.keyframe', { prop: 'rotation' });
    });
    $('anim-scrub').addEventListener('input', (e) => cmd('anim.seek', { time: Number(e.target.value) }));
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
    $('fs-delete').addEventListener('click', guard(async () => {
      const p = snap.selectedFile;
      if (p && await confirmDialog('Delete File', 'Delete "' + p + '" from the project?', 'Delete', true)) cmd('fs.delete', { path: p });
    }));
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
    $('script-new').addEventListener('click', createNewScript);
    $('script-apply').addEventListener('click', applyScript);
    $('script-check').addEventListener('click', checkScript);
    $('script-debug').addEventListener('click', runScriptDebug);
    $('script-step').addEventListener('click', stepDebugger);
    $('script-stopdbg').addEventListener('click', stopDebugger);
    window.addEventListener('beforeunload', (e) => { if (snap && snap.dirty && !$('editor').hidden) { e.preventDefault(); e.returnValue = ''; } });
  }

  // Swap isolated <canvas id="vp"> when changing WebGL context engines
  function replaceCanvas() {
    const old = $('vp');
    const fresh = document.createElement('canvas');
    fresh.id = 'vp';
    fresh.tabIndex = 0;
    old.replaceWith(fresh);
    bindViewport();
    return fresh;
  }
  async function switchRenderer(kind) {
    if (rendererSwitching) return;
    if (!ed || !ed.isJsFallback) kind = 'fm-rhi';
    if (kind === rendererKind && renderer) return;
    rendererSwitching = true;
    try {
      if (renderer && typeof renderer.dispose === 'function') {
        try { renderer.dispose(); } catch (_) { /* ignore */ }
      }
      renderer = null;
      const canvas = replaceCanvas();
      const gizmoCallbacks = {
        onTransformLive: (id, tr) => {
          if (ed && ed.setTransformLive) {
            ed.setTransformLive(id, tr);
            refresh();
          }
        },
        onTransformCommit: (id, tr, origTr) => {
          if (ed && ed.commitTransform) {
            ed.commitTransform(id, tr, origTr);
          } else {
            ed.command('node.set_transform', { id, position: tr.position, rotation: tr.rotation, scale: tr.scale });
          }
          refresh();
        },
      };
      if (kind === 'three' && window.FMVendor) {
        renderer = await window.FMVendor.createThreeRenderer(canvas, (p) => ed.getFileBytes(p), gizmoCallbacks);
        rendererKind = 'three';
      } else if (kind === 'babylon' && window.FMVendor) {
        renderer = await window.FMVendor.createBabylonRenderer(canvas, gizmoCallbacks);
        rendererKind = 'babylon';
      } else {
        renderer = new FMRenderer.Renderer(canvas);
        renderer.uploadMeshes(ed.meshes());
        rendererKind = 'fm-rhi';
      }
    } catch (e) {
      failedRenderers.add(kind);
      const errMsg = (e && e.message) ? e.message : String(e);
      console.error('[fm-renderer-switch]', kind, e);
      toast('Renderer fallback to FM RHI: ' + errMsg);
      const out = $('pane-output');
      if (out) out.append(h('div', { class: 'l error' }, h('span', { class: 'src', text: '[renderer] ' }), kind + ' failed: ' + errMsg));
      const canvas = replaceCanvas();
      renderer = new FMRenderer.Renderer(canvas);
      renderer.uploadMeshes(ed.meshes());
      rendererKind = 'fm-rhi';
      if ($('sel-renderer')) $('sel-renderer').value = 'fm-rhi';
    } finally {
      if (renderer && typeof renderer.fit === 'function') {
        try {
          const sz = renderer.fit();
          const fr = ed.render(sz.w, sz.h);
          const rs = ed.getRenderScene ? ed.getRenderScene() : null;
          if ((rendererKind === 'three' || rendererKind === 'babylon') && rs && renderer.drawScene) {
            renderer.drawScene(rs);
          } else if (renderer.draw) {
            renderer.draw(fr, rs || (snap ? { materials: snap.materials || [], env: snap.env || snap.environment || null } : null));
          }
        } catch (_) { /* ignore initial draw error */ }
      }
      rendererSwitching = false;
    }
  }
  function waitForVendor(timeoutMs = 3000) {
    if (window.FMVendor) return Promise.resolve(window.FMVendor);
    return new Promise((resolve) => {
      const done = () => { clearTimeout(t); resolve(window.FMVendor || null); };
      window.addEventListener('fm-vendor-ready', done, { once: true });
      const t = setTimeout(() => { window.removeEventListener('fm-vendor-ready', done); resolve(window.FMVendor || null); }, timeoutMs);
    });
  }
  function mountExtensions() {
    if (window.FMVendor && window.FMVendor.mountCodeMirror && !cmEditor) {
      const wrap = $('codewrap');
      $('gutter').hidden = true;
      $('code').hidden = true;
      cmEditor = window.FMVendor.mountCodeMirror(wrap, {
        onChange: () => {
          ui.scriptDirty = true;
          clearTimeout(checkTimer);
          checkTimer = setTimeout(checkScript, 350);
          $('script-target').textContent = $('script-target').textContent.replace(/( \(\*\))?$/, ' (*)');
        },
        onSave: () => applyScript(),
      });
    }
    if (window.FMFlowEditor && !flowEditor) {
      // The Flow workspace is a view over the C++ Flow document: every edit is a flow.* command.
      flowEditor = window.FMFlowEditor.create($('flowws'), {
        command: (id, args) => {
          const r = ed.command(id, args);
          if (!/^flow\.(state|catalog)$/.test(id)) refresh();
          return r;
        },
        getFiles: () => ((snap && snap.files) || []).filter((f) => !f.dir).map((f) => f.path),
        onLog: (lvl, msg) => {
          const out = $('pane-output');
          out.append(h('div', { class: 'l ' + lvl }, h('span', { class: 'src', text: '[flow] ' }), msg));
          out.scrollTop = out.scrollHeight;
          if (lvl === 'error') toast(msg);
        },
      });
    }
    if (window.FM2DEditor && !editor2D) {
      editor2D = window.FM2DEditor.create($('vp2dwrap'), {
        getNodes: () => (ed && ed.get2DNodes) ? ed.get2DNodes() : ((snap && snap.nodes) ? snap.nodes : []),
        getSelection: () => snap ? snap.selection : 0,
        onSelect: (id) => cmd('node.select', { id }),
        onTransform: (id, tr) => cmd('node.set_transform', { id, position: tr.position, rotation: tr.rotation, scale: tr.scale }),
        onSetTool: (t) => cmd('tool.' + t),
        onToggleSnap: () => cmd('tool.snap'),
        onAddNode: (type, position, mesh, label) => {
          const r = ed.command('node.create', {
            type,
            name: label || (type === 'Sprite2D' ? 'Rectangle' : 'Node2D'),
            parent: 0,
            mesh: type === 'Sprite2D' ? (mesh || 'quad') : '',
            position,
          });
          if (r && r.ok) refresh();
          else if (r && r.error) toast(r.error);
        },
      });
    }
    if (window.FMMaterialEditor && $('materialws') && !materialEditor) {
      materialEditor = window.FMMaterialEditor.create($('materialws'), {
        getSnapshot: () => snap,
        cmd: (id, args) => cmd(id, args),
        openTab: (tab) => {
          matTab = tab;
          document.querySelectorAll('#matbar [data-mattab]').forEach((x) => x.classList.toggle('on', x.dataset.mattab === tab));
          if (tab === 'materialnodes' && craftHost && snap) {
            const m = (snap.materials || []).find((x) => x.id === snap.activeMaterialId) || (snap.materials || [])[0];
            if (m && Array.isArray(m.graphNodes) && m.graphNodes.length) {
              craftHost.loadGraph({ nodes: m.graphNodes, wires: m.graphWires });
            }
          }
          refresh(true);
        },
        // Wasm host only: bake + WGSL come from C++ (LayeredMaterial).
        bake: ed && typeof ed.materialBake === 'function' ? (id, size) => ed.materialBake(id, size) : null,
        wgsl: ed && typeof ed.materialBake === 'function' ? (id) => { const r = ed.command('mat.wgsl', { id }); return r.ok ? r.wgsl : ('// ' + r.error); } : null,
        onToast: (m) => toast(m),
        onExportZip: guard(async (mat, filesMap) => {
          const vendor = window.FMVendor || await waitForVendor(3500);
          if (!vendor || !vendor.createZipArchive) { toast('ZIP packager is still loading.'); return; }
          const zipBytes = await vendor.createZipArchive(filesMap);
          download(zipBytes, safeFile(mat.name) + '_pbr.zip');
          toast('Exported PBR Material ZIP: ' + mat.name);
        }),
      });
    }
    if (window.FMCraftHost && $('craftws') && !craftHost) {
      craftHost = window.FMCraftHost.create($('craftws'), {
        onToast: (m) => toast(m),
        getActiveMaterial: () => snap ? ((snap.materials || []).find((x) => x.id === snap.activeMaterialId) || (snap.materials || [])[0] || null) : null,
        onApplyPainted: (maps, switchToLayered = true) => {
          if (materialEditor) materialEditor.applyPaintedMaps(snap && snap.activeMaterialId, maps);
          if (switchToLayered) {
            matTab = 'layered';
            document.querySelectorAll('#matbar [data-mattab]').forEach((x) => x.classList.toggle('on', x.dataset.mattab === 'layered'));
          }
          refresh(true);
        },
        onSyncGraph: (graph) => {
          const m = snap ? ((snap.materials || []).find((x) => x.id === snap.activeMaterialId) || (snap.materials || [])[0] || null) : null;
          if (m) {
            const r = cmd('mat.graph.replace', { id: m.id, nodes: graph.nodes, wires: graph.wires, useGraph: true });
            if (!r || !r.ok) {
              m.graphNodes = JSON.parse(JSON.stringify(graph.nodes));
              m.graphWires = JSON.parse(JSON.stringify(graph.wires));
              m.useGraph = true;
            }
          }
          matTab = 'layered';
          document.querySelectorAll('#matbar [data-mattab]').forEach((x) => x.classList.toggle('on', x.dataset.mattab === 'layered'));
          if (materialEditor) materialEditor.forceRender();
          refresh(true);
        },
        // Files exported by Texture Paint / Material Nodes go through C++ (fs.write).
        importFile: (path, bytes) => {
          const isTxt = /\.(json|txt|md|wgsl|mcmat)$/i.test(path);
          let r;
          if (isTxt) {
            const text = typeof bytes === 'string' ? bytes : new TextDecoder().decode(bytes);
            r = ed.command('fs.write', { path, text });
          } else {
            const u8 = typeof bytes === 'string' ? new TextEncoder().encode(bytes) : bytes;
            r = ed.command('fs.write', { path, base64: b64(u8) });
          }
          refresh();
          return r;
        },
      });
    }
    // The real MaterialCraft / TextureCraft apps: PC apps beside fm_editor (desktop) or their web builds.
    if (window.FMCraftApps && $('craftappws') && !craftApps) {
      craftApps = window.FMCraftApps.create($('craftappws'), {
        onToast: (m) => toast(m),
        // fm_editor: the apps run inside the editor too; "Open PC app" launches the bundled PC apps.
        desktop: window.FMDesktop || null,
        // Exported texture maps -> FM material, applied to the selected node.
        onExported: (app, path, bytes) => (craftLink ? craftLink.onExport(app, path, bytes) : null),
        // Project files come from the C++ snapshot (WebEditor fileTree).
        listProjectFiles: () => (snap && Array.isArray(snap.files) ? snap.files.filter((f) => !f.dir).map((f) => f.path) : []),
        readProjectFile: (path) => {
          const r = ed.command('fs.read', { path, base64: true });
          if (!r.ok) throw new Error(r.error);
          const bin = atob(r.base64);
          const out = new Uint8Array(bin.length);
          for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
          return out;
        },
        // Files saved by the apps go through C++ (fs.write).
        importFile: (path, bytes) => {
          const r = /\.(json|txt|md|wgsl)$/i.test(path)
            ? ed.command('fs.write', { path, text: new TextDecoder().decode(bytes) })
            : ed.command('fs.write', { path, base64: b64(bytes) });
          refresh();
          return r;
        },
      });
    }
    if (window.FMCraftLink && !craftLink) {
      const readProject = (path) => {
        const r = ed.command('fs.read', { path, base64: true });
        if (!r.ok) throw new Error(r.error);
        const bin = atob(r.base64);
        const out = new Uint8Array(bin.length);
        for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
        return out;
      };
      craftLink = window.FMCraftLink.create({
        cmd: (id, args) => ed.command(id, args),
        getSnapshot: () => snap,
        setSourcePlane: (id, channel, side, rgba) => {
          if (!ed || typeof ed.materialSetSource !== 'function') throw new Error('this engine build has no material source upload (ABI < 4)');
          return ed.materialSetSource(id, channel, side, rgba);
        },
        writeFile: (path, bytes) => ed.command('fs.write', { path, base64: b64(bytes) }),
        readFile: readProject,
        refresh: () => refresh(true),
        toast: (m) => toast(m),
        // Apply to the selected 3D node (C++ mat.apply refuses anything else).
        applyToSelection: () => !!(snap && snap.inspector && snap.inspector.kind === 'node' && snap.inspector.mesh),
        selectionName: () => (snap && snap.inspector && snap.inspector.name) || 'the selected node',
      });
    }
    document.querySelectorAll('#matbar [data-mattab]').forEach((b) => {
      b.onclick = () => {
        const prev = matTab;
        matTab = b.dataset.mattab;
        document.querySelectorAll('#matbar [data-mattab]').forEach((x) => x.classList.toggle('on', x === b));
        if (matTab === 'materialnodes' && prev !== 'materialnodes' && craftHost && snap) {
          const m = (snap.materials || []).find((x) => x.id === snap.activeMaterialId) || (snap.materials || [])[0];
          if (m && Array.isArray(m.graphNodes) && m.graphNodes.length) {
            craftHost.loadGraph({ nodes: m.graphNodes, wires: m.graphWires });
          }
        }
        refresh(true);  // view-only change: C++ state version did not move
      };
    });
  }

  // ---------------------------------------------------------------- boot
  async function boot() {
    try {
      // The C++ editor (Wasm) is the only engine. There is no JS fallback: if the
      // module cannot be loaded, the exact loader error is shown and the editor stops.
      try {
        ed = await FMWasm.load(WASM_URL, {
          onProgress: (m) => { $('boot-status').textContent = m; bootLog('info', m); },
          onStdout: (l) => console.log('[fm]', l),
          onStderr: (l) => console.warn('[fm]', l),
        });
      } catch (wasmErr) {
        const why = (wasmErr && wasmErr.message) ? wasmErr.message : String(wasmErr);
        bootLog('error', 'C++ Wasm module failed to load from ' + WASM_URL + ': ' + why);
        bootLog('info', 'Build it with: bash web-preview/build-wasm.sh  (writes web-preview/wasm/fm_engine.js)');
        const err = new Error('FM Engine C++ Wasm module failed to load (' + WASM_URL + '): ' + why);
        if (wasmErr && wasmErr.stack) err.stack = err.message + '\n' + wasmErr.stack;
        throw err;
      }
      const man = ed.abiManifest();
      bootLog('info', 'C++ module: ABI ' + man.abi + ', ' + man.editor + ', ' + man.toolchain + ', RHI ' + man.rhi + ', WebAudio ' + man.webaudio);
      // Viewport materials are baked by C++ LayeredMaterial::bakeChannels (seamless, per-cell variation,
      // relief-driven masks) — the same maps the material editor and the exporter see.
      if (typeof ed.materialBake === 'function') window.FMMaterialBaker = (id, size) => ed.materialBake(id, size);
      const vendor = await waitForVendor(3500);
      if (vendor && ed.setPhysicsAdapterFactory) {
        ed.setPhysicsAdapterFactory((backend, opts) => vendor.createPhysicsAdapter(backend, opts));
        bootLog('info', 'Open-source stack ready: Three.js, Babylon.js, Jolt Physics WASM, Rapier 3D WASM, CodeMirror 6');
      }
      applySavedLayout();
      bindDocking();
      await Store.open();
      buildMenus();
      bindUI();
      bindViewport();
      bindKeys();
      mountExtensions();
      // Remove legacy demo if still present, seed one clean project on first run, and
      // ALWAYS open directly into the Project Manager when the app starts or reopens.
      let existing = await Store.all();
      for (const old of existing) {
        if (old.name === 'FM Demo 3D') {
          try { await Store.del(old.id); } catch (_) { /* ignore */ }
        }
      }
      existing = (await Store.all()).sort((a, b) => b.modified - a.modified);
      if (!existing.length) {
        ed.projectNew('My First 3D Project');
        const id = newId();
        const seed = {
          id,
          name: 'My First 3D Project',
          templateId: 'empty_3d',
          renderer: ed.isJsFallback ? 'three' : 'fm-rhi',
          physics: 'jolt',
          starred: false,
          modified: Date.now(),
          bytes: ed.projectExport(),
        };
        await Store.put(seed);
        existing = [seed];
      }
      pmSel = existing[0].id;
      const autoStart = new URLSearchParams(location.search).get('autostart') === '1';
      if (autoStart) {
        await openProject(existing[0].id, false);
      } else {
        await showPM();
      }
    } catch (e) {
      fatal(e);
    }
  }
  function reportRuntimeError(err) {
    const msg = (err && err.message) ? err.message : String(err);
    if (!msg || msg.includes('ResizeObserver loop')) return;
    console.error('[fm-runtime]', err);
    if (!ed) { fatal(err); return; }
    toast('Error: ' + msg);
    const out = $('pane-output');
    if (out) {
      out.append(h('div', { class: 'l error' }, h('span', { class: 'src', text: '[error] ' }), msg));
      out.scrollTop = out.scrollHeight;
    }
  }
  window.addEventListener('error', (e) => { reportRuntimeError(e.error || e.message); });
  window.addEventListener('unhandledrejection', (e) => { reportRuntimeError(e.reason); });
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', boot); else boot();
})();
