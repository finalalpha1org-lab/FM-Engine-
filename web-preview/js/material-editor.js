// ============================================================================
// FM Engine — FM Layered Material Workstation (web-preview/js/material-editor.js)
// ----------------------------------------------------------------------------
// Mount-once, zero-teardown DOM architecture:
//   * Single persistent WebGL2 context (never recreated on state changes)
//   * Scroll containers are never replaced — scroll position NEVER jumps back
//   * Pointer-safe slider & toggle updates (immune to mobile Safari focus quirks)
//   * Ultra-compact 3D PBR preview thumbnail by default + one-tap Expand
//   * Real persistent Material Node Graph powered by FMMaterialGraphEngine
//     (add/delete/drag/wire/edit nodes actually synthesize the PBR maps & WGSL)
//   * Built-in integration with Texture Paint & Material Nodes workspaces
// ============================================================================
(function (global) {
  'use strict';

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

  const layerColor = (l) => (l && (l.baseColor || l.color)) || [0.7, 0.7, 0.7];
  const layerScale = (l) => Number(l && (l.uvScale ?? l.scale)) || 4;
  const layerOn = (l) => !!l && (l.visible ?? l.enabled) !== false;
  const layerBlend = (l) => (l && (l.blendMode || l.blend)) || 'normal';
  const PRESET_LABELS = {
    clean_pbr: 'Standard', mossy_brick: 'Brick', brushed_steel: 'Steel',
    aged_wood: 'Wood', volcanic_rock: 'Basalt', painted_metal: 'Painted',
    ceramic_tiles: 'Tiles', oak_planks: 'Planks', cobblestone_path: 'Cobble',
    rusty_iron: 'Rust', cliff_rock: 'Rock', denim_fabric: 'Fabric', sci_fi_hex: 'Sci-fi',
  };
  const toHex = (c) => '#' + (c || [0.8, 0.8, 0.8]).slice(0, 3).map((x) => Math.max(0, Math.min(255, Math.round(x * 255))).toString(16).padStart(2, '0')).join('');
  const fromHex = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16) / 255);
  const mapDim = (m) => (m && (m.size || m.width)) | 0;

  // ---------------------------------------------------------------- Shared WebGL2 PBR Preview
  function buildUvSphere(rings, segs) {
    const pos = [], idx = [];
    for (let y = 0; y <= rings; y++) {
      const v = y / rings, phi = v * Math.PI;
      for (let x = 0; x <= segs; x++) {
        const u = x / segs, theta = u * Math.PI * 2;
        const nx = -Math.cos(theta) * Math.sin(phi);
        const ny = Math.cos(phi);
        const nz = Math.sin(theta) * Math.sin(phi);
        pos.push(nx * 0.9, ny * 0.9, nz * 0.9, nx, ny, nz, u, 1 - v);
      }
    }
    for (let y = 0; y < rings; y++) {
      for (let x = 0; x < segs; x++) {
        const a = y * (segs + 1) + x, b = a + segs + 1;
        idx.push(a, b, a + 1, b, b + 1, a + 1);
      }
    }
    return { v: new Float32Array(pos), i: new Uint16Array(idx) };
  }

  function buildCube() {
    const faces = [
      [[0, 0, 1], [1, 0, 0], [0, 1, 0]],
      [[0, 0, -1], [-1, 0, 0], [0, 1, 0]],
      [[1, 0, 0], [0, 0, -1], [0, 1, 0]],
      [[-1, 0, 0], [0, 0, 1], [0, 1, 0]],
      [[0, 1, 0], [1, 0, 0], [0, 0, -1]],
      [[0, -1, 0], [1, 0, 0], [0, 0, 1]],
    ];
    const v = [], idx = [];
    let base = 0;
    for (const [n, rx, ry] of faces) {
      for (const [sx, sy, u, vv] of [[-1, -1, 0, 0], [1, -1, 1, 0], [1, 1, 1, 1], [-1, 1, 0, 1]]) {
        v.push((n[0] + rx[0] * sx + ry[0] * sy) * 0.65, (n[1] + rx[1] * sx + ry[1] * sy) * 0.65, (n[2] + rx[2] * sx + ry[2] * sy) * 0.65, n[0], n[1], n[2], u, vv);
      }
      idx.push(base, base + 1, base + 2, base, base + 2, base + 3);
      base += 4;
    }
    return { v: new Float32Array(v), i: new Uint16Array(idx) };
  }

  function buildTorus(R, r, segU, segV) {
    const v = [], idx = [];
    for (let j = 0; j <= segV; j++) {
      const phi = (j / segV) * Math.PI * 2, cp = Math.cos(phi), sp = Math.sin(phi);
      for (let i = 0; i <= segU; i++) {
        const theta = (i / segU) * Math.PI * 2, ct = Math.cos(theta), st = Math.sin(theta);
        v.push((R + r * cp) * ct, r * sp, (R + r * cp) * st, cp * ct, sp, cp * st, (i / segU) * 2, j / segV);
      }
    }
    for (let j = 0; j < segV; j++) {
      for (let i = 0; i < segU; i++) {
        const a = j * (segU + 1) + i, b = a + segU + 1;
        idx.push(a, b, a + 1, b, b + 1, a + 1);
      }
    }
    return { v: new Float32Array(v), i: new Uint16Array(idx) };
  }

  const PREVIEW_VS = `#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUv;
uniform mat4 uMvp;
uniform mat3 uNormalMat;
out vec3 vNormal;
out vec2 vUv;
out vec3 vWorld;
void main() {
  vWorld = aPos;
  vNormal = normalize(uNormalMat * aNormal);
  vUv = aUv;
  gl_Position = uMvp * vec4(aPos, 1.0);
}`;

  const PREVIEW_FS = `#version 300 es
precision highp float;
in vec3 vNormal;
in vec2 vUv;
in vec3 vWorld;
uniform sampler2D uAlbedo;
uniform sampler2D uNormal;
uniform sampler2D uRough;
uniform sampler2D uMetal;
uniform sampler2D uAo;
uniform float uUvScale;
uniform float uNormalStr;
uniform float uAoStr;
uniform vec3 uEmissive;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyFill;
uniform vec3 uGroundFill;
uniform vec3 uEye;
uniform int uViewMode;
out vec4 frag;
void main() {
  vec2 uv = vUv * max(0.25, uUvScale);
  vec3 base = texture(uAlbedo, uv).rgb;
  float rough = clamp(texture(uRough, uv).r, 0.05, 0.98);
  float metal = clamp(texture(uMetal, uv).r, 0.0, 1.0);
  float ao = mix(1.0, texture(uAo, uv).r, clamp(uAoStr, 0.0, 1.5));
  vec3 nRaw = texture(uNormal, uv).rgb;
  if (uViewMode == 1) { frag = vec4(pow(clamp(base, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0); return; }
  if (uViewMode == 2) { frag = vec4(nRaw, 1.0); return; }
  if (uViewMode == 3) { frag = vec4(vec3(rough), 1.0); return; }
  if (uViewMode == 4) { frag = vec4(vec3(metal), 1.0); return; }
  if (uViewMode == 5) { frag = vec4(vec3(clamp(ao, 0.0, 1.0)), 1.0); return; }
  vec3 nMap = nRaw * 2.0 - 1.0;

  vec3 n = normalize(vNormal);
  vec3 upRef = abs(n.y) < 0.92 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 tX = normalize(cross(upRef, n));
  vec3 bY = cross(n, tX);
  n = normalize(n + (tX * nMap.x + bY * nMap.y) * clamp(uNormalStr, 0.0, 2.0) * 0.55);

  vec3 lDir = normalize(uSunDir);
  vec3 vDir = normalize(uEye - vWorld);
  vec3 hDir = normalize(lDir + vDir);
  float ndl = max(dot(n, lDir), 0.0);
  float shine = mix(96.0, 8.0, rough);
  float spec = pow(max(dot(n, hDir), 0.0), shine) * mix(0.65, 0.08, rough);
  vec3 f0 = mix(vec3(0.04), base, metal);
  vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - max(dot(n, vDir), 0.0), 4.0);
  vec3 hemi = mix(uGroundFill, uSkyFill, 0.5 + 0.5 * n.y);

  vec3 col = base * (1.0 - metal * 0.8) * (hemi * 0.72 * ao + uSunColor * ndl * 1.35)
    + fresnel * (spec * uSunColor * 1.4 + uSkyFill * (1.0 - rough) * 0.55)
    + uEmissive;
  col = clamp((col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14), 0.0, 1.0);
  frag = vec4(pow(col, vec3(1.0 / 2.2)), 1.0);
}`;

  function createPreviewGL(canvas) {
    const gl = canvas.getContext('webgl2', { antialias: true, alpha: false, preserveDrawingBuffer: true });
    if (!gl) return null;
    const comp = (t, s) => {
      const sh = gl.createShader(t);
      gl.shaderSource(sh, s);
      gl.compileShader(sh);
      return sh;
    };
    const p = gl.createProgram();
    gl.attachShader(p, comp(gl.VERTEX_SHADER, PREVIEW_VS));
    gl.attachShader(p, comp(gl.FRAGMENT_SHADER, PREVIEW_FS));
    gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) return null;
    const u = {};
    for (let i = 0, n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS); i < n; i++) {
      const info = gl.getActiveUniform(p, i);
      u[info.name] = gl.getUniformLocation(p, info.name);
    }
    const uploadGeo = (g) => {
      const vao = gl.createVertexArray();
      gl.bindVertexArray(vao);
      const vbo = gl.createBuffer();
      gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
      gl.bufferData(gl.ARRAY_BUFFER, g.v, gl.STATIC_DRAW);
      gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 32, 0);
      gl.enableVertexAttribArray(1); gl.vertexAttribPointer(1, 3, gl.FLOAT, false, 32, 12);
      gl.enableVertexAttribArray(2); gl.vertexAttribPointer(2, 2, gl.FLOAT, false, 32, 24);
      const ibo = gl.createBuffer();
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
      gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, g.i, gl.STATIC_DRAW);
      gl.bindVertexArray(null);
      return { vao, count: g.i.length };
    };
    const geos = {
      sphere: uploadGeo(buildUvSphere(24, 32)),
      cube: uploadGeo(buildCube()),
      torus: uploadGeo(buildTorus(0.62, 0.26, 32, 18)),
    };
    const mkTex = () => {
      const t = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, t);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      const white = new Uint8Array([128, 128, 128, 255]);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, white);
      return t;
    };
    const tex = { albedo: mkTex(), normal: mkTex(), roughness: mkTex(), metallic: mkTex(), ao: mkTex() };
    let texVersionKey = '';

    const uploadMaps = (maps, key) => {
      const s = mapDim(maps);
      if (!s || s < 1 || (key && texVersionKey === key)) return;
      texVersionKey = key || '';
      for (const [k, t] of Object.entries(tex)) {
        const data = maps[k];
        if (!data || data.length < s * s * 4) continue;
        gl.bindTexture(gl.TEXTURE_2D, t);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, s, s, 0, gl.RGBA, gl.UNSIGNED_BYTE, data);
        gl.generateMipmap(gl.TEXTURE_2D);
      }
    };

    const draw = (shape, yaw, pitch, mat, env) => {
      const w = canvas.width | 0, hh = canvas.height | 0;
      if (w < 1 || hh < 1) return;
      gl.viewport(0, 0, w, hh);
      const zen = (env && env.enabled && env.zenithColor) || [0.10, 0.12, 0.16];
      const hor = (env && env.enabled && env.horizonColor) || [0.16, 0.19, 0.24];
      gl.clearColor((zen[0] + hor[0]) * 0.42, (zen[1] + hor[1]) * 0.42, (zen[2] + hor[2]) * 0.42, 1);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      gl.enable(gl.DEPTH_TEST);
      gl.useProgram(p);

      const cy = Math.cos(yaw), sy = Math.sin(yaw);
      const cp = Math.cos(pitch), sp = Math.sin(pitch);
      const dist = 2.55;
      const ex = dist * cp * sy, ey = dist * sp, ez = dist * cp * cy;
      const fx = -ex, fy = -ey, fz = -ez;
      const fl = Math.hypot(fx, fy, fz) || 1;
      const fnx = fx / fl, fny = fy / fl, fnz = fz / fl;
      let rx = -fnz, ry = 0, rz = fnx;
      const rl = Math.hypot(rx, ry, rz) || 1;
      rx /= rl; rz /= rl;
      const ux = ry * fnz - rz * fny, uy = rz * fnx - rx * fnz, uz = rx * fny - ry * fnx;
      const view = [
        rx, ux, -fnx, 0,
        ry, uy, -fny, 0,
        rz, uz, -fnz, 0,
        -(rx * ex + ry * ey + rz * ez), -(ux * ex + uy * ey + uz * ez), -(-fnx * ex - fny * ey - fnz * ez), 1,
      ];
      const f = 1 / Math.tan((42 * Math.PI) / 360);
      const asp = w / Math.max(1, hh), near = 0.1, far = 20, nf = 1 / (near - far);
      const proj = [f / asp, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) * nf, -1, 0, 0, 2 * far * near * nf, 0];
      const mvp = new Float32Array(16);
      for (let c = 0; c < 4; c++) {
        for (let r = 0; r < 4; r++) {
          mvp[c * 4 + r] = proj[r] * view[c * 4] + proj[4 + r] * view[c * 4 + 1] + proj[8 + r] * view[c * 4 + 2] + proj[12 + r] * view[c * 4 + 3];
        }
      }
      const helpers = global.FMEnvMatHelpers;
      const sd = helpers && env ? helpers.sunDirectionFromAngles(env.sunElevation, env.sunAzimuth) : [0.55, 0.72, 0.42];
      const sc = (env && env.sunColor) || [1.0, 0.96, 0.88];
      const gi = (env && env.gi) || { skyFill: [0.38, 0.44, 0.56], groundFill: [0.18, 0.17, 0.16] };

      gl.uniformMatrix4fv(u.uMvp, false, mvp);
      gl.uniformMatrix3fv(u.uNormalMat, false, new Float32Array([1, 0, 0, 0, 1, 0, 0, 0, 1]));
      gl.uniform1f(u.uUvScale, (mat && mat.uvScale) || 1.0);
      gl.uniform1f(u.uNormalStr, (mat && mat.normalStrength) ?? 1.0);
      gl.uniform1f(u.uAoStr, (mat && mat.aoStrength) ?? 1.0);
      const em = (mat && mat.emissive) || [0, 0, 0];
      const ee = (mat && mat.emissiveEnergy) || 0;
      gl.uniform3f(u.uEmissive, em[0] * ee, em[1] * ee, em[2] * ee);
      gl.uniform3f(u.uSunDir, sd[0], sd[1], sd[2]);
      gl.uniform3f(u.uSunColor, sc[0], sc[1], sc[2]);
      gl.uniform3f(u.uSkyFill, gi.skyFill[0] * 1.4, gi.skyFill[1] * 1.4, gi.skyFill[2] * 1.4);
      gl.uniform3f(u.uGroundFill, gi.groundFill[0], gi.groundFill[1], gi.groundFill[2]);
      gl.uniform3f(u.uEye, ex, ey, ez);
      if (u.uViewMode) gl.uniform1i(u.uViewMode, (mat && mat._viewMode) | 0);

      gl.uniform1i(u.uAlbedo, 0); gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, tex.albedo);
      gl.uniform1i(u.uNormal, 1); gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D, tex.normal);
      gl.uniform1i(u.uRough, 2); gl.activeTexture(gl.TEXTURE2); gl.bindTexture(gl.TEXTURE_2D, tex.roughness);
      gl.uniform1i(u.uMetal, 3); gl.activeTexture(gl.TEXTURE3); gl.bindTexture(gl.TEXTURE_2D, tex.metallic);
      gl.uniform1i(u.uAo, 4); gl.activeTexture(gl.TEXTURE4); gl.bindTexture(gl.TEXTURE_2D, tex.ao);

      const g = geos[shape] || geos.sphere;
      gl.bindVertexArray(g.vao);
      gl.drawElements(gl.TRIANGLES, g.count, gl.UNSIGNED_SHORT, 0);
      gl.bindVertexArray(null);
    };

    return { uploadMaps, draw };
  }

  global.FMPreviewGL = { createPreviewGL, toHex, fromHex, mapDim };

  // ---------------------------------------------------------------- FM Layered Editor (Mount-Once)
  function create(hostEl, api) {
    let shape = 'sphere';
    let selectedLayerIdx = 0;
    let rightTab = 'layers'; // layers | graph | wgsl
    let previewExpanded = false;
    let yaw = 0.55, pitch = 0.35, autoSpin = false;
    let lastSynthKey = '';
    let cachedMaps = null;
    let customPaintedMaps = {}; // matId -> maps from Texture Paint
    let lastDrawTime = 0;
    let needsDraw = true;
    let rafId = 0;
    let activeDrag = false; // True while user drags any slider inside hostEl
    let activeInp = null;   // Exact range element being dragged (mobile Safari doesn't focus sliders)
    let selGraphNodeId = '';
    let pendingWire = null; // { from, out }
    let localGraphByMat = {}; // fallback cache when C++ Wasm host lacks mat.graph.*
    let layerListKey = '';
    let matListKey = '';
    let presetRowKey = '';
    let boundLayerId = '';
    let boundMatId = '';
    let previewViewMode = 0; // 0=Beauty,1=Albedo,2=Normal,3=Rough,4=Metal,5=AO
    let layerSearchQuery = '';
    let orderLocked = false;
    let dragLayerIdx = -1;
    const CH_CHIPS = [
      ['color', 'C', 'Color / Albedo'],
      ['metal', 'M', 'Metallic'],
      ['rough', 'R', 'Roughness'],
      ['normal', 'N', 'Normal'],
      ['height', 'H', 'Height'],
      ['alpha', 'A', 'Alpha / Opacity'],
      ['emissive', 'E', 'Emission'],
    ];

    const getGE = () => global.FMMaterialGraphEngine;
    const getActiveMat = (snap) => {
      const mats = (snap && snap.materials) || [];
      return mats.find((m) => m.id === snap.activeMaterialId) || mats[0] || null;
    };

    function getGraphFor(mat) {
      const GE = getGE();
      if (!GE || !mat) return { nodes: [], wires: [] };
      if (Array.isArray(mat.graphNodes) && mat.graphNodes.length) {
        return GE.normalizeGraph({ nodes: mat.graphNodes, wires: mat.graphWires });
      }
      if (localGraphByMat[mat.id]) return localGraphByMat[mat.id];
      const g = GE.createGraph(mat.preset || 'clean_pbr');
      localGraphByMat[mat.id] = g;
      return g;
    }

    function commitGraph(mat, g, useGraphFlag) {
      localGraphByMat[mat.id] = g;
      const r = api.cmd('mat.graph.replace', { id: mat.id, nodes: g.nodes, wires: g.wires, useGraph: useGraphFlag !== undefined ? useGraphFlag : mat.useGraph });
      if (!r || !r.ok) {
        // Wasm host fallback: keep graph live locally & re-synthesize immediately
        mat.graphNodes = g.nodes;
        mat.graphWires = g.wires;
        if (useGraphFlag !== undefined) mat.useGraph = useGraphFlag;
        mat._graphVer = (mat._graphVer || 0) + 1;
      }
      lastSynthKey = '';
      ensureSynthesis(mat, true);
      needsDraw = true;
      renderGraphUI(mat);
      if (rightTab === 'wgsl') renderWgsl(mat);
    }

    function isUsingGraph(mat) {
      if (!mat) return false;
      if (mat.useGraph !== undefined) return !!mat.useGraph;
      return !!(localGraphByMat[mat.id] && localGraphByMat[mat.id]._active);
    }

    function setUseGraph(mat, flag) {
      const g = getGraphFor(mat);
      g._active = flag;
      delete customPaintedMaps[mat.id];
      const r = api.cmd('mat.update', { id: mat.id, useGraph: flag });
      if (!r || !r.ok) mat.useGraph = flag;
      lastSynthKey = '';
      ensureSynthesis(mat, true);
      needsDraw = true;
      syncSourceToggle(mat);
      if (rightTab === 'wgsl') renderWgsl(mat);
    }

    // ---- Build persistent DOM scaffold ONCE ----
    const refs = {};

    // Helper: create a slider row whose DOM element is NEVER destroyed during drags!
    function makeSliderRow(labelText, min, max, step, onLive, onCommit) {
      const lbl = h('label', { text: labelText });
      const valOut = h('span', { class: 'mc-val mono', text: '0' });
      const inp = h('input', { type: 'range', min: String(min), max: String(max), step: String(step), 'aria-label': labelText });
      const startDrag = () => { activeDrag = true; activeInp = inp; };
      const endDrag = () => {
        if (activeInp !== inp && !activeDrag) return;
        activeDrag = false;
        if (activeInp === inp) activeInp = null;
        if (onCommit) onCommit(Number(inp.value));
      };
      inp.addEventListener('pointerdown', startDrag);
      inp.addEventListener('mousedown', startDrag);
      inp.addEventListener('touchstart', startDrag, { passive: true });
      inp.addEventListener('pointerup', endDrag);
      inp.addEventListener('pointercancel', endDrag);
      inp.addEventListener('mouseup', endDrag);
      inp.addEventListener('touchend', endDrag);
      inp.addEventListener('input', () => {
        valOut.textContent = Number(inp.value).toFixed(step >= 0.5 ? 1 : 2);
        onLive(Number(inp.value));
      });
      inp.addEventListener('change', () => {
        activeDrag = false;
        if (activeInp === inp) activeInp = null;
        valOut.textContent = Number(inp.value).toFixed(step >= 0.5 ? 1 : 2);
        if (onCommit) onCommit(Number(inp.value));
      });
      const row = h('div', { class: 'mc-slider-wrap' }, inp, valOut);
      return { lbl, inp, valOut, row, set(v) {
        if (activeInp === inp) return;
        if (Number(inp.value) !== Number(v)) inp.value = String(v);
        valOut.textContent = Number(v).toFixed(step >= 0.5 ? 1 : 2);
      } };
    }

    // ---- Top Compact Strip: Material Preview + 5 Channel Maps + Shape/Expand ----
    const previewCanvas = h('canvas', { class: 'mc-glcanvas', width: '240', height: '240', 'data-testid': 'mat-preview-canvas' });
    let orbitDrag = false, lx = 0, ly = 0;
    previewCanvas.addEventListener('pointerdown', (e) => {
      orbitDrag = true; autoSpin = false; lx = e.clientX; ly = e.clientY;
      refs.btnSpin.classList.remove('on');
      try { previewCanvas.setPointerCapture(e.pointerId); } catch (_) { /* ignore */ }
    });
    previewCanvas.addEventListener('pointermove', (e) => {
      if (!orbitDrag) return;
      yaw += (e.clientX - lx) * 0.012;
      pitch = Math.max(-1.3, Math.min(1.3, pitch + (e.clientY - ly) * 0.012));
      lx = e.clientX; ly = e.clientY;
      needsDraw = true;
    });
    const stopOrbit = () => { orbitDrag = false; };
    previewCanvas.addEventListener('pointerup', stopOrbit);
    previewCanvas.addEventListener('pointercancel', stopOrbit);
    const previewGL = createPreviewGL(previewCanvas);

    const mapCanvases = {};
    const chStrip = h('div', { class: 'mc-channels' },
      [['albedo', 'Albedo'], ['normal', 'Normal'], ['roughness', 'Rough'], ['metallic', 'Metal'], ['ao', 'AO']].map(([k, lbl]) => {
        const cv = h('canvas', { width: '96', height: '96' });
        mapCanvases[k] = cv;
        return h('div', { class: 'mc-ch' }, cv, h('span', { text: lbl }));
      })
    );

    refs.previewTitle = h('span', { class: 'mc-title', text: 'PBR Preview' });
    refs.btnShapes = ['sphere', 'cube', 'torus'].map((sh) => {
      const b = h('button', {
        class: shape === sh ? 'on' : '',
        text: sh[0].toUpperCase() + sh.slice(1),
        onclick: () => {
          shape = sh;
          refs.btnShapes.forEach((x) => x.classList.toggle('on', x.dataset.sh === shape));
          needsDraw = true;
        },
      });
      b.dataset.sh = sh;
      return b;
    });
    refs.btnSpin = h('button', {
      text: 'Spin',
      onclick: () => { autoSpin = !autoSpin; refs.btnSpin.classList.toggle('on', autoSpin); needsDraw = true; },
    });
    refs.btnExpand = h('button', {
      text: 'Expand',
      title: 'Toggle compact / large 3D preview',
      onclick: () => {
        previewExpanded = !previewExpanded;
        refs.stage.classList.toggle('expanded', previewExpanded);
        refs.previewRow.classList.toggle('expanded', previewExpanded);
        refs.btnExpand.textContent = previewExpanded ? 'Compact' : 'Expand';
        refs.btnExpand.classList.toggle('on', previewExpanded);
        const px = previewExpanded ? 320 : 240;
        previewCanvas.width = px; previewCanvas.height = px;
        needsDraw = true;
      },
    });
    refs.stage = h('div', { class: 'mc-stage' }, previewCanvas);
    refs.srcLayersBtn = h('button', { text: 'Layer Stack', class: 'on', onclick: () => { const m = getActiveMat(api.getSnapshot()); if (m) setUseGraph(m, false); } });
    refs.srcGraphBtn = h('button', { text: 'Node Graph', onclick: () => { const m = getActiveMat(api.getSnapshot()); if (m) setUseGraph(m, true); } });
    refs.paintedBadge = h('span', { class: 'dim mc-paint-tag', text: '' });

    refs.previewRow = h('div', { class: 'mc-preview-row' },
      refs.stage,
      h('div', { class: 'mc-preview-meta' },
        chStrip,
        h('div', { class: 'row wrap', style: 'gap:4px' },
          h('span', { class: 'dim', style: 'font-size:11px', text: 'Output:' }),
          refs.srcLayersBtn,
          refs.srcGraphBtn,
          refs.paintedBadge,
          h('button', { text: 'Texture Paint →', onclick: () => api.openTab && api.openTab('texturepaint') }),
          h('button', { text: 'MaterialCraft →', onclick: () => api.openTab && api.openTab('materialcraft') })
        )
      )
    );

    refs.viewModeSel = h('select', {
      title: 'Preview channel solo view',
      'aria-label': 'Preview Channel',
      onchange: () => { previewViewMode = Number(refs.viewModeSel.value) || 0; needsDraw = true; },
    },
      h('option', { value: '0', text: 'Beauty' }),
      h('option', { value: '1', text: 'Albedo' }),
      h('option', { value: '2', text: 'Normal' }),
      h('option', { value: '3', text: 'Rough' }),
      h('option', { value: '4', text: 'Metal' }),
      h('option', { value: '5', text: 'AO' })
    );
    const centerCol = h('div', { class: 'mc-col mc-center' },
      h('div', { class: 'mc-hdr wrap' },
        refs.previewTitle,
        h('div', { class: 'row wrap', style: 'gap:4px' }, refs.viewModeSel, refs.btnShapes, refs.btnSpin, refs.btnExpand)
      ),
      refs.previewRow
    );

    // ---- Left Column: Material Library + Presets + Surface Controls ----
    refs.presetsBox = h('div', { class: 'mc-presets' });
    refs.matList = h('div', { class: 'mc-list' });
    refs.matName = h('input', {
      type: 'text',
      'aria-label': 'Material Name',
      onchange: (e) => { const m = getActiveMat(api.getSnapshot()); if (m) api.cmd('mat.update', { id: m.id, name: e.target.value }); },
    });
    refs.matUv = makeSliderRow('UV Scale', 0.25, 6, 0.25, (v) => {
      const m = getActiveMat(api.getSnapshot());
      if (m) { m.uvScale = v; api.cmd('mat.update', { id: m.id, uvScale: v }); needsDraw = true; }
    });
    refs.matNrm = makeSliderRow('Normal Str', 0, 3, 0.05, (v) => {
      const m = getActiveMat(api.getSnapshot());
      if (m) { m.normalStrength = v; api.cmd('mat.update', { id: m.id, normalStrength: v }); needsDraw = true; }
    });
    refs.matAo = makeSliderRow('AO Strength', 0, 1.5, 0.05, (v) => {
      const m = getActiveMat(api.getSnapshot());
      if (m) { m.aoStrength = v; api.cmd('mat.update', { id: m.id, aoStrength: v }); needsDraw = true; }
    });
    refs.matEmCol = h('input', {
      type: 'color', 'aria-label': 'Emissive Color',
      onchange: (e) => { const m = getActiveMat(api.getSnapshot()); if (m) api.cmd('mat.update', { id: m.id, emissive: fromHex(e.target.value) }); },
    });
    refs.matEmEng = makeSliderRow('Emissive', 0, 2.5, 0.05, (v) => {
      const m = getActiveMat(api.getSnapshot());
      if (m) { m.emissiveEnergy = v; api.cmd('mat.update', { id: m.id, emissiveEnergy: v }); needsDraw = true; }
    });
    refs.applyBtn = h('button', {
      class: 'primary', text: 'Apply to Selected Node',
      onclick: () => {
        const snap = api.getSnapshot(); const m = getActiveMat(snap);
        if (m) api.cmd('mat.apply', { id: m.id, materialId: m.id, nodeId: snap.selection || 0 });
      },
    });
    refs.exportBtn = h('button', {
      text: 'Export PBR (.zip)',
      onclick: () => {
        const m = getActiveMat(api.getSnapshot());
        const helpers = global.FMEnvMatHelpers;
        if (!m || !helpers) return;
        const maps = ensureSynthesis(m, false);
        const files = helpers.buildPbrExportFiles(m, maps);
        api.onExportZip(m, files);
      },
    });

    const leftCol = h('div', { class: 'mc-col mc-left' },
      h('div', { class: 'mc-hdr' },
        h('span', { class: 'mc-title', text: 'Library' }),
        h('button', {
          class: 'primary', text: '+ New',
          onclick: () => {
            const snap = api.getSnapshot();
            api.cmd('mat.new', { name: 'Material ' + ((snap.materials || []).length + 1), preset: 'clean_pbr' });
          },
        })
      ),
      refs.presetsBox,
      refs.matList,
      h('div', { class: 'mc-sect', text: 'Surface & Export' }),
      h('div', { class: 'mc-props' },
        h('label', { text: 'Name' }), refs.matName,
        refs.matUv.lbl, refs.matUv.row,
        refs.matNrm.lbl, refs.matNrm.row,
        refs.matAo.lbl, refs.matAo.row,
        refs.matEmEng.lbl, h('div', { class: 'row', style: 'gap:4px' }, refs.matEmCol, refs.matEmEng.row)
      ),
      h('div', { class: 'mc-actions' }, refs.applyBtn, refs.exportBtn)
    );

    // ---- Right Column: Tabs for Texture Layers | Material Graph | WGSL ----
    refs.tabLayers = h('button', { class: 'on', text: 'Layers', onclick: () => setRightTab('layers') });
    refs.tabGraph = h('button', { text: 'Node Graph', onclick: () => setRightTab('graph') });
    refs.tabWgsl = h('button', { text: 'WGSL', onclick: () => setRightTab('wgsl') });
    refs.addLayerBtn = h('button', {
      class: 'primary', text: '+ Layer',
      onclick: () => {
        const m = getActiveMat(api.getSnapshot());
        if (!m) return;
        selectedLayerIdx = m.layers.length;
        delete customPaintedMaps[m.id];
        api.cmd('mat.layer.add', { id: m.id, name: 'Wear ' + (m.layers.length + 1), pattern: 'grunge', maskType: 'edge_wear', opacity: 0.6, variation: 0.3 });
        layerListKey = ''; lastSynthKey = '';
      },
    });
    refs.addDecalBtn = h('button', {
      text: '+ Decal',
      title: 'Add Text / Decal projection layer',
      onclick: () => {
        const m = getActiveMat(api.getSnapshot());
        if (!m) return;
        delete customPaintedMaps[m.id];
        const idx = m.layers.length;
        api.cmd('mat.layer.add', { id: m.id, name: 'Decal ' + (idx + 1), pattern: 'decal', maskType: 'none', opacity: 1.0 });
        setTimeout(() => {
          const cur = getActiveMat(api.getSnapshot());
          if (!cur || !cur.layers.length) return;
          selectedLayerIdx = cur.layers.length - 1;
          const L = cur.layers[selectedLayerIdx];
          if (L) {
            const p = { kind: 'decal', pattern: 'decal', decalText: 'FM-01', decalFont: 'sans', decalAlign: 'center', decalScale: 0.28, decalStroke: true, color: [0.98, 0.80, 0.22], roughness: 0.35, metallic: 0.0, height: 0.72, channels: { color: true, metal: false, rough: true, normal: true, height: true, alpha: true, emissive: false } };
            Object.assign(L, p);
            api.cmd('mat.layer.update', { id: cur.id, layerId: L.id, index: selectedLayerIdx, patch: p });
            layerListKey = ''; lastSynthKey = ''; ensureSynthesis(cur, true); render();
          }
        }, 0);
      },
    });
    refs.dupLayerBtn = h('button', {
      text: 'Dup',
      title: 'Duplicate active layer',
      onclick: () => {
        const m = getActiveMat(api.getSnapshot());
        if (!m || !m.layers[selectedLayerIdx]) return;
        const src = m.layers[selectedLayerIdx];
        const copy = JSON.parse(JSON.stringify(src));
        copy.id = 'l_' + Math.random().toString(36).slice(2, 8);
        copy.name = src.name + ' Copy';
        m.layers.splice(selectedLayerIdx + 1, 0, copy);
        selectedLayerIdx++;
        delete customPaintedMaps[m.id];
        api.cmd('mat.layer.add', { id: m.id, name: copy.name, pattern: copy.pattern, maskType: copy.maskType, opacity: copy.opacity });
        layerListKey = ''; lastSynthKey = ''; ensureSynthesis(m, true); render();
      },
    });
    refs.mergeLayerBtn = h('button', {
      text: 'Merge ↓',
      title: 'Merge active layer down into the layer below',
      onclick: () => {
        const m = getActiveMat(api.getSnapshot());
        if (!m || selectedLayerIdx <= 0 || m.layers.length < 2) return;
        const top = m.layers[selectedLayerIdx];
        const base = m.layers[selectedLayerIdx - 1];
        const t = Math.max(0, Math.min(1, Number(top.opacity ?? 1) * Number(top.fill ?? 1)));
        const bc = layerColor(base), tc = layerColor(top);
        const mergedCol = [0, 1, 2].map((i) => bc[i] + (tc[i] - bc[i]) * t);
        api.cmd('mat.layer.update', { id: m.id, layerId: base.id, index: selectedLayerIdx - 1, patch: { color: mergedCol, roughness: Number(base.roughness ?? 0.5) * (1 - t) + Number(top.roughness ?? 0.5) * t, metallic: Number(base.metallic ?? 0) * (1 - t) + Number(top.metallic ?? 0) * t } });
        api.cmd('mat.layer.remove', { id: m.id, layerId: top.id, index: selectedLayerIdx });
        selectedLayerIdx = Math.max(0, selectedLayerIdx - 1);
        delete customPaintedMaps[m.id];
        layerListKey = ''; lastSynthKey = ''; render();
      },
    });
    refs.orderLockBtn = h('button', {
      text: 'Unlocked',
      title: 'Lock/unlock layer reordering',
      onclick: () => {
        orderLocked = !orderLocked;
        refs.orderLockBtn.textContent = orderLocked ? 'Locked' : 'Unlocked';
        refs.orderLockBtn.classList.toggle('on', orderLocked);
        layerListKey = '';
        render();
      },
    });
    refs.layerSearch = h('input', {
      type: 'search',
      class: 'mc-layer-search',
      placeholder: 'Filter layers…',
      'aria-label': 'Filter layers',
      oninput: (e) => { layerSearchQuery = String(e.target.value || '').toLowerCase(); layerListKey = ''; render(); },
    });
    refs.layerList = h('div', { class: 'mc-layers' });

    // Layer property controls (mounted ONCE)
    refs.lName = h('input', { type: 'text', 'aria-label': 'Layer Name', onchange: (e) => patchSelLayer({ name: e.target.value }) });
    refs.lPattern = h('select', { 'aria-label': 'Layer Pattern', onchange: (e) => patchSelLayer({ pattern: e.target.value, kind: e.target.value === 'decal' ? 'decal' : 'layer' }) });
    refs.lBlend = h('select', { 'aria-label': 'Layer Blend Mode', onchange: (e) => patchSelLayer({ blendMode: e.target.value }) });
    refs.lMask = h('select', { 'aria-label': 'Layer Smart Mask', onchange: (e) => patchSelLayer({ maskType: e.target.value }) });
    refs.lMaskEn = h('input', { type: 'checkbox', 'aria-label': 'Enable Layer Mask', onchange: (e) => patchSelLayer({ maskEnabled: e.target.checked }) });
    refs.lMaskInv = h('input', { type: 'checkbox', 'aria-label': 'Invert Layer Mask', onchange: (e) => patchSelLayer({ maskInvert: e.target.checked }) });
    refs.lColor = h('input', { type: 'color', 'aria-label': 'Layer Base Color', onchange: (e) => patchSelLayer({ color: fromHex(e.target.value) }) });
    refs.lOpacity = makeSliderRow('Opacity', 0, 1, 0.02, (v) => patchSelLayer({ opacity: v }));
    refs.lFill = makeSliderRow('Fill', 0, 1, 0.02, (v) => patchSelLayer({ fill: v }));
    refs.lScale = makeSliderRow('Scale', 1, 20, 0.5, (v) => patchSelLayer({ scale: v }));
    refs.lRough = makeSliderRow('Roughness', 0.05, 1, 0.02, (v) => patchSelLayer({ roughness: v }));
    refs.lMetal = makeSliderRow('Metallic', 0, 1, 0.02, (v) => patchSelLayer({ metallic: v }));
    refs.lHeight = makeSliderRow('Height', 0, 1, 0.02, (v) => patchSelLayer({ height: v }));
    // Anti-repetition: per-tile/plank/stone colour, roughness and height jitter plus macro variation.
    refs.lVariation = makeSliderRow('Variation', 0, 1, 0.02, (v) => patchSelLayer({ variation: v }));
    refs.lMaskThr = makeSliderRow('Mask amount', 0, 1, 0.02, (v) => patchSelLayer({ maskThreshold: v }));
    refs.lReseed = h('button', {
      type: 'button', text: 'New random seed', 'aria-label': 'Randomize layer seed',
      onclick: () => patchSelLayer({ seed: 1 + Math.floor(Math.random() * 99999) }),
    });

    // Text / Decal sub-panel
    refs.dText = h('input', { type: 'text', 'aria-label': 'Decal Text', oninput: (e) => patchSelLayer({ decalText: e.target.value, kind: 'decal', pattern: 'decal' }) });
    refs.dFont = h('select', { 'aria-label': 'Decal Font', onchange: (e) => patchSelLayer({ decalFont: e.target.value }) },
      h('option', { value: 'sans', text: 'Sans-Serif' }),
      h('option', { value: 'mono', text: 'Monospace' }),
      h('option', { value: 'serif', text: 'Serif' })
    );
    refs.dAlign = h('select', { 'aria-label': 'Decal Align', onchange: (e) => patchSelLayer({ decalAlign: e.target.value }) },
      h('option', { value: 'left', text: 'Left' }),
      h('option', { value: 'center', text: 'Center' }),
      h('option', { value: 'right', text: 'Right' })
    );
    refs.dStroke = h('input', { type: 'checkbox', 'aria-label': 'Decal Stroke', onchange: (e) => patchSelLayer({ decalStroke: e.target.checked }) });
    refs.dScale = makeSliderRow('Text Size', 0.08, 0.65, 0.02, (v) => patchSelLayer({ decalScale: v }));
    refs.decalBox = h('div', { class: 'mc-decal-box', hidden: true },
      h('label', { text: 'Text' }), refs.dText,
      h('label', { text: 'Font' }), refs.dFont,
      h('label', { text: 'Align' }), refs.dAlign,
      h('label', { text: 'Outline' }), h('div', { class: 'row', style: 'gap:6px' }, refs.dStroke, h('span', { class: 'dim', style: 'font-size:10px', text: 'Dark stroke' })),
      refs.dScale.lbl, refs.dScale.row
    );

    refs.layersPane = h('div', { class: 'mc-pane' },
      h('div', { class: 'mc-hdr wrap' },
        h('span', { class: 'mc-title', text: 'Layer Stack' }),
        h('div', { class: 'row wrap', style: 'gap:3px' }, refs.addLayerBtn, refs.addDecalBtn, refs.dupLayerBtn, refs.mergeLayerBtn, refs.orderLockBtn)
      ),
      refs.layerSearch,
      refs.layerList,
      h('div', { class: 'mc-sect', text: 'Active Layer' }),
      h('div', { class: 'mc-props' },
        h('label', { text: 'Name' }), refs.lName,
        h('label', { text: 'Pattern' }), refs.lPattern,
        h('label', { text: 'Blend' }), refs.lBlend,
        h('label', { text: 'Mask' }), refs.lMask,
        h('label', { text: 'Mask Opts' }), h('div', { class: 'row', style: 'gap:8px;font-size:10px' }, h('label', { class: 'row', style: 'gap:3px' }, refs.lMaskEn, 'On'), h('label', { class: 'row', style: 'gap:3px' }, refs.lMaskInv, 'Invert')),
        h('label', { text: 'Color' }), refs.lColor,
        refs.lOpacity.lbl, refs.lOpacity.row,
        refs.lFill.lbl, refs.lFill.row,
        refs.lScale.lbl, refs.lScale.row,
        refs.lRough.lbl, refs.lRough.row,
        refs.lMetal.lbl, refs.lMetal.row,
        refs.lHeight.lbl, refs.lHeight.row,
        refs.lVariation.lbl, refs.lVariation.row,
        refs.lMaskThr.lbl, refs.lMaskThr.row,
        h('label', { text: 'Seed' }), refs.lReseed
      ),
      refs.decalBox
    );

    // Embedded REAL Interactive Material Graph Pane
    refs.graphKindSel = h('select', { 'aria-label': 'Add Node Kind' });
    refs.graphAddBtn = h('button', {
      class: 'primary', text: '+ Add',
      onclick: () => {
        const m = getActiveMat(api.getSnapshot());
        const GE = getGE();
        if (!m || !GE) return;
        const g = getGraphFor(m);
        const node = GE.addNode(g, refs.graphKindSel.value || 'FBMNoise', 30 + (g.nodes.length * 18) % 160, 30 + (g.nodes.length * 22) % 140);
        selGraphNodeId = node.id;
        commitGraph(m, g, true);
      },
    });
    refs.graphDelBtn = h('button', {
      class: 'delbtn', text: 'Delete Node',
      onclick: () => {
        const m = getActiveMat(api.getSnapshot());
        const GE = getGE();
        if (!m || !GE || !selGraphNodeId) return;
        const g = getGraphFor(m);
        if (!GE.removeNode(g, selGraphNodeId)) { api.onToast && api.onToast('Output node cannot be deleted.'); return; }
        selGraphNodeId = g.nodes[0]?.id || '';
        pendingWire = null;
        commitGraph(m, g, true);
      },
    });
    refs.graphWireHint = h('div', { class: 'dim mc-wire-hint', text: 'Drag nodes. Tap an output dot then an input dot to wire. Double-click a wire to remove.' });
    refs.graphBoard = h('div', { class: 'mc-minigraph' });
    refs.graphInsp = h('div', { class: 'mc-props mc-graph-insp' });

    refs.graphPane = h('div', { class: 'mc-pane', hidden: true },
      h('div', { class: 'row wrap', style: 'gap:4px' }, refs.graphKindSel, refs.graphAddBtn, refs.graphDelBtn),
      refs.graphWireHint,
      refs.graphBoard,
      h('div', { class: 'mc-sect', text: 'Node Properties' }),
      refs.graphInsp
    );

    refs.wgslPre = h('pre', { class: 'mc-wgsl mono' });
    refs.wgslPane = h('div', { class: 'mc-pane', hidden: true }, refs.wgslPre);

    const rightCol = h('div', { class: 'mc-col mc-right' },
      h('div', { class: 'mc-hdr' },
        h('span', { class: 'mc-title', text: 'Authoring' }),
        h('div', { class: 'row', style: 'gap:3px' }, refs.tabLayers, refs.tabGraph, refs.tabWgsl)
      ),
      refs.layersPane,
      refs.graphPane,
      refs.wgslPane
    );

    // Mount once!
    hostEl.replaceChildren(leftCol, centerCol, rightCol);

    function setRightTab(tab) {
      rightTab = tab;
      refs.tabLayers.classList.toggle('on', tab === 'layers');
      refs.tabGraph.classList.toggle('on', tab === 'graph');
      refs.tabWgsl.classList.toggle('on', tab === 'wgsl');
      refs.layersPane.hidden = tab !== 'layers';
      refs.graphPane.hidden = tab !== 'graph';
      refs.wgslPane.hidden = tab !== 'wgsl';
      const m = getActiveMat(api.getSnapshot());
      if (m) {
        if (tab === 'graph') renderGraphUI(m);
        if (tab === 'wgsl') renderWgsl(m);
      }
    }

    function populateGraphKinds() {
      const GE = getGE();
      if (!GE || refs.graphKindSel.options.length) return;
      for (const [k, def] of Object.entries(GE.NODE_DEFS)) {
        if (k === 'OutputPBR') continue;
        refs.graphKindSel.append(h('option', { value: k, text: def.title + ' (' + def.cat + ')' }));
      }
    }

    function patchSelLayer(patch) {
      const snap = api.getSnapshot();
      const m = getActiveMat(snap);
      if (!m || !m.layers.length) return;
      if (selectedLayerIdx >= m.layers.length) selectedLayerIdx = m.layers.length - 1;
      const layer = m.layers[selectedLayerIdx];
      if (!layer) return;
      delete customPaintedMaps[m.id];
      // Immediate optimistic local update so slider stays silky smooth even on Wasm/mobile
      Object.assign(layer, patch);
      if (patch.scale !== undefined) layer.uvScale = patch.scale;
      api.cmd('mat.layer.update', { id: m.id, layerId: layer.id, index: selectedLayerIdx, patch });
      layerListKey = '';
      lastSynthKey = '';
      ensureSynthesis(m, true);
      needsDraw = true;
    }

    function syncSourceToggle(mat) {
      const ug = isUsingGraph(mat);
      refs.srcLayersBtn.classList.toggle('on', !ug);
      refs.srcGraphBtn.classList.toggle('on', ug);
      refs.paintedBadge.textContent = customPaintedMaps[mat.id] ? '· Painted override active' : '';
    }

    function ensureSynthesis(mat, force) {
      const helpers = global.FMEnvMatHelpers;
      const GE = getGE();
      if (!mat || !helpers) return null;
      const painted = customPaintedMaps[mat.id];
      if (painted) {
        const pk = mat.id + '@painted@' + (painted._ver || 1);
        if (force || pk !== lastSynthKey) {
          cachedMaps = painted;
          lastSynthKey = pk;
          if (previewGL) previewGL.uploadMaps(cachedMaps, pk);
          drawMapThumbnails();
          needsDraw = true;
        }
        return cachedMaps;
      }
      const ug = isUsingGraph(mat) && !!GE;
      const k = mat.id + '@' + (ug ? 'G' : 'L') + '@' + (mat.version || 0) + '@' + (mat._graphVer || 0) + '@' + JSON.stringify(mat.layers || []);
      if (force || k !== lastSynthKey || !cachedMaps) {
        if (ug) {
          const g = getGraphFor(mat);
          cachedMaps = GE.evaluateGraph(g, 96, { includePreviews: false });
        } else {
          cachedMaps = api.bake ? api.bake(mat.id, 192) : helpers.synthesizeMaterialMaps(mat, 96);
        }
        lastSynthKey = k;
        if (previewGL) previewGL.uploadMaps(cachedMaps, k);
        drawMapThumbnails();
        needsDraw = true;
      }
      return cachedMaps;
    }

    function drawMapThumbnails() {
      if (!cachedMaps) return;
      const s = mapDim(cachedMaps);
      if (!s || s < 1) return;
      for (const ch of ['albedo', 'normal', 'roughness', 'metallic', 'ao']) {
        const cv = mapCanvases[ch];
        const data = cachedMaps[ch];
        if (!cv || !data || data.length < s * s * 4) continue;
        if (cv.width !== s || cv.height !== s) { cv.width = s; cv.height = s; }
        const ctx = cv.getContext('2d');
        const img = ctx.createImageData(s, s);
        img.data.set(data.subarray ? data.subarray(0, s * s * 4) : data);
        ctx.putImageData(img, 0, 0);
      }
    }

    function renderGraphUI(mat) {
      populateGraphKinds();
      const GE = getGE();
      if (!GE || !mat) return;
      const g = getGraphFor(mat);
      if (!selGraphNodeId || !g.nodes.some((n) => n.id === selGraphNodeId)) {
        selGraphNodeId = g.nodes[0]?.id || '';
      }
      // Compute compact positions inside the mini board
      const NW = 112, NH = 56;
      const maxX = Math.max(460, ...g.nodes.map((n) => n.x + NW + 30));
      const maxY = Math.max(240, ...g.nodes.map((n) => n.y + NH + 60));

      const svgNS = 'http://www.w3.org/2000/svg';
      const svg = document.createElementNS(svgNS, 'svg');
      svg.setAttribute('class', 'mc-mg-wires');
      svg.setAttribute('width', String(maxX));
      svg.setAttribute('height', String(maxY));

      const nodePos = new Map(g.nodes.map((n) => [n.id, n]));
      for (const w of g.wires) {
        const fn = nodePos.get(w.from), tn = nodePos.get(w.to);
        if (!fn || !tn) continue;
        const fDef = GE.NODE_DEFS[fn.kind] || GE.NODE_DEFS.FBMNoise;
        const tDef = GE.NODE_DEFS[tn.kind] || GE.NODE_DEFS.OutputPBR;
        const fi = Math.max(0, fDef.outputs.findIndex((o) => o.id === w.out));
        const ti = Math.max(0, tDef.inputs.findIndex((i) => i.id === w.in));
        const x1 = fn.x + NW, y1 = fn.y + 32 + fi * 17;
        const x2 = tn.x, y2 = tn.y + 32 + ti * 17;
        const dx = Math.max(30, Math.abs(x2 - x1) * 0.45);
        const path = document.createElementNS(svgNS, 'path');
        path.setAttribute('d', `M ${x1} ${y1} C ${x1 + dx} ${y1}, ${x2 - dx} ${y2}, ${x2} ${y2}`);
        path.setAttribute('stroke', '#6fb0e8');
        path.setAttribute('stroke-width', '2.5');
        path.setAttribute('fill', 'none');
        path.style.pointerEvents = 'stroke';
        path.style.cursor = 'pointer';
        const title = document.createElementNS(svgNS, 'title');
        title.textContent = 'Double-click to disconnect';
        path.append(title);
        path.addEventListener('dblclick', (e) => {
          e.stopPropagation();
          GE.disconnectWire(g, w.to, w.in);
          commitGraph(mat, g, true);
        });
        svg.append(path);
      }

      const stage = h('div', { class: 'mc-mg-stage', style: `width:${maxX}px;height:${maxY}px` }, svg);
      for (const n of g.nodes) {
        const def = GE.NODE_DEFS[n.kind] || GE.NODE_DEFS.FBMNoise;
        const card = h('div', {
          class: 'mc-mg-node' + (n.id === selGraphNodeId ? ' sel' : ''),
          style: `left:${n.x}px;top:${n.y}px;width:${NW}px`,
          onpointerdown: (e) => {
            if (e.target.classList.contains('mc-pin')) return;
            selGraphNodeId = n.id;
            const startX = e.clientX, startY = e.clientY;
            const origX = n.x, origY = n.y;
            let moved = false;
            const onMove = (ev) => {
              const dx = ev.clientX - startX, dy = ev.clientY - startY;
              if (Math.abs(dx) + Math.abs(dy) > 3) moved = true;
              n.x = Math.max(4, Math.round(origX + dx));
              n.y = Math.max(4, Math.round(origY + dy));
              card.style.left = n.x + 'px';
              card.style.top = n.y + 'px';
            };
            const onUp = () => {
              window.removeEventListener('pointermove', onMove);
              window.removeEventListener('pointerup', onUp);
              if (moved) commitGraph(mat, g);
              else renderGraphUI(mat);
            };
            window.addEventListener('pointermove', onMove);
            window.addEventListener('pointerup', onUp);
          },
        },
          h('div', { class: 'mc-mg-head', text: n.title || def.title }),
          h('div', { class: 'mc-mg-body' },
            h('div', { class: 'mc-mg-ins' }, def.inputs.map((inp) =>
              h('div', { class: 'mc-pin-row' },
                h('button', {
                  type: 'button',
                  class: 'mc-pin in',
                  title: 'Connect to ' + inp.label + ' (click to wire / unwire)',
                  style: `background:${GE.PORT_COLORS[inp.type] || '#9ec8f2'}`,
                  onclick: (e) => {
                    e.stopPropagation();
                    if (pendingWire) {
                      const res = GE.connectWire(g, pendingWire.from, pendingWire.out, n.id, inp.id);
                      pendingWire = null;
                      if (!res.ok) { api.onToast && api.onToast(res.error); return; }
                      commitGraph(mat, g, true);
                    } else {
                      GE.disconnectWire(g, n.id, inp.id);
                      commitGraph(mat, g, true);
                    }
                  },
                }),
                h('span', { text: inp.label })
              )
            )),
            h('div', { class: 'mc-mg-outs' }, def.outputs.map((out) =>
              h('div', { class: 'mc-pin-row right' },
                h('span', { text: out.label }),
                h('button', {
                  type: 'button',
                  class: 'mc-pin out' + (pendingWire && pendingWire.from === n.id && pendingWire.out === out.id ? ' armed' : ''),
                  title: 'Start wire from ' + out.label,
                  style: `background:${GE.PORT_COLORS[out.type] || '#f2b866'}`,
                  onclick: (e) => {
                    e.stopPropagation();
                    pendingWire = (pendingWire && pendingWire.from === n.id) ? null : { from: n.id, out: out.id };
                    renderGraphUI(mat);
                  },
                })
              )
            ))
          )
        );
        stage.append(card);
      }
      refs.graphWireHint.textContent = pendingWire
        ? 'Now click an input dot on another node to connect wire (click source again to cancel).'
        : 'Drag nodes. Click output dot → input dot to wire. Double-click wire to remove.';
      const gbST = refs.graphBoard.scrollTop, gbSL = refs.graphBoard.scrollLeft;
      refs.graphBoard.replaceChildren(stage);
      refs.graphBoard.scrollTop = gbST;
      refs.graphBoard.scrollLeft = gbSL;

      // Selected node inspector
      const sel = g.nodes.find((x) => x.id === selGraphNodeId);
      const giST = refs.graphInsp.scrollTop;
      refs.graphInsp.replaceChildren();
      queueMicrotask(() => { refs.graphInsp.scrollTop = giST; });
      refs.graphDelBtn.disabled = !sel || sel.kind === 'OutputPBR';
      if (!sel) return;
      const def = GE.NODE_DEFS[sel.kind] || GE.NODE_DEFS.FBMNoise;
      refs.graphInsp.append(
        h('label', { text: 'Title' }),
        h('input', { type: 'text', value: sel.title || def.title, onchange: (e) => { sel.title = e.target.value; commitGraph(mat, g); } })
      );
      for (const spec of (def.params || [])) {
        refs.graphInsp.append(h('label', { text: spec.label }));
        if (spec.kind === 'color') {
          refs.graphInsp.append(h('input', {
            type: 'color', value: toHex(sel.params[spec.key]),
            onchange: (e) => { sel.params[spec.key] = fromHex(e.target.value); commitGraph(mat, g, true); },
          }));
        } else if (spec.kind === 'bool') {
          refs.graphInsp.append(h('input', {
            type: 'checkbox', checked: !!sel.params[spec.key],
            onchange: (e) => { sel.params[spec.key] = e.target.checked; commitGraph(mat, g, true); },
          }));
        } else if (spec.kind === 'select') {
          const s = h('select', { onchange: (e) => { sel.params[spec.key] = e.target.value; commitGraph(mat, g, true); } },
            spec.options.map((o) => h('option', { value: o, text: o, selected: o === sel.params[spec.key] })));
          refs.graphInsp.append(s);
        } else {
          const sr = makeSliderRow(spec.label, spec.min, spec.max, spec.step, (v) => {
            sel.params[spec.key] = v;
            localGraphByMat[mat.id] = g;
            if (!isUsingGraph(mat)) { mat.useGraph = true; syncSourceToggle(mat); }
            lastSynthKey = '';
            ensureSynthesis(mat, true);
            needsDraw = true;
          }, () => commitGraph(mat, g, true));
          sr.set(sel.params[spec.key] ?? spec.min);
          refs.graphInsp.append(sr.row);
        }
      }
    }

    function renderWgsl(mat) {
      const GE = getGE();
      const helpers = global.FMEnvMatHelpers;
      if (isUsingGraph(mat) && GE) {
        refs.wgslPre.textContent = GE.emitGraphWgsl(getGraphFor(mat), mat.name);
      } else {
        refs.wgslPre.textContent = api.wgsl ? api.wgsl(mat.id) : (helpers ? helpers.emitMaterialWgsl(mat) : '');
      }
    }

    function render() {
      if (hostEl.hidden) return;
      const snap = api.getSnapshot();
      const helpers = global.FMEnvMatHelpers;
      if (!snap || !helpers) return;
      const mats = snap.materials || [];
      const mat = getActiveMat(snap);
      if (!mat) return;

      ensureSynthesis(mat, false);
      syncSourceToggle(mat);

      refs.previewTitle.textContent = '3D PBR · ' + mat.name;
      const selNode = (snap.nodes || []).find((n) => n.id === snap.selection);
      refs.applyBtn.textContent = selNode ? 'Apply to "' + selNode.name + '"' : 'Apply to Selected Node';

      // Presets row (rebuild only when active preset changes)
      const pKey = mat.id + '|' + mat.preset;
      if (pKey !== presetRowKey) {
        presetRowKey = pKey;
        refs.presetsBox.replaceChildren(
          ...(snap.materialPresets || helpers.MATERIAL_PRESETS || Object.keys(PRESET_LABELS)).map((pid) =>
            h('button', {
              class: mat.preset === pid ? 'on' : '',
              text: PRESET_LABELS[pid] || pid,
              onclick: () => {
                delete customPaintedMaps[mat.id];
                delete localGraphByMat[mat.id];
                api.cmd('mat.preset', { id: mat.id, preset: pid });
              },
            })
          )
        );
      }

      // Material list (preserve scrollTop!)
      const mlKey = mats.map((m) => m.id + ':' + m.name + ':' + (m.layers || []).length).join('|') + '@' + mat.id;
      if (mlKey !== matListKey) {
        matListKey = mlKey;
        const st = refs.matList.scrollTop;
        refs.matList.replaceChildren(...mats.map((m) =>
          h('div', {
            class: 'mc-item' + (m.id === mat.id ? ' sel' : ''),
            onclick: () => api.cmd('mat.select', { id: m.id }),
          }, h('span', { text: m.name }), h('span', { class: 'dim', text: (m.layers || []).length + 'L' }))
        ));
        refs.matList.scrollTop = st;
      }

      // Material scalar inputs (in-place update, never destroys elements!)
      if (document.activeElement !== refs.matName && (boundMatId !== mat.id || refs.matName.value !== mat.name)) {
        refs.matName.value = mat.name || '';
      }
      refs.matUv.set(mat.uvScale ?? 1);
      refs.matNrm.set(mat.normalStrength ?? 1);
      refs.matAo.set(mat.aoStrength ?? 1);
      if (document.activeElement !== refs.matEmCol) refs.matEmCol.value = toHex(mat.emissive || [0, 0, 0]);
      refs.matEmEng.set(mat.emissiveEnergy ?? 0);
      boundMatId = mat.id;

      // Layer list (rebuild only on structural/selection/visibility/routing change)
      if (selectedLayerIdx >= mat.layers.length) selectedLayerIdx = Math.max(0, mat.layers.length - 1);
      const llKey = mat.id + '|' + selectedLayerIdx + '|' + orderLocked + '|' + layerSearchQuery + '|' + mat.layers.map((l) => l.id + ':' + l.name + ':' + l.pattern + ':' + (layerOn(l) ? 1 : 0) + ':' + (l.solo ? 1 : 0) + ':' + JSON.stringify(l.channels || {}) + ':' + toHex(layerColor(l))).join(',');
      if (llKey !== layerListKey) {
        layerListKey = llKey;
        const st = refs.layerList.scrollTop;
        const rows = [];
        mat.layers.forEach((layer, idx) => {
          if (layerSearchQuery && !String(layer.name || '').toLowerCase().includes(layerSearchQuery) && !String(layer.pattern || '').toLowerCase().includes(layerSearchQuery)) return;
          const chMap = helpers.normalizeLayerChannels ? helpers.normalizeLayerChannels(layer) : { color: true, metal: true, rough: true, normal: true, height: true, alpha: true, emissive: false };
          const rowEl = h('div', {
            class: 'mc-layer' + (idx === selectedLayerIdx ? ' sel' : '') + (layerOn(layer) ? '' : ' off'),
            draggable: !orderLocked,
            ondragstart: (e) => {
              if (orderLocked) { e.preventDefault(); return; }
              dragLayerIdx = idx;
              e.dataTransfer && (e.dataTransfer.effectAllowed = 'move');
            },
            ondragover: (e) => {
              if (orderLocked || dragLayerIdx < 0 || dragLayerIdx === idx) return;
              e.preventDefault();
              rowEl.classList.add('dragover');
            },
            ondragleave: () => rowEl.classList.remove('dragover'),
            ondrop: (e) => {
              e.preventDefault();
              rowEl.classList.remove('dragover');
              if (orderLocked || dragLayerIdx < 0 || dragLayerIdx === idx) return;
              const from = dragLayerIdx;
              const delta = idx > from ? 1 : -1;
              const steps = Math.abs(idx - from);
              const moving = mat.layers[from];
              if (moving) {
                for (let s = 0; s < steps; s++) api.cmd('mat.layer.move', { id: mId(mat), layerId: moving.id, dir: delta, delta });
                selectedLayerIdx = idx;
              }
              dragLayerIdx = -1;
              layerListKey = ''; lastSynthKey = ''; render();
            },
            onclick: () => { selectedLayerIdx = idx; render(); },
          },
          h('div', { class: 'mc-layer-top' },
            h('span', { class: 'mc-drag' + (orderLocked ? ' locked' : ''), title: orderLocked ? 'Order locked' : 'Drag to reorder layer', text: '⋮⋮' }),
            h('input', {
              type: 'checkbox',
              checked: layerOn(layer),
              'aria-label': 'Toggle ' + layer.name,
              onclick: (e) => {
                e.stopPropagation();
                delete customPaintedMaps[mat.id];
                layer.enabled = !layerOn(layer);
                if (layer.visible !== undefined) layer.visible = layer.enabled;
                api.cmd('mat.layer.update', { id: mat.id, layerId: layer.id, index: idx, patch: { enabled: layer.enabled, visible: layer.enabled } });
                layerListKey = ''; lastSynthKey = ''; ensureSynthesis(mat, true); render();
              },
            }),
            h('span', { class: 'mc-swatch', style: 'background:' + toHex(layerColor(layer)) }),
            h('span', { class: 'grow mc-layer-name', text: layer.name + ' (' + layer.pattern + ')' }),
            h('button', {
              type: 'button',
              class: 'mc-solo' + (layer.solo ? ' on' : ''),
              title: 'Solo this layer',
              'aria-label': 'Solo ' + layer.name,
              onclick: (e) => {
                e.stopPropagation();
                layer.solo = !layer.solo;
                api.cmd('mat.layer.update', { id: mat.id, layerId: layer.id, index: idx, patch: { solo: layer.solo } });
                layerListKey = ''; lastSynthKey = ''; ensureSynthesis(mat, true); render();
              },
            }, 'S'),
            h('button', { type: 'button', class: 'icon', 'aria-label': 'Move layer up', disabled: orderLocked || idx === 0, onclick: (e) => { e.stopPropagation(); selectedLayerIdx = Math.max(0, idx - 1); api.cmd('mat.layer.move', { id: mat.id, layerId: layer.id, dir: -1, delta: -1 }); layerListKey = ''; } }, '↑'),
            h('button', { type: 'button', class: 'icon', 'aria-label': 'Move layer down', disabled: orderLocked || idx === mat.layers.length - 1, onclick: (e) => { e.stopPropagation(); selectedLayerIdx = Math.min(mat.layers.length - 1, idx + 1); api.cmd('mat.layer.move', { id: mat.id, layerId: layer.id, dir: 1, delta: 1 }); layerListKey = ''; } }, '↓'),
            h('button', { type: 'button', class: 'delbtn', 'aria-label': 'Delete layer ' + layer.name, disabled: mat.layers.length <= 1, onclick: (e) => { e.stopPropagation(); selectedLayerIdx = Math.max(0, selectedLayerIdx - 1); api.cmd('mat.layer.remove', { id: mat.id, layerId: layer.id, index: idx }); layerListKey = ''; } }, '✕')
          ),
          h('div', { class: 'mc-ch-chips', title: 'Channel routing: Color, Metallic, Roughness, Normal, Height, Alpha, Emission' },
            ...CH_CHIPS.map(([ck, lbl, title]) =>
              h('button', {
                type: 'button',
                class: 'mc-ch-chip' + (chMap[ck] ? ' on' : ''),
                title: title + (chMap[ck] ? ' (active)' : ' (bypassed)'),
                'aria-label': layer.name + ' ' + title,
                'aria-pressed': chMap[ck] ? 'true' : 'false',
                onclick: (e) => {
                  e.stopPropagation();
                  const next = Object.assign({}, chMap, { [ck]: !chMap[ck] });
                  layer.channels = next;
                  delete customPaintedMaps[mat.id];
                  api.cmd('mat.layer.update', { id: mat.id, layerId: layer.id, index: idx, patch: { channels: next } });
                  layerListKey = ''; lastSynthKey = ''; ensureSynthesis(mat, true); render();
                },
              }, lbl)
            )
          ));
          rows.push(rowEl);
        });
        refs.layerList.replaceChildren(...rows);
        refs.layerList.scrollTop = st;
      }

      // Active Layer controls (in-place update!)
      const selLayer = mat.layers[selectedLayerIdx];
      if (selLayer) {
        const patterns = snap.materialPatterns || helpers.LAYER_PATTERNS;
        if (refs.lPattern.options.length !== patterns.length) {
          refs.lPattern.replaceChildren(...patterns.map((pt) => h('option', { value: pt, text: pt })));
        }
        if (refs.lBlend.options.length !== helpers.BLEND_MODES.length) {
          refs.lBlend.replaceChildren(...helpers.BLEND_MODES.map((bm) => h('option', { value: bm, text: bm })));
        }
        const masks = snap.materialMasks || helpers.MASK_TYPES;
        if (refs.lMask.options.length !== masks.length) {
          refs.lMask.replaceChildren(...masks.map((mk) => h('option', { value: mk, text: mk })));
        }
        if (document.activeElement !== refs.lName && (boundLayerId !== selLayer.id || refs.lName.value !== selLayer.name)) {
          refs.lName.value = selLayer.name || '';
        }
        if (document.activeElement !== refs.lPattern) refs.lPattern.value = selLayer.pattern || 'fbm';
        if (document.activeElement !== refs.lBlend) refs.lBlend.value = layerBlend(selLayer);
        if (document.activeElement !== refs.lMask) refs.lMask.value = selLayer.maskType || 'none';
        refs.lMaskEn.checked = selLayer.maskEnabled !== false;
        refs.lMaskInv.checked = !!selLayer.maskInvert;
        if (document.activeElement !== refs.lColor) refs.lColor.value = toHex(layerColor(selLayer));
        refs.lOpacity.set(selLayer.opacity ?? 1);
        refs.lFill.set(selLayer.fill ?? 1);
        refs.lScale.set(layerScale(selLayer));
        refs.lRough.set(selLayer.roughness ?? 0.5);
        refs.lMetal.set(selLayer.metallic ?? 0);
        refs.lHeight.set(selLayer.height ?? 0.5);
        refs.lVariation.set(selLayer.variation ?? 0);
        refs.lMaskThr.set(selLayer.maskThreshold ?? 0.5);
        const isDecal = selLayer.kind === 'decal' || selLayer.pattern === 'decal';
        refs.decalBox.hidden = !isDecal;
        if (isDecal) {
          if (document.activeElement !== refs.dText) refs.dText.value = selLayer.decalText || 'FM-01';
          if (document.activeElement !== refs.dFont) refs.dFont.value = selLayer.decalFont || 'sans';
          if (document.activeElement !== refs.dAlign) refs.dAlign.value = selLayer.decalAlign || 'center';
          refs.dStroke.checked = selLayer.decalStroke !== false;
          refs.dScale.set(selLayer.decalScale ?? 0.28);
        }
        boundLayerId = selLayer.id;
      }

      if (rightTab === 'graph' && !activeDrag) renderGraphUI(mat);
      if (rightTab === 'wgsl') renderWgsl(mat);
    }

    const mId = (m) => (m && m.id) || '';

    // Gentle on-demand preview loop (never starves CPU/SwiftShader or interrupts UI)
    function tickPreview(ts) {
      if (!hostEl.hidden && previewGL && (autoSpin || needsDraw)) {
        if (!autoSpin || ts - lastDrawTime >= 50) {
          const snap = api.getSnapshot();
          const mat = getActiveMat(snap);
          if (mat) {
            ensureSynthesis(mat, false);
            if (autoSpin) yaw += 0.025;
            const baseShaded = (api.bake && !isUsingGraph(mat) && !customPaintedMaps[mat.id])
              ? Object.assign({}, mat, { uvScale: 1, normalStrength: 1, aoStrength: 1 })
              : mat;
            const shaded = Object.assign({}, baseShaded, { _viewMode: previewViewMode });
            previewGL.draw(shape, yaw, pitch, shaded, snap.env || snap.environment);
            needsDraw = false;
            lastDrawTime = ts;
          }
        }
      }
      rafId = requestAnimationFrame(tickPreview);
    }

    rafId = requestAnimationFrame(tickPreview);
    return {
      render: () => render(),
      forceRender: () => { layerListKey = ''; matListKey = ''; presetRowKey = ''; lastSynthKey = ''; render(); },
      applyPaintedMaps(matId, maps) {
        const snap = api.getSnapshot();
        const id = matId || (getActiveMat(snap)?.id);
        if (!id || !maps) return;
        customPaintedMaps[id] = Object.assign({}, maps, { _ver: Date.now() });
        lastSynthKey = '';
        render();
      },
      dispose: () => cancelAnimationFrame(rafId),
    };
  }

  global.FMMaterialEditor = { create };
})(typeof window !== 'undefined' ? window : globalThis);
