// ============================================================================
// FM Engine — Environment, GI & PBR Layered Material Helpers
// Shared pure logic for Browser Web Editor & Node unit tests.
// Inspired by Godot Environment, TextureCraft (layer stack + smart masks),
// and MaterialCraft / Material Maker (node graph & WGSL shader export).
// ============================================================================
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory(root);
  } else {
    root.FMEnvMatHelpers = factory(root);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (root) {
  'use strict';

  const DEG2RAD = Math.PI / 180;
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  const lerp = (a, b, t) => a + (b - a) * t;
  const lerp3 = (a, b, t) => [lerp(a[0], b[0], t), lerp(a[1], b[1], t), lerp(a[2], b[2], t)];
  const deepClone = (v) => JSON.parse(JSON.stringify(v));

  // ------------------------------------------------------------------ Environment & GI
  const ENV_PRESETS = {
    studio: {
      skyEnabled: false,
      skyPreset: 'studio',
      zenithColor: [0.14, 0.17, 0.23],
      horizonColor: [0.22, 0.26, 0.34],
      groundColor: [0.09, 0.10, 0.13],
      sunColor: [1.0, 0.96, 0.90],
      sunElevation: 38,
      sunAzimuth: 140,
      sunEnergy: 1.5,
      rayleigh: 1.2,
      mie: 0.004,
      mieG: 0.78,
      cloudsEnabled: false,
      cloudCoverage: 0.35,
      cloudDensity: 0.7,
      cloudSpeed: 0.2,
      weatherType: 'clear',
      weatherIntensity: 0.0,
      giMode: 'ibl',
      giBounces: 2,
      giIntensity: 1.0,
      ptSamplesPerPixel: 8,
      ptDenoiser: true,
      ptTemporalReuse: true,
      tonemap: 'aces',
      exposure: 1.08,
      bloomIntensity: 0.22,
      bloomThreshold: 0.85,
      fogDensity: 0.0,
      fogColor: [0.15, 0.18, 0.24],
      ssaoEnabled: true,
      vignette: 0.10,
    },
    clear_day: {
      skyEnabled: true,
      skyPreset: 'clear_day',
      zenithColor: [0.16, 0.42, 0.88],
      horizonColor: [0.64, 0.82, 0.98],
      groundColor: [0.26, 0.24, 0.21],
      sunColor: [1.0, 0.96, 0.88],
      sunElevation: 34,
      sunAzimuth: 145,
      sunEnergy: 1.9,
      rayleigh: 1.65,
      mie: 0.006,
      mieG: 0.80,
      cloudsEnabled: true,
      cloudCoverage: 0.38,
      cloudDensity: 0.75,
      cloudSpeed: 0.25,
      weatherType: 'clear',
      weatherIntensity: 0.0,
      giMode: 'voxel_gi',
      giBounces: 3,
      giIntensity: 1.15,
      ptSamplesPerPixel: 16,
      ptDenoiser: true,
      ptTemporalReuse: true,
      tonemap: 'aces',
      exposure: 0.96,
      bloomIntensity: 0.28,
      bloomThreshold: 0.85,
      fogDensity: 0.0035,
      fogColor: [0.64, 0.79, 0.94],
      ssaoEnabled: true,
      vignette: 0.08,
    },
    sunset: {
      skyEnabled: true,
      skyPreset: 'sunset',
      zenithColor: [0.17, 0.16, 0.38],
      horizonColor: [0.96, 0.50, 0.26],
      groundColor: [0.24, 0.15, 0.18],
      sunColor: [1.0, 0.62, 0.34],
      sunElevation: 6,
      sunAzimuth: 160,
      sunEnergy: 2.1,
      rayleigh: 3.1,
      mie: 0.024,
      mieG: 0.88,
      cloudsEnabled: true,
      cloudCoverage: 0.52,
      cloudDensity: 0.90,
      cloudSpeed: 0.3,
      weatherType: 'clear',
      weatherIntensity: 0.0,
      giMode: 'sdfgi',
      giBounces: 4,
      giIntensity: 1.30,
      ptSamplesPerPixel: 24,
      ptDenoiser: true,
      ptTemporalReuse: true,
      tonemap: 'agx',
      exposure: 1.05,
      bloomIntensity: 0.42,
      bloomThreshold: 0.78,
      fogDensity: 0.006,
      fogColor: [0.80, 0.47, 0.35],
      ssaoEnabled: true,
      vignette: 0.16,
    },
    night: {
      skyEnabled: true,
      skyPreset: 'night',
      zenithColor: [0.02, 0.03, 0.09],
      horizonColor: [0.07, 0.12, 0.24],
      groundColor: [0.03, 0.04, 0.07],
      sunColor: [0.58, 0.72, 1.0],
      sunElevation: -6,
      sunAzimuth: 205,
      sunEnergy: 0.65,
      rayleigh: 0.35,
      mie: 0.003,
      mieG: 0.75,
      cloudsEnabled: true,
      cloudCoverage: 0.28,
      cloudDensity: 0.45,
      cloudSpeed: 0.18,
      weatherType: 'clear',
      weatherIntensity: 0.0,
      giMode: 'ibl',
      giBounces: 2,
      giIntensity: 0.85,
      ptSamplesPerPixel: 16,
      ptDenoiser: true,
      ptTemporalReuse: true,
      tonemap: 'aces',
      exposure: 0.92,
      bloomIntensity: 0.34,
      bloomThreshold: 0.72,
      fogDensity: 0.007,
      fogColor: [0.05, 0.08, 0.16],
      ssaoEnabled: true,
      vignette: 0.22,
    },
    overcast: {
      skyEnabled: true,
      skyPreset: 'overcast',
      zenithColor: [0.35, 0.40, 0.47],
      horizonColor: [0.58, 0.62, 0.68],
      groundColor: [0.22, 0.23, 0.25],
      sunColor: [0.92, 0.94, 0.98],
      sunElevation: 24,
      sunAzimuth: 120,
      sunEnergy: 1.15,
      rayleigh: 0.9,
      mie: 0.018,
      mieG: 0.70,
      cloudsEnabled: true,
      cloudCoverage: 0.86,
      cloudDensity: 1.25,
      cloudSpeed: 0.35,
      weatherType: 'rain',
      weatherIntensity: 0.45,
      giMode: 'voxel_gi',
      giBounces: 3,
      giIntensity: 1.10,
      ptSamplesPerPixel: 16,
      ptDenoiser: true,
      ptTemporalReuse: true,
      tonemap: 'neutral',
      exposure: 1.0,
      bloomIntensity: 0.16,
      bloomThreshold: 0.88,
      fogDensity: 0.011,
      fogColor: [0.52, 0.56, 0.62],
      ssaoEnabled: true,
      vignette: 0.12,
    },
  };

  function createDefaultEnvironment(preset = 'studio') {
    const base = ENV_PRESETS[preset] || ENV_PRESETS.studio;
    return deepClone(base);
  }

  function applyEnvPreset(env, preset) {
    if (preset === 'custom') {
      env.skyPreset = 'custom';
      env.skyEnabled = true;
      return env;
    }
    const base = ENV_PRESETS[preset] || ENV_PRESETS.studio;
    return Object.assign(env, deepClone(base));
  }

  function sanitizeColor(c, def) {
    if (!Array.isArray(c) || c.length < 3) return def.slice();
    return [clamp(Number(c[0]) || 0, 0, 1), clamp(Number(c[1]) || 0, 0, 1), clamp(Number(c[2]) || 0, 0, 1)];
  }

  function sanitizeEnvironment(raw, base) {
    const out = Object.assign(createDefaultEnvironment('studio'), base || {}, raw || {});
    out.skyEnabled = !!out.skyEnabled;
    out.zenithColor = sanitizeColor(out.zenithColor, [0.16, 0.42, 0.88]);
    out.horizonColor = sanitizeColor(out.horizonColor, [0.64, 0.82, 0.98]);
    out.groundColor = sanitizeColor(out.groundColor, [0.26, 0.24, 0.21]);
    out.sunColor = sanitizeColor(out.sunColor, [1.0, 0.96, 0.88]);
    out.fogColor = sanitizeColor(out.fogColor, [0.55, 0.66, 0.78]);
    out.sunElevation = clamp(Number(out.sunElevation) || 0, -45, 90);
    out.sunAzimuth = ((Number(out.sunAzimuth) || 0) % 360 + 360) % 360;
    out.sunEnergy = clamp(Number(out.sunEnergy ?? 1.5), 0, 12);
    out.rayleigh = clamp(Number(out.rayleigh ?? 1.5), 0, 8);
    out.mie = clamp(Number(out.mie ?? 0.006), 0, 0.15);
    out.mieG = clamp(Number(out.mieG ?? 0.8), 0, 0.99);
    out.cloudsEnabled = !!out.cloudsEnabled;
    out.cloudCoverage = clamp(Number(out.cloudCoverage ?? 0.35), 0, 1);
    out.cloudDensity = clamp(Number(out.cloudDensity ?? 0.75), 0, 2);
    out.cloudSpeed = clamp(Number(out.cloudSpeed ?? 0.25), 0, 3);
    out.weatherIntensity = clamp(Number(out.weatherIntensity ?? 0), 0, 1);
    out.giBounces = Math.round(clamp(Number(out.giBounces ?? 2), 1, 8));
    out.giIntensity = clamp(Number(out.giIntensity ?? 1.0), 0, 4);
    out.ptSamplesPerPixel = Math.round(clamp(Number(out.ptSamplesPerPixel ?? 16), 1, 64));
    out.ptDenoiser = !!out.ptDenoiser;
    out.ptTemporalReuse = !!out.ptTemporalReuse;
    out.exposure = clamp(Number(out.exposure ?? 1.05), 0.1, 4);
    out.bloomIntensity = clamp(Number(out.bloomIntensity ?? 0.22), 0, 3);
    out.bloomThreshold = clamp(Number(out.bloomThreshold ?? 0.85), 0.1, 2);
    out.fogDensity = clamp(Number(out.fogDensity ?? 0), 0, 0.1);
    out.ssaoEnabled = !!out.ssaoEnabled;
    out.vignette = clamp(Number(out.vignette ?? 0.1), 0, 1);
    return out;
  }

  function sunDirectionFromAngles(elevDeg, azimDeg) {
    const e = Number(elevDeg) * DEG2RAD;
    const a = Number(azimDeg) * DEG2RAD;
    const ce = Math.cos(e);
    return [ce * Math.sin(a), Math.sin(e), ce * Math.cos(a)];
  }

  function sunEulerDeg(elevDeg, azimDeg) {
    return [-Number(elevDeg || 28), Number(azimDeg || 145) - 180, 0];
  }

  function evaluateGIKernel(env) {
    const e = sanitizeEnvironment(env);
    if (e.giMode === 'disabled') {
      return {
        mode: 'disabled',
        bounces: 0,
        directEnergy: e.sunEnergy,
        bounceGain: 1.0,
        totalIndirectEnergy: 0,
        skyFill: e.horizonColor.slice(),
        groundFill: e.groundColor.slice(),
      };
    }
    const albedoReflect = 0.55;
    let bounceGain = 1.0;
    let term = 1.0;
    for (let b = 2; b <= e.giBounces; b++) {
      term *= albedoReflect;
      bounceGain += term;
    }
    const modeBoost = e.giMode === 'path_tracing' ? 1.25 : e.giMode === 'sdfgi' ? 1.12 : e.giMode === 'voxel_gi' ? 1.05 : 0.85;
    const skyAvg = lerp3(e.zenithColor, e.horizonColor, 0.55);
    const sunMix = clamp(Math.sin(Math.max(0.05, e.sunElevation * DEG2RAD)), 0.15, 1.0);
    const skyFill = [
      clamp(lerp(skyAvg[0], e.sunColor[0], 0.25 * sunMix) * e.giIntensity * (0.65 + 0.15 * bounceGain), 0, 2.5),
      clamp(lerp(skyAvg[1], e.sunColor[1], 0.25 * sunMix) * e.giIntensity * (0.65 + 0.15 * bounceGain), 0, 2.5),
      clamp(lerp(skyAvg[2], e.sunColor[2], 0.25 * sunMix) * e.giIntensity * (0.65 + 0.15 * bounceGain), 0, 2.5),
    ];
    const groundFill = [
      clamp(lerp(e.groundColor[0], e.sunColor[0] * 0.45, 0.22 * bounceGain) * e.giIntensity, 0, 2.0),
      clamp(lerp(e.groundColor[1], e.sunColor[1] * 0.45, 0.22 * bounceGain) * e.giIntensity, 0, 2.0),
      clamp(lerp(e.groundColor[2], e.sunColor[2] * 0.45, 0.22 * bounceGain) * e.giIntensity, 0, 2.0),
    ];
    const totalIndirectEnergy = Number((e.sunEnergy * 0.35 * bounceGain * modeBoost * e.giIntensity).toFixed(3));
    return {
      mode: e.giMode,
      bounces: e.giBounces,
      directEnergy: e.sunEnergy,
      bounceGain: Number(bounceGain.toFixed(3)),
      totalIndirectEnergy,
      skyFill,
      groundFill,
    };
  }

  // ------------------------------------------------------------------ Layered Material & Nodes
  const LAYER_PATTERNS = ['solid', 'fbm', 'checker', 'brick', 'worley', 'stripes', 'grunge', 'ripples', 'decal'];
  const BLEND_MODES = ['normal', 'multiply', 'screen', 'overlay', 'add', 'subtract', 'soft_light', 'linear_burn', 'height_blend'];
  const MASK_TYPES = ['none', 'edge_wear', 'cavity_dirt', 'slope', 'noise', 'checker'];
  const CHANNEL_KEYS = ['color', 'metal', 'rough', 'normal', 'height', 'alpha', 'emissive'];
  const MATERIAL_PRESETS = ['clean_pbr', 'mossy_brick', 'brushed_steel', 'aged_wood', 'volcanic_rock', 'painted_metal'];

  function normalizeLayerChannels(layer) {
    const src = (layer && layer.channels && typeof layer.channels === 'object') ? layer.channels : {};
    return {
      color: src.color !== false,
      metal: src.metal !== false,
      rough: src.rough !== false,
      normal: src.normal !== false,
      height: src.height !== false,
      alpha: src.alpha !== false,
      emissive: !!src.emissive,
    };
  }

  function createMaterial(preset = 'clean_pbr', id = 'mat_1', name = '') {
    const p = MATERIAL_PRESETS.includes(preset) ? preset : 'clean_pbr';
    const mat = {
      id: id || 'mat_1',
      name: name || (
        p === 'mossy_brick' ? 'Mossy Brick' :
        p === 'brushed_steel' ? 'Brushed Steel' :
        p === 'aged_wood' ? 'Aged Timber' :
        p === 'volcanic_rock' ? 'Volcanic Basalt' :
        p === 'painted_metal' ? 'Weathered Paint' : 'Standard PBR'
      ),
      preset: p,
      uvScale: 2.0,
      normalStrength: 1.4,
      aoStrength: 0.75,
      emissive: [0, 0, 0],
      emissiveEnergy: 0.0,
      seed: 42,
      version: 1,
      layers: [],
      useGraph: false,
      graphNodes: (root && root.FMMaterialGraphEngine)
        ? root.FMMaterialGraphEngine.createGraph(p).nodes
        : [
            { id: 'noise', kind: 'FBMNoise', title: 'Base Noise', x: 24, y: 60, params: { scale: 4, octaves: 4, gain: 0.5, seed: 42 } },
            { id: 'ramp', kind: 'ColorRamp', title: 'Surface Tint', x: 240, y: 60, params: { colorA: [0.42, 0.52, 0.68], colorB: [0.68, 0.76, 0.88], posA: 0.15, posB: 0.85 } },
            { id: 'out', kind: 'OutputPBR', title: 'PBR Output', x: 470, y: 80, params: { albedo: [0.56, 0.66, 0.80], roughness: 0.42, metallic: 0.12, normalStrength: 1.4 } },
          ],
      graphWires: (root && root.FMMaterialGraphEngine)
        ? root.FMMaterialGraphEngine.createGraph(p).wires
        : [
            { from: 'noise', out: 'out', to: 'ramp', in: 'in' },
            { from: 'ramp', out: 'out', to: 'out', in: 'albedo' },
            { from: 'noise', out: 'out', to: 'out', in: 'height' },
          ],
    };

    if (p === 'mossy_brick') {
      mat.layers = [
        { id: 'l1', name: 'Kiln Brick Base', enabled: true, pattern: 'brick', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 3.0, maskThreshold: 0.4, maskSoftness: 0.25, color: [0.62, 0.27, 0.20], roughness: 0.78, metallic: 0.0, height: 0.65, ao: 0.9 },
        { id: 'l2', name: 'Mortar & Dirt', enabled: true, pattern: 'fbm', blendMode: 'multiply', maskType: 'cavity_dirt', opacity: 0.75, scale: 5.0, maskThreshold: 0.45, maskSoftness: 0.22, color: [0.46, 0.44, 0.40], roughness: 0.94, metallic: 0.0, height: 0.25, ao: 0.6 },
        { id: 'l3', name: 'Surface Moss', enabled: true, pattern: 'worley', blendMode: 'height_blend', maskType: 'slope', opacity: 0.85, scale: 4.5, maskThreshold: 0.42, maskSoftness: 0.20, color: [0.22, 0.48, 0.18], roughness: 0.86, metallic: 0.0, height: 0.78, ao: 0.85 },
      ];
    } else if (p === 'brushed_steel') {
      mat.layers = [
        { id: 'l1', name: 'Machined Steel', enabled: true, pattern: 'stripes', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 8.0, maskThreshold: 0.5, maskSoftness: 0.2, color: [0.76, 0.79, 0.84], roughness: 0.26, metallic: 0.95, height: 0.52, ao: 1.0 },
        { id: 'l2', name: 'Micro Scratches', enabled: true, pattern: 'grunge', blendMode: 'soft_light', maskType: 'edge_wear', opacity: 0.55, scale: 6.0, maskThreshold: 0.48, maskSoftness: 0.2, color: [0.88, 0.90, 0.93], roughness: 0.18, metallic: 1.0, height: 0.60, ao: 0.95 },
        { id: 'l3', name: 'Oil Patina', enabled: true, pattern: 'fbm', blendMode: 'multiply', maskType: 'cavity_dirt', opacity: 0.45, scale: 4.0, maskThreshold: 0.45, maskSoftness: 0.25, color: [0.42, 0.40, 0.36], roughness: 0.62, metallic: 0.35, height: 0.48, ao: 0.75 },
      ];
    } else if (p === 'aged_wood') {
      mat.layers = [
        { id: 'l1', name: 'Timber Grain', enabled: true, pattern: 'stripes', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 4.0, maskThreshold: 0.5, maskSoftness: 0.2, color: [0.48, 0.30, 0.17], roughness: 0.72, metallic: 0.0, height: 0.55, ao: 0.92 },
        { id: 'l2', name: 'Knot Variation', enabled: true, pattern: 'fbm', blendMode: 'overlay', maskType: 'noise', opacity: 0.65, scale: 3.5, maskThreshold: 0.5, maskSoftness: 0.3, color: [0.32, 0.19, 0.10], roughness: 0.80, metallic: 0.0, height: 0.42, ao: 0.80 },
      ];
    } else if (p === 'volcanic_rock') {
      mat.layers = [
        { id: 'l1', name: 'Basalt Crust', enabled: true, pattern: 'worley', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 4.0, maskThreshold: 0.5, maskSoftness: 0.2, color: [0.19, 0.19, 0.22], roughness: 0.88, metallic: 0.04, height: 0.58, ao: 0.82 },
        { id: 'l2', name: 'Ember Veins', enabled: true, pattern: 'grunge', blendMode: 'add', maskType: 'cavity_dirt', opacity: 0.80, scale: 5.0, maskThreshold: 0.58, maskSoftness: 0.15, color: [0.95, 0.34, 0.08], roughness: 0.45, metallic: 0.0, height: 0.20, ao: 1.0 },
      ];
      mat.emissive = [0.95, 0.28, 0.06];
      mat.emissiveEnergy = 0.45;
    } else if (p === 'painted_metal') {
      mat.layers = [
        { id: 'l1', name: 'Bare Alloy', enabled: true, pattern: 'fbm', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 5.0, maskThreshold: 0.5, maskSoftness: 0.2, color: [0.70, 0.74, 0.78], roughness: 0.28, metallic: 0.92, height: 0.45, ao: 1.0 },
        { id: 'l2', name: 'Industrial Coat', enabled: true, pattern: 'solid', blendMode: 'height_blend', maskType: 'edge_wear', opacity: 0.92, scale: 3.0, maskThreshold: 0.36, maskSoftness: 0.16, color: [0.22, 0.54, 0.76], roughness: 0.42, metallic: 0.08, height: 0.72, ao: 0.95 },
        { id: 'l3', name: 'Oxide Rust', enabled: true, pattern: 'grunge', blendMode: 'normal', maskType: 'cavity_dirt', opacity: 0.55, scale: 6.0, maskThreshold: 0.52, maskSoftness: 0.18, color: [0.56, 0.25, 0.12], roughness: 0.90, metallic: 0.05, height: 0.60, ao: 0.78 },
      ];
    } else {
      mat.layers = [
        { id: 'l1', name: 'Base Coat', enabled: true, pattern: 'fbm', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 2.5, maskThreshold: 0.5, maskSoftness: 0.25, color: [0.56, 0.66, 0.80], roughness: 0.42, metallic: 0.12, height: 0.50, ao: 0.96 },
      ];
    }
    return mat;
  }

  // Fast deterministic 2D noise helpers for PBR map synthesis
  function hash2(ix, iy, seed) {
    let n = (ix * 374761393 + iy * 668265263 + seed * 1442695041) | 0;
    n = Math.imul(n ^ (n >>> 13), 1274126177);
    return ((n ^ (n >>> 16)) >>> 0) / 4294967295;
  }
  function smoothNoise(x, y, seed) {
    const ix = Math.floor(x), iy = Math.floor(y);
    const fx = x - ix, fy = y - iy;
    const ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    const a = hash2(ix, iy, seed), b = hash2(ix + 1, iy, seed);
    const c = hash2(ix, iy + 1, seed), d = hash2(ix + 1, iy + 1, seed);
    return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
  }
  function fbm2(x, y, seed, octaves = 4) {
    let sum = 0, amp = 0.5, freq = 1.0, norm = 0;
    for (let o = 0; o < octaves; o++) {
      sum += smoothNoise(x * freq, y * freq, seed + o * 17) * amp;
      norm += amp;
      amp *= 0.5;
      freq *= 2.02;
    }
    return sum / (norm || 1);
  }
  function evalPattern(pattern, u, v, scale, seed) {
    const x = u * scale, y = v * scale;
    switch (pattern) {
      case 'solid': return 0.72;
      case 'checker': return ((Math.floor(x * 2) + Math.floor(y * 2)) & 1) ? 0.88 : 0.16;
      case 'brick': {
        const row = Math.floor(y * 2.0);
        const bx = x * 1.0 + (row & 1 ? 0.5 : 0.0);
        const fx = bx - Math.floor(bx);
        const fy = (y * 2.0) - row;
        const mortar = fx < 0.06 || fx > 0.94 || fy < 0.08 || fy > 0.92;
        return mortar ? 0.12 : (0.72 + 0.22 * hash2(Math.floor(bx), row, seed));
      }
      case 'stripes': return 0.5 + 0.42 * Math.sin(x * Math.PI * 2 + fbm2(x * 0.5, y * 1.5, seed, 3) * 3.0);
      case 'worley': {
        const ix = Math.floor(x), iy = Math.floor(y);
        let minD = 9.0;
        for (let oy = -1; oy <= 1; oy++) {
          for (let ox = -1; ox <= 1; ox++) {
            const cx = ix + ox + hash2(ix + ox, iy + oy, seed);
            const cy = iy + oy + hash2(ix + ox, iy + oy, seed + 53);
            const d = Math.hypot(x - cx, y - cy);
            if (d < minD) minD = d;
          }
        }
        return clamp(1.0 - minD * 1.15, 0, 1);
      }
      case 'grunge': return clamp(fbm2(x * 1.3, y * 1.3, seed + 11, 4) * 0.7 + smoothNoise(x * 4.5, y * 4.5, seed + 29) * 0.3, 0, 1);
      case 'ripples': {
        const r = Math.hypot(u - 0.5, v - 0.5) * scale * 4.0;
        return 0.5 + 0.45 * Math.sin(r + fbm2(x, y, seed, 2) * 1.2);
      }
      case 'fbm':
      default:
        return fbm2(x, y, seed, 4);
    }
  }
  function evalMask(maskType, u, v, prevH, patVal, threshold, softness, seed) {
    if (maskType === 'none') return 1.0;
    const edge0 = clamp(threshold - softness, 0, 1);
    const edge1 = clamp(threshold + softness, edge0 + 0.001, 1.01);
    const smooth = (x) => { const t = clamp((x - edge0) / (edge1 - edge0), 0, 1); return t * t * (3 - 2 * t); };
    if (maskType === 'edge_wear') return smooth(prevH * 0.75 + patVal * 0.25);
    if (maskType === 'cavity_dirt') return smooth(1.0 - prevH * 0.85 + patVal * 0.15);
    if (maskType === 'slope') return smooth(clamp(1.0 - Math.abs(prevH - 0.5) * 1.6 + patVal * 0.4, 0, 1));
    if (maskType === 'checker') return ((Math.floor(u * 6) + Math.floor(v * 6)) & 1) ? 0.9 : 0.1;
    if (maskType === 'noise') return smooth(fbm2(u * 5.0, v * 5.0, seed + 71, 3));
    return 1.0;
  }
  function blendScalar(mode, base, top, t, hBase, hTop) {
    let out = top;
    switch (mode) {
      case 'multiply': out = base * top; break;
      case 'screen': out = 1 - (1 - base) * (1 - top); break;
      case 'overlay': out = base < 0.5 ? 2 * base * top : 1 - 2 * (1 - base) * (1 - top); break;
      case 'add': out = clamp(base + top, 0, 1); break;
      case 'subtract': out = clamp(base - top, 0, 1); break;
      case 'linear_burn': out = clamp(base + top - 1.0, 0, 1); break;
      case 'soft_light': out = lerp(base, base * (1 - (1 - base) * (1 - 2 * top)), 0.85); break;
      case 'height_blend': return hTop * t >= hBase * (1 - t) ? lerp(base, top, Math.min(1, t * 1.2)) : base;
      case 'normal':
      default: out = top; break;
    }
    return lerp(base, out, t);
  }

  function renderDecalBuffer(L, W, H) {
    if (typeof document === 'undefined' || !L) return null;
    const text = String(L.decalText || L.text || 'FM').slice(0, 48);
    if (!text) return null;
    try {
      const cv = document.createElement('canvas');
      cv.width = W; cv.height = H;
      const ctx = cv.getContext('2d');
      if (!ctx) return null;
      ctx.clearRect(0, 0, W, H);
      const fam = L.decalFont === 'mono' ? 'monospace' : L.decalFont === 'serif' ? 'Georgia, serif' : 'system-ui, sans-serif';
      const weight = L.decalBold !== false ? '700' : '400';
      const px = Math.max(10, Math.round(W * clamp(Number(L.decalScale) || 0.24, 0.08, 0.65)));
      ctx.font = `${weight} ${px}px ${fam}`;
      ctx.textAlign = (L.decalAlign === 'left' || L.decalAlign === 'right') ? L.decalAlign : 'center';
      ctx.textBaseline = 'middle';
      const x = ctx.textAlign === 'left' ? Math.round(W * 0.08) : ctx.textAlign === 'right' ? Math.round(W * 0.92) : Math.round(W * 0.5);
      const y = Math.round(H * 0.5);
      if (L.decalStroke) {
        ctx.lineWidth = Math.max(2, Math.round(px * 0.14));
        ctx.strokeStyle = 'rgba(0,0,0,0.85)';
        ctx.strokeText(text, x, y);
      }
      ctx.fillStyle = '#ffffff';
      ctx.fillText(text, x, y);
      return ctx.getImageData(0, 0, W, H).data;
    } catch (_) {
      return null;
    }
  }

  function synthesizeMaterialMaps(mat, size = 128) {
    const W = Math.max(8, size | 0), H = W;
    const total = W * H;
    const albedo = new Uint8Array(total * 4);
    const normal = new Uint8Array(total * 4);
    const roughness = new Uint8Array(total * 4);
    const metallic = new Uint8Array(total * 4);
    const ao = new Uint8Array(total * 4);
    const height = new Uint8Array(total * 4);
    const hScalar = new Float32Array(total);

    const uvScale = Number(mat && mat.uvScale) || 1.0;
    const seed = Number(mat && mat.seed) || 42;
    const rawLayers = (mat && Array.isArray(mat.layers) ? mat.layers : []).filter((l) => l && l.enabled !== false && l.visible !== false);
    const hasSolo = rawLayers.some((l) => !!l.solo);
    const layers = hasSolo ? rawLayers.filter((l) => !!l.solo) : rawLayers;
    const layerMeta = layers.map((L) => ({
      L,
      ch: normalizeLayerChannels(L),
      decalBuf: (L.kind === 'decal' || L.pattern === 'decal') ? renderDecalBuffer(L, W, H) : null,
      fill: clamp(Number(L.fill ?? 1.0), 0, 1),
    }));
    const emissive = new Uint8Array(total * 4);

    for (let y = 0; y < H; y++) {
      const v = y / H;
      for (let x = 0; x < W; x++) {
        const u = x / W;
        const idx = y * W + x;
        const p4 = idx * 4;
        // Safe order-independent fallback PBR baseline
        let r = 0.5, g = 0.5, b = 0.5, rough = 0.5, met = 0.0, hAcc = 0.5, aoAcc = 1.0, alp = 1.0, emR = 0.0, emG = 0.0, emB = 0.0;
        let hasColorBase = false;
        for (let li = 0; li < layerMeta.length; li++) {
          const { L, ch, decalBuf, fill } = layerMeta[li];
          const isDecal = L.kind === 'decal' || L.pattern === 'decal';
          const pat = isDecal
            ? (decalBuf ? decalBuf[p4 + 3] / 255 : 0.0)
            : evalPattern(L.pattern || 'fbm', u, v, (Number(L.scale) || 2.0) * uvScale, seed + li * 31);
          const col = Array.isArray(L.color) ? L.color : [0.7, 0.7, 0.7];
          const shade = isDecal ? 1.0 : (0.76 + 0.42 * pat);
          const lr = clamp(col[0] * shade, 0, 1);
          const lg = clamp(col[1] * shade, 0, 1);
          const lb = clamp(col[2] * shade, 0, 1);
          const lRough = clamp((Number(L.roughness ?? 0.5)) * (isDecal ? 1.0 : (0.85 + 0.3 * (1 - pat))), 0.04, 1);
          const lMet = clamp(Number(L.metallic ?? 0.0), 0, 1);
          const lH = clamp((Number(L.height ?? 0.5)) * (isDecal ? 1.0 : (0.65 + 0.55 * pat)), 0, 1);
          const lAo = clamp(Number(L.ao ?? 0.95) * (isDecal ? 1.0 : (0.82 + 0.18 * pat)), 0.1, 1);

          let m = L.maskEnabled === false ? 1.0 : evalMask(L.maskType || 'none', u, v, hAcc, pat, Number(L.maskThreshold ?? 0.45), Number(L.maskSoftness ?? 0.2), seed + li * 19);
          if (L.maskInvert) m = 1.0 - m;
          const cov = isDecal ? pat : 1.0;
          const alpha = clamp(Number(L.opacity ?? 1.0) * fill * m * cov, 0, 1);
          if (alpha <= 1e-4) continue;
          const bm = L.blendMode || 'normal';

          if (ch.color) {
            if (!hasColorBase && bm === 'normal' && !isDecal && m >= 0.99 && alpha >= 0.99) {
              r = lr; g = lg; b = lb;
            } else if (!hasColorBase && !isDecal) {
              r = lerp(r, lr, alpha); g = lerp(g, lg, alpha); b = lerp(b, lb, alpha);
            } else {
              r = blendScalar(bm, r, lr, alpha, hAcc, lH);
              g = blendScalar(bm, g, lg, alpha, hAcc, lH);
              b = blendScalar(bm, b, lb, alpha, hAcc, lH);
            }
            hasColorBase = true;
          }
          if (ch.rough) rough = lerp(rough, lRough, alpha);
          if (ch.metal) met = lerp(met, lMet, alpha);
          if (ch.height || ch.normal) {
            hAcc = lerp(hAcc, lH, alpha);
            aoAcc = Math.min(aoAcc, lerp(aoAcc, lAo, alpha));
          }
          if (ch.alpha && isDecal) alp = clamp(Math.max(alp, alpha), 0, 1);
          if (ch.emissive) {
            emR = clamp(emR + lr * alpha, 0, 1);
            emG = clamp(emG + lg * alpha, 0, 1);
            emB = clamp(emB + lb * alpha, 0, 1);
          }
        }
        hScalar[idx] = hAcc;
        albedo[p4] = Math.round(clamp(r, 0, 1) * 255);
        albedo[p4 + 1] = Math.round(clamp(g, 0, 1) * 255);
        albedo[p4 + 2] = Math.round(clamp(b, 0, 1) * 255);
        albedo[p4 + 3] = Math.round(clamp(alp, 0, 1) * 255);

        const r8 = Math.round(clamp(rough, 0, 1) * 255);
        roughness[p4] = r8; roughness[p4 + 1] = r8; roughness[p4 + 2] = r8; roughness[p4 + 3] = 255;

        const m8 = Math.round(clamp(met, 0, 1) * 255);
        metallic[p4] = m8; metallic[p4 + 1] = m8; metallic[p4 + 2] = m8; metallic[p4 + 3] = 255;

        const aoStr = clamp(Number(mat && mat.aoStrength) || 0.75, 0, 2);
        const a8 = Math.round(clamp(lerp(1.0, aoAcc * (0.7 + 0.3 * hAcc), aoStr), 0, 1) * 255);
        ao[p4] = a8; ao[p4 + 1] = a8; ao[p4 + 2] = a8; ao[p4 + 3] = 255;

        const h8 = Math.round(clamp(hAcc, 0, 1) * 255);
        height[p4] = h8; height[p4 + 1] = h8; height[p4 + 2] = h8; height[p4 + 3] = 255;

        emissive[p4] = Math.round(emR * 255);
        emissive[p4 + 1] = Math.round(emG * 255);
        emissive[p4 + 2] = Math.round(emB * 255);
        emissive[p4 + 3] = 255;
      }
    }

    // Sobel normal map pass
    const nStr = clamp(Number(mat && mat.normalStrength) || 1.4, 0, 6) * 2.5;
    const sampleH = (x, y) => hScalar[((y + H) % H) * W + ((x + W) % W)];
    for (let y = 0; y < H; y++) {
      for (let x = 0; x < W; x++) {
        const tl = sampleH(x - 1, y - 1), t = sampleH(x, y - 1), tr = sampleH(x + 1, y - 1);
        const l = sampleH(x - 1, y), r = sampleH(x + 1, y);
        const bl = sampleH(x - 1, y + 1), b = sampleH(x, y + 1), br = sampleH(x + 1, y + 1);
        const dx = (tr + 2 * r + br) - (tl + 2 * l + bl);
        const dy = (bl + 2 * b + br) - (tl + 2 * t + tr);
        let nx = -dx * nStr, ny = -dy * nStr, nz = 1.0;
        const len = Math.hypot(nx, ny, nz) || 1;
        nx /= len; ny /= len; nz /= len;
        const p4 = (y * W + x) * 4;
        normal[p4] = Math.round((nx * 0.5 + 0.5) * 255);
        normal[p4 + 1] = Math.round((ny * 0.5 + 0.5) * 255);
        normal[p4 + 2] = Math.round((nz * 0.5 + 0.5) * 255);
        normal[p4 + 3] = 255;
      }
    }

    return {
      size: W,
      width: W,
      height: H,
      version: Number(mat && mat.version) || 1,
      albedo,
      normal,
      roughness,
      metallic,
      ao,
      heightMap: height,
      emissive,
    };
  }

  function emitMaterialWgsl(mat) {
    const layers = (mat && mat.layers) || [];
    const lines = [
      '// FM Engine — MaterialCraft / TextureCraft Generated WGSL PBR Shader',
      '// Material: ' + (mat ? mat.name : 'Standard PBR'),
      'struct MaterialUniforms {',
      '  uv_scale: f32,',
      '  normal_strength: f32,',
      '  ao_strength: f32,',
      '  emissive_energy: f32,',
      '};',
      '@group(0) @binding(0) var<uniform> u_mat: MaterialUniforms;',
      'fn eval_pbr_surface(uv: vec2<f32>) -> vec4<f32> {',
      '  var col = vec3<f32>(0.5, 0.5, 0.5);',
    ];
    layers.forEach((L, i) => {
      const c = L.color || [0.7, 0.7, 0.7];
      lines.push(`  // Layer ${i + 1}: ${L.name} [${L.pattern} | blend=${L.blendMode} | mask=${L.maskType}]`);
      lines.push(`  let l${i}_col = vec3<f32>(${c[0].toFixed(3)}, ${c[1].toFixed(3)}, ${c[2].toFixed(3)});`);
      lines.push(`  col = mix(col, l${i}_col, ${Number(L.opacity ?? 1).toFixed(3)});`);
    });
    lines.push('  return vec4<f32>(col, 1.0);', '}');
    return lines.join('\n');
  }

  // Minimal valid uncompressed PNG encoder for pure JS RGBA8 PBR map export
  const PNG_CRC_T = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
    PNG_CRC_T[i] = c >>> 0;
  }
  function crc32Bytes(buf) {
    let c = 0xffffffff;
    for (let i = 0; i < buf.length; i++) c = PNG_CRC_T[(c ^ buf[i]) & 0xff] ^ (c >>> 8);
    return (c ^ 0xffffffff) >>> 0;
  }
  function adler32(buf) {
    let a = 1, b = 0;
    for (let i = 0; i < buf.length; i++) {
      a = (a + buf[i]) % 65521;
      b = (b + a) % 65521;
    }
    return ((b << 16) | a) >>> 0;
  }
  function encodeRgbaPng(w, h, rgba) {
    const stride = w * 4 + 1;
    const raw = new Uint8Array(stride * h);
    for (let y = 0; y < h; y++) {
      raw[y * stride] = 0; // filter None
      raw.set(rgba.subarray(y * w * 4, (y + 1) * w * 4), y * stride + 1);
    }
    // zlib uncompressed DEFLATE blocks
    const blocks = [];
    for (let pos = 0; pos < raw.length; pos += 65535) {
      const len = Math.min(65535, raw.length - pos);
      const last = (pos + len) >= raw.length ? 1 : 0;
      const b = new Uint8Array(5 + len);
      b[0] = last;
      b[1] = len & 0xff; b[2] = (len >>> 8) & 0xff;
      const nlen = (~len) & 0xffff;
      b[3] = nlen & 0xff; b[4] = (nlen >>> 8) & 0xff;
      b.set(raw.subarray(pos, pos + len), 5);
      blocks.push(b);
    }
    const zlen = 2 + blocks.reduce((s, b) => s + b.length, 0) + 4;
    const zlib = new Uint8Array(zlen);
    zlib[0] = 0x78; zlib[1] = 0x01;
    let zp = 2;
    for (const b of blocks) { zlib.set(b, zp); zp += b.length; }
    const ad = adler32(raw);
    zlib[zp] = (ad >>> 24) & 0xff; zlib[zp + 1] = (ad >>> 16) & 0xff; zlib[zp + 2] = (ad >>> 8) & 0xff; zlib[zp + 3] = ad & 0xff;

    const mkChunk = (type, data) => {
      const out = new Uint8Array(12 + data.length);
      const dv = new DataView(out.buffer);
      dv.setUint32(0, data.length, false);
      for (let i = 0; i < 4; i++) out[4 + i] = type.charCodeAt(i);
      out.set(data, 8);
      dv.setUint32(8 + data.length, crc32Bytes(out.subarray(4, 8 + data.length)), false);
      return out;
    };
    const ihdr = new Uint8Array(13);
    const idv = new DataView(ihdr.buffer);
    idv.setUint32(0, w, false); idv.setUint32(4, h, false);
    ihdr[8] = 8; ihdr[9] = 6; // 8-bit RGBA
    const sig = new Uint8Array([137, 80, 78, 71, 13, 10, 26, 10]);
    const c1 = mkChunk('IHDR', ihdr), c2 = mkChunk('IDAT', zlib), c3 = mkChunk('IEND', new Uint8Array(0));
    const png = new Uint8Array(sig.length + c1.length + c2.length + c3.length);
    let o = 0;
    for (const p of [sig, c1, c2, c3]) { png.set(p, o); o += p.length; }
    return png;
  }

  function buildPbrExportFiles(mat, sizeOrMaps = 128) {
    const maps = (sizeOrMaps && typeof sizeOrMaps === 'object' && sizeOrMaps.albedo)
      ? sizeOrMaps
      : synthesizeMaterialMaps(mat, sizeOrMaps || 128);
    const mw = maps.width || maps.size || 128;
    const mh = (typeof maps.height === 'number' ? maps.height : 0) || maps.size || mw;
    const hBuf = maps.heightMap || (maps.height && maps.height.length ? maps.height : null);
    const slug = ((mat && mat.name) || 'material').replace(/[^A-Za-z0-9._-]+/g, '_').toLowerCase();
    const out = {
      [`${slug}.mcmat`]: JSON.stringify(mat, null, 2),
      [`${slug}.wgsl`]: (mat && mat.useGraph && root && root.FMMaterialGraphEngine)
        ? root.FMMaterialGraphEngine.emitGraphWgsl({ nodes: mat.graphNodes, wires: mat.graphWires }, mat.name)
        : emitMaterialWgsl(mat),
      [`${slug}_albedo.png`]: encodeRgbaPng(mw, mh, maps.albedo),
      [`${slug}_normal.png`]: encodeRgbaPng(mw, mh, maps.normal),
      [`${slug}_roughness.png`]: encodeRgbaPng(mw, mh, maps.roughness),
      [`${slug}_metallic.png`]: encodeRgbaPng(mw, mh, maps.metallic),
      [`${slug}_ao.png`]: encodeRgbaPng(mw, mh, maps.ao),
    };
    if (hBuf) out[`${slug}_height.png`] = encodeRgbaPng(mw, mh, hBuf);
    return out;
  }

  // Viewport bake policy shared by the renderers. With the C++ editor loaded
  // (window.FMMaterialBaker) maps come from LayeredMaterial::bakeChannels: a
  // fast 256 px draft while a material is being edited, then the full
  // resolution once it has been unchanged for 0.7 s. The C++ bake already
  // contains the material uvScale (engine:true -> renderers use repeat 1).
  // Returns null when `prev` is still the right answer.
  function viewportMaterialMaps(mat, prev, now) {
    const ver = mat.version || 0;
    const baker = root.FMMaterialBaker;
    if (!baker) {
      if (prev && prev.version === ver) return null;
      return { maps: synthesizeMaterialMaps(mat, 128), version: ver, full: true, engine: false, time: now };
    }
    if (prev && prev.version === ver && prev.full) return null;
    if (prev && now - prev.time < (prev.version === ver ? 700 : 200)) return null;
    const full = !prev || prev.version === ver;
    const res = Math.max(256, Math.min(1024, Number(mat.resolution) >= 256 ? Number(mat.resolution) : 512));
    try {
      return { maps: baker(mat.id, full ? res : 256), version: ver, full, engine: true, time: now };
    } catch (e) {
      console.error('[FM material] ' + e.message);
      return { maps: null, error: e.message, version: ver, full: true, engine: true, time: now };
    }
  }

  return {
    viewportMaterialMaps,
    ENV_PRESETS,
    LAYER_PATTERNS,
    BLEND_MODES,
    MASK_TYPES,
    CHANNEL_KEYS,
    MATERIAL_PRESETS,
    normalizeLayerChannels,
    createDefaultEnvironment,
    applyEnvPreset,
    sanitizeEnvironment,
    sunDirectionFromAngles,
    sunEulerDeg,
    evaluateGIKernel,
    createMaterial,
    synthesizeMaterialMaps,
    emitMaterialWgsl,
    encodeRgbaPng,
    buildPbrExportFiles,
  };
});
