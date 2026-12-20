// ============================================================================
// FM Engine — Dithering System Tests (Step 29s)
// ============================================================================
#include "rendering/Dithering.h"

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
    fm::DitheringConfig cfg;
    CHECK(cfg.method == fm::DitheringMethod::Bayer4, "default method");
    CHECK_APPROX(cfg.strength, 1.0f, 0.001f, "default strength");
    CHECK(cfg.seed == 42, "default seed");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Clamp helpers ----
static void test_clamp() {
    std::cout << "-- Clamp --\n";
    CHECK_APPROX(fm::DitheringRenderer::clampStrength(-0.5f), 0.0f, 0.001f, "strength below 0");
    CHECK_APPROX(fm::DitheringRenderer::clampStrength(0.5f), 0.5f, 0.001f, "strength normal");
    CHECK_APPROX(fm::DitheringRenderer::clampStrength(1.5f), 1.0f, 0.001f, "strength above 1");

    CHECK_APPROX(fm::DitheringRenderer::clampChannel(0.0f), 0.0f, 0.001f, "clamp channel 0");
    CHECK_APPROX(fm::DitheringRenderer::clampChannel(0.5f), 0.5f, 0.001f, "clamp channel 0.5");
    CHECK_APPROX(fm::DitheringRenderer::clampChannel(1.0f), 1.0f, 0.001f, "clamp channel 1");
    CHECK_APPROX(fm::DitheringRenderer::clampChannel(-0.5f), 0.0f, 0.001f, "clamp channel negative");
    CHECK_APPROX(fm::DitheringRenderer::clampChannel(1.5f), 1.0f, 0.001f, "clamp channel > 1");
}

// ---- Bayer 4x4 ----
static void test_bayer4() {
    std::cout << "-- Bayer 4x4 --\n";
    // All values should be in [0, 1].
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            float b = fm::DitheringRenderer::bayer4(x, y);
            CHECK(b >= 0.0f && b <= 1.0f, "bayer4 in range");
        }
    }

    // Pattern should repeat every 4x4.
    float b00 = fm::DitheringRenderer::bayer4(0, 0);
    float b40 = fm::DitheringRenderer::bayer4(4, 0);
    CHECK_APPROX(b00, b40, 0.001f, "bayer4 repeats horizontally");

    float b00y = fm::DitheringRenderer::bayer4(0, 0);
    float b04 = fm::DitheringRenderer::bayer4(0, 4);
    CHECK_APPROX(b00y, b04, 0.001f, "bayer4 repeats vertically");

    // Specific values: (0,0) = 0/16 = 0, (1,0) = 8/16 = 0.5.
    CHECK_APPROX(fm::DitheringRenderer::bayer4(0, 0), 0.0f, 0.001f, "bayer4 at (0,0)");
    CHECK_APPROX(fm::DitheringRenderer::bayer4(1, 0), 0.5f, 0.001f, "bayer4 at (1,0)");
    CHECK_APPROX(fm::DitheringRenderer::bayer4(3, 3), 5.0f / 16.0f, 0.001f, "bayer4 at (3,3)");

    // Average: sum of 4x4 Bayer values = 120, normalized = 120/16/16 = 0.46875.
    float sum = 0.0f;
    for (int x = 0; x < 4; ++x) {
        for (int y = 0; y < 4; ++y) {
            sum += fm::DitheringRenderer::bayer4(x, y);
        }
    }
    CHECK_APPROX(sum / 16.0f, 0.46875f, 0.001f, "bayer4 average");
}

// ---- Bayer 8x8 ----
static void test_bayer8() {
    std::cout << "-- Bayer 8x8 --\n";
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            float b = fm::DitheringRenderer::bayer8(x, y);
            CHECK(b >= 0.0f && b <= 1.0f, "bayer8 in range");
        }
    }

    // Pattern should repeat every 8x8.
    float b00 = fm::DitheringRenderer::bayer8(0, 0);
    float b80 = fm::DitheringRenderer::bayer8(8, 0);
    CHECK_APPROX(b00, b80, 0.001f, "bayer8 repeats horizontally");

    // (0,0) should be 0.
    CHECK_APPROX(fm::DitheringRenderer::bayer8(0, 0), 0.0f, 0.001f, "bayer8 at (0,0)");

    // Average: sum of 8x8 Bayer values = 2016, normalized = 2016/64/64 = 0.4921875.
    float sum = 0.0f;
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            sum += fm::DitheringRenderer::bayer8(x, y);
        }
    }
    CHECK_APPROX(sum / 64.0f, 0.4921875f, 0.001f, "bayer8 average");
}

// ---- Hash noise ----
static void test_hash_noise() {
    std::cout << "-- Hash Noise --\n";
    // All values in [0, 1].
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            float h = fm::DitheringRenderer::hashNoise(42, x, y);
            CHECK(h >= 0.0f && h <= 1.0f, "hash noise in range");
        }
    }

    // Deterministic: same inputs = same output.
    float h1 = fm::DitheringRenderer::hashNoise(42, 5, 7);
    float h2 = fm::DitheringRenderer::hashNoise(42, 5, 7);
    CHECK_APPROX(h1, h2, 0.00001f, "hash noise deterministic");

    // Different seed = different output (usually).
    float h3 = fm::DitheringRenderer::hashNoise(99, 5, 7);
    CHECK(h1 != h3, "hash noise different seeds differ");

    // Different coordinates = different output (usually).
    float h4 = fm::DitheringRenderer::hashNoise(42, 5, 8);
    CHECK(h1 != h4, "hash noise different coords differ");
}

// ---- Blue noise ----
static void test_blue_noise() {
    std::cout << "-- Blue Noise --\n";
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            float b = fm::DitheringRenderer::blueNoise(x, y, 42);
            CHECK(b >= -0.5f && b <= 0.5f, "blue noise in [-0.5, 0.5]");
        }
    }

    // Deterministic.
    float b1 = fm::DitheringRenderer::blueNoise(3, 4, 42);
    float b2 = fm::DitheringRenderer::blueNoise(3, 4, 42);
    CHECK_APPROX(b1, b2, 0.00001f, "blue noise deterministic");
}

// ---- White noise ----
static void test_white_noise() {
    std::cout << "-- White Noise --\n";
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            float w = fm::DitheringRenderer::whiteNoise(x, y, 42);
            CHECK(w >= -0.5f && w <= 0.5f, "white noise in [-0.5, 0.5]");
        }
    }

    // Deterministic.
    float w1 = fm::DitheringRenderer::whiteNoise(3, 4, 42);
    float w2 = fm::DitheringRenderer::whiteNoise(3, 4, 42);
    CHECK_APPROX(w1, w2, 0.00001f, "white noise deterministic");
}

// ---- Compute dither ----
static void test_compute_dither() {
    std::cout << "-- Compute Dither --\n";
    // Bayer4: value should be in [-0.5, 0.5].
    float d = fm::DitheringRenderer::computeDither(0, 0,
        fm::DitheringMethod::Bayer4, 42);
    CHECK(d >= -0.5f && d <= 0.5f, "Bayer4 dither in range");
    CHECK_APPROX(d, -0.5f, 0.001f, "Bayer4 at (0,0) = -0.5");

    // Bayer8.
    d = fm::DitheringRenderer::computeDither(0, 0,
        fm::DitheringMethod::Bayer8, 42);
    CHECK_APPROX(d, -0.5f, 0.001f, "Bayer8 at (0,0) = -0.5");

    // Blue noise.
    d = fm::DitheringRenderer::computeDither(3, 4,
        fm::DitheringMethod::BlueNoise, 42);
    CHECK(d >= -0.5f && d <= 0.5f, "BlueNoise dither in range");

    // White noise.
    d = fm::DitheringRenderer::computeDither(3, 4,
        fm::DitheringMethod::WhiteNoise, 42);
    CHECK(d >= -0.5f && d <= 0.5f, "WhiteNoise dither in range");
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    std::cout << "-- computePixel Disabled --\n";
    fm::DitheringConfig cfg;
    cfg.enabled = false;
    fm::DitheringRenderer renderer(cfg);

    fm::DitheringInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.screenX = 2.0f;
    in.screenY = 2.0f;

    fm::DitheringResult result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "disabled color preserved");
    CHECK_APPROX(result.ditherValue, 0.0f, 0.001f, "disabled dither 0");
}

// ---- computePixel: zero strength ----
static void test_compute_pixel_zero_strength() {
    std::cout << "-- computePixel Zero Strength --\n";
    fm::DitheringConfig cfg;
    cfg.strength = 0.0f;
    fm::DitheringRenderer renderer(cfg);

    fm::DitheringInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.screenX = 2.0f;
    in.screenY = 2.0f;

    fm::DitheringResult result = renderer.computePixel(in);
    CHECK(result.valid, "zero strength valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "zero strength color preserved");
    CHECK_APPROX(result.ditherValue, 0.0f, 0.001f, "zero strength dither 0");
}

// ---- computePixel: Bayer4 dither ----
static void test_compute_pixel_bayer4() {
    std::cout << "-- computePixel Bayer4 --\n";
    fm::DitheringConfig cfg;
    cfg.method = fm::DitheringMethod::Bayer4;
    cfg.strength = 1.0f;
    fm::DitheringRenderer renderer(cfg);

    fm::DitheringInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.screenX = 0.0f;
    in.screenY = 0.0f;

    fm::DitheringResult result = renderer.computePixel(in);
    CHECK(result.valid, "bayer4 valid");
    // Bayer4 at (0,0) = 0, centered = -0.5. dither = -0.5 * 1.0 = -0.5.
    CHECK_APPROX(result.ditherValue, -0.5f, 0.001f, "bayer4 dither value at (0,0)");
    // color = 0.5 + (-0.5) = 0.0.
    CHECK_APPROX(result.color.x, 0.0f, 0.001f, "bayer4 color at (0,0)");

    // At (1,0): Bayer4 = 8/16 = 0.5, centered = 0.0. dither = 0.0.
    in.screenX = 1.0f;
    in.screenY = 0.0f;
    result = renderer.computePixel(in);
    CHECK_APPROX(result.ditherValue, 0.0f, 0.001f, "bayer4 dither value at (1,0)");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "bayer4 color at (1,0) unchanged");
}

// ---- computePixel: clamping ----
static void test_compute_pixel_clamping() {
    std::cout << "-- computePixel Clamping --\n";
    fm::DitheringConfig cfg;
    cfg.method = fm::DitheringMethod::Bayer4;
    cfg.strength = 1.0f;
    fm::DitheringRenderer renderer(cfg);

    // Color 1.0 at (0,0): dither = -0.5, color = 1.0 + (-0.5) = 0.5.
    fm::DitheringInput in;
    in.color = fm::Vec3(1.0f, 1.0f, 1.0f);
    in.screenX = 0.0f;
    in.screenY = 0.0f;

    fm::DitheringResult result = renderer.computePixel(in);
    CHECK(result.valid, "clamping valid");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "clamping color from 1.0");

    // Color 0.0 at (1,0): dither = 0.0, color = 0.0.
    in.color = fm::Vec3(0.0f, 0.0f, 0.0f);
    in.screenX = 1.0f;
    in.screenY = 0.0f;
    result = renderer.computePixel(in);
    CHECK_APPROX(result.color.x, 0.0f, 0.001f, "clamping color from 0.0");

    // Color 0.0 at (3,3): Bayer4 = 5/16 = 0.3125, centered = -0.1875.
    // color = 0.0 + (-0.1875) = -0.1875, clamped to 0.0.
    in.color = fm::Vec3(0.0f, 0.0f, 0.0f);
    in.screenX = 3.0f;
    in.screenY = 3.0f;
    result = renderer.computePixel(in);
    CHECK_APPROX(result.color.x, 0.0f, 0.001f, "clamping negative color to 0");
}

// ---- computePixel: blue noise ----
static void test_compute_pixel_blue_noise() {
    std::cout << "-- computePixel Blue Noise --\n";
    fm::DitheringConfig cfg;
    cfg.method = fm::DitheringMethod::BlueNoise;
    cfg.strength = 0.5f;
    cfg.seed = 42;
    fm::DitheringRenderer renderer(cfg);

    fm::DitheringInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.screenX = 3.0f;
    in.screenY = 4.0f;

    fm::DitheringResult result = renderer.computePixel(in);
    CHECK(result.valid, "blue noise valid");
    // dither = blueNoise(3,4,42) * 0.5, in [-0.25, 0.25].
    CHECK(result.ditherValue >= -0.25f && result.ditherValue <= 0.25f,
          "blue noise dither value in range");
    CHECK(result.color.x >= 0.25f && result.color.x <= 0.75f,
          "blue noise color in range");
}

// ---- computePixel: white noise ----
static void test_compute_pixel_white_noise() {
    std::cout << "-- computePixel White Noise --\n";
    fm::DitheringConfig cfg;
    cfg.method = fm::DitheringMethod::WhiteNoise;
    cfg.strength = 0.5f;
    cfg.seed = 123;
    fm::DitheringRenderer renderer(cfg);

    fm::DitheringInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.screenX = 5.0f;
    in.screenY = 6.0f;

    fm::DitheringResult result = renderer.computePixel(in);
    CHECK(result.valid, "white noise valid");
    CHECK(result.ditherValue >= -0.25f && result.ditherValue <= 0.25f,
          "white noise dither value in range");
}

// ---- computePixel: different seeds ----
static void test_compute_pixel_seeds() {
    std::cout << "-- computePixel Seeds --\n";
    fm::DitheringConfig cfg;
    cfg.method = fm::DitheringMethod::WhiteNoise;
    cfg.strength = 1.0f;
    cfg.seed = 1;
    fm::DitheringRenderer renderer1(cfg);

    cfg.seed = 2;
    fm::DitheringRenderer renderer2(cfg);

    fm::DitheringInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.screenX = 7.0f;
    in.screenY = 8.0f;

    fm::DitheringResult r1 = renderer1.computePixel(in);
    fm::DitheringResult r2 = renderer2.computePixel(in);
    CHECK(r1.valid, "seed1 valid");
    CHECK(r2.valid, "seed2 valid");
    // Different seeds should produce different dither values.
    CHECK(r1.ditherValue != r2.ditherValue, "different seeds produce different dither");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::DitheringConfig cfg;
    cfg.method = fm::DitheringMethod::Bayer4;
    cfg.strength = 1.0f;
    fm::DitheringRenderer renderer(cfg);

    const int w = 4, h = 4;
    std::vector<fm::DitheringInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(0.5f, 0.5f, 0.5f);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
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

    // Colors should differ from input (dithering applied).
    bool changed = false;
    for (int i = 0; i < 16; ++i) {
        if (std::fabs(outColors[i].x - 0.5f) > 0.001f) {
            changed = true;
            break;
        }
    }
    CHECK(changed, "buffer colors changed by dithering");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2;
    renderer.applyToBuffer(inputs, out2);
    bool passthrough = true;
    for (int i = 0; i < 16; ++i) {
        if (std::fabs(out2[i].x - 0.5f) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "disabled buffer passthrough");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::DitheringRenderer renderer;

    CHECK(renderer.method() == fm::DitheringMethod::Bayer4, "default method");
    CHECK_APPROX(renderer.strength(), 1.0f, 0.001f, "default strength");
    CHECK(renderer.seed() == 42, "default seed");
    CHECK(renderer.isEnabled(), "default enabled");

    renderer.setMethod(fm::DitheringMethod::Bayer8);
    CHECK(renderer.method() == fm::DitheringMethod::Bayer8, "set method Bayer8");
    renderer.setMethod(fm::DitheringMethod::BlueNoise);
    CHECK(renderer.method() == fm::DitheringMethod::BlueNoise, "set method BlueNoise");
    renderer.setMethod(fm::DitheringMethod::WhiteNoise);
    CHECK(renderer.method() == fm::DitheringMethod::WhiteNoise, "set method WhiteNoise");

    renderer.setStrength(0.5f);
    CHECK_APPROX(renderer.strength(), 0.5f, 0.001f, "set strength");
    renderer.setStrength(2.0f);
    CHECK_APPROX(renderer.strength(), 1.0f, 0.001f, "set strength clamped");
    renderer.setStrength(-0.5f);
    CHECK_APPROX(renderer.strength(), 0.0f, 0.001f, "set strength clamped to 0");

    renderer.setSeed(99);
    CHECK(renderer.seed() == 99, "set seed");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "setEnabled false");
    renderer.setEnabled(true);
    CHECK(renderer.isEnabled(), "setEnabled true");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::DitheringConfig cfg;
    cfg.enabled = true;
    cfg.method = fm::DitheringMethod::Bayer8;
    cfg.strength = 1.0f;
    fm::DitheringRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::DitheringInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(
                x / float(w),
                y / float(h),
                0.5f);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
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

    // Colors should differ from input (dithering applied).
    bool changed = false;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.001f ||
            std::fabs(outColors[i].y - inputs[i].color.y) > 0.001f) {
            changed = true;
            break;
        }
    }
    CHECK(changed, "full pipeline colors changed");

    // Pattern should be deterministic: same input = same output.
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    bool deterministic = true;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors[i].x - outColors2[i].x) > 0.001f ||
            std::fabs(outColors[i].y - outColors2[i].y) > 0.001f ||
            std::fabs(outColors[i].z - outColors2[i].z) > 0.001f) {
            deterministic = false;
            break;
        }
    }
    CHECK(deterministic, "full pipeline deterministic");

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
    std::cout << "=== Dithering System Tests (Step 29s) ===\n\n";
    test_config();
    test_clamp();
    test_bayer4();
    test_bayer8();
    test_hash_noise();
    test_blue_noise();
    test_white_noise();
    test_compute_dither();
    test_compute_pixel_disabled();
    test_compute_pixel_zero_strength();
    test_compute_pixel_bayer4();
    test_compute_pixel_clamping();
    test_compute_pixel_blue_noise();
    test_compute_pixel_white_noise();
    test_compute_pixel_seeds();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
