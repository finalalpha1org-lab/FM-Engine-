// ============================================================================
// FM Engine — 3D LUT Color Grading System Tests (Step 29j)
// ============================================================================
#include "rendering/ColorLUT.h"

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
    fm::ColorLUTConfig cfg;
    CHECK(cfg.size == 33, "default size");
    CHECK(cfg.useTrilinear, "default trilinear");
    CHECK(cfg.enabled, "default enabled");
    CHECK_APPROX(cfg.inputMin, 0.0f, 0.001f, "default input min");
    CHECK_APPROX(cfg.inputMax, 1.0f, 0.001f, "default input max");
    CHECK_APPROX(cfg.outputMin, 0.0f, 0.001f, "default output min");
    CHECK_APPROX(cfg.outputMax, 1.0f, 0.001f, "default output max");
    CHECK_APPROX(cfg.gamma, 1.0f, 0.001f, "default gamma");
}

// ---- ColorLUT basics ----
static void test_lut_basics() {
    std::cout << "-- ColorLUT Basics --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 4;
    fm::ColorLUT lut(cfg);

    CHECK(lut.size() == 4, "lut size");
    CHECK(lut.totalEntries() == 64, "lut total entries (4^3)");

    // Set and get.
    lut.set(0, 0, 0, fm::Vec3(0.1f, 0.2f, 0.3f));
    fm::Vec3 c = lut.get(0, 0, 0);
    CHECK_APPROX(c.x, 0.1f, 0.001f, "lut get x");
    CHECK_APPROX(c.y, 0.2f, 0.001f, "lut get y");
    CHECK_APPROX(c.z, 0.3f, 0.001f, "lut get z");

    // Get out of bounds (clamped).
    c = lut.get(-1, 0, 0);
    CHECK(c.x >= 0.0f, "lut oob clamped");

    // Index computation.
    std::size_t idx = fm::ColorLUT::computeIndex(1, 2, 3, 4);
    CHECK(idx == (1 * 4 + 2) * 4 + 3, "lut index computation");
}

// ---- Normalize / denormalize ----
static void test_normalize() {
    std::cout << "-- Normalize --\n";
    fm::ColorLUTConfig cfg;
    cfg.inputMin = 0.0f;
    cfg.inputMax = 1.0f;

    // Normalize 0.5 -> 0.5.
    fm::Vec3 n = fm::ColorLUT::normalize(fm::Vec3(0.5f, 0.5f, 0.5f), cfg);
    CHECK_APPROX(n.x, 0.5f, 0.001f, "normalize 0.5");
    CHECK_APPROX(n.y, 0.5f, 0.001f, "normalize 0.5 y");
    CHECK_APPROX(n.z, 0.5f, 0.001f, "normalize 0.5 z");

    // Normalize 0 -> 0.
    n = fm::ColorLUT::normalize(fm::Vec3(0.0f, 0.0f, 0.0f), cfg);
    CHECK_APPROX(n.x, 0.0f, 0.001f, "normalize 0");

    // Normalize 1 -> 1.
    n = fm::ColorLUT::normalize(fm::Vec3(1.0f, 1.0f, 1.0f), cfg);
    CHECK_APPROX(n.x, 1.0f, 0.001f, "normalize 1");

    // Normalize with non-zero min.
    cfg.inputMin = 16.0f;
    cfg.inputMax = 235.0f;
    n = fm::ColorLUT::normalize(fm::Vec3(16.0f, 128.0f, 235.0f), cfg);
    CHECK_APPROX(n.x, 0.0f, 0.001f, "normalize video black");
    CHECK_APPROX(n.y, 112.0f / 219.0f, 0.001f, "normalize video mid");
    CHECK_APPROX(n.z, 1.0f, 0.001f, "normalize video white");

    // Denormalize.
    cfg.outputMin = 0.0f;
    cfg.outputMax = 1.0f;
    fm::Vec3 d = fm::ColorLUT::denormalize(fm::Vec3(0.5f, 0.5f, 0.5f), cfg);
    CHECK_APPROX(d.x, 0.5f, 0.001f, "denormalize 0.5");
}

// ---- Clamp01 ----
static void test_clamp01() {
    std::cout << "-- Clamp01 --\n";
    CHECK_APPROX(fm::ColorLUT::clamp01(-0.5f), 0.0f, 0.001f, "clamp negative");
    CHECK_APPROX(fm::ColorLUT::clamp01(1.5f), 1.0f, 0.001f, "clamp > 1");
    CHECK_APPROX(fm::ColorLUT::clamp01(0.5f), 0.5f, 0.001f, "clamp in range");
}

// ---- Nearest neighbor sampling ----
static void test_nearest_sample() {
    std::cout << "-- Nearest Sample --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 3;
    cfg.useTrilinear = false;
    fm::ColorLUT lut(cfg);

    // Fill LUT with grid values = coordinates.
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < 3; ++g) {
            for (int b = 0; b < 3; ++b) {
                lut.set(r, g, b, fm::Vec3(
                    r / 2.0f, g / 2.0f, b / 2.0f));
            }
        }
    }

    // Sample at exact grid point (0,0,0): should return (0, 0, 0).
    fm::Vec3 c = lut.sampleNearest(0.0f, 0.0f, 0.0f);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "nearest 0,0,0 x");
    CHECK_APPROX(c.y, 0.0f, 0.001f, "nearest 0,0,0 y");
    CHECK_APPROX(c.z, 0.0f, 0.001f, "nearest 0,0,0 z");

    // Sample at exact grid point (1,1,1): normalized 0.5 -> index 1 -> (0.5, 0.5, 0.5).
    c = lut.sampleNearest(0.5f, 0.5f, 0.5f);
    CHECK_APPROX(c.x, 0.5f, 0.001f, "nearest 0.5,0.5,0.5 x");
    CHECK_APPROX(c.y, 0.5f, 0.001f, "nearest 0.5,0.5,0.5 y");
    CHECK_APPROX(c.z, 0.5f, 0.001f, "nearest 0.5,0.5,0.5 z");

    // Sample at corner (1,1,1): normalized 1 -> index 2 -> (1, 1, 1).
    c = lut.sampleNearest(1.0f, 1.0f, 1.0f);
    CHECK_APPROX(c.x, 1.0f, 0.001f, "nearest 1,1,1 x");
    CHECK_APPROX(c.y, 1.0f, 0.001f, "nearest 1,1,1 y");
    CHECK_APPROX(c.z, 1.0f, 0.001f, "nearest 1,1,1 z");
}

// ---- Trilinear interpolation ----
static void test_trilinear_sample() {
    std::cout << "-- Trilinear Sample --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 3;
    cfg.useTrilinear = true;
    fm::ColorLUT lut(cfg);

    // Fill LUT with grid values = coordinates.
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < 3; ++g) {
            for (int b = 0; b < 3; ++b) {
                lut.set(r, g, b, fm::Vec3(
                    r / 2.0f, g / 2.0f, b / 2.0f));
            }
        }
    }

    // At exact grid points, trilinear should match nearest.
    fm::Vec3 c = lut.sampleTrilinear(0.0f, 0.0f, 0.0f);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "trilinear 0,0,0 x");
    CHECK_APPROX(c.y, 0.0f, 0.001f, "trilinear 0,0,0 y");
    CHECK_APPROX(c.z, 0.0f, 0.001f, "trilinear 0,0,0 z");

    c = lut.sampleTrilinear(1.0f, 1.0f, 1.0f);
    CHECK_APPROX(c.x, 1.0f, 0.001f, "trilinear 1,1,1 x");

    // Midpoint (0.5, 0.5, 0.5): should interpolate to (0.5, 0.5, 0.5).
    c = lut.sampleTrilinear(0.5f, 0.5f, 0.5f);
    CHECK_APPROX(c.x, 0.5f, 0.001f, "trilinear 0.5 x");
    CHECK_APPROX(c.y, 0.5f, 0.001f, "trilinear 0.5 y");
    CHECK_APPROX(c.z, 0.5f, 0.001f, "trilinear 0.5 z");

    // Interpolate at 0.25: should be between 0 and 0.5.
    c = lut.sampleTrilinear(0.25f, 0.25f, 0.25f);
    CHECK_APPROX(c.x, 0.25f, 0.001f, "trilinear 0.25 x");
    CHECK_APPROX(c.y, 0.25f, 0.001f, "trilinear 0.25 y");
    CHECK_APPROX(c.z, 0.25f, 0.001f, "trilinear 0.25 z");

    // Interpolate at 0.75: should be between 0.5 and 1.0.
    c = lut.sampleTrilinear(0.75f, 0.75f, 0.75f);
    CHECK_APPROX(c.x, 0.75f, 0.001f, "trilinear 0.75 x");
    CHECK_APPROX(c.y, 0.75f, 0.001f, "trilinear 0.75 y");
    CHECK_APPROX(c.z, 0.75f, 0.001f, "trilinear 0.75 z");
}

// ---- Apply LUT ----
static void test_apply_lut() {
    std::cout << "-- Apply LUT --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 3;
    cfg.inputMin = 0.0f;
    cfg.inputMax = 1.0f;
    cfg.outputMin = 0.0f;
    cfg.outputMax = 1.0f;
    fm::ColorLUT lut(cfg);

    // Identity LUT: output = input.
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < 3; ++g) {
            for (int b = 0; b < 3; ++b) {
                lut.set(r, g, b, fm::Vec3(
                    r / 2.0f, g / 2.0f, b / 2.0f));
            }
        }
    }

    // Apply to 0.5: should return 0.5.
    fm::Vec3 result = lut.apply(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_APPROX(result.x, 0.5f, 0.001f, "identity apply 0.5 x");
    CHECK_APPROX(result.y, 0.5f, 0.001f, "identity apply 0.5 y");
    CHECK_APPROX(result.z, 0.5f, 0.001f, "identity apply 0.5 z");

    // Apply to 0.25: should return 0.25.
    result = lut.apply(fm::Vec3(0.25f, 0.25f, 0.25f));
    CHECK_APPROX(result.x, 0.25f, 0.001f, "identity apply 0.25 x");

    // Apply with non-identity LUT (double the values).
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < 3; ++g) {
            for (int b = 0; b < 3; ++b) {
                lut.set(r, g, b, fm::Vec3(
                    r / 2.0f * 2.0f, g / 2.0f * 2.0f, b / 2.0f * 2.0f));
            }
        }
    }
    result = lut.apply(fm::Vec3(0.25f, 0.25f, 0.25f));
    CHECK_APPROX(result.x, 0.5f, 0.01f, "double LUT apply 0.25 x");

    // Disabled: pass through.
    cfg.enabled = false;
    lut.setConfig(cfg);
    result = lut.apply(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_APPROX(result.x, 0.5f, 0.001f, "disabled apply preserved");
}

// ---- Gamma in LUT ----
static void test_lut_gamma() {
    std::cout << "-- LUT Gamma --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 3;
    cfg.gamma = 2.2f;
    fm::ColorLUT lut(cfg);

    // Identity LUT.
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < 3; ++g) {
            for (int b = 0; b < 3; ++b) {
                lut.set(r, g, b, fm::Vec3(
                    r / 2.0f, g / 2.0f, b / 2.0f));
            }
        }
    }

    // With gamma, 0.5 becomes 0.5^(1/2.2) ≈ 0.735.
    fm::Vec3 result = lut.apply(fm::Vec3(0.5f, 0.5f, 0.5f));
    float expected = std::pow(0.5f, 1.0f / 2.2f);
    CHECK_APPROX(result.x, expected, 0.01f, "gamma LUT apply x");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 3;
    cfg.enabled = true;
    fm::ColorLUTRenderer renderer(cfg);

    // Identity LUT.
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < 3; ++g) {
            for (int b = 0; b < 3; ++b) {
                renderer.lut().set(r, g, b, fm::Vec3(
                    r / 2.0f, g / 2.0f, b / 2.0f));
            }
        }
    }

    fm::ColorLUTInput in;
    in.color = fm::Vec3(0.5f, 0.5f, 0.5f);

    fm::ColorLUTResult result = renderer.computePixel(in);
    CHECK(result.valid, "computePixel valid");
    CHECK_APPROX(result.originalColor.x, 0.5f, 0.001f, "computePixel original preserved");
    CHECK_APPROX(result.normalizedInput.x, 0.5f, 0.001f, "computePixel normalized");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "computePixel color x");

    // Disabled: color preserved.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.5f, 0.001f, "disabled color preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 3;
    cfg.enabled = true;
    fm::ColorLUTRenderer renderer(cfg);

    // Identity LUT.
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < 3; ++g) {
            for (int b = 0; b < 3; ++b) {
                renderer.lut().set(r, g, b, fm::Vec3(
                    r / 2.0f, g / 2.0f, b / 2.0f));
            }
        }
    }

    std::vector<fm::ColorLUTInput> inputs(4);
    inputs[0].color = fm::Vec3(0.0f, 0.0f, 0.0f);
    inputs[1].color = fm::Vec3(0.25f, 0.25f, 0.25f);
    inputs[2].color = fm::Vec3(0.5f, 0.5f, 0.5f);
    inputs[3].color = fm::Vec3(1.0f, 1.0f, 1.0f);

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 4, "applyToBuffer output size");

    // Identity: outputs match inputs.
    CHECK_APPROX(outColors[0].x, 0.0f, 0.001f, "applyToBuffer 0");
    CHECK_APPROX(outColors[1].x, 0.25f, 0.001f, "applyToBuffer 0.25");
    CHECK_APPROX(outColors[2].x, 0.5f, 0.001f, "applyToBuffer 0.5");
    CHECK_APPROX(outColors[3].x, 1.0f, 0.001f, "applyToBuffer 1");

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
    fm::ColorLUTConfig cfg;
    fm::ColorLUTRenderer renderer(cfg);

    CHECK(renderer.lutSize() == 33, "default lut size getter");
    CHECK(renderer.isEnabled(), "default enabled getter");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "set enabled false");

    CHECK(&renderer.lut() != nullptr, "lut accessible");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::ColorLUTConfig cfg;
    cfg.size = 5;
    cfg.enabled = true;
    cfg.useTrilinear = true;
    fm::ColorLUTRenderer renderer(cfg);

    // Create a warm color grading LUT: boost red, slightly boost green,
    // slightly reduce blue.
    for (int r = 0; r < 5; ++r) {
        for (int g = 0; g < 5; ++g) {
            for (int b = 0; b < 5; ++b) {
                float nr = r / 4.0f;
                float ng = g / 4.0f;
                float nb = b / 4.0f;
                renderer.lut().set(r, g, b, fm::Vec3(
                    std::min(1.0f, nr * 1.1f),
                    std::min(1.0f, ng * 1.02f),
                    nb * 0.95f));
            }
        }
    }

    const int n = 16;
    std::vector<fm::ColorLUTInput> inputs(n);
    for (int i = 0; i < n; ++i) {
        float v = static_cast<float>(i) / (n - 1);
        inputs[i].color = fm::Vec3(v, v, v);
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 16, "full pipeline output size");

    // Red channel should be boosted: output.x > input.x.
    bool redBoosted = false;
    for (int i = 1; i < n; ++i) {
        if (outColors[i].x > inputs[i].color.x + 0.001f) {
            redBoosted = true;
            break;
        }
    }
    CHECK(redBoosted, "full pipeline red boosted");

    // Blue channel should be reduced: output.z < input.z.
    bool blueReduced = false;
    for (int i = 1; i < n; ++i) {
        if (outColors[i].z < inputs[i].color.z - 0.001f) {
            blueReduced = true;
            break;
        }
    }
    CHECK(blueReduced, "full pipeline blue reduced");

    // 0 should map to 0.
    CHECK_APPROX(outColors[0].x, 0.0f, 0.001f, "full pipeline 0 maps to 0");

    // 1 should map to ~1 for red (1 * 1.1 = 1.1, clamped to 1).
    CHECK_APPROX(outColors[n - 1].x, 1.0f, 0.001f, "full pipeline 1 clamped");
}

int main() {
    std::cout << "=== 3D LUT Color Grading System Tests (Step 29j) ===\n\n";
    test_config();
    test_lut_basics();
    test_normalize();
    test_clamp01();
    test_nearest_sample();
    test_trilinear_sample();
    test_apply_lut();
    test_lut_gamma();
    test_compute_pixel();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
