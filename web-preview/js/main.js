/**
 * FM Engine — Full Engine Web App Entry Point
 * Landscape-oriented web app running the full FM Engine C++ core
 * (ECS, Scene, Physics, EngineLoop) compiled to WebAssembly.
 *
 * Loads the Wasm module (fm_engine.wasm) and calls into the C++ engine
 * each frame: physics simulation, entity transform sync, matrix math.
 * The JS side renders all entities with WebGL2.
 *
 * Falls back to JS-only simulation when the Wasm module is not built.
 */

import { EngineRenderer } from './renderer.js';

// ==========================================================================
// Logging
// ==========================================================================

const logEl = document.getElementById('log');
function log(msg, type = 'info') {
    const entry = document.createElement('div');
    entry.className = `log-entry ${type}`;
    const ts = new Date().toLocaleTimeString('en-US', { hour12: false, hour: '2-digit', minute: '2-digit', second: '2-digit' });
    entry.textContent = `[${ts}] ${msg}`;
    logEl.appendChild(entry);
    logEl.scrollTop = logEl.scrollHeight;
    while (logEl.children.length > 200) logEl.removeChild(logEl.firstChild);
}

// Surface script-load and runtime errors in the console panel.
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
const statusEl = document.getElementById('status');
const viewportStatusEl = document.getElementById('viewport-status');

function setViewportStatus(msg, cls = '') {
    if (!viewportStatusEl) return;
    viewportStatusEl.textContent = msg;
    viewportStatusEl.className = cls;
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
    statusEl.textContent = 'ERROR: No WebGL';
    canvas.style.display = 'none';
    log('No WebGL context could be created.', 'error');
} else {
    statusEl.textContent = gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1';
    document.getElementById('renderer-info').textContent =
        gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1';
    log(`WebGL context acquired (${gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1'}).`, 'success');
}

// ==========================================================================
// Wasm Bridge
// ==========================================================================

let engine = null;
let useWasm = false;

async function loadWasm() {
    try {
        // Load the Wasm glue (fm_engine.js) as a classic script dynamically
        // so we can detect load failures. With -s MODULARIZE=1
        // -s EXPORT_NAME=FMEngine -s SINGLE_FILE=1 it exposes a factory on
        // window.FMEngine; calling it compiles the embedded Wasm and
        // resolves to the module instance.
        if (typeof FMEngine === 'undefined' || typeof FMEngine !== 'function') {
            const wasmUrl = new URL('../wasm/fm_engine.js', import.meta.url).href;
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
            // Diagnostic: report what Emscripten actually exposed on window.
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
        engine.getStats = engine._fm_engine_get_stats ? engine._fm_engine_get_stats.bind(engine) : null;
        engine.setFps = engine._fm_engine_set_fps ? engine._fm_engine_set_fps.bind(engine) : null;
        engine.getEngineVersion = engine._fm_engine_get_engine_version ? engine._fm_engine_get_engine_version.bind(engine) : null;
        engine.isInitialized = engine._fm_engine_is_initialized ? engine._fm_engine_is_initialized.bind(engine) : null;

        if (engine.init) {
            engine.init();
            log('Full FM Engine initialized — C++ core (ECS + Physics) loaded in Wasm.', 'success');
            useWasm = true;
            statusEl.textContent = (gl instanceof WebGL2RenderingContext ? 'WebGL2' : 'WebGL1') + ' · Wasm';
            setViewportStatus('', 'hidden');  // hide overlay, 3D is rendering

            const count = engine.getEntityCount ? engine.getEntityCount() : 0;
            document.getElementById('object-count').textContent = count;
            document.getElementById('scene-name').textContent = 'Physics Demo Scene';
        }
    } catch (e) {
        log('Wasm module not built or failed to load: ' + e.message + '. Falling back to JS simulation.', 'warn');
        engine = null;
        useWasm = false;
        setViewportStatus('JS fallback mode — run build-wasm.sh for the full C++ engine', 'warn');
    }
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
        statusEl.textContent = 'ERROR: Renderer init failed';
        setViewportStatus('WebGL shader init failed — this browser may not support WebGL2', 'error');
    }
} else {
    setViewportStatus('No WebGL available in this browser', 'error');
}

// ==========================================================================
// Resize
// ==========================================================================

function resize() {
    const dpr = Math.min(window.devicePixelRatio, 2);
    // Use the canvas's layout size; fall back to the viewport container and
    // finally the window so the drawing buffer is never 0×0 (which would
    // make every draw invisible even though draw calls still fire).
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
// Input: drag to rotate, scroll to zoom
// ==========================================================================

let isDragging = false;
let lastX = 0, lastY = 0;

function handleRotate(dx, dy) {
    if (useWasm && engine && engine.setRotation) {
        engine.setRotation(dx * 0.01, dy * 0.01);
    } else if (renderer) {
        renderer.rotate(dx * 0.01, dy * 0.01);
    }
}
function handleZoom(factor) {
    if (useWasm && engine && engine.setZoom) {
        const z = 8.0;
        engine.setZoom(z * factor);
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
// Frame loop
// ==========================================================================

const fpsEl = document.getElementById('fps');
const frameTimeEl = document.getElementById('frame-time');
const trianglesEl = document.getElementById('triangles');
const drawCallsEl = document.getElementById('draw-calls');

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
        fpsEl.textContent = fps;
        fpsTime = now;
        frameCount = 0;
        if (useWasm && engine && engine.setFps) {
            engine.setFps(fps, now - lastFrameTime);
        }
    }

    const frameTime = now - lastFrameTime;
    lastFrameTime = now;
    frameTimeEl.textContent = frameTime.toFixed(1) + 'ms';

    if (gl && renderer) {
        // Update engine (physics simulation)
        if (useWasm && engine && engine.tick) {
            engine.tick(frameTime / 1000);
        } else if (renderer) {
            renderer.update(frameTime / 1000);
        }

        const aspect = gl.canvas.width / gl.canvas.height;

        let view, proj, camPos, modelMatrices;
        if (useWasm && engine) {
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
            const fb = renderer.getFallbackView(aspect);
            view = fb.view;
            proj = fb.proj;
            camPos = fb.camPos;
            modelMatrices = renderer.getFallbackMatrices(5);
        }

        const stats = renderer.render(view, proj, camPos, modelMatrices);
        trianglesEl.textContent = stats.triangles;
        drawCallsEl.textContent = stats.drawCalls;
    }

    requestAnimationFrame(frame);
}

// ==========================================================================
// Boot
// ==========================================================================

if (gl && renderer) {
    resize();
    loadWasm().then(() => {
        if (!useWasm) {
            log('Running in JS fallback mode. Run build-wasm.sh to enable full C++ engine.', 'warn');
        }
        log('Frame loop started.', 'info');
        requestAnimationFrame(frame);
    }).catch((e) => {
        log('Failed to load Wasm: ' + e.message + '. Running in JS fallback mode.', 'error');
        log('Frame loop started (JS fallback).', 'info');
        requestAnimationFrame(frame);
    });
}

log('FM Engine Web App ready.', 'success');
