// FM Engine — verify the single-file Wasm artifact against the page guard.
//   node tools/ci/verify_web_artifact.mjs [web-preview]
// Decodes wasm/fm_engine.js, checks format / abi / byte count / sha256,
// lists the module's exports and imports, and diffs the exports against
// js/abi.js (FM_ABI.required + FM_ABI.webaudio). Exits 1 on any mismatch.
import { readFileSync, statSync } from 'node:fs';
import { createHash } from 'node:crypto';
import vm from 'node:vm';
import path from 'node:path';

const dir = process.argv[2] || 'web-preview';
const ctx = vm.createContext({});
vm.runInContext(readFileSync(path.join(dir, 'js/abi.js'), 'utf8'), ctx);
vm.runInContext(readFileSync(path.join(dir, 'wasm/fm_engine.js'), 'utf8'), ctx);
const ABI = ctx.FM_ABI, M = ctx.FM_ENGINE_MODULE;
let bad = 0;
const fail = (m) => { console.log('::error::' + m); bad++; };

if (!M || M.format !== 'fm-single-file-1') fail('fm_engine.js: payload not found / wrong format');
const bytes = Buffer.from(M.wasm, 'base64');
const sha = createHash('sha256').update(bytes).digest('hex');
console.log(`fm_engine.js: ${statSync(path.join(dir, 'wasm/fm_engine.js')).size} bytes on disk, ` +
            `wasm ${bytes.length} bytes, abi ${M.abi}, toolchain ${M.toolchain}`);
console.log(`sha256 ${sha}`);
if (bytes.length !== M.bytes) fail(`byte count ${bytes.length} != header ${M.bytes}`);
if (sha !== M.sha256) fail('sha256 mismatch');
if (M.abi !== ABI.version) fail(`abi ${M.abi} != js/abi.js ${ABI.version}`);

const mod = new WebAssembly.Module(bytes);
const exp = WebAssembly.Module.exports(mod).filter((e) => e.kind === 'function').map((e) => e.name);
const imp = WebAssembly.Module.imports(mod).map((i) => i.module + '.' + i.name);
const want = [...ABI.required, ...ABI.webaudio];
const missing = want.filter((n) => !exp.includes(n));
const fmExtra = exp.filter((n) => n.startsWith('fm_') && !want.includes(n));
console.log(`exports: ${exp.length} functions (${exp.filter((n) => n.startsWith('fm_')).length} fm_*), guard requires ${want.length}`);
console.log('fm_* exports: ' + exp.filter((n) => n.startsWith('fm_')).sort().join(' '));
console.log(`imports (${imp.length}): ${[...new Set(imp.map((s) => s.split('.')[0]))].join(', ')}`);
if (missing.length) fail('guard requires exports the module lacks: ' + missing.join(' '));
if (fmExtra.length) fail('module exports fm_* not listed in js/abi.js: ' + fmExtra.join(' '));
const foreign = imp.filter((s) => !/^(wasi_snapshot_preview1|env)\./.test(s));
if (foreign.length) fail('unexpected import modules: ' + foreign.join(' '));
console.log(bad ? `FAILED (${bad})` : 'artifact OK: exports match the main.js/wasm.js guard');
process.exit(bad ? 1 : 0);
