// ============================================================================
// FM Engine — TextureCraft & Material Maker Workspace (web-preview/js/material-editor.js)
// ----------------------------------------------------------------------------
// Provides:
//   * Left: Material Library + Presets + Global Surface Props + Apply / Export ZIP
//   * Center: Interactive Live WebGL2 PBR 3D Preview (Sphere/Cube/Torus) + 5 Channel Maps
//   * Right: TextureCraft Layer Stack (Fill + Smart Masks) + MaterialCraft Node Graph + WGSL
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

  // Layer field accessors: the C++ LayeredMaterial snapshot uses baseColor / uvScale /
  // visible / blendMode; the JS fallback host used color / scale / enabled / blend.
  const layerColor = (l) => (l && (l.baseColor || l.color)) || [0.7, 0.7, 0.7];
  const layerScale = (l) => Number(l && (l.uvScale ?? l.scale)) || 4;
  const layerOn = (l) => !!l && (l.visible ?? l.enabled) !== false;
  const layerBlend = (l) => (l && (l.blendMode || l.blend)) || 'normal';
  const PRESET_LABELS = {
    clean_pbr: 'Standard', mossy_brick: 'Mossy Brick', brushed_steel: 'Steel',
    aged_wood: 'Wood', volcanic_rock: 'Basalt', painted_metal: 'Painted',
  };
  const toHex = (c) => '#' + (c || [0.8, 0.8, 0.8]).slice(0, 3).map((x) => Math.max(0, Math.min(255, Math.round(x * 255))).toString(16).padStart(2, '0')).join('');
  const fromHex = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16) / 255);

  function buildUvSphere(rings, segs) {
    const pos = [];
    const idx = [];
    for (let y = 0; y <= rings; y++) {
      const v = y / rings;
      const phi = v * Math.PI;
      for (let x = 0; x <= segs; x++) {
        const u = x / segs;
        const theta = u * Math.PI * 2;
        const nx = -Math.cos(theta) * Math.sin(phi);
        const ny = Math.cos(phi);
        const nz = Math.sin(theta) * Math.sin(phi);
        pos.push(nx * 0.9, ny * 0.9, nz * 0.9, nx, ny, nz, u, 1 - v);
      }
    }
    for (let y = 0; y < rings; y++) {
      for (let x = 0; x < segs; x++) {
        const a = y * (segs + 1) + x;
        const b = a + segs + 1;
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
        v.push(
          (n[0] + rx[0] * sx + ry[0] * sy) * 0.65,
          (n[1] + rx[1] * sx + ry[1] * sy) * 0.65,
          (n[2] + rx[2] * sx + ry[2] * sy) * 0.65,
          n[0], n[1], n[2], u, vv
        );
      }
      idx.push(base, base + 1, base + 2, base, base + 2, base + 3);
      base += 4;
    }
    return { v: new Float32Array(v), i: new Uint16Array(idx) };
  }

  function buildTorus(R, r, segU, segV) {
    const v = [], idx = [];
    for (let j = 0; j <= segV; j++) {
      const phi = (j / segV) * Math.PI * 2;
      const cp = Math.cos(phi), sp = Math.sin(phi);
      for (let i = 0; i <= segU; i++) {
        const theta = (i / segU) * Math.PI * 2;
        const ct = Math.cos(theta), st = Math.sin(theta);
        const px = (R + r * cp) * ct;
        const py = r * sp;
        const pz = (R + r * cp) * st;
        v.push(px, py, pz, cp * ct, sp, cp * st, (i / segU) * 2, j / segV);
      }
    }
    for (let j = 0; j < segV; j++) {
      for (let i = 0; i < segU; i++) {
        const a = j * (segU + 1) + i;
        const b = a + segU + 1;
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
out vec4 frag;
void main() {
  vec2 uv = vUv * max(0.25, uUvScale);
  vec3 base = texture(uAlbedo, uv).rgb;
  float rough = clamp(texture(uRough, uv).r, 0.05, 0.98);
  float metal = clamp(texture(uMetal, uv).r, 0.0, 1.0);
  float ao = mix(1.0, texture(uAo, uv).r, clamp(uAoStr, 0.0, 1.5));
  vec3 nMap = texture(uNormal, uv).rgb * 2.0 - 1.0;

  vec3 n = normalize(vNormal);
  vec3 upRef = abs(n.y) < 0.92 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 tX = normalize(cross(upRef, n));
  vec3 bY = cross(n, tX);
  n = normalize(n + (tX * nMap.x + bY * nMap.y) * clamp(uNormalStr, 0.0, 2.0) * 0.5);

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
    const gl = canvas.getContext('webgl2', { antialias: true, alpha: false });
    if (!gl) return null;
    const compile = (type, src) => {
      const sh = gl.createShader(type);
      gl.shaderSource(sh, src);
      gl.compileShader(sh);
      return sh;
    };
    const p = gl.createProgram();
    gl.attachShader(p, compile(gl.VERTEX_SHADER, PREVIEW_VS));
    gl.attachShader(p, compile(gl.FRAGMENT_SHADER, PREVIEW_FS));
    gl.linkProgram(p);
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
      gl.enableVertexAttribArray(0);
      gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 32, 0);
      gl.enableVertexAttribArray(1);
      gl.vertexAttribPointer(1, 3, gl.FLOAT, false, 32, 12);
      gl.enableVertexAttribArray(2);
      gl.vertexAttribPointer(2, 2, gl.FLOAT, false, 32, 24);
      const ibo = gl.createBuffer();
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
      gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, g.i, gl.STATIC_DRAW);
      gl.bindVertexArray(null);
      return { vao, count: g.i.length };
    };
    const geos = {
      sphere: uploadGeo(buildUvSphere(28, 36)),
      cube: uploadGeo(buildCube()),
      torus: uploadGeo(buildTorus(0.62, 0.26, 36, 20)),
    };
    const mkTex = () => {
      const t = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, t);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      return t;
    };
    const tex = { albedo: mkTex(), normal: mkTex(), roughness: mkTex(), metallic: mkTex(), ao: mkTex() };
    let texVersionKey = '';

    const uploadMaps = (maps, key) => {
      if (texVersionKey === key) return;
      texVersionKey = key;
      for (const [k, t] of Object.entries(tex)) {
        gl.bindTexture(gl.TEXTURE_2D, t);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, maps.size, maps.size, 0, gl.RGBA, gl.UNSIGNED_BYTE, maps[k]);
        gl.generateMipmap(gl.TEXTURE_2D);
      }
    };

    const draw = (shape, yaw, pitch, mat, env) => {
      const w = canvas.width, hh = canvas.height;
      gl.viewport(0, 0, w, hh);
      const zen = (env && env.enabled && env.zenithColor) || [0.10, 0.12, 0.16];
      const hor = (env && env.enabled && env.horizonColor) || [0.16, 0.19, 0.24];
      gl.clearColor((zen[0] + hor[0]) * 0.42, (zen[1] + hor[1]) * 0.42, (zen[2] + hor[2]) * 0.42, 1);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      gl.enable(gl.DEPTH_TEST);
      gl.useProgram(p);

      const cy = Math.cos(yaw), sy = Math.sin(yaw);
      const cp = Math.cos(pitch), sp = Math.sin(pitch);
      const dist = 2.6;
      const ex = dist * cp * sy, ey = dist * sp, ez = dist * cp * cy;
      // Camera looking at origin
      const fx = -ex, fy = -ey, fz = -ez;
      const fl = Math.hypot(fx, fy, fz) || 1;
      const fnx = fx / fl, fny = fy / fl, fnz = fz / fl;
      let rx = -fnz, ry = 0, rz = fnx;
      const rl = Math.hypot(rx, ry, rz) || 1;
      rx /= rl; rz /= rl;
      const ux = ry * fnz - rz * fny;
      const uy = rz * fnx - rx * fnz;
      const uz = rx * fny - ry * fnx;
      const view = [
        rx, ux, -fnx, 0,
        ry, uy, -fny, 0,
        rz, uz, -fnz, 0,
        -(rx * ex + ry * ey + rz * ez), -(ux * ex + uy * ey + uz * ez), -(-fnx * ex - fny * ey - fnz * ez), 1,
      ];
      const f = 1 / Math.tan((42 * Math.PI) / 360);
      const asp = w / Math.max(1, hh), near = 0.1, far = 20;
      const nf = 1 / (near - far);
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
      const gi = (env && env.gi) || { skyFill: [0.34, 0.40, 0.52], groundFill: [0.16, 0.15, 0.14] };

      gl.uniformMatrix4fv(u.uMvp, false, mvp);
      gl.uniformMatrix3fv(u.uNormalMat, false, new Float32Array([1, 0, 0, 0, 1, 0, 0, 0, 1]));
      gl.uniform1f(u.uUvScale, mat.uvScale || 1.0);
      gl.uniform1f(u.uNormalStr, mat.normalStrength ?? 1.0);
      gl.uniform1f(u.uAoStr, mat.aoStrength ?? 1.0);
      const em = mat.emissive || [0, 0, 0];
      const ee = mat.emissiveEnergy || 0;
      gl.uniform3f(u.uEmissive, em[0] * ee, em[1] * ee, em[2] * ee);
      gl.uniform3f(u.uSunDir, sd[0], sd[1], sd[2]);
      gl.uniform3f(u.uSunColor, sc[0], sc[1], sc[2]);
      gl.uniform3f(u.uSkyFill, gi.skyFill[0] * 1.4, gi.skyFill[1] * 1.4, gi.skyFill[2] * 1.4);
      gl.uniform3f(u.uGroundFill, gi.groundFill[0], gi.groundFill[1], gi.groundFill[2]);
      gl.uniform3f(u.uEye, ex, ey, ez);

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

  function create(hostEl, api) {
    let shape = 'sphere';
    let selectedLayerIdx = 0;
    let showGraph = true;
    let showWgsl = false;
    let previewExpanded = false;
    let yaw = 0.55, pitch = 0.35, autoSpin = true;
    let lastRenderKey = '';
    let lastSynthKey = '';
    let cachedMaps = null;
    let previewGL = null;
    let previewCanvas = null;
    let mapCanvases = {};
    let rafId = 0;

    function getActiveMat(snap) {
      const mats = (snap && snap.materials) || [];
      return mats.find((m) => m.id === snap.activeMaterialId) || mats[0] || null;
    }

    function ensureSynthesis(mat) {
      const helpers = global.FMEnvMatHelpers;
      if (!mat || !helpers) return null;
      const k = mat.id + '@' + (mat.version || 0) + '@' + JSON.stringify(mat.layers).length;
      if (k !== lastSynthKey || !cachedMaps) {
        // Wasm host: the bake is C++ (LayeredMaterial::bakeChannels). JS synthesis only
        // runs for the JS host, which has no bake export.
        cachedMaps = api.bake ? api.bake(mat.id, 128) : helpers.synthesizeMaterialMaps(mat, 128);
        lastSynthKey = k;
        if (previewGL) previewGL.uploadMaps(cachedMaps, k);
        drawMapThumbnails();
      }
      return cachedMaps;
    }

    function drawMapThumbnails() {
      if (!cachedMaps) return;
      const size = cachedMaps.size;
      for (const ch of ['albedo', 'normal', 'roughness', 'metallic', 'ao']) {
        const cv = mapCanvases[ch];
        if (!cv) continue;
        if (cv.width !== size || cv.height !== size) { cv.width = size; cv.height = size; }
        const w = cv.width | 0, h = cv.height | 0;
        if (w <= 0 || h <= 0) continue;
        const ctx = cv.getContext('2d');
        const img = ctx.createImageData(w, h);
        img.data.set(cachedMaps[ch]);
        ctx.putImageData(img, 0, 0);
      }
    }

    function tickPreview() {
      if (!hostEl.hidden && previewGL && previewCanvas) {
        const snap = api.getSnapshot();
        const mat = getActiveMat(snap);
        if (mat) {
          ensureSynthesis(mat);
          if (autoSpin) yaw += 0.008;
          // The C++ bake already contains uvScale / normal / AO strength; don't apply them twice.
          const shaded = api.bake ? Object.assign({}, mat, { uvScale: 1, normalStrength: 1, aoStrength: 1 }) : mat;
          previewGL.draw(shape, yaw, pitch, shaded, snap.env || snap.environment);
        }
      }
      rafId = requestAnimationFrame(tickPreview);
    }

    function render(force) {
      if (hostEl.hidden) return;
      const snap = api.getSnapshot();
      const helpers = global.FMEnvMatHelpers;
      if (!snap || !helpers) return;
      const mats = snap.materials || [];
      const mat = getActiveMat(snap);
      if (!mat) return;

      const structKey = [
        mats.length,
        mat.id,
        mat.preset,
        mat.layers.length,
        selectedLayerIdx,
        shape,
        showGraph ? 1 : 0,
        showWgsl ? 1 : 0,
        snap.selection || 0,
      ].join('|');

      ensureSynthesis(mat);

      const activeEl = document.activeElement;
      if (!force && activeEl && hostEl.contains(activeEl) && (activeEl.tagName === 'INPUT' || activeEl.tagName === 'SELECT' || activeEl.tagName === 'TEXTAREA')) {
        return;
      }
      if (!force && hostEl.contains(activeEl) && structKey === lastRenderKey) {
        return;
      }
      lastRenderKey = structKey;

      if (selectedLayerIdx >= mat.layers.length) selectedLayerIdx = Math.max(0, mat.layers.length - 1);
      const selLayer = mat.layers[selectedLayerIdx] || null;
      const selNode = (snap.nodes || []).find((n) => n.id === snap.selection);

      // Build UI cleanly
      hostEl.replaceChildren();

      // 1. Left Column — Material Library & Global Props
      const lib = h('div', { class: 'mc-col mc-left' },
        h('div', { class: 'mc-hdr' },
          h('span', { class: 'mc-title', text: 'Material Library' }),
          h('button', {
            class: 'primary',
            text: '+ New',
            onclick: () => api.cmd('mat.new', { name: 'Material ' + (mats.length + 1), preset: 'clean_pbr' }),
          })
        ),
        h('div', { class: 'mc-presets' },
          (helpers.MATERIAL_PRESETS || Object.keys(PRESET_LABELS)).map((pid) =>
            h('button', {
              class: mat.preset === pid ? 'on' : '',
              text: PRESET_LABELS[pid] || pid,
              title: 'Apply ' + (PRESET_LABELS[pid] || pid) + ' smart-material stack',
              onclick: () => api.cmd('mat.preset', { id: mat.id, preset: pid }),
            })
          )
        ),
        h('div', { class: 'mc-list' },
          mats.map((m) =>
            h('div', {
              class: 'mc-item' + (m.id === mat.id ? ' sel' : ''),
              onclick: () => api.cmd('mat.select', { id: m.id }),
            }, h('span', { text: m.name }), h('span', { class: 'dim', text: m.layers.length + 'L' }))
          )
        ),
        h('div', { class: 'mc-sect', text: 'Surface & Export' }),
        h('div', { class: 'mc-props' },
          h('label', { text: 'Name' }),
          h('input', {
            type: 'text',
            value: mat.name,
            onchange: (e) => api.cmd('mat.update', { id: mat.id, name: e.target.value }),
          }),
          h('label', { text: 'UV Scale (' + (mat.uvScale || 1).toFixed(1) + ')' }),
          h('input', {
            type: 'range', min: '0.25', max: '6', step: '0.25', value: String(mat.uvScale || 1),
            oninput: (e) => api.cmd('mat.update', { id: mat.id, uvScale: Number(e.target.value) }),
          }),
          h('label', { text: 'Normal Str (' + (mat.normalStrength ?? 1).toFixed(2) + ')' }),
          h('input', {
            type: 'range', min: '0', max: '2', step: '0.05', value: String(mat.normalStrength ?? 1),
            oninput: (e) => api.cmd('mat.update', { id: mat.id, normalStrength: Number(e.target.value) }),
          }),
          h('label', { text: 'AO Strength (' + (mat.aoStrength ?? 1).toFixed(2) + ')' }),
          h('input', {
            type: 'range', min: '0', max: '1.5', step: '0.05', value: String(mat.aoStrength ?? 1),
            oninput: (e) => api.cmd('mat.update', { id: mat.id, aoStrength: Number(e.target.value) }),
          }),
          h('label', { text: 'Emissive' }),
          h('div', { class: 'row' },
            h('input', {
              type: 'color',
              value: toHex(mat.emissive || [0, 0, 0]),
              onchange: (e) => api.cmd('mat.update', { id: mat.id, emissive: fromHex(e.target.value) }),
            }),
            h('input', {
              type: 'range', class: 'grow', min: '0', max: '2.5', step: '0.05', value: String(mat.emissiveEnergy || 0),
              oninput: (e) => api.cmd('mat.update', { id: mat.id, emissiveEnergy: Number(e.target.value) }),
            })
          )
        ),
        h('div', { class: 'mc-actions' },
          h('button', {
            class: 'primary',
            text: selNode ? 'Apply to "' + selNode.name + '"' : 'Apply to Selected Node',
            onclick: () => api.cmd('mat.apply', { id: mat.id, materialId: mat.id, nodeId: snap.selection || 0 }),
          }),
          h('button', {
            text: 'Export PBR (.zip)',
            onclick: () => {
              const maps = ensureSynthesis(mat);
              const files = helpers.buildPbrExportFiles(mat, maps);
              api.onExportZip(mat, files);
            },
          })
        )
      );

      // 2. Center Column — 3D PBR Live Viewport + 2D Map Channel Strip
      previewCanvas = h('canvas', { class: 'mc-glcanvas', width: '440', height: '340' });
      let dragging = false, lx = 0, ly = 0;
      previewCanvas.addEventListener('pointerdown', (e) => {
        dragging = true; autoSpin = false; lx = e.clientX; ly = e.clientY;
        try { previewCanvas.setPointerCapture(e.pointerId); } catch (_) { /* ignore */ }
      });
      previewCanvas.addEventListener('pointermove', (e) => {
        if (!dragging) return;
        yaw += (e.clientX - lx) * 0.01;
        pitch = Math.max(-1.3, Math.min(1.3, pitch + (e.clientY - ly) * 0.01));
        lx = e.clientX; ly = e.clientY;
      });
      const stopDrag = () => { dragging = false; };
      previewCanvas.addEventListener('pointerup', stopDrag);
      previewCanvas.addEventListener('pointercancel', stopDrag);
      previewGL = createPreviewGL(previewCanvas);
      if (previewGL && cachedMaps) previewGL.uploadMaps(cachedMaps, mat.id + '@' + (mat.version || 0));

      mapCanvases = {};
      const chStrip = h('div', { class: 'mc-channels' },
        [['albedo', 'Albedo'], ['normal', 'Normal'], ['roughness', 'Roughness'], ['metallic', 'Metallic'], ['ao', 'AO']].map(([k, lbl]) => {
          const cv = h('canvas', { width: '128', height: '128' });
          mapCanvases[k] = cv;
          return h('div', { class: 'mc-ch' }, cv, h('span', { text: lbl }));
        })
      );
      drawMapThumbnails();

      const center = h('div', { class: 'mc-col mc-center' },
        h('div', { class: 'mc-hdr' },
          h('span', { class: 'mc-title', text: '3D PBR · ' + mat.name }),
          h('div', { class: 'row' },
            ['sphere', 'cube', 'torus'].map((sh) =>
              h('button', {
                class: shape === sh ? 'on' : '',
                text: sh[0].toUpperCase() + sh.slice(1),
                onclick: () => { shape = sh; render(true); },
              })
            ),
            h('button', {
              class: autoSpin ? 'on' : '',
              text: 'Spin',
              onclick: () => { autoSpin = !autoSpin; render(true); },
            }),
            h('button', {
              class: previewExpanded ? 'on' : '',
              text: previewExpanded ? '⊟ Compact' : '⛶ Expand',
              title: 'Toggle preview size',
              onclick: () => { previewExpanded = !previewExpanded; render(true); },
            })
          )
        ),
        h('div', { class: 'mc-stage' + (previewExpanded ? ' expanded' : '') }, previewCanvas),
        chStrip
      );

      // 3. Right Column — TextureCraft Layer Stack + MaterialCraft Node Graph + WGSL
      const layerCards = mat.layers.map((layer, idx) =>
        h('div', {
          class: 'mc-layer' + (idx === selectedLayerIdx ? ' sel' : '') + (layerOn(layer) ? '' : ' off'),
          onclick: () => { selectedLayerIdx = idx; render(true); },
        },
        h('input', {
          type: 'checkbox',
          checked: layerOn(layer),
          title: 'Toggle layer',
          onclick: (e) => {
            e.stopPropagation();
            api.cmd('mat.layer.update', { id: mat.id, layerId: layer.id, index: idx, patch: { enabled: !layerOn(layer) } });
          },
        }),
        h('span', { class: 'mc-swatch', style: 'background:' + toHex(layerColor(layer)) }),
        h('span', { class: 'grow', text: layer.name + ' (' + layer.pattern + ')' }),
        h('button', { class: 'icon', title: 'Move Up', disabled: idx === 0, onclick: (e) => { e.stopPropagation(); selectedLayerIdx = Math.max(0, idx - 1); api.cmd('mat.layer.move', { id: mat.id, layerId: layer.id, dir: -1, delta: -1 }); } }, '↑'),
        h('button', { class: 'icon', title: 'Move Down', disabled: idx === mat.layers.length - 1, onclick: (e) => { e.stopPropagation(); selectedLayerIdx = Math.min(mat.layers.length - 1, idx + 1); api.cmd('mat.layer.move', { id: mat.id, layerId: layer.id, dir: 1, delta: 1 }); } }, '↓'),
        h('button', { class: 'delbtn', title: 'Delete Layer', disabled: mat.layers.length <= 1, onclick: (e) => { e.stopPropagation(); selectedLayerIdx = Math.max(0, selectedLayerIdx - 1); api.cmd('mat.layer.remove', { id: mat.id, layerId: layer.id, index: idx }); } }, '✕')
        )
      );

      const layerEditor = selLayer ? h('div', { class: 'mc-props' },
        h('label', { text: 'Layer Name' }),
        h('input', { type: 'text', value: selLayer.name, onchange: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { name: e.target.value } }) }),
        h('label', { text: 'Pattern' }),
        h('select', {
          value: selLayer.pattern,
          onchange: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { pattern: e.target.value } }),
        }, (snap.materialPatterns || helpers.LAYER_PATTERNS).map((pt) => h('option', { value: pt, text: pt, selected: pt === selLayer.pattern }))),
        h('label', { text: 'Blend Mode' }),
        h('select', {
          value: layerBlend(selLayer),
          onchange: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { blendMode: e.target.value } }),
        }, helpers.BLEND_MODES.map((bm) => h('option', { value: bm, text: bm, selected: bm === layerBlend(selLayer) }))),
        h('label', { text: 'Smart Mask' }),
        h('select', {
          value: selLayer.maskType || 'none',
          onchange: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { maskType: e.target.value } }),
        }, helpers.MASK_TYPES.map((mk) => h('option', { value: mk, text: mk, selected: mk === (selLayer.maskType || 'none') }))),
        h('label', { text: 'Base Color' }),
        h('input', { type: 'color', value: toHex(layerColor(selLayer)), onchange: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { color: fromHex(e.target.value) } }) }),
        h('label', { text: 'Opacity (' + Number(selLayer.opacity ?? 1).toFixed(2) + ')' }),
        h('input', { type: 'range', min: '0', max: '1', step: '0.02', value: String(selLayer.opacity ?? 1), oninput: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { opacity: Number(e.target.value) } }) }),
        h('label', { text: 'Scale (' + layerScale(selLayer).toFixed(1) + ')' }),
        h('input', { type: 'range', min: '1', max: '20', step: '0.5', value: String(layerScale(selLayer)), oninput: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { scale: Number(e.target.value) } }) }),
        h('label', { text: 'Roughness (' + Number(selLayer.roughness ?? 0.5).toFixed(2) + ')' }),
        h('input', { type: 'range', min: '0.05', max: '1', step: '0.02', value: String(selLayer.roughness ?? 0.5), oninput: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { roughness: Number(e.target.value) } }) }),
        h('label', { text: 'Metallic (' + Number(selLayer.metallic ?? 0).toFixed(2) + ')' }),
        h('input', { type: 'range', min: '0', max: '1', step: '0.02', value: String(selLayer.metallic ?? 0), oninput: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { metallic: Number(e.target.value) } }) }),
        h('label', { text: 'Height (' + Number(selLayer.height ?? 0.2).toFixed(2) + ')' }),
        h('input', { type: 'range', min: '0', max: '1', step: '0.02', value: String(selLayer.height ?? 0.5), oninput: (e) => api.cmd('mat.layer.update', { id: mat.id, layerId: selLayer.id, index: selectedLayerIdx, patch: { height: Number(e.target.value) } }) })
      ) : null;

      // Procedural SVG MaterialCraft Node Graph representation
      const svgNS = 'http://www.w3.org/2000/svg';
      const svg = document.createElementNS(svgNS, 'svg');
      svg.setAttribute('viewBox', '0 0 360 118');
      svg.setAttribute('class', 'mc-graph');
      const nodeSpecs = [
        [10, 14, 92, 34, 'Pattern', selLayer ? selLayer.pattern : 'noise'],
        [10, 68, 92, 34, 'Smart Mask', selLayer ? (selLayer.maskType || 'none') : 'none'],
        [134, 41, 96, 36, 'Blend Stack', mat.layers.length + ' Layers'],
        [258, 41, 92, 36, 'PBR Output', 'Alb/Nrm/R/M'],
      ];
      const edges = [
        'M 102 31 C 118 31, 118 53, 134 53',
        'M 102 85 C 118 85, 118 65, 134 65',
        'M 230 59 L 258 59',
      ];
      for (const d of edges) {
        const p = document.createElementNS(svgNS, 'path');
        p.setAttribute('d', d);
        p.setAttribute('stroke', '#5ea1e0');
        p.setAttribute('stroke-width', '2');
        p.setAttribute('fill', 'none');
        svg.append(p);
      }
      for (const [x, y, w, hh, t, sub] of nodeSpecs) {
        const r = document.createElementNS(svgNS, 'rect');
        r.setAttribute('x', x); r.setAttribute('y', y); r.setAttribute('width', w); r.setAttribute('height', hh); r.setAttribute('rx', '4');
        r.setAttribute('fill', '#222834'); r.setAttribute('stroke', '#478cbf');
        const t1 = document.createElementNS(svgNS, 'text');
        t1.setAttribute('x', x + 7); t1.setAttribute('y', y + 14); t1.setAttribute('fill', '#8bc2f5'); t1.setAttribute('font-size', '10'); t1.setAttribute('font-weight', 'bold');
        t1.textContent = t;
        const t2 = document.createElementNS(svgNS, 'text');
        t2.setAttribute('x', x + 7); t2.setAttribute('y', y + 27); t2.setAttribute('fill', '#cdd3dc'); t2.setAttribute('font-size', '9');
        t2.textContent = sub;
        svg.append(r, t1, t2);
      }

      const right = h('div', { class: 'mc-col mc-right' },
        h('div', { class: 'mc-hdr' },
          h('span', { class: 'mc-title', text: 'TextureCraft Stack' }),
          h('button', {
            class: 'primary',
            text: '+ Add Layer',
            onclick: () => {
              selectedLayerIdx = mat.layers.length;
              api.cmd('mat.layer.add', { id: mat.id, name: 'Wear ' + (mat.layers.length + 1), pattern: 'fbm', maskType: 'edge_wear', opacity: 0.45 });
            },
          })
        ),
        h('div', { class: 'mc-layers' }, layerCards),
        h('div', { class: 'mc-sect', text: 'Active Layer Controls' }),
        layerEditor,
        h('div', { class: 'mc-hdr', style: 'margin-top:6px' },
          h('span', { class: 'mc-title', text: 'MaterialCraft Graph & WGSL' }),
          h('div', { class: 'row' },
            h('button', { class: showGraph ? 'on' : '', text: 'Graph', onclick: () => { showGraph = true; showWgsl = false; render(true); } }),
            h('button', { class: showWgsl ? 'on' : '', text: 'WGSL', onclick: () => { showGraph = false; showWgsl = true; render(true); } })
          )
        ),
        showGraph ? svg : h('pre', { class: 'mc-wgsl mono', text: api.wgsl ? api.wgsl(mat.id) : helpers.emitMaterialWgsl(mat) })
      );

      hostEl.append(lib, center, right);
    }

    rafId = requestAnimationFrame(tickPreview);
    return {
      render: () => render(false),
      forceRender: () => render(true),
      dispose: () => cancelAnimationFrame(rafId),
    };
  }

  global.FMMaterialEditor = { create };
})(typeof window !== 'undefined' ? window : globalThis);
