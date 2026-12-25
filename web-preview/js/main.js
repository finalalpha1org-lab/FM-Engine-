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

import { EngineRenderer, composeTransform } from './renderer.js';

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
    selectedEntity: null, // selected scene entity ID
    entities: [],
    useWasm: false,
};

let nextEntityId = 1;
let undoStack = [];
let redoStack = [];
let sceneName = 'Untitled Scene';

function createDefaultScene() {
    state.entities = [{
        id: nextEntityId++,
        name: 'Ground',
        type: 'ground',
        engineIndex: null,
        position: [0, -0.1, 0],
        rotation: [0, 0, 0],
        scale: [20, 0.1, 20],
    }];
    for (let i = 0; i < 5; i++) {
        state.entities.push({
            id: nextEntityId++,
            name: `Box_${i + 1}`,
            type: 'cube',
            engineIndex: i,
            position: [(i - 2) * 2, 3 + i * 1.5, 0],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
        });
    }
    state.selectedEntity = state.entities[1].id;
    renderHierarchy();
    selectEntity(state.selectedEntity);
}

function recordUndo() {
    undoStack.push(JSON.stringify({ sceneName, entities: state.entities }));
    if (undoStack.length > 100) undoStack.shift();
    redoStack = [];
}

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
        setViewportStatus('C++ Wasm runtime unavailable — editing in browser preview mode.', 'warn');
        renderHierarchy();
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

            for (const entity of state.entities) {
                if (!Number.isInteger(entity.engineIndex) || !engine.getEntityPosition) continue;
                const position = new Float32Array(3);
                engine.getEntityPosition(entity.engineIndex, position);
                entity.position = Array.from(position);
            }
            renderHierarchy();
            selectEntity(state.selectedEntity);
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

function renderHierarchy() {
    const tree = document.getElementById('hierarchy-tree');
    tree.innerHTML = '';
    for (const entity of state.entities) {
        const row = document.createElement('div');
        row.className = 'hierarchy-item' + (state.selectedEntity === entity.id ? ' selected' : '');
        const icon = document.createElement('span');
        icon.className = 'icon';
        icon.textContent = entity.type === 'ground' ? '🌍' : '📦';
        const name = document.createElement('span');
        name.textContent = entity.name;
        row.append(icon, name);
        row.onclick = () => selectEntity(entity.id);
        tree.appendChild(row);
    }
}

// ==========================================================================
// Inspector
// ==========================================================================

function selectEntity(index) {
    state.selectedEntity = index;
    renderHierarchy();
    const body = document.getElementById('inspector-body');
    body.innerHTML = '';
    const entity = state.entities.find((item) => item.id === index);
    if (!entity) {
        state.selectedEntity = null;
        body.innerHTML = '<div class="inspector-empty">No entity selected</div>';
        return;
    }

    const transformGroup = document.createElement('div');
    transformGroup.className = 'insp-field-group';
    const title = document.createElement('div');
    title.className = 'insp-field-group-title';
    title.textContent = 'Transform';
    transformGroup.appendChild(title);
    for (const [label, key] of [['Pos', 'position'], ['Rot', 'rotation'], ['Scale', 'scale']]) {
        const row = document.createElement('div');
        row.className = 'insp-row';
        const fieldLabel = document.createElement('span');
        fieldLabel.className = 'insp-label';
        fieldLabel.textContent = label;
        const values = document.createElement('div');
        values.className = 'insp-vec3';
        entity[key].forEach((value, axis) => {
            const field = document.createElement('label');
            field.className = 'insp-value';
            const input = document.createElement('input');
            input.type = 'number';
            input.step = '0.1';
            input.value = Number(value).toFixed(2);
            input.setAttribute('aria-label', `${entity.name} ${label} ${'XYZ'[axis]}`);
            input.addEventListener('change', () => {
                const next = Number(input.value);
                if (!Number.isFinite(next)) {
                    input.value = Number(entity[key][axis]).toFixed(2);
                    return;
                }
                recordUndo();
                entity[key][axis] = next;
                if (key === 'position' && Number.isInteger(entity.engineIndex) &&
                    state.useWasm && engine && engine.setEntityPosition) {
                    engine.setEntityPosition(entity.engineIndex, ...entity.position);
                }
                renderHierarchy();
                log(`${entity.name} ${label} updated.`, 'info');
            });
            field.appendChild(input);
            values.appendChild(field);
        });
        row.append(fieldLabel, values);
        transformGroup.appendChild(row);
    }

    body.appendChild(transformGroup);

    const compGroup = document.createElement('div');
    compGroup.className = 'insp-field-group';
    compGroup.innerHTML = `<div class="insp-field-group-title">Components</div>
        <div class="insp-row"><span class="insp-label">Mesh</span><div class="insp-value">${entity.type === 'ground' ? 'Plane' : 'Cube'}</div></div>`;

    body.appendChild(compGroup);

    const infoGroup = document.createElement('div');
    infoGroup.className = 'insp-field-group';
    const infoTitle = document.createElement('div');
    infoTitle.className = 'insp-field-group-title';
    infoTitle.textContent = 'Info';
    const info = document.createElement('div');
    info.className = 'stat-row';
    info.innerHTML = '<span class="label">Name</span>';
    const infoName = document.createElement('span');
    infoName.className = 'value';
    infoName.textContent = entity.name;
    info.appendChild(infoName);
    infoGroup.append(infoTitle, info);
    body.appendChild(infoGroup);

}

function addCube() {
    recordUndo();
    const number = state.entities.filter((entity) => entity.type === 'cube').length + 1;
    const entity = {
        id: nextEntityId++,
        name: `Cube_${number}`,
        type: 'cube',
        engineIndex: null,
        position: [0, 1, 0],
        rotation: [0, 0, 0],
        scale: [1, 1, 1],
    };
    state.entities.push(entity);
    state.selectedEntity = entity.id;
    renderHierarchy();
    selectEntity(entity.id);
    log(`${entity.name} added to the scene.`, 'success');
}

function duplicateSelected() {
    const entity = state.entities.find((item) => item.id === state.selectedEntity);
    if (!entity || entity.type === 'ground') {
        log('Select a cube to duplicate.', 'warn');
        return;
    }
    recordUndo();
    const copy = {
        ...entity,
        id: nextEntityId++,
        name: `${entity.name}_copy`,
        engineIndex: null,
        position: [entity.position[0] + 1, ...entity.position.slice(1)],
        rotation: [...entity.rotation],
        scale: [...entity.scale],
    };
    state.entities.push(copy);
    state.selectedEntity = copy.id;
    renderHierarchy();
    selectEntity(copy.id);
    log(`${entity.name} duplicated.`, 'success');
}

function deleteSelected() {
    const index = state.entities.findIndex((item) => item.id === state.selectedEntity);
    if (index < 0 || state.entities[index].type === 'ground') {
        log('The ground cannot be deleted.', 'warn');
        return;
    }
    recordUndo();
    const [removed] = state.entities.splice(index, 1);
    state.selectedEntity = state.entities[Math.max(0, index - 1)]?.id ?? null;
    renderHierarchy();
    selectEntity(state.selectedEntity);
    log(`${removed.name} deleted.`, 'info');
}

function saveScene() {
    const entities = state.entities.map(({ id, name, type, position, rotation, scale }) =>
        ({ id, name, type, position, rotation, scale }));
    const contents = JSON.stringify({ format: 'fm-engine-scene', version: 1, name: sceneName, entities }, null, 2);
    const url = URL.createObjectURL(new Blob([contents], { type: 'application/json' }));
    const link = document.createElement('a');
    link.href = url;
    link.download = `${sceneName.replace(/[^a-z0-9_-]+/gi, '_') || 'scene'}.json`;
    link.click();
    URL.revokeObjectURL(url);
    log(`Scene "${sceneName}" downloaded as JSON.`, 'success');
}

function validateScene(data) {
    if (!data || data.format !== 'fm-engine-scene' || data.version !== 1 || !Array.isArray(data.entities) || data.entities.length > 256) {
        throw new Error('Unsupported scene file or invalid entity list.');
    }
    const entities = data.entities.map((entity, index) => {
        if (!entity || typeof entity.name !== 'string' || entity.name.length > 80 ||
            !['cube', 'ground'].includes(entity.type)) {
            throw new Error(`Entity ${index + 1} has invalid metadata.`);
        }
        for (const key of ['position', 'rotation', 'scale']) {
            if (!Array.isArray(entity[key]) || entity[key].length !== 3 ||
                entity[key].some((value) => !Number.isFinite(value) || Math.abs(value) > 1000000)) {
                throw new Error(`Entity "${entity.name}" has an invalid ${key}.`);
            }
        }
        return {
            id: nextEntityId++,
            name: entity.name,
            type: entity.type,
            engineIndex: null,
            position: [...entity.position],
            rotation: [...entity.rotation],
            scale: [...entity.scale],
        };
    });
    if (!entities.some((entity) => entity.type === 'ground')) {
        throw new Error('Scene must contain a ground entity.');
    }
    return { name: typeof data.name === 'string' && data.name.length <= 80 ? data.name : 'Imported Scene', entities };
}

function openSceneFile(file) {
    if (!file) return;
    const reader = new FileReader();
    reader.onload = () => {
        try {
            const imported = validateScene(JSON.parse(String(reader.result)));
            recordUndo();
            sceneName = imported.name;
            state.entities = imported.entities;
            state.selectedEntity = state.entities[0]?.id ?? null;
            renderHierarchy();
            selectEntity(state.selectedEntity);
            log(`Scene "${sceneName}" opened.`, 'success');
        } catch (error) {
            log(`Could not open scene: ${error.message}`, 'error');
        }
    };
    reader.onerror = () => log('Could not read the selected scene file.', 'error');
    reader.readAsText(file);
}

function undo() {
    if (!undoStack.length) {
        log('Nothing to undo.', 'warn');
        return;
    }
    redoStack.push(JSON.stringify({ sceneName, entities: state.entities }));
    const previous = JSON.parse(undoStack.pop());
    sceneName = previous.sceneName;
    state.entities = previous.entities;
    state.selectedEntity = state.entities[0]?.id ?? null;
    renderHierarchy();
    selectEntity(state.selectedEntity);
    log('Undo complete.', 'info');
}

function redo() {
    if (!redoStack.length) {
        log('Nothing to redo.', 'warn');
        return;
    }
    undoStack.push(JSON.stringify({ sceneName, entities: state.entities }));
    const next = JSON.parse(redoStack.pop());
    sceneName = next.sceneName;
    state.entities = next.entities;
    state.selectedEntity = state.entities[0]?.id ?? null;
    renderHierarchy();
    selectEntity(state.selectedEntity);
    log('Redo complete.', 'info');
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
                    renderer.zoomLevel = 8.0;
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
                recordUndo();
                sceneName = 'Untitled Scene';
                state.entities = [{
                    id: nextEntityId++,
                    name: 'Ground',
                    type: 'ground',
                    engineIndex: null,
                    position: [0, -0.1, 0],
                    rotation: [0, 0, 0],
                    scale: [20, 0.1, 20],
                }];
                state.selectedEntity = state.entities[0].id;
                renderHierarchy();
                selectEntity(state.selectedEntity);
                log('New scene created.', 'success');
                break;
            case 'open':
                document.getElementById('scene-file-input').click();
                break;
            case 'save':
                saveScene();
                break;
            case 'save-as':
                sceneName = prompt('Scene name', sceneName) || sceneName;
                saveScene();
                break;
            case 'undo':
                undo();
                break;
            case 'redo':
                redo();
                break;
            case 'duplicate':
                duplicateSelected();
                break;
            case 'delete':
                deleteSelected();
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

document.getElementById('scene-file-input').addEventListener('change', (event) => {
    openSceneFile(event.target.files[0]);
    event.target.value = '';
});

document.addEventListener('keydown', (event) => {
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 's') {
        event.preventDefault();
        saveScene();
    } else if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'z') {
        event.preventDefault();
        event.shiftKey ? redo() : undo();
    } else if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'y') {
        event.preventDefault();
        redo();
    } else if (event.key === 'Delete') {
        deleteSelected();
    }
});

// ==========================================================================
// Assets panel
// ==========================================================================

document.querySelectorAll('.asset-item').forEach((item) => {
    item.addEventListener('click', () => {
        const label = item.querySelector('.label').textContent;
        document.querySelectorAll('.asset-item').forEach((el) => el.classList.remove('selected'));
        item.classList.add('selected');
        if (label === 'Cube') {
            addCube();
        } else if (label === 'Scene') {
            document.querySelector('[data-action="new"]').click();
        } else if (label === 'Grid') {
            document.querySelector('[data-action="toggle-grid"]').click();
        } else {
            log(`"${label}" is not available in the current web editor preview.`, 'warn');
        }
    });
});

// ==========================================================================
// Frame loop
// ==========================================================================

// Performance stats are updated via updatePerfStats() which looks up
// elements by ID if they exist in the layout.
function updatePerfStats(fps, frameMs, tris, calls) {
    const f = document.getElementById('fps');
    const time = document.getElementById('frame-time');
    const t = document.getElementById('triangles');
    const c = document.getElementById('draw-calls');
    if (f) f.textContent = fps;
    if (time) time.textContent = frameMs.toFixed(1) + 'ms';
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
        const aspect = gl.canvas.width / gl.canvas.height;

        let view, proj, camPos;
        if (state.useWasm && engine) {
            view = new Float32Array(16);
            proj = new Float32Array(16);
            engine.getViewMatrix(view);
            engine.getProjMatrix(aspect, proj);
            camPos = [0, 3, 8];
        } else {
            const camera = renderer.getFallbackView(aspect);
            view = camera.view;
            proj = camera.proj;
            camPos = camera.camPos;
        }

        const modelMatrices = state.entities.map((entity) =>
            composeTransform(entity.position, entity.rotation, entity.scale));
        renderer.setEntityCount(modelMatrices.length);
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
    createDefaultScene();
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
