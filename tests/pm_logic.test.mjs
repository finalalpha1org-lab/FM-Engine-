import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const pm = require('../web-preview/js/pm-helpers.js');

test('filterAndSortProjects filters by search, category, starred and sorts cleanly', () => {
  const projects = [
    { id: '1', name: 'Zebra 3D', templateId: 'empty_3d', renderer: 'three', physics: 'jolt', modified: 1000, starred: false },
    { id: '2', name: 'Alpha Platformer', templateId: 'platformer_2d', renderer: 'babylon', physics: 'rapier', modified: 3000, starred: true },
    { id: '3', name: 'Main Menu', templateId: 'ui_showcase', renderer: 'three', physics: 'jolt', modified: 2000, starred: false },
    { id: '4', name: 'Sky World', templateId: 'starter_3d', renderer: 'three', physics: 'jolt', modified: 4000, starred: false },
  ];

  const recent = pm.filterAndSortProjects(projects, { category: 'all', sortMode: 'recent' });
  assert.deepEqual(recent.map((p) => p.id), ['4', '2', '3', '1']);

  const byName = pm.filterAndSortProjects(projects, { category: 'all', sortMode: 'name' });
  assert.deepEqual(byName.map((p) => p.id), ['2', '3', '4', '1']);

  const starredFirst = pm.filterAndSortProjects(projects, { category: 'all', sortMode: 'starred' });
  assert.equal(starredFirst[0].id, '2');

  const onlyStarred = pm.filterAndSortProjects(projects, { category: 'starred' });
  assert.deepEqual(onlyStarred.map((p) => p.id), ['2']);

  const only2d = pm.filterAndSortProjects(projects, { category: '2d' });
  assert.deepEqual(only2d.map((p) => p.id), ['2', '3']);

  const searchRapier = pm.filterAndSortProjects(projects, { filter: 'rapier' });
  assert.deepEqual(searchRapier.map((p) => p.id), ['2']);
});

test('formatProjectMeta formats unboxed middle-dot metadata without pill markup', () => {
  const rec = {
    templateId: 'starter_3d',
    renderer: 'three',
    physics: 'jolt',
    modified: Date.UTC(2026, 0, 15, 12, 0, 0),
    bytes: new Uint8Array(2048),
  };
  const meta = pm.formatProjectMeta(rec);
  assert.ok(meta.includes('3D Action Starter'));
  assert.ok(meta.includes('THREE'));
  assert.ok(meta.includes('JOLT'));
  assert.ok(meta.includes('2.0 KB'));
  assert.ok(!meta.includes('<span'));
});

test('buildGameBundleFiles assembles the playable web game (player + engine + project)', () => {
  const fmBytes = new Uint8Array([...'FMPROJ'].map((c) => c.charCodeAt(0)).concat([1, 2, 3]));
  const player = { entry: '<html>player</html>', files: { 'js/player.js': '// p', 'wasm/fm_engine.js': new Uint8Array([9, 9]) } };
  const files = pm.buildGameBundleFiles({ name: 'Sky Stage 1', fmBytes, player, width: 1920, height: 1080 });
  assert.deepEqual(Object.keys(files).sort(), ['game/fmgame.json', 'game/project.fm', 'index.html', 'js/player.js', 'wasm/fm_engine.js']);
  assert.equal(files['index.html'], '<html>player</html>');
  assert.equal(files['game/project.fm'], fmBytes);
  const cfg = JSON.parse(files['game/fmgame.json']);
  assert.equal(cfg.format, 'fm-game-1');
  assert.equal(cfg.name, 'Sky Stage 1');
  assert.equal(cfg.appId, 'com.fmengine.skystage1');
  assert.equal(cfg.project, 'project.fm');
  assert.deepEqual(cfg.window, { width: 1920, height: 1080, resizable: true });
  assert.throws(() => pm.buildGameBundleFiles({ fmBytes: new Uint8Array([1, 2, 3, 4, 5, 6]), player }), /FMPROJ/);
  assert.throws(() => pm.buildGameBundleFiles({ fmBytes, player: { entry: 'x', files: {} } }), /fm_engine\.js/);
  assert.throws(() => pm.buildGameBundleFiles({ fmBytes, player: { entry: 'x', files: { 'wasm/fm_engine.js': 'e', '../x': 'y' } } }), /bad player file/);
});

test('createStoredZip writes a valid ZIP that reads back byte for byte (CRC-32 checked)', () => {
  assert.equal(pm.crc32(new TextEncoder().encode('123456789')), 0xcbf43926);
  const files = { 'index.html': '<html>é</html>', 'game/project.fm': new Uint8Array([70, 77, 0, 255]), 'js/a.js': '' };
  const zip = pm.createStoredZip(files, new Date(2026, 11, 28, 10, 30, 0));
  assert.equal(zip[0], 0x50); assert.equal(zip[1], 0x4b);
  const back = pm.readStoredZip(zip);
  assert.deepEqual(Object.keys(back), Object.keys(files));
  assert.equal(new TextDecoder().decode(back['index.html']), '<html>é</html>');
  assert.deepEqual([...back['game/project.fm']], [70, 77, 0, 255]);
  assert.equal(back['js/a.js'].length, 0);
  const bad = zip.slice(); bad[31 + 'index.html'.length] ^= 1;  // flip a data byte of the first entry
  assert.throws(() => pm.readStoredZip(bad), /CRC/);
});

test('export platforms and application ids', () => {
  assert.deepEqual(pm.EXPORT_PLATFORMS.map((p) => p.id), ['web', 'windows', 'linux', 'macos', 'android', 'ios']);
  assert.equal(pm.EXPORT_PLATFORMS.find((p) => p.id === 'web').native, false);
  assert.ok(pm.EXPORT_PLATFORMS.filter((p) => p.id !== 'web').every((p) => p.native));
  assert.equal(pm.defaultAppId('My Super Game!'), 'com.fmengine.mysupergame');
  assert.equal(pm.defaultAppId('123'), 'com.fmengine.game123');
  assert.ok(pm.validAppId('com.studio.game') && !pm.validAppId('game') && !pm.validAppId('com.my-game') && !pm.validAppId('1x.y'));
});

