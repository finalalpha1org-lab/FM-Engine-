// ============================================================================
// FM Engine — Full Engine Wasm Bridge
// ----------------------------------------------------------------------------
// Compiles the FM Engine core (Math, EngineLoop, ECS, Scene, Transform,
// Camera, Physics) to WebAssembly via Emscripten. Exposes the full engine
// to JavaScript through a C ABI: ECS entity management, physics simulation,
// scene graph, camera, and rendering matrices.
//
// The JS side (web-preview/js/) calls these functions each frame:
//   - Engine lifecycle: init, tick, shutdown
//   - Scene: create/destroy entities, set transforms
//   - Physics: create bodies, step simulation
//   - Rendering: get model/view/proj matrices for each entity
//   - Stats: FPS, frame time, entity count, body count
// ============================================================================

#include <core/Math.h>
#include <core/EngineLoop.h>
#include <ecs/Entity.h>
#include <ecs/Transform.h>
#include <ecs/Camera.h>
#include <ecs/Scene.h>
#include <physics/Physics.h>

#ifdef FM_ENABLE_WEBGPU_WASM
// Optional WebGPU-to-Wasm build (PlayCanvas-style WebGPU+WebGL2 web
// rendering). Opt-in via FM_ENABLE_WEBGPU_WASM=1; the WebGPU C API is
// resolved at runtime through a JS shim (see build-wasm.sh).
#include <rhi/webgpu/WebGPUBackend.h>
#endif

#include <cstdint>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

// EMSCRIPTEN_KEEPALIVE fallback for host g++ compilation
#ifndef EMSCRIPTEN_KEEPALIVE
#define EMSCRIPTEN_KEEPALIVE __attribute__((used))
#endif

// ============================================================================
// Engine State
// ============================================================================

namespace {

struct EngineState {
    fm::EngineLoop loop;
    fm::Scene scene;
    fm::PhysicsWorld physics;

    // Camera
    fm::Vec3 camPos{0.0f, 3.0f, 8.0f};
    fm::Vec3 camTarget{0.0f, 0.0f, 0.0f};
    fm::Vec3 camUp{0.0f, 1.0f, 0.0f};
    float camFov = 60.0f;  // degrees

    // Input
    float rotationX = 0.3f;
    float rotationY = 0.0f;
    float zoom = 8.0f;

    // Stats
    float fps = 0.0f;
    float frameMs = 0.0f;
    int frameCount = 0;
    int triangleCount = 0;
    int drawCallCount = 0;

    // Entity handles (stored as flat arrays for JS access)
    std::vector<fm::Entity> entities;
    std::vector<uint32_t> bodyIds;
};

EngineState g_engine;
bool g_initialized = false;

// Maximum entities/bodies we track
constexpr int MAX_ENTITIES = 256;
constexpr int MAX_BODIES = 128;

// ============================================================================
// Helpers
// ============================================================================

void copyMatrix(const fm::Mat4& m, float* out) {
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
            out[col * 4 + row] = m.m[col][row];
}

fm::Mat4 rotationFromEuler(float x, float y) {
    fm::Quat qx = fm::Quat::fromAxisAngle(fm::Vec3(1.0f, 0.0f, 0.0f), x);
    fm::Quat qy = fm::Quat::fromAxisAngle(fm::Vec3(0.0f, 1.0f, 0.0f), y);
    return fm::Mat4::rotation(qy * qx);
}

} // namespace

// ============================================================================
// Engine Lifecycle
// ============================================================================

extern "C" {

EMSCRIPTEN_KEEPALIVE
void fm_engine_init() {
    if (g_initialized) return;

    g_engine.loop.start();
    g_engine.loop.setFixedStep(1.0 / 60.0);
    g_engine.loop.setMaxFrameTime(0.25);

    g_engine.physics.setGravity(fm::Vec3(0.0f, -9.81f, 0.0f));
    g_engine.physics.setLinearDamping(0.1f);
    g_engine.physics.setAngularDamping(0.1f);

    // Create a ground plane (static box)
    fm::Collider groundCollider;
    groundCollider.type = fm::Collider::Type::Box;
    groundCollider.halfExtents = fm::Vec3(20.0f, 0.1f, 20.0f);
    g_engine.bodyIds.push_back(
        g_engine.physics.createBody(groundCollider, fm::Vec3(0.0f, -0.1f, 0.0f), 0.0f, true));

    // Create some dynamic boxes
    fm::Collider boxCollider;
    boxCollider.type = fm::Collider::Type::Box;
    boxCollider.halfExtents = fm::Vec3(0.5f, 0.5f, 0.5f);

    for (int i = 0; i < 5; ++i) {
        float x = (float)(i - 2) * 2.0f;
        uint32_t id = g_engine.physics.createBody(
            boxCollider, fm::Vec3(x, 3.0f + (float)i * 1.5f, 0.0f), 1.0f, false);
        g_engine.bodyIds.push_back(id);

        // Create a scene entity for each body
        fm::Entity e = g_engine.scene.createEntity();
        fm::Transform t;
        t.position = fm::Vec3(x, 3.0f + (float)i * 1.5f, 0.0f);
        t.rotation = fm::Quat::identity();
        t.scale = fm::Vec3(1.0f, 1.0f, 1.0f);
        g_engine.scene.getTransform(e) = t;
        g_engine.entities.push_back(e);
    }

    g_initialized = true;
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_tick(float dt) {
    if (!g_initialized) return;

    // Step physics
    g_engine.physics.step(dt);

    // Sync entity transforms from physics bodies
    for (size_t i = 0; i < g_engine.entities.size(); ++i) {
        if (i < g_engine.bodyIds.size()) {
            const fm::RigidBody* body = g_engine.physics.body(g_engine.bodyIds[i]);
            if (body) {
                fm::Transform& t = g_engine.scene.getTransform(g_engine.entities[i]);
                t.position = body->position;
                t.rotation = body->orientation;
                t.scale = fm::Vec3(1.0f, 1.0f, 1.0f);
            }
        }
    }

    g_engine.frameCount++;
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_shutdown() {
    if (!g_initialized) return;
    g_engine.loop.stop();
    g_initialized = false;
}

// ============================================================================
// Input
// ============================================================================

EMSCRIPTEN_KEEPALIVE
void fm_engine_set_rotation(float x, float y) {
    g_engine.rotationY += x;
    g_engine.rotationX += y;
    // Clamp X rotation
    if (g_engine.rotationX < -1.2f) g_engine.rotationX = -1.2f;
    if (g_engine.rotationX > 1.2f) g_engine.rotationX = 1.2f;
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_set_zoom(float z) {
    g_engine.zoom = z;
    if (g_engine.zoom < 2.0f) g_engine.zoom = 2.0f;
    if (g_engine.zoom > 50.0f) g_engine.zoom = 50.0f;
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_set_camera(float x, float y, float z) {
    g_engine.camPos = fm::Vec3(x, y, z);
}

// ============================================================================
// Rendering Matrices
// ============================================================================

EMSCRIPTEN_KEEPALIVE
void fm_engine_get_view_matrix(float* out) {
    // Camera orbits around target based on rotation/zoom
    float dist = g_engine.zoom;
    fm::Mat4 rot = rotationFromEuler(g_engine.rotationX, g_engine.rotationY);
    fm::Vec3 offset = rot.transformPoint(fm::Vec3(0.0f, 0.0f, dist));
    fm::Vec3 eye = g_engine.camTarget + offset;
    fm::Mat4 view = fm::Mat4::lookAt(eye, g_engine.camTarget, g_engine.camUp);
    copyMatrix(view, out);
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_get_proj_matrix(float aspect, float* out) {
    float fovRad = g_engine.camFov * 3.14159265f / 180.0f;
    fm::Mat4 proj = fm::Mat4::perspective(fovRad, aspect, 0.1f, 1000.0f);
    copyMatrix(proj, out);
}

// Get model matrix for entity at index
EMSCRIPTEN_KEEPALIVE
void fm_engine_get_entity_matrix(int index, float* out) {
    if (index < 0 || index >= (int)g_engine.entities.size()) {
        // Return identity
        for (int i = 0; i < 16; ++i) out[i] = (i % 5 == 0) ? 1.0f : 0.0f;
        return;
    }
    fm::Entity e = g_engine.entities[index];
    if (!g_engine.scene.isAlive(e)) {
        for (int i = 0; i < 16; ++i) out[i] = (i % 5 == 0) ? 1.0f : 0.0f;
        return;
    }
    const fm::Transform& t = g_engine.scene.getTransform(e);
    copyMatrix(t.toMatrix(), out);
}

EMSCRIPTEN_KEEPALIVE
int fm_engine_get_entity_count() {
    return (int)g_engine.entities.size();
}

// Get entity position (3 floats: x, y, z) for inspector display.
EMSCRIPTEN_KEEPALIVE
void fm_engine_get_entity_position(int index, float* out) {
    if (index < 0 || index >= (int)g_engine.entities.size()) {
        out[0] = 0.0f; out[1] = 0.0f; out[2] = 0.0f;
        return;
    }
    fm::Entity e = g_engine.entities[index];
    if (!g_engine.scene.isAlive(e)) {
        out[0] = 0.0f; out[1] = 0.0f; out[2] = 0.0f;
        return;
    }
    const fm::Transform& t = g_engine.scene.getTransform(e);
    out[0] = t.position.x;
    out[1] = t.position.y;
    out[2] = t.position.z;
}

// Set entity position — called from the Inspector when a field is edited.
// Updates both the physics body and the scene transform.
EMSCRIPTEN_KEEPALIVE
void fm_engine_set_entity_position(int index, float x, float y, float z) {
    if (index < 0 || index >= (int)g_engine.entities.size()) return;
    fm::Entity e = g_engine.entities[index];
    if (!g_engine.scene.isAlive(e)) return;

    // Update physics body if one exists for this entity
    if (index < (int)g_engine.bodyIds.size()) {
        fm::RigidBody* body = g_engine.physics.body(g_engine.bodyIds[index]);
        if (body) {
            body->position = fm::Vec3(x, y, z);
        }
    }

    // Update scene transform
    fm::Transform& t = g_engine.scene.getTransform(e);
    t.position = fm::Vec3(x, y, z);
}

// ============================================================================
// Stats
// ============================================================================

EMSCRIPTEN_KEEPALIVE
void fm_engine_get_stats(float* out) {
    out[0] = g_engine.fps;
    out[1] = g_engine.frameMs;
    out[2] = (float)g_engine.frameCount;
    out[3] = (float)g_engine.triangleCount;
    out[4] = (float)g_engine.drawCallCount;
    out[5] = (float)g_engine.entities.size();
    out[6] = (float)g_engine.bodyIds.size();
}

EMSCRIPTEN_KEEPALIVE
void fm_engine_set_fps(float fps, float frameMs) {
    g_engine.fps = fps;
    g_engine.frameMs = frameMs;
    // Update triangle/draw call counts
    g_engine.triangleCount = (int)g_engine.entities.size() * 12;  // cube = 12 tris
    g_engine.drawCallCount = (int)g_engine.entities.size();
}

// ============================================================================
// Info
// ============================================================================

EMSCRIPTEN_KEEPALIVE
const char* fm_engine_get_engine_version(char* buf, int len) {
    const char* ver = "FM Engine 1.0.0 (Full Engine Wasm)";
    if (buf && len > 0) {
        int i = 0;
        for (; i < len - 1 && ver[i] != '\0'; ++i) {
            buf[i] = ver[i];
        }
        buf[i] = '\0';
    }
    return ver;
}

EMSCRIPTEN_KEEPALIVE
int fm_engine_is_initialized() {
    return g_initialized ? 1 : 0;
}

// WebGPU-to-Wasm probe: 1 when the WebGPU backend is compiled into this
// build (opt-in via FM_ENABLE_WEBGPU_WASM=1), 0 otherwise.
EMSCRIPTEN_KEEPALIVE
int fm_engine_webgpu_available() {
#ifdef FM_ENABLE_WEBGPU_WASM
    return 1;
#else
    return 0;
#endif
}

} // extern "C"

// ============================================================================
// main() — Emscripten entry point
// ============================================================================

int main() {
    fm_engine_init();
    return 0;
}
