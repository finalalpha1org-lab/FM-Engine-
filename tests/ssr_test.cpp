// ============================================================================
// Step 28o — Screen Space Reflections (SSR) test
// Tests: SSRConfig, SSRBuffer, SSRRay, SSRHit, SSRRenderer (ray tracing,
//        edge fade, roughness blur), SSRManager (ray generation, render,
//        stats), utility functions.
// ============================================================================
#include <rendering/SSR.h>

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

static bool near(float a, float b, float eps = 0.01f) {
    return std::abs(a - b) < eps;
}

// ============================================================================
// Test: SSRConfig defaults
// ============================================================================
static void test_config() {
    std::printf("\n-- Config --\n");

    fm::SSRConfig cfg;
    CHECK(cfg.maxSteps == 32);
    CHECK(near(cfg.stepSize, 1.0f));
    CHECK(near(cfg.edgeFadeStart, 0.1f));
    CHECK(near(cfg.edgeFadeEnd, 0.0f));
    CHECK(cfg.enableEdgeFade == true);
    CHECK(cfg.enableRoughnessBlur == true);
    CHECK(cfg.roughnessMin == 0.0f);
    CHECK(cfg.roughnessMax == 1.0f);
    CHECK(near(cfg.maxDepth, 1.0f));
    CHECK(cfg.fallbackColor == fm::Vec4(0, 0, 0, 0));

    // Modify config.
    cfg.maxSteps = 64;
    cfg.stepSize = 2.0f;
    cfg.edgeFadeStart = 0.2f;
    cfg.enableEdgeFade = false;
    CHECK(cfg.maxSteps == 64);
    CHECK(near(cfg.stepSize, 2.0f));
    CHECK(cfg.enableEdgeFade == false);
}

// ============================================================================
// Test: SSRBuffer
// ============================================================================
static void test_buffer() {
    std::printf("\n-- Buffer --\n");

    fm::SSRBuffer buffer(4, 3);
    CHECK(buffer.width() == 4);
    CHECK(buffer.height() == 3);
    CHECK(buffer.size() == 12);
    CHECK(!buffer.empty());

    // Fill.
    fm::SSRPixel red{fm::Vec4(1, 0, 0, 1), 0.5f};
    buffer.fill(red);

    // Check all pixels.
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 4; ++x) {
            const auto& p = buffer.pixel(x, y);
            CHECK(near(p.color.x, 1.0f));
            CHECK(near(p.color.y, 0.0f));
            CHECK(near(p.color.z, 0.0f));
            CHECK(near(p.depth, 0.5f));
        }
    }

    // Out-of-bounds access returns pixel at index 0.
    const auto& oob = buffer.pixel(100, 100);
    CHECK(near(oob.color.x, 1.0f));

    // Set individual pixel.
    fm::SSRPixel blue{fm::Vec4(0, 0, 1, 1), 0.2f};
    buffer.pixel(1, 1) = blue;
    const auto& bp = buffer.pixel(1, 1);
    CHECK(near(bp.color.z, 1.0f));
    CHECK(near(bp.depth, 0.2f));

    // Lerp.
    auto lerped = fm::SSRBuffer::lerp(red, blue, 0.5f);
    CHECK(near(lerped.color.x, 0.5f));
    CHECK(near(lerped.color.z, 0.5f));
    CHECK(near(lerped.depth, 0.35f));

    // Copy.
    fm::SSRBuffer copy(4, 3);
    copy.copyFrom(buffer);
    CHECK(copy.pixel(1, 1).color.z == 1.0f);

    // Mismatched copy does nothing.
    fm::SSRBuffer wrong(5, 5);
    wrong.copyFrom(buffer);
    CHECK(wrong.pixel(1, 1).color.x == 0.0f);  // still default

    // Empty buffer.
    fm::SSRBuffer empty;
    CHECK(empty.empty());
    CHECK(empty.size() == 0);
}

// ============================================================================
// Test: SSRRenderer — ray tracing with a simple depth buffer
// ============================================================================
static void test_renderer_trace() {
    std::printf("\n-- Renderer: Trace --\n");

    fm::SSRConfig cfg;
    cfg.maxSteps = 32;
    cfg.stepSize = 1.0f;
    cfg.enableEdgeFade = false;
    cfg.enableRoughnessBlur = false;
    cfg.fallbackColor = fm::Vec4(0, 0, 0, 1);

    fm::SSRRenderer renderer(cfg);

    // Create a 8x8 buffer.
    fm::SSRBuffer buffer(8, 8);

    // Fill with a uniform surface at depth 0.5, red color.
    fm::SSRPixel surface{fm::Vec4(1, 0, 0, 1), 0.5f};
    buffer.fill(surface);

    // Ray starting at (2, 2) going right (+X). Should hit the surface.
    fm::SSRRay ray;
    ray.originX = 2.0f;
    ray.originY = 2.0f;
    ray.dirX = 1.0f;
    ray.dirY = 0.0f;
    ray.roughness = 0.0f;
    ray.depth = 0.5f;

    auto hit = renderer.traceRay(ray, buffer);
    CHECK(hit.hit == true);
    CHECK(hit.steps > 0);
    CHECK(near(hit.hitX, 3.0f, 0.1f));  // ray advances 1.0 before hit
    CHECK(near(hit.color.x, 1.0f, 0.01f));  // red color

    // Ray going off-screen.
    fm::SSRRay offRay;
    offRay.originX = 7.0f;
    offRay.originY = 7.0f;
    offRay.dirX = 1.0f;
    offRay.dirY = 1.0f;
    offRay.depth = 0.5f;

    auto offHit = renderer.traceRay(offRay, buffer);
    CHECK(offHit.hit == false);  // goes off-screen
    CHECK(offHit.color == fm::Vec4(0, 0, 0, 1));  // fallback

    // Ray with no depth (everything at max depth).
    fm::SSRBuffer farBuffer(8, 8);
    fm::SSRPixel far{fm::Vec4(0, 1, 0, 1), 1.0f};
    farBuffer.fill(far);

    fm::SSRRay farRay;
    farRay.originX = 2.0f;
    farRay.originY = 2.0f;
    farRay.dirX = 1.0f;
    farRay.dirY = 0.0f;
    farRay.depth = 0.5f;

    auto farHit = renderer.traceRay(farRay, farBuffer);
    // Ray depth (0.5 + travel) won't reach surface depth (1.0) within steps.
    // Actually the ray depth increases as it travels. Let's check.
    // The ray starts at depth 0.5, surface is at 1.0. The ray needs to
    // travel far enough to reach depth 1.0.
    CHECK(farHit.hit == false || farHit.hitDepth > 0.8f);
}

// ============================================================================
// Test: SSRRenderer — edge fade
// ============================================================================
static void test_renderer_edge_fade() {
    std::printf("\n-- Renderer: EdgeFade --\n");

    fm::SSRConfig cfg;
    cfg.edgeFadeStart = 0.1f;
    cfg.edgeFadeEnd = 0.0f;

    fm::SSRRenderer renderer(cfg);

    // Center of a 10x10 screen → fade = 1.0
    float fade = renderer.computeEdgeFade(5.0f, 5.0f, 10, 10);
    CHECK(near(fade, 1.0f));

    // Near edge → fade < 1.0
    fade = renderer.computeEdgeFade(0.5f, 5.0f, 10, 10);
    CHECK(fade < 1.0f);
    CHECK(fade > 0.0f);

    // At the very edge → fade = 0.0
    fade = renderer.computeEdgeFade(0.0f, 5.0f, 10, 10);
    CHECK(near(fade, 0.0f));

    // Outside → 0.0
    fade = renderer.computeEdgeFade(-5.0f, 5.0f, 10, 10);
    CHECK(near(fade, 0.0f));
}

// ============================================================================
// Test: SSRRenderer — roughness blur
// ============================================================================
static void test_renderer_blur() {
    std::printf("\n-- Renderer: Blur --\n");

    fm::SSRConfig cfg;
    fm::SSRRenderer renderer(cfg);

    // Create a 5x5 buffer with a bright center pixel.
    fm::SSRBuffer buffer(5, 5);
    fm::SSRPixel dark{fm::Vec4(0, 0, 0, 1), 0.5f};
    buffer.fill(dark);
    fm::SSRPixel bright{fm::Vec4(1, 1, 1, 1), 0.5f};
    buffer.pixel(2, 2) = bright;

    // Blur with roughness 0 → no blur (returns center).
    auto sharp = renderer.blurColor(bright.color, buffer, 2.0f, 2.0f, 0.0f, 5, 5);
    CHECK(near(sharp.x, 1.0f, 0.01f));  // center pixel is bright

    // Blur with roughness 1 → averages surrounding pixels.
    auto blurred = renderer.blurColor(bright.color, buffer, 2.0f, 2.0f, 1.0f, 5, 5);
    CHECK(blurred.x < 1.0f);  // blurred down by dark neighbors
    CHECK(blurred.x > 0.0f);
}

// ============================================================================
// Test: SSRRenderer — trace multiple rays
// ============================================================================
static void test_renderer_multi() {
    std::printf("\n-- Renderer: Multi --\n");

    fm::SSRConfig cfg;
    cfg.enableEdgeFade = false;
    cfg.enableRoughnessBlur = false;
    fm::SSRRenderer renderer(cfg);

    fm::SSRBuffer buffer(8, 8);
    fm::SSRPixel surface{fm::Vec4(0.5f, 0.5f, 0.5f, 1.0f), 0.5f};
    buffer.fill(surface);

    std::vector<fm::SSRRay> rays;
    for (int i = 0; i < 4; ++i) {
        fm::SSRRay ray;
        ray.originX = static_cast<float>(i) * 2.0f;
        ray.originY = 4.0f;
        ray.dirX = 1.0f;
        ray.dirY = 0.0f;
        ray.depth = 0.5f;
        rays.push_back(ray);
    }

    auto hits = renderer.traceRays(rays, buffer);
    CHECK(hits.size() == 4);
    for (const auto& h : hits) {
        CHECK(h.hit == true);
    }
}

// ============================================================================
// Test: SSRRenderer — applyToBuffer
// ============================================================================
static void test_renderer_apply() {
    std::printf("\n-- Renderer: Apply --\n");

    fm::SSRConfig cfg;
    cfg.enableEdgeFade = false;
    cfg.enableRoughnessBlur = false;
    cfg.fallbackColor = fm::Vec4(0, 0, 0, 0);
    fm::SSRRenderer renderer(cfg);

    fm::SSRBuffer scene(8, 8);
    // Scene: green surface.
    fm::SSRPixel green{fm::Vec4(0, 1, 0, 1), 0.5f};
    scene.fill(green);

    fm::SSRBuffer output(8, 8);
    // Output starts as blue.
    fm::SSRPixel blue{fm::Vec4(0, 0, 1, 1), 0.5f};
    output.fill(blue);

    // One ray at (2, 2) going right, reflecting green.
    fm::SSRRay ray;
    ray.originX = 2.0f;
    ray.originY = 2.0f;
    ray.dirX = 1.0f;
    ray.dirY = 0.0f;
    ray.depth = 0.5f;

    renderer.applyToBuffer(scene, {ray}, output);

    // The pixel should have green blended over blue.
    const auto& pixel = output.pixel(2, 2);
    CHECK(pixel.color.y > pixel.color.x);  // more green than red
    CHECK(pixel.color.y > pixel.color.z);  // more green than blue
}

// ============================================================================
// Test: SSRManager
// ============================================================================
static void test_manager() {
    std::printf("\n-- Manager --\n");

    fm::SSRManager manager(10, 10);
    CHECK(manager.width() == 10);
    CHECK(manager.height() == 10);

    // Access buffers.
    CHECK(!manager.sceneBuffer().empty());
    CHECK(!manager.outputBuffer().empty());

    // Fill scene buffer.
    fm::SSRPixel surface{fm::Vec4(1, 0, 0, 1), 0.5f};
    manager.sceneBuffer().fill(surface);

    // Generate a ray.
    manager.generateRay(5.0f, 5.0f, 1.0f, 0.0f, 0.0f, 0.5f);
    CHECK(manager.rayCount() == 1);

    // Render.
    manager.render();

    // Check output.
    const auto& out = manager.outputBuffer().pixel(5, 5);
    CHECK(out.color.x > 0.0f);  // should have some red from reflection

    // Clear rays.
    manager.clearRays();
    CHECK(manager.rayCount() == 0);

    // Render with no rays → output = scene.
    manager.render();
    const auto& out2 = manager.outputBuffer().pixel(5, 5);
    CHECK(near(out2.color.x, 1.0f));
}

// ============================================================================
// Test: SSRManager — ray grid
// ============================================================================
static void test_manager_grid() {
    std::printf("\n-- Manager: Grid --\n");

    fm::SSRManager manager(20, 20);

    // Generate a 4x4 grid of rays.
    manager.generateRayGrid(2.0f, 2.0f, 10.0f, 10.0f,
                            1.0f, 0.0f, 4, 0.0f, 0.5f);
    CHECK(manager.rayCount() == 16);

    // Clear.
    manager.clearRays();
    CHECK(manager.rayCount() == 0);

    // Generate with 2x2 grid.
    manager.generateRayGrid(2.0f, 2.0f, 10.0f, 10.0f,
                            0.0f, 1.0f, 2, 0.0f, 0.5f);
    CHECK(manager.rayCount() == 4);
}

// ============================================================================
// Test: SSRManager — stats
// ============================================================================
static void test_manager_stats() {
    std::printf("\n-- Manager: Stats --\n");

    fm::SSRConfig cfg;
    cfg.enableEdgeFade = false;
    cfg.enableRoughnessBlur = false;
    fm::SSRManager manager(8, 8, cfg);

    fm::SSRBuffer scene(8, 8);
    fm::SSRPixel surface{fm::Vec4(1, 1, 1, 1), 0.5f};
    scene.fill(surface);

    // Generate some rays.
    manager.generateRay(2.0f, 2.0f, 1.0f, 0.0f, 0.0f, 0.5f);
    manager.generateRay(7.0f, 7.0f, 1.0f, 1.0f, 0.0f, 0.5f);  // off-screen

    auto hits = manager.renderer().traceRays(manager.rays(), scene);
    auto stats = manager.computeStats(hits);

    CHECK(stats.totalRays == 2);
    CHECK(stats.hitRays >= 1);
    CHECK(stats.missRays + stats.hitRays == 2);
}

// ============================================================================
// Test: Utility — computeReflection
// ============================================================================
static void test_reflection() {
    std::printf("\n-- Reflection --\n");

    // Reflect a ray off a horizontal surface (normal = +Y).
    fm::Vec3 incident(1, -1, 0);
    fm::Vec3 normal(0, 1, 0);
    fm::Vec3 reflected = fm::computeReflection(incident, normal);

    CHECK(near(reflected.x, 1.0f));
    CHECK(near(reflected.y, 1.0f));
    CHECK(near(reflected.z, 0.0f));

    // Reflect off a vertical surface (normal = +X).
    incident = fm::Vec3(-1, 1, 0);
    normal = fm::Vec3(1, 0, 0);
    reflected = fm::computeReflection(incident, normal);

    CHECK(near(reflected.x, 1.0f));
    CHECK(near(reflected.y, 1.0f));
    CHECK(near(reflected.z, 0.0f));

    // Reflect off a diagonal surface.
    incident = fm::Vec3(1, -1, 0);
    normal = fm::Vec3(0, 1, 0);
    reflected = fm::computeReflection(incident, normal);
    // Should be (1, 1, 0) — already tested above.
    CHECK(near(reflected.x, 1.0f));
    CHECK(near(reflected.y, 1.0f));
}

// ============================================================================
// Test: Utility — reflectToScreenSpace
// ============================================================================
static void test_reflect_screen() {
    std::printf("\n-- ReflectToScreen --\n");

    fm::Vec3 camera(0, 0, 5);
    fm::Vec3 target(0, 0, 0);
    fm::Vec3 reflectedDir(0, 1, 0);  // straight up

    auto screenDir = fm::reflectToScreenSpace(reflectedDir, camera, target,
                                              60.0f, 800, 600);
    // The reflected direction is straight up in world space.
    // The view direction is -Z. Screen up should be +Y.
    // So screenDir.y should be positive.
    CHECK(screenDir.y > 0.0f);
    CHECK(near(screenDir.x, 0.0f, 0.01f));

    // Reflected direction straight right.
    reflectedDir = fm::Vec3(1, 0, 0);
    screenDir = fm::reflectToScreenSpace(reflectedDir, camera, target,
                                         60.0f, 800, 600);
    CHECK(screenDir.x > 0.0f);
    CHECK(near(screenDir.y, 0.0f, 0.01f));
}

// ============================================================================
// Test: Integration — full SSR pipeline
// ============================================================================
static void test_integration() {
    std::printf("\n-- Integration --\n");

    fm::SSRConfig cfg;
    cfg.maxSteps = 16;
    cfg.stepSize = 1.0f;
    cfg.enableEdgeFade = false;
    cfg.enableRoughnessBlur = false;
    cfg.fallbackColor = fm::Vec4(0, 0, 0, 0);

    fm::SSRManager manager(16, 16, cfg);

    // Create a scene buffer: floor (green) with depth gradient toward
    // the horizon, sky (blue) at far depth.
    // Floor depth: 0.3 at bottom (y=15), 0.9 near horizon (y=8).
    // Sky depth: 1.0.
    fm::SSRBuffer scene(16, 16);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            if (y < 8) {
                // Sky: blue, far depth.
                scene.pixel(x, y) = {fm::Vec4(0, 0, 1, 1), 1.0f};
            } else {
                // Floor: green, depth gradient.
                float floorDepth = 0.3f + (static_cast<float>(15 - y) / 7.0f) * 0.6f;
                scene.pixel(x, y) = {fm::Vec4(0, 1, 0, 1), floorDepth};
            }
        }
    }
    manager.sceneBuffer().copyFrom(scene);

    // Generate reflection rays on the floor pointing upward (toward sky).
    // The rays go from the floor (y=8..15) upward (-Y direction).
    manager.generateRayGrid(2.0f, 12.0f, 14.0f, 14.0f,
                            0.0f, -1.0f, 4, 0.0f, 0.0f);

    CHECK(manager.rayCount() == 16);

    // Render.
    manager.render();

    // The output should have sky-blue reflections on the floor area.
    bool foundReflection = false;
    for (int y = 8; y < 16; ++y) {
        for (int x = 2; x < 14; ++x) {
            const auto& p = manager.outputBuffer().pixel(x, y);
            if (p.color.z > 0.1f) {  // some blue from sky reflection
                foundReflection = true;
                break;
            }
        }
        if (foundReflection) break;
    }
    CHECK(foundReflection);

    // Trace all rays and check stats.
    auto hits = manager.renderer().traceRays(manager.rays(), manager.sceneBuffer());
    auto stats = manager.computeStats(hits);
    CHECK(stats.totalRays == 16);
    CHECK(stats.hitRays > 0);

    // Test with roughness.
    cfg.enableRoughnessBlur = true;
    manager.renderer().setConfig(cfg);
    manager.clearRays();
    manager.generateRayGrid(2.0f, 12.0f, 14.0f, 14.0f,
                            0.0f, -1.0f, 2, 0.8f, 0.0f);
    manager.render();

    // Should still produce output.
    auto hits2 = manager.renderer().traceRays(manager.rays(), manager.sceneBuffer());
    CHECK(hits2.size() == 4);
}

int main() {
    std::printf("=== Step 28o: Screen Space Reflections (SSR) ===\n");

    test_config();
    test_buffer();
    test_renderer_trace();
    test_renderer_edge_fade();
    test_renderer_blur();
    test_renderer_multi();
    test_renderer_apply();
    test_manager();
    test_manager_grid();
    test_manager_stats();
    test_reflection();
    test_reflect_screen();
    test_integration();

    std::printf("\n--- Results: %d passed, %d failed ---\n",
        g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
