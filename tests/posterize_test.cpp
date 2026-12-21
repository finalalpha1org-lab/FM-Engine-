// ============================================================================
// FM Engine — Posterize System Tests (Step 29o)
// ============================================================================
#include "rendering/Posterize.h"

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
    fm::PosterizeConfig cfg;
    CHECK(cfg.redLevels == 5, "default red levels");
    CHECK(cfg.greenLevels == 5, "default green levels");
    CHECK(cfg.blueLevels == 5, "default blue levels");
    CHECK(cfg.method == fm::PosterizeMethod::Nearest, "default method");
    CHECK_APPROX(cfg.ditherStrength, 0.5f, 0.001f, "default dither strength");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Clamp levels ----
static void test_clamp_levels() {
    std::cout << "-- Clamp Levels --\n";
    CHECK(fm::PosterizeRenderer::clampLevels(1) == 2, "clamp below min");
    CHECK(fm::PosterizeRenderer::clampLevels(0) == 2, "clamp zero");
    CHECK(fm::PosterizeRenderer::clampLevels(-5) == 2, "clamp negative");
    CHECK(fm::PosterizeRenderer::clampLevels(2) == 2, "clamp at min");
    CHECK(fm::PosterizeRenderer::clampLevels(5) == 5, "clamp normal");
    CHECK(fm::PosterizeRenderer::clampLevels(1024) == 1024, "clamp at max");
    CHECK(fm::PosterizeRenderer::clampLevels(1025) == 1024, "clamp above max");
    CHECK(fm::PosterizeRenderer::clampLevels(99999) == 1024, "clamp way above max");
}

// ---- Quantize nearest ----
static void test_quantize_nearest() {
    std::cout << "-- Quantize Nearest --\n";
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.0f, 2), 0.0f, 0.001f, "nearest 0 with 2 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(1.0f, 2), 1.0f, 0.001f, "nearest 1 with 2 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.5f, 2), 0.5f, 0.001f, "nearest 0.5 with 2 levels");

    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.1f, 4), 0.0f, 0.001f, "nearest 0.1 with 4 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.3f, 4), 0.25f, 0.001f, "nearest 0.3 with 4 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.5f, 4), 0.5f, 0.001f, "nearest 0.5 with 4 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.7f, 4), 0.75f, 0.001f, "nearest 0.7 with 4 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.9f, 4), 1.0f, 0.001f, "nearest 0.9 with 4 levels");

    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.1f, 5), 0.2f, 0.001f, "nearest 0.1 with 5 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.3f, 5), 0.4f, 0.001f, "nearest 0.3 with 5 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.5f, 5), 0.6f, 0.001f, "nearest 0.5 with 5 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.7f, 5), 0.8f, 0.001f, "nearest 0.7 with 5 levels");

    CHECK_APPROX(fm::PosterizeRenderer::quantizeNearest(0.5f, 1), 0.5f, 0.001f, "nearest with clamped levels");
}

// ---- Quantize floor ----
static void test_quantize_floor() {
    std::cout << "-- Quantize Floor --\n";
    CHECK_APPROX(fm::PosterizeRenderer::quantizeFloor(0.1f, 4), 0.0f, 0.001f, "floor 0.1 with 4 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeFloor(0.3f, 4), 0.25f, 0.001f, "floor 0.3 with 4 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeFloor(0.5f, 4), 0.5f, 0.001f, "floor 0.5 with 4 levels");

    CHECK_APPROX(fm::PosterizeRenderer::quantizeFloor(0.1f, 2), 0.0f, 0.001f, "floor 0.1 with 2 levels");
    CHECK_APPROX(fm::PosterizeRenderer::quantizeFloor(0.6f, 2), 0.5f, 0.001f, "floor 0.6 with 2 levels");
}

// ---- Bayer dither ----
static void test_bayer_dither() {
    std::cout << "-- Bayer Dither --\n";
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            float d = fm::PosterizeRenderer::bayerDither(x, y);
            CHECK(d >= 0.0f && d < 1.0f, "bayer dither in range");
        }
    }
    float d0 = fm::PosterizeRenderer::bayerDither(0, 0);
    float d4 = fm::PosterizeRenderer::bayerDither(4, 0);
    CHECK_APPROX(d0, d4, 0.001f, "bayer dither repeats horizontally");

    float d0y = fm::PosterizeRenderer::bayerDither(0, 0);
    float d0y4 = fm::PosterizeRenderer::bayerDither(0, 4);
    CHECK_APPROX(d0y, d0y4, 0.001f, "bayer dither repeats vertically");

    float d_center = fm::PosterizeRenderer::bayerDither(1, 1);
    float d_corner = fm::PosterizeRenderer::bayerDither(0, 0);
    CHECK(d_center != d_corner, "bayer dither center differs from corner");
}

// ---- Quantize dither ----
static void test_quantize_dither() {
    std::cout << "-- Quantize Dither --\n";
    CHECK_APPROX(fm::PosterizeRenderer::quantizeDither(0.5f, 4, 0.0f, 0, 0),
                 fm::PosterizeRenderer::quantizeNearest(0.5f, 4),
                 0.001f, "dither 0 matches nearest");

    float q = fm::PosterizeRenderer::quantizeDither(0.5f, 4, 1.0f, 0, 0);
    CHECK(q >= 0.0f && q <= 1.0f, "dither result in range");

    bool valid_level = false;
    for (int i = 0; i <= 4; ++i) {
        float level = i / 4.0f;
        if (std::fabs(q - level) < 0.001f) {
            valid_level = true;
            break;
        }
    }
    CHECK(valid_level, "dither result is valid level");
}

// ---- Clamp01 ----
static void test_clamp01() {
    std::cout << "-- Clamp 0-1 --\n";
    CHECK_APPROX(fm::PosterizeRenderer::clamp01(0.0f), 0.0f, 0.001f, "clamp01 0");
    CHECK_APPROX(fm::PosterizeRenderer::clamp01(0.5f), 0.5f, 0.001f, "clamp01 0.5");
    CHECK_APPROX(fm::PosterizeRenderer::clamp01(1.0f), 1.0f, 0.001f, "clamp01 1");
    CHECK_APPROX(fm::PosterizeRenderer::clamp01(-0.5f), 0.0f, 0.001f, "clamp01 negative");
    CHECK_APPROX(fm::PosterizeRenderer::clamp01(1.5f), 1.0f, 0.001f, "clamp01 > 1");
}

// ---- computePixel: default (5 levels) ----
static void test_compute_pixel_default() {
    std::cout << "-- computePixel Default --\n";
    fm::PosterizeRenderer renderer;

    fm::PosterizeInput in;
    in.color = fm::Vec3(0.8f, 0.3f, 0.6f);

    fm::PosterizeResult result = renderer.computePixel(in);
    CHECK(result.valid, "default valid");
    CHECK_APPROX(result.originalColor.x, 0.8f, 0.001f, "default original red");

    CHECK_APPROX(result.redQuantized, 0.8f, 0.001f, "default red quantized");
    CHECK_APPROX(result.greenQuantized, 0.4f, 0.001f, "default green quantized");
    CHECK_APPROX(result.blueQuantized, 0.6f, 0.001f, "default blue quantized");

    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "default color red");
    CHECK_APPROX(result.color.y, 0.4f, 0.001f, "default color green");
    CHECK_APPROX(result.color.z, 0.6f, 0.001f, "default color blue");

    CHECK(result.redLevel == 4, "default red level");
    CHECK(result.greenLevel == 2, "default green level");
    CHECK(result.blueLevel == 3, "default blue level");

    CHECK_APPROX(result.redError, 0.0f, 0.001f, "default red error");
    CHECK_APPROX(result.greenError, -0.1f, 0.001f, "default green error (0.3-0.4)");
    CHECK_APPROX(result.blueError, 0.0f, 0.001f, "default blue error");
}

// ---- computePixel: 2 levels ----
static void test_compute_pixel_2levels() {
    std::cout << "-- computePixel 2 Levels --\n";
    fm::PosterizeConfig cfg;
    cfg.redLevels = 2;
    cfg.greenLevels = 2;
    cfg.blueLevels = 2;
    fm::PosterizeRenderer renderer(cfg);

    fm::PosterizeInput in;
    in.color = fm::Vec3(0.3f, 0.7f, 0.1f);

    fm::PosterizeResult result = renderer.computePixel(in);
    CHECK(result.valid, "2 levels valid");
    CHECK_APPROX(result.redQuantized, 0.5f, 0.001f, "2 levels red");
    CHECK_APPROX(result.greenQuantized, 0.5f, 0.001f, "2 levels green");
    CHECK_APPROX(result.blueQuantized, 0.0f, 0.001f, "2 levels blue");
}

// ---- computePixel: per-channel different levels ----
static void test_compute_pixel_per_channel() {
    std::cout << "-- computePixel Per-Channel --\n";
    fm::PosterizeConfig cfg;
    cfg.redLevels = 4;
    cfg.greenLevels = 8;
    cfg.blueLevels = 16;
    fm::PosterizeRenderer renderer(cfg);

    fm::PosterizeInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);

    fm::PosterizeResult result = renderer.computePixel(in);
    CHECK(result.valid, "per-channel valid");
    CHECK_APPROX(result.redQuantized, 0.5f, 0.001f, "per-channel red");
    CHECK_APPROX(result.greenQuantized, 0.5f, 0.001f, "per-channel green");
    CHECK_APPROX(result.blueQuantized, 0.5f, 0.001f, "per-channel blue");
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    std::cout << "-- computePixel Disabled --\n";
    fm::PosterizeConfig cfg;
    cfg.redLevels = 2;
    cfg.enabled = false;
    fm::PosterizeRenderer renderer(cfg);

    fm::PosterizeInput in;
    in.color = fm::Vec3(0.3f, 0.7f, 0.1f);

    fm::PosterizeResult result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.3f, 0.001f, "disabled red preserved");
    CHECK_APPROX(result.color.y, 0.7f, 0.001f, "disabled green preserved");
    CHECK_APPROX(result.color.z, 0.1f, 0.001f, "disabled blue preserved");
}

// ---- computePixel: dither method ----
static void test_compute_pixel_dither() {
    std::cout << "-- computePixel Dither --\n";
    fm::PosterizeConfig cfg;
    cfg.redLevels = 4;
    cfg.greenLevels = 4;
    cfg.blueLevels = 4;
    cfg.method = fm::PosterizeMethod::Dither;
    cfg.ditherStrength = 0.5f;
    fm::PosterizeRenderer renderer(cfg);

    fm::PosterizeInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.screenX = 2.0f;
    in.screenY = 3.0f;

    fm::PosterizeResult result = renderer.computePixel(in);
    CHECK(result.valid, "dither valid");
    bool valid_level = true;
    if (!(std::fabs(result.redQuantized - 0.0f) < 0.001f ||
          std::fabs(result.redQuantized - 0.25f) < 0.001f ||
          std::fabs(result.redQuantized - 0.5f) < 0.001f ||
          std::fabs(result.redQuantized - 0.75f) < 0.001f ||
          std::fabs(result.redQuantized - 1.0f) < 0.001f)) {
        valid_level = false;
    }
    CHECK(valid_level, "dither red is valid level");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::PosterizeConfig cfg;
    cfg.redLevels = 4;
    cfg.greenLevels = 4;
    cfg.blueLevels = 4;
    fm::PosterizeRenderer renderer(cfg);

    std::vector<fm::PosterizeInput> inputs(4);
    inputs[0].color = fm::Vec3(0.0f, 0.0f, 0.0f);
    inputs[1].color = fm::Vec3(0.5f, 0.5f, 0.5f);
    inputs[2].color = fm::Vec3(1.0f, 1.0f, 1.0f);
    inputs[3].color = fm::Vec3(0.25f, 0.75f, 0.1f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 4, "applyToBuffer size");

    CHECK_APPROX(outColors[0].x, 0.0f, 0.001f, "buffer black red");
    CHECK_APPROX(outColors[0].y, 0.0f, 0.001f, "buffer black green");
    CHECK_APPROX(outColors[1].x, 0.5f, 0.001f, "buffer mid red");
    CHECK_APPROX(outColors[2].x, 1.0f, 0.001f, "buffer white red");
    CHECK_APPROX(outColors[3].x, 0.25f, 0.001f, "buffer 0.25 red");
    CHECK_APPROX(outColors[3].y, 0.75f, 0.001f, "buffer 0.75 green");
    CHECK_APPROX(outColors[3].z, 0.0f, 0.001f, "buffer 0.1 blue");

    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2;
    renderer.applyToBuffer(inputs, out2);
    for (int i = 0; i < 4; ++i) {
        CHECK_APPROX(out2[i].x, inputs[i].color.x, 0.001f, "disabled buffer passthrough");
    }
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::PosterizeRenderer renderer;

    CHECK(renderer.redLevels() == 5, "default redLevels");
    CHECK(renderer.greenLevels() == 5, "default greenLevels");
    CHECK(renderer.blueLevels() == 5, "default blueLevels");
    CHECK(renderer.method() == fm::PosterizeMethod::Nearest, "default method");
    CHECK_APPROX(renderer.ditherStrength(), 0.5f, 0.001f, "default ditherStrength");
    CHECK(renderer.isEnabled(), "default enabled");

    renderer.setRedLevels(4);
    renderer.setGreenLevels(8);
    renderer.setBlueLevels(16);
    CHECK(renderer.redLevels() == 4, "set redLevels");
    CHECK(renderer.greenLevels() == 8, "set greenLevels");
    CHECK(renderer.blueLevels() == 16, "set blueLevels");

    renderer.setRedLevels(0);
    CHECK(renderer.redLevels() == 2, "set redLevels clamped to min");
    renderer.setRedLevels(99999);
    CHECK(renderer.redLevels() == 1024, "set redLevels clamped to max");

    renderer.setMethod(fm::PosterizeMethod::Floor);
    CHECK(renderer.method() == fm::PosterizeMethod::Floor, "set method Floor");
    renderer.setMethod(fm::PosterizeMethod::Dither);
    CHECK(renderer.method() == fm::PosterizeMethod::Dither, "set method Dither");

    renderer.setDitherStrength(0.0f);
    CHECK_APPROX(renderer.ditherStrength(), 0.0f, 0.001f, "set ditherStrength 0");
    renderer.setDitherStrength(1.0f);
    CHECK_APPROX(renderer.ditherStrength(), 1.0f, 0.001f, "set ditherStrength 1");
    renderer.setDitherStrength(-0.5f);
    CHECK_APPROX(renderer.ditherStrength(), 0.0f, 0.001f, "set ditherStrength clamped to 0");
    renderer.setDitherStrength(2.0f);
    CHECK_APPROX(renderer.ditherStrength(), 1.0f, 0.001f, "set ditherStrength clamped to 1");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "setEnabled false");
    renderer.setEnabled(true);
    CHECK(renderer.isEnabled(), "setEnabled true");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::PosterizeConfig cfg;
    cfg.redLevels = 4;
    cfg.greenLevels = 4;
    cfg.blueLevels = 4;
    fm::PosterizeRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::PosterizeInput> inputs(w * h);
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

    bool allValidLevels = true;
    for (int i = 0; i < 64; ++i) {
        float channels[3] = {outColors[i].x, outColors[i].y, outColors[i].z};
        for (int c = 0; c < 3; ++c) {
            bool isLevel = false;
            for (int l = 0; l <= 4; ++l) {
                if (std::fabs(channels[c] - l / 4.0f) < 0.001f) {
                    isLevel = true;
                    break;
                }
            }
            if (!isLevel) {
                allValidLevels = false;
                break;
            }
        }
        if (!allValidLevels) break;
    }
    CHECK(allValidLevels, "full pipeline all values are valid levels");

    bool changed = false;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.001f ||
            std::fabs(outColors[i].y - inputs[i].color.y) > 0.001f ||
            std::fabs(outColors[i].z - inputs[i].color.z) > 0.001f) {
            changed = true;
            break;
        }
    }
    CHECK(changed, "full pipeline colors changed");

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
    std::cout << "=== Posterize System Tests (Step 29o) ===\n\n";
    test_config();
    test_clamp_levels();
    test_quantize_nearest();
    test_quantize_floor();
    test_bayer_dither();
    test_quantize_dither();
    test_clamp01();
    test_compute_pixel_default();
    test_compute_pixel_2levels();
    test_compute_pixel_per_channel();
    test_compute_pixel_disabled();
    test_compute_pixel_dither();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
