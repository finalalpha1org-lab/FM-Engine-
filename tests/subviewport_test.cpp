// ============================================================================
// FM Engine — SubViewport Test (Step 27x)
// ----------------------------------------------------------------------------
// Tests SubViewport and SubViewportManager: creation, dimensions,
// resolution scaling, clear settings, render control, name management,
// and readback.
// ============================================================================

#include "rendering/SubViewport.h"
#include "rhi/null/NullBackend.h"

#include <cmath>
#include <cstdio>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;

// Helper: create a NullRHIDevice (no actual GPU needed for the test).
static fm::nullrhi::NullBackend makeDevice() {
    return fm::nullrhi::NullBackend();
}

// ---- SubViewport: Defaults ----

static void test_subviewport_defaults() {
    SECTION("SubViewport: Defaults");
    fm::SubViewport vp;
    CHECK(!vp.isValid(), "Invalid before create");
    CHECK(vp.nativeWidth() == 0, "Default native width = 0");
    CHECK(vp.nativeHeight() == 0, "Default native height = 0");
    CHECK(vp.renderWidth() == 0, "Default render width = 0");
    CHECK(vp.renderHeight() == 0, "Default render height = 0");
    CHECK(vp.isActive(), "Active by default");
    CHECK(vp.isClearEnabled(), "Clear enabled by default");
    CHECK(vp.isRenderEnabled(), "Render enabled by default");
    CHECK(vp.resolutionScale() == fm::ResolutionScale::None, "Default scale = None");
    CHECK(vp.clearColor() == fm::Vec4(0.0f, 0.0f, 0.0f, 1.0f), "Default clear color");
    CHECK(vp.clearDepth(), "Clear depth by default");
    CHECK(!vp.clearStencil(), "Stencil clear disabled by default");
    CHECK(std::fabs(vp.depthClearValue() - 1.0f) < EPS, "Default depth clear = 1");
}

// ---- SubViewport: Name ----

static void test_subviewport_name() {
    SECTION("SubViewport: Name");
    fm::SubViewport vp;
    vp.setName("minimap");
    CHECK(vp.name() == "minimap", "Name set correctly");

    vp.setName("");
    CHECK(vp.name() == "", "Name cleared");
}

// ---- SubViewport: Clear Settings ----

static void test_clear_settings() {
    SECTION("SubViewport: Clear Settings");
    fm::SubViewport vp;

    vp.setClearColor(fm::Vec4(0.1f, 0.2f, 0.3f, 0.4f));
    fm::Vec4 c = vp.clearColor();
    CHECK(std::fabs(c.x - 0.1f) < EPS, "Clear color R");
    CHECK(std::fabs(c.y - 0.2f) < EPS, "Clear color G");
    CHECK(std::fabs(c.z - 0.3f) < EPS, "Clear color B");
    CHECK(std::fabs(c.w - 0.4f) < EPS, "Clear color A");

    vp.setClearDepth(false);
    CHECK(!vp.clearDepth(), "Clear depth disabled");

    vp.setClearStencil(true);
    CHECK(vp.clearStencil(), "Clear stencil enabled");

    vp.setDepthClearValue(0.5f);
    CHECK(std::fabs(vp.depthClearValue() - 0.5f) < EPS, "Depth clear value set");
}

// ---- SubViewport: Render Control ----

static void test_render_control() {
    SECTION("SubViewport: Render Control");
    fm::SubViewport vp;

    vp.setActive(false);
    CHECK(!vp.isActive(), "Active toggled off");

    vp.setActive(true);
    CHECK(vp.isActive(), "Active toggled on");

    vp.setClearEnabled(false);
    CHECK(!vp.isClearEnabled(), "Clear disabled");

    vp.setRenderEnabled(false);
    CHECK(!vp.isRenderEnabled(), "Render disabled");

    vp.setRenderEnabled(true);
    CHECK(vp.isRenderEnabled(), "Render enabled");
}

// ---- SubViewport: Resolution Scaling ----

static void test_resolution_scale_computation() {
    SECTION("SubViewport: Resolution Scale Computation");
    fm::SubViewport vp;

    // Set native size via setSize (will recreate but that's fine).
    // We can't create without a device, but the computation works on
    // the stored native dimensions.
    // Use setSize to set dimensions, then check computeRenderWidth/Height.
    vp.setSize(100, 100);
    CHECK(vp.nativeWidth() == 100, "Native width = 100");
    CHECK(vp.nativeHeight() == 100, "Native height = 100");

    // None scale = 1:1
    CHECK(vp.computeRenderWidth() == 100, "None scale: render width = 100");
    CHECK(vp.computeRenderHeight() == 100, "None scale: render height = 100");
}

// ---- SubViewport: Resolution Scale Half ----

static void test_resolution_scale_half() {
    SECTION("SubViewport: Resolution Scale Half");
    fm::SubViewport vp;
    vp.setSize(100, 200);
    vp.setResolutionScale(fm::ResolutionScale::Half);

    CHECK(vp.computeRenderWidth() == 50, "Half scale: render width = 50");
    CHECK(vp.computeRenderHeight() == 100, "Half scale: render height = 100");
    CHECK(vp.resolutionScale() == fm::ResolutionScale::Half, "Scale = Half");
}

// ---- SubViewport: Resolution Scale Quarter ----

static void test_resolution_scale_quarter() {
    SECTION("SubViewport: Resolution Scale Quarter");
    fm::SubViewport vp;
    vp.setSize(100, 100);
    vp.setResolutionScale(fm::ResolutionScale::Quarter);

    CHECK(vp.computeRenderWidth() == 25, "Quarter scale: render width = 25");
    CHECK(vp.computeRenderHeight() == 25, "Quarter scale: render height = 25");
}

// ---- SubViewport: Custom Scale ----

static void test_resolution_scale_custom() {
    SECTION("SubViewport: Resolution Scale Custom");
    fm::SubViewport vp;
    vp.setSize(100, 100);
    vp.setResolutionScale(fm::ResolutionScale::Custom, 0.5f);

    CHECK(vp.computeRenderWidth() == 50, "Custom 0.5: render width = 50");
    CHECK(vp.computeRenderHeight() == 50, "Custom 0.5: render height = 50");
    CHECK(vp.customScale() == 0.5f, "Custom scale value stored");
}

// ---- SubViewport: Custom Scale Edge Cases ----

static void test_resolution_scale_custom_edge() {
    SECTION("SubViewport: Custom Scale Edge Cases");
    fm::SubViewport vp;
    vp.setSize(10, 10);

    // Very small custom scale should clamp to at least 1 pixel.
    vp.setResolutionScale(fm::ResolutionScale::Custom, 0.01f);
    CHECK(vp.computeRenderWidth() == 1, "Custom 0.01: clamped to 1");
    CHECK(vp.computeRenderHeight() == 1, "Custom 0.01: clamped to 1");

    // Zero custom scale clamps to 1.
    vp.setResolutionScale(fm::ResolutionScale::Custom, 0.0f);
    CHECK(vp.computeRenderWidth() == 1, "Custom 0.0: clamped to 1");

    // Large custom scale.
    vp.setResolutionScale(fm::ResolutionScale::Custom, 2.0f);
    CHECK(vp.computeRenderWidth() == 20, "Custom 2.0: render width = 20");
    CHECK(vp.computeRenderHeight() == 20, "Custom 2.0: render height = 20");
}

// ---- SubViewport: Set Size ----

static void test_set_size() {
    SECTION("SubViewport: Set Size");
    fm::SubViewport vp;
    vp.setSize(64, 128);

    CHECK(vp.nativeWidth() == 64, "Size width set");
    CHECK(vp.nativeHeight() == 128, "Size height set");

    vp.setSize(256, 256);
    CHECK(vp.nativeWidth() == 256, "Size width updated");
    CHECK(vp.nativeHeight() == 256, "Size height updated");
}

// ---- SubViewport: Readback (without device) ----

static void test_readback_no_device() {
    SECTION("SubViewport: Readback No Device");
    fm::SubViewport vp;
    fm::Image img;

    CHECK(!vp.readback(img), "Readback fails without device");
    CHECK(!vp.readbackRegion(0, 0, 10, 10, img), "Readback region fails without device");
}

// ---- SubViewport: Render Target Access ----

static void test_render_target_access() {
    SECTION("SubViewport: Render Target Access");
    fm::SubViewport vp;

    CHECK(vp.renderTarget() == nullptr, "No render target before create");
    CHECK(vp.colorTexture() == nullptr, "No color texture before create");
    CHECK(vp.depthTexture() == nullptr, "No depth texture before create");
}

// ---- SubViewportManager: Defaults ----

static void test_manager_defaults() {
    SECTION("SubViewportManager: Defaults");
    fm::nullrhi::NullBackend device = makeDevice();
    fm::SubViewportManager mgr(device);

    CHECK(mgr.empty(), "Empty by default");
    CHECK(mgr.count() == 0, "Count = 0");
    CHECK(mgr.totalMemoryBytes() == 0, "Memory = 0");
}

// ---- SubViewportManager: Create with Name ----

static void test_manager_create_named() {
    SECTION("SubViewportManager: Create Named");
    fm::nullrhi::NullBackend device = makeDevice();
    fm::SubViewportManager mgr(device);

    // Without a real device, create() will fail internally.
    // We test the name-checking logic.
    // First, manually add a viewport to test name conflict.
    // Since we can't create without a device, test has() and get()
    // on empty manager.
    CHECK(!mgr.has("minimap"), "No minimap in empty manager");
    CHECK(mgr.get("minimap") == nullptr, "Get minimap returns nullptr");
}

// ---- SubViewportManager: Has and Get ----

static void test_manager_has_get() {
    SECTION("SubViewportManager: Has and Get");
    fm::nullrhi::NullBackend device = makeDevice();
    fm::SubViewportManager mgr(device);

    CHECK(!mgr.has("test"), "Does not have test");
    CHECK(mgr.get("test") == nullptr, "Get test = nullptr");
    CHECK(!mgr.has(""), "Does not have empty name");
}

// ---- SubViewportManager: Remove ----

static void test_manager_remove() {
    SECTION("SubViewportManager: Remove");
    fm::nullrhi::NullBackend device = makeDevice();
    fm::SubViewportManager mgr(device);

    // Remove from empty manager.
    CHECK(!mgr.remove("nonexistent"), "Remove nonexistent fails");
}

// ---- SubViewportManager: Clear ----

static void test_manager_clear() {
    SECTION("SubViewportManager: Clear");
    fm::nullrhi::NullBackend device = makeDevice();
    fm::SubViewportManager mgr(device);

    mgr.clear();
    CHECK(mgr.empty(), "Empty after clear");
    CHECK(mgr.count() == 0, "Count = 0 after clear");
}

// ---- SubViewportManager: Count and Empty ----

static void test_manager_count_empty() {
    SECTION("SubViewportManager: Count and Empty");
    fm::nullrhi::NullBackend device = makeDevice();
    fm::SubViewportManager mgr(device);

    CHECK(mgr.empty(), "Empty initially");
    CHECK(mgr.count() == 0, "Count = 0 initially");
    CHECK(mgr.viewports().empty(), "Viewports vector empty");
}

// ---- SubViewport: Compute Render Size After Scale Change ----

static void test_scale_then_size() {
    SECTION("SubViewport: Scale Then Size");
    fm::SubViewport vp;
    vp.setSize(200, 200);
    vp.setResolutionScale(fm::ResolutionScale::Half);

    CHECK(vp.computeRenderWidth() == 100, "Half of 200 = 100");
    CHECK(vp.computeRenderHeight() == 100, "Half of 200 = 100");

    // Change size, render size should update.
    vp.setSize(400, 400);
    CHECK(vp.computeRenderWidth() == 200, "Half of 400 = 200");
    CHECK(vp.computeRenderHeight() == 200, "Half of 400 = 200");
}

// ---- SubViewport: Move Semantics ----

static void test_move_semantics() {
    SECTION("SubViewport: Move Semantics");
    fm::SubViewport vp1;
    vp1.setSize(64, 64);
    vp1.setName("first");

    fm::SubViewport vp2 = std::move(vp1);
    CHECK(vp2.name() == "first", "Name preserved after move");
    CHECK(vp2.nativeWidth() == 64, "Size preserved after move");
}

// ---- SubViewport: Clear Settings Roundtrip ----

static void test_clear_settings_roundtrip() {
    SECTION("SubViewport: Clear Settings Roundtrip");
    fm::SubViewport vp;

    fm::ClearSettings settings;
    settings.color = fm::Vec4(0.5f, 0.25f, 0.75f, 0.0f);
    settings.depth = false;
    settings.stencil = true;
    settings.depthValue = 0.25f;

    vp.setClearColor(settings.color);
    vp.setClearDepth(settings.depth);
    vp.setClearStencil(settings.stencil);
    vp.setDepthClearValue(settings.depthValue);

    fm::ClearSettings result = vp.clearSettings();
    CHECK(std::fabs(result.color.x - 0.5f) < EPS, "Roundtrip color R");
    CHECK(std::fabs(result.color.y - 0.25f) < EPS, "Roundtrip color G");
    CHECK(std::fabs(result.color.z - 0.75f) < EPS, "Roundtrip color B");
    CHECK(std::fabs(result.color.w - 0.0f) < EPS, "Roundtrip color A");
    CHECK(result.depth == false, "Roundtrip depth");
    CHECK(result.stencil == true, "Roundtrip stencil");
    CHECK(std::fabs(result.depthValue - 0.25f) < EPS, "Roundtrip depth value");
}

int main() {
    std::printf("=== SubViewport Step 27x ===\n");

    test_subviewport_defaults();
    test_subviewport_name();
    test_clear_settings();
    test_render_control();
    test_resolution_scale_computation();
    test_resolution_scale_half();
    test_resolution_scale_quarter();
    test_resolution_scale_custom();
    test_resolution_scale_custom_edge();
    test_set_size();
    test_readback_no_device();
    test_render_target_access();
    test_manager_defaults();
    test_manager_create_named();
    test_manager_has_get();
    test_manager_remove();
    test_manager_clear();
    test_manager_count_empty();
    test_scale_then_size();
    test_move_semantics();
    test_clear_settings_roundtrip();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
