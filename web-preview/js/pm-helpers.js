// ============================================================================
// FM Engine — Project Manager & HTML5 Export Pure Helpers (Browser + Node)
// ============================================================================
(function (global) {
  'use strict';

  const TEMPLATE_CATEGORIES = {
    empty_3d: '3D',
    starter_3d: '3D',
    platformer_2d: '2D',
    ui_showcase: 'UI',
  };

  function templateCategory(templateId) {
    return TEMPLATE_CATEGORIES[templateId] || '3D';
  }

  function templateDisplayName(templateId, templates) {
    if (Array.isArray(templates)) {
      const found = templates.find((t) => t.id === templateId);
      if (found) return found.name;
    }
    switch (templateId) {
      case 'starter_3d': return '3D Action Starter';
      case 'platformer_2d': return '2D Game Starter';
      case 'ui_showcase': return 'UI App / Menu';
      case 'empty_3d':
      default: return 'Empty 3D Scene';
    }
  }

  function filterAndSortProjects(projects, opts = {}) {
    const q = String(opts.filter || '').trim().toLowerCase();
    const cat = String(opts.category || 'all').trim().toLowerCase();
    const sortMode = String(opts.sortMode || 'recent').trim().toLowerCase();
    const list = Array.isArray(projects) ? projects.slice() : [];

    const filtered = list.filter((p) => {
      if (!p || !p.id) return false;
      if (cat === 'starred' && !p.starred) return false;
      const pCat = templateCategory(p.templateId).toLowerCase();
      if (cat === '3d' && pCat !== '3d') return false;
      if (cat === '2d' && pCat !== '2d' && pCat !== 'ui') return false;
      if (q) {
        const hay = [
          p.name || '',
          p.templateId || '',
          p.renderer || '',
          p.physics || '',
          templateDisplayName(p.templateId),
        ].join(' ').toLowerCase();
        if (!hay.includes(q)) return false;
      }
      return true;
    });

    filtered.sort((a, b) => {
      if (sortMode === 'name') {
        return String(a.name || '').localeCompare(String(b.name || ''));
      }
      if (sortMode === 'starred') {
        const sa = a.starred ? 1 : 0;
        const sb = b.starred ? 1 : 0;
        if (sa !== sb) return sb - sa;
      }
      const ma = Number(a.modified) || 0;
      const mb = Number(b.modified) || 0;
      if (mb !== ma) return mb - ma;
      return String(a.name || '').localeCompare(String(b.name || ''));
    });

    return filtered;
  }

  function formatSizeKB(bytesLen) {
    const n = Number(bytesLen) || 0;
    return (n / 1024).toFixed(1) + ' KB';
  }

  function formatProjectMeta(rec, templates) {
    if (!rec) return '';
    const tplName = templateDisplayName(rec.templateId, templates);
    const ren = (rec.renderer || 'three').toUpperCase();
    const phys = (rec.physics || 'jolt').toUpperCase();
    const size = formatSizeKB(rec.bytes ? (rec.bytes.byteLength || rec.bytes.length || 0) : (rec.sizeBytes || 0));
    const when = rec.modified ? new Date(rec.modified).toLocaleString() : 'Just now';
    return tplName + ' · ' + ren + ' · ' + phys + ' · ' + size + ' · ' + when;
  }

  function sanitizeFilename(name) {
    const s = String(name || 'project').trim().replace(/[^A-Za-z0-9._-]+/g, '_');
    return s || 'project';
  }

  function escapeHtml(s) {
    return String(s || '')
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }

  // ---------------------------------------------------------------- game export
  // Every exported game is the FM game player (player.html + js/player.js) running the C++ engine
  // (wasm/fm_engine.js) on the project (game/project.fm). The web build is assembled here; native
  // platforms go through fm_editor's exporter (desktop/GameExporter.h, POST /__fm/export), which
  // writes the same bundle into the platform template.
  const EXPORT_PLATFORMS = [
    { id: 'web', name: 'Web / HTML5', ext: '.zip', icon: '🌐', native: false,
      desc: 'Playable HTML5 build: the C++ engine (WebAssembly) + your project. Upload the zip to itch.io or any static web host.' },
    { id: 'windows', name: 'Windows (.exe)', ext: '', icon: '🪟', native: true,
      desc: '<Game>.exe + data/ folder. Windows 10/11 (Microsoft Edge WebView2 runtime, preinstalled).' },
    { id: 'linux', name: 'Linux / Ubuntu', ext: '', icon: '🐧', native: true,
      desc: '<Game> + data/ folder. Ubuntu 22.04+ and other distributions with WebKitGTK 4.1.' },
    { id: 'macos', name: 'macOS (.app)', ext: '.app', icon: '🍎', native: true,
      desc: '<Game>.app bundle, Apple silicon + Intel. Ad-hoc signed when exported on a Mac.' },
    { id: 'android', name: 'Android (.apk)', ext: '.apk', icon: '🤖', native: true,
      desc: 'Gradle project + APK. Building the APK needs JDK 17, Gradle 8.7+ and the Android SDK (ANDROID_HOME).' },
    { id: 'ios', name: 'iPhone / iPad', ext: '.app', icon: '📱', native: true,
      desc: 'Xcode (CMake) project; builds the .app (Simulator) or a signed .ipa (device, Apple team id) on a Mac with Xcode.' },
  ];

  function defaultAppId(name) {
    let id = String(name || '').toLowerCase().replace(/[^a-z0-9]/g, '');
    if (!id || !/^[a-z]/.test(id)) id = 'game' + id;
    return 'com.fmengine.' + id;
  }

  function validAppId(id) {
    return typeof id === 'string' && id.length <= 150 && /^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$/.test(id);
  }

  // game/fmgame.json (same fields as GameExporter::fmgameJson).
  function buildGameConfig(opts = {}) {
    const name = String(opts.name || 'FM Game').trim() || 'FM Game';
    return {
      format: 'fm-game-1',
      name,
      appId: opts.appId || defaultAppId(name),
      version: String(opts.version || '1.0.0'),
      versionCode: Number(opts.versionCode) || 1,
      platform: opts.platform || 'web',
      project: 'project.fm',
      engine: 'FM Engine',
      exportedAt: opts.exportedAt || new Date().toISOString().replace(/\.\d+Z$/, 'Z'),
      window: { width: Number(opts.width) || 1280, height: Number(opts.height) || 720, resizable: opts.resizable !== false },
      orientation: opts.orientation || 'landscape',
    };
  }

  // The web game: {path: bytes|string} with index.html at the root (itch.io / static hosting).
  // opts.player = {entry: <player.html bytes>, files: {'js/player.js': bytes, ...}} (player-files.json).
  function buildGameBundleFiles(opts = {}) {
    const fmBytes = opts.fmBytes instanceof Uint8Array ? opts.fmBytes : (ArrayBuffer.isView(opts.fmBytes) ? new Uint8Array(opts.fmBytes.buffer) : null);
    if (!fmBytes || fmBytes.length < 6 || String.fromCharCode(...fmBytes.subarray(0, 6)) !== 'FMPROJ') {
      throw new Error('the project is not an FM project archive (missing FMPROJ header)');
    }
    const player = opts.player;
    if (!player || !player.entry || !player.files) throw new Error('the game player files are missing (player-files.json)');
    if (!player.files['wasm/fm_engine.js']) throw new Error('the engine (wasm/fm_engine.js) is missing from the player files');
    const files = {};
    files['index.html'] = player.entry;
    for (const [path, bytes] of Object.entries(player.files)) {
      if (!path || path.includes('..') || path.startsWith('/')) throw new Error('bad player file path ' + path);
      files[path] = bytes;
    }
    files['game/project.fm'] = fmBytes;
    files['game/fmgame.json'] = JSON.stringify(buildGameConfig(Object.assign({}, opts, { platform: 'web' })), null, 2) + '\n';
    return files;
  }

  // Minimal ZIP writer (stored entries, CRC-32, UTF-8 names): no dependency, deterministic.
  const CRC_TABLE = (() => {
    const t = new Uint32Array(256);
    for (let n = 0; n < 256; n++) {
      let c = n;
      for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
      t[n] = c >>> 0;
    }
    return t;
  })();
  function crc32(bytes) {
    let c = 0xffffffff;
    for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
    return (c ^ 0xffffffff) >>> 0;
  }
  function createStoredZip(files, date) {
    const enc = new TextEncoder();
    const d = date || new Date();
    const dosTime = (d.getHours() << 11) | (d.getMinutes() << 5) | (d.getSeconds() >> 1);
    const dosDate = ((Math.max(1980, d.getFullYear()) - 1980) << 9) | ((d.getMonth() + 1) << 5) | d.getDate();
    const locals = [], centrals = [];
    let offset = 0;
    for (const [name, value] of Object.entries(files)) {
      const data = typeof value === 'string' ? enc.encode(value) : (value instanceof Uint8Array ? value : new Uint8Array(value));
      const nameBytes = enc.encode(name);
      const crc = crc32(data);
      const lh = new DataView(new ArrayBuffer(30));
      lh.setUint32(0, 0x04034b50, true); lh.setUint16(4, 20, true); lh.setUint16(6, 0x0800, true); lh.setUint16(8, 0, true);
      lh.setUint16(10, dosTime, true); lh.setUint16(12, dosDate, true); lh.setUint32(14, crc, true);
      lh.setUint32(18, data.length, true); lh.setUint32(22, data.length, true); lh.setUint16(26, nameBytes.length, true); lh.setUint16(28, 0, true);
      locals.push(new Uint8Array(lh.buffer), nameBytes, data);
      const ch = new DataView(new ArrayBuffer(46));
      ch.setUint32(0, 0x02014b50, true); ch.setUint16(4, 0x031e, true); ch.setUint16(6, 20, true); ch.setUint16(8, 0x0800, true);
      ch.setUint16(10, 0, true); ch.setUint16(12, dosTime, true); ch.setUint16(14, dosDate, true); ch.setUint32(16, crc, true);
      ch.setUint32(20, data.length, true); ch.setUint32(24, data.length, true); ch.setUint16(28, nameBytes.length, true);
      ch.setUint32(38, (0o100644 << 16) >>> 0, true); ch.setUint32(42, offset, true);
      centrals.push(new Uint8Array(ch.buffer), nameBytes);
      offset += 30 + nameBytes.length + data.length;
    }
    const cdSize = centrals.reduce((n, a) => n + a.length, 0);
    const end = new DataView(new ArrayBuffer(22));
    const count = Object.keys(files).length;
    end.setUint32(0, 0x06054b50, true); end.setUint16(8, count, true); end.setUint16(10, count, true);
    end.setUint32(12, cdSize, true); end.setUint32(16, offset, true);
    const parts = [...locals, ...centrals, new Uint8Array(end.buffer)];
    const out = new Uint8Array(parts.reduce((n, a) => n + a.length, 0));
    let p = 0;
    for (const a of parts) { out.set(a, p); p += a.length; }
    return out;
  }

  // Reads a stored/deflate-free ZIP back (tests and verification): {name: Uint8Array}.
  function readStoredZip(zip) {
    const dv = new DataView(zip.buffer, zip.byteOffset, zip.byteLength);
    const dec = new TextDecoder();
    let e = zip.length - 22;
    while (e >= 0 && dv.getUint32(e, true) !== 0x06054b50) e--;
    if (e < 0) throw new Error('not a zip');
    const count = dv.getUint16(e + 10, true);
    let p = dv.getUint32(e + 16, true);
    const out = {};
    for (let i = 0; i < count; i++) {
      if (dv.getUint32(p, true) !== 0x02014b50) throw new Error('bad central directory');
      const method = dv.getUint16(p + 10, true), crc = dv.getUint32(p + 16, true), size = dv.getUint32(p + 20, true);
      const nl = dv.getUint16(p + 28, true), xl = dv.getUint16(p + 30, true), cl = dv.getUint16(p + 32, true), lo = dv.getUint32(p + 42, true);
      const name = dec.decode(zip.subarray(p + 46, p + 46 + nl));
      if (method !== 0) throw new Error(name + ': compressed entries are not supported here');
      const ln = dv.getUint16(lo + 26, true), lx = dv.getUint16(lo + 28, true);
      const data = zip.subarray(lo + 30 + ln + lx, lo + 30 + ln + lx + size);
      if (crc32(data) !== crc) throw new Error(name + ': CRC mismatch');
      out[name] = data;
      p += 46 + nl + xl + cl;
    }
    return out;
  }

  const exported = {
    templateCategory,
    templateDisplayName,
    filterAndSortProjects,
    formatSizeKB,
    formatProjectMeta,
    sanitizeFilename,
    EXPORT_PLATFORMS,
    defaultAppId,
    validAppId,
    buildGameConfig,
    buildGameBundleFiles,
    crc32,
    createStoredZip,
    readStoredZip,
  };

  if (typeof module !== 'undefined' && module.exports) {
    module.exports = exported;
  }
  global.FMPMHelpers = exported;
})(typeof window !== 'undefined' ? window : globalThis);
