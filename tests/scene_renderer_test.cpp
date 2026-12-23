// ============================================================================
// FM Engine — SceneRenderer tests (Unified Render Pipeline)
// ----------------------------------------------------------------------------
// Verifies the SceneRenderer composes the full per-frame pipeline:
//   culling → shadow pass → deferred G-buffer + lighting → post-process.
//
// Tests (all headless via the Null backend — no GPU needed):
//   - Construction: subsystems (deferred, shadow, post) + scene target created
//   - Resize: subsystems + scene target recreated at new size
//   - setShadowResolution: shadow map recreated
//   - render() with no items: pipeline runs, returns 0 draw calls
//   - render() with items (no bounds): all kept, draw calls = item count
//   - render() with frustum-culled items: items outside frustum dropped
//   - render() issues draws through the command list (shadow + deferred)
//   - render() with a post-process chain: chain applied
// ============================================================================

#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"
#include "rendering/SceneRenderer.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <vector>

using namespace fm;

static int g_checks = 0;
#define CHECK(cond) do { ++g_checks; assert(cond); } while (0)

// ============================================================
// Helpers
// ============================================================

// Creates a Null-backend device + command list for tests.
static std::unique_ptr<RHIDevice> makeNullDevice() {
    return createBackend(BackendType::Null);
}

static std::unique_ptr<RHICommandList> makeCommandList(RHIDevice& device) {
    return device.createCommandList();
}

// Builds a DeferredDrawItem with optional AABB bounds.
static DeferredDrawItem makeItem(AABB bounds = AABB{},
                                 bool hasBounds = false,
                                 std::uint32_t indexCount = 3) {
    DeferredDrawItem item;
    item.indexCount = indexCount;
    item.bounds     = bounds;
    item.hasBounds  = hasBounds;
    return item;
}

// ============================================================
// Test: construction
// ============================================================
static void test_construction() {
    std::cout << "-- SceneRenderer: construction --\n";
    auto device = makeNullDevice();
    CHECK(device != nullptr);

    SceneRenderer renderer(*device, 128, 64);
    CHECK(renderer.width() == 128);
    CHECK(renderer.height() == 64);

    // All subsystems were created.
    CHECK(renderer.deferred().width() == 128);
    CHECK(renderer.deferred().height() == 64);
    CHECK(renderer.post().width() == 128);
    CHECK(renderer.shadow().valid());

    std::cout << "  ok: subsystems created at 128x64\n";
}

// ============================================================
// Test: resize
// ============================================================
static void test_resize() {
    std::cout << "-- SceneRenderer: resize --\n";
    auto device = makeNullDevice();
    SceneRenderer renderer(*device, 128, 64);

    renderer.resize(256, 128);
    CHECK(renderer.width() == 256);
    CHECK(renderer.height() == 128);
    CHECK(renderer.deferred().width() == 256);
    CHECK(renderer.deferred().height() == 128);
    CHECK(renderer.post().width() == 256);
    CHECK(renderer.post().height() == 128);

    std::cout << "  ok: resized to 256x128\n";
}

// ============================================================
// Test: shadow resolution
// ============================================================
static void test_shadow_resolution() {
    std::cout << "-- SceneRenderer: shadow resolution --\n";
    auto device = makeNullDevice();
    SceneRenderer renderer(*device, 128, 64);

    renderer.setShadowResolution(2048);
    CHECK(renderer.shadow().valid());
    std::cout << "  ok: shadow map recreated at 2048\n";
}

// ============================================================
// Test: render with no items
// ============================================================
static void test_render_empty() {
    std::cout << "-- SceneRenderer: render empty --\n";
    auto device = makeNullDevice();
    SceneRenderer renderer(*device, 128, 64);
    auto cmd = makeCommandList(*device);
    CHECK(cmd != nullptr);

    SceneLights lights;
    std::vector<DeferredDrawItem> items;

    std::uint32_t drawCalls = renderer.render(
        *cmd, items, lights,
        Mat4::identity(), Mat4::identity());

    CHECK(drawCalls == 0);
    std::cout << "  ok: 0 draw calls for empty scene\n";
}

// ============================================================
// Test: render with items (no bounds → all kept)
// ============================================================
static void test_render_items_no_bounds() {
    std::cout << "-- SceneRenderer: render items (no bounds) --\n";
    auto device = makeNullDevice();
    SceneRenderer renderer(*device, 128, 64);
    auto cmd = makeCommandList(*device);

    SceneLights lights;
    std::vector<DeferredDrawItem> items;
    for (int i = 0; i < 5; ++i) {
        items.push_back(makeItem(AABB{}, false, 3));
    }

    std::uint32_t drawCalls = renderer.render(
        *cmd, items, lights,
        Mat4::identity(), Mat4::identity());

    CHECK(drawCalls == 5);
    std::cout << "  ok: 5 items → 5 draw calls (all kept)\n";
}

// ============================================================
// Test: frustum culling
// ============================================================
static void test_frustum_culling() {
    std::cout << "-- SceneRenderer: frustum culling --\n";
    auto device = makeNullDevice();
    SceneRenderer renderer(*device, 128, 64);
    auto cmd = makeCommandList(*device);

    SceneLights lights;

    // Build a perspective view-projection that looks along +Z from origin.
    Mat4 view = Mat4::translation(Vec3(0, 0, -10));
    Mat4 proj = Mat4::perspective(60.0f, 128.0f / 64.0f, 0.1f, 1000.0f);

    std::vector<DeferredDrawItem> items;
    // Item inside the frustum: center at origin (visible).
    items.push_back(makeItem(AABB::fromCenterHalf(Vec3(0,0,0), Vec3(1,1,1)), true, 3));
    // Item far in front (visible).
    items.push_back(makeItem(AABB::fromCenterHalf(Vec3(0,0,-5), Vec3(1,1,1)), true, 3));
    // Item behind the camera (culled).
    items.push_back(makeItem(AABB::fromCenterHalf(Vec3(0,0,15), Vec3(1,1,1)), true, 3));

    std::uint32_t drawCalls = renderer.render(*cmd, items, lights, view, proj);

    // 2 items should survive culling (the 2 in front), 1 dropped.
    CHECK(drawCalls == 2);
    std::cout << "  ok: 3 items → 2 visible (1 culled by frustum)\n";
}

// ============================================================
// Test: draws issued through command list
// ============================================================
static void test_draws_issued() {
    std::cout << "-- SceneRenderer: draws issued via command list --\n";
    auto device = makeNullDevice();
    SceneRenderer renderer(*device, 128, 64);
    auto cmd = makeCommandList(*device);
    auto nullCmd = static_cast<nullrhi::NullCommandList*>(cmd.get());
    CHECK(nullCmd != nullptr);

    SceneLights lights;
    std::vector<DeferredDrawItem> items;
    items.push_back(makeItem(AABB{}, false, 3));
    items.push_back(makeItem(AABB{}, false, 3));

    renderer.render(*cmd, items, lights,
                    Mat4::identity(), Mat4::identity());

    // The Null command list recorded draws from both the shadow pass and
    // the deferred render. At least the 2 shadow draws + deferred draws.
    CHECK(!nullCmd->draws.empty());
    std::cout << "  ok: command list recorded "
              << nullCmd->draws.size() << " draw records\n";
}

// ============================================================
// Test: post-process chain
// ============================================================
static void test_post_chain() {
    std::cout << "-- SceneRenderer: post-process chain --\n";
    auto device = makeNullDevice();
    SceneRenderer renderer(*device, 128, 64);
    auto cmd = makeCommandList(*device);

    SceneLights lights;
    std::vector<DeferredDrawItem> items;
    items.push_back(makeItem(AABB{}, false, 3));

    PostProcessParams params;
    params.chain.push_back(PostEffect::ToneMapping);
    params.chain.push_back(PostEffect::Gamma);

    std::uint32_t drawCalls = renderer.render(
        *cmd, items, lights,
        Mat4::identity(), Mat4::identity(),
        params);

    CHECK(drawCalls == 1);
    std::cout << "  ok: post-process chain (tonemap + gamma) ran\n";
}

// ============================================================
// Main
// ============================================================
int main() {
    std::cout << "== SceneRenderer Tests ==\n";
    test_construction();
    test_resize();
    test_shadow_resolution();
    test_render_empty();
    test_render_items_no_bounds();
    test_frustum_culling();
    test_draws_issued();
    test_post_chain();

    std::cout << "\n--- Results: " << g_checks << " passed, 0 failed ---\n";
    return 0;
}
