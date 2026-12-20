// ============================================================================
// FM Engine — Depth of Field System Tests (Step 29c)
// ============================================================================
#include "rendering/DepthOfField.h"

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
    fm::DOFConfig cfg;
    CHECK_APPROX(cfg.focusDistance, 10.0f, 0.001f, "default focus distance");
    CHECK_APPROX(cfg.focusRange, 2.0f, 0.001f, "default focus range");
    CHECK_APPROX(cfg.maxBlur, 1.0f, 0.001f, "default max blur");
    CHECK(cfg.sampleCount == 16, "default sample count");
    CHECK_APPROX(cfg.cocThreshold, 0.01f, 0.001f, "default coc threshold");
    CHECK(cfg.useHexagonalBokeh, "default hexagonal bokeh");
    CHECK(cfg.enableNearBlur, "default near blur enabled");
    CHECK(cfg.enableFarBlur, "default far blur enabled");
    CHECK(cfg.enabled, "default enabled");
    CHECK_APPROX(cfg.bokehScale, 1.0f, 0.001f, "default bokeh scale");
    CHECK_APPROX(cfg.bokehSoftness, 0.5f, 0.001f, "default bokeh softness");
    CHECK_APPROX(cfg.bokehWeight, 1.0f, 0.001f, "default bokeh weight");
}

// ---- ColorBuffer2D ----
static void test_color_buffer() {
    std::cout << "-- ColorBuffer2D --\n";
    fm::ColorBuffer2D buf(8, 6);
    CHECK(buf.width() == 8, "color buffer width");
    CHECK(buf.height() == 6, "color buffer height");
    CHECK(buf.size() == 48, "color buffer size");

    buf.setPixel(3, 4, fm::Vec3(0.1f, 0.2f, 0.3f));
    fm::Vec3 c = buf.getPixel(3, 4);
    CHECK_APPROX(c.x, 0.1f, 0.001f, "color buffer get pixel x");
    CHECK_APPROX(c.y, 0.2f, 0.001f, "color buffer get pixel y");
    CHECK_APPROX(c.z, 0.3f, 0.001f, "color buffer get pixel z");

    // Out of bounds returns black.
    c = buf.getPixel(-1, 0);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "color buffer oob x");
    c = buf.getPixel(100, 100);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "color buffer oob far");

    // Bilinear sample at exact pixel position.
    fm::ColorBuffer2D buf2(4, 4);
    buf2.setPixel(0, 0, fm::Vec3(0.0f, 0.0f, 0.0f));
    buf2.setPixel(1, 0, fm::Vec3(1.0f, 0.0f, 0.0f));
    buf2.setPixel(0, 1, fm::Vec3(0.0f, 1.0f, 0.0f));
    buf2.setPixel(1, 1, fm::Vec3(1.0f, 1.0f, 0.0f));

    c = buf2.sampleBilinear(0.0f, 0.0f);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "bilinear at 0,0 x");
    CHECK_APPROX(c.y, 0.0f, 0.001f, "bilinear at 0,0 y");

    c = buf2.sampleBilinear(1.0f, 0.0f);
    CHECK_APPROX(c.x, 1.0f, 0.001f, "bilinear at 1,0 x");

    c = buf2.sampleBilinear(0.0f, 1.0f);
    CHECK_APPROX(c.y, 1.0f, 0.001f, "bilinear at 0,1 y");

    c = buf2.sampleBilinear(0.5f, 0.5f);
    CHECK_APPROX(c.x, 0.5f, 0.001f, "bilinear mid x");
    CHECK_APPROX(c.y, 0.5f, 0.001f, "bilinear mid y");

    // Bilinear at half pixel offset.
    c = buf2.sampleBilinear(0.5f, 0.0f);
    CHECK_APPROX(c.x, 0.5f, 0.001f, "bilinear 0.5,0 x");
}

// ---- Circle of Confusion ----
static void test_coc() {
    std::cout << "-- Circle of Confusion --\n";
    fm::DOFConfig cfg;
    cfg.enabled = true;
    cfg.focusDistance = 10.0f;
    cfg.focusRange = 2.0f;
    cfg.maxBlur = 1.0f;
    cfg.cocThreshold = 0.01f;

    // In focus: world depth = 10 (exactly at focus)
    float coc = fm::DOFRenderer::computeCoC(0.5f, 10.0f, cfg);
    CHECK_APPROX(coc, 0.0f, 0.001f, "coc at focus plane");

    // In focus: world depth = 11 (within focus range of 2)
    coc = fm::DOFRenderer::computeCoC(0.5f, 11.0f, cfg);
    CHECK_APPROX(coc, 0.0f, 0.001f, "coc within focus range");

    // In focus: world depth = 9 (within focus range)
    coc = fm::DOFRenderer::computeCoC(0.5f, 9.0f, cfg);
    CHECK_APPROX(coc, 0.0f, 0.001f, "coc within focus range low");

    // Out of focus: world depth = 15
    coc = fm::DOFRenderer::computeCoC(0.5f, 15.0f, cfg);
    CHECK(coc > 0.0f, "coc out of focus > 0");
    CHECK(coc <= cfg.maxBlur, "coc clamped to max blur");

    // Out of focus: world depth = 5
    coc = fm::DOFRenderer::computeCoC(0.5f, 5.0f, cfg);
    CHECK(coc > 0.0f, "coc near out of focus > 0");
    CHECK(coc <= cfg.maxBlur, "coc near clamped to max blur");

    // Disabled config returns 0.
    cfg.enabled = false;
    coc = fm::DOFRenderer::computeCoC(0.5f, 100.0f, cfg);
    CHECK_APPROX(coc, 0.0f, 0.001f, "coc disabled returns 0");
    cfg.enabled = true;

    // Threshold check.
    cfg.focusDistance = 10.0f;
    cfg.focusRange = 2.0f;
    // World depth 12.1: focusDist = 2.1, coc = 0.1/10 = 0.01 (at threshold)
    coc = fm::DOFRenderer::computeCoC(0.5f, 12.1f, cfg);
    CHECK_APPROX(coc, 0.01f, 0.001f, "coc at threshold value");
}

// ---- isInFocus ----
static void test_is_in_focus() {
    std::cout << "-- isInFocus --\n";
    fm::DOFConfig cfg;
    cfg.enabled = true;
    cfg.focusDistance = 10.0f;
    cfg.focusRange = 2.0f;
    cfg.cocThreshold = 0.01f;

    CHECK(fm::DOFRenderer::isInFocus(0.5f, 10.0f, cfg), "in focus at plane");
    CHECK(fm::DOFRenderer::isInFocus(0.5f, 11.0f, cfg), "in focus within range");
    CHECK(fm::DOFRenderer::isInFocus(0.5f, 9.0f, cfg), "in focus within range low");
    CHECK(!fm::DOFRenderer::isInFocus(0.5f, 15.0f, cfg), "not in focus far");
    CHECK(!fm::DOFRenderer::isInFocus(0.5f, 5.0f, cfg), "not in focus near");

    cfg.enabled = false;
    CHECK(fm::DOFRenderer::isInFocus(0.5f, 100.0f, cfg), "in focus when disabled");
}

// ---- Bokeh Samples ----
static void test_bokeh_samples() {
    std::cout << "-- Bokeh Samples --\n";
    fm::DOFConfig cfg;
    fm::DOFRenderer renderer(cfg);

    // Circular bokeh.
    cfg.useHexagonalBokeh = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec2> samples = renderer.generateBokehSamples(2.0f, 8);
    CHECK(samples.size() == 8, "circular bokeh sample count");
    // Each sample should be at radius 2.
    for (const auto& s : samples) {
        float dist = std::sqrt(s.x * s.x + s.y * s.y);
        CHECK_APPROX(dist, 2.0f, 0.1f, "circular bokeh radius");
    }

    // Hexagonal bokeh.
    cfg.useHexagonalBokeh = true;
    renderer.setConfig(cfg);
    samples = renderer.generateBokehSamples(2.0f, 12);
    // 12 samples / 6 = 2 points per side, 12 total.
    CHECK(samples.size() == 12, "hexagonal bokeh sample count");
    for (const auto& s : samples) {
        float dist = std::sqrt(s.x * s.x + s.y * s.y);
        // Should be roughly at radius 2.
        CHECK(dist > 1.5f && dist < 2.5f, "hexagonal bokeh radius");
    }

    // Zero radius returns empty.
    samples = renderer.generateBokehSamples(0.0f, 8);
    CHECK(samples.empty(), "zero radius empty");

    // Below threshold returns empty.
    samples = renderer.generateBokehSamples(0.001f, 8);
    CHECK(samples.empty(), "below threshold empty");

    // Zero sample count returns empty.
    samples = renderer.generateBokehSamples(2.0f, 0);
    CHECK(samples.empty(), "zero samples empty");
}

// ---- Sample Weight ----
static void test_sample_weight() {
    std::cout << "-- Sample Weight --\n";
    // Center sample (dist 0) has full weight.
    float w = fm::DOFRenderer::computeSampleWeight(0.0f, 2.0f, 0.5f);
    CHECK_APPROX(w, 1.0f, 0.001f, "center sample weight");

    // Sample at blur radius has some weight (not zero).
    w = fm::DOFRenderer::computeSampleWeight(2.0f, 2.0f, 0.5f);
    CHECK(w > 0.0f && w < 1.0f, "edge sample weight");

    // Softness affects weight.
    float wSoft = fm::DOFRenderer::computeSampleWeight(1.0f, 2.0f, 0.9f);
    float wHard = fm::DOFRenderer::computeSampleWeight(1.0f, 2.0f, 0.1f);
    CHECK(wSoft > wHard, "softer bokeh gives higher edge weight");
}

// ---- applyBlur ----
static void test_apply_blur() {
    std::cout << "-- applyBlur --\n";
    fm::DOFConfig cfg;
    cfg.enabled = true;
    cfg.focusDistance = 10.0f;
    cfg.focusRange = 2.0f;
    cfg.maxBlur = 1.0f;
    cfg.sampleCount = 8;
    cfg.cocThreshold = 0.01f;
    fm::DOFRenderer renderer(cfg);

    // Create a simple 8x8 color buffer.
    fm::ColorBuffer2D buf(8, 8);
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            buf.setPixel(x, y, fm::Vec3(1.0f, 0.0f, 0.0f));
        }
    }

    // In-focus pixel: no blur.
    fm::DOFInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.depth = 0.5f;
    in.screenX = 4;
    in.screenY = 4;
    in.worldDepth = 10.0f;  // at focus

    fm::DOFResult result = renderer.applyBlur(4, 4, in, buf);
    CHECK(result.valid, "in-focus valid");
    CHECK(result.inFocus, "in-focus in focus");
    CHECK_APPROX(result.coc, 0.0f, 0.001f, "in-focus coc");
    CHECK_APPROX(result.blurAmount, 0.0f, 0.001f, "in-focus blur amount");
    CHECK(result.sampleCount == 0, "in-focus sample count");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "in-focus color preserved x");
    CHECK_APPROX(result.color.y, 0.5f, 0.001f, "in-focus color preserved y");

    // Out-of-focus pixel: blur applied.
    in.worldDepth = 20.0f;  // far out of focus
    result = renderer.applyBlur(4, 4, in, buf);
    CHECK(result.valid, "out-of-focus valid");
    CHECK(!result.inFocus, "out-of-focus not in focus");
    CHECK(result.coc > 0.0f, "out-of-focus coc > 0");
    CHECK(result.blurAmount > 0.0f, "out-of-focus blur amount > 0");
    CHECK(result.sampleCount > 0, "out-of-focus sample count > 0");
    // Blurred color should be the red from the buffer.
    CHECK_APPROX(result.color.x, 1.0f, 0.01f, "out-of-focus blurred color x");
    CHECK_APPROX(result.color.y, 0.0f, 0.01f, "out-of-focus blurred color y");

    // Disabled config: no blur, color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    in.worldDepth = 20.0f;
    result = renderer.applyBlur(4, 4, in, buf);
    CHECK(result.valid, "disabled valid");
    CHECK(result.inFocus, "disabled in focus");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "disabled color preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::DOFConfig cfg;
    cfg.enabled = true;
    cfg.focusDistance = 10.0f;
    cfg.focusRange = 2.0f;
    cfg.maxBlur = 1.0f;
    cfg.sampleCount = 4;
    cfg.cocThreshold = 0.01f;
    fm::DOFRenderer renderer(cfg);

    fm::ColorBuffer2D buf(8, 8);
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            buf.setPixel(x, y, fm::Vec3(1.0f, 0.0f, 0.0f));
        }
    }

    std::vector<fm::DOFInput> inputs;
    for (int i = 0; i < 4; ++i) {
        fm::DOFInput in;
        in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
        in.depth = 0.5f;
        in.screenX = i * 2;
        in.screenY = 4;
        in.worldDepth = (i == 0) ? 10.0f : 20.0f;  // first in focus, rest out
        inputs.push_back(in);
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, buf, outColors);
    CHECK(outColors.size() == 4, "applyToBuffer output size");

    // First pixel in focus — color preserved.
    CHECK_APPROX(outColors[0].x, 0.5f, 0.001f, "applyToBuffer in-focus preserved");
    // Other pixels blurred — should be red from buffer.
    for (int i = 1; i < 4; ++i) {
        CHECK_APPROX(outColors[i].x, 1.0f, 0.01f, "applyToBuffer out-of-focus blurred");
    }
}

// ---- Focus distance ----
static void test_focus_distance() {
    std::cout << "-- Focus Distance --\n";
    fm::DOFConfig cfg;
    fm::DOFRenderer renderer(cfg);
    CHECK_APPROX(renderer.focusDistance(), 10.0f, 0.001f, "default focus distance getter");

    renderer.setFocusDistance(15.0f);
    CHECK_APPROX(renderer.focusDistance(), 15.0f, 0.001f, "set focus distance");

    // Changing focus distance affects CoC.
    cfg.focusDistance = 5.0f;
    cfg.focusRange = 1.0f;
    cfg.maxBlur = 1.0f;
    cfg.cocThreshold = 0.01f;
    fm::DOFRenderer r2(cfg);
    float coc = fm::DOFRenderer::computeCoC(0.5f, 10.0f, r2.config());
    CHECK(coc > 0.0f, "focus distance change affects CoC");
}

// ---- Blur Radius ----
static void test_blur_radius() {
    std::cout << "-- Blur Radius --\n";
    fm::DOFConfig cfg;
    cfg.maxBlur = 2.0f;
    cfg.bokehScale = 1.5f;
    float r = fm::DOFRenderer::getBlurRadius(0.5f, cfg);
    CHECK_APPROX(r, 1.5f, 0.001f, "blur radius calc");  // 0.5 * 2.0 * 1.5

    // Zero CoC gives zero blur.
    r = fm::DOFRenderer::getBlurRadius(0.0f, cfg);
    CHECK_APPROX(r, 0.0f, 0.001f, "zero coc zero blur");
}

// ---- Near/Far Blur ----
static void test_near_far_blur() {
    std::cout << "-- Near/Far Blur --\n";
    fm::DOFConfig cfg;
    cfg.enabled = true;
    cfg.focusDistance = 10.0f;
    cfg.focusRange = 2.0f;

    CHECK(fm::DOFRenderer::shouldBlurNear(5.0f, cfg), "should blur near");
    CHECK(!fm::DOFRenderer::shouldBlurNear(10.0f, cfg), "should not blur at focus");
    CHECK(!fm::DOFRenderer::shouldBlurNear(15.0f, cfg), "should not blur far as near");

    CHECK(fm::DOFRenderer::shouldBlurFar(15.0f, cfg), "should blur far");
    CHECK(!fm::DOFRenderer::shouldBlurFar(10.0f, cfg), "should not blur at focus as far");
    CHECK(!fm::DOFRenderer::shouldBlurFar(5.0f, cfg), "should not blur near as far");

    // Disabled.
    cfg.enabled = false;
    CHECK(!fm::DOFRenderer::shouldBlurNear(5.0f, cfg), "disabled no near blur");
    CHECK(!fm::DOFRenderer::shouldBlurFar(15.0f, cfg), "disabled no far blur");

    // Disabled flags.
    cfg.enabled = true;
    cfg.enableNearBlur = false;
    CHECK(!fm::DOFRenderer::shouldBlurNear(5.0f, cfg), "no near blur when flag disabled");
    cfg.enableNearBlur = true;
    cfg.enableFarBlur = false;
    CHECK(!fm::DOFRenderer::shouldBlurFar(15.0f, cfg), "no far blur when flag disabled");
}

// ---- Blur actually blurs ----
static void test_blur_blurring() {
    std::cout << "-- Blur Blurring --\n";
    fm::DOFConfig cfg;
    cfg.enabled = true;
    cfg.focusDistance = 10.0f;
    cfg.focusRange = 2.0f;
    cfg.maxBlur = 3.0f;
    cfg.sampleCount = 8;
    cfg.cocThreshold = 0.01f;
    cfg.bokehWeight = 1.0f;
    fm::DOFRenderer renderer(cfg);

    // Create buffer with a bright center and dark surroundings.
    fm::ColorBuffer2D buf(10, 10);
    for (int x = 0; x < 10; ++x) {
        for (int y = 0; y < 10; ++y) {
            buf.setPixel(x, y, fm::Vec3(0.0f, 0.0f, 0.0f));
        }
    }
    // Bright pixel at center.
    buf.setPixel(5, 5, fm::Vec3(1.0f, 1.0f, 1.0f));

    // Out-of-focus pixel at center — should be blurred (average of neighbors).
    fm::DOFInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.depth = 0.5f;
    in.screenX = 5;
    in.screenY = 5;
    in.worldDepth = 20.0f;  // far out of focus

    fm::DOFResult result = renderer.applyBlur(5, 5, in, buf);
    CHECK(!result.inFocus, "blur test not in focus");
    // Blurred color should be less than the center brightness (averaged with dark).
    CHECK(result.color.x < 1.0f, "blur reduces bright center");
    CHECK(result.color.x > 0.0f, "blur picks up bright neighbor");

    // In-focus pixel at center — no blur, color preserved.
    in.worldDepth = 10.0f;
    result = renderer.applyBlur(5, 5, in, buf);
    CHECK(result.inFocus, "in-focus blur test in focus");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "in-focus color preserved");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::DOFConfig cfg;
    cfg.enabled = true;
    cfg.focusDistance = 5.0f;
    cfg.focusRange = 1.0f;
    cfg.maxBlur = 2.0f;
    cfg.sampleCount = 6;
    cfg.cocThreshold = 0.01f;
    fm::DOFRenderer renderer(cfg);

    // Create a gradient color buffer.
    fm::ColorBuffer2D buf(16, 16);
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            float v = x / 15.0f;
            buf.setPixel(x, y, fm::Vec3(v, 0.0f, 0.0f));
        }
    }

    // Create inputs with varying depths.
    std::vector<fm::DOFInput> inputs;
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            fm::DOFInput in;
            in.color = buf.getPixel(x, y);
            in.depth = x / 15.0f;
            in.screenX = x;
            in.screenY = y;
            // World depth varies: near at x=0, far at x=15.
            in.worldDepth = x;
            inputs.push_back(in);
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, buf, outColors);
    CHECK(outColors.size() == 256, "full pipeline output size");

    // The pixel at worldDepth=5 should be in focus.
    int idx5 = 5 * 16 + 0;
    // Pixel at x=5 has worldDepth=5, should be in focus (within range of 5±1).
    fm::DOFResult r5 = renderer.applyBlur(5, 0, inputs[idx5], buf);
    CHECK(r5.inFocus, "full pipeline in focus at focus distance");

    // Pixel at worldDepth=15 should be out of focus.
    int idx15 = 15 * 16 + 0;
    fm::DOFResult r15 = renderer.applyBlur(15, 0, inputs[idx15], buf);
    CHECK(!r15.inFocus, "full pipeline out of focus far");
    CHECK(r15.coc > 0.0f, "full pipeline coc far > 0");

    // Pixel at worldDepth=0 should be out of focus.
    int idx0 = 0;
    fm::DOFResult r0 = renderer.applyBlur(0, 0, inputs[idx0], buf);
    CHECK(!r0.inFocus, "full pipeline out of focus near");
}

int main() {
    std::cout << "=== Depth of Field System Tests (Step 29c) ===\n\n";
    test_config();
    test_color_buffer();
    test_coc();
    test_is_in_focus();
    test_bokeh_samples();
    test_sample_weight();
    test_apply_blur();
    test_apply_to_buffer();
    test_focus_distance();
    test_blur_radius();
    test_near_far_blur();
    test_blur_blurring();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
