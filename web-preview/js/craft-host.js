// FM Engine: the Texture Paint / Material Nodes tabs run the real TextureCraft / MaterialCraft
// apps (web builds in craft/, fetched by tools/fetch-craft-web.sh) through FMCraftApps.
(function (global) {
  'use strict';
  const MAP = { texturepaint: 'texturecraft', materialnodes: 'materialcraft' };
  const CSS = '#craftws .craft-bar{display:flex;flex-wrap:wrap;gap:8px;align-items:center;padding:4px 8px;font-size:12px}' +
    '#craftws .craft-stage{flex:1;min-height:0;display:flex;position:relative}' +
    '#craftws .craft-frame{flex:1;width:100%;height:100%;border:0;background:#111}' +
    '#craftws .craft-frame[hidden],#craftws .craft-msgslot[hidden]{display:none}' +
    '#craftws .craft-msgslot{flex:1;overflow:auto;padding:12px}';

  function create(hostEl, api) {
    const style = document.createElement('style');
    style.textContent = CSS;
    document.head.append(style);
    // The separate "app" tabs would open the same apps a second time.
    document.querySelectorAll('#matbar [data-mattab="texturecraft"], #matbar [data-mattab="materialcraft"]')
      .forEach((b) => { b.hidden = true; });
    let apps = null;
    return {
      show(tab) {
        if (!MAP[tab]) return;
        if (!apps) apps = global.FMCraftApps.create(hostEl, { onToast: api.onToast, importFile: api.importFile, desktop: null });
        apps.show(MAP[tab]);
      },
      loadGraph() {}, // MaterialCraft keeps its own graphs
    };
  }
  global.FMCraftHost = { create };
})(window);

