'use strict';

const express = require('express');
const path = require('path');
const fs = require('fs');

const app = express();
const PORT = Number(process.env.PORT) || 3000;
const HOST = '0.0.0.0';
const WEB_ROOT = path.join(__dirname, 'web-preview');

app.disable('x-powered-by');

app.get('/api/health', (_req, res) => {
  res.json({
    ok: true,
    engine: 'FM Engine 4.8 (web editor, JS runtime)',
    wasmArtifactPresent: fs.existsSync(path.join(WEB_ROOT, 'wasm', 'fm_engine.js')),
  });
});

// Serve the existing web-preview editor UI and JS modules directly.
app.use(express.static(WEB_ROOT, {
  etag: false,
  lastModified: false,
  setHeaders(res, filePath) {
    if (filePath.endsWith('.js') || filePath.endsWith('.mjs') || filePath.endsWith('.html') || filePath.endsWith('.css')) {
      res.setHeader('Cache-Control', 'no-store, no-cache, must-revalidate');
    }
  },
}));

// Never return HTML fallback for missing JS/CSS/vendor module files (prevents MIME type errors).
app.get(['/vendor/*', '/js/*', '*.js', '*.mjs', '*.css', '*.wasm'], (_req, res) => {
  res.status(404).type('text/plain').send('Asset not found');
});

// Fallback to index.html for SPA/deep paths.
app.get('*', (_req, res) => {
  res.setHeader('Cache-Control', 'no-store');
  res.sendFile(path.join(WEB_ROOT, 'index.html'));
});

app.listen(PORT, HOST, () => {
  console.log(`[FM Engine] Web Editor listening on http://${HOST}:${PORT}`);
});
