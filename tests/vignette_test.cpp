// ============================================================================
// FM Engine — Vignette System Tests (Step 29g)
// ============================================================================
#include "rendering/Vignette.h"

#include <iostream>
#include <vector>
#include <cmath>

static int g_checks = 0;
static int g_passed = 0;

#define CHECK(cond, msg) \
    do { \
        g_checks++; \
        if (cond) { g_passed++; } \
        else { std::cout << "FAIL: " << msg << " (" << #cond << ")\n"; } \
    } while(0)

#define CHECK_APPROX(a, b, eps, msg) \
    do { \
        g_checks++; \
        if (std::fabs((a) - (b)) < (eps)) { g_passed++; } \
        else { std::cout << "FAIL: " << msg << " (got " << (a) << ", expected " << (b) << ")\n"; } \
    } while(0)

// ---- Config ----
static void test_config() {
    std::cout << "-- Config --\n";
    fm::VignetteConfig cfg;
    CHECK_APPROX(cfg.intensity, 0.5f, 0.001f, "default intensity");
    CHECK_APPROX(cfg.radius, 0.7f, 0.001f, "default radius");
    CHECK_APPROX(cfg.falloff, 2.0f, 0.001f, "default falloff");
    CHECK_APPROX(cfg.centerX, 0.5f, 0.001f, "default center x");
    CHECK_APPROX(cfg.centerY, 0.5f, 0.001f, "default center y");
    CHECK_APPROX(cfg.innerStart, 0.0f, 0.001f, "default inner start");
    CHECK_APPROX(cfg.outerEnd, 1.0f, 0.001f, "default outer end");
    CHECK_APPROX(cfg.tintColor.x, 1.0f, 0.001f, "default tint x");
    CHECK_APPROX(cfg.tintColor.y, 1.0f, 0.001f, "default tint y");
    CHECK_APPROX(cfg.tintColor.z, 1.0f, 0.001f, "default tint z");
    CHECK(cfg.enabled, "default enabled");
    CHECK(cfg.useSmoothFalloff, "default smooth falloff");
}

// ---- Offset ----
static void test_offset() {
    std::cout << "-- Offset --\n";
    auto offset = fm::VignetteRenderer::computeOffset(0.5f, 0.5f, 0.5f, 0.5f);
    CHECK_APPROX(offset.x, 0.0f, 0.001f, "offset at center x");
    CHECK_APPROX(offset.y, 0.0f, 0.001f, "offset at center y");

    offset = fm::VignetteRenderer::computeOffset(1.0f, 1.0f, 0.5f, 0.5f);
    CHECK_APPROX(offset.x, 0.5f, 0.001f, "offset corner x");
    CHECK_APPROX(offset.y, 0.5f, 0.001f, "offset corner y");

    offset = fm::VignetteRenderer::computeOffset(0.0f, 0.0f, 0.5f, 0.5f);
    CHECK_APPROX(offset.x, -0.5f, 0.001f, "offset negative corner x");
    CHECK_APPROX(offset.y, -0.5f, 0.001f, "offset negative corner y");
}

// ---- Radial distance ----
static void test_radial_distance() {
    std::cout << "-- Radial Distance --\n";
    // At center: 0.
    float r = fm::VignetteRenderer::computeRadialDistance(0.0f, 0.0f);
    CHECK_APPROX(r, 0.0f, 0.001f, "radial at center");

    // At corner (0.5, 0.5): should be 1.0 (max).
    r = fm::VignetteRenderer::computeRadialDistance(0.5f, 0.5f);
    CHECK_APPROX(r, 1.0f, 0.001f, "radial at corner");

    // At (0.5, 0.0): halfway to edge.
    r = fm::VignetteRenderer::computeRadialDistance(0.5f, 0.0f);
    CHECK(r > 0.0f && r < 1.0f, "radial at edge midpoint");

    // At (0.25, 0.0): quarter.
    r = fm::VignetteRenderer::computeRadialDistance(0.25f, 0.0f);
    CHECK(r > 0.0f && r < 0.707f, "radial at quarter");
}

// ---- Falloff ----
static void test_falloff() {
    std::cout << "-- Falloff --\n";
    fm::VignetteConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.5f;
    cfg.innerStart = 0.0f;
    cfg.outerEnd = 1.0f;
    cfg.useSmoothFalloff = true;

    // At center (r=0): falloff = 1 (no darkening).
    float f = fm::VignetteRenderer::computeFalloff(0.0f, cfg);
    CHECK_APPROX(f, 1.0f, 0.001f, "falloff at center");

    // At edge (r=1): with intensity 0.5, falloff = 1 - 0.5*(1-0) = 0.5.
    f = fm::VignetteRenderer::computeFalloff(1.0f, cfg);
    CHECK_APPROX(f, 0.5f, 0.001f, "falloff at edge");

    // Zero intensity: falloff always 1.
    cfg.intensity = 0.0f;
    f = fm::VignetteRenderer::computeFalloff(1.0f, cfg);
    CHECK_APPROX(f, 1.0f, 0.001f, "zero intensity falloff");

    // Full intensity: falloff at edge is 0.
    cfg.intensity = 1.0f;
    f = fm::VignetteRenderer::computeFalloff(1.0f, cfg);
    CHECK_APPROX(f, 0.0f, 0.001f, "full intensity edge falloff");

    // Disabled: falloff always 1.
    cfg.enabled = false;
    cfg.intensity = 0.5f;
    f = fm::VignetteRenderer::computeFalloff(1.0f, cfg);
    CHECK_APPROX(f, 1.0f, 0.001f, "disabled falloff");

    // Linear falloff at midpoint (r=0.5): falloff = 1 - 0.5 = 0.5,
    // multiplier = 1 - 0.5*(1-0.5) = 0.75.
    cfg.enabled = true;
    cfg.useSmoothFalloff = false;
    f = fm::VignetteRenderer::computeFalloff(0.5f, cfg);
    CHECK_APPROX(f, 0.75f, 0.001f, "linear falloff midpoint");
}

// ---- Apply vignette ----
static void test_apply_vignette() {
    std::cout << "-- Apply Vignette --\n";
    fm::VignetteConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.5f;
    cfg.tintColor = fm::Vec3(1.0f, 1.0f, 1.0f);

    // At center (r=0): color preserved.
    fm::Vec3 result = fm::VignetteRenderer::applyVignette(
        fm::Vec3(0.8f, 0.6f, 0.4f), 0.0f, cfg);
    CHECK_APPROX(result.x, 0.8f, 0.001f, "center color preserved x");
    CHECK_APPROX(result.y, 0.6f, 0.001f, "center color preserved y");
    CHECK_APPROX(result.z, 0.4f, 0.001f, "center color preserved z");

    // At edge (r=1, intensity 0.5): color halved.
    result = fm::VignetteRenderer::applyVignette(
        fm::Vec3(0.8f, 0.6f, 0.4f), 1.0f, cfg);
    CHECK_APPROX(result.x, 0.4f, 0.001f, "edge color halved x");
    CHECK_APPROX(result.y, 0.3f, 0.001f, "edge color halved y");
    CHECK_APPROX(result.z, 0.2f, 0.001f, "edge color halved z");

    // With tint: color multiplied by tint.
    cfg.tintColor = fm::Vec3(0.8f, 1.0f, 1.2f);
    result = fm::VignetteRenderer::applyVignette(
        fm::Vec3(0.5f, 0.5f, 0.5f), 0.0f, cfg);
    CHECK_APPROX(result.x, 0.4f, 0.001f, "tint x");
    CHECK_APPROX(result.y, 0.5f, 0.001f, "tint y");
    CHECK_APPROX(result.z, 0.6f, 0.001f, "tint z");

    // Disabled: color preserved.
    cfg.enabled = false;
    cfg.tintColor = fm::Vec3(1.0f, 1.0f, 1.0f);
    result = fm::VignetteRenderer::applyVignette(
        fm::Vec3(0.8f, 0.6f, 0.4f), 1.0f, cfg);
    CHECK_APPROX(result.x, 0.8f, 0.001f, "disabled preserved x");
    CHECK_APPROX(result.y, 0.6f, 0.001f, "disabled preserved y");
    CHECK_APPROX(result.z, 0.4f, 0.001f, "disabled preserved z");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::VignetteConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.5f;
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;
    fm::VignetteRenderer renderer(cfg);

    // Center pixel: no darkening.
    fm::VignetteInput centerIn;
    centerIn.color = fm::Vec3(1.0f, 0.8f, 0.6f);
    centerIn.normalizedX = 0.5f;
    centerIn.normalizedY = 0.5f;

    fm::VignetteResult result = renderer.computePixel(centerIn);
    CHECK(result.valid, "computePixel center valid");
    CHECK_APPROX(result.falloff, 1.0f, 0.001f, "computePixel center falloff");
    CHECK_APPROX(result.radialDistance, 0.0f, 0.001f, "computePixel center radial");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "computePixel center color x");

    // Corner pixel: darkened.
    fm::VignetteInput cornerIn;
    cornerIn.color = fm::Vec3(1.0f, 0.8f, 0.6f);
    cornerIn.normalizedX = 1.0f;
    cornerIn.normalizedY = 1.0f;

    result = renderer.computePixel(cornerIn);
    CHECK(result.valid, "computePixel corner valid");
    CHECK(result.falloff < 1.0f, "computePixel corner falloff < 1");
    CHECK(result.radialDistance > 0.5f, "computePixel corner radial > 0.5");
    CHECK(result.color.x < 1.0f, "computePixel corner color x darkened");

    // Disabled: color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(cornerIn);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.falloff, 1.0f, 0.001f, "disabled falloff");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "disabled color preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::VignetteConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.5f;
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;
    fm::VignetteRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::VignetteInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(1.0f, 1.0f, 1.0f);
            inputs[y * w + x].normalizedX = x / float(w);
            inputs[y * w + x].normalizedY = y / float(h);
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 64, "applyToBuffer output size");

    // Center pixel: unchanged.
    CHECK_APPROX(outColors[4 * w + 4].x, 1.0f, 0.01f, "applyToBuffer center preserved");

    // Corner pixels: darkened.
    CHECK(outColors[0].x < 0.6f, "applyToBuffer corner darkened");
    CHECK(outColors[7 * w + 7].x < 0.6f, "applyToBuffer opposite corner darkened");

    // Edge midpoints: less darkened than corners.
    CHECK(outColors[0 * w + 4].x > outColors[0].x, "applyToBuffer edge mid > corner");

    // Disabled: all preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    for (int i = 0; i < 64; ++i) {
        CHECK_APPROX(outColors2[i].x, 1.0f, 0.001f, "disabled preserved");
    }
}

// ---- Offset center ----
static void test_offset_center() {
    std::cout << "-- Offset Center --\n";
    fm::VignetteConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.5f;
    cfg.centerX = 0.3f;
    cfg.centerY = 0.3f;
    fm::VignetteRenderer renderer(cfg);

    // Pixel at the offset center: no darkening.
    fm::VignetteInput in;
    in.color = fm::Vec3(1.0f, 1.0f, 1.0f);
    in.normalizedX = 0.3f;
    in.normalizedY = 0.3f;

    fm::VignetteResult result = renderer.computePixel(in);
    CHECK_APPROX(result.falloff, 1.0f, 0.01f, "offset center falloff");
    CHECK_APPROX(result.radialDistance, 0.0f, 0.01f, "offset center radial");

    // Pixel far from offset center: darkened.
    in.normalizedX = 1.0f;
    in.normalizedY = 1.0f;
    result = renderer.computePixel(in);
    CHECK(result.falloff < 1.0f, "offset corner falloff < 1");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::VignetteConfig cfg;
    fm::VignetteRenderer renderer(cfg);

    CHECK_APPROX(renderer.intensity(), 0.5f, 0.001f, "default intensity getter");
    CHECK_APPROX(renderer.radius(), 0.7f, 0.001f, "default radius getter");
    CHECK_APPROX(renderer.falloff(), 2.0f, 0.001f, "default falloff getter");

    auto center = renderer.vignetteCenter();
    CHECK_APPROX(center.x, 0.5f, 0.001f, "default center x getter");
    CHECK_APPROX(center.y, 0.5f, 0.001f, "default center y getter");

    renderer.setIntensity(0.8f);
    CHECK_APPROX(renderer.intensity(), 0.8f, 0.001f, "set intensity");

    renderer.setRadius(0.5f);
    CHECK_APPROX(renderer.radius(), 0.5f, 0.001f, "set radius");

    renderer.setFalloff(3.0f);
    CHECK_APPROX(renderer.falloff(), 3.0f, 0.001f, "set falloff");

    renderer.setVignetteCenter(0.25f, 0.75f);
    center = renderer.vignetteCenter();
    CHECK_APPROX(center.x, 0.25f, 0.001f, "set center x");
    CHECK_APPROX(center.y, 0.75f, 0.001f, "set center y");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::VignetteConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.6f;
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;
    cfg.tintColor = fm::Vec3(0.9f, 1.0f, 1.1f);
    fm::VignetteRenderer renderer(cfg);

    const int w = 16, h = 16;
    std::vector<fm::VignetteInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(1.0f, 1.0f, 1.0f);
            inputs[y * w + x].normalizedX = x / float(w);
            inputs[y * w + x].normalizedY = y / float(h);
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 256, "full pipeline output size");

    // Center: brightest.
    CHECK_APPROX(outColors[8 * w + 8].x, 0.9f, 0.01f, "full pipeline center tint x");
    CHECK_APPROX(outColors[8 * w + 8].y, 1.0f, 0.01f, "full pipeline center tint y");
    CHECK_APPROX(outColors[8 * w + 8].z, 1.1f, 0.01f, "full pipeline center tint z");

    // Corners: darkest.
    CHECK(outColors[0].x < 0.6f, "full pipeline corner dark x");
    CHECK(outColors[15 * w + 15].x < 0.6f, "full pipeline opposite corner dark x");

    // Monotonic: center > edge mid > corner.
    float centerVal = outColors[8 * w + 8].x;
    float edgeMidVal = outColors[0 * w + 8].x;
    float cornerVal = outColors[0].x;
    CHECK(centerVal > edgeMidVal, "center > edge mid");
    CHECK(edgeMidVal > cornerVal, "edge mid > corner");

    // Tint applied: x channel is darker than y channel everywhere.
    bool tintApplied = false;
    for (int i = 0; i < 256; ++i) {
        if (outColors[i].x < outColors[i].y) {
            tintApplied = true;
            break;
        }
    }
    CHECK(tintApplied, "full pipeline tint applied");
}

int main() {
    std::cout << "=== Vignette System Tests (Step 29g) ===\n\n";
    test_config();
    test_offset();
    test_radial_distance();
    test_falloff();
    test_apply_vignette();
    test_compute_pixel();
    test_apply_to_buffer();
    test_offset_center();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
