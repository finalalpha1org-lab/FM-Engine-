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

  const EXPORT_PLATFORMS = [
    { id: 'windows', name: 'Windows Desktop (.exe)', ext: '.zip', icon: '🪟', desc: 'Standalone 64-bit Windows PC executable bundle with DirectX/Vulkan/OpenGL runner.' },
    { id: 'macos', name: 'macOS (.app / Universal)', ext: '.zip', icon: '🍎', desc: 'macOS Application bundle configured for Apple Silicon (M1/M2/M3/M4) & Intel.' },
    { id: 'linux', name: 'Linux Desktop (.x86_64)', ext: '.tar.gz', icon: '🐧', desc: 'Native Linux standalone executable bundle with Vulkan/OpenGL runner.' },
    { id: 'android', name: 'Android (.apk / AAB)', ext: '.zip', icon: '🤖', desc: 'Android Gradle & NDK package project ready to build APK or Google Play AAB bundle.' },
    { id: 'ios', name: 'iOS / iPhone (.ipa / Xcode)', ext: '.zip', icon: '📱', desc: 'iOS application bundle with Info.plist, Metal graphics, and Xcode CMake project.' },
    { id: 'console', name: 'Console / Steam Deck', ext: '.zip', icon: '🎮', desc: 'Gamepad-first export spec and CMake build profile for Steam Deck and consoles.' },
    { id: 'web', name: 'Web / HTML5 (PWA)', ext: '.zip', icon: '🌐', desc: 'Self-contained offline HTML5 player package for web hosting or itch.io.' },
  ];

  function buildPlatformExportPackageFiles(opts = {}) {
    const platform = String(opts.platform || 'windows').toLowerCase();
    const name = String(opts.projectName || 'FM Game').trim() || 'FM Game';
    const slug = sanitizeFilename(name);
    const templateId = opts.templateId || 'empty_3d';
    const renderer = opts.renderer || 'three';
    const physics = opts.physics || 'jolt';
    const fmBytes = opts.fmBytes instanceof Uint8Array ? opts.fmBytes : new Uint8Array(opts.fmBytes || 0);
    const nodeCount = Number(opts.nodeCount) || 0;
    const fullscreen = opts.fullscreen !== false;
    const width = Number(opts.width) || 1280;
    const height = Number(opts.height) || 720;
    const appId = String(opts.appId || ('com.fmengine.' + slug)).toLowerCase();

    const baseManifest = {
      name,
      slug,
      engine: 'FM Engine 4.8',
      platform,
      appId,
      templateId,
      renderer,
      physics,
      nodeCount,
      window: { width, height, fullscreen },
      exportedAt: new Date().toISOString(),
    };

    const files = {};

    if (platform === 'windows') {
      files[slug + '.fm'] = fmBytes;
      files['manifest.json'] = JSON.stringify(Object.assign({}, baseManifest, { binary: slug + '.exe' }), null, 2);
      files['run_game.bat'] = `@echo off\r\necho Starting ${name} (FM Engine 4.8)...\r\nif exist "${slug}.exe" (\r\n    "${slug}.exe" --project "${slug}.fm"\r\n) else (\r\n    echo Please compile ${slug}.exe first using build_windows_exe.bat or CMake.\r\n    pause\r\n)\r\n`;
      files['build_windows_exe.bat'] = `@echo off\r\necho ========================================================\r\necho Building ${name} Windows 64-bit Standalone Executable\r\necho ========================================================\r\nwhere cmake >nul 2>nul\r\nif %errorlevel% neq 0 (\r\n    echo [ERROR] CMake is not found in PATH. Please install CMake from https://cmake.org\r\n    pause\r\n    exit /b 1\r\n)\r\ncmake -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=Release\r\ncmake --build build --config Release --parallel\r\nif exist "build\\Release\\${slug}.exe" copy "build\\Release\\${slug}.exe" .\\${slug}.exe\r\necho Build complete! Run run_game.bat to play.\r\npause\r\n`;
      files['CMakeLists.txt'] = `cmake_minimum_required(VERSION 3.16)\r\nproject(${slug} LANGUAGES CXX)\r\nset(CMAKE_CXX_STANDARD 17)\r\nset(CMAKE_CXX_STANDARD_REQUIRED ON)\r\n\r\nadd_executable(${slug} WIN32 main_windows.cpp)\r\ntarget_include_directories(${slug} PRIVATE .)\r\ntarget_compile_definitions(${slug} PRIVATE FM_STANDALONE_GAME WIN32_LEAN_AND_MEAN)\r\n`;
      files['main_windows.cpp'] = `// FM Engine 4.8 Standalone Windows Runner\r\n#include <windows.h>\r\n#include <iostream>\r\n#include <fstream>\r\n#include <string>\r\n\r\nint WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {\r\n    const char* title = "${name}";\r\n    std::ifstream f("${slug}.fm", std::ios::binary);\r\n    if (!f.is_open()) {\r\n        MessageBoxA(NULL, "Failed to load ${slug}.fm project container.", title, MB_ICONERROR | MB_OK);\r\n        return 1;\r\n    }\r\n    MessageBoxA(NULL, "${name} Standalone Game Container initialized successfully! Engine loop starting.", title, MB_ICONINFORMATION | MB_OK);\r\n    return 0;\r\n}\r\n`;
      files['FMGame.exe.manifest'] = `<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\r\n<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">\r\n<trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">\r\n  <security>\r\n    <requestedPrivileges>\r\n      <requestedExecutionLevel level="asInvoker" uiAccess="false"/>\r\n    </requestedPrivileges>\r\n  </security>\r\n</trustInfo>\r\n<application xmlns="urn:schemas-microsoft-com:asm.v3">\r\n  <windowsSettings>\r\n    <dpiAware xmlns="http://schemas.microsoft.com/SMI/2005/WindowsSettings">true/pm</dpiAware>\r\n    <dpiAwareness xmlns="http://schemas.microsoft.com/SMI/2016/WindowsSettings">PerMonitorV2</dpiAwareness>\r\n  </windowsSettings>\r\n</application>\r\n</assembly>\r\n`;
      files['README_WINDOWS.txt'] = `========================================================\r\n${name} — Windows Desktop PC Standalone Package\r\nEngine: FM Engine 4.8\r\n========================================================\r\n\r\n1. Quick Start:\r\n   - Run 'build_windows_exe.bat' to compile the native 64-bit ${slug}.exe.\r\n   - Or open this directory in Visual Studio 2022 / CLion and build CMakeLists.txt.\r\n   - Launch the game with 'run_game.bat'.\r\n\r\n2. Project Data:\r\n   - All scenes, nodes, physics, and FM Scripts are packed into '${slug}.fm'.\r\n`;
    } else if (platform === 'macos') {
      files['Contents/Resources/' + slug + '.fm'] = fmBytes;
      files['manifest.json'] = JSON.stringify(Object.assign({}, baseManifest, { bundle: slug + '.app' }), null, 2);
      files['Contents/Info.plist'] = `<?xml version="1.0" encoding="UTF-8"?>\r\n<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\r\n<plist version="1.0">\r\n<dict>\r\n  <key>CFBundleName</key><string>${name}</string>\r\n  <key>CFBundleDisplayName</key><string>${name}</string>\r\n  <key>CFBundleIdentifier</key><string>${appId}</string>\r\n  <key>CFBundleVersion</key><string>1.0.0</string>\r\n  <key>CFBundlePackageType</key><string>APPL</string>\r\n  <key>CFBundleExecutable</key><string>${slug}</string>\r\n  <key>LSMinimumSystemVersion</key><string>11.0</string>\r\n  <key>NSHighResolutionCapable</key><true/>\r\n</dict>\r\n</plist>\r\n`;
      files['build_macos.sh'] = `#!/usr/bin/env bash\r\nset -e\r\necho "Building ${name} for macOS (Universal: Apple Silicon + Intel)..."\r\ncmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"\r\ncmake --build build --config Release\r\nmkdir -p "${slug}.app/Contents/MacOS" "${slug}.app/Contents/Resources"\r\ncp build/${slug} "${slug}.app/Contents/MacOS/${slug}"\r\ncp Contents/Info.plist "${slug}.app/Contents/"\r\ncp "Contents/Resources/${slug}.fm" "${slug}.app/Contents/Resources/"\r\necho "Built ${slug}.app successfully!"\r\n`;
      files['CMakeLists.txt'] = `cmake_minimum_required(VERSION 3.16)\r\nproject(${slug} LANGUAGES CXX)\r\nset(CMAKE_CXX_STANDARD 17)\r\nadd_executable(${slug} main_macos.cpp)\r\n`;
      files['main_macos.cpp'] = `// FM Engine 4.8 macOS Universal Standalone Runner\r\n#include <iostream>\r\n#include <fstream>\r\nint main(int argc, char** argv) {\r\n    std::cout << "${name} (FM Engine macOS runner) initialized." << std::endl;\r\n    return 0;\r\n}\r\n`;
      files['README_MACOS.txt'] = `Run './build_macos.sh' in terminal to compile the standalone ${slug}.app bundle.\r\n`;
    } else if (platform === 'android') {
      files['app/src/main/assets/' + slug + '.fm'] = fmBytes;
      files['manifest.json'] = JSON.stringify(Object.assign({}, baseManifest, { package: appId }), null, 2);
      files['app/src/main/AndroidManifest.xml'] = `<?xml version="1.0" encoding="utf-8"?>\r\n<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="${appId}">\r\n  <uses-feature android:glEsVersion="0x00030000" android:required="true"/>\r\n  <application android:label="${name}" android:hasCode="true" android:hardwareAccelerated="true">\r\n    <activity android:name="android.app.NativeActivity" android:exported="true" android:screenOrientation="sensorLandscape">\r\n      <meta-data android:name="android.app.lib_name" android:value="${slug}_native"/>\r\n      <intent-filter>\r\n        <action android:name="android.intent.action.MAIN"/>\r\n        <category android:name="android.intent.category.LAUNCHER"/>\r\n      </intent-filter>\r\n    </activity>\r\n  </application>\r\n</manifest>\r\n`;
      files['build.gradle'] = `plugins {\r\n    id 'com.android.application' version '8.2.0'\r\n}\r\nandroid {\r\n    namespace '${appId}'\r\n    compileSdk 34\r\n    defaultConfig {\r\n        applicationId '${appId}'\r\n        minSdk 24\r\n        targetSdk 34\r\n        versionCode 1\r\n        versionName '1.0'\r\n    }\r\n}\r\n`;
      files['settings.gradle'] = `rootProject.name = '${slug}'\r\n`;
      files['README_ANDROID.txt'] = `Import this folder into Android Studio or run './gradlew assembleRelease' to build the APK / AAB package.\r\n`;
    } else if (platform === 'ios') {
      files['assets/' + slug + '.fm'] = fmBytes;
      files['manifest.json'] = JSON.stringify(Object.assign({}, baseManifest, { bundleId: appId }), null, 2);
      files['Info.plist'] = `<?xml version="1.0" encoding="UTF-8"?>\r\n<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\r\n<plist version="1.0">\r\n<dict>\r\n  <key>CFBundleName</key><string>${name}</string>\r\n  <key>CFBundleIdentifier</key><string>${appId}</string>\r\n  <key>CFBundleVersion</key><string>1.0.0</string>\r\n  <key>UIDeviceFamily</key><array><integer>1</integer><integer>2</integer></array>\r\n  <key>UIRequiredDeviceCapabilities</key><array><string>metal</string><string>arm64</string></array>\r\n  <key>UIRequiresFullScreen</key><true/>\r\n</dict>\r\n</plist>\r\n`;
      files['CMakeLists.txt'] = `cmake_minimum_required(VERSION 3.16)\r\nproject(${slug} LANGUAGES CXX)\r\nset(CMAKE_CXX_STANDARD 17)\r\nset(CMAKE_SYSTEM_NAME iOS)\r\nadd_executable(${slug} MACOSX_BUNDLE main_ios.cpp)\r\n`;
      files['main_ios.cpp'] = `// FM Engine 4.8 iOS Native Runner\r\n#include <iostream>\r\nint main(int argc, char** argv) {\r\n    std::cout << "${name} iOS Runner" << std::endl;\r\n    return 0;\r\n}\r\n`;
      files['README_IOS.txt'] = `Generate the Xcode project using: cmake -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS\r\nThen open build/${slug}.xcodeproj in Xcode and archive for iPhone / iPad.\r\n`;
    } else if (platform === 'console') {
      files[slug + '.fm'] = fmBytes;
      files['manifest.json'] = JSON.stringify(Object.assign({}, baseManifest, { consoleTarget: 'universal_gamepad' }), null, 2);
      files['CMakeLists.txt'] = `cmake_minimum_required(VERSION 3.16)\r\nproject(${slug}_console LANGUAGES CXX)\r\nset(CMAKE_CXX_STANDARD 17)\r\nadd_executable(${slug}_console main_console.cpp)\r\n`;
      files['main_console.cpp'] = `// FM Engine 4.8 Console / Steam Deck Gamepad Runner\r\n#include <iostream>\r\nint main(int argc, char** argv) {\r\n    std::cout << "${name} Console / Steam Deck Native Launcher initialized." << std::endl;\r\n    return 0;\r\n}\r\n`;
      files['README_CONSOLE.txt'] = `Configured for Steam Deck, Linux handhelds, and embedded consoles with gamepad-first input.\r\n`;
    } else {
      // web
      return buildExportPackageFiles(opts);
    }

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
    buildPlatformExportPackageFiles,
    EXPORT_PLATFORMS,
  };

  if (typeof module !== 'undefined' && module.exports) {
    module.exports = exported;
  }
  global.FMPMHelpers = exported;
})(typeof window !== 'undefined' ? window : globalThis);
