// ============================================================================
// FM Engine — Chromatic Aberration System Tests (Step 29r)
// ============================================================================
#include "rendering/ChromaticAberration.h"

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
    fm::ChromaticAberrationConfig cfg;
    CHECK_APPROX(cfg.amount, 0.0f, 0.001f, "default amount");
    CHECK_APPROX(cfg.centerX, 0.5f, 0.001f, "default centerX");
    CHECK_APPROX(cfg.centerY, 0.5f, 0.001f, "default centerY");
    CHECK_APPROX(cfg.radialFalloff, 1.0f, 0.001f, "default radial falloff");
    CHECK(cfg.method == fm::ChromaticAberrationMethod::RadialFalloff, "default method");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Clamp helpers ----
static void test_clamp() {
    std::cout << "-- Clamp --\n";
    CHECK_APPROX(fm::ChromaticAberrationRenderer::clampAmount(-0.5f), 0.0f, 0.001f, "amount below 0");
    CHECK_APPROX(fm::ChromaticAberrationRenderer::clampAmount(0.5f), 0.5f, 0.001f, "amount normal");
    CHECK_APPROX(fm::ChromaticAberrationRenderer::clampAmount(1.5f), 1.0f, 0.001f, "amount above 1");

    CHECK_APPROX(fm::ChromaticAberrationRenderer::clampFalloff(0.1f), 0.5f, 0.001f, "falloff below min");
    CHECK_APPROX(fm::ChromaticAberrationRenderer::clampFalloff(2.0f), 2.0f, 0.001f, "falloff normal");
    CHECK_APPROX(fm::ChromaticAberrationRenderer::clampFalloff(5.0f), 4.0f, 0.001f, "falloff above max");
}

// ---- To normalized ----
static void test_to_normalized() {
    std::cout << "-- To Normalized --\n";
    fm::Vec2 n = fm::ChromaticAberrationRenderer::toNormalized(50.0f, 30.0f, 100, 100);
    CHECK_APPROX(n.x, 0.5f, 0.001f, "normalized x");
    CHECK_APPROX(n.y, 0.3f, 0.001f, "normalized y");

    n = fm::ChromaticAberrationRenderer::toNormalized(0.0f, 0.0f, 100, 100);
    CHECK_APPROX(n.x, 0.0f, 0.001f, "normalized at origin x");
    CHECK_APPROX(n.y, 0.0f, 0.001f, "normalized at origin y");

    n = fm::ChromaticAberrationRenderer::toNormalized(100.0f, 100.0f, 100, 100);
    CHECK_APPROX(n.x, 1.0f, 0.001f, "normalized at end x");
    CHECK_APPROX(n.y, 1.0f, 0.001f, "normalized at end y");
}

// ---- Radial distance ----
static void test_radial_distance() {
    std::cout << "-- Radial Distance --\n";
    fm::Vec2 d = fm::ChromaticAberrationRenderer::computeRadialDistance(fm::Vec2(0.5f, 0.5f), 0.5f, 0.5f);
    CHECK_APPROX(d.x, 0.0f, 0.001f, "radial distance at center");
    CHECK_APPROX(d.y, 0.0f, 0.001f, "radial distance at center y");

    d = fm::ChromaticAberrationRenderer::computeRadialDistance(fm::Vec2(1.0f, 0.5f), 0.5f, 0.5f);
    CHECK_APPROX(d.x, 0.5f, 0.001f, "radial distance right edge");

    d = fm::ChromaticAberrationRenderer::computeRadialDistance(fm::Vec2(0.5f, 1.0f), 0.5f, 0.5f);
    CHECK_APPROX(d.y, 0.5f, 0.001f, "radial distance bottom edge");
}

// ---- Radial falloff ----
static void test_radial_falloff() {
    std::cout << "-- Radial Falloff --\n";
    // At center: falloff = 0.
    float f = fm::ChromaticAberrationRenderer::computeRadialFalloff(fm::Vec2(0.0f, 0.0f), 1.0f);
    CHECK_APPROX(f, 0.0f, 0.001f, "falloff at center");

    // At corner (0.5, 0.5) distance: sqrt(0.5^2 + 0.5^2) = 0.707.
    // normalized = 0.707/0.707 = 1.0, powered = 1^1 = 1.0.
    f = fm::ChromaticAberrationRenderer::computeRadialFalloff(fm::Vec2(0.5f, 0.5f), 1.0f);
    CHECK_APPROX(f, 1.0f, 0.001f, "falloff at corner");

    // At half-distance: normalized = 0.5, powered = 0.5^1 = 0.5.
    f = fm::ChromaticAberrationRenderer::computeRadialFalloff(fm::Vec2(0.3535f, 0.0f), 1.0f);
    CHECK_APPROX(f, 0.5f, 0.01f, "falloff at half distance");

    // Higher falloff power: steeper curve.
    f = fm::ChromaticAberrationRenderer::computeRadialFalloff(fm::Vec2(0.3535f, 0.0f), 2.0f);
    CHECK(f < 0.5f, "higher power reduces falloff at mid distance");
}

// ---- Channel offsets ----
static void test_channel_offsets() {
    std::cout << "-- Channel Offsets --\n";
    fm::Vec2 radial = fm::Vec2(0.3f, 0.4f);

    // Red: offset outward.
    fm::Vec2 redOffset = fm::ChromaticAberrationRenderer::computeChannelOffset(0, radial, 0.5f, 0.8f);
    CHECK_APPROX(redOffset.x, 0.3f * 0.5f * 0.8f, 0.001f, "red offset x");
    CHECK_APPROX(redOffset.y, 0.4f * 0.5f * 0.8f, 0.001f, "red offset y");

    // Green: no offset.
    fm::Vec2 greenOffset = fm::ChromaticAberrationRenderer::computeChannelOffset(1, radial, 0.5f, 0.8f);
    CHECK_APPROX(greenOffset.x, 0.0f, 0.001f, "green offset x");
    CHECK_APPROX(greenOffset.y, 0.0f, 0.001f, "green offset y");

    // Blue: offset inward (negative).
    fm::Vec2 blueOffset = fm::ChromaticAberrationRenderer::computeChannelOffset(2, radial, 0.5f, 0.8f);
    CHECK_APPROX(blueOffset.x, -0.3f * 0.5f * 0.8f, 0.001f, "blue offset x");
    CHECK_APPROX(blueOffset.y, -0.4f * 0.5f * 0.8f, 0.001f, "blue offset y");
}

// ---- Directional offsets ----
static void test_directional_offsets() {
    std::cout << "-- Directional Offsets --\n";
    fm::Vec2 red = fm::ChromaticAberrationRenderer::computeDirectionalOffset(0, 0.1f);
    CHECK_APPROX(red.x, 0.1f, 0.001f, "directional red x");
    CHECK_APPROX(red.y, 0.0f, 0.001f, "directional red y");

    fm::Vec2 green = fm::ChromaticAberrationRenderer::computeDirectionalOffset(1, 0.1f);
    CHECK_APPROX(green.x, 0.0f, 0.001f, "directional green x");

    fm::Vec2 blue = fm::ChromaticAberrationRenderer::computeDirectionalOffset(2, 0.1f);
    CHECK_APPROX(blue.x, -0.1f, 0.001f, "directional blue x");
}

// ---- Sample source ----
static void test_sample_source() {
    std::cout << "-- Sample Source --\n";
    fm::ChromaticAberrationInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.sourceBuffer = {fm::Vec3(1,0,0), fm::Vec3(0,1,0), fm::Vec3(0,0,1), fm::Vec3(1,1,0),
                       fm::Vec3(1,0,1), fm::Vec3(0,1,1), fm::Vec3(1,1,1), fm::Vec3(0.5,0.5,0.5),
                       fm::Vec3(0.2,0.3,0.4), fm::Vec3(0.6,0.7,0.8), fm::Vec3(0.1,0.2,0.3), fm::Vec3(0.4,0.5,0.6),
                       fm::Vec3(0.7,0.8,0.9), fm::Vec3(0.9,0.1,0.2), fm::Vec3(0.3,0.4,0.5), fm::Vec3(0.8,0.9,1.0)};

    // At exact pixel (1,1): should be (0,1,1).
    fm::Vec3 c = fm::ChromaticAberrationRenderer::sampleSource(in, 1.0f, 1.0f);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "sample source at (1,1) x");
    CHECK_APPROX(c.y, 1.0f, 0.001f, "sample source at (1,1) y");

    // At (0,0): should be (1,0,0).
    c = fm::ChromaticAberrationRenderer::sampleSource(in, 0.0f, 0.0f);
    CHECK_APPROX(c.x, 1.0f, 0.001f, "sample source at (0,0) x");
}

// ---- Sample source: bilinear ----
static void test_sample_source_bilinear() {
    std::cout << "-- Sample Source Bilinear --\n";
    fm::ChromaticAberrationInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.sourceBuffer = {fm::Vec3(1,0,0), fm::Vec3(0,1,0), fm::Vec3(0,0,1), fm::Vec3(1,1,0),
                       fm::Vec3(1,0,1), fm::Vec3(0,1,1), fm::Vec3(1,1,1), fm::Vec3(0.5,0.5,0.5),
                       fm::Vec3(0.2,0.3,0.4), fm::Vec3(0.6,0.7,0.8), fm::Vec3(0.1,0.2,0.3), fm::Vec3(0.4,0.5,0.6),
                       fm::Vec3(0.7,0.8,0.9), fm::Vec3(0.9,0.1,0.2), fm::Vec3(0.3,0.4,0.5), fm::Vec3(0.8,0.9,1.0)};

    // At (1.5, 1.5): bilinear interpolation.
    // c00 = buffer[1*4+1] = (0,1,1), c10 = buffer[1*4+2] = (1,1,1)
    // c01 = buffer[2*4+1] = (0.6,0.7,0.8), c11 = buffer[2*4+2] = (0.1,0.2,0.3)
    // x: c0 = 0*0.5 + 1*0.5 = 0.5, c1 = 0.6*0.5 + 0.1*0.5 = 0.35, result = 0.425
    fm::Vec3 c = fm::ChromaticAberrationRenderer::sampleSource(in, 1.5f, 1.5f);
    CHECK_APPROX(c.x, 0.425f, 0.001f, "bilinear sample source x");
}

// ---- Sample source: bounds ----
static void test_sample_source_bounds() {
    std::cout << "-- Sample Source Bounds --\n";
    fm::ChromaticAberrationInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.sourceBuffer.resize(16);
    for (int i = 0; i < 16; ++i) {
        in.sourceBuffer[i] = fm::Vec3(i / 16.0f, 0, 0);
    }

    fm::Vec3 c = fm::ChromaticAberrationRenderer::sampleSource(in, -1.0f, 0.0f);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "out of bounds clamped to left edge");

    c = fm::ChromaticAberrationRenderer::sampleSource(in, 10.0f, 0.0f);
    CHECK_APPROX(c.x, 0.1875f, 0.001f, "out of bounds clamped to right edge");
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    std::cout << "-- computePixel Disabled --\n";
    fm::ChromaticAberrationConfig cfg;
    cfg.enabled = false;
    cfg.amount = 0.5f;
    fm::ChromaticAberrationRenderer renderer(cfg);

    fm::ChromaticAberrationInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.sourceBuffer.resize(16, fm::Vec3(1, 1, 1));

    fm::ChromaticAberrationResult result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "disabled color preserved");
    CHECK_APPROX(result.color.y, 0.4f, 0.001f, "disabled color preserved y");
}

// ---- computePixel: zero amount ----
static void test_compute_pixel_zero_amount() {
    std::cout << "-- computePixel Zero Amount --\n";
    fm::ChromaticAberrationRenderer renderer;  // amount = 0.0

    fm::ChromaticAberrationInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.sourceBuffer.resize(16, fm::Vec3(1, 1, 1));

    fm::ChromaticAberrationResult result = renderer.computePixel(in);
    CHECK(result.valid, "zero amount valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "zero amount color preserved");
}

// ---- computePixel: radial aberration ----
static void test_compute_pixel_radial() {
    std::cout << "-- computePixel Radial --\n";
    fm::ChromaticAberrationConfig cfg;
    cfg.amount = 0.1f;
    cfg.method = fm::ChromaticAberrationMethod::Radial;
    cfg.radialFalloff = 1.0f;
    fm::ChromaticAberrationRenderer renderer(cfg);

    // Create a 4x4 gradient buffer (x/3, y/3, 0.5).
    fm::ChromaticAberrationInput in;
    in.screenX = 3.0f;
    in.screenY = 3.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.color = fm::Vec3(3.0f / 3.0f, 3.0f / 3.0f, 0.5f);
    in.sourceBuffer.resize(16);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            in.sourceBuffer[y * 4 + x] = fm::Vec3(x / 3.0f, y / 3.0f, 0.5f);
        }
    }

    fm::ChromaticAberrationResult result = renderer.computePixel(in);
    CHECK(result.valid, "radial valid");

    // At (3,3): normalized = (0.75, 0.75), center = (0.5, 0.5).
    // radialDist = (0.25, 0.25), dist = sqrt(0.0625 + 0.0625) = 0.3536.
    // falloff = pow(0.3536/0.707, 1) = 0.5.
    // offsetScale = 0.1 * 0.5 = 0.05.
    // red offset = (0.25*0.05, 0.25*0.05) = (0.0125, 0.0125) in normalized.
    // in pixels: (0.0125*4, 0.0125*4) = (0.05, 0.05).
    // red sample at (3.05, 3.05) -> bilinear between (3,3) and edge.
    // green = original color.
    // blue offset = (-0.05, -0.05), blue sample at (2.95, 2.95).
    CHECK(result.falloff > 0.0f, "radial has non-zero falloff");
    CHECK(result.color.y == in.color.y || std::fabs(result.color.y - in.color.y) < 0.001f,
          "radial green preserved (no offset)");
}

// ---- computePixel: directional ----
static void test_compute_pixel_directional() {
    std::cout << "-- computePixel Directional --\n";
    fm::ChromaticAberrationConfig cfg;
    cfg.amount = 0.1f;
    cfg.method = fm::ChromaticAberrationMethod::Directional;
    fm::ChromaticAberrationRenderer renderer(cfg);

    // 4x4 buffer with distinct colors per column.
    fm::ChromaticAberrationInput in;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.sourceBuffer.resize(16);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            in.sourceBuffer[y * 4 + x] = fm::Vec3(x / 3.0f, y / 3.0f, 0.5f);
        }
    }

    fm::ChromaticAberrationResult result = renderer.computePixel(in);
    CHECK(result.valid, "directional valid");

    // Directional: red shifted right by 0.1*4=0.4 pixels, blue shifted left by 0.4 pixels.
    // red sample at (2.4, 2) -> interpolates between x=2 (2/3) and x=3 (1.0).
    // green = original.
    // blue sample at (1.6, 2) -> interpolates between x=1 (1/3) and x=2 (2/3).
    CHECK(result.color.x != result.color.z, "directional red and blue differ");
    // Green samples source at (2,2) = 2/3 = 0.667 (not the input color 0.5).
    CHECK_APPROX(result.color.y, 0.667f, 0.01f, "directional green = source buffer value");
}

// ---- computePixel: center at corner ----
static void test_compute_pixel_corner_center() {
    std::cout << "-- computePixel Corner Center --\n";
    fm::ChromaticAberrationConfig cfg;
    cfg.amount = 0.2f;
    cfg.method = fm::ChromaticAberrationMethod::RadialFalloff;
    cfg.centerX = 0.0f;
    cfg.centerY = 0.0f;
    fm::ChromaticAberrationRenderer renderer(cfg);

    fm::ChromaticAberrationInput in;
    in.screenX = 3.0f;
    in.screenY = 3.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.color = fm::Vec3(0.75f, 0.75f, 0.5f);
    in.sourceBuffer.resize(16);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            in.sourceBuffer[y * 4 + x] = fm::Vec3(x / 3.0f, y / 3.0f, 0.5f);
        }
    }

    fm::ChromaticAberrationResult result = renderer.computePixel(in);
    CHECK(result.valid, "corner center valid");
    // At (3,3) with center (0,0): normalized = (0.75, 0.75), radialDist = (0.75, 0.75).
    // falloff should be high (close to 1).
    CHECK(result.falloff > 0.9f, "corner center high falloff");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::ChromaticAberrationConfig cfg;
    cfg.amount = 0.1f;
    cfg.method = fm::ChromaticAberrationMethod::RadialFalloff;
    fm::ChromaticAberrationRenderer renderer(cfg);

    const int w = 4, h = 4;
    std::vector<fm::ChromaticAberrationInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(x / 3.0f, y / 3.0f, 0.5f);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].textureWidth = w;
            inputs[y * w + x].textureHeight = h;
            inputs[y * w + x].sourceBuffer.resize(w * h);
            for (int dy = 0; dy < h; ++dy) {
                for (int dx = 0; dx < w; ++dx) {
                    inputs[y * w + x].sourceBuffer[dy * w + dx] =
                        fm::Vec3(dx / 3.0f, dy / 3.0f, 0.5f);
                }
            }
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 16, "applyToBuffer size");

    // All values in [0, 1].
    bool inRange = true;
    for (int i = 0; i < 16; ++i) {
        if (outColors[i].x < 0.0f || outColors[i].x > 1.0f ||
            outColors[i].y < 0.0f || outColors[i].y > 1.0f ||
            outColors[i].z < 0.0f || outColors[i].z > 1.0f) {
            inRange = false;
            break;
        }
    }
    CHECK(inRange, "buffer all values in range");

    // Center pixel should be unchanged (zero falloff at center).
    // 4x4 buffer: center is at (2,2) = index 10 (normalized = 0.5, 0.5).
    int idx_center = 2 * w + 2;
    bool centerUnchanged = std::fabs(outColors[idx_center].x - inputs[idx_center].color.x) < 0.001f;
    CHECK(centerUnchanged, "buffer center pixel unchanged");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2;
    renderer.applyToBuffer(inputs, out2);
    bool passthrough = true;
    for (int i = 0; i < 16; ++i) {
        if (std::fabs(out2[i].x - inputs[i].color.x) > 0.001f ||
            std::fabs(out2[i].y - inputs[i].color.y) > 0.001f ||
            std::fabs(out2[i].z - inputs[i].color.z) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "disabled buffer passthrough");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::ChromaticAberrationRenderer renderer;

    CHECK_APPROX(renderer.amount(), 0.0f, 0.001f, "default amount");
    CHECK_APPROX(renderer.centerX(), 0.5f, 0.001f, "default centerX");
    CHECK_APPROX(renderer.centerY(), 0.5f, 0.001f, "default centerY");
    CHECK_APPROX(renderer.radialFalloff(), 1.0f, 0.001f, "default radialFalloff");
    CHECK(renderer.method() == fm::ChromaticAberrationMethod::RadialFalloff, "default method");
    CHECK(renderer.isEnabled(), "default enabled");

    renderer.setAmount(0.5f);
    CHECK_APPROX(renderer.amount(), 0.5f, 0.001f, "set amount");
    renderer.setAmount(2.0f);
    CHECK_APPROX(renderer.amount(), 1.0f, 0.001f, "set amount clamped");

    renderer.setCenter(0.3f, 0.7f);
    CHECK_APPROX(renderer.centerX(), 0.3f, 0.001f, "set center x");
    CHECK_APPROX(renderer.centerY(), 0.7f, 0.001f, "set center y");
    renderer.setCenterX(1.5f);
    CHECK_APPROX(renderer.centerX(), 1.0f, 0.001f, "set center x clamped");

    renderer.setRadialFalloff(2.0f);
    CHECK_APPROX(renderer.radialFalloff(), 2.0f, 0.001f, "set radialFalloff");
    renderer.setRadialFalloff(10.0f);
    CHECK_APPROX(renderer.radialFalloff(), 4.0f, 0.001f, "set radialFalloff clamped");

    renderer.setMethod(fm::ChromaticAberrationMethod::Radial);
    CHECK(renderer.method() == fm::ChromaticAberrationMethod::Radial, "set method Radial");
    renderer.setMethod(fm::ChromaticAberrationMethod::Directional);
    CHECK(renderer.method() == fm::ChromaticAberrationMethod::Directional, "set method Directional");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "setEnabled false");
    renderer.setEnabled(true);
    CHECK(renderer.isEnabled(), "setEnabled true");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::ChromaticAberrationConfig cfg;
    cfg.enabled = true;
    cfg.amount = 0.15f;
    cfg.method = fm::ChromaticAberrationMethod::RadialFalloff;
    cfg.radialFalloff = 1.0f;
    fm::ChromaticAberrationRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::ChromaticAberrationInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(
                x / 7.0f,
                y / 7.0f,
                0.5f);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].textureWidth = w;
            inputs[y * w + x].textureHeight = h;
            inputs[y * w + x].sourceBuffer.resize(w * h);
            for (int dy = 0; dy < h; ++dy) {
                for (int dx = 0; dx < w; ++dx) {
                    inputs[y * w + x].sourceBuffer[dy * w + dx] =
                        fm::Vec3(dx / 7.0f, dy / 7.0f, 0.5f);
                }
            }
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 64, "full pipeline size");

    // All values in [0, 1].
    bool inRange = true;
    for (int i = 0; i < 64; ++i) {
        if (outColors[i].x < 0.0f || outColors[i].x > 1.0f ||
            outColors[i].y < 0.0f || outColors[i].y > 1.0f ||
            outColors[i].z < 0.0f || outColors[i].z > 1.0f) {
            inRange = false;
            break;
        }
    }
    CHECK(inRange, "full pipeline all values in range");

    // Center pixel should be unchanged (zero falloff at center).
    // 8x8 buffer: center is at (4,4) = index 36 (normalized = 0.5, 0.5).
    int idx_center = 4 * w + 4;
    bool centerUnchanged = std::fabs(outColors[idx_center].x - inputs[idx_center].color.x) < 0.001f;
    CHECK(centerUnchanged, "full pipeline center unchanged");

    // Edge pixels should have aberration (red and blue differ from each other).
    int idx_corner = 0;
    bool edgeAberration = std::fabs(outColors[idx_corner].x - outColors[idx_corner].z) > 0.001f;
    CHECK(edgeAberration, "full pipeline edge has aberration");

    // Falloff should increase toward edges.
    int idx_edge = 0;
    int idx_center2 = 4 * w + 4;
    fm::ChromaticAberrationResult edgeRes = renderer.computePixel(inputs[idx_edge]);
    fm::ChromaticAberrationResult centerRes = renderer.computePixel(inputs[idx_center2]);
    CHECK(edgeRes.falloff > centerRes.falloff, "full pipeline falloff increases toward edges");

    // Disabled pipeline: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2;
    renderer.applyToBuffer(inputs, out2);
    bool passthrough = true;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(out2[i].x - inputs[i].color.x) > 0.001f ||
            std::fabs(out2[i].y - inputs[i].color.y) > 0.001f ||
            std::fabs(out2[i].z - inputs[i].color.z) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "full pipeline disabled passthrough");
}

int main() {
    std::cout << "=== Chromatic Aberration System Tests (Step 29r) ===\n\n";
    test_config();
    test_clamp();
    test_to_normalized();
    test_radial_distance();
    test_radial_falloff();
    test_channel_offsets();
    test_directional_offsets();
    test_sample_source();
    test_sample_source_bilinear();
    test_sample_source_bounds();
    test_compute_pixel_disabled();
    test_compute_pixel_zero_amount();
    test_compute_pixel_radial();
    test_compute_pixel_directional();
    test_compute_pixel_corner_center();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
