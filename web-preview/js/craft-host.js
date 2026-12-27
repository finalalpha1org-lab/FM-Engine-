// ============================================================================
// FM Engine — Built-in TextureCraft & MaterialCraft Studio Coordinator
// (web-preview/js/craft-host.js)
// ----------------------------------------------------------------------------
// 100% built-in inside FM Engine (0 ms open, zero downloads, zero iframes).
// Coordinates:
//   * FMTextureCraftStudio (web-preview/js/texturecraft-studio.js)
//   * FMMaterialCraftStudio (web-preview/js/materialcraft-studio.js)
//   * FMCraftShared (web-preview/js/craft-shared.js)
// ============================================================================
(function (global) {
  'use strict';

  const S = global.FMCraftShared;
  const TC = global.FMTextureCraftStudio;
  const MC = global.FMMaterialCraftStudio;
  const { h } = S;

  const APPS = {
    texturepaint: {
      id: 'texturepaint',
      title: 'Texture Paint',
      blurb: 'Built-in 3D/2D PBR studio · Assets Shelf · Multi-Set Layers & Masks · Export',
      importDir: 'res://textures/texturepaint/',
    },
    materialnodes: {
      id: 'materialnodes',
      title: 'Material Nodes',
      blurb: 'Built-in procedural studio · Explorer · 28 Nodes · 3D/2D & Histogram · 12 Templates',
      importDir: 'res://materials/materialnodes/',
    },
  };

  function create(hostEl, api) {
    let active = 'texturepaint';
    let expanded = false;

    const titleEl = h('span', { class: 'craft-title', text: 'Texture Paint' });
    const verEl = h('span', { class: 'craft-ver mono', text: 'Built-in' });
    const blurbEl = h('span', { class: 'dim grow craft-blurb', text: APPS.texturepaint.blurb });
    const exportBtn = h('button', { type: 'button', class: 'primary', text: 'Export Textures…', title: 'Export PBR texture maps' });
    const licBtn = h('button', { type: 'button', text: 'Licenses', title: 'View open-source license notes' });
    const expandBtn = h('button', { type: 'button', text: 'Expand', title: 'Toggle fullscreen workspace' });
    const bar = h('div', { class: 'craft-bar' }, titleEl, verEl, blurbEl, exportBtn, licBtn, expandBtn);

    const stage = h('div', { class: 'craft-stage' });
    const licDlg = S.createLicenseDialog();
    const tp = TC.create(api);
    const mn = MC.create(api);

    const panes = {
      texturepaint: h('div', { class: 'craft-pane', dataset: { app: 'texturepaint' } }, tp.el),
      materialnodes: h('div', { class: 'craft-pane', dataset: { app: 'materialnodes' } }, mn.el),
    };
    panes.materialnodes.hidden = true;
    stage.append(panes.texturepaint, panes.materialnodes);
    hostEl.replaceChildren(bar, stage);

    function updateBar() {
      const info = APPS[active] || APPS.texturepaint;
      titleEl.textContent = info.title;
      blurbEl.textContent = info.blurb;
      exportBtn.hidden = active !== 'texturepaint';
      expandBtn.textContent = expanded ? 'Compact' : 'Expand';
      hostEl.classList.toggle('craft-expanded', expanded);
    }

    function render() {
      updateBar();
      panes.texturepaint.hidden = active !== 'texturepaint';
      panes.materialnodes.hidden = active !== 'materialnodes';
      if (!hostEl.hidden) {
        if (active === 'texturepaint') tp.onShow();
        else mn.onShow();
      }
    }

    exportBtn.addEventListener('click', () => { if (tp.openExport) tp.openExport(); });
    expandBtn.addEventListener('click', () => { expanded = !expanded; updateBar(); if (active === 'materialnodes') mn.onShow(); });
    licBtn.addEventListener('click', () => licDlg.show());

    const onKey = (e) => {
      if (e.key === 'Escape' && expanded && !document.querySelector('dialog[open]')) {
        expanded = false;
        updateBar();
      }
    };
    window.addEventListener('keydown', onKey);

    return {
      show(app) { if (APPS[app]) active = app; render(); },
      render,
      get active() { return active; },
      loadGraph(g) { mn.loadGraph(g); },
      dispose() { window.removeEventListener('keydown', onKey); },
    };
  }

  global.FMCraftHost = {
    create,
    APPS,
    BRUSH_PRESETS: S.BRUSH_PRESETS,
    ALPHA_SHAPES: S.ALPHA_SHAPES,
    SMART_GENERATORS: S.SMART_GENERATORS,
  };
})(typeof window !== 'undefined' ? window : globalThis);
