// FM Engine — MaterialCraft node graph, built into the Materials workspace.
//
// The graph, node catalog, parameters, cooking, undo history and file formats all belong to
// MaterialCraft's own engine (Rust → wasm via tools/materialcraft-bridge). This file only draws
// the graph and sends MaterialCraft commands: graph.node.add / graph.node.move / graph.connect /
// graph.wire.delete / graph.node.param / edit.delete / edit.undo / edit.redo.
//
// "Apply to material" cooks the graph's material outputs and installs them as the C++
// LayeredMaterial source (mat.source.set + ABI v4 plane uploads). FM layers then composite on top.
// "Publish .mcmat" writes a smart material that TextureCraft can import.
(function (global) {
  'use strict';

  const NODE_W = 140, HEAD_H = 20, THUMB = 64, ROW_H = 15;
  const DOC_DIR = 'res://materials/materialcraft/';

  function el(tag, attrs, ...kids) {
    const n = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === undefined || v === null || v === false) continue;
      if (k === 'text') n.textContent = v;
      else if (k === 'style' && typeof v === 'object') Object.assign(n.style, v);
      else if (k.startsWith('on')) n.addEventListener(k.slice(2), v);
      else n.setAttribute(k, v === true ? '' : v);
    }
    for (const c of kids.flat()) if (c !== null && c !== undefined && c !== false) n.append(c);
    return n;
  }
  // replaceChildren() neither flattens arrays nor skips null: do both.
  const fill = (parent, ...kids) => parent.replaceChildren(...kids.flat(Infinity).filter((c) => c !== null && c !== undefined && c !== false));
  const svg = (tag, attrs) => {
    const n = document.createElementNS('http://www.w3.org/2000/svg', tag);
    for (const [k, v] of Object.entries(attrs || {})) n.setAttribute(k, v);
    return n;
  };
  const srgbToLinear = (c) => (c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4));
  const linearToSrgb = (c) => (c <= 0.0031308 ? c * 12.92 : 1.055 * Math.pow(c, 1 / 2.4) - 0.055);
  const hex2 = (x) => Math.round(Math.min(1, Math.max(0, x)) * 255).toString(16).padStart(2, '0');
  const safeName = (s) => String(s || 'Material').replace(/[^A-Za-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '') || 'Material';

  function create(hostEl, api) {
    let bridge = null, bridgeError = '', loading = false;
    let builtinFallback = null;
    let session = null;          // MaterialCraft session.inspect result
    let catalog = [];            // library.list
    let byDef = new Map();
    let selected = null;         // node id
    let docPath = '';            // res:// path of the open document ('' = unsaved)
    let mapSize = 512;
    let view = { x: 40, y: 40, zoom: 1 };
    const thumbs = new Map();    // node id -> {key, url}
    let filter = '';

    // persistent layout
    const bar = el('div', { class: 'mcn-bar' });
    const lib = el('div', { class: 'mcn-lib' });
    const stage = el('div', { class: 'mcn-stage', tabindex: '0' });
    const wires = svg('svg', { class: 'mcn-wires' });
    const layer = el('div', { class: 'mcn-layer' });
    stage.append(wires, layer);
    const props = el('div', { class: 'mcn-props' });
    const tcBox = el('div', { class: 'mcn-tc' });       // TextureCraft layer stack (second engine)
    const side = el('div', { class: 'mcn-side' }, props, tcBox);
    const msg = el('div', { class: 'mcn-msg' });
    hostEl.replaceChildren(bar, el('div', { class: 'mcn-body' }, lib, stage, side), msg);

    const toast = (m) => api.onToast && api.onToast(m);
    function fail(e) { toast('MaterialCraft: ' + (e && e.message ? e.message : e)); }

    async function ensureBridge() {
      if (bridge || loading) return;
      loading = true; render();
      try {
        bridge = await api.loadBridge();
        catalog = bridge.library();
        byDef = new Map(catalog.map((d) => [d.id, d]));
        session = bridge.newSession(true);
        bridgeError = '';
      } catch (e) {
        bridgeError = String(e && e.message ? e.message : e);
      }
      loading = false;
      render();
    }

    function refreshSession() { session = bridge.inspect(); }
    function run(id, params) {
      try { const r = bridge.run(id, params); refreshSession(); render(); return r; } catch (e) { fail(e); return null; }
    }
    function batch(steps) {
      try {
        const r = bridge.call('command.batch', { steps });
        refreshSession(); render();
        if (r && r.failed) fail(r.failed.id + ': ' + r.failed.error);
        return r;
      } catch (e) { fail(e); return null; }
    }

    const graph = () => (session && session.graph) || { nodes: [], connections: [] };
    const nodeById = (id) => graph().nodes.find((n) => n.id === id);
    function portPos(node, kind, port) {
      const list = kind === 'in' ? node.inputs : node.outputs;
      const i = Math.max(0, list.indexOf(port));
      return [node.pos[0] + (kind === 'in' ? 0 : NODE_W), node.pos[1] + HEAD_H + THUMB + 10 + i * ROW_H + ROW_H / 2];
    }
    const toWorld = (cx, cy) => {
      const r = stage.getBoundingClientRect();
      return [(cx - r.left - view.x) / view.zoom, (cy - r.top - view.y) / view.zoom];
    };

    function thumbFor(node) {
      if (!node.outputs.length || !node.cooked || !node.cooked.size) return null;
      const key = JSON.stringify([node.cooked.ms, node.cooked.mean, node.cooked.cached, node.params]);
      const hit = thumbs.get(node.id);
      if (hit && hit.key === key) return hit.url;
      try {
        const img = bridge.nodeImage(node.id, 0, THUMB);
        const c = document.createElement('canvas');
        c.width = img.width; c.height = img.height;
        const ctx = c.getContext('2d');
        const id = ctx.createImageData(img.width, img.height);
        id.data.set(img.rgba);
        ctx.putImageData(id, 0, 0);
        const url = c.toDataURL();
        thumbs.set(node.id, { key, url });
        return url;
      } catch (e) {
        thumbs.set(node.id, { key, url: null });
        return null;
      }
    }

    // ---------------------------------------------------------------- toolbar
    function projectDocs() {
      const s = api.getSnapshot();
      return ((s && s.files) || []).filter((f) => !f.dir && /\.(mcraft|sbs|mcmat)$/i.test(f.path)).map((f) => f.path).sort();
    }
    function docName() {
      if (docPath) return docPath.split('/').pop().replace(/\.[^.]+$/, '');
      const g = graph();
      return safeName(g.name || 'Material');
    }
    function saveToProject() {
      const name = safeName(docName());
      const path = docPath && /\.mcraft$/i.test(docPath) ? docPath : DOC_DIR + name + '.mcraft';
      const e = bridge.save(name);
      const r = api.writeFile(path, e.bytes);
      if (!r || !r.ok) throw new Error('save ' + path + ': ' + (r && r.error ? r.error : 'failed'));
      docPath = path;
      toast('Saved ' + path + ' (' + e.bytes.length + ' bytes)');
      return path;
    }
    function applyToMaterial() {
      const s = api.getSnapshot();
      const mats = (s && s.materials) || [];
      const target = mats.find((m) => m.id === s.activeMaterialId) || mats[0];
      if (!target) throw new Error('no FM material in this project (create one in FM Layered first)');
      const path = saveToProject();
      const maps = bridge.materialMaps(mapSize);
      if (!maps.length) throw new Error('the graph has no assigned material outputs (add Material Output nodes in the graph)');
      const set = api.cmd('mat.source.set', { id: target.id, kind: 'materialcraft', document: path, graph: graph().index || 0, revision: String(Date.now()) });
      if (!set || !set.ok) throw new Error('mat.source.set: ' + (set && set.error ? set.error : 'failed'));
      const used = [], skipped = [];
      for (const m of maps) {
        try { api.setSourcePlane(target.id, m.channel, m.width, m.rgba); used.push(m.channel); } catch (e) { skipped.push(m.channel + ' (' + e.message + ')'); }
      }
      api.refresh();
      toast('Applied MaterialCraft maps to "' + target.name + '": ' + used.join(', ') + (skipped.length ? ' — skipped ' + skipped.join('; ') : ''));
    }
    function publishMcmat() {
      const e = bridge.material(-1);
      const path = DOC_DIR + safeName(e.name.replace(/\.mcmat$/i, '')) + '.mcmat';
      const r = api.writeFile(path, e.bytes);
      if (!r || !r.ok) throw new Error('write ' + path + ': ' + (r && r.error ? r.error : 'failed'));
      toast('Published ' + path + ' — drop it into TextureCraft as a smart material');
    }
    function openDoc(path) {
      const bytes = api.readFile(path);
      if (!bytes) throw new Error('cannot read ' + path);
      session = bridge.open(path.split('/').pop(), bytes);
      docPath = /\.mcraft$/i.test(path) ? path : '';
      selected = null; thumbs.clear();
      render();
      toast('Opened ' + path + ' in MaterialCraft');
    }
    // Toolbar / panel actions: report the exact error, then redraw (doc path, project file lists).
    const guarded = (fn) => () => { try { fn(); } catch (e) { fail(e); } render(); };

    function renderBar() {
      const docs = projectDocs();
      const sel = el('select', { title: 'Open a MaterialCraft document from the project', onchange: (e) => { const p = e.target.value; e.target.value = ''; if (p) guarded(() => openDoc(p))(); } },
        el('option', { value: '', text: docs.length ? 'Open from project…' : 'No .mcraft in project' }),
        docs.map((p) => el('option', { value: p, text: p.replace('res://', '') })));
      const size = el('select', { title: 'Material map resolution', onchange: (e) => { mapSize = +e.target.value; } },
        [256, 512, 1024, 2048].map((n) => el('option', { value: n, text: n + ' px', selected: n === mapSize })));
      const info = bridge.info || {};
      fill(bar, 
        el('span', { class: 'mcn-title', text: 'MaterialCraft ' + (info.materialcraft || '') }),
        el('span', { class: 'dim', text: docPath ? docPath.replace('res://', '') : '(unsaved)' }),
        el('button', { text: 'New', onclick: guarded(() => { session = bridge.newSession(false); docPath = ''; selected = null; thumbs.clear(); render(); }) }),
        el('button', { text: 'Sample', onclick: guarded(() => { session = bridge.newSession(true); docPath = ''; selected = null; thumbs.clear(); render(); }) }),
        sel,
        el('button', { text: 'Undo', title: 'Ctrl+Z', onclick: () => run('edit.undo') }),
        el('button', { text: 'Redo', title: 'Ctrl+Y', onclick: () => run('edit.redo') }),
        el('span', { class: 'grow' }),
        el('button', { text: 'Save .mcraft', title: 'Save into ' + DOC_DIR, onclick: guarded(saveToProject) }),
        el('button', { text: 'Publish .mcmat', title: 'Smart material for TextureCraft', onclick: guarded(publishMcmat) }),
        size,
        el('button', { class: 'primary', text: 'Apply to material', title: 'Cook the material outputs into the active FM material (C++ LayeredMaterial source)', onclick: guarded(applyToMaterial) }));
    }

    // ---------------------------------------------------------------- library
    function renderLib() {
      const q = filter.toLowerCase();
      const groups = new Map();
      for (const d of catalog) {
        if (q && !(d.id.includes(q) || d.label.toLowerCase().includes(q) || (d.category || '').toLowerCase().includes(q))) continue;
        const c = d.category || 'Other';
        if (!groups.has(c)) groups.set(c, []);
        groups.get(c).push(d);
      }
      const search = el('input', { type: 'search', placeholder: 'Search ' + catalog.length + ' nodes', value: filter,
        oninput: (e) => { filter = e.target.value; renderLib(); const i = lib.querySelector('input'); i.focus(); i.setSelectionRange(filter.length, filter.length); } });
      fill(lib, search, el('div', { class: 'mcn-liblist' }, [...groups.entries()].map(([cat, defs]) =>
        el('details', { open: !!q || groups.size < 4 }, el('summary', { text: cat + ' (' + defs.length + ')' }),
          defs.map((d) => el('div', { class: 'mcn-libitem', title: d.description || d.id, text: d.label,
            onclick: () => {
              const r = stage.getBoundingClientRect();
              const at = toWorld(r.left + r.width / 2 - NODE_W / 2, r.top + r.height / 3);
              const sel = selected !== null && nodeById(selected);
              const params = { def: d.id, at };
              if (sel && sel.outputs.length && d.inputs && d.inputs.length) params.connectFrom = { node: sel.id, port: sel.outputs[0] };
              const res = run('graph.node.add', params);
              if (res && typeof res.id === 'number') selected = res.id;
              render();
            } }))))));
    }

    // ---------------------------------------------------------------- graph
    function wirePath(a, b) {
      const dx = Math.max(40, Math.abs(b[0] - a[0]) / 2);
      return 'M' + a[0] + ',' + a[1] + ' C' + (a[0] + dx) + ',' + a[1] + ' ' + (b[0] - dx) + ',' + b[1] + ' ' + b[0] + ',' + b[1];
    }
    function renderGraph() {
      const g = graph();
      layer.style.transform = wires.style.transform = 'translate(' + view.x + 'px,' + view.y + 'px) scale(' + view.zoom + ')';
      wires.replaceChildren();
      for (const c of g.connections || []) {
        const a = nodeById(c.from), b = nodeById(c.to);
        if (!a || !b) continue;
        const p = svg('path', { d: wirePath(portPos(a, 'out', c.fromPort), portPos(b, 'in', c.toPort)), class: 'mcn-wire' });
        wires.append(p);
      }
      layer.replaceChildren(...g.nodes.map((n) => {
        const url = thumbFor(n);
        const err = n.cooked && n.cooked.error;
        const rows = Math.max(n.inputs.length, n.outputs.length);
        const box = el('div', { class: 'mcn-node' + (n.id === selected ? ' sel' : '') + (n.disabled ? ' off' : '') + (err ? ' err' : ''),
          style: { left: n.pos[0] + 'px', top: n.pos[1] + 'px', width: NODE_W + 'px', height: (HEAD_H + THUMB + 14 + rows * ROW_H) + 'px' },
          'data-node': n.id, title: err ? String(err) : n.def });
        const head = el('div', { class: 'mcn-head', text: n.label || n.def });
        head.addEventListener('pointerdown', (e) => startNodeDrag(e, n, box));
        box.append(head, el('div', { class: 'mcn-thumb' }, url ? el('img', { src: url, alt: '' }) : el('span', { class: 'dim', text: err ? '⚠' : '' })));
        n.inputs.forEach((p, i) => {
          const dot = el('div', { class: 'mcn-port in', 'data-node': n.id, 'data-port': p, title: p + ' (Alt+click: disconnect)', style: { top: (HEAD_H + THUMB + 10 + i * ROW_H) + 'px' } }, el('span', { text: p }));
          dot.addEventListener('click', (e) => { if (e.altKey) run('graph.wire.delete', { wires: [{ to: n.id, toPort: p }] }); });
          box.append(dot);
        });
        n.outputs.forEach((p, i) => {
          const dot = el('div', { class: 'mcn-port out', 'data-node': n.id, 'data-port': p, title: p, style: { top: (HEAD_H + THUMB + 10 + i * ROW_H) + 'px' } }, el('span', { text: p }));
          dot.addEventListener('pointerdown', (e) => startWire(e, n, p));
          box.append(dot);
        });
        box.addEventListener('pointerdown', () => { if (selected !== n.id) { selected = n.id; renderProps(); layer.querySelectorAll('.mcn-node').forEach((x) => x.classList.toggle('sel', +x.dataset.node === n.id)); } });
        return box;
      }));
    }

    function startNodeDrag(e, n, box) {
      e.preventDefault(); e.stopPropagation();
      const start = toWorld(e.clientX, e.clientY), orig = n.pos.slice();
      let moved = false;
      const mv = (ev) => {
        const p = toWorld(ev.clientX, ev.clientY);
        n.pos = [orig[0] + p[0] - start[0], orig[1] + p[1] - start[1]];
        moved = true;
        box.style.left = n.pos[0] + 'px'; box.style.top = n.pos[1] + 'px';
        renderGraphWiresOnly();
      };
      const up = () => {
        global.removeEventListener('pointermove', mv); global.removeEventListener('pointerup', up);
        if (moved) batch([{ id: 'graph.select', params: { ids: [n.id] } }, { id: 'graph.node.move', params: { ids: [n.id], to: n.pos.map(Math.round) } }]);
      };
      global.addEventListener('pointermove', mv); global.addEventListener('pointerup', up);
    }
    function renderGraphWiresOnly() {
      const paths = wires.querySelectorAll('path.mcn-wire');
      let i = 0;
      for (const c of graph().connections || []) {
        const a = nodeById(c.from), b = nodeById(c.to);
        if (!a || !b) continue;
        if (paths[i]) paths[i].setAttribute('d', wirePath(portPos(a, 'out', c.fromPort), portPos(b, 'in', c.toPort)));
        i++;
      }
    }
    function startWire(e, n, port) {
      e.preventDefault(); e.stopPropagation();
      const a = portPos(n, 'out', port);
      const tmp = svg('path', { class: 'mcn-wire tmp', d: wirePath(a, a) });
      wires.append(tmp);
      const mv = (ev) => tmp.setAttribute('d', wirePath(a, toWorld(ev.clientX, ev.clientY)));
      const up = (ev) => {
        global.removeEventListener('pointermove', mv); global.removeEventListener('pointerup', up);
        tmp.remove();
        const hit = document.elementFromPoint(ev.clientX, ev.clientY);
        const dot = hit && hit.closest && hit.closest('.mcn-port.in');
        if (dot) run('graph.connect', { from: n.id, fromPort: port, to: +dot.dataset.node, toPort: dot.dataset.port });
      };
      global.addEventListener('pointermove', mv); global.addEventListener('pointerup', up);
    }

    stage.addEventListener('pointerdown', (e) => {
      if (e.target !== stage && e.target !== wires && e.target !== layer) return;
      stage.focus();
      if (selected !== null) { selected = null; render(); }
      const sx = e.clientX, sy = e.clientY, ox = view.x, oy = view.y;
      const mv = (ev) => { view.x = ox + ev.clientX - sx; view.y = oy + ev.clientY - sy; layer.style.transform = wires.style.transform = 'translate(' + view.x + 'px,' + view.y + 'px) scale(' + view.zoom + ')'; };
      const up = () => { global.removeEventListener('pointermove', mv); global.removeEventListener('pointerup', up); };
      global.addEventListener('pointermove', mv); global.addEventListener('pointerup', up);
    });
    stage.addEventListener('wheel', (e) => {
      e.preventDefault();
      const [wx, wy] = toWorld(e.clientX, e.clientY);
      view.zoom = Math.min(2.5, Math.max(0.25, view.zoom * (e.deltaY < 0 ? 1.1 : 1 / 1.1)));
      const r = stage.getBoundingClientRect();
      view.x = e.clientX - r.left - wx * view.zoom; view.y = e.clientY - r.top - wy * view.zoom;
      renderGraph();
    }, { passive: false });
    stage.addEventListener('keydown', (e) => {
      if (!bridge) return;
      const k = e.key.toLowerCase();
      if ((e.ctrlKey || e.metaKey) && k === 'z') { e.preventDefault(); run(e.shiftKey ? 'edit.redo' : 'edit.undo'); }
      else if ((e.ctrlKey || e.metaKey) && k === 'y') { e.preventDefault(); run('edit.redo'); }
      else if ((k === 'delete' || k === 'backspace') && selected !== null) { e.preventDefault(); const id = selected; selected = null; batch([{ id: 'graph.select', params: { ids: [id] } }, { id: 'edit.delete', params: { ids: [id] } }]); }
    });

    // ---------------------------------------------------------------- parameters
    function paramControl(n, p) {
      const cur = (n.params && n.params[p.id]) || p.default || {};
      const t = cur.t, v = cur.v;
      const set = (value) => run('graph.node.param', { id: n.id, param: p.id, value });
      const num = (val, step, onv) => el('input', { type: 'number', step, value: val, onchange: (e) => onv(+e.target.value) });
      switch (t) {
        case 'float': {
          const lo = Number.isFinite(p.min) ? p.min : 0, hi = Number.isFinite(p.max) && p.max > lo ? p.max : 1;
          return el('div', { class: 'mcn-row2' },
            el('input', { type: 'range', min: lo, max: hi, step: (hi - lo) / 200, value: v, onchange: (e) => set(+e.target.value) }),
            num(+(+v).toFixed(4), 'any', set));
        }
        case 'int': return num(v, 1, (x) => set(Math.round(x)));
        case 'bool': return el('input', { type: 'checkbox', checked: !!v, onchange: (e) => set(e.target.checked) });
        case 'enum': return el('select', { onchange: (e) => set(+e.target.value) },
          (p.options || []).map((o, i) => el('option', { value: i, text: o, selected: i === v })));
        case 'color': {
          const hex = '#' + hex2(linearToSrgb(v[0])) + hex2(linearToSrgb(v[1])) + hex2(linearToSrgb(v[2]));
          return el('input', { type: 'color', value: hex, onchange: (e) => {
            const h = e.target.value;
            set([1, 3, 5].map((i) => srgbToLinear(parseInt(h.slice(i, i + 2), 16) / 255)).concat([v[3] === undefined ? 1 : v[3]]));
          } });
        }
        case 'float2': case 'float3': case 'float4': case 'int2': case 'int3': case 'int4':
          return el('div', { class: 'mcn-vec' }, v.map((x, i) => num(x, t.startsWith('int') ? 1 : 'any', (val) => { const nv = v.slice(); nv[i] = val; set(nv); })));
        case 'text': return el('input', { type: 'text', value: v, onchange: (e) => set(e.target.value) });
        default: return el('span', { class: 'dim', text: (t || 'value') + ' — edit in the MaterialCraft app tab' });
      }
    }
    function renderProps() {
      const n = selected !== null ? nodeById(selected) : null;
      if (!n) {
        const g = graph();
        fill(props, el('h4', { text: g.name || 'Graph' }),
          el('p', { class: 'dim', text: g.nodes.length + ' nodes · ' + (g.connections || []).length + ' links' + (g.size ? ' · ' + g.size.join('×') + ' px' : '') }),
          el('p', { class: 'dim', text: 'Drag an output dot onto an input to connect. Alt+click an input to disconnect. Del deletes, Ctrl+Z / Ctrl+Y undo / redo, wheel zooms, drag the background to pan. Clicking a library node with a node selected wires it in.' }));
        return;
      }
      const def = byDef.get(n.def) || { params: [] };
      fill(props, 
        el('h4', { text: n.label || n.def }),
        el('p', { class: 'dim mono', text: n.def + ' #' + n.id + (n.cooked && n.cooked.ms !== undefined ? ' · ' + (+n.cooked.ms).toFixed(1) + ' ms' : '') }),
        n.cooked && n.cooked.error ? el('p', { class: 'mcn-error', text: String(n.cooked.error) }) : null,
        (def.params || []).map((p) => el('label', { class: 'mcn-param' }, el('span', { text: p.label || p.id }), paramControl(n, p))),
        el('button', { text: n.disabled ? 'Enable node' : 'Disable node', onclick: () => batch([{ id: 'graph.select', params: { ids: [n.id] } }, { id: 'graph.node.disable', params: { ids: [n.id], disabled: !n.disabled } }]) }));
    }

    // ---------------------------------------------------------------- TextureCraft
    // TextureCraft's headless engine: the layer stack that MaterialCraft materials are painted /
    // masked into. Loaded on demand (separate wasm).
    let tc = null, tcError = '', tcLoading = false, tcSession = null, tcDoc = '', tcMesh = 'plane';
    const TC_DIR = 'res://textures/texturecraft/';
    async function loadTc() {
      if (tc || tcLoading) return;
      tcLoading = true; renderTc();
      try {
        tc = await api.loadTextureCraft();
        tcSession = tc.newProject({ mesh: tcMesh, resolution: 1024, name: 'FM Material' });
        tcError = '';
      } catch (e) { tcError = String(e && e.message ? e.message : e); }
      tcLoading = false; renderTc();
    }
    function tcDo(fn) {
      try { fn(); tcSession = tc.inspect(); } catch (e) { fail(e); }
      renderTc();
    }
    function tcSave() {
      const name = safeName(tcSession && tcSession.project || 'FM_Material');
      const path = tcDoc || TC_DIR + name + '.tcraft';
      const r = api.writeFile(path, tc.save());
      if (!r || !r.ok) throw new Error('save ' + path + ': ' + (r && r.error ? r.error : 'failed'));
      tcDoc = path;
      return path;
    }
    function tcApply() {
      const s = api.getSnapshot();
      const mats = (s && s.materials) || [];
      const target = mats.find((m) => m.id === s.activeMaterialId) || mats[0];
      if (!target) throw new Error('no FM material in this project (create one in FM Layered first)');
      const set = (tcSession && tcSession.activeTextureSet) || 0;
      const { maps, warnings } = tc.textureMaps(set, mapSize);
      if (!maps.length) throw new Error('TextureCraft produced no channel maps');
      const path = tcSave();
      const r = api.cmd('mat.source.set', { id: target.id, kind: 'texturecraft', document: path, graph: set, revision: String(Date.now()) });
      if (!r || !r.ok) throw new Error('mat.source.set: ' + (r && r.error ? r.error : 'failed'));
      const used = [];
      for (const m of maps) { api.setSourcePlane(target.id, m.channel, m.width, m.rgba); used.push(m.channel); }
      api.refresh();
      toast('Applied TextureCraft maps to "' + target.name + '": ' + used.join(', ') + (warnings.length ? ' — ' + warnings.join('; ') : ''));
    }
    function tcDocs() {
      const s = api.getSnapshot();
      return ((s && s.files) || []).filter((f) => !f.dir && /\.(tcraft|glb|gltf|obj|fbx|ply|stl)$/i.test(f.path)).map((f) => f.path).sort();
    }
    function renderTc() {
      if (!bridge) { fill(tcBox, ); return; }
      const head = el('h4', { text: 'TextureCraft layers' + (tc && tc.info ? ' ' + tc.info.texturecraft : '') });
      if (!tc) {
        fill(tcBox, head, tcLoading ? el('p', { class: 'dim', text: 'Loading the TextureCraft engine (wasm)…' })
          : el('div', {},
            tcError ? el('p', { class: 'mcn-error mono', text: tcError }) : el('p', { class: 'dim', text: 'Layer the graph into a TextureCraft stack (fills, masks, paint) with TextureCraft\'s own engine.' }),
            tcError ? el('pre', { class: 'mono', text: 'tools/build-craft-bridge.sh texturecraft web' }) : null,
            el('button', { text: tcError ? 'Retry' : 'Load TextureCraft engine', onclick: () => { tcError = ''; loadTc(); } })));
        return;
      }
      const docs = tcDocs();
      const layers = (tcSession && tcSession.layers) || [];
      fill(tcBox, head,
        el('p', { class: 'dim', text: (tcDoc ? tcDoc.replace('res://', '') : '(unsaved)') + ' · ' + ((tcSession && tcSession.mesh && tcSession.mesh.source) || '') }),
        el('div', { class: 'mcn-tcrow' },
          el('select', { onchange: (e) => { tcMesh = e.target.value; } }, ['plane', 'cube', 'sphere', 'material_ball'].map((m) => el('option', { value: m, text: m, selected: m === tcMesh }))),
          el('button', { text: 'New', onclick: () => tcDo(() => { tc.newProject({ mesh: tcMesh, resolution: 1024, name: 'FM Material' }); tcDoc = ''; }) }),
          el('select', { onchange: (e) => { const p = e.target.value; e.target.value = ''; if (p) tcDo(() => { tc.open(p.split('/').pop(), api.readFile(p)); tcDoc = /\.tcraft$/i.test(p) ? p : ''; }); } },
            el('option', { value: '', text: docs.length ? 'Open…' : 'No .tcraft / mesh' }), docs.map((p) => el('option', { value: p, text: p.replace('res://', '') })))),
        el('div', { class: 'mcn-tcrow' },
          el('button', { text: '+ Graph as fill layer', title: 'Publish this MaterialCraft graph (.mcmat) into TextureCraft as a linked smart-material layer',
            // MaterialCraft cooks its own maps (exporter, profile maps); TextureCraft installs them.
            onclick: () => tcDo(() => { const m = bridge.material(-1); tc.addCookedMaterial(bridge.exportContainer({ profile: 'maps', size: 1024 }), m.bytes); }) }),
          el('button', { text: '+ Paint layer', onclick: () => tcDo(() => tc.run('layer.add.paint', {})) })),
        el('div', { class: 'mcn-tclayers' }, layers.length ? layers.map((l) => el('div', { class: 'mcn-tclayer' + (tcSession.selectedLayer === l.id ? ' sel' : '') },
          el('input', { type: 'checkbox', checked: !!l.visible, title: 'Visible', onchange: (e) => tcDo(() => tc.run('layer.visible', { layer: l.id, visible: e.target.checked })) }),
          el('span', { class: 'grow', text: l.name, title: l.kind, onclick: () => tcDo(() => tc.run('layer.select', { layer: l.id })) }),
          el('span', { class: 'dim', text: l.kind }),
          el('button', { text: '✕', title: 'Remove layer', onclick: () => tcDo(() => tc.batch([{ id: 'layer.select', params: { layer: l.id } }, { id: 'layer.remove', params: {} }])) })))
          : el('p', { class: 'dim', text: 'No layers' })),
        el('div', { class: 'mcn-tcrow' },
          el('button', { text: 'Undo', onclick: () => tcDo(() => tc.run('edit.undo', {})) }),
          el('button', { text: 'Save .tcraft', onclick: guarded(() => { const p = tcSave(); toast('Saved ' + p); renderTc(); }) }),
          el('button', { class: 'primary', text: 'Apply TextureCraft maps', title: 'Composite the stack and install it as the active FM material source', onclick: guarded(tcApply) })));
    }

    // ---------------------------------------------------------------- render
    function render() {
      if (hostEl.hidden) return;
      if (!bridge) {
        if (!loading && bridgeError && typeof api.createBuiltinFallback === 'function') {
          if (!builtinFallback) {
            builtinFallback = api.createBuiltinFallback();
            if (builtinFallback && builtinFallback.el) msg.replaceChildren(builtinFallback.el);
          }
          hostEl.classList.add('mcn-fallback');
          fill(bar,
            el('span', { class: 'mcn-title', text: 'MaterialCraft Node Graph' }),
            el('span', { class: 'craft-ver mono', text: 'Built-in · 36 Nodes' }),
            el('span', { class: 'grow' }),
            el('button', { text: 'Retry WASM', title: 'Check for optional external MaterialCraft WASM bridge', onclick: () => { bridgeError = ''; ensureBridge(); } }));
          msg.hidden = false;
          if (builtinFallback && builtinFallback.onShow) builtinFallback.onShow();
          return;
        }
        hostEl.classList.remove('mcn-fallback');
        fill(bar, el('span', { class: 'mcn-title', text: 'MaterialCraft node graph (built in)' }));
        fill(lib); fill(props); layer.replaceChildren(); wires.replaceChildren();
        msg.hidden = false;
        fill(msg, loading
          ? el('div', { class: 'craft-missing', text: 'Loading the MaterialCraft engine…' })
          : el('div', { class: 'craft-missing' },
            el('h3', { text: 'The MaterialCraft engine is not available in this build' }),
            el('p', { class: 'mono', text: bridgeError }),
            el('p', { text: 'Build it from source (MaterialCraft v0.5.0, MIT OR Apache-2.0) and reload:' }),
            el('pre', { class: 'mono', text: 'tools/build-craft-bridge.sh materialcraft web' }),
            el('button', { text: 'Retry', onclick: () => { bridgeError = ''; ensureBridge(); } })));
        return;
      }
      hostEl.classList.remove('mcn-fallback');
      msg.hidden = true;
      renderBar(); renderLib(); renderGraph(); renderProps(); renderTc();
    }

    return {
      show() { if (!bridge && !loading && !bridgeError) ensureBridge(); else render(); },
      render,
      get bridge() { return bridge; },
      get texturecraft() { return tc; },
      // exposed for tests
      _state: () => ({ session, selected, docPath, view }),
      dispose() {
        if (builtinFallback && typeof builtinFallback.dispose === 'function') builtinFallback.dispose();
        builtinFallback = null;
      },
    };
  }

  global.FMMaterialCraftNodes = { create };
})(typeof window !== 'undefined' ? window : globalThis);
