// ============================================================================
// FM Engine — Color Balance System Tests (Step 29n)
// ============================================================================
#include "rendering/ColorBalance.h"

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
    fm::ColorBalanceConfig cfg;
    CHECK_APPROX(cfg.redShadow, 1.0f, 0.001f, "default red shadow");
    CHECK_APPROX(cfg.greenShadow, 1.0f, 0.001f, "default green shadow");
    CHECK_APPROX(cfg.blueShadow, 1.0f, 0.001f, "default blue shadow");
    CHECK_APPROX(cfg.redMidtone, 1.0f, 0.001f, "default red midtone");
    CHECK_APPROX(cfg.greenMidtone, 1.0f, 0.001f, "default green midtone");
    CHECK_APPROX(cfg.blueMidtone, 1.0f, 0.001f, "default blue midtone");
    CHECK_APPROX(cfg.redHighlight, 1.0f, 0.001f, "default red highlight");
    CHECK_APPROX(cfg.greenHighlight, 1.0f, 0.001f, "default green highlight");
    CHECK_APPROX(cfg.blueHighlight, 1.0f, 0.001f, "default blue highlight");
    CHECK_APPROX(cfg.shadowToMidtone, 0.25f, 0.001f, "default shadow-mid boundary");
    CHECK_APPROX(cfg.midtoneToHighlight, 0.75f, 0.001f, "default mid-high boundary");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Luminance ----
static void test_luminance() {
    std::cout << "-- Luminance --\n";
    CHECK_APPROX(fm::ColorBalanceRenderer::computeLuminance(fm::Vec3(0,0,0)),
                 0.0f, 0.001f, "black luminance");
    CHECK_APPROX(fm::ColorBalanceRenderer::computeLuminance(fm::Vec3(1,1,1)),
                 1.0f, 0.001f, "white luminance");
    CHECK_APPROX(fm::ColorBalanceRenderer::computeLuminance(fm::Vec3(1,0,0)),
                 0.2126f, 0.001f, "red luminance");
    CHECK_APPROX(fm::ColorBalanceRenderer::computeLuminance(fm::Vec3(0,1,0)),
                 0.7152f, 0.001f, "green luminance");
    CHECK_APPROX(fm::ColorBalanceRenderer::computeLuminance(fm::Vec3(0,0,1)),
                 0.0722f, 0.001f, "blue luminance");
    CHECK_APPROX(fm::ColorBalanceRenderer::computeLuminance(fm::Vec3(0.5,0.5,0.5)),
                 0.5f, 0.001f, "mid-gray luminance");
}

// ---- Tone weights ----
static void test_tone_weights() {
    std::cout << "-- Tone Weights --\n";
    // At luminance=0: pure shadow (shadow=1, mid=0, high=0).
    fm::Vec3 w = fm::ColorBalanceRenderer::computeToneWeights(0.0f, 0.25f, 0.75f);
    CHECK_APPROX(w.x, 1.0f, 0.001f, "zero luminance shadow weight");
    CHECK_APPROX(w.y, 0.0f, 0.001f, "zero luminance midtone weight");
    CHECK_APPROX(w.z, 0.0f, 0.001f, "zero luminance highlight weight");

    // At luminance=0.1 (in shadow range): shadow = 1-0.1/0.25 = 0.6, midtone = 0.4.
    w = fm::ColorBalanceRenderer::computeToneWeights(0.1f, 0.25f, 0.75f);
    CHECK_APPROX(w.x, 0.6f, 0.001f, "shadow range shadow weight");
    CHECK_APPROX(w.y, 0.4f, 0.001f, "shadow range midtone weight");
    CHECK_APPROX(w.z, 0.0f, 0.001f, "shadow range highlight weight");

    // At luminance=0.25 (shadow boundary): shadow=0, midtone=1.
    w = fm::ColorBalanceRenderer::computeToneWeights(0.25f, 0.25f, 0.75f);
    CHECK_APPROX(w.x, 0.0f, 0.001f, "shadow boundary shadow weight");
    CHECK_APPROX(w.y, 1.0f, 0.001f, "shadow boundary midtone weight");
    CHECK_APPROX(w.z, 0.0f, 0.001f, "shadow boundary highlight weight");

    // At luminance=0.5 (midtone range): midtone=1.
    w = fm::ColorBalanceRenderer::computeToneWeights(0.5f, 0.25f, 0.75f);
    CHECK_APPROX(w.x, 0.0f, 0.001f, "midtone range shadow weight");
    CHECK_APPROX(w.y, 1.0f, 0.001f, "midtone range midtone weight");
    CHECK_APPROX(w.z, 0.0f, 0.001f, "midtone range highlight weight");

    // At luminance=0.75 (highlight boundary): midtone=1.
    w = fm::ColorBalanceRenderer::computeToneWeights(0.75f, 0.25f, 0.75f);
    CHECK_APPROX(w.y, 1.0f, 0.001f, "highlight boundary midtone weight");

    // At luminance=0.9 (in highlight range): highlight = (0.9-0.75)/0.25 = 0.6.
    w = fm::ColorBalanceRenderer::computeToneWeights(0.9f, 0.25f, 0.75f);
    CHECK_APPROX(w.x, 0.0f, 0.001f, "highlight range shadow weight");
    CHECK_APPROX(w.y, 0.4f, 0.001f, "highlight range midtone weight");
    CHECK_APPROX(w.z, 0.6f, 0.001f, "highlight range highlight weight");

    // At luminance=1.0: pure highlight.
    w = fm::ColorBalanceRenderer::computeToneWeights(1.0f, 0.25f, 0.75f);
    CHECK_APPROX(w.x, 0.0f, 0.001f, "one luminance shadow weight");
    CHECK_APPROX(w.y, 0.0f, 0.001f, "one luminance midtone weight");
    CHECK_APPROX(w.z, 1.0f, 0.001f, "one luminance highlight weight");

    // Weights sum to 1.0.
    for (float lum = 0.0f; lum <= 1.0f; lum += 0.05f) {
        fm::Vec3 w2 = fm::ColorBalanceRenderer::computeToneWeights(
            lum, 0.25f, 0.75f);
        float sum = w2.x + w2.y + w2.z;
        CHECK_APPROX(sum, 1.0f, 0.001f, "weights sum to 1");
    }
}

// ---- Blend gains ----
static void test_blend_gains() {
    std::cout << "-- Blend Gains --\n";
    // All weights equal: average of gains.
    fm::Vec3 g = fm::ColorBalanceRenderer::blendGains(
        fm::Vec3(1, 1, 1),
        fm::Vec3(2, 2, 2),
        fm::Vec3(3, 3, 3),
        fm::Vec3(0.333f, 0.333f, 0.334f));
    CHECK_APPROX(g.x, 2.0f, 0.01f, "blend gains x average");
    CHECK_APPROX(g.y, 2.0f, 0.01f, "blend gains y average");
    CHECK_APPROX(g.z, 2.0f, 0.01f, "blend gains z average");

    // Pure shadow weight: shadow gains only.
    g = fm::ColorBalanceRenderer::blendGains(
        fm::Vec3(1.5f, 0.5f, 2.0f),
        fm::Vec3(1.0f, 1.0f, 1.0f),
        fm::Vec3(1.0f, 1.0f, 1.0f),
        fm::Vec3(1.0f, 0.0f, 0.0f));
    CHECK_APPROX(g.x, 1.5f, 0.001f, "blend shadow only x");
    CHECK_APPROX(g.y, 0.5f, 0.001f, "blend shadow only y");
    CHECK_APPROX(g.z, 2.0f, 0.001f, "blend shadow only z");

    // Pure highlight weight: highlight gains only.
    g = fm::ColorBalanceRenderer::blendGains(
        fm::Vec3(1.0f, 1.0f, 1.0f),
        fm::Vec3(1.0f, 1.0f, 1.0f),
        fm::Vec3(0.5f, 1.5f, 2.0f),
        fm::Vec3(0.0f, 0.0f, 1.0f));
    CHECK_APPROX(g.x, 0.5f, 0.001f, "blend highlight only x");
    CHECK_APPROX(g.y, 1.5f, 0.001f, "blend highlight only y");
    CHECK_APPROX(g.z, 2.0f, 0.001f, "blend highlight only z");
}

// ---- Clamp channel ----
static void test_clamp_channel() {
    std::cout << "-- Clamp Channel --\n";
    CHECK_APPROX(fm::ColorBalanceRenderer::clampChannel(0.0f), 0.0f, 0.001f, "clamp 0");
    CHECK_APPROX(fm::ColorBalanceRenderer::clampChannel(0.5f), 0.5f, 0.001f, "clamp 0.5");
    CHECK_APPROX(fm::ColorBalanceRenderer::clampChannel(1.0f), 1.0f, 0.001f, "clamp 1");
    CHECK_APPROX(fm::ColorBalanceRenderer::clampChannel(-0.5f), 0.0f, 0.001f, "clamp negative");
    CHECK_APPROX(fm::ColorBalanceRenderer::clampChannel(1.5f), 1.0f, 0.001f, "clamp > 1");
}

// ---- computePixel: default (no change) ----
static void test_compute_pixel_default() {
    std::cout << "-- computePixel Default --\n";
    fm::ColorBalanceRenderer renderer;

    fm::ColorBalanceInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);

    fm::ColorBalanceResult result = renderer.computePixel(in);
    CHECK(result.valid, "default valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "default red unchanged");
    CHECK_APPROX(result.color.y, 0.4f, 0.001f, "default green unchanged");
    CHECK_APPROX(result.color.z, 0.2f, 0.001f, "default blue unchanged");
    CHECK_APPROX(result.effectiveGain.x, 1.0f, 0.001f, "default gain x");
    CHECK_APPROX(result.effectiveGain.y, 1.0f, 0.001f, "default gain y");
    CHECK_APPROX(result.effectiveGain.z, 1.0f, 0.001f, "default gain z");
    CHECK_APPROX(result.luminance,
                 fm::ColorBalanceRenderer::computeLuminance(fm::Vec3(0.8f, 0.4f, 0.2f)),
                 0.001f, "default luminance");
}

// ---- computePixel: red boost in highlights ----
static void test_compute_pixel_red_highlight() {
    std::cout << "-- computePixel Red Highlight --\n";
    fm::ColorBalanceConfig cfg;
    cfg.redHighlight = 2.0f;
    fm::ColorBalanceRenderer renderer(cfg);

    // (0.8,0.8,0.8): luminance=0.8, highlight weight=(0.8-0.75)/0.25=0.2, midtone=0.8.
    // effective red = 1.0*0 + 1.0*0.8 + 2.0*0.2 = 1.2.
    fm::ColorBalanceInput in;
    in.color = fm::Vec3(0.8f, 0.8f, 0.8f);

    fm::ColorBalanceResult result = renderer.computePixel(in);
    CHECK(result.valid, "red highlight valid");
    CHECK_APPROX(result.highlightWeight, 0.2f, 0.001f, "red highlight weight");
    CHECK_APPROX(result.effectiveGain.x, 1.2f, 0.001f, "red highlight gain");
    CHECK_APPROX(result.color.x, 0.96f, 0.001f, "red highlight 0.8*1.2=0.96");
    CHECK_APPROX(result.color.y, 0.8f, 0.001f, "green highlight unchanged");
    CHECK_APPROX(result.color.z, 0.8f, 0.001f, "blue highlight unchanged");
}

// ---- computePixel: blue boost in shadows ----
static void test_compute_pixel_blue_shadow() {
    std::cout << "-- computePixel Blue Shadow --\n";
    fm::ColorBalanceConfig cfg;
    cfg.blueShadow = 1.5f;
    fm::ColorBalanceRenderer renderer(cfg);

    // (0.1,0.1,0.1): luminance=0.1, shadow weight=1-0.1/0.25=0.6, midtone=0.4.
    // effective blue = 1.5*0.6 + 1.0*0.4 = 1.3.
    fm::ColorBalanceInput in;
    in.color = fm::Vec3(0.1f, 0.1f, 0.1f);

    fm::ColorBalanceResult result = renderer.computePixel(in);
    CHECK(result.valid, "blue shadow valid");
    CHECK_APPROX(result.shadowWeight, 0.6f, 0.001f, "blue shadow weight");
    CHECK_APPROX(result.effectiveGain.z, 1.3f, 0.001f, "blue shadow gain");
    CHECK_APPROX(result.color.z, 0.13f, 0.001f, "blue shadow 0.1*1.3=0.13");
    CHECK_APPROX(result.color.x, 0.1f, 0.001f, "red shadow unchanged");
    CHECK_APPROX(result.color.y, 0.1f, 0.001f, "green shadow unchanged");
}

// ---- computePixel: midtone green ----
static void test_compute_pixel_midtone_green() {
    std::cout << "-- computePixel Midtone Green --\n";
    fm::ColorBalanceConfig cfg;
    cfg.greenMidtone = 1.5f;
    fm::ColorBalanceRenderer renderer(cfg);

    // (0.5,0.5,0.5): luminance=0.5, midtone=1.0.
    // effective green = 1.5*1.0 = 1.5.
    fm::ColorBalanceInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);

    fm::ColorBalanceResult result = renderer.computePixel(in);
    CHECK(result.valid, "midtone green valid");
    CHECK_APPROX(result.midtoneWeight, 1.0f, 0.001f, "midtone green weight");
    CHECK_APPROX(result.effectiveGain.y, 1.5f, 0.001f, "midtone green gain");
    CHECK_APPROX(result.color.y, 0.75f, 0.001f, "midtone green 0.5*1.5=0.75");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "midtone red unchanged");
    CHECK_APPROX(result.color.z, 0.5f, 0.001f, "midtone blue unchanged");
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    std::cout << "-- computePixel Disabled --\n";
    fm::ColorBalanceConfig cfg;
    cfg.redHighlight = 2.0f;
    cfg.blueShadow = 1.5f;
    cfg.enabled = false;
    fm::ColorBalanceRenderer renderer(cfg);

    fm::ColorBalanceInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);

    fm::ColorBalanceResult result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "disabled red preserved");
    CHECK_APPROX(result.color.y, 0.4f, 0.001f, "disabled green preserved");
    CHECK_APPROX(result.color.z, 0.2f, 0.001f, "disabled blue preserved");
    CHECK_APPROX(result.effectiveGain.x, 1.0f, 0.001f, "disabled gain x = 1");
    CHECK_APPROX(result.effectiveGain.y, 1.0f, 0.001f, "disabled gain y = 1");
    CHECK_APPROX(result.effectiveGain.z, 1.0f, 0.001f, "disabled gain z = 1");
}

// ---- computePixel: overflow clamping ----
static void test_compute_pixel_overflow() {
    std::cout << "-- computePixel Overflow --\n";
    fm::ColorBalanceConfig cfg;
    cfg.redHighlight = 3.0f;
    fm::ColorBalanceRenderer renderer(cfg);

    // (0.9,0.9,0.9): luminance=0.9, highlight weight=(0.9-0.75)/0.25=0.6, midtone=0.4.
    // effective red = 1.0*0.4 + 3.0*0.6 = 2.2. red = 0.9*2.2=1.98, clamped to 1.0.
    fm::ColorBalanceInput in;
    in.color = fm::Vec3(0.9f, 0.9f, 0.9f);

    fm::ColorBalanceResult result = renderer.computePixel(in);
    CHECK(result.valid, "overflow valid");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "overflow red clamped to 1");
    CHECK_APPROX(result.color.y, 0.9f, 0.001f, "overflow green unchanged");
    CHECK_APPROX(result.color.z, 0.9f, 0.001f, "overflow blue unchanged");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::ColorBalanceConfig cfg;
    cfg.redHighlight = 1.5f;
    cfg.greenShadow = 0.7f;
    cfg.blueMidtone = 1.3f;
    fm::ColorBalanceRenderer renderer(cfg);

    std::vector<fm::ColorBalanceInput> inputs(3);
    inputs[0].color = fm::Vec3(0.8f, 0.8f, 0.8f);   // bright
    inputs[1].color = fm::Vec3(0.1f, 0.1f, 0.1f);   // dark
    inputs[2].color = fm::Vec3(0.5f, 0.5f, 0.5f);   // mid

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 3, "applyToBuffer size");

    // Bright (0.8,0.8,0.8): luminance=0.8, highlight weight=0.2, midtone=0.8.
    // effective red = 1.0*0.8 + 1.5*0.2 = 1.1. red = 0.8*1.1 = 0.88.
    CHECK_APPROX(outColors[0].x, 0.88f, 0.001f, "buffer bright red");
    CHECK_APPROX(outColors[0].y, 0.8f, 0.001f, "buffer bright green");

    // Dark (0.1,0.1,0.1): luminance=0.1, shadow=0.6, midtone=0.4.
    // effective green = 0.7*0.6 + 1.0*0.4 = 0.82. green = 0.1*0.82 = 0.082.
    CHECK_APPROX(outColors[1].y, 0.082f, 0.001f, "buffer dark green");

    // Mid (0.5,0.5,0.5): luminance=0.5, midtone=1.0.
    // effective blue = 1.3*1.0 = 1.3. blue = 0.5*1.3 = 0.65.
    CHECK_APPROX(outColors[2].z, 0.65f, 0.001f, "buffer mid blue");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2;
    renderer.applyToBuffer(inputs, out2);
    for (int i = 0; i < 3; ++i) {
        CHECK_APPROX(out2[i].x, inputs[i].color.x, 0.001f, "disabled buffer passthrough");
    }
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::ColorBalanceRenderer renderer;

    CHECK_APPROX(renderer.redShadow(), 1.0f, 0.001f, "default redShadow");
    CHECK_APPROX(renderer.greenMidtone(), 1.0f, 0.001f, "default greenMidtone");
    CHECK_APPROX(renderer.blueHighlight(), 1.0f, 0.001f, "default blueHighlight");
    CHECK_APPROX(renderer.shadowToMidtone(), 0.25f, 0.001f, "default shadowToMidtone");
    CHECK_APPROX(renderer.midtoneToHighlight(), 0.75f, 0.001f, "default midtoneToHighlight");
    CHECK(renderer.isEnabled(), "default enabled");

    renderer.setRedShadow(1.5f);
    renderer.setGreenShadow(0.5f);
    renderer.setBlueShadow(2.0f);
    CHECK_APPROX(renderer.redShadow(), 1.5f, 0.001f, "set redShadow");
    CHECK_APPROX(renderer.greenShadow(), 0.5f, 0.001f, "set greenShadow");
    CHECK_APPROX(renderer.blueShadow(), 2.0f, 0.001f, "set blueShadow");

    renderer.setRedMidtone(1.2f);
    renderer.setGreenMidtone(0.8f);
    renderer.setBlueMidtone(1.5f);
    CHECK_APPROX(renderer.redMidtone(), 1.2f, 0.001f, "set redMidtone");
    CHECK_APPROX(renderer.greenMidtone(), 0.8f, 0.001f, "set greenMidtone");
    CHECK_APPROX(renderer.blueMidtone(), 1.5f, 0.001f, "set blueMidtone");

    renderer.setRedHighlight(0.5f);
    renderer.setGreenHighlight(2.0f);
    renderer.setBlueHighlight(1.0f);
    CHECK_APPROX(renderer.redHighlight(), 0.5f, 0.001f, "set redHighlight");
    CHECK_APPROX(renderer.greenHighlight(), 2.0f, 0.001f, "set greenHighlight");
    CHECK_APPROX(renderer.blueHighlight(), 1.0f, 0.001f, "set blueHighlight");

    renderer.setShadowToMidtone(0.3f);
    renderer.setMidtoneToHighlight(0.7f);
    CHECK_APPROX(renderer.shadowToMidtone(), 0.3f, 0.001f, "set shadowToMidtone");
    CHECK_APPROX(renderer.midtoneToHighlight(), 0.7f, 0.001f, "set midtoneToHighlight");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "setEnabled false");
    renderer.setEnabled(true);
    CHECK(renderer.isEnabled(), "setEnabled true");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::ColorBalanceConfig cfg;
    cfg.redHighlight = 1.5f;
    cfg.greenShadow = 0.7f;
    cfg.blueMidtone = 1.3f;
    fm::ColorBalanceRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::ColorBalanceInput> inputs(w * h);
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

    // Pixel at (7,7): color = (0.875, 0.875, 0.5), luminance = 0.848.
    // In highlight range (> 0.75): highlight weight = (0.848-0.75)/0.25 = 0.392.
    int idx_bright = 7 * w + 7;
    fm::ColorBalanceResult brightRes = renderer.computePixel(inputs[idx_bright]);
    CHECK(brightRes.highlightWeight > 0.3f, "full pipeline bright pixel is highlight");
    CHECK(brightRes.effectiveGain.x > 1.1f, "full pipeline bright red boosted");

    // Pixel at (0,0): color = (0, 0, 0.5), luminance = 0.036.
    // In shadow range (< 0.25): shadow weight = 1 - 0.036/0.25 = 0.856.
    int idx_dark = 0;
    fm::ColorBalanceResult darkRes = renderer.computePixel(inputs[idx_dark]);
    CHECK(darkRes.shadowWeight > 0.8f, "full pipeline dark pixel is shadow");
    CHECK(darkRes.effectiveGain.y < 0.8f, "full pipeline dark green reduced");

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
    std::cout << "=== Color Balance System Tests (Step 29n) ===\n\n";
    test_config();
    test_luminance();
    test_tone_weights();
    test_blend_gains();
    test_clamp_channel();
    test_compute_pixel_default();
    test_compute_pixel_red_highlight();
    test_compute_pixel_blue_shadow();
    test_compute_pixel_midtone_green();
    test_compute_pixel_disabled();
    test_compute_pixel_overflow();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
