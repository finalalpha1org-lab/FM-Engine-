// ============================================================================
// FM Engine — Pixelation System Tests (Step 29u)
// ============================================================================
#include "../engine/rendering/Pixelation.h"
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
    PixelationConfig cfg;
    CHECK(cfg.blockSize == 4);
    CHECK(cfg.strength == 1.0f);
    CHECK(cfg.method == PixelationMethod::PerPixel);
    CHECK(cfg.enabled == true);

    cfg.blockSize = 8;
    cfg.strength = 0.5f;
    cfg.enabled = false;
    CHECK(cfg.blockSize == 8);
    CHECK(cfg.strength == 0.5f);
    CHECK(cfg.enabled == false);

    PixelationRenderer r(cfg);
    CHECK(r.blockSize() == 8);
    CHECK_NEAR(r.strength(), 0.5f, 0.00001f);
    CHECK(r.method() == PixelationMethod::PerPixel);
    CHECK(r.isEnabled() == false);

    // setConfig
    PixelationConfig cfg2;
    cfg2.blockSize = 2;
    cfg2.strength = 0.75f;
    cfg2.method = PixelationMethod::Precomputed;
    cfg2.enabled = true;
    r.setConfig(cfg2);
    CHECK(r.blockSize() == 2);
    CHECK_NEAR(r.strength(), 0.75f, 0.00001f);
    CHECK(r.method() == PixelationMethod::Precomputed);
    CHECK(r.isEnabled() == true);
}

// ---- Clamp ----
static void test_clamp() {
    printf("-- Clamp --\n");
    CHECK_NEAR(PixelationRenderer::clampStrength(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampStrength(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampStrength(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampStrength(2.0f), 1.0f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampStrength(-1.0f), 0.0f, 0.00001f);

    CHECK(PixelationRenderer::clampBlockSize(1) == 1);
    CHECK(PixelationRenderer::clampBlockSize(4) == 4);
    CHECK(PixelationRenderer::clampBlockSize(8) == 8);
    CHECK(PixelationRenderer::clampBlockSize(64) == 64);
    CHECK(PixelationRenderer::clampBlockSize(0) == 1);
    CHECK(PixelationRenderer::clampBlockSize(100) == 64);
    CHECK(PixelationRenderer::clampBlockSize(-5) == 1);

    CHECK_NEAR(PixelationRenderer::clampChannel(0.0f), 0.0f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampChannel(0.5f), 0.5f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampChannel(1.0f), 1.0f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampChannel(1.5f), 1.0f, 0.00001f);
    CHECK_NEAR(PixelationRenderer::clampChannel(-0.5f), 0.0f, 0.00001f);
}

// ---- Block mapping ----
static void test_block_mapping() {
    printf("-- Block Mapping --\n");
    int bs = 4;
    CHECK(PixelationRenderer::blockX(0, bs) == 0);
    CHECK(PixelationRenderer::blockX(1, bs) == 0);
    CHECK(PixelationRenderer::blockX(3, bs) == 0);
    CHECK(PixelationRenderer::blockX(4, bs) == 1);
    CHECK(PixelationRenderer::blockX(7, bs) == 1);
    CHECK(PixelationRenderer::blockX(8, bs) == 2);

    CHECK(PixelationRenderer::blockY(0, bs) == 0);
    CHECK(PixelationRenderer::blockY(3, bs) == 0);
    CHECK(PixelationRenderer::blockY(4, bs) == 1);
    CHECK(PixelationRenderer::blockY(8, bs) == 2);
    CHECK(PixelationRenderer::blockY(15, bs) == 3);

    // block size 2
    bs = 2;
    CHECK(PixelationRenderer::blockX(0, bs) == 0);
    CHECK(PixelationRenderer::blockX(1, bs) == 0);
    CHECK(PixelationRenderer::blockX(2, bs) == 1);
    CHECK(PixelationRenderer::blockX(3, bs) == 1);
    CHECK(PixelationRenderer::blockX(4, bs) == 2);
}

// ---- computeBlockAverage ----
static void test_block_average() {
    printf("-- Block Average --\n");

    // 4x4 buffer, block size 2
    // Layout:
    //   (0,0)=0.0  (1,0)=1.0  (2,0)=2.0  (3,0)=3.0
    //   (0,1)=4.0  (1,1)=5.0  (2,1)=6.0  (3,1)=7.0
    //   (0,2)=8.0  (1,2)=9.0  (2,2)=10.0 (3,2)=11.0
    //   (0,3)=12.0 (1,3)=13.0 (2,3)=14.0 (3,3)=15.0
    std::vector<Vec3> buffer;
    for (int i = 0; i < 16; ++i) {
        float v = static_cast<float>(i);
        buffer.push_back(Vec3(v, v, v));
    }

    // Block (0,0): pixels (0,0),(1,0),(0,1),(1,1) → avg = (0+1+4+5)/4 = 2.5
    Vec3 avg00 = PixelationRenderer::computeBlockAverage(buffer, 0, 0, 4, 4, 2);
    CHECK_NEAR(avg00.x, 2.5f, 0.00001f);
    CHECK_NEAR(avg00.y, 2.5f, 0.00001f);
    CHECK_NEAR(avg00.z, 2.5f, 0.00001f);

    // Block (1,0): pixels (2,0),(3,0),(2,1),(3,1) → avg = (2+3+6+7)/4 = 4.5
    Vec3 avg10 = PixelationRenderer::computeBlockAverage(buffer, 2, 0, 4, 4, 2);
    CHECK_NEAR(avg10.x, 4.5f, 0.00001f);

    // Block (0,1): pixels (0,2),(1,2),(0,3),(1,3) → avg = (8+9+12+13)/4 = 10.0
    Vec3 avg01 = PixelationRenderer::computeBlockAverage(buffer, 0, 2, 4, 4, 2);
    CHECK_NEAR(avg01.x, 10.5f, 0.00001f);

    // Block (1,1): pixels (2,2),(3,2),(2,3),(3,3) → avg = (10+11+14+15)/4 = 12.5
    Vec3 avg11 = PixelationRenderer::computeBlockAverage(buffer, 2, 2, 4, 4, 2);
    CHECK_NEAR(avg11.x, 12.5f, 0.00001f);

    // Block size 4 on 4x4: entire buffer is one block
    Vec3 avgAll = PixelationRenderer::computeBlockAverage(buffer, 0, 0, 4, 4, 4);
    CHECK_NEAR(avgAll.x, 7.5f, 0.00001f);  // avg of 0..15 = 7.5

    // Block size 1: each pixel is its own block
    Vec3 avg1 = PixelationRenderer::computeBlockAverage(buffer, 3, 2, 4, 4, 1);
    CHECK_NEAR(avg1.x, 11.0f, 0.00001f);

    // Non-square buffer: 8x4, block size 2
    // Layout: row0: 0-7, row1: 8-15, row2: 16-23, row3: 24-31
    std::vector<Vec3> buffer2;
    for (int i = 0; i < 32; ++i) {
        float v = static_cast<float>(i);
        buffer2.push_back(Vec3(v, v, v));
    }
    // Block at (0,0): pixels (0,0)..(1,0) and (0,1)..(1,1) → (0+1+8+9)/4 = 4.5
    Vec3 avg2 = PixelationRenderer::computeBlockAverage(buffer2, 0, 0, 8, 4, 2);
    CHECK_NEAR(avg2.x, 4.5f, 0.00001f);

    // Edge block: last block in 8x4 with size 2
    // Block (3,1): pixels (6,2)..(7,2) and (6,3)..(7,3) → (22+23+30+31)/4 = 26.5
    Vec3 avg3 = PixelationRenderer::computeBlockAverage(buffer2, 6, 2, 8, 4, 2);
    CHECK_NEAR(avg3.x, 26.5f, 0.00001f);

    // Different colors per channel
    std::vector<Vec3> buffer3;
    buffer3.push_back(Vec3(0.0f, 1.0f, 0.5f));
    buffer3.push_back(Vec3(0.0f, 1.0f, 0.5f));
    buffer3.push_back(Vec3(0.0f, 1.0f, 0.5f));
    buffer3.push_back(Vec3(0.0f, 1.0f, 0.5f));
    Vec3 avg3c = PixelationRenderer::computeBlockAverage(buffer3, 0, 0, 2, 2, 2);
    CHECK_NEAR(avg3c.x, 0.0f, 0.00001f);
    CHECK_NEAR(avg3c.y, 1.0f, 0.00001f);
    CHECK_NEAR(avg3c.z, 0.5f, 0.00001f);

    // Out of bounds buffer
    std::vector<Vec3> emptyBuf;
    Vec3 avgEmpty = PixelationRenderer::computeBlockAverage(emptyBuf, 0, 0, 4, 4, 2);
    CHECK_NEAR(avgEmpty.x, 0.0f, 0.00001f);
    CHECK_NEAR(avgEmpty.y, 0.0f, 0.00001f);
    CHECK_NEAR(avgEmpty.z, 0.0f, 0.00001f);
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    printf("-- computePixel Disabled --\n");
    PixelationConfig cfg;
    cfg.enabled = false;
    PixelationRenderer r(cfg);

    std::vector<Vec3> buffer = {Vec3(0.1f, 0.2f, 0.3f), Vec3(0.4f, 0.5f, 0.6f)};
    PixelationInput input;
    input.color = Vec3(0.3f, 0.4f, 0.5f);
    input.screenX = 0;
    input.screenY = 0;
    input.bufferWidth = 1;

    PixelationResult result = r.computePixel(input, buffer);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
    CHECK_NEAR(result.strength, 0.0f, 0.00001f);
    CHECK_NEAR(result.originalColor.x, 0.3f, 0.00001f);
}

// ---- computePixel: zero strength ----
static void test_compute_pixel_zero_strength() {
    printf("-- computePixel Zero Strength --\n");
    PixelationConfig cfg;
    cfg.strength = 0.0f;
    PixelationRenderer r(cfg);

    std::vector<Vec3> buffer = {Vec3(0.1f, 0.2f, 0.3f), Vec3(0.4f, 0.5f, 0.6f)};
    PixelationInput input;
    input.color = Vec3(0.3f, 0.4f, 0.5f);
    input.screenX = 0;
    input.screenY = 0;
    input.bufferWidth = 1;

    PixelationResult result = r.computePixel(input, buffer);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
    CHECK_NEAR(result.strength, 0.0f, 0.00001f);
}

// ---- computePixel: block size 1 ----
static void test_compute_pixel_block_size_1() {
    printf("-- computePixel Block Size 1 --\n");
    PixelationConfig cfg;
    cfg.blockSize = 1;
    PixelationRenderer r(cfg);

    std::vector<Vec3> buffer = {Vec3(0.1f, 0.2f, 0.3f), Vec3(0.4f, 0.5f, 0.6f)};
    PixelationInput input;
    input.color = Vec3(0.3f, 0.4f, 0.5f);
    input.screenX = 0;
    input.screenY = 0;
    input.bufferWidth = 1;

    PixelationResult result = r.computePixel(input, buffer);

    CHECK(result.valid == true);
    CHECK_NEAR(result.color.x, 0.3f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.4f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
}

// ---- computePixel: full pixelation ----
static void test_compute_pixel_full() {
    printf("-- computePixel Full Pixelation --\n");
    PixelationConfig cfg;
    cfg.blockSize = 2;
    cfg.strength = 1.0f;
    PixelationRenderer r(cfg);

    // 2x2 buffer, block size 2: entire buffer is one block
    std::vector<Vec3> buffer;
    buffer.push_back(Vec3(0.0f, 0.0f, 0.0f));
    buffer.push_back(Vec3(0.0f, 0.0f, 0.0f));
    buffer.push_back(Vec3(1.0f, 1.0f, 1.0f));
    buffer.push_back(Vec3(1.0f, 1.0f, 1.0f));

    PixelationInput input;
    input.color = Vec3(0.0f, 0.0f, 0.0f);
    input.screenX = 0;
    input.screenY = 0;
    input.bufferWidth = 2;

    PixelationResult result = r.computePixel(input, buffer);

    CHECK(result.valid == true);
    // Block average = (0+0+1+1)/4 = 0.5
    CHECK_NEAR(result.blockAverageColor.x, 0.5f, 0.00001f);
    CHECK_NEAR(result.blockAverageColor.y, 0.5f, 0.00001f);
    CHECK_NEAR(result.blockAverageColor.z, 0.5f, 0.00001f);
    // Full strength: color = block average = 0.5
    CHECK_NEAR(result.color.x, 0.5f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.5f, 0.00001f);
    CHECK(result.blockX == 0);
    CHECK(result.blockY == 0);
    CHECK_NEAR(result.strength, 1.0f, 0.00001f);

    // All pixels in the block should get the same average
    PixelationInput input2;
    input2.color = Vec3(1.0f, 1.0f, 1.0f);
    input2.screenX = 1;
    input2.screenY = 1;
    input2.bufferWidth = 2;
    PixelationResult result2 = r.computePixel(input2, buffer);
    CHECK_NEAR(result2.color.x, 0.5f, 0.00001f);
    CHECK_NEAR(result2.color.y, 0.5f, 0.00001f);
    CHECK_NEAR(result2.color.z, 0.5f, 0.00001f);
}

// ---- computePixel: partial strength ----
static void test_compute_pixel_partial() {
    printf("-- computePixel Partial Strength --\n");
    PixelationConfig cfg;
    cfg.blockSize = 2;
    cfg.strength = 0.5f;
    PixelationRenderer r(cfg);

    // 2x2 buffer: top-left 0, top-right 0, bottom-left 1, bottom-right 1
    std::vector<Vec3> buffer;
    buffer.push_back(Vec3(0.0f, 0.0f, 0.0f));
    buffer.push_back(Vec3(0.0f, 0.0f, 0.0f));
    buffer.push_back(Vec3(1.0f, 1.0f, 1.0f));
    buffer.push_back(Vec3(1.0f, 1.0f, 1.0f));

    PixelationInput input;
    input.color = Vec3(0.0f, 0.0f, 0.0f);
    input.screenX = 0;
    input.screenY = 0;
    input.bufferWidth = 2;

    PixelationResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    // Block avg = 0.5, strength = 0.5: lerp(0, 0.5, 0.5) = 0.25
    CHECK_NEAR(result.color.x, 0.25f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.25f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.25f, 0.00001f);

    // strength = 0.0 → passthrough
    PixelationConfig cfg2;
    cfg2.blockSize = 2;
    cfg2.strength = 0.0f;
    PixelationRenderer r2(cfg2);
    PixelationResult result2 = r2.computePixel(input, buffer);
    CHECK_NEAR(result2.color.x, 0.0f, 0.00001f);
}

// ---- computePixel: block size 4 ----
static void test_compute_pixel_block_size_4() {
    printf("-- computePixel Block Size 4 --\n");
    PixelationConfig cfg;
    cfg.blockSize = 4;
    cfg.strength = 1.0f;
    PixelationRenderer r(cfg);

    // 4x4 buffer with values 0..15
    std::vector<Vec3> buffer;
    for (int i = 0; i < 16; ++i) {
        float v = static_cast<float>(i) / 16.0f;
        buffer.push_back(Vec3(v, v, v));
    }

    PixelationInput input;
    input.color = buffer[0];
    input.screenX = 0;
    input.screenY = 0;
    input.bufferWidth = 4;

    PixelationResult result = r.computePixel(input, buffer);
    CHECK(result.valid == true);
    // All pixels in one block: sum=0+1+...+15=120, avg=120/16=7.5, /16=0.46875
    CHECK_NEAR(result.blockAverageColor.x, 0.46875f, 0.00001f);
    CHECK_NEAR(result.color.x, 0.46875f, 0.00001f);

    // Corner pixel should also get 0.46875
    PixelationInput input2;
    input2.color = buffer[15];
    input2.screenX = 3;
    input2.screenY = 3;
    input2.bufferWidth = 4;
    PixelationResult result2 = r.computePixel(input2, buffer);
    CHECK_NEAR(result2.color.x, 0.46875f, 0.00001f);
}

// ---- applyToBuffer: full pixelation ----
static void test_apply_to_buffer_full() {
    printf("-- applyToBuffer Full --\n");
    PixelationConfig cfg;
    cfg.blockSize = 2;
    cfg.strength = 1.0f;
    PixelationRenderer r(cfg);

    // 4x4 buffer
    std::vector<Vec3> input;
    input.push_back(Vec3(0.0f, 0.0f, 0.0f));
    input.push_back(Vec3(0.0f, 0.0f, 0.0f));
    input.push_back(Vec3(1.0f, 1.0f, 1.0f));
    input.push_back(Vec3(1.0f, 1.0f, 1.0f));
    input.push_back(Vec3(0.2f, 0.2f, 0.2f));
    input.push_back(Vec3(0.2f, 0.2f, 0.2f));
    input.push_back(Vec3(0.8f, 0.8f, 0.8f));
    input.push_back(Vec3(0.8f, 0.8f, 0.8f));
    input.push_back(Vec3(0.1f, 0.1f, 0.1f));
    input.push_back(Vec3(0.1f, 0.1f, 0.1f));
    input.push_back(Vec3(0.9f, 0.9f, 0.9f));
    input.push_back(Vec3(0.9f, 0.9f, 0.9f));
    input.push_back(Vec3(0.3f, 0.3f, 0.3f));
    input.push_back(Vec3(0.3f, 0.3f, 0.3f));
    input.push_back(Vec3(0.7f, 0.7f, 0.7f));
    input.push_back(Vec3(0.7f, 0.7f, 0.7f));

    std::vector<Vec3> out;
    r.applyToBuffer(input, 4, 4, out);

    CHECK(out.size() == 16);

    // Block (0,0): avg = (0+0+0.2+0.2)/4 = 0.1
    CHECK_NEAR(out[0].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[1].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[4].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[5].x, 0.1f, 0.00001f);

    // Block (1,0): avg = (1+1+0.8+0.8)/4 = 0.9
    CHECK_NEAR(out[2].x, 0.9f, 0.00001f);
    CHECK_NEAR(out[3].x, 0.9f, 0.00001f);
    CHECK_NEAR(out[6].x, 0.9f, 0.00001f);
    CHECK_NEAR(out[7].x, 0.9f, 0.00001f);

    // Block (0,1): avg = (0.1+0.1+0.3+0.3)/4 = 0.2
    CHECK_NEAR(out[8].x, 0.2f, 0.00001f);
    CHECK_NEAR(out[9].x, 0.2f, 0.00001f);
    CHECK_NEAR(out[12].x, 0.2f, 0.00001f);
    CHECK_NEAR(out[13].x, 0.2f, 0.00001f);

    // Block (1,1): avg = (0.9+0.9+0.7+0.7)/4 = 0.8
    CHECK_NEAR(out[10].x, 0.8f, 0.00001f);
    CHECK_NEAR(out[11].x, 0.8f, 0.00001f);
    CHECK_NEAR(out[14].x, 0.8f, 0.00001f);
    CHECK_NEAR(out[15].x, 0.8f, 0.00001f);
}

// ---- applyToBuffer: partial strength ----
static void test_apply_to_buffer_partial() {
    printf("-- applyToBuffer Partial --\n");
    PixelationConfig cfg;
    cfg.blockSize = 2;
    cfg.strength = 0.5f;
    PixelationRenderer r(cfg);

    // 2x2 buffer: 0, 0, 1, 1
    std::vector<Vec3> input;
    input.push_back(Vec3(0.0f, 0.0f, 0.0f));
    input.push_back(Vec3(0.0f, 0.0f, 0.0f));
    input.push_back(Vec3(1.0f, 1.0f, 1.0f));
    input.push_back(Vec3(1.0f, 1.0f, 1.0f));

    std::vector<Vec3> out;
    r.applyToBuffer(input, 2, 2, out);

    CHECK(out.size() == 4);
    // Block avg = 0.5, strength 0.5: lerp(0, 0.5, 0.5) = 0.25
    CHECK_NEAR(out[0].x, 0.25f, 0.00001f);
    CHECK_NEAR(out[1].x, 0.25f, 0.00001f);
    CHECK_NEAR(out[2].x, 0.75f, 0.00001f);
    CHECK_NEAR(out[3].x, 0.75f, 0.00001f);
}

// ---- applyToBuffer: disabled ----
static void test_apply_to_buffer_disabled() {
    printf("-- applyToBuffer Disabled --\n");
    PixelationConfig cfg;
    cfg.enabled = false;
    PixelationRenderer r(cfg);

    std::vector<Vec3> input;
    input.push_back(Vec3(0.1f, 0.2f, 0.3f));
    input.push_back(Vec3(0.4f, 0.5f, 0.6f));
    input.push_back(Vec3(0.7f, 0.8f, 0.9f));

    std::vector<Vec3> out;
    r.applyToBuffer(input, 2, 2, out);

    CHECK(out.size() == 3);
    CHECK_NEAR(out[0].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[0].y, 0.2f, 0.00001f);
    CHECK_NEAR(out[0].z, 0.3f, 0.00001f);
    CHECK_NEAR(out[1].x, 0.4f, 0.00001f);
    CHECK_NEAR(out[1].y, 0.5f, 0.00001f);
    CHECK_NEAR(out[1].z, 0.6f, 0.00001f);
    CHECK_NEAR(out[2].x, 0.7f, 0.00001f);
    CHECK_NEAR(out[2].y, 0.8f, 0.00001f);
    CHECK_NEAR(out[2].z, 0.9f, 0.00001f);
}

// ---- applyToBuffer: block size 1 ----
static void test_apply_to_buffer_block_size_1() {
    printf("-- applyToBuffer Block Size 1 --\n");
    PixelationConfig cfg;
    cfg.blockSize = 1;
    cfg.strength = 1.0f;
    PixelationRenderer r(cfg);

    std::vector<Vec3> input;
    input.push_back(Vec3(0.1f, 0.2f, 0.3f));
    input.push_back(Vec3(0.4f, 0.5f, 0.6f));
    input.push_back(Vec3(0.7f, 0.8f, 0.9f));

    std::vector<Vec3> out;
    r.applyToBuffer(input, 2, 2, out);

    CHECK(out.size() == 3);
    // Block size 1: each pixel is its own block, avg = itself → no change
    CHECK_NEAR(out[0].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[0].y, 0.2f, 0.00001f);
    CHECK_NEAR(out[0].z, 0.3f, 0.00001f);
    CHECK_NEAR(out[1].x, 0.4f, 0.00001f);
    CHECK_NEAR(out[1].y, 0.5f, 0.00001f);
    CHECK_NEAR(out[1].z, 0.6f, 0.00001f);
    CHECK_NEAR(out[2].x, 0.7f, 0.00001f);
    CHECK_NEAR(out[2].y, 0.8f, 0.00001f);
    CHECK_NEAR(out[2].z, 0.9f, 0.00001f);
}

// ---- applyToBuffer: non-square buffer ----
static void test_apply_to_buffer_non_square() {
    printf("-- applyToBuffer Non-Square --\n");
    PixelationConfig cfg;
    cfg.blockSize = 2;
    cfg.strength = 1.0f;
    PixelationRenderer r(cfg);

    // 4x2 buffer (width=4, height=2)
    std::vector<Vec3> input;
    input.push_back(Vec3(0.0f, 0.0f, 0.0f));
    input.push_back(Vec3(0.0f, 0.0f, 0.0f));
    input.push_back(Vec3(1.0f, 1.0f, 1.0f));
    input.push_back(Vec3(1.0f, 1.0f, 1.0f));
    input.push_back(Vec3(0.2f, 0.2f, 0.2f));
    input.push_back(Vec3(0.2f, 0.2f, 0.2f));
    input.push_back(Vec3(0.8f, 0.8f, 0.8f));
    input.push_back(Vec3(0.8f, 0.8f, 0.8f));

    std::vector<Vec3> out;
    r.applyToBuffer(input, 4, 2, out);

    CHECK(out.size() == 8);
    // Block (0,0): avg = (0+0+0.2+0.2)/4 = 0.1
    CHECK_NEAR(out[0].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[1].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[4].x, 0.1f, 0.00001f);
    CHECK_NEAR(out[5].x, 0.1f, 0.00001f);

    // Block (1,0): avg = (1+1+0.8+0.8)/4 = 0.9
    CHECK_NEAR(out[2].x, 0.9f, 0.00001f);
    CHECK_NEAR(out[3].x, 0.9f, 0.00001f);
    CHECK_NEAR(out[6].x, 0.9f, 0.00001f);
    CHECK_NEAR(out[7].x, 0.9f, 0.00001f);
}

// ---- applyToBuffer: odd-sized buffer with block size 3 ----
static void test_apply_to_buffer_odd_size() {
    printf("-- applyToBuffer Odd Size --\n");
    PixelationConfig cfg;
    cfg.blockSize = 3;
    cfg.strength = 1.0f;
    PixelationRenderer r(cfg);

    // 4x4 buffer with block size 3
    // Blocks: (0,0) covers pixels 0-2 in each dimension, (1,0) covers pixel 3
    std::vector<Vec3> input;
    for (int i = 0; i < 16; ++i) {
        float v = static_cast<float>(i) / 16.0f;
        input.push_back(Vec3(v, v, v));
    }

    std::vector<Vec3> out;
    r.applyToBuffer(input, 4, 4, out);

    CHECK(out.size() == 16);

    // Block (0,0): pixels (0,0)..(2,2) = indices 0,1,2,4,5,6,8,9,10
    // sum = 0+1+2+4+5+6+8+9+10 = 45, /16 = 2.8125, /16 = 0.175781...
    float avg00 = 45.0f / 16.0f / 9.0f;
    CHECK_NEAR(out[0].x, avg00, 0.00001f);
    CHECK_NEAR(out[1].x, avg00, 0.00001f);
    CHECK_NEAR(out[2].x, avg00, 0.00001f);
    CHECK_NEAR(out[4].x, avg00, 0.00001f);
    CHECK_NEAR(out[5].x, avg00, 0.00001f);
    CHECK_NEAR(out[6].x, avg00, 0.00001f);
    CHECK_NEAR(out[8].x, avg00, 0.00001f);
    CHECK_NEAR(out[9].x, avg00, 0.00001f);
    CHECK_NEAR(out[10].x, avg00, 0.00001f);

    // Block (1,0): x starts at 3, covers (3,0),(3,1),(3,2) = indices 3,7,11
    // sum=3+7+11=21, avg=7, /16=0.4375
    float avg10 = 21.0f / 16.0f / 3.0f;
    CHECK_NEAR(out[3].x, avg10, 0.00001f);

    // Block (0,1): y starts at 3, covers (0,3),(1,3),(2,3) = indices 12,13,14
    // sum=12+13+14=39, avg=13, /16=0.8125
    float avg01 = 39.0f / 16.0f / 3.0f;
    CHECK_NEAR(out[12].x, avg01, 0.00001f);

    // Block (1,1): pixel (3,3) = index 15
    float avg11 = 15.0f / 16.0f;
    CHECK_NEAR(out[15].x, avg11, 0.00001f);
}

// ---- Accessors ----
static void test_accessors() {
    printf("-- Accessors --\n");
    PixelationRenderer r;

    CHECK(r.blockSize() == 4);
    CHECK_NEAR(r.strength(), 1.0f, 0.00001f);
    CHECK(r.method() == PixelationMethod::PerPixel);
    CHECK(r.isEnabled() == true);

    r.setBlockSize(8);
    CHECK(r.blockSize() == 8);

    r.setBlockSize(0);
    CHECK(r.blockSize() == 1);

    r.setBlockSize(100);
    CHECK(r.blockSize() == 64);

    r.setStrength(0.3f);
    CHECK_NEAR(r.strength(), 0.3f, 0.00001f);

    r.setStrength(5.0f);
    CHECK_NEAR(r.strength(), 1.0f, 0.00001f);

    r.setStrength(-2.0f);
    CHECK_NEAR(r.strength(), 0.0f, 0.00001f);

    r.setMethod(PixelationMethod::Precomputed);
    CHECK(r.method() == PixelationMethod::Precomputed);

    r.setEnabled(false);
    CHECK(r.isEnabled() == false);

    r.setEnabled(true);
    CHECK(r.isEnabled() == true);
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    printf("-- Full Pipeline --\n");

    // Default renderer: block size 4, full strength
    PixelationRenderer r1;

    // 4x4 gradient buffer
    std::vector<Vec3> buffer;
    for (int i = 0; i < 16; ++i) {
        float v = static_cast<float>(i) / 16.0f;
        buffer.push_back(Vec3(v, v * 0.5f, v * 0.25f));
    }

    // Single pixel
    PixelationInput input;
    input.color = buffer[0];
    input.screenX = 0;
    input.screenY = 0;
    input.bufferWidth = 4;

    PixelationResult result = r1.computePixel(input, buffer);
    CHECK(result.valid == true);
    // Block average of entire 4x4: x avg = 120/16/16 = 0.46875
    // y = i*0.5/16, sum = 120*0.5/16 = 3.75, avg = 3.75/16 = 0.234375
    // z = i*0.25/16, sum = 120*0.25/16 = 1.875, avg = 1.875/16 = 0.1171875
    CHECK_NEAR(result.blockAverageColor.x, 0.46875f, 0.00001f);
    CHECK_NEAR(result.blockAverageColor.y, 0.234375f, 0.00001f);
    CHECK_NEAR(result.blockAverageColor.z, 0.1171875f, 0.00001f);
    // Full strength: color = block average
    CHECK_NEAR(result.color.x, 0.46875f, 0.00001f);
    CHECK_NEAR(result.color.y, 0.234375f, 0.00001f);
    CHECK_NEAR(result.color.z, 0.1171875f, 0.00001f);

    // Toggle off → passthrough
    r1.setEnabled(false);
    PixelationResult result2 = r1.computePixel(input, buffer);
    CHECK(result2.valid == true);
    CHECK_NEAR(result2.color.x, 0.0f, 0.00001f);
    CHECK_NEAR(result2.color.y, 0.0f, 0.00001f);
    CHECK_NEAR(result2.color.z, 0.0f, 0.00001f);

    // Re-enable with partial strength
    r1.setEnabled(true);
    r1.setStrength(0.5f);
    PixelationResult result3 = r1.computePixel(input, buffer);
    CHECK(result3.valid == true);
    // lerp(0, 0.46875, 0.5) = 0.234375 for x
    CHECK_NEAR(result3.color.x, 0.234375f, 0.00001f);
    CHECK_NEAR(result3.color.y, 0.1171875f, 0.00001f);
    CHECK_NEAR(result3.color.z, 0.05859375f, 0.00001f);

    // Full buffer passthrough when disabled
    r1.setEnabled(false);
    std::vector<Vec3> out1;
    r1.applyToBuffer(buffer, 4, 4, out1);
    CHECK(out1.size() == 16);
    for (int i = 0; i < 16; ++i) {
        CHECK_NEAR(out1[i].x, buffer[i].x, 0.00001f);
        CHECK_NEAR(out1[i].y, buffer[i].y, 0.00001f);
        CHECK_NEAR(out1[i].z, buffer[i].z, 0.00001f);
    }

    // Full buffer with pixelation (block size 2)
    r1.setEnabled(true);
    r1.setStrength(1.0f);
    r1.setBlockSize(2);
    std::vector<Vec3> out2;
    r1.applyToBuffer(buffer, 4, 4, out2);
    CHECK(out2.size() == 16);

    // Block (0,0): pixels (0,0)..(1,1) = indices 0,1,4,5
    // x values: 0, 1/16, 4/16, 5/16 → avg = (0+1+4+5)/16/4 = 10/64 = 0.15625
    float avg_x = 10.0f / 64.0f;
    CHECK_NEAR(out2[0].x, avg_x, 0.00001f);
    CHECK_NEAR(out2[1].x, avg_x, 0.00001f);
    CHECK_NEAR(out2[4].x, avg_x, 0.00001f);
    CHECK_NEAR(out2[5].x, avg_x, 0.00001f);

    // All pixels in the same block should be identical
    // With block size 2: (0,1) are block (0,0), (2,3) are block (1,0), etc.
    for (int i = 0; i < 16; i += 2) {
        CHECK_NEAR(out2[i].x, out2[i + 1].x, 0.00001f);
    }
}

// ---- Determinism ----
static void test_determinism() {
    printf("-- Determinism --\n");
    PixelationConfig cfg;
    cfg.blockSize = 2;
    cfg.strength = 0.7f;
    PixelationRenderer r(cfg);

    std::vector<Vec3> buffer;
    for (int i = 0; i < 16; ++i) {
        float v = static_cast<float>(i) / 16.0f;
        buffer.push_back(Vec3(v, v, v));
    }

    PixelationInput input;
    input.color = buffer[5];
    input.screenX = 1;
    input.screenY = 1;
    input.bufferWidth = 4;

    PixelationResult r1 = r.computePixel(input, buffer);
    PixelationResult r2 = r.computePixel(input, buffer);

    CHECK_NEAR(r1.color.x, r2.color.x, 0.00001f);
    CHECK_NEAR(r1.color.y, r2.color.y, 0.00001f);
    CHECK_NEAR(r1.color.z, r2.color.z, 0.00001f);
    CHECK_NEAR(r1.strength, r2.strength, 0.00001f);
    CHECK_NEAR(r1.blockAverageColor.x, r2.blockAverageColor.x, 0.00001f);
    CHECK_NEAR(r1.blockAverageColor.y, r2.blockAverageColor.y, 0.00001f);
    CHECK_NEAR(r1.blockAverageColor.z, r2.blockAverageColor.z, 0.00001f);

    // applyToBuffer determinism
    std::vector<Vec3> out1, out2;
    r.applyToBuffer(buffer, 4, 4, out1);
    r.applyToBuffer(buffer, 4, 4, out2);
    for (int i = 0; i < 16; ++i) {
        CHECK_NEAR(out1[i].x, out2[i].x, 0.00001f);
        CHECK_NEAR(out1[i].y, out2[i].y, 0.00001f);
        CHECK_NEAR(out1[i].z, out2[i].z, 0.00001f);
    }
}

int main() {
    printf("=== Pixelation System Tests (Step 29u) ===\n\n");

    test_config();
    test_clamp();
    test_block_mapping();
    test_block_average();
    test_compute_pixel_disabled();
    test_compute_pixel_zero_strength();
    test_compute_pixel_block_size_1();
    test_compute_pixel_full();
    test_compute_pixel_partial();
    test_compute_pixel_block_size_4();
    test_apply_to_buffer_full();
    test_apply_to_buffer_partial();
    test_apply_to_buffer_disabled();
    test_apply_to_buffer_block_size_1();
    test_apply_to_buffer_non_square();
    test_apply_to_buffer_odd_size();
    test_accessors();
    test_full_pipeline();
    test_determinism();

    printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
