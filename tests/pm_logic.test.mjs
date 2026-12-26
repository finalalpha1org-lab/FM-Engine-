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

test('buildExportPackageFiles produces index.html, manifest.json, and binary .fm file', () => {
  const fmBytes = new Uint8Array([70, 77, 80, 82]);
  const files = pm.buildExportPackageFiles({
    projectName: 'Sky Stage 1',
    templateId: 'starter_3d',
    renderer: 'three',
    physics: 'jolt',
    nodeCount: 7,
    fmBytes,
  });
  assert.ok(files['index.html'].includes('Sky Stage 1'));
  assert.ok(files['Sky_Stage_1.fm'] instanceof Uint8Array);
  const manifest = JSON.parse(files['manifest.json']);
  assert.equal(manifest.name, 'Sky Stage 1');
  assert.equal(manifest.nodeCount, 7);
  assert.equal(manifest.projectArchive, 'Sky_Stage_1.fm');
});

test('buildPlatformExportPackageFiles produces complete packaging sets for Windows, macOS, Android, iOS, Console', () => {
  const fmBytes = new Uint8Array([70, 77, 80, 82]);

  // Windows Desktop .exe
  const win = pm.buildPlatformExportPackageFiles({ platform: 'windows', projectName: 'My Super Game', fmBytes });
  assert.ok(win['My_Super_Game.fm'] instanceof Uint8Array);
  assert.ok(win['build_windows_exe.bat'].includes('Building My Super Game Windows 64-bit'));
  assert.ok(win['run_game.bat'].includes('My_Super_Game.exe'));
  assert.ok(win['main_windows.cpp'].includes('WinMain'));
  assert.ok(win['FMGame.exe.manifest'].includes('PerMonitorV2'));

  // macOS Desktop .app
  const mac = pm.buildPlatformExportPackageFiles({ platform: 'macos', projectName: 'My Super Game', fmBytes });
  assert.ok(mac['Contents/Resources/My_Super_Game.fm'] instanceof Uint8Array);
  assert.ok(mac['Contents/Info.plist'].includes('CFBundleExecutable'));
  assert.ok(mac['build_macos.sh'].includes('My_Super_Game.app'));

  // Android Mobile .apk
  const android = pm.buildPlatformExportPackageFiles({ platform: 'android', projectName: 'My Super Game', fmBytes });
  assert.ok(android['app/src/main/assets/My_Super_Game.fm'] instanceof Uint8Array);
  assert.ok(android['app/src/main/AndroidManifest.xml'].includes('android.app.NativeActivity'));
  assert.ok(android['build.gradle'].includes('compileSdk 34'));

  // iOS / iPhone .ipa
  const ios = pm.buildPlatformExportPackageFiles({ platform: 'ios', projectName: 'My Super Game', fmBytes });
  assert.ok(ios['assets/My_Super_Game.fm'] instanceof Uint8Array);
  assert.ok(ios['Info.plist'].includes('UIRequiredDeviceCapabilities'));
  assert.ok(ios['CMakeLists.txt'].includes('CMAKE_SYSTEM_NAME iOS'));

  // Console / Steam Deck
  const consolePkg = pm.buildPlatformExportPackageFiles({ platform: 'console', projectName: 'My Super Game', fmBytes });
  assert.ok(consolePkg['My_Super_Game.fm'] instanceof Uint8Array);
  assert.ok(consolePkg['CMakeLists.txt'].includes('My_Super_Game_console'));
});

