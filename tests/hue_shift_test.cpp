// ============================================================================
// FM Engine — Hue Shift System Tests (Step 29m)
// ============================================================================
#include "rendering/HueShift.h"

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
    fm::HueShiftConfig cfg;
    CHECK_APPROX(cfg.angle, 0.0f, 0.001f, "default angle");
    CHECK(cfg.space == fm::HueSpace::HSV, "default space");
    CHECK(cfg.wrapHue, "default wrap hue");
    CHECK(cfg.enabled, "default enabled");
}

// ---- RGB to HSV ----
static void test_rgb_to_hsv() {
    std::cout << "-- RGB to HSV --\n";
    // Red: H=0, S=1, V=1.
    fm::Vec3 h = fm::ColorConverter::rgbToHSV(fm::Vec3(1.0f, 0.0f, 0.0f));
    CHECK_APPROX(h.x, 0.0f, 0.001f, "hsv red hue");
    CHECK_APPROX(h.y, 1.0f, 0.001f, "hsv red sat");
    CHECK_APPROX(h.z, 1.0f, 0.001f, "hsv red val");

    // Green: H=0.333, S=1, V=1.
    h = fm::ColorConverter::rgbToHSV(fm::Vec3(0.0f, 1.0f, 0.0f));
    CHECK_APPROX(h.x, 0.3333f, 0.001f, "hsv green hue");
    CHECK_APPROX(h.y, 1.0f, 0.001f, "hsv green sat");
    CHECK_APPROX(h.z, 1.0f, 0.001f, "hsv green val");

    // Blue: H=0.667, S=1, V=1.
    h = fm::ColorConverter::rgbToHSV(fm::Vec3(0.0f, 0.0f, 1.0f));
    CHECK_APPROX(h.x, 0.6667f, 0.001f, "hsv blue hue");
    CHECK_APPROX(h.y, 1.0f, 0.001f, "hsv blue sat");
    CHECK_APPROX(h.z, 1.0f, 0.001f, "hsv blue val");

    // Gray: H=0, S=0, V=0.5.
    h = fm::ColorConverter::rgbToHSV(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_APPROX(h.x, 0.0f, 0.001f, "hsv gray hue");
    CHECK_APPROX(h.y, 0.0f, 0.001f, "hsv gray sat");
    CHECK_APPROX(h.z, 0.5f, 0.001f, "hsv gray val");

    // Black: H=0, S=0, V=0.
    h = fm::ColorConverter::rgbToHSV(fm::Vec3(0.0f, 0.0f, 0.0f));
    CHECK_APPROX(h.x, 0.0f, 0.001f, "hsv black hue");
    CHECK_APPROX(h.y, 0.0f, 0.001f, "hsv black sat");
    CHECK_APPROX(h.z, 0.0f, 0.001f, "hsv black val");
}

// ---- HSV to RGB ----
static void test_hsv_to_rgb() {
    std::cout << "-- HSV to RGB --\n";
    // H=0, S=1, V=1 -> Red.
    fm::Vec3 r = fm::ColorConverter::hsvToRGB(fm::Vec3(0.0f, 1.0f, 1.0f));
    CHECK_APPROX(r.x, 1.0f, 0.001f, "hsv2rgb red x");
    CHECK_APPROX(r.y, 0.0f, 0.001f, "hsv2rgb red y");
    CHECK_APPROX(r.z, 0.0f, 0.001f, "hsv2rgb red z");

    // H=0.333, S=1, V=1 -> Green.
    r = fm::ColorConverter::hsvToRGB(fm::Vec3(0.3333f, 1.0f, 1.0f));
    CHECK_APPROX(r.x, 0.0f, 0.01f, "hsv2rgb green x");
    CHECK_APPROX(r.y, 1.0f, 0.01f, "hsv2rgb green y");
    CHECK_APPROX(r.z, 0.0f, 0.01f, "hsv2rgb green z");

    // H=0.667, S=1, V=1 -> Blue.
    r = fm::ColorConverter::hsvToRGB(fm::Vec3(0.6667f, 1.0f, 1.0f));
    CHECK_APPROX(r.x, 0.0f, 0.01f, "hsv2rgb blue x");
    CHECK_APPROX(r.y, 0.0f, 0.01f, "hsv2rgb blue y");
    CHECK_APPROX(r.z, 1.0f, 0.01f, "hsv2rgb blue z");

    // S=0 -> gray.
    r = fm::ColorConverter::hsvToRGB(fm::Vec3(0.5f, 0.0f, 0.5f));
    CHECK_APPROX(r.x, 0.5f, 0.001f, "hsv2rgb gray x");
    CHECK_APPROX(r.y, 0.5f, 0.001f, "hsv2rgb gray y");
    CHECK_APPROX(r.z, 0.5f, 0.001f, "hsv2rgb gray z");
}

// ---- RGB to HSL ----
static void test_rgb_to_hsl() {
    std::cout << "-- RGB to HSL --\n";
    // Red: H=0, S=1, L=0.5.
    fm::Vec3 h = fm::ColorConverter::rgbToHSL(fm::Vec3(1.0f, 0.0f, 0.0f));
    CHECK_APPROX(h.x, 0.0f, 0.001f, "hsl red hue");
    CHECK_APPROX(h.y, 1.0f, 0.001f, "hsl red sat");
    CHECK_APPROX(h.z, 0.5f, 0.001f, "hsl red light");

    // Gray: H=0, S=0, L=0.5.
    h = fm::ColorConverter::rgbToHSL(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_APPROX(h.x, 0.0f, 0.001f, "hsl gray hue");
    CHECK_APPROX(h.y, 0.0f, 0.001f, "hsl gray sat");
    CHECK_APPROX(h.z, 0.5f, 0.001f, "hsl gray light");
}

// ---- HSL to RGB ----
static void test_hsl_to_rgb() {
    std::cout << "-- HSL to RGB --\n";
    // H=0, S=1, L=0.5 -> Red.
    fm::Vec3 r = fm::ColorConverter::hslToRGB(fm::Vec3(0.0f, 1.0f, 0.5f));
    CHECK_APPROX(r.x, 1.0f, 0.001f, "hsl2rgb red x");
    CHECK_APPROX(r.y, 0.0f, 0.001f, "hsl2rgb red y");
    CHECK_APPROX(r.z, 0.0f, 0.001f, "hsl2rgb red z");

    // H=0.333, S=1, L=0.5 -> Green.
    r = fm::ColorConverter::hslToRGB(fm::Vec3(0.3333f, 1.0f, 0.5f));
    CHECK_APPROX(r.x, 0.0f, 0.01f, "hsl2rgb green x");
    CHECK_APPROX(r.y, 1.0f, 0.01f, "hsl2rgb green y");
    CHECK_APPROX(r.z, 0.0f, 0.01f, "hsl2rgb green z");

    // S=0 -> gray.
    r = fm::ColorConverter::hslToRGB(fm::Vec3(0.5f, 0.0f, 0.5f));
    CHECK_APPROX(r.x, 0.5f, 0.001f, "hsl2rgb gray x");
    CHECK_APPROX(r.y, 0.5f, 0.001f, "hsl2rgb gray y");
    CHECK_APPROX(r.z, 0.5f, 0.001f, "hsl2rgb gray z");
}

// ---- Round trip ----
static void test_round_trip() {
    std::cout << "-- Round Trip --\n";
    // HSV round trip.
    for (float r = 0.0f; r <= 1.0f; r += 0.2f) {
        for (float g = 0.0f; g <= 1.0f; g += 0.2f) {
            for (float b = 0.0f; b <= 1.0f; b += 0.2f) {
                fm::Vec3 rgb(r, g, b);
                fm::Vec3 hsv = fm::ColorConverter::rgbToHSV(rgb);
                fm::Vec3 back = fm::ColorConverter::hsvToRGB(hsv);
                CHECK_APPROX(back.x, r, 0.01f, "hsv round trip x");
                CHECK_APPROX(back.y, g, 0.01f, "hsv round trip y");
                CHECK_APPROX(back.z, b, 0.01f, "hsv round trip z");
            }
        }
    }

    // HSL round trip.
    for (float r = 0.0f; r <= 1.0f; r += 0.2f) {
        for (float g = 0.0f; g <= 1.0f; g += 0.2f) {
            for (float b = 0.0f; b <= 1.0f; b += 0.2f) {
                fm::Vec3 rgb(r, g, b);
                fm::Vec3 hsl = fm::ColorConverter::rgbToHSL(rgb);
                fm::Vec3 back = fm::ColorConverter::hslToRGB(hsl);
                CHECK_APPROX(back.x, r, 0.01f, "hsl round trip x");
                CHECK_APPROX(back.y, g, 0.01f, "hsl round trip y");
                CHECK_APPROX(back.z, b, 0.01f, "hsl round trip z");
            }
        }
    }
}

// ---- Normalize angle ----
static void test_normalize_angle() {
    std::cout << "-- Normalize Angle --\n";
    CHECK_APPROX(fm::HueShiftRenderer::normalizeAngle(0.0f), 0.0f, 0.001f, "angle 0");
    CHECK_APPROX(fm::HueShiftRenderer::normalizeAngle(360.0f), 0.0f, 0.001f, "angle 360");
    CHECK_APPROX(fm::HueShiftRenderer::normalizeAngle(-360.0f), 0.0f, 0.001f, "angle -360");
    CHECK_APPROX(fm::HueShiftRenderer::normalizeAngle(180.0f), 0.5f, 0.001f, "angle 180");
    CHECK_APPROX(fm::HueShiftRenderer::normalizeAngle(-180.0f), 0.5f, 0.001f, "angle -180");
    CHECK_APPROX(fm::HueShiftRenderer::normalizeAngle(90.0f), 0.25f, 0.001f, "angle 90");
    CHECK_APPROX(fm::HueShiftRenderer::normalizeAngle(-90.0f), 0.75f, 0.001f, "angle -90");
}

// ---- Apply hue shift ----
static void test_apply_hue_shift() {
    std::cout << "-- Apply Hue Shift --\n";
    fm::HueShiftConfig cfg;
    cfg.enabled = true;
    cfg.space = fm::HueSpace::HSV;

    // Zero angle: no change.
    cfg.angle = 0.0f;
    fm::Vec3 result = fm::HueShiftRenderer::applyHueShift(
        fm::Vec3(1.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "zero angle red x");
    CHECK_APPROX(result.y, 0.0f, 0.001f, "zero angle red y");
    CHECK_APPROX(result.z, 0.0f, 0.001f, "zero angle red z");

    // 120 degree shift: red -> green.
    cfg.angle = 120.0f;
    result = fm::HueShiftRenderer::applyHueShift(
        fm::Vec3(1.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(result.x, 0.0f, 0.01f, "120deg red -> green x");
    CHECK_APPROX(result.y, 1.0f, 0.01f, "120deg red -> green y");
    CHECK_APPROX(result.z, 0.0f, 0.01f, "120deg red -> green z");

    // 240 degree shift: red -> blue.
    cfg.angle = 240.0f;
    result = fm::HueShiftRenderer::applyHueShift(
        fm::Vec3(1.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(result.x, 0.0f, 0.01f, "240deg red -> blue x");
    CHECK_APPROX(result.y, 0.0f, 0.01f, "240deg red -> blue y");
    CHECK_APPROX(result.z, 1.0f, 0.01f, "240deg red -> blue z");

    // -120 degree shift: red -> blue (same as 240).
    cfg.angle = -120.0f;
    result = fm::HueShiftRenderer::applyHueShift(
        fm::Vec3(1.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(result.z, 1.0f, 0.01f, "-120deg red -> blue z");

    // 360 degree shift: full cycle, back to original.
    cfg.angle = 360.0f;
    result = fm::HueShiftRenderer::applyHueShift(
        fm::Vec3(1.0f, 0.5f, 0.0f), cfg);
    CHECK_APPROX(result.x, 1.0f, 0.01f, "360deg full cycle x");
    CHECK_APPROX(result.y, 0.5f, 0.01f, "360deg full cycle y");

    // Disabled: no change.
    cfg.enabled = false;
    cfg.angle = 120.0f;
    result = fm::HueShiftRenderer::applyHueShift(
        fm::Vec3(1.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "disabled preserved");

    // Gray color: hue shift doesn't change it (S=0).
    cfg.enabled = true;
    cfg.angle = 180.0f;
    result = fm::HueShiftRenderer::applyHueShift(
        fm::Vec3(0.5f, 0.5f, 0.5f), cfg);
    CHECK_APPROX(result.x, 0.5f, 0.01f, "gray hue shift x");
    CHECK_APPROX(result.y, 0.5f, 0.01f, "gray hue shift y");
    CHECK_APPROX(result.z, 0.5f, 0.01f, "gray hue shift z");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::HueShiftConfig cfg;
    cfg.enabled = true;
    cfg.angle = 120.0f;
    cfg.space = fm::HueSpace::HSV;
    fm::HueShiftRenderer renderer(cfg);

    fm::HueShiftInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);

    fm::HueShiftResult result = renderer.computePixel(in);
    CHECK(result.valid, "computePixel valid");
    CHECK_APPROX(result.originalColor.x, 1.0f, 0.001f, "computePixel original preserved");
    CHECK_APPROX(result.hue, 0.0f, 0.001f, "computePixel original hue");
    CHECK_APPROX(result.saturation, 1.0f, 0.001f, "computePixel saturation");
    CHECK_APPROX(result.value, 1.0f, 0.001f, "computePixel value");
    CHECK_APPROX(result.shiftedHue, 0.3333f, 0.001f, "computePixel shifted hue");
    CHECK_APPROX(result.color.y, 1.0f, 0.01f, "computePixel shifted to green y");

    // Disabled: color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "disabled color preserved");
    CHECK_APPROX(result.shiftedHue, 0.0f, 0.001f, "disabled shifted hue");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::HueShiftConfig cfg;
    cfg.enabled = true;
    cfg.angle = 120.0f;
    cfg.space = fm::HueSpace::HSV;
    fm::HueShiftRenderer renderer(cfg);

    std::vector<fm::HueShiftInput> inputs(3);
    inputs[0].color = fm::Vec3(1.0f, 0.0f, 0.0f);
    inputs[1].color = fm::Vec3(0.0f, 1.0f, 0.0f);
    inputs[2].color = fm::Vec3(0.0f, 0.0f, 1.0f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 3, "applyToBuffer output size");

    // Red + 120deg = green.
    CHECK_APPROX(outColors[0].x, 0.0f, 0.01f, "applyToBuffer red -> green x");
    CHECK_APPROX(outColors[0].y, 1.0f, 0.01f, "applyToBuffer red -> green y");

    // Green + 120deg = blue.
    CHECK_APPROX(outColors[1].z, 1.0f, 0.01f, "applyToBuffer green -> blue z");

    // Blue + 120deg = red.
    CHECK_APPROX(outColors[2].x, 1.0f, 0.01f, "applyToBuffer blue -> red x");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    for (int i = 0; i < 3; ++i) {
        CHECK_APPROX(outColors2[i].x, inputs[i].color.x, 0.001f, "disabled preserved");
    }
}

// ---- HSL hue shift ----
static void test_hsl_hue_shift() {
    std::cout << "-- HSL Hue Shift --\n";
    fm::HueShiftConfig cfg;
    cfg.enabled = true;
    cfg.angle = 120.0f;
    cfg.space = fm::HueSpace::HSL;
    fm::HueShiftRenderer renderer(cfg);

    fm::HueShiftInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);

    fm::HueShiftResult result = renderer.computePixel(in);
    CHECK(result.valid, "hsl computePixel valid");
    // Red + 120deg in HSL should also shift to green.
    CHECK_APPROX(result.color.y, 1.0f, 0.01f, "hsl shift red -> green y");
    CHECK_APPROX(result.color.x, 0.0f, 0.01f, "hsl shift red -> green x");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::HueShiftConfig cfg;
    fm::HueShiftRenderer renderer(cfg);

    CHECK_APPROX(renderer.angle(), 0.0f, 0.001f, "default angle getter");
    CHECK(renderer.space() == fm::HueSpace::HSV, "default space getter");
    CHECK(renderer.isEnabled(), "default enabled getter");

    renderer.setAngle(180.0f);
    CHECK_APPROX(renderer.angle(), 180.0f, 0.001f, "set angle");

    renderer.setSpace(fm::HueSpace::HSL);
    CHECK(renderer.space() == fm::HueSpace::HSL, "set space");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "set enabled false");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::HueShiftConfig cfg;
    cfg.enabled = true;
    cfg.angle = 60.0f;
    cfg.space = fm::HueSpace::HSV;
    fm::HueShiftRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::HueShiftInput> inputs(w * h);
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
    CHECK(outColors.size() == 64, "full pipeline output size");

    // Verify hue was actually shifted: output differs from input.
    bool changed = false;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.01f ||
            std::fabs(outColors[i].y - inputs[i].color.y) > 0.01f ||
            std::fabs(outColors[i].z - inputs[i].color.z) > 0.01f) {
            changed = true;
            break;
        }
    }
    CHECK(changed, "full pipeline colors changed");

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

    // Saturation and value should be approximately preserved.
    bool preserved = true;
    for (int i = 0; i < 64; ++i) {
        fm::Vec3 origHsv = fm::ColorConverter::rgbToHSV(inputs[i].color);
        fm::Vec3 newHsv = fm::ColorConverter::rgbToHSV(outColors[i]);
        if (std::fabs(origHsv.y - newHsv.y) > 0.05f ||
            std::fabs(origHsv.z - newHsv.z) > 0.05f) {
            preserved = false;
            break;
        }
    }
    CHECK(preserved, "full pipeline saturation/value preserved");

    // Disabled pipeline: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    bool passthrough = true;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors2[i].x - inputs[i].color.x) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "full pipeline disabled passthrough");
}

int main() {
    std::cout << "=== Hue Shift System Tests (Step 29m) ===\n\n";
    test_config();
    test_rgb_to_hsv();
    test_hsv_to_rgb();
    test_rgb_to_hsl();
    test_hsl_to_rgb();
    test_round_trip();
    test_normalize_angle();
    test_apply_hue_shift();
    test_compute_pixel();
    test_apply_to_buffer();
    test_hsl_hue_shift();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
