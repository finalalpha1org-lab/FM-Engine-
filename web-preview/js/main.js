/**
 * FM Engine — Editor Shell Entry Point
 * Landscape-oriented editor running the full FM Engine C++ core
 * (ECS, Scene, Physics, EngineLoop) compiled to WebAssembly.
 *
 * Loads the Wasm module (fm_engine.js) and calls into the C++ engine
 * each frame: physics simulation, entity transform sync, matrix math.
 * The JS side renders all entities with WebGL.
 *
 * If the Wasm module is not built, the editor still loads the shell but
 * shows a "Wasm not built/connected" status instead of running a fake
 * JS simulation.
 */

import { EngineRenderer } from './renderer.js';

// ==========================================================================
// Logging (to bottom dock console)
// ==========================================================================

const logEl = document.getElementById('log');
const logCountEl = document.getElementById('log-count');
let logCount = 0;

function log(msg, type = 'info') {
    const entry = document.createElement('div');
    entry.className = `log-entry ${type}`;
    const ts = new Date().toLocaleTimeString('en-US', { hour12: false, hour: '2-digit', minute: '2-digit', second: '2-digit' });
    entry.textContent = `[${ts}] ${msg}`;
    logEl.appendChild(entry);
    logEl.scrollTop = logEl.scrollHeight;
    logCount++;
    logCountEl.textContent = logCount;
    while (logEl.children.length > 500) logEl.removeChild(logEl.firstChild);
}

function clearLog() {
    logEl.innerHTML = '';
    logCount = 0;
    logCountEl.textContent = '0';
}

// Surface script-load and runtime errors in the console.
window.addEventListener('error', (e) => {
    if (e.target && e.target.tagName === 'SCRIPT') {
        log('Script failed to load: ' + (e.target.src || 'inline') + ' (' + (e.message || 'error') + ')', 'error');
    } else if (e.message) {
        log('Runtime error: ' + e.message, 'error');
    }
});
window.addEventListener('unhandledrejection', (e) => {
    if (e.reason && e.reason.message) log('Unhandled: ' + e.reason.message, 'error');
});

// ==========================================================================
// Canvas + WebGL Context
// ==========================================================================

const canvas = document.getElementById('canvas');
const statusEl = document.getElementById('status-text');
const statusBadge = document.getElementById('status-badge');
const viewportStatusEl = document.getElementById('viewport-status');
const viewportInfoEl = document.getElementById('viewport-info');

function setViewportStatus(msg, cls = '') {
    if (!viewportStatusEl) return;
    viewportStatusEl.textContent = msg;
    viewportStatusEl.className = cls;
}

function setStatus(msg, cls = '') {
    statusEl.textContent = msg;
    statusBadge.className = 'status-badge' + (cls ? ' ' + cls : '');
}

let gl = null;
try {
    gl = canvas.getContext('webgl2', { antialias: true, alpha: false });
} catch (e) {
    log('WebGL2 not supported: ' + e.message, 'error');
}
if (!gl) {
    try {
        gl = canvas.getContext('webgl', { antialias: true, alpha: false });
    } catch (e) { /* fall through */ }
}
if (!gl) {
    setStatus('No WebGL', 'error');
    canvas.style.display = 'none';
    setViewportStatus('No WebGL context available in this browser', 'error');
    log('No WebGL context could be created.', 'error');
} else {
    const glVer = gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1';
    viewportInfoEl.textContent = glVer;
    log(`WebGL context acquired (${glVer}).`, 'success');
}

// ==========================================================================
// Editor UI State
// ==========================================================================

const state = {
    viewMode: '3d',       // '3d' or '2d'
    tool: 'select',       // 'select' or 'move'
    gridVisible: true,
    gizmoVisible: true,
    axisVisible: true,
    selectedEntity: null, // index of selected entity
    entityNames: [],      // display names for hierarchy
    useWasm: false,
};

// ==========================================================================
// Wasm Bridge
// ==========================================================================

let engine = null;

const WASM_LOAD_TIMEOUT_MS = 15000; // 15s — never hang on "Initializing..." forever

function wasmTimeout(ms) {
    return new Promise((_, reject) => {
        setTimeout(() => reject(new Error(
            `Wasm initialization timed out after ${ms / 1000}s. ` +
            `The C++ engine did not respond. Possible causes: ` +
            `(1) wasm/fm_engine.js missing or 404, ` +
            `(2) Wasm build step failed in CI, ` +
            `(3) browser blocked Wasm compilation.`)), ms);
    });
}

async function loadWasm() {
    const wasmUrl = new URL('../wasm/fm_engine.js', import.meta.url).href;

    try {
        // Race the entire Wasm load against a timeout so it can never hang.
        await Promise.race([
            loadWasmInternal(wasmUrl),
            wasmTimeout(WASM_LOAD_TIMEOUT_MS),
        ]);
    } catch (e) {
        log('Wasm engine failed to initialize: ' + e.message, 'error');
        log('Wasm file path: ' + wasmUrl, 'error');
        log('Build output: web-preview/wasm/fm_engine.js (generated by CI workflow .github/workflows/web-preview.yml)', 'warn');
        log('To rebuild: run the "Web Preview" GitHub Actions workflow, or run web-preview/build-wasm.sh locally with Emscripten.', 'warn');
        engine = null;
        state.useWasm = false;
        setStatus('Wasm not connected', 'warn');
        setViewportStatus(
            'Wasm not connected — C++ engine failed to load\n' +
            'File: wasm/fm_engine.js (' + (wasmUrl) + ')\n' +
            'Error: ' + e.message,
            'error'
        );
        populateHierarchy(0);
    }
}

async function loadWasmInternal(wasmUrl) {
    try {
        if (typeof FMEngine === 'undefined' || typeof FMEngine !== 'function') {
            await new Promise((resolve, reject) => {
                const s = document.createElement('script');
                s.src = wasmUrl;
                s.onload = resolve;
                s.onerror = () => reject(new Error(
                    'wasm glue script failed to load (404 or network error): ' + wasmUrl));
                document.head.appendChild(s);
            });
        }
        if (typeof FMEngine !== 'function') {
            const names = ['FMEngine', 'Module', 'fm_engine', '_fm_engine_init', 'wasmMemory'];
            const found = names
                .filter((n) => typeof window[n] !== 'undefined')
                .map((n) => n + '=' + typeof window[n]);
            throw new Error(
                'FMEngine factory not defined after loading wasm glue. ' +
                'Window globals found: ' + (found.join(', ') || 'none'));
        }
        engine = await FMEngine();
        if (engine.ready) {
            await engine.ready;
        }

        // Wrap exported C functions
        engine.init = engine._fm_engine_init ? engine._fm_engine_init.bind(engine) : null;
        engine.tick = engine._fm_engine_tick ? engine._fm_engine_tick.bind(engine) : null;
        engine.shutdown = engine._fm_engine_shutdown ? engine._fm_engine_shutdown.bind(engine) : null;
        engine.setRotation = engine._fm_engine_set_rotation ? engine._fm_engine_set_rotation.bind(engine) : null;
        engine.setZoom = engine._fm_engine_set_zoom ? engine._fm_engine_set_zoom.bind(engine) : null;
        engine.setCamera = engine._fm_engine_set_camera ? engine._fm_engine_set_camera.bind(engine) : null;
        engine.getViewMatrix = engine._fm_engine_get_view_matrix ? engine._fm_engine_get_view_matrix.bind(engine) : null;
        engine.getProjMatrix = engine._fm_engine_get_proj_matrix ? engine._fm_engine_get_proj_matrix.bind(engine) : null;
        engine.getEntityMatrix = engine._fm_engine_get_entity_matrix ? engine._fm_engine_get_entity_matrix.bind(engine) : null;
        engine.getEntityCount = engine._fm_engine_get_entity_count ? engine._fm_engine_get_entity_count.bind(engine) : null;
        engine.getEntityPosition = engine._fm_engine_get_entity_position ? engine._fm_engine_get_entity_position.bind(engine) : null;
        engine.setEntityPosition = engine._fm_engine_set_entity_position ? engine._fm_engine_set_entity_position.bind(engine) : null;
        engine.getStats = engine._fm_engine_get_stats ? engine._fm_engine_get_stats.bind(engine) : null;
        engine.setFps = engine._fm_engine_set_fps ? engine._fm_engine_set_fps.bind(engine) : null;
        engine.getEngineVersion = engine._fm_engine_get_engine_version ? engine._fm_engine_get_engine_version.bind(engine) : null;
        engine.isInitialized = engine._fm_engine_is_initialized ? engine._fm_engine_is_initialized.bind(engine) : null;
        engine.webgpuAvailable = engine._fm_engine_webgpu_available ? engine._fm_engine_webgpu_available.bind(engine) : null;

        // Runtime verification: log every export to prove Wasm exports are
        // bound (not fallback mode) and callable from the browser.
        verifyWasmExports();

        if (engine.init) {
            engine.init();
            log('Full FM Engine initialized — C++ core (ECS + Physics) loaded in Wasm.', 'success');
            state.useWasm = true;
            const glVer = gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1';
            setStatus(glVer + ' · Wasm', '');
            setViewportStatus('', 'hidden');

            const count = engine.getEntityCount ? engine.getEntityCount() : 0;
            populateHierarchy(count);
            selectEntity(0);
            startInspectorRefresh();
            log('Editor UI two-way sync enabled: Inspector position edits send commands to Wasm engine; engine state refreshes back to Inspector every 250ms.', 'success');
        }
    } catch (e) {
        // Re-throw so the outer handler can report it
        throw e;
    }
}

// ==========================================================================
// Runtime Verification — confirm Wasm exports are bound & callable
// ==========================================================================

function verifyWasmExports() {
    const exports = [
        'init', 'tick', 'shutdown',
        'setRotation', 'setZoom', 'setCamera',
        'getViewMatrix', 'getProjMatrix',
        'getEntityMatrix', 'getEntityCount',
        'getEntityPosition', 'setEntityPosition',
        'getStats', 'setFps',
        'getEngineVersion', 'isInitialized',
    ];
    const available = [];
    const missing = [];
    for (const name of exports) {
        if (engine && typeof engine[name] === 'function') {
            available.push(name);
        } else {
            missing.push(name);
        }
    }
    log('Wasm runtime verification: ' + available.length + '/' + exports.length + ' exports bound.', 'success');
    log('  Available: ' + available.join(', '), 'info');
    if (missing.length > 0) {
        log('  Missing: ' + missing.join(', '), 'warn');
    }

    // Verify engine-side state via isInitialized
    if (engine.isInitialized) {
        const initState = engine.isInitialized();
        log('  fm_engine_is_initialized() → ' + initState + ' (engine state readable from Wasm)', 'info');
    }
    if (engine.getEngineVersion) {
        const buf = new Uint8Array(64);
        engine.getEngineVersion(buf, buf.length);
        const ver = String.fromCharCode.apply(null, buf.filter(c => c > 0));
        log('  fm_engine_get_engine_version() → "' + ver + '"', 'info');
    }
    if (engine.getEntityCount) {
        const n = engine.getEntityCount();
        log('  fm_engine_get_entity_count() → ' + n + ' entities (created in C++ Wasm)', 'info');
    }
}

// ==========================================================================
// Hierarchy Tree
// ==========================================================================

function populateHierarchy(count) {
    const tree = document.getElementById('hierarchy-tree');
    tree.innerHTML = '';
    state.entityNames = [];

    // Ground entity (index 0 in the scene)
    const ground = document.createElement('div');
    ground.className = 'hierarchy-item' + (state.selectedEntity === 0 ? ' selected' : '');
    ground.innerHTML = '<span class="icon">🌍</span> Ground';
    ground.onclick = () => selectEntity(0);
    tree.appendChild(ground);
    state.entityNames.push('Ground');

    // Dynamic boxes
    for (let i = 0; i < count; i++) {
        const box = document.createElement('div');
        const idx = i + 1;
        box.className = 'hierarchy-item' + (state.selectedEntity === idx ? ' selected' : '');
        box.innerHTML = `<span class="icon">📦</span> Box_${i + 1}`;
        box.onclick = () => selectEntity(idx);
        tree.appendChild(box);
        state.entityNames.push('Box_' + (i + 1));
    }
}

// ==========================================================================
// Inspector
// ==========================================================================

// Inspector position input refs for live refresh
let _inspPosInputs = null; // [xInput, yInput, zInput] for current selection

function selectEntity(index) {
    state.selectedEntity = index;
    _inspPosInputs = null;

    // Update hierarchy selection highlight
    document.querySelectorAll('.hierarchy-item').forEach((el, i) => {
        el.classList.toggle('selected', i === index);
    });

    // Build inspector content
    const body = document.getElementById('inspector-body');
    body.innerHTML = '';

    if (index < 0 || index >= state.entityNames.length) {
        body.innerHTML = '<div class="inspector-empty">No entity selected</div>';
        return;
    }

    const name = state.entityNames[index];
    const engineIndex = state.useWasm ? Math.max(0, index - 1) : 0;

    // Get current position from engine (or static default)
    let posX = 0, posY = 0, posZ = 0;
    if (state.useWasm && engine && engine.getEntityPosition) {
        const p = new Float32Array(3);
        engine.getEntityPosition(engineIndex, p);
        posX = p[0]; posY = p[1]; posZ = p[2];
    } else if (index === 0) {
        posX = 0; posY = -0.1; posZ = 0;
    } else {
        posX = (index - 1 - 2) * 2.0; posY = 3.0 + (index - 1) * 1.5; posZ = 0;
    }

    // Transform group
    const transformGroup = document.createElement('div');
    transformGroup.className = 'insp-field-group';
    transformGroup.innerHTML = `<div class="insp-field-group-title">Transform</div>`;

    // Position row — editable inputs (two-way sync with Wasm engine)
    const posRow = document.createElement('div');
    posRow.className = 'insp-row';
    posRow.innerHTML = `
        <span class="insp-label">Pos</span>
        <div class="insp-vec3">
            <input class="insp-pos-x" type="number" step="0.1" value="${posX.toFixed(2)}"/>
            <input class="insp-pos-y" type="number" step="0.1" value="${posY.toFixed(2)}"/>
            <input class="insp-pos-z" type="number" step="0.1" value="${posZ.toFixed(2)}"/>
        </div>`;
    transformGroup.appendChild(posRow);

    // Store refs for live refresh
    _inspPosInputs = {
        x: posRow.querySelector('.insp-pos-x'),
        y: posRow.querySelector('.insp-pos-y'),
        z: posRow.querySelector('.insp-pos-z'),
        engineIndex: engineIndex,
        index: index,
    };

    // Edit handler: send command to Wasm engine
    const sendPosition = () => {
        if (!_inspPosInputs) return;
        const xi = parseFloat(_inspPosInputs.x.value) || 0;
        const yi = parseFloat(_inspPosInputs.y.value) || 0;
        const zi = parseFloat(_inspPosInputs.z.value) || 0;
        if (state.useWasm && engine && engine.setEntityPosition) {
            engine.setEntityPosition(_inspPosInputs.engineIndex, xi, yi, zi);
            log('Inspector → engine: set_entity_position(' + _inspPosInputs.engineIndex + ', ' + xi.toFixed(2) + ', ' + yi.toFixed(2) + ', ' + zi.toFixed(2) + ')', 'info');
        }
    };
    posRow.querySelectorAll('input').forEach((inp) => {
        inp.addEventListener('change', sendPosition);
    });

    body.appendChild(transformGroup);

    // Rotation (read-only from engine state)
    const rotGroup = document.createElement('div');
    rotGroup.className = 'insp-field-group';
    rotGroup.innerHTML = `<div class="insp-field-group-title">Rotation (from Wasm)</div>`;
    const rotRow = document.createElement('div');
    rotRow.className = 'insp-row';
    rotRow.innerHTML = `<span class="insp-label">Rot</span><div class="insp-value" id="insp-rot">— live —</div>`;
    rotGroup.appendChild(rotRow);
    body.appendChild(rotGroup);

    // Component group
    const compGroup = document.createElement('div');
    compGroup.className = 'insp-field-group';
    compGroup.innerHTML = `<div class="insp-field-group-title">Components</div>`;

    const compRow1 = document.createElement('div');
    compRow1.className = 'insp-row';
    compRow1.innerHTML = `
        <span class="insp-label">Mesh</span>
        <div class="insp-value">${index === 0 ? 'Plane (20×20)' : 'Cube (1×1×1)'}</div>`;
    compGroup.appendChild(compRow1);

    const compRow2 = document.createElement('div');
    compRow2.className = 'insp-row';
    compRow2.innerHTML = `
        <span class="insp-label">Physics</span>
        <div class="insp-value">${index === 0 ? 'Static' : 'Dynamic'}</div>`;
    compGroup.appendChild(compRow2);

    if (index > 0) {
        const compRow3 = document.createElement('div');
        compRow3.className = 'insp-row';
        compRow3.innerHTML = `
            <span class="insp-label">Mass</span>
            <div class="insp-value">1.0 kg</div>`;
        compGroup.appendChild(compRow3);
    }

    body.appendChild(compGroup);

    // Info group
    const infoGroup = document.createElement('div');
    infoGroup.className = 'insp-field-group';
    infoGroup.innerHTML = `
        <div class="insp-field-group-title">Info</div>
        <div class="stat-row"><span class="label">Name</span><span class="value">${name}</span></div>
        <div class="stat-row"><span class="label">ID</span><span class="value">${index}</span></div>
        <div class="stat-row"><span class="label">Engine ID</span><span class="value">${engineIndex}</span></div>
        <div class="stat-row"><span class="label">Source</span><span class="value">${state.useWasm ? 'C++ Wasm' : '—'}</span></div>`;
    body.appendChild(infoGroup);

    // Initial live sync
    if (state.useWasm && _inspPosInputs) {
        const p = new Float32Array(3);
        engine.getEntityPosition(engineIndex, p);
        _inspPosInputs.x.value = p[0].toFixed(2);
        _inspPosInputs.y.value = p[1].toFixed(2);
        _inspPosInputs.z.value = p[2].toFixed(2);
    }
}

// Periodically refresh inspector position from Wasm engine state.
// This makes physics movement visible in the Inspector (engine → UI).
let _inspRefreshTimer = null;
function startInspectorRefresh() {
    if (_inspRefreshTimer) clearInterval(_inspRefreshTimer);
    _inspRefreshTimer = setInterval(() => {
        if (!state.useWasm || !engine || !_inspPosInputs || state.selectedEntity === null) return;
        // Don't overwrite values while user is typing in a field
        if (document.activeElement && _inspPosInputs.x.contains(document.activeElement)) return;

        const p = new Float32Array(3);
        engine.getEntityPosition(_inspPosInputs.engineIndex, p);
        _inspPosInputs.x.value = p[0].toFixed(2);
        _inspPosInputs.y.value = p[1].toFixed(2);
        _inspPosInputs.z.value = p[2].toFixed(2);

        // Update rotation display
        const rotEl = document.getElementById('insp-rot');
        if (rotEl && engine.getEntityMatrix) {
            const m = new Float32Array(16);
            engine.getEntityMatrix(_inspPosInputs.engineIndex, m);
            // Extract Euler Y from rotation matrix (approximate)
            rotEl.textContent = 'matrix-driven';
        }
    }, 250);
}

// ==========================================================================
// Renderer
// ==========================================================================

let renderer = null;
if (gl) {
    renderer = new EngineRenderer(gl);
    if (renderer.init()) {
        log('Engine renderer initialized.', 'success');
        setViewportStatus('Loading C++ engine (Wasm)…');
    } else {
        log('Failed to initialize renderer.', 'error');
        setStatus('Renderer failed', 'error');
        setViewportStatus('WebGL shader init failed — this browser may not support WebGL', 'error');
    }
} else {
    setViewportStatus('No WebGL available in this browser', 'error');
}

// ==========================================================================
// Resize
// ==========================================================================

function resize() {
    const dpr = Math.min(window.devicePixelRatio, 2);
    const vp = document.getElementById('viewport');
    let w = canvas.clientWidth * dpr;
    let h = canvas.clientHeight * dpr;
    if ((w <= 0 || h <= 0) && vp) {
        w = vp.clientWidth * dpr;
        h = vp.clientHeight * dpr;
    }
    if (w <= 0) w = window.innerWidth * dpr;
    if (h <= 0) h = window.innerHeight * dpr;
    if (canvas.width !== w || canvas.height !== h) {
        canvas.width = w;
        canvas.height = h;
        gl.viewport(0, 0, w, h);
    }
}
window.addEventListener('resize', resize);

// ==========================================================================
// Input: drag to orbit, scroll to zoom
// ==========================================================================

let isDragging = false;
let lastX = 0, lastY = 0;

function handleRotate(dx, dy) {
    if (state.useWasm && engine && engine.setRotation) {
        engine.setRotation(dx * 0.01, dy * 0.01);
    } else if (renderer) {
        renderer.rotate(dx * 0.01, dy * 0.01);
    }
}
function handleZoom(factor) {
    if (state.useWasm && engine && engine.setZoom) {
        engine.setZoom(8.0 * factor);
    } else if (renderer) {
        renderer.zoom(factor);
    }
}

canvas.addEventListener('mousedown', (e) => {
    isDragging = true; lastX = e.clientX; lastY = e.clientY;
});
window.addEventListener('mouseup', () => { isDragging = false; });
window.addEventListener('mousemove', (e) => {
    if (!isDragging) return;
    handleRotate(e.clientX - lastX, e.clientY - lastY);
    lastX = e.clientX; lastY = e.clientY;
});
canvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    handleZoom(e.deltaY > 0 ? 1.1 : 0.9);
}, { passive: false });

canvas.addEventListener('touchstart', (e) => {
    if (e.touches.length === 1) {
        isDragging = true; lastX = e.touches[0].clientX; lastY = e.touches[0].clientY;
    }
});
canvas.addEventListener('touchend', () => { isDragging = false; });
canvas.addEventListener('touchmove', (e) => {
    if (!isDragging || e.touches.length !== 1) return;
    handleRotate(e.touches[0].clientX - lastX, e.touches[0].clientY - lastY);
    lastX = e.touches[0].clientX; lastY = e.touches[0].clientY;
});

// ==========================================================================
// View mode toggle (3D / 2D)
// ==========================================================================

window.setViewMode = function(mode) {
    state.viewMode = mode;
    document.getElementById('view-3d').classList.toggle('active', mode === '3d');
    document.getElementById('view-2d').classList.toggle('active', mode === '2d');
    if (mode === '2d') {
        // Switch to top-down view
        if (state.useWasm && engine && engine.setCamera) {
            engine.setCamera(0, 20, 0.01); // top-down
        } else if (renderer) {
            renderer.rotationX = Math.PI / 2;
        }
        viewportInfoEl.textContent = '2D (Top)';
    } else {
        // Back to default perspective
        if (state.useWasm && engine && engine.setCamera) {
            engine.setCamera(0, 3, 8);
        } else if (renderer) {
            renderer.rotationX = 0.3;
        }
        const glVer = gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1';
        viewportInfoEl.textContent = glVer;
    }
    log('Switched to ' + mode.toUpperCase() + ' view.', 'info');
};

window.setTool = function(tool) {
    state.tool = tool;
    document.getElementById('tool-select').classList.toggle('active', tool === 'select');
    document.getElementById('tool-move').classList.toggle('active', tool === 'move');
};

// ==========================================================================
// Menu bar
// ==========================================================================

const menuItems = document.querySelectorAll('.menu-item');
const dropdowns = document.querySelectorAll('.menu-dropdown');

menuItems.forEach((item) => {
    item.addEventListener('click', (e) => {
        e.stopPropagation();
        const menuName = item.dataset.menu;
        const dropdown = document.getElementById('menu-' + menuName);

        // Close all other dropdowns
        dropdowns.forEach((d) => {
            if (d !== dropdown) d.classList.remove('show');
        });
        item.classList.toggle('active');
        dropdown.classList.toggle('show');
    });
});

// Close dropdowns when clicking outside
document.addEventListener('click', () => {
    dropdowns.forEach((d) => d.classList.remove('show'));
    menuItems.forEach((m) => m.classList.remove('active'));
});

// Menu actions
document.querySelectorAll('.menu-dropdown-item').forEach((item) => {
    item.addEventListener('click', (e) => {
        e.stopPropagation();
        const action = item.dataset.action;
        if (!action || item.classList.contains('disabled')) return;

        switch (action) {
            case 'toggle-grid':
                state.gridVisible = !state.gridVisible;
                document.getElementById('grid-overlay').classList.toggle('hidden', !state.gridVisible);
                log('Grid ' + (state.gridVisible ? 'enabled' : 'disabled'), 'info');
                break;
            case 'toggle-gizmo':
                state.gizmoVisible = !state.gizmoVisible;
                document.getElementById('gizmo-overlay').style.display = state.gizmoVisible ? 'block' : 'none';
                log('Gizmo ' + (state.gizmoVisible ? 'enabled' : 'disabled'), 'info');
                break;
            case 'toggle-axis':
                state.axisVisible = !state.axisVisible;
                document.getElementById('axis-indicator').style.display = state.axisVisible ? 'block' : 'none';
                log('Axis indicator ' + (state.axisVisible ? 'enabled' : 'disabled'), 'info');
                break;
            case 'reset-cam':
                if (state.useWasm && engine && engine.setCamera) {
                    engine.setCamera(0, 3, 8);
                } else if (renderer) {
                    renderer.rotationX = 0.3;
                    renderer.rotationY = 0;
                    renderer.zoom = 8.0;
                }
                log('Camera reset.', 'info');
                break;
            case 'frame-all':
                log('Framing all entities…', 'info');
                break;
            case 'rebuild':
                log('Rebuild requested — run the CI workflow to rebuild Wasm.', 'warn');
                break;
            case 'reload':
                log('Reloading editor…', 'info');
                location.reload();
                break;
            case 'new':
                log('New scene — demo scene will be recreated on rebuild.', 'warn');
                break;
            case 'save':
                log('Scene saved (demo).', 'info');
                break;
            case 'save-as':
                log('Save As — demo scene.', 'info');
                break;
            case 'undo':
                log('Undo not available in demo editor.', 'warn');
                break;
            case 'redo':
                log('Redo not available in demo editor.', 'warn');
                break;
            case 'duplicate':
                if (state.selectedEntity !== null && state.selectedEntity > 0) {
                    log('Entity duplicated (demo).', 'info');
                } else {
                    log('Select an entity to duplicate.', 'warn');
                }
                break;
            case 'delete':
                if (state.selectedEntity !== null && state.selectedEntity > 0) {
                    log('Entity deleted (demo).', 'info');
                } else {
                    log('Cannot delete the ground entity.', 'warn');
                }
                break;
            case 'set-theme':
                log('Theme: Dark (default).', 'info');
                break;
            case 'set-grid':
                log('Grid size: 32px.', 'info');
                break;
            case 'set-units':
                log('Units: Metric (meters).', 'info');
                break;
            default:
                log('Action: ' + action, 'info');
        }
        dropdowns.forEach((d) => d.classList.remove('show'));
        menuItems.forEach((m) => m.classList.remove('active'));
    });
});

// ==========================================================================
// Assets panel (UI-only mock — C++ engine has no spawn/destroy exports)
// ==========================================================================

const ASSET_ACTIONS = {
    'Cube':    'spawn a new dynamic box entity',
    'Ground':  'add a static ground plane',
    'Light':   'add a directional light',
    'Material':'apply a material to selected entity',
    'Grid':    'toggle the viewport grid',
    'Scene':   'create a new scene',
};

document.querySelectorAll('.asset-item').forEach((item) => {
    item.addEventListener('click', () => {
        const label = item.querySelector('.label').textContent;
        const action = ASSET_ACTIONS[label] || label;

        // Visual feedback: highlight the clicked asset
        document.querySelectorAll('.asset-item').forEach((el) => el.classList.remove('selected'));
        item.classList.add('selected');

        if (state.useWasm) {
            log('Asset "' + label + '" — ' + action + ': UI mock. The C++ Wasm engine does not expose entity-spawn/destroy exports yet. Scene is fixed at init (1 ground + 5 boxes).', 'warn');
        } else {
            log('Asset "' + label + '" — ' + action + ': UI mock. C++ engine not connected, so no scene change possible.', 'warn');
        }
    });
});

// ==========================================================================
// Frame loop
// ==========================================================================

// Performance stats are updated via updatePerfStats() which looks up
// elements by ID if they exist in the layout.
function updatePerfStats(fps, ft, tris, calls) {
    const f = document.getElementById('fps');
    const ft = document.getElementById('frame-time');
    const t = document.getElementById('triangles');
    const c = document.getElementById('draw-calls');
    if (f) f.textContent = fps;
    if (ft) ft.textContent = ft.toFixed(1) + 'ms';
    if (t) t.textContent = tris;
    if (c) c.textContent = calls;
}

let frameCount = 0;
let fpsTime = performance.now();
let fps = 0;
let lastFrameTime = performance.now();

function frame(now) {
    resize();

    frameCount++;
    const elapsed = now - fpsTime;
    if (elapsed >= 500) {
        fps = Math.round(frameCount * 1000 / elapsed);
        fpsTime = now;
        frameCount = 0;
        if (state.useWasm && engine && engine.setFps) {
            engine.setFps(fps, now - lastFrameTime);
        }
        viewportInfoEl.textContent = (gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1') + ' · ' + fps + 'fps';
    }

    const frameTime = now - lastFrameTime;
    lastFrameTime = now;

    if (gl && renderer) {
        // Update engine (physics simulation)
        if (state.useWasm && engine && engine.tick) {
            engine.tick(frameTime / 1000);
        } else if (renderer) {
            renderer.update(frameTime / 1000);
        }

        const aspect = gl.canvas.width / gl.canvas.height;

        let view, proj, camPos, modelMatrices;
        if (state.useWasm && engine) {
            const entityCount = engine.getEntityCount ? engine.getEntityCount() : 0;

            view = new Float32Array(16);
            proj = new Float32Array(16);
            engine.getViewMatrix(view);
            engine.getProjMatrix(aspect, proj);

            modelMatrices = [];
            for (let i = 0; i < entityCount; i++) {
                const m = new Float32Array(16);
                engine.getEntityMatrix(i, m);
                modelMatrices.push(m);
            }
            camPos = [0, 0, 8.0];

            renderer.setEntityCount(entityCount);
        } else {
            // No Wasm — clear the canvas but do not render fake simulation
            gl.clearColor(0.02, 0.02, 0.03, 1.0);
            gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
            updatePerfStats(fps, frameTime, 0, 0);
            requestAnimationFrame(frame);
            return;
        }

        const stats = renderer.render(view, proj, camPos, modelMatrices);
        updatePerfStats(fps, frameTime, stats.triangles, stats.drawCalls);
    }

    requestAnimationFrame(frame);
}

// ==========================================================================
// Boot
// ==========================================================================

if (gl && renderer) {
    resize();
    // loadWasm() handles all errors internally (timeout, 404, factory errors)
    // and updates the viewport/status accordingly. The frame loop starts
    // regardless — it just renders nothing when Wasm is not connected.
    loadWasm().then(() => {
        if (state.useWasm) {
            log('Editor shell ready.', 'success');
        } else {
            log('Editor shell ready (C++ engine not connected).', 'warn');
        }
        log('Frame loop started.', 'info');
        requestAnimationFrame(frame);
    });
} else {
    setStatus('No WebGL', 'error');
    setViewportStatus('No WebGL context available in this browser', 'error');
    log('Editor shell ready (no WebGL).', 'warn');
}

log('FM Engine Editor ready.', 'success');
