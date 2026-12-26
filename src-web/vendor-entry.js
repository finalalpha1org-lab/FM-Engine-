// ============================================================================
// FM Engine — Vendor Entry (src-web/vendor-entry.js)
// Code-split by esbuild into web-preview/vendor/ so initial boot stays fast.
// ============================================================================
import { mountCodeMirror } from './codemirror-fm.js';

window.FMVendor = {
  mountCodeMirror,
  async createZipArchive(files) {
    const mod = await import('jszip');
    const JSZip = mod.default || mod;
    const zip = new JSZip();
    for (const [name, content] of Object.entries(files || {})) {
      if (content != null) zip.file(name, content);
    }
    return zip.generateAsync({ type: 'uint8array', compression: 'DEFLATE', compressionOptions: { level: 6 } });
  },
  async createThreeRenderer(canvas, getFileBytes, callbacks) {
    const mod = await import('./renderers/three-adapter.js');
    return new mod.FMThreeRenderer(canvas, getFileBytes, callbacks);
  },
  async createBabylonRenderer(canvas, callbacks) {
    const mod = await import('./renderers/babylon-adapter.js');
    return new mod.FMBabylonRenderer(canvas, callbacks);
  },
  async createPhysicsAdapter(backend, opts) {
    if (backend === 'jolt') {
      const mod = await import('./physics/jolt-adapter.js');
      return mod.createJoltAdapter(opts);
    }
    if (backend === 'rapier') {
      const mod = await import('./physics/rapier-adapter.js');
      return mod.createRapierAdapter(opts);
    }
    return null;
  },
};
window.dispatchEvent(new Event('fm-vendor-ready'));
