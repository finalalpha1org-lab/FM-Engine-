// ============================================================================
// FM Engine — Scanlines System Tests (Step 29v)
// ============================================================================
#include "../engine/rendering/Scanlines.h"
#include "../engine/core/Math.h"

#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>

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
    ScanlineConfig cfg;
    CHECK(cfg.intensity == 0.5f);
    CHECK(cfg.lineWidth == 1);
    CHECK(cfg.enabled == true);

    cfg.intensity = 0.75f;
    cfg.lineWidth = 2;
    cfg.enabled = false;
    CHECK(cfg.intensity == 0.75f);
    CHECK(cfg.lineWidth == 2);
    CHECK(cfg.enabled == false);

    ScanlineRenderer r(cfg);
    CHECK_NEAR(r.intensity(), 0.75f, 0.00001f);
    CHECK(r.lineWidth() == 2);
    CHECK(r.isEnabled() == false);

    // setConfig
    ScanlineConfig cfg2;
    cfg2.intensity = 0.3f;
    cfg2.lineWidth = 3;
    cfg2.enabled = true;
    r.setConfig(cfg2);
    CHECK_NEAR(r.intensity(), 0.3f, 0.00001f);
    CHECK(r.lineWidth() == 3);
    CHECK(r.isEnabled() == true);
}

// ---- Clamp ----
static void test_clamp() {
    printf("-- Clamp --\n");
    CHECK_NEAR(ScanlineRenderer::clampIntensity(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampIntensity(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampIntensity(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampIntensity(2.0f), 1.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampIntensity(-1.0f), 0.0f, 0.00001f);

    CHECK(ScanlineRenderer::clampLineWidth(1) == 1);
    CHECK(ScanlineRenderer::clampLineWidth(4) == 4);
    CHECK(ScanlineRenderer::clampLineWidth(16) == 16);
    CHECK(ScanlineRenderer::clampLineWidth(0) == 1);
    CHECK(ScanlineRenderer::clampLineWidth(100) == 16);
    CHECK(ScanlineRenderer::clampLineWidth(-5) == 1);

    CHECK_NEAR(ScanlineRenderer::clampChannel(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampChannel(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampChannel(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampChannel(1.5f), 1.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::clampChannel(-0.5f), 0.0f, 0.00001f);
}

// ---- isOnScanline ----
static void test_is_on_scanline() {
    printf("-- isOnScanline --\n");
    // lineWidth=1: period=2, odd rows are scanlines
    CHECK(ScanlineRenderer::isOnScanline(0, 1) == true);
    CHECK(ScanlineRenderer::isOnScanline(1, 1) == false);
    CHECK(ScanlineRenderer::isOnScanline(2, 1) == true);
    CHECK(ScanlineRenderer::isOnScanline(3, 1) == false);
    CHECK(ScanlineRenderer::isOnScanline(4, 1) == true);
    CHECK(ScanlineRenderer::isOnScanline(5, 1) == false);

    // lineWidth=2: period=3, rows 0,1 are scanlines, row 2 is not
    CHECK(ScanlineRenderer::isOnScanline(0, 2) == true);
    CHECK(ScanlineRenderer::isOnScanline(1, 2) == true);
    CHECK(ScanlineRenderer::isOnScanline(2, 2) == false);
    CHECK(ScanlineRenderer::isOnScanline(3, 2) == true);
    CHECK(ScanlineRenderer::isOnScanline(4, 2) == true);
    CHECK(ScanlineRenderer::isOnScanline(5, 2) == false);

    // lineWidth=3: period=4, rows 0,1,2 are scanlines, row 3 is not
    CHECK(ScanlineRenderer::isOnScanline(0, 3) == true);
    CHECK(ScanlineRenderer::isOnScanline(2, 3) == true);
    CHECK(ScanlineRenderer::isOnScanline(3, 3) == false);
    CHECK(ScanlineRenderer::isOnScanline(4, 3) == true);
    CHECK(ScanlineRenderer::isOnScanline(7, 3) == false);
    CHECK(ScanlineRenderer::isOnScanline(8, 3) == true);
}

// ---- scanlineMultiplier ----
static void test_scanline_multiplier() {
    printf("-- scanlineMultiplier --\n");
    // intensity=0.5, lineWidth=1: scanline rows get 0.5, others get 1.0
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(0, 1, 0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(1, 1, 0.5f), 1.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(2, 1, 0.5f), 0.5f, 0.00001f);

    // intensity=0.0: always 1.0
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(0, 1, 0.0f), 1.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(1, 1, 0.0f), 1.0f, 0.00001f);

    // intensity=1.0: scanline rows get 0.0, others get 1.0
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(0, 1, 1.0f), 0.0f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(1, 1, 1.0f), 1.0f, 0.00001f);

    // intensity=0.25, lineWidth=2
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(0, 2, 0.25f), 0.75f, 0.00001f);
    CHECK_NEAR(ScanlineRenderer::scanlineMultiplier(2, 2, 0.25f), 1.0f, 0.00001f);
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    printf("-- computePixel Disabled --\n");
    ScanlineConfig cfg;
    cfg.enabled = false;
    ScanlineRenderer r(cfg);

    ScanlineInput input;
    input.color = Vec3(0.3f, 0.4f, 0.5f);
    input.screenX = 10;
    input.screenY = 0;

    ScanlineResult result = r.computePixel(input);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
    CHECK_NEAR(result.intensity, 0.0f, 0.00001f);
    CHECK(result.onScanline == false);
    CHECK_NEAR(result.originalColor.x, 0.3f, 0.00001f);
}

// ---- computePixel: zero intensity ----
static void test_compute_pixel_zero_intensity() {
    printf("-- computePixel Zero Intensity --\n");
    ScanlineConfig cfg;
    cfg.intensity = 0.0f;
    ScanlineRenderer r(cfg);

    ScanlineInput input;
    input.color = Vec3(0.3f, 0.4f, 0.5f);
    input.screenY = 0;

    ScanlineResult result = r.computePixel(input);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
    CHECK_NEAR(result.intensity, 0.0f, 0.00001f);
}

// ---- computePixel: full intensity ----
static void test_compute_pixel_full() {
    printf("-- computePixel Full Intensity --\n");
    ScanlineConfig cfg;
    cfg.intensity = 0.5f;
    cfg.lineWidth = 1;
    ScanlineRenderer r(cfg);

    // On scanline (row 0): color * 0.5
    ScanlineInput input1;
    input1.color = Vec3(0.4f, 0.6f, 0.8f);
    input1.screenY = 0;
    ScanlineResult result1 = r.computePixel(input1);
    CHECK(result1.valid == true);
    CHECK(result1.onScanline == true);
    CHECK_NEAR(result1.color.x, 0.2f, 0.00001f);
    CHECK_NEAR(result1.color.y, 0.3f, 0.00001f);
    CHECK_NEAR(result1.color.z, 0.4f, 0.00001f);
    CHECK_NEAR(result1.intensity, 0.5f, 0.00001f);

    // Not on scanline (row 1): color unchanged
    ScanlineInput input2;
    input2.color = Vec3(0.4f, 0.6f, 0.8f);
    input2.screenY = 1;
    ScanlineResult result2 = r.computePixel(input2);
    CHECK(result2.valid == true);
    CHECK(result2.onScanline == false);
    CHECK_NEAR(result2.color.x, 0.4f, 0.00001f);
    CHECK_NEAR(result2.color.y, 0.6f, 0.00001f);
    CHECK_NEAR(result2.color.z, 0.8f, 0.00001f);

    // intensity=1.0: on scanline → black
    ScanlineConfig cfg2;
    cfg2.intensity = 1.0f;
    cfg2.lineWidth = 1;
    ScanlineRenderer r2(cfg2);
    ScanlineInput input3;
    input3.color = Vec3(0.4f, 0.6f, 0.8f);
    input3.screenY = 0;
    ScanlineResult result3 = r2.computePixel(input3);
    CHECK(result3.valid == true);
    CHECK_NEAR(result3.color.x, 0.0f, 0.00001f);
    CHECK_NEAR(result3.color.y, 0.0f, 0.00001f);
    CHECK_NEAR(result3.color.z, 0.0f, 0.00001f);

    // intensity=1.0: not on scanline → unchanged
    ScanlineInput input4;
    input4.color = Vec3(0.4f, 0.6f, 0.8f);
    input4.screenY = 1;
    ScanlineResult result4 = r2.computePixel(input4);
    CHECK(result4.valid == true);
    CHECK_NEAR(result4.color.x, 0.4f, 0.00001f);
    CHECK_NEAR(result4.color.y, 0.6f, 0.00001f);
    CHECK_NEAR(result4.color.z, 0.8f, 0.00001f);
}

// ---- computePixel: lineWidth=2 ----
static void test_compute_pixel_line_width_2() {
    printf("-- computePixel Line Width 2 --\n");
    ScanlineConfig cfg;
    cfg.intensity = 0.5f;
    cfg.lineWidth = 2;
    ScanlineRenderer r(cfg);

    // Rows 0,1 are scanlines; row 2 is not
    ScanlineInput input1;
    input1.color = Vec3(0.4f, 0.4f, 0.4f);
    input1.screenY = 0;
    ScanlineResult result1 = r.computePixel(input1);
    CHECK(result1.onScanline == true);
    CHECK_NEAR(result1.color.x, 0.2f, 0.00001f);

    ScanlineInput input2;
    input2.color = Vec3(0.4f, 0.4f, 0.4f);
    input2.screenY = 1;
    ScanlineResult result2 = r.computePixel(input2);
    CHECK(result2.onScanline == true);
    CHECK_NEAR(result2.color.x, 0.2f, 0.00001f);

    ScanlineInput input3;
    input3.color = Vec3(0.4f, 0.4f, 0.4f);
    input3.screenY = 2;
    ScanlineResult result3 = r.computePixel(input3);
    CHECK(result3.onScanline == false);
    CHECK_NEAR(result3.color.x, 0.4f, 0.00001f);

    ScanlineInput input4;
    input4.color = Vec3(0.4f, 0.4f, 0.4f);
    input4.screenY = 3;
    ScanlineResult result4 = r.computePixel(input4);
    CHECK(result4.onScanline == true);
    CHECK_NEAR(result4.color.x, 0.2f, 0.00001f);
}

// ---- computePixel: clamping ----
static void test_compute_pixel_clamping() {
    printf("-- computePixel Clamping --\n");
    ScanlineConfig cfg;
    cfg.intensity = 0.5f;
    cfg.lineWidth = 1;
    ScanlineRenderer r(cfg);

    // On scanline with value > 1.0: 1.5 * 0.5 = 0.75, within range
    ScanlineInput input1;
    input1.color = Vec3(1.5f, 1.5f, 1.5f);
    input1.screenY = 0;
    ScanlineResult result1 = r.computePixel(input1);
    CHECK(result1.valid == true);
    CHECK_NEAR(result1.color.x, 0.75f, 0.00001f);

    // Not on scanline with value > 1.0: 1.5 * 1.0 = 1.5, clamped to 1.0
    ScanlineInput input2;
    input2.color = Vec3(1.5f, 1.5f, 1.5f);
    input2.screenY = 1;
    ScanlineResult result2 = r.computePixel(input2);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 1.0f, 0.00001f);
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    printf("-- applyToBuffer --\n");
    ScanlineConfig cfg;
    cfg.intensity = 0.5f;
    cfg.lineWidth = 1;
    ScanlineRenderer r(cfg);

    // 4x2 buffer (width=4, height=2), all pixels 0.4
    std::vector<ScanlineInput> inputs;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 4; ++x) {
            ScanlineInput in;
            in.color = Vec3(0.4f, 0.4f, 0.4f);
            in.screenX = x;
            in.screenY = y;
            inputs.push_back(in);
        }
    }

    std::vector<Vec3> out;
    r.applyToBuffer(inputs, out);

    CHECK(out.size() == 8);

    // Row 0 (scanline): 0.4 * 0.5 = 0.2
    for (int x = 0; x < 4; ++x) {
        CHECK_NEAR(out[x].x, 0.2f, 0.00001f);
        CHECK_NEAR(out[x].y, 0.2f, 0.00001f);
        CHECK_NEAR(out[x].z, 0.2f, 0.00001f);
    }

    // Row 1 (not scanline): 0.4 * 1.0 = 0.4
    for (int x = 0; x < 4; ++x) {
        CHECK_NEAR(out[4 + x].x, 0.4f, 0.00001f);
        CHECK_NEAR(out[4 + x].y, 0.4f, 0.00001f);
        CHECK_NEAR(out[4 + x].z, 0.4f, 0.00001f);
    }
}

// ---- applyToBuffer: disabled ----
static void test_apply_to_buffer_disabled() {
    printf("-- applyToBuffer Disabled --\n");
    ScanlineConfig cfg;
    cfg.enabled = false;
    ScanlineRenderer r(cfg);

    std::vector<ScanlineInput> inputs;
    for (int i = 0; i < 6; ++i) {
        ScanlineInput in;
        in.color = Vec3(0.1f * i, 0.2f * i, 0.3f * i);
        in.screenY = i;
        inputs.push_back(in);
    }

    std::vector<Vec3> out;
    r.applyToBuffer(inputs, out);

    CHECK(out.size() == 6);
    for (int i = 0; i < 6; ++i) {
        CHECK_NEAR(out[i].x, 0.1f * i, 0.00001f);
        CHECK_NEAR(out[i].y, 0.2f * i, 0.00001f);
        CHECK_NEAR(out[i].z, 0.3f * i, 0.00001f);
    }
}

// ---- applyToBuffer: various intensities ----
static void test_apply_to_buffer_intensities() {
    printf("-- applyToBuffer Intensities --\n");

    // intensity=0.0: passthrough
    ScanlineConfig cfg0;
    cfg0.intensity = 0.0f;
    ScanlineRenderer r0(cfg0);
    std::vector<ScanlineInput> inputs;
    for (int y = 0; y < 4; ++y) {
        ScanlineInput in;
        in.color = Vec3(0.5f, 0.5f, 0.5f);
        in.screenY = y;
        inputs.push_back(in);
    }
    std::vector<Vec3> out0;
    r0.applyToBuffer(inputs, out0);
    for (int i = 0; i < 4; ++i) {
        CHECK_NEAR(out0[i].x, 0.5f, 0.00001f);
    }

    // intensity=1.0: scanlines are black
    ScanlineConfig cfg1;
    cfg1.intensity = 1.0f;
    cfg1.lineWidth = 1;
    ScanlineRenderer r1(cfg1);
    std::vector<Vec3> out1;
    r1.applyToBuffer(inputs, out1);
    CHECK_NEAR(out1[0].x, 0.0f, 0.00001f);
    CHECK_NEAR(out1[1].x, 0.5f, 0.00001f);
    CHECK_NEAR(out1[2].x, 0.0f, 0.00001f);
    CHECK_NEAR(out1[3].x, 0.5f, 0.00001f);

    // intensity=0.25
    ScanlineConfig cfg2;
    cfg2.intensity = 0.25f;
    cfg2.lineWidth = 1;
    ScanlineRenderer r2(cfg2);
    std::vector<Vec3> out2;
    r2.applyToBuffer(inputs, out2);
    CHECK_NEAR(out2[0].x, 0.375f, 0.00001f);
    CHECK_NEAR(out2[1].x, 0.5f, 0.00001f);
    CHECK_NEAR(out2[2].x, 0.375f, 0.00001f);
    CHECK_NEAR(out2[3].x, 0.5f, 0.00001f);
}

// ---- Accessors ----
static void test_accessors() {
    printf("-- Accessors --\n");
    ScanlineRenderer r;

    CHECK_NEAR(r.intensity(), 0.5f, 0.00001f);
    CHECK(r.lineWidth() == 1);
    CHECK(r.isEnabled() == true);

    r.setIntensity(0.3f);
    CHECK_NEAR(r.intensity(), 0.3f, 0.00001f);

    r.setIntensity(2.0f);
    CHECK_NEAR(r.intensity(), 1.0f, 0.00001f);

    r.setIntensity(-1.0f);
    CHECK_NEAR(r.intensity(), 0.0f, 0.00001f);

    r.setLineWidth(3);
    CHECK(r.lineWidth() == 3);

    r.setLineWidth(0);
    CHECK(r.lineWidth() == 1);

    r.setLineWidth(100);
    CHECK(r.lineWidth() == 16);

    r.setEnabled(false);
    CHECK(r.isEnabled() == false);

    r.setEnabled(true);
    CHECK(r.isEnabled() == true);
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    printf("-- Full Pipeline --\n");

    ScanlineRenderer r1;

    // Default: intensity=0.5, lineWidth=1
    ScanlineInput input;
    input.color = Vec3(0.8f, 0.6f, 0.4f);
    input.screenX = 5;
    input.screenY = 0;  // on scanline

    ScanlineResult result = r1.computePixel(input);
    CHECK(result.valid == true);
    CHECK(result.onScanline == true);
    CHECK_NEAR(result.color.x, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.2f, 0.00001f);
    CHECK_NEAR(result.intensity, 0.5f, 0.00001f);
    CHECK_NEAR(result.originalColor.x, 0.8f, 0.00001f);

    // Toggle off → passthrough
    r1.setEnabled(false);
    ScanlineResult result2 = r1.computePixel(input);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 0.8f, 0.00001f);
    CHECK_NEAR(result2.color.y, 0.6f, 0.00001f);
    CHECK_NEAR(result2.color.z, 0.4f, 0.00001f);
    CHECK_NEAR(result2.intensity, 0.0f, 0.00001f);

    // Re-enable with different intensity
    r1.setEnabled(true);
    r1.setIntensity(0.75f);
    r1.setLineWidth(2);
    ScanlineResult result3 = r1.computePixel(input);
    CHECK(result3.valid == true);
    CHECK(result3.onScanline == true);  // row 0 is scanline with lineWidth=2
    CHECK_NEAR(result3.color.x, 0.8f * 0.25f, 0.00001f);
    CHECK_NEAR(result3.color.y, 0.6f * 0.25f, 0.00001f);
    CHECK_NEAR(result3.color.z, 0.4f * 0.25f, 0.00001f);

    // Full buffer passthrough when disabled
    r1.setEnabled(false);
    std::vector<ScanlineInput> inputs;
    for (int y = 0; y < 6; ++y) {
        ScanlineInput in;
        in.color = Vec3(0.1f * y, 0.2f * y, 0.3f * y);
        in.screenY = y;
        inputs.push_back(in);
    }
    std::vector<Vec3> out;
    r1.applyToBuffer(inputs, out);
    CHECK(out.size() == 6);
    for (int i = 0; i < 6; ++i) {
        CHECK_NEAR(out[i].x, 0.1f * i, 0.00001f);
        CHECK_NEAR(out[i].y, 0.2f * i, 0.00001f);
        CHECK_NEAR(out[i].z, 0.3f * i, 0.00001f);
    }

    // Full buffer with scanlines
    r1.setEnabled(true);
    r1.setIntensity(0.5f);
    r1.setLineWidth(1);
    std::vector<Vec3> out2;
    r1.applyToBuffer(inputs, out2);
    CHECK(out2.size() == 6);
    for (int i = 0; i < 6; ++i) {
        if (i % 2 == 0) {
            // scanline row: 0.5 multiplier
            CHECK_NEAR(out2[i].x, 0.1f * i * 0.5f, 0.00001f);
            CHECK_NEAR(out2[i].y, 0.2f * i * 0.5f, 0.00001f);
            CHECK_NEAR(out2[i].z, 0.3f * i * 0.5f, 0.00001f);
        } else {
            // non-scanline row: full color, clamped to [0,1]
            float vx = std::min(1.0f, 0.1f * i);
            float vy = std::min(1.0f, 0.2f * i);
            float vz = std::min(1.0f, 0.3f * i);
            CHECK_NEAR(out2[i].x, vx, 0.00001f);
            CHECK_NEAR(out2[i].y, vy, 0.00001f);
            CHECK_NEAR(out2[i].z, vz, 0.00001f);
        }
    }
}

// ---- Determinism ----
static void test_determinism() {
    printf("-- Determinism --\n");
    ScanlineConfig cfg;
    cfg.intensity = 0.7f;
    cfg.lineWidth = 2;
    ScanlineRenderer r(cfg);

    ScanlineInput input;
    input.color = Vec3(0.33f, 0.66f, 0.11f);
    input.screenY = 5;

    ScanlineResult r1 = r.computePixel(input);
    ScanlineResult r2 = r.computePixel(input);

    CHECK_NEAR(r1.color.x, r2.color.x, 0.00001f);
    CHECK_NEAR(r1.color.y, r2.color.y, 0.00001f);
    CHECK_NEAR(r1.color.z, r2.color.z, 0.00001f);
    CHECK_NEAR(r1.intensity, r2.intensity, 0.00001f);
    CHECK(r1.onScanline == r2.onScanline);
}

int main() {
    printf("=== Scanlines System Tests (Step 29v) ===\n\n");

    test_config();
    test_clamp();
    test_is_on_scanline();
    test_scanline_multiplier();
    test_compute_pixel_disabled();
    test_compute_pixel_zero_intensity();
    test_compute_pixel_full();
    test_compute_pixel_line_width_2();
    test_compute_pixel_clamping();
    test_apply_to_buffer();
    test_apply_to_buffer_disabled();
    test_apply_to_buffer_intensities();
    test_accessors();
    test_full_pipeline();
    test_determinism();

    printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
