// ============================================================================
// FM Engine — Project Manager & HTML5 Export Pure Helpers (Browser + Node)
// ============================================================================
(function (global) {
  'use strict';

  const TEMPLATE_CATEGORIES = {
    empty_3d: '3D',
    starter_3d: '3D',
    platformer_2d: '2D',
    ui_showcase: 'UI',
  };

  function templateCategory(templateId) {
    return TEMPLATE_CATEGORIES[templateId] || '3D';
  }

  function templateDisplayName(templateId, templates) {
    if (Array.isArray(templates)) {
      const found = templates.find((t) => t.id === templateId);
      if (found) return found.name;
    }
    switch (templateId) {
      case 'starter_3d': return '3D Action Starter';
      case 'platformer_2d': return '2D Game Starter';
      case 'ui_showcase': return 'UI App / Menu';
      case 'empty_3d':
      default: return 'Empty 3D Scene';
    }
  }

  function filterAndSortProjects(projects, opts = {}) {
    const q = String(opts.filter || '').trim().toLowerCase();
    const cat = String(opts.category || 'all').trim().toLowerCase();
    const sortMode = String(opts.sortMode || 'recent').trim().toLowerCase();
    const list = Array.isArray(projects) ? projects.slice() : [];

    const filtered = list.filter((p) => {
      if (!p || !p.id) return false;
      if (cat === 'starred' && !p.starred) return false;
      const pCat = templateCategory(p.templateId).toLowerCase();
      if (cat === '3d' && pCat !== '3d') return false;
      if (cat === '2d' && pCat !== '2d' && pCat !== 'ui') return false;
      if (q) {
        const hay = [
          p.name || '',
          p.templateId || '',
          p.renderer || '',
          p.physics || '',
          templateDisplayName(p.templateId),
        ].join(' ').toLowerCase();
        if (!hay.includes(q)) return false;
      }
      return true;
    });

    filtered.sort((a, b) => {
      if (sortMode === 'name') {
        return String(a.name || '').localeCompare(String(b.name || ''));
      }
      if (sortMode === 'starred') {
        const sa = a.starred ? 1 : 0;
        const sb = b.starred ? 1 : 0;
        if (sa !== sb) return sb - sa;
      }
      const ma = Number(a.modified) || 0;
      const mb = Number(b.modified) || 0;
      if (mb !== ma) return mb - ma;
      return String(a.name || '').localeCompare(String(b.name || ''));
    });

    return filtered;
  }

  function formatSizeKB(bytesLen) {
    const n = Number(bytesLen) || 0;
    return (n / 1024).toFixed(1) + ' KB';
  }

  function formatProjectMeta(rec, templates) {
    if (!rec) return '';
    const tplName = templateDisplayName(rec.templateId, templates);
    const ren = (rec.renderer || 'three').toUpperCase();
    const phys = (rec.physics || 'jolt').toUpperCase();
    const size = formatSizeKB(rec.bytes ? (rec.bytes.byteLength || rec.bytes.length || 0) : (rec.sizeBytes || 0));
    const when = rec.modified ? new Date(rec.modified).toLocaleString() : 'Just now';
    return tplName + ' · ' + ren + ' · ' + phys + ' · ' + size + ' · ' + when;
  }

  function sanitizeFilename(name) {
    const s = String(name || 'project').trim().replace(/[^A-Za-z0-9._-]+/g, '_');
    return s || 'project';
  }

  function escapeHtml(s) {
    return String(s || '')
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }

  function buildExportPackageFiles(opts = {}) {
    const name = String(opts.projectName || 'FM Game').trim() || 'FM Game';
    const slug = sanitizeFilename(name);
    const templateId = opts.templateId || 'empty_3d';
    const renderer = opts.renderer || 'three';
    const physics = opts.physics || 'jolt';
    const fmBytes = opts.fmBytes instanceof Uint8Array ? opts.fmBytes : new Uint8Array(opts.fmBytes || 0);
    const nodeCount = Number(opts.nodeCount) || 0;
    const runtimeUrl = String(opts.runtimeUrl || './').replace(/\/?$/, '/');

    const manifest = JSON.stringify({
      name,
      slug,
      engine: 'FM Engine 4.8',
      templateId,
      renderer,
      physics,
      nodeCount,
      exportedAt: new Date().toISOString(),
      entry: 'index.html',
      projectArchive: slug + '.fm',
    }, null, 2);

    const html = `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>${escapeHtml(name)} — FM Engine Web Player</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  html, body { width: 100%; height: 100%; background: #141820; color: #e2e8f0; font-family: system-ui, -apple-system, sans-serif; display: flex; flex-direction: column; }
  header { display: flex; align-items: center; justify-content: space-between; padding: 12px 20px; background: #1c222d; border-bottom: 1px solid #2b3342; }
  main { flex: 1; display: flex; align-items: center; justify-content: center; padding: 24px; }
  .card { max-width: 560px; width: 100%; background: #1c222d; border: 1px solid #2f3849; border-radius: 8px; padding: 24px; display: flex; flex-direction: column; gap: 12px; }
  h1 { font-size: 20px; color: #f8fafc; }
  p { color: #94a3b8; line-height: 1.5; font-size: 14px; }
  .meta { font-family: ui-monospace, monospace; font-size: 12px; color: #cbd5e1; background: #141820; padding: 10px 12px; border-radius: 6px; border: 1px solid #262e3d; }
  .actions { display: flex; gap: 10px; flex-wrap: wrap; margin-top: 6px; }
  a.btn { display: inline-block; padding: 10px 16px; border-radius: 6px; text-decoration: none; font-weight: 600; font-size: 13px; background: #478cbf; color: #fff; }
  a.btn.sec { background: #2d3646; color: #e2e8f0; }
</style>
</head>
<body>
  <header>
    <strong>${escapeHtml(name)}</strong>
    <span>FM Engine 4.8 HTML5 Package</span>
  </header>
  <main>
    <div class="card">
      <h1>${escapeHtml(name)}</h1>
      <p>Packaged FM Engine project bundle. Serve this directory with any static web server or open the companion <code>${escapeHtml(slug)}.fm</code> project file directly inside FM Engine.</p>
      <div class="meta">Template: ${escapeHtml(templateId)}<br>Renderer: ${escapeHtml(renderer)}<br>Physics: ${escapeHtml(physics)}<br>Scene Nodes: ${nodeCount}</div>
      <div class="actions">
        <a class="btn" href="${escapeHtml(slug)}.fm" download>Download ${escapeHtml(slug)}.fm</a>
        <a class="btn sec" href="${escapeHtml(runtimeUrl)}">Open FM Engine Editor</a>
      </div>
    </div>
  </main>
</body>
</html>`;

    const files = {};
    files['index.html'] = html;
    files[slug + '.fm'] = fmBytes;
    files['manifest.json'] = manifest;
    return files;
  }

  const exported = {
    templateCategory,
    templateDisplayName,
    filterAndSortProjects,
    formatSizeKB,
    formatProjectMeta,
    sanitizeFilename,
    buildExportPackageFiles,
  };

  if (typeof module !== 'undefined' && module.exports) {
    module.exports = exported;
  }
  global.FMPMHelpers = exported;
})(typeof window !== 'undefined' ? window : globalThis);
