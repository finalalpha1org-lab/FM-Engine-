// ============================================================================
// FM Engine — strict Wasm loader + editor API (web-preview/js/wasm.js)
// ----------------------------------------------------------------------------
// Loads wasm/fm_editor.wasm (a WASI reactor built from web_main.cpp by
// web-preview/build-wasm.sh) and wraps its C ABI. There is NO JavaScript
// fallback: if the module is missing, fails to compile, imports something
// this loader does not implement, or lacks a required export, loading
// rejects with a descriptive Error and the page shows it. All editor state
// lives in C++; this file only moves bytes across the boundary.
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

  const REQUIRED_EXPORTS = [
    'memory', 'fm_alloc', 'fm_free', 'fm_out_ptr', 'fm_out_len',
    'fm_editor_version', 'fm_editor_state_version', 'fm_editor_playing',
    'fm_editor_command', 'fm_editor_snapshot', 'fm_editor_palette', 'fm_editor_drain_log',
    'fm_editor_project_new', 'fm_editor_project_export', 'fm_editor_project_import',
    'fm_editor_scene_export', 'fm_editor_scene_import',
    'fm_editor_tick', 'fm_editor_pointer', 'fm_editor_wheel', 'fm_editor_key',
    'fm_editor_render', 'fm_editor_camera_ptr', 'fm_editor_draw_ptr', 'fm_editor_draw_count',
    'fm_editor_line_ptr', 'fm_editor_line_count', 'fm_editor_overlay_ptr', 'fm_editor_overlay_count',
    'fm_editor_layout', 'fm_editor_mesh_count', 'fm_editor_mesh_name', 'fm_editor_mesh_vertices',
    'fm_editor_mesh_vertex_count', 'fm_editor_mesh_indices', 'fm_editor_mesh_index_count',
  ];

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
    sceneImport(bytes, path) {
      return this._withBytes(bytes, (p, n) => this._withStr(path || '', (pp, pn) => {
        const ok = this.x.fm_editor_scene_import(p, n, pp, pn) !== 0;
        return ok ? { ok: true } : { ok: false, error: this._outStr(this.x.fm_out_len()) };
      }));
    }
    tick(dt) { this.x.fm_editor_tick(dt); }
    pointer(kind, x, y, button, mods) { return this.x.fm_editor_pointer(kind, x, y, button, mods) !== 0; }
    wheel(x, y, delta) { this.x.fm_editor_wheel(x, y, delta); }
    key(code, down) { this.x.fm_editor_key(code, down ? 1 : 0); }
    // Fills the render buffers; returns views valid until the next call
    // into the module (memory may grow).
    render(w, h) {
      const x = this.x, buf = x.memory.buffer, L = this.layout;
      const draws = x.fm_editor_render(w, h);
      return {
        camera: new Float32Array(buf, x.fm_editor_camera_ptr(), L.camera),
        draws: new Float32Array(buf, x.fm_editor_draw_ptr(), draws * L.draw),
        drawCount: draws,
        lines: new Float32Array(buf, x.fm_editor_line_ptr(), x.fm_editor_line_count() * L.line),
        lineCount: x.fm_editor_line_count(),
        overlay: new Float32Array(buf, x.fm_editor_overlay_ptr(), x.fm_editor_overlay_count() * L.line),
        overlayCount: x.fm_editor_overlay_count(),
      };
    }
    meshes() {
      const x = this.x, out = [];
      for (let i = 0, n = x.fm_editor_mesh_count(); i < n; ++i) {
        const name = this._outStr(x.fm_editor_mesh_name(i));
        const vc = x.fm_editor_mesh_vertex_count(i), ic = x.fm_editor_mesh_index_count(i);
        out.push({
          name,
          vertices: new Float32Array(x.memory.buffer, x.fm_editor_mesh_vertices(i), vc * 6).slice(),
          indices: new Uint32Array(x.memory.buffer, x.fm_editor_mesh_indices(i), ic).slice(),
        });
      }
      return out;
    }
  }

  // load(url, {onStdout, onStderr, onProgress}) -> Promise<FMEditor>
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
    const bytes = await resp.arrayBuffer();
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
    if (missing.length) throw new Error('fm_editor.wasm needs imports this loader does not provide: ' + missing.join(', '));
    const exportNames = new Set(WebAssembly.Module.exports(module).map((e) => e.name));
    const absent = REQUIRED_EXPORTS.filter((n) => !exportNames.has(n));
    if (absent.length) throw new Error('fm_editor.wasm is missing exports: ' + absent.join(', ') + ' (stale build?)');
    progress('Instantiating');
    const instance = await WebAssembly.instantiate(module, imports);
    memory = instance.exports.memory;
    // WASI reactor initialisation (static constructors).
    if (typeof instance.exports._initialize === 'function') instance.exports._initialize();
    const tmp = new FMEditor(instance, { camera: 64, draw: 24, line: 7 });
    const layout = JSON.parse(tmp._outStr(instance.exports.fm_editor_layout()));
    if (layout.camera !== 64 || layout.draw !== 24 || layout.line !== 7) {
      throw new Error('Render buffer layout mismatch: module reports ' + JSON.stringify(layout) +
        ', renderer.js expects {"camera":64,"draw":24,"line":7}');
    }
    progress('Ready');
    return new FMEditor(instance, layout);
  }

  global.FMWasm = { load, FMEditor, ProcExit, REQUIRED_EXPORTS };
})(typeof window !== 'undefined' ? window : globalThis);
