// ============================================================================
// FM Engine — FM Flow blueprint editor (web-preview/js/flow-editor.js)
// ----------------------------------------------------------------------------
// A VIEW over the C++ Flow document (engine/editor/FlowDocument.h). Every
// edit is a `flow.*` command into the Wasm editor; the returned state is
// drawn as-is. Nothing about nodes is defined here: the palette comes from
// `flow.catalog` (engine/scripting/FlowGameplay.h), so the editor, the test
// run and the game runtime all use the same C++ nodes.
//
// Blueprint model (Godot Orchestrator / Unreal style):
//   • white exec wires = order of execution (one target per exec output)
//   • coloured data wires = values, pulled lazily when an exec node runs
//   • node groups = collapse a selection into a reusable group (macro),
//     open it to edit its body, expand it back
//
// Interaction (mouse, pen and touch via Pointer Events — works on iPhone):
//   drag empty canvas = pan · wheel / pinch = zoom · Shift-drag = box select
//   drag a node = move · drag from a pin to a pin = connect
//   drag from a pin into empty space = add a node already connected
//   double-click / long-press canvas = quick add · Alt-click pin = disconnect
//   Delete = remove selection · Ctrl+Z / Ctrl+Y = undo / redo · Ctrl+D = duplicate
//   Ctrl+G = group selection · double-click a group = open it
// ============================================================================
(function (global) {
  'use strict';

  const PIN_COLOR = {
    exec: '#f2f5fa', float: '#7bd389', int: '#3fc7c0', bool: '#f06b6b', string: '#e48cf4',
    vec2: '#9fd25c', vec3: '#f0c04a', vec4: '#f39a4a', any: '#9aa6b8', none: '#666',
  };
  const CAT_COLOR = {
    Events: '#8e2f39', 'Flow Control': '#3a4c68', Scene: '#3f5a86', Physics: '#2c6656', Input: '#6d3f7a',
    Math: '#3a6140', Vector: '#6e5523', String: '#6c3b6d', Logic: '#7a3a3a', Constants: '#4b5563',
    Variables: '#2f5f7c', Conversion: '#55606e', Debug: '#2d5f52', Utility: '#4a4f6a', 'Groups & Functions': '#5b3f86',
    Groups: '#5b3f86',
  };
  const NODE_W = 190;
  const ROW_H = 22;
  const HEAD_H = 26;

  function el(tag, props, ...kids) {
    const e = document.createElement(tag);
    if (props) {
      for (const k in props) {
        const v = props[k];
        if (v == null) continue;
        if (k === 'class') e.className = v;
        else if (k === 'text') e.textContent = v;
        else if (k === 'style') e.style.cssText = v;
        else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
        else e.setAttribute(k, v);
      }
    }
    for (const c of kids) if (c != null) e.append(c);
    return e;
  }
  const SVGNS = 'http://www.w3.org/2000/svg';
  function svg(tag, attrs) {
    const e = document.createElementNS(SVGNS, tag);
    for (const k in attrs) e.setAttribute(k, attrs[k]);
    return e;
  }

  const CSS = `
  .fe-root{flex:1;display:flex;min-width:0;min-height:0;background:#14171d;color:#d7dde6;font:12px system-ui,-apple-system,Segoe UI,sans-serif;position:relative}
  .fe-side{width:230px;flex:0 0 230px;display:flex;flex-direction:column;border-right:1px solid #2a303b;background:#191d24;min-height:0}
  .fe-side h4{margin:8px 8px 4px;font-size:11px;letter-spacing:.06em;text-transform:uppercase;color:#8d97a7;display:flex;align-items:center;gap:6px}
  .fe-side h4 button{margin-left:auto}
  .fe-search{margin:6px 8px;padding:6px 8px;border-radius:4px;border:1px solid #333b48;background:#11141a;color:#e6ebf2;font-size:13px}
  .fe-pal{flex:1;overflow:auto;min-height:80px;padding:0 4px 6px;overscroll-behavior:contain}
  .fe-cat{margin:2px 0}
  .fe-cat>summary{cursor:pointer;padding:4px 6px;border-radius:3px;color:#c5cdd8;font-weight:600;list-style:none;display:flex;align-items:center;gap:6px}
  .fe-cat>summary::before{content:'▸';color:#7b8594}.fe-cat[open]>summary::before{content:'▾'}
  .fe-cat>summary i{width:8px;height:8px;border-radius:2px;display:inline-block}
  .fe-item{padding:4px 8px 4px 22px;border-radius:3px;cursor:grab;color:#d3d9e2;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;touch-action:none}
  .fe-item:hover,.fe-item.hl{background:#283142}
  .fe-item small{color:#7f8998;margin-left:4px}
  .fe-list{padding:0 8px 6px;display:flex;flex-direction:column;gap:2px;max-height:150px;overflow:auto}
  .fe-row{display:flex;align-items:center;gap:4px;padding:3px 4px;border-radius:3px;background:#1f242d}
  .fe-row span{flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
  .fe-row b{font-weight:500;color:#9aa6b8;font-size:11px}
  .fe-prob{color:#f2b36b;padding:2px 8px;font-size:11px}
  .fe-main{flex:1;display:flex;flex-direction:column;min-width:0;min-height:0}
  .fe-bar{display:flex;flex-wrap:wrap;gap:4px;align-items:center;padding:4px 6px;border-bottom:1px solid #2a303b;background:#1b1f27;flex-shrink:0}
  .fe-bar select{max-width:150px}
  .fe-bar button,.fe-side button,.fe-bar select,.fe-pop button{background:#2a313d;color:#dfe5ee;border:1px solid #394253;border-radius:4px;padding:4px 8px;font-size:12px;white-space:nowrap;cursor:pointer}
  .fe-bar button:hover{background:#343d4c}.fe-bar button:disabled{opacity:.45;cursor:default}
  .fe-bar .run{background:#22633f;border-color:#2e7d50}
  .fe-bar .sep{width:1px;align-self:stretch;background:#333b48;margin:0 2px}
  .fe-crumbs{display:flex;gap:4px;align-items:center;color:#9aa6b8;white-space:nowrap}
  .fe-crumbs a{color:#8fc1ff;cursor:pointer}
  .fe-path{color:#9aa6b8;white-space:nowrap}
  .fe-canvas{flex:1;position:relative;overflow:hidden;touch-action:none;background-color:#12151b;background-image:radial-gradient(#262c38 1px,transparent 1px);background-size:20px 20px;cursor:default}
  .fe-world{position:absolute;left:0;top:0;transform-origin:0 0}
  .fe-wires{position:absolute;left:0;top:0;overflow:visible;pointer-events:none}
  .fe-wires path{fill:none;pointer-events:stroke;cursor:pointer}
  .fe-wires path.sel{stroke-width:4 !important;filter:drop-shadow(0 0 3px #8fc1ff)}
  .fe-node{position:absolute;width:${NODE_W}px;background:#1e232c;border:1px solid #39414f;border-radius:7px;box-shadow:0 3px 10px #0007;user-select:none;-webkit-user-select:none}
  .fe-node.sel{border-color:#8fc1ff;box-shadow:0 0 0 2px #8fc1ff66,0 3px 10px #0007}
  .fe-node.ran{box-shadow:0 0 0 3px #4ade80aa,0 3px 12px #000a}
  .fe-node.err{box-shadow:0 0 0 3px #f87171,0 3px 12px #000a}
  .fe-node.off{opacity:.5}
  .fe-node.group{border-style:dashed;border-color:#8b6fd6}
  .fe-head{height:${HEAD_H}px;display:flex;align-items:center;gap:6px;padding:0 8px;border-radius:6px 6px 0 0;font-weight:600;color:#fff;cursor:move;touch-action:none;white-space:nowrap;overflow:hidden}
  .fe-head span{overflow:hidden;text-overflow:ellipsis}
  .fe-head em{margin-left:auto;font-style:normal;font-size:10px;opacity:.8}
  .fe-body{display:flex;padding:4px 0 6px}
  .fe-col{flex:1;min-width:0;display:flex;flex-direction:column}
  .fe-pin{height:${ROW_H}px;display:flex;align-items:center;gap:5px;position:relative;white-space:nowrap}
  .fe-col.in .fe-pin{padding-left:12px}.fe-col.out .fe-pin{padding-right:12px;justify-content:flex-end}
  .fe-dot{position:absolute;width:11px;height:11px;border-radius:50%;border:2px solid;box-sizing:border-box;background:#1e232c;cursor:crosshair;touch-action:none}
  .fe-dot::after{content:'';position:absolute;inset:-8px}
  .fe-dot.on{background:currentColor}
  .fe-dot.exec{border-radius:2px;clip-path:polygon(0 0,60% 0,100% 50%,60% 100%,0 100%)}
  .fe-col.in .fe-dot{left:-6px}.fe-col.out .fe-dot{right:-6px}
  .fe-pin label{color:#c3cad5;overflow:hidden;text-overflow:ellipsis;max-width:110px}
  .fe-pin input{width:54px;background:#12151b;border:1px solid #343c4a;color:#e7ecf3;border-radius:3px;padding:1px 3px;font-size:11px}
  .fe-pin input[type=checkbox]{width:auto}
  .fe-pin input.v3{width:34px}.fe-pin input.txt{width:86px}
  .fe-box{position:absolute;border:1px dashed #8fc1ff;background:#8fc1ff14;pointer-events:none}
  .fe-pop{position:absolute;z-index:20;width:260px;max-height:340px;display:flex;flex-direction:column;background:#1b1f27;border:1px solid #3d4657;border-radius:6px;box-shadow:0 10px 30px #000a}
  .fe-pop .fe-pal{max-height:290px}
  .fe-hint{position:absolute;left:8px;bottom:6px;color:#6f7a8a;font-size:11px;pointer-events:none}
  .fe-err{padding:10px;color:#fca5a5;white-space:pre-wrap}
  .fe-bar .fe-palbtn{display:none}
  @media (max-width:760px){.fe-side{width:180px;flex-basis:180px}.fe-side.collapsed{display:none}.fe-bar .fe-palbtn{display:inline-block}}
  `;

  function create(container, opts) {
    opts = opts || {};
    const command = opts.command;
    if (typeof command !== 'function') {
      container.replaceChildren(el('div', { class: 'fe-err', text: 'FM Flow: no engine command channel (the Wasm editor did not start).' }));
      return { render() {}, load() {}, refresh() {} };
    }
    if (!document.getElementById('fe-css')) document.head.append(el('style', { id: 'fe-css', text: CSS }));

    let catalog = null;       // flow.catalog
    let state = null;         // flow.state .flow
    let view = { x: 40, y: 40, z: 1 };
    let selected = new Set(); // node ids
    let selWire = null;       // {from,fromPin,to,toPin}
    let ran = new Map();      // node id -> count (last run)
    let errNode = -1;
    let catOpen = {};
    let runEvent = 'Ready';

    function log(level, msg) { if (opts.onLog) opts.onLog(level, msg); }
    function exec(id, args) {
      const r = command(id, args || {});
      if (r && r.flow) state = r.flow;
      if (r && !r.ok) log('error', id + ': ' + r.error);
      return r || { ok: false, error: 'no result' };
    }
    function edit(id, args) {
      const r = exec(id, args);
      render();
      return r;
    }

    // ---- layout -----------------------------------------------------------
    const root = el('div', { class: 'fe-root' });
    const side = el('div', { class: 'fe-side' });
    const search = el('input', { class: 'fe-search', type: 'search', placeholder: 'Search nodes…', 'aria-label': 'Search nodes' });
    const pal = el('div', { class: 'fe-pal' });
    const varList = el('div', { class: 'fe-list' });
    const groupList = el('div', { class: 'fe-list' });
    const probList = el('div');
    side.append(
      el('h4', { text: 'Nodes' }), search, pal,
      el('h4', null, 'Variables', el('button', { text: '+', title: 'Add variable', onclick: addVariable })), varList,
      el('h4', null, 'Node groups', el('button', { text: 'Group', title: 'Collapse the selected nodes into a group (Ctrl+G)', onclick: () => collapseGroup() })), groupList,
      probList,
    );
    const main = el('div', { class: 'fe-main' });
    const bar = el('div', { class: 'fe-bar' });
    // Phones: the palette starts hidden so the graph gets the full width; long-press or
    // double-tap the canvas (or this button) to add nodes.
    const narrow = typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(max-width:760px)').matches;
    if (narrow) side.classList.add('collapsed');
    const palBtn = el('button', { class: 'fe-palbtn', text: 'Nodes ☰', title: 'Show / hide the node palette' });
    palBtn.addEventListener('click', () => { side.classList.toggle('collapsed'); requestAnimationFrame(applyView); });
    bar.append(palBtn);
    const canvas = el('div', { class: 'fe-canvas', tabindex: '0' });
    const world = el('div', { class: 'fe-world' });
    const wires = svg('svg', { class: 'fe-wires', width: '1', height: '1' });
    world.append(wires);
    canvas.append(world, el('div', { class: 'fe-hint', text: 'drag pins to connect · drag a pin into space to add · double-click to add · Shift-drag to select' }));
    main.append(bar, canvas);
    root.append(side, main);
    container.replaceChildren(root);

    // ---- toolbar ------------------------------------------------------------
    const btn = (text, title, fn, cls) => el('button', { text, title, onclick: fn, class: cls || null });
    const presetSel = el('select', { title: 'New graph from a preset' });
    const eventSel = el('select', { title: 'Event to fire in a test run' });
    const crumbs = el('span', { class: 'fe-crumbs' });
    const pathLbl = el('span', { class: 'fe-path' });
    const bUndo = btn('Undo', 'Undo (Ctrl+Z)', () => edit('flow.undo'));
    const bRedo = btn('Redo', 'Redo (Ctrl+Y)', () => edit('flow.redo'));
    const bExpand = btn('Expand group', 'Expand the selected group back into nodes', () => expandGroup());
    bar.append(
      presetSel, btn('New', 'New graph from the preset', () => {
        const path = state && state.path ? state.path : 'res://main.flow';
        if (edit('flow.new', { preset: presetSel.value, path }).ok) { selected.clear(); frameAll(); }
      }),
      btn('Open…', 'Open a .flow file from the project', openDialog),
      btn('Save', 'Save the graph (Ctrl+S)', save),
      el('span', { class: 'sep' }), bUndo, bRedo,
      el('span', { class: 'sep' }), eventSel, btn('▶ Test run', 'Fire the event on a copy of the graph (the scene is not changed)', testRun, 'run'),
      btn('Attach to node', 'Run this graph on the selected scene node when the game plays', () => {
        if (save()) edit('flow.attach');
      }),
      el('span', { class: 'sep' }), btn('Group', 'Collapse selection to a node group (Ctrl+G)', () => collapseGroup()), bExpand,
      btn('Frame', 'Frame all nodes (F)', frameAll), el('span', { class: 'sep' }), crumbs, pathLbl,
    );
    for (const ev of ['Ready', 'Process', 'PhysicsProcess', 'KeyPressed:space', 'BodyEntered']) eventSel.append(el('option', { value: ev, text: ev }));
    eventSel.addEventListener('change', () => { runEvent = eventSel.value; });

    function save() {
      const r = edit('flow.save', { path: state ? state.path : 'res://main.flow' });
      if (r.ok) log('info', 'saved ' + r.path);
      return r.ok;
    }
    function openDialog() {
      const files = (opts.getFiles ? opts.getFiles() : []).filter((p) => /\.flow$/i.test(p));
      if (!files.length) { log('warning', 'no .flow files in the project yet — Save creates one'); return; }
      showPicker('Open .flow', files, (p) => load(p));
    }
    function testRun() {
      const r = exec('flow.run', { event: runEvent });
      ran = new Map(Object.entries((r && r.trace) || {}).map(([k, v]) => [Number(k), v]));
      errNode = r && !r.ok && r.errorNode != null ? r.errorNode : -1;
      if (r && r.ok) {
        for (const l of r.log || []) log('info', l);
        log('info', `test run '${runEvent}': ${r.handlers} handler(s), ${r.steps} steps`);
      }
      render();
      setTimeout(() => { ran = new Map(); render(); }, 1400);
    }

    // ---- palette ------------------------------------------------------------
    function catalogNodes() { return (catalog && catalog.nodes) || []; }
    function metaOf(type) { return catalogNodes().find((n) => n.type === type); }
    function colorOf(node) {
      if (node.type === 'MacroInstance' || node.type === 'MacroInputs' || node.type === 'MacroOutputs') return CAT_COLOR.Groups;
      const m = metaOf(node.type);
      return CAT_COLOR[(m && m.category) || ''] || '#4b5563';
    }
    function matches(n, q) {
      if (!q) return true;
      const hay = (n.label + ' ' + n.type + ' ' + n.category + ' ' + (n.keywords || '') + ' ' + (n.description || '')).toLowerCase();
      return q.toLowerCase().split(/\s+/).every((w) => hay.includes(w));
    }
    function fillPalette(target, q, onPick, filter) {
      target.replaceChildren();
      const byCat = new Map();
      for (const n of catalogNodes()) {
        if (!matches(n, q) || (filter && !filter(n))) continue;
        if (!byCat.has(n.category)) byCat.set(n.category, []);
        byCat.get(n.category).push(n);
      }
      if (!byCat.size) { target.append(el('div', { class: 'fe-prob', text: 'No node matches.' })); return; }
      for (const [cat, list] of byCat) {
        const d = el('details', { class: 'fe-cat' });
        d.open = !!q || catOpen[cat] || byCat.size === 1;
        d.addEventListener('toggle', () => { if (!q) catOpen[cat] = d.open; });
        d.append(el('summary', null, el('i', { style: 'background:' + (CAT_COLOR[cat] || '#555') }), cat + ' (' + list.length + ')'));
        for (const n of list) {
          const it = el('div', { class: 'fe-item', title: n.description, 'data-type': n.type }, n.label, el('small', { text: n.exec ? '' : 'pure' }));
          it.addEventListener('click', () => onPick(n));
          if (target === pal) it.addEventListener('pointerdown', (e) => startPaletteDrag(e, n));
          d.append(it);
        }
        target.append(d);
      }
    }
    search.addEventListener('input', () => fillPalette(pal, search.value, (n) => addAtCenter(n.type)));
    search.addEventListener('keydown', (e) => {
      if (e.key === 'Enter') {
        const first = pal.querySelector('.fe-item');
        if (first) addAtCenter(first.getAttribute('data-type'));
      }
    });

    function toWorld(cx, cy) {
      const r = canvas.getBoundingClientRect();
      return { x: (cx - r.left - view.x) / view.z, y: (cy - r.top - view.y) / view.z };
    }
    // Palette click: Blueprint-style chaining. With one node selected the new
    // node goes to its right and, when both are exec nodes, its first free exec
    // output is wired to the new node (OnReady -> Branch -> Print in 3 clicks).
    // Otherwise it lands in the view centre, nudged off any node already there.
    function addAtCenter(type, extra) {
      const g = graph();
      const meta = metaOf(type);
      let x, y;
      extra = Object.assign({}, extra || {});
      const sel = selected.size === 1 ? nodeById([...selected][0]) : null;
      if (sel) {
        const sp = sel.pos || [0, 0];
        x = sp[0] + NODE_W + 70; y = sp[1];
        if (meta && meta.exec && !meta.event && !extra.fromNode) {
          const si = g.nodes.indexOf(sel), used = connectedOutputs(g);
          const k = sel.outputs.findIndex((pin, i) => pin.type === 'exec' && !used.has(si + ':' + i));
          if (k >= 0) { extra.fromNode = sel.id; extra.fromPin = k; }
        }
      } else {
        const r = canvas.getBoundingClientRect();
        const p = toWorld(r.left + r.width / 2 - NODE_W / 2, r.top + r.height / 3);
        x = p.x; y = p.y;
      }
      const hOf = (n) => HEAD_H + 10 + Math.max(n.inputs.length, n.outputs.length, 1) * ROW_H;
      const newH = HEAD_H + 10 + Math.max(meta ? Math.max((meta.inputs || []).length, (meta.outputs || []).length) : 1, 1) * ROW_H;
      const hit = (px, py) => g.nodes.find((n) => {
        const q = n.pos || [0, 0];
        return px < q[0] + NODE_W + 16 && px + NODE_W + 16 > q[0] && py < q[1] + hOf(n) + 16 && py + newH + 16 > q[1];
      });
      for (let i = 0, o; i < 60 && (o = hit(x, y)); i++) y = (o.pos || [0, 0])[1] + hOf(o) + 24;
      const r = addNode(type, x, y, extra);
      if (r.ok) ensureVisible(r.id);
      return r;
    }
    function ensureVisible(id) {
      const n = nodeById(id);
      if (!n) return;
      const r = canvas.getBoundingClientRect();
      if (r.width < 50) return;
      const p = n.pos || [0, 0];
      const sx = p[0] * view.z + view.x, sy = p[1] * view.z + view.y;
      // pan just enough to bring the node fully into view (keeps its neighbours visible)
      const w = NODE_W * view.z, h = 90 * view.z;
      let dx = 0, dy = 0;
      if (sx + w > r.width - 12) dx = r.width - 12 - (sx + w);
      if (sx + dx < 12) dx = 12 - sx;
      if (sy + h > r.height - 12) dy = r.height - 12 - (sy + h);
      if (sy + dy < 12) dy = 12 - sy;
      if (dx || dy) { view.x += dx; view.y += dy; applyView(); }
    }
    function addNode(type, x, y, extra) {
      const r = edit('flow.add', Object.assign({ type, x: Math.round(x), y: Math.round(y) }, extra || {}));
      if (r.ok) { selected = new Set([r.id]); render(); }
      return r;
    }
    function startPaletteDrag(e, n) {
      if (e.button !== 0) return;
      const sx = e.clientX, sy = e.clientY;
      let ghost = null;
      const move = (ev) => {
        if (!ghost && Math.hypot(ev.clientX - sx, ev.clientY - sy) > 6) {
          ghost = el('div', { class: 'fe-item hl', style: 'position:fixed;z-index:99;pointer-events:none;padding-left:8px', text: n.label });
          document.body.append(ghost);
        }
        if (ghost) { ghost.style.left = ev.clientX + 8 + 'px'; ghost.style.top = ev.clientY + 8 + 'px'; }
      };
      const up = (ev) => {
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        if (!ghost) return;
        ghost.remove();
        const r = canvas.getBoundingClientRect();
        if (ev.clientX >= r.left && ev.clientX <= r.right && ev.clientY >= r.top && ev.clientY <= r.bottom) {
          const p = toWorld(ev.clientX, ev.clientY);
          addNode(n.type, p.x - 20, p.y - 10);
        }
      };
      window.addEventListener('pointermove', move);
      window.addEventListener('pointerup', up);
    }

    // Quick-add popup (double-click / long-press / pin dropped in space)
    let pop = null;
    function closePop() { if (pop) { pop.remove(); pop = null; } }
    function quickAdd(clientX, clientY, from) {
      closePop();
      const r = canvas.getBoundingClientRect();
      const wpos = toWorld(clientX, clientY);
      const q = el('input', { class: 'fe-search', type: 'search', placeholder: from ? 'Add connected node…' : 'Add node…' });
      const list = el('div', { class: 'fe-pal' });
      pop = el('div', { class: 'fe-pop', style: `left:${Math.min(clientX - r.left, r.width - 265)}px;top:${Math.min(clientY - r.top, Math.max(0, r.height - 345))}px` }, q, list);
      const pinType = from ? from.type : null;
      const filter = from ? (n) => (from.input ? n.outputs : n.inputs).some((p) => compatible(from.input ? p.type : pinType, from.input ? pinType : p.type)) : null;
      const pick = (n) => {
        closePop();
        const extra = from && !from.input ? { fromNode: from.node, fromPin: from.pin } : {};
        const res = addNode(n.type, wpos.x, wpos.y, extra);
        if (res.ok && from && from.input) {
          // connect the new node's first compatible output into the pin
          const nn = nodeById(res.id);
          if (nn) {
            const k = nn.outputs.findIndex((p) => compatible(p.type, pinType));
            if (k >= 0) edit('flow.connect', { from: res.id, fromPin: k, to: from.node, toPin: from.pin });
          }
        }
      };
      q.addEventListener('input', () => fillPalette(list, q.value, pick, filter));
      q.addEventListener('keydown', (e) => {
        if (e.key === 'Escape') closePop();
        if (e.key === 'Enter') { const first = list.querySelector('.fe-item'); if (first) pick(metaOf(first.getAttribute('data-type'))); }
      });
      fillPalette(list, '', pick, filter);
      canvas.append(pop);
      setTimeout(() => q.focus(), 0);
    }
    function compatible(src, dst) {
      if (src === 'exec' || dst === 'exec') return src === dst;
      if (src === 'any' || dst === 'any' || src === dst) return true;
      const num = (t) => t === 'float' || t === 'int' || t === 'bool';
      return (num(src) && num(dst)) || dst === 'string';
    }
    function showPicker(title, items, onPick) {
      closePop();
      const list = el('div', { class: 'fe-pal' });
      for (const it of items) list.append(el('div', { class: 'fe-item', text: it, onclick: () => { closePop(); onPick(it); } }));
      pop = el('div', { class: 'fe-pop', style: 'left:12px;top:12px' }, el('h4', { text: title, style: 'margin:8px' }), list,
        el('button', { text: 'Cancel', style: 'margin:6px', onclick: closePop }));
      canvas.append(pop);
    }

    // ---- variables / groups / problems ------------------------------------
    function addVariable() {
      closePop();
      const name = el('input', { class: 'fe-search', placeholder: 'name (e.g. speed)' });
      const type = el('select', { style: 'margin:0 8px' });
      for (const t of ['float', 'int', 'bool', 'string', 'vec3', 'vec2', 'vec4']) type.append(el('option', { value: t, text: t }));
      const ok = el('button', { text: 'Add', style: 'margin:8px', onclick: () => {
        const r = edit('flow.var.add', { name: name.value.trim(), type: type.value });
        if (r.ok) closePop();
      } });
      pop = el('div', { class: 'fe-pop', style: 'left:12px;top:12px;max-height:none' }, el('h4', { text: 'New variable', style: 'margin:8px' }), name, type, ok,
        el('button', { text: 'Cancel', style: 'margin:0 8px 8px', onclick: closePop }));
      canvas.append(pop);
      setTimeout(() => name.focus(), 0);
    }
    function renderSide() {
      varList.replaceChildren();
      for (const v of (state && state.variables) || []) {
        varList.append(el('div', { class: 'fe-row', title: v.description || '' },
          el('i', { style: `width:8px;height:8px;border-radius:50%;background:${PIN_COLOR[v.type] || '#999'}` }),
          el('span', { text: v.name }), el('b', { text: v.type }),
          el('button', { text: 'Get', title: 'Add a Get node', onclick: () => addAtCenter('GetVar', { variable: v.name }) }),
          el('button', { text: 'Set', title: 'Add a Set node', onclick: () => addAtCenter('SetVar', { variable: v.name }) }),
          el('button', { text: '×', title: 'Delete variable', onclick: () => edit('flow.var.remove', { name: v.name }) })));
      }
      if (!varList.childElementCount) varList.append(el('div', { class: 'fe-prob', style: 'color:#7f8998', text: 'No variables.' }));
      groupList.replaceChildren();
      for (const g of (state && state.groups) || []) {
        groupList.append(el('div', { class: 'fe-row', title: `${g.nodes} nodes · used ${g.instances}×` },
          el('span', { text: g.name }), el('b', { text: g.instances + '×' }),
          el('button', { text: 'Open', onclick: () => enterScope('group:' + g.name) }),
          el('button', { text: '+', title: 'Add another instance of this group', onclick: () => addAtCenter('MacroInstance', { group: g.name }) })));
      }
      if (!groupList.childElementCount) groupList.append(el('div', { class: 'fe-prob', style: 'color:#7f8998', text: 'Select nodes, then Group.' }));
      probList.replaceChildren();
      for (const p of (state && state.problems) || []) probList.append(el('div', { class: 'fe-prob', text: '⚠ ' + p }));
    }
    function enterScope(scope) {
      selected.clear();
      selWire = null;
      edit('flow.enter', { scope });
      frameAll();
    }
    function collapseGroup() {
      if (!selected.size) { log('warning', 'select the nodes to group first (Shift-drag or Ctrl-click)'); return; }
      const used = new Set(((state && state.groups) || []).map((g) => g.name));
      let name = 'Group';
      for (let i = 2; used.has(name); ++i) name = 'Group' + i;
      const r = edit('flow.group.collapse', { ids: [...selected], name });
      if (r.ok) { selected = new Set([r.id]); log('info', `collapsed into node group '${name}' (double-click it to edit)`); render(); }
    }
    function expandGroup() {
      const inst = [...selected].map(nodeById).find((n) => n && n.type === 'MacroInstance');
      if (!inst) { log('warning', 'select a group node to expand'); return; }
      const r = edit('flow.group.expand', { id: inst.id });
      if (r.ok) { selected = new Set(r.ids || []); render(); }
    }

    // ---- graph view -----------------------------------------------------------
    function graph() { return (state && state.graph) || { nodes: [], wires: [] }; }
    function nodeById(id) { return graph().nodes.find((n) => n.id === id); }
    const nodeEls = new Map(); // id -> element
    function pinAnchor(node, input, pin) {
      const p = node.pos || [0, 0];
      const y = p[1] + HEAD_H + 4 + pin * ROW_H + ROW_H / 2;
      return { x: input ? p[0] : p[0] + NODE_W, y };
    }
    function wirePath(a, b) {
      const dx = Math.max(40, Math.abs(b.x - a.x) * 0.5);
      return `M${a.x},${a.y} C${a.x + dx},${a.y} ${b.x - dx},${b.y} ${b.x},${b.y}`;
    }
    function connectedInputs(g) {
      const s = new Set();
      for (const w of g.wires) s.add(w.targetNode + ':' + w.targetPin);
      return s;
    }
    function connectedOutputs(g) {
      const s = new Set();
      for (const w of g.wires) s.add(w.sourceNode + ':' + w.sourcePin);
      return s;
    }

    function valueEditor(node, pin, idx) {
      const t = pin.valueType && pin.type === 'any' ? pin.valueType : pin.type;
      const set = (value) => edit('flow.set', { id: node.id, pin: pin.name, value });
      const stop = (e) => e.stopPropagation();
      if (t === 'bool') {
        const c = el('input', { type: 'checkbox', onpointerdown: stop });
        c.checked = !!pin.value;
        c.addEventListener('change', () => set(c.checked));
        return c;
      }
      if (t === 'float' || t === 'int') {
        const i = el('input', { type: 'number', step: t === 'int' ? '1' : 'any', onpointerdown: stop });
        i.value = pin.value != null ? String(pin.value) : '0';
        i.addEventListener('change', () => { const v = Number(i.value); if (Number.isFinite(v)) set(t === 'int' ? Math.round(v) : v); });
        return i;
      }
      if (t === 'string' || (t === 'any' && pin.value == null)) {
        const i = el('input', { class: 'txt', type: 'text', onpointerdown: stop, placeholder: pin.name === 'node' ? 'self' : '' });
        i.value = pin.value != null ? String(pin.value) : '';
        i.addEventListener('change', () => set(i.value));
        return i;
      }
      if (t === 'vec2' || t === 'vec3' || t === 'vec4') {
        const n = t === 'vec2' ? 2 : t === 'vec3' ? 3 : 4;
        const vals = Array.isArray(pin.value) ? pin.value.slice() : new Array(n).fill(0);
        const wrap = el('span', { style: 'display:flex;gap:2px' });
        for (let k = 0; k < n; ++k) {
          const i = el('input', { class: 'v3', type: 'number', step: 'any', onpointerdown: stop });
          i.value = String(vals[k] != null ? vals[k] : 0);
          i.addEventListener('change', () => { vals[k] = Number(i.value) || 0; set(vals.slice()); });
          wrap.append(i);
        }
        return wrap;
      }
      void idx;
      return null;
    }

    function render() {
      if (!state) return;
      const g = graph();
      // toolbar
      presetSel.replaceChildren(...(state.presets || []).map((p) => el('option', { value: p, text: 'Preset: ' + p })));
      bUndo.disabled = !state.canUndo;
      bRedo.disabled = !state.canRedo;
      bExpand.disabled = ![...selected].some((id) => { const n = nodeById(id); return n && n.type === 'MacroInstance'; });
      crumbs.replaceChildren(el('a', { text: 'Main graph', onclick: () => enterScope('') }));
      if (state.scope) crumbs.append(' › ', el('span', { text: state.scope.replace(/^group:/, 'Group: ').replace(/^fn:/, 'Function: ') }));
      pathLbl.textContent = state.path + (state.dirty ? ' *' : '');
      renderSide();
      // nodes
      for (const [, e] of nodeEls) e.remove();
      nodeEls.clear();
      const cin = connectedInputs(g), cout = connectedOutputs(g);
      g.nodes.forEach((n, index) => {
        const p = n.pos || [0, 0];
        const isGroup = n.type === 'MacroInstance';
        const e = el('div', {
          class: 'fe-node' + (selected.has(n.id) ? ' sel' : '') + (ran.has(n.id) ? ' ran' : '') + (errNode === n.id ? ' err' : '') +
            (n.mode === 'disabled' ? ' off' : '') + (isGroup ? ' group' : ''),
          style: `left:${p[0]}px;top:${p[1]}px`, 'data-id': String(n.id),
        });
        const meta = metaOf(n.type);
        const head = el('div', { class: 'fe-head', style: 'background:' + colorOf(n), title: (meta && meta.description) || n.type },
          el('span', { text: (isGroup ? '▣ ' : '') + n.label }), ran.has(n.id) ? el('em', { text: '×' + ran.get(n.id) }) : null);
        const ins = el('div', { class: 'fe-col in' }), outs = el('div', { class: 'fe-col out' });
        n.inputs.forEach((pin, k) => {
          const on = cin.has(index + ':' + k);
          const dot = el('i', { class: 'fe-dot' + (pin.type === 'exec' ? ' exec' : '') + (on ? ' on' : ''), style: 'color:' + (PIN_COLOR[pin.type] || '#999') + ';border-color:' + (PIN_COLOR[pin.type] || '#999'), title: pin.name + ' : ' + pin.type });
          dot.addEventListener('pointerdown', (ev) => startWire(ev, { node: n.id, pin: k, input: true, type: pin.type, index }));
          const row = el('div', { class: 'fe-pin' }, dot, el('label', { text: pin.type === 'exec' && pin.name === 'exec' ? '' : pin.name }));
          if (!on && pin.type !== 'exec') { const ve = valueEditor(n, pin, k); if (ve) row.append(ve); }
          ins.append(row);
        });
        n.outputs.forEach((pin, k) => {
          const on = cout.has(index + ':' + k);
          const dot = el('i', { class: 'fe-dot' + (pin.type === 'exec' ? ' exec' : '') + (on ? ' on' : ''), style: 'color:' + (PIN_COLOR[pin.type] || '#999') + ';border-color:' + (PIN_COLOR[pin.type] || '#999'), title: pin.name + ' : ' + pin.type });
          dot.addEventListener('pointerdown', (ev) => startWire(ev, { node: n.id, pin: k, input: false, type: pin.type, index }));
          outs.append(el('div', { class: 'fe-pin' }, el('label', { text: pin.type === 'exec' && (pin.name === 'then' || pin.name === 'exec') ? '' : pin.name }), dot));
        });
        // keep pin rows aligned with pinAnchor(): pad the shorter column
        const rows = Math.max(n.inputs.length, n.outputs.length, 1);
        while (ins.childElementCount < rows) ins.append(el('div', { class: 'fe-pin' }));
        while (outs.childElementCount < rows) outs.append(el('div', { class: 'fe-pin' }));
        e.append(head, el('div', { class: 'fe-body' }, ins, outs));
        head.addEventListener('pointerdown', (ev) => startNodeDrag(ev, n));
        e.addEventListener('pointerdown', (ev) => { if (ev.target === e) startNodeDrag(ev, n); });
        e.addEventListener('dblclick', (ev) => {
          ev.stopPropagation();
          if (isGroup && n.params && n.params.macro) enterScope('group:' + n.params.macro);
        });
        world.append(e);
        nodeEls.set(n.id, e);
      });
      drawWires();
      applyView();
    }
    function drawWires(extra) {
      const g = graph();
      wires.replaceChildren();
      for (const w of g.wires) {
        const s = g.nodes[w.sourceNode], t = g.nodes[w.targetNode];
        if (!s || !t) continue;
        const a = livePinAnchor(s, false, w.sourcePin), b = livePinAnchor(t, true, w.targetPin);
        const type = (s.outputs[w.sourcePin] || {}).type || 'any';
        const isSel = selWire && selWire.from === s.id && selWire.fromPin === w.sourcePin && selWire.to === t.id && selWire.toPin === w.targetPin;
        const path = svg('path', { d: wirePath(a, b), stroke: PIN_COLOR[type] || '#999', 'stroke-width': type === 'exec' ? '3' : '2.2', class: isSel ? 'sel' : '' });
        if (ran.has(s.id) && ran.has(t.id)) path.setAttribute('stroke-dasharray', type === 'exec' ? '8 4' : '');
        path.addEventListener('pointerdown', (ev) => {
          ev.stopPropagation();
          selWire = { from: s.id, fromPin: w.sourcePin, to: t.id, toPin: w.targetPin };
          selected.clear();
          render();
          canvas.focus();
        });
        path.addEventListener('dblclick', (ev) => { ev.stopPropagation(); selWire = null; edit('flow.disconnect', { from: s.id, fromPin: w.sourcePin, to: t.id, toPin: w.targetPin }); });
        wires.append(path);
      }
      if (extra) wires.append(extra);
    }
    const dragOffset = new Map(); // id -> {dx,dy} while dragging
    function livePinAnchor(node, input, pin) {
      const a = pinAnchor(node, input, pin);
      const d = dragOffset.get(node.id);
      return d ? { x: a.x + d.dx, y: a.y + d.dy } : a;
    }
    function applyView() {
      world.style.transform = `translate(${view.x}px,${view.y}px) scale(${view.z})`;
      canvas.style.backgroundSize = `${20 * view.z}px ${20 * view.z}px`;
      canvas.style.backgroundPosition = `${view.x}px ${view.y}px`;
    }
    let framePending = false;
    function frameAll() {
      const g = graph();
      // Hidden (display:none) canvases report 0x0: frame when first shown instead.
      if (canvas.getBoundingClientRect().width < 50) { framePending = true; return; }
      framePending = false;
      if (!g.nodes.length) { view = { x: 40, y: 40, z: 1 }; applyView(); return; }
      let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
      for (const n of g.nodes) {
        const p = n.pos || [0, 0];
        const h = HEAD_H + 10 + Math.max(n.inputs.length, n.outputs.length, 1) * ROW_H;
        x0 = Math.min(x0, p[0]); y0 = Math.min(y0, p[1]); x1 = Math.max(x1, p[0] + NODE_W); y1 = Math.max(y1, p[1] + h);
      }
      const r = canvas.getBoundingClientRect();
      const w = Math.max(200, r.width), h = Math.max(200, r.height);
      const z = Math.max(0.45, Math.min(1, Math.min((w - 60) / (x1 - x0), (h - 60) / (y1 - y0))));
      view = { z, x: (w - (x1 - x0) * z) / 2 - x0 * z, y: (h - (y1 - y0) * z) / 2 - y0 * z };
      applyView();
    }

    // ---- pointer interaction ------------------------------------------------
    function startNodeDrag(ev, n) {
      if (ev.button !== 0 && ev.pointerType === 'mouse') return;
      ev.stopPropagation();
      closePop();
      selWire = null;
      if (ev.ctrlKey || ev.metaKey || ev.shiftKey) {
        if (selected.has(n.id)) selected.delete(n.id); else selected.add(n.id);
        render();
        return;
      }
      if (!selected.has(n.id)) { selected = new Set([n.id]); render(); }
      const sx = ev.clientX, sy = ev.clientY;
      let moved = false;
      const ids = [...selected];
      const move = (e) => {
        const dx = (e.clientX - sx) / view.z, dy = (e.clientY - sy) / view.z;
        if (!moved && Math.hypot(dx, dy) < 3) return;
        moved = true;
        for (const id of ids) {
          const node = nodeById(id), elx = nodeEls.get(id);
          if (!node || !elx) continue;
          dragOffset.set(id, { dx, dy });
          const p = node.pos || [0, 0];
          elx.style.left = p[0] + dx + 'px';
          elx.style.top = p[1] + dy + 'px';
        }
        drawWires();
      };
      const up = (e) => {
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        window.removeEventListener('pointercancel', up);
        const offs = new Map(dragOffset);
        dragOffset.clear();
        if (!moved) return;
        const moves = ids.map((id) => {
          const node = nodeById(id), d = offs.get(id) || { dx: 0, dy: 0 };
          const p = (node && node.pos) || [0, 0];
          return [id, Math.round(p[0] + d.dx), Math.round(p[1] + d.dy)];
        });
        void e;
        edit('flow.move', { moves });
      };
      window.addEventListener('pointermove', move);
      window.addEventListener('pointerup', up);
      window.addEventListener('pointercancel', up);
    }

    function startWire(ev, from) {
      ev.stopPropagation();
      ev.preventDefault();
      closePop();
      if (ev.altKey) { edit('flow.disconnect_pin', { node: from.node, pin: from.pin, input: from.input }); return; }
      const node = nodeById(from.node);
      const a = livePinAnchor(node, from.input, from.pin);
      const temp = svg('path', { stroke: PIN_COLOR[from.type] || '#999', 'stroke-width': '2.5', 'stroke-dasharray': '6 4', fill: 'none' });
      drawWires(temp);
      const move = (e) => {
        const p = toWorld(e.clientX, e.clientY);
        temp.setAttribute('d', from.input ? wirePath(p, a) : wirePath(a, p));
      };
      const up = (e) => {
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        window.removeEventListener('pointercancel', up);
        temp.remove();
        const target = document.elementFromPoint(e.clientX, e.clientY);
        const dot = target && target.closest ? target.closest('.fe-dot') : null;
        if (dot) {
          const nodeEl = dot.closest('.fe-node');
          const toId = Number(nodeEl.getAttribute('data-id'));
          const isIn = !!dot.closest('.fe-col.in');
          const col = dot.closest('.fe-col');
          const k = [...col.children].indexOf(dot.parentElement);
          if (isIn === from.input) { log('warning', 'connect an output to an input'); render(); return; }
          if (from.input) edit('flow.connect', { from: toId, fromPin: k, to: from.node, toPin: from.pin });
          else edit('flow.connect', { from: from.node, fromPin: from.pin, to: toId, toPin: k });
          return;
        }
        const r = canvas.getBoundingClientRect();
        if (e.clientX >= r.left && e.clientX <= r.right && e.clientY >= r.top && e.clientY <= r.bottom && e.type !== 'pointercancel') {
          quickAdd(e.clientX, e.clientY, from);
        }
        drawWires();
      };
      window.addEventListener('pointermove', move);
      window.addEventListener('pointerup', up);
      window.addEventListener('pointercancel', up);
    }

    // canvas: pan / box select / long-press quick add / pinch zoom
    const touches = new Map();
    let pinch = null;
    canvas.addEventListener('pointerdown', (ev) => {
      if (ev.target.closest('.fe-node') || ev.target.closest('.fe-pop') || ev.target.tagName === 'path') return;
      closePop();
      canvas.focus();
      touches.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
      if (touches.size === 2) {
        const [p1, p2] = [...touches.values()];
        pinch = { d: Math.hypot(p1.x - p2.x, p1.y - p2.y), z: view.z, cx: (p1.x + p2.x) / 2, cy: (p1.y + p2.y) / 2, vx: view.x, vy: view.y };
        return;
      }
      const sx = ev.clientX, sy = ev.clientY, vx = view.x, vy = view.y;
      const boxSel = ev.shiftKey;
      let box = null, moved = false;
      if (!boxSel) { selected.clear(); selWire = null; }
      const longPress = ev.pointerType !== 'mouse' ? setTimeout(() => { if (!moved && touches.size === 1) quickAdd(sx, sy, null); }, 550) : null;
      const move = (e) => {
        if (touches.has(e.pointerId)) touches.set(e.pointerId, { x: e.clientX, y: e.clientY });
        if (pinch && touches.size === 2) {
          const [p1, p2] = [...touches.values()];
          const d = Math.hypot(p1.x - p2.x, p1.y - p2.y);
          zoomAt(pinch.cx, pinch.cy, Math.max(0.25, Math.min(2.5, pinch.z * d / pinch.d)) / view.z);
          return;
        }
        if (Math.hypot(e.clientX - sx, e.clientY - sy) > 4) moved = true;
        if (boxSel) {
          const r = canvas.getBoundingClientRect();
          if (!box) { box = el('div', { class: 'fe-box' }); canvas.append(box); }
          const x0 = Math.min(sx, e.clientX) - r.left, y0 = Math.min(sy, e.clientY) - r.top;
          box.style.cssText = `left:${x0}px;top:${y0}px;width:${Math.abs(e.clientX - sx)}px;height:${Math.abs(e.clientY - sy)}px`;
        } else {
          view.x = vx + e.clientX - sx;
          view.y = vy + e.clientY - sy;
          applyView();
        }
      };
      const up = (e) => {
        touches.delete(e.pointerId);
        if (touches.size < 2) pinch = null;
        if (touches.size) return;
        clearTimeout(longPress);
        window.removeEventListener('pointermove', move);
        window.removeEventListener('pointerup', up);
        window.removeEventListener('pointercancel', up);
        if (box) {
          const a = toWorld(Math.min(sx, e.clientX), Math.min(sy, e.clientY));
          const b = toWorld(Math.max(sx, e.clientX), Math.max(sy, e.clientY));
          for (const n of graph().nodes) {
            const p = n.pos || [0, 0];
            if (p[0] + NODE_W > a.x && p[0] < b.x && p[1] + HEAD_H > a.y && p[1] < b.y) selected.add(n.id);
          }
          box.remove();
        }
        render();
      };
      window.addEventListener('pointermove', move);
      window.addEventListener('pointerup', up);
      window.addEventListener('pointercancel', up);
    });
    canvas.addEventListener('dblclick', (ev) => {
      if (ev.target.closest('.fe-node') || ev.target.closest('.fe-pop')) return;
      quickAdd(ev.clientX, ev.clientY, null);
    });
    function zoomAt(cx, cy, f) {
      const r = canvas.getBoundingClientRect();
      const nz = Math.max(0.25, Math.min(2.5, view.z * f));
      const px = cx - r.left, py = cy - r.top;
      view.x = px - (px - view.x) * (nz / view.z);
      view.y = py - (py - view.y) * (nz / view.z);
      view.z = nz;
      applyView();
    }
    canvas.addEventListener('wheel', (ev) => {
      if (ev.target.closest('.fe-pop')) return;
      ev.preventDefault();
      if (ev.ctrlKey || Math.abs(ev.deltaY) > Math.abs(ev.deltaX) * 2 && !ev.shiftKey) zoomAt(ev.clientX, ev.clientY, ev.deltaY < 0 ? 1.1 : 1 / 1.1);
      else { view.x -= ev.deltaX; view.y -= ev.deltaY; applyView(); }
    }, { passive: false });
    canvas.addEventListener('keydown', (ev) => {
      if (ev.target.tagName === 'INPUT') return;
      const mod = ev.ctrlKey || ev.metaKey;
      if (ev.key === 'Delete' || ev.key === 'Backspace') {
        ev.preventDefault();
        if (selWire) { const w = selWire; selWire = null; edit('flow.disconnect', w); }
        else if (selected.size) { const ids = [...selected]; selected.clear(); edit('flow.remove', { ids }); }
      } else if (mod && ev.key.toLowerCase() === 'z') { ev.preventDefault(); edit(ev.shiftKey ? 'flow.redo' : 'flow.undo'); }
      else if (mod && ev.key.toLowerCase() === 'y') { ev.preventDefault(); edit('flow.redo'); }
      else if (mod && ev.key.toLowerCase() === 's') { ev.preventDefault(); save(); }
      else if (mod && ev.key.toLowerCase() === 'g') { ev.preventDefault(); collapseGroup(); }
      else if (mod && ev.key.toLowerCase() === 'd') {
        ev.preventDefault();
        if (selected.size) { const r = edit('flow.duplicate', { ids: [...selected] }); if (r.ok) { selected = new Set(r.ids); render(); } }
      } else if (mod && ev.key.toLowerCase() === 'a') { ev.preventDefault(); selected = new Set(graph().nodes.map((n) => n.id)); render(); }
      else if (ev.key === 'Escape') { closePop(); selected.clear(); selWire = null; render(); }
      else if (ev.key === 'f' || ev.key === 'F') frameAll();
      else if (ev.key === ' ' && !mod) { ev.preventDefault(); const r = canvas.getBoundingClientRect(); quickAdd(r.left + r.width / 2, r.top + r.height / 3, null); }
    });

    // ---- boot ---------------------------------------------------------------
    function init() {
      const c = command('flow.catalog', {});
      if (!c || !c.ok) {
        root.replaceChildren(el('div', { class: 'fe-err', text: 'FM Flow: flow.catalog failed: ' + ((c && c.error) || 'no result') }));
        return false;
      }
      catalog = c.catalog;
      catOpen = { Events: true, Scene: true };
      fillPalette(pal, '', (n) => addAtCenter(n.type));
      const s = command('flow.state', {});
      if (s && s.ok) state = s.flow;
      render();
      requestAnimationFrame(frameAll);
      return true;
    }
    function load(path) {
      const r = edit('flow.open', { path });
      if (r.ok) { selected.clear(); frameAll(); }
      return r;
    }
    init();
    return {
      render() {
        const s = command('flow.state', {});
        if (s && s.ok) state = s.flow;
        render();
        if (framePending) requestAnimationFrame(frameAll);
      },
      load,
      frameAll,
      get state() { return state; },
      get catalog() { return catalog; },
    };
  }

  global.FMFlowEditor = { create };
})(typeof window !== 'undefined' ? window : globalThis);
