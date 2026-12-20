// ============================================================================
// FM Engine — Invert System Tests (Step 29t)
// ============================================================================
#include "../engine/rendering/Invert.h"
#include "../engine/core/Math.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_pass; } \
    else { ++g_fail; printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_pass; } \
    else { ++g_fail; printf("  [FAIL] %s:%d: %s (%.6f) vs %s (%.6f)\n", \
        __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

// ---- Config ----
static void test_config() {
    printf("-- Config --\n");
    InvertConfig cfg;
    CHECK(cfg.strength == 1.0f);
    CHECK(cfg.enabled == true);

    cfg.strength = 0.5f;
    cfg.enabled = false;
    CHECK(cfg.strength == 0.5f);
    CHECK(cfg.enabled == false);

    InvertRenderer r(cfg);
    CHECK(r.strength() == 0.5f);
    CHECK(r.isEnabled() == false);

    CHECK_NEAR(r.config().strength, 0.5f, 0.00001f);
    CHECK(r.config().enabled == false);

    // setConfig
    InvertConfig cfg2;
    cfg2.strength = 0.75f;
    cfg2.enabled = true;
    r.setConfig(cfg2);
    CHECK(r.strength() == 0.75f);
    CHECK(r.isEnabled() == true);

    // setStrength clamps
    r.setStrength(2.0f);
    CHECK_NEAR(r.strength(), 1.0f, 0.00001f);
    r.setStrength(-1.0f);
    CHECK_NEAR(r.strength(), 0.0f, 0.00001f);
}

// ---- Clamp ----
static void test_clamp() {
    printf("-- Clamp --\n");
    CHECK_NEAR(InvertRenderer::clampStrength(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampStrength(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampStrength(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampStrength(2.0f), 1.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampStrength(-1.0f), 0.0f, 0.00001f);

    CHECK_NEAR(InvertRenderer::clampChannel(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampChannel(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampChannel(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampChannel(1.5f), 1.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::clampChannel(-0.5f), 0.0f, 0.00001f);
}

// ---- invertChannel ----
static void test_invert_channel() {
    printf("-- Invert Channel --\n");
    CHECK_NEAR(InvertRenderer::invertChannel(0.0f), 1.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::invertChannel(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(InvertRenderer::invertChannel(1.0f), 0.0f, 0.00001f);
    CHECK_NEAR(InvertRenderer::invertChannel(0.25f), 0.75f, 0.00001f);
    CHECK_NEAR(InvertRenderer::invertChannel(0.75f), 0.25f, 0.00001f);
}

// ---- invertColor ----
static void test_invert_color() {
    printf("-- Invert Color --\n");
    Vec3 black(0.0f, 0.0f, 0.0f);
    Vec3 white(1.0f, 1.0f, 1.0f);
    Vec3 mid(0.5f, 0.25f, 0.75f);

    Vec3 inv_black = InvertRenderer::invertColor(black);
    CHECK_NEAR(inv_black.x, 1.0f, 0.00001f);
    CHECK_NEAR(inv_black.y, 1.0f, 0.00001f);
    CHECK_NEAR(inv_black.z, 1.0f, 0.00001f);

    Vec3 inv_white = InvertRenderer::invertColor(white);
    CHECK_NEAR(inv_white.x, 0.0f, 0.00001f);
    CHECK_NEAR(inv_white.y, 0.0f, 0.00001f);
    CHECK_NEAR(inv_white.z, 0.0f, 0.00001f);

    Vec3 inv_mid = InvertRenderer::invertColor(mid);
    CHECK_NEAR(inv_mid.x, 0.5f, 0.00001f);
    CHECK_NEAR(inv_mid.y, 0.75f, 0.00001f);
    CHECK_NEAR(inv_mid.z, 0.25f, 0.00001f);
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    printf("-- computePixel Disabled --\n");
    InvertConfig cfg;
    cfg.enabled = false;
    InvertRenderer r(cfg);

    InvertInput input;
    input.color = Vec3(0.3f, 0.4f, 0.5f);
    InvertResult result = r.computePixel(input);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
    CHECK_NEAR(result.strength, 0.0f, 0.00001f);
    CHECK_NEAR(result.originalColor.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.originalColor.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.originalColor.z, 0.5f, 0.00001f);
}

// ---- computePixel: zero strength ----
static void test_compute_pixel_zero_strength() {
    printf("-- computePixel Zero Strength --\n");
    InvertConfig cfg;
    cfg.strength = 0.0f;
    InvertRenderer r(cfg);

    InvertInput input;
    input.color = Vec3(0.3f, 0.4f, 0.5f);
    InvertResult result = r.computePixel(input);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
    CHECK_NEAR(result.strength, 0.0f, 0.00001f);
}

// ---- computePixel: full inversion ----
static void test_compute_pixel_full() {
    printf("-- computePixel Full Inversion --\n");
    InvertConfig cfg;
    cfg.strength = 1.0f;
    InvertRenderer r(cfg);

    // Black → white
    InvertInput input1;
    input1.color = Vec3(0.0f, 0.0f, 0.0f);
    InvertResult result1 = r.computePixel(input1);
    CHECK(result1.valid == true);
    CHECK_NEAR(result1.color.x, 1.0f, 0.00001f);
    CHECK_NEAR(result1.color.y, 1.0f, 0.00001f);
    CHECK_NEAR(result1.color.z, 1.0f, 0.00001f);
    CHECK_NEAR(result1.strength, 1.0f, 0.00001f);

    // White → black
    InvertInput input2;
    input2.color = Vec3(1.0f, 1.0f, 1.0f);
    InvertResult result2 = r.computePixel(input2);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 0.0f, 0.00001f);
    CHECK_NEAR(result2.color.y, 0.0f, 0.00001f);
    CHECK_NEAR(result2.color.z, 0.0f, 0.00001f);

    // Mid gray stays gray
    InvertInput input3;
    input3.color = Vec3(0.5f, 0.5f, 0.5f);
    InvertResult result3 = r.computePixel(input3);
    CHECK(result3.valid == true);
    CHECK_NEAR(result3.color.x, 0.5f, 0.00001f);
    CHECK_NEAR(result3.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result3.color.z, 0.5f, 0.00001f);

    // Color inversion
    InvertInput input4;
    input4.color = Vec3(0.2f, 0.6f, 0.8f);
    InvertResult result4 = r.computePixel(input4);
    CHECK(result4.valid == true);
    CHECK_NEAR(result4.color.x, 0.8f, 0.00001f);
    CHECK_NEAR(result4.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result4.color.z, 0.2f, 0.00001f);

    // fullyInvertedColor matches
    CHECK_NEAR(result4.fullyInvertedColor.x, 0.8f, 0.00001f);
    CHECK_NEAR(result4.fullyInvertedColor.y, 0.4f, 0.00001f);
    CHECK_NEAR(result4.fullyInvertedColor.z, 0.2f, 0.00001f);
}

// ---- computePixel: partial inversion ----
static void test_compute_pixel_partial() {
    printf("-- computePixel Partial Inversion --\n");

    // strength = 0.5
    InvertConfig cfg;
    cfg.strength = 0.5f;
    InvertRenderer r(cfg);

    // black with 0.5 strength → 0.5
    InvertInput input1;
    input1.color = Vec3(0.0f, 0.0f, 0.0f);
    InvertResult result1 = r.computePixel(input1);
    CHECK(result1.valid == true);
    CHECK_NEAR(result1.color.x, 0.5f, 0.00001f);
    CHECK_NEAR(result1.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result1.color.z, 0.5f, 0.00001f);
    CHECK_NEAR(result1.strength, 0.5f, 0.00001f);
    // fullyInvertedColor should be white
    CHECK_NEAR(result1.fullyInvertedColor.x, 1.0f, 0.00001f);

    // white with 0.5 strength → 0.5
    InvertInput input2;
    input2.color = Vec3(1.0f, 1.0f, 1.0f);
    InvertResult result2 = r.computePixel(input2);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 0.5f, 0.00001f);
    CHECK_NEAR(result2.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result2.color.z, 0.5f, 0.00001f);

    // color with 0.5: (0.2, 0.4, 0.6) → (0.6, 0.5, 0.4)
    InvertInput input3;
    input3.color = Vec3(0.2f, 0.4f, 0.6f);
    InvertResult result3 = r.computePixel(input3);
    CHECK(result3.valid == true);
    // lerp(original, inverted, 0.5): (0.2*0.5 + 0.8*0.5, ...) = (0.5, 0.5, 0.5)
    CHECK_NEAR(result3.color.x, 0.5f, 0.00001f);
    CHECK_NEAR(result3.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result3.color.z, 0.5f, 0.00001f);

    // strength = 0.25
    InvertConfig cfg2;
    cfg2.strength = 0.25f;
    InvertRenderer r2(cfg2);
    InvertInput input4;
    input4.color = Vec3(0.0f, 0.0f, 0.0f);
    InvertResult result4 = r2.computePixel(input4);
    CHECK(result4.valid == true);
    CHECK_NEAR(result4.color.x, 0.25f, 0.00001f);
    CHECK_NEAR(result4.color.y, 0.25f, 0.00001f);
    CHECK_NEAR(result4.color.z, 0.25f, 0.00001f);
}

// ---- computePixel: clamping ----
static void test_compute_pixel_clamping() {
    printf("-- computePixel Clamping --\n");
    InvertConfig cfg;
    cfg.strength = 1.0f;
    InvertRenderer r(cfg);

    // Negative input (outside [0,1]) gets clamped after inversion
    InvertInput input1;
    input1.color = Vec3(-0.5f, 0.5f, 0.5f);
    InvertResult result1 = r.computePixel(input1);
    CHECK(result1.valid == true);
    // fully inverted would be 1.5, clamped to 1.0
    CHECK_NEAR(result1.color.x, 1.0f, 0.00001f);

    // Value above 1.0
    InvertInput input2;
    input2.color = Vec3(1.5f, 0.5f, 0.5f);
    InvertResult result2 = r.computePixel(input2);
    CHECK(result2.valid == true);
    // fully inverted would be -0.5, clamped to 0.0
    CHECK_NEAR(result2.color.x, 0.0f, 0.00001f);

    // Partial strength with out-of-range
    InvertConfig cfg2;
    cfg2.strength = 0.5f;
    InvertRenderer r2(cfg2);
    InvertInput input3;
    input3.color = Vec3(-1.0f, 0.0f, 2.0f);
    InvertResult result3 = r2.computePixel(input3);
    CHECK(result3.valid == true);
    // x: fully inverted = 2.0, blend: -1.0 + (2.0 - (-1.0))*0.5 = -1.0 + 1.5 = 0.5
    CHECK_NEAR(result3.color.x, 0.5f, 0.00001f);
    // y: fully inverted = 1.0, blend: 0.0 + (1.0 - 0.0)*0.5 = 0.5
    CHECK_NEAR(result3.color.y, 0.5f, 0.00001f);
    // z: fully inverted = -1.0, blend: 2.0 + (-1.0 - 2.0)*0.5 = 2.0 - 1.5 = 0.5
    CHECK_NEAR(result3.color.z, 0.5f, 0.00001f);
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    printf("-- applyToBuffer --\n");
    InvertConfig cfg;
    cfg.strength = 1.0f;
    InvertRenderer r(cfg);

    std::vector<InvertInput> inputs;
    inputs.push_back({Vec3(0.0f, 0.0f, 0.0f)});
    inputs.push_back({Vec3(0.2f, 0.4f, 0.6f)});
    inputs.push_back({Vec3(0.5f, 0.5f, 0.5f)});
    inputs.push_back({Vec3(0.8f, 0.6f, 0.4f)});
    inputs.push_back({Vec3(1.0f, 1.0f, 1.0f)});

    std::vector<Vec3> out;
    r.applyToBuffer(inputs, out);

    CHECK(out.size() == 5);
    CHECK_NEAR(out[0].x, 1.0f, 0.00001f);
    CHECK_NEAR(out[0].y, 1.0f, 0.00001f);
    CHECK_NEAR(out[0].z, 1.0f, 0.00001f);

    CHECK_NEAR(out[1].x, 0.8f, 0.00001f);
    CHECK_NEAR(out[1].y, 0.6f, 0.00001f);
    CHECK_NEAR(out[1].z, 0.4f, 0.00001f);

    CHECK_NEAR(out[2].x, 0.5f, 0.00001f);
    CHECK_NEAR(out[2].y, 0.5f, 0.00001f);
    CHECK_NEAR(out[2].z, 0.5f, 0.00001f);

    CHECK_NEAR(out[3].x, 0.2f, 0.00001f);
    CHECK_NEAR(out[3].y, 0.4f, 0.00001f);
    CHECK_NEAR(out[3].z, 0.6f, 0.00001f);

    CHECK_NEAR(out[4].x, 0.0f, 0.00001f);
    CHECK_NEAR(out[4].y, 0.0f, 0.00001f);
    CHECK_NEAR(out[4].z, 0.0f, 0.00001f);
}

// ---- applyToBuffer: partial strength ----
static void test_apply_to_buffer_partial() {
    printf("-- applyToBuffer Partial --\n");
    InvertConfig cfg;
    cfg.strength = 0.5f;
    InvertRenderer r(cfg);

    std::vector<InvertInput> inputs;
    inputs.push_back({Vec3(0.0f, 0.0f, 0.0f)});
    inputs.push_back({Vec3(0.0f, 1.0f, 0.5f)});
    inputs.push_back({Vec3(1.0f, 1.0f, 1.0f)});

    std::vector<Vec3> out;
    r.applyToBuffer(inputs, out);

    CHECK(out.size() == 3);
    // black → 0.5
    CHECK_NEAR(out[0].x, 0.5f, 0.00001f);
    CHECK_NEAR(out[0].y, 0.5f, 0.00001f);
    CHECK_NEAR(out[0].z, 0.5f, 0.00001f);

    // (0,1,0.5) → (0.5, 0.5, 0.5)
    CHECK_NEAR(out[1].x, 0.5f, 0.00001f);
    CHECK_NEAR(out[1].y, 0.5f, 0.00001f);
    CHECK_NEAR(out[1].z, 0.5f, 0.00001f);

    // white → 0.5
    CHECK_NEAR(out[2].x, 0.5f, 0.00001f);
    CHECK_NEAR(out[2].y, 0.5f, 0.00001f);
    CHECK_NEAR(out[2].z, 0.5f, 0.00001f);
}

// ---- applyToBuffer: disabled ----
static void test_apply_to_buffer_disabled() {
    printf("-- applyToBuffer Disabled --\n");
    InvertConfig cfg;
    cfg.enabled = false;
    InvertRenderer r(cfg);

    std::vector<InvertInput> inputs;
    inputs.push_back({Vec3(0.1f, 0.2f, 0.3f)});
    inputs.push_back({Vec3(0.7f, 0.8f, 0.9f)});

    std::vector<Vec3> out;
    r.applyToBuffer(inputs, out);

    CHECK(out.size() == 2);
    CHECK_NEAR(out[0].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[0].y, 0.2f, 0.00001f);
    CHECK_NEAR(out[0].z, 0.3f, 0.00001f);
    CHECK_NEAR(out[1].x, 0.7f, 0.00001f);
    CHECK_NEAR(out[1].y, 0.8f, 0.00001f);
    CHECK_NEAR(out[1].z, 0.9f, 0.00001f);
}

// ---- Accessors ----
static void test_accessors() {
    printf("-- Accessors --\n");
    InvertRenderer r;

    CHECK_NEAR(r.strength(), 1.0f, 0.00001f);
    CHECK(r.isEnabled() == true);

    r.setStrength(0.3f);
    CHECK_NEAR(r.strength(), 0.3f, 0.00001f);

    r.setEnabled(false);
    CHECK(r.isEnabled() == false);

    r.setEnabled(true);
    CHECK(r.isEnabled() == true);

    r.setStrength(5.0f);
    CHECK_NEAR(r.strength(), 1.0f, 0.00001f);

    r.setStrength(-2.0f);
    CHECK_NEAR(r.strength(), 0.0f, 0.00001f);
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    printf("-- Full Pipeline --\n");

    // Default renderer: full inversion
    InvertRenderer r1;

    InvertInput input;
    input.color = Vec3(0.25f, 0.5f, 0.75f);
    InvertResult result = r1.computePixel(input);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.75f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.25f, 0.00001f);
    CHECK_NEAR(result.originalColor.x, 0.25f, 0.00001f);
    CHECK_NEAR(result.originalColor.y, 0.5f, 0.00001f);
    CHECK_NEAR(result.originalColor.z, 0.75f, 0.00001f);
    CHECK_NEAR(result.fullyInvertedColor.x, 0.75f, 0.00001f);
    CHECK_NEAR(result.fullyInvertedColor.y, 0.5f, 0.00001f);
    CHECK_NEAR(result.fullyInvertedColor.z, 0.25f, 0.00001f);
    CHECK_NEAR(result.strength, 1.0f, 0.00001f);

    // Toggle off → passthrough
    r1.setEnabled(false);
    InvertResult result2 = r1.computePixel(input);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 0.25f, 0.00001f);
    CHECK_NEAR(result2.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result2.color.z, 0.75f, 0.00001f);
    CHECK_NEAR(result2.strength, 0.0f, 0.00001f);

    // Re-enable with partial strength
    r1.setEnabled(true);
    r1.setStrength(0.5f);
    InvertResult result3 = r1.computePixel(input);
    CHECK(result3.valid == true);
    // (0.25, 0.5, 0.75) blended with (0.75, 0.5, 0.25) at 0.5 → (0.5, 0.5, 0.5)
    CHECK_NEAR(result3.color.x, 0.5f, 0.00001f);
    CHECK_NEAR(result3.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result3.color.z, 0.5f, 0.00001f);

    // Full buffer passthrough when disabled
    r1.setEnabled(false);
    std::vector<InvertInput> inputs;
    for (int i = 0; i < 10; ++i) {
        float v = static_cast<float>(i) / 10.0f;
        inputs.push_back({Vec3(v, v * 0.5f, v * 0.25f)});
    }
    std::vector<Vec3> out;
    r1.applyToBuffer(inputs, out);
    CHECK(out.size() == 10);
    for (int i = 0; i < 10; ++i) {
        float v = static_cast<float>(i) / 10.0f;
        CHECK_NEAR(out[i].x, v, 0.00001f);
        CHECK_NEAR(out[i].y, v * 0.5f, 0.00001f);
        CHECK_NEAR(out[i].z, v * 0.25f, 0.00001f);
    }

    // Full buffer with inversion
    r1.setEnabled(true);
    r1.setStrength(1.0f);
    std::vector<Vec3> out2;
    r1.applyToBuffer(inputs, out2);
    CHECK(out2.size() == 10);
    for (int i = 0; i < 10; ++i) {
        float v = static_cast<float>(i) / 10.0f;
        CHECK_NEAR(out2[i].x, 1.0f - v, 0.00001f);
        CHECK_NEAR(out2[i].y, 1.0f - v * 0.5f, 0.00001f);
        CHECK_NEAR(out2[i].z, 1.0f - v * 0.25f, 0.00001f);
    }
}

// ---- Determinism ----
static void test_determinism() {
    printf("-- Determinism --\n");
    InvertConfig cfg;
    cfg.strength = 0.7f;
    InvertRenderer r(cfg);

    InvertInput input;
    input.color = Vec3(0.33f, 0.66f, 0.11f);

    InvertResult r1 = r.computePixel(input);
    InvertResult r2 = r.computePixel(input);

    CHECK_NEAR(r1.color.x, r2.color.x, 0.00001f);
    CHECK_NEAR(r1.color.y, r2.color.y, 0.00001f);
    CHECK_NEAR(r1.color.z, r2.color.z, 0.00001f);
    CHECK_NEAR(r1.strength, r2.strength, 0.00001f);
    CHECK_NEAR(r1.fullyInvertedColor.x, r2.fullyInvertedColor.x, 0.00001f);
    CHECK_NEAR(r1.fullyInvertedColor.y, r2.fullyInvertedColor.y, 0.00001f);
    CHECK_NEAR(r1.fullyInvertedColor.z, r2.fullyInvertedColor.z, 0.00001f);
}

int main() {
    printf("=== Invert System Tests (Step 29t) ===\n\n");

    test_config();
    test_clamp();
    test_invert_channel();
    test_invert_color();
    test_compute_pixel_disabled();
    test_compute_pixel_zero_strength();
    test_compute_pixel_full();
    test_compute_pixel_partial();
    test_compute_pixel_clamping();
    test_apply_to_buffer();
    test_apply_to_buffer_partial();
    test_apply_to_buffer_disabled();
    test_accessors();
    test_full_pipeline();
    test_determinism();

    printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
