// ============================================================================
// FM Engine — strict Wasm loader + editor API (web-preview/js/wasm.js)
// ----------------------------------------------------------------------------
// Loads the C++ editor module built by web-preview/build-wasm.sh — normally
// the single-file artifact wasm/fm_engine.js (base64 module + ABI version +
// sha256), or a raw .wasm — and wraps its C ABI. There is NO JavaScript
// fallback: if the module is missing, corrupt, fails to compile, imports
// something this loader does not implement, lacks an export listed in
// js/abi.js, or reports a different ABI version, loading rejects with a
// descriptive Error and the page shows it. All editor state lives in C++;
// this file only moves bytes across the boundary.
//
// WASI: the module is single-threaded and has no file system. The loader
// implements the small wasi_snapshot_preview1 surface libc needs:
// fd_write (stdout/stderr -> onStdout/onStderr), clock_time_get,
// environ/args (empty), random_get, proc_exit (throws), and returns
// EBADF for descriptor queries so libc sees no preopened directories.
// ============================================================================
(function (global) {
  'use strict';

  const WASI_ESUCCESS = 0;
  const WASI_EBADF = 8;
  const WASI_EINVAL = 28;
  const WASI_ESPIPE = 70;
  const WASI_ENOTCAPABLE = 76;

  // The export contract lives in js/abi.js (also parsed by build-wasm.sh).
  const ABI = global.FM_ABI;
  if (!ABI || !Array.isArray(ABI.required)) throw new Error('js/abi.js must be loaded before js/wasm.js');
  const REQUIRED_EXPORTS = ['memory', ...ABI.required];

  class ProcExit extends Error {
    constructor(code) { super('Wasm module called proc_exit(' + code + ')'); this.code = code; }
  }

  function makeWasi(getMemory, onStdout, onStderr) {
    const dec = new TextDecoder();
    const lineBuf = { 1: '', 2: '' };
    const view = () => new DataView(getMemory().buffer);
    const flush = (fd, text) => {
      lineBuf[fd] += text;
      let nl;
      while ((nl = lineBuf[fd].indexOf('\n')) >= 0) {
        const line = lineBuf[fd].slice(0, nl);
        lineBuf[fd] = lineBuf[fd].slice(nl + 1);
        (fd === 1 ? onStdout : onStderr)(line);
      }
    };
    const zeroPair = (a, b) => { const v = view(); v.setUint32(a, 0, true); v.setUint32(b, 0, true); return WASI_ESUCCESS; };
    return {
      fd_write(fd, iovs, iovsLen, nwritten) {
        if (fd !== 1 && fd !== 2) return WASI_EBADF;
        const v = view();
        const mem = new Uint8Array(getMemory().buffer);
        let total = 0, text = '';
        for (let i = 0; i < iovsLen; ++i) {
          const ptr = v.getUint32(iovs + i * 8, true);
          const len = v.getUint32(iovs + i * 8 + 4, true);
          text += dec.decode(mem.subarray(ptr, ptr + len), { stream: true });
          total += len;
        }
        flush(fd, text);
        v.setUint32(nwritten, total, true);
        return WASI_ESUCCESS;
      },
      fd_read() { return WASI_EBADF; },
      fd_close() { return WASI_EBADF; },
      fd_seek() { return WASI_ESPIPE; },
      fd_fdstat_get() { return WASI_EBADF; },
      fd_prestat_get() { return WASI_EBADF; },
      fd_prestat_dir_name() { return WASI_EBADF; },
      fd_fdstat_set_flags() { return WASI_EBADF; },
      // No preopened directories: file APIs (fopen in GLTFLoader::loadFile
      // etc.) fail cleanly; the web build loads assets from memory.
      path_open() { return WASI_ENOTCAPABLE; },
      environ_sizes_get(count, size) { return zeroPair(count, size); },
      environ_get() { return WASI_ESUCCESS; },
      args_sizes_get(count, size) { return zeroPair(count, size); },
      args_get() { return WASI_ESUCCESS; },
      clock_time_get(id, _precision, out) {
        // 0 = realtime, 1 = monotonic; both are served in nanoseconds.
        if (id !== 0 && id !== 1) return WASI_EINVAL;
        const ms = id === 0 ? Date.now() : performance.now();
        view().setBigUint64(out, BigInt(Math.round(ms * 1e6)), true);
        return WASI_ESUCCESS;
      },
      random_get(ptr, len) {
        const bytes = new Uint8Array(getMemory().buffer, ptr, len);
        for (let off = 0; off < len; off += 65536) crypto.getRandomValues(bytes.subarray(off, Math.min(len, off + 65536)));
        return WASI_ESUCCESS;
      },
      proc_exit(code) { throw new ProcExit(code); },
      sched_yield() { return WASI_ESUCCESS; },
    };
  }

  // Editor API over the raw exports. Every method maps 1:1 to web_main.cpp.
  class FMEditor {
    constructor(instance, layout) {
      this.x = instance.exports;
      this.layout = layout;
      this.enc = new TextEncoder();
      this.dec = new TextDecoder();
    }
    get memory() { return this.x.memory; }
    // -- string plumbing --
    _withBytes(bytes, fn) {
      const n = bytes.length;
      const p = this.x.fm_alloc(n);
      if (!p) throw new Error('fm_alloc(' + n + ') failed');
      new Uint8Array(this.x.memory.buffer, p, n).set(bytes);
      try { return fn(p, n); } finally { this.x.fm_free(p); }
    }
    _withStr(s, fn) { return this._withBytes(this.enc.encode(s), fn); }
    _outBytes(len) { return new Uint8Array(this.x.memory.buffer, this.x.fm_out_ptr(), len).slice(); }
    _outStr(len) { return this.dec.decode(new Uint8Array(this.x.memory.buffer, this.x.fm_out_ptr(), len)); }
    _json(len) { return JSON.parse(this._outStr(len)); }

    version() { return this._outStr(this.x.fm_editor_version()); }
    stateVersion() { return this.x.fm_editor_state_version(); }
    playing() { return this.x.fm_editor_playing() !== 0; }
    // Returns the parsed {ok, error?, ...} object from C++.
    command(id, args) {
      const a = args === undefined ? '{}' : JSON.stringify(args);
      return this._withStr(id, (ip, il) => this._withStr(a, (ap, al) => this._json(this.x.fm_editor_command(ip, il, ap, al))));
    }
    snapshot() { return this._json(this.x.fm_editor_snapshot()); }
    palette() { return this._json(this.x.fm_editor_palette()); }
    drainLog() { return this._json(this.x.fm_editor_drain_log()); }
    projectNew(name) { this._withStr(name, (p, n) => this.x.fm_editor_project_new(p, n)); }
    projectExport() { return this._outBytes(this.x.fm_editor_project_export()); }
    projectImport(bytes) {
      return this._withBytes(bytes, (p, n) => {
        const ok = this.x.fm_editor_project_import(p, n) !== 0;
        return ok ? { ok: true } : { ok: false, error: this._outStr(this.x.fm_out_len()) };
      });
    }
    sceneExport() { return this._outBytes(this.x.fm_editor_scene_export()); }
    // C++ LayeredMaterial::bakeChannels -> {size, albedo, normal, roughness, metallic, ao} (RGBA8 each).
    materialBake(id, size) {
      const n = this._withStr(id || '', (p, l) => this.x.fm_editor_material_bake(p, l, size | 0));
      if (!n) throw new Error('material bake failed: unknown material ' + JSON.stringify(id));
      const bytes = this._outBytes(n);
      const s = Math.round(Math.sqrt(n / 20));
      const plane = s * s * 4;
      const pick = (i) => bytes.subarray(plane * i, plane * (i + 1));
      return { size: s, albedo: pick(0), normal: pick(1), roughness: pick(2), metallic: pick(3), ao: pick(4) };
    }
    // ABI v4: raw RGBA8 plane (side*side*4) for a material source channel. Throws the C++ reason.
    materialSetSource(id, channel, side, rgba) {
      if (!ArrayBuffer.isView(rgba) || rgba.BYTES_PER_ELEMENT !== 1) throw new Error('materialSetSource: rgba must be a Uint8Array');
      const ok = this._withStr(id || '', (ip, il) => this._withStr(channel || '', (cp, cl) =>
        this._withBytes(rgba, (p, n) => this.x.fm_editor_material_set_source(ip, il, cp, cl, side | 0, p, n))));
      if (!ok) throw new Error('material source upload failed: ' + this._outStr(this.x.fm_out_len()));
      return true;
    }
    sceneImport(bytes, path) {
      return this._withBytes(bytes, (p, n) => this._withStr(path || '', (pp, pn) => {
        const ok = this.x.fm_editor_scene_import(p, n, pp, pn) !== 0;
        return ok ? { ok: true } : { ok: false, error: this._outStr(this.x.fm_out_len()) };
      }));
    }
    // -- ABI v2 --
    abiVersion() { return this.x.fm_engine_abi_version(); }
    abiManifest() { return this._json(this.x.fm_engine_abi_manifest()); }
    // Pure query: node id under a viewport pixel (0 = none).
    pick(x, y) { return this.x.fm_engine_pick(x, y); }
    rhiStats() { return this._json(this.x.fm_editor_rhi_stats()); }
    rhiNullCheck() { return this._json(this.x.fm_editor_rhi_null_check()); }
    layoutGet() { return this._outStr(this.x.fm_editor_layout_get()); }
    layoutSet(text) { return this._withStr(text, (p, n) => this.x.fm_editor_layout_set(p, n)) !== 0; }
    layoutReset() { this.x.fm_editor_layout_reset(); }
    sessionJson() { return this._json(this.x.fm_editor_session_json()); }
    tick(dt) { this.x.fm_editor_tick(dt); }
    pointer(kind, x, y, button, mods) { return this.x.fm_editor_pointer(kind, x, y, button, mods) !== 0; }
    wheel(x, y, delta) { this.x.fm_editor_wheel(x, y, delta); }
    key(code, down) { this.x.fm_editor_key(code, down ? 1 : 0); }
    // Fills the render buffers and records the frame through the RHI
    // (fm_editor_rhi_record -> WebGL2 command stream); returns views valid
    // until the next call into the module (memory may grow).
    render(w, h) {
      const x = this.x, L = this.layout;
      const draws = x.fm_editor_render(w, h);
      const words = x.fm_editor_rhi_record();
      if (words === 0) throw new Error('RHI recording failed (fm_editor_rhi_record returned 0): ' + this._outStr(x.fm_editor_rhi_stats()));
      // Generated meshes changed since the last upload: copy them out BEFORE
      // taking views (reading names may grow memory and detach views).
      let meshUpdates = null;
      const libRev = x.fm_editor_mesh_library_revision();
      if (libRev !== this._meshLibRev) {
        meshUpdates = [];
        const revs = this._meshRevs || (this._meshRevs = []);
        for (let i = 0, n = x.fm_editor_mesh_count(); i < n; ++i) {
          const r = x.fm_editor_mesh_revision(i);
          if (revs[i] !== r) { meshUpdates.push(this._meshAt(i)); revs[i] = r; }
        }
        this._meshLibRev = libRev;
      }
      const buf = x.memory.buffer;
      const sp = x.fm_editor_rhi_stream_ptr();
      return {
        stream: new Uint32Array(buf, sp, words),
        streamF: new Float32Array(buf, sp, words),
        camera: new Float32Array(buf, x.fm_editor_camera_ptr(), L.camera),
        draws: new Float32Array(buf, x.fm_editor_draw_ptr(), draws * L.draw),
        drawCount: draws,
        lines: new Float32Array(buf, x.fm_editor_line_ptr(), x.fm_editor_line_count() * L.line),
        lineCount: x.fm_editor_line_count(),
        overlay: new Float32Array(buf, x.fm_editor_overlay_ptr(), x.fm_editor_overlay_count() * L.line),
        overlayCount: x.fm_editor_overlay_count(),
        particles: new Float32Array(buf, x.fm_editor_particle_ptr(), x.fm_editor_particle_count() * L.particle),
        particleCount: x.fm_editor_particle_count(),
        meshUpdates,
      };
    }
    _meshAt(i) {
      const x = this.x;
      const name = this._outStr(x.fm_editor_mesh_name(i));
      const vc = x.fm_editor_mesh_vertex_count(i), ic = x.fm_editor_mesh_index_count(i);
      return {
        index: i,
        name,
        vertices: new Float32Array(x.memory.buffer, x.fm_editor_mesh_vertices(i), vc * 6).slice(),
        indices: new Uint32Array(x.memory.buffer, x.fm_editor_mesh_indices(i), ic).slice(),
      };
    }
    // Full library (initial upload); later changes arrive as frame.meshUpdates.
    meshes() {
      const x = this.x, out = [];
      this._meshRevs = [];
      this._meshLibRev = x.fm_editor_mesh_library_revision();
      for (let i = 0, n = x.fm_editor_mesh_count(); i < n; ++i) {
        out.push(this._meshAt(i));
        this._meshRevs[i] = x.fm_editor_mesh_revision(i);
      }
      return out;
    }
  }

  function base64ToBytes(b64) {
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; ++i) out[i] = bin.charCodeAt(i);
    return out;
  }
  const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');

  // Parses the single-file artifact (wasm/fm_engine.js) without eval: the
  // payload after "globalThis.FM_ENGINE_MODULE =" is one JSON object.
  async function unpackSingleFile(url, text, progress) {
    const at = text.indexOf('globalThis.FM_ENGINE_MODULE =');
    const start = at < 0 ? -1 : text.indexOf('{', at);
    const end = text.lastIndexOf('}');
    if (start < 0 || end < start) throw new Error(url + ' is not an FM Engine single-file module (FM_ENGINE_MODULE payload not found)');
    let meta;
    try { meta = JSON.parse(text.slice(start, end + 1)); } catch (e) {
      throw new Error(url + ': single-file payload is not valid JSON: ' + e.message);
    }
    if (meta.format !== 'fm-single-file-1') throw new Error(url + ': unknown single-file format ' + JSON.stringify(meta.format));
    if (meta.abi !== ABI.version) {
      throw new Error(url + ' was built for ABI ' + meta.abi + ' but this page (js/abi.js) expects ABI ' + ABI.version +
        '. Rebuild with web-preview/build-wasm.sh or deploy matching js/ files.');
    }
    let bytes;
    try { bytes = base64ToBytes(meta.wasm); } catch (e) { throw new Error(url + ': embedded module is not valid base64: ' + e.message); }
    if (bytes.byteLength !== meta.bytes) {
      throw new Error(url + ': embedded module is ' + bytes.byteLength + ' bytes, header says ' + meta.bytes + ' (truncated download?)');
    }
    const subtle = global.crypto && global.crypto.subtle;
    if (subtle) {
      const got = hex(await subtle.digest('SHA-256', bytes));
      if (got !== meta.sha256) throw new Error(url + ': sha256 mismatch (got ' + got + ', expected ' + meta.sha256 + ')');
      progress('Verified sha256 ' + got.slice(0, 16) + '… (' + meta.toolchain + ' build, ABI ' + meta.abi + ')');
    } else {
      progress('sha256 not checked: crypto.subtle is unavailable (non-secure context); size check passed');
    }
    return bytes;
  }

  // load(url, {onStdout, onStderr, onProgress}) -> Promise<FMEditor>
  // url: 'wasm/fm_engine.js' (single file, default deployment) or a .wasm.
  async function load(url, opts) {
    const o = opts || {};
    const progress = o.onProgress || (() => {});
    progress('Fetching ' + url);
    let resp;
    try { resp = await fetch(url, { cache: 'no-cache' }); } catch (e) {
      throw new Error('Could not fetch ' + url + ': ' + e.message);
    }
    if (!resp.ok) {
      throw new Error(url + ' returned HTTP ' + resp.status +
        '. Build it first: web-preview/build-wasm.sh (zig or emcc), then serve web-preview/.');
    }
    let bytes;
    if (/\.js(\?|$)/.test(url)) {
      const text = typeof resp.text === 'function' ? await resp.text() : new TextDecoder().decode(await resp.arrayBuffer());
      bytes = await unpackSingleFile(url, text, progress);
    } else {
      bytes = await resp.arrayBuffer();
    }
    progress('Compiling ' + (bytes.byteLength / 1048576).toFixed(1) + ' MB of WebAssembly');
    let module;
    try { module = await WebAssembly.compile(bytes); } catch (e) {
      throw new Error(url + ' is not a valid WebAssembly module: ' + e.message);
    }
    let memory = null;
    const wasi = makeWasi(() => memory, o.onStdout || console.log, o.onStderr || console.error);
    // env: the only non-WASI hooks an emcc STANDALONE_WASM build imports.
    // The editor runs in UTC, exactly like the zig/WASI build (WASI has no
    // timezone): _tzset_js reports offset 0, no DST, zone name "UTC".
    const env = {
      emscripten_notify_memory_growth() {},
      _tzset_js(timezonePtr, daylightPtr, stdNamePtr, dstNamePtr) {
        const dv = new DataView(memory.buffer);
        if (timezonePtr) dv.setInt32(timezonePtr, 0, true);
        if (daylightPtr) dv.setInt32(daylightPtr, 0, true);
        // Current emsdk passes two char buffers; older releases passed a
        // single char** here, which must not be written as a string.
        if (arguments.length >= 4) {
          for (const p of [stdNamePtr, dstNamePtr]) {
            if (p) new Uint8Array(memory.buffer, p, 4).set([85, 84, 67, 0]);  // "UTC\0"
          }
        }
      },
    };
    const imports = { wasi_snapshot_preview1: wasi, env };
    const missing = WebAssembly.Module.imports(module)
      .filter((i) => i.kind === 'function' && !(imports[i.module] && typeof imports[i.module][i.name] === 'function'))
      .map((i) => i.module + '.' + i.name);
    if (missing.length) throw new Error(url + ' needs imports this loader does not provide: ' + missing.join(', '));
    const exportNames = new Set(WebAssembly.Module.exports(module).map((e) => e.name));
    const absent = REQUIRED_EXPORTS.filter((n) => !exportNames.has(n));
    if (absent.length) {
      throw new Error(url + ' is missing ' + absent.length + ' export(s) required by js/abi.js: ' + absent.join(', ') +
        ' (stale or partial build?)');
    }
    progress('Exports OK: ' + REQUIRED_EXPORTS.length + ' required, ' + exportNames.size + ' present');
    progress('Instantiating');
    const instance = await WebAssembly.instantiate(module, imports);
    memory = instance.exports.memory;
    // WASI reactor initialisation (static constructors).
    if (typeof instance.exports._initialize === 'function') instance.exports._initialize();
    const abi = instance.exports.fm_engine_abi_version();
    if (abi !== ABI.version) {
      throw new Error('ABI mismatch: module reports fm_engine_abi_version() = ' + abi + ', js/abi.js expects ' + ABI.version);
    }
    if (instance.exports.fm_engine_audio_available() === 1) {
      const noAudio = ABI.webaudio.filter((n) => !exportNames.has(n));
      if (noAudio.length) throw new Error('module reports WebAudio support but lacks: ' + noAudio.join(', '));
    }
    const tmp = new FMEditor(instance, { camera: 64, draw: 24, line: 7 });
    const layout = JSON.parse(tmp._outStr(instance.exports.fm_editor_layout()));
    if (layout.camera !== 64 || layout.draw !== 24 || layout.line !== 7 || layout.particle !== 8) {
      throw new Error('Render buffer layout mismatch: module reports ' + JSON.stringify(layout) +
        ', renderer.js expects {"camera":64,"draw":24,"line":7,"particle":8}');
    }
    progress('Ready');
    return new FMEditor(instance, layout);
  }

  global.FMWasm = { load, FMEditor, ProcExit, REQUIRED_EXPORTS, unpackSingleFile };
})(typeof window !== 'undefined' ? window : globalThis);
