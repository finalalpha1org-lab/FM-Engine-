// ============================================================================
// FM Engine — Built-in MaterialCraft Studio (materialcraft-studio.js)
// ----------------------------------------------------------------------------
// Complete Substance-Designer / MaterialCraft-class procedural node studio:
//   * Top Toolbar + Atomic Quick-Add Strip + Parent Size (256..2048)
//   * Left Package Explorer (multi-graph switching, + New Graph, Dup, Rename)
//   * Left Searchable Category Tree + Visual Preview Node Library (36 nodes)
//   * Center Top Square-Grid Node Graph (pan/zoom, drag-to-wire, Undo/Redo)
//   * Center Bottom Split 3D VIEW (Rounded Cube + ACES + Render time) &
//     2D VIEW (RGBA/R/G/B/A isolation, 2x2 Tile, Live RGBA Histogram overlay)
//   * Right Properties Inspector (BASE PARAMETERS + SPECIFIC PARAMETERS)
//   * "New graph" Modal with 12 3D-Rendered Sphere Templates (IMG_5629.png)
// ============================================================================
(function (global) {
  'use strict';

  const S = global.FMCraftShared;
  const GE = global.FMMaterialGraphEngine;
  const ENV_H = global.FMEnvMatHelpers;
  const { h, clamp, rgb01ToHex, hexToRgb01, safeFile, encText } = S;

  const TEMPLATE_CARDS = [
    { id: 'empty',           title: 'Empty' },
    { id: 'clean_pbr',       title: 'PBR material' },
    { id: 'mossy_brick',     title: 'Brick wall' },
    { id: 'stone_tiles',     title: 'Stone tiles' },
    { id: 'aged_wood',       title: 'Wood planks' },
    { id: 'painted_metal',   title: 'Painted metal plates' },
    { id: 'rusty_metal',     title: 'Rusty metal' },
    { id: 'volcanic_rock',   title: 'Lava rock' },
    { id: 'polished_marble', title: 'Polished marble' },
    { id: 'wicker_weave',    title: 'Wicker weave' },
    { id: 'woven_fabric',    title: 'Woven fabric' },
    { id: 'mossy_ground',    title: 'Mossy ground' },
  ];

  const LIB_CATEGORIES = [
    { id: 'all',         label: 'All nodes' },
    { id: 'Source',      label: 'Sources' },
    { id: 'Pattern',     label: 'Patterns' },
    { id: 'Adjustments', label: 'Adjustments' },
    { id: 'Blurs',       label: 'Blurs' },
    { id: 'Effects',     label: 'Effects' },
    { id: 'Mix',         label: 'Blending' },
    { id: 'Math',        label: 'Math & Chan' },
  ];

  function create(api) {
    // Persistent package containing multiple named graphs (matching MaterialCraft Explorer)
    const pkg = {
      name: 'Untitled package',
      graphs: [
        { id: 'g_brick',  name: 'Brick_wall',   parentSize: 1024, graph: GE.createGraph('mossy_brick') },
        { id: 'g_wood',   name: 'Wood_planks',  parentSize: 1024, graph: GE.createGraph('aged_wood') },
        { id: 'g_rust',   name: 'Rusty_metal',  parentSize: 1024, graph: GE.createGraph('rusty_metal') },
        { id: 'g_stone',  name: 'Stone_tiles',  parentSize: 1024, graph: GE.createGraph('stone_tiles') },
        { id: 'g_fabric', name: 'Woven_fabric', parentSize: 1024, graph: GE.createGraph('woven_fabric') },
        { id: 'g_moss',   name: 'Mossy_ground', parentSize: 1024, graph: GE.createGraph('mossy_ground') },
        { id: 'g_lava',   name: 'Lava_rock',    parentSize: 1024, graph: GE.createGraph('volcanic_rock') },
      ],
      activeIdx: 0,
    };

    let selectedId = pkg.graphs[0].graph.nodes[0]?.id || 'out';
    let armedOut = null;
    let dragWire = null;
    let zoom = 0.88;
    let panX = 0, panY = 0;
    let evalSize = 64;
    let view2DSource = 'selected'; // selected | albedo | normal | roughness | metallic | heightMap | ao | emissive
    let rgbaMask = 'RGBA'; // RGBA | R | G | B | A
    let showHist = true;
    let tile2x2 = false;
    let libCat = 'all';
    let libQuery = '';
    let lastCook = null;
    let lastComputeMs = 1;
    const undoStack = [];
    const redoStack = [];
    const libThumbCache = new Map();

    const activeEntry = () => pkg.graphs[clamp(pkg.activeIdx, 0, pkg.graphs.length - 1)];
    const getGraph = () => activeEntry().graph;

    const pushGraphUndo = () => {
      undoStack.push({ idx: pkg.activeIdx, graph: JSON.parse(JSON.stringify(getGraph())) });
      if (undoStack.length > 24) undoStack.shift();
      redoStack.length = 0;
    };

    // ---- Viewports (Bottom Center Split: Rounded Cube 3D VIEW + 2D VIEW with Histogram) ----
    const view3D = S.createStudio3DViewport({
      paintable: false,
      shape: 'cube',
      env: 'studio',
      tone: 'aces',
      size: 204,
      showRenderTime: true,
    });
    const view2DCanvas = h('canvas', { class: 'mc2-canvas', width: 128, height: 128 });
    const view2DCtx = view2DCanvas.getContext('2d');
    const view2DFooter = h('span', { class: 'mono dim mc2-meta', text: '64 × 64 (RGBA, 16bpc)' });
    const view2DTitle = h('span', { class: 'mc-view-pill', text: '2D VIEW' });
    const view3DTitle = h('span', { class: 'mc-view-pill', text: 'ROUNDED CUBE - 3D VIEW' });

    const view2DSel = h('select', { title: '2D source node or output map' },
      ...[['selected', 'Selected'], ['albedo', 'Albedo'], ['normal', 'Normal'], ['roughness', 'Rough'], ['metallic', 'Metal'], ['heightMap', 'Height'], ['ao', 'AO'], ['emissive', 'Emissive']].map(([v, t]) => h('option', { value: v, text: t }))
    );
    view2DSel.addEventListener('change', () => { view2DSource = view2DSel.value; updateView2D(); });

    const statusBar = h('div', { class: 'tc-status mono dim', text: 'Engine: Built-in CPU · Ready' });
    const zoomLbl = h('span', { class: 'mono dim', style: 'font-size:10px;min-width:34px;text-align:center', text: '88%' });

    const svgWires = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    svgWires.setAttribute('class', 'mn-wires');
    const stageInner = h('div', { class: 'mn-stage-inner' }, svgWires);
    const boardEl = h('div', { class: 'mc-board' }, stageInner);
    const explorerEl = h('div', { class: 'mc-explorer-list' });
    const libCatsEl = h('div', { class: 'mc-lib-cats' });
    const libGridEl = h('div', { class: 'mc-lib-grid' });
    const libSearch = h('input', { type: 'search', placeholder: 'Filter nodes…', class: 'mn-search' });
    const inspEl = h('div', { class: 'mn-insp' });

    const nodeEls = new Map();
    const pinEls = new Map();
    const thumbEls = new Map();

    // ---- 2D View Rendering + Component Isolation + Live RGBA Histogram Overlay ----
    const updateView2D = () => {
      if (!lastCook) return;
      const buf = view2DSource === 'selected'
        ? (lastCook.nodePreviews?.[selectedId] || lastCook.albedo)
        : (lastCook[view2DSource] || lastCook.albedo);
      const sz = lastCook.size || evalSize;
      const outSz = tile2x2 ? sz * 2 : sz;
      if (view2DCanvas.width !== outSz || view2DCanvas.height !== outSz) {
        view2DCanvas.width = outSz; view2DCanvas.height = outSz;
      }

      const tileCanvas = document.createElement('canvas');
      tileCanvas.width = sz; tileCanvas.height = sz;
      const tCtx = tileCanvas.getContext('2d');
      const img = tCtx.createImageData(sz, sz);

      for (let i = 0; i < sz * sz * 4; i += 4) {
        if (rgbaMask === 'R') {
          img.data[i] = img.data[i + 1] = img.data[i + 2] = buf[i];
        } else if (rgbaMask === 'G') {
          img.data[i] = img.data[i + 1] = img.data[i + 2] = buf[i + 1];
        } else if (rgbaMask === 'B') {
          img.data[i] = img.data[i + 1] = img.data[i + 2] = buf[i + 2];
        } else if (rgbaMask === 'A') {
          img.data[i] = img.data[i + 1] = img.data[i + 2] = buf[i + 3];
        } else {
          img.data[i] = buf[i]; img.data[i + 1] = buf[i + 1]; img.data[i + 2] = buf[i + 2];
        }
        img.data[i + 3] = 255;
      }
      tCtx.putImageData(img, 0, 0);
      view2DCtx.clearRect(0, 0, outSz, outSz);
      view2DCtx.drawImage(tileCanvas, 0, 0);
      if (tile2x2) {
        view2DCtx.drawImage(tileCanvas, sz, 0);
        view2DCtx.drawImage(tileCanvas, 0, sz);
        view2DCtx.drawImage(tileCanvas, sz, sz);
      }

      // Draw crisp MaterialCraft-style RGB/Luma Histogram overlay in bottom-right of 2D View
      if (showHist && GE.computeHistogramBins) {
        const bins = 36;
        const hist = GE.computeHistogramBins(buf, bins);
        const hw = Math.round(outSz * 0.44), hh = Math.round(outSz * 0.28);
        const hx = outSz - hw - 4, hy = outSz - hh - 4;
        view2DCtx.fillStyle = 'rgba(14, 17, 23, 0.82)';
        view2DCtx.fillRect(hx, hy, hw, hh);
        view2DCtx.strokeStyle = 'rgba(255, 255, 255, 0.16)';
        view2DCtx.strokeRect(hx + 0.5, hy + 0.5, hw - 1, hh - 1);
        const bw = hw / bins;
        const maxC = Math.max(1, hist.maxCount);
        for (let i = 0; i < bins; i++) {
          const x = hx + i * bw;
          const rh = (hist.r[i] / maxC) * (hh - 4);
          const gh = (hist.g[i] / maxC) * (hh - 4);
          const bh = (hist.b[i] / maxC) * (hh - 4);
          view2DCtx.fillStyle = 'rgba(235, 85, 85, 0.52)';
          view2DCtx.fillRect(x, hy + hh - 2 - rh, Math.max(1, bw), rh);
          view2DCtx.fillStyle = 'rgba(85, 220, 110, 0.52)';
          view2DCtx.fillRect(x, hy + hh - 2 - gh, Math.max(1, bw), gh);
          view2DCtx.fillStyle = 'rgba(85, 155, 245, 0.52)';
          view2DCtx.fillRect(x, hy + hh - 2 - bh, Math.max(1, bw), bh);
        }
      }

      const selNode = getGraph().nodes.find((n) => n.id === selectedId);
      const dispName = view2DSource === 'selected' ? (selNode?.title || 'NODE') : view2DSource;
      view2DTitle.textContent = `${dispName.toUpperCase()} - 2D VIEW`;
      view2DFooter.textContent = `${sz} × ${sz} (${rgbaMask}, 16bpc) · Parent ${activeEntry().parentSize}px`;
    };

    const cookAndUpdate = () => {
      const g = getGraph();
      const t0 = performance.now();
      lastCook = GE.evaluateGraph(g, evalSize, { includePreviews: true });
      lastComputeMs = Math.max(1, Math.round(performance.now() - t0));
      view3D.update(lastCook);
      if (lastCook.nodePreviews) {
        for (const n of g.nodes) {
          const c = thumbEls.get(n.id), px = lastCook.nodePreviews[n.id];
          if (!c || !px) continue;
          const ctx = c.getContext('2d'), img = ctx.createImageData(evalSize, evalSize);
          img.data.set(px);
          if (c.width !== evalSize || c.height !== evalSize) { c.width = evalSize; c.height = evalSize; }
          ctx.putImageData(img, 0, 0);
        }
      }
      updateView2D();
      statusBar.textContent = `Engine: Built-in CPU · Last compute: ${lastComputeMs} ms · Preview: ${evalSize} px · Cooked: ${lastCook.nodesCooked} · Cache hits: ${lastCook.cacheHits} · Nodes: ${g.nodes.length}`;
    };

    const applyTransform = () => {
      stageInner.style.transform = `translate(${panX}px, ${panY}px) scale(${zoom})`;
      zoomLbl.textContent = Math.round(zoom * 100) + '%';
    };

    const drawWires = () => {
      const g = getGraph();
      const stageRect = stageInner.getBoundingClientRect();
      svgWires.setAttribute('width', String(stageInner.offsetWidth || 1400));
      svgWires.setAttribute('height', String(stageInner.offsetHeight || 820));
      svgWires.replaceChildren();
      const invZ = 1 / Math.max(0.2, zoom);

      for (const w of g.wires) {
        const aEl = pinEls.get(w.from + ':out:' + w.out);
        const bEl = pinEls.get(w.to + ':in:' + w.in);
        if (!aEl || !bEl) continue;
        const aR = aEl.getBoundingClientRect(), bR = bEl.getBoundingClientRect();
        const x1 = (aR.left - stageRect.left + aR.width * 0.5) * invZ;
        const y1 = (aR.top - stageRect.top + aR.height * 0.5) * invZ;
        const x2 = (bR.left - stageRect.left + bR.width * 0.5) * invZ;
        const y2 = (bR.top - stageRect.top + bR.height * 0.5) * invZ;
        const dx = Math.max(46, Math.abs(x2 - x1) * 0.5);
        const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        path.setAttribute('d', `M ${x1} ${y1} C ${x1 + dx} ${y1}, ${x2 - dx} ${y2}, ${x2} ${y2}`);
        path.setAttribute('fill', 'none');
        path.setAttribute('stroke', w.from === selectedId || w.to === selectedId ? '#8ec8ff' : '#6e94ba');
        path.setAttribute('stroke-width', '2.1');
        path.setAttribute('stroke-opacity', '0.92');
        path.style.pointerEvents = 'stroke';
        path.style.cursor = 'pointer';
        path.addEventListener('dblclick', (e) => {
          e.stopPropagation();
          pushGraphUndo();
          GE.disconnectWire(g, w.to, w.in);
          cookAndUpdate();
          drawWires();
        });
        path.addEventListener('contextmenu', (e) => {
          e.preventDefault();
          e.stopPropagation();
          pushGraphUndo();
          GE.disconnectWire(g, w.to, w.in);
          cookAndUpdate();
          drawWires();
        });
        svgWires.append(path);
      }

      if (dragWire) {
        const dx = Math.max(40, Math.abs(dragWire.x2 - dragWire.x1) * 0.5);
        const live = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        live.setAttribute('d', `M ${dragWire.x1} ${dragWire.y1} C ${dragWire.x1 + dx} ${dragWire.y1}, ${dragWire.x2 - dx} ${dragWire.y2}, ${dragWire.x2} ${dragWire.y2}`);
        live.setAttribute('fill', 'none');
        live.setAttribute('stroke', '#ffd166');
        live.setAttribute('stroke-width', '2.4');
        live.setAttribute('stroke-dasharray', '5 4');
        svgWires.append(live);
      }
    };

    const highlightSelection = () => {
      nodeEls.forEach((el, id) => el.classList.toggle('sel', id === selectedId));
      pinEls.forEach((el, key) => el.classList.toggle('armed', !!(armedOut && key === armedOut.nodeId + ':out:' + armedOut.pin)));
    };

    const addNodeSmart = (kind, dropX, dropY) => {
      const g = getGraph();
      pushGraphUndo();
      let nx = Number.isFinite(dropX) ? dropX : 120;
      let ny = Number.isFinite(dropY) ? dropY : 60;
      if (!Number.isFinite(dropX)) {
        const selN = g.nodes.find((x) => x.id === selectedId);
        if (selN) { nx = selN.x + 195; ny = selN.y; }
        for (let t = 0; t < 16; t++) {
          if (!g.nodes.some((o) => Math.abs(o.x - nx) < 160 && Math.abs(o.y - ny) < 128)) break;
          ny += 145;
          if (ny > 480) { ny = 36; nx += 190; }
        }
      }
      const n = GE.addNode(g, kind, nx, ny);
      selectedId = n.id;
      rebuildBoard();
      renderInspector();
    };

    const fitView = () => {
      const g = getGraph();
      const bw = boardEl.clientWidth, bh = boardEl.clientHeight;
      if (!bw || !bh || !g.nodes.length) {
        panX = 0; panY = 0; zoom = 0.88;
        applyTransform(); requestAnimationFrame(drawWires);
        return;
      }
      let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
      for (const n of g.nodes) {
        const el = nodeEls.get(n.id);
        const w = el?.offsetWidth || 156, hN = el?.offsetHeight || 132;
        minX = Math.min(minX, n.x); minY = Math.min(minY, n.y);
        maxX = Math.max(maxX, n.x + w); maxY = Math.max(maxY, n.y + hN);
      }
      const pad = 22;
      zoom = clamp(Math.min(bw / Math.max(120, maxX - minX + pad * 2), bh / Math.max(120, maxY - minY + pad * 2)), 0.42, 1.0);
      panX = Math.round((bw - (maxX + minX) * zoom) * 0.5);
      panY = Math.round((bh - (maxY + minY) * zoom) * 0.5);
      if (!Number.isFinite(panX)) panX = 0;
      if (!Number.isFinite(panY)) panY = 0;
      applyTransform(); requestAnimationFrame(drawWires);
    };

    const rebuildBoard = () => {
      const g = getGraph();
      stageInner.replaceChildren(svgWires);
      nodeEls.clear(); pinEls.clear(); thumbEls.clear();

      let maxW = 1000, maxH = 680;
      for (const n of g.nodes) {
        maxW = Math.max(maxW, n.x + 260);
        maxH = Math.max(maxH, n.y + 220);
      }
      stageInner.style.width = maxW + 'px';
      stageInner.style.height = maxH + 'px';

      for (const n of g.nodes) {
        const def = GE.NODE_DEFS[n.kind] || GE.NODE_DEFS.FBMNoise;
        const headCol = S.CAT_COLORS[def.cat] || '#3f86d1';
        const thumb = h('canvas', { class: 'mn-prev', width: evalSize, height: evalSize });
        thumbEls.set(n.id, thumb);

        const insCol = h('div', { class: 'mn-ins' });
        for (const pin of def.inputs) {
          const dot = h('button', {
            type: 'button',
            class: 'mc-pin',
            style: `background:${GE.PORT_COLORS[pin.type] || '#9bb'}`,
            title: `Input ${pin.label} (${pin.type}) — Click to connect, Double-click to clear`,
            dataset: { nodeId: n.id, pinDir: 'in', pinId: pin.id },
          });
          dot.addEventListener('pointerdown', (e) => e.stopPropagation());
          dot.addEventListener('click', (e) => {
            e.stopPropagation();
            if (!armedOut) return;
            pushGraphUndo();
            const res = GE.connectWire(g, armedOut.nodeId, armedOut.pin, n.id, pin.id);
            armedOut = null;
            if (!res.ok && api?.onToast) api.onToast(res.error);
            highlightSelection(); cookAndUpdate(); drawWires();
          });
          dot.addEventListener('dblclick', (e) => {
            e.stopPropagation();
            pushGraphUndo();
            GE.disconnectWire(g, n.id, pin.id);
            cookAndUpdate(); drawWires();
          });
          dot.addEventListener('contextmenu', (e) => {
            e.preventDefault();
            e.stopPropagation();
            pushGraphUndo();
            GE.disconnectWire(g, n.id, pin.id);
            cookAndUpdate(); drawWires();
          });
          pinEls.set(n.id + ':in:' + pin.id, dot);
          insCol.append(h('div', { class: 'mc-pin-row' }, dot, h('span', { text: pin.label })));
        }

        const outsCol = h('div', { class: 'mn-outs' });
        for (const pin of def.outputs) {
          const dot = h('button', {
            type: 'button',
            class: 'mc-pin',
            style: `background:${GE.PORT_COLORS[pin.type] || '#9bb'}`,
            title: `Drag or click to wire from ${pin.label}`,
            dataset: { nodeId: n.id, pinDir: 'out', pinId: pin.id },
          });
          dot.addEventListener('pointerdown', (e) => {
            e.stopPropagation();
            const stR = stageInner.getBoundingClientRect(), dR = dot.getBoundingClientRect(), invZ = 1 / Math.max(0.2, zoom);
            const sx = (dR.left - stR.left + dR.width * 0.5) * invZ, sy = (dR.top - stR.top + dR.height * 0.5) * invZ;
            dragWire = { fromNode: n.id, fromPin: pin.id, x1: sx, y1: sy, x2: sx, y2: sy };
            const onMove = (ev) => {
              const s2 = stageInner.getBoundingClientRect();
              dragWire.x2 = (ev.clientX - s2.left) * invZ;
              dragWire.y2 = (ev.clientY - s2.top) * invZ;
              drawWires();
            };
            const onUp = (ev) => {
              window.removeEventListener('pointermove', onMove);
              window.removeEventListener('pointerup', onUp);
              const el = document.elementFromPoint(ev.clientX, ev.clientY);
              const targetPin = el?.closest?.('[data-pin-dir="in"]');
              if (targetPin) {
                pushGraphUndo();
                const res = GE.connectWire(g, dragWire.fromNode, dragWire.fromPin, targetPin.dataset.nodeId, targetPin.dataset.pinId);
                armedOut = null;
                if (!res.ok && api?.onToast) api.onToast(res.error);
              } else {
                armedOut = { nodeId: n.id, pin: pin.id };
              }
              dragWire = null; highlightSelection(); cookAndUpdate(); drawWires();
            };
            window.addEventListener('pointermove', onMove);
            window.addEventListener('pointerup', onUp, { once: true });
          });
          pinEls.set(n.id + ':out:' + pin.id, dot);
          outsCol.append(h('div', { class: 'mc-pin-row right' }, h('span', { text: pin.label }), dot));
        }

        const fmtTag = `${evalSize}×${evalSize} · ${def.cat === 'Source' || def.cat === 'Mix' || n.kind === 'ColorRamp' || n.kind === 'OutputPBR' ? 'C16' : 'L16'}`;
        const card = h('div', {
          class: 'mn-node' + (n.id === selectedId ? ' sel' : ''),
          style: `left:${n.x}px;top:${n.y}px`,
        },
        h('div', { class: 'mn-head', style: `border-top:2px solid ${headCol}`, text: n.title }),
        h('div', { class: 'mn-prev-wrap' }, thumb),
        h('div', { class: 'mn-node-tag mono dim', text: fmtTag }),
        h('div', { class: 'mc-mg-body' }, insCol, outsCol));

        let dragging = false, moved = false, sx = 0, sy = 0, ox = n.x, oy = n.y;
        card.addEventListener('pointerdown', (e) => {
          if (e.target.closest('.mc-pin')) return;
          e.stopPropagation();
          selectedId = n.id; highlightSelection(); renderInspector(); updateView2D();
          dragging = true; moved = false; sx = e.clientX; sy = e.clientY; ox = n.x; oy = n.y;
          card.setPointerCapture?.(e.pointerId);
        });
        card.addEventListener('pointermove', (e) => {
          if (!dragging) return;
          const invZ = 1 / Math.max(0.2, zoom);
          const nx = Math.max(8, Math.round(ox + (e.clientX - sx) * invZ));
          const ny = Math.max(8, Math.round(oy + (e.clientY - sy) * invZ));
          if (nx !== n.x || ny !== n.y) {
            if (!moved) { pushGraphUndo(); moved = true; }
            n.x = nx; n.y = ny;
            card.style.left = n.x + 'px'; card.style.top = n.y + 'px';
            drawWires();
          }
        });
        card.addEventListener('pointerup', () => { dragging = false; moved = false; });

        nodeEls.set(n.id, card);
        stageInner.append(card);
      }

      applyTransform();
      cookAndUpdate();
      requestAnimationFrame(drawWires);
    };

    // Board Pan & Wheel Zoom
    let panning = false, psx = 0, psy = 0, pox = 0, poy = 0;
    boardEl.addEventListener('pointerdown', (e) => {
      if (e.target.closest('.mn-node')) return;
      panning = true; psx = e.clientX; psy = e.clientY; pox = panX; poy = panY;
      boardEl.setPointerCapture?.(e.pointerId);
    });
    boardEl.addEventListener('pointermove', (e) => {
      if (!panning) return;
      panX = pox + (e.clientX - psx);
      panY = poy + (e.clientY - psy);
      applyTransform();
    });
    boardEl.addEventListener('pointerup', () => { panning = false; });
    boardEl.addEventListener('wheel', (e) => {
      e.preventDefault();
      zoom = clamp(zoom + (e.deltaY < 0 ? 0.08 : -0.08), 0.42, 1.5);
      applyTransform(); drawWires();
    }, { passive: false });

    // ---- Left Explorer (Multi-Graph Package) ----
    const renderExplorer = () => {
      explorerEl.replaceChildren(...pkg.graphs.map((entry, idx) => h('button', {
        type: 'button',
        class: 'mc-exp-item' + (idx === pkg.activeIdx ? ' sel' : ''),
        onclick: () => {
          pkg.activeIdx = idx;
          selectedId = entry.graph.nodes[0]?.id || 'out';
          rebuildBoard(); renderExplorer(); renderInspector();
          requestAnimationFrame(() => { fitView(); drawWires(); });
        },
      }, h('span', { text: '◈' }), h('span', { class: 'mc-exp-name', text: entry.name }))));
    };

    // ---- Left Library (Category Tree + Live Procedural Tile Cards) ----
    const renderLibThumbnail = (kind) => {
      if (libThumbCache.has(kind)) return libThumbCache.get(kind);
      const c = h('canvas', { width: 42, height: 42 });
      const mini = {
        nodes: [
          { id: 'bg', kind: 'Brick', x: 0, y: 0, params: { scaleX: 3, scaleY: 3, mortar: 0.08, seed: 5 } },
          { id: 'n', kind, x: 40, y: 0, params: Object.assign({}, GE.NODE_DEFS[kind].defaults) },
          { id: 'out', kind: 'OutputPBR', x: 80, y: 0 },
        ],
        wires: GE.NODE_DEFS[kind].inputs.length ? [{ from: 'bg', out: 'out', to: 'n', in: GE.NODE_DEFS[kind].inputs[0].id }] : [],
      };
      const ev = GE.evaluateGraph(mini, 24, { includePreviews: true });
      const px = ev.nodePreviews?.n || ev.albedo;
      const ctx = c.getContext('2d'), img = ctx.createImageData(24, 24);
      img.data.set(px);
      const tmp = document.createElement('canvas'); tmp.width = 24; tmp.height = 24;
      tmp.getContext('2d').putImageData(img, 0, 0);
      ctx.drawImage(tmp, 0, 0, 42, 42);
      libThumbCache.set(kind, c.toDataURL());
      return libThumbCache.get(kind);
    };

    const renderLibrary = () => {
      const prevGridScroll = libGridEl.scrollTop;
      const prevCatScroll = libCatsEl.scrollTop;
      libCatsEl.replaceChildren(...LIB_CATEGORIES.map((c) => h('button', {
        type: 'button',
        class: libCat === c.id ? 'on' : '',
        text: c.label,
        onclick: () => { libCat = c.id; renderLibrary(); },
      })));

      const q = libQuery.trim().toLowerCase();
      const kinds = Object.keys(GE.NODE_DEFS).filter((k) => {
        if (k === 'OutputPBR') return false;
        const def = GE.NODE_DEFS[k];
        if (libCat !== 'all' && def.cat !== libCat && def.subcat !== libCat) return false;
        if (q && !def.title.toLowerCase().includes(q) && !k.toLowerCase().includes(q) && !(def.subcat || '').toLowerCase().includes(q)) return false;
        return true;
      });

      libGridEl.replaceChildren(...kinds.map((k) => {
        const def = GE.NODE_DEFS[k];
        const imgEl = h('img', { src: renderLibThumbnail(k), alt: def.title, width: 42, height: 42 });
        return h('button', {
          type: 'button',
          class: 'mc-lib-tile',
          title: `${def.title} — ${def.desc || def.cat} (Click to add)`,
          onclick: () => addNodeSmart(k),
        }, imgEl, h('span', { text: def.title }));
      }));
      libGridEl.scrollTop = prevGridScroll;
      libCatsEl.scrollTop = prevCatScroll;
    };
    libSearch.addEventListener('input', () => { libQuery = libSearch.value; renderLibrary(); });

    // ---- Right Properties Inspector (BASE PARAMETERS + SPECIFIC PARAMETERS) ----
    const renderInspector = () => {
      const prevInspScroll = inspEl.scrollTop;
      const g = getGraph();
      const entry = activeEntry();
      const n = g.nodes.find((x) => x.id === selectedId);
      if (!n) {
        inspEl.replaceChildren(h('div', { class: 'dim', text: 'Select a node to inspect parameters' }));
        return;
      }
      const def = GE.NODE_DEFS[n.kind] || GE.NODE_DEFS.FBMNoise;

      const baseRows = [
        h('label', { text: 'Parent size' }),
        h('span', { class: 'mono dim', text: `${entry.parentSize} × ${entry.parentSize}` }),
        h('label', { text: 'Preview res' }),
        h('span', { class: 'mono dim', text: `${evalSize} × ${evalSize} px` }),
        h('label', { text: 'Tiling' }),
        h('span', { class: 'mono', style: 'color:#7ce0b5', text: 'H and V (Seamless)' }),
      ];
      if ('seed' in n.params) {
        const rndBtn = h('button', {
          type: 'button',
          text: '🎲 New random seed',
          onclick: () => {
            n.params.seed = Math.floor(Math.random() * 900) + 1;
            renderInspector(); cookAndUpdate();
          },
        });
        baseRows.push(h('label', { text: 'Random seed' }), rndBtn);
      }

      const specRows = [];
      for (const spec of def.params) {
        specRows.push(h('label', { text: spec.label }));
        if (spec.kind === 'color') {
          const ci = h('input', { type: 'color', value: rgb01ToHex(n.params[spec.key]) });
          ci.addEventListener('input', () => { n.params[spec.key] = hexToRgb01(ci.value); cookAndUpdate(); });
          specRows.push(ci);
        } else if (spec.kind === 'bool') {
          const cb = h('input', { type: 'checkbox', checked: !!n.params[spec.key] });
          cb.addEventListener('change', () => { n.params[spec.key] = cb.checked; cookAndUpdate(); });
          specRows.push(h('label', { class: 'row', style: 'gap:6px;color:var(--text)' }, cb, spec.label));
        } else if (spec.kind === 'select') {
          const sel = h('select', {}, ...spec.options.map((o) => h('option', { value: o, text: o.replace(/_/g, ' ') })));
          sel.value = n.params[spec.key] ?? spec.options[0];
          sel.addEventListener('change', () => { n.params[spec.key] = sel.value; cookAndUpdate(); });
          specRows.push(sel);
        } else {
          const v0 = Number(n.params[spec.key] ?? spec.min);
          const ri = h('input', { type: 'range', min: spec.min, max: spec.max, step: spec.step, value: v0 });
          const ro = h('span', { class: 'mc-val mono', text: String(v0) });
          ri.addEventListener('input', () => {
            const val = Number(ri.value);
            n.params[spec.key] = val;
            ro.textContent = Number.isInteger(spec.step) ? String(Math.round(val)) : String(Number(val.toFixed(2)));
            cookAndUpdate();
          });
          specRows.push(h('div', { class: 'mc-slider-wrap' }, ri, ro));
        }
      }

      const actionsRow = h('div', { class: 'row', style: 'gap:4px;flex-wrap:wrap' },
        h('button', { type: 'button', text: 'Reset Params', onclick: () => {
          pushGraphUndo();
          n.params = JSON.parse(JSON.stringify(def.defaults || {}));
          renderInspector(); cookAndUpdate();
        } }),
        h('button', { type: 'button', text: 'Duplicate', disabled: n.kind === 'OutputPBR', onclick: () => {
          pushGraphUndo();
          const c = GE.addNode(g, n.kind, n.x + 175, n.y + 32);
          c.params = JSON.parse(JSON.stringify(n.params));
          selectedId = c.id; rebuildBoard(); renderInspector();
        } }),
        h('button', { type: 'button', class: 'danger', text: 'Delete Node', disabled: n.kind === 'OutputPBR', onclick: () => {
          pushGraphUndo();
          if (GE.removeNode(g, n.id)) {
            selectedId = g.nodes[0]?.id || 'out';
            rebuildBoard(); renderInspector();
          }
        } })
      );

      inspEl.replaceChildren(
        h('div', { class: 'mc-prop-head' },
          h('div', { style: 'font-weight:700;font-size:12px;color:#dbe6f5', text: n.title }),
          h('div', { class: 'dim', style: 'font-size:10px;line-height:1.35', text: def.desc || `${def.cat} node` })
        ),
        h('div', { class: 'mc-sect', text: 'BASE PARAMETERS' }),
        h('div', { class: 'mc-props' }, ...baseRows),
        h('div', { class: 'mc-sect', text: 'SPECIFIC PARAMETERS' }),
        h('div', { class: 'mc-props' }, ...specRows),
        actionsRow
      );
      inspEl.scrollTop = prevInspScroll;
    };

    // ---- "New graph" Modal with 12 Visual 3D-Rendered Sphere Templates (IMG_5629.png) ----
    function openNewGraphModal() {
      let chosenTpl = 'clean_pbr';
      let outSize = 1024;
      const nameInp = h('input', { type: 'text', value: 'New_material', placeholder: 'Graph name…' });
      const sizeSel = h('select', {},
        h('option', { value: '512', text: '512 px' }),
        h('option', { value: '1024', text: '1024 px' }),
        h('option', { value: '2048', text: '2048 px' })
      );
      sizeSel.value = '1024';
      sizeSel.addEventListener('change', () => { outSize = Number(sizeSel.value) || 1024; });

      const tplGrid = h('div', { class: 'mc-tpl-grid' });
      const renderCards = () => {
        tplGrid.replaceChildren(...TEMPLATE_CARDS.map((t) => {
          const cv = h('canvas', { width: 58, height: 58 });
          const maps = GE.evaluateGraph(GE.createGraph(t.id), 32, { includePreviews: false });
          S.renderSphereThumb(cv, maps);
          return h('button', {
            type: 'button',
            class: 'mc-tpl-card' + (chosenTpl === t.id ? ' sel' : ''),
            onclick: () => {
              chosenTpl = t.id;
              if (nameInp.value === 'New_material' || TEMPLATE_CARDS.some((x) => safeFile(x.title) === safeFile(nameInp.value))) {
                nameInp.value = safeFile(t.title);
              }
              renderCards();
            },
          }, cv, h('span', { text: t.title }));
        }));
      };
      renderCards();

      const createGraphNow = () => {
        const gName = (nameInp.value || 'New_material').trim();
        pkg.graphs.push({
          id: 'g_' + Math.random().toString(36).slice(2, 7),
          name: gName,
          parentSize: outSize,
          graph: GE.createGraph(chosenTpl),
        });
        pkg.activeIdx = pkg.graphs.length - 1;
        selectedId = getGraph().nodes[0]?.id || 'out';
        renderExplorer(); rebuildBoard(); renderInspector();
        requestAnimationFrame(() => { fitView(); drawWires(); });
        if (dlg.open) dlg.close();
        dlg.remove();
        if (api?.onToast) api.onToast('Created graph: ' + gName);
      };

      const dlg = h('dialog', { class: 'mc-newgraph-dlg' },
        h('div', { class: 'dh', text: 'New graph' }),
        h('div', { class: 'db mc-newgraph-body' },
          h('div', {},
            h('div', { class: 'dim', style: 'font-size:11px;margin-bottom:5px', text: 'Templates' }),
            tplGrid
          ),
          h('div', { class: 'mc-newgraph-side' },
            h('label', { class: 'dim', style: 'font-size:11px', text: 'Graph name' }),
            nameInp,
            h('label', { class: 'dim', style: 'font-size:11px;margin-top:6px', text: 'Parent Size' }),
            sizeSel,
            h('div', { class: 'dim', style: 'font-size:11px;margin-top:8px', text: 'Create graph in\n' + pkg.name })
          )
        ),
        h('div', { class: 'df' },
          h('button', { type: 'button', text: 'Cancel', onclick: () => { if (dlg.open) dlg.close(); dlg.remove(); } }),
          h('button', { type: 'button', class: 'primary', text: 'Create', onclick: createGraphNow })
        )
      );
      dlg.addEventListener('click', (e) => { if (e.target === dlg) { if (dlg.open) dlg.close(); dlg.remove(); } });
      document.body.append(dlg);
      dlg.showModal?.();
    }

    // ---- Top & Graph Toolbars + 2D Viewer Header ----
    const doUndo = () => {
      const s = undoStack.pop(); if (!s) return;
      redoStack.push({ idx: pkg.activeIdx, graph: JSON.parse(JSON.stringify(getGraph())) });
      pkg.activeIdx = s.idx;
      pkg.graphs[pkg.activeIdx].graph = s.graph;
      selectedId = s.graph.nodes[0]?.id || 'out';
      renderExplorer(); rebuildBoard(); renderInspector();
    };
    const doRedo = () => {
      const s = redoStack.pop(); if (!s) return;
      undoStack.push({ idx: pkg.activeIdx, graph: JSON.parse(JSON.stringify(getGraph())) });
      pkg.activeIdx = s.idx;
      pkg.graphs[pkg.activeIdx].graph = s.graph;
      selectedId = s.graph.nodes[0]?.id || 'out';
      renderExplorer(); rebuildBoard(); renderInspector();
    };

    const showWgslDialog = () => {
      const m = api?.getActiveMaterial ? api.getActiveMaterial() : null;
      const wgsl = GE.emitGraphWgsl(getGraph(), m ? m.name : activeEntry().name);
      const dlg = h('dialog', { class: 'craft-lic-dlg' },
        h('div', { class: 'dh', text: 'Generated WGSL Shader' }),
        h('div', { class: 'db' }, h('pre', { class: 'craft-lic-body mono', text: wgsl })),
        h('div', { class: 'df' }, h('button', { type: 'button', class: 'primary', text: 'Close', onclick: () => { if (dlg.open) dlg.close(); dlg.remove(); } }))
      );
      document.body.append(dlg);
      dlg.showModal?.();
    };

    const syncToLayered = () => {
      if (api?.onSyncGraph) api.onSyncGraph(getGraph());
      if (api?.onToast) api.onToast('Synced ' + activeEntry().name + ' to FM Layered');
    };
    const saveToProject = () => {
      if (!api?.importFile) return;
      const base = safeFile(activeEntry().name);
      const dir = 'res://materials/materialnodes/';
      const g = getGraph();
      api.importFile(dir + base + '.mcmat', encText(JSON.stringify(g, null, 2)));
      api.importFile(dir + base + '.wgsl', encText(GE.emitGraphWgsl(g, activeEntry().name)));
      const maps = GE.evaluateGraph(g, 128, { includePreviews: false });
      let count = 2;
      if (ENV_H?.buildPbrExportFiles) {
        for (const [fname, bytes] of Object.entries(ENV_H.buildPbrExportFiles({ name: base }, maps))) {
          api.importFile(dir + fname, bytes); count++;
        }
      }
      if (api.onToast) api.onToast(`Saved ${count} files to ${dir}`);
    };

    const triggerJsonDownload = (filename, obj) => {
      const blob = new Blob([JSON.stringify(obj, null, 2)], { type: 'application/json' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = filename;
      document.body.append(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
    };

    const saveMcraftPackage = () => {
      const base = safeFile(activeEntry().name || 'materialcraft_package');
      const payload = {
        format: 'fm-mcraft-1',
        name: pkg.name || base,
        activeIdx: pkg.activeIdx,
        graphs: pkg.graphs.map((e) => ({
          id: e.id,
          name: e.name,
          parentSize: e.parentSize || 1024,
          graph: e.graph,
        })),
      };
      if (api?.importFile) {
        api.importFile('res://materials/materialcraft/' + base + '.mcraft', encText(JSON.stringify(payload, null, 2)));
      }
      triggerJsonDownload(base + '.mcraft', payload);
      if (api?.onToast) api.onToast(`Saved ${base}.mcraft`);
    };

    const openMcraftPackage = () => {
      const inp = document.createElement('input');
      inp.type = 'file';
      inp.accept = '.mcraft,.mcmat,.json,application/json';
      inp.addEventListener('change', async () => {
        const file = inp.files && inp.files[0];
        if (!file) return;
        try {
          const text = await file.text();
          const data = JSON.parse(text);
          if (Array.isArray(data.graphs) && data.graphs.length) {
            pushGraphUndo();
            pkg.name = String(data.name || file.name.replace(/\.(mcraft|mcmat|json)$/i, ''));
            pkg.graphs = data.graphs.map((e, i) => ({
              id: String(e.id || 'g_' + i),
              name: String(e.name || ('Graph_' + (i + 1))),
              parentSize: Number(e.parentSize) || 1024,
              graph: GE.normalizeGraph ? GE.normalizeGraph(e.graph) : e.graph,
            }));
            pkg.activeIdx = clamp(Number(data.activeIdx) || 0, 0, pkg.graphs.length - 1);
            selectedId = getGraph().nodes[0]?.id || 'out';
            parentSel.value = String(activeEntry().parentSize || 1024);
            renderExplorer(); rebuildBoard(); renderInspector(); updateView2D();
            if (api?.onToast) api.onToast(`Opened ${file.name} (${pkg.graphs.length} graphs)`);
          } else if (Array.isArray(data.nodes)) {
            pushGraphUndo();
            const gName = file.name.replace(/\.(mcraft|mcmat|json)$/i, '') || 'Imported_graph';
            pkg.graphs.push({
              id: 'g_' + Math.random().toString(36).slice(2, 6),
              name: gName,
              parentSize: 1024,
              graph: GE.normalizeGraph ? GE.normalizeGraph(data) : data,
            });
            pkg.activeIdx = pkg.graphs.length - 1;
            selectedId = getGraph().nodes[0]?.id || 'out';
            renderExplorer(); rebuildBoard(); renderInspector(); updateView2D();
            if (api?.onToast) api.onToast(`Imported graph ${gName}`);
          } else {
            if (api?.onToast) api.onToast('Invalid .mcraft / .mcmat file format');
          }
        } catch {
          if (api?.onToast) api.onToast('Could not parse .mcraft file');
        }
      });
      inp.click();
    };

    const resSel = h('select', { title: 'Live graph cook preview resolution' },
      h('option', { value: '48', text: '48px' }),
      h('option', { value: '64', text: '64px' }),
      h('option', { value: '96', text: '96px' })
    );
    resSel.value = String(evalSize);
    resSel.addEventListener('change', () => { evalSize = Number(resSel.value) || 64; rebuildBoard(); });

    const parentSel = h('select', { title: 'Parent export resolution' },
      ...['256', '512', '1024', '2048'].map((v) => h('option', { value: v, text: `${v}×${v}` }))
    );
    parentSel.value = '1024';
    parentSel.addEventListener('change', () => { activeEntry().parentSize = Number(parentSel.value) || 1024; renderInspector(); updateView2D(); });

    const topBar = h('div', { class: 'tc-top-bar' },
      h('button', { type: 'button', class: 'primary', text: '+ New Graph…', onclick: openNewGraphModal }),
      h('button', { type: 'button', text: 'Dup Graph', onclick: () => {
        const cur = activeEntry();
        pkg.graphs.push({ id: 'g_' + Math.random().toString(36).slice(2, 6), name: cur.name + '_copy', parentSize: cur.parentSize, graph: JSON.parse(JSON.stringify(cur.graph)) });
        pkg.activeIdx = pkg.graphs.length - 1;
        renderExplorer(); rebuildBoard(); renderInspector();
      } }),
      h('button', { type: 'button', text: 'Undo', onclick: doUndo }),
      h('button', { type: 'button', text: 'Redo', onclick: doRedo }),
      h('div', { class: 'grow' }),
      h('span', { class: 'dim', style: 'font-size:10px', text: 'Parent:' }),
      parentSel,
      h('button', { type: 'button', text: 'Open .mcraft', title: 'Open .mcraft package or .mcmat graph', onclick: openMcraftPackage }),
      h('button', { type: 'button', text: 'Save .mcraft', title: 'Save .mcraft package JSON', onclick: saveMcraftPackage }),
      h('button', { type: 'button', text: 'WGSL', onclick: showWgslDialog }),
      h('button', { type: 'button', class: 'primary', text: 'Sync to FM Layered', onclick: syncToLayered }),
      h('button', { type: 'button', text: 'Save to Project', onclick: saveToProject })
    );

    const atomicStrip = h('div', { class: 'cs-stage-bar' },
      ...[
        ['SolidColor', 'Color'], ['FBMNoise', 'Clouds'], ['Brick', 'Brick'], ['Voronoi', 'Cells'],
        ['Shape', 'Shape'], ['TileGenerator', 'Tiles'], ['HSL', 'HSL'],
        ['Levels', 'Levels'], ['ColorRamp', 'Ramp'], ['HistogramScan', 'Scan'], ['Blur', 'Blur'],
        ['Warp', 'Warp'], ['EdgeDamage', 'Edges'], ['SlopeBlur', 'Slope'], ['Blend', 'Blend'],
        ['NormalFromHeight', 'Normal'], ['AOFromHeight', 'AO'],
      ].map(([k, lbl]) => h('button', { type: 'button', text: '+ ' + lbl, title: 'Add ' + lbl + ' node', onclick: () => addNodeSmart(k) })),
      h('div', { class: 'grow' }),
      resSel,
      h('button', { type: 'button', text: 'Clean', onclick: () => { getGraph().nodes.forEach((n) => {}); activeEntry().graph = GE.autoLayoutGraph(getGraph()); rebuildBoard(); requestAnimationFrame(fitView); } }),
      h('button', { type: 'button', text: '−', onclick: () => { zoom = clamp(zoom - 0.12, 0.42, 1.5); applyTransform(); drawWires(); } }),
      zoomLbl,
      h('button', { type: 'button', text: '+', onclick: () => { zoom = clamp(zoom + 0.12, 0.42, 1.5); applyTransform(); drawWires(); } }),
      h('button', { type: 'button', text: 'Fit', onclick: fitView })
    );

    const rgbaBar = h('div', { class: 'cs-3d-bar' });
    const renderView2DBar = () => {
      rgbaBar.replaceChildren(
        view2DSel,
        ...['RGBA', 'R', 'G', 'B', 'A'].map((m) => h('button', {
          type: 'button',
          class: rgbaMask === m ? 'on' : '',
          text: m,
          onclick: () => { rgbaMask = m; renderView2DBar(); updateView2D(); },
        })),
        h('button', { type: 'button', class: tile2x2 ? 'on' : '', text: '2×2', onclick: () => { tile2x2 = !tile2x2; renderView2DBar(); updateView2D(); } }),
        h('button', { type: 'button', class: showHist ? 'on' : '', text: 'Hist', title: 'Toggle RGBA Histogram overlay', onclick: () => { showHist = !showHist; renderView2DBar(); updateView2D(); } })
      );
    };
    renderView2DBar();

    const view2DCard = h('div', { class: 'mc-2d-card' },
      rgbaBar,
      h('div', { class: 'mc-2d-stage' },
        view2DTitle,
        view2DCanvas,
        view2DFooter
      )
    );

    const view3DCard = h('div', { class: 'mc-3d-card' },
      view3DTitle,
      view3D.el
    );

    // ---- Assemble MaterialCraft Workstation Layout (matching IMG_5628.png) ----
    const root = h('div', { class: 'mc-studio' },
      topBar,
      h('div', { class: 'mc-body' },
        h('div', { class: 'mc-left' },
          h('div', { class: 'mc-explorer-box' },
            h('div', { class: 'mc-sect-row' },
              h('span', { class: 'mc-sect', text: 'EXPLORER · ' + pkg.name }),
              h('button', { type: 'button', class: 'mc-mini-btn', text: '+', title: 'New Graph…', onclick: openNewGraphModal })
            ),
            explorerEl
          ),
          h('div', { class: 'mc-lib-box' },
            h('div', { class: 'mc-sect', text: `LIBRARY (${Math.max(0, Object.keys(GE.NODE_DEFS).length - 1)})` }),
            libSearch,
            h('div', { class: 'mc-lib-split' }, libCatsEl, libGridEl)
          )
        ),
        h('div', { class: 'mc-center' },
          h('div', { class: 'mc-graph-pane' }, atomicStrip, boardEl),
          h('div', { class: 'mc-viewports' }, view3DCard, view2DCard)
        ),
        h('div', { class: 'mc-right' },
          h('div', { class: 'mc-sect', text: 'PROPERTIES' }),
          inspEl
        )
      ),
      statusBar
    );

    let pointerInside = false;
    root.addEventListener('pointerenter', () => { pointerInside = true; });
    root.addEventListener('pointerleave', () => { pointerInside = false; });

    const onKeyDown = (e) => {
      if (!root.isConnected || root.closest('[hidden]')) return;
      if (document.querySelector('dialog[open]')) return;
      const tag = (e.target?.tagName || '').toLowerCase();
      if (tag === 'input' || tag === 'textarea' || tag === 'select') return;
      if (!pointerInside && !root.contains(document.activeElement)) return;
      const k = e.key.toLowerCase();
      const g = getGraph();
      if ((e.ctrlKey || e.metaKey) && k === 'z') {
        e.preventDefault();
        if (e.shiftKey) doRedo(); else doUndo();
      } else if ((e.ctrlKey || e.metaKey) && k === 'y') {
        e.preventDefault();
        doRedo();
      } else if ((e.ctrlKey || e.metaKey) && k === 'd') {
        const n = g.nodes.find((x) => x.id === selectedId);
        if (n && n.kind !== 'OutputPBR') {
          e.preventDefault();
          pushGraphUndo();
          const c = GE.addNode(g, n.kind, n.x + 175, n.y + 32);
          c.params = JSON.parse(JSON.stringify(n.params));
          selectedId = c.id; rebuildBoard(); renderInspector();
        }
      } else if (e.key === 'Delete' || e.key === 'Backspace') {
        const n = g.nodes.find((x) => x.id === selectedId);
        if (n && n.kind !== 'OutputPBR') {
          e.preventDefault();
          pushGraphUndo();
          if (GE.removeNode(g, n.id)) {
            selectedId = g.nodes[0]?.id || 'out';
            rebuildBoard(); renderInspector();
          }
        }
      }
    };
    window.addEventListener('keydown', onKeyDown);

    renderExplorer();
    renderLibrary();
    rebuildBoard();
    renderInspector();

    return {
      el: root,
      loadGraph(g) {
        if (g && Array.isArray(g.nodes) && g.nodes.length) {
          activeEntry().graph = GE.normalizeGraph(g);
          selectedId = activeEntry().graph.nodes[0]?.id || 'out';
          rebuildBoard(); renderInspector();
          requestAnimationFrame(() => { fitView(); drawWires(); });
        }
      },
      onShow() { requestAnimationFrame(() => { fitView(); drawWires(); }); },
      dispose() { window.removeEventListener('keydown', onKeyDown); },
    };
  }

  global.FMMaterialCraftStudio = { create, TEMPLATE_CARDS };
})(typeof window !== 'undefined' ? window : globalThis);
