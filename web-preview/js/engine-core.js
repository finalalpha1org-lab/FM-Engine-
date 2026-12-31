// ============================================================================
// FM Engine — ABI v2 compatible JS Editor Host (web-preview/js/engine-core.js)
// ----------------------------------------------------------------------------
// Mirrors engine/editor/WebEditor.h, engine/rendering/PrimitiveMeshes.cpp, and
// engine/rhi/webgl2/WebGL2CommandStream.h when the CI-built C++ Wasm module
// (wasm/fm_engine.js) is not present in the preview environment.
// Supports pluggable open-source backends: Three.js / Babylon.js renderers and
// Jolt / Rapier WASM physics adapters.
// ============================================================================
(function (global) {
  'use strict';

  const CAMERA_FLOATS = 64;
  const DRAW_STRIDE = 24;
  const LINE_STRIDE = 7;
  const OP = {
    BEGIN: 1, END: 2, CLEAR: 3, VIEWPORT: 4, PIPELINE: 5, VIEW_PROJ: 6,
    MATERIAL: 7, VERTEX_BUF: 8, INDEX_BUF: 9, DRAW: 10, DRAW_INDEXED: 11,
  };
  const BUF = { LINES: 1, OVERLAY: 2, DRAWS: 3, MESH_VB: 0x10000, MESH_IB: 0x20000 };
  const DEG2RAD = Math.PI / 180;
  const RAD2DEG = 180 / Math.PI;
  const MAGIC_SCENE = [0x46, 0x4d, 0x53, 0x43, 0x45, 0x4e, 0x45, 0x00]; // "FMSCENE\0"
  const MAGIC_PROJ  = [0x46, 0x4d, 0x50, 0x52, 0x4f, 0x4a, 0x00, 0x00]; // "FMPROJ\0\0"

  const enc = new TextEncoder();
  const dec = new TextDecoder();

  // ---------------------------------------------------------------- CRC-32
  const CRC_TABLE = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
    CRC_TABLE[i] = c >>> 0;
  }
  function crc32(bytes) {
    let c = 0xffffffff;
    for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
    return (c ^ 0xffffffff) >>> 0;
  }
  function packFM(magic, obj) {
    const payload = enc.encode(JSON.stringify(obj));
    const out = new Uint8Array(20 + payload.length);
    out.set(magic, 0);
    const dv = new DataView(out.buffer);
    dv.setUint32(8, 1, true);
    dv.setUint32(12, payload.length, true);
    dv.setUint32(16, crc32(payload), true);
    out.set(payload, 20);
    return out;
  }
  function unpackFM(bytes, expectedMagic) {
    if (!(bytes instanceof Uint8Array)) bytes = new Uint8Array(bytes);
    if (!bytes.length) return { ok: false, error: 'Empty .fm file' };
    if (bytes[0] === 0x7b) {
      try { return { ok: true, data: JSON.parse(dec.decode(bytes)) }; } catch (e) { return { ok: false, error: 'Invalid JSON: ' + e.message }; }
    }
    if (bytes.length < 20) return { ok: false, error: 'File too short for .fm header' };
    if (expectedMagic) {
      for (let i = 0; i < 8; i++) {
        if (bytes[i] !== expectedMagic[i]) return { ok: false, error: 'Invalid .fm magic header' };
      }
    }
    const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const ver = dv.getUint32(8, true);
    const len = dv.getUint32(12, true);
    const want = dv.getUint32(16, true);
    if (ver !== 1) return { ok: false, error: 'Unsupported .fm container version ' + ver };
    if (20 + len > bytes.length) return { ok: false, error: 'Truncated .fm payload' };
    const payload = bytes.subarray(20, 20 + len);
    const got = crc32(payload);
    if (got !== want) return { ok: false, error: 'CRC-32 mismatch (corrupt .fm file)' };
    try { return { ok: true, data: JSON.parse(dec.decode(payload)) }; } catch (e) { return { ok: false, error: 'Corrupt .fm JSON payload: ' + e.message }; }
  }

  function b64Encode(bytes) {
    let s = '';
    for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
    return btoa(s);
  }
  function b64Decode(str) {
    const bin = atob(str);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }
  function clone(v) { return JSON.parse(JSON.stringify(v)); }

  // ---------------------------------------------------------------- Math (column-major Mat4, Godot YXZ)
  function v3add(a, b) { return [a[0] + b[0], a[1] + b[1], a[2] + b[2]]; }
  function v3sub(a, b) { return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]; }
  function v3scale(a, s) { return [a[0] * s, a[1] * s, a[2] * s]; }
  function v3dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
  function v3cross(a, b) { return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]; }
  function v3len(a) { return Math.hypot(a[0], a[1], a[2]); }
  function v3norm(a) { const l = v3len(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; }

  function m4id() {
    return new Float32Array([1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1]);
  }
  function m4mul(a, b, out) {
    const r = out || new Float32Array(16);
    for (let c = 0; c < 4; c++) {
      for (let row = 0; row < 4; row++) {
        let s = 0;
        for (let k = 0; k < 4; k++) s += a[k * 4 + row] * b[c * 4 + k];
        r[c * 4 + row] = s;
      }
    }
    return r;
  }
  // R = Ry * Rx * Rz (Godot YXZ Euler order, degrees)
  function eulerToMat4(pos, rotDeg, scale) {
    const rx = rotDeg[0] * DEG2RAD, ry = rotDeg[1] * DEG2RAD, rz = rotDeg[2] * DEG2RAD;
    const cx = Math.cos(rx), sx = Math.sin(rx);
    const cy = Math.cos(ry), sy = Math.sin(ry);
    const cz = Math.cos(rz), sz = Math.sin(rz);
    const r00 = cy * cz + sy * sx * sz;
    const r01 = cz * sy * sx - cy * sz;
    const r02 = cx * sy;
    const r10 = cx * sz;
    const r11 = cx * cz;
    const r12 = -sx;
    const r20 = cy * sx * sz - cz * sy;
    const r21 = sy * sz + cy * cz * sx;
    const r22 = cy * cx;
    const sx_ = scale[0], sy_ = scale[1], sz_ = scale[2];
    return new Float32Array([
      r00 * sx_, r10 * sx_, r20 * sx_, 0,
      r01 * sy_, r11 * sy_, r21 * sy_, 0,
      r02 * sz_, r12 * sz_, r22 * sz_, 0,
      pos[0], pos[1], pos[2], 1,
    ]);
  }
  function m4lookAt(eye, target, up) {
    const z = v3norm(v3sub(eye, target));
    const x = v3norm(v3cross(up, z));
    const y = v3cross(z, x);
    return new Float32Array([
      x[0], y[0], z[0], 0,
      x[1], y[1], z[1], 0,
      x[2], y[2], z[2], 0,
      -v3dot(x, eye), -v3dot(y, eye), -v3dot(z, eye), 1,
    ]);
  }
  function m4persp(fovDeg, aspect, near, far) {
    const f = 1 / Math.tan((fovDeg * DEG2RAD) / 2);
    const nf = 1 / (near - far);
    return new Float32Array([
      f / Math.max(aspect, 1e-4), 0, 0, 0,
      0, f, 0, 0,
      0, 0, (far + near) * nf, -1,
      0, 0, (2 * far * near) * nf, 0,
    ]);
  }
  function m4ortho(l, r, b, t, n, f) {
    return new Float32Array([
      2 / (r - l), 0, 0, 0,
      0, 2 / (t - b), 0, 0,
      0, 0, -2 / (f - n), 0,
      -(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1,
    ]);
  }
  function m4inv(m) {
    const inv = new Float32Array(16);
    inv[0] = m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
    let det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
    if (Math.abs(det) < 1e-12) return m4id();
    det = 1 / det;
    for (let i = 0; i < 16; i++) inv[i] *= det;
    return inv;
  }
  function m4transformPt(m, p) {
    const w = m[3]*p[0] + m[7]*p[1] + m[11]*p[2] + m[15];
    const iw = Math.abs(w) > 1e-6 ? 1 / w : 1;
    return [
      (m[0]*p[0] + m[4]*p[1] + m[8]*p[2] + m[12]) * iw,
      (m[1]*p[0] + m[5]*p[1] + m[9]*p[2] + m[13]) * iw,
      (m[2]*p[0] + m[6]*p[1] + m[10]*p[2] + m[14]) * iw,
    ];
  }
  function m4transformDir(m, d) {
    return [
      m[0]*d[0] + m[4]*d[1] + m[8]*d[2],
      m[1]*d[0] + m[5]*d[1] + m[9]*d[2],
      m[2]*d[0] + m[6]*d[1] + m[10]*d[2],
    ];
  }

  // ---------------------------------------------------------------- Primitive Meshes (PrimitiveMeshes.cpp order)
  function buildMeshes() {
    const mk = (name, v, idx) => ({ name, vertices: new Float32Array(v), indices: new Uint32Array(idx) });
    // 0: box
    const bv = [], bi = [];
    const faces = [
      [[0,0,1], [-0.5,-0.5,0.5], [0.5,-0.5,0.5], [0.5,0.5,0.5], [-0.5,0.5,0.5]],
      [[0,0,-1], [0.5,-0.5,-0.5], [-0.5,-0.5,-0.5], [-0.5,0.5,-0.5], [0.5,0.5,-0.5]],
      [[1,0,0], [0.5,-0.5,0.5], [0.5,-0.5,-0.5], [0.5,0.5,-0.5], [0.5,0.5,0.5]],
      [[-1,0,0], [-0.5,-0.5,-0.5], [-0.5,-0.5,0.5], [-0.5,0.5,0.5], [-0.5,0.5,-0.5]],
      [[0,1,0], [-0.5,0.5,0.5], [0.5,0.5,0.5], [0.5,0.5,-0.5], [-0.5,0.5,-0.5]],
      [[0,-1,0], [-0.5,-0.5,-0.5], [0.5,-0.5,-0.5], [0.5,-0.5,0.5], [-0.5,-0.5,0.5]],
    ];
    faces.forEach((f, fi) => {
      const n = f[0], base = fi * 4;
      for (let k = 1; k <= 4; k++) bv.push(f[k][0], f[k][1], f[k][2], n[0], n[1], n[2]);
      bi.push(base, base + 1, base + 2, base, base + 2, base + 3);
    });
    // 1: sphere
    const sv = [], si = [], stacks = 18, slices = 28;
    for (let y = 0; y <= stacks; y++) {
      const v = y / stacks, phi = v * Math.PI;
      for (let x = 0; x <= slices; x++) {
        const u = x / slices, theta = u * Math.PI * 2;
        const nx = Math.sin(phi) * Math.cos(theta), ny = Math.cos(phi), nz = Math.sin(phi) * Math.sin(theta);
        sv.push(nx * 0.5, ny * 0.5, nz * 0.5, nx, ny, nz);
      }
    }
    for (let y = 0; y < stacks; y++) for (let x = 0; x < slices; x++) {
      const a = y * (slices + 1) + x, b = a + slices + 1;
      si.push(a, a + 1, b, b, a + 1, b + 1);
    }
    // 2: cylinder
    const cv = [], ci = [], seg = 24;
    for (let i = 0; i <= seg; i++) {
      const a = (i / seg) * Math.PI * 2, x = Math.cos(a), z = Math.sin(a);
      cv.push(x * 0.5, -0.5, z * 0.5, x, 0, z);
      cv.push(x * 0.5, 0.5, z * 0.5, x, 0, z);
    }
    for (let i = 0; i < seg; i++) {
      const a = i * 2;
      ci.push(a, a + 2, a + 1, a + 1, a + 2, a + 3);
    }
    const topC = cv.length / 6; cv.push(0, 0.5, 0, 0, 1, 0);
    for (let i = 0; i <= seg; i++) { const a = (i / seg) * Math.PI * 2; cv.push(Math.cos(a) * 0.5, 0.5, Math.sin(a) * 0.5, 0, 1, 0); }
    for (let i = 0; i < seg; i++) ci.push(topC, topC + 1 + i + 1, topC + 1 + i);
    const botC = cv.length / 6; cv.push(0, -0.5, 0, 0, -1, 0);
    for (let i = 0; i <= seg; i++) { const a = (i / seg) * Math.PI * 2; cv.push(Math.cos(a) * 0.5, -0.5, Math.sin(a) * 0.5, 0, -1, 0); }
    for (let i = 0; i < seg; i++) ci.push(botC, botC + 1 + i, botC + 1 + i + 1);
    // 3: plane (1x1 XZ)
    const pv = [-0.5,0,0.5,0,1,0, 0.5,0,0.5,0,1,0, 0.5,0,-0.5,0,1,0, -0.5,0,-0.5,0,1,0];
    const pi = [0,1,2, 0,2,3];
    // 4: torus
    const tv = [], ti = [], R = 0.42, r = 0.16, tS = 28, tT = 16;
    for (let i = 0; i <= tS; i++) {
      const u = (i / tS) * Math.PI * 2, cu = Math.cos(u), su = Math.sin(u);
      for (let j = 0; j <= tT; j++) {
        const v = (j / tT) * Math.PI * 2, cv_ = Math.cos(v), sv_ = Math.sin(v);
        const px = (R + r * cv_) * cu, py = r * sv_, pz = (R + r * cv_) * su;
        tv.push(px, py, pz, cv_ * cu, sv_, cv_ * su);
      }
    }
    for (let i = 0; i < tS; i++) for (let j = 0; j < tT; j++) {
      const a = i * (tT + 1) + j, b = a + tT + 1;
      ti.push(a, b, a + 1, b, b + 1, a + 1);
    }
    // 5: quad (1x1 XY)
    const qv = [-0.5,-0.5,0,0,0,1, 0.5,-0.5,0,0,0,1, 0.5,0.5,0,0,0,1, -0.5,0.5,0,0,0,1];
    const qi = [0,1,2, 0,2,3];

    // 6: quadsphere (subdivided cube projected onto radius-0.5 sphere)
    const qsv = [], qsi = [], qsSeg = 8;
    const facePt = (face, u, v) => {
      const a = u * 2 - 1, b = v * 2 - 1;
      let px, py, pz;
      if (face === 0) { px = a; py = b; pz = 1; }
      else if (face === 1) { px = -a; py = b; pz = -1; }
      else if (face === 2) { px = 1; py = b; pz = -a; }
      else if (face === 3) { px = -1; py = b; pz = a; }
      else if (face === 4) { px = a; py = 1; pz = -b; }
      else { px = a; py = -1; pz = b; }
      const len = Math.hypot(px, py, pz) || 1;
      return [px / len, py / len, pz / len];
    };
    for (let f = 0; f < 6; f++) {
      const base = qsv.length / 6;
      for (let y = 0; y <= qsSeg; y++) {
        for (let x = 0; x <= qsSeg; x++) {
          const n = facePt(f, x / qsSeg, y / qsSeg);
          qsv.push(n[0] * 0.5, n[1] * 0.5, n[2] * 0.5, n[0], n[1], n[2]);
        }
      }
      for (let y = 0; y < qsSeg; y++) for (let x = 0; x < qsSeg; x++) {
        const a = base + y * (qsSeg + 1) + x, b = a + qsSeg + 1;
        qsi.push(a, a + 1, b, b, a + 1, b + 1);
      }
    }

    // 7: cone (radius 0.5, height 1.0)
    const cov = [], coi = [], coSeg = 28;
    for (let i = 0; i < coSeg; i++) {
      const a0 = (i / coSeg) * Math.PI * 2, a1 = ((i + 1) / coSeg) * Math.PI * 2;
      const x0 = Math.cos(a0) * 0.5, z0 = Math.sin(a0) * 0.5;
      const x1 = Math.cos(a1) * 0.5, z1 = Math.sin(a1) * 0.5;
      const b = cov.length / 6;
      const n0 = v3norm([x0, 0.25, z0]), n1 = v3norm([x1, 0.25, z1]);
      cov.push(x0, -0.5, z0, n0[0], n0[1], n0[2]);
      cov.push(0, 0.5, 0, (n0[0] + n1[0]) * 0.5, (n0[1] + n1[1]) * 0.5, (n0[2] + n1[2]) * 0.5);
      cov.push(x1, -0.5, z1, n1[0], n1[1], n1[2]);
      coi.push(b, b + 2, b + 1);
      const bb = cov.length / 6;
      cov.push(0, -0.5, 0, 0, -1, 0, x0, -0.5, z0, 0, -1, 0, x1, -0.5, z1, 0, -1, 0);
      coi.push(bb, bb + 1, bb + 2);
    }

    // 8: pyramid (flat 4-sided square base)
    const pyv = [], pyi = [];
    const pushFlatTri = (arr, idxs, p0, p1, p2) => {
      const n = v3norm(v3cross(v3sub(p1, p0), v3sub(p2, p0)));
      const b = arr.length / 6;
      arr.push(p0[0], p0[1], p0[2], n[0], n[1], n[2], p1[0], p1[1], p1[2], n[0], n[1], n[2], p2[0], p2[1], p2[2], n[0], n[1], n[2]);
      idxs.push(b, b + 1, b + 2);
    };
    const pApex = [0, 0.5, 0], pb0 = [-0.5, -0.5, 0.5], pb1 = [0.5, -0.5, 0.5], pb2 = [0.5, -0.5, -0.5], pb3 = [-0.5, -0.5, -0.5];
    pushFlatTri(pyv, pyi, pb0, pb1, pApex);
    pushFlatTri(pyv, pyi, pb1, pb2, pApex);
    pushFlatTri(pyv, pyi, pb2, pb3, pApex);
    pushFlatTri(pyv, pyi, pb3, pb0, pApex);
    pushFlatTri(pyv, pyi, pb0, pb2, pb1);
    pushFlatTri(pyv, pyi, pb0, pb3, pb2);

    // 9: capsule (height 1.0, radius 0.32)
    const capv = [], capi = [], capSl = 24, capSt = 6, capR = 0.32, capH = 0.18;
    const capRings = [];
    for (let s = 0; s <= capSt; s++) {
      const phi = (s / capSt) * Math.PI * 0.5;
      capRings.push({ y: capH + capR * Math.cos(phi), rr: capR * Math.sin(phi), ny: Math.cos(phi), nr: Math.sin(phi) });
    }
    for (let s = 0; s <= capSt; s++) {
      const phi = Math.PI * 0.5 + (s / capSt) * Math.PI * 0.5;
      capRings.push({ y: -capH + capR * Math.cos(phi), rr: capR * Math.sin(phi), ny: Math.cos(phi), nr: Math.sin(phi) });
    }
    for (let ri = 0; ri < capRings.length; ri++) {
      const rg = capRings[ri];
      for (let i = 0; i <= capSl; i++) {
        const a = (i / capSl) * Math.PI * 2, ca = Math.cos(a), sa = Math.sin(a);
        capv.push(ca * rg.rr, rg.y, sa * rg.rr, ca * rg.nr, rg.ny, sa * rg.nr);
      }
    }
    for (let ri = 0; ri < capRings.length - 1; ri++) {
      for (let i = 0; i < capSl; i++) {
        const a = ri * (capSl + 1) + i, b = a + capSl + 1;
        capi.push(a, a + 1, b, b, a + 1, b + 1);
      }
    }

    // 2D XY fan helper for triangle, circle, polygon, star, diamond
    const xyFan = (pts) => {
      const v = [0, 0, 0, 0, 0, 1], ix = [];
      for (const [x, y] of pts) v.push(x, y, 0, 0, 0, 1);
      for (let i = 0; i < pts.length; i++) ix.push(0, 1 + i, 1 + ((i + 1) % pts.length));
      return { v, ix };
    };
    const triData = xyFan([[-0.5, -0.433], [0.5, -0.433], [0, 0.5]]);
    const cirPts = []; for (let i = 0; i < 32; i++) { const a = (i / 32) * Math.PI * 2; cirPts.push([Math.cos(a) * 0.5, Math.sin(a) * 0.5]); }
    const cirData = xyFan(cirPts);
    const hexPts = []; for (let i = 0; i < 6; i++) { const a = (i / 6) * Math.PI * 2 - Math.PI * 0.5; hexPts.push([Math.cos(a) * 0.5, Math.sin(a) * 0.5]); }
    const hexData = xyFan(hexPts);
    const starPts = []; for (let i = 0; i < 10; i++) { const a = (i / 10) * Math.PI * 2 + Math.PI * 0.5; const rr = i % 2 === 0 ? 0.5 : 0.22; starPts.push([Math.cos(a) * rr, Math.sin(a) * rr]); }
    const starData = xyFan(starPts);
    const diaData = xyFan([[0, 0.5], [-0.42, 0], [0, -0.5], [0.42, 0]]);

    return [
      mk('box', bv, bi), mk('sphere', sv, si), mk('cylinder', cv, ci),
      mk('plane', pv, pi), mk('torus', tv, ti), mk('quad', qv, qi),
      mk('quadsphere', qsv, qsi), mk('cone', cov, coi), mk('pyramid', pyv, pyi), mk('capsule', capv, capi),
      mk('triangle', triData.v, triData.ix), mk('circle', cirData.v, cirData.ix),
      mk('polygon', hexData.v, hexData.ix), mk('star', starData.v, starData.ix), mk('diamond', diaData.v, diaData.ix),
    ];
  }
  const MESHES = buildMeshes();
  const MESH_INDEX = {
    box: 0, sphere: 1, cylinder: 2, plane: 3, torus: 4, quad: 5,
    quadsphere: 6, cone: 7, pyramid: 8, capsule: 9,
    triangle: 10, circle: 11, polygon: 12, star: 13, diamond: 14,
  };

  // ---------------------------------------------------------------- Node Types (mirrors engine/editor/WebEditor.h — 514 nodes)
  const NODE_TYPES = [
    { type: 'Node', base: '', category: 'Core', group: 'Other', description: 'Base class for all scene tree nodes.' },
    { type: 'NodeGroup', base: 'Node', category: 'Other', group: 'Other', description: 'Logical container grouping non-spatial nodes.' },
    { type: 'Timer', base: 'Node', category: 'Other', group: 'Other', description: 'Countdown timer firing timeout() (core/Timer.h).' },
    { type: 'SignalBus', base: 'Node', category: 'Other', group: 'Other', description: 'Global decoupled pub/sub signal hub (core/SignalSystem.h).' },
    { type: 'EventQueueNode', base: 'Node', category: 'Other', group: 'Other', description: 'Deferred event queue dispatcher.' },
    { type: 'ResourcePreloader', base: 'Node', category: 'Other', group: 'Other', description: 'Preloads scene, mesh, audio & shader resources.' },
    { type: 'LocalizationNode', base: 'Node', category: 'Other', group: 'Other', description: 'Locale & translation table node (core/Localization.h).' },
    { type: 'VideoPlayer', base: 'Node', category: 'Other', group: 'Other', description: 'Video stream playback node (media/VideoPlayer.h).' },
    { type: 'SubViewport', base: 'Node', category: 'Other', group: 'Other', description: 'Nested offscreen render viewport (rendering/SubViewport.h).' },
    { type: 'InputMapNode', base: 'Node', category: 'Other', group: 'Other', description: 'Input action bindings & remapping (InputConfigurator.h).' },
    { type: 'GamepadNode', base: 'Node', category: 'Other', group: 'Other', description: 'Controller rumble, axis & button events.' },
    { type: 'TouchGestureNode', base: 'Node', category: 'Other', group: 'Other', description: 'Swipe, pinch, double-tap & long-press recognizer.' },
    { type: 'DebugDrawNode', base: 'Node', category: 'Other', group: 'Other', description: 'Runtime debug gizmo/line overlay node.' },
    { type: 'ProfilerMarkerNode', base: 'Node', category: 'Other', group: 'Other', description: 'Custom CPU/GPU timing scope marker.' },
    { type: 'ShaderGlobalsNode', base: 'Node', category: 'Other', group: 'Other', description: 'Global shader uniform parameter controller.' },
    { type: 'ReplayRecorderNode', base: 'Node', category: 'Other', group: 'Other', description: 'Records & plays back deterministic input replays.' },
    { type: 'SceneManager', base: 'Node', category: 'World', group: 'Other', description: 'Scene lifecycle & streaming manager (core/SceneManagerSystem.h).' },
    { type: 'SaveGameNode', base: 'Node', category: 'World', group: 'Other', description: 'Save/load checkpoint manager (core/SaveSystem.h, GameplaySave.h).' },
    { type: 'CloudSaveNode', base: 'Node', category: 'World', group: 'Other', description: 'Cloud save slot synchronization manager.' },
    { type: 'WorldEnvironment', base: 'Node', category: 'World', group: 'Other', description: 'Sky, fog, IBL & lighting environment (rendering/Environment.h).' },
    { type: 'ProceduralSkyNode', base: 'Node', category: 'World', group: 'Other', description: 'Physically-based dynamic sky dome (rendering/ProceduralSky.h).' },
    { type: 'TimeOfDayNode', base: 'Node', category: 'World', group: 'Other', description: 'Sun arc, day/night cycle & sky tint controller.' },
    { type: 'WeatherEnvironment', base: 'Node', category: 'World', group: 'Other', description: 'Rain, snow, wind & cloud controller (rendering/WeatherEnvironment.h).' },
    { type: 'PostProcessNode', base: 'Node', category: 'World', group: 'Other', description: 'Bloom/SSAO/SSR/DoF/LUT stack (rendering/PostProcessing.h).' },
    { type: 'WorldPartition', base: 'Node', category: 'World', group: 'Other', description: 'Open-world grid cell streaming (world/WorldPartition.h).' },
    { type: 'ProceduralWorld', base: 'Node', category: 'World', group: 'Other', description: 'Procedural biome/chunk world generator (gameplay/ProceduralWorld.h).' },
    { type: 'SpawnerNode', base: 'Node', category: 'World', group: 'Other', description: 'Configurable prefab/node spawner manager.' },
    { type: 'PoolManagerNode', base: 'Node', category: 'World', group: 'Other', description: 'Zero-allocation object pool controller.' },
    { type: 'HTTPRequest', base: 'Node', category: 'Net', group: 'Other', description: 'Async HTTP request client (core/HTTPClient.h).' },
    { type: 'WebSocketClient', base: 'Node', category: 'Net', group: 'Other', description: 'Realtime WebSocket client connection.' },
    { type: 'WebSocketServer', base: 'Node', category: 'Net', group: 'Other', description: 'Realtime WebSocket server listener.' },
    { type: 'WebRTCPeerNode', base: 'Node', category: 'Net', group: 'Other', description: 'Peer-to-peer WebRTC data/media channel.' },
    { type: 'MultiplayerSpawner', base: 'Node', category: 'Net', group: 'Other', description: 'Replicates spawned scene nodes across peers (core/Networking.h).' },
    { type: 'MultiplayerSynchronizer', base: 'Node', category: 'Net', group: 'Other', description: 'Synchronizes node state & RPC updates (core/NetworkingRPC.h).' },
    { type: 'DedicatedServerNode', base: 'Node', category: 'Net', group: 'Other', description: 'Headless dedicated server host controller (core/DedicatedServer.h).' },
    { type: 'LobbyNode', base: 'Node', category: 'Net', group: 'Other', description: 'Multiplayer room & player roster controller.' },
    { type: 'MatchmakingNode', base: 'Node', category: 'Net', group: 'Other', description: 'Queue & matchmaking session coordinator.' },
    { type: 'VoiceChatNode', base: 'Node', category: 'Net', group: 'Other', description: 'Spatial/channel voice chat stream node.' },
    { type: 'LeaderboardNode', base: 'Node', category: 'Net', group: 'Other', description: 'Score submission & leaderboard query node.' },
    { type: 'AnimationPlayer', base: 'Node', category: 'Anim', group: 'Other', description: 'Plays keyframed & skeletal clips (SkeletalAnimationPlayer.h).' },
    { type: 'AnimationTree', base: 'Node', category: 'Anim', group: 'Other', description: 'State machine & blend tree graph (AnimStateMachine.h).' },
    { type: 'Tween', base: 'Node', category: 'Anim', group: 'Other', description: 'Procedural property/method interpolator (animation/Tween.h).' },
    { type: 'CutscenePlayer', base: 'Node', category: 'Anim', group: 'Other', description: 'Multi-track cinematic cutscene sequencer (animation/Cutscene.h).' },
    { type: 'TimelinePlayer', base: 'Node', category: 'Anim', group: 'Other', description: 'Event & camera timeline director.' },
    { type: 'SequencerNode', base: 'Node', category: 'Anim', group: 'Other', description: 'Procedural action/cue sequencer.' },
    { type: 'AnimationEventNode', base: 'Node', category: 'Anim', group: 'Other', description: 'Timeline event dispatcher (animation/AnimEvents.h).' },
    { type: 'MotionMatcher', base: 'Node', category: 'Anim', group: 'Other', description: 'Pose database motion matching controller (animation/MotionMatching.h).' },
    { type: 'AudioStreamPlayer', base: 'Node', category: 'Audio', group: 'Other', description: 'Non-positional audio stream player (audio/AudioStreamPlayer.h).' },
    { type: 'MusicPlayer', base: 'Node', category: 'Audio', group: 'Other', description: 'Adaptive music & crossfade controller (audio/MusicSystem.h).' },
    { type: 'AudioBusNode', base: 'Node', category: 'Audio', group: 'Other', description: 'Audio mixer bus & DSP effect chain (AudioMixer.h, AudioDSP.h).' },
    { type: 'AudioEffectReverb', base: 'Node', category: 'Audio', group: 'Other', description: 'Algorithmic reverb DSP effect.' },
    { type: 'AudioEffectEQ', base: 'Node', category: 'Audio', group: 'Other', description: 'Multi-band parametric equalizer DSP effect.' },
    { type: 'AudioEffectCompressor', base: 'Node', category: 'Audio', group: 'Other', description: 'Dynamic range compressor/limiter DSP.' },
    { type: 'AudioEffectDelay', base: 'Node', category: 'Audio', group: 'Other', description: 'Stereo echo/delay feedback DSP effect.' },
    { type: 'AudioSpectrumAnalyzer', base: 'Node', category: 'Audio', group: 'Other', description: 'Realtime FFT frequency spectrum analyzer.' },
    { type: 'GameStateNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Match/game state machine (gameplay/GameplayFramework.h).' },
    { type: 'DialogueNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Branching dialogue session controller (gameplay/DialogueSystem.h).' },
    { type: 'QuestNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Quest & objective tracker (gameplay/QuestSystem.h).' },
    { type: 'ObjectiveNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Single trackable mission/stage objective.' },
    { type: 'CombatNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Health, damage, combo & death component (gameplay/CombatSystem.h).' },
    { type: 'StatusEffectsNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Buffs, debuffs, DoT & regen tracker (gameplay/StatusEffects.h).' },
    { type: 'StatsNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Strength, speed, armor & attribute modifiers.' },
    { type: 'InventoryNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Item slots, stacking & equipment (gameplay/InventorySystem.h).' },
    { type: 'LootTableNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Weighted random item/reward drop generator.' },
    { type: 'CraftingNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Recipe verification & item crafting node.' },
    { type: 'EconomyNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Currency wallets, shops & transaction ledger.' },
    { type: 'SkillProgressionNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'XP, levels & skill unlock tree (gameplay/SkillProgression.h).' },
    { type: 'FactionNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Team allegiance & reputation matrix.' },
    { type: 'AchievementNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Milestone unlock & progress tracker.' },
    { type: 'WaveSpawnerNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Timed enemy wave progression controller.' },
    { type: 'ProjectileManagerNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'High-volume pooled projectile simulation.' },
    { type: 'StateMachineNode', base: 'Node', category: 'AI', group: 'Other', description: 'Finite state machine controller.' },
    { type: 'StateNode', base: 'Node', category: 'AI', group: 'Other', description: 'Single state entry inside StateMachineNode.' },
    { type: 'BehaviorTreeNode', base: 'Node', category: 'AI', group: 'Other', description: 'Hierarchical AI behavior tree runner.' },
    { type: 'BlackboardNode', base: 'Node', category: 'AI', group: 'Other', description: 'Shared AI memory key-value blackboard.' },
    { type: 'AIPerceptionNode', base: 'Node', category: 'AI', group: 'Other', description: 'Sight, hearing & damage sense evaluator.' },
    { type: 'PathfinderNode', base: 'Node', category: 'AI', group: 'Other', description: 'A* / NavMesh query pathfinder helper.' },
    { type: 'Node3D', base: 'Node', category: '3D', group: '3D', description: 'Most basic 3D node: a transform in 3D space.' },
    { type: 'Marker3D', base: 'Node3D', category: '3D', group: '3D', description: 'Editor position/transform reference marker in 3D.' },
    { type: 'SpawnPoint3D', base: 'Node3D', category: '3D', group: '3D', description: 'Player/entity 3D spawn locator.' },
    { type: 'Waypoint3D', base: 'Node3D', category: '3D', group: '3D', description: 'Patrol or route waypoint marker in 3D.' },
    { type: 'Checkpoint3D', base: 'Node3D', category: '3D', group: '3D', description: '3D stage checkpoint trigger anchor.' },
    { type: 'RemoteTransform3D', base: 'Node3D', category: '3D', group: '3D', description: 'Pushes its 3D transform to another target Node3D.' },
    { type: 'VisibleOnScreenNotifier3D', base: 'Node3D', category: '3D', group: '3D', description: 'Emits signals when entering or leaving camera view.' },
    { type: 'MeshInstance3D', base: 'Node3D', category: '3D', group: '3D', description: 'Displays a built-in primitive or glTF mesh (PrimitiveMeshes.h).' },
    { type: 'StaticMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Static baked-lighting 3D mesh instance.' },
    { type: 'MultiMeshInstance3D', base: 'Node3D', category: '3D', group: '3D', description: 'GPU-instanced mesh batch renderer (rendering/InstancedRenderer.h).' },
    { type: 'InstancedFoliage3D', base: 'MultiMeshInstance3D', category: '3D', group: '3D', description: 'Scattered grass/tree foliage GPU batch.' },
    { type: 'GridMap', base: 'Node3D', category: '3D', group: '3D', description: '3D grid-based voxel/modular tile placement map.' },
    { type: 'LODGroup3D', base: 'Node3D', category: '3D', group: '3D', description: 'Distance-based Level-of-Detail mesh switcher.' },
    { type: 'Sprite3D', base: 'Node3D', category: '3D', group: '3D', description: '2D sprite quad placed in 3D world space.' },
    { type: 'AnimatedSprite3D', base: 'Node3D', category: '3D', group: '3D', description: 'Frame-animated sprite billboard in 3D space.' },
    { type: 'Billboard3D', base: 'Node3D', category: '3D', group: '3D', description: 'Always-camera-facing 3D quad.' },
    { type: 'Label3D', base: 'Node3D', category: '3D', group: '3D', description: 'Signed-distance-field 3D world text (rendering/SDFText.h).' },
    { type: 'Portal3D', base: 'Node3D', category: '3D', group: '3D', description: 'Seamless render/teleport portal plane.' },
    { type: 'SubViewport3D', base: 'Node3D', category: '3D', group: '3D', description: '3D screen surface rendering a nested viewport.' },
    { type: 'CSGBox3D', base: 'Node3D', category: '3D', group: '3D', description: 'Constructive solid geometry box primitive.' },
    { type: 'CSGSphere3D', base: 'Node3D', category: '3D', group: '3D', description: 'Constructive solid geometry sphere primitive.' },
    { type: 'CSGCylinder3D', base: 'Node3D', category: '3D', group: '3D', description: 'Constructive solid geometry cylinder primitive.' },
    { type: 'CSGTorus3D', base: 'Node3D', category: '3D', group: '3D', description: 'Constructive solid geometry torus primitive.' },
    { type: 'CSGPolygon3D', base: 'Node3D', category: '3D', group: '3D', description: 'Extruded constructive solid geometry polygon.' },
    { type: 'CSGMesh3D', base: 'Node3D', category: '3D', group: '3D', description: 'Boolean CSG operation on a custom mesh.' },
    { type: 'CSGCombiner3D', base: 'Node3D', category: '3D', group: '3D', description: 'Combines child CSG shapes via union/intersect/subtract.' },
    { type: 'StaticBody3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Immovable 3D physics body (floors, walls).' },
    { type: 'RigidBody3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Dynamic 3D rigid body simulated by Jolt/Rapier/FM physics.' },
    { type: 'CharacterBody3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Kinematic 3D character controller (CharacterController.h).' },
    { type: 'AnimatableBody3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Moving kinematic platform physics body.' },
    { type: 'Area3D', base: 'Node3D', category: 'Physics', group: '3D', description: '3D trigger volume emitting body/area enter & exit signals.' },
    { type: 'TriggerBox3D', base: 'Area3D', category: 'Physics', group: '3D', description: 'Box-shaped 3D event trigger zone.' },
    { type: 'BuoyancyVolume3D', base: 'Area3D', category: 'Physics', group: '3D', description: 'Fluid buoyancy lift volume for RigidBody3D.' },
    { type: 'ForceField3D', base: 'Area3D', category: 'Physics', group: '3D', description: 'Radial/directional impulse & wind force zone.' },
    { type: 'CollisionShape3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Collision shape attached as a child of a 3D physics body.' },
    { type: 'BoxCollider3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: 'Axis-aligned 3D box collider shape.' },
    { type: 'SphereCollider3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: '3D sphere collider shape.' },
    { type: 'CapsuleCollider3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: '3D capsule collider shape.' },
    { type: 'CylinderCollider3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: '3D cylinder collider shape.' },
    { type: 'MeshCollider3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: 'Convex/trimesh 3D mesh collider.' },
    { type: 'SoftBody3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Deformable soft body mesh (physics/SoftBody.h).' },
    { type: 'Cloth3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Simulated fabric cloth sheet (physics/ClothSimulation.h).' },
    { type: 'ClothCollider3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Capsule/sphere blocker for Cloth3D simulation.' },
    { type: 'VehicleBody3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Wheeled vehicle physics body (physics/Vehicle.h).' },
    { type: 'VehicleWheel3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Suspension & friction wheel child of VehicleBody3D.' },
    { type: 'Ragdoll3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Articulated ragdoll skeleton body (RagdollDestruction.h).' },
    { type: 'Destructible3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Fracture/destruction chaos body (physics/ChaosPhysics.h).' },
    { type: 'Joint3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Base 3D physics constraint joint (physics/Constraints3D.h).' },
    { type: 'HingeJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Single-axis hinge 3D physics joint.' },
    { type: 'SliderJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Linear sliding 3D physics joint.' },
    { type: 'SpringJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Elastic spring-damper 3D joint.' },
    { type: 'ConeTwistJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Ball-socket cone/twist limit 3D joint.' },
    { type: 'SixDOFJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Configurable 6-axis degree-of-freedom joint.' },
    { type: 'FixedJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Rigidly locks two 3D bodies together.' },
    { type: 'PinJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Anchor point pin joint between 3D bodies.' },
    { type: 'RayCast3D', base: 'Node3D', category: 'Physics', group: '3D', description: '3D scene raycast query sensor (physics/SceneQuery.h).' },
    { type: 'ShapeCast3D', base: 'Node3D', category: 'Physics', group: '3D', description: '3D swept-volume shape cast query (physics/SceneQuery.h).' },
    { type: 'Camera3D', base: 'Node3D', category: '3D', group: '3D', description: 'Perspective/ortho camera for Game view (ecs/Camera.h).' },
    { type: 'SpringArm3D', base: 'Node3D', category: '3D', group: '3D', description: 'Collision-avoiding 3rd-person camera boom arm.' },
    { type: 'CameraShake3D', base: 'Node3D', category: '3D', group: '3D', description: 'Procedural trauma/noise camera shake (CameraShake.h).' },
    { type: 'DirectionalLight3D', base: 'Node3D', category: '3D', group: '3D', description: 'Sun-like parallel directional light (rhi/Lighting.h).' },
    { type: 'PointLight3D', base: 'Node3D', category: '3D', group: '3D', description: 'Omnidirectional 3D point light (rhi/Lighting.h).' },
    { type: 'SpotLight3D', base: 'Node3D', category: '3D', group: '3D', description: 'Cone-shaped 3D spotlight (rhi/Lighting.h).' },
    { type: 'ReflectionProbe', base: 'Node3D', category: '3D', group: '3D', description: 'Local cubemap reflection/IBL probe (GlobalIllumination.h).' },
    { type: 'PlanarReflection3D', base: 'Node3D', category: '3D', group: '3D', description: 'Mirror-sharp planar reflection surface.' },
    { type: 'LightmapGI', base: 'Node3D', category: '3D', group: '3D', description: 'Baked global illumination lightmap node (GlobalIllumination.h).' },
    { type: 'LightmapProbe', base: 'Node3D', category: '3D', group: '3D', description: 'Single dynamic-object indirect lighting probe.' },
    { type: 'VoxelGI', base: 'Node3D', category: '3D', group: '3D', description: 'Realtime voxel-cone global illumination volume.' },
    { type: 'SDFGINode', base: 'Node3D', category: '3D', group: '3D', description: 'Signed-distance-field realtime global illumination.' },
    { type: 'FogVolume', base: 'Node3D', category: '3D', group: '3D', description: 'Localized volumetric fog region (Fog.h, Volumetric.h).' },
    { type: 'VolumetricFogNode', base: 'Node3D', category: '3D', group: '3D', description: 'Scene-wide participating media volumetric fog.' },
    { type: 'CloudVolume3D', base: 'Node3D', category: '3D', group: '3D', description: 'Raymarched volumetric 3D cloud layer.' },
    { type: 'LensFlare3D', base: 'Node3D', category: '3D', group: '3D', description: 'Optical sun/light screen-space flare node.' },
    { type: 'GPUParticles3D', base: 'Node3D', category: '3D', group: '3D', description: 'GPU-driven 3D particle emitter (GPUParticles.h).' },
    { type: 'GPUParticlesAttractor3D', base: 'Node3D', category: '3D', group: '3D', description: 'Force/attractor field for particles (AdvancedParticleSystem.h).' },
    { type: 'GPUParticlesAttractorBox3D', base: 'GPUParticlesAttractor3D', category: '3D', group: '3D', description: 'Box-shaped GPU particle force field.' },
    { type: 'GPUParticlesAttractorSphere3D', base: 'GPUParticlesAttractor3D', category: '3D', group: '3D', description: 'Spherical GPU particle attractor field.' },
    { type: 'GPUParticlesCollisionBox3D', base: 'Node3D', category: '3D', group: '3D', description: 'Box bounce collider for GPU particles.' },
    { type: 'GPUParticlesCollisionSphere3D', base: 'Node3D', category: '3D', group: '3D', description: 'Sphere bounce collider for GPU particles.' },
    { type: 'RibbonTrail3D', base: 'Node3D', category: '3D', group: '3D', description: 'Motion-history ribbon trail for projectiles & swords.' },
    { type: 'BeamEffect3D', base: 'Node3D', category: '3D', group: '3D', description: 'Procedural laser/lightning beam VFX.' },
    { type: 'FluidVolume3D', base: 'Node3D', category: '3D', group: '3D', description: 'SPH liquid volume with spray/foam/bubbles — SebLague Fluid-Sim port (rendering/SPHFluid3D.h).' },
    { type: 'Terrain3D', base: 'Node3D', category: '3D', group: '3D', description: 'Heightmap chunked 3D terrain (rendering/Terrain.h).' },
    { type: 'Water3D', base: 'Node3D', category: '3D', group: '3D', description: 'FFT ocean: TMA spectrum, 3 cascades, choppy waves, Jacobian foam — GodotOceanWaves port (rendering/OceanFFT.h).' },
    { type: 'Decal', base: 'Node3D', category: '3D', group: '3D', description: 'Projected 3D surface decal (rendering/Decal.h).' },
    { type: 'Hair3D', base: 'Node3D', category: '3D', group: '3D', description: 'Strand-based 3D hair/fur renderer (rendering/Hair.h).' },
    { type: 'OccluderInstance3D', base: 'Node3D', category: '3D', group: '3D', description: 'Hi-Z / software occlusion blocker (rendering/Occlusion.h).' },
    { type: 'Path3D', base: 'Node3D', category: '3D', group: '3D', description: '3D Bezier/Catmull-Rom spline curve (math/BezierCurve.h).' },
    { type: 'PathFollow3D', base: 'Node3D', category: '3D', group: '3D', description: 'Moves along a parent Path3D spline.' },
    { type: 'NavigationRegion3D', base: 'Node3D', category: 'World', group: '3D', description: 'Baked walkable 3D NavMesh region (navigation/NavMesh3D.h).' },
    { type: 'NavigationAgent3D', base: 'Node3D', category: 'World', group: '3D', description: '3D NavMesh pathfinding & steering agent (NavMeshAgent.h).' },
    { type: 'NavigationObstacle3D', base: 'Node3D', category: 'World', group: '3D', description: 'Dynamic 3D avoidance obstacle (navigation/Navigation.h).' },
    { type: 'NavigationLink3D', base: 'Node3D', category: 'World', group: '3D', description: 'Jump/drop off-mesh connector between 3D nav regions.' },
    { type: 'Skeleton3D', base: 'Node3D', category: 'Anim', group: '3D', description: '3D bone hierarchy for skinning (animation/Skeleton.h).' },
    { type: 'BoneAttachment3D', base: 'Node3D', category: 'Anim', group: '3D', description: 'Attaches child node to a Skeleton3D bone.' },
    { type: 'IKSolver3D', base: 'Node3D', category: 'Anim', group: '3D', description: 'Inverse kinematics limb solver (InverseKinematics.h).' },
    { type: 'IKTarget3D', base: 'Node3D', category: 'Anim', group: '3D', description: 'Target/pole locator for IKSolver3D.' },
    { type: 'BlendShape3D', base: 'Node3D', category: 'Anim', group: '3D', description: 'Morph target facial/mesh blend controller.' },
    { type: 'CharacterRig3D', base: 'Node3D', category: 'Anim', group: '3D', description: 'High-level humanoid rig retargeting node.' },
    { type: 'AudioStreamPlayer3D', base: 'Node3D', category: 'Audio', group: '3D', description: 'Spatial 3D audio source with attenuation (audio/Audio3D.h).' },
    { type: 'AudioListener3D', base: 'Node3D', category: 'Audio', group: '3D', description: 'Spatial 3D audio listener (audio/Audio3D.h).' },
    { type: 'AudioOcclusion3D', base: 'Node3D', category: 'Audio', group: '3D', description: 'Audio wall occlusion probe (AudioOcclusionSystem.h).' },
    { type: 'AudioReverbZone3D', base: 'Node3D', category: 'Audio', group: '3D', description: 'Box/sphere 3D acoustic reverb zone.' },
    { type: 'XROrigin3D', base: 'Node3D', category: 'XR', group: '3D', description: 'VR/AR tracking space origin anchor.' },
    { type: 'XRCamera3D', base: 'Node3D', category: 'XR', group: '3D', description: 'Stereo head-mounted display XR camera.' },
    { type: 'XRController3D', base: 'Node3D', category: 'XR', group: '3D', description: 'Tracked VR/XR hand controller pose & inputs.' },
    { type: 'XRAnchor3D', base: 'Node3D', category: 'XR', group: '3D', description: 'World-locked AR/MR spatial anchor.' },
    { type: 'Node2D', base: 'Node', category: '2D', group: '2D', description: 'Most basic 2D node: a transform in the XY plane.' },
    { type: 'Marker2D', base: 'Node2D', category: '2D', group: '2D', description: 'Editor position/transform reference marker in 2D.' },
    { type: 'SpawnPoint2D', base: 'Node2D', category: '2D', group: '2D', description: '2D entity/player spawn locator.' },
    { type: 'Checkpoint2D', base: 'Node2D', category: '2D', group: '2D', description: '2D stage checkpoint anchor.' },
    { type: 'YSort2D', base: 'Node2D', category: '2D', group: '2D', description: 'Depth-sorts child 2D nodes by Y position.' },
    { type: 'CanvasGroup', base: 'Node2D', category: '2D', group: '2D', description: 'Batches child 2D draws into a single blended surface.' },
    { type: 'BackBufferCopy', base: 'Node2D', category: '2D', group: '2D', description: 'Copies backbuffer region for 2D refraction/screen shaders.' },
    { type: 'RemoteTransform2D', base: 'Node2D', category: '2D', group: '2D', description: 'Pushes its 2D transform to another target Node2D.' },
    { type: 'VisibleOnScreenNotifier2D', base: 'Node2D', category: '2D', group: '2D', description: 'Emits signals when entering or leaving 2D camera view.' },
    { type: 'VisibleOnScreenEnabler2D', base: 'VisibleOnScreenNotifier2D', category: '2D', group: '2D', description: 'Automatically pauses off-screen 2D subtrees.' },
    { type: 'Sprite2D', base: 'Node2D', category: '2D', group: '2D', description: 'Coloured 2D shape/sprite in the XY plane (SpriteRenderer2D.h).' },
    { type: 'AnimatedSprite2D', base: 'Node2D', category: '2D', group: '2D', description: 'Frame-based animated 2D sprite (SpriteAnimation.h).' },
    { type: 'SpriteMask2D', base: 'Node2D', category: '2D', group: '2D', description: 'Stencil clipping mask for sibling 2D sprites.' },
    { type: 'NinePatchRect2D', base: 'Node2D', category: '2D', group: '2D', description: '9-slice stretchable 2D world sprite.' },
    { type: 'Polygon2D', base: 'Node2D', category: '2D', group: '2D', description: 'Arbitrary filled 2D polygon shape.' },
    { type: 'Line2D', base: 'Node2D', category: '2D', group: '2D', description: 'Polyline stroke ribbon through 2D points.' },
    { type: 'Trail2D', base: 'Line2D', category: '2D', group: '2D', description: 'Dynamic motion-trail ribbon behind moving 2D nodes.' },
    { type: 'Text2D', base: 'Node2D', category: '2D', group: '2D', description: 'Crisp world-space 2D text label.' },
    { type: 'MeshInstance2D', base: 'Node2D', category: '2D', group: '2D', description: 'Draws a 2D mesh/polygon geometry.' },
    { type: 'MultiMeshInstance2D', base: 'Node2D', category: '2D', group: '2D', description: 'GPU-instanced 2D sprite/mesh batch.' },
    { type: 'TileMap2D', base: 'Node2D', category: '2D', group: '2D', description: 'Grid-based 2D tilemap layer (rendering/Tilemap.h).' },
    { type: 'TileMapLayer', base: 'TileMap2D', category: '2D', group: '2D', description: 'Single sortable tile layer inside a 2D world.' },
    { type: 'ParallaxBackground', base: 'Node2D', category: '2D', group: '2D', description: 'Scrolling parallax layer root in 2D.' },
    { type: 'ParallaxLayer', base: 'Node2D', category: '2D', group: '2D', description: 'Single depth layer under ParallaxBackground.' },
    { type: 'Parallax2D', base: 'Node2D', category: '2D', group: '2D', description: 'Modern standalone scrolling parallax node.' },
    { type: 'FogLayer2D', base: 'Node2D', category: '2D', group: '2D', description: 'Atmospheric 2D mist/fog overlay band.' },
    { type: 'LightBeam2D', base: 'Node2D', category: '2D', group: '2D', description: 'Volumetric additive 2D god-ray shaft.' },
    { type: 'StaticBody2D', base: 'Node2D', category: 'Physics', group: '2D', description: 'Immovable 2D physics body (Physics2D.h).' },
    { type: 'OneWayPlatform2D', base: 'StaticBody2D', category: 'Physics', group: '2D', description: 'Jump-through one-way 2D platform.' },
    { type: 'RigidBody2D', base: 'Node2D', category: 'Physics', group: '2D', description: 'Dynamic 2D rigid body (Physics2D.h).' },
    { type: 'CharacterBody2D', base: 'Node2D', category: 'Physics', group: '2D', description: 'Kinematic 2D character body (Physics2D.h).' },
    { type: 'AnimatableBody2D', base: 'Node2D', category: 'Physics', group: '2D', description: 'Moving kinematic 2D platform body.' },
    { type: 'SpringPlatform2D', base: 'Node2D', category: 'Physics', group: '2D', description: 'Bounce pad triggering impulse on contact.' },
    { type: 'Area2D', base: 'Node2D', category: 'Physics', group: '2D', description: '2D trigger region emitting body/area signals (physics/Area2D.h).' },
    { type: 'TriggerArea2D', base: 'Area2D', category: 'Physics', group: '2D', description: 'Reusable 2D event trigger zone.' },
    { type: 'CollisionShape2D', base: 'Node2D', category: 'Physics', group: '2D', description: '2D collision shape attached as a child of a 2D body.' },
    { type: 'Joint2D', base: 'Node2D', category: 'Physics', group: '2D', description: '2D physics constraint joint (Physics2D.h).' },
    { type: 'PinJoint2D', base: 'Joint2D', category: 'Physics', group: '2D', description: 'Pivot pin hinge joint for 2D bodies.' },
    { type: 'DampedSpringJoint2D', base: 'Joint2D', category: 'Physics', group: '2D', description: 'Spring-damper distance joint in 2D.' },
    { type: 'GrooveJoint2D', base: 'Joint2D', category: 'Physics', group: '2D', description: 'Sliding groove track joint in 2D.' },
    { type: 'RayCast2D', base: 'Node2D', category: 'Physics', group: '2D', description: '2D line raycast query sensor.' },
    { type: 'ShapeCast2D', base: 'Node2D', category: 'Physics', group: '2D', description: '2D swept shape cast query sensor.' },
    { type: 'Camera2D', base: 'Node2D', category: '2D', group: '2D', description: '2D viewport camera in the XY plane (rendering/Camera2D.h).' },
    { type: 'ScreenShake2D', base: 'Node2D', category: '2D', group: '2D', description: '2D trauma-based screen shake controller.' },
    { type: 'PointLight2D', base: 'Node2D', category: '2D', group: '2D', description: '2D radial light source (rendering/Light2D.h).' },
    { type: 'DirectionalLight2D', base: 'Node2D', category: '2D', group: '2D', description: '2D parallel directional light (rendering/Light2D.h).' },
    { type: 'LightOccluder2D', base: 'Node2D', category: '2D', group: '2D', description: '2D shadow occluder polygon (rendering/Light2D.h).' },
    { type: 'Skeleton2D', base: 'Node2D', category: 'Anim', group: '2D', description: '2D bone hierarchy for cutout rigs (animation/Skeleton2D.h).' },
    { type: 'Bone2D', base: 'Node2D', category: 'Anim', group: '2D', description: 'Single bone node inside Skeleton2D.' },
    { type: 'CPUParticles2D', base: 'Node2D', category: '2D', group: '2D', description: '2D particle emitter (rendering/ParticleSystem.h).' },
    { type: 'AudioStreamPlayer2D', base: 'Node2D', category: 'Audio', group: '2D', description: 'Positional 2D audio source with distance pan/falloff.' },
    { type: 'AudioListener2D', base: 'Node2D', category: 'Audio', group: '2D', description: 'Positional 2D audio listener.' },
    { type: 'Path2D', base: 'Node2D', category: '2D', group: '2D', description: '2D Bezier/Catmull-Rom spline path.' },
    { type: 'PathFollow2D', base: 'Node2D', category: '2D', group: '2D', description: 'Moves along a parent Path2D spline.' },
    { type: 'NavigationRegion2D', base: 'Node2D', category: 'World', group: '2D', description: 'Walkable 2D navigation polygon region.' },
    { type: 'NavigationAgent2D', base: 'Node2D', category: 'World', group: '2D', description: '2D pathfinding & steering agent (NavMeshAgent.h).' },
    { type: 'NavigationObstacle2D', base: 'Node2D', category: 'World', group: '2D', description: 'Dynamic 2D avoidance obstacle.' },
    { type: 'NavigationLink2D', base: 'Node2D', category: 'World', group: '2D', description: 'Connects disjoint 2D navigation polygons.' },
    { type: 'TouchScreenButton', base: 'Node2D', category: '2D', group: '2D', description: 'Mobile touch-screen virtual button.' },
    { type: 'TouchJoystick2D', base: 'Node2D', category: '2D', group: '2D', description: 'Mobile virtual analog thumbstick.' },
    { type: 'Control', base: 'Node', category: 'UI', group: '2D', description: 'Base class for interactive UI widgets (ui/UIControls.h).' },
    { type: 'CanvasLayer', base: 'Node', category: 'UI', group: '2D', description: 'Screen-space HUD/UI canvas layer (ui/UICanvas.h).' },
    { type: 'CanvasModulate', base: 'Node', category: 'UI', group: '2D', description: 'Global 2D canvas tint modulator (rendering/Light2D.h).' },
    { type: 'Panel', base: 'Control', category: 'UI', group: '2D', description: 'Styled background panel widget (UIPanel).' },
    { type: 'PanelContainer', base: 'Control', category: 'UI', group: '2D', description: 'Container that wraps children in a styled Panel.' },
    { type: 'MarginContainer', base: 'Control', category: 'UI', group: '2D', description: 'Container adding outer margin padding.' },
    { type: 'CenterContainer', base: 'Control', category: 'UI', group: '2D', description: 'Container centering its child widget.' },
    { type: 'AspectRatioContainer', base: 'Control', category: 'UI', group: '2D', description: 'Preserves child width-to-height aspect ratio.' },
    { type: 'HBoxContainer', base: 'Control', category: 'UI', group: '2D', description: 'Arranges child widgets horizontally.' },
    { type: 'VBoxContainer', base: 'Control', category: 'UI', group: '2D', description: 'Arranges child widgets vertically.' },
    { type: 'GridContainer', base: 'Control', category: 'UI', group: '2D', description: 'Arranges child widgets in a grid.' },
    { type: 'HFlowContainer', base: 'Control', category: 'UI', group: '2D', description: 'Wraps child widgets horizontally across rows.' },
    { type: 'VFlowContainer', base: 'Control', category: 'UI', group: '2D', description: 'Wraps child widgets vertically across columns.' },
    { type: 'ScrollContainer', base: 'Control', category: 'UI', group: '2D', description: 'Scrollable viewport for child UI widgets.' },
    { type: 'TabContainer', base: 'Control', category: 'UI', group: '2D', description: 'Multi-tabbed UI container widget.' },
    { type: 'SplitContainer', base: 'Control', category: 'UI', group: '2D', description: 'Resizable split pane UI container.' },
    { type: 'HSplitContainer', base: 'SplitContainer', category: 'UI', group: '2D', description: 'Horizontal resizable split pane.' },
    { type: 'VSplitContainer', base: 'SplitContainer', category: 'UI', group: '2D', description: 'Vertical resizable split pane.' },
    { type: 'FoldableContainer', base: 'Control', category: 'UI', group: '2D', description: 'Collapsible accordion UI container.' },
    { type: 'SubViewportContainer', base: 'Control', category: 'UI', group: '2D', description: 'Displays a nested SubViewport inside UI.' },
    { type: 'ColorRect', base: 'Control', category: 'UI', group: '2D', description: 'Solid colored rectangular UI element.' },
    { type: 'ReferenceRect', base: 'Control', category: 'UI', group: '2D', description: 'Editor layout border reference rectangle.' },
    { type: 'NinePatchRect', base: 'Control', category: 'UI', group: '2D', description: '9-slice stretchable UI frame texture.' },
    { type: 'TextureRect', base: 'Control', category: 'UI', group: '2D', description: 'Displays a 2D texture/image inside UI.' },
    { type: 'Label', base: 'Control', category: 'UI', group: '2D', description: 'Single/multi-line text display widget (UILabel).' },
    { type: 'RichTextLabel', base: 'Control', category: 'UI', group: '2D', description: 'Formatted rich-text display widget.' },
    { type: 'FloatingTextUI', base: 'Label', category: 'UI', group: '2D', description: 'Animated damage/score popup text.' },
    { type: 'Button', base: 'Control', category: 'UI', group: '2D', description: 'Clickable push button emitting pressed() (UIButton).' },
    { type: 'TextureButton', base: 'Button', category: 'UI', group: '2D', description: 'Image-backed push button widget.' },
    { type: 'LinkButton', base: 'Button', category: 'UI', group: '2D', description: 'Hyperlink-styled button widget.' },
    { type: 'MenuButton', base: 'Button', category: 'UI', group: '2D', description: 'Button that opens a popup menu.' },
    { type: 'ColorPickerButton', base: 'Button', category: 'UI', group: '2D', description: 'Opens a color picker popup on click.' },
    { type: 'CheckBox', base: 'Control', category: 'UI', group: '2D', description: 'Toggle checkbox emitting toggled() (UICheckbox).' },
    { type: 'RadioButton', base: 'CheckBox', category: 'UI', group: '2D', description: 'Mutually exclusive option selector button.' },
    { type: 'ToggleSwitch', base: 'CheckBox', category: 'UI', group: '2D', description: 'Mobile-friendly sliding on/off toggle.' },
    { type: 'OptionButton', base: 'Control', category: 'UI', group: '2D', description: 'Dropdown selector emitting item_selected() (UIDropdown).' },
    { type: 'HSlider', base: 'Control', category: 'UI', group: '2D', description: 'Horizontal value slider emitting value_changed() (UISlider).' },
    { type: 'VSlider', base: 'Control', category: 'UI', group: '2D', description: 'Vertical value slider widget.' },
    { type: 'SpinBox', base: 'Control', category: 'UI', group: '2D', description: 'Numeric stepper input box widget.' },
    { type: 'LineEdit', base: 'Control', category: 'UI', group: '2D', description: 'Single-line text input (UITextInput).' },
    { type: 'TextEdit', base: 'Control', category: 'UI', group: '2D', description: 'Multi-line editable text box widget.' },
    { type: 'CodeEdit', base: 'TextEdit', category: 'UI', group: '2D', description: 'Code editor widget with line numbers & breakpoints.' },
    { type: 'HScrollBar', base: 'Control', category: 'UI', group: '2D', description: 'Horizontal scrollbar emitting value_changed() (UIScrollbar).' },
    { type: 'VScrollBar', base: 'Control', category: 'UI', group: '2D', description: 'Vertical scrollbar widget.' },
    { type: 'ProgressBar', base: 'Control', category: 'UI', group: '2D', description: 'Horizontal progress/health bar widget.' },
    { type: 'HealthBarUI', base: 'ProgressBar', category: 'UI', group: '2D', description: 'HUD health/stamina bar with smooth lag fill.' },
    { type: 'ItemList', base: 'Control', category: 'UI', group: '2D', description: 'Selectable vertical list of items.' },
    { type: 'Tree', base: 'Control', category: 'UI', group: '2D', description: 'Hierarchical expandable tree view widget.' },
    { type: 'GraphEdit', base: 'Control', category: 'UI', group: '2D', description: 'Node-graph canvas for visual scripting & shaders.' },
    { type: 'GraphNode', base: 'Control', category: 'UI', group: '2D', description: 'Connectable node card inside GraphEdit.' },
    { type: 'MinimapControl', base: 'Control', category: 'UI', group: '2D', description: 'Top-down HUD radar/minimap widget.' },
    { type: 'CrosshairUI', base: 'Control', category: 'UI', group: '2D', description: 'Dynamic expanding shooter reticle widget.' },
    { type: 'VirtualJoystickUI', base: 'Control', category: 'UI', group: '2D', description: 'Screen-space mobile virtual thumbstick.' },
    { type: 'HSeparator', base: 'Control', category: 'UI', group: '2D', description: 'Horizontal visual divider rule.' },
    { type: 'VSeparator', base: 'Control', category: 'UI', group: '2D', description: 'Vertical visual divider rule.' },
    { type: 'TooltipPanel', base: 'Panel', category: 'UI', group: '2D', description: 'Floating hover tooltip popup panel.' },
    { type: 'Popup', base: 'Control', category: 'UI', group: '2D', description: 'Base floating modal/non-modal popup.' },
    { type: 'PopupPanel', base: 'Popup', category: 'UI', group: '2D', description: 'Styled popup container panel.' },
    { type: 'PopupMenu', base: 'Popup', category: 'UI', group: '2D', description: 'Selectable context/dropdown popup menu.' },
    { type: 'Window', base: 'Control', category: 'UI', group: '2D', description: 'Floating in-game UI dialog/window.' },
    { type: 'AcceptDialog', base: 'Window', category: 'UI', group: '2D', description: 'OK alert dialog window.' },
    { type: 'ConfirmationDialog', base: 'AcceptDialog', category: 'UI', group: '2D', description: 'OK / Cancel confirmation dialog window.' },
    { type: 'FileDialog', base: 'ConfirmationDialog', category: 'UI', group: '2D', description: 'Open/Save file browser dialog window.' },
    { type: 'CanvasItem', base: 'Node', category: 'Other', group: 'Other', description: 'Abstract base class for 2D & UI drawable canvas items (Godot).' },
    { type: 'Viewport', base: 'Node', category: 'Other', group: 'Other', description: 'Base render viewport managing world, camera & input routing.' },
    { type: 'SceneTreeTimer', base: 'Node', category: 'Other', group: 'Other', description: 'One-shot scene tree delay timer emitting timeout().' },
    { type: 'HTTPClient', base: 'Node', category: 'Net', group: 'Other', description: 'Low-level HTTP/HTTPS client connection node.' },
    { type: 'TCPServer', base: 'Node', category: 'Net', group: 'Other', description: 'TCP socket listener accepting client connections.' },
    { type: 'UDPServer', base: 'Node', category: 'Net', group: 'Other', description: 'UDP datagram listener and peer router.' },
    { type: 'PacketPeer', base: 'Node', category: 'Net', group: 'Other', description: 'Abstract reliable/unreliable packet transport peer.' },
    { type: 'ENetMultiplayerPeer', base: 'PacketPeer', category: 'Net', group: 'Other', description: 'ENet UDP multiplayer transport peer.' },
    { type: 'WebRTCMultiplayerPeer', base: 'PacketPeer', category: 'Net', group: 'Other', description: 'WebRTC peer-to-peer multiplayer transport.' },
    { type: 'WebSocketMultiplayerPeer', base: 'PacketPeer', category: 'Net', group: 'Other', description: 'WebSocket multiplayer transport peer.' },
    { type: 'MultiplayerAPI', base: 'Node', category: 'Net', group: 'Other', description: 'High-level RPC & multiplayer session coordinator.' },
    { type: 'AudioEffectNode', base: 'Node', category: 'Audio', group: 'Other', description: 'Base audio bus DSP effect node.' },
    { type: 'AudioEffectAmplify', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Linear volume gain/attenuation audio effect.' },
    { type: 'AudioEffectBandLimitFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Band-limit resonance filter DSP effect.' },
    { type: 'AudioEffectBandPassFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Band-pass frequency filter DSP effect.' },
    { type: 'AudioEffectCapture', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Captures live audio buffer samples for analysis.' },
    { type: 'AudioEffectChorus', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Stereo chorus modulation DSP effect.' },
    { type: 'AudioEffectDistortion', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Overdrive, clip & waveshaper distortion effect.' },
    { type: 'AudioEffectFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Generic biquad frequency filter DSP effect.' },
    { type: 'AudioEffectHardLimiter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Brickwall peak hard limiter DSP effect.' },
    { type: 'AudioEffectHighPassFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'High-pass cutoff frequency filter DSP effect.' },
    { type: 'AudioEffectHighShelfFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'High-shelf treble EQ filter DSP effect.' },
    { type: 'AudioEffectLimiter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Soft-knee dynamic audio limiter DSP effect.' },
    { type: 'AudioEffectLowPassFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Low-pass cutoff frequency filter DSP effect.' },
    { type: 'AudioEffectLowShelfFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Low-shelf bass EQ filter DSP effect.' },
    { type: 'AudioEffectNotchFilter', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Narrow band-reject notch filter DSP effect.' },
    { type: 'AudioEffectPanner', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Stereo left/right panner DSP effect.' },
    { type: 'AudioEffectPhaser', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Multi-stage phase shifter DSP effect.' },
    { type: 'AudioEffectPitchShift', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Realtime pitch-shifting DSP effect.' },
    { type: 'AudioEffectRecord', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Records audio bus output into a playable clip.' },
    { type: 'AudioEffectStereoEnhance', base: 'AudioEffectNode', category: 'Audio', group: 'Other', description: 'Stereo width & mid/side enhancer DSP effect.' },
    { type: 'AudioListener', base: 'Node', category: 'Audio', group: 'Other', description: 'Generic non-spatial audio listener sink.' },
    { type: 'ShaderMaterialNode', base: 'Node', category: 'Other', group: 'Other', description: 'Custom shader material parameter controller.' },
    { type: 'VisualShaderNode', base: 'ShaderMaterialNode', category: 'Other', group: 'Other', description: 'Node-graph visual shader controller.' },
    { type: 'ResourceNode', base: 'Node', category: 'Other', group: 'Other', description: 'Generic scene-attached Resource container node.' },
    { type: 'PackedSceneNode', base: 'ResourceNode', category: 'Other', group: 'Other', description: 'Reusable packed scene prefab reference node.' },
    { type: 'MeshLibraryNode', base: 'ResourceNode', category: 'Other', group: 'Other', description: 'Indexed 3D mesh collection for GridMap.' },
    { type: 'TileSetNode', base: 'ResourceNode', category: 'Other', group: 'Other', description: 'Tile definitions, collisions & terrains for TileMap.' },
    { type: 'MaterialLibraryNode', base: 'ResourceNode', category: 'Other', group: 'Other', description: 'Shared PBR material palette library.' },
    { type: 'CameraAttributesNode', base: 'ResourceNode', category: 'World', group: 'Other', description: 'Exposure, DoF & auto-exposure camera attributes.' },
    { type: 'EnvironmentNode', base: 'ResourceNode', category: 'World', group: 'Other', description: 'Sky, tonemap, SSR, SSAO & glow settings resource.' },
    { type: 'FogMaterialNode', base: 'ResourceNode', category: 'World', group: 'Other', description: 'Density, albedo & emission material for FogVolume.' },
    { type: 'VoxelGIData', base: 'ResourceNode', category: 'World', group: 'Other', description: 'Baked voxel GI octree lighting data resource.' },
    { type: 'LightmapGIData', base: 'ResourceNode', category: 'World', group: 'Other', description: 'Baked lightmap atlas texture & probe data.' },
    { type: 'Occluder3D', base: 'ResourceNode', category: 'World', group: 'Other', description: 'Geometry data resource for OccluderInstance3D.' },
    { type: 'PerformanceMonitor', base: 'Node', category: 'Other', group: 'Other', description: 'FPS, draw calls, memory & frame-time telemetry node.' },
    { type: 'ConsoleNode', base: 'Node', category: 'Other', group: 'Other', description: 'In-game developer command console node.' },
    { type: 'EditorPluginNode', base: 'Node', category: 'Other', group: 'Other', description: 'Custom editor extension plugin entry node.' },
    { type: 'FileAccessNode', base: 'Node', category: 'Other', group: 'Other', description: 'Async local/virtual filesystem read-write helper.' },
    { type: 'ConfigFileNode', base: 'Node', category: 'Other', group: 'Other', description: 'INI/CFG key-value configuration persistence node.' },
    { type: 'JSONStoreNode', base: 'Node', category: 'Other', group: 'Other', description: 'Typed JSON document load/save helper node.' },
    { type: 'WorkerThreadPoolNode', base: 'Node', category: 'Other', group: 'Other', description: 'Background worker task dispatcher node.' },
    { type: 'MutexNode', base: 'Node', category: 'Other', group: 'Other', description: 'Thread synchronization guard helper node.' },
    { type: 'CryptoNode', base: 'Node', category: 'Other', group: 'Other', description: 'Hashing, UUID & symmetric token utility node.' },
    { type: 'ExpressionNode', base: 'Node', category: 'Other', group: 'Other', description: 'Evaluates dynamic math/logic expressions at runtime.' },
    { type: 'UndoRedoNode', base: 'Node', category: 'Other', group: 'Other', description: 'Command history undo/redo stack manager node.' },
    { type: 'AnalyticsNode', base: 'Node', category: 'Other', group: 'Other', description: 'Custom gameplay telemetry & funnel event logger.' },
    { type: 'CrashReporterNode', base: 'Node', category: 'Other', group: 'Other', description: 'Structured error & stack-trace reporting hook.' },
    { type: 'ModLoaderNode', base: 'Node', category: 'Other', group: 'Other', description: 'Plugin/mod package discovery & loader node.' },
    { type: 'DialogueChoiceNode', base: 'DialogueNode', category: 'Gameplay', group: 'Other', description: 'Interactive branching dialogue choice item.' },
    { type: 'LootDropNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Runtime world loot pickup spawner controller.' },
    { type: 'DamageDealerNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Hitbox damage payload & elemental tag config.' },
    { type: 'HurtboxNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Damage receiver & invulnerability-frame handler.' },
    { type: 'CooldownNode', base: 'Timer', category: 'Gameplay', group: 'Other', description: 'Ability/skill cooldown tracker emitting ready().' },
    { type: 'ComboTrackerNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Input combo window & multiplier tracker.' },
    { type: 'ScoreManagerNode', base: 'Node', category: 'Gameplay', group: 'Other', description: 'Score, combo bonus, high-score & multiplier node.' },
    { type: 'RoundManagerNode', base: 'GameStateNode', category: 'Gameplay', group: 'Other', description: 'Turn/round timer & phase transition manager.' },
    { type: 'SpawnDirectorNode', base: 'SpawnerNode', category: 'Gameplay', group: 'Other', description: 'Adaptive intensity-based AI/enemy director.' },
    { type: 'UtilityAINode', base: 'Node', category: 'AI', group: 'Other', description: 'Score-based utility AI decision selector.' },
    { type: 'GOAPAgentNode', base: 'Node', category: 'AI', group: 'Other', description: 'Goal-Oriented Action Planning AI controller.' },
    { type: 'SteeringControllerNode', base: 'Node', category: 'AI', group: 'Other', description: 'Seek, flee, wander, flock & avoid steering hub.' },
    { type: 'CrowdManagerNode', base: 'Node', category: 'AI', group: 'Other', description: 'High-count boid/crowd simulation manager.' },
    { type: 'VisualInstance3D', base: 'Node3D', category: '3D', group: '3D', description: 'Base class for visible 3D renderable instances.' },
    { type: 'GeometryInstance3D', base: 'VisualInstance3D', category: '3D', group: '3D', description: 'Base class for 3D geometry with materials & shadows.' },
    { type: 'CSGShape3D', base: 'GeometryInstance3D', category: '3D', group: '3D', description: 'Base class for constructive solid geometry nodes.' },
    { type: 'CSGPrimitive3D', base: 'CSGShape3D', category: '3D', group: '3D', description: 'Base primitive shape node for CSG boolean modeling.' },
    { type: 'Light3D', base: 'VisualInstance3D', category: '3D', group: '3D', description: 'Base class for all 3D light emitters.' },
    { type: 'OmniLight3D', base: 'Light3D', category: '3D', group: '3D', description: 'Godot omnidirectional point light emitter.' },
    { type: 'ReflectionProbe3D', base: 'VisualInstance3D', category: '3D', group: '3D', description: '3D cubemap reflection & specular probe.' },
    { type: 'DecalProjector3D', base: 'VisualInstance3D', category: '3D', group: '3D', description: 'Box-projected PBR texture decal in 3D.' },
    { type: 'CPUParticles3D', base: 'GeometryInstance3D', category: '3D', group: '3D', description: 'CPU-simulated 3D particle emitter.' },
    { type: 'SoftBodyMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Mesh-backed deformable soft-body simulation node.' },
    { type: 'ImporterMeshInstance3D', base: 'Node3D', category: '3D', group: '3D', description: 'Staging mesh instance produced by asset importers.' },
    { type: 'RootMotionView', base: 'Node3D', category: '3D', group: '3D', description: 'Editor helper visualizing animation root motion.' },
    { type: 'LightmapperNode', base: 'Node3D', category: '3D', group: '3D', description: 'Scene lightmap baking coordinator node.' },
    { type: 'AudioStreamPolyphonic3D', base: 'AudioStreamPlayer3D', category: 'Audio', group: '3D', description: 'Multi-voice polyphonic spatial 3D audio player.' },
    { type: 'AudioStreamInteractive3D', base: 'AudioStreamPlayer3D', category: 'Audio', group: '3D', description: 'Adaptive transition-based 3D audio player.' },
    { type: 'CollisionObject3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Abstract base for 3D collidable physics objects.' },
    { type: 'PhysicsBody3D', base: 'CollisionObject3D', category: 'Physics', group: '3D', description: 'Abstract base for 3D physics bodies.' },
    { type: 'CollisionPolygon3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Extruded 2D polygon collider shape in 3D.' },
    { type: 'WorldBoundaryShape3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: 'Infinite half-space ground plane collider in 3D.' },
    { type: 'SeparationRayShape3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: 'Spring-like ray separation collider for characters.' },
    { type: 'ConvexPolygonShape3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: 'Convex hull 3D collision shape.' },
    { type: 'ConcavePolygonShape3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: 'Static triangle-mesh 3D collision shape.' },
    { type: 'HeightMapShape3D', base: 'CollisionShape3D', category: 'Physics', group: '3D', description: 'Terrain heightfield 3D collision shape.' },
    { type: 'VehicleWheelMesh3D', base: 'VehicleWheel3D', category: 'Physics', group: '3D', description: 'Visual wheel mesh paired with VehicleWheel3D.' },
    { type: 'PhysicalBone3D', base: 'PhysicsBody3D', category: 'Physics', group: '3D', description: 'Single simulated bone collider inside a ragdoll.' },
    { type: 'PhysicalBoneSimulator3D', base: 'Node3D', category: 'Physics', group: '3D', description: 'Drives physical ragdoll bone simulation for Skeleton3D.' },
    { type: 'Generic6DOFJoint3D', base: 'Joint3D', category: 'Physics', group: '3D', description: 'Godot generic 6-DOF angular/linear constraint joint.' },
    { type: 'SkeletonModifier3D', base: 'Node3D', category: 'Anim', group: '3D', description: 'Base node modifying Skeleton3D bone poses per frame.' },
    { type: 'SkeletonIK3D', base: 'SkeletonModifier3D', category: 'Anim', group: '3D', description: 'Godot legacy FABRIK 3D skeleton IK solver.' },
    { type: 'LookAtModifier3D', base: 'SkeletonModifier3D', category: 'Anim', group: '3D', description: 'Orients a skeleton bone toward a 3D target node.' },
    { type: 'RetargetModifier3D', base: 'SkeletonModifier3D', category: 'Anim', group: '3D', description: 'Transfers animation poses between skeleton profiles.' },
    { type: 'SpringBoneSimulator3D', base: 'SkeletonModifier3D', category: 'Anim', group: '3D', description: 'Secondary physics motion for hair, capes & tails.' },
    { type: 'AimModifier3D', base: 'SkeletonModifier3D', category: 'Anim', group: '3D', description: 'Constraints bone aiming along a target axis.' },
    { type: 'ConvertTransformModifier3D', base: 'SkeletonModifier3D', category: 'Anim', group: '3D', description: 'Maps position/rotation/scale between bones.' },
    { type: 'CopyTransformModifier3D', base: 'SkeletonModifier3D', category: 'Anim', group: '3D', description: 'Copies transform components from a source bone.' },
    { type: 'GPUParticlesCollision3D', base: 'VisualInstance3D', category: '3D', group: '3D', description: 'Base class for GPU particle collision volumes.' },
    { type: 'GPUParticlesCollisionHeightField3D', base: 'GPUParticlesCollision3D', category: '3D', group: '3D', description: 'Realtime heightfield collider for GPU particles.' },
    { type: 'GPUParticlesCollisionSDF3D', base: 'GPUParticlesCollision3D', category: '3D', group: '3D', description: 'Signed-distance-field mesh collider for GPU particles.' },
    { type: 'GPUParticlesAttractorVectorField3D', base: 'GPUParticlesAttractor3D', category: '3D', group: '3D', description: '3D vector-field force volume for GPU particles.' },
    { type: 'OpenXRHand', base: 'Node3D', category: 'XR', group: '3D', description: 'OpenXR tracked hand skeleton pose node.' },
    { type: 'OpenXRFaceTracker', base: 'Node3D', category: 'XR', group: '3D', description: 'OpenXR facial blendshape tracking node.' },
    { type: 'OpenXRVisibilityMask', base: 'Node3D', category: 'XR', group: '3D', description: 'OpenXR headset lens occlusion stencil mask.' },
    { type: 'XRHandModifier3D', base: 'SkeletonModifier3D', category: 'XR', group: '3D', description: 'Drives Skeleton3D fingers from XR hand tracking.' },
    { type: 'XRFaceModifier3D', base: 'Node3D', category: 'XR', group: '3D', description: 'Drives mesh blendshapes from XR facial tracking.' },
    { type: 'XRBodyModifier3D', base: 'SkeletonModifier3D', category: 'XR', group: '3D', description: 'Drives full-body Skeleton3D from XR trackers.' },
    { type: 'XRNode3D', base: 'Node3D', category: 'XR', group: '3D', description: 'Base tracked XR pose node.' },
    { type: 'CubeMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D cube mesh node.' },
    { type: 'SphereMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D sphere mesh node.' },
    { type: 'QuadSphereMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Evenly tessellated 3D quad sphere mesh node.' },
    { type: 'CylinderMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D cylinder mesh node.' },
    { type: 'ConeMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D cone mesh node.' },
    { type: 'PyramidMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D pyramid mesh node.' },
    { type: 'CapsuleMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D capsule mesh node.' },
    { type: 'PlaneMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D plane mesh node.' },
    { type: 'TorusMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Primitive 3D torus ring mesh node.' },
    { type: 'PrismMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Triangular 3D prism mesh node.' },
    { type: 'TubeTrailMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Cylindrical ribbon mesh for 3D particle trails.' },
    { type: 'TextMesh3D', base: 'MeshInstance3D', category: '3D', group: '3D', description: 'Extruded 3D geometric text mesh.' },
    { type: 'CollisionObject2D', base: 'Node2D', category: 'Physics', group: '2D', description: 'Abstract base for 2D collidable physics objects.' },
    { type: 'PhysicsBody2D', base: 'CollisionObject2D', category: 'Physics', group: '2D', description: 'Abstract base for 2D physics bodies.' },
    { type: 'CollisionPolygon2D', base: 'Node2D', category: 'Physics', group: '2D', description: 'Custom polygon 2D collision shape.' },
    { type: 'WorldBoundaryShape2D', base: 'CollisionShape2D', category: 'Physics', group: '2D', description: 'Infinite 2D ground line collider shape.' },
    { type: 'SegmentShape2D', base: 'CollisionShape2D', category: 'Physics', group: '2D', description: 'Single line segment 2D collider shape.' },
    { type: 'RectangleShape2D', base: 'CollisionShape2D', category: 'Physics', group: '2D', description: 'Axis-aligned rectangle 2D collider shape.' },
    { type: 'CircleShape2D', base: 'CollisionShape2D', category: 'Physics', group: '2D', description: 'Circular radius 2D collider shape.' },
    { type: 'CapsuleShape2D', base: 'CollisionShape2D', category: 'Physics', group: '2D', description: 'Rounded capsule 2D collider shape.' },
    { type: 'PolygonCollider2D', base: 'CollisionShape2D', category: 'Physics', group: '2D', description: 'Convex polygon 2D collider shape.' },
    { type: 'Light2D', base: 'Node2D', category: '2D', group: '2D', description: 'Abstract base class for 2D light emitters.' },
    { type: 'GPUParticles2D', base: 'Node2D', category: '2D', group: '2D', description: 'GPU-accelerated 2D particle emitter.' },
    { type: 'AudioStreamPolyphonic2D', base: 'AudioStreamPlayer2D', category: 'Audio', group: '2D', description: 'Multi-voice polyphonic positional 2D audio.' },
    { type: 'RemoteTransformGroup2D', base: 'RemoteTransform2D', category: '2D', group: '2D', description: 'Syncs transform to multiple target Node2D nodes.' },
    { type: 'AnimatedTexture2D', base: 'Sprite2D', category: '2D', group: '2D', description: '2D sprite driven by an animated frame texture.' },
    { type: 'PolygonPathFinder2D', base: 'Node2D', category: 'World', group: '2D', description: '2D polygon-based A* waypoint pathfinder.' },
    { type: 'VisibilityEnabler2D', base: 'VisibleOnScreenEnabler2D', category: '2D', group: '2D', description: 'Alias for screen-based 2D script/physics culling.' },
    { type: 'ScreenNotifier2D', base: 'VisibleOnScreenNotifier2D', category: '2D', group: '2D', description: 'Lightweight 2D camera-bounds notifier.' },
    { type: 'PhysicalBone2D', base: 'PhysicsBody2D', category: 'Physics', group: '2D', description: 'Physics-driven 2D ragdoll bone.' },
    { type: 'SkeletonModification2D', base: 'Node2D', category: 'Anim', group: '2D', description: 'Base modifier operating on Skeleton2D bones.' },
    { type: 'LookAt2D', base: 'Node2D', category: '2D', group: '2D', description: 'Continuously rotates a 2D node to face a target.' },
    { type: 'NinePatchSprite2D', base: 'NinePatchRect2D', category: '2D', group: '2D', description: '9-slice stretchable 2D sprite for panels/bars.' },
    { type: 'ColorRect2D', base: 'Node2D', category: '2D', group: '2D', description: 'World-space solid colored 2D rectangle.' },
    { type: 'GradientRect2D', base: 'Node2D', category: '2D', group: '2D', description: 'World-space linear/radial gradient 2D quad.' },
    { type: 'CanvasTextureNode', base: 'Node2D', category: '2D', group: '2D', description: 'Normal- and specular-mapped 2D sprite texture.' },
    { type: 'TileMapPattern2D', base: 'TileMap2D', category: '2D', group: '2D', description: 'Reusable stamped 2D tile pattern chunk.' },
    { type: 'ShadowCaster2D', base: 'LightOccluder2D', category: '2D', group: '2D', description: 'Casts real-time soft 2D shadows from lights.' },
    { type: 'Water2D', base: 'Node2D', category: '2D', group: '2D', description: 'Animated reflective 2D water surface band.' },
    { type: 'Foliage2D', base: 'Sprite2D', category: '2D', group: '2D', description: 'Wind-swaying 2D grass/bush/tree sprite.' },
    { type: 'PlatformMover2D', base: 'AnimatableBody2D', category: 'Physics', group: '2D', description: 'Spline/waypoint moving 2D game platform.' },
    { type: 'Rope2D', base: 'Line2D', category: '2D', group: '2D', description: 'Simulated Verlet chain rope in 2D.' },
    { type: 'Rectangle2D', base: 'Sprite2D', category: '2D', group: '2D', description: 'Built-in 2D rectangle shape node.' },
    { type: 'Triangle2D', base: 'Sprite2D', category: '2D', group: '2D', description: 'Built-in 2D triangle shape node.' },
    { type: 'Circle2D', base: 'Sprite2D', category: '2D', group: '2D', description: 'Built-in 2D circle shape node.' },
    { type: 'PolygonShape2D', base: 'Sprite2D', category: '2D', group: '2D', description: 'Built-in 2D hexagon/polygon shape node.' },
    { type: 'Star2D', base: 'Sprite2D', category: '2D', group: '2D', description: 'Built-in 2D star shape node.' },
    { type: 'Diamond2D', base: 'Sprite2D', category: '2D', group: '2D', description: 'Built-in 2D diamond shape node.' },
    { type: 'BaseButton', base: 'Control', category: 'UI', group: '2D', description: 'Abstract base class for clickable UI button widgets.' },
    { type: 'Range', base: 'Control', category: 'UI', group: '2D', description: 'Abstract base class for numeric sliders, bars & spinboxes.' },
    { type: 'Container', base: 'Control', category: 'UI', group: '2D', description: 'Abstract layout container arranging child Control nodes.' },
    { type: 'BoxContainer', base: 'Container', category: 'UI', group: '2D', description: 'Base horizontal/vertical linear box layout container.' },
    { type: 'FlowContainer', base: 'Container', category: 'UI', group: '2D', description: 'Base wrapping row/column flow layout container.' },
    { type: 'TextureProgressBar', base: 'Range', category: 'UI', group: '2D', description: 'Image-backed linear or radial progress gauge.' },
    { type: 'ColorPicker', base: 'BoxContainer', category: 'UI', group: '2D', description: 'Full HSV/RGB/Hex interactive color picker widget.' },
    { type: 'ColorRectUI', base: 'ColorRect', category: 'UI', group: '2D', description: 'Solid tinted UI backdrop rectangle.' },
    { type: 'VideoStreamPlayer', base: 'Control', category: 'UI', group: '2D', description: 'In-UI video clip playback control widget.' },
    { type: 'MenuBar', base: 'BoxContainer', category: 'UI', group: '2D', description: 'Desktop-style top dropdown menu bar widget.' },
    { type: 'CharFXLabel', base: 'RichTextLabel', category: 'UI', group: '2D', description: 'Animated wave/shake/typewriter effect text label.' },
    { type: 'StatusBar', base: 'BoxContainer', category: 'UI', group: '2D', description: 'Bottom status indicator bar widget.' },
    { type: 'Toolbar', base: 'BoxContainer', category: 'UI', group: '2D', description: 'Action button toolbar strip widget.' },
    { type: 'DockContainer', base: 'Container', category: 'UI', group: '2D', description: 'Resizable multi-pane dockable layout host.' },
    { type: 'BreadcrumbBar', base: 'BoxContainer', category: 'UI', group: '2D', description: 'Clickable path navigation breadcrumb bar.' },
    { type: 'AvatarWidget', base: 'TextureRect', category: 'UI', group: '2D', description: 'Circular user/character portrait avatar badge.' },
    { type: 'BadgeWidget', base: 'Label', category: 'UI', group: '2D', description: 'Compact notification counter or status badge.' },
    { type: 'CardWidget', base: 'PanelContainer', category: 'UI', group: '2D', description: 'Elevated content card with header & actions.' },
    { type: 'CarouselContainer', base: 'Container', category: 'UI', group: '2D', description: 'Horizontal swipeable slide carousel container.' },
    { type: 'ModalBackdrop', base: 'ColorRect', category: 'UI', group: '2D', description: 'Dimmed click-outside overlay behind modals.' },
    { type: 'ToastNotification', base: 'PanelContainer', category: 'UI', group: '2D', description: 'Auto-dismissing corner toast alert widget.' },
    { type: 'Snackbar', base: 'PanelContainer', category: 'UI', group: '2D', description: 'Bottom action confirmation snackbar widget.' },
    { type: 'Accordion', base: 'FoldableContainer', category: 'UI', group: '2D', description: 'Multi-section collapsible accordion widget.' },
    { type: 'DrawerPanel', base: 'PanelContainer', category: 'UI', group: '2D', description: 'Slide-out side navigation or inspector drawer.' },
    { type: 'SearchBar', base: 'LineEdit', category: 'UI', group: '2D', description: 'Filtered search input with clear action.' },
    { type: 'TagInput', base: 'BoxContainer', category: 'UI', group: '2D', description: 'Editable chip/tag token entry control.' },
    { type: 'KeybindButton', base: 'Button', category: 'UI', group: '2D', description: 'Click-to-rebind keyboard/gamepad input button.' },
    { type: 'SettingsPanel', base: 'PanelContainer', category: 'UI', group: '2D', description: 'Structured graphics/audio/controls settings UI.' },
    { type: 'Slider2D', base: 'Control', category: 'UI', group: '2D', description: 'Two-axis XY pad range slider control.' },
    { type: 'CurveEditor', base: 'Control', category: 'UI', group: '2D', description: 'Interactive Bezier easing/response curve editor.' },
    { type: 'GradientEditor', base: 'Control', category: 'UI', group: '2D', description: 'Multi-stop color gradient ramp editor widget.' },
    { type: 'TimelineControl', base: 'Control', category: 'UI', group: '2D', description: 'Scrubbable keyframe/event timeline UI control.' },
    { type: 'AssetBrowserUI', base: 'Control', category: 'UI', group: '2D', description: 'Filterable thumbnail project asset browser widget.' },
    { type: 'InspectorControl', base: 'Control', category: 'UI', group: '2D', description: 'Dynamic property grid editor control.' },
    { type: 'SceneTreeControl', base: 'Tree', category: 'UI', group: '2D', description: 'Hierarchical scene node tree editor control.' },
    { type: 'DialogBoxUI', base: 'PanelContainer', category: 'UI', group: '2D', description: 'RPG/story dialogue box with speaker & choices.' },
    { type: 'InventoryGridUI', base: 'GridContainer', category: 'UI', group: '2D', description: 'Slot-based drag/drop game inventory grid UI.' },
    { type: 'QuestTrackerUI', base: 'VBoxContainer', category: 'UI', group: '2D', description: 'HUD list displaying active quest objectives.' },
    { type: 'ChatBoxUI', base: 'PanelContainer', category: 'UI', group: '2D', description: 'Multiplayer chat log & message input panel.' },
    { type: 'ScoreboardUI', base: 'PanelContainer', category: 'UI', group: '2D', description: 'Match leaderboard & player score table UI.' },
    { type: 'LoadingScreenUI', base: 'Control', category: 'UI', group: '2D', description: 'Full-screen scene transition progress screen.' },
  ];
  function inheritsChain(type) {
    const out = [];
    let cur = type;
    while (cur) {
      out.push(cur);
      const info = NODE_TYPES.find((t) => t.type === cur);
      cur = info ? info.base : '';
    }
    return out;
  }
  function nodeTypeIs(type, base) {
    return inheritsChain(type).includes(base);
  }
  function nodeSignals(type) {
    const chain = inheritsChain(type).reverse();
    const out = [];
    for (const t of chain) {
      if (t === "Node") out.push('ready', 'renamed', 'child_entered_tree', 'child_exiting_tree', 'child_order_changed', 'tree_entered', 'tree_exiting', 'process_frame');
      else if (t === "Timer") out.push('timeout');
      else if (t === "SignalBus") out.push('signal_dispatched');
      else if (t === "EventQueueNode") out.push('event_queued', 'event_processed');
      else if (t === "ResourcePreloader") out.push('resource_loaded', 'preload_completed');
      else if (t === "InputMapNode") out.push('action_pressed', 'action_released', 'mapping_changed');
      else if (t === "GamepadNode") out.push('joy_connected', 'joy_disconnected', 'button_pressed', 'axis_changed');
      else if (t === "TouchGestureNode") out.push('swipe', 'pinch', 'double_tap', 'long_press');
      else if (t === "ReplayRecorderNode") out.push('recording_started', 'recording_stopped', 'playback_finished');
      else if (t === "SceneManager") out.push('scene_state_changed', 'scene_loaded', 'scene_unloaded', 'stream_completed');
      else if (t === "SaveGameNode" || t === "CloudSaveNode") out.push('save_completed', 'load_completed', 'save_failed');
      else if (t === "LocalizationNode") out.push('locale_changed');
      else if (t === "HTTPRequest") out.push('request_completed', 'request_failed', 'progress_changed');
      else if (t === "HTTPClient") out.push('connected', 'response_received', 'request_failed');
      else if (t === "TCPServer" || t === "UDPServer") out.push('client_connected', 'packet_received');
      else if (t === "PacketPeer") out.push('packet_received', 'connection_changed');
      else if (t === "MultiplayerAPI") out.push('connected_to_server', 'connection_failed', 'peer_connected', 'peer_disconnected', 'server_disconnected');
      else if (t === "WebSocketClient") out.push('connected', 'disconnected', 'message_received', 'error_occurred');
      else if (t === "WebSocketServer") out.push('client_connected', 'client_disconnected', 'message_received');
      else if (t === "WebRTCPeerNode") out.push('peer_ready', 'data_received', 'connection_failed');
      else if (t === "MultiplayerSpawner") out.push('spawned', 'despawned');
      else if (t === "MultiplayerSynchronizer") out.push('synchronized', 'delta_synchronized', 'state_updated');
      else if (t === "DedicatedServerNode") out.push('peer_connected', 'peer_disconnected', 'server_started', 'server_stopped');
      else if (t === "LobbyNode") out.push('lobby_created', 'player_joined', 'player_left', 'lobby_ready');
      else if (t === "MatchmakingNode") out.push('match_found', 'queue_cancelled', 'match_failed');
      else if (t === "VoiceChatNode") out.push('speaking_started', 'speaking_stopped', 'muted_changed');
      else if (t === "LeaderboardNode") out.push('scores_loaded', 'score_submitted');
      else if (t === "AnimationPlayer") out.push('animation_started', 'animation_finished', 'animation_changed', 'finished');
      else if (t === "AnimationTree") out.push('state_changed', 'transition_started', 'transition_finished', 'animation_finished');
      else if (t === "Tween") out.push('started', 'step_finished', 'loop_finished', 'finished');
      else if (t === "CutscenePlayer" || t === "TimelinePlayer" || t === "SequencerNode") out.push('started', 'stopped', 'paused', 'resumed', 'finished', 'track_fired', 'time_changed');
      else if (t === "AnimationEventNode") out.push('event_fired');
      else if (t === "MotionMatcher") out.push('pose_matched');
      else if (t === "AudioStreamPlayer" || t === "AudioStreamPlayer3D" || t === "AudioStreamPlayer2D") out.push('started', 'stopped', 'paused', 'resumed', 'finished', 'loop_finished', 'clip_changed');
      else if (t === "MusicPlayer") out.push('state_changed', 'track_started', 'track_stopped', 'transition_complete');
      else if (t === "AudioBusNode") out.push('volume_changed', 'muted_changed');
      else if (t === "AudioEffectNode") out.push('parameter_changed', 'bypass_changed');
      else if (t === "AudioEffectRecord") out.push('recording_started', 'recording_stopped');
      else if (t === "AudioEffectCapture") out.push('buffer_ready');
      else if (t === "AudioSpectrumAnalyzer") out.push('beat_detected');
      else if (t === "VideoPlayer" || t === "VideoStreamPlayer") out.push('playback_started', 'playback_stopped', 'finished');
      else if (t === "Viewport" || t === "SubViewport" || t === "SubViewport3D") out.push('size_changed', 'gui_focus_changed');
      else if (t === "CanvasItem") out.push('draw', 'visibility_changed', 'item_rect_changed', 'hidden');
      else if (t === "SceneTreeTimer") out.push('timeout');
      else if (t === "ResourceNode") out.push('changed', 'setup_local_to_scene_requested');
      else if (t === "PerformanceMonitor") out.push('sample_updated');
      else if (t === "ConsoleNode") out.push('command_executed', 'output_logged');
      else if (t === "EditorPluginNode") out.push('scene_changed', 'selection_changed');
      else if (t === "FileAccessNode" || t === "ConfigFileNode" || t === "JSONStoreNode") out.push('file_loaded', 'file_saved', 'io_error');
      else if (t === "WorkerThreadPoolNode") out.push('task_completed', 'task_failed');
      else if (t === "ExpressionNode") out.push('evaluated', 'parse_error');
      else if (t === "UndoRedoNode") out.push('history_changed', 'undone', 'redone');
      else if (t === "AnalyticsNode") out.push('event_sent');
      else if (t === "CrashReporterNode") out.push('report_captured');
      else if (t === "ModLoaderNode") out.push('mod_loaded', 'mod_unloaded');
      else if (t === "WorldEnvironment" || t === "WeatherEnvironment" || t === "ProceduralSkyNode" || t === "PostProcessNode" || t === "ShaderGlobalsNode") out.push('environment_changed');
      else if (t === "TimeOfDayNode") out.push('environment_changed', 'dawn_started', 'dusk_started', 'day_changed');
      else if (t === "WorldPartition" || t === "ProceduralWorld") out.push('cell_loaded', 'cell_unloaded', 'world_generated');
      else if (t === "SpawnerNode" || t === "WaveSpawnerNode") out.push('entity_spawned', 'wave_started', 'wave_cleared');
      else if (t === "PoolManagerNode") out.push('pool_expanded', 'item_acquired', 'item_released');
      else if (t === "GameStateNode") out.push('game_state_changed', 'match_started', 'match_ended');
      else if (t === "DialogueNode") out.push('dialogue_started', 'dialogue_ended', 'text_changed', 'branch_selected');
      else if (t === "QuestNode" || t === "ObjectiveNode") out.push('quest_started', 'quest_completed', 'quest_failed', 'objective_updated');
      else if (t === "CombatNode") out.push('damage_taken', 'health_changed', 'combo_changed', 'hit_landed', 'died');
      else if (t === "StatusEffectsNode") out.push('effect_applied', 'effect_removed', 'dot_damage', 'regen_heal');
      else if (t === "StatsNode") out.push('stat_changed', 'modifier_added', 'modifier_removed');
      else if (t === "InventoryNode") out.push('item_added', 'item_removed', 'item_equipped', 'inventory_changed');
      else if (t === "LootTableNode") out.push('loot_rolled');
      else if (t === "LootDropNode") out.push('picked_up', 'expired');
      else if (t === "DamageDealerNode") out.push('damage_dealt');
      else if (t === "HurtboxNode") out.push('hit_received', 'invulnerability_ended');
      else if (t === "ComboTrackerNode") out.push('combo_step', 'combo_broken');
      else if (t === "ScoreManagerNode") out.push('score_changed', 'high_score_beaten');
      else if (t === "CraftingNode") out.push('item_crafted', 'recipe_unlocked');
      else if (t === "EconomyNode") out.push('balance_changed', 'purchase_completed', 'purchase_failed');
      else if (t === "SkillProgressionNode") out.push('xp_gained', 'level_up', 'skill_unlocked');
      else if (t === "FactionNode") out.push('reputation_changed');
      else if (t === "AchievementNode") out.push('achievement_unlocked', 'progress_updated');
      else if (t === "ProjectileManagerNode") out.push('projectile_fired', 'projectile_impact');
      else if (t === "StateMachineNode") out.push('state_entered', 'state_exited', 'transition_completed');
      else if (t === "BehaviorTreeNode") out.push('tick_completed', 'node_succeeded', 'node_failed');
      else if (t === "UtilityAINode" || t === "GOAPAgentNode") out.push('plan_changed', 'action_selected');
      else if (t === "SteeringControllerNode" || t === "CrowdManagerNode") out.push('steering_updated');
      else if (t === "BlackboardNode") out.push('value_changed');
      else if (t === "AIPerceptionNode") out.push('target_sensed', 'target_lost', 'sound_heard');
      else if (t === "PathfinderNode") out.push('path_computed', 'path_failed');
      else if (t === "Node3D" || t === "Node2D") out.push('visibility_changed', 'transform_changed');
      else if (t === "VisualInstance3D" || t === "GeometryInstance3D") out.push('material_changed');
      else if (t === "CSGShape3D") out.push('csg_rebuilt');
      else if (t === "Light3D" || t === "Light2D") out.push('light_changed');
      else if (t === "VisibleOnScreenNotifier3D" || t === "VisibleOnScreenNotifier2D") out.push('screen_entered', 'screen_exited');
      else if (t === "Checkpoint3D" || t === "Checkpoint2D") out.push('checkpoint_reached');
      else if (t === "Portal3D") out.push('entity_teleported');
      else if (t === "LODGroup3D") out.push('lod_changed');
      else if (t === "GridMap") out.push('cell_changed', 'map_rebuilt');
      else if (t === "CollisionObject3D" || t === "CollisionObject2D") out.push('input_event', 'mouse_entered', 'mouse_exited');
      else if (t === "PhysicsBody3D" || t === "PhysicsBody2D") out.push('body_entered', 'body_exited');
      else if (t === "StaticBody3D" || t === "StaticBody2D" || t === "AnimatableBody3D" || t === "AnimatableBody2D" || t === "SoftBody3D" || t === "Cloth3D" || t === "SpringPlatform2D") out.push('body_entered', 'body_exited', 'input_event');
      else if (t === "RigidBody3D" || t === "RigidBody2D") out.push('body_entered', 'body_exited', 'sleeping_state_changed', 'input_event');
      else if (t === "CharacterBody3D" || t === "CharacterBody2D") out.push('body_entered', 'body_exited', 'grounded_changed', 'jumped');
      else if (t === "VehicleBody3D") out.push('body_entered', 'body_exited', 'wheel_slip_changed');
      else if (t === "Destructible3D") out.push('fractured', 'piece_detached', 'body_entered');
      else if (t === "Ragdoll3D") out.push('ragdoll_activated', 'body_entered');
      else if (t === "Area3D" || t === "Area2D") out.push('body_entered', 'body_exited', 'area_entered', 'area_exited', 'mouse_entered', 'mouse_exited');
      else if (t === "Joint3D" || t === "Joint2D") out.push('joint_broken');
      else if (t === "RayCast3D" || t === "RayCast2D" || t === "ShapeCast3D" || t === "ShapeCast2D") out.push('hit_changed', 'target_entered', 'target_exited');
      else if (t === "Camera3D") out.push('current_changed', 'shake_finished');
      else if (t === "CameraShake3D" || t === "ScreenShake2D") out.push('shake_started', 'shake_finished');
      else if (t === "Camera2D") out.push('current_changed', 'zoom_changed');
      else if (t === "DirectionalLight3D" || t === "PointLight3D" || t === "SpotLight3D" || t === "PointLight2D" || t === "DirectionalLight2D") out.push('light_changed');
      else if (t === "GPUParticles3D" || t === "CPUParticles3D" || t === "CPUParticles2D" || t === "GPUParticles2D") out.push('emission_started', 'finished');
      else if (t === "Terrain3D") out.push('chunk_loaded', 'height_changed');
      else if (t === "Path3D" || t === "Path2D") out.push('curve_changed');
      else if (t === "PathFollow3D" || t === "PathFollow2D") out.push('path_completed');
      else if (t === "NavigationRegion3D" || t === "NavigationRegion2D") out.push('navigation_mesh_changed', 'bake_finished');
      else if (t === "NavigationAgent3D" || t === "NavigationAgent2D") out.push('target_reached', 'path_changed', 'navigation_finished', 'velocity_computed', 'link_reached');
      else if (t === "NavigationLink3D" || t === "NavigationLink2D") out.push('link_traversed');
      else if (t === "Skeleton3D" || t === "Skeleton2D") out.push('pose_updated');
      else if (t === "SkeletonModifier3D" || t === "SkeletonModification2D") out.push('modification_processed');
      else if (t === "IKSolver3D") out.push('target_reached');
      else if (t === "BlendShape3D") out.push('weight_changed');
      else if (t === "AudioOcclusion3D") out.push('occlusion_changed');
      else if (t === "AudioReverbZone3D") out.push('zone_entered', 'zone_exited');
      else if (t === "XROrigin3D") out.push('session_started', 'session_ended');
      else if (t === "XRController3D") out.push('button_pressed', 'button_released', 'trigger_changed');
      else if (t === "XRAnchor3D") out.push('anchor_updated', 'anchor_lost');
      else if (t === "OpenXRHand" || t === "OpenXRFaceTracker") out.push('tracking_updated');
      else if (t === "Sprite2D" || t === "Sprite3D") out.push('texture_changed');
      else if (t === "AnimatedSprite2D" || t === "AnimatedSprite3D") out.push('animation_changed', 'animation_finished', 'frame_changed');
      else if (t === "TileMap2D") out.push('cell_changed', 'map_rebuilt');
      else if (t === "TouchScreenButton") out.push('pressed', 'released');
      else if (t === "TouchJoystick2D" || t === "VirtualJoystickUI") out.push('axis_changed', 'released');
      else if (t === "CanvasLayer") out.push('visibility_changed');
      else if (t === "Control") out.push('visibility_changed', 'mouse_entered', 'mouse_exited', 'focus_entered', 'focus_exited', 'resized', 'gui_input', 'minimum_size_changed');
      else if (t === "BaseButton" || t === "Button") out.push('pressed', 'button_down', 'button_up', 'toggled');
      else if (t === "Range") out.push('value_changed', 'changed');
      else if (t === "Container") out.push('sort_children');
      else if (t === "ColorPicker") out.push('color_changed', 'preset_added', 'preset_removed');
      else if (t === "CheckBox") out.push('toggled');
      else if (t === "HSlider" || t === "VSlider" || t === "Slider2D") out.push('value_changed', 'drag_started', 'drag_ended');
      else if (t === "HScrollBar" || t === "VScrollBar" || t === "SpinBox" || t === "ProgressBar") out.push('value_changed');
      else if (t === "TabContainer") out.push('tab_changed', 'tab_selected');
      else if (t === "SplitContainer") out.push('dragged');
      else if (t === "FoldableContainer") out.push('folding_changed');
      else if (t === "LineEdit") out.push('text_changed', 'text_submitted');
      else if (t === "TextEdit") out.push('text_changed', 'caret_changed');
      else if (t === "CodeEdit") out.push('breakpoint_toggled', 'symbol_lookup');
      else if (t === "Label" || t === "RichTextLabel") out.push('text_changed', 'meta_clicked');
      else if (t === "OptionButton") out.push('item_selected', 'item_focused');
      else if (t === "ColorPickerButton") out.push('color_changed', 'popup_closed');
      else if (t === "ItemList") out.push('item_selected', 'item_activated');
      else if (t === "Tree") out.push('item_selected', 'item_collapsed', 'item_activated');
      else if (t === "GraphEdit") out.push('connection_request', 'disconnection_request', 'node_selected');
      else if (t === "GraphNode") out.push('dragged', 'resize_request', 'close_request');
      else if (t === "CarouselContainer") out.push('slide_changed');
      else if (t === "ToastNotification" || t === "Snackbar") out.push('shown', 'dismissed', 'action_clicked');
      else if (t === "KeybindButton") out.push('binding_changed');
      else if (t === "CurveEditor" || t === "GradientEditor") out.push('curve_changed');
      else if (t === "TimelineControl") out.push('scrubbed', 'keyframe_selected');
      else if (t === "DialogBoxUI") out.push('choice_selected', 'dialogue_finished');
      else if (t === "InventoryGridUI") out.push('slot_clicked', 'item_dropped');
      else if (t === "ChatBoxUI") out.push('message_submitted');
      else if (t === "Popup") out.push('about_to_popup', 'popup_hide');
      else if (t === "PopupMenu") out.push('id_pressed', 'index_pressed');
      else if (t === "Window") out.push('close_requested', 'size_changed', 'about_to_popup');
      else if (t === "AcceptDialog") out.push('confirmed');
      else if (t === "ConfirmationDialog") out.push('canceled');
      else if (t === "FileDialog") out.push('file_selected', 'dir_selected');
    }
    return out;
  }

  function nodeSignalsGrouped(type) {
    const chain = inheritsChain(type).reverse();
    const groups = [];
    const add = (cls, sigs) => {
      if (!sigs.length) return;
      const info = NODE_TYPES.find((x) => x.type === cls);
      groups.push({ cls, category: info ? info.category : 'Other', group: info ? info.group : 'Other', signals: sigs });
    };
    for (const t of chain) {
      if (t === "Node") add(t, ['ready', 'renamed', 'child_entered_tree', 'child_exiting_tree', 'child_order_changed', 'tree_entered', 'tree_exiting', 'process_frame']);
      else if (t === "Timer") add(t, ['timeout']);
      else if (t === "SignalBus") add(t, ['signal_dispatched']);
      else if (t === "EventQueueNode") add(t, ['event_queued', 'event_processed']);
      else if (t === "ResourcePreloader") add(t, ['resource_loaded', 'preload_completed']);
      else if (t === "InputMapNode") add(t, ['action_pressed', 'action_released', 'mapping_changed']);
      else if (t === "GamepadNode") add(t, ['joy_connected', 'joy_disconnected', 'button_pressed', 'axis_changed']);
      else if (t === "TouchGestureNode") add(t, ['swipe', 'pinch', 'double_tap', 'long_press']);
      else if (t === "ReplayRecorderNode") add(t, ['recording_started', 'recording_stopped', 'playback_finished']);
      else if (t === "SceneManager") add(t, ['scene_state_changed', 'scene_loaded', 'scene_unloaded', 'stream_completed']);
      else if (t === "SaveGameNode" || t === "CloudSaveNode") add(t, ['save_completed', 'load_completed', 'save_failed']);
      else if (t === "LocalizationNode") add(t, ['locale_changed']);
      else if (t === "HTTPRequest") add(t, ['request_completed', 'request_failed', 'progress_changed']);
      else if (t === "HTTPClient") add(t, ['connected', 'response_received', 'request_failed']);
      else if (t === "TCPServer" || t === "UDPServer") add(t, ['client_connected', 'packet_received']);
      else if (t === "PacketPeer") add(t, ['packet_received', 'connection_changed']);
      else if (t === "MultiplayerAPI") add(t, ['connected_to_server', 'connection_failed', 'peer_connected', 'peer_disconnected', 'server_disconnected']);
      else if (t === "WebSocketClient") add(t, ['connected', 'disconnected', 'message_received', 'error_occurred']);
      else if (t === "WebSocketServer") add(t, ['client_connected', 'client_disconnected', 'message_received']);
      else if (t === "WebRTCPeerNode") add(t, ['peer_ready', 'data_received', 'connection_failed']);
      else if (t === "MultiplayerSpawner") add(t, ['spawned', 'despawned']);
      else if (t === "MultiplayerSynchronizer") add(t, ['synchronized', 'delta_synchronized', 'state_updated']);
      else if (t === "DedicatedServerNode") add(t, ['peer_connected', 'peer_disconnected', 'server_started', 'server_stopped']);
      else if (t === "LobbyNode") add(t, ['lobby_created', 'player_joined', 'player_left', 'lobby_ready']);
      else if (t === "MatchmakingNode") add(t, ['match_found', 'queue_cancelled', 'match_failed']);
      else if (t === "VoiceChatNode") add(t, ['speaking_started', 'speaking_stopped', 'muted_changed']);
      else if (t === "LeaderboardNode") add(t, ['scores_loaded', 'score_submitted']);
      else if (t === "AnimationPlayer") add(t, ['animation_started', 'animation_finished', 'animation_changed', 'finished']);
      else if (t === "AnimationTree") add(t, ['state_changed', 'transition_started', 'transition_finished', 'animation_finished']);
      else if (t === "Tween") add(t, ['started', 'step_finished', 'loop_finished', 'finished']);
      else if (t === "CutscenePlayer" || t === "TimelinePlayer" || t === "SequencerNode") add(t, ['started', 'stopped', 'paused', 'resumed', 'finished', 'track_fired', 'time_changed']);
      else if (t === "AnimationEventNode") add(t, ['event_fired']);
      else if (t === "MotionMatcher") add(t, ['pose_matched']);
      else if (t === "AudioStreamPlayer" || t === "AudioStreamPlayer3D" || t === "AudioStreamPlayer2D") add(t, ['started', 'stopped', 'paused', 'resumed', 'finished', 'loop_finished', 'clip_changed']);
      else if (t === "MusicPlayer") add(t, ['state_changed', 'track_started', 'track_stopped', 'transition_complete']);
      else if (t === "AudioBusNode") add(t, ['volume_changed', 'muted_changed']);
      else if (t === "AudioEffectNode") add(t, ['parameter_changed', 'bypass_changed']);
      else if (t === "AudioEffectRecord") add(t, ['recording_started', 'recording_stopped']);
      else if (t === "AudioEffectCapture") add(t, ['buffer_ready']);
      else if (t === "AudioSpectrumAnalyzer") add(t, ['beat_detected']);
      else if (t === "VideoPlayer" || t === "VideoStreamPlayer") add(t, ['playback_started', 'playback_stopped', 'finished']);
      else if (t === "Viewport" || t === "SubViewport" || t === "SubViewport3D") add(t, ['size_changed', 'gui_focus_changed']);
      else if (t === "CanvasItem") add(t, ['draw', 'visibility_changed', 'item_rect_changed', 'hidden']);
      else if (t === "SceneTreeTimer") add(t, ['timeout']);
      else if (t === "ResourceNode") add(t, ['changed', 'setup_local_to_scene_requested']);
      else if (t === "PerformanceMonitor") add(t, ['sample_updated']);
      else if (t === "ConsoleNode") add(t, ['command_executed', 'output_logged']);
      else if (t === "EditorPluginNode") add(t, ['scene_changed', 'selection_changed']);
      else if (t === "FileAccessNode" || t === "ConfigFileNode" || t === "JSONStoreNode") add(t, ['file_loaded', 'file_saved', 'io_error']);
      else if (t === "WorkerThreadPoolNode") add(t, ['task_completed', 'task_failed']);
      else if (t === "ExpressionNode") add(t, ['evaluated', 'parse_error']);
      else if (t === "UndoRedoNode") add(t, ['history_changed', 'undone', 'redone']);
      else if (t === "AnalyticsNode") add(t, ['event_sent']);
      else if (t === "CrashReporterNode") add(t, ['report_captured']);
      else if (t === "ModLoaderNode") add(t, ['mod_loaded', 'mod_unloaded']);
      else if (t === "WorldEnvironment" || t === "WeatherEnvironment" || t === "ProceduralSkyNode" || t === "PostProcessNode" || t === "ShaderGlobalsNode") add(t, ['environment_changed']);
      else if (t === "TimeOfDayNode") add(t, ['environment_changed', 'dawn_started', 'dusk_started', 'day_changed']);
      else if (t === "WorldPartition" || t === "ProceduralWorld") add(t, ['cell_loaded', 'cell_unloaded', 'world_generated']);
      else if (t === "SpawnerNode" || t === "WaveSpawnerNode") add(t, ['entity_spawned', 'wave_started', 'wave_cleared']);
      else if (t === "PoolManagerNode") add(t, ['pool_expanded', 'item_acquired', 'item_released']);
      else if (t === "GameStateNode") add(t, ['game_state_changed', 'match_started', 'match_ended']);
      else if (t === "DialogueNode") add(t, ['dialogue_started', 'dialogue_ended', 'text_changed', 'branch_selected']);
      else if (t === "QuestNode" || t === "ObjectiveNode") add(t, ['quest_started', 'quest_completed', 'quest_failed', 'objective_updated']);
      else if (t === "CombatNode") add(t, ['damage_taken', 'health_changed', 'combo_changed', 'hit_landed', 'died']);
      else if (t === "StatusEffectsNode") add(t, ['effect_applied', 'effect_removed', 'dot_damage', 'regen_heal']);
      else if (t === "StatsNode") add(t, ['stat_changed', 'modifier_added', 'modifier_removed']);
      else if (t === "InventoryNode") add(t, ['item_added', 'item_removed', 'item_equipped', 'inventory_changed']);
      else if (t === "LootTableNode") add(t, ['loot_rolled']);
      else if (t === "LootDropNode") add(t, ['picked_up', 'expired']);
      else if (t === "DamageDealerNode") add(t, ['damage_dealt']);
      else if (t === "HurtboxNode") add(t, ['hit_received', 'invulnerability_ended']);
      else if (t === "ComboTrackerNode") add(t, ['combo_step', 'combo_broken']);
      else if (t === "ScoreManagerNode") add(t, ['score_changed', 'high_score_beaten']);
      else if (t === "CraftingNode") add(t, ['item_crafted', 'recipe_unlocked']);
      else if (t === "EconomyNode") add(t, ['balance_changed', 'purchase_completed', 'purchase_failed']);
      else if (t === "SkillProgressionNode") add(t, ['xp_gained', 'level_up', 'skill_unlocked']);
      else if (t === "FactionNode") add(t, ['reputation_changed']);
      else if (t === "AchievementNode") add(t, ['achievement_unlocked', 'progress_updated']);
      else if (t === "ProjectileManagerNode") add(t, ['projectile_fired', 'projectile_impact']);
      else if (t === "StateMachineNode") add(t, ['state_entered', 'state_exited', 'transition_completed']);
      else if (t === "BehaviorTreeNode") add(t, ['tick_completed', 'node_succeeded', 'node_failed']);
      else if (t === "UtilityAINode" || t === "GOAPAgentNode") add(t, ['plan_changed', 'action_selected']);
      else if (t === "SteeringControllerNode" || t === "CrowdManagerNode") add(t, ['steering_updated']);
      else if (t === "BlackboardNode") add(t, ['value_changed']);
      else if (t === "AIPerceptionNode") add(t, ['target_sensed', 'target_lost', 'sound_heard']);
      else if (t === "PathfinderNode") add(t, ['path_computed', 'path_failed']);
      else if (t === "Node3D" || t === "Node2D") add(t, ['visibility_changed', 'transform_changed']);
      else if (t === "VisualInstance3D" || t === "GeometryInstance3D") add(t, ['material_changed']);
      else if (t === "CSGShape3D") add(t, ['csg_rebuilt']);
      else if (t === "Light3D" || t === "Light2D") add(t, ['light_changed']);
      else if (t === "VisibleOnScreenNotifier3D" || t === "VisibleOnScreenNotifier2D") add(t, ['screen_entered', 'screen_exited']);
      else if (t === "Checkpoint3D" || t === "Checkpoint2D") add(t, ['checkpoint_reached']);
      else if (t === "Portal3D") add(t, ['entity_teleported']);
      else if (t === "LODGroup3D") add(t, ['lod_changed']);
      else if (t === "GridMap") add(t, ['cell_changed', 'map_rebuilt']);
      else if (t === "CollisionObject3D" || t === "CollisionObject2D") add(t, ['input_event', 'mouse_entered', 'mouse_exited']);
      else if (t === "PhysicsBody3D" || t === "PhysicsBody2D") add(t, ['body_entered', 'body_exited']);
      else if (t === "StaticBody3D" || t === "StaticBody2D" || t === "AnimatableBody3D" || t === "AnimatableBody2D" || t === "SoftBody3D" || t === "Cloth3D" || t === "SpringPlatform2D") add(t, ['body_entered', 'body_exited', 'input_event']);
      else if (t === "RigidBody3D" || t === "RigidBody2D") add(t, ['body_entered', 'body_exited', 'sleeping_state_changed', 'input_event']);
      else if (t === "CharacterBody3D" || t === "CharacterBody2D") add(t, ['body_entered', 'body_exited', 'grounded_changed', 'jumped']);
      else if (t === "VehicleBody3D") add(t, ['body_entered', 'body_exited', 'wheel_slip_changed']);
      else if (t === "Destructible3D") add(t, ['fractured', 'piece_detached', 'body_entered']);
      else if (t === "Ragdoll3D") add(t, ['ragdoll_activated', 'body_entered']);
      else if (t === "Area3D" || t === "Area2D") add(t, ['body_entered', 'body_exited', 'area_entered', 'area_exited', 'mouse_entered', 'mouse_exited']);
      else if (t === "Joint3D" || t === "Joint2D") add(t, ['joint_broken']);
      else if (t === "RayCast3D" || t === "RayCast2D" || t === "ShapeCast3D" || t === "ShapeCast2D") add(t, ['hit_changed', 'target_entered', 'target_exited']);
      else if (t === "Camera3D") add(t, ['current_changed', 'shake_finished']);
      else if (t === "CameraShake3D" || t === "ScreenShake2D") add(t, ['shake_started', 'shake_finished']);
      else if (t === "Camera2D") add(t, ['current_changed', 'zoom_changed']);
      else if (t === "DirectionalLight3D" || t === "PointLight3D" || t === "SpotLight3D" || t === "PointLight2D" || t === "DirectionalLight2D") add(t, ['light_changed']);
      else if (t === "GPUParticles3D" || t === "CPUParticles3D" || t === "CPUParticles2D" || t === "GPUParticles2D") add(t, ['emission_started', 'finished']);
      else if (t === "Terrain3D") add(t, ['chunk_loaded', 'height_changed']);
      else if (t === "Path3D" || t === "Path2D") add(t, ['curve_changed']);
      else if (t === "PathFollow3D" || t === "PathFollow2D") add(t, ['path_completed']);
      else if (t === "NavigationRegion3D" || t === "NavigationRegion2D") add(t, ['navigation_mesh_changed', 'bake_finished']);
      else if (t === "NavigationAgent3D" || t === "NavigationAgent2D") add(t, ['target_reached', 'path_changed', 'navigation_finished', 'velocity_computed', 'link_reached']);
      else if (t === "NavigationLink3D" || t === "NavigationLink2D") add(t, ['link_traversed']);
      else if (t === "Skeleton3D" || t === "Skeleton2D") add(t, ['pose_updated']);
      else if (t === "SkeletonModifier3D" || t === "SkeletonModification2D") add(t, ['modification_processed']);
      else if (t === "IKSolver3D") add(t, ['target_reached']);
      else if (t === "BlendShape3D") add(t, ['weight_changed']);
      else if (t === "AudioOcclusion3D") add(t, ['occlusion_changed']);
      else if (t === "AudioReverbZone3D") add(t, ['zone_entered', 'zone_exited']);
      else if (t === "XROrigin3D") add(t, ['session_started', 'session_ended']);
      else if (t === "XRController3D") add(t, ['button_pressed', 'button_released', 'trigger_changed']);
      else if (t === "XRAnchor3D") add(t, ['anchor_updated', 'anchor_lost']);
      else if (t === "OpenXRHand" || t === "OpenXRFaceTracker") add(t, ['tracking_updated']);
      else if (t === "Sprite2D" || t === "Sprite3D") add(t, ['texture_changed']);
      else if (t === "AnimatedSprite2D" || t === "AnimatedSprite3D") add(t, ['animation_changed', 'animation_finished', 'frame_changed']);
      else if (t === "TileMap2D") add(t, ['cell_changed', 'map_rebuilt']);
      else if (t === "TouchScreenButton") add(t, ['pressed', 'released']);
      else if (t === "TouchJoystick2D" || t === "VirtualJoystickUI") add(t, ['axis_changed', 'released']);
      else if (t === "CanvasLayer") add(t, ['visibility_changed']);
      else if (t === "Control") add(t, ['visibility_changed', 'mouse_entered', 'mouse_exited', 'focus_entered', 'focus_exited', 'resized', 'gui_input', 'minimum_size_changed']);
      else if (t === "BaseButton" || t === "Button") add(t, ['pressed', 'button_down', 'button_up', 'toggled']);
      else if (t === "Range") add(t, ['value_changed', 'changed']);
      else if (t === "Container") add(t, ['sort_children']);
      else if (t === "ColorPicker") add(t, ['color_changed', 'preset_added', 'preset_removed']);
      else if (t === "CheckBox") add(t, ['toggled']);
      else if (t === "HSlider" || t === "VSlider" || t === "Slider2D") add(t, ['value_changed', 'drag_started', 'drag_ended']);
      else if (t === "HScrollBar" || t === "VScrollBar" || t === "SpinBox" || t === "ProgressBar") add(t, ['value_changed']);
      else if (t === "TabContainer") add(t, ['tab_changed', 'tab_selected']);
      else if (t === "SplitContainer") add(t, ['dragged']);
      else if (t === "FoldableContainer") add(t, ['folding_changed']);
      else if (t === "LineEdit") add(t, ['text_changed', 'text_submitted']);
      else if (t === "TextEdit") add(t, ['text_changed', 'caret_changed']);
      else if (t === "CodeEdit") add(t, ['breakpoint_toggled', 'symbol_lookup']);
      else if (t === "Label" || t === "RichTextLabel") add(t, ['text_changed', 'meta_clicked']);
      else if (t === "OptionButton") add(t, ['item_selected', 'item_focused']);
      else if (t === "ColorPickerButton") add(t, ['color_changed', 'popup_closed']);
      else if (t === "ItemList") add(t, ['item_selected', 'item_activated']);
      else if (t === "Tree") add(t, ['item_selected', 'item_collapsed', 'item_activated']);
      else if (t === "GraphEdit") add(t, ['connection_request', 'disconnection_request', 'node_selected']);
      else if (t === "GraphNode") add(t, ['dragged', 'resize_request', 'close_request']);
      else if (t === "CarouselContainer") add(t, ['slide_changed']);
      else if (t === "ToastNotification" || t === "Snackbar") add(t, ['shown', 'dismissed', 'action_clicked']);
      else if (t === "KeybindButton") add(t, ['binding_changed']);
      else if (t === "CurveEditor" || t === "GradientEditor") add(t, ['curve_changed']);
      else if (t === "TimelineControl") add(t, ['scrubbed', 'keyframe_selected']);
      else if (t === "DialogBoxUI") add(t, ['choice_selected', 'dialogue_finished']);
      else if (t === "InventoryGridUI") add(t, ['slot_clicked', 'item_dropped']);
      else if (t === "ChatBoxUI") add(t, ['message_submitted']);
      else if (t === "Popup") add(t, ['about_to_popup', 'popup_hide']);
      else if (t === "PopupMenu") add(t, ['id_pressed', 'index_pressed']);
      else if (t === "Window") add(t, ['close_requested', 'size_changed', 'about_to_popup']);
      else if (t === "AcceptDialog") add(t, ['confirmed']);
      else if (t === "ConfirmationDialog") add(t, ['canceled']);
      else if (t === "FileDialog") add(t, ['file_selected', 'dir_selected']);
    }
    return groups;
  }

  const HELPER_3D_TYPES = new Set([
    'Marker3D', 'SpawnPoint3D', 'Waypoint3D', 'Checkpoint3D', 'RemoteTransform3D', 'VisibleOnScreenNotifier3D',
    'GridMap', 'LODGroup3D', 'CSGCombiner3D', 'Area3D', 'TriggerBox3D', 'BuoyancyVolume3D',
    'ForceField3D', 'CollisionShape3D', 'BoxCollider3D', 'SphereCollider3D', 'CapsuleCollider3D', 'CylinderCollider3D',
    'MeshCollider3D', 'ClothCollider3D', 'Ragdoll3D', 'Joint3D', 'HingeJoint3D', 'SliderJoint3D',
    'SpringJoint3D', 'ConeTwistJoint3D', 'SixDOFJoint3D', 'FixedJoint3D', 'PinJoint3D', 'RayCast3D',
    'ShapeCast3D', 'Camera3D', 'SpringArm3D', 'CameraShake3D', 'DirectionalLight3D', 'PointLight3D',
    'SpotLight3D', 'ReflectionProbe', 'LightmapGI', 'LightmapProbe', 'VoxelGI', 'SDFGINode',
    'FogVolume', 'VolumetricFogNode', 'CloudVolume3D', 'LensFlare3D', 'GPUParticles3D', 'GPUParticlesAttractor3D',
    'GPUParticlesAttractorBox3D', 'GPUParticlesAttractorSphere3D', 'GPUParticlesCollisionBox3D', 'GPUParticlesCollisionSphere3D', 'RibbonTrail3D', 'BeamEffect3D',
    'FluidVolume3D', 'Hair3D', 'OccluderInstance3D', 'Path3D', 'PathFollow3D', 'NavigationRegion3D',
    'NavigationAgent3D', 'NavigationObstacle3D', 'NavigationLink3D', 'Skeleton3D', 'BoneAttachment3D', 'IKSolver3D',
    'IKTarget3D', 'BlendShape3D', 'CharacterRig3D', 'AudioStreamPlayer3D', 'AudioListener3D', 'AudioOcclusion3D',
    'AudioReverbZone3D', 'XROrigin3D', 'XRCamera3D', 'XRController3D', 'XRAnchor3D', 'VisualInstance3D',
    'GeometryInstance3D', 'CSGShape3D', 'Light3D', 'OmniLight3D', 'ReflectionProbe3D', 'CPUParticles3D',
    'RootMotionView', 'LightmapperNode', 'AudioStreamPolyphonic3D', 'AudioStreamInteractive3D', 'CollisionObject3D', 'PhysicsBody3D',
    'CollisionPolygon3D', 'WorldBoundaryShape3D', 'SeparationRayShape3D', 'ConvexPolygonShape3D', 'ConcavePolygonShape3D', 'HeightMapShape3D',
    'PhysicalBone3D', 'PhysicalBoneSimulator3D', 'Generic6DOFJoint3D', 'SkeletonModifier3D', 'SkeletonIK3D', 'LookAtModifier3D',
    'RetargetModifier3D', 'SpringBoneSimulator3D', 'AimModifier3D', 'ConvertTransformModifier3D', 'CopyTransformModifier3D', 'GPUParticlesCollision3D',
    'GPUParticlesCollisionHeightField3D', 'GPUParticlesCollisionSDF3D', 'GPUParticlesAttractorVectorField3D', 'OpenXRHand', 'OpenXRFaceTracker', 'OpenXRVisibilityMask',
    'XRHandModifier3D', 'XRFaceModifier3D', 'XRBodyModifier3D', 'XRNode3D',
  ]);

  // ---------------------------------------------------------------- Default Panel Layout
  function defaultPanels() {
    return [
      { name: 'hierarchy', display: 'Scene', dock: 'left', order: 0, visible: true, active: true },
      { name: 'assets', display: 'FileSystem', dock: 'left', order: 1, visible: true, active: false },
      { name: 'inspector', display: 'Inspector', dock: 'right', order: 0, visible: true, active: true },
      { name: 'environment', display: 'Environment', dock: 'right', order: 1, visible: true, active: false },
      { name: 'node', display: 'Node', dock: 'right', order: 2, visible: true, active: false },
      { name: 'history', display: 'History', dock: 'right', order: 3, visible: true, active: false },
      { name: 'output', display: 'Output', dock: 'bottom', order: 0, visible: true, active: true },
      { name: 'debugger', display: 'Debugger', dock: 'bottom', order: 1, visible: true, active: false },
      { name: 'profiler', display: 'Profiler', dock: 'bottom', order: 2, visible: true, active: false },
      { name: 'animation', display: 'Animation', dock: 'bottom', order: 3, visible: true, active: false },
    ];
  }
  function defaultDocks() {
    return {
      left: { size: 260, collapsed: false },
      right: { size: 310, collapsed: false },
      bottom: { size: 190, collapsed: false },
      float: { size: 320, collapsed: false },
    };
  }

  // ---------------------------------------------------------------- FM Script Compiler & Interpreter
  // Supports both classic FM Script (`func update(dt)`, `set r impulse(...)`, `end`)
  // and plain-English FM Script (`when ready`, `when updated`, `when key "space" pressed`,
  // `when timer "T" finishes`, `remember score = 0`, `change score by 1`, `say "Hi"`,
  // `move by 0 1 0`, `move to 0 2 0`, `turn by 0 90 0`, `scale to 2 2 2`,
  // `push up by 8`, `jump with force 8`, `repeat 5 times`, `wait 1 seconds`,
  // `emit "boom"`, `spawn "MeshInstance3D"`, `set color to "gold"`, `hide self`,
  // `show self`, `destroy self`, and readable comparisons like `is above` / `is below`).
  const SCRIPT_COLOR_MAP = {
    red: [0.95, 0.28, 0.26], green: [0.30, 0.85, 0.45], blue: [0.28, 0.62, 0.96],
    yellow: [0.98, 0.86, 0.28], gold: [0.96, 0.76, 0.22], orange: [0.95, 0.55, 0.22],
    purple: [0.72, 0.44, 0.96], pink: [0.96, 0.48, 0.74], cyan: [0.24, 0.88, 0.96],
    white: [0.96, 0.97, 0.99], black: [0.10, 0.11, 0.14], gray: [0.55, 0.58, 0.64],
  };

  const SCRIPT_MATH_BUILTINS = {
    abs: (x) => Math.abs(Number(x) || 0),
    sqrt: (x) => Math.sqrt(Math.max(0, Number(x) || 0)),
    floor: (x) => Math.floor(Number(x) || 0),
    ceil: (x) => Math.ceil(Number(x) || 0),
    round: (x) => Math.round(Number(x) || 0),
    sin: (x) => Math.sin(Number(x) || 0),
    cos: (x) => Math.cos(Number(x) || 0),
    tan: (x) => Math.tan(Number(x) || 0),
    min: (a, b) => Math.min(Number(a) || 0, Number(b) || 0),
    max: (a, b) => Math.max(Number(a) || 0, Number(b) || 0),
    pow: (a, b) => Math.pow(Number(a) || 0, Number(b) || 0),
    clamp: (v, lo, hi) => Math.max(Number(lo) || 0, Math.min(Number(hi) || 0, Number(v) || 0)),
    lerp: (a, b, t) => (Number(a) || 0) + ((Number(b) || 0) - (Number(a) || 0)) * (Number(t) || 0),
    random: (lo, hi) => lo === undefined ? Math.random() : (hi === undefined ? Math.random() * Number(lo) : Number(lo) + Math.random() * (Number(hi) - Number(lo))),
    distance: (x1, y1, z1, x2, y2, z2) => Math.hypot((Number(x2) || 0) - (Number(x1) || 0), (Number(y2) || 0) - (Number(y1) || 0), (Number(z2) || 0) - (Number(z1) || 0)),
    len: (v) => (Array.isArray(v) || typeof v === 'string') ? v.length : (v && typeof v === 'object' ? Object.keys(v).length : String(v ?? '').length),
    str: (v) => (v !== null && typeof v === 'object') ? JSON.stringify(v) : String(v ?? ''),
    int: (v) => { const n = parseInt(v, 10); return Number.isFinite(n) ? n : 0; },
    float: (v) => { const n = parseFloat(v); return Number.isFinite(n) ? n : 0; },
    bool: (v) => Boolean(v),
    type_of: (v) => v === null ? 'null' : Array.isArray(v) ? 'array' : typeof v,
    upper: (v) => String(v ?? '').toUpperCase(),
    lower: (v) => String(v ?? '').toLowerCase(),
    trim: (v) => String(v ?? '').trim(),
    contains: (a, b) => Array.isArray(a) ? a.includes(b) : String(a ?? '').includes(String(b ?? '')),
    split: (s, sep) => String(s ?? '').split(sep === undefined ? ' ' : String(sep)),
    join: (arr, sep) => Array.isArray(arr) ? arr.join(sep === undefined ? ', ' : String(sep)) : String(arr ?? ''),
    slice: (v, a, b) => (Array.isArray(v) || typeof v === 'string') ? v.slice(Number(a) || 0, b === undefined ? undefined : Number(b)) : v,
    push: (arr, val) => { if (Array.isArray(arr)) arr.push(val); return arr; },
    pop: (arr) => Array.isArray(arr) ? arr.pop() : null,
    keys: (obj) => (obj && typeof obj === 'object' && !Array.isArray(obj)) ? Object.keys(obj) : [],
    values: (obj) => (obj && typeof obj === 'object' && !Array.isArray(obj)) ? Object.values(obj) : [],
    has: (obj, k) => (obj && typeof obj === 'object') ? Object.prototype.hasOwnProperty.call(obj, k) : false,
    range: (a, b, step) => {
      const out = [];
      let start = b === undefined ? 0 : Number(a) || 0;
      let end = b === undefined ? Number(a) || 0 : Number(b) || 0;
      const st = step === undefined ? (start <= end ? 1 : -1) : (Number(step) || 1);
      if (st === 0) return out;
      for (let i = start, g = 0; (st > 0 ? i < end : i > end) && g < 1000; i += st, g++) out.push(i);
      return out;
    },
  };

  const FM_RESERVED_WORDS = new Set([
    'func', 'task', 'define', 'when', 'on', 'end', 'done', 'if', 'then', 'elif', 'else', 'otherwise',
    'while', 'do', 'for', 'from', 'to', 'in', 'repeat', 'break', 'continue', 'return',
    'set', 'var', 'local', 'const', 'let', 'remember', 'try', 'catch', 'finally',
    'and', 'or', 'not', 'true', 'false', 'null', 'none', 'is', 'equals',
  ]);
  const FM_KNOWN_NATIVES = new Set([
    'translate', 'move_to', 'rotate', 'scale_to', 'set_velocity', 'impulse', 'set_color',
    'hide', 'show', 'destroy', 'spawn_node', 'pos_x', 'pos_y', 'pos_z', 'time', 'key', 'emit', 'print',
  ]);

  function fmLevenshtein(a, b) {
    a = String(a || '').toLowerCase(); b = String(b || '').toLowerCase();
    const dp = Array.from({ length: a.length + 1 }, (_, i) => [i]);
    for (let j = 0; j <= b.length; j++) dp[0][j] = j;
    for (let i = 1; i <= a.length; i++) {
      for (let j = 1; j <= b.length; j++) {
        dp[i][j] = Math.min(dp[i - 1][j] + 1, dp[i][j - 1] + 1, dp[i - 1][j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
      }
    }
    return dp[a.length][b.length];
  }

  function fmSuggestName(word, candidates) {
    let best = null, bestScore = 999;
    const wl = String(word || '').length;
    for (const c of candidates) {
      const d = fmLevenshtein(word, c);
      if (d > 0 && d < 3) {
        const score = d * 10 + Math.abs(wl - c.length);
        if (score < bestScore) { bestScore = score; best = c; }
      }
    }
    return best;
  }

  function parseColorLiteral(raw) {
    const t = String(raw || '').trim().replace(/^["']|["']$/g, '').toLowerCase();
    if (SCRIPT_COLOR_MAP[t]) return SCRIPT_COLOR_MAP[t].slice();
    const hm = t.match(/^#?([0-9a-f]{6})$/i);
    if (hm) {
      const h = hm[1];
      return [parseInt(h.slice(0, 2), 16) / 255, parseInt(h.slice(2, 4), 16) / 255, parseInt(h.slice(4, 6), 16) / 255];
    }
    const nums = t.split(/[\s,]+/).filter(Boolean).map(Number);
    if (nums.length >= 3 && nums.every(Number.isFinite)) return [nums[0], nums[1], nums[2]];
    return null;
  }

  function sanitizeScriptEventId(raw) {
    return String(raw || '').trim().replace(/^["']|["']$/g, '').toLowerCase().replace(/[^a-z0-9_]+/g, '_').replace(/^_+|_+$/g, '') || 'event';
  }

  function compileScript(src) {
    const errors = [];
    const lines = String(src || '').replace(/\r\n/g, '\n').split('\n');
    const functions = {};
    const keyEvents = [];     // [{ key, fnName }]
    const timerEvents = [];   // [{ name, fnName }]
    const collideEvents = []; // [{ target, fnName }]
    const topLevel = [];
    let depth = 0;

    function splitVecArgs(raw) {
      const s = String(raw || '').trim();
      if (!s) return ['0', '0', '0'];
      if (s.includes(',')) {
        const parts = s.split(',').map((p) => p.trim()).filter(Boolean);
        return [parts[0] || '0', parts[1] || '0', parts[2] || '0'];
      }
      const parts = s.split(/\s+/).filter(Boolean);
      return [parts[0] || '0', parts[1] || '0', parts[2] || '0'];
    }

    function parseLine(raw, lineNo) {
      let s = raw.trim();
      if (!s || s.startsWith('#') || s.startsWith('//')) return null;
      const hashIdx = findComment(s);
      if (hashIdx >= 0) s = s.slice(0, hashIdx).trim();
      if (!s) return null;

      // ---- Plain-English Event Headers ----
      if (/^(when\s+ready|on\s+ready)\s*:?$/i.test(s)) {
        return { kind: 'func', name: 'ready', params: [], line: lineNo };
      }
      if (/^(when\s+updated?|every\s+frame|on\s+update)\s*:?$/i.test(s)) {
        return { kind: 'func', name: 'update', params: ['dt'], line: lineNo };
      }
      if (/^(when\s+clicked|on\s+click)\s*:?$/i.test(s)) {
        return { kind: 'func', name: 'on_click', params: [], line: lineNo };
      }
      {
        const mk = s.match(/^when\s+key\s+["']?([^"']+?)["']?(?:\s+is)?\s+pressed\s*:?$/i);
        if (mk) {
          const k = mk[1].trim().toLowerCase();
          const fnName = 'on_key_' + sanitizeScriptEventId(k);
          keyEvents.push({ key: k, fnName });
          return { kind: 'func', name: fnName, params: [], line: lineNo };
        }
        const mt = s.match(/^when\s+timer\s+["']?([^"']+?)["']?\s+(?:finishes|finished|timeout)\s*:?$/i);
        if (mt) {
          const tname = mt[1].trim();
          const fnName = 'on_timer_' + sanitizeScriptEventId(tname);
          timerEvents.push({ name: tname, fnName });
          return { kind: 'func', name: fnName, params: [], line: lineNo };
        }
        const mc = s.match(/^when\s+collides?\s+with\s+["']?([^"']+?)["']?\s*:?$/i);
        if (mc) {
          const target = mc[1].trim();
          const fnName = 'on_collide_' + sanitizeScriptEventId(target);
          collideEvents.push({ target, fnName });
          return { kind: 'func', name: fnName, params: ['other'], line: lineNo };
        }
        const md = s.match(/^(?:task|define)\s+([A-Za-z_]\w*)(?:\s*\(([^)]*)\))?\s*:?$/i);
        if (md) {
          return { kind: 'func', name: md[1], params: (md[2] || '').split(',').map((p) => p.trim()).filter(Boolean), line: lineNo };
        }
      }

      // ---- Classic function header ----
      if (s.startsWith('func ')) {
        const m = s.match(/^func\s+([A-Za-z_]\w*)\s*\(([^)]*)\)$/);
        if (!m) { errors.push({ line: lineNo, message: 'Invalid function header: ' + s }); return null; }
        return { kind: 'func', name: m[1], params: m[2].split(',').map((p) => p.trim()).filter(Boolean), line: lineNo };
      }

      // ---- Blocks & control flow ----
      if (s === 'end' || s === 'done') return { kind: 'end', line: lineNo };
      if (s === 'break') return { kind: 'break', line: lineNo };
      if (s === 'continue') return { kind: 'continue', line: lineNo };
      if (s === 'else' || s === 'otherwise') return { kind: 'else', line: lineNo };
      if (s === 'try') return { kind: 'try', line: lineNo };
      if (/^catch(?:\s+([A-Za-z_]\w*))?$/.test(s)) {
        const mc = s.match(/^catch(?:\s+([A-Za-z_]\w*))?$/);
        return { kind: 'catch', errVar: mc[1] || 'err', line: lineNo };
      }
      if (s.startsWith('elif ')) {
        const cond = s.slice(5).replace(/\bthen\s*$/, '').trim();
        if (!cond) { errors.push({ line: lineNo, col: 1, severity: 'error', message: 'Missing condition after elif' }); return null; }
        return { kind: 'elif', cond, line: lineNo };
      }
      if (s.startsWith('if ')) {
        const cond = s.slice(3).replace(/\bthen\s*$/, '').trim();
        if (!cond) { errors.push({ line: lineNo, col: 1, severity: 'error', message: 'Missing condition after if' }); return null; }
        return { kind: 'if', cond, line: lineNo };
      }
      if (s.startsWith('while ')) {
        const cond = s.slice(6).replace(/\bdo\s*$/, '').trim();
        if (!cond) { errors.push({ line: lineNo, col: 1, severity: 'error', message: 'Missing condition after while' }); return null; }
        return { kind: 'while', cond, line: lineNo };
      }
      {
        const mr = s.match(/^repeat\s+(.+?)(?:\s+times)?\s*:?$/i);
        if (mr) return { kind: 'repeat', count: mr[1].trim(), line: lineNo };
      }
      if (s.startsWith('for ')) {
        const mIn = s.match(/^for\s+([A-Za-z_]\w*)\s+in\s+(.+)$/);
        if (mIn) return { kind: 'for_in', varName: mIn[1], iter: mIn[2].trim(), line: lineNo };
        const m = s.match(/^for\s+([A-Za-z_]\w*)\s+from\s+(.+?)\s+to\s+(.+)$/);
        if (!m) { errors.push({ line: lineNo, col: 1, severity: 'error', message: 'Expected: for i from A to B   OR   for item in list' }); return null; }
        return { kind: 'for', varName: m[1], from: m[2].trim(), to: m[3].trim(), line: lineNo };
      }

      // ---- Plain-English Actions ----
      if (/^say\s+(.+)$/i.test(s)) {
        const m = s.match(/^say\s+(.+)$/i);
        return { kind: 'expr', expr: 'print(' + m[1].trim() + ')', line: lineNo };
      }
      if (/^show\s+self$/i.test(s)) {
        return { kind: 'expr', expr: 'show()', line: lineNo };
      }
      if (/^hide\s+self$/i.test(s)) {
        return { kind: 'expr', expr: 'hide()', line: lineNo };
      }
      if (/^destroy\s+self$/i.test(s)) {
        return { kind: 'expr', expr: 'destroy()', line: lineNo };
      }
      if (/^show\s+(.+)$/i.test(s)) {
        const m = s.match(/^show\s+(.+)$/i);
        return { kind: 'expr', expr: 'print(' + m[1].trim() + ')', line: lineNo };
      }
      if (/^move\s+by\s+(.+)$/i.test(s)) {
        const m = s.match(/^move\s+by\s+(.+)$/i);
        const [x, y, z] = splitVecArgs(m[1]);
        return { kind: 'expr', expr: `translate(${x}, ${y}, ${z})`, line: lineNo };
      }
      if (/^move\s+to\s+(.+)$/i.test(s)) {
        const m = s.match(/^move\s+to\s+(.+)$/i);
        const [x, y, z] = splitVecArgs(m[1]);
        return { kind: 'expr', expr: `move_to(${x}, ${y}, ${z})`, line: lineNo };
      }
      if (/^(?:turn|rotate)\s+by\s+(.+)$/i.test(s)) {
        const m = s.match(/^(?:turn|rotate)\s+by\s+(.+)$/i);
        const [x, y, z] = splitVecArgs(m[1]);
        return { kind: 'expr', expr: `rotate(${x}, ${y}, ${z})`, line: lineNo };
      }
      if (/^scale\s+to\s+(.+)$/i.test(s)) {
        const m = s.match(/^scale\s+to\s+(.+)$/i);
        const parts = m[1].trim().includes(',') ? m[1].split(',').map((p) => p.trim()) : m[1].trim().split(/\s+/);
        const x = parts[0] || '1', y = parts[1] ?? x, z = parts[2] ?? x;
        return { kind: 'expr', expr: `scale_to(${x}, ${y}, ${z})`, line: lineNo };
      }
      if (/^push\s+up\s+by\s+(.+)$/i.test(s) || /^jump\s+with\s+force\s+(.+)$/i.test(s)) {
        const f = s.replace(/^(?:push\s+up\s+by|jump\s+with\s+force)\s+/i, '').trim();
        return { kind: 'expr', expr: `impulse(0, ${f}, 0)`, line: lineNo };
      }
      if (/^push\s+by\s+(.+)$/i.test(s)) {
        const m = s.match(/^push\s+by\s+(.+)$/i);
        const [x, y, z] = splitVecArgs(m[1]);
        return { kind: 'expr', expr: `impulse(${x}, ${y}, ${z})`, line: lineNo };
      }
      if (/^set\s+color\s+to\s+(.+)$/i.test(s)) {
        const m = s.match(/^set\s+color\s+to\s+(.+)$/i);
        const rawC = m[1].trim().replace(/'/g, '"');
        const quoted = (rawC.startsWith('"') && rawC.endsWith('"')) ? rawC : JSON.stringify(rawC);
        return { kind: 'expr', expr: `set_color(${quoted})`, line: lineNo };
      }
      if (/^emit\s+(.+)$/i.test(s)) {
        const m = s.match(/^emit\s+(.+)$/i);
        const arg = m[1].trim();
        return { kind: 'expr', expr: /^["']/.test(arg) ? `emit(${arg})` : `emit(${JSON.stringify(arg)})`, line: lineNo };
      }
      if (/^spawn\s+(.+)$/i.test(s)) {
        const ms = s.match(/^spawn\s+["']?([^"']+?)["']?(?:\s+named\s+["']?([^"']+?)["']?)?$/i);
        if (ms) return { kind: 'expr', expr: `spawn_node(${JSON.stringify(ms[1].trim())}, ${JSON.stringify((ms[2] || ms[1]).trim())})`, line: lineNo };
      }
      if (/^wait\s+(.+?)(?:\s+seconds?)?$/i.test(s)) {
        const mw = s.match(/^wait\s+(.+?)(?:\s+seconds?)?$/i);
        return { kind: 'wait', seconds: mw[1].trim(), line: lineNo };
      }
      {
        const mConst = s.match(/^const\s+([A-Za-z_]\w*)\s*=\s*(.+)$/);
        if (mConst) return { kind: 'const', varName: mConst[1], expr: mConst[2].trim(), line: lineNo };
        const mVar = s.match(/^(?:var|local)\s+([A-Za-z_]\w*)\s*=\s*(.+)$/);
        if (mVar) return { kind: 'decl', varName: mVar[1], expr: mVar[2].trim(), line: lineNo };
        const mMem = s.match(/^(?:remember|let)\s+([A-Za-z_]\w*)\s*=\s*(.+)$/i);
        if (mMem) return { kind: 'set', varName: mMem[1], expr: mMem[2].trim(), line: lineNo };
        const mChg = s.match(/^(change|increase|decrease)\s+([A-Za-z_]\w*)\s+by\s+(.+)$/i);
        if (mChg) {
          const op = mChg[1].toLowerCase() === 'decrease' ? '-' : '+';
          return { kind: 'set', varName: mChg[2], expr: `(${mChg[2]}) ${op} (${mChg[3].trim()})`, line: lineNo };
        }
      }
      if (/^([A-Za-z_]\w*)\s*(\+=|-=|\*=|\/=)\s*(.+)$/.test(s)) {
        const mc = s.match(/^([A-Za-z_]\w*)\s*(\+=|-=|\*=|\/=)\s*(.+)$/);
        return { kind: 'set', varName: mc[1], expr: `(${mc[1]}) ${mc[2][0]} (${mc[3].trim()})`, line: lineNo };
      }

      // ---- Classic set / print / return / assign / expr ----
      if (/^print\s+(?!\()(.+)$/.test(s)) {
        const mp = s.match(/^print\s+(.+)$/);
        return { kind: 'expr', expr: 'print(' + mp[1].trim() + ')', line: lineNo };
      }
      if (s.startsWith('set ')) {
        const m = s.match(/^set\s+([A-Za-z_]\w*)\s*(?:=\s*)?(.+)$/);
        if (!m) { errors.push({ line: lineNo, col: 1, severity: 'error', message: 'Expected: set <name> = <expr>' }); return null; }
        return { kind: 'set', varName: m[1], expr: m[2].trim(), line: lineNo };
      }
      if (s === 'return' || s.startsWith('return ')) {
        return { kind: 'return', expr: s.slice(6).trim() || 'null', line: lineNo };
      }
      if (/^[A-Za-z_]\w*\s*=[^=]/.test(s)) {
        const eq = s.indexOf('=');
        return { kind: 'set', varName: s.slice(0, eq).trim(), expr: s.slice(eq + 1).trim(), line: lineNo };
      }
      return { kind: 'expr', expr: s, line: lineNo };
    }
    function findComment(s) {
      let inStr = null;
      for (let i = 0; i < s.length; i++) {
        const c = s[i];
        if (inStr) { if (c === '\\') { i++; continue; } if (c === inStr) inStr = null; }
        else {
          if (c === '"' || c === "'") inStr = c;
          else if (c === '#') return i;
          else if (c === '/' && s[i + 1] === '/') return i;
        }
      }
      return -1;
    }

    const tokens = [];
    for (let i = 0; i < lines.length; i++) {
      const t = parseLine(lines[i], i + 1);
      if (t) tokens.push(t);
    }

    function parseBlock(idx, stopOnElse, stopOnFunc) {
      const body = [];
      while (idx < tokens.length) {
        const t = tokens[idx];
        if (t.kind === 'end') return { body, next: idx + 1, term: 'end' };
        if (stopOnElse && (t.kind === 'else' || t.kind === 'elif' || t.kind === 'catch')) return { body, next: idx, term: t.kind };
        if (stopOnFunc && t.kind === 'func') return { body, next: idx, term: 'func' };
        if (t.kind === 'func') {
          errors.push({ line: t.line, col: 1, severity: 'error', message: 'Nested function definitions are not supported' });
          idx++;
        } else if (t.kind === 'if') {
          depth++;
          const branches = [];
          let res = parseBlock(idx + 1, true, false);
          branches.push({ cond: t.cond, body: res.body, line: t.line });
          idx = res.next;
          while (res.term === 'elif') {
            const et = tokens[idx];
            res = parseBlock(idx + 1, true, false);
            branches.push({ cond: et.cond, body: res.body, line: et.line });
            idx = res.next;
          }
          let elseBody = [];
          if (res.term === 'else') {
            res = parseBlock(idx + 1, false, false);
            elseBody = res.body;
            idx = res.next;
          }
          if (res.term !== 'end') errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unclosed if block (missing end)' });
          depth--;
          body.push({ kind: 'if', branches, elseBody, line: t.line });
        } else if (t.kind === 'try') {
          depth++;
          const res = parseBlock(idx + 1, true, false);
          const tryBody = res.body;
          idx = res.next;
          let errVar = 'err', catchBody = [];
          if (res.term === 'catch') {
            const ct = tokens[idx];
            errVar = ct.errVar || 'err';
            const cr = parseBlock(idx + 1, false, false);
            catchBody = cr.body;
            idx = cr.next;
            if (cr.term !== 'end') errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unclosed try/catch block (missing end)' });
          } else {
            errors.push({ line: t.line, col: 1, severity: 'error', message: 'try block requires a matching catch ... end' });
          }
          depth--;
          body.push({ kind: 'try', tryBody, errVar, catchBody, line: t.line });
        } else if (t.kind === 'while') {
          depth++;
          const res = parseBlock(idx + 1, false, false);
          if (res.term !== 'end') errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unclosed while block (missing end)' });
          depth--;
          body.push({ kind: 'while', cond: t.cond, body: res.body, line: t.line });
          idx = res.next;
        } else if (t.kind === 'repeat') {
          depth++;
          const res = parseBlock(idx + 1, false, false);
          if (res.term !== 'end') errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unclosed repeat block (missing end)' });
          depth--;
          body.push({ kind: 'repeat', count: t.count, body: res.body, line: t.line });
          idx = res.next;
        } else if (t.kind === 'for_in') {
          depth++;
          const res = parseBlock(idx + 1, false, false);
          if (res.term !== 'end') errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unclosed for..in block (missing end)' });
          depth--;
          body.push({ kind: 'for_in', varName: t.varName, iter: t.iter, body: res.body, line: t.line });
          idx = res.next;
        } else if (t.kind === 'for') {
          depth++;
          const res = parseBlock(idx + 1, false, false);
          if (res.term !== 'end') errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unclosed for block (missing end)' });
          depth--;
          body.push({ kind: 'for', varName: t.varName, from: t.from, to: t.to, body: res.body, line: t.line });
          idx = res.next;
        } else if (t.kind === 'else' || t.kind === 'elif' || t.kind === 'catch') {
          errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unexpected ' + t.kind + ' without matching block' });
          idx++;
        } else {
          body.push(t);
          idx++;
        }
      }
      return { body, next: idx, term: 'eof' };
    }

    const warnings = [];
    let i = 0;
    while (i < tokens.length) {
      const t = tokens[i];
      if (t.kind === 'func') {
        if (FM_RESERVED_WORDS.has(t.name)) {
          errors.push({ line: t.line, col: 1, severity: 'error', message: `Cannot use reserved keyword "${t.name}" as function name` });
        }
        if (Object.prototype.hasOwnProperty.call(functions, t.name)) {
          errors.push({ line: t.line, col: 1, severity: 'error', message: `Duplicate function definition "${t.name}"` });
        }
        const seenParams = new Set();
        for (const p of t.params) {
          if (FM_RESERVED_WORDS.has(p)) errors.push({ line: t.line, col: 1, severity: 'error', message: `Reserved keyword "${p}" cannot be a parameter name` });
          if (seenParams.has(p)) errors.push({ line: t.line, col: 1, severity: 'error', message: `Duplicate parameter "${p}" in function "${t.name}"` });
          seenParams.add(p);
        }
        const res = parseBlock(i + 1, false, false);
        if (res.term !== 'end') errors.push({ line: t.line, col: 1, severity: 'error', message: 'Unclosed block "' + t.name + '" (missing end)' });
        functions[t.name] = { params: t.params, body: res.body, line: t.line };
        i = res.next;
      } else {
        const res = parseBlock(i, false, true);
        if (res.body.length) topLevel.push(...res.body);
        if (res.term === 'end') errors.push({ line: tokens[res.next - 1].line, col: 1, severity: 'error', message: 'Unexpected end' });
        i = res.next;
      }
    }

    // ---- Static Syntax, Balance, Scope, Const, Loop & Typo Rules ----
    const globalsDeclared = new Map(); // name -> { line, isConst, used }
    const constNames = new Set();
    const funcNames = new Set(Object.keys(functions));
    const allKnown = new Set([...Object.keys(SCRIPT_MATH_BUILTINS), ...FM_KNOWN_NATIVES, ...funcNames, 'true', 'false', 'null', 'none', 'Math', 'JSON']);

    function checkDelimitersAndStrings(expr, line) {
      const s = String(expr || '');
      const stack = [];
      let inStr = null;
      for (let k = 0; k < s.length; k++) {
        const c = s[k];
        if (inStr) {
          if (c === '\\') { k++; continue; }
          if (c === inStr) inStr = null;
          continue;
        }
        if (c === '"' || c === "'") { inStr = c; continue; }
        if (c === '(' || c === '[' || c === '{') stack.push({ c, col: k + 1 });
        else if (c === ')' || c === ']' || c === '}') {
          const expected = c === ')' ? '(' : c === ']' ? '[' : '{';
          const top = stack.pop();
          if (!top || top.c !== expected) {
            errors.push({ line, col: k + 1, severity: 'error', message: `Unmatched closing "${c}"` });
            return false;
          }
        }
      }
      if (inStr) {
        errors.push({ line, col: s.length, severity: 'error', message: `Unclosed string literal (${inStr})` });
        return false;
      }
      if (stack.length) {
        const un = stack[stack.length - 1];
        errors.push({ line, col: un.col, severity: 'error', message: `Unclosed "${un.c}"` });
        return false;
      }
      return true;
    }

    function stripStrings(expr) {
      return String(expr || '').replace(/"([^"\\]|\\.)*"|'([^'\\]|\\.)*'/g, '""');
    }

    function checkExpr(expr, line, scopeSet, isCond) {
      if (!checkDelimitersAndStrings(expr, line)) return;
      const clean = stripStrings(expr);
      if (isCond && /(^|[^=!<>])=([^=]|$)/.test(clean)) {
        errors.push({ line, col: 1, severity: 'error', message: 'Use "==" or "is" to compare values inside an if/while condition (not "=")' });
      }
      if (/\/\s*0(?![0-9.])/.test(clean)) {
        warnings.push({ line, col: 1, severity: 'warning', message: 'Division by zero detected' });
      }
      try {
        const js = toJsExpr(expr);
        // eslint-disable-next-line no-new-func
        new Function('__env', 'with (__env) { return (' + js + '); }');
      } catch (e) {
        errors.push({ line, col: 1, severity: 'error', message: 'Syntax error: ' + e.message });
        return;
      }
      // Check unknown function calls & arity for user functions
      const callRe = /(?<![.\w])([A-Za-z_]\w*)\s*\(([^()]*)\)/g;
      let cm;
      while ((cm = callRe.exec(clean))) {
        const name = cm[1];
        if (FM_RESERVED_WORDS.has(name)) continue;
        if (functions[name]) {
          const argList = cm[2].trim();
          const argCount = argList ? argList.split(',').length : 0;
          const want = functions[name].params.length;
          if (argCount !== want) {
            warnings.push({ line, col: cm.index + 1, severity: 'warning', message: `Function "${name}" expects ${want} arg(s), got ${argCount}` });
          }
        } else if (!SCRIPT_MATH_BUILTINS[name] && !FM_KNOWN_NATIVES.has(name)) {
          const hint = fmSuggestName(name, allKnown);
          warnings.push({
            line, col: cm.index + 1, severity: 'warning',
            message: `Unknown function "${name}()"${hint ? ` — did you mean "${hint}()"?` : ''}`,
          });
        }
      }
      // Check unknown identifiers
      const idRe = /(?<![.\w])([A-Za-z_]\w*)\b(?!\s*[:(])/g;
      let im;
      while ((im = idRe.exec(clean))) {
        const name = im[1];
        if (FM_RESERVED_WORDS.has(name)) continue;
        if (globalsDeclared.has(name)) { globalsDeclared.get(name).used = true; continue; }
        if (scopeSet.has(name) || allKnown.has(name)) continue;
        const hint = fmSuggestName(name, [...globalsDeclared.keys(), ...scopeSet, ...allKnown]);
        warnings.push({
          line, col: im.index + 1, severity: 'warning',
          message: `Undeclared variable "${name}"${hint ? ` — did you mean "${hint}"?` : ''}`,
        });
      }
    }

    function walk(stmts, inFunc, inLoop, scopeSet) {
      let terminated = false;
      for (const s of stmts) {
        if (terminated) {
          warnings.push({ line: s.line, col: 1, severity: 'warning', message: 'Unreachable code after return/break/continue' });
          terminated = false;
        }
        if (s.kind === 'const' || s.kind === 'decl' || s.kind === 'set') {
          if (FM_RESERVED_WORDS.has(s.varName)) {
            errors.push({ line: s.line, col: 1, severity: 'error', message: `Cannot use reserved keyword "${s.varName}" as variable name` });
          }
          checkExpr(s.expr, s.line, scopeSet, false);
          if (s.kind === 'const') {
            if (constNames.has(s.varName) || (inFunc && scopeSet.has(s.varName))) {
              errors.push({ line: s.line, col: 1, severity: 'error', message: `Constant "${s.varName}" is already declared` });
            }
            constNames.add(s.varName);
            globalsDeclared.set(s.varName, { line: s.line, isConst: true, used: false });
          } else if (s.kind === 'set' && constNames.has(s.varName)) {
            errors.push({ line: s.line, col: 1, severity: 'error', message: `Cannot reassign constant "${s.varName}"` });
          } else {
            if (inFunc) scopeSet.add(s.varName);
            else if (!globalsDeclared.has(s.varName)) globalsDeclared.set(s.varName, { line: s.line, isConst: false, used: false });
          }
        } else if (s.kind === 'expr') {
          checkExpr(s.expr, s.line, scopeSet, false);
        } else if (s.kind === 'wait') {
          checkExpr(s.seconds, s.line, scopeSet, false);
        } else if (s.kind === 'return') {
          if (!inFunc) errors.push({ line: s.line, col: 1, severity: 'error', message: '"return" can only be used inside a function' });
          checkExpr(s.expr, s.line, scopeSet, false);
          terminated = true;
        } else if (s.kind === 'break' || s.kind === 'continue') {
          if (!inLoop) errors.push({ line: s.line, col: 1, severity: 'error', message: `"${s.kind}" can only be used inside a loop` });
          terminated = true;
        } else if (s.kind === 'repeat') {
          checkExpr(s.count, s.line, scopeSet, false);
          walk(s.body, inFunc, true, new Set(scopeSet));
        } else if (s.kind === 'if') {
          s.branches.forEach((b) => { checkExpr(b.cond, b.line || s.line, scopeSet, true); walk(b.body, inFunc, inLoop, new Set(scopeSet)); });
          walk(s.elseBody, inFunc, inLoop, new Set(scopeSet));
        } else if (s.kind === 'try') {
          walk(s.tryBody, inFunc, inLoop, new Set(scopeSet));
          const cs = new Set(scopeSet);
          cs.add(s.errVar);
          walk(s.catchBody, inFunc, inLoop, cs);
        } else if (s.kind === 'while') {
          checkExpr(s.cond, s.line, scopeSet, true);
          walk(s.body, inFunc, true, new Set(scopeSet));
        } else if (s.kind === 'for_in') {
          checkExpr(s.iter, s.line, scopeSet, false);
          const ls = new Set(scopeSet);
          ls.add(s.varName);
          walk(s.body, inFunc, true, ls);
        } else if (s.kind === 'for') {
          checkExpr(s.from, s.line, scopeSet, false);
          checkExpr(s.to, s.line, scopeSet, false);
          const ls = new Set(scopeSet);
          ls.add(s.varName);
          walk(s.body, inFunc, true, ls);
        }
      }
    }

    walk(topLevel, false, false, new Set());
    Object.values(functions).forEach((fn) => walk(fn.body, true, false, new Set(fn.params)));
    for (const [name, info] of globalsDeclared.entries()) {
      if (!info.used) warnings.push({ line: info.line, col: 1, severity: 'warning', message: `Variable "${name}" is declared but never used` });
    }

    return {
      ok: true,
      errors,
      warnings,
      functions: Object.keys(functions),
      compiled: errors.length === 0,
      ast: { topLevel, functions, keyEvents, timerEvents, collideEvents, constNames: Array.from(constNames) },
    };
  }

  function toJsExpr(expr) {
    // Rewrite plain-English operators & `none` outside string literals only
    const parts = [];
    const s = String(expr || '');
    let i = 0;
    while (i < s.length) {
      const c = s[i];
      if (c === '"' || c === "'") {
        let j = i + 1;
        while (j < s.length) {
          if (s[j] === '\\') { j += 2; continue; }
          if (s[j] === c) { j++; break; }
          j++;
        }
        parts.push({ str: true, text: s.slice(i, j) });
        i = j;
      } else {
        let j = i;
        while (j < s.length && s[j] !== '"' && s[j] !== "'") j++;
        let seg = s.slice(i, j);
        seg = seg
          .replace(/\bis\s+greater\s+than\s+or\s+equal\s+to\b/gi, '>=')
          .replace(/\bis\s+less\s+than\s+or\s+equal\s+to\b/gi, '<=')
          .replace(/\bis\s+not\s+equal\s+to\b/gi, '!=')
          .replace(/\bis\s+equal\s+to\b/gi, '==')
          .replace(/\bis\s+greater\s+than\b/gi, '>')
          .replace(/\bis\s+less\s+than\b/gi, '<')
          .replace(/\bis\s+at\s+least\b/gi, '>=')
          .replace(/\bis\s+at\s+most\b/gi, '<=')
          .replace(/\bis\s+above\b/gi, '>')
          .replace(/\bis\s+below\b/gi, '<')
          .replace(/\bis\s+over\b/gi, '>')
          .replace(/\bis\s+under\b/gi, '<')
          .replace(/\bis\s+not\b/gi, '!=')
          .replace(/\bequals\b/gi, '==')
          .replace(/\bis\b/gi, '==')
          .replace(/\band\b/gi, '&&')
          .replace(/\bor\b/gi, '||')
          .replace(/\bnot\b/gi, '!')
          .replace(/\bnone\b/gi, 'null')
          .replace(/\btrue\b/gi, 'true')
          .replace(/\bfalse\b/gi, 'false');
        parts.push({ str: false, text: seg });
        i = j;
      }
    }
    return parts.map((p) => p.text).join('');
  }

  function runAst(ast, funcName, args, vars, natives, debugHooks) {
    const constSet = new Set(ast.constNames || []);
    const callStack = funcName ? [funcName] : ['<top>'];
    const userFns = {};
    for (const [k, f] of Object.entries(ast.functions || {})) {
      userFns[k] = (...fnArgs) => {
        callStack.push(k);
        const fnLocals = {};
        f.params.forEach((p, idx) => { fnLocals[p] = fnArgs[idx]; });
        try {
          const r = exec(f.body, fnLocals);
          return (r && r.sig === 'return') ? r.value : null;
        } finally {
          callStack.pop();
        }
      };
    }

    const evalExpr = (expr, locals, line) => {
      const env = Object.assign(Object.create(null), SCRIPT_MATH_BUILTINS, userFns, natives, vars, locals);
      try {
        // eslint-disable-next-line no-new-func
        const fn = new Function('__env', 'with (__env) { return (' + toJsExpr(expr) + '); }');
        return fn(env);
      } catch (e) {
        const err = new Error(`line ${line || '?'}: ${e.message} (in ${callStack[callStack.length - 1]})`);
        err.line = line || 1;
        err.stackNames = callStack.slice();
        throw err;
      }
    };

    const exec = (stmts, locals) => {
      for (let idx = 0; idx < stmts.length; idx++) {
        const s = stmts[idx];
        if (debugHooks && debugHooks.onStep) {
          debugHooks.onStep({ line: s.line, fn: callStack[callStack.length - 1], stack: callStack.slice(), locals: Object.assign({}, locals), globals: Object.assign({}, vars) });
          if (debugHooks.aborted) return { sig: 'abort' };
        }
        if (s.kind === 'const') {
          if (constSet.has(s.varName) && Object.prototype.hasOwnProperty.call(vars, s.varName)) {
            const err = new Error(`line ${s.line}: Cannot reassign constant "${s.varName}"`);
            err.line = s.line; throw err;
          }
          vars[s.varName] = evalExpr(s.expr, locals, s.line);
        } else if (s.kind === 'decl') {
          const val = evalExpr(s.expr, locals, s.line);
          if (callStack.length > 1) locals[s.varName] = val;
          else vars[s.varName] = val;
        } else if (s.kind === 'set') {
          if (constSet.has(s.varName)) {
            const err = new Error(`line ${s.line}: Cannot reassign constant "${s.varName}"`);
            err.line = s.line; throw err;
          }
          const val = evalExpr(s.expr, locals, s.line);
          if (Object.prototype.hasOwnProperty.call(locals, s.varName)) locals[s.varName] = val;
          else vars[s.varName] = val;
        } else if (s.kind === 'expr') {
          evalExpr(s.expr, locals, s.line);
        } else if (s.kind === 'wait') {
          const sec = Math.max(0, Number(evalExpr(s.seconds, locals, s.line)) || 0);
          const rest = stmts.slice(idx + 1);
          if (natives && typeof natives._scheduleWait === 'function' && rest.length) {
            natives._scheduleWait(sec, () => exec(rest, Object.assign({}, locals)));
          }
          return null;
        } else if (s.kind === 'return') {
          return { sig: 'return', value: evalExpr(s.expr, locals, s.line) };
        } else if (s.kind === 'break') {
          return { sig: 'break' };
        } else if (s.kind === 'continue') {
          return { sig: 'continue' };
        } else if (s.kind === 'try') {
          try {
            const r = exec(s.tryBody, locals);
            if (r && r.sig) return r;
          } catch (e) {
            locals[s.errVar] = e.message || String(e);
            const r = exec(s.catchBody, locals);
            if (r && r.sig) return r;
          }
        } else if (s.kind === 'if') {
          let hit = false;
          for (const b of s.branches) {
            if (evalExpr(b.cond, locals, b.line || s.line)) {
              const r = exec(b.body, locals);
              if (r && r.sig) return r;
              hit = true;
              break;
            }
          }
          if (!hit && s.elseBody.length) {
            const r = exec(s.elseBody, locals);
            if (r && r.sig) return r;
          }
        } else if (s.kind === 'while') {
          let guard = 0;
          while (evalExpr(s.cond, locals, s.line) && guard++ < 500) {
            const r = exec(s.body, locals);
            if (r && r.sig === 'break') break;
            if (r && (r.sig === 'return' || r.sig === 'abort')) return r;
          }
        } else if (s.kind === 'repeat') {
          const count = Math.max(0, Math.min(1000, Math.floor(Number(evalExpr(s.count, locals, s.line)) || 0)));
          for (let k = 0; k < count; k++) {
            const r = exec(s.body, locals);
            if (r && r.sig === 'break') break;
            if (r && (r.sig === 'return' || r.sig === 'abort')) return r;
          }
        } else if (s.kind === 'for_in') {
          const col = evalExpr(s.iter, locals, s.line);
          if (Array.isArray(col) || typeof col === 'string') {
            for (let k = 0; k < col.length && k < 1000; k++) {
              locals[s.varName] = col[k];
              const r = exec(s.body, locals);
              if (r && r.sig === 'break') break;
              if (r && (r.sig === 'return' || r.sig === 'abort')) return r;
            }
          }
        } else if (s.kind === 'for') {
          const a = Number(evalExpr(s.from, locals, s.line));
          const b = Number(evalExpr(s.to, locals, s.line));
          for (let i = a, g = 0; i <= b && g < 1000; i++, g++) {
            locals[s.varName] = i;
            const r = exec(s.body, locals);
            if (r && r.sig === 'break') break;
            if (r && (r.sig === 'return' || r.sig === 'abort')) return r;
          }
        }
      }
      return null;
    };
    if (!funcName) {
      const r = exec(ast.topLevel, {});
      return (r && r.sig === 'return') ? r.value : null;
    }
    const fn = ast.functions[funcName];
    if (!fn) return null;
    const locals = {};
    fn.params.forEach((p, idx) => { locals[p] = args[idx]; });
    const r = exec(fn.body, locals);
    return (r && r.sig === 'return') ? r.value : null;
  }

  // Record a debug trace (breakpoints + step snapshots + live outputs + runtime errors)
  function createDebugSession(source, breakpoints) {
    const comp = compileScript(source);
    if (!comp.compiled) {
      return { ok: false, errors: comp.errors, warnings: comp.warnings, trace: [], output: [], runtimeError: null };
    }
    const bpSet = new Set(Array.isArray(breakpoints) ? breakpoints : []);
    const trace = [];
    const output = [];
    const vars = {};
    let steps = 0;
    const hooks = {
      aborted: false,
      onStep(snap) {
        if (++steps > 800) { hooks.aborted = true; return; }
        trace.push({ ...snap, hitBP: bpSet.has(snap.line) });
      },
    };
    const natives = {
      print: (...a) => { output.push(a.map((v) => (v !== null && typeof v === 'object') ? JSON.stringify(v) : String(v)).join(' ')); },
      translate: (x, y, z) => { output.push(`[move_by ${x}, ${y}, ${z}]`); },
      move_to: (x, y, z) => { output.push(`[move_to ${x}, ${y}, ${z}]`); },
      rotate: (x, y, z) => { output.push(`[rotate ${x}, ${y}, ${z}]`); },
      scale_to: (x, y, z) => { output.push(`[scale_to ${x}, ${y}, ${z}]`); },
      set_velocity: (x, y, z) => { output.push(`[velocity ${x}, ${y}, ${z}]`); },
      impulse: (x, y, z) => { output.push(`[impulse ${x}, ${y}, ${z}]`); },
      set_color: (c) => { output.push(`[color ${c}]`); },
      hide: () => { output.push('[hide]'); },
      show: () => { output.push('[show]'); },
      destroy: () => { output.push('[destroy]'); },
      spawn_node: (t, n) => { output.push(`[spawn ${t} "${n}"]`); },
      emit: (s) => { output.push(`[emit ${s}]`); },
      pos_x: () => 0, pos_y: () => 0, pos_z: () => 0, time: () => 0, key: () => 0,
      _scheduleWait: (sec, fn) => { output.push(`[wait ${sec}s]`); try { fn(); } catch (_) {} },
    };
    let runtimeError = null;
    try {
      runAst(comp.ast, null, [], vars, natives, hooks);
      if (comp.ast.functions.ready && !hooks.aborted) {
        runAst(comp.ast, 'ready', [], vars, natives, hooks);
      }
    } catch (e) {
      runtimeError = { line: e.line || 1, message: e.message, stack: e.stackNames || [] };
    }
    return {
      ok: !runtimeError,
      errors: comp.errors,
      warnings: comp.warnings,
      trace,
      output,
      vars,
      runtimeError,
    };
  }

  // ---------------------------------------------------------------- Key map
  const KEY_NAMES = {
    32: 'space', 37: 'left', 38: 'up', 39: 'right', 40: 'down',
  };
  for (let i = 0; i < 26; i++) KEY_NAMES[65 + i] = String.fromCharCode(97 + i);

  // ---------------------------------------------------------------- Editor factory
  function create() {
    let stateVer = 1;
    let projectName = 'FM Project';
    let settings = defaultSettings();
    let files = new Map();       // path -> { dir, bytes: Uint8Array|null, text: string|null, type, assetId }
    let nextAssetId = 1;
    let nextNodeId = 1;
    let nodes = [];              // flat ordered list with parent id
    let selection = 0;
    let selectedFile = '';
    let scenePath = '';
    let dirty = false;

    let mode = '3d';
    let tool = 'move';
    let localSpace = false;
    let snapEnabled = false;
    let snapTranslate = 0.5;
    let snapRotate = 15;
    let snapScale = 0.25;
    let showGrid = true;

    let playState = 'stopped';   // stopped | playing | paused
    let runTime = 0;
    let savedPlayScene = null;
    let runtimeBodies = new Map(); // nodeId -> { body, isStatic, isCharacter, grounded, spawnPos, pos, rot, vel, angVel, sleeping }
    let scriptVMs = new Map();     // nodeId -> { ast, vars }
    let activeKeys = new Set();
    let playScore = 0;
    let playerGrounded = false;
    let goalIdx = 0;
    let gameEvents = [];
    let lastBumpAt = -1;
    let runtimeCrateSeq = 1;
    const GOAL_SPOTS = [
      [-3.2, 1.72, -2.0],
      [3.6, 1.15, 2.4],
      [0.2, 1.15, -4.6],
      [-4.2, 1.15, 3.0],
    ];
    function pushGameEvent(ev) {
      gameEvents.push(ev);
      if (gameEvents.length > 64) gameEvents.shift();
    }

    // Pluggable physics adapter (set from vendor-bundle via window.FMPhysics)
    let physicsAdapter = null;
    let physicsAdapterFactory = null;
    let physicsBackendActive = 'fm-ref';
    let physicsStatusNote = 'FM Reference solver';

    // Camera (orbit around target)
    let camYaw = 0.65;
    let camPitch = 0.42;
    let camDist = 9.5;
    let camTarget = [0, 0.8, 0];
    let camOrtho = false;
    let cam2dOffset = [0, 0];
    let cam2dZoom = 1;
    let vpW = 1280, vpH = 720;
    let lastView = m4id(), lastProj = m4id(), lastViewProj = m4id(), lastEye = [0, 4, 8];

    // Pointer drag state
    let drag = null;

    // Dock layout
    let layout = defaultPanels();
    let docks = defaultDocks();

    // History
    let undoStack = [];
    let redoStack = [];

    // Logs & profiler
    let logBuf = [];
    let fps = 60;
    let fpsAccum = 0;
    let fpsFrames = 0;
    let lastPhysicsStepMs = 0;
    let lastScriptMs = 0;

    // Environment, Global Illumination & Layered PBR Material Maker state
    const H = global.FMEnvMatHelpers;
    let env = H ? H.createDefaultEnvironment('studio') : { skyEnabled: false, skyPreset: 'studio', zenithColor: [0.14, 0.17, 0.23], horizonColor: [0.22, 0.26, 0.34], groundColor: [0.09, 0.10, 0.13], sunColor: [1, 0.96, 0.9], sunElevation: 38, sunAzimuth: 140, sunEnergy: 1.5, rayleigh: 1.2, mie: 0.004, mieG: 0.78, cloudsEnabled: false, cloudCoverage: 0.35, cloudDensity: 0.7, cloudSpeed: 0.2, weatherType: 'clear', weatherIntensity: 0, giMode: 'ibl', giBounces: 2, giIntensity: 1.0, ptSamplesPerPixel: 8, ptDenoiser: true, ptTemporalReuse: true, tonemap: 'aces', exposure: 1.08, bloomIntensity: 0.22, bloomThreshold: 0.85, fogDensity: 0, fogColor: [0.15, 0.18, 0.24], ssaoEnabled: true, vignette: 0.1 };
    let giSummary = H ? H.evaluateGIKernel(env) : { mode: 'ibl', bounces: 2, directEnergy: 1.5, bounceGain: 1.55, totalIndirectEnergy: 0.69, skyFill: [0.2, 0.25, 0.35], groundFill: [0.1, 0.1, 0.12] };
    function buildStarterMaterials() {
      if (!H) return [];
      const mossy = H.createMaterial('mossy_brick', 'mat_2', 'Mossy Brick');
      mossy.uvScale = 2.6;
      mossy.normalStrength = 1.25;
      mossy.layers = [
        { id: 'l1', name: 'Kiln Brick Base', enabled: true, pattern: 'brick', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 3.2, maskThreshold: 0.4, maskSoftness: 0.25, color: [0.54, 0.27, 0.20], roughness: 0.78, metallic: 0.0, height: 0.72, ao: 0.92 },
        { id: 'l2', name: 'Mortar & Dirt', enabled: true, pattern: 'fbm', blendMode: 'multiply', maskType: 'cavity_dirt', opacity: 0.65, scale: 5.0, maskThreshold: 0.45, maskSoftness: 0.22, color: [0.32, 0.30, 0.28], roughness: 0.92, metallic: 0.0, height: 0.28, ao: 0.68 },
        { id: 'l3', name: 'Edge Moss', enabled: true, pattern: 'worley', blendMode: 'height_blend', maskType: 'slope', opacity: 0.38, scale: 4.2, maskThreshold: 0.56, maskSoftness: 0.22, color: [0.18, 0.33, 0.15], roughness: 0.88, metallic: 0.0, height: 0.52, ao: 0.85 },
      ];
      const steel = H.createMaterial('brushed_steel', 'mat_3', 'Brushed Steel');
      steel.uvScale = 2.4;
      const slate = H.createMaterial('volcanic_rock', 'mat_5', 'Arena Basalt');
      slate.emissive = [0, 0, 0];
      slate.emissiveEnergy = 0.0;
      slate.uvScale = 4.0;
      slate.normalStrength = 0.85;
      slate.layers = [
        { id: 's1', name: 'Basalt Tile', enabled: true, pattern: 'checker', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 2.0, maskThreshold: 0.5, maskSoftness: 0.08, color: [0.22, 0.26, 0.32], roughness: 0.68, metallic: 0.08, height: 0.55, ao: 0.92 },
        { id: 's2', name: 'Stone Grain', enabled: true, pattern: 'fbm', blendMode: 'overlay', maskType: 'noise', opacity: 0.42, scale: 6.0, maskThreshold: 0.45, maskSoftness: 0.25, color: [0.14, 0.17, 0.22], roughness: 0.82, metallic: 0.04, height: 0.45, ao: 0.80 },
      ];
      const beacon = H.createMaterial('clean_pbr', 'mat_7', 'Beacon Gold');
      beacon.emissive = [1.0, 0.72, 0.14];
      beacon.emissiveEnergy = 2.1;
      beacon.normalStrength = 0.25;
      beacon.layers = [
        { id: 'g1', name: 'Amber Gold', enabled: true, pattern: 'solid', blendMode: 'normal', maskType: 'none', opacity: 1.0, scale: 1.0, maskThreshold: 0.4, maskSoftness: 0.2, color: [1.0, 0.80, 0.22], roughness: 0.18, metallic: 0.85, height: 0.5, ao: 1.0 },
      ];
      return [
        H.createMaterial('clean_pbr', 'mat_1', 'Standard PBR'),
        mossy,
        steel,
        H.createMaterial('aged_wood', 'mat_4', 'Aged Timber'),
        slate,
        H.createMaterial('painted_metal', 'mat_6', 'Weathered Paint'),
        beacon,
      ];
    }
    let materials = buildStarterMaterials();
    let activeMaterialId = materials[0] ? materials[0].id : 'mat_1';

    // Animation clips
    let animClips = [
      {
        name: 'IdleBounce',
        length: 2.0,
        loop: true,
        tracks: [],
      },
    ];
    let animPreview = { playing: false, clipIndex: 0, time: 0 };

    // Cached render stream buffers
    let streamBuf = new Uint32Array(4096);
    let streamF = new Float32Array(streamBuf.buffer);
    let camBuf = new Float32Array(CAMERA_FLOATS);
    let drawBuf = new Float32Array(DRAW_STRIDE * 64);
    let lineBuf = new Float32Array(LINE_STRIDE * 2048);
    let overlayBuf = new Float32Array(LINE_STRIDE * 256);
    let lastDrawCount = 0, lastLineCount = 0, lastOverlayCount = 0, lastStreamWords = 0;

    // External render hooks for Three.js / Babylon.js
    const listeners = new Set();

    function defaultSettings() {
      return {
        'application/run/main_scene': '',
        'rendering/backend': 'three',
        'physics/3d/backend': 'jolt',
        'physics/3d/gravity': -9.81,
        'rendering/environment/default_clear_color': [0.11, 0.13, 0.17],
        'rendering/lights/default_energy': 1.35,
      };
    }

    function log(level, source, text) {
      logBuf.push({ level, source, text: String(text) });
      if (logBuf.length > 500) logBuf.shift();
    }
    function bump() { stateVer++; }

    function pushUndo(label) {
      undoStack.push({ label, nodes: clone(nodes), selection, dirty: true });
      if (undoStack.length > 60) undoStack.shift();
      redoStack = [];
      dirty = true;
    }
    function restoreHistory(entry) {
      nodes = clone(entry.nodes);
      selection = nodes.some((n) => n.id === entry.selection) ? entry.selection : (nodes[0]?.id || 0);
      dirty = true;
      bump();
    }

    function makeNode(type, name, parentId = 0, extra = {}) {
      const id = nextNodeId++;
      const n = {
        id,
        name: name || type,
        type,
        parent: parentId,
        visible: true,
        position: [0, 0, 0],
        rotation: [0, 0, 0],
        scale: [1, 1, 1],
        mesh: '',
        shape: '',
        gltfPath: '',
        color: [0.76, 0.80, 0.86],
        mass: 1.0,
        friction: 0.5,
        restitution: 0.35,
        fov: 60,
        zoom: 1.0,
        energy: 1.4,
        skyPreset: 'studio',
        sunElevation: 28,
        bloomIntensity: 0.25,
        exposure: 1.08,
        fogDensity: 0.0,
        waitTime: 1.0,
        oneShot: false,
        autostart: true,
        text: '',
        value: 0,
        health: 100,
        maxHealth: 100,
        materialId: '',
        script: '',
        groups: [],
        connections: [],
      };
      if (type === 'MeshInstance3D') { n.mesh = 'box'; n.color = [0.35, 0.62, 0.88]; }
      if (type === 'StaticBody3D') { n.mesh = 'plane'; n.scale = [12, 1, 12]; n.color = [0.24, 0.28, 0.34]; }
      if (type === 'RigidBody3D') { n.mesh = 'box'; n.position = [0, 3.2, 0]; n.color = [0.92, 0.54, 0.28]; }
      if (type === 'CharacterBody3D') { n.mesh = 'capsule'; n.position = [0, 1.0, 0]; n.color = [0.36, 0.72, 0.92]; }
      if (type === 'SoftBody3D') { n.mesh = 'sphere'; n.position = [0, 2.0, 0]; n.color = [0.76, 0.56, 0.94]; }
      if (type === 'VehicleBody3D') { n.mesh = 'box'; n.scale = [1.8, 0.9, 3.6]; n.position = [0, 0.7, 0]; n.color = [0.92, 0.42, 0.38]; }
      if (type === 'Terrain3D') { n.mesh = 'plane'; n.scale = [20, 1, 20]; n.color = [0.32, 0.50, 0.32]; }
      if (type === 'Water3D') { n.mesh = 'plane'; n.scale = [14, 1, 14]; n.position = [0, -0.2, 0]; n.color = [0.20, 0.58, 0.88]; }
      if (type === 'Decal') { n.mesh = 'quad'; n.color = [0.90, 0.78, 0.46]; }
      if (type === 'Area3D') { n.shape = 'box'; n.color = [0.28, 0.85, 0.95]; }
      if (type === 'CollisionShape3D') { n.shape = 'box'; n.color = [0.37, 0.88, 0.54]; }
      if (type === 'Camera3D') { n.position = [4.5, 3.2, 6.2]; n.rotation = [-20, 35, 0]; }
      if (type === 'DirectionalLight3D') { n.position = [4, 7, 4]; n.rotation = [-48, 38, 0]; n.color = [1.0, 0.96, 0.88]; n.energy = 1.65; }
      if (type === 'PointLight3D') { n.position = [0, 3, 0]; n.color = [1.0, 0.90, 0.65]; n.energy = 1.8; }
      if (type === 'SpotLight3D') { n.position = [0, 4, 2]; n.rotation = [-45, 0, 0]; n.color = [1.0, 0.95, 0.80]; n.energy = 2.0; }
      if (type === 'Sprite2D' || type === 'AnimatedSprite2D') { n.mesh = 'quad'; n.color = [0.42, 0.76, 0.96]; }
      if (type === 'StaticBody2D') { n.color = [0.45, 0.76, 0.60]; }
      if (type === 'RigidBody2D') { n.color = [0.92, 0.62, 0.36]; }
      if (type === 'CharacterBody2D') { n.color = [0.38, 0.78, 0.96]; }
      if (type === 'Area2D') { n.shape = 'rect'; n.color = [0.30, 0.88, 0.96]; }
      if (type === 'CollisionShape2D') { n.shape = 'rect'; n.color = [0.37, 0.88, 0.54]; }
      if (type === 'Camera2D') { n.zoom = 1.0; n.color = [0.80, 0.66, 0.96]; }
      if (type === 'PointLight2D' || type === 'DirectionalLight2D') { n.color = [1.0, 0.92, 0.65]; n.energy = 1.4; }
      if (type === 'Label' || type === 'Button' || type === 'CheckBox') { n.text = type; }
      if (type === 'LineEdit') { n.text = 'Type here…'; }
      if (type === 'HSlider' || type === 'HScrollBar') { n.value = 0.5; }
      if (type === 'Timer') { n.waitTime = 1.0; n.oneShot = false; n.autostart = true; }
      if (type === 'CombatNode') { n.health = 100; n.maxHealth = 100; }
      if (type === 'CSGBox3D') { n.mesh = 'box'; n.color = [0.46, 0.72, 0.90]; }
      if (type === 'CSGSphere3D') { n.mesh = 'sphere'; n.color = [0.46, 0.72, 0.90]; }
      if (type === 'CSGCylinder3D') { n.mesh = 'cylinder'; n.color = [0.46, 0.72, 0.90]; }
      if (type === 'MultiMeshInstance3D') { n.mesh = 'box'; n.color = [0.40, 0.70, 0.92]; }
      if (type === 'Label3D') { n.mesh = 'quad'; n.text = 'Label3D'; n.color = [0.95, 0.95, 0.95]; }
      if (type === 'AnimatableBody3D') { n.mesh = 'box'; n.color = [0.34, 0.74, 0.56]; }
      if (type === 'Cloth3D') { n.mesh = 'plane'; n.scale = [2, 1, 2]; n.color = [0.86, 0.56, 0.92]; }
      if (type === 'VehicleWheel3D') { n.mesh = 'cylinder'; n.scale = [0.6, 0.3, 0.6]; n.rotation = [0, 0, 90]; n.color = [0.22, 0.24, 0.28]; }
      if (type === 'Destructible3D') { n.mesh = 'box'; n.color = [0.92, 0.46, 0.32]; }
      if (type === 'AnimatableBody2D') { n.color = [0.34, 0.78, 0.58]; }
      if (type === 'RichTextLabel' || type === 'TextEdit') { n.text = type; }
      if (type === 'ProgressBar' || type === 'SpinBox' || type === 'VSlider' || type === 'VScrollBar') { n.value = 0.5; }
      if (type === 'TextureButton' || type === 'LinkButton' || type === 'MenuButton' || type === 'ColorPickerButton') { n.text = type; }
      if (type === 'StaticMesh3D' || type === 'CSGPolygon3D' || type === 'CSGMesh3D') { n.mesh = 'box'; n.color = [0.48, 0.72, 0.90]; }
      if (type === 'CSGTorus3D') { n.mesh = 'torus'; n.color = [0.48, 0.72, 0.90]; }
      if (type === 'InstancedFoliage3D' || type === 'PlanarReflection3D') { n.mesh = 'plane'; n.scale = [4, 1, 4]; n.color = type === 'PlanarReflection3D' ? [0.76, 0.84, 0.92] : [0.30, 0.58, 0.34]; }
      if (type === 'Sprite3D' || type === 'AnimatedSprite3D' || type === 'Billboard3D' || type === 'Portal3D' || type === 'SubViewport3D') { n.mesh = 'quad'; n.color = type === 'Portal3D' ? [0.42, 0.88, 0.96] : [0.85, 0.88, 0.94]; }
      if (type === 'FloatingTextUI' || type === 'RadioButton' || type === 'ToggleSwitch') { n.text = type; }
      if (type === 'CodeEdit') { n.text = '# script'; }
      if (type === 'HealthBarUI') { n.value = 0.8; }
      if (type === 'OmniLight3D') { n.position = [0, 3, 0]; n.color = [1.0, 0.90, 0.65]; n.energy = 1.8; }
      if (type === 'CubeMesh3D') { n.mesh = 'box'; n.color = [0.35, 0.62, 0.88]; }
      if (type === 'SphereMesh3D') { n.mesh = 'sphere'; n.color = [0.42, 0.72, 0.92]; }
      if (type === 'QuadSphereMesh3D') { n.mesh = 'quadsphere'; n.color = [0.42, 0.72, 0.92]; }
      if (type === 'CylinderMesh3D') { n.mesh = 'cylinder'; n.color = [0.45, 0.70, 0.86]; }
      if (type === 'ConeMesh3D') { n.mesh = 'cone'; n.color = [0.85, 0.56, 0.36]; }
      if (type === 'PyramidMesh3D' || type === 'PrismMesh3D') { n.mesh = 'pyramid'; n.color = [0.88, 0.72, 0.36]; }
      if (type === 'CapsuleMesh3D') { n.mesh = 'capsule'; n.color = [0.36, 0.72, 0.92]; }
      if (type === 'PlaneMesh3D') { n.mesh = 'plane'; n.scale = [4, 1, 4]; n.color = [0.30, 0.42, 0.54]; }
      if (type === 'TorusMesh3D') { n.mesh = 'torus'; n.color = [0.68, 0.52, 0.92]; }
      if (type === 'TubeTrailMesh3D') { n.mesh = 'cylinder'; n.color = [0.55, 0.85, 0.95]; }
      if (type === 'TextMesh3D' || type === 'DecalProjector3D') { n.mesh = 'quad'; n.color = [0.92, 0.86, 0.65]; }
      if (type === 'SoftBodyMesh3D') { n.mesh = 'sphere'; n.color = [0.76, 0.56, 0.94]; }
      if (type === 'CSGPrimitive3D' || type === 'ImporterMeshInstance3D') { n.mesh = 'box'; n.color = [0.52, 0.70, 0.88]; }
      if (type === 'VehicleWheelMesh3D') { n.mesh = 'cylinder'; n.scale = [0.6, 0.3, 0.6]; n.rotation = [0, 0, 90]; n.color = [0.22, 0.24, 0.28]; }
      if (type === 'Rectangle2D' || type === 'ColorRect2D' || type === 'GradientRect2D' || type === 'AnimatedTexture2D' || type === 'NinePatchSprite2D' || type === 'CanvasTextureNode' || type === 'Water2D' || type === 'Foliage2D') { n.mesh = 'quad'; n.color = type === 'Water2D' ? [0.20, 0.62, 0.92] : type === 'Foliage2D' ? [0.32, 0.74, 0.40] : [0.42, 0.76, 0.96]; }
      if (type === 'Triangle2D') { n.mesh = 'triangle'; n.color = [0.95, 0.62, 0.30]; }
      if (type === 'Circle2D') { n.mesh = 'circle'; n.color = [0.38, 0.82, 0.62]; }
      if (type === 'PolygonShape2D') { n.mesh = 'polygon'; n.color = [0.64, 0.54, 0.94]; }
      if (type === 'Star2D') { n.mesh = 'star'; n.color = [0.96, 0.80, 0.24]; }
      if (type === 'Diamond2D') { n.mesh = 'diamond'; n.color = [0.26, 0.86, 0.94]; }
      if (type === 'TextureProgressBar' || type === 'Slider2D') { n.value = 0.5; }
      if (type === 'KeybindButton' || type === 'BadgeWidget' || type === 'CharFXLabel' || type === 'SearchBar') { n.text = type; }
      Object.assign(n, extra);
      nodes.push(n);
      return n;
    }

    function orderedNodes() {
      const out = [];
      const childrenOf = new Map();
      for (const n of nodes) {
        const list = childrenOf.get(n.parent) || [];
        list.push(n);
        childrenOf.set(n.parent, list);
      }
      function visit(parentId, depth) {
        const list = childrenOf.get(parentId) || [];
        for (const n of list) {
          out.push({ node: n, depth, childCount: (childrenOf.get(n.id) || []).length });
          visit(n.id, depth + 1);
        }
      }
      visit(0, 0);
      return out;
    }

    function getNode(id) { return nodes.find((n) => n.id === id) || null; }

    function worldMatrix(node) {
      const local = eulerToMat4(node.position, node.rotation, node.scale);
      if (!node.parent) return local;
      const p = getNode(node.parent);
      if (!p) return local;
      return m4mul(worldMatrix(p), local);
    }

    function inferFileType(path) {
      if (path.endsWith('/')) return 'Folder';
      if (/\.fm$/i.test(path)) return 'Scene';
      if (/\.fms$/i.test(path)) return 'FMScript';
      if (/\.flow$/i.test(path)) return 'FMFlow';
      if (/\.(glb|gltf)$/i.test(path)) return 'glTF';
      if (/\.(png|jpg|jpeg|webp)$/i.test(path)) return 'Texture';
      if (/\.(wav|ogg|mp3)$/i.test(path)) return 'Audio';
      if (/\.json$/i.test(path)) return 'JSON';
      return 'File';
    }

    function writeFS(path, text, bytes) {
      if (!path.startsWith('res://')) path = 'res://' + path.replace(/^\/+/, '');
      const isDir = path.endsWith('/');
      const raw = bytes ? (bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes)) : (text != null ? enc.encode(text) : null);
      files.set(path, {
        dir: isDir,
        bytes: isDir ? null : raw,
        text: isDir ? null : (text != null ? text : (/\.(fms|txt|md|json|cfg|gd|flow)$/i.test(path) && raw ? dec.decode(raw) : null)),
        type: inferFileType(path),
        assetId: files.has(path) ? files.get(path).assetId : nextAssetId++,
      });
    }

    const STARTER_TEMPLATES = [
      {
        id: 'empty_3d',
        name: 'Empty 3D Scene',
        category: '3D',
        description: 'Clean 3D workspace with Main root, SunLight, and MainCamera ready to build from scratch.',
        defaultRenderer: 'three',
        defaultPhysics: 'jolt',
        mode: '3d',
      },
      {
        id: 'starter_3d',
        name: '3D Action Starter',
        category: '3D',
        description: 'Starter 3D stage with WorldEnvironment atmospheric sky + bloom, ground collider, player capsule, and physics prop.',
        defaultRenderer: 'three',
        defaultPhysics: 'jolt',
        mode: '3d',
      },
      {
        id: 'platformer_2d',
        name: '2D Game Starter',
        category: '2D',
        description: '2D workspace setup with Camera2D, player CharacterBody2D, floor collider, and collectible Area2D.',
        defaultRenderer: 'three',
        defaultPhysics: 'jolt',
        mode: '2d',
      },
      {
        id: 'ui_showcase',
        name: 'UI App / Menu',
        category: 'UI',
        description: 'Responsive Control UI canvas with Panel, Title Label, Start Button, Volume Slider, and ProgressBar.',
        defaultRenderer: 'three',
        defaultPhysics: 'jolt',
        mode: '2d',
      },
    ];

    function populateTemplateScene(templateId) {
      nodes = [];
      nextNodeId = 1;
      const tid = STARTER_TEMPLATES.some((t) => t.id === templateId) ? templateId : 'empty_3d';
      if (tid === 'platformer_2d') {
        mode = '2d';
        const root = makeNode('Node2D', 'Main2D', 0);
        makeNode('Camera2D', 'MainCamera2D', root.id, { position: [0, 0, 0], zoom: 1.0 });
        makeNode('CharacterBody2D', 'Player', root.id, { position: [-1.5, 0.8, 0], mesh: 'quad', scale: [0.9, 1.3, 1], color: [0.32, 0.78, 0.96] });
        makeNode('StaticBody2D', 'Ground', root.id, { position: [0, -1.6, 0], mesh: 'quad', scale: [10, 0.8, 1], color: [0.34, 0.66, 0.48] });
        makeNode('Area2D', 'GoalOrb', root.id, { position: [2.6, 0.4, 0], mesh: 'circle', scale: [0.7, 0.7, 1], color: [0.96, 0.78, 0.28] });
        selection = root.id;
      } else if (tid === 'ui_showcase') {
        mode = '2d';
        const root = makeNode('Control', 'MenuRoot', 0);
        makeNode('Panel', 'CardPanel', root.id, { position: [0, 0, 0], scale: [4.2, 3.0, 1], color: [0.16, 0.20, 0.28] });
        makeNode('Label', 'TitleLabel', root.id, { position: [0, 1.2, 0], text: 'FM ENGINE GAME' });
        makeNode('Button', 'StartButton', root.id, { position: [0, 0.2, 0], text: 'Play Game' });
        makeNode('HSlider', 'VolumeSlider', root.id, { position: [0, -0.7, 0], value: 0.75 });
        makeNode('ProgressBar', 'HealthBar', root.id, { position: [0, -1.4, 0], value: 0.9 });
        selection = root.id;
      } else if (tid === 'starter_3d') {
        mode = '3d';
        const root = makeNode('Node3D', 'Main', 0);
        makeNode('DirectionalLight3D', 'SunLight', root.id, { position: [7, 11, 6], rotation: [-46, 34, 0], color: [1.0, 0.95, 0.86], energy: 1.55 });
        makeNode('PointLight3D', 'BeaconLight', root.id, { position: [-3.2, 2.2, -2.0], color: [1.0, 0.78, 0.30], energy: 2.6 });
        makeNode('WorldEnvironment', 'WorldEnv', root.id, { skyPreset: 'clear_day', sunElevation: 28, bloomIntensity: 0.22, exposure: 0.96, fogDensity: 0.004 });
        makeNode('Camera3D', 'MainCamera', root.id, { position: [7.6, 5.2, 10.4], rotation: [-23, 35, 0], fov: 50 });
        makeNode('StaticBody3D', 'Ground', root.id, { mesh: 'box', position: [0, -0.25, 0], scale: [16, 0.5, 16], materialId: 'mat_5', color: [0.34, 0.38, 0.44] });
        makeNode('StaticBody3D', 'ArenaWallNorth', root.id, { mesh: 'box', position: [0, 0.85, -7.6], scale: [15.2, 1.7, 0.8], materialId: 'mat_2', color: [0.78, 0.72, 0.66] });
        makeNode('StaticBody3D', 'PillarLeft', root.id, { mesh: 'box', position: [-5.8, 1.4, -3.8], scale: [1.2, 2.8, 1.2], materialId: 'mat_2', color: [0.80, 0.76, 0.70] });
        makeNode('StaticBody3D', 'PillarRight', root.id, { mesh: 'box', position: [5.8, 1.4, -3.8], scale: [1.2, 2.8, 1.2], materialId: 'mat_2', color: [0.80, 0.76, 0.70] });
        makeNode('StaticBody3D', 'JumpPlatform', root.id, { mesh: 'box', position: [-3.2, 0.55, -2.0], scale: [3.6, 0.46, 2.8], materialId: 'mat_3', color: [0.76, 0.82, 0.88] });
        makeNode('CharacterBody3D', 'Player', root.id, {
          mesh: 'capsule',
          position: [0, 0.9, 1.8],
          scale: [0.85, 1.0, 0.85],
          materialId: 'mat_6',
          color: [0.22, 0.68, 0.96],
          script: '# Player script — WASD/Arrows & Space handled by built-in CharacterBody3D controller\nfunc update(dt)\n  return 0\nend\n',
        });
        makeNode('RigidBody3D', 'WoodCrate', root.id, { mesh: 'box', position: [2.2, 0.52, -0.5], scale: [1.0, 1.0, 1.0], materialId: 'mat_4', color: [0.82, 0.58, 0.34], mass: 1.0, restitution: 0.25, friction: 0.6 });
        makeNode('RigidBody3D', 'SteelCrate', root.id, { mesh: 'box', position: [3.6, 0.52, -1.7], scale: [1.05, 1.05, 1.05], materialId: 'mat_3', color: [0.70, 0.76, 0.84], mass: 1.8, restitution: 0.2, friction: 0.5 });
        makeNode('MeshInstance3D', 'GoalOrb', root.id, { mesh: 'sphere', position: GOAL_SPOTS[0].slice(), scale: [0.68, 0.68, 0.68], materialId: 'mat_7', color: [1.0, 0.80, 0.20] });
        camYaw = 0.62;
        camPitch = 0.42;
        camDist = 11.4;
        camTarget = [0, 0.7, -0.6];
        selection = root.id;
      } else {
        mode = '3d';
        const root = makeNode('Node3D', 'Main', 0);
        makeNode('DirectionalLight3D', 'SunLight', root.id, { position: [5, 8, 4], rotation: [-50, 38, 0], color: [1.0, 0.95, 0.86], energy: 1.7 });
        makeNode('Camera3D', 'MainCamera', root.id, { position: [5.2, 3.6, 7.2], rotation: [-21, 35, 0], fov: 55 });
        selection = root.id;
      }
      if (H) {
        if (tid === 'starter_3d') {
          env = H.createDefaultEnvironment('clear_day');
          env.exposure = 0.96;
          env.bloomIntensity = 0.22;
          env.fogDensity = 0.004;
        } else {
          env = H.createDefaultEnvironment('studio');
        }
        giSummary = H.evaluateGIKernel(env);
        materials = buildStarterMaterials();
        activeMaterialId = 'mat_1';
      }
      dirty = false;
      undoStack = [];
      redoStack = [];
      return tid;
    }

    function projectNewWithTemplate(name, templateId = 'empty_3d', opts = {}) {
      projectName = (name && String(name).trim()) || 'New Project';
      settings = defaultSettings();
      if (opts && opts.renderer) settings['rendering/backend'] = opts.renderer;
      if (opts && opts.physics) {
        settings['physics/3d/backend'] = opts.physics;
        physicsBackendActive = opts.physics;
      }
      files = new Map();
      nextAssetId = 1;
      animClips = [];
      const usedTpl = populateTemplateScene(templateId);
      const sceneBytes = packFM(MAGIC_SCENE, { format: 'fm-scene-1', nodes, animClips });
      writeFS('res://main.fm', null, sceneBytes);
      writeFS('res://scripts/', null, null);
      scenePath = 'res://main.fm';
      settings['application/run/main_scene'] = scenePath;
      settings['application/config/template'] = usedTpl;
      dirty = false;
      log('info', 'engine', 'Created project "' + projectName + '" (' + usedTpl + ').');
      bump();
      return { ok: true, templateId: usedTpl, mode };
    }

    function projectNew(name) {
      return projectNewWithTemplate(name, 'empty_3d');
    }

    function projectExport() {
      const serializedFiles = [];
      for (const [path, info] of files.entries()) {
        serializedFiles.push({
          path,
          dir: info.dir,
          type: info.type,
          assetId: info.assetId,
          b64: info.bytes ? b64Encode(info.bytes) : '',
        });
      }
      return packFM(MAGIC_PROJ, {
        format: 'fm-project-1',
        name: projectName,
        settings,
        scenePath,
        nodes,
        animClips,
        env,
        materials,
        activeMaterialId,
        files: serializedFiles,
      });
    }

    function projectImport(bytes) {
      const res = unpackFM(bytes, MAGIC_PROJ);
      if (!res.ok) return res;
      const d = res.data;
      if (!d || typeof d !== 'object') return { ok: false, error: 'Malformed project data' };
      stopGame();
      projectName = d.name || 'Imported Project';
      settings = Object.assign(defaultSettings(), d.settings || {});
      scenePath = d.scenePath || '';
      nodes = Array.isArray(d.nodes) ? d.nodes : [];
      nextNodeId = nodes.reduce((m, n) => Math.max(m, n.id || 0), 0) + 1;
      selection = nodes[0] ? nodes[0].id : 0;
      animClips = Array.isArray(d.animClips) ? d.animClips : [];
      if (H) {
        env = d.env ? H.sanitizeEnvironment(d.env) : H.createDefaultEnvironment(nodes.some((n) => n.type === 'WorldEnvironment') ? 'clear_day' : 'studio');
        giSummary = H.evaluateGIKernel(env);
        materials = (Array.isArray(d.materials) && d.materials.length) ? d.materials : [
          H.createMaterial('clean_pbr', 'mat_1', 'Standard PBR'),
          H.createMaterial('mossy_brick', 'mat_2', 'Mossy Brick'),
          H.createMaterial('brushed_steel', 'mat_3', 'Brushed Steel'),
        ];
        activeMaterialId = d.activeMaterialId && materials.some((m) => m.id === d.activeMaterialId) ? d.activeMaterialId : materials[0].id;
      }
      files = new Map();
      nextAssetId = 1;
      if (Array.isArray(d.files)) {
        for (const f of d.files) {
          const raw = f.b64 ? b64Decode(f.b64) : null;
          files.set(f.path, {
            dir: !!f.dir,
            bytes: f.dir ? null : raw,
            text: (!f.dir && raw && /\.(fms|txt|md|json|cfg|gd|flow)$/i.test(f.path)) ? dec.decode(raw) : null,
            type: f.type || inferFileType(f.path),
            assetId: f.assetId || nextAssetId++,
          });
          if ((f.assetId || 0) >= nextAssetId) nextAssetId = f.assetId + 1;
        }
      }
      undoStack = [];
      redoStack = [];
      dirty = false;
      log('info', 'engine', 'Opened project "' + projectName + '" (' + nodes.length + ' nodes).');
      bump();
      return { ok: true };
    }

    function sceneExport() {
      return packFM(MAGIC_SCENE, { format: 'fm-scene-1', nodes, animClips, env, materials });
    }
    function sceneImport(bytes, path) {
      const res = unpackFM(bytes, MAGIC_SCENE);
      if (!res.ok) return res;
      const d = res.data;
      stopGame();
      nodes = Array.isArray(d.nodes) ? d.nodes : [];
      nextNodeId = nodes.reduce((m, n) => Math.max(m, n.id || 0), 0) + 1;
      selection = nodes[0] ? nodes[0].id : 0;
      if (Array.isArray(d.animClips)) animClips = d.animClips;
      if (H && d.env) { env = H.sanitizeEnvironment(d.env); giSummary = H.evaluateGIKernel(env); }
      if (Array.isArray(d.materials) && d.materials.length) {
        materials = d.materials;
        activeMaterialId = materials[0].id;
      }
      scenePath = path || scenePath;
      undoStack = [];
      redoStack = [];
      dirty = false;
      bump();
      return { ok: true };
    }

    function syncEnvToWorldNodes() {
      for (const n of nodes) {
        if (n.type === 'WorldEnvironment' || n.type === 'ProceduralSkyNode' || n.type === 'WeatherEnvironment') {
          n.skyPreset = env.skyPreset;
          n.sunElevation = env.sunElevation;
          n.bloomIntensity = env.bloomIntensity;
          n.exposure = env.exposure;
          n.fogDensity = env.fogDensity;
        }
      }
    }
    function syncSunToDirectionalLights() {
      const rot = H ? H.sunEulerDeg(env.sunElevation, env.sunAzimuth) : [-env.sunElevation, env.sunAzimuth - 180, 0];
      let touched = 0;
      for (const n of nodes) {
        if (n.type === 'DirectionalLight3D') {
          n.rotation = rot.slice();
          n.color = env.sunColor.slice();
          n.energy = env.sunEnergy;
          touched++;
        }
      }
      if (!touched) {
        const parent = nodes[0] ? nodes[0].id : 0;
        makeNode('DirectionalLight3D', 'SunLight', parent, { rotation: rot.slice(), color: env.sunColor.slice(), energy: env.sunEnergy });
      }
    }
    function findMaterial(mid) {
      return materials.find((m) => m.id === (mid || activeMaterialId)) || materials[0] || null;
    }

    // ---------------------------------------------------------------- Physics Runtime (Jolt / Rapier / FM Reference)
    function addNodeToPhysicsAdapter(ad, n) {
      if (!ad || !n || (n.type !== 'RigidBody3D' && n.type !== 'StaticBody3D')) return;
      const isStatic = n.type === 'StaticBody3D';
      const shape = n.mesh === 'sphere' ? 'sphere' : n.mesh === 'cylinder' ? 'cylinder' : 'box';
      const half = [Math.max(0.05, Math.abs(n.scale[0]) * 0.5), Math.max(0.05, Math.abs(n.scale[1]) * 0.5), Math.max(0.05, Math.abs(n.scale[2]) * 0.5)];
      ad.createBody({
        id: n.id,
        shape,
        halfExtents: half,
        radius: Math.max(0.05, Math.max(Math.abs(n.scale[0]), Math.abs(n.scale[1]), Math.abs(n.scale[2])) * 0.5),
        cylRadius: Math.max(0.05, Math.abs(n.scale[0]) * 0.5),
        cylHalfHeight: Math.max(0.05, Math.abs(n.scale[1]) * 0.5),
        pos: n.position.slice(),
        rot: n.rotation.slice(),
        mass: isStatic ? 0 : Math.max(0.05, n.mass || 1),
        isStatic,
        friction: n.friction ?? 0.5,
        restitution: n.restitution ?? 0.35,
      });
    }

    async function initPhysicsRuntime() {
      const want = settings['physics/3d/backend'] || 'jolt';
      const gravity = Number(settings['physics/3d/gravity']);
      const g = Number.isFinite(gravity) ? gravity : -9.81;

      if (physicsAdapter && typeof physicsAdapter.dispose === 'function') {
        try { physicsAdapter.dispose(); } catch (_) { /* ignore */ }
        physicsAdapter = null;
      }

      if (physicsAdapterFactory && (want === 'jolt' || want === 'rapier')) {
        try {
          const ad = await physicsAdapterFactory(want, { gravity: g });
          if (ad) {
            physicsAdapter = ad;
            physicsBackendActive = want;
            physicsStatusNote = (want === 'jolt' ? 'Jolt Physics WASM' : 'Rapier 3D WASM') + ' active';
            for (const n of nodes) addNodeToPhysicsAdapter(ad, n);
            log('info', 'physics', physicsStatusNote + ' (' + runtimeBodies.size + ' bodies)');
            return;
          }
        } catch (e) {
          log('warning', 'physics', want + ' init failed (' + e.message + '), using FM Reference solver');
        }
      }
      physicsBackendActive = 'fm-ref';
      physicsStatusNote = 'FM Reference solver (g=' + g + ')';
    }

    let nextBodyId = 1;
    function registerRuntimeBody(n) {
      if (n.type === 'RigidBody3D' || n.type === 'StaticBody3D' || n.type === 'CharacterBody3D') {
        runtimeBodies.set(n.id, {
          body: nextBodyId++,
          isStatic: n.type === 'StaticBody3D',
          isCharacter: n.type === 'CharacterBody3D',
          grounded: false,
          spawnPos: n.position.slice(),
          pos: n.position.slice(),
          rot: n.rotation.slice(),
          vel: [0, 0, 0],
          angVel: [0, 0, 0],
          sleeping: false,
        });
      }
    }

    function initPlayEntities() {
      runtimeBodies.clear();
      scriptVMs.clear();
      pendingWaits = [];
      runTime = 0;
      playScore = 0;
      playerGrounded = false;
      goalIdx = 0;
      lastBumpAt = -1;
      runtimeCrateSeq = 1;
      nextBodyId = 1;
      gameEvents = [];

      for (const n of nodes) {
        registerRuntimeBody(n);
        if (n.script && n.script.trim()) {
          const c = compileScript(n.script);
          if (c.errors.length) {
            c.errors.forEach((e) => log('error', n.name, 'line ' + e.line + ': ' + e.message));
          } else {
            scriptVMs.set(n.id, { ast: c.ast, vars: {} });
          }
        }
      }
    }

    function startGame(fromCurrent) {
      if (playState !== 'stopped') return { ok: false, error: 'Already running' };
      if (!fromCurrent && settings['application/run/main_scene'] && files.has(settings['application/run/main_scene']) && scenePath !== settings['application/run/main_scene']) {
        const f = files.get(settings['application/run/main_scene']);
        if (f && f.bytes) sceneImport(f.bytes, settings['application/run/main_scene']);
      }
      savedPlayScene = clone(nodes);
      initPlayEntities();

      playState = 'playing';
      pushGameEvent({ type: 'start' });
      // Init external physics WASM asynchronously; FM Reference steps smoothly until ready
      initPhysicsRuntime();

      // Run top-level scripts, ready() / `when ready`, & emit ready signal
      for (const n of nodes.slice()) {
        const vm = scriptVMs.get(n.id);
        if (vm) {
          const nat = makeNatives(n);
          try { runAst(vm.ast, null, [], vm.vars, nat); } catch (e) { log('error', n.name, e.message); }
          if (vm.ast.functions.ready) {
            try { runAst(vm.ast, 'ready', [], vm.vars, nat); } catch (e) { log('error', n.name, e.message); }
          }
        }
        emitSignal(n, 'ready');
      }
      log('info', 'game', 'Game started (' + runtimeBodies.size + ' physics bodies, ' + scriptVMs.size + ' scripts).');
      bump();
      return { ok: true };
    }

    function resetPlay() {
      if (playState === 'stopped' || !savedPlayScene) return { ok: false, error: 'Not running' };
      nodes = clone(savedPlayScene);
      activeKeys.clear();
      initPlayEntities();
      pushGameEvent({ type: 'start' });
      if (physicsAdapter && typeof physicsAdapter.dispose === 'function') {
        try { physicsAdapter.dispose(); } catch (_) { /* ignore */ }
        physicsAdapter = null;
        initPhysicsRuntime();
      }
      log('info', 'game', 'Arena reset.');
      bump();
      return { ok: true };
    }

    function spawnRuntimeCrate() {
      if (playState === 'stopped') return { ok: false, error: 'Start Play mode first' };
      const player = nodes.find((n) => n.type === 'CharacterBody3D');
      const rootId = nodes[0] ? nodes[0].id : 0;
      const idx = runtimeCrateSeq++;
      const angle = idx * 1.15;
      const baseX = player ? player.position[0] : 0;
      const baseZ = player ? player.position[2] : 0;
      const sx = Math.max(-5.5, Math.min(5.5, baseX + Math.cos(angle) * 1.7));
      const sz = Math.max(-5.5, Math.min(5.5, baseZ + Math.sin(angle) * 1.7));
      const useSteel = idx % 2 === 0;
      const crate = makeNode('RigidBody3D', 'Crate_' + idx, rootId, {
        mesh: 'box',
        position: [sx, 3.6 + (idx % 3) * 0.45, sz],
        scale: useSteel ? [0.95, 0.95, 0.95] : [0.88, 0.88, 0.88],
        materialId: useSteel ? 'mat_3' : 'mat_4',
        color: useSteel ? [0.72, 0.78, 0.86] : [0.84, 0.58, 0.32],
        mass: useSteel ? 1.5 : 0.95,
        restitution: 0.28,
        friction: 0.55,
      });
      registerRuntimeBody(crate);
      if (physicsAdapter && typeof physicsAdapter.createBody === 'function') {
        try { addNodeToPhysicsAdapter(physicsAdapter, crate); } catch (_) { /* fallback */ }
      }
      pushGameEvent({ type: 'bump', strength: 0.5 });
      bump();
      return { ok: true, id: crate.id, name: crate.name, bodies: runtimeBodies.size };
    }

    function stopGame() {
      if (playState === 'stopped') return { ok: true };
      if (physicsAdapter && typeof physicsAdapter.dispose === 'function') {
        try { physicsAdapter.dispose(); } catch (_) { /* ignore */ }
      }
      physicsAdapter = null;
      if (savedPlayScene) {
        nodes = savedPlayScene;
        savedPlayScene = null;
      }
      runtimeBodies.clear();
      scriptVMs.clear();
      pendingWaits = [];
      activeKeys.clear();
      gameEvents = [];
      playScore = 0;
      playerGrounded = false;
      goalIdx = 0;
      playState = 'stopped';
      runTime = 0;
      physicsBackendActive = settings['physics/3d/backend'] || 'jolt';
      log('info', 'game', 'Game stopped.');
      bump();
      return { ok: true };
    }

    function emitSignal(srcNode, signalName) {
      for (const c of srcNode.connections || []) {
        if (c.signal !== signalName) continue;
        const target = getNode(c.target);
        if (!target) continue;
        const vm = scriptVMs.get(target.id);
        if (vm && vm.ast.functions[c.method]) {
          try { runAst(vm.ast, c.method, [srcNode.name], vm.vars, makeNatives(target)); }
          catch (e) { log('error', target.name, e.message); }
        }
      }
      // Also trigger matching plain-English `when timer "<name>" finishes` handlers
      if (signalName === 'timeout') {
        for (const n of nodes.slice()) {
          const vm = scriptVMs.get(n.id);
          if (!vm || !vm.ast.timerEvents || !vm.ast.timerEvents.length) continue;
          for (const te of vm.ast.timerEvents) {
            if (!te.name || te.name.toLowerCase() === String(srcNode.name || '').toLowerCase() || te.name === '*') {
              try { runAst(vm.ast, te.fnName, [srcNode.name], vm.vars, makeNatives(n)); }
              catch (e) { log('error', n.name, e.message); }
            }
          }
        }
      }
    }

    let pendingWaits = []; // [{ at, fn }]

    function makeNatives(node) {
      const rb = runtimeBodies.get(node.id);
      return {
        translate(x, y, z) {
          node.position[0] += Number(x) || 0;
          node.position[1] += Number(y) || 0;
          node.position[2] += Number(z) || 0;
          if (physicsAdapter && rb) physicsAdapter.setBodyTransform(node.id, node.position, node.rotation);
          return 0;
        },
        move_to(x, y, z) {
          node.position[0] = Number(x) || 0;
          node.position[1] = Number(y) || 0;
          node.position[2] = Number(z) || 0;
          if (physicsAdapter && rb) physicsAdapter.setBodyTransform(node.id, node.position, node.rotation);
          return 0;
        },
        rotate(x, y, z) {
          node.rotation[0] += Number(x) || 0;
          node.rotation[1] += Number(y) || 0;
          node.rotation[2] += Number(z) || 0;
          if (physicsAdapter && rb) physicsAdapter.setBodyTransform(node.id, node.position, node.rotation);
          return 0;
        },
        scale_to(x, y, z) {
          const sx = Number(x) || 1;
          node.scale = [sx, y !== undefined ? (Number(y) || sx) : sx, z !== undefined ? (Number(z) || sx) : sx];
          return 0;
        },
        set_color(c) {
          const parsed = parseColorLiteral(c);
          if (parsed) node.color = parsed;
          return 0;
        },
        hide() { node.visible = false; return 0; },
        show() { node.visible = true; return 0; },
        destroy() {
          nodes = nodes.filter((x) => x.id !== node.id);
          runtimeBodies.delete(node.id);
          scriptVMs.delete(node.id);
          return 0;
        },
        spawn_node(type, name) {
          const validType = NODE_TYPES.some((t) => t.type === type) ? type : 'MeshInstance3D';
          const sp = makeNode(validType, name || validType, node.parent || 0, { position: [node.position[0] + 1, node.position[1], node.position[2]] });
          return sp.id;
        },
        set_velocity(x, y, z) {
          const v = [Number(x) || 0, Number(y) || 0, Number(z) || 0];
          if (physicsAdapter && rb && !rb.isStatic) physicsAdapter.setVelocity(node.id, v);
          if (rb) rb.vel = v;
          return 0;
        },
        impulse(x, y, z) {
          const v = [Number(x) || 0, Number(y) || 0, Number(z) || 0];
          if (physicsAdapter && rb && !rb.isStatic) physicsAdapter.applyImpulse(node.id, v);
          if (rb && !rb.isStatic) {
            const invM = 1 / Math.max(0.05, node.mass || 1);
            rb.vel[0] += v[0] * invM;
            rb.vel[1] += v[1] * invM;
            rb.vel[2] += v[2] * invM;
            rb.sleeping = false;
          }
          return 0;
        },
        pos_x() { return node.position[0]; },
        pos_y() { return node.position[1]; },
        pos_z() { return node.position[2]; },
        time() { return runTime; },
        key(name) { return activeKeys.has(String(name || '').toLowerCase()) ? 1 : 0; },
        emit(sig) { emitSignal(node, String(sig)); return 0; },
        print(...a) { log('info', node.name, a.join(' ')); return 0; },
        _scheduleWait(sec, fn) { pendingWaits.push({ at: runTime + sec, fn }); },
      };
    }

    function stepSimulation(dt) {
      if (dt <= 0) return;
      runTime += dt;

      // 0) Pending delayed English-script `wait X seconds` continuations
      if (pendingWaits.length) {
        const due = pendingWaits.filter((w) => runTime >= w.at);
        pendingWaits = pendingWaits.filter((w) => runTime < w.at);
        for (const w of due) {
          try { w.fn(); } catch (e) { log('error', 'script', e.message); }
        }
      }

      // 1) Scripts & Timers
      const s0 = performance.now();
      for (const n of nodes.slice()) {
        if (n.type === 'Timer' && n.autostart !== false && !n._timerDone) {
          const wait = Math.max(0.01, Number(n.waitTime) || 1.0);
          n._timerAcc = (n._timerAcc || 0) + dt;
          if (n._timerAcc >= wait) {
            n._timerAcc = n.oneShot ? wait : (n._timerAcc - wait);
            if (n.oneShot) n._timerDone = true;
            emitSignal(n, 'timeout');
          }
        }
        const vm = scriptVMs.get(n.id);
        if (vm) {
          const nat = makeNatives(n);
          if (vm.ast.functions.update) {
            try { runAst(vm.ast, 'update', [dt], vm.vars, nat); }
            catch (e) { log('error', n.name, e.message); }
          }
          if (vm.ast.keyEvents && vm.ast.keyEvents.length) {
            for (const ke of vm.ast.keyEvents) {
              if (activeKeys.has(ke.key)) {
                try { runAst(vm.ast, ke.fnName, [], vm.vars, nat); }
                catch (e) { log('error', n.name, e.message); }
              }
            }
          }
        }
      }
      lastScriptMs = performance.now() - s0;

      // 2) Physics & CharacterBody3D controller
      const p0 = performance.now();
      const gravity = Number(settings['physics/3d/gravity']) || -9.81;
      const statics = nodes.filter((n) => n.type === 'StaticBody3D');
      const playerNode = nodes.find((n) => n.type === 'CharacterBody3D');
      const camNode = nodes.find((n) => n.type === 'Camera3D' && n.visible);

      // Compute horizontal move direction aligned to the active camera view
      let fwdX = 0, fwdZ = -1, rightX = 1, rightZ = 0;
      if (camNode) {
        const cm = worldMatrix(camNode);
        const cf = m4transformDir(cm, [0, 0, -1]);
        const fl = Math.hypot(cf[0], cf[2]);
        if (fl > 1e-4) {
          fwdX = cf[0] / fl;
          fwdZ = cf[2] / fl;
          rightX = -fwdZ;
          rightZ = fwdX;
        }
      }

      if (playerNode) {
        let prb = runtimeBodies.get(playerNode.id);
        if (!prb) {
          registerRuntimeBody(playerNode);
          prb = runtimeBodies.get(playerNode.id);
        }
        let moveF = 0, moveR = 0;
        if (activeKeys.has('w') || activeKeys.has('up')) moveF += 1;
        if (activeKeys.has('s') || activeKeys.has('down')) moveF -= 1;
        if (activeKeys.has('d') || activeKeys.has('right')) moveR += 1;
        if (activeKeys.has('a') || activeKeys.has('left')) moveR -= 1;
        const ml = Math.hypot(moveF, moveR);
        if (ml > 1e-4) { moveF /= ml; moveR /= ml; }
        const speed = 6.2;
        const tx = (fwdX * moveF + rightX * moveR) * speed;
        const tz = (fwdZ * moveF + rightZ * moveR) * speed;
        const accel = prb.grounded ? 14 : 6;
        const blend = Math.min(1, accel * dt);
        prb.vel[0] += (tx - prb.vel[0]) * blend;
        prb.vel[2] += (tz - prb.vel[2]) * blend;
        if (ml > 1e-4) {
          const targetYaw = Math.atan2(tx, tz) * (180 / Math.PI);
          playerNode.rotation[1] = targetYaw;
        }
        if (activeKeys.has('space') && prb.grounded) {
          prb.vel[1] = 6.8;
          prb.grounded = false;
          pushGameEvent({ type: 'jump' });
        }
        prb.vel[1] += gravity * 1.45 * dt;
        const prevY = playerNode.position[1];
        playerNode.position[0] += prb.vel[0] * dt;
        playerNode.position[1] += prb.vel[1] * dt;
        playerNode.position[2] += prb.vel[2] * dt;

        const pRad = Math.max(0.32, Math.abs(playerNode.scale[0] || 1) * 0.42);
        const pHalfY = Math.max(0.5, Math.abs(playerNode.scale[1] || 1) * 0.85);
        prb.grounded = false;
        for (const st of statics) {
          const hsx = Math.abs(st.scale[0]) * 0.5;
          const hsy = Math.abs(st.scale[1]) * 0.5;
          const hsz = Math.abs(st.scale[2]) * 0.5;
          const topY = st.position[1] + hsy;
          const dx = playerNode.position[0] - st.position[0];
          const dz = playerNode.position[2] - st.position[2];
          const inXZ = Math.abs(dx) <= hsx + pRad * 0.7 && Math.abs(dz) <= hsz + pRad * 0.7;
          if (!inXZ) continue;
          const wasAbove = prevY - pHalfY >= topY - 0.18;
          if (playerNode.position[1] - pHalfY <= topY && prb.vel[1] <= 0 && (wasAbove || st.name === 'Ground')) {
            playerNode.position[1] = topY + pHalfY;
            prb.vel[1] = 0;
            prb.grounded = true;
          } else if (playerNode.position[1] - pHalfY < topY - 0.05 && playerNode.position[1] + pHalfY > st.position[1] - hsy) {
            // Horizontal wall/pillar push-out
            const ox = (hsx + pRad) - Math.abs(dx);
            const oz = (hsz + pRad) - Math.abs(dz);
            if (ox > 0 && oz > 0) {
              if (ox < oz) {
                playerNode.position[0] += (dx >= 0 ? ox : -ox);
                prb.vel[0] = 0;
              } else {
                playerNode.position[2] += (dz >= 0 ? oz : -oz);
                prb.vel[2] = 0;
              }
            }
          }
        }
        // Safe respawn if fallen off the arena
        if (playerNode.position[1] < -6) {
          playerNode.position = prb.spawnPos.slice();
          prb.vel = [0, 0, 0];
          prb.grounded = false;
          pushGameEvent({ type: 'bump', strength: 0.4 });
        }
        playerGrounded = prb.grounded;
      }

      if (physicsAdapter) {
        physicsAdapter.step(dt);
        for (const n of nodes) {
          const rb = runtimeBodies.get(n.id);
          if (!rb || rb.isStatic || rb.isCharacter) continue;
          const st = physicsAdapter.getBodyState(n.id);
          if (st) {
            n.position = st.pos;
            n.rotation = st.rot;
            rb.vel = st.vel;
            rb.angVel = st.angVel;
            rb.sleeping = st.sleeping;
          }
        }
        const contacts = physicsAdapter.drainContacts ? physicsAdapter.drainContacts() : [];
        for (const c of contacts) {
          const a = getNode(c.a), b = getNode(c.b);
          if (a) emitSignal(a, 'body_entered');
          if (b) emitSignal(b, 'body_entered');
        }
      } else {
        // FM Reference solver: RigidBody3D vs StaticBody3D, Character push, and Rigid↔Rigid separation
        const rigids = nodes.filter((n) => n.type === 'RigidBody3D');
        for (const n of rigids) {
          const rb = runtimeBodies.get(n.id);
          if (!rb || rb.isStatic || rb.isCharacter) continue;
          rb.vel[1] += gravity * dt;
          n.position[0] += rb.vel[0] * dt;
          n.position[1] += rb.vel[1] * dt;
          n.position[2] += rb.vel[2] * dt;
          const halfX = Math.abs(n.scale[0]) * 0.5;
          const halfY = Math.abs(n.scale[1]) * 0.5;
          const halfZ = Math.abs(n.scale[2]) * 0.5;
          for (const st of statics) {
            const hsx = Math.abs(st.scale[0]) * 0.5;
            const hsy = Math.abs(st.scale[1]) * 0.5;
            const hsz = Math.abs(st.scale[2]) * 0.5;
            const topY = st.position[1] + hsy;
            const dx = n.position[0] - st.position[0];
            const dz = n.position[2] - st.position[2];
            if (Math.abs(dx) <= hsx + halfX * 0.35 && Math.abs(dz) <= hsz + halfZ * 0.35) {
              if (n.position[1] - halfY < topY && n.position[1] > topY - 0.8 && rb.vel[1] <= 0) {
                n.position[1] = topY + halfY;
                rb.vel[1] = -rb.vel[1] * (n.restitution ?? 0.25);
                if (Math.abs(rb.vel[1]) < 0.22) rb.vel[1] = 0;
                const drag = Math.max(0, 1 - (n.friction ?? 0.55) * dt * 4.5);
                rb.vel[0] *= drag;
                rb.vel[2] *= drag;
              } else if (st.name !== 'Ground' && n.position[1] - halfY < topY - 0.1 && n.position[1] + halfY > st.position[1] - hsy) {
                const ox = (hsx + halfX) - Math.abs(dx);
                const oz = (hsz + halfZ) - Math.abs(dz);
                if (ox > 0 && oz > 0) {
                  if (ox < oz) { n.position[0] += (dx >= 0 ? ox : -ox); rb.vel[0] *= -0.3; }
                  else { n.position[2] += (dz >= 0 ? oz : -oz); rb.vel[2] *= -0.3; }
                }
              }
            }
          }
          // Gentle respawn if pushed off edge
          if (n.position[1] < -6) {
            n.position = rb.spawnPos.slice();
            rb.vel = [0, 0, 0];
          }
        }
        // CharacterBody3D -> RigidBody3D push
        if (playerNode) {
          const prb = runtimeBodies.get(playerNode.id);
          const pRad = Math.max(0.35, Math.abs(playerNode.scale[0] || 1) * 0.45);
          for (const n of rigids) {
            const rb = runtimeBodies.get(n.id);
            if (!rb) continue;
            const halfY = Math.abs(n.scale[1]) * 0.5;
            if (Math.abs(playerNode.position[1] - n.position[1]) > halfY + 0.75) continue;
            const dx = n.position[0] - playerNode.position[0];
            const dz = n.position[2] - playerNode.position[2];
            const dist = Math.hypot(dx, dz);
            const minD = pRad + Math.max(Math.abs(n.scale[0]), Math.abs(n.scale[2])) * 0.48;
            if (dist < minD) {
              const nx = dist > 1e-4 ? dx / dist : 1;
              const nz = dist > 1e-4 ? dz / dist : 0;
              const overlap = minD - dist;
              n.position[0] += nx * overlap * 0.75;
              n.position[2] += nz * overlap * 0.75;
              playerNode.position[0] -= nx * overlap * 0.25;
              playerNode.position[2] -= nz * overlap * 0.25;
              const invM = 1 / Math.max(0.4, n.mass || 1);
              const push = Math.max(2.6, Math.hypot(prb.vel[0], prb.vel[2]) * 1.15) * invM;
              rb.vel[0] = nx * push;
              rb.vel[2] = nz * push;
              if (runTime - lastBumpAt > 0.16) {
                lastBumpAt = runTime;
                pushGameEvent({ type: 'bump', strength: Math.min(1, push / 5) });
                emitSignal(n, 'body_entered');
              }
            }
          }
        }
        // RigidBody3D <-> RigidBody3D separation & momentum transfer
        for (let i = 0; i < rigids.length; i++) {
          const a = rigids[i], ra = runtimeBodies.get(a.id);
          if (!ra) continue;
          const ar = Math.max(Math.abs(a.scale[0]), Math.abs(a.scale[2])) * 0.48;
          for (let j = i + 1; j < rigids.length; j++) {
            const b = rigids[j], rb = runtimeBodies.get(b.id);
            if (!rb) continue;
            if (Math.abs(a.position[1] - b.position[1]) > (Math.abs(a.scale[1]) + Math.abs(b.scale[1])) * 0.5) continue;
            const br = Math.max(Math.abs(b.scale[0]), Math.abs(b.scale[2])) * 0.48;
            const dx = b.position[0] - a.position[0];
            const dz = b.position[2] - a.position[2];
            const dist = Math.hypot(dx, dz);
            const minD = ar + br;
            if (dist < minD) {
              const nx = dist > 1e-4 ? dx / dist : 1;
              const nz = dist > 1e-4 ? dz / dist : 0;
              const overlap = (minD - dist) * 0.5;
              a.position[0] -= nx * overlap;
              a.position[2] -= nz * overlap;
              b.position[0] += nx * overlap;
              b.position[2] += nz * overlap;
              const rvx = rb.vel[0] - ra.vel[0];
              const rvz = rb.vel[2] - ra.vel[2];
              const vn = rvx * nx + rvz * nz;
              if (vn < 0) {
                const ma = Math.max(0.2, a.mass || 1);
                const mb = Math.max(0.2, b.mass || 1);
                const jImp = -1.2 * vn / (1 / ma + 1 / mb);
                ra.vel[0] -= (jImp / ma) * nx;
                ra.vel[2] -= (jImp / ma) * nz;
                rb.vel[0] += (jImp / mb) * nx;
                rb.vel[2] += (jImp / mb) * nz;
              }
            }
          }
        }
      }

      // 3) GoalOrb bob, spin & pickup scoring
      const orb = nodes.find((n) => n.name === 'GoalOrb' && n.visible !== false);
      const beacon = nodes.find((n) => n.name === 'BeaconLight');
      if (orb) {
        const spot = GOAL_SPOTS[goalIdx % GOAL_SPOTS.length];
        orb.position[0] = spot[0];
        orb.position[1] = spot[1] + Math.sin(runTime * 3.1) * 0.16;
        orb.position[2] = spot[2];
        orb.rotation[1] = (runTime * 72) % 360;
        if (beacon) {
          beacon.position[0] = spot[0];
          beacon.position[1] = spot[1] + 0.55;
          beacon.position[2] = spot[2];
        }
        if (playerNode) {
          const d = Math.hypot(
            playerNode.position[0] - orb.position[0],
            playerNode.position[1] - orb.position[1],
            playerNode.position[2] - orb.position[2]
          );
          if (d < 1.38) {
            playScore += 100;
            goalIdx = (goalIdx + 1) % GOAL_SPOTS.length;
            const nextSpot = GOAL_SPOTS[goalIdx];
            orb.position = nextSpot.slice();
            if (beacon) beacon.position = [nextSpot[0], nextSpot[1] + 0.55, nextSpot[2]];
            pushGameEvent({ type: 'pickup', score: playScore });
            emitSignal(orb, 'body_entered');
            log('info', 'game', 'Goal Orb collected! Score: ' + playScore);
          }
        }
      }
      lastPhysicsStepMs = performance.now() - p0;
    }

    // ---------------------------------------------------------------- Animation Sampling
    function sampleClip(clip, t) {
      if (!clip || !clip.tracks) return;
      const len = Math.max(0.01, clip.length || 1);
      const time = clip.loop ? (t % len) : Math.min(len, Math.max(0, t));
      for (const tr of clip.tracks) {
        const n = nodes.find((x) => x.name === tr.nodeName || x.id === tr.nodeId);
        if (!n || !tr.keys || !tr.keys.length) continue;
        const keys = tr.keys.slice().sort((a, b) => a.t - b.t);
        if (time <= keys[0].t) { n[tr.prop] = keys[0].v.slice(); continue; }
        if (time >= keys[keys.length - 1].t) { n[tr.prop] = keys[keys.length - 1].v.slice(); continue; }
        for (let i = 0; i < keys.length - 1; i++) {
          const a = keys[i], b = keys[i + 1];
          if (time >= a.t && time <= b.t) {
            const u = (time - a.t) / Math.max(1e-5, b.t - a.t);
            n[tr.prop] = a.v.map((av, idx) => av + (b.v[idx] - av) * u);
            break;
          }
        }
      }
    }

    // ---------------------------------------------------------------- Command Dispatch
    function command(id, args = {}) {
      const a = args || {};
      switch (id) {
        // Scene
        case 'scene.new':
          stopGame();
          nodes = [];
          scenePath = '';
          selection = 0;
          undoStack = [];
          redoStack = [];
          dirty = false;
          bump();
          return { ok: true };
        case 'scene.close':
          return command('scene.new');
        case 'scene.create_root': {
          const t = a.type || 'Node3D';
          const root = makeNode(t, t, 0);
          selection = root.id;
          pushUndo('Create Root ' + t);
          bump();
          return { ok: true, id: root.id };
        }
        case 'scene.open': {
          const f = files.get(a.path);
          if (!f || !f.bytes) return { ok: false, error: 'Scene not found: ' + a.path };
          return sceneImport(f.bytes, a.path);
        }
        case 'scene.save':
          if (!scenePath) return { ok: false, error: 'Scene has no path yet' };
          writeFS(scenePath, null, sceneExport());
          dirty = false;
          log('info', 'scene', 'Saved ' + scenePath);
          bump();
          return { ok: true };
        case 'scene.save_as':
          if (!a.path) return { ok: false, error: 'Path required' };
          scenePath = a.path.startsWith('res://') ? a.path : 'res://' + a.path;
          writeFS(scenePath, null, sceneExport());
          dirty = false;
          log('info', 'scene', 'Saved ' + scenePath);
          bump();
          return { ok: true };

        // Nodes
        case 'node.select':
          selection = a.id || 0;
          if (selection) selectedFile = '';
          bump();
          return { ok: true };
        case 'node.create': {
          const type = a.type || 'MeshInstance3D';
          const parent = a.parent !== undefined ? a.parent : (selection || (nodes[0] ? nodes[0].id : 0));
          const extra = {};
          if (a.name) extra.name = a.name;
          if (a.mesh) extra.mesh = a.mesh;
          if (a.shape) extra.shape = a.shape;
          if (a.gltfPath) extra.gltfPath = a.gltfPath;
          if (a.position) extra.position = a.position.slice();
          if (a.rotation) extra.rotation = a.rotation.slice();
          if (a.scale) extra.scale = a.scale.slice();
          if (a.color) extra.color = a.color.slice();
          pushUndo('Create ' + type);
          const n = makeNode(type, a.name || type, parent, extra);
          selection = n.id;
          bump();
          return { ok: true, id: n.id };
        }
        case 'node.delete': {
          const targetId = a.id || selection;
          const target = getNode(targetId);
          if (!target) return { ok: false, error: 'Node not found' };
          pushUndo('Delete ' + target.name);
          const del = new Set([targetId]);
          let grew = true;
          while (grew) {
            grew = false;
            for (const n of nodes) if (del.has(n.parent) && !del.has(n.id)) { del.add(n.id); grew = true; }
          }
          nodes = nodes.filter((n) => !del.has(n.id));
          if (del.has(selection)) selection = nodes[0] ? nodes[0].id : 0;
          bump();
          return { ok: true };
        }
        case 'node.duplicate': {
          const src = getNode(a.id || selection);
          if (!src) return { ok: false, error: 'Node not found' };
          pushUndo('Duplicate ' + src.name);
          const copy = clone(src);
          copy.id = nextNodeId++;
          copy.name = src.name + '2';
          copy.position = [src.position[0] + 0.8, src.position[1], src.position[2]];
          nodes.push(copy);
          selection = copy.id;
          bump();
          return { ok: true, id: copy.id };
        }
        case 'node.rename': {
          const n = getNode(a.id || selection);
          if (!n) return { ok: false, error: 'Node not found' };
          pushUndo('Rename ' + n.name + ' → ' + a.name);
          n.name = String(a.name).trim() || n.name;
          bump();
          return { ok: true };
        }
        case 'node.reparent': {
          const n = getNode(a.id);
          const p = getNode(a.parent);
          if (!n || !p || n.id === p.id) return { ok: false, error: 'Invalid reparent' };
          pushUndo('Reparent ' + n.name);
          n.parent = p.id;
          bump();
          return { ok: true };
        }
        case 'node.set_transform': {
          const n = getNode(a.id || selection);
          if (!n) return { ok: false, error: 'Node not found' };
          pushUndo('Transform ' + n.name);
          if (Array.isArray(a.position)) n.position = a.position.slice(0, 3).map(Number);
          if (Array.isArray(a.rotation)) n.rotation = a.rotation.slice(0, 3).map(Number);
          if (Array.isArray(a.scale)) n.scale = a.scale.slice(0, 3).map(Number);
          bump();
          return { ok: true };
        }
        case 'node.set_property': {
          const n = getNode(a.id || selection);
          if (!n) return { ok: false, error: 'Node not found' };
          pushUndo('Edit ' + n.name + '.' + a.key);
          n[a.key] = a.value;
          if ((n.type === 'WorldEnvironment' || n.type === 'ProceduralSkyNode' || n.type === 'WeatherEnvironment') && H) {
            if (a.key === 'skyPreset') env = H.applyEnvPreset(clone(env), a.value);
            else if (a.key in env) env = H.sanitizeEnvironment({ [a.key]: a.value }, env);
            giSummary = H.evaluateGIKernel(env);
          }
          bump();
          return { ok: true };
        }
        case 'node.connect': {
          const n = getNode(a.id);
          if (!n) return { ok: false, error: 'Node not found' };
          pushUndo('Connect ' + a.signal);
          n.connections.push({ signal: a.signal, target: a.target, method: a.method });
          bump();
          return { ok: true };
        }
        case 'node.emit_signal': {
          const n = getNode(a.id || selection);
          if (!n) return { ok: false, error: 'Node not found' };
          emitSignal(n, String(a.signal || ''));
          log('info', n.name, 'Emitted signal: ' + a.signal + '()');
          return { ok: true };
        }
        case 'node.disconnect': {
          const n = getNode(a.id);
          if (!n) return { ok: false, error: 'Node not found' };
          pushUndo('Disconnect ' + a.signal);
          n.connections = n.connections.filter((c) => !(c.signal === a.signal && c.target === a.target && c.method === a.method));
          bump();
          return { ok: true };
        }
        case 'node.add_group': {
          const n = getNode(a.id);
          if (!n) return { ok: false, error: 'Node not found' };
          if (!n.groups.includes(a.group)) { pushUndo('Add group'); n.groups.push(a.group); bump(); }
          return { ok: true };
        }
        case 'node.remove_group': {
          const n = getNode(a.id);
          if (!n) return { ok: false, error: 'Node not found' };
          pushUndo('Remove group');
          n.groups = n.groups.filter((g) => g !== a.group);
          bump();
          return { ok: true };
        }

        // Undo / Redo
        case 'edit.undo': {
          if (!undoStack.length) return { ok: false, error: 'Nothing to undo' };
          const cur = { label: undoStack[undoStack.length - 1].label, nodes: clone(nodes), selection, dirty: true };
          const prev = undoStack.pop();
          redoStack.push(cur);
          restoreHistory(prev);
          return { ok: true };
        }
        case 'edit.redo': {
          if (!redoStack.length) return { ok: false, error: 'Nothing to redo' };
          const cur = { label: redoStack[redoStack.length - 1].label, nodes: clone(nodes), selection, dirty: true };
          const next = redoStack.pop();
          undoStack.push(cur);
          restoreHistory(next);
          return { ok: true };
        }
        case 'edit.history_goto': {
          const idx = Math.max(0, Math.min(undoStack.length + redoStack.length, Number(a.index) || 0));
          while (undoStack.length > idx) command('edit.undo');
          while (undoStack.length < idx) command('edit.redo');
          return { ok: true };
        }

        // Modes & Tools
        case 'mode.2d': mode = '2d'; bump(); return { ok: true };
        case 'mode.3d': mode = '3d'; bump(); return { ok: true };
        case 'mode.materials': mode = 'materials'; bump(); return { ok: true };
        case 'mode.script': mode = 'script'; bump(); return { ok: true };
        case 'mode.flow': mode = 'flow'; bump(); return { ok: true };
        case 'mode.game': mode = 'game'; bump(); return { ok: true };
        case 'tool.select': tool = 'select'; bump(); return { ok: true };
        case 'tool.move': tool = 'move'; bump(); return { ok: true };
        case 'tool.rotate': tool = 'rotate'; bump(); return { ok: true };
        case 'tool.scale': tool = 'scale'; bump(); return { ok: true };
        case 'tool.local_space': localSpace = !localSpace; bump(); return { ok: true };
        case 'tool.snap': snapEnabled = !snapEnabled; bump(); return { ok: true };
        case 'view.ortho': camOrtho = !camOrtho; bump(); return { ok: true };
        case 'viewport.toggle_grid': showGrid = !showGrid; bump(); return { ok: true };
        case 'view.focus': {
          const n = getNode(selection);
          if (n) { camTarget = n.position.slice(); camDist = Math.max(3, Math.hypot(...n.scale) * 2.8); }
          else { camTarget = [0, 0.8, 0]; camDist = 9.5; }
          bump();
          return { ok: true };
        }
        case 'view.align': {
          const map = {
            '+x': [Math.PI / 2, 0.02], '-x': [-Math.PI / 2, 0.02],
            '+y': [0, Math.PI / 2 - 0.02], '-y': [0, -Math.PI / 2 + 0.02],
            '+z': [0, 0.02], '-z': [Math.PI, 0.02],
          };
          const p = map[a.axis];
          if (p) { camYaw = p[0]; camPitch = p[1]; bump(); }
          return { ok: true };
        }

        // Game
        case 'game.play': return startGame(false);
        case 'game.play_current': return startGame(true);
        case 'game.pause':
          if (playState === 'playing') playState = 'paused';
          else if (playState === 'paused') playState = 'playing';
          bump();
          return { ok: true };
        case 'game.step':
          if (playState !== 'stopped') { stepSimulation(1 / 60); bump(); }
          return { ok: true };
        case 'game.stop': return stopGame();

        // Scripts
        case 'script.compile':
          return compileScript(a.source || '');
        case 'script.debug':
          return createDebugSession(a.source || '', a.breakpoints || []);
        case 'script.save_file':
          if (!a.path) return { ok: false, error: 'Missing path' };
          writeFS(a.path, a.source || '', null);
          log('info', 'script', 'Saved ' + a.path);
          bump();
          return { ok: true };

        // Project
        case 'project.rename':
          projectName = String(a.name || projectName).trim() || projectName;
          bump();
          return { ok: true };
        case 'project.templates':
          return { ok: true, templates: clone(STARTER_TEMPLATES) };
        case 'project.new_template':
          return projectNewWithTemplate(a.name, a.templateId || 'empty_3d', { renderer: a.renderer, physics: a.physics });
        case 'project.set':
          settings[a.key] = a.value;
          if (a.key === 'physics/3d/backend') {
            physicsBackendActive = a.value;
            log('info', 'physics', 'Physics backend set to ' + a.value);
          }
          if (a.key === 'rendering/backend') {
            log('info', 'render', 'Renderer backend set to ' + a.value);
          }
          bump();
          return { ok: true };

        // Filesystem
        case 'fs.select':
          selectedFile = a.path || '';
          if (selectedFile) selection = 0;
          bump();
          return { ok: true };
        case 'fs.mkdir': {
          let p = String(a.path || '').trim();
          if (!p) return { ok: false, error: 'Path required' };
          if (!p.startsWith('res://')) p = 'res://' + p;
          if (!p.endsWith('/')) p += '/';
          writeFS(p, null, null);
          bump();
          return { ok: true };
        }
        case 'fs.write': {
          const p = String(a.path || '').trim();
          if (!p) return { ok: false, error: 'Path required' };
          if (a.base64) writeFS(p, null, b64Decode(a.base64));
          else writeFS(p, a.text || '', null);
          bump();
          return { ok: true };
        }
        case 'fs.read': {
          const f = files.get(a.path);
          if (!f) return { ok: false, error: 'File not found: ' + a.path };
          return { ok: true, text: f.text != null ? f.text : (f.bytes ? dec.decode(f.bytes) : '') };
        }
        case 'fs.delete':
          files.delete(a.path);
          if (selectedFile === a.path) selectedFile = '';
          bump();
          return { ok: true };
        case 'fs.rename': {
          const f = files.get(a.from);
          if (!f) return { ok: false, error: 'File not found' };
          files.delete(a.from);
          files.set(a.to, Object.assign(f, { type: inferFileType(a.to) }));
          selectedFile = a.to;
          bump();
          return { ok: true };
        }

        // Animation clips
        case 'anim.clip_create': {
          const name = String(a.name || ('Clip' + (animClips.length + 1))).trim();
          animClips.push({ name, length: Number(a.length) || 2.0, loop: true, tracks: [] });
          animPreview.clipIndex = animClips.length - 1;
          animPreview.time = 0;
          bump();
          return { ok: true, index: animPreview.clipIndex };
        }
        case 'anim.select':
          animPreview.clipIndex = Math.max(0, Math.min(animClips.length - 1, Number(a.index) || 0));
          animPreview.time = 0;
          bump();
          return { ok: true };
        case 'anim.seek':
          animPreview.time = Math.max(0, Number(a.time) || 0);
          sampleClip(animClips[animPreview.clipIndex], animPreview.time);
          bump();
          return { ok: true };
        case 'anim.play':
          animPreview.playing = !animPreview.playing;
          bump();
          return { ok: true };
        case 'anim.keyframe': {
          const clip = animClips[animPreview.clipIndex];
          const n = getNode(a.id || selection);
          if (!clip || !n) return { ok: false, error: 'Select a node and animation clip' };
          const prop = a.prop || 'position';
          const val = (n[prop] || [0, 0, 0]).slice();
          const t = Number(a.time !== undefined ? a.time : animPreview.time) || 0;
          let tr = clip.tracks.find((x) => x.nodeName === n.name && x.prop === prop);
          if (!tr) { tr = { nodeName: n.name, prop, keys: [] }; clip.tracks.push(tr); }
          tr.keys = tr.keys.filter((k) => Math.abs(k.t - t) > 0.01);
          tr.keys.push({ t, v: val });
          tr.keys.sort((x, y) => x.t - y.t);
          if (t > clip.length) clip.length = Math.ceil(t * 2) / 2;
          dirty = true;
          bump();
          return { ok: true };
        }

        // Panel layout
        case 'panel.toggle': {
          const p = layout.find((x) => x.name === a.name);
          if (!p) return { ok: false, error: 'Unknown panel: ' + a.name };
          p.visible = a.visible !== undefined ? !!a.visible : !p.visible;
          if (p.visible) {
            for (const q of layout) if (q.dock === p.dock) q.active = (q.name === p.name);
          }
          bump();
          return { ok: true };
        }
        case 'panel.activate': {
          const p = layout.find((x) => x.name === a.name);
          if (!p) return { ok: false, error: 'Unknown panel: ' + a.name };
          p.visible = true;
          for (const q of layout) if (q.dock === p.dock) q.active = (q.name === p.name);
          if (docks[p.dock]) docks[p.dock].collapsed = false;
          bump();
          return { ok: true };
        }
        case 'panel.move': {
          const p = layout.find((x) => x.name === a.name);
          if (!p) return { ok: false, error: 'Unknown panel: ' + a.name };
          p.dock = a.dock || p.dock;
          p.visible = true;
          const peers = layout.filter((x) => x.dock === p.dock && x.name !== p.name).sort((x, y) => x.order - y.order);
          let idx = peers.length;
          if (a.before) { const bi = peers.findIndex((x) => x.name === a.before); if (bi >= 0) idx = bi; }
          peers.splice(idx, 0, p);
          peers.forEach((x, i) => { x.order = i; x.active = (x.name === p.name); });
          bump();
          return { ok: true };
        }
        case 'panel.dock': {
          const d = docks[a.dock];
          if (!d) return { ok: false, error: 'Unknown dock: ' + a.dock };
          if (a.size !== undefined) d.size = Number(a.size);
          if (a.collapsed !== undefined) d.collapsed = !!a.collapsed;
          bump();
          return { ok: true };
        }
        case 'panel.reset':
          layout = defaultPanels();
          docks = defaultDocks();
          bump();
          return { ok: true };
        case 'layout.preset': {
          const pr = a.preset || a.name || 'default';
          if (pr === 'lookdev') {
            docks.left.collapsed = false; docks.left.size = 240;
            docks.right.collapsed = false; docks.right.size = 340;
            docks.bottom.collapsed = true;
            const ep = layout.find((x) => x.name === 'environment');
            if (ep) {
              ep.dock = 'right'; ep.visible = true;
              for (const q of layout) if (q.dock === 'right') q.active = (q.name === 'environment');
            }
          } else if (pr === 'wide') {
            docks.left.collapsed = true;
            docks.right.collapsed = false; docks.right.size = 300;
            docks.bottom.collapsed = true;
          } else if (pr === 'compact') {
            docks.left.collapsed = true;
            docks.right.collapsed = true;
            docks.bottom.collapsed = true;
          } else {
            layout = defaultPanels();
            docks = defaultDocks();
          }
          bump();
          return { ok: true };
        }

        // Environment, GI & Path Tracing
        case 'env.preset': {
          const pr = a.preset || 'clear_day';
          if (H) {
            env = H.applyEnvPreset(clone(env), pr);
            giSummary = H.evaluateGIKernel(env);
          }
          syncEnvToWorldNodes();
          if (a.syncSun !== false) syncSunToDirectionalLights();
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'env.set': {
          if (H) {
            env = H.sanitizeEnvironment(a, env);
            giSummary = H.evaluateGIKernel(env);
          } else {
            Object.assign(env, a);
          }
          syncEnvToWorldNodes();
          if (a.syncSun) syncSunToDirectionalLights();
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'env.sync_sun': {
          syncSunToDirectionalLights();
          dirty = true;
          log('info', 'environment', 'Synced Sun elevation/azimuth & color to DirectionalLight3D.');
          bump();
          return { ok: true };
        }
        case 'env.bake_gi': {
          if (H) giSummary = H.evaluateGIKernel(env);
          log('info', 'gi', 'Baked GI (' + env.giMode + ', ' + giSummary.bounces + ' bounces, indirect=' + giSummary.totalIndirectEnergy + ').');
          bump();
          return { ok: true };
        }

        // Layered PBR Material Maker (TextureCraft + MaterialCraft)
        case 'mat.select': {
          const m = materials.find((x) => x.id === a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          activeMaterialId = m.id;
          bump();
          return { ok: true };
        }
        case 'mat.new': {
          const mid = 'mat_' + (Date.now().toString(36)) + '_' + (materials.length + 1);
          const m = H ? H.createMaterial(a.preset || 'clean_pbr', mid, a.name || '') : { id: mid, name: a.name || 'Material', layers: [], version: 1 };
          materials.push(m);
          activeMaterialId = mid;
          dirty = true;
          bump();
          return { ok: true, id: mid };
        }
        case 'mat.preset': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const fresh = H ? H.createMaterial(a.preset || 'clean_pbr', m.id, a.name || '') : m;
          fresh.version = (m.version || 1) + 1;
          Object.assign(m, fresh);
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.update': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          if (a.name !== undefined) m.name = String(a.name).trim() || m.name;
          if (a.uvScale !== undefined) m.uvScale = Math.max(0.25, Math.min(20, Number(a.uvScale) || 1));
          if (a.normalStrength !== undefined) m.normalStrength = Math.max(0, Math.min(6, Number(a.normalStrength) || 0));
          if (a.aoStrength !== undefined) m.aoStrength = Math.max(0, Math.min(2, Number(a.aoStrength) || 0));
          if (Array.isArray(a.emissive)) m.emissive = a.emissive.slice(0, 3).map(Number);
          if (a.emissiveEnergy !== undefined) m.emissiveEnergy = Math.max(0, Math.min(8, Number(a.emissiveEnergy) || 0));
          if (a.useGraph !== undefined) m.useGraph = !!a.useGraph;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.graph.replace': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          if (Array.isArray(a.nodes)) m.graphNodes = JSON.parse(JSON.stringify(a.nodes));
          if (Array.isArray(a.wires)) m.graphWires = JSON.parse(JSON.stringify(a.wires));
          if (a.useGraph !== undefined) m.useGraph = !!a.useGraph;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.graph.preset': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const GE = typeof FMMaterialGraphEngine !== 'undefined' ? FMMaterialGraphEngine : null;
          if (!GE) return { ok: false, error: 'Graph engine unavailable' };
          const g = GE.createGraph(a.preset || 'clean_pbr');
          m.graphNodes = g.nodes;
          m.graphWires = g.wires;
          m.useGraph = true;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.graph.add': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const GE = typeof FMMaterialGraphEngine !== 'undefined' ? FMMaterialGraphEngine : null;
          if (!GE) return { ok: false, error: 'Graph engine unavailable' };
          const g = GE.normalizeGraph({ nodes: m.graphNodes, wires: m.graphWires });
          const node = GE.addNode(g, a.kind || 'FBMNoise', a.x, a.y);
          m.graphNodes = g.nodes;
          m.graphWires = g.wires;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true, id: node.id };
        }
        case 'mat.graph.update': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          if (!Array.isArray(m.graphNodes)) return { ok: false, error: 'No graph nodes' };
          const n = m.graphNodes.find((x) => x.id === a.nodeId);
          if (!n) return { ok: false, error: 'Graph node not found' };
          if (a.title !== undefined) n.title = String(a.title);
          if (a.x !== undefined) n.x = Number(a.x);
          if (a.y !== undefined) n.y = Number(a.y);
          if (a.params && typeof a.params === 'object') {
            n.params = Object.assign({}, n.params || {}, JSON.parse(JSON.stringify(a.params)));
          }
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.graph.remove': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const GE = typeof FMMaterialGraphEngine !== 'undefined' ? FMMaterialGraphEngine : null;
          if (!GE) return { ok: false, error: 'Graph engine unavailable' };
          const g = GE.normalizeGraph({ nodes: m.graphNodes, wires: m.graphWires });
          if (!GE.removeNode(g, a.nodeId)) return { ok: false, error: 'Cannot remove Output node' };
          m.graphNodes = g.nodes;
          m.graphWires = g.wires;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.graph.connect': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const GE = typeof FMMaterialGraphEngine !== 'undefined' ? FMMaterialGraphEngine : null;
          if (!GE) return { ok: false, error: 'Graph engine unavailable' };
          const g = GE.normalizeGraph({ nodes: m.graphNodes, wires: m.graphWires });
          const res = GE.connectWire(g, a.from, a.out || 'out', a.to, a.in || 'in');
          if (!res.ok) return res;
          m.graphNodes = g.nodes;
          m.graphWires = g.wires;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.graph.disconnect': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const GE = typeof FMMaterialGraphEngine !== 'undefined' ? FMMaterialGraphEngine : null;
          if (!GE) return { ok: false, error: 'Graph engine unavailable' };
          const g = GE.normalizeGraph({ nodes: m.graphNodes, wires: m.graphWires });
          GE.disconnectWire(g, a.to, a.in);
          m.graphNodes = g.nodes;
          m.graphWires = g.wires;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.layer.add': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const lid = 'l_' + Date.now().toString(36) + '_' + (m.layers.length + 1);
          m.layers.push({
            id: lid,
            name: a.name || ('Layer ' + (m.layers.length + 1)),
            enabled: true,
            pattern: a.pattern || 'fbm',
            blendMode: a.blendMode || 'normal',
            maskType: a.maskType || 'none',
            opacity: a.opacity !== undefined ? Number(a.opacity) : 0.85,
            scale: Number(a.scale) || 4.0,
            maskThreshold: Number(a.maskThreshold ?? 0.45),
            maskSoftness: Number(a.maskSoftness ?? 0.2),
            color: Array.isArray(a.color) ? a.color.slice() : [0.55, 0.72, 0.88],
            roughness: Number(a.roughness ?? 0.45),
            metallic: Number(a.metallic ?? 0.05),
            height: Number(a.height ?? 0.6),
            ao: Number(a.ao ?? 0.9),
          });
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true, id: lid };
        }
        case 'mat.layer.update': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const L = m.layers.find((x) => x.id === a.layerId) || (Number.isInteger(a.index) ? m.layers[a.index] : null);
          if (!L) return { ok: false, error: 'Layer not found' };
          const patch = a.patch || a;
          for (const k of ['name', 'enabled', 'pattern', 'blendMode', 'maskType', 'opacity', 'scale', 'maskThreshold', 'maskSoftness', 'roughness', 'metallic', 'height', 'ao']) {
            if (patch[k] !== undefined) L[k] = patch[k];
          }
          if (patch.visible !== undefined) L.enabled = !!patch.visible;
          if (patch.uvScale !== undefined) L.scale = Number(patch.uvScale) || L.scale;
          if (Array.isArray(patch.color)) L.color = patch.color.slice(0, 3).map(Number);
          else if (Array.isArray(patch.baseColor)) L.color = patch.baseColor.slice(0, 3).map(Number);
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.layer.remove': {
          const m = findMaterial(a.id);
          if (!m || m.layers.length <= 1) return { ok: false, error: 'Material must keep at least 1 layer' };
          if (a.layerId && m.layers.some((x) => x.id === a.layerId)) {
            m.layers = m.layers.filter((x) => x.id !== a.layerId);
          } else if (Number.isInteger(a.index) && a.index >= 0 && a.index < m.layers.length) {
            m.layers.splice(a.index, 1);
          }
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.layer.move': {
          const m = findMaterial(a.id);
          if (!m) return { ok: false, error: 'Material not found' };
          const idx = m.layers.findIndex((x) => x.id === a.layerId);
          const nextIdx = idx + (Number(a.dir ?? a.delta) || 0);
          if (idx < 0 || nextIdx < 0 || nextIdx >= m.layers.length) return { ok: false, error: 'Cannot move layer' };
          const tmp = m.layers[idx];
          m.layers[idx] = m.layers[nextIdx];
          m.layers[nextIdx] = tmp;
          m.version = (m.version || 1) + 1;
          dirty = true;
          bump();
          return { ok: true };
        }
        case 'mat.apply': {
          const m = findMaterial(a.id || a.materialId);
          const n = getNode(a.nodeId || selection);
          if (!m || !n) return { ok: false, error: 'Select a 3D node and material first' };
          pushUndo('Apply material ' + m.name);
          n.materialId = m.id;
          if (m.layers[0] && Array.isArray(m.layers[0].color)) n.color = m.layers[0].color.slice();
          dirty = true;
          bump();
          log('info', 'material', 'Applied "' + m.name + '" to ' + n.name);
          return { ok: true };
        }

        default:
          return { ok: false, error: 'Unknown command: ' + id };
      }
    }

    // ---------------------------------------------------------------- Snapshot
    function snapshot() {
      const ord = orderedNodes();
      const selNode = selection ? getNode(selection) : null;
      let inspector = null;
      if (selNode) {
        const compiled = selNode.script ? compileScript(selNode.script) : { errors: [], functions: [], compiled: false };
        const rb = runtimeBodies.get(selNode.id);
        inspector = {
          kind: 'node',
          id: selNode.id,
          name: selNode.name,
          type: selNode.type,
          inherits: inheritsChain(selNode.type),
          visible: selNode.visible,
          position: selNode.position.slice(),
          rotation: selNode.rotation.slice(),
          scale: selNode.scale.slice(),
          mesh: selNode.mesh || '',
          shape: selNode.shape || '',
          gltfPath: selNode.gltfPath || '',
          color: (selNode.color || [0.8, 0.8, 0.8]).slice(),
          mass: selNode.mass ?? 1,
          friction: selNode.friction ?? 0.5,
          restitution: selNode.restitution ?? 0.35,
          fov: selNode.fov ?? 60,
          zoom: selNode.zoom ?? 1.0,
          energy: selNode.energy ?? 1.4,
          skyPreset: selNode.skyPreset || 'studio',
          sunElevation: selNode.sunElevation ?? 28,
          bloomIntensity: selNode.bloomIntensity ?? 0.25,
          exposure: selNode.exposure ?? 1.08,
          fogDensity: selNode.fogDensity ?? 0.0,
          waitTime: selNode.waitTime ?? 1.0,
          oneShot: !!selNode.oneShot,
          autostart: selNode.autostart !== false,
          text: selNode.text || '',
          value: selNode.value ?? 0,
          health: selNode.health ?? 100,
          maxHealth: selNode.maxHealth ?? 100,
          materialId: selNode.materialId || '',
          script: selNode.script || '',
          scriptErrors: compiled.errors,
          scriptStats: { functions: compiled.functions.length, compiled: compiled.compiled },
          signals: nodeSignals(selNode.type),
          signalGroups: nodeSignalsGrouped(selNode.type),
          connections: (selNode.connections || []).map((c) => ({
            signal: c.signal,
            target: c.target,
            targetName: (getNode(c.target) || {}).name || '?',
            method: c.method,
          })),
          groups: (selNode.groups || []).slice(),
          runtime: rb ? { body: rb.body, velocity: rb.vel.slice(), angularVelocity: rb.angVel.slice(), sleeping: !!rb.sleeping } : null,
        };
      } else if (selectedFile && files.has(selectedFile)) {
        const f = files.get(selectedFile);
        inspector = {
          kind: 'file',
          path: selectedFile,
          type: f.type,
          size: f.bytes ? f.bytes.length : 0,
          assetId: f.assetId,
          refCount: 0,
          text: f.text != null ? f.text.slice(0, 4000) : null,
        };
      }

      const fileList = [];
      for (const [path, f] of files.entries()) {
        fileList.push({ path, dir: f.dir, type: f.type, size: f.bytes ? f.bytes.length : 0 });
      }
      const scriptCount = nodes.filter((n) => n.script && n.script.trim()).length;
      const drawCount = nodes.filter((n) => n.visible && (n.mesh || n.gltfPath)).length;

      return {
        version: stateVer,
        engine: 'FM Engine 4.8 (Web Preview · ' + (settings['rendering/backend'] || 'three').toUpperCase() + ' + ' + (physicsBackendActive || 'fm-ref').toUpperCase() + ')',
        mode,
        tool,
        localSpace,
        snap: snapEnabled,
        snapTranslate,
        snapRotate,
        snapScale,
        playState,
        runTime,
        playScore,
        playerGrounded,
        scenePath,
        sceneTitle: scenePath ? scenePath.slice(6) : (nodes.length ? nodes[0].name : '[empty]'),
        dirty,
        selection,
        selectedFile,
        nodes: ord.map(({ node, depth, childCount }) => ({
          id: node.id, name: node.name, type: node.type, depth, children: childCount,
          visible: node.visible, script: !!node.script, signals: (node.connections || []).length, groups: (node.groups || []).length,
        })),
        inspector,
        history: {
          undo: undoStack.map((u) => u.label),
          redo: redoStack.map((r) => r.label),
        },
        layout: clone(layout),
        docks: clone(docks),
        files: fileList,
        camera: { ortho: camOrtho, yaw: camYaw, pitch: camPitch, dist: camDist, target: camTarget.slice() },
        display: { grid: showGrid },
        project: { name: projectName, settings: clone(settings) },
        environment: clone(env),
        giSummary: clone(giSummary),
        env: Object.assign(clone(env), { gi: clone(giSummary) }),
        materials: clone(materials),
        activeMaterialId,
        nodeTypes: NODE_TYPES,
        meshes: MESHES.map((m) => m.name),
        animClips: clone(animClips),
        animPreview: clone(animPreview),
        stats: { nodes: nodes.length, draws: drawCount, bodies: runtimeBodies.size, scripts: scriptCount, undo: undoStack.length, fps },
        profiler:
          'Renderer backend:  ' + (settings['rendering/backend'] || 'three') + '\n' +
          'Physics backend:   ' + physicsStatusNote + '\n' +
          'Physics step:      ' + lastPhysicsStepMs.toFixed(2) + ' ms\n' +
          'Script VM step:    ' + lastScriptMs.toFixed(2) + ' ms\n' +
          'RHI stream words:  ' + lastStreamWords + '\n' +
          'GI mode/bounces:   ' + env.giMode + ' (' + giSummary.bounces + ' bounces, E=' + giSummary.totalIndirectEnergy + ')\n' +
          'Undo history:      ' + undoStack.length + ' / 60',
        physicsDebug: physicsStatusNote + ' · ' + runtimeBodies.size + ' active bodies',
      };
    }

    function palette() {
      return [
        { id: 'scene.new', label: 'New Scene', category: 'Scene' },
        { id: 'node.create', label: 'Add MeshInstance3D', category: 'Node' },
        { id: 'edit.undo', label: 'Undo', category: 'Edit' },
        { id: 'edit.redo', label: 'Redo', category: 'Edit' },
        { id: 'game.play', label: 'Run Project', category: 'Debug' },
        { id: 'game.stop', label: 'Stop Game', category: 'Debug' },
        { id: 'tool.select', label: 'Tool: Select', category: 'Tool' },
        { id: 'tool.move', label: 'Tool: Move', category: 'Tool' },
        { id: 'tool.rotate', label: 'Tool: Rotate', category: 'Tool' },
        { id: 'tool.scale', label: 'Tool: Scale', category: 'Tool' },
        { id: 'view.focus', label: 'Focus Selection', category: 'View' },
        { id: 'view.ortho', label: 'Toggle Orthogonal', category: 'View' },
        { id: 'viewport.toggle_grid', label: 'Toggle Grid', category: 'View' },
        { id: 'env.bake_gi', label: 'Bake GI & Probes', category: 'Environment' },
        { id: 'env.sync_sun', label: 'Sync Sun to DirectionalLight3D', category: 'Environment' },
        { id: 'mode.2d', label: 'Workspace: 2D', category: 'Mode' },
        { id: 'mode.3d', label: 'Workspace: 3D', category: 'Mode' },
        { id: 'mode.materials', label: 'Workspace: Materials', category: 'Mode' },
        { id: 'mode.script', label: 'Workspace: Script', category: 'Mode' },
        { id: 'mode.flow', label: 'Workspace: FM Flow', category: 'Mode' },
        { id: 'mode.game', label: 'Workspace: Game', category: 'Mode' },
        { id: 'panel.reset', label: 'Reset Dock Layout', category: 'Editor' },
      ];
    }

    // ---------------------------------------------------------------- Camera & Picking
    function updateCamera(w, h) {
      vpW = Math.max(1, w);
      vpH = Math.max(1, h);
      const aspect = vpW / vpH;
      if (mode === 'game') {
        const camNode = nodes.find((n) => n.type === 'Camera3D' && n.visible);
        if (camNode) {
          const wm = worldMatrix(camNode);
          lastEye = [wm[12], wm[13], wm[14]];
          const fwd = v3norm(m4transformDir(wm, [0, 0, -1]));
          const up = v3norm(m4transformDir(wm, [0, 1, 0]));
          lastView = m4lookAt(lastEye, v3add(lastEye, fwd), up);
          lastProj = m4persp(camNode.fov || 60, aspect, 0.1, 200);
        } else {
          lastEye = [5, 3.5, 7];
          lastView = m4lookAt(lastEye, [0, 0.8, 0], [0, 1, 0]);
          lastProj = m4persp(60, aspect, 0.1, 200);
        }
      } else if (mode === '2d') {
        const hs = 5 / cam2dZoom;
        lastEye = [cam2dOffset[0], cam2dOffset[1], 10];
        lastView = m4lookAt(lastEye, [cam2dOffset[0], cam2dOffset[1], 0], [0, 1, 0]);
        lastProj = m4ortho(-hs * aspect, hs * aspect, -hs, hs, 0.1, 100);
      } else {
        const cp = Math.cos(camPitch), sp = Math.sin(camPitch);
        const cy = Math.cos(camYaw), sy = Math.sin(camYaw);
        lastEye = [camTarget[0] + camDist * cp * sy, camTarget[1] + camDist * sp, camTarget[2] + camDist * cp * cy];
        lastView = m4lookAt(lastEye, camTarget, [0, 1, 0]);
        if (camOrtho) {
          const hs = camDist * 0.45;
          lastProj = m4ortho(-hs * aspect, hs * aspect, -hs, hs, 0.05, 300);
        } else {
          lastProj = m4persp(55, aspect, 0.05, 300);
        }
      }
      lastViewProj = m4mul(lastProj, lastView);
    }

    function rayBoxLocal(ro, rd, hx, hy, hz) {
      let tmin = -1e9, tmax = 1e9;
      const axes = [[ro[0], rd[0], hx], [ro[1], rd[1], hy], [ro[2], rd[2], hz]];
      for (let i = 0; i < 3; i++) {
        const o = axes[i][0], d = axes[i][1], h = axes[i][2];
        if (Math.abs(d) < 1e-8) {
          if (o < -h || o > h) return -1;
        } else {
          let t1 = (-h - o) / d;
          let t2 = (h - o) / d;
          if (t1 > t2) { const tmp = t1; t1 = t2; t2 = tmp; }
          if (t1 > tmin) tmin = t1;
          if (t2 < tmax) tmax = t2;
          if (tmin > tmax) return -1;
        }
      }
      return tmin > 0 ? tmin : (tmax > 0 ? tmax : -1);
    }

    function pick(px, py) {
      updateCamera(vpW, vpH);
      const nx = (px / vpW) * 2 - 1;
      const ny = 1 - (py / vpH) * 2;
      const invVP = m4inv(lastViewProj);
      const p0 = m4transformPt(invVP, [nx, ny, -1]);
      const p1 = m4transformPt(invVP, [nx, ny, 1]);
      const dir = v3norm(v3sub(p1, p0));
      let bestId = 0, bestT = 1e9;
      const pickableHelpers = HELPER_3D_TYPES;
      const flat2d = new Set(['quad', 'triangle', 'circle', 'polygon', 'star', 'diamond']);
      for (const n of nodes) {
        if (!n.visible) continue;
        const hasMesh = !!(n.mesh || n.gltfPath);
        if (!hasMesh && !pickableHelpers.has(n.type)) continue;
        const wm = worldMatrix(n);
        const invWM = m4inv(wm);
        const lo = m4transformPt(invWM, p0);
        // Keep ldir unnormalized so returned t equals world-space ray distance.
        const ld = m4transformDir(invWM, dir);
        let hx = 0.5, hy = 0.5, hz = 0.5;
        if (!hasMesh) {
          if (n.type === 'CollisionShape3D' || n.type === 'Area3D') { hx = 0.5; hy = 0.5; hz = 0.5; }
          else { hx = 0.35; hy = 0.35; hz = 0.35; }
        } else if (n.mesh === 'plane') {
          hy = 0.06;
        } else if (flat2d.has(n.mesh)) {
          hz = 0.06;
        }
        const t = rayBoxLocal(lo, ld, hx, hy, hz);
        if (t > 0 && t < bestT) {
          bestT = t;
          bestId = n.id;
        }
      }
      return bestId;
    }

    function pointer(kind, x, y, button, mods) {
      const shift = !!(mods & 1);
      if (kind === 0) {
        if (mode === 'game' || mode === 'script' || mode === 'flow') return false;
        if (button === 0) {
          const hit = pick(x, y);
          if (hit !== selection) { selection = hit; bump(); return true; }
          drag = { type: 'orbit', x, y, yaw: camYaw, pitch: camPitch, target: camTarget.slice(), off: cam2dOffset.slice() };
          return false;
        }
        if (button === 1 || button === 2) {
          drag = { type: shift ? 'pan' : 'orbit', x, y, yaw: camYaw, pitch: camPitch, target: camTarget.slice(), off: cam2dOffset.slice() };
        }
        return false;
      }
      if (kind === 1 && drag) {
        const dx = x - drag.x, dy = y - drag.y;
        if (mode === '2d') {
          const ox = drag.off ? drag.off[0] : cam2dOffset[0];
          const oy = drag.off ? drag.off[1] : cam2dOffset[1];
          cam2dOffset[0] = ox - dx * 0.015 / cam2dZoom;
          cam2dOffset[1] = oy + dy * 0.015 / cam2dZoom;
        } else if (drag.type === 'orbit') {
          camYaw = drag.yaw - dx * 0.0065;
          camPitch = Math.max(-1.5, Math.min(1.5, drag.pitch + dy * 0.0065));
        } else {
          const right = [Math.cos(camYaw), 0, -Math.sin(camYaw)];
          const up = [0, 1, 0];
          const k = camDist * 0.0018;
          camTarget = [
            drag.target[0] - right[0] * dx * k + up[0] * dy * k,
            drag.target[1] + dy * k,
            drag.target[2] - right[2] * dx * k,
          ];
        }
        return false;
      }
      if (kind === 2) { drag = null; }
      return false;
    }

    function wheel(_x, _y, delta) {
      if (mode === '2d') cam2dZoom = Math.max(0.2, Math.min(5, cam2dZoom * (delta > 0 ? 0.9 : 1.1)));
      else camDist = Math.max(1.2, Math.min(80, camDist * (delta > 0 ? 1.12 : 0.89)));
    }

    function zoomBy(factor) {
      if (!Number.isFinite(factor) || factor <= 0) return;
      if (mode === '2d') cam2dZoom = Math.max(0.2, Math.min(5, cam2dZoom / factor));
      else camDist = Math.max(1.2, Math.min(80, camDist * factor));
    }

    function orbitBy(dx, dy) {
      if (mode === 'game' || mode === 'script' || mode === 'flow' || mode === '2d') return;
      camYaw -= dx * 0.0065;
      camPitch = Math.max(-1.5, Math.min(1.5, camPitch + dy * 0.0065));
    }

    function panBy(dx, dy) {
      if (mode === 'game' || mode === 'script' || mode === 'flow') return;
      if (mode === '2d') {
        cam2dOffset[0] -= dx * 0.015 / cam2dZoom;
        cam2dOffset[1] += dy * 0.015 / cam2dZoom;
        return;
      }
      const cy = Math.cos(camYaw), sy = Math.sin(camYaw);
      const cp = Math.cos(camPitch), sp = Math.sin(camPitch);
      // Camera right & camera up vectors for screen-aligned panning
      const right = [cy, 0, -sy];
      const up = [-sy * sp, cp, -cy * sp];
      const k = camDist * 0.0018;
      camTarget = [
        camTarget[0] - right[0] * dx * k + up[0] * dy * k,
        camTarget[1] - right[1] * dx * k + up[1] * dy * k,
        camTarget[2] - right[2] * dx * k + up[2] * dy * k,
      ];
    }

    function key(code, down) {
      const name = KEY_NAMES[code];
      if (!name) return;
      if (down) activeKeys.add(name);
      else activeKeys.delete(name);
    }

    function tick(dt) {
      fpsAccum += dt; fpsFrames++;
      if (fpsAccum >= 0.4) { fps = fpsFrames / fpsAccum; fpsAccum = 0; fpsFrames = 0; }
      if (playState === 'playing') stepSimulation(Math.min(0.05, dt));
      if (animPreview.playing && animClips[animPreview.clipIndex]) {
        const clip = animClips[animPreview.clipIndex];
        animPreview.time += dt;
        if (clip.loop && animPreview.time > clip.length) animPreview.time -= clip.length;
        sampleClip(clip, animPreview.time);
      }
    }

    // ---------------------------------------------------------------- RHI Command Stream Encoder
    function pushLine(arr, ptr, x1, y1, z1, x2, y2, z2, r, g, b, a) {
      arr[ptr] = x1; arr[ptr + 1] = y1; arr[ptr + 2] = z1; arr[ptr + 3] = r; arr[ptr + 4] = g; arr[ptr + 5] = b; arr[ptr + 6] = a;
      arr[ptr + 7] = x2; arr[ptr + 8] = y2; arr[ptr + 9] = z2; arr[ptr + 10] = r; arr[ptr + 11] = g; arr[ptr + 12] = b; arr[ptr + 13] = a;
      return ptr + 14;
    }

    function render(w, h) {
      updateCamera(w, h);
      const cc = settings['rendering/environment/default_clear_color'] || [0.11, 0.13, 0.17];
      const lightNode = nodes.find((n) => n.type === 'DirectionalLight3D' && n.visible);
      let lightDir = [0.55, 0.72, 0.42], lightColor = [1.0, 0.96, 0.88], lightEnergy = 1.4;
      if (lightNode) {
        const lm = eulerToMat4([0, 0, 0], lightNode.rotation, [1, 1, 1]);
        lightDir = v3norm(m4transformDir(lm, [0, 0, 1]));
        lightColor = lightNode.color || lightColor;
        lightEnergy = lightNode.energy ?? 1.4;
      }

      camBuf.set(lastView, 0);
      camBuf.set(lastProj, 16);
      camBuf[32] = lastEye[0]; camBuf[33] = lastEye[1]; camBuf[34] = lastEye[2]; camBuf[35] = camOrtho || mode === '2d' ? 1 : 0;
      camBuf[36] = lightDir[0]; camBuf[37] = lightDir[1]; camBuf[38] = lightDir[2]; camBuf[39] = lightEnergy;
      camBuf[40] = lightColor[0]; camBuf[41] = lightColor[1]; camBuf[42] = lightColor[2]; camBuf[43] = lightNode ? 1 : 0;
      camBuf[44] = cc[0]; camBuf[45] = cc[1]; camBuf[46] = cc[2]; camBuf[47] = 1;
      camBuf[51] = mode === '2d' ? 1 : mode === 'game' ? 2 : 0;
      camBuf[52] = vpW; camBuf[53] = vpH;

      // Draws
      const drawable = nodes.filter((n) => n.visible && n.mesh && MESH_INDEX[n.mesh] !== undefined);
      if (drawBuf.length < drawable.length * DRAW_STRIDE) drawBuf = new Float32Array(drawable.length * DRAW_STRIDE * 2);
      drawable.forEach((n, idx) => {
        const o = idx * DRAW_STRIDE;
        drawBuf.set(worldMatrix(n), o);
        const col = n.color || [0.8, 0.8, 0.8];
        drawBuf[o + 16] = col[0]; drawBuf[o + 17] = col[1]; drawBuf[o + 18] = col[2]; drawBuf[o + 19] = 1;
        drawBuf[o + 20] = MESH_INDEX[n.mesh];
        drawBuf[o + 21] = (n.id === selection && mode !== 'game') ? 1 : 0;
        drawBuf[o + 22] = n.type === 'Sprite2D' ? 1 : 0;
        drawBuf[o + 23] = 0;
      });
      lastDrawCount = drawable.length;

      // Lines (grid + axes + editor Camera3D / Light3D / Helper icons — NEVER in game mode)
      let lp = 0;
      const needLine = (extraVerts) => {
        const need = lp + extraVerts * 7;
        if (need > lineBuf.length) {
          const next = new Float32Array(Math.max(lineBuf.length * 2, need + LINE_STRIDE * 256));
          next.set(lineBuf);
          lineBuf = next;
        }
      };
      const pushMatLine = (m, x1, y1, z1, x2, y2, z2, r, g, b, a) => {
        needLine(2);
        const ax = m[0] * x1 + m[4] * y1 + m[8] * z1 + m[12];
        const ay = m[1] * x1 + m[5] * y1 + m[9] * z1 + m[13];
        const az = m[2] * x1 + m[6] * y1 + m[10] * z1 + m[14];
        const bx = m[0] * x2 + m[4] * y2 + m[8] * z2 + m[12];
        const by = m[1] * x2 + m[5] * y2 + m[9] * z2 + m[13];
        const bz = m[2] * x2 + m[6] * y2 + m[10] * z2 + m[14];
        lp = pushLine(lineBuf, lp, ax, ay, az, bx, by, bz, r, g, b, a);
      };
      if (showGrid && mode !== 'game') {
        const half = 10;
        needLine((half * 2 + 1) * 4);
        for (let i = -half; i <= half; i++) {
          const major = i === 0;
          const c = major ? 0.36 : 0.25;
          if (mode === '2d') {
            lp = pushLine(lineBuf, lp, i, -half, 0, i, half, 0, major ? 0.32 : c, major ? 0.56 : c, major ? 0.32 : c, 0.6);
            lp = pushLine(lineBuf, lp, -half, i, 0, half, i, 0, major ? 0.62 : c, major ? 0.28 : c, major ? 0.28 : c, 0.6);
          } else {
            lp = pushLine(lineBuf, lp, i, 0, -half, i, 0, half, i === 0 ? 0.25 : c, i === 0 ? 0.45 : c, i === 0 ? 0.85 : c, i === 0 ? 0.9 : 0.45);
            lp = pushLine(lineBuf, lp, -half, 0, i, half, 0, i, i === 0 ? 0.88 : c, i === 0 ? 0.28 : c, i === 0 ? 0.28 : c, i === 0 ? 0.9 : 0.45);
          }
        }
      }
      if (mode !== 'game') {
        for (const n of nodes) {
          if (!n.visible || n.mesh || n.gltfPath) continue;
          if (!HELPER_3D_TYPES.has(n.type) && n.id !== selection) continue;
          const wm = worldMatrix(n);
          const isSel = n.id === selection;
          if (n.type === 'Camera3D' || n.type === 'XRCamera3D') {
            const cr = isSel ? 1.0 : 0.82, cg = isSel ? 0.72 : 0.64, cb = isSel ? 0.30 : 1.0;
            // Box body
            const hx = 0.32, hy = 0.22, hz = 0.30;
            const c = [[-hx,-hy,-hz],[hx,-hy,-hz],[hx,hy,-hz],[-hx,hy,-hz],[-hx,-hy,hz],[hx,-hy,hz],[hx,hy,hz],[-hx,hy,hz]];
            for (const [i0, i1] of [[0,1],[1,2],[2,3],[3,0],[4,5],[5,6],[6,7],[7,4],[0,4],[1,5],[2,6],[3,7]]) {
              pushMatLine(wm, c[i0][0], c[i0][1], c[i0][2], c[i1][0], c[i1][1], c[i1][2], cr, cg, cb, 0.95);
            }
            // Frustum pyramid + UP triangle pointing -Z
            const d = 1.65, hw = 0.78, hh = 0.48;
            pushMatLine(wm, 0, 0, -hz, -hw, hh, -d, cr, cg, cb, 0.9);
            pushMatLine(wm, 0, 0, -hz, hw, hh, -d, cr, cg, cb, 0.9);
            pushMatLine(wm, 0, 0, -hz, hw, -hh, -d, cr, cg, cb, 0.9);
            pushMatLine(wm, 0, 0, -hz, -hw, -hh, -d, cr, cg, cb, 0.9);
            pushMatLine(wm, -hw, hh, -d, hw, hh, -d, cr, cg, cb, 0.95);
            pushMatLine(wm, hw, hh, -d, hw, -hh, -d, cr, cg, cb, 0.95);
            pushMatLine(wm, hw, -hh, -d, -hw, -hh, -d, cr, cg, cb, 0.95);
            pushMatLine(wm, -hw, -hh, -d, -hw, hh, -d, cr, cg, cb, 0.95);
            pushMatLine(wm, -0.24, hh + 0.08, -d, 0.24, hh + 0.08, -d, cr, cg, cb, 0.95);
            pushMatLine(wm, -0.24, hh + 0.08, -d, 0, hh + 0.36, -d, cr, cg, cb, 0.95);
            pushMatLine(wm, 0.24, hh + 0.08, -d, 0, hh + 0.36, -d, cr, cg, cb, 0.95);
          } else if (n.type === 'DirectionalLight3D') {
            const col = n.color || [1.0, 0.92, 0.55];
            const r = col[0], g = col[1], b = col[2];
            for (let i = 0; i < 24; i++) {
              const a0 = (i / 24) * Math.PI * 2, a1 = ((i + 1) / 24) * Math.PI * 2;
              pushMatLine(wm, Math.cos(a0) * 0.42, Math.sin(a0) * 0.42, 0, Math.cos(a1) * 0.42, Math.sin(a1) * 0.42, 0, r, g, b, 0.95);
            }
            for (let i = 0; i < 8; i++) {
              const a = (i / 8) * Math.PI * 2;
              pushMatLine(wm, Math.cos(a) * 0.48, Math.sin(a) * 0.48, 0, Math.cos(a) * 0.72, Math.sin(a) * 0.72, 0, r, g, b, 0.95);
            }
            for (const [ox, oy] of [[0, 0], [0.30, 0], [-0.30, 0], [0, 0.30], [0, -0.30]]) {
              const L = (ox === 0 && oy === 0) ? 1.65 : 1.25;
              pushMatLine(wm, ox, oy, 0.15, ox, oy, L, r, g, b, 0.95);
              pushMatLine(wm, ox, oy, L, ox + 0.08, oy, L - 0.18, r, g, b, 0.95);
              pushMatLine(wm, ox, oy, L, ox - 0.08, oy, L - 0.18, r, g, b, 0.95);
            }
          } else if (n.type === 'PointLight3D' || n.type === 'OmniLight3D') {
            const col = n.color || [1.0, 0.88, 0.55];
            for (let i = 0; i < 20; i++) {
              const a0 = (i / 20) * Math.PI * 2, a1 = ((i + 1) / 20) * Math.PI * 2;
              const c0 = Math.cos(a0) * 0.52, s0 = Math.sin(a0) * 0.52, c1 = Math.cos(a1) * 0.52, s1 = Math.sin(a1) * 0.52;
              pushMatLine(wm, c0, s0, 0, c1, s1, 0, col[0], col[1], col[2], 0.9);
              pushMatLine(wm, c0, 0, s0, c1, 0, s1, col[0], col[1], col[2], 0.9);
              pushMatLine(wm, 0, c0, s0, 0, c1, s1, col[0], col[1], col[2], 0.9);
            }
          } else if (n.type === 'SpotLight3D') {
            const col = n.color || [1.0, 0.92, 0.65];
            const d = 1.65, R = 0.76;
            for (let i = 0; i < 20; i++) {
              const a0 = (i / 20) * Math.PI * 2, a1 = ((i + 1) / 20) * Math.PI * 2;
              pushMatLine(wm, Math.cos(a0) * R, Math.sin(a0) * R, -d, Math.cos(a1) * R, Math.sin(a1) * R, -d, col[0], col[1], col[2], 0.92);
              if (i % 5 === 0) pushMatLine(wm, 0, 0, -0.1, Math.cos(a0) * R, Math.sin(a0) * R, -d, col[0], col[1], col[2], 0.9);
            }
          } else if (isSel) {
            const s = 0.30;
            pushMatLine(wm, -s, 0, 0, s, 0, 0, 0.45, 0.78, 0.98, 0.9);
            pushMatLine(wm, 0, -s, 0, 0, s, 0, 0.45, 0.78, 0.98, 0.9);
            pushMatLine(wm, 0, 0, -s, 0, 0, s, 0.45, 0.78, 0.98, 0.9);
          }
        }
      }
      lastLineCount = lp / LINE_STRIDE;

      // Overlay (selection gizmo)
      let op = 0;
      const sel = mode !== 'game' && selection ? getNode(selection) : null;
      if (sel) {
        const wm = worldMatrix(sel);
        const o = [wm[12], wm[13], wm[14]];
        const len = 1.4;
        op = pushLine(overlayBuf, op, o[0], o[1], o[2], o[0] + len, o[1], o[2], 0.96, 0.32, 0.35, 1);
        op = pushLine(overlayBuf, op, o[0], o[1], o[2], o[0], o[1] + len, o[2], 0.54, 0.85, 0.30, 1);
        op = pushLine(overlayBuf, op, o[0], o[1], o[2], o[0], o[1], o[2] + len, 0.31, 0.56, 0.96, 1);
      }
      lastOverlayCount = op / LINE_STRIDE;

      // Record RHI stream
      let sp = 0;
      const needStream = (extra) => {
        if (sp + extra > streamBuf.length) {
          const next = new Uint32Array(streamBuf.length * 2);
          next.set(streamBuf);
          streamBuf = next;
          streamF = new Float32Array(streamBuf.buffer);
        }
      };
      const putU = (v) => { needStream(1); streamBuf[sp++] = v >>> 0; };
      const putF = (v) => { needStream(1); streamF[sp++] = v; };
      putU(OP.BEGIN);
      putU(OP.VIEWPORT); putF(0); putF(0); putF(vpW); putF(vpH);
      putU(OP.CLEAR); putF(cc[0]); putF(cc[1]); putF(cc[2]); putF(1);
      if (lastDrawCount > 0) {
        putU(OP.PIPELINE); putU(0);
        putU(OP.VIEW_PROJ); for (let k = 0; k < 16; k++) putF(lastViewProj[k]);
        for (let idx = 0; idx < lastDrawCount; idx++) {
          const o = idx * DRAW_STRIDE;
          const mid = drawBuf[o + 20] | 0;
          putU(OP.MATERIAL); putF(drawBuf[o + 16]); putF(drawBuf[o + 17]); putF(drawBuf[o + 18]); putF(drawBuf[o + 19]);
          putU(OP.VERTEX_BUF); putU(0); putU(BUF.MESH_VB + mid); putU(0);
          putU(OP.VERTEX_BUF); putU(1); putU(BUF.DRAWS); putU(o * 4);
          putU(OP.INDEX_BUF); putU(BUF.MESH_IB + mid);
          putU(OP.DRAW_INDEXED); putU(MESHES[mid].indices.length); putU(1); putU(0); putU(0);
        }
      }
      if (lastLineCount > 0) {
        putU(OP.PIPELINE); putU(1);
        putU(OP.VIEW_PROJ); for (let k = 0; k < 16; k++) putF(lastViewProj[k]);
        putU(OP.VERTEX_BUF); putU(0); putU(BUF.LINES); putU(0);
        putU(OP.DRAW); putU(lastLineCount); putU(1);
      }
      if (lastOverlayCount > 0) {
        putU(OP.PIPELINE); putU(2);
        putU(OP.VIEW_PROJ); for (let k = 0; k < 16; k++) putF(lastViewProj[k]);
        putU(OP.VERTEX_BUF); putU(0); putU(BUF.OVERLAY); putU(0);
        putU(OP.DRAW); putU(lastOverlayCount); putU(1);
      }
      putU(OP.END);
      lastStreamWords = sp;

      return {
        stream: streamBuf.subarray(0, sp),
        streamF: streamF.subarray(0, sp),
        camera: camBuf,
        draws: drawBuf.subarray(0, lastDrawCount * DRAW_STRIDE),
        drawCount: lastDrawCount,
        lines: lineBuf.subarray(0, lastLineCount * LINE_STRIDE),
        lineCount: lastLineCount,
        overlay: overlayBuf.subarray(0, lastOverlayCount * LINE_STRIDE),
        overlayCount: lastOverlayCount,
      };
    }

    // Scene state helper for Three.js / Babylon.js renderers
    function getRenderScene() {
      const lightNode = nodes.find((n) => n.type === 'DirectionalLight3D' && n.visible);
      let lightDir = [0.55, 0.72, 0.42], lightColor = [1.0, 0.96, 0.88], lightEnergy = 1.4;
      if (lightNode) {
        const lm = eulerToMat4([0, 0, 0], lightNode.rotation, [1, 1, 1]);
        lightDir = v3norm(m4transformDir(lm, [0, 0, 1]));
        lightColor = lightNode.color || lightColor;
        lightEnergy = lightNode.energy ?? 1.4;
      }
      const envNode = nodes.find((n) => n.visible && (n.type === 'WorldEnvironment' || n.type === 'ProceduralSkyNode' || n.type === 'WeatherEnvironment'));
      const effectiveEnv = Object.assign({}, env, {
        enabled: !!(env.skyEnabled || envNode || env.skyPreset !== 'studio' || env.fogDensity > 0.0001),
        gi: giSummary,
      });
      return {
        mode,
        tool,
        localSpace,
        snap: snapEnabled,
        snapTranslate,
        snapRotate,
        snapScale,
        showGrid,
        selection,
        timeSec: performance.now() * 0.001,
        clearColor: settings['rendering/environment/default_clear_color'] || [0.11, 0.13, 0.17],
        env: effectiveEnv,
        materials,
        camera: {
          view: lastView, proj: lastProj, eye: lastEye,
          target: mode === '2d' ? [cam2dOffset[0], cam2dOffset[1], 0] : camTarget,
          ortho: camOrtho || mode === '2d',
          zoom: cam2dZoom,
          fov: mode === 'game' ? ((nodes.find((n) => n.type === 'Camera3D' && n.visible) || {}).fov || 60) : 55,
          yaw: camYaw, pitch: camPitch, dist: camDist,
        },
        light: { dir: lightDir, color: lightColor, energy: lightEnergy },
        nodes: nodes.filter((n) => n.visible && (
          mode === 'game'
            ? !!(n.mesh || n.gltfPath)
            : (n.mesh || n.gltfPath || HELPER_3D_TYPES.has(n.type) || n.id === selection)
        )).map((n) => {
          const parent = n.parent ? getNode(n.parent) : null;
          return {
            id: n.id,
            name: n.name,
            type: n.type,
            mesh: n.mesh || '',
            shape: n.shape || '',
            materialId: n.materialId || '',
            energy: n.energy ?? 1.4,
            gltfPath: n.gltfPath || '',
            position: n.position,
            rotation: n.rotation,
            scale: n.scale,
            matrix: worldMatrix(n),
            parentMatrix: parent ? worldMatrix(parent) : null,
            color: n.color || [0.8, 0.8, 0.8],
            selected: n.id === selection && mode !== 'game',
          };
        }),
      };
    }

    function setTransformLive(id, tr) {
      const n = getNode(id);
      if (!n || !tr) return false;
      if (Array.isArray(tr.position)) n.position = tr.position.slice(0, 3).map(Number);
      if (Array.isArray(tr.rotation)) n.rotation = tr.rotation.slice(0, 3).map(Number);
      if (Array.isArray(tr.scale)) n.scale = tr.scale.slice(0, 3).map(Number);
      dirty = true;
      bump();
      return true;
    }

    function commitTransform(id, tr, origTr) {
      const n = getNode(id);
      if (!n || !tr) return false;
      if (origTr) {
        if (Array.isArray(origTr.position)) n.position = origTr.position.slice(0, 3).map(Number);
        if (Array.isArray(origTr.rotation)) n.rotation = origTr.rotation.slice(0, 3).map(Number);
        if (Array.isArray(origTr.scale)) n.scale = origTr.scale.slice(0, 3).map(Number);
      }
      pushUndo('Transform ' + n.name);
      if (Array.isArray(tr.position)) n.position = tr.position.slice(0, 3).map(Number);
      if (Array.isArray(tr.rotation)) n.rotation = tr.rotation.slice(0, 3).map(Number);
      if (Array.isArray(tr.scale)) n.scale = tr.scale.slice(0, 3).map(Number);
      dirty = true;
      bump();
      return true;
    }

    const api = {
      isJsFallback: true,
      version: () => 'FM Engine 4.8.0 (Web Editor · Open-Source Stack)',
      stateVersion: () => stateVer,
      playing: () => playState === 'playing',
      command,
      snapshot,
      palette,
      drainLog() { const out = logBuf; logBuf = []; return out; },
      projectNew,
      projectNewWithTemplate,
      templates: () => clone(STARTER_TEMPLATES),
      projectExport,
      projectImport,
      sceneExport,
      sceneImport,
      abiVersion: () => 2,
      abiManifest: () => ({
        abi: 2,
        editor: 'FMJsHost',
        toolchain: 'JS + Three.js/Babylon.js + Jolt/Rapier WASM',
        rhi: 'WebGL2-Stream',
        webaudio: true,
      }),
      pick,
      rhiStats: () => ({ draws: lastDrawCount, lines: lastLineCount, words: lastStreamWords }),
      rhiNullCheck: () => ({ ok: true }),
      layoutGet: () => JSON.stringify({ layout, docks }),
      layoutSet(text) {
        try {
          const parsed = JSON.parse(text);
          if (Array.isArray(parsed.layout)) {
            // Merge new panels like "animation" if absent in older saved layouts
            const names = new Set(parsed.layout.map((p) => p.name));
            layout = parsed.layout.slice();
            for (const dp of defaultPanels()) if (!names.has(dp.name)) layout.push(dp);
          }
          if (parsed.docks) docks = Object.assign(defaultDocks(), parsed.docks);
          bump();
          return true;
        } catch (_) { return false; }
      },
      layoutReset() { layout = defaultPanels(); docks = defaultDocks(); bump(); },
      sessionJson: () => ({ mode, tool, scenePath, selection }),
      tick,
      pointer,
      wheel,
      zoomBy,
      orbitBy,
      panBy,
      key,
      render,
      meshes: () => MESHES,
      // Extensions for Three.js / Babylon.js / Jolt / Rapier / glTF / Flow / 2D Workspace
      getRenderScene,
      setTransformLive,
      commitTransform,
      get2DNodes() {
        return nodes
          .filter((n) => nodeTypeIs(n.type, 'Node2D') || nodeTypeIs(n.type, 'Control') || n.type === 'CanvasLayer' || n.type === 'CanvasModulate')
          .map((n) => ({
            id: n.id,
            parent: n.parent || 0,
            name: n.name,
            type: n.type,
            mesh: n.mesh || 'quad',
            shape: n.shape || 'rect',
            zoom: n.zoom ?? 1.0,
            text: n.text || '',
            value: n.value ?? 0,
            visible: n.visible !== false,
            position: (n.position || [0, 0, 0]).slice(),
            rotation: (n.rotation || [0, 0, 0]).slice(),
            scale: (n.scale || [1, 1, 1]).slice(),
            color: (n.color || [0.42, 0.76, 0.96]).slice(),
          }));
      },
      getFileBytes(path) {
        const f = files.get(path);
        return f && f.bytes ? f.bytes : null;
      },
      setPhysicsAdapterFactory(fn) { physicsAdapterFactory = fn; },
      getPhysicsBackend() { return physicsBackendActive; },
      spawnRuntimeCrate,
      resetPlay,
      drainGameEvents() { const out = gameEvents; gameEvents = []; return out; },
      onChange(fn) { listeners.add(fn); return () => listeners.delete(fn); },
    };

    return api;
  }

  global.FMJsEngine = { create, packFM, unpackFM, compileScript };
})(typeof window !== 'undefined' ? window : globalThis);
