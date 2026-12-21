// ============================================================================
// FM Engine — Sepia Tone System Tests (Step 29l)
// ============================================================================
#include "rendering/Sepia.h"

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
    fm::SepiaConfig cfg;
    CHECK(cfg.preset == fm::SepiaPreset::Classic, "default preset");
    CHECK_APPROX(cfg.amount, 1.0f, 0.001f, "default amount");
    CHECK_APPROX(cfg.rR, 0.393f, 0.001f, "default rR");
    CHECK_APPROX(cfg.rG, 0.769f, 0.001f, "default rG");
    CHECK_APPROX(cfg.rB, 0.189f, 0.001f, "default rB");
    CHECK_APPROX(cfg.gR, 0.349f, 0.001f, "default gR");
    CHECK_APPROX(cfg.gG, 0.686f, 0.001f, "default gG");
    CHECK_APPROX(cfg.gB, 0.168f, 0.001f, "default gB");
    CHECK_APPROX(cfg.bR, 0.272f, 0.001f, "default bR");
    CHECK_APPROX(cfg.bG, 0.534f, 0.001f, "default bG");
    CHECK_APPROX(cfg.bB, 0.131f, 0.001f, "default bB");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Presets ----
static void test_presets() {
    std::cout << "-- Presets --\n";
    fm::SepiaConfig cfg;

    // Classic preset.
    fm::SepiaRenderer::applyPreset(cfg, fm::SepiaPreset::Classic);
    CHECK_APPROX(cfg.rR, 0.393f, 0.001f, "classic rR");
    CHECK_APPROX(cfg.rG, 0.769f, 0.001f, "classic rG");
    CHECK_APPROX(cfg.rB, 0.189f, 0.001f, "classic rB");
    CHECK_APPROX(cfg.gR, 0.349f, 0.001f, "classic gR");
    CHECK_APPROX(cfg.gG, 0.686f, 0.001f, "classic gG");
    CHECK_APPROX(cfg.gB, 0.168f, 0.001f, "classic gB");
    CHECK_APPROX(cfg.bR, 0.272f, 0.001f, "classic bR");
    CHECK_APPROX(cfg.bG, 0.534f, 0.001f, "classic bG");
    CHECK_APPROX(cfg.bB, 0.131f, 0.001f, "classic bB");

    // Warm preset: more red.
    fm::SepiaRenderer::applyPreset(cfg, fm::SepiaPreset::Warm);
    CHECK(cfg.rR > 0.393f, "warm rR > classic");
    CHECK(cfg.rG < 0.769f, "warm rG < classic");

    // Cool preset: more blue.
    fm::SepiaRenderer::applyPreset(cfg, fm::SepiaPreset::Cool);
    CHECK(cfg.bB > 0.131f, "cool bB > classic");

    // Light preset: lower weights.
    fm::SepiaRenderer::applyPreset(cfg, fm::SepiaPreset::Light);
    CHECK(cfg.rR < 0.393f, "light rR < classic");

    // Dark preset: higher weights.
    fm::SepiaRenderer::applyPreset(cfg, fm::SepiaPreset::Dark);
    CHECK(cfg.rR > 0.393f, "dark rR > classic");
}

// ---- Compute sepia ----
static void test_compute_sepia() {
    std::cout << "-- Compute Sepia --\n";
    fm::SepiaConfig cfg;
    cfg.preset = fm::SepiaPreset::Classic;

    // Red input: output R = 0.393, G = 0.349, B = 0.272.
    fm::Vec3 sepia = fm::SepiaRenderer::computeSepia(
        fm::Vec3(1.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(sepia.x, 0.393f, 0.001f, "sepia red x");
    CHECK_APPROX(sepia.y, 0.349f, 0.001f, "sepia red y");
    CHECK_APPROX(sepia.z, 0.272f, 0.001f, "sepia red z");

    // Green input: output R = 0.769, G = 0.686, B = 0.534.
    sepia = fm::SepiaRenderer::computeSepia(
        fm::Vec3(0.0f, 1.0f, 0.0f), cfg);
    CHECK_APPROX(sepia.x, 0.769f, 0.001f, "sepia green x");
    CHECK_APPROX(sepia.y, 0.686f, 0.001f, "sepia green y");
    CHECK_APPROX(sepia.z, 0.534f, 0.001f, "sepia green z");

    // Blue input: output R = 0.189, G = 0.168, B = 0.131.
    sepia = fm::SepiaRenderer::computeSepia(
        fm::Vec3(0.0f, 0.0f, 1.0f), cfg);
    CHECK_APPROX(sepia.x, 0.189f, 0.001f, "sepia blue x");
    CHECK_APPROX(sepia.y, 0.168f, 0.001f, "sepia blue y");
    CHECK_APPROX(sepia.z, 0.131f, 0.001f, "sepia blue z");

    // Mid-gray input: R = G = B = 0.5, output uses per-channel weights.
    float expectedR = (0.393f + 0.769f + 0.189f) * 0.5f;
    float expectedG = (0.349f + 0.686f + 0.168f) * 0.5f;
    float expectedB = (0.272f + 0.534f + 0.131f) * 0.5f;
    sepia = fm::SepiaRenderer::computeSepia(
        fm::Vec3(0.5f, 0.5f, 0.5f), cfg);
    CHECK_APPROX(sepia.x, expectedR, 0.001f, "sepia mid-gray x");
    CHECK_APPROX(sepia.y, expectedG, 0.001f, "sepia mid-gray y");
    CHECK_APPROX(sepia.z, expectedB, 0.001f, "sepia mid-gray z");

    // Sepia produces warm tone: R > G > B for most inputs.
    sepia = fm::SepiaRenderer::computeSepia(
        fm::Vec3(0.8f, 0.6f, 0.4f), cfg);
    CHECK(sepia.x > sepia.y, "sepia warm R > G");
    CHECK(sepia.y > sepia.z, "sepia warm G > B");
}

// ---- Apply sepia ----
static void test_apply_sepia() {
    std::cout << "-- Apply Sepia --\n";
    fm::SepiaConfig cfg;
    cfg.enabled = true;
    cfg.preset = fm::SepiaPreset::Classic;

    fm::Vec3 color(1.0f, 0.5f, 0.0f);

    // Full sepia (amount = 1.0).
    cfg.amount = 1.0f;
    fm::Vec3 result = fm::SepiaRenderer::applySepia(color, cfg);
    fm::Vec3 expected = fm::SepiaRenderer::computeSepia(color, cfg);
    CHECK_APPROX(result.x, expected.x, 0.001f, "full sepia x");
    CHECK_APPROX(result.y, expected.y, 0.001f, "full sepia y");
    CHECK_APPROX(result.z, expected.z, 0.001f, "full sepia z");

    // No sepia (amount = 0.0): original.
    cfg.amount = 0.0f;
    result = fm::SepiaRenderer::applySepia(color, cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "no sepia x");
    CHECK_APPROX(result.y, 0.5f, 0.001f, "no sepia y");
    CHECK_APPROX(result.z, 0.0f, 0.001f, "no sepia z");

    // Half sepia (amount = 0.5): blend.
    cfg.amount = 0.5f;
    expected = fm::SepiaRenderer::computeSepia(color, cfg);
    result = fm::SepiaRenderer::applySepia(color, cfg);
    CHECK_APPROX(result.x, 1.0f + (expected.x - 1.0f) * 0.5f, 0.001f, "half sepia x");
    CHECK_APPROX(result.y, 0.5f + (expected.y - 0.5f) * 0.5f, 0.001f, "half sepia y");

    // Disabled: original preserved.
    cfg.enabled = false;
    cfg.amount = 1.0f;
    result = fm::SepiaRenderer::applySepia(color, cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "disabled preserved x");

    // Amount > 1.0: clamped to 1.0.
    cfg.enabled = true;
    cfg.amount = 2.0f;
    result = fm::SepiaRenderer::applySepia(color, cfg);
    expected = fm::SepiaRenderer::computeSepia(color, cfg);
    CHECK_APPROX(result.x, expected.x, 0.001f, "amount > 1 clamped");

    // Amount < 0.0: clamped to 0.0.
    cfg.amount = -0.5f;
    result = fm::SepiaRenderer::applySepia(color, cfg);
    CHECK_APPROX(result.x, 1.0f, 0.001f, "amount < 0 clamped");
}

// ---- Clamp color ----
static void test_clamp_color() {
    std::cout << "-- Clamp Color --\n";
    fm::Vec3 c = fm::SepiaRenderer::clampColor(fm::Vec3(-0.5f, 0.5f, 1.5f));
    CHECK_APPROX(c.x, 0.0f, 0.001f, "clamp negative x");
    CHECK_APPROX(c.y, 0.5f, 0.001f, "clamp in range y");
    CHECK_APPROX(c.z, 1.0f, 0.001f, "clamp > 1 z");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::SepiaConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.preset = fm::SepiaPreset::Classic;
    fm::SepiaRenderer renderer(cfg);

    fm::SepiaInput in;
    in.color = fm::Vec3(1.0f, 0.5f, 0.0f);

    fm::SepiaResult result = renderer.computePixel(in);
    CHECK(result.valid, "computePixel valid");
    CHECK_APPROX(result.originalColor.x, 1.0f, 0.001f, "computePixel original preserved");
    CHECK(result.fullSepia.x > 0.0f, "computePixel full sepia x > 0");
    CHECK_APPROX(result.amount, 1.0f, 0.001f, "computePixel amount");
    CHECK_APPROX(result.color.x, result.fullSepia.x, 0.001f, "computePixel color = full sepia");

    // Disabled: color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "disabled color preserved");
    CHECK_APPROX(result.amount, 0.0f, 0.001f, "disabled amount 0");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::SepiaConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.preset = fm::SepiaPreset::Classic;
    fm::SepiaRenderer renderer(cfg);

    std::vector<fm::SepiaInput> inputs(4);
    inputs[0].color = fm::Vec3(1.0f, 0.0f, 0.0f);
    inputs[1].color = fm::Vec3(0.0f, 1.0f, 0.0f);
    inputs[2].color = fm::Vec3(0.0f, 0.0f, 1.0f);
    inputs[3].color = fm::Vec3(0.5f, 0.5f, 0.5f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 4, "applyToBuffer output size");

    // Full sepia: warm tone (R > G > B for most inputs).
    for (int i = 0; i < 4; ++i) {
        CHECK(outColors[i].x >= 0.0f && outColors[i].x <= 1.0f, "applyToBuffer in range x");
        CHECK(outColors[i].y >= 0.0f && outColors[i].y <= 1.0f, "applyToBuffer in range y");
        CHECK(outColors[i].z >= 0.0f && outColors[i].z <= 1.0f, "applyToBuffer in range z");
    }

    // Red input -> sepia.
    CHECK_APPROX(outColors[0].x, 0.393f, 0.001f, "applyToBuffer red x");
    CHECK_APPROX(outColors[0].y, 0.349f, 0.001f, "applyToBuffer red y");

    // Mid-gray -> warm gray (R channel).
    float expectedGray = (0.393f + 0.769f + 0.189f) * 0.5f;
    CHECK_APPROX(outColors[3].x, expectedGray, 0.001f, "applyToBuffer mid-gray x");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    for (int i = 0; i < 4; ++i) {
        CHECK_APPROX(outColors2[i].x, inputs[i].color.x, 0.001f, "disabled preserved");
    }
}

// ---- Partial sepia buffer ----
static void test_partial_sepia_buffer() {
    std::cout << "-- Partial Sepia Buffer --\n";
    fm::SepiaConfig cfg;
    cfg.enabled = true;
    cfg.amount = 0.5f;
    cfg.preset = fm::SepiaPreset::Classic;
    fm::SepiaRenderer renderer(cfg);

    std::vector<fm::SepiaInput> inputs(3);
    inputs[0].color = fm::Vec3(1.0f, 0.0f, 0.0f);
    inputs[1].color = fm::Vec3(0.0f, 1.0f, 0.0f);
    inputs[2].color = fm::Vec3(0.0f, 0.0f, 1.0f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);

    // Partial sepia: color is between original and full sepia.
    // Red channel should be reduced (original 1.0 -> sepia 0.393).
    CHECK(outColors[0].x < 1.0f, "partial sepia red x reduced");
    CHECK(outColors[0].x > 0.393f, "partial sepia red x > sepia");

    // Green input: R channel increased (original 0 -> sepia 0.769).
    CHECK(outColors[1].x > 0.0f, "partial sepia green x increased");
    CHECK(outColors[1].x < 0.769f, "partial sepia green x < sepia");
}

// ---- Preset comparison ----
static void test_preset_comparison() {
    std::cout << "-- Preset Comparison --\n";
    fm::Vec3 color(0.8f, 0.6f, 0.4f);

    // Classic.
    fm::SepiaConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.preset = fm::SepiaPreset::Classic;
    fm::SepiaRenderer renderer(cfg);

    // Compute classic first for both red and blue.
    fm::Vec3 redColor(1.0f, 0.0f, 0.0f);
    fm::Vec3 blueColor(0.0f, 0.0f, 1.0f);
    fm::Vec3 grayColor(0.5f, 0.5f, 0.5f);

    renderer.setPreset(fm::SepiaPreset::Classic);
    fm::Vec3 classicRed = renderer.computePixel(fm::SepiaInput{redColor, 0, 0}).color;
    fm::Vec3 classicBlue = renderer.computePixel(fm::SepiaInput{blueColor, 0, 0}).color;
    fm::Vec3 classicGray = renderer.computePixel(fm::SepiaInput{grayColor, 0, 0}).color;
    float classicAvg = (classicGray.x + classicGray.y + classicGray.z) / 3.0f;

    // Warm: should be redder (higher R channel) for pure red input.
    renderer.setPreset(fm::SepiaPreset::Warm);
    fm::Vec3 warm = renderer.computePixel(fm::SepiaInput{redColor, 0, 0}).color;
    CHECK(warm.x > classicRed.x, "warm redder than classic");

    // Cool: should have higher B channel for pure blue input.
    renderer.setPreset(fm::SepiaPreset::Cool);
    fm::Vec3 cool = renderer.computePixel(fm::SepiaInput{blueColor, 0, 0}).color;
    CHECK(cool.z > classicBlue.z, "cool bluer than classic");

    // Light: should produce darker output (lower average) than classic.
    renderer.setPreset(fm::SepiaPreset::Light);
    fm::Vec3 light = renderer.computePixel(fm::SepiaInput{grayColor, 0, 0}).color;
    float lightAvg = (light.x + light.y + light.z) / 3.0f;
    CHECK(lightAvg < classicAvg, "light darker than classic");

    // Dark: should produce brighter output (higher average) than classic.
    renderer.setPreset(fm::SepiaPreset::Dark);
    fm::Vec3 dark = renderer.computePixel(fm::SepiaInput{grayColor, 0, 0}).color;
    float darkAvg = (dark.x + dark.y + dark.z) / 3.0f;
    CHECK(darkAvg > classicAvg, "dark brighter than classic");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::SepiaConfig cfg;
    fm::SepiaRenderer renderer(cfg);

    CHECK_APPROX(renderer.amount(), 1.0f, 0.001f, "default amount getter");
    CHECK(renderer.preset() == fm::SepiaPreset::Classic, "default preset getter");
    CHECK(renderer.isEnabled(), "default enabled getter");

    renderer.setAmount(0.5f);
    CHECK_APPROX(renderer.amount(), 0.5f, 0.001f, "set amount");

    renderer.setPreset(fm::SepiaPreset::Warm);
    CHECK(renderer.preset() == fm::SepiaPreset::Warm, "set preset");
    CHECK_APPROX(renderer.config().rR, 0.5f, 0.001f, "warm rR after setPreset");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "set enabled false");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::SepiaConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.preset = fm::SepiaPreset::Classic;
    fm::SepiaRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::SepiaInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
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

    // Sepia should produce warm tones: R >= G >= B on average.
    bool warmTone = true;
    for (int i = 0; i < 64; ++i) {
        if (outColors[i].x < outColors[i].y - 0.001f ||
            outColors[i].y < outColors[i].z - 0.001f) {
            warmTone = false;
            break;
        }
    }
    CHECK(warmTone, "full pipeline warm tone R >= G >= B");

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

    // Sepia changes colors (not identity).
    bool changed = false;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.001f) {
            changed = true;
            break;
        }
    }
    CHECK(changed, "full pipeline colors changed");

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
    std::cout << "=== Sepia Tone System Tests (Step 29l) ===\n\n";
    test_config();
    test_presets();
    test_compute_sepia();
    test_apply_sepia();
    test_clamp_color();
    test_compute_pixel();
    test_apply_to_buffer();
    test_partial_sepia_buffer();
    test_preset_comparison();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
