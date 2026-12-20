// ============================================================================
// FM Engine — Gamma Correction / sRGB System Tests (Step 29h)
// ============================================================================
#include "rendering/GammaCorrection.h"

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
    fm::GammaConfig cfg;
    CHECK_APPROX(cfg.gamma, 2.2f, 0.001f, "default gamma");
    CHECK(cfg.useSRGB, "default use sRGB");
    CHECK(cfg.enabled, "default enabled");
    CHECK_APPROX(cfg.epsilon, 0.0031308f, 0.0001f, "default epsilon");
    CHECK_APPROX(cfg.sRGBThreshold, 0.04045f, 0.0001f, "default sRGB threshold");
    CHECK(cfg.applyPerChannel, "default apply per channel");
    CHECK_APPROX(cfg.displayGamma, 2.2f, 0.001f, "default display gamma");
    CHECK_APPROX(cfg.encodingGamma, 2.2f, 0.001f, "default encoding gamma");
}

// ---- Linear to sRGB ----
static void test_linear_to_srgb() {
    std::cout << "-- Linear to sRGB --\n";
    // 0 maps to 0.
    float s = fm::GammaConverter::linearToSRGB(0.0f);
    CHECK_APPROX(s, 0.0f, 0.001f, "linearToSRGB 0");

    // 1 maps to 1.
    s = fm::GammaConverter::linearToSRGB(1.0f);
    CHECK_APPROX(s, 1.0f, 0.001f, "linearToSRGB 1");

    // 0.5 linear maps to ~0.735 sRGB.
    s = fm::GammaConverter::linearToSRGB(0.5f);
    CHECK_APPROX(s, 0.7354f, 0.01f, "linearToSRGB 0.5");

    // 0.2 linear maps to ~0.503 sRGB.
    s = fm::GammaConverter::linearToSRGB(0.2f);
    CHECK_APPROX(s, 0.4854f, 0.01f, "linearToSRGB 0.2");

    // 0.0031308 (threshold) maps to 0.04045.
    s = fm::GammaConverter::linearToSRGB(0.0031308f);
    CHECK_APPROX(s, 0.04045f, 0.001f, "linearToSRGB threshold");

    // Below threshold: 12.92 * c.
    s = fm::GammaConverter::linearToSRGB(0.001f);
    CHECK_APPROX(s, 0.01292f, 0.001f, "linearToSRGB below threshold");

    // Negative clamps to 0.
    s = fm::GammaConverter::linearToSRGB(-0.5f);
    CHECK_APPROX(s, 0.0f, 0.001f, "linearToSRGB negative clamps");
}

// ---- sRGB to linear ----
static void test_srgb_to_linear() {
    std::cout << "-- sRGB to Linear --\n";
    // 0 maps to 0.
    float l = fm::GammaConverter::sRGBToLinear(0.0f);
    CHECK_APPROX(l, 0.0f, 0.001f, "sRGBToLinear 0");

    // 1 maps to 1.
    l = fm::GammaConverter::sRGBToLinear(1.0f);
    CHECK_APPROX(l, 1.0f, 0.001f, "sRGBToLinear 1");

    // 0.735 sRGB maps back to ~0.5 linear.
    l = fm::GammaConverter::sRGBToLinear(0.7354f);
    CHECK_APPROX(l, 0.5f, 0.01f, "sRGBToLinear 0.735");

    // 0.04045 (threshold) maps to 0.0031308.
    l = fm::GammaConverter::sRGBToLinear(0.04045f);
    CHECK_APPROX(l, 0.0031308f, 0.0001f, "sRGBToLinear threshold");

    // Below threshold: c / 12.92.
    l = fm::GammaConverter::sRGBToLinear(0.01f);
    CHECK_APPROX(l, 0.01f / 12.92f, 0.001f, "sRGBToLinear below threshold");

    // > 1 clamps to 1.
    l = fm::GammaConverter::sRGBToLinear(2.0f);
    CHECK_APPROX(l, 1.0f, 0.001f, "sRGBToLinear > 1 clamps");
}

// ---- Round trip ----
static void test_round_trip() {
    std::cout << "-- Round Trip --\n";
    // linear -> sRGB -> linear should be approximately identity.
    for (float v = 0.0f; v <= 1.0f; v += 0.1f) {
        float s = fm::GammaConverter::linearToSRGB(v);
        float l = fm::GammaConverter::sRGBToLinear(s);
        CHECK_APPROX(l, v, 0.001f, "round trip identity");
    }

    // sRGB -> linear -> sRGB should be approximately identity.
    for (float v = 0.0f; v <= 1.0f; v += 0.1f) {
        float l = fm::GammaConverter::sRGBToLinear(v);
        float s = fm::GammaConverter::linearToSRGB(l);
        // Use looser epsilon for low values where piecewise threshold matters.
        float eps = v < 0.1f ? 0.01f : 0.001f;
        CHECK_APPROX(s, v, eps, "round trip identity 2");
    }
}

// ---- Gamma encode/decode ----
static void test_gamma_encode_decode() {
    std::cout << "-- Gamma Encode/Decode --\n";
    // gammaEncode(0, g) = 0.
    float e = fm::GammaConverter::gammaEncode(0.0f, 2.2f);
    CHECK_APPROX(e, 0.0f, 0.001f, "gammaEncode 0");

    // gammaEncode(1, g) = 1.
    e = fm::GammaConverter::gammaEncode(1.0f, 2.2f);
    CHECK_APPROX(e, 1.0f, 0.001f, "gammaEncode 1");

    // gammaDecode(1, g) = 1.
    float d = fm::GammaConverter::gammaDecode(1.0f, 2.2f);
    CHECK_APPROX(d, 1.0f, 0.001f, "gammaDecode 1");

    // gammaEncode then gammaDecode = identity.
    float v = 0.5f;
    e = fm::GammaConverter::gammaEncode(v, 2.2f);
    d = fm::GammaConverter::gammaDecode(e, 2.2f);
    CHECK_APPROX(d, v, 0.001f, "gamma round trip");

    // Negative gamma returns original.
    e = fm::GammaConverter::gammaEncode(0.5f, 0.0f);
    CHECK_APPROX(e, 0.5f, 0.001f, "gammaEncode zero gamma");
}

// ---- Convert channel ----
static void test_convert_channel() {
    std::cout << "-- Convert Channel --\n";
    fm::GammaConfig cfg;
    cfg.enabled = true;
    cfg.useSRGB = true;

    // To SRGB.
    float c = fm::GammaConverter::convertChannelToSRGB(0.5f, cfg);
    CHECK_APPROX(c, 0.7354f, 0.01f, "convert channel to sRGB");

    // To linear.
    c = fm::GammaConverter::convertChannelToLinear(0.7354f, cfg);
    CHECK_APPROX(c, 0.5f, 0.01f, "convert channel to linear");

    // Disabled: channel unchanged.
    cfg.enabled = false;
    c = fm::GammaConverter::convertChannelToSRGB(0.5f, cfg);
    CHECK_APPROX(c, 0.5f, 0.001f, "disabled to sRGB unchanged");

    c = fm::GammaConverter::convertChannelToLinear(0.5f, cfg);
    CHECK_APPROX(c, 0.5f, 0.001f, "disabled to linear unchanged");

    // Non-sRGB fallback: gamma encode.
    cfg.enabled = true;
    cfg.useSRGB = false;
    cfg.gamma = 2.2f;
    c = fm::GammaConverter::convertChannelToSRGB(0.5f, cfg);
    float expected = std::pow(0.5f, 1.0f / 2.2f);
    CHECK_APPROX(c, expected, 0.001f, "non-sRGB gamma encode");
}

// ---- Convert color ----
static void test_convert_color() {
    std::cout << "-- Convert Color --\n";
    fm::GammaConfig cfg;
    cfg.enabled = true;
    cfg.useSRGB = true;
    cfg.applyPerChannel = true;

    // Linear to sRGB.
    fm::GammaInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.isLinear = true;
    in.convertToSRGB = true;

    fm::Vec3 result = fm::GammaConverter::convertColor(in.color, in, cfg);
    CHECK_APPROX(result.x, 0.7354f, 0.01f, "convert color linear to sRGB x");
    CHECK_APPROX(result.y, 0.7354f, 0.01f, "convert color linear to sRGB y");
    CHECK_APPROX(result.z, 0.7354f, 0.01f, "convert color linear to sRGB z");

    // sRGB to linear.
    in.color = fm::Vec3(0.7354f, 0.7354f, 0.7354f);
    in.isLinear = false;
    in.isSRGB = true;
    in.convertToLinear = true;
    result = fm::GammaConverter::convertColor(in.color, in, cfg);
    CHECK_APPROX(result.x, 0.5f, 0.01f, "convert color sRGB to linear x");
    CHECK_APPROX(result.y, 0.5f, 0.01f, "convert color sRGB to linear y");
    CHECK_APPROX(result.z, 0.5f, 0.01f, "convert color sRGB to linear z");

    // Per-channel: different channels convert differently.
    in.color = fm::Vec3(0.2f, 0.5f, 0.8f);
    in.isLinear = true;
    in.convertToSRGB = true;
    in.isSRGB = false;
    result = fm::GammaConverter::convertColor(in.color, in, cfg);
    CHECK(result.x != result.y, "per-channel conversion x != y");
    CHECK(result.y != result.z, "per-channel conversion y != z");
    CHECK(result.x < result.y, "darker linear -> smaller sRGB");
    CHECK(result.y < result.z, "mid linear -> smaller sRGB than bright");

    // Disabled: color preserved.
    cfg.enabled = false;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.isLinear = true;
    in.convertToSRGB = true;
    result = fm::GammaConverter::convertColor(in.color, in, cfg);
    CHECK_APPROX(result.x, 0.5f, 0.001f, "disabled color preserved");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::GammaConfig cfg;
    cfg.enabled = true;
    cfg.useSRGB = true;
    fm::GammaRenderer renderer(cfg);

    // Linear to sRGB.
    fm::GammaInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.isLinear = true;
    in.convertToSRGB = true;

    fm::GammaResult result = renderer.computePixel(in);
    CHECK(result.valid, "computePixel valid");
    CHECK(result.sRGBApplied, "computePixel sRGB applied");
    CHECK_APPROX(result.gammaApplied, 2.2f, 0.001f, "computePixel gamma");
    CHECK_APPROX(result.color.x, 0.7354f, 0.01f, "computePixel color x");
    CHECK_APPROX(result.originalColor.x, 0.5f, 0.001f, "computePixel original preserved");

    // Disabled: color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK(!result.sRGBApplied, "disabled no sRGB");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "disabled color preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::GammaConfig cfg;
    cfg.enabled = true;
    cfg.useSRGB = true;
    cfg.applyPerChannel = true;
    fm::GammaRenderer renderer(cfg);

    std::vector<fm::GammaInput> inputs(4);
    inputs[0].color = fm::Vec3(0.0f, 0.0f, 0.0f);
    inputs[0].isLinear = true;
    inputs[0].convertToSRGB = true;

    inputs[1].color = fm::Vec3(0.5f, 0.5f, 0.5f);
    inputs[1].isLinear = true;
    inputs[1].convertToSRGB = true;

    inputs[2].color = fm::Vec3(1.0f, 1.0f, 1.0f);
    inputs[2].isLinear = true;
    inputs[2].convertToSRGB = true;

    inputs[3].color = fm::Vec3(0.2f, 0.5f, 0.8f);
    inputs[3].isLinear = true;
    inputs[3].convertToSRGB = true;

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 4, "applyToBuffer output size");

    // 0 -> 0.
    CHECK_APPROX(outColors[0].x, 0.0f, 0.001f, "applyToBuffer 0 -> 0");
    // 0.5 -> ~0.735.
    CHECK_APPROX(outColors[1].x, 0.7354f, 0.01f, "applyToBuffer 0.5 -> sRGB");
    // 1 -> 1.
    CHECK_APPROX(outColors[2].x, 1.0f, 0.001f, "applyToBuffer 1 -> 1");
    // Per-channel: different.
    CHECK(outColors[3].x != outColors[3].y, "applyToBuffer per-channel different");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    for (int i = 0; i < 4; ++i) {
        CHECK_APPROX(outColors2[i].x, inputs[i].color.x, 0.001f, "disabled preserved");
    }
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::GammaConfig cfg;
    fm::GammaRenderer renderer(cfg);

    CHECK_APPROX(renderer.gamma(), 2.2f, 0.001f, "default gamma getter");
    CHECK(renderer.isSRGB(), "default isSRGB");
    CHECK(renderer.isEnabled(), "default enabled");

    renderer.setGamma(2.4f);
    CHECK_APPROX(renderer.gamma(), 2.4f, 0.001f, "set gamma");

    renderer.setSRGB(false);
    CHECK(!renderer.isSRGB(), "set sRGB false");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "set enabled false");

    CHECK(&renderer.converter() != nullptr, "converter accessible");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::GammaConfig cfg;
    cfg.enabled = true;
    cfg.useSRGB = true;
    cfg.applyPerChannel = true;
    fm::GammaRenderer renderer(cfg);

    const int n = 16;
    std::vector<fm::GammaInput> inputs(n);
    for (int i = 0; i < n; ++i) {
        inputs[i].color = fm::Vec3(
            static_cast<float>(i) / (n - 1),
            static_cast<float>(n - 1 - i) / (n - 1),
            0.5f);
        inputs[i].isLinear = true;
        inputs[i].convertToSRGB = true;
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 16, "full pipeline output size");

    // Verify round trip: sRGB output -> linear should be approximately original.
    bool roundTripOk = true;
    for (int i = 0; i < n; ++i) {
        fm::Vec3 linear = fm::GammaConverter::convertSRGBToLinear(outColors[i], cfg);
        if (std::fabs(linear.x - inputs[i].color.x) > 0.001f ||
            std::fabs(linear.y - inputs[i].color.y) > 0.001f ||
            std::fabs(linear.z - inputs[i].color.z) > 0.001f) {
            roundTripOk = false;
            break;
        }
    }
    CHECK(roundTripOk, "full pipeline round trip accurate");

    // sRGB output should be brighter than linear for mid-range values.
    bool brighter = false;
    for (int i = 0; i < n; ++i) {
        if (outColors[i].x > inputs[i].color.x + 0.01f) {
            brighter = true;
            break;
        }
    }
    CHECK(brighter, "full pipeline sRGB brighter than linear");

    // Disabled pipeline: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, outColors2);
    bool passthrough = true;
    for (int i = 0; i < n; ++i) {
        if (std::fabs(outColors2[i].x - inputs[i].color.x) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "full pipeline disabled passthrough");
}

int main() {
    std::cout << "=== Gamma Correction / sRGB System Tests (Step 29h) ===\n\n";
    test_config();
    test_linear_to_srgb();
    test_srgb_to_linear();
    test_round_trip();
    test_gamma_encode_decode();
    test_convert_channel();
    test_convert_color();
    test_compute_pixel();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
