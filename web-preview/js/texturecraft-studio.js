// ============================================================================
// FM Engine — Built-in TextureCraft Studio (texturecraft-studio.js)
// ----------------------------------------------------------------------------
// Complete TextureCraft-class 3D/2D PBR texturing workstation natively inside
// FM Engine:
//   * Top brush strip (Size, Flow, Opacity, Spacing, Symmetry, Stabilizer)
//   * Left vertical tool bar + Assets Shelf with 3D PBR Material Spheres
//   * Center split 3D | 2D UV viewports with XYZ/UV gizmos & direct 3D painting
//   * Multi-Texture-Set list + Hierarchical Layer Stack (Folders, Fill Layers,
//     Paint Layers, Clickable Masks, 32 Blend Modes, Procedural Effects)
//   * Texture Set Settings + Mesh Map Baker (Curvature, AO, World Normal)
//   * Properties panel with Channel Toggles (color, metal, rough, nrm, height, emissive)
//   * Full "Export textures" dialog (Settings, Output templates, List of exports)
// ============================================================================
(function (global) {
  'use strict';

  const S = global.FMCraftShared;
  const GE = global.FMMaterialGraphEngine;
  const ENV_H = global.FMEnvMatHelpers;
  const { h, clamp, lerp, smoothstep, wrapInt, hexToRgb, rgbToHex, safeFile, encText } = S;

  const DOC_CHANNELS = [
    { id: 'albedo',    short: 'color',  label: 'Base color', defColor: [184, 186, 190], isColor: true },
    { id: 'metallic',  short: 'metal',  label: 'Metallic',   defColor: [0, 0, 0],       isColor: false },
    { id: 'roughness', short: 'rough',  label: 'Roughness',  defColor: [128, 128, 128], isColor: false },
    { id: 'heightMap', short: 'height', label: 'Height',     defColor: [128, 128, 128], isColor: false },
    { id: 'normal',    short: 'nrm',    label: 'Normal',     defColor: [128, 128, 255], isColor: true },
    { id: 'ao',        short: 'ao',     label: 'AO',         defColor: [240, 240, 240], isColor: false },
    { id: 'emissive',  short: 'emissive', label: 'Emissive', defColor: [0, 0, 0],       isColor: true },
  ];

  function create(api) {
    let TEX = 128;
    const state = {
      activeSetIdx: 0,
      docChannel: 'albedo',
      viewMode: 'split', // 'split' | '3d' | '2d'
      tool: 'brush',     // brush | eraser | polyfill | smudge | clone | line | gradient | picker
      shelfTab: 'materials', // materials | smartmat | smartmask | brushes | alphas
      shelfQuery: '',
      rightTab: 'layers', // layers | settings
      editingTarget: 'layer', // 'layer' | 'mask'
      presetId: 'basic_hard',
      alpha: 'round',
      size: 14,
      hardness: 0.90,
      opacity: 1.00,
      flow: 1.00,
      spacing: 0.12,
      followPath: false,
      stabilizer: false,
      jSize: 0.0,
      jAngle: 0.0,
      jFlow: 0.0,
      jPos: 0.0,
      stampBlend: 'normal', // normal | lighten | add
      alphaInvert: false,
      alphaContrast: 0.0,
      symmetry: 'off',
      tile2x2: false,
      showUvGrid: false,
      seed: 1,
      brushMat: {
        channels: { albedo: true, metallic: true, roughness: true, heightMap: true, emissive: false },
        albedo: '#d64545',
        metallic: 0.0,
        roughness: 0.48,
        height: 0.55,
        emissive: '#000000',
      },
      textureSets: [],
      undoStack: [],
      redoStack: [],
      dirty: false,
      lastUiMs: 1,
    };

    const allocChanMaps = (sz, fillDefaults = true) => {
      const m = {};
      for (const ch of DOC_CHANNELS) {
        const b = new Uint8ClampedArray(sz * sz * 4);
        if (fillDefaults && (ch.id === 'albedo' || ch.id === 'roughness' || ch.id === 'metallic' || ch.id === 'heightMap' || ch.id === 'normal' || ch.id === 'ao' || ch.id === 'emissive')) {
          // Fill layer transparent unless base
        }
        m[ch.id] = b;
      }
      return m;
    };

    const makeFillLayer = (name, props = {}) => ({
      id: 'l_' + Math.random().toString(36).slice(2, 8),
      kind: 'fill',
      name,
      visible: true,
      blendMode: props.blendMode || 'normal',
      opacity: props.opacity ?? 1.0,
      projection: props.projection || 'uv',
      scale: props.scale ?? 1.0,
      rotation: props.rotation ?? 0,
      enabledChannels: Object.assign(
        { albedo: true, metallic: true, roughness: true, heightMap: true, emissive: false },
        props.enabledChannels || {}
      ),
      albedo: props.albedo || '#bcb49e',
      metallic: props.metallic ?? 0.0,
      roughness: props.roughness ?? 0.46,
      height: props.height ?? 0.50,
      emissive: props.emissive || '#000000',
      grainNoise: props.grainNoise ?? 0.04,
      brushed: !!props.brushed,
      hammered: !!props.hammered,
      mask: props.mask || null, // null or Uint8ClampedArray(TEX*TEX) 0..255
      maskInverted: !!props.maskInverted,
      effects: props.effects ? [...props.effects] : [],
      maps: null, // optional imported raster maps for fill
    });

    const makePaintLayer = (name, blendMode = 'normal', opacity = 1.0, maskArr = null) => ({
      id: 'l_' + Math.random().toString(36).slice(2, 8),
      kind: 'paint',
      name,
      visible: true,
      blendMode,
      opacity,
      enabledChannels: { albedo: true, metallic: true, roughness: true, heightMap: true, emissive: false },
      albedo: '#e88b35',
      metallic: 0.0,
      roughness: 0.45,
      height: 0.55,
      emissive: '#000000',
      bufs: allocChanMaps(TEX, false),
      mask: maskArr,
      maskInverted: false,
      effects: [],
    });

    const makeFolderLayer = (name) => ({
      id: 'g_' + Math.random().toString(36).slice(2, 8),
      kind: 'folder',
      name,
      visible: true,
      blendMode: 'normal',
      opacity: 1.0,
      expanded: true,
      mask: null,
      maskInverted: false,
      effects: [],
    });

    const makeDefaultSets = () => [
      {
        id: 'set_shell',
        name: 'Plastic shell',
        resLabel: TEX + '×' + TEX,
        shader: 'Main shader',
        meshShape: 'cube',
        selectedLayerIdx: 2,
        activeChannels: { albedo: true, metallic: true, roughness: true, heightMap: true, normal: true, ao: true, emissive: true },
        meshMaps: null,
        layers: [
          makeFillLayer('ABS Base Shell', { albedo: '#dcd0b2', metallic: 0.0, roughness: 0.42, height: 0.50, grainNoise: 0.04 }),
          makeFolderLayer('Surface Details'),
          makePaintLayer('Paint Stroke Layer', 'normal', 1.0),
        ],
      },
      {
        id: 'set_trim',
        name: 'Trim & Frame',
        resLabel: TEX + '×' + TEX,
        shader: 'Main shader',
        meshShape: 'sphere',
        selectedLayerIdx: 1,
        activeChannels: { albedo: true, metallic: true, roughness: true, heightMap: true, normal: true, ao: true, emissive: true },
        meshMaps: null,
        layers: [
          makeFillLayer('Steel Frame', { albedo: '#565c66', metallic: 0.92, roughness: 0.34, height: 0.52, grainNoise: 0.08 }),
          makePaintLayer('Edge Paint', 'normal', 1.0),
        ],
      },
      {
        id: 'set_chrome',
        name: 'Knobs & Chrome',
        resLabel: TEX + '×' + TEX,
        shader: 'Main shader',
        meshShape: 'cylinder',
        selectedLayerIdx: 0,
        activeChannels: { albedo: true, metallic: true, roughness: true, heightMap: true, normal: true, ao: true, emissive: true },
        meshMaps: null,
        layers: [
          makeFillLayer('Polished Chrome', { albedo: '#eef2f6', metallic: 1.0, roughness: 0.08, height: 0.50, grainNoise: 0.02 }),
        ],
      },
    ];
    state.textureSets = makeDefaultSets();

    const cachedMaps = {};
    for (const ch of DOC_CHANNELS) cachedMaps[ch.id] = new Uint8Array(TEX * TEX * 4);
    cachedMaps.size = TEX; cachedMaps.width = TEX; cachedMaps.height = TEX;

    const getSet = () => state.textureSets[clamp(state.activeSetIdx, 0, state.textureSets.length - 1)];
    const getLayers = () => getSet().layers;
    const getSelectedIdx = () => {
      const s = getSet();
      s.selectedLayerIdx = clamp(s.selectedLayerIdx, 0, Math.max(0, s.layers.length - 1));
      return s.selectedLayerIdx;
    };
    const getActiveLayer = () => getLayers()[getSelectedIdx()];

    const computeMeshMaps = (setObj) => {
      if (setObj.meshMaps && setObj.meshMaps.size === TEX) return setObj.meshMaps;
      const cur = new Float32Array(TEX * TEX);
      const ao = new Float32Array(TEX * TEX);
      for (let y = 0; y < TEX; y++) {
        const v = y / TEX;
        for (let x = 0; x < TEX; x++) {
          const u = x / TEX;
          const idx = y * TEX + x;
          const bx = Math.min(u, 1 - u), by = Math.min(v, 1 - v);
          const edgeDist = Math.min(bx, by);
          const bevel = clamp(1 - edgeDist * 6.5, 0, 1);
          const cavity = clamp(Math.sin(u * Math.PI * 4) * Math.sin(v * Math.PI * 4) * 0.5 + 0.5, 0, 1);
          cur[idx] = clamp(bevel * 0.65 + (1 - cavity) * 0.35, 0, 1);
          ao[idx] = clamp(1 - cavity * 0.32 - bevel * 0.15, 0.2, 1);
        }
      }
      setObj.meshMaps = { size: TEX, curvature: cur, ao };
      return setObj.meshMaps;
    };

    const generateMaskArray = (genId) => {
      const s = getSet();
      const mm = computeMeshMaps(s);
      const hBuf = cachedMaps.heightMap;
      const mask = new Uint8ClampedArray(TEX * TEX);
      const seed = (Date.now() & 4095) + 19;
      for (let y = 0; y < TEX; y++) {
        const v = y / TEX;
        for (let x = 0; x < TEX; x++) {
          const u = x / TEX;
          const pIdx = y * TEX + x;
          const hv = hBuf[pIdx * 4] / 255;
          const curv = mm.curvature[pIdx];
          const aoV = mm.ao[pIdx];
          const n = S.brushFbm3(u * 6, v * 6, 0.5, 4, seed);
          let m = 0;
          if (genId === 'edge_wear') {
            const dx = Math.abs(hv - hBuf[(y * TEX + wrapInt(x - 1, TEX)) * 4] / 255);
            const dy = Math.abs(hv - hBuf[(wrapInt(y - 1, TEX) * TEX + x) * 4] / 255);
            m = clamp(curv * 0.65 + (dx + dy) * 6.5 + (n - 0.48) * 1.3, 0, 1);
          } else if (genId === 'cavity_dirt') {
            m = clamp(((1 - aoV) * 1.2 + (1 - hv) * 0.7) * smoothstep(0.32, 0.75, n), 0, 1);
          } else if (genId === 'rust') {
            m = smoothstep(0.46, 0.68, n * 0.75 + (1 - hv) * 0.35);
          } else if (genId === 'moss') {
            m = smoothstep(0.46, 0.68, S.brushFbm3(u * 4.5, v * 4.5, 1.4, 4, seed + 77) * 0.72 + (1 - hv) * 0.32);
          } else if (genId === 'scratches') {
            const st = S.brushValueNoise3(u * 2.5, v * 36, seed * 0.1, seed);
            m = st > 0.76 && n > 0.40 ? clamp((st - 0.76) * 4.2, 0, 1) : 0;
          } else if (genId === 'specks') {
            const sp = S.brushHash3(x, y, seed, 99);
            m = sp > 0.94 ? 1 : (sp > 0.88 ? 0.55 : 0);
          } else if (genId === 'curvature') {
            m = clamp(curv * 1.15, 0, 1);
          } else {
            m = smoothstep(0.32, 0.76, n);
          }
          mask[pIdx] = Math.round(clamp(m, 0, 1) * 255);
        }
      }
      return mask;
    };

    const pushUndo = () => {
      const lyr = getActiveLayer();
      if (!lyr) return;
      const snap = {
        setIdx: state.activeSetIdx,
        layerId: lyr.id,
        mask: lyr.mask ? new Uint8ClampedArray(lyr.mask) : null,
        bufs: lyr.bufs ? Object.fromEntries(Object.entries(lyr.bufs).map(([k, v]) => [k, new Uint8ClampedArray(v)])) : null,
      };
      state.undoStack.push(snap);
      if (state.undoStack.length > 20) state.undoStack.shift();
      state.redoStack.length = 0;
    };

    // Sample procedural Fill Layer at pixel (x, y)
    const sampleFillPixel = (lyr, x, y, chId) => {
      if (lyr.maps && lyr.maps[chId]) {
        const m = lyr.maps[chId];
        const mSz = Math.round(Math.sqrt(m.length / 4)) || TEX;
        const sc = Math.max(0.25, Number(lyr.scale) || 1);
        const ang = ((Number(lyr.rotation) || 0) * Math.PI) / 180;
        const u0 = x / TEX - 0.5, v0 = y / TEX - 0.5;
        const ru = (u0 * Math.cos(ang) - v0 * Math.sin(ang)) * sc + 0.5;
        const rv = (u0 * Math.sin(ang) + v0 * Math.cos(ang)) * sc + 0.5;
        const px = wrapInt(Math.floor(ru * mSz), mSz), py = wrapInt(Math.floor(rv * mSz), mSz);
        const si = (py * mSz + px) * 4;
        return [m[si] / 255, m[si + 1] / 255, m[si + 2] / 255];
      }
      const sc = Math.max(0.25, Number(lyr.scale) || 1);
      const u = (x / TEX) * sc, v = (y / TEX) * sc;
      let grain = 0;
      if (lyr.brushed) {
        grain = (S.brushValueNoise3(u * 4, v * 46, 0.3, 17) - 0.5) * 0.14;
      } else if (lyr.hammered) {
        grain = (S.brushValueNoise3(u * 16, v * 16, 0.6, 29) - 0.5) * 0.22;
      } else if (lyr.grainNoise > 0.005) {
        grain = (S.brushFbm3(u * 6, v * 6, 0.5, 3, 7) - 0.5) * lyr.grainNoise * 1.4;
      }
      if (chId === 'albedo') {
        const rgb = hexToRgb(lyr.albedo);
        return [clamp(rgb[0] / 255 + grain * 0.28, 0, 1), clamp(rgb[1] / 255 + grain * 0.28, 0, 1), clamp(rgb[2] / 255 + grain * 0.28, 0, 1)];
      }
      if (chId === 'emissive') {
        const rgb = hexToRgb(lyr.emissive || '#000000');
        return [rgb[0] / 255, rgb[1] / 255, rgb[2] / 255];
      }
      if (chId === 'metallic') {
        const v1 = clamp(Number(lyr.metallic ?? 0), 0, 1);
        return [v1, v1, v1];
      }
      if (chId === 'roughness') {
        const v1 = clamp(Number(lyr.roughness ?? 0.5) + grain * 0.25, 0.04, 1);
        return [v1, v1, v1];
      }
      if (chId === 'heightMap') {
        const v1 = clamp(Number(lyr.height ?? 0.5) + grain * 0.5, 0, 1);
        return [v1, v1, v1];
      }
      return null;
    };

    const composeChannel = (chId) => {
      const s = getSet();
      const out = cachedMaps[chId];
      const def = DOC_CHANNELS.find((c) => c.id === chId)?.defColor || [128, 128, 128];
      for (let i = 0; i < TEX * TEX * 4; i += 4) {
        out[i] = def[0]; out[i + 1] = def[1]; out[i + 2] = def[2]; out[i + 3] = 255;
      }
      if (s.activeChannels && s.activeChannels[chId] === false) return;

      for (const lyr of s.layers) {
        if (!lyr.visible || lyr.opacity <= 0.001 || lyr.kind === 'folder') continue;
        const mode = lyr.blendMode || 'normal', op = lyr.opacity;
        const hasMask = !!lyr.mask;
        const hasInvertEff = lyr.effects && lyr.effects.some((e) => e.kind === 'invert');
        const hasBlurEff = lyr.effects && lyr.effects.some((e) => e.kind === 'blur');

        if (lyr.kind === 'fill') {
          if (lyr.enabledChannels && lyr.enabledChannels[chId] === false && !lyr.maps) continue;
          if (!lyr.maps && (chId === 'normal' || chId === 'ao')) continue;
          for (let y = 0; y < TEX; y++) {
            for (let x = 0; x < TEX; x++) {
              const pIdx = y * TEX + x;
              const i = pIdx * 4;
              let ma = hasMask ? lyr.mask[pIdx] / 255 : 1.0;
              if (lyr.maskInverted) ma = 1.0 - ma;
              if (hasInvertEff) ma = 1.0 - ma;
              const sa = clamp(ma * op, 0, 1);
              if (sa <= 0.001) continue;
              const rgb = sampleFillPixel(lyr, x, y, chId);
              if (!rgb) continue;
              const [rr, rg, rb] = GE.blendRgb32(mode, out[i] / 255, out[i + 1] / 255, out[i + 2] / 255, rgb[0], rgb[1], rgb[2], sa, i);
              out[i] = Math.round(clamp(rr, 0, 1) * 255);
              out[i + 1] = Math.round(clamp(rg, 0, 1) * 255);
              out[i + 2] = Math.round(clamp(rb, 0, 1) * 255);
              out[i + 3] = 255;
            }
          }
        } else if (lyr.kind === 'paint') {
          const b = lyr.bufs && lyr.bufs[chId];
          if (!b) continue;
          for (let y = 0; y < TEX; y++) {
            for (let x = 0; x < TEX; x++) {
              const pIdx = y * TEX + x;
              const i = pIdx * 4;
              const srcA = b[i + 3] / 255;
              if (srcA <= 0.001) continue;
              let ma = hasMask ? lyr.mask[pIdx] / 255 : 1.0;
              if (lyr.maskInverted) ma = 1.0 - ma;
              const sa = clamp(srcA * ma * op, 0, 1);
              if (sa <= 0.001) continue;
              let br = b[i] / 255, bg = b[i + 1] / 255, bb = b[i + 2] / 255;
              if (hasInvertEff) { br = 1 - br; bg = 1 - bg; bb = 1 - bb; }
              if (hasBlurEff) {
                const xl = wrapInt(x - 1, TEX), xr = wrapInt(x + 1, TEX), yt = wrapInt(y - 1, TEX), yb = wrapInt(y + 1, TEX);
                const k1 = (y * TEX + xl) * 4, k2 = (y * TEX + xr) * 4, k3 = (yt * TEX + x) * 4, k4 = (yb * TEX + x) * 4;
                br = (br + (b[k1] + b[k2] + b[k3] + b[k4]) / 255) * 0.2;
                bg = (bg + (b[k1 + 1] + b[k2 + 1] + b[k3 + 1] + b[k4 + 1]) / 255) * 0.2;
                bb = (bb + (b[k1 + 2] + b[k2 + 2] + b[k3 + 2] + b[k4 + 2]) / 255) * 0.2;
              }
              const [rr, rg, rb] = GE.blendRgb32(mode, out[i] / 255, out[i + 1] / 255, out[i + 2] / 255, br, bg, bb, sa, i);
              out[i] = Math.round(clamp(rr, 0, 1) * 255);
              out[i + 1] = Math.round(clamp(rg, 0, 1) * 255);
              out[i + 2] = Math.round(clamp(rb, 0, 1) * 255);
              out[i + 3] = 255;
            }
          }
        }
      }
    };

    const updateDerivedMaps = () => {
      const hBuf = cachedMaps.heightMap;
      const nBuf = cachedMaps.normal;
      const aoBuf = cachedMaps.ao;
      const mm = computeMeshMaps(getSet());
      const sH = (x, y) => hBuf[(wrapInt(y, TEX) * TEX + wrapInt(x, TEX)) * 4] / 255;
      for (let y = 0; y < TEX; y++) {
        for (let x = 0; x < TEX; x++) {
          const hc = sH(x, y);
          const dx = (hc - sH(x - 1, y)) * 2.4;
          const dy = (hc - sH(x, y - 1)) * 2.4;
          let nx = -dx, ny = dy, nz = 1;
          const len = Math.hypot(nx, ny, nz) || 1;
          const pIdx = y * TEX + x;
          const i = pIdx * 4;
          nBuf[i] = Math.round(((nx / len) * 0.5 + 0.5) * 255);
          nBuf[i + 1] = Math.round(((ny / len) * 0.5 + 0.5) * 255);
          nBuf[i + 2] = Math.round(((nz / len) * 0.5 + 0.5) * 255);
          nBuf[i + 3] = 255;
          const aoV = Math.round(clamp(mm.ao[pIdx] * (0.65 + 0.35 * hc), 0.15, 1) * 255);
          aoBuf[i] = aoBuf[i + 1] = aoBuf[i + 2] = aoV;
          aoBuf[i + 3] = 255;
        }
      }
    };

    const composeAll = () => {
      for (const ch of DOC_CHANNELS) composeChannel(ch.id);
      updateDerivedMaps();
    };

    // ---- Painting Engine (multi-channel + per-stroke opacity-capped coverage!) ----
    let cloneSrc = [TEX * 0.25, TEX * 0.25];
    let stroke = null;
    let smudgeCarry = null;
    let previewOverlay = null; // { tool, x0, y0, x1, y1 }

    const beginStroke = (lyr) => {
      smudgeCarry = null;
      if (!lyr) { stroke = null; return; }
      const paintOnMask = state.editingTarget === 'mask' && !!lyr.mask;
      if (paintOnMask) {
        stroke = {
          kind: 'mask',
          layerId: lyr.id,
          coverage: new Float32Array(TEX * TEX),
          baseMask: new Uint8ClampedArray(lyr.mask),
          baseBufs: null,
        };
      } else if (lyr.kind === 'paint' && lyr.bufs) {
        const baseBufs = {};
        for (const chKey of ['albedo', 'metallic', 'roughness', 'heightMap', 'emissive']) {
          if (lyr.bufs[chKey]) baseBufs[chKey] = new Uint8ClampedArray(lyr.bufs[chKey]);
        }
        stroke = {
          kind: 'paint',
          layerId: lyr.id,
          coverage: new Float32Array(TEX * TEX),
          baseMask: null,
          baseBufs,
        };
      } else {
        stroke = null;
      }
    };
    const endStroke = () => {
      stroke = null;
      smudgeCarry = null;
      previewOverlay = null;
    };

    const symPoints = (x, y) => {
      const pts = [[x, y]], c = TEX * 0.5;
      if (state.symmetry === 'x' || state.symmetry === 'xy') pts.push([TEX - x, y]);
      if (state.symmetry === 'y' || state.symmetry === 'xy') pts.push([x, TEX - y]);
      if (state.symmetry === 'xy') pts.push([TEX - x, TEX - y]);
      if (state.symmetry === 'r4' || state.symmetry === 'r8') {
        const n = state.symmetry === 'r4' ? 4 : 8;
        const dx = x - c, dy = y - c;
        for (let k = 1; k < n; k++) {
          const a = (Math.PI * 2 * k) / n;
          pts.push([c + dx * Math.cos(a) - dy * Math.sin(a), c + dx * Math.sin(a) + dy * Math.cos(a)]);
        }
      }
      return pts;
    };

    const getBrushTargetColor = (chKey) => {
      if (chKey === 'albedo') return hexToRgb(state.brushMat.albedo);
      if (chKey === 'emissive') return hexToRgb(state.brushMat.emissive);
      if (chKey === 'metallic') { const v = Math.round(state.brushMat.metallic * 255); return [v, v, v]; }
      if (chKey === 'roughness') { const v = Math.round(state.brushMat.roughness * 255); return [v, v, v]; }
      const v = Math.round(state.brushMat.height * 255); return [v, v, v];
    };

    const applyPolyFill = (lyr) => {
      if (!lyr) return;
      if (state.editingTarget === 'mask' && lyr.mask) {
        const v = Math.round(clamp(state.opacity, 0, 1) * 255);
        lyr.mask.fill(v);
        state.dirty = true;
        return;
      }
      if (lyr.kind !== 'paint' || !lyr.bufs) return;
      const opByte = Math.round(clamp(state.opacity, 0, 1) * 255);
      for (const chKey of ['albedo', 'metallic', 'roughness', 'heightMap', 'emissive']) {
        if (!state.brushMat.channels[chKey] || !lyr.bufs[chKey]) continue;
        const c = getBrushTargetColor(chKey);
        const b = lyr.bufs[chKey];
        for (let i = 0; i < b.length; i += 4) {
          b[i] = c[0]; b[i + 1] = c[1]; b[i + 2] = c[2]; b[i + 3] = opByte;
        }
      }
      state.dirty = true;
    };

    const stampSingle = (lyr, cx, cy, angleRad) => {
      const sRand = ((state.seed * 1664525 + 1013904223) >>> 0);
      state.seed = (sRand + 1) >>> 0;
      const r01 = (sRand >>> 8) / 16777215;
      const r02 = S.brushHash3(Math.round(cx), Math.round(cy), sRand & 255, 17);
      const r03 = S.brushHash3(Math.round(cy), Math.round(cx), sRand & 255, 43);
      const rad = Math.max(1, state.size * (1 + (r01 * 2 - 1) * state.jSize * 0.55) * 0.5);
      const rCeil = Math.ceil(rad);
      const ang = angleRad + (r02 * 2 - 1) * state.jAngle * Math.PI;
      const ca = Math.cos(ang), sa = Math.sin(ang);
      const jx = (r02 - 0.5) * 2 * state.jPos * rad;
      const jy = (r03 - 0.5) * 2 * state.jPos * rad;
      const dabFlow = clamp(state.flow * (1 - r03 * state.jFlow * 0.72), 0.02, 1);
      const erase = state.tool === 'eraser', smudge = state.tool === 'smudge', clone = state.tool === 'clone';
      const paintOnMask = state.editingTarget === 'mask' && !!lyr.mask;

      if (paintOnMask) {
        const useSession = stroke && stroke.kind === 'mask' && stroke.layerId === lyr.id;
        for (let dy = -rCeil; dy <= rCeil; dy++) {
          for (let dx = -rCeil; dx <= rCeil; dx++) {
            const nx = dx / rad, ny = dy / rad;
            const maskA = S.sampleBrushAlpha(state.alpha, nx * ca + ny * sa, -nx * sa + ny * ca, state.hardness, sRand & 1023, state.alphaInvert, state.alphaContrast);
            if (maskA <= 0.002) continue;
            const px = wrapInt(Math.floor(cx + jx) + dx, TEX);
            const py = wrapInt(Math.floor(cy + jy) + dy, TEX);
            const pIdx = py * TEX + px;
            if (useSession) {
              const nextCov = S.combineCoverage(stroke.coverage[pIdx], maskA * dabFlow, state.stampBlend);
              if (nextCov <= stroke.coverage[pIdx] + 1e-4) continue;
              stroke.coverage[pIdx] = nextCov;
              const strokeA = clamp(nextCov * state.opacity, 0, 1);
              lyr.mask[pIdx] = Math.round(clamp(lerp(stroke.baseMask[pIdx], erase ? 0 : 255, strokeA), 0, 255));
            } else {
              const a = clamp(maskA * state.opacity * dabFlow, 0, 1);
              lyr.mask[pIdx] = Math.round(clamp(lerp(lyr.mask[pIdx], erase ? 0 : 255, a), 0, 255));
            }
          }
        }
        return;
      }

      if (lyr.kind !== 'paint' || !lyr.bufs) return;
      const targets = [];
      for (const chKey of ['albedo', 'metallic', 'roughness', 'heightMap', 'emissive']) {
        if (!state.brushMat.channels[chKey]) continue;
        targets.push({ id: chKey, buf: lyr.bufs[chKey], col: getBrushTargetColor(chKey) });
      }
      if (!targets.length) return;

      const useSession = !smudge && stroke && stroke.kind === 'paint' && stroke.layerId === lyr.id && stroke.baseBufs;
      if (smudge && !smudgeCarry) {
        const si = (wrapInt(Math.floor(cy), TEX) * TEX + wrapInt(Math.floor(cx), TEX)) * 4;
        smudgeCarry = {};
        for (const t of targets) {
          const cm = cachedMaps[t.id];
          smudgeCarry[t.id] = [cm[si], cm[si + 1], cm[si + 2]];
        }
      }

      for (let dy = -rCeil; dy <= rCeil; dy++) {
        for (let dx = -rCeil; dx <= rCeil; dx++) {
          const nx = dx / rad, ny = dy / rad;
          const maskA = S.sampleBrushAlpha(state.alpha, nx * ca + ny * sa, -nx * sa + ny * ca, state.hardness, sRand & 1023, state.alphaInvert, state.alphaContrast);
          if (maskA <= 0.002) continue;
          const px = wrapInt(Math.floor(cx + jx) + dx, TEX);
          const py = wrapInt(Math.floor(cy + jy) + dy, TEX);
          const pIdx = py * TEX + px;
          const idx = pIdx * 4;
          const cloneIdx = (wrapInt(Math.floor(cloneSrc[1]) + dy, TEX) * TEX + wrapInt(Math.floor(cloneSrc[0]) + dx, TEX)) * 4;

          let strokeA = clamp(maskA * state.opacity * dabFlow, 0, 1);
          if (useSession) {
            const nextCov = S.combineCoverage(stroke.coverage[pIdx], maskA * dabFlow, state.stampBlend);
            if (nextCov <= stroke.coverage[pIdx] + 1e-4) continue;
            stroke.coverage[pIdx] = nextCov;
            strokeA = clamp(nextCov * state.opacity, 0, 1);
          }

          for (const t of targets) {
            const b = t.buf;
            if (useSession && stroke.baseBufs[t.id]) {
              const base = stroke.baseBufs[t.id];
              const da = base[idx + 3] / 255;
              if (erase) {
                b[idx + 3] = Math.round(base[idx + 3] * (1 - strokeA));
              } else {
                let sr = t.col[0], sg = t.col[1], sb = t.col[2];
                if (clone) {
                  const cm = cachedMaps[t.id];
                  sr = cm[cloneIdx]; sg = cm[cloneIdx + 1]; sb = cm[cloneIdx + 2];
                }
                const outA = strokeA + da * (1 - strokeA);
                if (outA > 1e-4) {
                  b[idx]     = Math.round(clamp((sr * strokeA + base[idx]     * da * (1 - strokeA)) / outA, 0, 255));
                  b[idx + 1] = Math.round(clamp((sg * strokeA + base[idx + 1] * da * (1 - strokeA)) / outA, 0, 255));
                  b[idx + 2] = Math.round(clamp((sb * strokeA + base[idx + 2] * da * (1 - strokeA)) / outA, 0, 255));
                  b[idx + 3] = Math.round(clamp(outA, 0, 1) * 255);
                }
              }
            } else if (erase) {
              b[idx + 3] = Math.round(b[idx + 3] * (1 - strokeA));
            } else {
              let sr = t.col[0], sg = t.col[1], sb = t.col[2];
              if (smudge && smudgeCarry[t.id]) {
                sr = smudgeCarry[t.id][0]; sg = smudgeCarry[t.id][1]; sb = smudgeCarry[t.id][2];
              } else if (clone) {
                const cm = cachedMaps[t.id];
                sr = cm[cloneIdx]; sg = cm[cloneIdx + 1]; sb = cm[cloneIdx + 2];
              }
              const da = b[idx + 3] / 255;
              const effA = smudge ? strokeA * 0.5 : strokeA;
              const outA = smudge ? Math.max(da, effA) : (effA + da * (1 - effA));
              if (outA > 1e-4) {
                b[idx]     = Math.round(clamp((sr * effA + b[idx]     * da * (1 - effA)) / outA, 0, 255));
                b[idx + 1] = Math.round(clamp((sg * effA + b[idx + 1] * da * (1 - effA)) / outA, 0, 255));
                b[idx + 2] = Math.round(clamp((sb * effA + b[idx + 2] * da * (1 - effA)) / outA, 0, 255));
                b[idx + 3] = Math.round(clamp(outA, 0, 1) * 255);
              }
            }
          }
        }
      }

      if (smudge && smudgeCarry) {
        const si = (wrapInt(Math.floor(cy), TEX) * TEX + wrapInt(Math.floor(cx), TEX)) * 4;
        for (const t of targets) {
          const cm = cachedMaps[t.id];
          const c = smudgeCarry[t.id];
          c[0] = lerp(c[0], cm[si], 0.16);
          c[1] = lerp(c[1], cm[si + 1], 0.16);
          c[2] = lerp(c[2], cm[si + 2], 0.16);
        }
      }
    };

    const ensurePaintLayerIfNeeded = () => {
      let lyr = getActiveLayer();
      if (!lyr || (state.editingTarget === 'layer' && lyr.kind !== 'paint')) {
        const s = getSet();
        lyr = makePaintLayer('Paint ' + s.layers.length, 'normal', 1.0);
        s.layers.push(lyr);
        s.selectedLayerIdx = s.layers.length - 1;
        state.editingTarget = 'layer';
        renderLayers();
      }
      return lyr;
    };

    const stampLine = (x0, y0, x1, y1) => {
      const lyr = state.editingTarget === 'mask' && getActiveLayer()?.mask ? getActiveLayer() : ensurePaintLayerIfNeeded();
      if (!lyr) return;
      if (!stroke || stroke.layerId !== lyr.id) beginStroke(lyr);
      const dist = Math.hypot(x1 - x0, y1 - y0);
      const step = Math.max(1, state.size * Math.max(0.05, state.spacing));
      const n = Math.max(1, Math.ceil(dist / step));
      const ang = state.followPath && dist > 0.5 ? Math.atan2(y1 - y0, x1 - x0) : 0;
      for (let i = 0; i <= n; i++) {
        const t = i / n;
        for (const [sx, sy] of symPoints(lerp(x0, x1, t), lerp(y0, y1, t))) {
          stampSingle(lyr, sx, sy, ang);
        }
      }
      state.dirty = true;
    };

    // ---- UI DOM Elements ----
    const tipCanvas = h('canvas', { class: 'tp-tip-preview', width: 40, height: 40 });
    const updateTipPreview = () => S.renderAlphaThumb(tipCanvas, state.alpha, state.hardness, hexToRgb(state.brushMat.albedo), 11);

    const paintCanvas = h('canvas', { class: 'tp-canvas', width: TEX, height: TEX });
    const paintCtx = paintCanvas.getContext('2d');
    const offCanvas = document.createElement('canvas');
    offCanvas.width = TEX; offCanvas.height = TEX;
    const offCtx = offCanvas.getContext('2d');
    const cursorEl = h('div', { class: 'tp-cursor', hidden: true });
    const canvas2dBar = h('div', { class: 'cs-3d-bar' });
    const uvGizmo = h('canvas', { class: 'cs-3d-gizmo', width: 38, height: 38, title: 'UV Axis' });
    (() => {
      const g = uvGizmo.getContext('2d');
      g.font = 'bold 9px sans-serif';
      g.strokeStyle = '#d95b5b'; g.lineWidth = 1.6;
      g.beginPath(); g.moveTo(10, 28); g.lineTo(28, 28); g.stroke();
      g.fillStyle = '#d95b5b'; g.fillText('U', 30, 31);
      g.strokeStyle = '#58c068';
      g.beginPath(); g.moveTo(10, 28); g.lineTo(10, 10); g.stroke();
      g.fillStyle = '#58c068'; g.fillText('V', 6, 8);
    })();
    const canvasBox = h('div', { class: 'tp-canvas-box' },
      canvas2dBar,
      h('div', { class: 'tp-2d-stage' }, paintCanvas, cursorEl, uvGizmo)
    );

    const statusBar = h('div', { class: 'tc-status mono dim', text: 'UI: 1 ms · Layer memory: 2.1 MB · 128×128' });

    let last3DPt = null;
    const view3D = S.createStudio3DViewport({
      paintable: true,
      shape: 'sphere',
      size: 210,
      onPaintStart(u, v) {
        if (state.tool === 'picker') {
          composeAll();
          const i = (wrapInt(Math.floor(v * TEX), TEX) * TEX + wrapInt(Math.floor(u * TEX), TEX)) * 4;
          const b = cachedMaps.albedo;
          state.brushMat.albedo = rgbToHex(b[i], b[i + 1], b[i + 2]);
          renderPropsPanel(); updateTipPreview();
          return;
        }
        pushUndo();
        const x = u * TEX, y = v * TEX;
        if (state.tool === 'polyfill') {
          const lyr = state.editingTarget === 'mask' && getActiveLayer()?.mask ? getActiveLayer() : ensurePaintLayerIfNeeded();
          applyPolyFill(lyr);
          drawAll(); renderLayers();
          return;
        }
        const lyr = state.editingTarget === 'mask' && getActiveLayer()?.mask ? getActiveLayer() : ensurePaintLayerIfNeeded();
        beginStroke(lyr);
        last3DPt = [x, y];
        stampLine(x, y, x, y);
        drawAll();
      },
      onPaintMove(u, v) {
        if (!last3DPt) return;
        const x = u * TEX, y = v * TEX;
        if (Math.hypot(x - last3DPt[0], y - last3DPt[1]) < TEX * 0.45) {
          stampLine(last3DPt[0], last3DPt[1], x, y);
        } else {
          stampLine(x, y, x, y);
        }
        last3DPt = [x, y];
        drawAll();
      },
      onPaintEnd() { last3DPt = null; endStroke(); renderLayers(); },
    });

    const drawAll = () => {
      const t0 = performance.now();
      composeAll();
      const chKey = state.docChannel;
      const buf = cachedMaps[chKey] || cachedMaps.albedo;
      if (offCanvas.width !== TEX || offCanvas.height !== TEX) {
        offCanvas.width = TEX; offCanvas.height = TEX;
      }
      const img = offCtx.createImageData(TEX, TEX);
      img.data.set(buf);
      offCtx.putImageData(img, 0, 0);

      const sz = state.tile2x2 ? TEX * 2 : TEX;
      if (paintCanvas.width !== sz || paintCanvas.height !== sz) {
        paintCanvas.width = sz; paintCanvas.height = sz;
      }
      paintCtx.imageSmoothingEnabled = true;
      paintCtx.drawImage(offCanvas, 0, 0);
      if (state.tile2x2) {
        paintCtx.drawImage(offCanvas, TEX, 0);
        paintCtx.drawImage(offCanvas, 0, TEX);
        paintCtx.drawImage(offCanvas, TEX, TEX);
      }
      if (state.showUvGrid) {
        paintCtx.strokeStyle = 'rgba(255,255,255,0.22)';
        paintCtx.lineWidth = 1;
        for (let i = 1; i < 4; i++) {
          const p = (sz / 4) * i + 0.5;
          paintCtx.beginPath(); paintCtx.moveTo(p, 0); paintCtx.lineTo(p, sz); paintCtx.stroke();
          paintCtx.beginPath(); paintCtx.moveTo(0, p); paintCtx.lineTo(sz, p); paintCtx.stroke();
        }
        paintCtx.strokeStyle = 'rgba(109,181,245,0.35)';
        paintCtx.strokeRect(sz * 0.08, sz * 0.08, sz * 0.84, sz * 0.84);
      }
      if (state.tool === 'clone') {
        const cx = cloneSrc[0], cy = cloneSrc[1];
        paintCtx.save();
        paintCtx.strokeStyle = '#38d8ff';
        paintCtx.lineWidth = 1.25;
        paintCtx.beginPath();
        paintCtx.arc(cx, cy, 6, 0, Math.PI * 2);
        paintCtx.moveTo(cx - 10, cy); paintCtx.lineTo(cx + 10, cy);
        paintCtx.moveTo(cx, cy - 10); paintCtx.lineTo(cx, cy + 10);
        paintCtx.stroke();
        paintCtx.restore();
      }
      if (previewOverlay) {
        paintCtx.save();
        paintCtx.strokeStyle = previewOverlay.tool === 'gradient' ? '#ffd166' : '#78d8ff';
        paintCtx.lineWidth = 1.5;
        paintCtx.setLineDash([4, 3]);
        paintCtx.beginPath();
        paintCtx.moveTo(previewOverlay.x0, previewOverlay.y0);
        paintCtx.lineTo(previewOverlay.x1, previewOverlay.y1);
        paintCtx.stroke();
        paintCtx.restore();
      }
      view3D.update(cachedMaps);
      state.lastUiMs = Math.max(1, Math.round(performance.now() - t0));
      const s = getSet();
      const memMb = ((s.layers.length * TEX * TEX * 4 * 5) / (1024 * 1024) + 1.4).toFixed(1);
      statusBar.textContent = `UI: ${state.lastUiMs} ms · Layer memory: ${memMb} MB · ${TEX}×${TEX} · ${s.name}`;
    };

    // ---- Canvas 2D Events ----
    const canvasPoint = (e) => {
      const r = paintCanvas.getBoundingClientRect();
      const nx = clamp((e.clientX - r.left) / Math.max(1, r.width), 0, 1);
      const ny = clamp((e.clientY - r.top) / Math.max(1, r.height), 0, 1);
      const sc = state.tile2x2 ? 2 : 1;
      return [((nx * sc) % 1) * TEX, ((ny * sc) % 1) * TEX];
    };
    const updateCursor = (e) => {
      const r = paintCanvas.getBoundingClientRect();
      const pr = paintCanvas.parentElement.getBoundingClientRect();
      const sc = state.tile2x2 ? 2 : 1;
      const dPx = Math.max(6, (state.size / (TEX * sc)) * r.width);
      cursorEl.hidden = false;
      cursorEl.style.width = dPx + 'px';
      cursorEl.style.height = dPx + 'px';
      cursorEl.style.left = (e.clientX - pr.left) + 'px';
      cursorEl.style.top = (e.clientY - pr.top) + 'px';
    };

    let painting = false, startPt = null, lastPt = null;
    paintCanvas.addEventListener('pointerenter', updateCursor);
    paintCanvas.addEventListener('pointerleave', () => { cursorEl.hidden = true; });
    paintCanvas.addEventListener('pointerdown', (e) => {
      if (e.button !== 0 && e.pointerType === 'mouse') return;
      const [x, y] = canvasPoint(e);
      if (e.altKey || (state.tool === 'clone' && e.shiftKey)) {
        cloneSrc = [x, y];
        drawAll();
        if (api?.onToast) api.onToast('Clone source set');
        return;
      }
      if (state.tool === 'picker') {
        composeAll();
        const i = (wrapInt(Math.floor(y), TEX) * TEX + wrapInt(Math.floor(x), TEX)) * 4;
        const b = cachedMaps.albedo;
        state.brushMat.albedo = rgbToHex(b[i], b[i + 1], b[i + 2]);
        renderPropsPanel(); updateTipPreview();
        return;
      }
      pushUndo();
      if (state.tool === 'polyfill') {
        const lyr = state.editingTarget === 'mask' && getActiveLayer()?.mask ? getActiveLayer() : ensurePaintLayerIfNeeded();
        applyPolyFill(lyr);
        drawAll(); renderLayers();
        return;
      }
      const lyr = state.editingTarget === 'mask' && getActiveLayer()?.mask ? getActiveLayer() : ensurePaintLayerIfNeeded();
      beginStroke(lyr);
      painting = true; startPt = [x, y]; lastPt = [x, y];
      paintCanvas.setPointerCapture?.(e.pointerId);
      if (state.tool === 'line' || state.tool === 'gradient') {
        previewOverlay = { tool: state.tool, x0: x, y0: y, x1: x, y1: y };
        drawAll();
      } else {
        stampLine(x, y, x, y); drawAll();
      }
    });
    paintCanvas.addEventListener('pointermove', (e) => {
      updateCursor(e);
      if (!painting) return;
      const [x, y] = canvasPoint(e);
      if (state.tool === 'line' || state.tool === 'gradient') {
        previewOverlay = { tool: state.tool, x0: startPt[0], y0: startPt[1], x1: x, y1: y };
        drawAll();
        return;
      }
      const sm = state.stabilizer ? 0.38 : 1.0;
      const nx = lerp(lastPt[0], x, sm), ny = lerp(lastPt[1], y, sm);
      stampLine(lastPt[0], lastPt[1], nx, ny);
      lastPt = [nx, ny];
      drawAll();
    });
    const finish2D = (e) => {
      if (!painting) return;
      const [x, y] = canvasPoint(e);
      previewOverlay = null;
      if (state.tool === 'line' && startPt) {
        stampLine(startPt[0], startPt[1], x, y);
        drawAll();
      } else if (state.tool === 'gradient' && startPt) {
        const lyr = state.editingTarget === 'mask' && getActiveLayer()?.mask ? getActiveLayer() : ensurePaintLayerIfNeeded();
        const dx = x - startPt[0], dy = y - startPt[1], len2 = Math.max(1, dx * dx + dy * dy);
        for (let py = 0; py < TEX; py++) {
          for (let px = 0; px < TEX; px++) {
            const t = clamp(((px - startPt[0]) * dx + (py - startPt[1]) * dy) / len2, 0, 1);
            const gA = (1 - t) * state.opacity;
            if (state.editingTarget === 'mask' && lyr.mask) {
              lyr.mask[py * TEX + px] = Math.round(clamp(gA * 255, 0, 255));
            } else if (lyr.bufs) {
              const i = (py * TEX + px) * 4;
              for (const chKey of ['albedo', 'metallic', 'roughness', 'heightMap', 'emissive']) {
                if (!state.brushMat.channels[chKey] || !lyr.bufs[chKey]) continue;
                const c = getBrushTargetColor(chKey);
                const b = lyr.bufs[chKey];
                b[i] = c[0]; b[i + 1] = c[1]; b[i + 2] = c[2];
                b[i + 3] = Math.round(clamp(gA * 255, 0, 255));
              }
            }
          }
        }
        state.dirty = true; drawAll();
      }
      painting = false; startPt = null; lastPt = null;
      endStroke();
      renderLayers();
    };
    paintCanvas.addEventListener('pointerup', finish2D);
    paintCanvas.addEventListener('pointercancel', finish2D);

    // ---- Assets Shelf (Materials Spheres, Smart Materials, Smart Masks, Brushes, Alphas) ----
    const shelfTabsEl = h('div', { class: 'tc-shelf-tabs' });
    const shelfSearchInp = h('input', { type: 'search', class: 'mn-search', placeholder: 'Search all assets…' });
    shelfSearchInp.addEventListener('input', () => { state.shelfQuery = shelfSearchInp.value.trim().toLowerCase(); renderShelf(); });
    const shelfGrid = h('div', { class: 'tc-asset-grid' });

    const applyMaterialAsset = (mat) => {
      const s = getSet();
      const lyr = makeFillLayer(mat.name, {
        albedo: rgbToHex(mat.color[0], mat.color[1], mat.color[2]),
        metallic: mat.metal,
        roughness: mat.rough,
        height: 0.50,
        grainNoise: mat.noise || 0.05,
        brushed: !!mat.brushed,
        hammered: !!mat.hammered,
        enabledChannels: { albedo: true, metallic: true, roughness: true, heightMap: true, emissive: false },
      });
      s.layers.push(lyr);
      s.selectedLayerIdx = s.layers.length - 1;
      state.dirty = true;
      renderLayers(); renderPropsPanel(); drawAll();
      if (api?.onToast) api.onToast('Added material layer: ' + mat.name);
    };

    const applySmartMaterialPreset = (presetId) => {
      if (!GE) return;
      const g = GE.createGraph(presetId);
      const maps = GE.evaluateGraph(g, TEX, { includePreviews: false });
      const s = getSet();
      const label = GE.GRAPH_PRESETS[presetId]?.label || presetId;
      const lyr = makeFillLayer(label, { maps, scale: 1.0 });
      s.layers.push(lyr);
      s.selectedLayerIdx = s.layers.length - 1;
      state.dirty = true;
      renderLayers(); renderPropsPanel(); drawAll();
      if (api?.onToast) api.onToast('Added Smart Material: ' + label);
    };

    const applySmartMaskAsset = (gen) => {
      const s = getSet();
      const cur = getActiveLayer();
      if (cur && cur.kind === 'fill' && state.editingTarget === 'mask') {
        cur.mask = generateMaskArray(gen.id);
      } else {
        const mask = generateMaskArray(gen.id);
        const lyr = makeFillLayer(gen.label, {
          albedo: rgbToHex(gen.color[0], gen.color[1], gen.color[2]),
          metallic: gen.id === 'edge_wear' || gen.id === 'scratches' ? 0.85 : 0.0,
          roughness: gen.id === 'rust' || gen.id === 'dirt' ? 0.88 : 0.35,
          blendMode: gen.blend,
          opacity: 0.88,
          mask,
        });
        s.layers.push(lyr);
        s.selectedLayerIdx = s.layers.length - 1;
      }
      state.dirty = true;
      renderLayers(); renderPropsPanel(); drawAll();
      if (api?.onToast) api.onToast('Applied Smart Mask: ' + gen.label);
    };

    const renderShelf = () => {
      const prevScroll = shelfGrid.scrollTop;
      const tabs = [
        ['materials', 'Materials'],
        ['smartmat', 'Smart Mat'],
        ['smartmask', 'Masks'],
        ['brushes', 'Brushes'],
        ['alphas', 'Alphas'],
      ];
      shelfTabsEl.replaceChildren(...tabs.map(([id, lbl]) => h('button', {
        type: 'button',
        class: state.shelfTab === id ? 'on' : '',
        text: lbl,
        onclick: () => { state.shelfTab = id; renderShelf(); },
      })));

      const q = state.shelfQuery;
      if (state.shelfTab === 'materials') {
        const list = S.MATERIAL_ASSETS.filter((m) => !q || m.name.toLowerCase().includes(q) || m.cat.toLowerCase().includes(q));
        shelfGrid.replaceChildren(...list.map((m) => {
          const cv = h('canvas', { width: 46, height: 46 });
          S.renderSphereThumb(cv, m);
          return h('button', {
            type: 'button',
            class: 'tc-asset-card',
            title: `${m.name} (${m.cat}) — Click to add as Fill Layer`,
            onclick: () => applyMaterialAsset(m),
          }, cv, h('span', { text: m.name }));
        }));
      } else if (state.shelfTab === 'smartmat') {
        const entries = Object.entries(GE.GRAPH_PRESETS).filter(([id, p]) => id !== 'empty' && (!q || p.label.toLowerCase().includes(q)));
        shelfGrid.replaceChildren(...entries.map(([id, p]) => {
          const cv = h('canvas', { width: 46, height: 46 });
          const maps = GE.evaluateGraph(GE.createGraph(id), 32, { includePreviews: false });
          S.renderSphereThumb(cv, maps);
          return h('button', {
            type: 'button',
            class: 'tc-asset-card',
            title: p.label + ' — Procedural PBR Smart Material',
            onclick: () => applySmartMaterialPreset(id),
          }, cv, h('span', { text: p.label }));
        }));
      } else if (state.shelfTab === 'smartmask') {
        const list = S.SMART_GENERATORS.filter((g) => !q || g.label.toLowerCase().includes(q));
        shelfGrid.replaceChildren(...list.map((g) => {
          const cv = h('canvas', { width: 46, height: 46 });
          S.renderSphereThumb(cv, { color: g.color, metal: g.id === 'edge_wear' ? 0.8 : 0.0, rough: 0.4, noise: 0.25, hammered: true });
          return h('button', {
            type: 'button',
            class: 'tc-asset-card',
            title: g.desc,
            onclick: () => applySmartMaskAsset(g),
          }, cv, h('span', { text: g.label }));
        }));
      } else if (state.shelfTab === 'brushes') {
        const list = S.BRUSH_PRESETS.filter((p) => !q || p.label.toLowerCase().includes(q) || p.cat.toLowerCase().includes(q));
        shelfGrid.replaceChildren(...list.map((p, idx) => {
          const cv = h('canvas', { width: 38, height: 38 });
          S.renderAlphaThumb(cv, p.alpha, p.hardness, [235, 240, 248], idx * 7 + 3);
          return h('button', {
            type: 'button',
            class: 'tc-asset-card' + (state.presetId === p.id ? ' on' : ''),
            title: p.cat + ' · ' + p.label,
            onclick: () => {
              state.presetId = p.id;
              state.alpha = p.alpha; state.hardness = p.hardness; state.flow = p.flow;
              state.spacing = p.spacing; state.followPath = p.followPath;
              state.jSize = p.jSize; state.jAngle = p.jAngle; state.jFlow = p.jFlow ?? 0; state.jPos = p.jPos;
              syncBrushBarValues(); updateTipPreview(); renderShelf(); renderPropsPanel();
            },
          }, cv, h('span', { text: p.label }));
        }));
      } else {
        const list = S.ALPHA_SHAPES.filter((a) => !q || a.includes(q));
        shelfGrid.replaceChildren(...list.map((a, idx) => {
          const cv = h('canvas', { width: 38, height: 38 });
          S.renderAlphaThumb(cv, a, 0.75, [235, 240, 248], idx * 11 + 5);
          return h('button', {
            type: 'button',
            class: 'tc-asset-card' + (state.alpha === a ? ' on' : ''),
            onclick: () => { state.alpha = a; updateTipPreview(); renderShelf(); },
          }, cv, h('span', { text: a[0].toUpperCase() + a.slice(1) }));
        }));
      }
      shelfGrid.scrollTop = prevScroll;
    };

    // ---- Top Brush Bar ----
    const topBrushBar = h('div', { class: 'tc-top-bar' });
    const szSlider = h('input', { type: 'range', min: 2, max: 64, step: 1, value: state.size });
    const szVal = h('span', { class: 'mono dim', text: String(state.size) });
    szSlider.addEventListener('input', () => { state.size = Number(szSlider.value); szVal.textContent = String(state.size); });

    const hdSlider = h('input', { type: 'range', min: 0, max: 100, step: 5, value: Math.round(state.hardness * 100) });
    const hdVal = h('span', { class: 'mono dim', text: String(Math.round(state.hardness * 100)) });
    hdSlider.addEventListener('input', () => { state.hardness = Number(hdSlider.value) / 100; hdVal.textContent = hdSlider.value; updateTipPreview(); });

    const flSlider = h('input', { type: 'range', min: 5, max: 100, step: 5, value: Math.round(state.flow * 100) });
    const flVal = h('span', { class: 'mono dim', text: String(Math.round(state.flow * 100)) });
    flSlider.addEventListener('input', () => { state.flow = Number(flSlider.value) / 100; flVal.textContent = flSlider.value; });

    const opSlider = h('input', { type: 'range', min: 5, max: 100, step: 5, value: Math.round(state.opacity * 100) });
    const opVal = h('span', { class: 'mono dim', text: String(Math.round(state.opacity * 100)) });
    opSlider.addEventListener('input', () => { state.opacity = Number(opSlider.value) / 100; opVal.textContent = opSlider.value; });

    const spSlider = h('input', { type: 'range', min: 4, max: 200, step: 2, value: Math.round(state.spacing * 100) });
    const spVal = h('span', { class: 'mono dim', text: String(Math.round(state.spacing * 100)) });
    spSlider.addEventListener('input', () => { state.spacing = Number(spSlider.value) / 100; spVal.textContent = spSlider.value; });

    const symSel = h('select', { title: 'Symmetry' },
      ...[['off', 'Sym: Off'], ['x', 'Mirror X'], ['y', 'Mirror Y'], ['xy', 'Quad XY'], ['r4', 'Radial 4'], ['r8', 'Radial 8']].map(([v, t]) => h('option', { value: v, text: t }))
    );
    symSel.addEventListener('change', () => { state.symmetry = symSel.value; });

    const stabBtn = h('button', { type: 'button', text: 'Lazy', title: 'Stroke Stabilizer', onclick: () => { state.stabilizer = !state.stabilizer; stabBtn.classList.toggle('on', state.stabilizer); } });
    const syncBrushBarValues = () => {
      szSlider.value = String(state.size); szVal.textContent = String(state.size);
      hdSlider.value = String(Math.round(state.hardness * 100)); hdVal.textContent = String(Math.round(state.hardness * 100));
      flSlider.value = String(Math.round(state.flow * 100)); flVal.textContent = String(Math.round(state.flow * 100));
      opSlider.value = String(Math.round(state.opacity * 100)); opVal.textContent = String(Math.round(state.opacity * 100));
      spSlider.value = String(Math.round(state.spacing * 100)); spVal.textContent = String(Math.round(state.spacing * 100));
    };

    const viewSwitchEl = h('div', { class: 'tc-view-btns' });
    const renderTopBrushBar = () => {
      viewSwitchEl.replaceChildren(
        ...[['split', '3D|2D'], ['3d', '3D'], ['2d', '2D']].map(([v, lbl]) =>
          h('button', { type: 'button', class: state.viewMode === v ? 'on' : '', text: lbl, onclick: () => setViewMode(v) })
        ),
        h('button', { type: 'button', class: state.showUvGrid ? 'on' : '', text: 'UV', title: 'Toggle UV Grid', onclick: () => { state.showUvGrid = !state.showUvGrid; renderTopBrushBar(); drawAll(); } }),
        h('button', { type: 'button', class: state.tile2x2 ? 'on' : '', text: '2×2', title: '2×2 Seamless Repeat', onclick: () => { state.tile2x2 = !state.tile2x2; renderTopBrushBar(); drawAll(); } }),
        h('button', { type: 'button', text: 'Undo', onclick: doUndo }),
        h('button', { type: 'button', text: 'Redo', onclick: doRedo })
      );
      topBrushBar.replaceChildren(
        tipCanvas,
        h('div', { class: 'tc-top-slider' }, h('span', { text: 'Size' }), szSlider, szVal),
        h('div', { class: 'tc-top-slider' }, h('span', { text: 'Hard' }), hdSlider, hdVal),
        h('div', { class: 'tc-top-slider' }, h('span', { text: 'Flow' }), flSlider, flVal),
        h('div', { class: 'tc-top-slider' }, h('span', { text: 'Opacity' }), opSlider, opVal),
        h('div', { class: 'tc-top-slider' }, h('span', { text: 'Spacing' }), spSlider, spVal),
        symSel,
        stabBtn,
        h('div', { class: 'grow' }),
        viewSwitchEl
      );
    };

    // ---- Left Vertical Tool Strip ----
    const toolStrip = h('div', { class: 'tc-tool-strip' });
    const TOOLS = [
      ['brush',    '🖌', 'Paint Brush (B)'],
      ['eraser',   '⌫', 'Eraser (E)'],
      ['polyfill', '▨', 'Polygon / UV Fill'],
      ['smudge',   '≈', 'Smudge'],
      ['clone',    '⊕', 'Clone Stamp (Alt+Click sets source)'],
      ['line',     '╱', 'Line Stroke'],
      ['gradient', '▤', 'Gradient Fill'],
      ['picker',   '💧', 'Eyedropper'],
    ];
    const renderTools = () => {
      toolStrip.replaceChildren(...TOOLS.map(([id, ico, title]) => h('button', {
        type: 'button',
        class: 'tc-tool-btn' + (state.tool === id ? ' on' : ''),
        text: ico,
        title,
        'aria-label': title,
        onclick: () => { state.tool = id; renderTools(); },
      })));
    };

    // ---- Right Dock: Texture Set List ----
    const setListEl = h('div', { class: 'tc-set-list' });
    const renderTextureSets = () => {
      setListEl.replaceChildren(...state.textureSets.map((s, idx) => h('button', {
        type: 'button',
        class: 'tc-set-item' + (idx === state.activeSetIdx ? ' sel' : ''),
        onclick: () => {
          state.activeSetIdx = idx;
          view3D.setShape(s.meshShape || 'sphere');
          renderTextureSets(); renderLayers(); renderPropsPanel(); drawAll();
        },
      },
      h('span', { class: 'tc-set-dot' }),
      h('span', { class: 'tc-set-name', text: s.name }),
      h('span', { class: 'dim mono', style: 'font-size:10px', text: s.resLabel }),
      h('span', { class: 'dim', style: 'font-size:10px', text: s.shader }))));
    };

    // ---- Right Dock: Layers | Texture Set Settings ----
    const rightTabsBar = h('div', { class: 'tc-right-tabs' });
    const rightBody = h('div', { class: 'tc-right-body' });
    const layerBlendSel = h('select', { title: 'Layer blend mode (32 modes)' },
      ...GE.BLEND_MODES.map((m) => h('option', { value: m, text: m.replace(/_/g, ' ') }))
    );
    const layerOpInp = h('input', { type: 'range', min: 0, max: 1, step: 0.02, value: 1 });
    const layerOpOut = h('span', { class: 'mono dim', style: 'font-size:10px;min-width:30px', text: '100%' });
    layerBlendSel.addEventListener('change', () => {
      const lyr = getActiveLayer(); if (!lyr) return;
      lyr.blendMode = layerBlendSel.value; drawAll(); renderLayers();
    });
    layerOpInp.addEventListener('input', () => {
      const lyr = getActiveLayer(); if (!lyr) return;
      lyr.opacity = Number(layerOpInp.value);
      layerOpOut.textContent = Math.round(lyr.opacity * 100) + '%';
      drawAll();
    });

    const docChanSel = h('select', { title: 'Painted channel displayed in 2D UV view' },
      ...DOC_CHANNELS.map((c) => h('option', { value: c.id, text: c.label }))
    );
    docChanSel.value = state.docChannel;
    docChanSel.addEventListener('change', () => {
      state.docChannel = docChanSel.value;
      render2dBar(); drawAll();
    });

    const layerListEl = h('div', { class: 'tc-layer-stack' });
    const renderLayers = () => {
      const prevLayerScroll = layerListEl.scrollTop;
      const s = getSet();
      const activeLyr = getActiveLayer();
      if (activeLyr) {
        layerBlendSel.value = activeLyr.blendMode || 'normal';
        layerOpInp.value = String(activeLyr.opacity);
        layerOpOut.textContent = Math.round(activeLyr.opacity * 100) + '%';
      }
      rightTabsBar.replaceChildren(
        h('button', { type: 'button', class: state.rightTab === 'layers' ? 'on' : '', text: 'Layers', onclick: () => { state.rightTab = 'layers'; renderLayers(); } }),
        h('button', { type: 'button', class: state.rightTab === 'settings' ? 'on' : '', text: 'Texture Set Settings', onclick: () => { state.rightTab = 'settings'; renderLayers(); } })
      );

      if (state.rightTab === 'settings') {
        const resSel = h('select', { title: 'Texture resolution' },
          h('option', { value: '128', text: '128 × 128' }),
          h('option', { value: '256', text: '256 × 256' })
        );
        resSel.value = String(TEX);
        resSel.addEventListener('change', () => {
          const newSz = Number(resSel.value) || 128;
          if (newSz === TEX) return;
          TEX = newSz;
          for (const ch of DOC_CHANNELS) cachedMaps[ch.id] = new Uint8Array(TEX * TEX * 4);
          cachedMaps.size = TEX; cachedMaps.width = TEX; cachedMaps.height = TEX;
          state.textureSets = makeDefaultSets();
          s.resLabel = TEX + '×' + TEX;
          renderTextureSets(); renderLayers(); drawAll();
        });
        const chanChks = DOC_CHANNELS.map((c) => {
          const chk = h('input', { type: 'checkbox', checked: s.activeChannels[c.id] !== false });
          chk.addEventListener('change', () => { s.activeChannels[c.id] = chk.checked; drawAll(); });
          return h('label', { class: 'row', style: 'gap:5px;font-size:11px' }, chk, c.label);
        });
        rightBody.replaceChildren(
          h('div', { class: 'mc-props', style: 'padding:4px' },
            h('label', { text: 'Size' }), resSel,
            h('label', { text: 'Shader' }), h('span', { class: 'mono dim', text: s.shader })
          ),
          h('div', { class: 'mc-sect', text: 'Active Channels' }),
          h('div', { style: 'display:grid;grid-template-columns:1fr 1fr;gap:4px;padding:4px' }, ...chanChks),
          h('div', { class: 'mc-sect', text: 'Mesh Maps' }),
          h('div', { style: 'padding:4px;display:flex;flex-direction:column;gap:5px' },
            h('button', {
              type: 'button',
              class: 'primary',
              text: 'Bake Mesh Maps (AO + Curvature)',
              onclick: () => {
                s.meshMaps = null;
                computeMeshMaps(s);
                drawAll();
                if (api?.onToast) api.onToast('Baked Curvature & AO mesh maps for ' + s.name);
              },
            }),
            h('span', { class: 'dim', style: 'font-size:10px', text: s.meshMaps ? 'Baked: Curvature, Ambient Occlusion ready.' : 'Bakes curvature & AO cavity maps for smart masks.' })
          )
        );
        return;
      }

      const addLayerRow = h('div', { class: 'tc-layer-actions' },
        h('button', { type: 'button', title: 'Add Paint Layer', text: '+ Paint', onclick: () => {
          const l = makePaintLayer('Paint ' + s.layers.length, 'normal', 1.0);
          s.layers.push(l); s.selectedLayerIdx = s.layers.length - 1; state.editingTarget = 'layer';
          renderLayers(); renderPropsPanel(); drawAll();
        } }),
        h('button', { type: 'button', title: 'Add Fill Layer', text: '+ Fill', onclick: () => {
          const l = makeFillLayer('Fill ' + s.layers.length, { albedo: state.brushMat.albedo, metallic: state.brushMat.metallic, roughness: state.brushMat.roughness });
          s.layers.push(l); s.selectedLayerIdx = s.layers.length - 1; state.editingTarget = 'layer';
          renderLayers(); renderPropsPanel(); drawAll();
        } }),
        h('button', { type: 'button', title: 'Add Folder Group', text: '+ Dir', onclick: () => {
          const l = makeFolderLayer('Folder ' + s.layers.length);
          s.layers.push(l); s.selectedLayerIdx = s.layers.length - 1;
          renderLayers();
        } }),
        h('button', { type: 'button', title: 'Add / Toggle Mask on Selected Layer', text: '+ Mask', onclick: () => {
          const cur = getActiveLayer(); if (!cur) return;
          cur.mask = cur.mask ? null : generateMaskArray('edge_wear');
          state.editingTarget = cur.mask ? 'mask' : 'layer';
          renderLayers(); drawAll();
        } }),
        h('button', { type: 'button', title: 'Invert Layer / Mask', text: 'Inv', onclick: () => {
          const cur = getActiveLayer(); if (!cur) return;
          const idx = cur.effects.findIndex((e) => e.kind === 'invert');
          if (idx >= 0) cur.effects.splice(idx, 1); else cur.effects.push({ kind: 'invert' });
          renderLayers(); drawAll();
        } }),
        h('button', { type: 'button', title: 'Move Layer Up', text: '▲', onclick: () => {
          const i = getSelectedIdx();
          if (i < s.layers.length - 1) { [s.layers[i], s.layers[i + 1]] = [s.layers[i + 1], s.layers[i]]; s.selectedLayerIdx++; renderLayers(); drawAll(); }
        } }),
        h('button', { type: 'button', title: 'Delete Layer', text: '🗑', onclick: () => {
          if (s.layers.length <= 1) return;
          s.layers.splice(getSelectedIdx(), 1);
          s.selectedLayerIdx = Math.max(0, s.selectedLayerIdx - 1);
          renderLayers(); renderPropsPanel(); drawAll();
        } })
      );

      layerListEl.replaceChildren(...s.layers.map((_, idx) => {
        const revIdx = s.layers.length - 1 - idx;
        const item = s.layers[revIdx];
        const isSel = revIdx === s.selectedLayerIdx;

        const eye = h('input', { type: 'checkbox', checked: item.visible, title: 'Toggle layer visibility' });
        eye.addEventListener('change', (e) => { e.stopPropagation(); item.visible = eye.checked; drawAll(); renderLayers(); });

        const thumb = h('canvas', { class: 'tc-layer-thumb', width: 24, height: 24 });
        if (item.kind === 'folder') {
          const c = thumb.getContext('2d');
          c.fillStyle = '#53627a'; c.fillRect(3, 6, 18, 13); c.fillStyle = '#6f82a2'; c.fillRect(3, 4, 9, 4);
        } else if (item.kind === 'fill') {
          S.renderSphereThumb(thumb, item.maps || { color: hexToRgb(item.albedo), metal: item.metallic, rough: item.roughness, noise: item.grainNoise });
        } else {
          const ctx = thumb.getContext('2d'), img = ctx.createImageData(24, 24), b = item.bufs?.albedo;
          for (let y = 0; y < 24; y++) {
            const sy = Math.floor((y / 24) * TEX);
            for (let x = 0; x < 24; x++) {
              const sx = Math.floor((x / 24) * TEX), si = (sy * TEX + sx) * 4, di = (y * 24 + x) * 4;
              const ck = ((x >> 2) + (y >> 2)) & 1 ? 42 : 28;
              const a = b ? b[si + 3] / 255 : 0;
              img.data[di] = Math.round(lerp(ck, b ? b[si] : 0, a));
              img.data[di + 1] = Math.round(lerp(ck, b ? b[si + 1] : 0, a));
              img.data[di + 2] = Math.round(lerp(ck, b ? b[si + 2] : 0, a));
              img.data[di + 3] = 255;
            }
          }
          ctx.putImageData(img, 0, 0);
        }

        let maskBadge = null;
        if (item.mask) {
          maskBadge = h('canvas', {
            class: 'tc-layer-mask' + (isSel && state.editingTarget === 'mask' ? ' active' : ''),
            width: 22,
            height: 22,
            title: 'Click to paint on Mask (White = visible, Black = hidden)',
            onclick: (e) => {
              e.stopPropagation();
              s.selectedLayerIdx = revIdx;
              state.editingTarget = 'mask';
              renderLayers(); renderPropsPanel();
            },
          });
          const mc = maskBadge.getContext('2d'), mi = mc.createImageData(22, 22);
          for (let y = 0; y < 22; y++) {
            const sy = Math.floor((y / 22) * TEX);
            for (let x = 0; x < 22; x++) {
              const sx = Math.floor((x / 22) * TEX);
              const v = item.mask[sy * TEX + sx];
              const di = (y * 22 + x) * 4;
              mi.data[di] = mi.data[di + 1] = mi.data[di + 2] = item.maskInverted ? 255 - v : v;
              mi.data[di + 3] = 255;
            }
          }
          mc.putImageData(mi, 0, 0);
        }

        const fxTxt = item.effects?.length ? ' · ' + item.effects.map((e) => e.kind).join(', ') : '';
        return h('div', {
          class: 'tc-layer-row' + (isSel ? ' sel' : '') + (item.visible ? '' : ' off'),
          onclick: () => {
            s.selectedLayerIdx = revIdx;
            if (state.editingTarget === 'mask' && !item.mask) state.editingTarget = 'layer';
            renderLayers(); renderPropsPanel();
          },
        },
        eye,
        thumb,
        maskBadge,
        h('div', { class: 'tp-layer-meta' },
          h('div', { class: 'tp-layer-name', text: item.name }),
          h('div', { class: 'dim mono', style: 'font-size:9px', text: `${item.blendMode} · ${Math.round(item.opacity * 100)}%${fxTxt}` })
        ));
      }));

      rightBody.replaceChildren(
        h('div', { class: 'row', style: 'gap:4px;align-items:center' },
          docChanSel, layerBlendSel, layerOpInp, layerOpOut
        ),
        addLayerRow,
        layerListEl
      );
      layerListEl.scrollTop = prevLayerScroll;
    };

    // ---- Right Bottom: Properties (Projection, Material Channel Pills, PBR Sliders, Brush Dynamics) ----
    const propsEl = h('div', { class: 'tc-props-box' });
    const renderPropsPanel = () => {
      const prevPropsScroll = propsEl.scrollTop;
      const lyr = getActiveLayer();
      const target = (lyr && lyr.kind === 'fill') ? lyr : state.brushMat;
      const isFill = !!(lyr && lyr.kind === 'fill');
      const chMap = isFill ? lyr.enabledChannels : state.brushMat.channels;

      const hdr = isFill
        ? (state.editingTarget === 'mask' && lyr.mask ? 'Properties - Mask Paint' : `Properties - Fill (${lyr.name})`)
        : 'Properties - Brush Paint';

      const pillRow = h('div', { class: 'tc-chan-pills' },
        ...['albedo', 'metallic', 'roughness', 'heightMap', 'emissive'].map((chId) => {
          const short = DOC_CHANNELS.find((c) => c.id === chId)?.short || chId;
          return h('button', {
            type: 'button',
            class: chMap[chId] ? 'on' : '',
            text: short,
            title: 'Toggle ' + chId + ' channel output',
            onclick: () => {
              chMap[chId] = !chMap[chId];
              renderPropsPanel();
              if (isFill) drawAll();
            },
          });
        })
      );

      const mkPropSlider = (label, val, min, max, step, fmt, onInput) => {
        const inp = h('input', { type: 'range', min, max, step, value: val });
        const out = h('span', { class: 'mc-val mono', text: fmt(val) });
        inp.addEventListener('input', () => {
          const n = Number(inp.value);
          out.textContent = fmt(n);
          onInput(n);
        });
        return [h('label', { text: label }), h('div', { class: 'mc-slider-wrap' }, inp, out)];
      };

      const rows = [];
      if (isFill) {
        const projSel = h('select', { title: 'Projection' },
          h('option', { value: 'uv', text: 'UV projection' }),
          h('option', { value: 'triplanar', text: 'Tri-planar projection' })
        );
        projSel.value = lyr.projection || 'uv';
        projSel.addEventListener('change', () => { lyr.projection = projSel.value; drawAll(); });
        rows.push(h('label', { text: 'Projection' }), projSel);
        rows.push(...mkPropSlider('Scale / tiling', lyr.scale ?? 1, 0.25, 6, 0.05, (v) => v.toFixed(2), (v) => { lyr.scale = v; drawAll(); }));
        rows.push(...mkPropSlider('Rotation', lyr.rotation ?? 0, 0, 360, 5, (v) => v + '°', (v) => { lyr.rotation = v; drawAll(); }));
      }
      if (chMap.albedo) {
        const colInp = h('input', { type: 'color', value: target.albedo || '#bcb49e' });
        colInp.addEventListener('input', () => {
          target.albedo = colInp.value;
          updateTipPreview();
          if (isFill) { drawAll(); renderLayers(); }
        });
        rows.push(h('label', { text: 'Base color' }), colInp);
      }
      if (chMap.metallic) {
        rows.push(...mkPropSlider('Metallic', target.metallic ?? 0, 0, 1, 0.02, (v) => v.toFixed(2), (v) => {
          target.metallic = v;
          if (isFill) { drawAll(); renderLayers(); }
        }));
      }
      if (chMap.roughness) {
        rows.push(...mkPropSlider('Roughness', target.roughness ?? 0.5, 0.04, 1, 0.02, (v) => v.toFixed(2), (v) => {
          target.roughness = v;
          if (isFill) { drawAll(); renderLayers(); }
        }));
      }
      if (chMap.heightMap) {
        rows.push(...mkPropSlider('Height', target.height ?? 0.5, 0, 1, 0.02, (v) => v.toFixed(2), (v) => {
          target.height = v;
          if (isFill) drawAll();
        }));
      }
      if (chMap.emissive) {
        const emInp = h('input', { type: 'color', value: target.emissive || '#000000' });
        emInp.addEventListener('input', () => { target.emissive = emInp.value; if (isFill) drawAll(); });
        rows.push(h('label', { text: 'Emissive' }), emInp);
      }

      const swatchStrip = h('div', { class: 'tp-swatches' }, ...S.SWATCHES.map((hex) =>
        h('button', { type: 'button', class: 'tp-swatch', style: 'background:' + hex, title: hex, onclick: () => {
          target.albedo = hex; updateTipPreview(); renderPropsPanel();
          if (isFill) { drawAll(); renderLayers(); }
        } })
      ));

      const dynBlendSel = h('select', { title: 'Stamp coverage blending mode' },
        ...[['normal', 'Normal'], ['lighten', 'Lighten'], ['add', 'Add']].map(([v, t]) => h('option', { value: v, text: t }))
      );
      dynBlendSel.value = state.stampBlend;
      dynBlendSel.addEventListener('change', () => { state.stampBlend = dynBlendSel.value; });

      const invAlphaChk = h('input', { type: 'checkbox', checked: state.alphaInvert });
      invAlphaChk.addEventListener('change', () => { state.alphaInvert = invAlphaChk.checked; updateTipPreview(); });

      const dynRows = [
        h('label', { text: 'Stamp Blend' }), dynBlendSel,
        h('label', { text: 'Alpha Invert' }), h('label', { class: 'row', style: 'gap:5px;font-size:11px;color:var(--text)' }, invAlphaChk, 'Invert'),
        ...mkPropSlider('Alpha Contrast', state.alphaContrast, -0.8, 0.8, 0.05, (v) => v.toFixed(2), (v) => { state.alphaContrast = v; updateTipPreview(); }),
        ...mkPropSlider('Size Jitter', state.jSize, 0, 1, 0.05, (v) => Math.round(v * 100) + '%', (v) => { state.jSize = v; }),
        ...mkPropSlider('Angle Jitter', state.jAngle, 0, 1, 0.05, (v) => Math.round(v * 100) + '%', (v) => { state.jAngle = v; }),
        ...mkPropSlider('Flow Jitter', state.jFlow, 0, 1, 0.05, (v) => Math.round(v * 100) + '%', (v) => { state.jFlow = v; }),
        ...mkPropSlider('Pos Jitter', state.jPos, 0, 2, 0.05, (v) => Math.round(v * 100) + '%', (v) => { state.jPos = v; }),
      ];

      propsEl.replaceChildren(
        h('div', { class: 'mc-sect', text: hdr }),
        h('div', { class: 'dim', style: 'font-size:10px', text: 'Material' }),
        pillRow,
        h('div', { class: 'mc-props' }, ...rows),
        swatchStrip,
        h('div', { class: 'mc-sect', text: 'Brush Dynamics & Alpha' }),
        h('div', { class: 'mc-props' }, ...dynRows)
      );
      propsEl.scrollTop = prevPropsScroll;
    };

    // ---- Export Textures Modal (matching IMG_5627.png) ----
    function openExportDialog() {
      let tab = 'settings';
      let template = 'doc_nrm_ao';
      let fmt = 'png';
      let normalFmt = 'opengl';
      let padding = 'dilation';
      const selectedSets = new Set(state.textureSets.map((s) => s.id));
      const m = api?.getActiveMaterial ? api.getActiveMaterial() : null;
      const outDir = APPS_DIR() + safeFile(m ? m.name : 'retro_asset') + '/';

      const tabBar = h('div', { class: 'craft-lic-tabs' });
      const body = h('div', { class: 'tc-export-grid' });

      const buildFileList = () => {
        const suffixMap = template === 'ue5'
          ? ['_BaseColor', '_ORM', '_Normal']
          : template === 'unity'
            ? ['_AlbedoTransparency', '_MetallicSmoothness', '_Normal']
            : ['_Base_color', '_Roughness', '_Metallic', '_Normal', '_Height', '_AO'];
        const list = [];
        for (const s of state.textureSets) {
          if (!selectedSets.has(s.id)) continue;
          const base = safeFile(s.name);
          for (const sf of suffixMap) list.push(`${outDir}${base}${sf}.${fmt}`);
        }
        return list;
      };

      const renderModalBody = () => {
        tabBar.replaceChildren(
          ...[['settings', 'Settings'], ['templates', 'Output templates'], ['list', 'List of exports']].map(([id, lbl]) =>
            h('button', { type: 'button', class: tab === id ? 'on' : '', text: lbl, onclick: () => { tab = id; renderModalBody(); } })
          )
        );
        if (tab === 'list') {
          const files = buildFileList();
          body.replaceChildren(
            h('div', { style: 'grid-column:1/-1' },
              h('div', { class: 'dim', style: 'font-size:11px;margin-bottom:6px', text: `${files.length} texture files queued for export (${normalFmt.toUpperCase()} normals · ${TEX}×${TEX}):` }),
              h('pre', { class: 'craft-lic-body mono', text: files.join('\n') || '(No texture sets checked)' })
            )
          );
          return;
        }
        if (tab === 'templates') {
          body.replaceChildren(
            h('div', { style: 'grid-column:1/-1' },
              h('div', { class: 'mc-props' },
                h('label', { text: 'Preset Template' }),
                h('span', { text: template === 'doc_nrm_ao' ? 'Document channels + Normal + AO' : template === 'ue5' ? 'Unreal Engine 5 (ORM Packed)' : 'Unity HDRP / URP' }),
                h('label', { text: 'Channels' }),
                h('span', { class: 'mono dim', text: 'Base_color (RGB), Roughness (R), Metallic (R), Normal (RGB), Height (R), AO (R), Emissive (RGB)' }),
                h('label', { text: 'Normal Format' }),
                h('span', { text: normalFmt === 'opengl' ? 'OpenGL (+Y Up)' : 'DirectX (-Y Inverted)' })
              )
            )
          );
          return;
        }

        const setChks = h('div', { class: 'tc-export-sets' },
          h('div', { class: 'mc-sect', text: 'Texture sets' }),
          ...state.textureSets.map((s) => {
            const c = h('input', { type: 'checkbox', checked: selectedSets.has(s.id) });
            c.addEventListener('change', () => { if (c.checked) selectedSets.add(s.id); else selectedSets.delete(s.id); });
            return h('label', { class: 'row', style: 'gap:6px;font-size:12px' }, c, s.name);
          })
        );

        const tplSel = h('select', {},
          h('option', { value: 'doc_nrm_ao', text: 'Document channels + Normal + AO' }),
          h('option', { value: 'ue5', text: 'Unreal Engine 5 (Packed ORM)' }),
          h('option', { value: 'unity', text: 'Unity URP / HDRP' }),
          h('option', { value: 'gltf', text: 'glTF PBR Metal-Rough' })
        );
        tplSel.value = template;
        tplSel.addEventListener('change', () => { template = tplSel.value; });

        const fmtSel = h('select', {}, h('option', { value: 'png', text: 'PNG (8/16b)' }));
        const padSel = h('select', {},
          h('option', { value: 'dilation', text: 'Dilation infinite' }),
          h('option', { value: 'transparent', text: 'Transparent' })
        );
        padSel.value = padding;
        padSel.addEventListener('change', () => { padding = padSel.value; });

        const nrmSel = h('select', {},
          h('option', { value: 'opengl', text: 'OpenGL (+Y)' }),
          h('option', { value: 'directx', text: 'DirectX (-Y)' })
        );
        nrmSel.value = normalFmt;
        nrmSel.addEventListener('change', () => { normalFmt = nrmSel.value; });

        body.replaceChildren(
          setChks,
          h('div', { class: 'tc-export-params' },
            h('div', { class: 'mc-sect', text: 'General export parameters' }),
            h('div', { class: 'mc-props' },
              h('label', { text: 'Output directory' }), h('input', { type: 'text', value: outDir, readonly: true }),
              h('label', { text: 'Output template' }), tplSel,
              h('label', { text: 'File type' }), fmtSel,
              h('label', { text: 'Size' }), h('span', { class: 'mono', text: `Based on texture set (${TEX}×${TEX})` }),
              h('label', { text: 'Padding' }), padSel,
              h('label', { text: 'Normal map format' }), nrmSel
            )
          )
        );
      };

      const doExport = () => {
        const prevIdx = state.activeSetIdx;
        let savedCount = 0;
        for (let idx = 0; idx < state.textureSets.length; idx++) {
          const s = state.textureSets[idx];
          if (!selectedSets.has(s.id)) continue;
          state.activeSetIdx = idx;
          composeAll();
          if (api?.importFile && ENV_H?.buildPbrExportFiles) {
            const files = ENV_H.buildPbrExportFiles({ name: s.name }, cachedMaps);
            for (const [fname, bytes] of Object.entries(files)) {
              api.importFile(outDir + fname, bytes);
              savedCount++;
            }
          }
        }
        state.activeSetIdx = prevIdx;
        composeAll();
        if (api?.onApplyPainted) api.onApplyPainted(cachedMaps, false);
        if (api?.onToast) api.onToast(`Exported ${savedCount} texture maps to ${outDir}`);
        if (dlg.open) dlg.close();
        dlg.remove();
      };

      const dlg = h('dialog', { class: 'tc-export-dlg' },
        h('div', { class: 'dh', text: 'Export textures' }),
        h('div', { class: 'db' }, tabBar, body),
        h('div', { class: 'df' },
          h('button', { type: 'button', text: 'Reset all', onclick: () => { template = 'doc_nrm_ao'; normalFmt = 'opengl'; padding = 'dilation'; renderModalBody(); } }),
          h('div', { class: 'grow' }),
          h('button', { type: 'button', text: 'Cancel', onclick: () => { if (dlg.open) dlg.close(); dlg.remove(); } }),
          h('button', { type: 'button', class: 'primary', text: 'Export', onclick: doExport })
        )
      );
      dlg.addEventListener('click', (e) => { if (e.target === dlg) { if (dlg.open) dlg.close(); dlg.remove(); } });
      renderModalBody();
      document.body.append(dlg);
      dlg.showModal?.();
    }

    function APPS_DIR() { return 'res://textures/texturepaint/'; }

    const u8ToB64 = (arr) => {
      if (!arr || !arr.length) return null;
      let bin = '';
      const step = 0x8000;
      for (let i = 0; i < arr.length; i += step) {
        bin += String.fromCharCode.apply(null, arr.subarray(i, i + step));
      }
      return btoa(bin);
    };
    const b64ToU8 = (b64, expectedLen) => {
      if (!b64 || typeof b64 !== 'string') return null;
      const bin = atob(b64);
      const out = new Uint8ClampedArray(expectedLen || bin.length);
      const n = Math.min(bin.length, out.length);
      for (let i = 0; i < n; i++) out[i] = bin.charCodeAt(i);
      return out;
    };
    const hasNonZero = (arr) => {
      if (!arr) return false;
      for (let i = 0; i < arr.length; i++) if (arr[i] !== 0) return true;
      return false;
    };

    function saveTcraftFile() {
      const payload = {
        format: 'fm-tcraft-1',
        texSize: TEX,
        activeSetIdx: state.activeSetIdx,
        brushMat: state.brushMat,
        textureSets: state.textureSets.map((s) => ({
          id: s.id,
          name: s.name,
          resLabel: s.resLabel,
          shader: s.shader,
          meshShape: s.meshShape,
          selectedLayerIdx: s.selectedLayerIdx,
          activeChannels: s.activeChannels,
          layers: s.layers.map((l) => {
            const base = {
              id: l.id,
              kind: l.kind,
              name: l.name,
              visible: l.visible,
              blendMode: l.blendMode,
              opacity: l.opacity,
              expanded: l.expanded,
              projection: l.projection,
              scale: l.scale,
              rotation: l.rotation,
              enabledChannels: l.enabledChannels,
              albedo: l.albedo,
              metallic: l.metallic,
              roughness: l.roughness,
              height: l.height,
              emissive: l.emissive,
              grainNoise: l.grainNoise,
              brushed: l.brushed,
              hammered: l.hammered,
              maskInverted: !!l.maskInverted,
              effects: Array.isArray(l.effects) ? l.effects : [],
              maskB64: l.mask ? u8ToB64(l.mask) : null,
            };
            if (l.kind === 'paint' && l.bufs) {
              const bufsB64 = {};
              for (const [k, v] of Object.entries(l.bufs)) {
                if (hasNonZero(v)) bufsB64[k] = u8ToB64(v);
              }
              base.bufsB64 = bufsB64;
            }
            return base;
          }),
        })),
      };
      const json = JSON.stringify(payload);
      const base = (getSet()?.name || 'texturecraft').toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_|_$/g, '') || 'texturecraft';
      if (api?.importFile) {
        api.importFile(APPS_DIR() + base + '.tcraft', new TextEncoder().encode(json));
      }
      const blob = new Blob([json], { type: 'application/json' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = base + '.tcraft';
      document.body.append(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
      if (api?.onToast) api.onToast(`Saved ${base}.tcraft`);
    }

    function openTcraftFile() {
      const inp = document.createElement('input');
      inp.type = 'file';
      inp.accept = '.tcraft,.json,application/json';
      inp.addEventListener('change', async () => {
        const file = inp.files && inp.files[0];
        if (!file) return;
        try {
          const data = JSON.parse(await file.text());
          if (!Array.isArray(data.textureSets) || !data.textureSets.length) {
            if (api?.onToast) api.onToast('Invalid .tcraft project file');
            return;
          }
          const srcSize = Number(data.texSize) || TEX;
          state.textureSets = data.textureSets.map((s, si) => ({
            id: String(s.id || 'set_' + si),
            name: String(s.name || 'Texture Set ' + (si + 1)),
            resLabel: TEX + '×' + TEX,
            shader: s.shader || 'Main shader',
            meshShape: s.meshShape || 'cube',
            selectedLayerIdx: Number(s.selectedLayerIdx) || 0,
            activeChannels: Object.assign({ albedo: true, metallic: true, roughness: true, heightMap: true, normal: true, ao: true, emissive: true }, s.activeChannels || {}),
            meshMaps: null,
            layers: Array.isArray(s.layers) ? s.layers.map((l) => {
              const maskArr = (l.maskB64 && srcSize === TEX) ? b64ToU8(l.maskB64, TEX * TEX) : null;
              if (l.kind === 'folder') {
                return Object.assign(makeFolderLayer(l.name || 'Folder'), {
                  id: l.id || ('g_' + Math.random().toString(36).slice(2, 8)),
                  visible: l.visible !== false,
                  blendMode: l.blendMode || 'normal',
                  opacity: l.opacity ?? 1,
                  expanded: l.expanded !== false,
                  mask: maskArr,
                  maskInverted: !!l.maskInverted,
                  effects: Array.isArray(l.effects) ? l.effects : [],
                });
              }
              if (l.kind === 'paint') {
                const pl = makePaintLayer(l.name || 'Paint Layer', l.blendMode || 'normal', l.opacity ?? 1, maskArr);
                pl.id = l.id || pl.id;
                pl.visible = l.visible !== false;
                pl.maskInverted = !!l.maskInverted;
                pl.effects = Array.isArray(l.effects) ? l.effects : [];
                if (l.enabledChannels) pl.enabledChannels = Object.assign(pl.enabledChannels, l.enabledChannels);
                if (l.bufsB64 && srcSize === TEX) {
                  for (const [k, b64] of Object.entries(l.bufsB64)) {
                    if (pl.bufs[k]) {
                      const decoded = b64ToU8(b64, TEX * TEX * 4);
                      if (decoded) pl.bufs[k].set(decoded);
                    }
                  }
                }
                return pl;
              }
              return Object.assign(makeFillLayer(l.name || 'Fill Layer', l), {
                id: l.id || ('l_' + Math.random().toString(36).slice(2, 8)),
                visible: l.visible !== false,
                mask: maskArr,
                maskInverted: !!l.maskInverted,
                effects: Array.isArray(l.effects) ? l.effects : [],
              });
            }) : [makeFillLayer('Base Fill', {})],
          }));
          state.activeSetIdx = clamp(Number(data.activeSetIdx) || 0, 0, state.textureSets.length - 1);
          if (data.brushMat) state.brushMat = Object.assign({}, state.brushMat, data.brushMat);
          state.undoStack.length = 0;
          state.redoStack.length = 0;
          composeAll(); renderTextureSets(); renderLayers(); renderPropsPanel(); drawAll();
          if (api?.onToast) api.onToast(`Opened ${file.name} (${state.textureSets.length} sets)`);
        } catch {
          if (api?.onToast) api.onToast('Could not parse .tcraft file');
        }
      });
      inp.click();
    }

    // ---- View Mode / Undo / Redo / Apply ----
    const render2dBar = () => {
      const chObj = DOC_CHANNELS.find((c) => c.id === state.docChannel);
      canvas2dBar.replaceChildren(
        h('span', { class: 'dim', style: 'font-size:10px', text: '2D UV View' }),
        h('span', { class: 'mono', style: 'font-size:10px;color:#8cb8f5', text: chObj ? chObj.label : 'Albedo' }),
        h('div', { class: 'grow' }),
        h('button', { type: 'button', text: 'Sync -> FM Layered', onclick: () => {
          composeAll();
          if (api?.onApplyPainted) api.onApplyPainted(cachedMaps);
          if (api?.onToast) api.onToast('Synced painted Texture Set to FM Layered');
        } })
      );
    };

    const setViewMode = (m) => {
      state.viewMode = m;
      view3D.el.hidden = m === '2d';
      canvasBox.hidden = m === '3d';
      view3D.setSize(m === '3d' ? 260 : 204);
      renderTopBrushBar();
    };

    const doUndo = () => {
      const s = state.undoStack.pop(); if (!s) return;
      state.activeSetIdx = clamp(s.setIdx, 0, state.textureSets.length - 1);
      const lyr = getLayers().find((x) => x.id === s.layerId); if (!lyr) return;
      state.redoStack.push({
        setIdx: state.activeSetIdx,
        layerId: lyr.id,
        mask: lyr.mask ? new Uint8ClampedArray(lyr.mask) : null,
        bufs: lyr.bufs ? Object.fromEntries(Object.entries(lyr.bufs).map(([k, v]) => [k, new Uint8ClampedArray(v)])) : null,
      });
      if (s.mask && lyr.mask) lyr.mask.set(s.mask);
      if (s.bufs && lyr.bufs) for (const [k, v] of Object.entries(s.bufs)) if (lyr.bufs[k]) lyr.bufs[k].set(v);
      drawAll(); renderLayers();
    };

    const doRedo = () => {
      const s = state.redoStack.pop(); if (!s) return;
      state.activeSetIdx = clamp(s.setIdx, 0, state.textureSets.length - 1);
      const lyr = getLayers().find((x) => x.id === s.layerId); if (!lyr) return;
      state.undoStack.push({
        setIdx: state.activeSetIdx,
        layerId: lyr.id,
        mask: lyr.mask ? new Uint8ClampedArray(lyr.mask) : null,
        bufs: lyr.bufs ? Object.fromEntries(Object.entries(lyr.bufs).map(([k, v]) => [k, new Uint8ClampedArray(v)])) : null,
      });
      if (s.mask && lyr.mask) lyr.mask.set(s.mask);
      if (s.bufs && lyr.bufs) for (const [k, v] of Object.entries(s.bufs)) if (lyr.bufs[k]) lyr.bufs[k].set(v);
      drawAll(); renderLayers();
    };

    const seedFromActiveMaterial = () => {
      const m = api?.getActiveMaterial ? api.getActiveMaterial() : null;
      if (!m || !ENV_H || state.dirty) return;
      const maps = ENV_H.synthesizeMaterialMaps(m, TEX);
      const baseLyr = getLayers()[0];
      if (baseLyr && baseLyr.kind === 'fill') baseLyr.maps = maps;
      composeAll(); drawAll(); renderLayers(); renderPropsPanel();
    };

    // ---- Assemble Full TextureCraft Layout ----
    const dualWrap = h('div', { class: 'tp-dual-stage' }, view3D.el, canvasBox);
    const root = h('div', { class: 'tc-studio' },
      topBrushBar,
      h('div', { class: 'tc-body' },
        toolStrip,
        h('div', { class: 'tc-shelf' },
          h('div', { class: 'mc-sect', text: 'Assets' }),
          shelfTabsEl,
          shelfSearchInp,
          shelfGrid
        ),
        h('div', { class: 'tc-viewport' }, dualWrap),
        h('div', { class: 'tc-right' },
          h('div', { class: 'tc-sect-box' },
            h('div', { class: 'mc-sect', text: 'Texture Set List' }),
            setListEl
          ),
          h('div', { class: 'tc-layers-box' },
            rightTabsBar,
            rightBody
          ),
          propsEl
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
      if ((e.ctrlKey || e.metaKey) && k === 'z') {
        e.preventDefault();
        if (e.shiftKey) doRedo(); else doUndo();
      } else if ((e.ctrlKey || e.metaKey) && k === 'y') {
        e.preventDefault();
        doRedo();
      } else if (k === 'b') {
        state.tool = 'brush'; renderTools(); drawAll();
      } else if (k === 'e') {
        state.tool = 'eraser'; renderTools(); drawAll();
      } else if (e.key === '[') {
        state.size = Math.max(2, state.size - 2); syncBrushBarValues();
      } else if (e.key === ']') {
        state.size = Math.min(64, state.size + 2); syncBrushBarValues();
      }
    };
    window.addEventListener('keydown', onKeyDown);

    renderTools();
    renderShelf();
    renderTopBrushBar();
    render2dBar();
    renderTextureSets();
    renderLayers();
    renderPropsPanel();
    updateTipPreview();
    composeAll();
    drawAll();

    return {
      el: root,
      openExport: openExportDialog,
      openTcraft: openTcraftFile,
      saveTcraft: saveTcraftFile,
      onShow() { seedFromActiveMaterial(); drawAll(); },
      dispose() { window.removeEventListener('keydown', onKeyDown); },
    };
  }

  global.FMTextureCraftStudio = { create, DOC_CHANNELS };
})(typeof window !== 'undefined' ? window : globalThis);
