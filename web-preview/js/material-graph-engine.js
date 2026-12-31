// ============================================================================
// FM Engine — Procedural Material Node Graph Engine
// (web-preview/js/material-graph-engine.js)
// ----------------------------------------------------------------------------
// Pure, decoupled UMD module used by:
//   * FM Layered workspace (embedded interactive graph)
//   * Material Nodes workspace (full Material Maker / MaterialCraft studio)
//   * Node.js unit tests (tests/material_graph.test.mjs)
//
// Zero external dependencies. Deterministic CPU evaluation produces seamless
// RGBA8 PBR maps (albedo, normal, roughness, metallic, ao, height) plus WGSL
// shader emission and fast per-node preview thumbnails.
// ============================================================================
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory();
  } else {
    root.FMMaterialGraphEngine = factory();
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
  const lerp = (a, b, t) => a + (b - a) * t;
  const smoothstep = (e0, e1, x) => {
    const t = clamp((x - e0) / (e1 - e0 || 1e-6), 0, 1);
    return t * t * (3 - 2 * t);
  };
  const deepClone = (v) => JSON.parse(JSON.stringify(v));

  const PORT_COLORS = {
    scalar: '#7ec8e3',
    color: '#f2b866',
    vec: '#b695f8',
  };

  // ---------------------------------------------------------------- Node Catalog
  const NODE_DEFS = {
    SolidColor: {
      cat: 'Source',
      title: 'Solid Color',
      inputs: [],
      outputs: [{ id: 'out', label: 'Color', type: 'color' }],
      defaults: { color: [0.65, 0.68, 0.74] },
      params: [
        { key: 'color', label: 'Color', kind: 'color' },
      ],
    },
    FBMNoise: {
      cat: 'Pattern',
      title: 'FBM Noise',
      inputs: [],
      outputs: [{ id: 'out', label: 'Val', type: 'scalar' }],
      defaults: { scale: 4.0, octaves: 4, seed: 42, gain: 0.5 },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 1, max: 24, step: 0.5 },
        { key: 'octaves', label: 'Octaves', kind: 'range', min: 1, max: 6, step: 1 },
        { key: 'gain', label: 'Gain', kind: 'range', min: 0.2, max: 0.85, step: 0.05 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
      ],
    },
    Voronoi: {
      cat: 'Pattern',
      title: 'Voronoi Cells',
      inputs: [],
      outputs: [{ id: 'out', label: 'Cell', type: 'scalar' }],
      defaults: { scale: 5.0, seed: 19, invert: false },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 1, max: 20, step: 0.5 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
        { key: 'invert', label: 'Invert', kind: 'bool' },
      ],
    },
    Brick: {
      cat: 'Pattern',
      title: 'Brick Pattern',
      inputs: [],
      outputs: [{ id: 'out', label: 'Mask', type: 'scalar' }],
      defaults: { scaleX: 4.0, scaleY: 4.0, mortar: 0.08, seed: 7 },
      params: [
        { key: 'scaleX', label: 'Cols', kind: 'range', min: 1, max: 12, step: 1 },
        { key: 'scaleY', label: 'Rows', kind: 'range', min: 1, max: 16, step: 1 },
        { key: 'mortar', label: 'Mortar', kind: 'range', min: 0.02, max: 0.25, step: 0.01 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
      ],
    },
    Checker: {
      cat: 'Pattern',
      title: 'Checker',
      inputs: [],
      outputs: [{ id: 'out', label: 'Val', type: 'scalar' }],
      defaults: { scale: 4.0, contrast: 0.9 },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 1, max: 16, step: 1 },
        { key: 'contrast', label: 'Contrast', kind: 'range', min: 0.1, max: 1, step: 0.05 },
      ],
    },
    Wood: {
      cat: 'Pattern',
      title: 'Wood Grain',
      inputs: [],
      outputs: [{ id: 'out', label: 'Grain', type: 'scalar' }],
      defaults: { scale: 3.0, rings: 6.0, wobble: 1.8, seed: 12 },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 1, max: 12, step: 0.5 },
        { key: 'rings', label: 'Rings', kind: 'range', min: 1, max: 16, step: 0.5 },
        { key: 'wobble', label: 'Wobble', kind: 'range', min: 0, max: 5, step: 0.1 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
      ],
    },
    Stripes: {
      cat: 'Pattern',
      title: 'Brushed / Stripes',
      inputs: [],
      outputs: [{ id: 'out', label: 'Val', type: 'scalar' }],
      defaults: { scale: 10.0, warp: 0.4, angle: 0, seed: 33 },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 1, max: 32, step: 1 },
        { key: 'warp', label: 'Warp', kind: 'range', min: 0, max: 2, step: 0.05 },
        { key: 'angle', label: 'Angle', kind: 'range', min: 0, max: 180, step: 5 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
      ],
    },
    Ripples: {
      cat: 'Pattern',
      title: 'Ripples',
      inputs: [],
      outputs: [{ id: 'out', label: 'Val', type: 'scalar' }],
      defaults: { scale: 3.0, freq: 8.0, seed: 5 },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 1, max: 10, step: 0.5 },
        { key: 'freq', label: 'Freq', kind: 'range', min: 1, max: 24, step: 1 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
      ],
    },
    Grunge: {
      cat: 'Pattern',
      title: 'Grunge Wear',
      inputs: [],
      outputs: [{ id: 'out', label: 'Wear', type: 'scalar' }],
      defaults: { scale: 5.0, roughness: 0.65, seed: 77 },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 1, max: 20, step: 0.5 },
        { key: 'roughness', label: 'Detail', kind: 'range', min: 0.1, max: 1, step: 0.05 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
      ],
    },
    Shape: {
      cat: 'Pattern',
      subcat: 'Patterns',
      title: 'Shape',
      desc: 'Parametric geometric SDF mask (circle, square, diamond, hexagon, ring, cross, star).',
      inputs: [],
      outputs: [{ id: 'out', label: 'Mask', type: 'scalar' }],
      defaults: { shape: 'circle', scale: 0.72, softness: 0.08, angle: 0 },
      params: [
        { key: 'shape', label: 'Shape', kind: 'select', options: ['circle', 'square', 'diamond', 'hexagon', 'ring', 'cross', 'star'] },
        { key: 'scale', label: 'Scale', kind: 'range', min: 0.15, max: 1.5, step: 0.02 },
        { key: 'softness', label: 'Softness', kind: 'range', min: 0.01, max: 0.45, step: 0.01 },
        { key: 'angle', label: 'Angle', kind: 'range', min: 0, max: 360, step: 5 },
      ],
    },
    TileGenerator: {
      cat: 'Pattern',
      subcat: 'Patterns',
      title: 'Tile Generator',
      desc: 'Seamless beveled tile grid with mortar gaps and per-tile random luminance.',
      inputs: [],
      outputs: [{ id: 'out', label: 'Tiles', type: 'scalar' }],
      defaults: { countX: 4, countY: 4, gap: 0.08, jitter: 0.25, seed: 17 },
      params: [
        { key: 'countX', label: 'Tiles X', kind: 'range', min: 1, max: 12, step: 1 },
        { key: 'countY', label: 'Tiles Y', kind: 'range', min: 1, max: 12, step: 1 },
        { key: 'gap', label: 'Gap', kind: 'range', min: 0, max: 0.35, step: 0.01 },
        { key: 'jitter', label: 'Rand Luma', kind: 'range', min: 0, max: 1, step: 0.05 },
        { key: 'seed', label: 'Seed', kind: 'range', min: 1, max: 999, step: 1 },
      ],
    },
    ColorRamp: {
      cat: 'Filter',
      subcat: 'Adjustments',
      title: 'Color Ramp',
      inputs: [{ id: 'in', label: 'Factor', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'Color', type: 'color' }],
      defaults: { colorA: [0.16, 0.18, 0.22], colorB: [0.80, 0.78, 0.72], posA: 0.2, posB: 0.8 },
      params: [
        { key: 'colorA', label: 'Low Color', kind: 'color' },
        { key: 'colorB', label: 'High Color', kind: 'color' },
        { key: 'posA', label: 'Low Stop', kind: 'range', min: 0, max: 0.95, step: 0.02 },
        { key: 'posB', label: 'High Stop', kind: 'range', min: 0.05, max: 1, step: 0.02 },
      ],
    },
    Levels: {
      cat: 'Filter',
      subcat: 'Adjustments',
      title: 'Levels / Contrast',
      inputs: [{ id: 'in', label: 'In', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'Out', type: 'scalar' }],
      defaults: { low: 0.15, high: 0.85, gamma: 1.0 },
      params: [
        { key: 'low', label: 'Black', kind: 'range', min: 0, max: 0.9, step: 0.02 },
        { key: 'high', label: 'White', kind: 'range', min: 0.1, max: 1, step: 0.02 },
        { key: 'gamma', label: 'Gamma', kind: 'range', min: 0.25, max: 3, step: 0.05 },
      ],
    },
    HistogramScan: {
      cat: 'Filter',
      subcat: 'Adjustments',
      title: 'Histogram Scan',
      inputs: [{ id: 'in', label: 'In', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'Mask', type: 'scalar' }],
      defaults: { position: 0.5, contrast: 0.5 },
      params: [
        { key: 'position', label: 'Position', kind: 'range', min: 0, max: 1, step: 0.02 },
        { key: 'contrast', label: 'Contrast', kind: 'range', min: 0, max: 1, step: 0.02 },
      ],
    },
    Invert: {
      cat: 'Filter',
      subcat: 'Adjustments',
      title: 'Invert',
      inputs: [{ id: 'in', label: 'In', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'Out', type: 'scalar' }],
      defaults: { amount: 1.0 },
      params: [
        { key: 'amount', label: 'Amount', kind: 'range', min: 0, max: 1, step: 0.05 },
      ],
    },
    HSL: {
      cat: 'Filter',
      subcat: 'Adjustments',
      title: 'HSL Adjust',
      desc: 'Shifts Hue, Saturation, and Lightness across RGB textures.',
      inputs: [{ id: 'in', label: 'In', type: 'color' }],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { hueShift: 0.0, saturation: 1.0, lightness: 0.0 },
      params: [
        { key: 'hueShift', label: 'Hue Shift', kind: 'range', min: -0.5, max: 0.5, step: 0.01 },
        { key: 'saturation', label: 'Saturation', kind: 'range', min: 0, max: 2, step: 0.02 },
        { key: 'lightness', label: 'Lightness', kind: 'range', min: -0.6, max: 0.6, step: 0.02 },
      ],
    },
    GrayscaleConversion: {
      cat: 'Filter',
      subcat: 'Adjustments',
      title: 'Grayscale',
      desc: 'Converts color inputs to grayscale using luma, average, max, or channel extract.',
      inputs: [{ id: 'in', label: 'In', type: 'color' }],
      outputs: [{ id: 'out', label: 'Out', type: 'scalar' }],
      defaults: { mode: 'luma' },
      params: [
        { key: 'mode', label: 'Method', kind: 'select', options: ['luma', 'average', 'max', 'red', 'green', 'blue'] },
      ],
    },
    Curve: {
      cat: 'Filter',
      subcat: 'Adjustments',
      title: 'Curve',
      desc: 'Smooth quadratic tonal curve with shadow, midtone, and highlight points.',
      inputs: [{ id: 'in', label: 'In', type: 'color' }],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { shadow: 0.0, mid: 0.5, highlight: 1.0 },
      params: [
        { key: 'shadow', label: 'Shadows', kind: 'range', min: 0, max: 1, step: 0.02 },
        { key: 'mid', label: 'Midtones', kind: 'range', min: 0, max: 1, step: 0.02 },
        { key: 'highlight', label: 'Highlights', kind: 'range', min: 0, max: 1, step: 0.02 },
      ],
    },
    Blur: {
      cat: 'Filter',
      subcat: 'Blurs',
      title: 'Gaussian Blur',
      inputs: [{ id: 'in', label: 'In', type: 'color' }],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { radius: 2 },
      params: [
        { key: 'radius', label: 'Radius', kind: 'range', min: 1, max: 6, step: 1 },
      ],
    },
    DirectionalBlur: {
      cat: 'Filter',
      subcat: 'Blurs',
      title: 'Directional Blur',
      desc: 'Motion-style seamless directional blur along an angle.',
      inputs: [{ id: 'in', label: 'In', type: 'color' }],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { angle: 0, distance: 0.06, samples: 7 },
      params: [
        { key: 'angle', label: 'Angle', kind: 'range', min: 0, max: 360, step: 5 },
        { key: 'distance', label: 'Distance', kind: 'range', min: 0.01, max: 0.3, step: 0.01 },
        { key: 'samples', label: 'Samples', kind: 'range', min: 3, max: 15, step: 2 },
      ],
    },
    Warp: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Warp',
      inputs: [
        { id: 'in', label: 'In', type: 'color' },
        { id: 'warp', label: 'Warp Map', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { intensity: 0.08 },
      params: [
        { key: 'intensity', label: 'Intensity', kind: 'range', min: 0, max: 0.4, step: 0.01 },
      ],
    },
    DirectionalWarp: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Directional Warp',
      inputs: [
        { id: 'in', label: 'In', type: 'color' },
        { id: 'warp', label: 'Warp Map', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { intensity: 0.08, angle: 0 },
      params: [
        { key: 'intensity', label: 'Intensity', kind: 'range', min: 0, max: 0.4, step: 0.01 },
        { key: 'angle', label: 'Angle', kind: 'range', min: 0, max: 360, step: 5 },
      ],
    },
    Transform2D: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Transform 2D',
      inputs: [{ id: 'in', label: 'In', type: 'color' }],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { scale: 1.0, offsetX: 0.0, offsetY: 0.0, angle: 0 },
      params: [
        { key: 'scale', label: 'Scale', kind: 'range', min: 0.25, max: 4, step: 0.05 },
        { key: 'offsetX', label: 'Offset X', kind: 'range', min: -1, max: 1, step: 0.02 },
        { key: 'offsetY', label: 'Offset Y', kind: 'range', min: -1, max: 1, step: 0.02 },
        { key: 'angle', label: 'Angle', kind: 'range', min: 0, max: 360, step: 5 },
      ],
    },
    Sharpen: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Sharpen',
      inputs: [{ id: 'in', label: 'In', type: 'color' }],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { intensity: 1.0 },
      params: [
        { key: 'intensity', label: 'Intensity', kind: 'range', min: 0, max: 5, step: 0.1 },
      ],
    },
    Emboss: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Emboss',
      inputs: [
        { id: 'in', label: 'In', type: 'color' },
        { id: 'warp', label: 'Height', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { intensity: 5.0, angle: 45, highlight: [1, 1, 1], shadow: [0, 0, 0] },
      params: [
        { key: 'intensity', label: 'Intensity', kind: 'range', min: 0, max: 16, step: 0.25 },
        { key: 'angle', label: 'Light Angle', kind: 'range', min: 0, max: 360, step: 5 },
        { key: 'highlight', label: 'Highlight', kind: 'color' },
        { key: 'shadow', label: 'Shadow', kind: 'color' },
      ],
    },
    Distance: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Distance Field',
      desc: 'Computes normalized seamless Euclidean distance around thresholded mask shapes.',
      inputs: [{ id: 'in', label: 'Mask', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'Dist', type: 'scalar' }],
      defaults: { threshold: 0.5, radius: 5 },
      params: [
        { key: 'threshold', label: 'Threshold', kind: 'range', min: 0.05, max: 0.95, step: 0.02 },
        { key: 'radius', label: 'Radius', kind: 'range', min: 1, max: 8, step: 1 },
      ],
    },
    GradientDynamic: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Gradient Dynamic',
      desc: 'Remaps input luminance across a horizontal ramp sampled from the Gradient input.',
      inputs: [
        { id: 'in', label: 'Mask', type: 'scalar' },
        { id: 'grad', label: 'Gradient', type: 'color' },
      ],
      outputs: [{ id: 'out', label: 'Color', type: 'color' }],
      defaults: { posA: 0.0, posB: 1.0, intensity: 1.0 },
      params: [
        { key: 'posA', label: 'Low Stop', kind: 'range', min: 0, max: 0.9, step: 0.02 },
        { key: 'posB', label: 'High Stop', kind: 'range', min: 0.1, max: 1, step: 0.02 },
        { key: 'intensity', label: 'Intensity', kind: 'range', min: 0, max: 1, step: 0.02 },
      ],
    },
    NormalFromHeight: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Normal (Height)',
      inputs: [{ id: 'in', label: 'Height', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'Normal', type: 'vec' }],
      defaults: { intensity: 1.5, directx: false },
      params: [
        { key: 'intensity', label: 'Intensity', kind: 'range', min: 0, max: 6, step: 0.1 },
        { key: 'directx', label: 'DirectX Flip Y', kind: 'bool' },
      ],
    },
    AOFromHeight: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'AO (Height)',
      inputs: [{ id: 'in', label: 'Height', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'AO', type: 'scalar' }],
      defaults: { depth: 1.0 },
      params: [
        { key: 'depth', label: 'Depth', kind: 'range', min: 0.1, max: 4, step: 0.1 },
      ],
    },
    Math: {
      cat: 'Math',
      title: 'Math',
      inputs: [
        { id: 'a', label: 'A', type: 'scalar' },
        { id: 'b', label: 'B', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'scalar' }],
      defaults: { op: 'multiply', valueB: 0.5 },
      params: [
        { key: 'op', label: 'Operation', kind: 'select', options: ['add', 'subtract', 'multiply', 'min', 'max', 'power'] },
        { key: 'valueB', label: 'B Fallback', kind: 'range', min: 0, max: 4, step: 0.05 },
      ],
    },
    Blend: {
      cat: 'Mix',
      title: 'Blend (32-mode)',
      inputs: [
        { id: 'a', label: 'Base', type: 'color' },
        { id: 'b', label: 'Top', type: 'color' },
        { id: 'mask', label: 'Mask', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { mode: 'normal', opacity: 0.7 },
      params: [
        { key: 'mode', label: 'Mode', kind: 'select', options: [
          'normal', 'dissolve', 'darken', 'multiply', 'color_burn', 'linear_burn',
          'darker_color', 'lighten', 'screen', 'color_dodge', 'linear_dodge', 'add',
          'lighter_color', 'overlay', 'soft_light', 'hard_light', 'vivid_light',
          'linear_light', 'pin_light', 'hard_mix', 'difference', 'exclusion',
          'subtract', 'divide', 'hue', 'saturation', 'color', 'luminosity',
          'min', 'max', 'height_blend', 'normal_detail'
        ] },
        { key: 'opacity', label: 'Opacity', kind: 'range', min: 0, max: 1, step: 0.02 },
      ],
    },
    HeightBlend: {
      cat: 'Mix',
      title: 'Height Blend',
      inputs: [
        { id: 'a', label: 'Height A', type: 'scalar' },
        { id: 'b', label: 'Height B', type: 'scalar' },
        { id: 'mask', label: 'Mask', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'scalar' }],
      desc: 'Heights-driven mask blending with smooth transition contrast.',
      defaults: { offset: 0.0, contrast: 0.25 },
      params: [
        { key: 'offset', label: 'Offset', kind: 'range', min: -1, max: 1, step: 0.02 },
        { key: 'contrast', label: 'Contrast', kind: 'range', min: 0.02, max: 1, step: 0.02 },
      ],
    },
    EdgeDamage: {
      cat: 'Filter',
      subcat: 'Effects',
      title: 'Edge Damage',
      desc: 'Procedural edge chipping & curvature-based wear mask.',
      inputs: [{ id: 'in', label: 'Height', type: 'scalar' }],
      outputs: [{ id: 'out', label: 'Edges', type: 'scalar' }],
      defaults: { width: 1.5, wear: 0.65, contrast: 0.55 },
      params: [
        { key: 'width', label: 'Edge Width', kind: 'range', min: 0.5, max: 5, step: 0.25 },
        { key: 'wear', label: 'Wear Amount', kind: 'range', min: 0, max: 1, step: 0.02 },
        { key: 'contrast', label: 'Sharpness', kind: 'range', min: 0.1, max: 1, step: 0.02 },
      ],
    },
    SlopeBlur: {
      cat: 'Filter',
      subcat: 'Blurs',
      title: 'Slope Blur',
      desc: 'Advects & erodes input along the gradient slope of a height map.',
      inputs: [
        { id: 'in', label: 'In', type: 'color' },
        { id: 'slope', label: 'Slope', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { intensity: 0.12, samples: 4, mode: 'blur' },
      params: [
        { key: 'intensity', label: 'Intensity', kind: 'range', min: 0, max: 0.5, step: 0.01 },
        { key: 'samples', label: 'Samples', kind: 'range', min: 2, max: 8, step: 1 },
        { key: 'mode', label: 'Mode', kind: 'select', options: ['blur', 'min', 'max'] },
      ],
    },
    ChannelShuffle: {
      cat: 'Math',
      subcat: 'Channels',
      title: 'Channel Shuffle',
      desc: 'Re-routes or extracts individual RGBA components into new channels.',
      inputs: [
        { id: 'in', label: 'Base', type: 'color' },
        { id: 'b', label: 'Aux', type: 'scalar' },
      ],
      outputs: [{ id: 'out', label: 'Out', type: 'color' }],
      defaults: { rSrc: 'r', gSrc: 'g', bSrc: 'b' },
      params: [
        { key: 'rSrc', label: 'Red Source', kind: 'select', options: ['r', 'g', 'b', 'luma', 'aux', 'one', 'zero'] },
        { key: 'gSrc', label: 'Green Source', kind: 'select', options: ['r', 'g', 'b', 'luma', 'aux', 'one', 'zero'] },
        { key: 'bSrc', label: 'Blue Source', kind: 'select', options: ['r', 'g', 'b', 'luma', 'aux', 'one', 'zero'] },
      ],
    },
    OutputPBR: {
      cat: 'Output',
      subcat: 'PBR utilities',
      title: 'PBR Output',
      desc: 'Final physically-based material output channels for 3D rendering and export.',
      inputs: [
        { id: 'albedo', label: 'Albedo', type: 'color' },
        { id: 'roughness', label: 'Rough', type: 'scalar' },
        { id: 'metallic', label: 'Metal', type: 'scalar' },
        { id: 'height', label: 'Height', type: 'scalar' },
        { id: 'ao', label: 'AO', type: 'scalar' },
        { id: 'normal', label: 'Normal', type: 'vec' },
        { id: 'emissive', label: 'Emissive', type: 'color' },
      ],
      outputs: [],
      defaults: {
        albedo: [0.62, 0.68, 0.78],
        roughness: 0.5,
        metallic: 0.0,
        height: 0.5,
        ao: 0.95,
        emissive: [0.0, 0.0, 0.0],
        normalStrength: 1.5,
      },
      params: [
        { key: 'albedo', label: 'Base Albedo', kind: 'color' },
        { key: 'roughness', label: 'Roughness', kind: 'range', min: 0.04, max: 1, step: 0.02 },
        { key: 'metallic', label: 'Metallic', kind: 'range', min: 0, max: 1, step: 0.02 },
        { key: 'emissive', label: 'Emissive', kind: 'color' },
        { key: 'normalStrength', label: 'Normal Str', kind: 'range', min: 0, max: 4, step: 0.1 },
      ],
    },
  };

  // Aliases so older graphNode kinds work seamlessly
  const KIND_ALIAS = {
    UVTransform: 'FBMNoise',
    CurvatureMask: 'Levels',
    PBRBlend: 'Blend',
    Noise: 'FBMNoise',
    PBR: 'OutputPBR',
    Color: 'SolidColor',
  };
  const resolveKind = (k) => (NODE_DEFS[k] ? k : KIND_ALIAS[k] || 'FBMNoise');

  // ---------------------------------------------------------------- Noise & Pattern Kernels
  function hash2(ix, iy, seed) {
    let n = (ix * 374761393 + iy * 668265263 + seed * 1442695041) | 0;
    n = Math.imul(n ^ (n >>> 13), 1274126177);
    return ((n ^ (n >>> 16)) >>> 0) / 4294967295;
  }

  function wrapInt(i, period) {
    const p = Math.max(1, period | 0);
    return ((i % p) + p) % p;
  }

  // Tileable value noise so textures wrap seamlessly!
  function tileNoise(x, y, period, seed) {
    const p = Math.max(1, Math.round(period));
    const ix = Math.floor(x), iy = Math.floor(y);
    const fx = x - ix, fy = y - iy;
    const ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    const x0 = wrapInt(ix, p), x1 = wrapInt(ix + 1, p);
    const y0 = wrapInt(iy, p), y1 = wrapInt(iy + 1, p);
    const a = hash2(x0, y0, seed), b = hash2(x1, y0, seed);
    const c = hash2(x0, y1, seed), d = hash2(x1, y1, seed);
    return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
  }

  function fbmTile(u, v, scale, octaves, gain, seed) {
    let sum = 0, amp = 0.5, norm = 0;
    let freq = Math.max(1, Math.round(scale));
    const oct = clamp(Math.round(octaves || 4), 1, 6);
    const g = clamp(Number(gain ?? 0.5), 0.15, 0.9);
    for (let o = 0; o < oct; o++) {
      sum += tileNoise(u * freq, v * freq, freq, (seed | 0) + o * 31) * amp;
      norm += amp;
      amp *= g;
      freq *= 2;
    }
    return sum / (norm || 1);
  }

  function voronoiTile(u, v, scale, seed, invert) {
    const p = Math.max(1, Math.round(scale));
    const x = u * p, y = v * p;
    const ix = Math.floor(x), iy = Math.floor(y);
    let minD = 9;
    for (let oy = -1; oy <= 1; oy++) {
      for (let ox = -1; ox <= 1; ox++) {
        const cx = wrapInt(ix + ox, p), cy = wrapInt(iy + oy, p);
        const px = ix + ox + hash2(cx, cy, seed | 0);
        const py = iy + oy + hash2(cx, cy, (seed | 0) + 59);
        const d = Math.hypot(x - px, y - py);
        if (d < minD) minD = d;
      }
    }
    const val = clamp(1.0 - minD * 1.12, 0, 1);
    return invert ? 1.0 - val : val;
  }

  function brickPattern(u, v, scaleX, scaleY, mortar, seed) {
    const cols = Math.max(1, Math.round(scaleX || 4));
    const rows = Math.max(1, Math.round(scaleY || 4));
    const fy = v * rows;
    const r = Math.floor(fy);
    const fx = u * cols + ((r & 1) ? 0.5 : 0.0);
    const bx = fx - Math.floor(fx);
    const by = fy - r;
    const m = clamp(Number(mortar ?? 0.08), 0.01, 0.3);
    if (bx < m || bx > 1 - m || by < m * 1.2 || by > 1 - m * 1.2) return 0.08;
    const variation = hash2(wrapInt(Math.floor(fx), cols), wrapInt(r, rows), seed | 0);
    const edge = smoothstep(m, m + 0.06, bx) * smoothstep(m, m + 0.06, 1 - bx) *
                 smoothstep(m * 1.2, m * 1.2 + 0.06, by) * smoothstep(m * 1.2, m * 1.2 + 0.06, 1 - by);
    return clamp((0.68 + 0.28 * variation) * (0.65 + 0.35 * edge), 0, 1);
  }

  // Full 32 TextureCraft blend modes (matches C++ MaterialGraphEngine.h).
  const BLEND_MODES = [
    'normal', 'dissolve', 'darken', 'multiply', 'color_burn', 'linear_burn',
    'darker_color', 'lighten', 'screen', 'color_dodge', 'linear_dodge', 'add',
    'lighter_color', 'overlay', 'soft_light', 'hard_light', 'vivid_light',
    'linear_light', 'pin_light', 'hard_mix', 'difference', 'exclusion',
    'subtract', 'divide', 'hue', 'saturation', 'color', 'luminosity',
    'min', 'max', 'height_blend', 'normal_detail',
  ];

  const lumRgb = (r, g, b) => 0.3 * r + 0.59 * g + 0.11 * b;
  const satRgb = (r, g, b) => Math.max(r, g, b) - Math.min(r, g, b);
  function setLumRgb(r, g, b, l) {
    const d = l - lumRgb(r, g, b);
    r += d; g += d; b += d;
    const lum = lumRgb(r, g, b);
    const mn = Math.min(r, g, b), mx = Math.max(r, g, b);
    if (mn < 0 && lum > mn) {
      const s = lum / (lum - mn);
      r = lum + (r - lum) * s; g = lum + (g - lum) * s; b = lum + (b - lum) * s;
    }
    if (mx > 1 && mx > lum) {
      const s = (1 - lum) / (mx - lum);
      r = lum + (r - lum) * s; g = lum + (g - lum) * s; b = lum + (b - lum) * s;
    }
    return [clamp(r, 0, 1), clamp(g, 0, 1), clamp(b, 0, 1)];
  }
  function setSatRgb(r, g, b, s) {
    const c = [r, g, b];
    const idx = [0, 1, 2].sort((a, b1) => c[a] - c[b1]);
    if (c[idx[2]] > c[idx[0]]) {
      c[idx[1]] = ((c[idx[1]] - c[idx[0]]) * s) / (c[idx[2]] - c[idx[0]]);
      c[idx[2]] = s;
    } else {
      c[idx[1]] = 0; c[idx[2]] = 0;
    }
    c[idx[0]] = 0;
    return c;
  }
  function shiftHslRgb(r, g, b, hueShift, satScale, lightShift) {
    const mx = Math.max(r, g, b), mn = Math.min(r, g, b);
    let h = 0, s = 0, l = (mx + mn) * 0.5;
    const d = mx - mn;
    if (d > 1e-6) {
      s = l > 0.5 ? d / (2 - mx - mn) : d / (mx + mn);
      if (mx === r) h = (g - b) / d + (g < b ? 6 : 0);
      else if (mx === g) h = (b - r) / d + 2;
      else h = (r - g) / d + 4;
      h /= 6;
    }
    h = h + hueShift;
    h = h - Math.floor(h);
    s = clamp(s * satScale, 0, 1);
    l = clamp(l + lightShift, 0, 1);
    if (s <= 1e-6) return [l, l, l];
    const q = l < 0.5 ? l * (1 + s) : l + s - l * s;
    const p = 2 * l - q;
    const hue2rgb = (t) => {
      if (t < 0) t += 1;
      if (t > 1) t -= 1;
      if (t < 1 / 6) return p + (q - p) * 6 * t;
      if (t < 0.5) return q;
      if (t < 2 / 3) return p + (q - p) * (2 / 3 - t) * 6;
      return p;
    };
    return [clamp(hue2rgb(h + 1 / 3), 0, 1), clamp(hue2rgb(h), 0, 1), clamp(hue2rgb(h - 1 / 3), 0, 1)];
  }

  function blendCh(mode, a, b) {
    switch (mode) {
      case 'darken':
      case 'min': return Math.min(a, b);
      case 'multiply': return a * b;
      case 'color_burn': return b <= 1e-4 ? 0 : clamp(1 - (1 - a) / b, 0, 1);
      case 'linear_burn': return clamp(a + b - 1, 0, 1);
      case 'lighten':
      case 'max': return Math.max(a, b);
      case 'screen': return 1 - (1 - a) * (1 - b);
      case 'color_dodge': return b >= 0.9999 ? 1 : clamp(a / (1 - b), 0, 1);
      case 'linear_dodge':
      case 'add': return clamp(a + b, 0, 1);
      case 'overlay': return a < 0.5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b);
      case 'soft_light': {
        const aa = clamp(a, 0, 1), bb = clamp(b, 0, 1);
        if (bb <= 0.5) return aa - (1 - 2 * bb) * aa * (1 - aa);
        const d = aa <= 0.25 ? ((16 * aa - 12) * aa + 4) * aa : Math.sqrt(aa);
        return aa + (2 * bb - 1) * (d - aa);
      }
      case 'hard_light': return b < 0.5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b);
      case 'vivid_light':
        if (b < 0.5) return b * 2 <= 1e-4 ? 0 : clamp(1 - (1 - a) / (2 * b), 0, 1);
        return 2 * (b - 0.5) >= 0.9999 ? 1 : clamp(a / (1 - 2 * (b - 0.5)), 0, 1);
      case 'linear_light': return clamp(a + 2 * b - 1, 0, 1);
      case 'pin_light': return b < 0.5 ? Math.min(a, 2 * b) : Math.max(a, 2 * b - 1);
      case 'hard_mix': return a + b >= 1 ? 1 : 0;
      case 'difference': return Math.abs(a - b);
      case 'exclusion': return a + b - 2 * a * b;
      case 'subtract': return clamp(a - b, 0, 1);
      case 'divide': return b <= 1e-4 ? 1 : clamp(a / b, 0, 1);
      case 'normal':
      case 'dissolve':
      case 'height_blend':
      default: return b;
    }
  }

  function blendRgb32(mode, ar, ag, ab, br, bg, bb, alpha, pixHash) {
    if (alpha <= 1e-4) return [ar, ag, ab];
    if (mode === 'dissolve') {
      const h = ((pixHash * 2654435761) >>> 16) / 65535;
      return h <= alpha ? [br, bg, bb] : [ar, ag, ab];
    }
    let rr, rg, rb;
    if (mode === 'darker_color') {
      [rr, rg, rb] = lumRgb(br, bg, bb) < lumRgb(ar, ag, ab) ? [br, bg, bb] : [ar, ag, ab];
    } else if (mode === 'lighter_color') {
      [rr, rg, rb] = lumRgb(br, bg, bb) > lumRgb(ar, ag, ab) ? [br, bg, bb] : [ar, ag, ab];
    } else if (mode === 'hue') {
      const s = setSatRgb(br, bg, bb, satRgb(ar, ag, ab));
      [rr, rg, rb] = setLumRgb(s[0], s[1], s[2], lumRgb(ar, ag, ab));
    } else if (mode === 'saturation') {
      const s = setSatRgb(ar, ag, ab, satRgb(br, bg, bb));
      [rr, rg, rb] = setLumRgb(s[0], s[1], s[2], lumRgb(ar, ag, ab));
    } else if (mode === 'color') {
      [rr, rg, rb] = setLumRgb(br, bg, bb, lumRgb(ar, ag, ab));
    } else if (mode === 'luminosity') {
      [rr, rg, rb] = setLumRgb(ar, ag, ab, lumRgb(br, bg, bb));
    } else if (mode === 'normal_detail') {
      const tx = ar * 2 - 1, ty = ag * 2 - 1, tz = ab * 2;
      const ux = br * -2 + 1, uy = bg * -2 + 1, uz = bb * 2 - 1;
      const d = tx * ux + ty * uy + tz * uz;
      const tzs = Math.max(1e-4, tz);
      const rx = (tx * d) / tzs - ux, ry = (ty * d) / tzs - uy, rz = (tz * d) / tzs - uz;
      const len = Math.hypot(rx, ry, rz) || 1;
      rr = clamp((rx / len) * 0.5 + 0.5, 0, 1);
      rg = clamp((ry / len) * 0.5 + 0.5, 0, 1);
      rb = clamp((rz / len) * 0.5 + 0.5, 0, 1);
    } else {
      rr = blendCh(mode, ar, br);
      rg = blendCh(mode, ag, bg);
      rb = blendCh(mode, ab, bb);
    }
    return [lerp(ar, rr, alpha), lerp(ag, rg, alpha), lerp(ab, rb, alpha)];
  }

  // Content-addressed LRU cache across graph evaluations (mirrors MaterialCraft eval cache)
  const persistentCache = new Map();
  const MAX_CACHE_ENTRIES = 64;
  function hashStr(s) {
    let h = 2166136261 >>> 0;
    for (let i = 0; i < s.length; i++) {
      h ^= s.charCodeAt(i);
      h = Math.imul(h, 16777619) >>> 0;
    }
    return h.toString(16);
  }
  function clearCache() { persistentCache.clear(); }

  // ---------------------------------------------------------------- Presets
  const GRAPH_PRESETS = {
    mossy_brick: {
      label: 'Mossy Brick',
      nodes: [
        { id: 'brick', kind: 'Brick', title: 'Brick Wall', x: 24, y: 26, params: { scaleX: 4, scaleY: 6, mortar: 0.08, seed: 7 } },
        { id: 'moss_noise', kind: 'FBMNoise', title: 'Moss Mask', x: 24, y: 186, params: { scale: 4, octaves: 4, gain: 0.55, seed: 23 } },
        { id: 'brick_col', kind: 'ColorRamp', title: 'Clay Colors', x: 220, y: 26, params: { colorA: [0.34, 0.31, 0.28], colorB: [0.64, 0.28, 0.19], posA: 0.18, posB: 0.78 } },
        { id: 'moss_col', kind: 'ColorRamp', title: 'Moss Color', x: 220, y: 186, params: { colorA: [0.16, 0.30, 0.12], colorB: [0.32, 0.56, 0.20], posA: 0.2, posB: 0.85 } },
        { id: 'moss_lvl', kind: 'Levels', title: 'Moss Cut', x: 220, y: 340, params: { low: 0.42, high: 0.72, gamma: 1.0 } },
        { id: 'mix', kind: 'Blend', title: 'Brick + Moss', x: 430, y: 110, params: { mode: 'normal', opacity: 0.85 } },
        { id: 'rough_lvl', kind: 'Levels', title: 'Roughness', x: 430, y: 270, params: { low: 0.0, high: 1.0, gamma: 0.65 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 640, y: 140, params: { albedo: [0.6, 0.3, 0.2], roughness: 0.82, metallic: 0.0, normalStrength: 2.2 } },
      ],
      wires: [
        { from: 'brick', out: 'out', to: 'brick_col', in: 'in' },
        { from: 'moss_noise', out: 'out', to: 'moss_col', in: 'in' },
        { from: 'moss_noise', out: 'out', to: 'moss_lvl', in: 'in' },
        { from: 'brick_col', out: 'out', to: 'mix', in: 'a' },
        { from: 'moss_col', out: 'out', to: 'mix', in: 'b' },
        { from: 'moss_lvl', out: 'out', to: 'mix', in: 'mask' },
        { from: 'mix', out: 'out', to: 'out', in: 'albedo' },
        { from: 'brick', out: 'out', to: 'out', in: 'height' },
        { from: 'brick', out: 'out', to: 'out', in: 'ao' },
        { from: 'rough_lvl', out: 'out', to: 'out', in: 'roughness' },
        { from: 'moss_noise', out: 'out', to: 'rough_lvl', in: 'in' },
      ],
    },
    brushed_steel: {
      label: 'Brushed Steel',
      nodes: [
        { id: 'brush', kind: 'Stripes', title: 'Brushed Lines', x: 24, y: 30, params: { scale: 20, warp: 0.35, angle: 0, seed: 33 } },
        { id: 'grunge', kind: 'Grunge', title: 'Micro Wear', x: 24, y: 190, params: { scale: 6, roughness: 0.7, seed: 77 } },
        { id: 'steel_col', kind: 'ColorRamp', title: 'Alloy Tint', x: 225, y: 30, params: { colorA: [0.58, 0.62, 0.68], colorB: [0.86, 0.89, 0.94], posA: 0.15, posB: 0.85 } },
        { id: 'sc_col', kind: 'ColorRamp', title: 'Patina Tint', x: 225, y: 190, params: { colorA: [0.32, 0.34, 0.38], colorB: [0.76, 0.79, 0.84], posA: 0.2, posB: 0.8 } },
        { id: 'mix', kind: 'Blend', title: 'Steel Mix', x: 430, y: 100, params: { mode: 'overlay', opacity: 0.55 } },
        { id: 'r_lvl', kind: 'Levels', title: 'Polish Map', x: 430, y: 260, params: { low: 0.16, high: 0.42, gamma: 1.0 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 640, y: 130, params: { albedo: [0.78, 0.81, 0.86], roughness: 0.26, metallic: 0.96, normalStrength: 0.9 } },
      ],
      wires: [
        { from: 'brush', out: 'out', to: 'steel_col', in: 'in' },
        { from: 'grunge', out: 'out', to: 'sc_col', in: 'in' },
        { from: 'steel_col', out: 'out', to: 'mix', in: 'a' },
        { from: 'sc_col', out: 'out', to: 'mix', in: 'b' },
        { from: 'grunge', out: 'out', to: 'mix', in: 'mask' },
        { from: 'grunge', out: 'out', to: 'r_lvl', in: 'in' },
        { from: 'mix', out: 'out', to: 'out', in: 'albedo' },
        { from: 'r_lvl', out: 'out', to: 'out', in: 'roughness' },
        { from: 'brush', out: 'out', to: 'out', in: 'height' },
      ],
    },
    volcanic_rock: {
      label: 'Lava Rock',
      nodes: [
        { id: 'cells', kind: 'Voronoi', title: 'Basalt Cracks', x: 24, y: 26, params: { scale: 6, seed: 19, invert: false } },
        { id: 'noise', kind: 'FBMNoise', title: 'Rock Grain', x: 24, y: 204, params: { scale: 5, octaves: 4, gain: 0.6, seed: 11 } },
        { id: 'ramp', kind: 'ColorRamp', title: 'Basalt + Lava', x: 230, y: 26, params: { colorA: [0.98, 0.34, 0.04], colorB: [0.15, 0.14, 0.16], posA: 0.14, posB: 0.36 } },
        { id: 'glow', kind: 'ColorRamp', title: 'Magma Emissive', x: 230, y: 204, params: { colorA: [1.0, 0.42, 0.05], colorB: [0.0, 0.0, 0.0], posA: 0.08, posB: 0.28 } },
        { id: 'inv', kind: 'Invert', title: 'Rough Invert', x: 435, y: 26, params: { amount: 0.85 } },
        { id: 'math', kind: 'Math', title: 'Crack Blend', x: 435, y: 204, params: { op: 'multiply', valueB: 1.0 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 645, y: 110, params: { albedo: [0.20, 0.18, 0.20], roughness: 0.86, metallic: 0.05, normalStrength: 2.6 } },
      ],
      wires: [
        { from: 'cells', out: 'out', to: 'ramp', in: 'in' },
        { from: 'cells', out: 'out', to: 'glow', in: 'in' },
        { from: 'cells', out: 'out', to: 'math', in: 'a' },
        { from: 'noise', out: 'out', to: 'math', in: 'b' },
        { from: 'cells', out: 'out', to: 'inv', in: 'in' },
        { from: 'ramp', out: 'out', to: 'out', in: 'albedo' },
        { from: 'glow', out: 'out', to: 'out', in: 'emissive' },
        { from: 'math', out: 'out', to: 'out', in: 'height' },
        { from: 'inv', out: 'out', to: 'out', in: 'roughness' },
        { from: 'cells', out: 'out', to: 'out', in: 'ao' },
      ],
    },
    aged_wood: {
      label: 'Aged Wood',
      nodes: [
        { id: 'wood', kind: 'Wood', title: 'Timber Grain', x: 24, y: 40, params: { scale: 3, rings: 7, wobble: 2.2, seed: 12 } },
        { id: 'col', kind: 'ColorRamp', title: 'Oak Colors', x: 240, y: 40, params: { colorA: [0.26, 0.15, 0.08], colorB: [0.58, 0.37, 0.20], posA: 0.12, posB: 0.88 } },
        { id: 'lvl', kind: 'Levels', title: 'Grain Depth', x: 240, y: 200, params: { low: 0.18, high: 0.84, gamma: 1.0 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 480, y: 110, params: { albedo: [0.46, 0.28, 0.15], roughness: 0.72, metallic: 0.0, normalStrength: 1.7 } },
      ],
      wires: [
        { from: 'wood', out: 'out', to: 'col', in: 'in' },
        { from: 'wood', out: 'out', to: 'lvl', in: 'in' },
        { from: 'col', out: 'out', to: 'out', in: 'albedo' },
        { from: 'lvl', out: 'out', to: 'out', in: 'height' },
      ],
    },
    painted_metal: {
      label: 'Scifi Panel',
      nodes: [
        { id: 'panel', kind: 'Brick', title: 'Plate Grid', x: 24, y: 30, params: { scaleX: 2, scaleY: 2, mortar: 0.05, seed: 4 } },
        { id: 'wear', kind: 'Grunge', title: 'Edge Wear', x: 24, y: 190, params: { scale: 7, roughness: 0.7, seed: 91 } },
        { id: 'coat', kind: 'SolidColor', title: 'Cobalt Paint', x: 220, y: 30, params: { color: [0.18, 0.44, 0.68] } },
        { id: 'bare', kind: 'SolidColor', title: 'Bare Steel', x: 220, y: 150, params: { color: [0.76, 0.79, 0.84] } },
        { id: 'wmask', kind: 'Levels', title: 'Wear Mask', x: 220, y: 270, params: { low: 0.56, high: 0.74, gamma: 1.0 } },
        { id: 'mix', kind: 'Blend', title: 'Paint + Alloy', x: 430, y: 100, params: { mode: 'normal', opacity: 0.9 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 640, y: 130, params: { albedo: [0.22, 0.50, 0.74], roughness: 0.36, metallic: 0.55, normalStrength: 2.0 } },
      ],
      wires: [
        { from: 'wear', out: 'out', to: 'wmask', in: 'in' },
        { from: 'coat', out: 'out', to: 'mix', in: 'a' },
        { from: 'bare', out: 'out', to: 'mix', in: 'b' },
        { from: 'wmask', out: 'out', to: 'mix', in: 'mask' },
        { from: 'mix', out: 'out', to: 'out', in: 'albedo' },
        { from: 'panel', out: 'out', to: 'out', in: 'height' },
        { from: 'wmask', out: 'out', to: 'out', in: 'metallic' },
        { from: 'panel', out: 'out', to: 'out', in: 'ao' },
      ],
    },
    clean_pbr: {
      label: 'PBR Material',
      nodes: [
        { id: 'noise', kind: 'FBMNoise', title: 'Base Noise', x: 24, y: 60, params: { scale: 4, octaves: 4, gain: 0.5, seed: 42 } },
        { id: 'ramp', kind: 'ColorRamp', title: 'Surface Tint', x: 230, y: 60, params: { colorA: [0.42, 0.52, 0.68], colorB: [0.68, 0.76, 0.88], posA: 0.15, posB: 0.85 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 450, y: 80, params: { albedo: [0.56, 0.66, 0.80], roughness: 0.42, metallic: 0.12, normalStrength: 1.4 } },
      ],
      wires: [
        { from: 'noise', out: 'out', to: 'ramp', in: 'in' },
        { from: 'ramp', out: 'out', to: 'out', in: 'albedo' },
        { from: 'noise', out: 'out', to: 'out', in: 'height' },
      ],
    },
    empty: {
      label: 'Empty',
      nodes: [
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 340, y: 120, params: { albedo: [0.76, 0.78, 0.82], roughness: 0.5, metallic: 0.0, normalStrength: 1.0 } },
      ],
      wires: [],
    },
    stone_tiles: {
      label: 'Stone Tiles',
      nodes: [
        { id: 'grid', kind: 'Brick', title: 'Tile Layout', x: 24, y: 26, params: { scaleX: 3, scaleY: 3, mortar: 0.06, seed: 14 } },
        { id: 'wear', kind: 'EdgeDamage', title: 'Tile Chipping', x: 230, y: 26, params: { width: 1.8, wear: 0.65, contrast: 0.6 } },
        { id: 'grain', kind: 'Grunge', title: 'Stone Pores', x: 24, y: 204, params: { scale: 7, roughness: 0.75, seed: 31 } },
        { id: 'mixh', kind: 'Math', title: 'Height Detail', x: 230, y: 204, params: { op: 'multiply', valueB: 0.85 } },
        { id: 'col', kind: 'ColorRamp', title: 'Limestone', x: 435, y: 26, params: { colorA: [0.24, 0.23, 0.21], colorB: [0.66, 0.63, 0.56], posA: 0.14, posB: 0.84 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 645, y: 110, params: { albedo: [0.55, 0.52, 0.46], roughness: 0.78, metallic: 0.0, normalStrength: 2.3 } },
      ],
      wires: [
        { from: 'grid', out: 'out', to: 'wear', in: 'in' },
        { from: 'grid', out: 'out', to: 'mixh', in: 'a' },
        { from: 'grain', out: 'out', to: 'mixh', in: 'b' },
        { from: 'mixh', out: 'out', to: 'col', in: 'in' },
        { from: 'col', out: 'out', to: 'out', in: 'albedo' },
        { from: 'mixh', out: 'out', to: 'out', in: 'height' },
        { from: 'wear', out: 'out', to: 'out', in: 'ao' },
      ],
    },
    rusty_metal: {
      label: 'Rusty Metal',
      nodes: [
        { id: 'noise', kind: 'FBMNoise', title: 'Corrosion Mask', x: 24, y: 30, params: { scale: 5, octaves: 5, gain: 0.6, seed: 55 } },
        { id: 'scan', kind: 'HistogramScan', title: 'Rust Cut', x: 230, y: 30, params: { position: 0.52, contrast: 0.68 } },
        { id: 'metal', kind: 'SolidColor', title: 'Clean Steel', x: 24, y: 204, params: { color: [0.62, 0.66, 0.72] } },
        { id: 'rust', kind: 'ColorRamp', title: 'Iron Oxide', x: 230, y: 204, params: { colorA: [0.24, 0.11, 0.06], colorB: [0.68, 0.28, 0.10], posA: 0.2, posB: 0.85 } },
        { id: 'mix', kind: 'Blend', title: 'Rust Overlay', x: 435, y: 80, params: { mode: 'normal', opacity: 0.95 } },
        { id: 'met_inv', kind: 'Invert', title: 'Metal Mask', x: 435, y: 260, params: { amount: 0.95 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 645, y: 120, params: { albedo: [0.5, 0.4, 0.3], roughness: 0.62, metallic: 0.85, normalStrength: 1.8 } },
      ],
      wires: [
        { from: 'noise', out: 'out', to: 'scan', in: 'in' },
        { from: 'noise', out: 'out', to: 'rust', in: 'in' },
        { from: 'metal', out: 'out', to: 'mix', in: 'a' },
        { from: 'rust', out: 'out', to: 'mix', in: 'b' },
        { from: 'scan', out: 'out', to: 'mix', in: 'mask' },
        { from: 'scan', out: 'out', to: 'met_inv', in: 'in' },
        { from: 'mix', out: 'out', to: 'out', in: 'albedo' },
        { from: 'met_inv', out: 'out', to: 'out', in: 'metallic' },
        { from: 'scan', out: 'out', to: 'out', in: 'roughness' },
        { from: 'noise', out: 'out', to: 'out', in: 'height' },
      ],
    },
    polished_marble: {
      label: 'Polished Marble',
      nodes: [
        { id: 'veins', kind: 'Stripes', title: 'Mineral Veins', x: 24, y: 30, params: { scale: 3, warp: 1.4, angle: 28, seed: 84 } },
        { id: 'turb', kind: 'FBMNoise', title: 'Cloud Warp', x: 24, y: 204, params: { scale: 4, octaves: 4, gain: 0.55, seed: 12 } },
        { id: 'warp', kind: 'Warp', title: 'Marble Veins', x: 230, y: 80, params: { intensity: 0.22 } },
        { id: 'ramp', kind: 'ColorRamp', title: 'Carrara Color', x: 435, y: 80, params: { colorA: [0.36, 0.38, 0.42], colorB: [0.93, 0.93, 0.91], posA: 0.16, posB: 0.72 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 645, y: 100, params: { albedo: [0.88, 0.88, 0.86], roughness: 0.14, metallic: 0.0, normalStrength: 0.4 } },
      ],
      wires: [
        { from: 'veins', out: 'out', to: 'warp', in: 'in' },
        { from: 'turb', out: 'out', to: 'warp', in: 'warp' },
        { from: 'warp', out: 'out', to: 'ramp', in: 'in' },
        { from: 'ramp', out: 'out', to: 'out', in: 'albedo' },
        { from: 'warp', out: 'out', to: 'out', in: 'height' },
      ],
    },
    wicker_weave: {
      label: 'Wicker Weave',
      nodes: [
        { id: 'h_str', kind: 'Stripes', title: 'Weft Strands', x: 24, y: 26, params: { scale: 8, warp: 0.12, angle: 0, seed: 3 } },
        { id: 'v_str', kind: 'Stripes', title: 'Warp Strands', x: 24, y: 204, params: { scale: 8, warp: 0.12, angle: 90, seed: 9 } },
        { id: 'chk', kind: 'Checker', title: 'Over-Under', x: 230, y: 204, params: { scale: 8, contrast: 1.0 } },
        { id: 'hb', kind: 'HeightBlend', title: 'Weave Interlace', x: 230, y: 26, params: { offset: 0.0, contrast: 0.35 } },
        { id: 'col', kind: 'ColorRamp', title: 'Rattan Dye', x: 435, y: 40, params: { colorA: [0.34, 0.22, 0.11], colorB: [0.76, 0.56, 0.29], posA: 0.15, posB: 0.88 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 645, y: 90, params: { albedo: [0.64, 0.45, 0.22], roughness: 0.64, metallic: 0.0, normalStrength: 2.0 } },
      ],
      wires: [
        { from: 'h_str', out: 'out', to: 'hb', in: 'a' },
        { from: 'v_str', out: 'out', to: 'hb', in: 'b' },
        { from: 'chk', out: 'out', to: 'hb', in: 'mask' },
        { from: 'hb', out: 'out', to: 'col', in: 'in' },
        { from: 'col', out: 'out', to: 'out', in: 'albedo' },
        { from: 'hb', out: 'out', to: 'out', in: 'height' },
        { from: 'hb', out: 'out', to: 'out', in: 'ao' },
      ],
    },
    woven_fabric: {
      label: 'Woven Fabric',
      nodes: [
        { id: 'chk', kind: 'Checker', title: 'Thread Weave', x: 24, y: 30, params: { scale: 16, contrast: 0.72 } },
        { id: 'fuzz', kind: 'FBMNoise', title: 'Micro Fiber', x: 24, y: 204, params: { scale: 8, octaves: 3, gain: 0.5, seed: 61 } },
        { id: 'mixh', kind: 'Math', title: 'Cloth Relief', x: 230, y: 80, params: { op: 'multiply', valueB: 0.9 } },
        { id: 'col', kind: 'ColorRamp', title: 'Denim Blue', x: 435, y: 80, params: { colorA: [0.16, 0.26, 0.44], colorB: [0.36, 0.52, 0.74], posA: 0.2, posB: 0.85 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 645, y: 100, params: { albedo: [0.24, 0.36, 0.56], roughness: 0.86, metallic: 0.0, normalStrength: 1.4 } },
      ],
      wires: [
        { from: 'chk', out: 'out', to: 'mixh', in: 'a' },
        { from: 'fuzz', out: 'out', to: 'mixh', in: 'b' },
        { from: 'mixh', out: 'out', to: 'col', in: 'in' },
        { from: 'col', out: 'out', to: 'out', in: 'albedo' },
        { from: 'mixh', out: 'out', to: 'out', in: 'height' },
      ],
    },
    mossy_ground: {
      label: 'Mossy Ground',
      nodes: [
        { id: 'soil', kind: 'Grunge', title: 'Forest Floor', x: 24, y: 26, params: { scale: 6, roughness: 0.8, seed: 29 } },
        { id: 'moss', kind: 'FBMNoise', title: 'Moss Patches', x: 24, y: 204, params: { scale: 4, octaves: 5, gain: 0.6, seed: 47 } },
        { id: 'soil_c', kind: 'ColorRamp', title: 'Loam Color', x: 230, y: 26, params: { colorA: [0.15, 0.11, 0.08], colorB: [0.34, 0.25, 0.16], posA: 0.2, posB: 0.85 } },
        { id: 'moss_c', kind: 'ColorRamp', title: 'Moss Green', x: 230, y: 204, params: { colorA: [0.14, 0.26, 0.10], colorB: [0.34, 0.56, 0.20], posA: 0.25, posB: 0.82 } },
        { id: 'blend', kind: 'Blend', title: 'Moss + Loam', x: 435, y: 80, params: { mode: 'normal', opacity: 0.9 } },
        { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 645, y: 110, params: { albedo: [0.24, 0.34, 0.15], roughness: 0.88, metallic: 0.0, normalStrength: 2.1 } },
      ],
      wires: [
        { from: 'soil', out: 'out', to: 'soil_c', in: 'in' },
        { from: 'moss', out: 'out', to: 'moss_c', in: 'in' },
        { from: 'soil_c', out: 'out', to: 'blend', in: 'a' },
        { from: 'moss_c', out: 'out', to: 'blend', in: 'b' },
        { from: 'moss', out: 'out', to: 'blend', in: 'mask' },
        { from: 'blend', out: 'out', to: 'out', in: 'albedo' },
        { from: 'soil', out: 'out', to: 'out', in: 'height' },
        { from: 'soil', out: 'out', to: 'out', in: 'ao' },
      ],
    },
  };

  function createGraph(preset = 'clean_pbr') {
    const p = GRAPH_PRESETS[preset] || GRAPH_PRESETS.clean_pbr;
    return deepClone({ nodes: p.nodes, wires: p.wires });
  }

  function normalizeGraph(graph) {
    const rawNodes = (graph && Array.isArray(graph.nodes) && graph.nodes.length) ? graph.nodes : createGraph('clean_pbr').nodes;
    const rawWires = (graph && Array.isArray(graph.wires)) ? graph.wires : [];
    const nodes = rawNodes.map((n, i) => {
      const kind = resolveKind(n.kind || n.type);
      const def = NODE_DEFS[kind];
      return {
        id: String(n.id || ('n_' + i)),
        kind,
        title: n.title || def.title,
        x: Number.isFinite(Number(n.x)) ? Number(n.x) : 30 + (i % 3) * 190,
        y: Number.isFinite(Number(n.y)) ? Number(n.y) : 30 + Math.floor(i / 3) * 150,
        params: Object.assign(deepClone(def.defaults), n.params ? deepClone(n.params) : {}),
      };
    });
    if (!nodes.some((n) => n.kind === 'OutputPBR')) {
      nodes.push({ id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 520, y: 120, params: deepClone(NODE_DEFS.OutputPBR.defaults) });
    }
    const idSet = new Set(nodes.map((n) => n.id));
    const wires = rawWires.filter((w) => w && idSet.has(w.from) && idSet.has(w.to) && w.from !== w.to)
      .map((w) => ({ from: String(w.from), out: String(w.out || 'out'), to: String(w.to), in: String(w.in || 'in') }));
    return { nodes, wires };
  }

  // Detect cycle before adding wire from -> to
  function wouldCreateCycle(wires, fromId, toId) {
    if (fromId === toId) return true;
    const visited = new Set();
    const stack = [toId];
    while (stack.length) {
      const cur = stack.pop();
      if (cur === fromId) return true;
      if (visited.has(cur)) continue;
      visited.add(cur);
      for (const w of wires) if (w.from === cur) stack.push(w.to);
    }
    return false;
  }

  function addNode(graph, kind, x, y) {
    const k = resolveKind(kind);
    const def = NODE_DEFS[k];
    const id = 'n_' + k.toLowerCase() + '_' + Math.random().toString(36).slice(2, 7);
    const node = {
      id,
      kind: k,
      title: def.title,
      x: Math.round(Number(x) || 60),
      y: Math.round(Number(y) || 60),
      params: deepClone(def.defaults),
    };
    graph.nodes.push(node);
    return node;
  }

  function removeNode(graph, nodeId) {
    const n = graph.nodes.find((x) => x.id === nodeId);
    if (!n || n.kind === 'OutputPBR') return false;
    graph.nodes = graph.nodes.filter((x) => x.id !== nodeId);
    graph.wires = graph.wires.filter((w) => w.from !== nodeId && w.to !== nodeId);
    return true;
  }

  function connectWire(graph, fromId, outPin, toId, inPin) {
    if (wouldCreateCycle(graph.wires, fromId, toId)) return { ok: false, error: 'Connection would create a cycle' };
    // Each input accepts one wire: replace any existing wire into (toId, inPin)
    graph.wires = graph.wires.filter((w) => !(w.to === toId && w.in === inPin));
    graph.wires.push({ from: fromId, out: outPin || 'out', to: toId, in: inPin || 'in' });
    return { ok: true };
  }

  function disconnectWire(graph, toId, inPin) {
    const before = graph.wires.length;
    graph.wires = graph.wires.filter((w) => !(w.to === toId && w.in === inPin));
    return graph.wires.length !== before;
  }

  // ---------------------------------------------------------------- Evaluator
  // Evaluates a single node into a Float32Array of RGBA (len = W*H*4), cached per pass.
  function evaluateGraph(rawGraph, size = 128, opts = {}) {
    const g = normalizeGraph(rawGraph);
    const W = Math.max(8, size | 0), H = W;
    const total = W * H;
    const nodeMap = new Map(g.nodes.map((n) => [n.id, n]));
    const inWire = new Map(); // `${to}:${in}` -> wire
    for (const w of g.wires) inWire.set(w.to + ':' + w.in, w);

    const cache = new Map();
    const passHash = new Map();
    const visiting = new Set();
    let cacheHits = 0;
    let nodesCooked = 0;

    const makeBuf = () => new Float32Array(total * 4);
    const sampleBilinear = (src, u, v, ch) => {
      u = u - Math.floor(u);
      v = v - Math.floor(v);
      const fx = u * W - 0.5, fy = v * H - 0.5;
      const x0 = Math.floor(fx), y0 = Math.floor(fy);
      const tx = fx - x0, ty = fy - y0;
      const at = (x, y) => src[(wrapInt(y, H) * W + wrapInt(x, W)) * 4 + ch];
      return lerp(lerp(at(x0, y0), at(x0 + 1, y0), tx), lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), tx), ty);
    };

    function evalNode(nodeId) {
      if (cache.has(nodeId)) return cache.get(nodeId);
      const n = nodeMap.get(nodeId);
      if (!n || visiting.has(nodeId)) return makeBuf();
      visiting.add(nodeId);
      const p = n.params || {};

      const inputs = {};
      const inHashes = [];
      for (const w of g.wires) {
        if (w.to === nodeId) {
          inputs[w.in] = evalNode(w.from);
          inHashes.push(w.in + '=' + (passHash.get(w.from) || '0'));
        }
      }
      inHashes.sort();
      const hKey = hashStr(n.kind + '|' + W + '|' + JSON.stringify(p) + '|' + inHashes.join(','));
      if (persistentCache.has(hKey)) {
        cacheHits++;
        const hit = persistentCache.get(hKey);
        cache.set(nodeId, hit);
        passHash.set(nodeId, hKey);
        visiting.delete(nodeId);
        return hit;
      }
      nodesCooked++;
      const buf = makeBuf();
      const getInput = (pin) => inputs[pin] || null;

      switch (n.kind) {
        case 'SolidColor': {
          const c = Array.isArray(p.color) ? p.color : [0.65, 0.68, 0.74];
          for (let i = 0; i < total * 4; i += 4) {
            buf[i] = c[0]; buf[i + 1] = c[1]; buf[i + 2] = c[2]; buf[i + 3] = 1;
          }
          break;
        }
        case 'FBMNoise': {
          const sc = Number(p.scale) || 4, oct = Number(p.octaves) || 4, gain = Number(p.gain) || 0.5, seed = Number(p.seed) || 42;
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const val = fbmTile(x / W, v, sc, oct, gain, seed);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = val; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Voronoi': {
          const sc = Number(p.scale) || 5, seed = Number(p.seed) || 19, inv = !!p.invert;
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const val = voronoiTile(x / W, v, sc, seed, inv);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = val; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Brick': {
          const sx = Number(p.scaleX) || 4, sy = Number(p.scaleY) || 4, mor = Number(p.mortar) || 0.08, seed = Number(p.seed) || 7;
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const val = brickPattern(x / W, v, sx, sy, mor, seed);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = val; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Checker': {
          const sc = Math.max(1, Math.round(Number(p.scale) || 4));
          const con = clamp(Number(p.contrast ?? 0.9), 0.1, 1);
          const lo = 0.5 - con * 0.45, hi = 0.5 + con * 0.45;
          for (let y = 0; y < H; y++) {
            const cy = Math.floor((y / H) * sc);
            for (let x = 0; x < W; x++) {
              const cx = Math.floor((x / W) * sc);
              const val = ((cx + cy) & 1) ? hi : lo;
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = val; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Wood': {
          const sc = Number(p.scale) || 3, rings = Number(p.rings) || 6, wob = Number(p.wobble) || 1.8, seed = Number(p.seed) || 12;
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const u = x / W;
              const n = fbmTile(u, v, sc, 3, 0.55, seed) * wob;
              const val = 0.5 + 0.48 * Math.sin((u * rings + n) * Math.PI * 2);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = clamp(val, 0, 1); buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Stripes': {
          const sc = Number(p.scale) || 10, warp = Number(p.warp ?? 0.4), ang = (Number(p.angle) || 0) * Math.PI / 180, seed = Number(p.seed) || 33;
          const ca = Math.cos(ang), sa = Math.sin(ang);
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const u = x / W;
              const ru = u * ca - v * sa, rv = u * sa + v * ca;
              const w = fbmTile(u, v, Math.max(2, Math.round(sc * 0.3)), 3, 0.5, seed) * warp;
              const val = 0.5 + 0.42 * Math.sin((ru * sc + w) * Math.PI * 2) * 0.65 +
                          0.2 * tileNoise(ru * 2, rv * sc * 2, Math.max(4, Math.round(sc * 2)), seed + 17);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = clamp(val, 0, 1); buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Ripples': {
          const sc = Number(p.scale) || 3, freq = Number(p.freq) || 8, seed = Number(p.seed) || 5;
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const u = x / W;
              const d = Math.hypot(u - 0.5, v - 0.5) * sc;
              const n = fbmTile(u, v, sc, 2, 0.5, seed) * 0.35;
              const val = 0.5 + 0.48 * Math.sin((d + n) * freq * Math.PI);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = clamp(val, 0, 1); buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Grunge': {
          const sc = Number(p.scale) || 5, det = Number(p.roughness ?? 0.65), seed = Number(p.seed) || 77;
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const u = x / W;
              const a = fbmTile(u, v, sc, 4, 0.58, seed);
              const b = voronoiTile(u, v, Math.max(2, Math.round(sc * 1.4)), seed + 13, false);
              const val = clamp(a * (1 - det * 0.4) + b * (det * 0.4), 0, 1);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = val; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'ColorRamp': {
          const inp = getInput('in');
          const cA = Array.isArray(p.colorA) ? p.colorA : [0.15, 0.17, 0.22];
          const cB = Array.isArray(p.colorB) ? p.colorB : [0.85, 0.85, 0.85];
          const pA = clamp(Number(p.posA ?? 0.2), 0, 0.99);
          const pB = clamp(Number(p.posB ?? 0.8), pA + 0.01, 1.0);
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              const f = inp ? inp[i] : x / W;
              const t = smoothstep(pA, pB, f);
              buf[i] = lerp(cA[0], cB[0], t);
              buf[i + 1] = lerp(cA[1], cB[1], t);
              buf[i + 2] = lerp(cA[2], cB[2], t);
              buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Levels': {
          const inp = getInput('in');
          const lo = clamp(Number(p.low ?? 0.15), 0, 0.98);
          const hi = clamp(Number(p.high ?? 0.85), lo + 0.01, 1.0);
          const gam = clamp(Number(p.gamma ?? 1.0), 0.15, 4.0);
          const invG = 1.0 / gam;
          for (let i = 0; i < total * 4; i += 4) {
            const v = inp ? inp[i] : 0.5;
            const out = Math.pow(clamp((v - lo) / (hi - lo), 0, 1), invG);
            buf[i] = buf[i + 1] = buf[i + 2] = out; buf[i + 3] = 1;
          }
          break;
        }
        case 'Invert': {
          const inp = getInput('in');
          const amt = clamp(Number(p.amount ?? 1), 0, 1);
          for (let i = 0; i < total * 4; i += 4) {
            const r = inp ? inp[i] : 0.5;
            const g1 = inp ? inp[i + 1] : 0.5;
            const b = inp ? inp[i + 2] : 0.5;
            buf[i] = lerp(r, 1 - r, amt);
            buf[i + 1] = lerp(g1, 1 - g1, amt);
            buf[i + 2] = lerp(b, 1 - b, amt);
            buf[i + 3] = 1;
          }
          break;
        }
        case 'Math': {
          const aBuf = getInput('a');
          const bBuf = getInput('b');
          const op = p.op || 'multiply';
          const vb = Number(p.valueB ?? 0.5);
          for (let i = 0; i < total * 4; i += 4) {
            const a = aBuf ? aBuf[i] : 0.5;
            const b = bBuf ? bBuf[i] : vb;
            let o = a;
            if (op === 'add') o = a + b;
            else if (op === 'subtract') o = a - b;
            else if (op === 'multiply') o = a * b;
            else if (op === 'min') o = Math.min(a, b);
            else if (op === 'max') o = Math.max(a, b);
            else if (op === 'power') o = Math.pow(clamp(a, 0, 1), clamp(b, 0.05, 8));
            o = clamp(o, 0, 1);
            buf[i] = buf[i + 1] = buf[i + 2] = o; buf[i + 3] = 1;
          }
          break;
        }
        case 'HistogramScan': {
          // Exact translation of TextureCraft crates/compose/src/histogram_scan.rs
          const inp = getInput('in');
          const pos = clamp(Number(p.position ?? 0.5), 0, 1);
          const con = clamp(Number(p.contrast ?? 0.5), 0, 1);
          const width = 1 - con;
          const low = (1 - pos) * (1 + width) - width;
          for (let i = 0; i < total * 4; i += 4) {
            const v = inp ? inp[i] : 0.5;
            let o;
            if (pos <= 0) o = 0;
            else if (pos >= 1) o = 1;
            else if (width <= 1e-6) o = v >= low ? 1 : 0;
            else o = clamp((v - low) / width, 0, 1);
            buf[i] = buf[i + 1] = buf[i + 2] = o; buf[i + 3] = 1;
          }
          break;
        }
        case 'Blur': {
          const inp = getInput('in');
          const rad = Math.max(1, Math.min(6, Math.round(Number(p.radius) || 2)));
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              if (!inp) { buf[i] = buf[i + 1] = buf[i + 2] = 0.5; buf[i + 3] = 1; continue; }
              let sr = 0, sg = 0, sb = 0, sw = 0;
              for (let oy = -rad; oy <= rad; oy++) {
                for (let ox = -rad; ox <= rad; ox++) {
                  const w = Math.exp(-(ox * ox + oy * oy) / (2 * rad * rad + 0.5));
                  const k = (wrapInt(y + oy, H) * W + wrapInt(x + ox, W)) * 4;
                  sr += inp[k] * w; sg += inp[k + 1] * w; sb += inp[k + 2] * w; sw += w;
                }
              }
              buf[i] = sr / sw; buf[i + 1] = sg / sw; buf[i + 2] = sb / sw; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Warp':
        case 'DirectionalWarp': {
          const inp = getInput('in');
          const wMap = getInput('warp');
          const intensity = Number(p.intensity ?? 0.08);
          const ang = (n.kind === 'DirectionalWarp' ? Number(p.angle || 0) : 0) * Math.PI / 180;
          const dxDir = Math.cos(ang), dyDir = Math.sin(ang);
          for (let y = 0; y < H; y++) {
            const v = y / H;
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              if (!inp) { buf[i] = buf[i + 1] = buf[i + 2] = 0.5; buf[i + 3] = 1; continue; }
              const wv = wMap ? (wMap[i] - 0.5) * 2 : 0;
              const nu = x / W + (n.kind === 'DirectionalWarp' ? dxDir * wv : wv) * intensity;
              const nv = v + (n.kind === 'DirectionalWarp' ? dyDir * wv : wv * 0.7) * intensity;
              buf[i] = sampleBilinear(inp, nu, nv, 0);
              buf[i + 1] = sampleBilinear(inp, nu, nv, 1);
              buf[i + 2] = sampleBilinear(inp, nu, nv, 2);
              buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Transform2D': {
          const inp = getInput('in');
          const sc = Math.max(0.1, Number(p.scale ?? 1));
          const ox = Number(p.offsetX ?? 0), oy = Number(p.offsetY ?? 0);
          const ang = (Number(p.angle) || 0) * Math.PI / 180;
          const ca = Math.cos(ang), sa = Math.sin(ang);
          for (let y = 0; y < H; y++) {
            const v = (y / H - 0.5) * sc;
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              if (!inp) { buf[i] = buf[i + 1] = buf[i + 2] = 0.5; buf[i + 3] = 1; continue; }
              const u = (x / W - 0.5) * sc;
              const ru = u * ca - v * sa + 0.5 + ox;
              const rv = u * sa + v * ca + 0.5 + oy;
              buf[i] = sampleBilinear(inp, ru, rv, 0);
              buf[i + 1] = sampleBilinear(inp, ru, rv, 1);
              buf[i + 2] = sampleBilinear(inp, ru, rv, 2);
              buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Sharpen': {
          // Exact translation of MaterialCraft crates/nodes/src/atomic/sharpen.rs
          const inp = getInput('in');
          const intensity = clamp(Number(p.intensity ?? 1.0), 0, 10);
          const shortSide = Math.min(W, H);
          const hw = intensity * shortSide / Math.max(1, W);
          const vw = intensity * shortSide / Math.max(1, H);
          const cw = 1 + 2 * (hw + vw);
          for (let y = 0; y < H; y++) {
            const yt = wrapInt(y - 1, H), yb = wrapInt(y + 1, H);
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              if (!inp) { buf[i] = buf[i + 1] = buf[i + 2] = 0.5; buf[i + 3] = 1; continue; }
              const xl = wrapInt(x - 1, W), xr = wrapInt(x + 1, W);
              for (let ch = 0; ch < 3; ch++) {
                const c = inp[i + ch];
                const l = inp[(y * W + xl) * 4 + ch];
                const r = inp[(y * W + xr) * 4 + ch];
                const t = inp[(yt * W + x) * 4 + ch];
                const b = inp[(yb * W + x) * 4 + ch];
                buf[i + ch] = clamp(c * cw - hw * (l + r) - vw * (t + b), 0, 1);
              }
              buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Emboss': {
          // Exact translation of MaterialCraft crates/nodes/src/atomic/emboss.rs
          const inp = getInput('in');
          const hMap = getInput('warp') || inp;
          const intensity = clamp(Number(p.intensity ?? 5.0), 0, 32) * (Math.min(W, H) / 256);
          const ang = (Number(p.angle ?? 45) * Math.PI) / 180;
          const lx = Math.cos(ang) * intensity, ly = Math.sin(ang) * intensity;
          const hi = Array.isArray(p.highlight) ? p.highlight : [1, 1, 1];
          const sh = Array.isArray(p.shadow) ? p.shadow : [0, 0, 0];
          const shW = [1 - sh[0], 1 - sh[1], 1 - sh[2]];
          const sH = (x, y) => (hMap ? hMap[(wrapInt(y, H) * W + wrapInt(x, W)) * 4] : 0.5);
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              const c = sH(x, y);
              const light = lx * (c - sH(x - 1, y)) + ly * (c - sH(x, y - 1));
              const w = light >= 0 ? hi : shW;
              for (let ch = 0; ch < 3; ch++) {
                const base = inp ? inp[i + ch] : c;
                buf[i + ch] = clamp(base + light * w[ch], 0, 1);
              }
              buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'NormalFromHeight': {
          // Exact translation of MaterialCraft crates/nodes/src/atomic/normal.rs (backward differences)
          const inp = getInput('in');
          const str = clamp(Number(p.intensity ?? 1.5), 0, 10) * (W / 256) * 2.0;
          const directx = !!p.directx;
          const sH = (x, y) => (inp ? inp[(wrapInt(y, H) * W + wrapInt(x, W)) * 4] : 0.5);
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              const h = sH(x, y);
              const dx = h - sH(x - 1, y);
              const dy = h - sH(x, y - 1);
              const nx = -dx * str;
              let ny = dy * str;
              if (directx) ny = -ny;
              const nz = 1.0;
              const len = Math.hypot(nx, ny, nz) || 1;
              const i = (y * W + x) * 4;
              buf[i] = (nx / len) * 0.5 + 0.5;
              buf[i + 1] = (ny / len) * 0.5 + 0.5;
              buf[i + 2] = (nz / len) * 0.5 + 0.5;
              buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'AOFromHeight': {
          const inp = getInput('in');
          const depth = clamp(Number(p.depth ?? 1.0), 0.1, 4);
          const sH = (x, y) => (inp ? inp[(wrapInt(y, H) * W + wrapInt(x, W)) * 4] : 0.5);
          const dirs = [[1,0],[-1,0],[0,1],[0,-1],[1,1],[-1,1],[1,-1],[-1,-1]];
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              const c = sH(x, y);
              let occ = 0;
              for (const [dx, dy] of dirs) {
                for (let s = 1; s <= 3; s++) occ += Math.max(0, sH(x + dx * s, y + dy * s) - c) / s;
              }
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = clamp(1 - (occ / 8) * depth * 1.4, 0, 1); buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'HeightBlend': {
          const aBuf = getInput('a'), bBuf = getInput('b'), mBuf = getInput('mask');
          const offset = Number(p.offset ?? 0);
          const contrast = Math.max(0.01, Number(p.contrast ?? 0.25));
          for (let i = 0; i < total * 4; i += 4) {
            const a = aBuf ? aBuf[i] : 0.5, b = bBuf ? bBuf[i] : 0.5, m = mBuf ? mBuf[i] : 0.5;
            const d = (b + offset) - (a + (1 - m) * 0.25);
            const o = lerp(a, b, smoothstep(-contrast, contrast, d));
            buf[i] = buf[i + 1] = buf[i + 2] = clamp(o, 0, 1); buf[i + 3] = 1;
          }
          break;
        }
        case 'Blend': {
          const aBuf = getInput('a');
          const bBuf = getInput('b');
          const mBuf = getInput('mask');
          const mode = p.mode || 'normal';
          const op = clamp(Number(p.opacity ?? 0.7), 0, 1);
          for (let i = 0; i < total * 4; i += 4) {
            const t = clamp((mBuf ? mBuf[i] : 1.0) * op, 0, 1);
            const ar = aBuf ? aBuf[i] : 0.4, ag = aBuf ? aBuf[i + 1] : 0.4, ab = aBuf ? aBuf[i + 2] : 0.4;
            const br = bBuf ? bBuf[i] : 0.7, bg = bBuf ? bBuf[i + 1] : 0.7, bb = bBuf ? bBuf[i + 2] : 0.7;
            const [or, og, ob] = blendRgb32(mode, ar, ag, ab, br, bg, bb, t, i);
            buf[i] = or; buf[i + 1] = og; buf[i + 2] = ob; buf[i + 3] = 1;
          }
          break;
        }
        case 'EdgeDamage': {
          const inp = getInput('in');
          const rad = Math.max(1, Math.min(5, Math.round(Number(p.width ?? 1.5))));
          const wear = clamp(Number(p.wear ?? 0.65), 0, 1);
          const con = clamp(Number(p.contrast ?? 0.55), 0.05, 1);
          const sH = (x, y) => (inp ? inp[(wrapInt(y, H) * W + wrapInt(x, W)) * 4] : 0.5);
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              const c = sH(x, y);
              const avg = (sH(x - rad, y) + sH(x + rad, y) + sH(x, y - rad) + sH(x, y + rad)) * 0.25;
              const conv = Math.max(0, c - avg) * (2.5 + wear * 5.0);
              const n = fbmTile(x / W, y / H, 6, 3, 0.55, 73);
              const v = smoothstep(0.18 - con * 0.14, 0.35 + (1 - con) * 0.35, conv + (n - 0.45) * wear * 0.35);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = clamp(v, 0, 1); buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'SlopeBlur': {
          const inp = getInput('in');
          const sMap = getInput('slope') || inp;
          const intensity = clamp(Number(p.intensity ?? 0.12), 0, 0.6);
          const samples = Math.max(2, Math.min(8, Math.round(Number(p.samples ?? 4))));
          const mode = p.mode || 'blur';
          const sH = (x, y) => (sMap ? sMap[(wrapInt(y, H) * W + wrapInt(x, W)) * 4] : 0.5);
          for (let y = 0; y < H; y++) {
            const v0 = y / H;
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              if (!inp) { buf[i] = buf[i + 1] = buf[i + 2] = 0.5; buf[i + 3] = 1; continue; }
              const gx = sH(x + 1, y) - sH(x - 1, y);
              const gy = sH(x, y + 1) - sH(x, y - 1);
              let sr = mode === 'min' ? 1 : 0, sg = sr, sb = sr;
              for (let s = 0; s < samples; s++) {
                const t = (s + 1) / samples;
                const su = x / W + gx * intensity * t;
                const sv = v0 + gy * intensity * t;
                const r = sampleBilinear(inp, su, sv, 0);
                const g1 = sampleBilinear(inp, su, sv, 1);
                const b = sampleBilinear(inp, su, sv, 2);
                if (mode === 'min') { sr = Math.min(sr, r); sg = Math.min(sg, g1); sb = Math.min(sb, b); }
                else if (mode === 'max') { sr = Math.max(sr, r); sg = Math.max(sg, g1); sb = Math.max(sb, b); }
                else { sr += r; sg += g1; sb += b; }
              }
              if (mode === 'blur') { sr /= samples; sg /= samples; sb /= samples; }
              buf[i] = sr; buf[i + 1] = sg; buf[i + 2] = sb; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'ChannelShuffle': {
          const inp = getInput('in');
          const aux = getInput('b');
          const pick = (src, i) => {
            const r = inp ? inp[i] : 0.5, g1 = inp ? inp[i + 1] : 0.5, b = inp ? inp[i + 2] : 0.5;
            if (src === 'r') return r;
            if (src === 'g') return g1;
            if (src === 'b') return b;
            if (src === 'luma') return 0.2126 * r + 0.7152 * g1 + 0.0722 * b;
            if (src === 'aux') return aux ? aux[i] : 0.5;
            if (src === 'one') return 1.0;
            if (src === 'zero') return 0.0;
            return r;
          };
          for (let i = 0; i < total * 4; i += 4) {
            buf[i] = pick(p.rSrc || 'r', i);
            buf[i + 1] = pick(p.gSrc || 'g', i);
            buf[i + 2] = pick(p.bSrc || 'b', i);
            buf[i + 3] = 1;
          }
          break;
        }
        case 'Shape': {
          const shape = p.shape || 'circle';
          const sc = Math.max(0.1, Number(p.scale ?? 0.72));
          const soft = clamp(Number(p.softness ?? 0.08), 0.005, 0.5);
          const ang = (Number(p.angle) || 0) * Math.PI / 180;
          const ca = Math.cos(ang), sa = Math.sin(ang);
          for (let y = 0; y < H; y++) {
            const py0 = (y / H - 0.5) * 2;
            for (let x = 0; x < W; x++) {
              const px0 = (x / W - 0.5) * 2;
              const rx = (px0 * ca - py0 * sa) / sc;
              const ry = (px0 * sa + py0 * ca) / sc;
              let d = Math.hypot(rx, ry);
              if (shape === 'square') d = Math.max(Math.abs(rx), Math.abs(ry));
              else if (shape === 'diamond') d = Math.abs(rx) + Math.abs(ry);
              else if (shape === 'hexagon') d = Math.max(Math.abs(rx) * 0.8660254 + Math.abs(ry) * 0.5, Math.abs(ry));
              else if (shape === 'ring') d = Math.abs(Math.hypot(rx, ry) - 0.68) / 0.28;
              else if (shape === 'cross') d = Math.max(Math.min(Math.abs(rx), Math.abs(ry)) / 0.34, Math.max(Math.abs(rx), Math.abs(ry)));
              else if (shape === 'star') {
                const a = Math.atan2(ry, rx);
                const k = Math.abs(Math.cos(a * 2.5));
                d = Math.hypot(rx, ry) / (0.45 + 0.55 * k * k);
              }
              const v = 1 - smoothstep(1 - soft, 1 + soft * 0.1, d);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = v; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'TileGenerator': {
          const cx = Math.max(1, Math.round(Number(p.countX ?? 4)));
          const cy = Math.max(1, Math.round(Number(p.countY ?? 4)));
          const gap = clamp(Number(p.gap ?? 0.08), 0, 0.42);
          const jit = clamp(Number(p.jitter ?? 0.25), 0, 1);
          const seed = Number(p.seed ?? 17) | 0;
          for (let y = 0; y < H; y++) {
            const fy = (y / H) * cy;
            const iy = Math.floor(fy), ly = fy - iy;
            for (let x = 0; x < W; x++) {
              const fx = (x / W) * cx;
              const ix = Math.floor(fx), lx = fx - ix;
              const rnd = hash2(wrapInt(ix, cx), wrapInt(iy, cy), seed);
              const mask = (lx < gap || lx > 1 - gap || ly < gap || ly > 1 - gap) ? 0 : 1;
              const bevel = smoothstep(gap, gap + 0.08, lx) * smoothstep(gap, gap + 0.08, 1 - lx) *
                            smoothstep(gap, gap + 0.08, ly) * smoothstep(gap, gap + 0.08, 1 - ly);
              const v = mask * (1 - jit * 0.55 + jit * 0.55 * rnd) * (0.65 + 0.35 * bevel);
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = clamp(v, 0, 1); buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'HSL': {
          const inp = getInput('in');
          const hShift = Number(p.hueShift ?? 0);
          const sat = clamp(Number(p.saturation ?? 1), 0, 2);
          const light = clamp(Number(p.lightness ?? 0), -0.8, 0.8);
          for (let i = 0; i < total * 4; i += 4) {
            const [r, g1, b] = shiftHslRgb(inp ? inp[i] : 0.5, inp ? inp[i + 1] : 0.5, inp ? inp[i + 2] : 0.5, hShift, sat, light);
            buf[i] = r; buf[i + 1] = g1; buf[i + 2] = b; buf[i + 3] = 1;
          }
          break;
        }
        case 'GrayscaleConversion': {
          const inp = getInput('in');
          const mode = p.mode || 'luma';
          for (let i = 0; i < total * 4; i += 4) {
            const r = inp ? inp[i] : 0.5, g1 = inp ? inp[i + 1] : 0.5, b = inp ? inp[i + 2] : 0.5;
            let v = 0.2126 * r + 0.7152 * g1 + 0.0722 * b;
            if (mode === 'average') v = (r + g1 + b) / 3;
            else if (mode === 'max') v = Math.max(r, g1, b);
            else if (mode === 'red') v = r;
            else if (mode === 'green') v = g1;
            else if (mode === 'blue') v = b;
            buf[i] = buf[i + 1] = buf[i + 2] = clamp(v, 0, 1); buf[i + 3] = 1;
          }
          break;
        }
        case 'Curve': {
          const inp = getInput('in');
          const p0 = clamp(Number(p.shadow ?? 0), 0, 1);
          const p1 = clamp(Number(p.mid ?? 0.5), 0, 1);
          const p2 = clamp(Number(p.highlight ?? 1), 0, 1);
          for (let i = 0; i < total * 4; i += 4) {
            for (let ch = 0; ch < 3; ch++) {
              const t = clamp(inp ? inp[i + ch] : 0.5, 0, 1);
              const u = 1 - t;
              buf[i + ch] = clamp(u * u * p0 + 2 * u * t * p1 + t * t * p2, 0, 1);
            }
            buf[i + 3] = 1;
          }
          break;
        }
        case 'DirectionalBlur': {
          const inp = getInput('in');
          const ang = (Number(p.angle) || 0) * Math.PI / 180;
          const dist = clamp(Number(p.distance ?? 0.06), 0, 0.35);
          const samples = Math.max(3, Math.min(15, Math.round(Number(p.samples ?? 7))));
          const dx = Math.cos(ang) * dist, dy = Math.sin(ang) * dist;
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              const i = (y * W + x) * 4;
              if (!inp) { buf[i] = buf[i + 1] = buf[i + 2] = 0.5; buf[i + 3] = 1; continue; }
              let sr = 0, sg = 0, sb = 0;
              for (let s = 0; s < samples; s++) {
                const t = s / (samples - 1) - 0.5;
                const nu = x / W + dx * t, nv = y / H + dy * t;
                sr += sampleBilinear(inp, nu, nv, 0);
                sg += sampleBilinear(inp, nu, nv, 1);
                sb += sampleBilinear(inp, nu, nv, 2);
              }
              buf[i] = sr / samples; buf[i + 1] = sg / samples; buf[i + 2] = sb / samples; buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'Distance': {
          const inp = getInput('in');
          const thr = clamp(Number(p.threshold ?? 0.5), 0.02, 0.98);
          const rad = Math.max(1, Math.min(8, Math.round(Number(p.radius ?? 5))));
          const sH = (x, y) => (inp ? inp[(wrapInt(y, H) * W + wrapInt(x, W)) * 4] : 0.5);
          for (let y = 0; y < H; y++) {
            for (let x = 0; x < W; x++) {
              let minD = rad + 1;
              for (let oy = -rad; oy <= rad; oy++) {
                for (let ox = -rad; ox <= rad; ox++) {
                  if (sH(x + ox, y + oy) >= thr) {
                    const d = Math.hypot(ox, oy);
                    if (d < minD) minD = d;
                  }
                }
              }
              const i = (y * W + x) * 4;
              buf[i] = buf[i + 1] = buf[i + 2] = clamp(1 - minD / rad, 0, 1); buf[i + 3] = 1;
            }
          }
          break;
        }
        case 'GradientDynamic': {
          const inp = getInput('in');
          const gMap = getInput('grad');
          const pA = clamp(Number(p.posA ?? 0), 0, 0.98);
          const pB = clamp(Number(p.posB ?? 1), pA + 0.01, 1);
          const inten = clamp(Number(p.intensity ?? 1), 0, 1);
          for (let i = 0; i < total * 4; i += 4) {
            const f = inp ? inp[i] : 0.5;
            const t = smoothstep(pA, pB, f);
            const gx = Math.max(0, Math.min(W - 1, Math.floor(t * (W - 1))));
            const gi = gx * 4;
            const gr = gMap ? gMap[gi] : t, gg = gMap ? gMap[gi + 1] : t, gb = gMap ? gMap[gi + 2] : t;
            buf[i] = lerp(inp ? inp[i] : f, gr, inten);
            buf[i + 1] = lerp(inp ? inp[i + 1] : f, gg, inten);
            buf[i + 2] = lerp(inp ? inp[i + 2] : f, gb, inten);
            buf[i + 3] = 1;
          }
          break;
        }
        case 'OutputPBR':
        default: {
          const aBuf = getInput('albedo');
          const c = Array.isArray(p.albedo) ? p.albedo : [0.62, 0.68, 0.78];
          for (let i = 0; i < total * 4; i += 4) {
            buf[i] = aBuf ? aBuf[i] : c[0];
            buf[i + 1] = aBuf ? aBuf[i + 1] : c[1];
            buf[i + 2] = aBuf ? aBuf[i + 2] : c[2];
            buf[i + 3] = 1;
          }
          break;
        }
      }
      if (persistentCache.size >= MAX_CACHE_ENTRIES) {
        const firstKey = persistentCache.keys().next().value;
        persistentCache.delete(firstKey);
      }
      persistentCache.set(hKey, buf);
      visiting.delete(nodeId);
      cache.set(nodeId, buf);
      passHash.set(nodeId, hKey);
      return buf;
    }

    // Evaluate all node previews if requested
    const nodePreviews = opts.includePreviews ? {} : null;
    if (opts.includePreviews) {
      for (const n of g.nodes) {
        const fb = evalNode(n.id);
        const u8 = new Uint8Array(total * 4);
        for (let i = 0; i < total * 4; i += 4) {
          u8[i] = Math.round(clamp(fb[i], 0, 1) * 255);
          u8[i + 1] = Math.round(clamp(fb[i + 1], 0, 1) * 255);
          u8[i + 2] = Math.round(clamp(fb[i + 2], 0, 1) * 255);
          u8[i + 3] = 255;
        }
        nodePreviews[n.id] = u8;
      }
    }

    const outNode = g.nodes.find((n) => n.kind === 'OutputPBR');
    const op = outNode ? (outNode.params || {}) : NODE_DEFS.OutputPBR.defaults;
    const outWire = (pin) => {
      if (!outNode) return null;
      const w = inWire.get(outNode.id + ':' + pin);
      return w ? evalNode(w.from) : null;
    };

    const albF = outWire('albedo');
    const rghF = outWire('roughness');
    const metF = outWire('metallic');
    const hgtF = outWire('height');
    const aoF = outWire('ao');
    const emiF = outWire('emissive');

    const albedo = new Uint8Array(total * 4);
    const normal = new Uint8Array(total * 4);
    const roughness = new Uint8Array(total * 4);
    const metallic = new Uint8Array(total * 4);
    const ao = new Uint8Array(total * 4);
    const height = new Uint8Array(total * 4);
    const emissive = new Uint8Array(total * 4);
    const hScalar = new Float32Array(total);

    const defAlb = Array.isArray(op.albedo) ? op.albedo : [0.62, 0.68, 0.78];
    const defRgh = clamp(Number(op.roughness ?? 0.5), 0.04, 1);
    const defMet = clamp(Number(op.metallic ?? 0.0), 0, 1);
    const defAo = clamp(Number(op.ao ?? 0.95), 0.1, 1);
    const defEmi = Array.isArray(op.emissive) ? op.emissive : [0, 0, 0];

    for (let idx = 0; idx < total; idx++) {
      const i = idx * 4;
      albedo[i] = Math.round(clamp(albF ? albF[i] : defAlb[0], 0, 1) * 255);
      albedo[i + 1] = Math.round(clamp(albF ? albF[i + 1] : defAlb[1], 0, 1) * 255);
      albedo[i + 2] = Math.round(clamp(albF ? albF[i + 2] : defAlb[2], 0, 1) * 255);
      albedo[i + 3] = 255;

      const rv = Math.round(clamp(rghF ? rghF[i] : defRgh, 0.04, 1) * 255);
      roughness[i] = roughness[i + 1] = roughness[i + 2] = rv; roughness[i + 3] = 255;

      const mv = Math.round(clamp(metF ? metF[i] : defMet, 0, 1) * 255);
      metallic[i] = metallic[i + 1] = metallic[i + 2] = mv; metallic[i + 3] = 255;

      const hv = hgtF ? hgtF[i] : 0.5;
      hScalar[idx] = hv;
      const hb = Math.round(clamp(hv, 0, 1) * 255);
      height[i] = height[i + 1] = height[i + 2] = hb; height[i + 3] = 255;

      const av = Math.round(clamp(aoF ? (0.45 + 0.55 * aoF[i]) : defAo, 0, 1) * 255);
      ao[i] = ao[i + 1] = ao[i + 2] = av; ao[i + 3] = 255;

      emissive[i] = Math.round(clamp(emiF ? emiF[i] : defEmi[0], 0, 1) * 255);
      emissive[i + 1] = Math.round(clamp(emiF ? emiF[i + 1] : defEmi[1], 0, 1) * 255);
      emissive[i + 2] = Math.round(clamp(emiF ? emiF[i + 2] : defEmi[2], 0, 1) * 255);
      emissive[i + 3] = 255;
    }

    // Direct normal pin overrides Sobel-from-height pass when wired
    const nrmF = outWire('normal');
    if (nrmF) {
      for (let i = 0; i < total * 4; i += 4) {
        normal[i] = Math.round(clamp(nrmF[i], 0, 1) * 255);
        normal[i + 1] = Math.round(clamp(nrmF[i + 1], 0, 1) * 255);
        normal[i + 2] = Math.round(clamp(nrmF[i + 2], 0, 1) * 255);
        normal[i + 3] = 255;
      }
    } else {
      const nStr = clamp(Number(op.normalStrength ?? 1.5), 0, 6) * 0.45;
      const sH = (x, y) => hScalar[wrapInt(y, H) * W + wrapInt(x, W)];
      for (let y = 0; y < H; y++) {
        for (let x = 0; x < W; x++) {
          const dx = (sH(x + 1, y - 1) + 2 * sH(x + 1, y) + sH(x + 1, y + 1)) -
                     (sH(x - 1, y - 1) + 2 * sH(x - 1, y) + sH(x - 1, y + 1));
          const dy = (sH(x - 1, y + 1) + 2 * sH(x, y + 1) + sH(x + 1, y + 1)) -
                     (sH(x - 1, y - 1) + 2 * sH(x, y - 1) + sH(x + 1, y - 1));
          let nx = -dx * nStr, ny = -dy * nStr, nz = 1.0;
          const len = Math.hypot(nx, ny, nz) || 1;
          nx /= len; ny /= len; nz /= len;
          const i = (y * W + x) * 4;
          normal[i] = Math.round((nx * 0.5 + 0.5) * 255);
          normal[i + 1] = Math.round((ny * 0.5 + 0.5) * 255);
          normal[i + 2] = Math.round((nz * 0.5 + 0.5) * 255);
          normal[i + 3] = 255;
        }
      }
    }

    return { size: W, width: W, height: H, albedo, normal, roughness, metallic, ao, heightMap: height, emissive, nodePreviews, cacheHits, nodesCooked };
  }

  // Emit clean WGSL shader code from the actual node graph
  function emitGraphWgsl(rawGraph, name = 'MaterialGraph') {
    const g = normalizeGraph(rawGraph);
    const inWire = new Map();
    for (const w of g.wires) inWire.set(w.to + ':' + w.in, w);
    const varOf = (id) => 'n_' + id.replace(/[^A-Za-z0-9_]/g, '_');
    const visited = new Set();
    const order = [];
    const nodeMap = new Map(g.nodes.map((n) => [n.id, n]));
    function visit(id) {
      if (visited.has(id) || !nodeMap.has(id)) return;
      visited.add(id);
      for (const w of g.wires) if (w.to === id) visit(w.from);
      order.push(nodeMap.get(id));
    }
    g.nodes.forEach((n) => visit(n.id));

    const lines = [
      `// FM Engine — Material Nodes WGSL Shader (${name})`,
      'struct MaterialOutput { albedo: vec3<f32>, roughness: f32, metallic: f32, height: f32, ao: f32 };',
      'fn eval_material_graph(uv: vec2<f32>) -> MaterialOutput {',
    ];
    for (const n of order) {
      const v = varOf(n.id);
      const p = n.params || {};
      const src = (pin) => { const w = inWire.get(n.id + ':' + pin); return w ? varOf(w.from) : null; };
      if (n.kind === 'SolidColor') {
        const c = p.color || [0.65, 0.68, 0.74];
        lines.push(`  let ${v} = vec3<f32>(${c[0].toFixed(3)}, ${c[1].toFixed(3)}, ${c[2].toFixed(3)}); // ${n.title}`);
      } else if (n.kind === 'FBMNoise' || n.kind === 'Grunge' || n.kind === 'Voronoi' || n.kind === 'Brick' || n.kind === 'Wood' || n.kind === 'Stripes' || n.kind === 'Ripples' || n.kind === 'Checker') {
        lines.push(`  let ${v} = vec3<f32>(fm_pattern_${n.kind.toLowerCase()}(uv, ${(Number(p.scale || p.scaleX || 4)).toFixed(1)})); // ${n.title}`);
      } else if (n.kind === 'ColorRamp') {
        const a = p.colorA || [0.15, 0.17, 0.22], b = p.colorB || [0.85, 0.85, 0.85];
        lines.push(`  let ${v} = mix(vec3<f32>(${a[0].toFixed(2)},${a[1].toFixed(2)},${a[2].toFixed(2)}), vec3<f32>(${b[0].toFixed(2)},${b[1].toFixed(2)},${b[2].toFixed(2)}), smoothstep(${Number(p.posA ?? 0.2).toFixed(2)}, ${Number(p.posB ?? 0.8).toFixed(2)}, (${src('in') || 'vec3<f32>(uv.x)'}).x));`);
      } else if (n.kind === 'Levels') {
        lines.push(`  let ${v} = clamp(((${src('in') || 'vec3<f32>(0.5)'}) - ${Number(p.low ?? 0.15).toFixed(2)}) / ${Math.max(0.01, (p.high ?? 0.85) - (p.low ?? 0.15)).toFixed(2)}, vec3<f32>(0.0), vec3<f32>(1.0));`);
      } else if (n.kind === 'Invert') {
        lines.push(`  let ${v} = mix(${src('in') || 'vec3<f32>(0.5)'}, vec3<f32>(1.0) - (${src('in') || 'vec3<f32>(0.5)'}), ${Number(p.amount ?? 1).toFixed(2)});`);
      } else if (n.kind === 'Math') {
        const a = src('a') || 'vec3<f32>(0.5)', b = src('b') || `vec3<f32>(${Number(p.valueB ?? 0.5).toFixed(2)})`;
        lines.push(`  let ${v} = fm_math_${p.op || 'multiply'}(${a}, ${b}); // ${n.title}`);
      } else if (n.kind === 'HistogramScan') {
        lines.push(`  let ${v} = vec3<f32>(smoothstep(${Number(p.position ?? 0.5).toFixed(2)} - 0.15, ${Number(p.position ?? 0.5).toFixed(2)} + 0.15, (${src('in') || 'vec3<f32>(0.5)'}).x));`);
      } else if (n.kind === 'Warp' || n.kind === 'DirectionalWarp') {
        lines.push(`  let ${v} = fm_warp(${src('in') || 'vec3<f32>(0.5)'}, (${src('warp') || 'vec3<f32>(0.5)'}).x, ${Number(p.intensity ?? 0.08).toFixed(3)}); // ${n.title}`);
      } else if (n.kind === 'Blur') {
        lines.push(`  let ${v} = fm_blur(${src('in') || 'vec3<f32>(0.5)'}, ${Math.round(p.radius || 2)}); // ${n.title}`);
      } else if (n.kind === 'Sharpen') {
        lines.push(`  let ${v} = fm_sharpen(${src('in') || 'vec3<f32>(0.5)'}, ${Number(p.intensity ?? 1.0).toFixed(2)}); // ${n.title}`);
      } else if (n.kind === 'Emboss') {
        lines.push(`  let ${v} = fm_emboss(${src('in') || 'vec3<f32>(0.5)'}, (${src('warp') || src('in') || 'vec3<f32>(0.5)'}).x, ${Number(p.intensity ?? 5.0).toFixed(2)}, ${Number(p.angle ?? 45).toFixed(1)}); // ${n.title}`);
      } else if (n.kind === 'Transform2D') {
        lines.push(`  let ${v} = fm_transform2d(${src('in') || 'vec3<f32>(0.5)'}, uv, ${Number(p.scale ?? 1).toFixed(2)}, ${Number(p.angle ?? 0).toFixed(1)});`);
      } else if (n.kind === 'NormalFromHeight') {
        lines.push(`  let ${v} = fm_normal_from_height((${src('in') || 'vec3<f32>(0.5)'}).x, ${Number(p.intensity ?? 1.5).toFixed(2)}, ${p.directx ? 'true' : 'false'});`);
      } else if (n.kind === 'AOFromHeight') {
        lines.push(`  let ${v} = vec3<f32>(fm_ao_from_height((${src('in') || 'vec3<f32>(0.5)'}).x, ${Number(p.depth ?? 1).toFixed(2)}));`);
      } else if (n.kind === 'HeightBlend') {
        lines.push(`  let ${v} = vec3<f32>(fm_height_blend((${src('a') || 'vec3<f32>(0.5)'}).x, (${src('b') || 'vec3<f32>(0.5)'}).x, (${src('mask') || 'vec3<f32>(0.5)'}).x, ${Number(p.contrast ?? 0.25).toFixed(2)}));`);
      } else if (n.kind === 'Shape') {
        lines.push(`  let ${v} = vec3<f32>(fm_shape_${p.shape || 'circle'}(uv, ${Number(p.scale ?? 0.72).toFixed(2)}, ${Number(p.softness ?? 0.08).toFixed(3)})); // ${n.title}`);
      } else if (n.kind === 'TileGenerator') {
        lines.push(`  let ${v} = vec3<f32>(fm_tile_generator(uv, ${Math.round(p.countX ?? 4)}, ${Math.round(p.countY ?? 4)}, ${Number(p.gap ?? 0.08).toFixed(3)})); // ${n.title}`);
      } else if (n.kind === 'HSL') {
        lines.push(`  let ${v} = fm_hsl(${src('in') || 'vec3<f32>(0.5)'}, ${Number(p.hueShift ?? 0).toFixed(3)}, ${Number(p.saturation ?? 1).toFixed(3)}, ${Number(p.lightness ?? 0).toFixed(3)}); // ${n.title}`);
      } else if (n.kind === 'GrayscaleConversion') {
        lines.push(`  let ${v} = vec3<f32>(fm_grayscale_${p.mode || 'luma'}(${src('in') || 'vec3<f32>(0.5)'})); // ${n.title}`);
      } else if (n.kind === 'Curve') {
        lines.push(`  let ${v} = fm_curve(${src('in') || 'vec3<f32>(0.5)'}, ${Number(p.shadow ?? 0).toFixed(2)}, ${Number(p.mid ?? 0.5).toFixed(2)}, ${Number(p.highlight ?? 1).toFixed(2)}); // ${n.title}`);
      } else if (n.kind === 'DirectionalBlur') {
        lines.push(`  let ${v} = fm_directional_blur(${src('in') || 'vec3<f32>(0.5)'}, ${Number(p.angle ?? 0).toFixed(1)}, ${Number(p.distance ?? 0.06).toFixed(3)}); // ${n.title}`);
      } else if (n.kind === 'Distance') {
        lines.push(`  let ${v} = vec3<f32>(fm_distance_field((${src('in') || 'vec3<f32>(0.5)'}).x, ${Number(p.threshold ?? 0.5).toFixed(2)}, ${Math.round(p.radius ?? 5)})); // ${n.title}`);
      } else if (n.kind === 'GradientDynamic') {
        lines.push(`  let ${v} = fm_gradient_dynamic((${src('in') || 'vec3<f32>(0.5)'}).x, ${src('grad') || 'vec3<f32>(uv.x)'}, ${Number(p.intensity ?? 1).toFixed(2)}); // ${n.title}`);
      } else if (n.kind === 'EdgeDamage') {
        lines.push(`  let ${v} = vec3<f32>(fm_edge_damage((${src('in') || 'vec3<f32>(0.5)'}).x, ${Number(p.width ?? 1.5).toFixed(2)}, ${Number(p.wear ?? 0.65).toFixed(2)})); // ${n.title}`);
      } else if (n.kind === 'SlopeBlur') {
        lines.push(`  let ${v} = fm_slope_blur(${src('in') || 'vec3<f32>(0.5)'}, (${src('slope') || src('in') || 'vec3<f32>(0.5)'}).x, ${Number(p.intensity ?? 0.12).toFixed(3)}); // ${n.title}`);
      } else if (n.kind === 'ChannelShuffle') {
        lines.push(`  let ${v} = fm_channel_shuffle(${src('in') || 'vec3<f32>(0.5)'}, (${src('b') || 'vec3<f32>(0.5)'}).x); // ${n.title}`);
      } else if (n.kind === 'Blend') {
        lines.push(`  let ${v} = mix(${src('a') || 'vec3<f32>(0.4)'}, ${src('b') || 'vec3<f32>(0.7)'}, clamp((${src('mask') || 'vec3<f32>(1.0)'}).x * ${Number(p.opacity ?? 0.7).toFixed(2)}, 0.0, 1.0)); // ${p.mode || 'normal'}`);
      } else if (n.kind === 'OutputPBR') {
        const da = p.albedo || [0.62, 0.68, 0.78];
        lines.push(`  return MaterialOutput(`);
        lines.push(`    ${src('albedo') || `vec3<f32>(${da[0].toFixed(3)}, ${da[1].toFixed(3)}, ${da[2].toFixed(3)})`},`);
        lines.push(`    ${src('roughness') ? `(${src('roughness')}).x` : Number(p.roughness ?? 0.5).toFixed(3)},`);
        lines.push(`    ${src('metallic') ? `(${src('metallic')}).x` : Number(p.metallic ?? 0.0).toFixed(3)},`);
        lines.push(`    ${src('height') ? `(${src('height')}).x` : '0.500'},`);
        lines.push(`    ${src('ao') ? `(${src('ao')}).x` : '0.950'}`);
        lines.push(`  );`);
      }
    }
    lines.push('}');
    return lines.join('\n');
  }

  function autoLayoutGraph(rawGraph) {
    const g = normalizeGraph(rawGraph);
    const inDeg = new Map(g.nodes.map((n) => [n.id, 0]));
    const depth = new Map(g.nodes.map((n) => [n.id, 0]));
    for (const w of g.wires) inDeg.set(w.to, (inDeg.get(w.to) || 0) + 1);
    for (let pass = 0; pass < g.nodes.length; pass++) {
      for (const w of g.wires) {
        const nd = (depth.get(w.from) || 0) + 1;
        if (nd > (depth.get(w.to) || 0)) depth.set(w.to, nd);
      }
    }
    const cols = new Map();
    for (const n of g.nodes) {
      const d = n.kind === 'OutputPBR' ? Math.max(depth.get(n.id) || 1, 1) : (depth.get(n.id) || 0);
      if (!cols.has(d)) cols.set(d, []);
      cols.get(d).push(n);
    }
    for (const [d, arr] of cols.entries()) {
      arr.forEach((n, i) => {
        n.x = 24 + d * 205;
        n.y = 24 + i * 178;
      });
    }
    return g;
  }

  function computeHistogramBins(rgbaBuf, bins = 48) {
    const r = new Uint32Array(bins), g = new Uint32Array(bins), b = new Uint32Array(bins), l = new Uint32Array(bins);
    if (!rgbaBuf || !rgbaBuf.length) return { r, g, b, l, maxCount: 1 };
    for (let i = 0; i < rgbaBuf.length; i += 4) {
      const rv = rgbaBuf[i], gv = rgbaBuf[i + 1], bv = rgbaBuf[i + 2];
      const lv = Math.round(0.2126 * rv + 0.7152 * gv + 0.0722 * bv);
      r[Math.min(bins - 1, (rv * bins) >> 8)]++;
      g[Math.min(bins - 1, (gv * bins) >> 8)]++;
      b[Math.min(bins - 1, (bv * bins) >> 8)]++;
      l[Math.min(bins - 1, (lv * bins) >> 8)]++;
    }
    let maxCount = 1;
    for (let i = 0; i < bins; i++) {
      if (r[i] > maxCount) maxCount = r[i];
      if (g[i] > maxCount) maxCount = g[i];
      if (b[i] > maxCount) maxCount = b[i];
    }
    return { r, g, b, l, maxCount };
  }

  return {
    NODE_DEFS,
    PORT_COLORS,
    GRAPH_PRESETS,
    BLEND_MODES,
    blendCh,
    blendRgb32,
    resolveKind,
    createGraph,
    normalizeGraph,
    wouldCreateCycle,
    addNode,
    removeNode,
    connectWire,
    disconnectWire,
    evaluateGraph,
    emitGraphWgsl,
    autoLayoutGraph,
    computeHistogramBins,
    clearCache,
  };
});
