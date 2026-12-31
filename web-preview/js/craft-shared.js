// ============================================================================
// FM Engine — Shared 3D/2D Studio Core & PBR Viewport (craft-shared.js)
// ----------------------------------------------------------------------------
// Provides shared math, brush alpha synthesis (storytold/texturecraft),
// 3D sphere asset thumbnail renderer, and interactive ray-traced 3D PBR
// viewport with XYZ gizmo, environment lighting, ACES/sRGB tone mapping,
// emissive support, and direct 3D mesh painting for Texture Paint & Material Nodes.
// ============================================================================
(function (global) {
  'use strict';

  const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
  const lerp = (a, b, t) => a + (b - a) * t;
  const smoothstep = (e0, e1, x) => {
    if (e0 > e1) return 1 - smoothstep(e1, e0, x);
    const t = clamp((x - e0) / Math.max(1e-6, e1 - e0), 0, 1);
    return t * t * (3 - 2 * t);
  };
  const acesTone = (x) => {
    const a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0, 1);
  };
  const wrapInt = (i, n) => ((i % n) + n) % n;
  const hexToRgb = (hex) => {
    const s = String(hex || '#888888').replace('#', '');
    const parsed = parseInt(s.length === 3 ? s.replace(/(.)/g, '$1$1') : s, 16);
    const n = Number.isNaN(parsed) ? 0x888888 : parsed;
    return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
  };
  const rgbToHex = (r, g, b) => '#' + [r, g, b].map((x) => clamp(Math.round(x), 0, 255).toString(16).padStart(2, '0')).join('');
  const rgb01ToHex = (arr) => rgbToHex((arr?.[0] ?? 0.5) * 255, (arr?.[1] ?? 0.5) * 255, (arr?.[2] ?? 0.5) * 255);
  const hexToRgb01 = (hex) => hexToRgb(hex).map((v) => v / 255);
  const safeFile = (s) => String(s || 'material').toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_|_$/g, '') || 'material';
  const encText = (s) => new TextEncoder().encode(s);

  function h(tag, attrs, ...kids) {
    const e = document.createElement(tag);
    if (attrs) {
      for (const k in attrs) {
        const v = attrs[k];
        if (v === undefined || v === null || v === false) continue;
        if (k === 'class') e.className = v;
        else if (k === 'text') e.textContent = v;
        else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
        else if (k === 'dataset') Object.assign(e.dataset, v);
        else if (k === 'value' && ('value' in e)) e.value = v;
        else e.setAttribute(k, v === true ? '' : v);
      }
    }
    for (const c of kids.flat()) {
      if (c !== null && c !== undefined && c !== false) {
        e.append(c.nodeType ? c : document.createTextNode(String(c)));
      }
    }
    return e;
  }

  // ---- Brush Presets (storytold/texturecraft crates/paint/src/presets.rs) ----
  const BRUSH_PRESETS = [
    { id: 'basic_hard', label: 'Hard',      cat: 'Basic',   alpha: 'round',    hardness: 0.95, flow: 1.00, spacing: 0.12, followPath: false, jSize: 0.00, jAngle: 0.00, jFlow: 0.00, jPos: 0.00 },
    { id: 'basic_soft', label: 'Soft',      cat: 'Basic',   alpha: 'round',    hardness: 0.00, flow: 0.60, spacing: 0.12, followPath: false, jSize: 0.00, jAngle: 0.00, jFlow: 0.00, jPos: 0.00 },
    { id: 'airbrush',   label: 'Airbrush',  cat: 'Basic',   alpha: 'round',    hardness: 0.00, flow: 0.12, spacing: 0.04, followPath: false, jSize: 0.00, jAngle: 0.00, jFlow: 0.00, jPos: 0.00 },
    { id: 'square',     label: 'Square',    cat: 'Basic',   alpha: 'square',   hardness: 0.90, flow: 1.00, spacing: 0.12, followPath: true,  jSize: 0.00, jAngle: 0.00, jFlow: 0.00, jPos: 0.00 },
    { id: 'dots',       label: 'Dots',      cat: 'Basic',   alpha: 'round',    hardness: 0.90, flow: 1.00, spacing: 1.60, followPath: false, jSize: 0.00, jAngle: 0.00, jFlow: 0.00, jPos: 0.00 },
    { id: 'dry_brush',  label: 'Dry Brush', cat: 'Wear',    alpha: 'streaks',  hardness: 0.45, flow: 0.50, spacing: 0.04, followPath: true,  jSize: 0.00, jAngle: 0.00, jFlow: 0.15, jPos: 0.00 },
    { id: 'chalk',      label: 'Chalk',     cat: 'Wear',    alpha: 'chalk',    hardness: 0.50, flow: 0.70, spacing: 0.15, followPath: false, jSize: 0.00, jAngle: 1.00, jFlow: 0.12, jPos: 0.00 },
    { id: 'spray',      label: 'Spray',     cat: 'Wear',    alpha: 'spray',    hardness: 0.30, flow: 0.85, spacing: 0.30, followPath: false, jSize: 0.30, jAngle: 1.00, jFlow: 0.15, jPos: 0.00 },
    { id: 'grunge',     label: 'Grunge',    cat: 'Wear',    alpha: 'grunge',   hardness: 0.30, flow: 0.85, spacing: 0.40, followPath: false, jSize: 0.40, jAngle: 1.00, jFlow: 0.20, jPos: 0.00 },
    { id: 'splatter',   label: 'Splatter',  cat: 'Wear',    alpha: 'splatter', hardness: 0.70, flow: 0.90, spacing: 1.20, followPath: false, jSize: 0.50, jAngle: 1.00, jFlow: 0.15, jPos: 1.50 },
    { id: 'scratches',  label: 'Scratches', cat: 'Wear',    alpha: 'streaks',  hardness: 0.80, flow: 0.85, spacing: 0.50, followPath: true,  jSize: 0.00, jAngle: 0.10, jFlow: 0.10, jPos: 0.00 },
    { id: 'chips',      label: 'Chips',     cat: 'Wear',    alpha: 'grunge',   hardness: 0.85, flow: 0.95, spacing: 0.80, followPath: false, jSize: 0.50, jAngle: 1.00, jFlow: 0.10, jPos: 1.00 },
    { id: 'cracks',     label: 'Cracks',    cat: 'Wear',    alpha: 'cracks',   hardness: 0.85, flow: 0.90, spacing: 0.90, followPath: false, jSize: 0.00, jAngle: 1.00, jFlow: 0.08, jPos: 0.00 },
    { id: 'stars',      label: 'Stars',     cat: 'Details', alpha: 'star',     hardness: 0.85, flow: 0.95, spacing: 1.50, followPath: false, jSize: 0.60, jAngle: 1.00, jFlow: 0.10, jPos: 2.00 },
    { id: 'stitches',   label: 'Stitches',  cat: 'Details', alpha: 'square',   hardness: 0.90, flow: 0.95, spacing: 0.90, followPath: true,  jSize: 0.00, jAngle: 0.00, jFlow: 0.05, jPos: 0.00 },
    { id: 'rivets',     label: 'Rivets',    cat: 'Details', alpha: 'ring',     hardness: 0.92, flow: 1.00, spacing: 2.00, followPath: false, jSize: 0.00, jAngle: 0.00, jFlow: 0.00, jPos: 0.00 },
    { id: 'fur',        label: 'Fur',       cat: 'Details', alpha: 'brushes',  hardness: 0.50, flow: 0.70, spacing: 0.30, followPath: true,  jSize: 0.00, jAngle: 0.15, jFlow: 0.15, jPos: 0.00 },
  ];

  const ALPHA_SHAPES = [
    'round', 'square', 'spray', 'grunge', 'cloud', 'star', 'streaks',
    'diamond', 'hexagon', 'cross', 'ring', 'triangle', 'speckle', 'splatter',
    'brushes', 'fabric', 'bark', 'marble', 'cracks', 'chalk', 'stipple',
  ];
  const SWATCHES = ['#f1f5f9', '#d64545', '#e88b35', '#e4c443', '#4fb36a', '#3b95e0', '#8b63e3', '#525b6c', '#1c2026'];

  // Visual Material Assets Shelf (matching TextureCraft screenshot)
  const MATERIAL_ASSETS = [
    { id: 'steel',           name: 'Steel',            cat: 'Metal',   color: [176, 182, 190], metal: 0.95, rough: 0.28, noise: 0.06, brushed: false },
    { id: 'steel_stainless', name: 'Steel Stainless',  cat: 'Metal',   color: [212, 218, 224], metal: 0.98, rough: 0.16, noise: 0.04, brushed: false },
    { id: 'steel_dark',      name: 'Steel Dark',       cat: 'Metal',   color: [86, 92, 102],   metal: 0.92, rough: 0.38, noise: 0.09, brushed: false },
    { id: 'iron_raw',        name: 'Iron Raw',         cat: 'Metal',   color: [110, 114, 120], metal: 0.88, rough: 0.48, noise: 0.18, brushed: false },
    { id: 'cast_iron',       name: 'Cast Iron',        cat: 'Metal',   color: [72, 74, 80],    metal: 0.82, rough: 0.62, noise: 0.26, hammered: true },
    { id: 'copper',          name: 'Copper',           cat: 'Metal',   color: [204, 118, 84],  metal: 0.98, rough: 0.24, noise: 0.06, brushed: false },
    { id: 'copper_hammered', name: 'Copper Hammered',  cat: 'Metal',   color: [192, 108, 72],  metal: 0.98, rough: 0.32, noise: 0.24, hammered: true },
    { id: 'brass',           name: 'Brass',            cat: 'Metal',   color: [212, 184, 96],  metal: 0.96, rough: 0.26, noise: 0.06, brushed: false },
    { id: 'bronze',          name: 'Bronze',           cat: 'Metal',   color: [152, 112, 68],  metal: 0.92, rough: 0.36, noise: 0.12, brushed: false },
    { id: 'gold_polished',   name: 'Gold Polished',    cat: 'Metal',   color: [242, 204, 88],  metal: 1.00, rough: 0.12, noise: 0.03, brushed: false },
    { id: 'silver',          name: 'Silver',           cat: 'Metal',   color: [232, 236, 240], metal: 1.00, rough: 0.14, noise: 0.03, brushed: false },
    { id: 'aluminium_raw',   name: 'Aluminium Raw',    cat: 'Metal',   color: [196, 202, 210], metal: 0.94, rough: 0.34, noise: 0.10, brushed: false },
    { id: 'aluminium_brush', name: 'Aluminium Brushed',cat: 'Metal',   color: [198, 204, 212], metal: 0.95, rough: 0.26, noise: 0.10, brushed: true },
    { id: 'steel_brushed',   name: 'Steel Brushed',    cat: 'Metal',   color: [172, 178, 186], metal: 0.95, rough: 0.30, noise: 0.12, brushed: true },
    { id: 'chrome',          name: 'Chrome',           cat: 'Metal',   color: [238, 242, 246], metal: 1.00, rough: 0.06, noise: 0.01, brushed: false },
    { id: 'titanium',        name: 'Titanium',         cat: 'Metal',   color: [142, 148, 158], metal: 0.94, rough: 0.28, noise: 0.08, brushed: true },
    { id: 'plastic_cream',   name: 'ABS Retro',        cat: 'Plastic', color: [220, 208, 178], metal: 0.00, rough: 0.42, noise: 0.04, brushed: false },
    { id: 'plastic_red',     name: 'Crayon Red',       cat: 'Plastic', color: [204, 58, 52],   metal: 0.00, rough: 0.52, noise: 0.07, brushed: false },
    { id: 'plastic_green',   name: 'Crayon Green',     cat: 'Plastic', color: [62, 158, 72],   metal: 0.00, rough: 0.52, noise: 0.07, brushed: false },
    { id: 'plastic_yellow',  name: 'Crayon Yellow',    cat: 'Plastic', color: [222, 184, 52],  metal: 0.00, rough: 0.52, noise: 0.07, brushed: false },
    { id: 'rubber_matte',    name: 'Rubber Matte',     cat: 'Rubber',  color: [44, 48, 54],    metal: 0.00, rough: 0.84, noise: 0.10, brushed: false },
    { id: 'leather_tan',     name: 'Leather Tan',      cat: 'Organic', color: [134, 82, 50],   metal: 0.00, rough: 0.62, noise: 0.18, hammered: true },
  ];

  const SMART_GENERATORS = [
    { id: 'edge_wear', label: 'Edge Wear', color: [216, 222, 232], blend: 'screen',   desc: 'Convex edge chipping from curvature & height' },
    { id: 'cavity_dirt', label: 'Dirt',    color: [56, 46, 36],    blend: 'multiply', desc: 'Recessed dirt & crevice accumulation' },
    { id: 'rust',      label: 'Rust',      color: [152, 66, 28],   blend: 'normal',   desc: 'Oxidized metal corrosion patches' },
    { id: 'moss',      label: 'Moss',      color: [64, 122, 48],   blend: 'normal',   desc: 'Organic damp moss in upward crevices' },
    { id: 'scratches', label: 'Scratches', color: [226, 230, 238], blend: 'screen',   desc: 'Directional micro surface scratches' },
    { id: 'grime',     label: 'Grime',     color: [44, 46, 50],    blend: 'overlay',  desc: 'Soot and aged oil grime film' },
    { id: 'specks',    label: 'Specks',    color: [110, 92, 72],   blend: 'normal',   desc: 'Sparse high-frequency spray specks' },
    { id: 'curvature', label: 'Curvature', color: [232, 236, 242], blend: 'add',      desc: 'Crisp mesh curvature highlight mask' },
  ];

  const CAT_COLORS = {
    Source: '#d9913b',
    Pattern: '#2b9e8f',
    Filter: '#3f86d1',
    Math: '#8f62cf',
    Mix: '#d96b38',
    Output: '#3ea85f',
  };

  // ---- Brush Alpha & Procedural Noise Helpers ----
  function brushHash3(x, y, z, seed) {
    let n = (Math.imul(x | 0, 374761393) + Math.imul(y | 0, 668265263) + Math.imul(z | 0, 2147483647) + Math.imul(seed | 0, 1274126177)) >>> 0;
    n = Math.imul(n ^ (n >>> 13), 1274126177) >>> 0;
    return ((n ^ (n >>> 16)) & 0xffffff) / 16777215;
  }
  function brushValueNoise3(x, y, z, seed) {
    const xi = Math.floor(x), yi = Math.floor(y), zi = Math.floor(z);
    const xf = x - xi, yf = y - yi, zf = z - zi;
    const u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf), w = zf * zf * (3 - 2 * zf);
    const c000 = brushHash3(xi, yi, zi, seed), c100 = brushHash3(xi + 1, yi, zi, seed);
    const c010 = brushHash3(xi, yi + 1, zi, seed), c110 = brushHash3(xi + 1, yi + 1, zi, seed);
    const c001 = brushHash3(xi, yi, zi + 1, seed), c101 = brushHash3(xi + 1, yi, zi + 1, seed);
    const c011 = brushHash3(xi, yi + 1, zi + 1, seed), c111 = brushHash3(xi + 1, yi + 1, zi + 1, seed);
    return lerp(lerp(lerp(c000, c100, u), lerp(c010, c110, u), v), lerp(lerp(c001, c101, u), lerp(c011, c111, u), v), w);
  }
  function brushFbm3(x, y, z, octaves, seed) {
    let sum = 0, amp = 0.5, norm = 0, freq = 1;
    for (let i = 0; i < octaves; i++) {
      sum += brushValueNoise3(x * freq, y * freq, z * freq, (seed + i * 101) >>> 0) * amp;
      norm += amp; amp *= 0.5; freq *= 2;
    }
    return norm > 0 ? sum / norm : 0;
  }
  function combineCoverage(prev, dab, mode = 'normal') {
    const p = clamp(prev, 0, 1), d = clamp(dab, 0, 1);
    if (mode === 'lighten') return Math.max(p, d);
    if (mode === 'add') return clamp(p + d, 0, 1);
    return clamp(p + d * (1 - p), 0, 1);
  }
  function sampleBrushAlpha(alpha, lx, ly, hardness, seed, invert = false, contrast = 0) {
    const r = Math.hypot(lx, ly);
    const h0 = Math.min(clamp(hardness, 0, 1), 0.999);
    const fall = (d) => 1 - smoothstep(h0, 1, d);
    let m = 0;
    switch (alpha) {
      case 'square': m = fall(Math.max(Math.abs(lx), Math.abs(ly))); break;
      case 'spray': {
        const n = brushValueNoise3(lx * 14, ly * 14, seed * 0.37, seed);
        m = fall(r) * (n > 0.72 ? 1 : 0);
        break;
      }
      case 'grunge': {
        const n = brushFbm3(lx * 2.5 + seed * 0.13, ly * 2.5, 0.5, 5, seed);
        m = fall(r) * clamp((n - 0.42) * 5, 0, 1);
        break;
      }
      case 'cloud': {
        const n = brushFbm3(lx * 1.8, ly * 1.8, seed * 0.21, 4, seed);
        m = fall(r) * clamp(n, 0, 1);
        break;
      }
      case 'star': {
        const a = Math.atan2(ly, lx);
        const k = Math.abs(Math.cos(a * 2.5));
        m = fall(r / (0.45 + 0.55 * k * k));
        break;
      }
      case 'streaks': {
        const n = brushValueNoise3(lx * 0.8, ly * 18, seed * 0.7, seed);
        m = fall(r) * clamp((n - 0.35) * 3, 0, 1);
        break;
      }
      case 'diamond': m = fall(Math.abs(lx) + Math.abs(ly)); break;
      case 'hexagon': {
        const px = Math.abs(lx), py = Math.abs(ly);
        m = fall(Math.max(px * 0.8660254 + py * 0.5, py));
        break;
      }
      case 'cross': {
        const d = Math.min(Math.abs(lx), Math.abs(ly));
        m = fall(r) * (1 - smoothstep(0.20, 0.36, d));
        break;
      }
      case 'ring': m = fall(Math.abs(r - 0.68) / 0.26); break;
      case 'triangle': {
        const px = Math.abs(lx), py = ly + 0.22;
        m = fall(Math.max(px * 0.8660254 + py * 0.5, -py) * 1.35);
        break;
      }
      case 'speckle': {
        const n = brushValueNoise3(lx * 22, ly * 22, seed * 0.19, seed);
        m = fall(r) * clamp((n - 0.62) * 6, 0, 1);
        break;
      }
      case 'splatter': {
        const n1 = brushFbm3(lx * 3.2, ly * 3.2, seed * 0.31, 3, seed);
        const n2 = brushValueNoise3(lx * 16, ly * 16, 1.3, (seed + 17) >>> 0);
        m = fall(r) * (n1 > 0.58 || n2 > 0.78 ? 1 : 0);
        break;
      }
      case 'brushes': {
        const b = Math.abs(Math.sin((ly + 0.12 * brushValueNoise3(lx * 4, ly * 4, 0, seed)) * 22));
        m = fall(r) * smoothstep(0.22, 0.88, b);
        break;
      }
      case 'fabric': {
        const wx = Math.abs(Math.sin(lx * 18)), wy = Math.abs(Math.sin(ly * 18));
        m = fall(r) * clamp(Math.max(wx, wy) * 0.9, 0, 1);
        break;
      }
      case 'bark': {
        const w = brushFbm3(lx * 2, ly * 10, seed * 0.11, 4, seed);
        m = fall(r) * smoothstep(0.32, 0.76, w);
        break;
      }
      case 'marble': {
        const warp = brushFbm3(lx * 2.4, ly * 2.4, 0.5, 4, seed) * 4.5;
        const vein = 1 - Math.abs(Math.sin((lx * 2.5 + ly * 1.5) * 2.2 + warp));
        m = fall(r) * Math.pow(clamp(vein, 0, 1), 2.2);
        break;
      }
      case 'cracks': {
        const ridge = 1 - Math.abs(brushFbm3(lx * 4.5, ly * 4.5, seed * 0.43, 4, seed) * 2 - 1);
        m = fall(r) * smoothstep(0.76, 0.94, ridge);
        break;
      }
      case 'chalk': {
        const g = brushFbm3(lx * 6.5, ly * 6.5, seed * 0.29, 4, seed);
        m = fall(r) * clamp((g - 0.34) * 3.1, 0, 1);
        break;
      }
      case 'stipple': {
        const d = brushHash3(Math.floor(lx * 14), Math.floor(ly * 14), seed & 255, 73);
        m = fall(r) * (d > 0.56 ? 1 : 0);
        break;
      }
      case 'round':
      default: m = fall(r); break;
    }
    if (contrast > 0.001) {
      const k = 1 + clamp(contrast, 0, 1) * 6;
      m = clamp((m - 0.5) * k + 0.5, 0, 1);
    }
    if (invert) m = fall(r) * (1 - m);
    return clamp(m, 0, 1);
  }

  function renderAlphaThumb(canvas, alpha, hardness, rgb = [238, 242, 248], seed = 7) {
    const W = canvas.width, H = canvas.height;
    const ctx = canvas.getContext('2d');
    const img = ctx.createImageData(W, H);
    const d = img.data;
    for (let y = 0; y < H; y++) {
      const ly = ((y + 0.5) / H) * 2 - 1;
      for (let x = 0; x < W; x++) {
        const lx = ((x + 0.5) / W) * 2 - 1;
        const m = sampleBrushAlpha(alpha, lx * 1.12, ly * 1.12, hardness, seed);
        const i = (y * W + x) * 4;
        d[i] = rgb[0]; d[i + 1] = rgb[1]; d[i + 2] = rgb[2];
        d[i + 3] = Math.round(clamp(m, 0, 1) * 255);
      }
    }
    ctx.clearRect(0, 0, W, H);
    ctx.putImageData(img, 0, 0);
  }

  // ---- Antialiased 3D Sphere Renderer (for Asset Shelf & Template Cards) ----
  function renderSphereThumb(canvas, src) {
    const W = canvas.width, H = canvas.height;
    const ctx = canvas.getContext('2d');
    const img = ctx.createImageData(W, H);
    const d = img.data;
    const isMaps = !!(src && src.albedo && (src.size || src.width));
    const sz = isMaps ? (src.size || src.width || 64) : 0;
    const Lx = 0.45, Ly = -0.58, Lz = 0.68;
    const Hlen = Math.hypot(Lx, Ly, Lz + 1) || 1;
    const hx = Lx / Hlen, hy = Ly / Hlen, hz = (Lz + 1) / Hlen;

    const sampleBuf = (buf, u, v) => {
      const px = wrapInt(Math.floor(u * sz), sz), py = wrapInt(Math.floor(v * sz), sz);
      const i = (py * sz + px) * 4;
      return [buf[i] / 255, buf[i + 1] / 255, buf[i + 2] / 255];
    };

    for (let y = 0; y < H; y++) {
      const ny0 = ((y + 0.5) / H) * 2 - 1;
      for (let x = 0; x < W; x++) {
        const nx0 = ((x + 0.5) / W) * 2 - 1;
        const idx = (y * W + x) * 4;
        const rr = Math.hypot(nx0, ny0);
        if (rr > 0.90) {
          d[idx] = d[idx + 1] = d[idx + 2] = d[idx + 3] = 0;
          continue;
        }
        const aa = smoothstep(0.90, 0.84, rr);
        const sc = 1 / 0.90;
        let nx = nx0 * sc, ny = ny0 * sc;
        let nz = Math.sqrt(Math.max(0, 1 - nx * nx - ny * ny));
        const u = Math.atan2(nx, nz) / (Math.PI * 2) + 0.5;
        const v = Math.asin(clamp(ny, -1, 1)) / Math.PI + 0.5;

        let alb, rough, met, emi = [0, 0, 0];
        if (isMaps) {
          alb = sampleBuf(src.albedo, u, v);
          rough = src.roughness ? clamp(sampleBuf(src.roughness, u, v)[0], 0.04, 1) : 0.45;
          met = src.metallic ? sampleBuf(src.metallic, u, v)[0] : 0.0;
          if (src.emissive) emi = sampleBuf(src.emissive, u, v);
          if (src.normal) {
            const nm = sampleBuf(src.normal, u, v);
            nx += (nm[0] * 2 - 1) * 0.55;
            ny += (nm[1] * 2 - 1) * 0.55;
            const nl = Math.hypot(nx, ny, nz) || 1;
            nx /= nl; ny /= nl; nz /= nl;
          }
        } else {
          const base = src?.color || [180, 186, 194];
          let n = 0;
          if (src?.brushed) {
            n = (brushValueNoise3(u * 6, v * 52, 0.5, 9) - 0.5) * 0.14;
            nx += n * 0.4;
          } else if (src?.hammered) {
            const gx = brushValueNoise3(u * 18, v * 18, 0.2, 5) - 0.5;
            const gy = brushValueNoise3(u * 18 + 3, v * 18 + 7, 0.8, 11) - 0.5;
            nx += gx * 0.65; ny += gy * 0.65;
            const nl = Math.hypot(nx, ny, nz) || 1;
            nx /= nl; ny /= nl; nz /= nl;
          } else if (src?.noise) {
            n = (brushFbm3(u * 7, v * 7, 0.3, 3, 21) - 0.5) * src.noise;
          }
          alb = [clamp(base[0] / 255 + n * 0.35, 0, 1), clamp(base[1] / 255 + n * 0.35, 0, 1), clamp(base[2] / 255 + n * 0.35, 0, 1)];
          rough = clamp((src?.rough ?? 0.35) + n * 0.18, 0.04, 1);
          met = clamp(src?.metal ?? 0.5, 0, 1);
        }

        const ndl = Math.max(0, nx * Lx + ny * Ly + nz * Lz);
        const ndlFill = Math.max(0, nx * -0.55 + ny * 0.25 + nz * 0.65);
        const ndh = Math.max(0, nx * hx + ny * hy + nz * hz);
        const ndv = Math.max(0, nz);
        const env = lerp(0.10, 0.34, clamp(0.5 - ny * 0.5, 0, 1));
        const pow = Math.pow(2, (1 - rough) * 8.5 + 1.5);
        const spec = Math.pow(ndh, pow) * (0.06 + (1 - rough * rough) * 1.35);
        const rim = Math.pow(1 - ndv, 3.6) * (0.14 + 0.28 * (1 - rough));
        const diffR = alb[0] * (1 - met * 0.90), diffG = alb[1] * (1 - met * 0.90), diffB = alb[2] * (1 - met * 0.90);
        const sR = lerp(0.92, alb[0], met), sG = lerp(0.95, alb[1], met), sB = lerp(1.0, alb[2], met);
        const irr = env + ndl * 0.88 + ndlFill * 0.24;
        const r = diffR * irr + sR * (spec + rim + env * met * 0.72) + emi[0] * 1.35;
        const g = diffG * irr + sG * (spec + rim + env * met * 0.74) + emi[1] * 1.35;
        const b = diffB * irr + sB * (spec + rim + env * met * 0.78) + emi[2] * 1.35;

        d[idx]     = Math.round(acesTone(r) * 255);
        d[idx + 1] = Math.round(acesTone(g) * 255);
        d[idx + 2] = Math.round(acesTone(b) * 255);
        d[idx + 3] = Math.round(aa * 255);
      }
    }
    ctx.clearRect(0, 0, W, H);
    ctx.putImageData(img, 0, 0);
  }

  // ---- Interactive Studio 3D PBR Viewport (Gizmo, Environments, ACES/sRGB, Direct 3D Paint) ----
  const ENVS = {
    studio:   { top: [0.34, 0.38, 0.45], bot: [0.09, 0.10, 0.13], key: [0.92, 0.89, 0.85], fill: [0.22, 0.27, 0.36] },
    furnace:  { top: [0.40, 0.30, 0.22], bot: [0.09, 0.08, 0.10], key: [1.02, 0.76, 0.54], fill: [0.18, 0.22, 0.32] },
    overcast: { top: [0.42, 0.46, 0.52], bot: [0.16, 0.18, 0.21], key: [0.78, 0.82, 0.88], fill: [0.32, 0.34, 0.38] },
    outdoor:  { top: [0.32, 0.48, 0.74], bot: [0.18, 0.15, 0.12], key: [1.00, 0.92, 0.78], fill: [0.26, 0.36, 0.54] },
  };

  function createStudio3DViewport(opts = {}) {
    let shape = opts.shape || 'sphere';
    let envName = opts.env || 'studio';
    let tone = opts.tone || 'aces'; // 'aces' | 'srgb'
    let dispChan = 'material'; // 'material' | 'albedo' | 'roughness' | 'metallic' | 'normal' | 'heightMap' | 'ao' | 'emissive'
    let tiling = 1;
    let yaw = opts.yaw ?? 0.52, pitch = opts.pitch ?? 0.24;
    let lightAngle = 0.65;
    let lastMaps = null;
    let mode = opts.paintable ? 'paint' : 'orbit';
    let renderSize = opts.size || 220;
    let lastRenderMs = 0;

    const canvas = h('canvas', { class: 'cs-3d-canvas', width: renderSize, height: renderSize });
    const ctx = canvas.getContext('2d');
    const gizmo = h('canvas', { class: 'cs-3d-gizmo', width: 46, height: 46, title: 'Orientation Axis Gizmo' });
    const gctx = gizmo.getContext('2d');
    const rTimeEl = h('span', { class: 'cs-3d-rtime mono', hidden: !opts.showRenderTime, text: 'Render time: 1 ms' });

    const shapeSel = h('select', { title: '3D mesh' },
      h('option', { value: 'sphere', text: 'Sphere' }),
      h('option', { value: 'cube', text: 'Rounded cube' }),
      h('option', { value: 'cylinder', text: 'Cylinder' }),
      h('option', { value: 'plane', text: 'Plane' }),
      h('option', { value: 'torus', text: 'Torus' })
    );
    shapeSel.value = shape;

    const chanSel = h('select', { title: 'Viewport channel' },
      h('option', { value: 'material', text: 'Material' }),
      h('option', { value: 'albedo', text: 'Base color' }),
      h('option', { value: 'roughness', text: 'Roughness' }),
      h('option', { value: 'metallic', text: 'Metallic' }),
      h('option', { value: 'normal', text: 'Normal' }),
      h('option', { value: 'heightMap', text: 'Height' }),
      h('option', { value: 'ao', text: 'AO' }),
      h('option', { value: 'emissive', text: 'Emissive' })
    );

    const tileSel = h('select', { title: 'UV Tiling' },
      h('option', { value: '1', text: '1×' }),
      h('option', { value: '2', text: '2×' }),
      h('option', { value: '3', text: '3×' })
    );

    const envSel = h('select', { title: 'Studio Environment' },
      h('option', { value: 'studio', text: 'Studio' }),
      h('option', { value: 'furnace', text: 'Warm' }),
      h('option', { value: 'overcast', text: 'Softbox' }),
      h('option', { value: 'outdoor', text: 'Sky' })
    );
    envSel.value = envName;

    const toneBtn = h('button', {
      type: 'button',
      text: tone === 'aces' ? 'ACES' : 'sRGB',
      title: 'Toggle Tone Mapping (ACES / sRGB)',
      onclick: () => {
        tone = tone === 'aces' ? 'srgb' : 'aces';
        toneBtn.textContent = tone === 'aces' ? 'ACES' : 'sRGB';
        scheduleDraw();
      },
    });

    const lightInp = h('input', { type: 'range', min: 0, max: 6.28, step: 0.05, value: lightAngle, title: 'Rotate studio key light', style: 'width:52px' });
    const topBar = h('div', { class: 'cs-3d-bar' }, shapeSel, chanSel, tileSel, envSel, toneBtn, lightInp);

    let modeBtn = null;
    if (opts.paintable) {
      modeBtn = h('button', {
        type: 'button',
        class: 'on',
        text: 'Paint 3D',
        title: 'Left-Drag paints directly on 3D mesh (Right-Drag orbits)',
        onclick: () => {
          mode = mode === 'paint' ? 'orbit' : 'paint';
          modeBtn.textContent = mode === 'paint' ? 'Paint 3D' : 'Orbit';
          modeBtn.classList.toggle('on', mode === 'paint');
          canvas.style.cursor = mode === 'paint' ? 'crosshair' : 'grab';
        },
      });
      topBar.prepend(modeBtn);
      canvas.style.cursor = 'crosshair';
    } else {
      canvas.style.cursor = 'grab';
    }

    const stage = h('div', { class: 'cs-3d-stage' }, canvas, gizmo, rTimeEl);
    const wrap = h('div', { class: 'cs-3d-wrap' }, topBar, stage);

    const drawGizmo = () => {
      gctx.clearRect(0, 0, 46, 46);
      const cx = 18, cy = 28, len = 14;
      const axes = [
        { v: [Math.cos(yaw), 0, -Math.sin(yaw)], col: '#e05858', lbl: 'X' },
        { v: [Math.sin(yaw) * Math.sin(pitch), -Math.cos(pitch), Math.cos(yaw) * Math.sin(pitch)], col: '#5ac466', lbl: 'Y' },
        { v: [Math.sin(yaw) * Math.cos(pitch), Math.sin(pitch), Math.cos(yaw) * Math.cos(pitch)], col: '#5b9ef5', lbl: 'Z' },
      ];
      axes.sort((a, b) => a.v[2] - b.v[2]);
      gctx.font = 'bold 8px sans-serif';
      for (const a of axes) {
        const px = cx + a.v[0] * len, py = cy + a.v[1] * len;
        gctx.strokeStyle = a.col;
        gctx.lineWidth = 1.6;
        gctx.beginPath(); gctx.moveTo(cx, cy); gctx.lineTo(px, py); gctx.stroke();
        gctx.fillStyle = a.col;
        gctx.fillText(a.lbl, px + (a.v[0] >= 0 ? 2 : -7), py + (a.v[1] >= 0 ? 5 : -2));
      }
    };

    const hitAt = (nx0, ny0) => {
      const cy = Math.cos(yaw), sy = Math.sin(yaw), cp = Math.cos(pitch), sp = Math.sin(pitch);
      const rotInv = (x, y, z) => {
        const rx = x * cy + z * sy;
        const rz0 = -x * sy + z * cy;
        const ry = y * cp - rz0 * sp;
        const rz = y * sp + rz0 * cp;
        return [rx, ry, rz];
      };
      if (shape === 'plane') {
        if (Math.abs(nx0) <= 0.88 && Math.abs(ny0) <= 0.88) {
          return { u: (nx0 / 0.88) * 0.5 + 0.5, v: (ny0 / 0.88) * 0.5 + 0.5, nx: 0, ny: 0, nz: 1 };
        }
        return null;
      }
      if (shape === 'cube') {
        const ax = Math.abs(nx0), ay = Math.abs(ny0);
        if (ax <= 0.78 && ay <= 0.78) {
          const bevel = 0.17;
          const ex = Math.max(0, ax - (0.78 - bevel)) / bevel;
          const ey = Math.max(0, ay - (0.78 - bevel)) / bevel;
          if (Math.hypot(ex, ey) > 1.0) return null;
          const nx = Math.sign(nx0) * ex * 0.56;
          const ny = Math.sign(ny0) * ey * 0.56;
          const nz = Math.sqrt(Math.max(0.08, 1 - nx * nx - ny * ny));
          return {
            u: ((nx0 / 0.78) * 0.5 + 0.5 + yaw * 0.16) % 1,
            v: ((ny0 / 0.78) * 0.5 + 0.5 + pitch * 0.16) % 1,
            nx, ny, nz,
          };
        }
        return null;
      }
      if (shape === 'cylinder') {
        if (Math.abs(nx0) <= 0.60 && Math.abs(ny0) <= 0.80) {
          const nx = nx0 / 0.60;
          const nz = Math.sqrt(Math.max(0, 1 - nx * nx));
          const u = ((Math.atan2(nx, nz) / (Math.PI * 2)) + yaw / (Math.PI * 2) + 4) % 1;
          const v = clamp((ny0 / 0.80) * 0.5 + 0.5, 0, 1);
          return { u, v, nx, ny: 0, nz };
        }
        return null;
      }
      if (shape === 'torus') {
        const rr = Math.hypot(nx0, ny0);
        const R = 0.58, r = 0.27;
        if (Math.abs(rr - R) <= r) {
          const dt = (rr - R) / r;
          const tz = Math.sqrt(Math.max(0, 1 - dt * dt));
          const phi = Math.atan2(ny0, nx0);
          return {
            u: ((phi / (Math.PI * 2)) + yaw / (Math.PI * 2) + 4) % 1,
            v: (Math.acos(clamp(dt, -1, 1)) / Math.PI + pitch / Math.PI + 4) % 1,
            nx: Math.cos(phi) * dt, ny: Math.sin(phi) * dt, nz: tz,
          };
        }
        return null;
      }
      const r2 = nx0 * nx0 + ny0 * ny0;
      if (r2 <= 0.86 * 0.86) {
        const sc = 1 / 0.86;
        const nx = nx0 * sc, ny = ny0 * sc, nz = Math.sqrt(Math.max(0, 1 - nx * nx - ny * ny));
        const [rx, ry, rz] = rotInv(nx, ny, nz);
        return {
          u: (Math.atan2(rx, rz) / (Math.PI * 2) + 2) % 1,
          v: clamp(Math.asin(clamp(ry, -1, 1)) / Math.PI + 0.5, 0, 1),
          nx, ny, nz,
        };
      }
      return null;
    };

    const sampleMap = (buf, sz, u, v) => {
      if (!buf || !sz) return [0.58, 0.62, 0.68];
      const uu = ((u * tiling) % 1 + 1) % 1;
      const vv = ((v * tiling) % 1 + 1) % 1;
      const fx = uu * sz - 0.5, fy = vv * sz - 0.5;
      const x0 = Math.floor(fx), y0 = Math.floor(fy);
      const tx = fx - x0, ty = fy - y0;
      const ax0 = wrapInt(x0, sz), ax1 = wrapInt(x0 + 1, sz);
      const ay0 = wrapInt(y0, sz), ay1 = wrapInt(y0 + 1, sz);
      const i00 = (ay0 * sz + ax0) * 4, i10 = (ay0 * sz + ax1) * 4;
      const i01 = (ay1 * sz + ax0) * 4, i11 = (ay1 * sz + ax1) * 4;
      const inv255 = 1 / 255;
      const r0 = buf[i00] + (buf[i10] - buf[i00]) * tx, r1 = buf[i01] + (buf[i11] - buf[i01]) * tx;
      const g0 = buf[i00 + 1] + (buf[i10 + 1] - buf[i00 + 1]) * tx, g1 = buf[i01 + 1] + (buf[i11 + 1] - buf[i01 + 1]) * tx;
      const b0 = buf[i00 + 2] + (buf[i10 + 2] - buf[i00 + 2]) * tx, b1 = buf[i01 + 2] + (buf[i11 + 2] - buf[i01 + 2]) * tx;
      return [(r0 + (r1 - r0) * ty) * inv255, (g0 + (g1 - g0) * ty) * inv255, (b0 + (b1 - b0) * ty) * inv255];
    };

    let rafPending = false;
    function drawNow() {
      const t0 = performance.now();
      rafPending = false;
      const W = renderSize, H = renderSize;
      if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
      const img = ctx.createImageData(W, H);
      const d = img.data;
      const maps = lastMaps;
      const sz = maps ? (maps.size || maps.width || 128) : 0;
      const env = ENVS[envName] || ENVS.studio;
      const lx = Math.cos(lightAngle) * 0.65, ly = -0.52, lz = Math.sin(lightAngle) * 0.65 + 0.45;
      const Llen = Math.hypot(lx, ly, lz) || 1;
      const Lx = lx / Llen, Ly = ly / Llen, Lz = lz / Llen;
      const Hlen = Math.hypot(Lx, Ly, Lz + 1) || 1;
      const nhx = Lx / Hlen, nhy = Ly / Hlen, nhz = (Lz + 1) / Hlen;

      for (let y = 0; y < H; y++) {
        const ny0 = (y / (H - 1)) * 2 - 1;
        const grad = 24 - Math.round((y / H) * 9);
        for (let x = 0; x < W; x++) {
          const nx0 = (x / (W - 1)) * 2 - 1;
          const idx = (y * W + x) * 4;
          const hit = hitAt(nx0, ny0);
          if (!hit) {
            const dist = Math.hypot(nx0, ny0);
            const v = clamp(Math.round(grad + (1 - Math.min(1, dist)) * 16), 12, 46);
            d[idx] = v; d[idx + 1] = v + 2; d[idx + 2] = v + 6; d[idx + 3] = 255;
            continue;
          }
          if (dispChan !== 'material' && maps && maps[dispChan]) {
            const c = sampleMap(maps[dispChan], sz, hit.u, hit.v);
            d[idx] = Math.round(c[0] * 255);
            d[idx + 1] = Math.round(c[1] * 255);
            d[idx + 2] = Math.round(c[2] * 255);
            d[idx + 3] = 255;
            continue;
          }

          const alb = sampleMap(maps?.albedo, sz, hit.u, hit.v);
          const rgh = clamp(sampleMap(maps?.roughness, sz, hit.u, hit.v)[0], 0.05, 1.0);
          const met = clamp(sampleMap(maps?.metallic, sz, hit.u, hit.v)[0], 0.0, 1.0);
          const aoV = clamp(sampleMap(maps?.ao, sz, hit.u, hit.v)[0], 0.25, 1.0);
          const emi = maps?.emissive ? sampleMap(maps.emissive, sz, hit.u, hit.v) : [0, 0, 0];
          const nrmS = sampleMap(maps?.normal, sz, hit.u, hit.v);
          let pnx = hit.nx + (nrmS[0] * 2 - 1) * 0.72;
          let pny = hit.ny + (nrmS[1] * 2 - 1) * 0.72;
          let pnz = hit.nz;
          const plen = Math.hypot(pnx, pny, pnz) || 1;
          pnx /= plen; pny /= plen; pnz /= plen;

          const ndl = Math.max(0, pnx * Lx + pny * Ly + pnz * Lz);
          const ndlFill = Math.max(0, pnx * -0.6 + pny * 0.25 + pnz * 0.65);
          const ndh = Math.max(0, pnx * nhx + pny * nhy + pnz * nhz);
          const ndv = Math.max(0, pnz);
          const envGrad = clamp(0.5 - pny * 0.5, 0, 1);

          const rough2 = rgh * rgh;
          const specPow = Math.pow(2, (1 - rgh) * 9 + 1.5);
          const keySpec = Math.pow(ndh, specPow) * (0.05 + (1 - rough2) * 1.25);
          const rim = Math.pow(1 - ndv, 3.6) * (0.14 + 0.26 * (1 - rgh));
          const f0 = lerp(0.04, 1.0, met);
          const diffScale = 1 - met * 0.90;
          const specR = lerp(0.92, alb[0], met), specG = lerp(0.95, alb[1], met), specB = lerp(1.00, alb[2], met);

          const envR = lerp(env.bot[0], env.top[0], envGrad) * aoV;
          const envG = lerp(env.bot[1], env.top[1], envGrad) * aoV;
          const envB = lerp(env.bot[2], env.top[2], envGrad) * aoV;

          const irrR = envR + ndl * env.key[0] * aoV + ndlFill * env.fill[0] * aoV;
          const irrG = envG + ndl * env.key[1] * aoV + ndlFill * env.fill[1] * aoV;
          const irrB = envB + ndl * env.key[2] * aoV + ndlFill * env.fill[2] * aoV;

          const r = alb[0] * diffScale * irrR + specR * (keySpec + rim * (0.25 + f0 * 0.55) + envR * met * 0.72) + emi[0] * 1.45;
          const g = alb[1] * diffScale * irrG + specG * (keySpec + rim * (0.28 + f0 * 0.55) + envG * met * 0.74) + emi[1] * 1.45;
          const b = alb[2] * diffScale * irrB + specB * (keySpec + rim * (0.34 + f0 * 0.55) + envB * met * 0.78) + emi[2] * 1.45;

          if (tone === 'aces') {
            d[idx]     = Math.round(acesTone(r) * 255);
            d[idx + 1] = Math.round(acesTone(g) * 255);
            d[idx + 2] = Math.round(acesTone(b) * 255);
          } else {
            d[idx]     = Math.round(clamp(r * 255, 0, 255));
            d[idx + 1] = Math.round(clamp(g * 255, 0, 255));
            d[idx + 2] = Math.round(clamp(b * 255, 0, 255));
          }
          d[idx + 3] = 255;
        }
      }
      ctx.putImageData(img, 0, 0);
      drawGizmo();
      lastRenderMs = Math.max(1, Math.round(performance.now() - t0));
      rTimeEl.textContent = 'Render time: ' + lastRenderMs + ' ms';
    }

    const scheduleDraw = () => { if (!rafPending) { rafPending = true; requestAnimationFrame(drawNow); } };
    const eventUv = (e) => {
      const r = canvas.getBoundingClientRect();
      return hitAt(((e.clientX - r.left) / Math.max(1, r.width)) * 2 - 1, ((e.clientY - r.top) / Math.max(1, r.height)) * 2 - 1);
    };

    let dragMode = null, lx = 0, ly = 0;
    canvas.addEventListener('contextmenu', (e) => e.preventDefault());
    canvas.addEventListener('pointerdown', (e) => {
      const forceOrbit = e.button === 2 || e.button === 1 || e.altKey || !opts.paintable || mode === 'orbit';
      if (!forceOrbit && opts.onPaintStart) {
        const hit = eventUv(e);
        if (hit) {
          dragMode = 'paint';
          canvas.setPointerCapture?.(e.pointerId);
          opts.onPaintStart((hit.u * tiling) % 1, (hit.v * tiling) % 1);
          return;
        }
      }
      dragMode = 'orbit';
      lx = e.clientX; ly = e.clientY;
      canvas.setPointerCapture?.(e.pointerId);
    });
    canvas.addEventListener('pointermove', (e) => {
      if (dragMode === 'paint' && opts.onPaintMove) {
        const hit = eventUv(e);
        if (hit) opts.onPaintMove((hit.u * tiling) % 1, (hit.v * tiling) % 1);
      } else if (dragMode === 'orbit') {
        yaw += (e.clientX - lx) * 0.015;
        pitch = clamp(pitch + (e.clientY - ly) * 0.015, -1.25, 1.25);
        lx = e.clientX; ly = e.clientY;
        scheduleDraw();
      }
    });
    const endDrag = () => {
      if (dragMode === 'paint' && opts.onPaintEnd) opts.onPaintEnd();
      dragMode = null;
    };
    canvas.addEventListener('pointerup', endDrag);
    canvas.addEventListener('pointercancel', endDrag);

    shapeSel.addEventListener('change', () => { shape = shapeSel.value; scheduleDraw(); });
    chanSel.addEventListener('change', () => { dispChan = chanSel.value; scheduleDraw(); });
    tileSel.addEventListener('change', () => { tiling = Number(tileSel.value) || 1; scheduleDraw(); });
    envSel.addEventListener('change', () => { envName = envSel.value; scheduleDraw(); });
    lightInp.addEventListener('input', () => { lightAngle = Number(lightInp.value); scheduleDraw(); });

    return {
      el: wrap,
      bar: topBar,
      update(maps) { lastMaps = maps; scheduleDraw(); },
      setShape(s) { shape = s; shapeSel.value = s; scheduleDraw(); },
      setChannel(ch) { dispChan = ch; chanSel.value = ch; scheduleDraw(); },
      setSize(sz) { renderSize = clamp(Math.round(sz), 120, 340); scheduleDraw(); },
      getRenderMs() { return lastRenderMs; },
    };
  }

  function createLicenseDialog() {
    const dlg = h('dialog', { class: 'craft-lic-dlg' },
      h('div', { class: 'dh', text: 'Built-in Studio Credits & Open-Source Licenses' }),
      h('div', { class: 'db' },
        h('pre', { class: 'craft-lic-body mono', text: [
          'FM Engine — Built-in Texture Paint & Material Nodes Studios',
          '100% natively built into FM Engine (0 ms open, zero downloads, zero iframes).',
          '',
          'Algorithms ported directly into FM Engine C++20 (engine/material/) and Web JS:',
          '',
          '1. TextureCraft (storytold/texturecraft)',
          '   License: MIT License OR Apache License 2.0 (at your option)',
          '   Copyright (c) 2026 ArtCraft Team and the TextureCraft contributors',
          '   Ported: 32 blend modes, 21 procedural brush alphas, 17 brush presets, HistogramScan.',
          '',
          '2. MaterialCraft (storytold/materialcraft)',
          '   License: MIT License OR Apache License 2.0 (at your option)',
          '   Copyright (c) 2026 ArtCraft Team and the MaterialCraft contributors',
          '   Ported: Normal/Sharpen/Emboss filters, 36 procedural DAG nodes, LRU cook cache.',
        ].join('\n') })
      ),
      h('div', { class: 'df' }, h('button', { type: 'button', class: 'primary', text: 'Close', onclick: () => { if (dlg.open) dlg.close(); dlg.remove(); } }))
    );
    dlg.addEventListener('click', (e) => { if (e.target === dlg) { if (dlg.open) dlg.close(); dlg.remove(); } });
    return {
      show() {
        if (!dlg.isConnected) document.body.append(dlg);
        if (typeof dlg.showModal === 'function' && !dlg.open) dlg.showModal();
      },
    };
  }

  const API = {
    h, clamp, lerp, smoothstep, wrapInt,
    hexToRgb, rgbToHex, rgb01ToHex, hexToRgb01, safeFile, encText,
    BRUSH_PRESETS, ALPHA_SHAPES, SWATCHES, MATERIAL_ASSETS, SMART_GENERATORS, CAT_COLORS,
    brushHash3, brushValueNoise3, brushFbm3, combineCoverage, sampleBrushAlpha,
    renderAlphaThumb, renderSphereThumb, createStudio3DViewport, createLicenseDialog,
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = API;
  global.FMCraftShared = API;
})(typeof window !== 'undefined' ? window : globalThis);
