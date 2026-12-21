// ============================================================================
// FM Engine — Temporal Anti-Aliasing System Tests (Step 29q)
// ============================================================================
#include "rendering/TemporalAA.h"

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
    fm::TemporalAAConfig cfg;
    CHECK_APPROX(cfg.blendFactor, 0.9f, 0.001f, "default blend factor");
    CHECK_APPROX(cfg.clipLength, 2.0f, 0.001f, "default clip length");
    CHECK(cfg.clipMode == fm::TemporalAAClipMode::ClipLength, "default clip mode");
    CHECK(cfg.useHistory, "default use history");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Clamp helpers ----
static void test_clamp() {
    std::cout << "-- Clamp --\n";
    CHECK_APPROX(fm::TemporalAARenderer::clampBlend(-0.5f), 0.0f, 0.001f, "blend below 0");
    CHECK_APPROX(fm::TemporalAARenderer::clampBlend(0.5f), 0.5f, 0.001f, "blend normal");
    CHECK_APPROX(fm::TemporalAARenderer::clampBlend(1.5f), 1.0f, 0.001f, "blend above 1");

    CHECK_APPROX(fm::TemporalAARenderer::clampClipLength(-1.0f), 0.0f, 0.001f, "clip length below 0");
    CHECK_APPROX(fm::TemporalAARenderer::clampClipLength(2.0f), 2.0f, 0.001f, "clip length normal");
    CHECK_APPROX(fm::TemporalAARenderer::clampClipLength(100.0f), 10.0f, 0.001f, "clip length above max");
}

// ---- History position ----
static void test_history_position() {
    std::cout << "-- History Position --\n";
    fm::Vec2 pos = fm::TemporalAARenderer::computeHistoryPosition(fm::Vec2(0.0f, 0.0f), 5.0f, 5.0f);
    CHECK_APPROX(pos.x, 5.0f, 0.001f, "zero velocity history position x");
    CHECK_APPROX(pos.y, 5.0f, 0.001f, "zero velocity history position y");

    pos = fm::TemporalAARenderer::computeHistoryPosition(fm::Vec2(1.0f, 0.0f), 5.0f, 5.0f);
    CHECK_APPROX(pos.x, 4.0f, 0.001f, "positive velocity history position x");

    pos = fm::TemporalAARenderer::computeHistoryPosition(fm::Vec2(-1.0f, 2.0f), 5.0f, 5.0f);
    CHECK_APPROX(pos.x, 6.0f, 0.001f, "negative velocity history position x");
    CHECK_APPROX(pos.y, 3.0f, 0.001f, "positive velocity history position y");
}

// ---- Is in bounds ----
static void test_is_in_bounds() {
    std::cout << "-- Is In Bounds --\n";
    CHECK(fm::TemporalAARenderer::isInBounds(fm::Vec2(0.0f, 0.0f), 10, 10), "in bounds at 0,0");
    CHECK(fm::TemporalAARenderer::isInBounds(fm::Vec2(9.9f, 9.9f), 10, 10), "in bounds near edge");
    CHECK(!fm::TemporalAARenderer::isInBounds(fm::Vec2(-0.1f, 0.0f), 10, 10), "out of bounds negative x");
    CHECK(!fm::TemporalAARenderer::isInBounds(fm::Vec2(10.0f, 0.0f), 10, 10), "out of bounds x == width");
    CHECK(!fm::TemporalAARenderer::isInBounds(fm::Vec2(0.0f, -0.1f), 10, 10), "out of bounds negative y");
    CHECK(!fm::TemporalAARenderer::isInBounds(fm::Vec2(0.0f, 10.0f), 10, 10), "out of bounds y == height");
}

// ---- Velocity in range ----
static void test_velocity_in_range() {
    std::cout << "-- Velocity In Range --\n";
    CHECK(fm::TemporalAARenderer::isVelocityInRange(fm::Vec2(0.0f, 0.0f), 2.0f), "zero velocity in range");
    CHECK(fm::TemporalAARenderer::isVelocityInRange(fm::Vec2(1.0f, 1.0f), 2.0f), "velocity (1,1) in range");
    CHECK(fm::TemporalAARenderer::isVelocityInRange(fm::Vec2(1.5f, 0.0f), 2.0f), "velocity (1.5,0) in range");
    CHECK(!fm::TemporalAARenderer::isVelocityInRange(fm::Vec2(3.0f, 0.0f), 2.0f), "velocity (3,0) out of range");
    CHECK(!fm::TemporalAARenderer::isVelocityInRange(fm::Vec2(2.5f, 2.5f), 2.0f), "velocity (2.5,2.5) out of range");
}

// ---- Velocity in box ----
static void test_velocity_in_box() {
    std::cout << "-- Velocity In Box --\n";
    CHECK(fm::TemporalAARenderer::isVelocityInBox(fm::Vec2(0.0f, 0.0f)), "zero velocity in box");
    CHECK(fm::TemporalAARenderer::isVelocityInBox(fm::Vec2(0.5f, -0.5f)), "velocity (0.5,-0.5) in box");
    CHECK(fm::TemporalAARenderer::isVelocityInBox(fm::Vec2(1.0f, 0.0f)), "velocity (1,0) in box");
    CHECK(!fm::TemporalAARenderer::isVelocityInBox(fm::Vec2(1.5f, 0.0f)), "velocity (1.5,0) out of box");
    CHECK(!fm::TemporalAARenderer::isVelocityInBox(fm::Vec2(0.0f, -1.5f)), "velocity (0,-1.5) out of box");
}

// ---- Blend colors ----
static void test_blend_colors() {
    std::cout << "-- Blend Colors --\n";
    fm::Vec3 c = fm::TemporalAARenderer::blendColors(fm::Vec3(1.0f, 0.0f, 0.0f),
                                                     fm::Vec3(0.0f, 0.0f, 1.0f), 0.5f);
    CHECK_APPROX(c.x, 0.5f, 0.001f, "blend 0.5 x");
    CHECK_APPROX(c.y, 0.0f, 0.001f, "blend 0.5 y");
    CHECK_APPROX(c.z, 0.5f, 0.001f, "blend 0.5 z");

    c = fm::TemporalAARenderer::blendColors(fm::Vec3(1.0f, 1.0f, 1.0f),
                                            fm::Vec3(0.0f, 0.0f, 0.0f), 0.0f);
    CHECK_APPROX(c.x, 1.0f, 0.001f, "blend 0 keeps a");

    c = fm::TemporalAARenderer::blendColors(fm::Vec3(1.0f, 1.0f, 1.0f),
                                            fm::Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "blend 1 takes b");
}

// ---- Clamp channel ----
static void test_clamp_channel() {
    std::cout << "-- Clamp Channel --\n";
    CHECK_APPROX(fm::TemporalAARenderer::clampChannel(0.0f), 0.0f, 0.001f, "clamp 0");
    CHECK_APPROX(fm::TemporalAARenderer::clampChannel(0.5f), 0.5f, 0.001f, "clamp 0.5");
    CHECK_APPROX(fm::TemporalAARenderer::clampChannel(1.0f), 1.0f, 0.001f, "clamp 1");
    CHECK_APPROX(fm::TemporalAARenderer::clampChannel(-0.5f), 0.0f, 0.001f, "clamp negative");
    CHECK_APPROX(fm::TemporalAARenderer::clampChannel(1.5f), 1.0f, 0.001f, "clamp > 1");
}

// ---- Sample history: nearest ----
static void test_sample_history_nearest() {
    std::cout << "-- Sample History Nearest --\n";
    fm::TemporalAAInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer = {fm::Vec3(1,0,0), fm::Vec3(0,1,0), fm::Vec3(0,0,1), fm::Vec3(1,1,0),
                        fm::Vec3(1,0,1), fm::Vec3(0,1,1), fm::Vec3(1,1,1), fm::Vec3(0.5,0.5,0.5),
                        fm::Vec3(0.2,0.3,0.4), fm::Vec3(0.6,0.7,0.8), fm::Vec3(0.1,0.2,0.3), fm::Vec3(0.4,0.5,0.6),
                        fm::Vec3(0.7,0.8,0.9), fm::Vec3(0.9,0.1,0.2), fm::Vec3(0.3,0.4,0.5), fm::Vec3(0.8,0.9,1.0)};

    fm::Vec3 c = fm::TemporalAARenderer::sampleHistoryBilinear(in, fm::Vec2(1.0f, 1.0f));
    CHECK_APPROX(c.x, 0.0f, 0.001f, "nearest history at (1,1) x");
    CHECK_APPROX(c.y, 1.0f, 0.001f, "nearest history at (1,1) y");

    c = fm::TemporalAARenderer::sampleHistoryBilinear(in, fm::Vec2(0.0f, 0.0f));
    CHECK_APPROX(c.x, 1.0f, 0.001f, "nearest history at (0,0) x");
}

// ---- Sample history: bilinear ----
static void test_sample_history_bilinear() {
    std::cout << "-- Sample History Bilinear --\n";
    fm::TemporalAAInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer = {fm::Vec3(1,0,0), fm::Vec3(0,1,0), fm::Vec3(0,0,1), fm::Vec3(1,1,0),
                        fm::Vec3(1,0,1), fm::Vec3(0,1,1), fm::Vec3(1,1,1), fm::Vec3(0.5,0.5,0.5),
                        fm::Vec3(0.2,0.3,0.4), fm::Vec3(0.6,0.7,0.8), fm::Vec3(0.1,0.2,0.3), fm::Vec3(0.4,0.5,0.6),
                        fm::Vec3(0.7,0.8,0.9), fm::Vec3(0.9,0.1,0.2), fm::Vec3(0.3,0.4,0.5), fm::Vec3(0.8,0.9,1.0)};

    // At (1.5, 1.5): interpolate between (1,1)=0,1,1, (2,1)=1,1,1, (1,2)=0.6,0.7,0.8, (2,2)=0.1,0.2,0.3.
    // x: c0 = 0*0.5 + 1*0.5 = 0.5, c1 = 0.6*0.5 + 0.1*0.5 = 0.35, result = 0.5*0.5 + 0.35*0.5 = 0.425
    fm::Vec3 c = fm::TemporalAARenderer::sampleHistoryBilinear(in, fm::Vec2(1.5f, 1.5f));
    CHECK_APPROX(c.x, 0.425f, 0.001f, "bilinear history at (1.5,1.5) x");
}

// ---- Sample history: out of bounds ----
static void test_sample_history_bounds() {
    std::cout << "-- Sample History Bounds --\n";
    fm::TemporalAAInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16);
    for (int i = 0; i < 16; ++i) {
        in.historyBuffer[i] = fm::Vec3(i / 16.0f, 0, 0);
    }

    // Out of bounds should clamp to edge.
    fm::Vec3 c = fm::TemporalAARenderer::sampleHistoryBilinear(in, fm::Vec2(-1.0f, 0.0f));
    CHECK_APPROX(c.x, 0.0f, 0.001f, "out of bounds clamped to left edge");

    c = fm::TemporalAARenderer::sampleHistoryBilinear(in, fm::Vec2(10.0f, 0.0f));
    // Clamps to x=3, bilinear samples between x=2 (2/16) and x=3 (3/16) with fx=1.0 -> 3/16 = 0.1875
    CHECK_APPROX(c.x, 0.1875f, 0.001f, "out of bounds clamped to right edge");
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    std::cout << "-- computePixel Disabled --\n";
    fm::TemporalAAConfig cfg;
    cfg.enabled = false;
    fm::TemporalAARenderer renderer(cfg);

    fm::TemporalAAInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.velocity = fm::Vec2(1.0f, 0.0f);

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "disabled color preserved");
    CHECK_APPROX(result.color.y, 0.4f, 0.001f, "disabled color preserved y");
    CHECK_APPROX(result.blendFactor, 1.0f, 0.001f, "disabled blend factor");
}

// ---- computePixel: no history ----
static void test_compute_pixel_no_history() {
    std::cout << "-- computePixel No History --\n";
    fm::TemporalAARenderer renderer;

    fm::TemporalAAInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.velocity = fm::Vec2(0.0f, 0.0f);
    in.hasHistory = false;

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.valid, "no history valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "no history color preserved");
    CHECK(!result.historyValid, "no history not valid");
    CHECK_APPROX(result.blendFactor, 0.0f, 0.001f, "no history blend 0");
}

// ---- computePixel: blend with history ----
static void test_compute_pixel_blend() {
    std::cout << "-- computePixel Blend --\n";
    fm::TemporalAAConfig cfg;
    cfg.blendFactor = 0.9f;
    fm::TemporalAARenderer renderer(cfg);

    fm::TemporalAAInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);      // current = red
    in.velocity = fm::Vec2(0.0f, 0.0f);          // no movement
    in.hasHistory = true;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16);
    in.historyBuffer[2 * 4 + 2] = fm::Vec3(0.0f, 0.0f, 1.0f);  // blue at (2,2)

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.valid, "blend valid");
    CHECK(result.historyValid, "blend history valid");
    // currentWeight = 0.1, historyWeight = 0.9.
    // color = 0.1*(1,0,0) + 0.9*(0,0,1) = (0.1, 0, 0.9).
    CHECK_APPROX(result.color.x, 0.1f, 0.001f, "blend color x");
    CHECK_APPROX(result.color.y, 0.0f, 0.001f, "blend color y");
    CHECK_APPROX(result.color.z, 0.9f, 0.001f, "blend color z");
    CHECK_APPROX(result.blendFactor, 0.9f, 0.001f, "blend factor");
}

// ---- computePixel: blend with history (zero blend = passthrough) ----
static void test_compute_pixel_zero_blend() {
    std::cout << "-- computePixel Zero Blend --\n";
    fm::TemporalAAConfig cfg;
    cfg.blendFactor = 0.0f;
    fm::TemporalAARenderer renderer(cfg);

    fm::TemporalAAInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);
    in.velocity = fm::Vec2(0.0f, 0.0f);
    in.hasHistory = true;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16);
    in.historyBuffer[2 * 4 + 2] = fm::Vec3(0.0f, 0.0f, 1.0f);

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.valid, "zero blend valid");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "zero blend takes current");
    CHECK_APPROX(result.color.z, 0.0f, 0.001f, "zero blend ignores history");
}

// ---- computePixel: blend with history (full blend = history) ----
static void test_compute_pixel_full_blend() {
    std::cout << "-- computePixel Full Blend --\n";
    fm::TemporalAAConfig cfg;
    cfg.blendFactor = 1.0f;
    fm::TemporalAARenderer renderer(cfg);

    fm::TemporalAAInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);
    in.velocity = fm::Vec2(0.0f, 0.0f);
    in.hasHistory = true;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16);
    in.historyBuffer[2 * 4 + 2] = fm::Vec3(0.0f, 0.0f, 1.0f);

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.valid, "full blend valid");
    CHECK_APPROX(result.color.x, 0.0f, 0.001f, "full blend takes history");
    CHECK_APPROX(result.color.z, 1.0f, 0.001f, "full blend history z");
}

// ---- computePixel: clip length rejects high velocity ----
static void test_compute_pixel_clip_length() {
    std::cout << "-- computePixel Clip Length --\n";
    fm::TemporalAAConfig cfg;
    cfg.blendFactor = 0.9f;
    cfg.clipLength = 2.0f;
    cfg.clipMode = fm::TemporalAAClipMode::ClipLength;
    fm::TemporalAARenderer renderer(cfg);

    // High velocity: should be clipped, history rejected.
    fm::TemporalAAInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);
    in.velocity = fm::Vec2(5.0f, 0.0f);  // magnitude 5 > clipLength 2
    in.hasHistory = true;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16);
    in.historyBuffer[2 * 4 + 2] = fm::Vec3(0.0f, 0.0f, 1.0f);

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.valid, "clip length valid");
    CHECK(!result.historyValid, "clip length rejects high velocity");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "clip length uses current color");
    CHECK_APPROX(result.blendFactor, 0.0f, 0.001f, "clip length blend 0");

    // Low velocity: should not be clipped.
    in.velocity = fm::Vec2(1.0f, 0.0f);  // magnitude 1 < clipLength 2
    result = renderer.computePixel(in);
    CHECK(result.historyValid, "clip length accepts low velocity");
}

// ---- computePixel: box clip ----
static void test_compute_pixel_box_clip() {
    std::cout << "-- computePixel Box Clip --\n";
    fm::TemporalAAConfig cfg;
    cfg.blendFactor = 0.9f;
    cfg.clipMode = fm::TemporalAAClipMode::BoxClip;
    fm::TemporalAARenderer renderer(cfg);

    // Velocity outside [-1, 1]: should be clipped.
    fm::TemporalAAInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);
    in.velocity = fm::Vec2(2.0f, 0.0f);  // x = 2 > 1
    in.hasHistory = true;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16);
    in.historyBuffer[2 * 4 + 2] = fm::Vec3(0.0f, 0.0f, 1.0f);

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(!result.historyValid, "box clip rejects velocity out of range");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "box clip uses current color");

    // Velocity inside [-1, 1]: should not be clipped.
    in.velocity = fm::Vec2(0.5f, 0.0f);
    result = renderer.computePixel(in);
    CHECK(result.historyValid, "box clip accepts velocity in range");
}

// ---- computePixel: no clip mode ----
static void test_compute_pixel_no_clip() {
    std::cout << "-- computePixel No Clip --\n";
    fm::TemporalAAConfig cfg;
    cfg.blendFactor = 0.9f;
    cfg.clipMode = fm::TemporalAAClipMode::None;
    fm::TemporalAARenderer renderer(cfg);

    // High velocity: should still blend (no clipping).
    fm::TemporalAAInput in;
    in.color = fm::Vec3(1.0f, 0.0f, 0.0f);
    in.velocity = fm::Vec2(10.0f, 0.0f);  // very high velocity
    in.hasHistory = true;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16);
    in.historyBuffer[2 * 4 + 2] = fm::Vec3(0.0f, 0.0f, 1.0f);

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.historyValid, "no clip accepts any velocity");
    CHECK_APPROX(result.color.x, 0.1f, 0.001f, "no clip still blends");
}

// ---- computePixel: useHistory disabled ----
static void test_compute_pixel_no_use_history() {
    std::cout << "-- computePixel No Use History --\n";
    fm::TemporalAAConfig cfg;
    cfg.useHistory = false;
    fm::TemporalAARenderer renderer(cfg);

    fm::TemporalAAInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.velocity = fm::Vec2(0.0f, 0.0f);
    in.hasHistory = true;
    in.screenX = 2.0f;
    in.screenY = 2.0f;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.historyBuffer.resize(16, fm::Vec3(1.0f, 1.0f, 1.0f));

    fm::TemporalAAResult result = renderer.computePixel(in);
    CHECK(result.valid, "no use history valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "no use history color preserved");
    CHECK(!result.historyValid, "no use history not valid");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::TemporalAAConfig cfg;
    cfg.blendFactor = 0.5f;
    fm::TemporalAARenderer renderer(cfg);

    const int w = 3, h = 3;
    std::vector<fm::TemporalAAInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(x / 2.0f, y / 2.0f, 0.5f);
            inputs[y * w + x].velocity = fm::Vec2(0.0f, 0.0f);
            inputs[y * w + x].hasHistory = true;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].textureWidth = w;
            inputs[y * w + x].textureHeight = h;
            inputs[y * w + x].historyBuffer.resize(w * h);
            for (int dy = 0; dy < h; ++dy) {
                for (int dx = 0; dx < w; ++dx) {
                    inputs[y * w + x].historyBuffer[dy * w + dx] =
                        fm::Vec3(1.0f - dx / 2.0f, 1.0f - dy / 2.0f, 0.2f);
                }
            }
        }
    }

    std::vector<fm::Vec3> outColors, outHistory;
    renderer.applyToBuffer(inputs, outColors, outHistory);
    CHECK(outColors.size() == 9, "applyToBuffer colors size");
    CHECK(outHistory.size() == 9, "applyToBuffer history size");

    // All values in [0, 1].
    bool inRange = true;
    for (int i = 0; i < 9; ++i) {
        if (outColors[i].x < 0.0f || outColors[i].x > 1.0f ||
            outColors[i].y < 0.0f || outColors[i].y > 1.0f ||
            outColors[i].z < 0.0f || outColors[i].z > 1.0f) {
            inRange = false;
            break;
        }
    }
    CHECK(inRange, "buffer all values in range");

    // History should match output (new history = blended result).
    bool histMatch = true;
    for (int i = 0; i < 9; ++i) {
        if (std::fabs(outHistory[i].x - outColors[i].x) > 0.001f ||
            std::fabs(outHistory[i].y - outColors[i].y) > 0.001f ||
            std::fabs(outHistory[i].z - outColors[i].z) > 0.001f) {
            histMatch = false;
            break;
        }
    }
    CHECK(histMatch, "buffer history matches output");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2, hist2;
    renderer.applyToBuffer(inputs, out2, hist2);
    bool passthrough = true;
    for (int i = 0; i < 9; ++i) {
        if (std::fabs(out2[i].x - inputs[i].color.x) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "disabled buffer passthrough");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::TemporalAARenderer renderer;

    CHECK_APPROX(renderer.blendFactor(), 0.9f, 0.001f, "default blendFactor");
    CHECK_APPROX(renderer.clipLength(), 2.0f, 0.001f, "default clipLength");
    CHECK(renderer.clipMode() == fm::TemporalAAClipMode::ClipLength, "default clipMode");
    CHECK(renderer.useHistory(), "default useHistory");
    CHECK(renderer.isEnabled(), "default enabled");

    renderer.setBlendFactor(0.5f);
    CHECK_APPROX(renderer.blendFactor(), 0.5f, 0.001f, "set blendFactor");
    renderer.setBlendFactor(2.0f);
    CHECK_APPROX(renderer.blendFactor(), 1.0f, 0.001f, "set blendFactor clamped");

    renderer.setClipLength(5.0f);
    CHECK_APPROX(renderer.clipLength(), 5.0f, 0.001f, "set clipLength");
    renderer.setClipLength(100.0f);
    CHECK_APPROX(renderer.clipLength(), 10.0f, 0.001f, "set clipLength clamped");

    renderer.setClipMode(fm::TemporalAAClipMode::BoxClip);
    CHECK(renderer.clipMode() == fm::TemporalAAClipMode::BoxClip, "set clipMode BoxClip");
    renderer.setClipMode(fm::TemporalAAClipMode::None);
    CHECK(renderer.clipMode() == fm::TemporalAAClipMode::None, "set clipMode None");

    renderer.setUseHistory(false);
    CHECK(!renderer.useHistory(), "set useHistory false");
    renderer.setUseHistory(true);
    CHECK(renderer.useHistory(), "set useHistory true");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "setEnabled false");
    renderer.setEnabled(true);
    CHECK(renderer.isEnabled(), "setEnabled true");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::TemporalAAConfig cfg;
    cfg.enabled = true;
    cfg.blendFactor = 0.9f;
    cfg.clipLength = 2.0f;
    cfg.clipMode = fm::TemporalAAClipMode::ClipLength;
    fm::TemporalAARenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::TemporalAAInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(
                x / float(w),
                y / float(h),
                0.5f);
            inputs[y * w + x].velocity = fm::Vec2(0.0f, 0.0f);
            inputs[y * w + x].hasHistory = true;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].textureWidth = w;
            inputs[y * w + x].textureHeight = h;
            inputs[y * w + x].historyBuffer.resize(w * h);
            for (int dy = 0; dy < h; ++dy) {
                for (int dx = 0; dx < w; ++dx) {
                    inputs[y * w + x].historyBuffer[dy * w + dx] =
                        fm::Vec3(dx / float(w), dy / float(h), 0.5f);
                }
            }
        }
    }

    std::vector<fm::Vec3> outColors, outHistory;
    renderer.applyToBuffer(inputs, outColors, outHistory);
    CHECK(outColors.size() == 64, "full pipeline colors size");
    CHECK(outHistory.size() == 64, "full pipeline history size");

    // All values in [0, 1].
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

    // With zero velocity and blend 0.9, colors should be blended with
    // history (which has the same values since history == current).
    // So output should match input (no change since history == current).
    bool noChange = true;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.001f ||
            std::fabs(outColors[i].y - inputs[i].color.y) > 0.001f ||
            std::fabs(outColors[i].z - inputs[i].color.z) > 0.001f) {
            noChange = false;
            break;
        }
    }
    CHECK(noChange, "full pipeline no change when history matches current");

    // Now test with different history: history is all white, current is gradient.
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            for (int dy = 0; dy < h; ++dy) {
                for (int dx = 0; dx < w; ++dx) {
                    inputs[y * w + x].historyBuffer[dy * w + dx] =
                        fm::Vec3(1.0f, 1.0f, 1.0f);
                }
            }
        }
    }

    renderer.applyToBuffer(inputs, outColors, outHistory);
    bool changed = false;
    for (int i = 0; i < 64; ++i) {
        if (std::fabs(outColors[i].x - inputs[i].color.x) > 0.001f ||
            std::fabs(outColors[i].y - inputs[i].color.y) > 0.001f ||
            std::fabs(outColors[i].z - inputs[i].color.z) > 0.001f) {
            changed = true;
            break;
        }
    }
    CHECK(changed, "full pipeline colors changed with different history");

    // Verify blending: with history=white and current=gradient, result should
    // be closer to white (blend 0.9 history weight).
    int idx = 0;  // pixel (0,0): current=(0,0,0.5), history=(1,1,1)
    // expected: 0.1*(0,0,0.5) + 0.9*(1,1,1) = (0.9, 0.9, 0.95)
    CHECK_APPROX(outColors[idx].x, 0.9f, 0.01f, "full pipeline blend with white history x");
    CHECK_APPROX(outColors[idx].z, 0.95f, 0.01f, "full pipeline blend with white history z");

    // Disabled pipeline: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2, hist2;
    renderer.applyToBuffer(inputs, out2, hist2);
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
    std::cout << "=== Temporal Anti-Aliasing System Tests (Step 29q) ===\n\n";
    test_config();
    test_clamp();
    test_history_position();
    test_is_in_bounds();
    test_velocity_in_range();
    test_velocity_in_box();
    test_blend_colors();
    test_clamp_channel();
    test_sample_history_nearest();
    test_sample_history_bilinear();
    test_sample_history_bounds();
    test_compute_pixel_disabled();
    test_compute_pixel_no_history();
    test_compute_pixel_blend();
    test_compute_pixel_zero_blend();
    test_compute_pixel_full_blend();
    test_compute_pixel_clip_length();
    test_compute_pixel_box_clip();
    test_compute_pixel_no_clip();
    test_compute_pixel_no_use_history();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
