// ============================================================================
// FM Engine — Film Grain System Tests (Step 29e)
// ============================================================================
#include "rendering/FilmGrain.h"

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
    fm::GrainConfig cfg;
    CHECK_APPROX(cfg.intensity, 0.3f, 0.001f, "default intensity");
    CHECK_APPROX(cfg.grainSize, 1.0f, 0.001f, "default grain size");
    CHECK(cfg.monochrome, "default monochrome");
    CHECK_APPROX(cfg.luminanceWeight, 1.0f, 0.001f, "default luminance weight");
    CHECK_APPROX(cfg.shadowBoost, 1.5f, 0.001f, "default shadow boost");
    CHECK_APPROX(cfg.highlightDamp, 0.5f, 0.001f, "default highlight damp");
    CHECK(cfg.sampleCount == 1, "default sample count");
    CHECK_APPROX(cfg.seed, 42.0f, 0.001f, "default seed");
    CHECK(cfg.enabled, "default enabled");
    CHECK_APPROX(cfg.chromaWeight, 0.5f, 0.001f, "default chroma weight");
    CHECK_APPROX(cfg.exposure, 1.0f, 0.001f, "default exposure");
    CHECK_APPROX(cfg.iso, 800.0f, 0.001f, "default iso");
}

// ---- Hash function ----
static void test_hash() {
    std::cout << "-- Hash --\n";
    float h = fm::GrainNoiseGenerator::hashValue(0.0f, 0.0f);
    CHECK(h >= 0.0f && h <= 1.0f, "hash in [0, 1]");

    h = fm::GrainNoiseGenerator::hashValue(1.5f, 2.3f);
    CHECK(h >= 0.0f && h <= 1.0f, "hash 1.5,2.3 in [0, 1]");

    float h1 = fm::GrainNoiseGenerator::hashValue(3.7f, 5.1f);
    float h2 = fm::GrainNoiseGenerator::hashValue(3.7f, 5.1f);
    CHECK_APPROX(h1, h2, 0.0001f, "hash deterministic");

    float h3 = fm::GrainNoiseGenerator::hashValue(3.8f, 5.1f);
    CHECK(std::fabs(h1 - h3) > 0.001f, "hash different inputs different");
}

// ---- Value noise ----
static void test_value_noise() {
    std::cout << "-- Value Noise --\n";
    fm::GrainConfig cfg;
    fm::GrainNoiseGenerator gen(cfg);

    float n = gen.valueNoise(0.5f, 0.5f);
    CHECK(n >= 0.0f && n <= 1.0f, "value noise in [0, 1]");

    float sn = gen.valueNoiseSigned(0.5f, 0.5f);
    CHECK(sn >= -1.0f && sn <= 1.0f, "signed noise in [-1, 1]");

    float n1 = gen.valueNoise(1.0f, 1.0f);
    float n2 = gen.valueNoise(1.01f, 1.01f);
    CHECK(std::fabs(n1 - n2) < 0.1f, "value noise smooth");

    fm::GrainNoiseGenerator gen2(cfg);
    float n3 = gen2.valueNoise(2.0f, 3.0f);
    float n4 = gen.valueNoise(2.0f, 3.0f);
    CHECK_APPROX(n3, n4, 0.001f, "value noise deterministic");
}

// ---- Noise buffer ----
static void test_noise_buffer() {
    std::cout << "-- Noise Buffer --\n";
    fm::GrainConfig cfg;
    cfg.grainSize = 1.0f;
    fm::GrainNoiseGenerator gen(cfg);

    auto buffer = gen.generateNoiseBuffer(8, 8);
    CHECK(buffer.size() == 64, "noise buffer size 8x8");

    for (float v : buffer) {
        CHECK(v >= -1.0f && v <= 1.0f, "noise buffer values in [-1, 1]");
    }

    auto bigBuffer = gen.generateNoiseBuffer(16, 12);
    CHECK(bigBuffer.size() == 192, "noise buffer size 16x12");

    cfg.grainSize = 4.0f;
    fm::GrainNoiseGenerator genCoarse(cfg);
    auto coarseBuffer = genCoarse.generateNoiseBuffer(16, 16);
    CHECK(coarseBuffer.size() == 256, "coarse noise buffer size");

    for (int y = 0; y < 16; y += 4) {
        for (int x = 0; x < 12; x += 4) {
            float v1 = coarseBuffer[static_cast<std::size_t>(y) * 16 + x];
            float v2 = coarseBuffer[static_cast<std::size_t>(y) * 16 + x + 1];
            float v3 = coarseBuffer[static_cast<std::size_t>(y) * 16 + x + 2];
            float v4 = coarseBuffer[static_cast<std::size_t>(y) * 16 + x + 3];
            CHECK_APPROX(v1, v2, 0.001f, "coarse grain adjacent same 1");
            CHECK_APPROX(v2, v3, 0.001f, "coarse grain adjacent same 2");
            CHECK_APPROX(v3, v4, 0.001f, "coarse grain adjacent same 3");
        }
    }
}

// ---- Random values ----
static void test_random() {
    std::cout << "-- Random --\n";
    fm::GrainConfig cfg;
    fm::GrainNoiseGenerator gen(cfg);

    for (int i = 0; i < 100; ++i) {
        float v = gen.randomValue();
        CHECK(v >= -1.0f && v <= 1.0f, "randomValue in [-1, 1]");
    }

    for (int i = 0; i < 100; ++i) {
        float v = gen.randomUnit();
        CHECK(v >= 0.0f && v <= 1.0f, "randomUnit in [0, 1]");
    }
}

// ---- Grain amount ----
static void test_grain_amount() {
    std::cout << "-- Grain Amount --\n";
    fm::GrainConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.3f;
    cfg.luminanceWeight = 1.0f;
    cfg.shadowBoost = 1.5f;
    cfg.highlightDamp = 0.5f;
    cfg.iso = 800.0f;

    float amount = fm::GrainApplier::computeGrainAmount(0.0f, cfg);
    CHECK(amount > cfg.intensity, "dark pixel grain > base");

    amount = fm::GrainApplier::computeGrainAmount(0.5f, cfg);
    CHECK(amount > 0.0f, "mid pixel grain > 0");

    amount = fm::GrainApplier::computeGrainAmount(1.0f, cfg);
    CHECK(amount < cfg.intensity, "bright pixel grain < base");

    cfg.enabled = false;
    amount = fm::GrainApplier::computeGrainAmount(0.5f, cfg);
    CHECK_APPROX(amount, 0.0f, 0.001f, "disabled zero grain");

    cfg.enabled = true;
    cfg.intensity = 0.0f;
    amount = fm::GrainApplier::computeGrainAmount(0.5f, cfg);
    CHECK_APPROX(amount, 0.0f, 0.001f, "zero intensity zero grain");

    cfg.intensity = 0.3f;
    cfg.iso = 3200.0f;
    float amountLowISO = fm::GrainApplier::computeGrainAmount(0.5f, cfg);
    cfg.iso = 100.0f;
    float amountHighISO = fm::GrainApplier::computeGrainAmount(0.5f, cfg);
    CHECK(amountLowISO > amountHighISO, "higher ISO more grain");
}

// ---- Apply grain ----
static void test_apply_grain() {
    std::cout << "-- Apply Grain --\n";
    fm::GrainConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.3f;
    cfg.monochrome = true;

    fm::Vec3 result = fm::GrainApplier::applyGrain(
        fm::Vec3(0.5f, 0.5f, 0.5f), 0.5f, 0.5f, cfg);
    CHECK(result.x > 0.5f, "positive noise increases x");
    CHECK(result.y > 0.5f, "positive noise increases y");
    CHECK(result.z > 0.5f, "positive noise increases z");

    result = fm::GrainApplier::applyGrain(
        fm::Vec3(0.5f, 0.5f, 0.5f), -0.5f, 0.5f, cfg);
    CHECK(result.x < 0.5f, "negative noise decreases x");
    CHECK(result.y < 0.5f, "negative noise decreases y");
    CHECK(result.z < 0.5f, "negative noise decreases z");

    result = fm::GrainApplier::applyGrain(
        fm::Vec3(0.4f, 0.6f, 0.8f), 0.3f, 0.5f, cfg);
    float dx = result.x - 0.4f;
    float dy = result.y - 0.6f;
    float dz = result.z - 0.8f;
    CHECK_APPROX(dx, dy, 0.001f, "monochrome same delta x=y");
    CHECK_APPROX(dy, dz, 0.001f, "monochrome same delta y=z");

    cfg.monochrome = false;
    cfg.chromaWeight = 0.5f;
    result = fm::GrainApplier::applyGrain(
        fm::Vec3(0.4f, 0.6f, 0.8f), 0.3f, 0.5f, cfg);
    float ddx = result.x - 0.4f;
    float ddy = result.y - 0.6f;
    float ddz = result.z - 0.8f;
    CHECK(std::fabs(ddx - ddy) > 0.001f, "non-monochrome x != y");
    CHECK(std::fabs(ddz - ddy) > 0.001f, "non-monochrome z != y");

    cfg.enabled = false;
    result = fm::GrainApplier::applyGrain(
        fm::Vec3(0.5f, 0.5f, 0.5f), 0.5f, 0.5f, cfg);
    CHECK_APPROX(result.x, 0.5f, 0.001f, "disabled preserve x");
    CHECK_APPROX(result.y, 0.5f, 0.001f, "disabled preserve y");
    CHECK_APPROX(result.z, 0.5f, 0.001f, "disabled preserve z");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::GrainConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.3f;
    cfg.grainSize = 1.0f;
    fm::GrainRenderer renderer(cfg);

    const int w = 8, h = 8;
    auto noiseBuffer = renderer.noiseGenerator().generateNoiseBuffer(w, h);

    fm::GrainInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);
    in.brightness = 0.5f;
    in.screenX = 4;
    in.screenY = 4;

    fm::GrainResult result = renderer.computePixel(in, noiseBuffer, w, h);
    CHECK(result.valid, "computePixel valid");
    CHECK(result.grainAmount > 0.0f, "computePixel grain amount > 0");
    CHECK(std::fabs(result.color.x - 0.5f) > 0.001f, "computePixel color changed");

    cfg.enabled = false;
    renderer.setConfig(cfg);
    auto noiseBuffer2 = renderer.noiseGenerator().generateNoiseBuffer(w, h);
    result = renderer.computePixel(in, noiseBuffer2, w, h);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.grainAmount, 0.0f, 0.001f, "disabled grain amount 0");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "disabled color preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::GrainConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.3f;
    cfg.grainSize = 1.0f;
    fm::GrainRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::GrainInput> inputs(w * h);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            inputs[y * w + x].color = fm::Vec3(0.5f, 0.5f, 0.5f);
            inputs[y * w + x].brightness = 0.5f;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, w, h, outColors);
    CHECK(outColors.size() == 64, "applyToBuffer output size");

    int changed = 0;
    for (const auto& c : outColors) {
        if (std::fabs(c.x - 0.5f) > 0.001f) changed++;
    }
    CHECK(changed > 0, "applyToBuffer some pixels changed");

    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, w, h, outColors2);
    for (int i = 0; i < 64; ++i) {
        CHECK_APPROX(outColors2[i].x, 0.5f, 0.001f, "applyToBuffer disabled preserved");
    }
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::GrainConfig cfg;
    fm::GrainRenderer renderer(cfg);

    CHECK_APPROX(renderer.intensity(), 0.3f, 0.001f, "default intensity getter");
    CHECK_APPROX(renderer.grainSize(), 1.0f, 0.001f, "default grain size getter");
    CHECK(renderer.isMonochrome(), "default monochrome getter");

    renderer.setIntensity(0.5f);
    CHECK_APPROX(renderer.intensity(), 0.5f, 0.001f, "set intensity");

    renderer.setGrainSize(2.0f);
    CHECK_APPROX(renderer.grainSize(), 2.0f, 0.001f, "set grain size");

    renderer.setMonochrome(false);
    CHECK(!renderer.isMonochrome(), "set monochrome false");

    CHECK(&renderer.noiseGenerator() != nullptr, "noise generator accessible");
    CHECK(&renderer.applier() != nullptr, "applier accessible");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::GrainConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.5f;
    cfg.grainSize = 2.0f;
    cfg.monochrome = true;
    cfg.luminanceWeight = 1.0f;
    cfg.shadowBoost = 2.0f;
    cfg.highlightDamp = 0.3f;
    cfg.seed = 100.0f;
    fm::GrainRenderer renderer(cfg);

    const int w = 16, h = 16;
    std::vector<fm::GrainInput> inputs(w * h);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            float v = x / 15.0f;
            inputs[y * w + x].color = fm::Vec3(v, v, v);
            inputs[y * w + x].brightness = v;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, w, h, outColors);
    CHECK(outColors.size() == 256, "full pipeline output size");

    // Check that at least some pixels changed (grain is applied).
    int anyChanged = 0;
    for (int i = 0; i < 256; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.001f) {
            anyChanged++;
        }
    }
    CHECK(anyChanged > 0, "full pipeline some pixels changed");

    // Bright pixels with color > 0 should be changed by grain.
    bool brightChanged = false;
    for (int i = 15 * w; i < 16 * w; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.001f) {
            brightChanged = true;
            break;
        }
    }
    CHECK(brightChanged, "full pipeline bright changed");

    fm::GrainRenderer renderer2(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer2.applyToBuffer(inputs, w, h, outColors2);
    CHECK(outColors2.size() == 256, "full pipeline deterministic size");
    bool allSame = true;
    for (int i = 0; i < 256; ++i) {
        if (std::fabs(outColors[i].x - outColors2[i].x) > 0.001f) {
            allSame = false;
            break;
        }
    }
    CHECK(allSame, "full pipeline deterministic same seed");

    cfg.seed = 999.0f;
    fm::GrainRenderer renderer3(cfg);
    std::vector<fm::Vec3> outColors3;
    renderer3.applyToBuffer(inputs, w, h, outColors3);
    bool different = false;
    for (int i = 0; i < 256; ++i) {
        if (std::fabs(outColors[i].x - outColors3[i].x) > 0.001f) {
            different = true;
            break;
        }
    }
    CHECK(different, "full pipeline different seed different grain");
}

// ---- No negative values ----
static void test_no_negative_values() {
    std::cout << "-- No Negative Values --\n";
    fm::GrainConfig cfg;
    cfg.enabled = true;
    cfg.intensity = 0.1f;
    cfg.grainSize = 1.0f;
    fm::GrainRenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::GrainInput> inputs(w * h);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) {
            inputs[y * w + x].color = fm::Vec3(0.05f, 0.05f, 0.05f);
            inputs[y * w + x].brightness = 0.05f;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, w, h, outColors);

    for (const auto& c : outColors) {
        CHECK(c.x > -0.1f, "no negative x");
        CHECK(c.y > -0.1f, "no negative y");
        CHECK(c.z > -0.1f, "no negative z");
    }
}

int main() {
    std::cout << "=== Film Grain System Tests (Step 29e) ===\n\n";
    test_config();
    test_hash();
    test_value_noise();
    test_noise_buffer();
    test_random();
    test_grain_amount();
    test_apply_grain();
    test_compute_pixel();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();
    test_no_negative_values();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
