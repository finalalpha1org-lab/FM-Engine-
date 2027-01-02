// Runs a wasm32-wasi command module (a test binary) under Node and exits with its status.
//   node tools/ci/run_wasi.mjs <module.wasm> [args...]
// Environment variables whose names start with FM_ are passed through to the module.
//
// The WASI imports are implemented here in JavaScript, in the same way as the browser
// loader (web-preview/js/wasm.js) does it. Node's built-in `node:wasi` is not used:
// with Node v22.22.3, running the audio decoder fuzz test through `node:wasi` crashed
// the Node process (SIGSEGV) in 32 of 45 runs. The crash happened inside V8's garbage
// collector while it walked the native stack
// (Heap::MarkCompact -> Isolate::Iterate -> CommonFrame::IterateTurbofanOptimizedFrame
//  -> InnerPointerToCodeCache::GetCacheEntry). The same modules ran clean in
// 0 of 45 runs with these JS imports and under wasmtime. The crash is in the host, not
// in the module, and a wasm module cannot reach V8's heap or stack.
//
// Supported: args, environ, fd_write to stdout/stderr, clock_time_get, random_get,
// proc_exit. No filesystem (no preopens): path_open and fd_read fail with EBADF/ENOENT.
import fs from 'node:fs';
import crypto from 'node:crypto';

const [file, ...rest] = process.argv.slice(2);
if (!file) {
  console.error('usage: node tools/ci/run_wasi.mjs <module.wasm> [args...]');
  process.exit(2);
}
const enc = new TextEncoder();
const argv = [file, ...rest].map((s) => enc.encode(`${s}\0`));
const envv = Object.entries(process.env)
  .filter(([k]) => k.startsWith('FM_'))
  .map(([k, v]) => enc.encode(`${k}=${v}\0`));

const ESUCCESS = 0, EBADF = 8, ENOENT = 44, ESPIPE = 70, ENOSYS = 52;
let memory;
const view = () => new DataView(memory.buffer);
class WasiExit { constructor(code) { this.code = code; } }

function putStrings(list, ptrs, buf) {
  const dv = view();
  let at = buf;
  list.forEach((s, i) => {
    dv.setUint32(ptrs + 4 * i, at, true);
    new Uint8Array(memory.buffer, at, s.length).set(s);
    at += s.length;
  });
  return ESUCCESS;
}
function putSizes(list, countPtr, sizePtr) {
  const dv = view();
  dv.setUint32(countPtr, list.length, true);
  dv.setUint32(sizePtr, list.reduce((n, s) => n + s.length, 0), true);
  return ESUCCESS;
}

const wasi = {
  args_sizes_get: (c, s) => putSizes(argv, c, s),
  args_get: (p, b) => putStrings(argv, p, b),
  environ_sizes_get: (c, s) => putSizes(envv, c, s),
  environ_get: (p, b) => putStrings(envv, p, b),
  fd_write(fd, iovs, iovsLen, nwritten) {
    if (fd !== 1 && fd !== 2) return EBADF;
    const dv = view();
    let total = 0;
    for (let i = 0; i < iovsLen; i++) {
      const ptr = dv.getUint32(iovs + 8 * i, true);
      const len = dv.getUint32(iovs + 8 * i + 4, true);
      if (len) fs.writeSync(fd, new Uint8Array(memory.buffer, ptr, len));
      total += len;
    }
    view().setUint32(nwritten, total, true);
    return ESUCCESS;
  },
  fd_fdstat_get(fd, p) {
    if (fd > 2) return EBADF;
    new Uint8Array(memory.buffer, p, 24).fill(0);
    view().setUint8(p, 2); // character device
    return ESUCCESS;
  },
  fd_fdstat_set_flags: () => ESUCCESS,
  fd_prestat_get: () => EBADF,
  fd_prestat_dir_name: () => EBADF,
  fd_close: () => ESUCCESS,
  fd_seek: () => ESPIPE,
  fd_read: () => EBADF,
  path_open: () => ENOENT,
  clock_time_get(_id, _precision, out) {
    view().setBigUint64(out, process.hrtime.bigint(), true);
    return ESUCCESS;
  },
  random_get(buf, len) {
    crypto.randomFillSync(new Uint8Array(memory.buffer, buf, len));
    return ESUCCESS;
  },
  proc_exit(code) { throw new WasiExit(code); },
};
// Any other import fails loudly with ENOSYS rather than silently succeeding.
const imports = {
  wasi_snapshot_preview1: new Proxy(wasi, {
    get: (t, name) => t[name] ?? (() => { console.error(`[run_wasi] unsupported WASI call: ${String(name)}`); return ENOSYS; }),
  }),
};

const { instance } = await WebAssembly.instantiate(fs.readFileSync(file), imports);
memory = instance.exports.memory;
try {
  instance.exports._start();
  process.exitCode = 0;
} catch (e) {
  if (e instanceof WasiExit) process.exitCode = e.code;
  else { console.error(`[run_wasi] wasm trap: ${e && e.stack ? e.stack : e}`); process.exitCode = 134; }
}
