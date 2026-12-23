// ============================================================================
// FM Engine — WebAssembly Bridge Entry Point (web_main.cpp)
// ----------------------------------------------------------------------------
// Minimal vertical-slice Wasm bridge. Compiled via Emscripten to
// fm_engine.wasm + fm_engine.js, then loaded by the browser (web-preview/
// js/main.js). Demonstrates real FM Engine C++ code (core/Math.h)
// running inside the browser.
//
// Exported C functions (callable from JS):
//   fm_engine_init()                          — initialize engine state
//   fm_engine_update(float dt)                — advance simulation per frame
//   fm_engine_set_rotation(float x, float y)  — mouse/touch rotation input
//   fm_engine_set_zoom(float z)               — zoom input
//   fm_engine_get_model_matrix(float* out)    — 16 floats (model matrix)
//   fm_engine_get_view_matrix(float* out)     — 16 floats (view matrix)
//   fm_engine_get_proj_matrix(float aspect, float* out) — 16 floats (proj)
//   fm_engine_get_stats(float* out)           — [fps, frame_ms, tris, draws]
//   fm_engine_get_engine_version(char* buf, int len) — version string
//
// The JS renderer uses the returned matrices to draw the cube. All matrix
// math is done in C++ using the FM Engine Math.h — real engine code.
// ============================================================================

#include <core/Math.h>

#include <cmath>
#include <cstring>
#include <string>

// Emscripten's EMSCRIPTEN_KEEPALIVE keeps the symbol in the final binary.
// If Emscripten hasn't defined it (or when compiling with g++ on host),
// define it as a used attribute so the symbol is not stripped.
#ifndef EMSCRIPTEN_KEEPALIVE
#define EMSCRIPTEN_KEEPALIVE __attribute__((used))
#endif

// ============================================================================
// Engine state
// ============================================================================

namespace {

struct EngineState {
    float rotationX = 0.3f;
    float rotationY = 0.0f;
    float zoom = 4.0f;
    float time = 0.0f;

    // Stats
    float fps = 0.0f;
    float frameMs = 0.0f;
    int triangles = 12;
    int drawCalls = 1;
};

EngineState g_state;

// Rotation quaternion -> Mat4 helper (using FM Engine's Quat/Mat4).
fm::Mat4 rotationMatrix(float angleX, float angleY) {
    // Build rotation from Euler angles (X then Y) using FM Engine math.
    fm::Quat qx = fm::Quat::fromAxisAngle(fm::Vec3(1.0f, 0.0f, 0.0f), angleX);
    fm::Quat qy = fm::Quat::fromAxisAngle(fm::Vec3(0.0f, 1.0f, 0.0f), angleY);
    fm::Quat q = qy * qx;
    return fm::Mat4::rotation(q);
}

void copyMatrix(const fm::Mat4& m, float* out) {
    // Mat4 is column-major: m[col][row]. Copy as flat 16 floats.
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            out[col * 4 + row] = m.m[col][row];
        }
    }
}

} // namespace

// ============================================================================
// Exported functions
// ============================================================================

extern "C" {

EMSCRIPTEN_KEEPALIVE
void fm_engine_init() {
    g_state = EngineState();
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_update(float dt) {
    g_state.time += dt;
    // Auto-rotate the cube slowly.
    g_state.rotationY += dt * 0.3f;
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_set_rotation(float x, float y) {
    g_state.rotationY += x;
    g_state.rotationX += y;
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_set_zoom(float z) {
    g_state.zoom = z;
    if (g_state.zoom < 1.5f) g_state.zoom = 1.5f;
    if (g_state.zoom > 20.0f) g_state.zoom = 20.0f;
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_get_model_matrix(float* out) {
    fm::Mat4 model = rotationMatrix(g_state.rotationX, g_state.rotationY);
    copyMatrix(model, out);
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_get_view_matrix(float* out) {
    fm::Vec3 eye(0.0f, 0.0f, g_state.zoom);
    fm::Vec3 target(0.0f, 0.0f, 0.0f);
    fm::Vec3 up(0.0f, 1.0f, 0.0f);
    fm::Mat4 view = fm::Mat4::lookAt(eye, target, up);
    copyMatrix(view, out);
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_get_proj_matrix(float aspect, float* out) {
    fm::Mat4 proj = fm::Mat4::perspective(3.14159265f / 4.0f, aspect, 0.1f, 100.0f);
    copyMatrix(proj, out);
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_get_stats(float* out) {
    out[0] = g_state.fps;
    out[1] = g_state.frameMs;
    out[2] = static_cast<float>(g_state.triangles);
    out[3] = static_cast<float>(g_state.drawCalls);
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_set_fps(float fps, float frameMs) {
    g_state.fps = fps;
    g_state.frameMs = frameMs;
}

EMSCRIPTEN_KEEPALIVE
const char* fm_engine_get_engine_version(char* buf, int len) {
    const char* ver = "FM Engine 0.1.0 (Wasm Bridge)";
    if (buf && len > 0) {
        int i = 0;
        for (; i < len - 1 && ver[i] != '\0'; ++i) {
            buf[i] = ver[i];
        }
        buf[i] = '\0';
    }
    return ver;
}

} // extern "C"

// ============================================================================
// main() — Emscripten entry point (no-op; module is function-exported)
// ============================================================================

int main() {
    fm_engine_init();
    return 0;
}
