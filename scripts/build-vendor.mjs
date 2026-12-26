import esbuild from 'esbuild';
import fs from 'node:fs';
import path from 'node:path';

const outdir = path.resolve('web-preview/vendor');
fs.rmSync(outdir, { recursive: true, force: true });
fs.mkdirSync(outdir, { recursive: true });

await esbuild.build({
  entryPoints: ['src-web/vendor-entry.js'],
  bundle: true,
  format: 'esm',
  splitting: true,
  minify: true,
  sourcemap: false,
  target: ['es2020'],
  platform: 'browser',
  external: ['node:module', 'node:fs', 'node:path', 'node:crypto'],
  outdir,
  chunkNames: 'chunks/[name]-[hash]',
  logLevel: 'info',
});

console.log('Built open-source vendor bundles into web-preview/vendor/');
