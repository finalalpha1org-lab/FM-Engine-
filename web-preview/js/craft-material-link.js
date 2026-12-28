// FM Engine — TextureCraft / MaterialCraft exports → FM materials (global FMCraftLink).
//
// The real apps (Materials → Texture Paint / Material Nodes, craft-apps.js) export texture maps
// through their own Export dialogs: one image, or `<project>_textures.zip` holding a texture set
// per preset (Unreal / Unity / glTF ORM / …). craft-apps.js writes every export into res:// and
// hands it here, which:
//
//   1. unpacks a zip (stored or deflate; deflate via the browser's DecompressionStream),
//   2. sorts the images into texture sets and PBR channels by file name (BaseColor, Normal,
//      Roughness, Metallic, AO, Height, Emissive, Opacity) including packed maps (ORM,
//      Unity MaskMap / MetallicSmoothness, glossiness → roughness, DirectX normals → OpenGL),
//   3. creates or updates the FM material linked to that set (C++ `mat.new`, `mat.source.set`
//      with files {channel: res://…#take}) and uploads the decoded planes (ABI v4
//      fm_editor_material_set_source), then applies it to the selected 3D node,
//   4. after a project load (planes are runtime data), re-decodes the linked files and uploads
//      the planes again (rehydrate).
//
// The pure parts (classifyMap, planSets, readZip, takePlane, resample) are exported for Node tests.
(function (global) {
  'use strict';

  const CHANNELS = ['baseColor', 'normal', 'roughness', 'metallic', 'height', 'ambientOcclusion', 'emissive', 'opacity'];
  const IMAGE_RE = /\.(png|jpe?g|webp|bmp|gif|tga|exr|tiff?)$/i;
  const DECODABLE_RE = /\.(png|jpe?g|webp|bmp|gif)$/i;
  const MAX_SIDE = 1024;

  // Token (lower-case, separators removed) → what the image holds. Longest tokens are tried first
  // so "basecolor" wins over "color" and "occlusionroughnessmetallic" over "roughness".
  // take: rgb (colour / normal), r g b a (one channel of a packed map), 1-x (inverted), dx (DirectX normal).
  const TOKENS = [
    ['occlusionroughnessmetallic', [['ambientOcclusion', 'r'], ['roughness', 'g'], ['metallic', 'b']]],
    ['roughnessmetallic', [['roughness', 'g'], ['metallic', 'b']]],
    ['metallicroughness', [['roughness', 'g'], ['metallic', 'b']]],
    ['metallicsmoothness', [['metallic', 'r'], ['roughness', '1-a']]],
    ['ambientocclusion', [['ambientOcclusion', 'r']]],
    ['basecolour', [['baseColor', 'rgb']]],
    ['basecolor', [['baseColor', 'rgb']]],
    ['normaldirectx', [['normal', 'dx']]],
    ['normalopengl', [['normal', 'rgb']]],
    ['displacement', [['height', 'r']]],
    ['transparency', [['opacity', 'r']]],
    ['smoothness', [['roughness', '1-r']]],
    ['glossiness', [['roughness', '1-r']]],
    ['metalness', [['metallic', 'r']]],
    ['roughness', [['roughness', 'r']]],
    ['occlusion', [['ambientOcclusion', 'r']]],
    ['emissive', [['emissive', 'rgb']]],
    ['emission', [['emissive', 'rgb']]],
    ['metallic', [['metallic', 'r']]],
    ['normaldx', [['normal', 'dx']]],
    ['normalgl', [['normal', 'rgb']]],
    ['diffuse', [['baseColor', 'rgb']]],
    ['opacity', [['opacity', 'r']]],
    ['maskmap', [['metallic', 'r'], ['ambientOcclusion', 'g'], ['roughness', '1-a']]],
    ['albedo', [['baseColor', 'rgb']]],
    ['normal', [['normal', 'rgb']]],
    ['height', [['height', 'r']]],
    ['colour', [['baseColor', 'rgb']]],
    ['color', [['baseColor', 'rgb']]],
    ['rough', [['roughness', 'r']]],
    ['gloss', [['roughness', '1-r']]],
    ['metal', [['metallic', 'r']]],
    ['alpha', [['opacity', 'r']]],
    ['bump', [['height', 'r']]],
    ['disp', [['height', 'r']]],
    ['diff', [['baseColor', 'rgb']]],
    ['orm', [['ambientOcclusion', 'r'], ['roughness', 'g'], ['metallic', 'b']]],
    ['nrm', [['normal', 'rgb']]],
    ['ao', [['ambientOcclusion', 'r']]],
  ];

  function baseName(path) {
    return String(path || '').split(/[\\/]/).pop();
  }

  // "Wood_BaseColor.png" → {set: "Wood", takes: [["baseColor","rgb"]]}; null when not a PBR map.
  function classifyMap(path) {
    const file = baseName(path);
    if (!IMAGE_RE.test(file)) return null;
    const stem = file.replace(/\.[^.]+$/, '');
    // Split into words (separators and camelCase), then match the longest token at the end.
    const words = stem.replace(/([a-z0-9])([A-Z])/g, '$1 $2').split(/[\s_\-.]+/).filter(Boolean);
    for (let n = Math.min(4, words.length); n >= 1; n--) {
      const tail = words.slice(words.length - n).join('').toLowerCase();
      for (const [tok, takes] of TOKENS) {
        if (tail === tok) {
          const set = words.slice(0, words.length - n).join('_') || 'Material';
          return { set, takes: takes.map((t) => t.slice()), file };
        }
      }
    }
    return null;
  }

  // [{path, bytes?}] → {sets: [{name, channels: {ch: {path, take}}}], skipped: [path]}
  function planSets(entries) {
    const sets = new Map();
    const skipped = [];
    for (const e of entries) {
      const c = classifyMap(e.path);
      if (!c) { skipped.push(e.path); continue; }
      let s = sets.get(c.set);
      if (!s) { s = { name: c.set, channels: {} }; sets.set(c.set, s); }
      for (const [ch, take] of c.takes) {
        // A dedicated map beats a channel of a packed map ("Wood_Roughness" over "Wood_ORM").
        const prev = s.channels[ch];
        const packed = c.takes.length > 1;
        if (prev && !prev.packed && packed) continue;
        s.channels[ch] = { path: e.path, take, packed, bytes: e.bytes };
      }
    }
    return { sets: [...sets.values()], skipped };
  }

  function fileRef(path, take) {
    return take === 'rgb' || take === 'r' ? path : path + '#' + take;
  }
  function parseFileRef(ref) {
    const i = String(ref).lastIndexOf('#');
    if (i < 0) return { path: ref, take: null };
    return { path: ref.slice(0, i), take: ref.slice(i + 1) };
  }

  // One RGBA8 plane out of a decoded image: colour/normal as is (alpha 255), or one channel spread
  // to R=G=B (optionally inverted). `dx` flips green (DirectX → OpenGL normal).
  function takePlane(rgba, take) {
    const n = rgba.length >>> 2;
    const out = new Uint8Array(n * 4);
    const inv = take.startsWith('1-');
    const ch = inv ? take.slice(2) : take;
    const off = { r: 0, g: 1, b: 2, a: 3 }[ch];
    for (let i = 0; i < n; i++) {
      const p = i * 4;
      if (take === 'rgb' || take === 'dx') {
        out[p] = rgba[p];
        out[p + 1] = take === 'dx' ? 255 - rgba[p + 1] : rgba[p + 1];
        out[p + 2] = rgba[p + 2];
      } else {
        let v = rgba[p + (off === undefined ? 0 : off)];
        if (inv) v = 255 - v;
        out[p] = out[p + 1] = out[p + 2] = v;
      }
      out[p + 3] = 255;
    }
    return out;
  }

  // Bilinear resample of an RGBA8 image to a side×side plane (planes are square, one size per material).
  function resample(rgba, w, h, side) {
    if (w === side && h === side) return rgba;
    const out = new Uint8Array(side * side * 4);
    for (let y = 0; y < side; y++) {
      const fy = Math.max(0, (y + 0.5) * h / side - 0.5);
      const y0 = Math.min(h - 1, Math.floor(fy)), y1 = Math.min(h - 1, y0 + 1), ty = fy - y0;
      for (let x = 0; x < side; x++) {
        const fx = Math.max(0, (x + 0.5) * w / side - 0.5);
        const x0 = Math.min(w - 1, Math.floor(fx)), x1 = Math.min(w - 1, x0 + 1), tx = fx - x0;
        const o = (y * side + x) * 4;
        for (let c = 0; c < 4; c++) {
          const a = rgba[(y0 * w + x0) * 4 + c], b = rgba[(y0 * w + x1) * 4 + c];
          const d = rgba[(y1 * w + x0) * 4 + c], e = rgba[(y1 * w + x1) * 4 + c];
          out[o + c] = Math.round((a + (b - a) * tx) * (1 - ty) + (d + (e - d) * tx) * ty);
        }
      }
    }
    return out;
  }

  function planeSide(w, h) {
    let s = 16;
    while (s * 2 <= Math.max(w, h) && s * 2 <= MAX_SIDE) s *= 2;
    return s;
  }

  // Zip reader: stored + deflate (inflateRaw(bytes) → Promise<Uint8Array>). Directories skipped.
  async function readZip(zip, inflateRaw) {
    const dv = new DataView(zip.buffer, zip.byteOffset, zip.byteLength);
    const dec = new TextDecoder();
    let e = zip.length - 22;
    while (e >= 0 && dv.getUint32(e, true) !== 0x06054b50) e--;
    if (e < 0) throw new Error('not a zip file (no end of central directory)');
    const count = dv.getUint16(e + 10, true);
    let p = dv.getUint32(e + 16, true);
    const out = [];
    for (let i = 0; i < count; i++) {
      if (dv.getUint32(p, true) !== 0x02014b50) throw new Error('bad zip central directory');
      const flags = dv.getUint16(p + 8, true), method = dv.getUint16(p + 10, true);
      const csize = dv.getUint32(p + 20, true), size = dv.getUint32(p + 24, true);
      const nl = dv.getUint16(p + 28, true), xl = dv.getUint16(p + 30, true), cl = dv.getUint16(p + 32, true);
      const lo = dv.getUint32(p + 42, true);
      const name = dec.decode(zip.subarray(p + 46, p + 46 + nl));
      p += 46 + nl + xl + cl;
      if (name.endsWith('/')) continue;
      if (flags & 1) throw new Error(name + ': encrypted zip entries are not supported');
      const ln = dv.getUint16(lo + 26, true), lx = dv.getUint16(lo + 28, true);
      const raw = zip.subarray(lo + 30 + ln + lx, lo + 30 + ln + lx + csize);
      let data;
      if (method === 0) data = raw;
      else if (method === 8) {
        if (!inflateRaw) throw new Error(name + ': deflate needs DecompressionStream (not available in this browser)');
        data = await inflateRaw(raw);
      } else throw new Error(name + ': zip method ' + method + ' is not supported');
      if (data.length !== size) throw new Error(name + ': size mismatch after unzip (' + data.length + ' != ' + size + ')');
      out.push({ path: name, bytes: data });
    }
    return out;
  }

  // ---- Browser glue -------------------------------------------------------------------------

  async function browserInflateRaw(bytes) {
    if (typeof global.DecompressionStream !== 'function') throw new Error('this browser has no DecompressionStream("deflate-raw")');
    const ds = new global.DecompressionStream('deflate-raw');
    const buf = await new global.Response(new global.Blob([bytes]).stream().pipeThrough(ds)).arrayBuffer();
    return new Uint8Array(buf);
  }

  async function browserDecodeImage(bytes, name) {
    if (!DECODABLE_RE.test(name)) throw new Error(baseName(name) + ': the browser cannot decode this format; export PNG maps from the app');
    const blob = new global.Blob([bytes]);
    const bmp = await global.createImageBitmap(blob, { colorSpaceConversion: 'none', premultiplyAlpha: 'none' });
    const c = global.document.createElement('canvas');
    c.width = bmp.width; c.height = bmp.height;
    const g = c.getContext('2d', { willReadFrequently: true });
    g.drawImage(bmp, 0, 0);
    const d = g.getImageData(0, 0, bmp.width, bmp.height);
    if (bmp.close) bmp.close();
    return { width: d.width, height: d.height, rgba: new Uint8Array(d.data.buffer, d.data.byteOffset, d.data.byteLength) };
  }

  const KIND_TITLE = { texturecraft: 'TextureCraft', materialcraft: 'MaterialCraft' };

  function create(api) {
    const decodeImage = api.decodeImage || browserDecodeImage;
    const inflateRaw = api.inflateRaw || browserInflateRaw;
    const tried = new Set();   // rehydrate keys already attempted
    let busy = false;

    function materials() {
      const s = api.getSnapshot();
      return (s && s.materials) || [];
    }

    async function decodeTake(bytes, path, take, side) {
      const img = await decodeImage(bytes, path);
      const plane = takePlane(img.rgba, take);
      return resample(plane, img.width, img.height, side);
    }

    // Upload a set's planes into material `id`; returns the channel list.
    async function uploadSet(id, channels, side, readBytes) {
      const used = [], failed = [];
      const cache = new Map();
      for (const ch of CHANNELS) {
        const c = channels[ch];
        if (!c) continue;
        try {
          let bytes = c.bytes;
          if (!bytes) {
            if (!cache.has(c.path)) cache.set(c.path, readBytes(c.path));
            bytes = cache.get(c.path);
          }
          const plane = await decodeTake(bytes, c.path, c.take, side);
          api.setSourcePlane(id, ch, side, plane);
          used.push(ch);
        } catch (e) {
          failed.push(ch + ': ' + (e && e.message ? e.message : e));
        }
      }
      return { used, failed };
    }

    // An export written by craft-apps.js: res:// path + bytes. Returns a summary (for tests / toasts).
    async function onExport(kind, path, bytes) {
      let entries;
      const dir = path.slice(0, path.lastIndexOf('/') + 1);
      if (/\.zip$/i.test(path)) {
        const files = await readZip(bytes, inflateRaw);
        entries = [];
        for (const f of files) {
          const p = dir + baseName(f.path).replace(/[^A-Za-z0-9._-]+/g, '_');
          const w = api.writeFile(p, f.bytes);
          if (!w || !w.ok) throw new Error('write ' + p + ': ' + (w && w.error ? w.error : 'failed'));
          entries.push({ path: p, bytes: f.bytes });
        }
      } else {
        entries = [{ path, bytes }];
      }
      const plan = planSets(entries);
      const results = [];
      for (const set of plan.sets) {
        const doc = dir + set.name;
        let mat = materials().find((m) => m.source && m.source.kind === kind && m.source.document === doc);
        const created = !mat;
        if (created) {
          const r = api.cmd('mat.new', { name: set.name + ' (' + KIND_TITLE[kind] + ')' });
          if (!r || !r.ok) throw new Error('mat.new: ' + (r && r.error ? r.error : 'failed'));
          mat = { id: r.id, name: set.name, source: null };
        }
        // Keep channels linked earlier (single-map exports add up), replace the ones exported now.
        const files = {};
        if (mat.source && mat.source.files) Object.assign(files, mat.source.files);
        for (const [ch, c] of Object.entries(set.channels)) files[ch] = fileRef(c.path, c.take);
        const revision = String(Date.now());
        const r = api.cmd('mat.source.set', { id: mat.id, kind, document: doc, files, revision, clearLayers: created });
        if (!r || !r.ok) throw new Error('mat.source.set: ' + (r && r.error ? r.error : 'failed'));
        // One plane size per material: keep the current one, else the largest exported map (≤ 1024).
        let side = mat.source && mat.source.size > 0 ? mat.source.size : 0;
        if (!side) {
          for (const c of Object.values(set.channels)) {
            try { const img = await decodeImage(c.bytes, c.path); side = Math.max(side, planeSide(img.width, img.height)); } catch (_) { /* reported below */ }
          }
          side = side || 256;
        }
        const up = await uploadSet(mat.id, set.channels, side, api.readFile);
        let applied = '';
        if (api.applyToSelection && api.applyToSelection()) {
          const a = api.cmd('mat.apply', { materialId: mat.id });
          if (a && a.ok) applied = api.selectionName ? api.selectionName() : 'the selected node';
        } else {
          api.cmd('mat.select', { id: mat.id });
        }
        tried.add(mat.id + '|' + revision);
        results.push({ material: mat.id, name: set.name, created, side, used: up.used, failed: up.failed, applied });
      }
      api.refresh();
      for (const res of results) {
        api.toast(KIND_TITLE[kind] + ' → material "' + res.name + '"' + (res.created ? ' (new)' : '') + ': ' +
          (res.used.length ? res.used.join(', ') : 'no maps') + (res.applied ? ' — applied to ' + res.applied : '') +
          (res.failed.length ? ' — failed: ' + res.failed.join('; ') : ''));
      }
      if (!plan.sets.length && entries.some((e) => IMAGE_RE.test(e.path))) {
        api.toast(KIND_TITLE[kind] + ': no PBR channel recognised in ' + entries.map((e) => baseName(e.path)).join(', ') +
          ' (name maps like Name_BaseColor.png, Name_Normal.png, Name_ORM.png)');
      }
      return { sets: results, skipped: plan.skipped };
    }

    // After a project load: planes are runtime data, re-decode the linked files.
    async function rehydrate() {
      if (busy) return [];
      const todo = materials().filter((m) => m.source && KIND_TITLE[m.source.kind] && m.source.files && Object.keys(m.source.files).length &&
        Object.keys(m.source.files).some((ch) => !(m.source.loaded || []).includes(ch)) && !tried.has(m.id + '|' + m.source.revision));
      if (!todo.length) return [];
      busy = true;
      const done = [];
      try {
        for (const m of todo) {
          tried.add(m.id + '|' + m.source.revision);
          const channels = {};
          let side = m.source.size > 0 ? m.source.size : 0;
          for (const [ch, ref] of Object.entries(m.source.files)) {
            const { path, take } = parseFileRef(ref);
            channels[ch] = { path, take: take || (ch === 'baseColor' || ch === 'normal' || ch === 'emissive' ? 'rgb' : 'r') };
          }
          if (!side) {
            const first = Object.values(channels)[0];
            try { const img = await decodeImage(api.readFile(first.path), first.path); side = planeSide(img.width, img.height); } catch (_) { side = 256; }
          }
          const up = await uploadSet(m.id, channels, side, api.readFile);
          done.push({ material: m.id, used: up.used, failed: up.failed });
          if (up.failed.length) api.toast('Material "' + m.name + '": ' + up.failed.join('; '));
        }
      } finally {
        busy = false;
      }
      if (done.length) api.refresh();
      return done;
    }

    return { onExport, rehydrate };
  }

  const exported = { CHANNELS, classifyMap, planSets, readZip, takePlane, resample, planeSide, fileRef, parseFileRef, create };
  if (typeof module !== 'undefined' && module.exports) module.exports = exported;
  global.FMCraftLink = exported;
})(typeof window !== 'undefined' ? window : globalThis);
