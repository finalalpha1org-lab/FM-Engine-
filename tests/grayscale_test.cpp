// ============================================================================
// FM Engine — Grayscale / Desaturation System Tests (Step 29k)
// ============================================================================
#include "rendering/Grayscale.h"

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
    fm::GrayscaleConfig cfg;
    CHECK(cfg.method == fm::GrayscaleMethod::Luminance, "default method");
    CHECK_APPROX(cfg.amount, 1.0f, 0.001f, "default amount");
    CHECK_APPROX(cfg.redWeight, 0.2126f, 0.001f, "default red weight");
    CHECK_APPROX(cfg.greenWeight, 0.7152f, 0.001f, "default green weight");
    CHECK_APPROX(cfg.blueWeight, 0.0722f, 0.001f, "default blue weight");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Gray value methods ----
static void test_gray_value_methods() {
    std::cout << "-- Gray Value Methods --\n";
    fm::GrayscaleConfig cfg;

    fm::Vec3 color(1.0f, 0.0f, 0.0f);

    // Luminance method.
    cfg.method = fm::GrayscaleMethod::Luminance;
    float g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.2126f, 0.001f, "luminance red");

    // Average method.
    cfg.method = fm::GrayscaleMethod::Average;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.3333f, 0.001f, "average red");

    // Max method.
    cfg.method = fm::GrayscaleMethod::Max;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 1.0f, 0.001f, "max red");

    // Min method.
    cfg.method = fm::GrayscaleMethod::Min;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.0f, 0.001f, "min red");

    // Lightness method.
    cfg.method = fm::GrayscaleMethod::Lightness;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.5f, 0.001f, "lightness red");

    // Green.
    color = fm::Vec3(0.0f, 1.0f, 0.0f);
    cfg.method = fm::GrayscaleMethod::Luminance;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.7152f, 0.001f, "luminance green");

    cfg.method = fm::GrayscaleMethod::Average;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.3333f, 0.001f, "average green");

    cfg.method = fm::GrayscaleMethod::Max;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 1.0f, 0.001f, "max green");

    // Blue.
    color = fm::Vec3(0.0f, 0.0f, 1.0f);
    cfg.method = fm::GrayscaleMethod::Luminance;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.0722f, 0.001f, "luminance blue");

    cfg.method = fm::GrayscaleMethod::Average;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.3333f, 0.001f, "average blue");

    // Mid-gray.
    color = fm::Vec3(0.5f, 0.5f, 0.5f);
    cfg.method = fm::GrayscaleMethod::Luminance;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.5f, 0.001f, "luminance mid-gray");

    cfg.method = fm::GrayscaleMethod::Max;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.5f, 0.001f, "max mid-gray");

    cfg.method = fm::GrayscaleMethod::Min;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.5f, 0.001f, "min mid-gray");

    cfg.method = fm::GrayscaleMethod::Lightness;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 0.5f, 0.001f, "lightness mid-gray");

    // Custom weights.
    color = fm::Vec3(1.0f, 1.0f, 0.0f);
    cfg.method = fm::GrayscaleMethod::Luminance;
    cfg.redWeight = 0.5f;
    cfg.greenWeight = 0.5f;
    cfg.blueWeight = 0.0f;
    g = fm::GrayscaleRenderer::computeGrayValue(color, cfg);
    CHECK_APPROX(g, 1.0f, 0.001f, "custom weights yellow");
}

// ---- Grayscale color ----
static void test_grayscale_color() {
    std::cout << "-- Grayscale Color --\n";
    fm::GrayscaleConfig cfg;
    cfg.method = fm::GrayscaleMethod::Luminance;

    // Red -> gray with luminance value.
    fm::Vec3 gray = fm::GrayscaleRenderer::computeGrayscaleColor(
        fm::Vec3(1.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(gray.x, 0.2126f, 0.001f, "grayscale red x");
    CHECK_APPROX(gray.y, 0.2126f, 0.001f, "grayscale red y");
    CHECK_APPROX(gray.z, 0.2126f, 0.001f, "grayscale red z");

    // All channels equal in grayscale output.
    CHECK_APPROX(gray.x, gray.y, 0.001f, "grayscale channels equal x=y");
    CHECK_APPROX(gray.y, gray.z, 0.001f, "grayscale channels equal y=z");

    // Mid-gray -> mid-gray.
    gray = fm::GrayscaleRenderer::computeGrayscaleColor(
        fm::Vec3(0.5f, 0.5f, 0.5f), cfg);
    CHECK_APPROX(gray.x, 0.5f, 0.001f, "grayscale mid-gray x");
}

// ---- Desaturation ----
static void test_desaturation() {
    std::cout << "-- Desaturation --\n";
    fm::GrayscaleConfig cfg;
    cfg.enabled = true;
    cfg.method = fm::GrayscaleMethod::Luminance;

    fm::Vec3 color(1.0f, 0.0f, 0.0f);

    // Full desaturation (amount = 1.0): gray.
    cfg.amount = 1.0f;
    fm::Vec3 result = fm::GrayscaleRenderer::applyDesaturation(color, cfg);
    CHECK_APPROX(result.x, 0.2126f, 0.001f, "full desat red x");
    CHECK_APPROX(result.y, 0.2126f, 0.001f, "full desat red y");
    CHECK_APPROX(result.z, 0.2126f, 0.001f, "full desat red z");

    // No desaturation (amount = 0.0): original.
    cfg.amount = 0.0f;
    result = fm::GrayscaleRenderer::applyDesaturation(color, cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "no desat x");
    CHECK_APPROX(result.y, 0.0f, 0.001f, "no desat y");
    CHECK_APPROX(result.z, 0.0f, 0.001f, "no desat z");

    // Half desaturation (amount = 0.5): blend.
    cfg.amount = 0.5f;
    result = fm::GrayscaleRenderer::applyDesaturation(color, cfg);
    float expected = 1.0f + (0.2126f - 1.0f) * 0.5f;
    CHECK_APPROX(result.x, expected, 0.001f, "half desat x");
    CHECK_APPROX(result.y, 0.2126f * 0.5f, 0.001f, "half desat y");
    CHECK_APPROX(result.z, 0.2126f * 0.5f, 0.001f, "half desat z");

    // Disabled: original preserved.
    cfg.enabled = false;
    cfg.amount = 1.0f;
    result = fm::GrayscaleRenderer::applyDesaturation(color, cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "disabled preserved x");
    CHECK_APPROX(result.y, 0.0f, 0.001f, "disabled preserved y");
    CHECK_APPROX(result.z, 0.0f, 0.001f, "disabled preserved z");

    // Amount > 1.0: clamped to 1.0.
    cfg.enabled = true;
    cfg.amount = 2.0f;
    result = fm::GrayscaleRenderer::applyDesaturation(color, cfg);
    CHECK_APPROX(result.x, 0.2126f, 0.001f, "amount > 1 clamped");

    // Amount < 0.0: clamped to 0.0.
    cfg.amount = -0.5f;
    result = fm::GrayscaleRenderer::applyDesaturation(color, cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "amount < 0 clamped");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::GrayscaleConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.method = fm::GrayscaleMethod::Luminance;
    fm::GrayscaleRenderer renderer(cfg);

    fm::GrayscaleInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);

    fm::GrayscaleResult result = renderer.computePixel(in);
    CHECK(result.valid, "computePixel valid");
    CHECK_APPROX(result.originalColor.x, 1.0f, 0.001f, "computePixel original preserved");
    CHECK_APPROX(result.grayValue, 0.2126f, 0.001f, "computePixel gray value");
    CHECK_APPROX(result.desaturationAmount, 1.0f, 0.001f, "computePixel desat amount");
    CHECK_APPROX(result.color.x, 0.2126f, 0.001f, "computePixel color x");

    // Disabled: color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "disabled color preserved");
    CHECK_APPROX(result.desaturationAmount, 0.0f, 0.001f, "disabled desat amount 0");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::GrayscaleConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.method = fm::GrayscaleMethod::Luminance;
    fm::GrayscaleRenderer renderer(cfg);

    std::vector<fm::GrayscaleInput> inputs(4);
    inputs[0].color = fm::Vec3(1.0f, 0.0f, 0.0f);
    inputs[1].color = fm::Vec3(0.0f, 1.0f, 0.0f);
    inputs[2].color = fm::Vec3(0.0f, 0.0f, 1.0f);
    inputs[3].color = fm::Vec3(0.5f, 0.5f, 0.5f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 4, "applyToBuffer output size");

    // Full grayscale: all channels equal.
    for (int i = 0; i < 4; ++i) {
        CHECK_APPROX(outColors[i].x, outColors[i].y, 0.001f, "applyToBuffer channels equal x=y");
        CHECK_APPROX(outColors[i].y, outColors[i].z, 0.001f, "applyToBuffer channels equal y=z");
    }

    // Red -> luminance gray.
    CHECK_APPROX(outColors[0].x, 0.2126f, 0.001f, "applyToBuffer red gray");
    // Green -> luminance gray.
    CHECK_APPROX(outColors[1].x, 0.7152f, 0.001f, "applyToBuffer green gray");
    // Blue -> luminance gray.
    CHECK_APPROX(outColors[2].x, 0.0722f, 0.001f, "applyToBuffer blue gray");
    // Mid-gray -> mid-gray.
    CHECK_APPROX(outColors[3].x, 0.5f, 0.001f, "applyToBuffer mid-gray");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    for (int i = 0; i < 4; ++i) {
        CHECK_APPROX(outColors2[i].x, inputs[i].color.x, 0.001f, "disabled preserved");
    }
}

// ---- Partial desaturation buffer ----
static void test_partial_desaturation_buffer() {
    std::cout << "-- Partial Desaturation Buffer --\n";
    fm::GrayscaleConfig cfg;
    cfg.enabled = true;
    cfg.amount = 0.5f;
    cfg.method = fm::GrayscaleMethod::Luminance;
    fm::GrayscaleRenderer renderer(cfg);

    std::vector<fm::GrayscaleInput> inputs(3);
    inputs[0].color = fm::Vec3(1.0f, 0.0f, 0.0f);
    inputs[1].color = fm::Vec3(0.0f, 1.0f, 0.0f);
    inputs[2].color = fm::Vec3(0.0f, 0.0f, 1.0f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);

    // Half desaturation: channels not equal but closer to gray.
    CHECK(outColors[0].x > outColors[0].y, "half desat red x > y");
    CHECK(outColors[0].x > outColors[0].z, "half desat red x > z");

    // Red channel should be reduced (closer to gray).
    CHECK(outColors[0].x < 1.0f, "half desat red x reduced");
    // Green and blue should be increased (closer to gray).
    CHECK(outColors[0].y > 0.0f, "half desat red y increased");
    CHECK(outColors[0].z > 0.0f, "half desat red z increased");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::GrayscaleConfig cfg;
    fm::GrayscaleRenderer renderer(cfg);

    CHECK_APPROX(renderer.amount(), 1.0f, 0.001f, "default amount getter");
    CHECK(renderer.method() == fm::GrayscaleMethod::Luminance, "default method getter");
    CHECK(renderer.isEnabled(), "default enabled getter");

    renderer.setAmount(0.5f);
    CHECK_APPROX(renderer.amount(), 0.5f, 0.001f, "set amount");

    renderer.setMethod(fm::GrayscaleMethod::Average);
    CHECK(renderer.method() == fm::GrayscaleMethod::Average, "set method");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "set enabled false");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::GrayscaleConfig cfg;
    cfg.enabled = true;
    cfg.amount = 0.7f;
    cfg.method = fm::GrayscaleMethod::Luminance;
    fm::GrayscaleRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::GrayscaleInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            // Create a colorful gradient.
            inputs[y * w + x].color = fm::Vec3(
                x / float(w),
                y / float(h),
                (x + y) / float(2 * (w - 1)));
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 64, "full pipeline output size");

    // With partial desaturation, channels should be closer together
    // than in the original.
    bool channelsCloser = false;
    for (int i = 0; i < 64; ++i) {
        float origSpread = std::max(inputs[i].color.x, std::max(inputs[i].color.y, inputs[i].color.z))
                         - std::min(inputs[i].color.x, std::min(inputs[i].color.y, inputs[i].color.z));
        float resultSpread = std::max(outColors[i].x, std::max(outColors[i].y, outColors[i].z))
                           - std::min(outColors[i].x, std::min(outColors[i].y, outColors[i].z));
        if (resultSpread < origSpread * 0.8f) {
            channelsCloser = true;
            break;
        }
    }
    CHECK(channelsCloser, "full pipeline channels closer");

    // Pixel with equal input channels: should remain equal after desaturation.
    int equalIdx = 0;  // (0,0): color = (0, 0, 0) -> all equal
    CHECK_APPROX(outColors[equalIdx].x, outColors[equalIdx].y, 0.001f, "full pipeline equal x=y");
    CHECK_APPROX(outColors[equalIdx].y, outColors[equalIdx].z, 0.001f, "full pipeline equal y=z");

    // Pixel at (7,7): color = (0.875, 0.875, 1.0) -> desaturated, channels closer.
    int brightIdx = 7 * w + 7;
    float spreadBefore = 1.0f - 0.875f;
    float spreadAfter = std::max(outColors[brightIdx].x, outColors[brightIdx].z)
                       - std::min(outColors[brightIdx].x, outColors[brightIdx].z);
    CHECK(spreadAfter < spreadBefore, "full pipeline bright spread reduced");

    // Grayscale method change: with max method, different results.
    cfg.method = fm::GrayscaleMethod::Max;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    CHECK(outColors2.size() == 64, "full pipeline max method size");
    // Max method gives brighter gray values.
    CHECK(outColors2[0].x >= outColors[0].x, "full pipeline max >= luminance");

    // Disabled pipeline: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors3;
    renderer.applyToBuffer(inputs, outColors3);
    bool passthrough = true;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors3[i].x - inputs[i].color.x) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "full pipeline disabled passthrough");
}

int main() {
    std::cout << "=== Grayscale / Desaturation System Tests (Step 29k) ===\n\n";
    test_config();
    test_gray_value_methods();
    test_grayscale_color();
    test_desaturation();
    test_compute_pixel();
    test_apply_to_buffer();
    test_partial_desaturation_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
