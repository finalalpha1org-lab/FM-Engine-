// FM Engine — TextureCraft layer engine in the browser.
//
// Loads wasm/texturecraft/fm_texturecraft.js (built by `tools/build-craft-bridge.sh texturecraft web`
// from TextureCraft v0.7.4 source, MIT OR Apache-2.0). The layer stack, fills, masks, smart
// materials and the exporter are TextureCraft's own engine; this wrapper only moves JSON and bytes.
//
// No fallback: if the bridge is not deployed, load() rejects with the exact missing file.
(function (global) {
  'use strict';

  const ABI = 1;
  const DIR = 'wasm/texturecraft/';
  const unpack = (bytes) => global.FMMaterialCraft.unpack(bytes);   // same FMB1 container

  class Bridge {
    constructor(mod, manifest) {
      this.m = mod;
      this.manifest = manifest || {};
      const abi = typeof mod.ftc_abi === 'function' ? mod.ftc_abi() : -1;
      if (abi !== ABI) throw new Error('TextureCraft bridge ABI ' + abi + ' (this editor needs ' + ABI + ')');
      this.info = this.call('bridge.info');
    }
    call(method, params) {
      const reply = JSON.parse(this.m.ftc_call(method, params === undefined ? '' : JSON.stringify(params)));
      if (!reply.ok) throw new Error(reply.error);
      return reply.result;
    }
    run(id, params) { return this.call('command.run', { id, params: params || {} }); }
    batch(steps) {
      const r = this.call('command.batch', { steps });
      if (r.failed) throw new Error(r.failed.id + ': ' + r.failed.error);
      return r;
    }
    inspect() { return this.call('session.inspect', {}); }
    newProject(opts) { return this.call('session.new', opts || {}); }
    open(name, bytes) {
      const reply = JSON.parse(this.m.ftc_open(name, bytes));
      if (!reply.ok) throw new Error(reply.error);
      return reply.result;
    }
    save() { return unpack(this.m.ftc_save()).entries[0].bytes; }
    // A MaterialCraft material cooked by MaterialCraft itself (MaterialCraft bridge
    // exportContainer({profile:'maps'})) -> smart-material fill layer. No materialcraft-cli needed,
    // so this works in the browser; `source` (.mcmat bytes) stays with the layer.
    addCookedMaterial(container, source) {
      if (typeof this.m.ftc_add_cooked_material !== 'function') throw new Error('this TextureCraft bridge build has no ftc_add_cooked_material (rebuild: tools/build-craft-bridge.sh texturecraft web)');
      const reply = JSON.parse(this.m.ftc_add_cooked_material(container, source || new Uint8Array(0)));
      if (!reply.ok) throw new Error(reply.error);
      return reply.result;
    }
    textureMaps(set, size) {
      const r = unpack(this.m.ftc_texture_maps(set | 0, size | 0));
      return { warnings: r.header.warnings || [], maps: r.entries.map((e) => ({ channel: e.channel, width: e.width, height: e.height, rgba: e.bytes })) };
    }
    exportFiles(set, params) {
      return unpack(this.m.ftc_export(set | 0, JSON.stringify(params || {}))).entries.map((e) => ({ name: e.name, width: e.width, height: e.height, bytes: e.bytes }));
    }
  }

  let loading = null;
  function load(baseUrl) {
    if (loading) return loading;
    const base = new URL((baseUrl || '') + DIR, global.document ? global.document.baseURI : 'file:///').href;
    loading = (async () => {
      const r = await fetch((baseUrl || '') + DIR + 'manifest.json', { cache: 'no-cache' });
      if (!r.ok) throw new Error(DIR + 'manifest.json: HTTP ' + r.status + ' — the TextureCraft bridge is not deployed (tools/build-craft-bridge.sh texturecraft web)');
      const manifest = await r.json();
      if (manifest.bridgeAbi !== ABI) throw new Error(DIR + 'manifest.json: bridgeAbi ' + manifest.bridgeAbi + ', editor needs ' + ABI);
      const mod = await import(base + 'fm_texturecraft.js');
      await mod.default({ module_or_path: base + (manifest.wasm || 'fm_texturecraft_bg.wasm') });
      return new Bridge(mod, manifest);
    })();
    loading.catch(() => { loading = null; });
    return loading;
  }
  function fromModule(mod, manifest) { return new Bridge(mod, manifest); }

  global.FMTextureCraft = { load, fromModule, ABI, DIR };
})(typeof window !== 'undefined' ? window : globalThis);
