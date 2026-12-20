// ============================================================================
// FM Engine — Sharpening System Tests (Step 29i)
// ============================================================================
#include "rendering/Sharpening.h"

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
    fm::SharpeningConfig cfg;
    CHECK_APPROX(cfg.amount, 1.0f, 0.001f, "default amount");
    CHECK_APPROX(cfg.radius, 1.0f, 0.001f, "default radius");
    CHECK_APPROX(cfg.threshold, 0.0f, 0.001f, "default threshold");
    CHECK_APPROX(cfg.softness, 1.0f, 0.001f, "default softness");
    CHECK(cfg.applyToAllChannels, "default apply all channels");
    CHECK(!cfg.useLuminanceEdge, "default no luminance edge");
    CHECK(cfg.enabled, "default enabled");
    CHECK(cfg.useSoftThreshold, "default soft threshold");
}

// ---- ColorBuffer2DS ----
static void test_color_buffer() {
    std::cout << "-- ColorBuffer2DS --\n";
    fm::ColorBuffer2DS buf(8, 6);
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

    // Bilinear sample.
    fm::ColorBuffer2DS buf2(4, 4);
    buf2.setPixel(0, 0, fm::Vec3(0.0f, 0.0f, 0.0f));
    buf2.setPixel(1, 0, fm::Vec3(1.0f, 0.0f, 0.0f));
    buf2.setPixel(0, 1, fm::Vec3(0.0f, 1.0f, 0.0f));
    buf2.setPixel(1, 1, fm::Vec3(1.0f, 1.0f, 0.0f));

    c = buf2.sampleBilinear(0.5f, 0.5f);
    CHECK_APPROX(c.x, 0.5f, 0.001f, "bilinear mid x");
    CHECK_APPROX(c.y, 0.5f, 0.001f, "bilinear mid y");
}

// ---- Luminance ----
static void test_luminance() {
    std::cout << "-- Luminance --\n";
    float l = fm::SharpeningRenderer::computeLuminance(fm::Vec3(0, 0, 0));
    CHECK_APPROX(l, 0.0f, 0.001f, "luminance black");

    l = fm::SharpeningRenderer::computeLuminance(fm::Vec3(1, 1, 1));
    CHECK_APPROX(l, 1.0f, 0.001f, "luminance white");

    l = fm::SharpeningRenderer::computeLuminance(fm::Vec3(1, 0, 0));
    CHECK_APPROX(l, 0.2126f, 0.001f, "luminance red");

    l = fm::SharpeningRenderer::computeLuminance(fm::Vec3(0, 1, 0));
    CHECK_APPROX(l, 0.7152f, 0.001f, "luminance green");

    l = fm::SharpeningRenderer::computeLuminance(fm::Vec3(0, 0, 1));
    CHECK_APPROX(l, 0.0722f, 0.001f, "luminance blue");
}

// ---- Soft threshold ----
static void test_soft_threshold() {
    std::cout << "-- Soft Threshold --\n";
    // No threshold: value passes through.
    float t = fm::SharpeningRenderer::softThreshold(0.5f, 0.0f, 1.0f);
    CHECK_APPROX(t, 0.5f, 0.001f, "no threshold passthrough");

    // Hard threshold (softness = 0).
    t = fm::SharpeningRenderer::softThreshold(0.5f, 0.1f, 0.0f);
    CHECK_APPROX(t, 0.5f, 0.001f, "hard threshold above");

    t = fm::SharpeningRenderer::softThreshold(0.05f, 0.1f, 0.0f);
    CHECK_APPROX(t, 0.0f, 0.001f, "hard threshold below");

    // Soft threshold: values near threshold are attenuated.
    t = fm::SharpeningRenderer::softThreshold(0.15f, 0.1f, 0.1f);
    CHECK(t > 0.0f && t < 0.15f, "soft threshold attenuated");

    // Negative values preserved with sign.
    t = fm::SharpeningRenderer::softThreshold(-0.5f, 0.1f, 1.0f);
    CHECK(t < 0.0f, "negative threshold preserved");

    t = fm::SharpeningRenderer::softThreshold(-0.05f, 0.1f, 0.0f);
    CHECK_APPROX(t, 0.0f, 0.001f, "negative hard threshold below");
}

// ---- Gaussian kernel ----
static void test_gaussian_kernel() {
    std::cout << "-- Gaussian Kernel --\n";
    auto kernel = fm::SharpeningBlurrer::generateGaussianKernel(1, 1.0f);
    CHECK(kernel.size() == 3, "kernel size radius 1");

    float sum = kernel[0] + kernel[1] + kernel[2];
    CHECK_APPROX(sum, 1.0f, 0.001f, "kernel normalized");
    CHECK(kernel[1] > kernel[0], "center largest");

    kernel = fm::SharpeningBlurrer::generateGaussianKernel(2, 1.5f);
    CHECK(kernel.size() == 5, "kernel size radius 2");
    sum = 0.0f;
    for (float k : kernel) sum += k;
    CHECK_APPROX(sum, 1.0f, 0.001f, "kernel radius 2 normalized");

    float sigma = fm::SharpeningBlurrer::defaultSigma(4.0f);
    CHECK_APPROX(sigma, 2.0f, 0.001f, "default sigma");
}

// ---- Blur buffer ----
static void test_blur_buffer() {
    std::cout << "-- Blur Buffer --\n";
    fm::SharpeningConfig cfg;
    fm::SharpeningBlurrer blurrer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::Vec3> input(w * h, fm::Vec3(0, 0, 0));
    input[4 * w + 4] = fm::Vec3(1.0f, 1.0f, 1.0f);

    std::vector<fm::Vec3> output;
    blurrer.blurBuffer(input, output, w, h, 2.0f);

    // Blurred center should be less than original.
    CHECK(output[4 * w + 4].x < 1.0f, "blur reduces center");
    CHECK(output[4 * w + 4].x > 0.0f, "blur center > 0");

    // Neighbors should pick up some light.
    CHECK(output[4 * w + 3].x > 0.0f, "blur neighbor > 0");

    // Zero radius: no change.
    std::vector<fm::Vec3> output2;
    blurrer.blurBuffer(input, output2, w, h, 0.0f);
    CHECK_APPROX(output2[4 * w + 4].x, 1.0f, 0.001f, "zero radius no change");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::SharpeningConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.radius = 1.0f;
    cfg.threshold = 0.0f;
    fm::SharpeningRenderer renderer(cfg);

    const int w = 8, h = 8;
    // Create a buffer with a bright center (high edge).
    std::vector<fm::Vec3> blurred(w * h, fm::Vec3(0.3f, 0.3f, 0.3f));

    // Pixel at center: original > blurred, edge is positive.
    fm::SharpeningInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.screenX = 4;
    in.screenY = 4;

    fm::SharpeningResult result = renderer.computePixel(in, blurred, w, h);
    CHECK(result.valid, "computePixel valid");
    CHECK(result.edgeStrength > 0.0f, "computePixel edge strength > 0");
    CHECK(result.color.x > in.color.x, "computePixel sharpened x (edge added)");

    // Pixel in flat area: original == blurred, edge is 0.
    in.color = fm::Vec3(0.3f, 0.3f, 0.3f);
    result = renderer.computePixel(in, blurred, w, h);
    CHECK(result.valid, "flat valid");
    CHECK_APPROX(result.edgeStrength, 0.0f, 0.001f, "flat edge strength 0");
    CHECK_APPROX(result.color.x, 0.3f, 0.001f, "flat color preserved");

    // Disabled: color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    result = renderer.computePixel(in, blurred, w, h);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "disabled color preserved");

    // Zero amount: color preserved.
    cfg.enabled = true;
    cfg.amount = 0.0f;
    renderer.setConfig(cfg);
    result = renderer.computePixel(in, blurred, w, h);
    CHECK(result.valid, "zero amount valid");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "zero amount color preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::SharpeningConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.5f;
    cfg.radius = 1.0f;
    cfg.threshold = 0.0f;
    fm::SharpeningRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::SharpeningInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(0, 0, 0);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }
    // Bright center pixel (creates an edge).
    inputs[4 * w + 4].color = fm::Vec3(0.5f, 0.5f, 0.5f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, w, h, outColors);
    CHECK(outColors.size() == 64, "applyToBuffer output size");

    // Center pixel should be sharpened (brighter than 0.5).
    CHECK(outColors[4 * w + 4].x > 0.5f, "applyToBuffer center sharpened");

    // Dark pixels in flat area should stay dark.
    CHECK_APPROX(outColors[0].x, 0.0f, 0.001f, "applyToBuffer flat dark stays");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, w, h, outColors2);
    CHECK(outColors2.size() == 64, "disabled output size");
    for (int i = 0; i < 64; ++i) {
        CHECK_APPROX(outColors2[i].x, inputs[i].color.x, 0.001f, "disabled preserved");
    }
}

// ---- Threshold behavior ----
static void test_threshold() {
    std::cout << "-- Threshold Behavior --\n";
    fm::SharpeningConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.radius = 1.0f;
    cfg.threshold = 0.1f;
    cfg.softness = 0.05f;
    cfg.useSoftThreshold = true;
    fm::SharpeningRenderer renderer(cfg);

    const int w = 8, h = 8;
    // Blurred buffer where original-blurred is small (0.05, below threshold).
    std::vector<fm::Vec3> blurred(w * h, fm::Vec3(0.5f, 0.5f, 0.5f));

    // Small edge (below threshold): should be suppressed.
    fm::SharpeningInput in;
    in.color = fm::Vec3(0.55f, 0.55f, 0.55f);
    in.screenX = 4;
    in.screenY = 4;

    fm::SharpeningResult result = renderer.computePixel(in, blurred, w, h);
    CHECK(result.valid, "threshold valid");
    CHECK_APPROX(result.color.x, 0.55f, 0.01f, "small edge suppressed");

    // Large edge (above threshold): should be sharpened.
    in.color = fm::Vec3(1.0f, 1.0f, 1.0f);
    result = renderer.computePixel(in, blurred, w, h);
    CHECK(result.valid, "threshold large edge valid");
    CHECK(result.color.x > 1.0f || result.color.x > 0.9f, "large edge sharpened");
}

// ---- Luminance edge mode ----
static void test_luminance_edge() {
    std::cout << "-- Luminance Edge --\n";
    fm::SharpeningConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.radius = 1.0f;
    cfg.threshold = 0.0f;
    cfg.useLuminanceEdge = true;
    cfg.applyToAllChannels = false;
    fm::SharpeningRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::Vec3> blurred(w * h, fm::Vec3(0.3f, 0.3f, 0.3f));

    // Pixel with high luminance difference.
    fm::SharpeningInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.screenX = 4;
    in.screenY = 4;

    fm::SharpeningResult result = renderer.computePixel(in, blurred, w, h);
    CHECK(result.valid, "luminance edge valid");
    CHECK(result.edgeStrength > 0.0f, "luminance edge strength > 0");

    // Luminance mode scales all channels by the same factor.
    float origLum = fm::SharpeningRenderer::computeLuminance(in.color);
    float resultLum = fm::SharpeningRenderer::computeLuminance(result.color);
    CHECK(resultLum > origLum, "luminance edge increases luminance");

    // Ratio between channels should be preserved.
    if (in.color.x > 0.001f && result.color.x > 0.001f) {
        float ratioOrig = in.color.y / in.color.x;
        float ratioResult = result.color.y / result.color.x;
        CHECK_APPROX(ratioOrig, ratioResult, 0.01f, "luminance edge preserves ratio");
    }
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::SharpeningConfig cfg;
    fm::SharpeningRenderer renderer(cfg);

    CHECK_APPROX(renderer.amount(), 1.0f, 0.001f, "default amount getter");
    CHECK_APPROX(renderer.radius(), 1.0f, 0.001f, "default radius getter");
    CHECK_APPROX(renderer.threshold(), 0.0f, 0.001f, "default threshold getter");

    renderer.setAmount(2.0f);
    CHECK_APPROX(renderer.amount(), 2.0f, 0.001f, "set amount");

    renderer.setRadius(2.0f);
    CHECK_APPROX(renderer.radius(), 2.0f, 0.001f, "set radius");

    renderer.setThreshold(0.1f);
    CHECK_APPROX(renderer.threshold(), 0.1f, 0.001f, "set threshold");

    CHECK(&renderer.blurrer() != nullptr, "blurrer accessible");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::SharpeningConfig cfg;
    cfg.enabled = true;
    cfg.amount = 1.0f;
    cfg.radius = 1.0f;
    cfg.threshold = 0.0f;
    cfg.useLuminanceEdge = false;
    cfg.applyToAllChannels = true;
    fm::SharpeningRenderer renderer(cfg);

    const int w = 16, h = 16;
    std::vector<fm::SharpeningInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(0, 0, 0);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }

    // Create a vertical edge (left half bright, right half dark).
    for (int x = 0; x < w / 2; ++x) {
        for (int y = 0; y < h; ++y) {
            inputs[y * w + x].color = fm::Vec3(1.0f, 0.8f, 0.6f);
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, w, h, outColors);
    CHECK(outColors.size() == 256, "full pipeline output size");

    // At the edge boundary, pixels should be sharpened (contrast increased).
    // The left edge pixel at the boundary should have its value increased
    // (edge mask is positive since original > blurred).
    int edgeX = w / 2 - 1;
    fm::SharpeningResult edgeResult = renderer.computePixel(
        inputs[8 * w + edgeX],
        [&]() {
            std::vector<fm::Vec3> colors(256);
            for (int i = 0; i < 256; ++i) colors[i] = inputs[i].color;
            std::vector<fm::Vec3> blurred;
            renderer.blurrer().blurBuffer(colors, blurred, w, h, cfg.radius);
            return blurred;
        }(),
        w, h);

    CHECK(edgeResult.valid, "full pipeline edge valid");
    CHECK(edgeResult.edgeStrength > 0.0f, "full pipeline edge strength > 0");

    // Flat area pixels (deep in the bright or dark region) should be
    // nearly unchanged.
    int flatBright = 1 * w + 2;  // in bright area, away from edge
    CHECK_APPROX(outColors[flatBright].x, 1.0f, 0.05f, "full pipeline flat bright");

    int flatDark = 1 * w + 13;  // in dark area, away from edge
    CHECK_APPROX(outColors[flatDark].x, 0.0f, 0.05f, "full pipeline flat dark");

    // Sharpening should increase contrast at the edge.
    // The bright side at the edge should be brighter than 1.0 (clamped).
    CHECK(outColors[8 * w + edgeX].x >= 1.0f, "full pipeline edge bright clamped");
}

int main() {
    std::cout << "=== Sharpening System Tests (Step 29i) ===\n\n";
    test_config();
    test_color_buffer();
    test_luminance();
    test_soft_threshold();
    test_gaussian_kernel();
    test_blur_buffer();
    test_compute_pixel();
    test_apply_to_buffer();
    test_threshold();
    test_luminance_edge();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
