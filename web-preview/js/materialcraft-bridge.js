// FM Engine — MaterialCraft node engine in the browser.
//
// Loads wasm/materialcraft/fm_materialcraft.js (built by tools/build-materialcraft-bridge.sh web
// from MaterialCraft v0.5.0 source, MIT OR Apache-2.0) and wraps the bridge exports:
//   call(method, params)        JSON methods (session.*, command.*, library.list, material.cook)
//   run(id, params)             one MaterialCraft command (graph.node.add, graph.connect, ...)
//   nodeImage / materialMaps    RGBA8 pixels from the FMB1 container
//   save / material / exportFiles / open   .mcraft, .mcmat, encoded maps
//
// No fallback: if the bridge is not deployed, load() rejects with the exact missing file.
(function (global) {
  'use strict';

  const ABI = 1;
  const DIR = 'wasm/materialcraft/';

  // "FMB1" | u32 LE json length | JSON | payload
  function unpack(bytes) {
    if (!ArrayBuffer.isView(bytes) || bytes.length < 8 ||
        bytes[0] !== 0x46 || bytes[1] !== 0x4d || bytes[2] !== 0x42 || bytes[3] !== 0x31) {
      throw new Error('MaterialCraft bridge: response is not an FMB1 container');
    }
    const n = bytes[4] | (bytes[5] << 8) | (bytes[6] << 16) | (bytes[7] << 24);
    if (n < 0 || 8 + n > bytes.length) throw new Error('MaterialCraft bridge: truncated FMB1 header');
    const header = JSON.parse(new TextDecoder().decode(bytes.subarray(8, 8 + n)));
    if (!header.ok) throw new Error(header.error || 'MaterialCraft bridge call failed');
    const payload = bytes.subarray(8 + n);
    const entries = (header.entries || []).map((e) => {
      if (!(e.offset >= 0 && e.length >= 0 && e.offset + e.length <= payload.length)) {
        throw new Error('MaterialCraft bridge: entry outside the payload');
      }
      return Object.assign({}, e, { bytes: payload.subarray(e.offset, e.offset + e.length) });
    });
    return { header, entries };
  }

  class Bridge {
    constructor(mod, manifest) {
      this.m = mod;
      this.manifest = manifest || {};
      const abi = typeof mod.fmc_abi === 'function' ? mod.fmc_abi() : -1;
      if (abi !== ABI) throw new Error('MaterialCraft bridge ABI ' + abi + ' (this editor needs ' + ABI + ')');
      this.info = this.call('bridge.info');
    }

    call(method, params) {
      const reply = JSON.parse(this.m.fmc_call(method, params === undefined ? '' : JSON.stringify(params)));
      if (!reply.ok) throw new Error(reply.error);
      return reply.result;
    }
    run(id, params) { return this.call('command.run', { id, params: params || {} }); }
    inspect(graph) { return this.call('session.inspect', graph === undefined ? {} : { graph }); }
    library() { return this.call('library.list', {}); }
    newSession(sample) { return this.call('session.new', { sample: !!sample }); }

    open(name, bytes) {
      const reply = JSON.parse(this.m.fmc_open(name, bytes));
      if (!reply.ok) throw new Error(reply.error);
      return reply.result;
    }
    save(name) { return unpack(this.m.fmc_save(name)).entries[0]; }
    material(graph) { return unpack(this.m.fmc_material(graph === undefined ? -1 : graph | 0)).entries[0]; }
    nodeImage(node, port, size) {
      const e = unpack(this.m.fmc_node_image(Number(node), port | 0, size | 0)).entries[0];
      return { width: e.width, height: e.height, rgba: e.bytes };
    }
    materialMaps(size) {
      return unpack(this.m.fmc_material_maps(size | 0)).entries.map((e) => ({ channel: e.channel, width: e.width, height: e.height, rgba: e.bytes }));
    }
    // Raw FMB1 container of MaterialCraft's exporter (e.g. {profile:'maps', size}) — TextureCraft's
    // addCookedMaterial() takes it as is (report + encoded maps).
    exportContainer(params) {
      const bytes = this.m.fmc_export(JSON.stringify(params || {}));
      unpack(bytes);  // throws the exact engine error when the export failed
      return bytes;
    }
    exportFiles(params) {
      const r = unpack(this.m.fmc_export(JSON.stringify(params || {})));
      return { report: r.header.report, files: r.entries.map((e) => ({ name: e.name, bytes: e.bytes })) };
    }
  }

  let loading = null;

  // Browser: fetch the manifest, import the wasm-bindgen module, instantiate it.
  function load(baseUrl) {
    if (loading) return loading;
    const base = new URL((baseUrl || '') + DIR, global.document ? global.document.baseURI : 'file:///').href;
    loading = (async () => {
      const r = await fetch((baseUrl || '') + DIR + 'manifest.json', { cache: 'no-cache' });
      if (!r.ok) throw new Error(DIR + 'manifest.json: HTTP ' + r.status + ' — the MaterialCraft bridge is not deployed (tools/build-craft-bridge.sh materialcraft web)');
      const manifest = await r.json();
      if (manifest.bridgeAbi !== ABI) throw new Error(DIR + 'manifest.json: bridgeAbi ' + manifest.bridgeAbi + ', editor needs ' + ABI);
      const mod = await import(base + 'fm_materialcraft.js');
      await mod.default({ module_or_path: base + (manifest.wasm || 'fm_materialcraft_bg.wasm') });
      return new Bridge(mod, manifest);
    })();
    loading.catch(() => { loading = null; });
    return loading;
  }

  // Node / tests: an already initialised wasm-bindgen module.
  function fromModule(mod, manifest) { return new Bridge(mod, manifest); }

  global.FMMaterialCraft = { load, fromModule, unpack, ABI, DIR };
})(typeof window !== 'undefined' ? window : globalThis);
