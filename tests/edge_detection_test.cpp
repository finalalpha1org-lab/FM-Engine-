// ============================================================================
// FM Engine — Edge Detection System Tests (Step 29w)
// ============================================================================
#include "../engine/rendering/EdgeDetection.h"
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
    EdgeDetectionConfig cfg;
    CHECK(cfg.method == EdgeDetectionMethod::Sobel);
    CHECK_NEAR(cfg.threshold, 0.1f, 0.00001f);
    CHECK_NEAR(cfg.strength, 1.0f, 0.00001f);
    CHECK(cfg.enabled == true);

    cfg.method = EdgeDetectionMethod::Laplacian;
    cfg.threshold = 0.2f;
    cfg.strength = 0.5f;
    cfg.enabled = false;
    CHECK(cfg.method == EdgeDetectionMethod::Laplacian);
    CHECK_NEAR(cfg.threshold, 0.2f, 0.00001f);
    CHECK_NEAR(cfg.strength, 0.5f, 0.00001f);
    CHECK(cfg.enabled == false);

    EdgeDetectionRenderer r(cfg);
    CHECK(r.method() == EdgeDetectionMethod::Laplacian);
    CHECK_NEAR(r.threshold(), 0.2f, 0.00001f);
    CHECK_NEAR(r.strength(), 0.5f, 0.00001f);
    CHECK(r.isEnabled() == false);

    // setConfig
    EdgeDetectionConfig cfg2;
    cfg2.method = EdgeDetectionMethod::Sobel;
    cfg2.threshold = 0.0f;
    cfg2.strength = 0.8f;
    cfg2.enabled = true;
    r.setConfig(cfg2);
    CHECK(r.method() == EdgeDetectionMethod::Sobel);
    CHECK_NEAR(r.threshold(), 0.0f, 0.00001f);
    CHECK_NEAR(r.strength(), 0.8f, 0.00001f);
    CHECK(r.isEnabled() == true);
}

// ---- Clamp ----
static void test_clamp() {
    printf("-- Clamp --\n");
    CHECK_NEAR(EdgeDetectionRenderer::clampThreshold(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampThreshold(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampThreshold(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampThreshold(2.0f), 1.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampThreshold(-1.0f), 0.0f, 0.00001f);

    CHECK_NEAR(EdgeDetectionRenderer::clampStrength(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampStrength(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampStrength(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampStrength(2.0f), 1.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampStrength(-1.0f), 0.0f, 0.00001f);

    CHECK_NEAR(EdgeDetectionRenderer::clampChannel(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampChannel(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampChannel(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampChannel(1.5f), 1.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::clampChannel(-0.5f), 0.0f, 0.00001f);
}

// ---- sampleLuminance ----
static void test_sample_luminance() {
    printf("-- sampleLuminance --\n");
    std::vector<Vec3> buffer;
    buffer.push_back(Vec3(0.0f, 0.0f, 0.0f));  // (0,0)
    buffer.push_back(Vec3(0.3f, 0.3f, 0.3f));  // (1,0)
    buffer.push_back(Vec3(0.6f, 0.6f, 0.6f));  // (2,0)
    buffer.push_back(Vec3(0.9f, 0.9f, 0.9f));  // (0,1)
    buffer.push_back(Vec3(0.2f, 0.2f, 0.2f));  // (1,1)
    buffer.push_back(Vec3(0.5f, 0.5f, 0.5f));  // (2,1)

    // (0,0): lum = 0
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(buffer, 0, 0, 3, 2), 0.0f, 0.00001f);
    // (1,0): lum = 0.3
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(buffer, 1, 0, 3, 2), 0.3f, 0.00001f);
    // (2,1): lum = 0.5
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(buffer, 2, 1, 3, 2), 0.5f, 0.00001f);

    // Bounds clamping: out of bounds samples edge
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(buffer, -1, 0, 3, 2), 0.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(buffer, 5, 0, 3, 2), 0.6f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(buffer, 0, -1, 3, 2), 0.0f, 0.00001f);
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(buffer, 0, 5, 3, 2), 0.9f, 0.00001f);

    // Empty buffer
    std::vector<Vec3> empty;
    CHECK_NEAR(EdgeDetectionRenderer::sampleLuminance(empty, 0, 0, 3, 2), 0.0f, 0.00001f);
}

// ---- Sobel: vertical edge ----
static void test_sobel_vertical_edge() {
    printf("-- Sobel Vertical Edge --\n");
    // 3x3: left=0, right=1
    //   0  1  1
    //   0  1  1
    //   0  1  1
    std::vector<Vec3> buffer;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            float v = (x >= 1) ? 1.0f : 0.0f;
            buffer.push_back(Vec3(v, v, v));
        }
    }

    float gx = 0.0f, gy = 0.0f;
    EdgeDetectionRenderer::sobelGradients(buffer, 1, 1, 3, 3, gx, gy);
    // Gx = (1+2+1) - (0+0+0) = 4
    CHECK_NEAR(gx, 4.0f, 0.00001f);
    // Gy = (0+2+1) - (0+2+1) = 0
    CHECK_NEAR(gy, 0.0f, 0.00001f);
}

// ---- Sobel: horizontal edge ----
static void test_sobel_horizontal_edge() {
    printf("-- Sobel Horizontal Edge --\n");
    // 3x3: top=0, bottom=1
    //   0  0  0
    //   0  0  0
    //   1  1  1
    std::vector<Vec3> buffer;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            float v = (y >= 2) ? 1.0f : 0.0f;
            buffer.push_back(Vec3(v, v, v));
        }
    }

    float gx = 0.0f, gy = 0.0f;
    EdgeDetectionRenderer::sobelGradients(buffer, 1, 1, 3, 3, gx, gy);
    // Gx = (1+2+1) - (0+0+0) = 4... wait, let me recalculate.
    // p00=0, p10=0, p20=0 (top row, y=0)
    // p01=0, p11=0, p21=0 (middle row, y=1)
    // p02=1, p12=1, p22=1 (bottom row, y=2)
    // Gx = (p20 + 2*p21 + p22) - (p00 + 2*p01 + p02) = (0+0+1) - (0+0+1) = 0
    CHECK_NEAR(gx, 0.0f, 0.00001f);
    // Gy = (p02 + 2*p12 + p22) - (p00 + 2*p10 + p20) = (1+2+1) - (0+0+0) = 4
    CHECK_NEAR(gy, 4.0f, 0.00001f);
}

// ---- Sobel: flat area ----
static void test_sobel_flat() {
    printf("-- Sobel Flat Area --\n");
    // All 0.5
    std::vector<Vec3> buffer;
    for (int i = 0; i < 9; ++i) {
        buffer.push_back(Vec3(0.5f, 0.5f, 0.5f));
    }

    float gx = 0.0f, gy = 0.0f;
    EdgeDetectionRenderer::sobelGradients(buffer, 1, 1, 3, 3, gx, gy);
    CHECK_NEAR(gx, 0.0f, 0.00001f);
    CHECK_NEAR(gy, 0.0f, 0.00001f);
}

// ---- Sobel: diagonal edge ----
static void test_sobel_diagonal_edge() {
    printf("-- Sobel Diagonal Edge --\n");
    // 3x3: diagonal from top-left to bottom-right
    //   0  0  1
    //   0  1  1
    //   0  1  1
    std::vector<Vec3> buffer;
    float vals[3][3] = {
        {0.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 1.0f},
        {0.0f, 1.0f, 1.0f}
    };
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            buffer.push_back(Vec3(vals[y][x], vals[y][x], vals[y][x]));
        }
    }

    float gx = 0.0f, gy = 0.0f;
    EdgeDetectionRenderer::sobelGradients(buffer, 1, 1, 3, 3, gx, gy);
    // p00=0, p10=0, p20=1
    // p01=0, p11=1, p21=1
    // p02=0, p12=1, p22=1
    // Gx = (p20 + 2*p21 + p22) - (p00 + 2*p01 + p02) = (1+2+1) - (0+0+0) = 4
    CHECK_NEAR(gx, 4.0f, 0.00001f);
    // Gy = (p02 + 2*p12 + p22) - (p00 + 2*p10 + p20) = (0+2+1) - (0+0+1) = 2
    CHECK_NEAR(gy, 2.0f, 0.00001f);
}

// ---- Laplacian ----
static void test_laplacian() {
    printf("-- Laplacian --\n");
    // Center=1, surrounded by 0
    //   0  0  0
    //   0  1  0
    //   0  0  0
    std::vector<Vec3> buffer;
    float vals[3][3] = {
        {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f}
    };
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            buffer.push_back(Vec3(vals[y][x], vals[y][x], vals[y][x]));
        }
    }

    float lap = EdgeDetectionRenderer::laplacianGradient(buffer, 1, 1, 3, 3);
    // up + down + left + right - 4*center = 0+0+0+0 - 4*1 = -4
    CHECK_NEAR(lap, -4.0f, 0.00001f);

    // Flat area: Laplacian = 0
    std::vector<Vec3> flat;
    for (int i = 0; i < 9; ++i) {
        flat.push_back(Vec3(0.5f, 0.5f, 0.5f));
    }
    float lap2 = EdgeDetectionRenderer::laplacianGradient(flat, 1, 1, 3, 3);
    CHECK_NEAR(lap2, 0.0f, 0.00001f);
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    printf("-- computePixel Disabled --\n");
    EdgeDetectionConfig cfg;
    cfg.enabled = false;
    EdgeDetectionRenderer r(cfg);

    std::vector<Vec3> buffer;
    for (int i = 0; i < 9; ++i) {
        buffer.push_back(Vec3(0.5f, 0.5f, 0.5f));
    }

    EdgeDetectionInput input;
    input.color = Vec3(0.5f, 0.5f, 0.5f);
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.0f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.0f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.0f, 0.00001f);
    CHECK_NEAR(result.edgeValue, 0.0f, 0.00001f);
}

// ---- computePixel: zero strength ----
static void test_compute_pixel_zero_strength() {
    printf("-- computePixel Zero Strength --\n");
    EdgeDetectionConfig cfg;
    cfg.strength = 0.0f;
    EdgeDetectionRenderer r(cfg);

    std::vector<Vec3> buffer;
    for (int i = 0; i < 9; ++i) {
        buffer.push_back(Vec3(0.5f, 0.5f, 0.5f));
    }

    EdgeDetectionInput input;
    input.color = Vec3(0.5f, 0.5f, 0.5f);
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.0f, 0.00001f);
    CHECK_NEAR(result.edgeValue, 0.0f, 0.00001f);
}

// ---- computePixel: Sobel edge ----
static void test_compute_pixel_sobel() {
    printf("-- computePixel Sobel --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 0.0f;
    cfg.strength = 1.0f;
    EdgeDetectionRenderer r(cfg);

    // 3x3 vertical edge
    std::vector<Vec3> buffer;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            float v = (x >= 1) ? 1.0f : 0.0f;
            buffer.push_back(Vec3(v, v, v));
        }
    }

    // Center pixel (1,1): Gx=4, Gy=0, mag=4, edgeVal = 4/4 = 1.0
    EdgeDetectionInput input;
    input.color = buffer[4];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    CHECK_NEAR(result.gradientX, 4.0f, 0.00001f);
    CHECK_NEAR(result.gradientY, 0.0f, 0.00001f);
    CHECK_NEAR(result.gradientMagnitude, 4.0f, 0.00001f);
    CHECK_NEAR(result.edgeValue, 1.0f, 0.00001f);
    CHECK_NEAR(result.color.x, 1.0f, 0.00001f);
    CHECK_NEAR(result.color.y, 1.0f, 0.00001f);
    CHECK_NEAR(result.color.z, 1.0f, 0.00001f);
    CHECK_NEAR(result.originalColor.x, 1.0f, 0.00001f);
}

// ---- computePixel: Sobel flat area ----
static void test_compute_pixel_sobel_flat() {
    printf("-- computePixel Sobel Flat --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 0.0f;
    cfg.strength = 1.0f;
    EdgeDetectionRenderer r(cfg);

    std::vector<Vec3> buffer;
    for (int i = 0; i < 9; ++i) {
        buffer.push_back(Vec3(0.5f, 0.5f, 0.5f));
    }

    EdgeDetectionInput input;
    input.color = buffer[4];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    CHECK_NEAR(result.gradientX, 0.0f, 0.00001f);
    CHECK_NEAR(result.gradientY, 0.0f, 0.00001f);
    CHECK_NEAR(result.gradientMagnitude, 0.0f, 0.00001f);
    CHECK_NEAR(result.edgeValue, 0.0f, 0.00001f);
    CHECK_NEAR(result.color.x, 0.0f, 0.00001f);
}

// ---- computePixel: threshold ----
static void test_compute_pixel_threshold() {
    printf("-- computePixel Threshold --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 2.0f;  // gradient magnitude 2.0 needed
    cfg.strength = 1.0f;
    EdgeDetectionRenderer r(cfg);

    // 3x3: small gradient. Left=0, center=0.5, right=1
    //   0   0.5   1
    //   0   0.5   1
    //   0   0.5   1
    std::vector<Vec3> buffer;
    float vals[3][3] = {
        {0.0f, 0.5f, 1.0f},
        {0.0f, 0.5f, 1.0f},
        {0.0f, 0.5f, 1.0f}
    };
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            buffer.push_back(Vec3(vals[y][x], vals[y][x], vals[y][x]));
        }
    }

    EdgeDetectionInput input;
    input.color = buffer[4];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    // Gx = (1 + 2*1 + 1) - (0 + 2*0 + 0) = 4... wait.
    // p00=0, p10=0.5, p20=1 (top row)
    // p01=0, p11=0.5, p21=1 (middle row)
    // p02=0, p12=0.5, p22=1 (bottom row)
    // Gx = (p20 + 2*p21 + p22) - (p00 + 2*p01 + p02) = (1+2+1) - (0+0+0) = 4
    // That's above threshold 2.0, so edge is present.
    EdgeDetectionResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    CHECK_NEAR(result.gradientMagnitude, 4.0f, 0.00001f);
    CHECK_NEAR(result.edgeValue, 1.0f, 0.00001f);

    // Now with a smaller gradient and high threshold
    // 3x3: 0 → 0.1 transition, Gx = 0.4
    std::vector<Vec3> buffer2;
    float vals2[3][3] = {
        {0.0f, 0.1f, 0.1f},
        {0.0f, 0.1f, 0.1f},
        {0.0f, 0.1f, 0.1f}
    };
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            buffer2.push_back(Vec3(vals2[y][x], vals2[y][x], vals2[y][x]));
        }
    }
    EdgeDetectionInput input2;
    input2.color = buffer2[4];
    input2.screenX = 1;
    input2.screenY = 1;
    input2.bufferWidth = 3;
    input2.bufferHeight = 3;

    // Threshold = 0.5: gradient 0.4 < 0.5 → no edge
    cfg.threshold = 0.5f;
    EdgeDetectionRenderer r2(cfg);
    EdgeDetectionResult result2 = r2.computePixel(input2, buffer2);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.gradientMagnitude, 0.4f, 0.00001f);
    CHECK_NEAR(result2.edgeValue, 0.0f, 0.00001f);
    CHECK_NEAR(result2.color.x, 0.0f, 0.00001f);

    // Threshold = 0.3: gradient 0.4 >= 0.3 → edge present, edgeVal = 0.4/4 = 0.1
    EdgeDetectionConfig cfg3;
    cfg3.method = EdgeDetectionMethod::Sobel;
    cfg3.threshold = 0.3f;
    cfg3.strength = 1.0f;
    EdgeDetectionRenderer r3(cfg3);
    EdgeDetectionResult result3 = r3.computePixel(input2, buffer2);
    CHECK(result3.valid == true);
    CHECK_NEAR(result3.edgeValue, 0.1f, 0.00001f);
}

// ---- computePixel: strength ----
static void test_compute_pixel_strength() {
    printf("-- computePixel Strength --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 0.0f;
    cfg.strength = 0.5f;
    EdgeDetectionRenderer r(cfg);

    // 3x3 vertical edge (gradient = 4)
    std::vector<Vec3> buffer;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            float v = (x >= 1) ? 1.0f : 0.0f;
            buffer.push_back(Vec3(v, v, v));
        }
    }

    EdgeDetectionInput input;
    input.color = buffer[4];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    // mag = 4, edgeVal = (4/4) * 0.5 = 0.5
    CHECK_NEAR(result.edgeValue, 0.5f, 0.00001f);
    CHECK_NEAR(result.color.x, 0.5f, 0.00001f);
}

// ---- computePixel: Laplacian ----
static void test_compute_pixel_laplacian() {
    printf("-- computePixel Laplacian --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Laplacian;
    cfg.threshold = 0.0f;
    cfg.strength = 1.0f;
    EdgeDetectionRenderer r(cfg);

    // Center=1, surrounded by 0
    std::vector<Vec3> buffer;
    float vals[3][3] = {
        {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f}
    };
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            buffer.push_back(Vec3(vals[y][x], vals[y][x], vals[y][x]));
        }
    }

    EdgeDetectionInput input;
    input.color = buffer[4];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    // Laplacian = -4, magnitude = 4, edgeVal = 4/4 = 1.0
    CHECK_NEAR(result.gradientMagnitude, 4.0f, 0.00001f);
    CHECK_NEAR(result.edgeValue, 1.0f, 0.00001f);
    CHECK_NEAR(result.color.x, 1.0f, 0.00001f);
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    printf("-- applyToBuffer --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 0.0f;
    cfg.strength = 1.0f;
    EdgeDetectionRenderer r(cfg);

    // 4x4 buffer with vertical edge at x=2
    std::vector<Vec3> input;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            float v = (x >= 2) ? 1.0f : 0.0f;
            input.push_back(Vec3(v, v, v));
        }
    }

    std::vector<Vec3> out;
    r.applyToBuffer(input, 4, 4, out);

    CHECK(out.size() == 16);

    // At x=2 (edge): gradient = 4, edgeVal = 1.0
    // Interior pixels away from edge: gradient = 0, edgeVal = 0.0
    // Edge at x=2 means pixels at x=1 and x=2 will have high gradient.
    // x=1: left=0, right=1 → Gx=4 → edge
    // x=2: left=1, right=1... wait, x=2 has left=1 (x=1) and right=1 (x=3).
    // Actually with the vertical edge at x=2:
    // x=0,1: value 0
    // x=2,3: value 1
    // At x=1: p_left=0, p_right=1 → Gx=4
    // At x=2: p_left=0 (x=1), p_right=1 (x=3) → Gx=4

    // All pixels should have edge value 1.0 at x=1 and x=2 (edge columns)
    for (int y = 0; y < 4; ++y) {
        CHECK_NEAR(out[y * 4 + 1].x, 1.0f, 0.00001f);
        CHECK_NEAR(out[y * 4 + 2].x, 1.0f, 0.00001f);
        // x=0 and x=3 are flat: gradient = 0
        CHECK_NEAR(out[y * 4 + 0].x, 0.0f, 0.00001f);
        CHECK_NEAR(out[y * 4 + 3].x, 0.0f, 0.00001f);
    }
}

// ---- applyToBuffer: flat area ----
static void test_apply_to_buffer_flat() {
    printf("-- applyToBuffer Flat --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 0.0f;
    cfg.strength = 1.0f;
    EdgeDetectionRenderer r(cfg);

    // All 0.5
    std::vector<Vec3> input;
    for (int i = 0; i < 16; ++i) {
        input.push_back(Vec3(0.5f, 0.5f, 0.5f));
    }

    std::vector<Vec3> out;
    r.applyToBuffer(input, 4, 4, out);

    CHECK(out.size() == 16);
    for (int i = 0; i < 16; ++i) {
        CHECK_NEAR(out[i].x, 0.0f, 0.00001f);
        CHECK_NEAR(out[i].y, 0.0f, 0.00001f);
        CHECK_NEAR(out[i].z, 0.0f, 0.00001f);
    }
}

// ---- applyToBuffer: disabled ----
static void test_apply_to_buffer_disabled() {
    printf("-- applyToBuffer Disabled --\n");
    EdgeDetectionConfig cfg;
    cfg.enabled = false;
    EdgeDetectionRenderer r(cfg);

    std::vector<Vec3> input;
    for (int i = 0; i < 9; ++i) {
        input.push_back(Vec3(0.5f, 0.5f, 0.5f));
    }

    std::vector<Vec3> out;
    r.applyToBuffer(input, 3, 3, out);

    CHECK(out.size() == 9);
    for (int i = 0; i < 9; ++i) {
        CHECK_NEAR(out[i].x, 0.0f, 0.00001f);
        CHECK_NEAR(out[i].y, 0.0f, 0.00001f);
        CHECK_NEAR(out[i].z, 0.0f, 0.00001f);
    }
}

// ---- applyToBuffer: strength ----
static void test_apply_to_buffer_strength() {
    printf("-- applyToBuffer Strength --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 0.0f;
    cfg.strength = 0.5f;
    EdgeDetectionRenderer r(cfg);

    // 3x3 vertical edge
    std::vector<Vec3> input;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            float v = (x >= 1) ? 1.0f : 0.0f;
            input.push_back(Vec3(v, v, v));
        }
    }

    std::vector<Vec3> out;
    r.applyToBuffer(input, 3, 3, out);

    CHECK(out.size() == 9);
    // Edge pixels: 0.5, non-edge: 0.0
    // Center (1,1) is edge: edgeVal = (4/4) * 0.5 = 0.5
    CHECK_NEAR(out[4].x, 0.5f, 0.00001f);
    // Corner (0,0) sees edge via bounds clamping: gradient=4, edgeVal = 0.5
    CHECK_NEAR(out[0].x, 0.5f, 0.00001f);
    // (0,1) also sees edge via clamping: gradient=4, edgeVal = 0.5
    CHECK_NEAR(out[3].x, 0.5f, 0.00001f);
}

// ---- Accessors ----
static void test_accessors() {
    printf("-- Accessors --\n");
    EdgeDetectionRenderer r;

    CHECK(r.method() == EdgeDetectionMethod::Sobel);
    CHECK_NEAR(r.threshold(), 0.1f, 0.00001f);
    CHECK_NEAR(r.strength(), 1.0f, 0.00001f);
    CHECK(r.isEnabled() == true);

    r.setMethod(EdgeDetectionMethod::Laplacian);
    CHECK(r.method() == EdgeDetectionMethod::Laplacian);

    r.setThreshold(0.3f);
    CHECK_NEAR(r.threshold(), 0.3f, 0.00001f);

    r.setThreshold(2.0f);
    CHECK_NEAR(r.threshold(), 1.0f, 0.00001f);

    r.setThreshold(-1.0f);
    CHECK_NEAR(r.threshold(), 0.0f, 0.00001f);

    r.setStrength(0.7f);
    CHECK_NEAR(r.strength(), 0.7f, 0.00001f);

    r.setStrength(5.0f);
    CHECK_NEAR(r.strength(), 1.0f, 0.00001f);

    r.setStrength(-2.0f);
    CHECK_NEAR(r.strength(), 0.0f, 0.00001f);

    r.setEnabled(false);
    CHECK(r.isEnabled() == false);

    r.setEnabled(true);
    CHECK(r.isEnabled() == true);
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    printf("-- Full Pipeline --\n");

    EdgeDetectionRenderer r1;

    // Default Sobel, threshold=0.1, strength=1.0
    // 3x3 vertical edge
    std::vector<Vec3> buffer;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            float v = (x >= 1) ? 1.0f : 0.0f;
            buffer.push_back(Vec3(v, v, v));
        }
    }

    EdgeDetectionInput input;
    input.color = buffer[4];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult result = r1.computePixel(input, buffer);
    CHECK(result.valid == true);
    CHECK_NEAR(result.gradientMagnitude, 4.0f, 0.00001f);
    CHECK_NEAR(result.edgeValue, 1.0f, 0.00001f);
    CHECK_NEAR(result.color.x, 1.0f, 0.00001f);
    CHECK_NEAR(result.originalColor.x, 1.0f, 0.00001f);

    // Toggle off → all black
    r1.setEnabled(false);
    EdgeDetectionResult result2 = r1.computePixel(input, buffer);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 0.0f, 0.00001f);
    CHECK_NEAR(result2.edgeValue, 0.0f, 0.00001f);

    // Re-enable with Laplacian
    r1.setEnabled(true);
    r1.setMethod(EdgeDetectionMethod::Laplacian);
    r1.setThreshold(0.0f);
    r1.setStrength(1.0f);

    // Center=1 surrounded by 0 → Laplacian edge
    std::vector<Vec3> buffer2;
    float vals[3][3] = {
        {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f}
    };
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            buffer2.push_back(Vec3(vals[y][x], vals[y][x], vals[y][x]));
        }
    }

    EdgeDetectionInput input2;
    input2.color = buffer2[4];
    input2.screenX = 1;
    input2.screenY = 1;
    input2.bufferWidth = 3;
    input2.bufferHeight = 3;

    EdgeDetectionResult result3 = r1.computePixel(input2, buffer2);
    CHECK(result3.valid == true);
    CHECK_NEAR(result3.gradientMagnitude, 4.0f, 0.00001f);
    CHECK_NEAR(result3.edgeValue, 1.0f, 0.00001f);
    CHECK_NEAR(result3.color.x, 1.0f, 0.00001f);

    // Full buffer
    r1.setMethod(EdgeDetectionMethod::Sobel);
    std::vector<Vec3> out;
    r1.applyToBuffer(buffer, 3, 3, out);
    CHECK(out.size() == 9);
    // Edge pixels at x=1 column
    for (int y = 0; y < 3; ++y) {
        CHECK_NEAR(out[y * 3 + 1].x, 1.0f, 0.00001f);
    }
}

// ---- Determinism ----
static void test_determinism() {
    printf("-- Determinism --\n");
    EdgeDetectionConfig cfg;
    cfg.method = EdgeDetectionMethod::Sobel;
    cfg.threshold = 0.0f;
    cfg.strength = 1.0f;
    EdgeDetectionRenderer r(cfg);

    std::vector<Vec3> buffer;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            float v = (x >= 1) ? 1.0f : 0.0f;
            buffer.push_back(Vec3(v, v, v));
        }
    }

    EdgeDetectionInput input;
    input.color = buffer[4];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 3;
    input.bufferHeight = 3;

    EdgeDetectionResult r1 = r.computePixel(input, buffer);
    EdgeDetectionResult r2 = r.computePixel(input, buffer);

    CHECK_NEAR(r1.color.x, r2.color.x, 0.00001f);
    CHECK_NEAR(r1.color.y, r2.color.y, 0.00001f);
    CHECK_NEAR(r1.color.z, r2.color.z, 0.00001f);
    CHECK_NEAR(r1.edgeValue, r2.edgeValue, 0.00001f);
    CHECK_NEAR(r1.gradientX, r2.gradientX, 0.00001f);
    CHECK_NEAR(r1.gradientY, r2.gradientY, 0.00001f);
    CHECK_NEAR(r1.gradientMagnitude, r2.gradientMagnitude, 0.00001f);

    // applyToBuffer determinism
    std::vector<Vec3> out1, out2;
    r.applyToBuffer(buffer, 3, 3, out1);
    r.applyToBuffer(buffer, 3, 3, out2);
    for (int i = 0; i < 9; ++i) {
        CHECK_NEAR(out1[i].x, out2[i].x, 0.00001f);
        CHECK_NEAR(out1[i].y, out2[i].y, 0.00001f);
        CHECK_NEAR(out1[i].z, out2[i].z, 0.00001f);
    }
}

int main() {
    printf("=== Edge Detection System Tests (Step 29w) ===\n\n");

    test_config();
    test_clamp();
    test_sample_luminance();
    test_sobel_vertical_edge();
    test_sobel_horizontal_edge();
    test_sobel_flat();
    test_sobel_diagonal_edge();
    test_laplacian();
    test_compute_pixel_disabled();
    test_compute_pixel_zero_strength();
    test_compute_pixel_sobel();
    test_compute_pixel_sobel_flat();
    test_compute_pixel_threshold();
    test_compute_pixel_strength();
    test_compute_pixel_laplacian();
    test_apply_to_buffer();
    test_apply_to_buffer_flat();
    test_apply_to_buffer_disabled();
    test_apply_to_buffer_strength();
    test_accessors();
    test_full_pipeline();
    test_determinism();

    printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
