// ============================================================================
// FM Engine — Bloom System Tests (Step 29d)
// ============================================================================
#include "rendering/Bloom.h"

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
    fm::BloomConfig cfg;
    CHECK_APPROX(cfg.threshold, 0.8f, 0.001f, "default threshold");
    CHECK_APPROX(cfg.softThreshold, 0.0f, 0.001f, "default soft threshold");
    CHECK_APPROX(cfg.intensity, 1.0f, 0.001f, "default intensity");
    CHECK_APPROX(cfg.radius, 4.0f, 0.001f, "default radius");
    CHECK(cfg.iterations == 1, "default iterations");
    CHECK(cfg.mipLevels == 5, "default mip levels");
    CHECK_APPROX(cfg.mipBrightness, 1.0f, 0.001f, "default mip brightness");
    CHECK(cfg.useSoftThreshold, "default use soft threshold");
    CHECK(cfg.useSeparableBlur, "default use separable blur");
    CHECK(cfg.enabled, "default enabled");
    CHECK_APPROX(cfg.prefilterWeight, 1.0f, 0.001f, "default prefilter weight");
    CHECK_APPROX(cfg.compositeWeight, 1.0f, 0.001f, "default composite weight");
}

// ---- Brightness ----
static void test_brightness() {
    std::cout << "-- Brightness --\n";
    // Black has zero brightness.
    float b = fm::BloomExtractor::computeBrightness(fm::Vec3(0, 0, 0));
    CHECK_APPROX(b, 0.0f, 0.001f, "black brightness");

    // White has full brightness.
    b = fm::BloomExtractor::computeBrightness(fm::Vec3(1, 1, 1));
    CHECK_APPROX(b, 1.0f, 0.001f, "white brightness");

    // Luma weights: red is 0.2126, green is 0.7152, blue is 0.0722.
    b = fm::BloomExtractor::computeBrightness(fm::Vec3(1, 0, 0));
    CHECK_APPROX(b, 0.2126f, 0.001f, "red brightness");
    b = fm::BloomExtractor::computeBrightness(fm::Vec3(0, 1, 0));
    CHECK_APPROX(b, 0.7152f, 0.001f, "green brightness");
    b = fm::BloomExtractor::computeBrightness(fm::Vec3(0, 0, 1));
    CHECK_APPROX(b, 0.0722f, 0.001f, "blue brightness");

    // Mid-gray.
    b = fm::BloomExtractor::computeBrightness(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_APPROX(b, 0.5f, 0.001f, "mid-gray brightness");
}

// ---- Soft threshold ----
static void test_soft_threshold() {
    std::cout << "-- Soft Threshold --\n";
    // Hard threshold (softRange = 0).
    float s = fm::BloomExtractor::softThreshold(0.9f, 0.8f, 0.0f);
    CHECK_APPROX(s, 1.0f, 0.001f, "hard threshold above");
    s = fm::BloomExtractor::softThreshold(0.7f, 0.8f, 0.0f);
    CHECK_APPROX(s, 0.0f, 0.001f, "hard threshold below");
    s = fm::BloomExtractor::softThreshold(0.8f, 0.8f, 0.0f);
    CHECK_APPROX(s, 1.0f, 0.001f, "hard threshold equal");

    // Soft threshold with range.
    s = fm::BloomExtractor::softThreshold(0.95f, 0.8f, 0.1f);
    CHECK_APPROX(s, 1.0f, 0.001f, "soft threshold above range");
    s = fm::BloomExtractor::softThreshold(0.65f, 0.8f, 0.1f);
    CHECK_APPROX(s, 0.0f, 0.001f, "soft threshold below range");

    // Transition zone: brightness 0.8 (threshold) with soft range 0.1.
    // lower = 0.7, upper = 0.9, t = 0.5 -> smoothstep(0.5) = 0.5.
    s = fm::BloomExtractor::softThreshold(0.8f, 0.8f, 0.1f);
    CHECK_APPROX(s, 0.5f, 0.001f, "soft threshold at center");
}

// ---- Extract bright ----
static void test_extract_bright() {
    std::cout << "-- Extract Bright --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.threshold = 0.8f;

    // Dark pixel (below threshold) — no bright contribution.
    fm::Vec3 bright = fm::BloomExtractor::extractBright(
        fm::Vec3(0.1f, 0.1f, 0.1f), 0.1f, cfg);
    CHECK_APPROX(bright.x, 0.0f, 0.001f, "dark pixel no bright x");
    CHECK_APPROX(bright.y, 0.0f, 0.001f, "dark pixel no bright y");
    CHECK_APPROX(bright.z, 0.0f, 0.001f, "dark pixel no bright z");

    // Bright pixel (white) — has bright contribution.
    bright = fm::BloomExtractor::extractBright(
        fm::Vec3(1.0f, 1.0f, 1.0f), 1.0f, cfg);
    CHECK(bright.x > 0.0f, "bright pixel has bright x");
    CHECK(bright.y > 0.0f, "bright pixel has bright y");
    CHECK(bright.z > 0.0f, "bright pixel has bright z");

    // Disabled config — no bright.
    cfg.enabled = false;
    bright = fm::BloomExtractor::extractBright(
        fm::Vec3(1.0f, 1.0f, 1.0f), 1.0f, cfg);
    CHECK_APPROX(bright.x, 0.0f, 0.001f, "disabled no bright x");
}

// ---- Gaussian kernel ----
static void test_gaussian_kernel() {
    std::cout << "-- Gaussian Kernel --\n";
    // Kernel of radius 1, sigma 1.
    auto kernel = fm::BloomBlurrer::generateGaussianKernel(1, 1.0f);
    CHECK(kernel.size() == 3, "kernel size radius 1");
    // Sum should be ~1.0 (normalized).
    float sum = kernel[0] + kernel[1] + kernel[2];
    CHECK_APPROX(sum, 1.0f, 0.001f, "kernel normalized");
    // Center should be the largest.
    CHECK(kernel[1] > kernel[0], "center largest");
    CHECK(kernel[1] > kernel[2], "center largest 2");

    // Kernel of radius 2, sigma 1.5.
    kernel = fm::BloomBlurrer::generateGaussianKernel(2, 1.5f);
    CHECK(kernel.size() == 5, "kernel size radius 2");
    sum = 0.0f;
    for (float k : kernel) sum += k;
    CHECK_APPROX(sum, 1.0f, 0.001f, "kernel radius 2 normalized");

    // Default sigma.
    float sigma = fm::BloomBlurrer::defaultSigma(4.0f);
    CHECK_APPROX(sigma, 2.0f, 0.001f, "default sigma");
    sigma = fm::BloomBlurrer::defaultSigma(1.0f);
    CHECK_APPROX(sigma, 1.0f, 0.001f, "default sigma min");
}

// ---- Separable blur ----
static void test_separable_blur() {
    std::cout << "-- Separable Blur --\n";
    // Create a buffer with a bright center.
    const int w = 8, h = 8;
    std::vector<fm::Vec3> buffer(w * h, fm::Vec3(0, 0, 0));
    buffer[4 * w + 4] = fm::Vec3(1.0f, 1.0f, 1.0f);

    // Blur horizontally.
    auto kernel = fm::BloomBlurrer::generateGaussianKernel(1, 1.0f);
    std::vector<fm::Vec3> out;
    fm::BloomBlurrer::blurHorizontal(buffer, out, w, h, kernel, 1);
    // The bright pixel should spread to neighbors.
    CHECK_APPROX(out[4 * w + 4].x, 0.4519f, 0.01f, "blur center after horizontal");
    CHECK(out[4 * w + 3].x > 0.0f, "blur left neighbor gets light");
    CHECK(out[4 * w + 5].x > 0.0f, "blur right neighbor gets light");

    // Blur vertically.
    fm::BloomBlurrer::blurVertical(out, buffer, w, h, kernel, 1);
    CHECK(buffer[4 * w + 4].x > 0.0f, "blur center after vertical");
    CHECK(buffer[3 * w + 4].x > 0.0f, "blur up neighbor gets light");
    CHECK(buffer[5 * w + 4].x > 0.0f, "blur down neighbor gets light");
}

// ---- blurBuffer ----
static void test_blur_buffer() {
    std::cout << "-- blurBuffer --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.radius = 2.0f;
    fm::BloomBlurrer blurrer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::Vec3> buffer(w * h, fm::Vec3(0, 0, 0));
    buffer[4 * w + 4] = fm::Vec3(1.0f, 0.5f, 0.0f);

    blurrer.blurBuffer(buffer, w, h, cfg.radius);
    CHECK(buffer[4 * w + 4].x > 0.0f, "blur buffer center preserved");
    CHECK(buffer[3 * w + 3].x > 0.0f, "blur buffer diagonal gets light");
    CHECK(buffer[0].x == 0.0f, "blur buffer far corner stays dark");

    // Zero radius: no change.
    std::vector<fm::Vec3> buffer2 = buffer;
    blurrer.blurBuffer(buffer2, w, h, 0.0f);
    CHECK_APPROX(buffer2[4 * w + 4].x, buffer[4 * w + 4].x, 0.001f, "zero radius no change");
}

// ---- Composite ----
static void test_composite() {
    std::cout << "-- Composite --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 1.0f;
    cfg.compositeWeight = 1.0f;

    // Composite adds bloom to original.
    fm::Vec3 result = fm::BloomComposer::composite(
        fm::Vec3(0.2f, 0.3f, 0.4f), fm::Vec3(0.5f, 0.5f, 0.5f), cfg);
    CHECK_APPROX(result.x, 0.7f, 0.001f, "composite x");
    CHECK_APPROX(result.y, 0.8f, 0.001f, "composite y");
    CHECK_APPROX(result.z, 0.9f, 0.001f, "composite z");

    // Disabled: original preserved.
    cfg.enabled = false;
    result = fm::BloomComposer::composite(
        fm::Vec3(0.2f, 0.3f, 0.4f), fm::Vec3(0.5f, 0.5f, 0.5f), cfg);
    CHECK_APPROX(result.x, 0.2f, 0.001f, "composite disabled x");
    CHECK_APPROX(result.y, 0.3f, 0.001f, "composite disabled y");
    CHECK_APPROX(result.z, 0.4f, 0.001f, "composite disabled z");

    // Intensity scales bloom.
    cfg.enabled = true;
    cfg.intensity = 0.5f;
    result = fm::BloomComposer::composite(
        fm::Vec3(0.0f, 0.0f, 0.0f), fm::Vec3(1.0f, 1.0f, 1.0f), cfg);
    CHECK_APPROX(result.x, 0.5f, 0.001f, "composite half intensity x");
    CHECK_APPROX(result.y, 0.5f, 0.001f, "composite half intensity y");
    CHECK_APPROX(result.z, 0.5f, 0.001f, "composite half intensity z");
}

// ---- Composite buffer ----
static void test_composite_buffer() {
    std::cout << "-- Composite Buffer --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 1.0f;

    std::vector<fm::Vec3> original = {
        fm::Vec3(0.1f, 0.1f, 0.1f),
        fm::Vec3(0.2f, 0.2f, 0.2f),
        fm::Vec3(0.3f, 0.3f, 0.3f)
    };
    std::vector<fm::Vec3> bloom = {
        fm::Vec3(0.1f, 0.1f, 0.1f),
        fm::Vec3(0.2f, 0.2f, 0.2f),
        fm::Vec3(0.3f, 0.3f, 0.3f)
    };
    std::vector<fm::Vec3> output;
    fm::BloomComposer::compositeBuffer(original, bloom, output, cfg);

    CHECK(output.size() == 3, "composite buffer size");
    CHECK_APPROX(output[0].x, 0.2f, 0.001f, "composite buffer 0 x");
    CHECK_APPROX(output[1].y, 0.4f, 0.001f, "composite buffer 1 y");
    CHECK_APPROX(output[2].z, 0.6f, 0.001f, "composite buffer 2 z");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.threshold = 0.8f;
    cfg.radius = 1.0f;
    cfg.intensity = 1.0f;
    fm::BloomRenderer renderer(cfg);

    const int w = 8, h = 8;
    // Bright buffer with a bright center.
    std::vector<fm::Vec3> brightBuffer(w * h, fm::Vec3(0, 0, 0));
    brightBuffer[4 * w + 4] = fm::Vec3(1.0f, 1.0f, 1.0f);

    // Dark pixel in focus area: no bloom.
    fm::BloomInput darkInput;
    darkInput.color = fm::Vec3(0.1f, 0.1f, 0.1f);
    darkInput.brightness = 0.1f;
    darkInput.screenX = 0;
    darkInput.screenY = 0;
    fm::BloomResult result = renderer.computePixel(darkInput, brightBuffer, w, h);
    CHECK(result.valid, "dark pixel valid");
    CHECK(!result.isBright, "dark pixel not bright");
    CHECK_APPROX(result.bloomAmount, 0.0f, 0.001f, "dark pixel bloom amount");
    CHECK_APPROX(result.finalColor.x, 0.1f, 0.001f, "dark pixel final x");

    // Bright pixel near the bright center: gets bloom.
    fm::BloomInput brightInput;
    brightInput.color = fm::Vec3(1.0f, 1.0f, 1.0f);
    brightInput.brightness = 1.0f;
    brightInput.screenX = 4;
    brightInput.screenY = 4;
    result = renderer.computePixel(brightInput, brightBuffer, w, h);
    CHECK(result.valid, "bright pixel valid");
    CHECK(result.isBright, "bright pixel is bright");
    CHECK(result.bloomAmount > 0.0f, "bright pixel bloom amount > 0");
    CHECK(result.finalColor.x > 1.0f, "bright pixel final > original (bloom added)");

    // Disabled: no bloom.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(brightInput, brightBuffer, w, h);
    CHECK(result.valid, "disabled valid");
    CHECK(!result.isBright, "disabled not bright");
    CHECK_APPROX(result.finalColor.x, 1.0f, 0.001f, "disabled final preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.threshold = 0.8f;
    cfg.radius = 2.0f;
    cfg.intensity = 1.0f;
    cfg.iterations = 1;
    fm::BloomRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::BloomInput> inputs(w * h);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            inputs[y * w + x].color = fm::Vec3(0, 0, 0);
            inputs[y * w + x].brightness = 0.0f;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }
    // Make center bright.
    inputs[4 * w + 4].color = fm::Vec3(1.0f, 1.0f, 1.0f);
    inputs[4 * w + 4].brightness = 1.0f;

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, w, h, outColors);
    CHECK(outColors.size() == 64, "applyToBuffer output size");

    // Center pixel should be brightened.
    CHECK(outColors[4 * w + 4].x > 1.0f, "applyToBuffer center brightened");

    // Dark pixels should stay dark.
    CHECK_APPROX(outColors[0].x, 0.0f, 0.001f, "applyToBuffer dark stays dark");

    // Nearby pixels should get some bloom glow.
    CHECK(outColors[4 * w + 3].x > 0.0f, "applyToBuffer neighbor gets glow");
}

// ---- Mip chain ----
static void test_mip_chain() {
    std::cout << "-- Mip Chain --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.mipLevels = 4;
    fm::BloomRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::Vec3> brightBuffer(w * h, fm::Vec3(1.0f, 0.5f, 0.0f));

    std::vector<fm::BloomMip> mips = renderer.buildMipChain(brightBuffer, w, h);
    CHECK(mips.size() == 4, "mip chain size");

    // First mip is full resolution.
    CHECK(mips[0].width == 8, "mip 0 width");
    CHECK(mips[0].height == 8, "mip 0 height");
    CHECK(mips[0].colors.size() == 64, "mip 0 color count");

    // Each subsequent mip is half resolution.
    for (std::size_t i = 1; i < mips.size(); ++i) {
        CHECK(mips[i].width == mips[i-1].width / 2, "mip width halves");
        CHECK(mips[i].height == mips[i-1].height / 2, "mip height halves");
    }

    // Mip brightness scale applied.
    CHECK_APPROX(mips[0].brightnessScale, 1.0f, 0.001f, "mip 0 brightness scale");
    CHECK(mips[1].brightnessScale > 0.0f, "mip 1 brightness scale > 0");
}

// ---- Threshold / Intensity accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::BloomConfig cfg;
    fm::BloomRenderer renderer(cfg);

    CHECK_APPROX(renderer.threshold(), 0.8f, 0.001f, "default threshold getter");
    CHECK_APPROX(renderer.intensity(), 1.0f, 0.001f, "default intensity getter");

    renderer.setThreshold(0.5f);
    CHECK_APPROX(renderer.threshold(), 0.5f, 0.001f, "set threshold");

    renderer.setIntensity(2.0f);
    CHECK_APPROX(renderer.intensity(), 2.0f, 0.001f, "set intensity");

    // Sub-components accessible.
    CHECK(&renderer.extractor() != nullptr, "extractor accessible");
    CHECK(&renderer.blurrer() != nullptr, "blurrer accessible");
    CHECK(&renderer.composer() != nullptr, "composer accessible");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::BloomConfig cfg;
    cfg.enabled = true;
    cfg.threshold = 0.5f;
    cfg.softThreshold = 0.2f;
    cfg.radius = 3.0f;
    cfg.intensity = 1.5f;
    cfg.iterations = 2;
    cfg.mipLevels = 3;
    fm::BloomRenderer renderer(cfg);

    const int w = 16, h = 16;
    std::vector<fm::BloomInput> inputs(w * h);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            inputs[y * w + x].color = fm::Vec3(0.0f, 0.0f, 0.0f);
            inputs[y * w + x].brightness = 0.0f;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }

    // Create a bright cross shape.
    for (int i = 0; i < w; ++i) {
        inputs[7 * w + i].color = fm::Vec3(1.0f, 1.0f, 1.0f);
        inputs[7 * w + i].brightness = 1.0f;
        inputs[i * w + 7].color = fm::Vec3(1.0f, 1.0f, 1.0f);
        inputs[i * w + 7].brightness = 1.0f;
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, w, h, outColors);
    CHECK(outColors.size() == 256, "full pipeline output size");

    // Bright cross pixels should be brightened.
    CHECK(outColors[7 * w + 7].x > 1.0f, "full pipeline bright center");
    CHECK(outColors[7 * w + 3].x > 1.0f, "full pipeline bright arm");

    // Dark corners should stay dark.
    CHECK_APPROX(outColors[0].x, 0.0f, 0.01f, "full pipeline dark corner");

    // Diagonal from center should get glow.
    CHECK(outColors[5 * w + 5].x > 0.0f, "full pipeline glow diagonal");
}

int main() {
    std::cout << "=== Bloom System Tests (Step 29d) ===\n\n";
    test_config();
    test_brightness();
    test_soft_threshold();
    test_extract_bright();
    test_gaussian_kernel();
    test_separable_blur();
    test_blur_buffer();
    test_composite();
    test_composite_buffer();
    test_compute_pixel();
    test_apply_to_buffer();
    test_mip_chain();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
