/**
 * FM Engine — Web Preview Entry Point (Wasm-bridged)
 * Vertical slice: 1 Canvas + FPS/Log panel + 1 sample scene.
 *
 * Loads the compiled C++ engine bridge (fm_engine.wasm) and calls into
 * it each frame. The C++ side computes model/view/proj matrices using
 * FM Engine's Math.h. The JS side renders them with WebGL.
 *
 * Falls back to pure-JS matrix math if the Wasm module is not built
 * (e.g., during development before running build-wasm.sh).
 */

import { HelloCubeRenderer } from './renderer.js';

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

// ==========================================================================
// Canvas + WebGL Context
// ==========================================================================

const canvas = document.getElementById('canvas');
const statusEl = document.getElementById('status');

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

let engine = null;          // Wasm module instance (or null if fallback)
let useWasm = false;

async function loadWasm() {
    try {
        const wasmUrl = new URL('./wasm/fm_engine.js', import.meta.url).href;
        const mod = await import(wasmUrl);
        engine = await mod.default();
        if (engine && engine.ready) {
            await engine.ready;
        }
        engine.callMain = engine._malloc
            ? (() => { engine._malloc(64); })()
            : null;
        // Wrap exported C functions
        engine.init = engine._fm_engine_init ? engine._fm_engine_init.bind(engine) : null;
        engine.update = engine._fm_engine_update ? engine._fm_engine_update.bind(engine) : null;
        engine.setRotation = engine._fm_engine_set_rotation
            ? engine._fm_engine_set_rotation.bind(engine) : null;
        engine.setZoom = engine._fm_engine_set_zoom
            ? engine._fm_engine_set_zoom.bind(engine) : null;
        engine.getModelMatrix = engine._fm_engine_get_model_matrix
            ? engine._fm_engine_get_model_matrix.bind(engine) : null;
        engine.getViewMatrix = engine._fm_engine_get_view_matrix
            ? engine._fm_engine_get_view_matrix.bind(engine) : null;
        engine.getProjMatrix = engine._fm_engine_get_proj_matrix
            ? engine._fm_engine_get_proj_matrix.bind(engine) : null;
        engine.getStats = engine._fm_engine_get_stats
            ? engine._fm_engine_get_stats.bind(engine) : null;
        engine.setFps = engine._fm_engine_set_fps
            ? engine._fm_engine_set_fps.bind(engine) : null;

        if (engine.init) {
            engine.init();
            log('Wasm bridge initialized — C++ engine core loaded.', 'success');
            useWasm = true;
            statusEl.textContent = 'WebGL2 · Wasm';
        }
    } catch (e) {
        log('Wasm module not built or failed to load: ' + e.message + '. Falling back to JS math.', 'warn');
        engine = null;
        useWasm = false;
    }
}

// ==========================================================================
// Scene Renderer
// ==========================================================================

let renderer = null;
if (gl) {
    renderer = new HelloCubeRenderer(gl);
    if (renderer.init()) {
        log('Scene "Hello Cube" initialized.', 'success');
        document.getElementById('scene-name').textContent = 'Hello Cube';
        document.getElementById('object-count').textContent = '1';
        document.getElementById('light-info').textContent = 'Directional';
    } else {
        log('Failed to initialize scene.', 'error');
        statusEl.textContent = 'ERROR: Scene init failed';
    }
}

// ==========================================================================
// Resize
// ==========================================================================

function resize() {
    const dpr = Math.min(window.devicePixelRatio, 2);
    const w = canvas.clientWidth * dpr;
    const h = canvas.clientHeight * dpr;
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
        const z = engine.getViewMatrix ? 4.0 : 4.0;
        engine.setZoom((z || 4.0) * factor);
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
        // Update C++ engine (if Wasm) or JS fallback
        if (useWasm && engine && engine.update) {
            engine.update(frameTime / 1000);
        } else if (renderer) {
            renderer.update(frameTime / 1000);
        }

        // Get matrices: from C++ Wasm or JS fallback
        let model, view, proj;
        const aspect = gl.canvas.width / gl.canvas.height;
        if (useWasm && engine) {
            model = new Float32Array(16);
            view = new Float32Array(16);
            proj = new Float32Array(16);
            engine.getModelMatrix(model);
            engine.getViewMatrix(view);
            engine.getProjMatrix(aspect, proj);
        } else {
            ({ model, view, proj } = renderer.getMatrices(aspect));
        }

        const stats = renderer.render(model, view, proj);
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
    // Try to load Wasm, then start the frame loop.
    loadWasm().then(() => {
        if (!useWasm) {
            log('Running in JS fallback mode. Run build-wasm.sh to enable C++ engine.', 'warn');
        }
        log('Frame loop started.', 'info');
        requestAnimationFrame(frame);
    }).catch((e) => {
        log('Failed to load Wasm: ' + e.message + '. Running in JS fallback mode.', 'error');
        log('Frame loop started (JS fallback).', 'info');
        requestAnimationFrame(frame);
    });
}

log('FM Engine Web Preview ready.', 'success');
