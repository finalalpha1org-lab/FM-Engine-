// ============================================================================
// FM Engine — SSAO System Tests (Step 29p)
// ============================================================================
#include "rendering/SSAO.h"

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
    fm::SSAOConfig cfg;
    CHECK_APPROX(cfg.radius, 0.5f, 0.001f, "default radius");
    CHECK_APPROX(cfg.bias, 0.025f, 0.001f, "default bias");
    CHECK(cfg.sampleCount == 16, "default sample count");
    CHECK(cfg.method == fm::SSAOMethod::Hemisphere, "default method");
    CHECK_APPROX(cfg.intensity, 1.0f, 0.001f, "default intensity");
    CHECK(cfg.useBilinear, "default bilinear");
    CHECK(cfg.enabled, "default enabled");
}

// ---- Clamp helpers ----
static void test_clamp() {
    std::cout << "-- Clamp --\n";
    CHECK(fm::SSAORenderer::clampSampleCount(1) == 4, "sample count below min");
    CHECK(fm::SSAORenderer::clampSampleCount(4) == 4, "sample count at min");
    CHECK(fm::SSAORenderer::clampSampleCount(16) == 16, "sample count normal");
    CHECK(fm::SSAORenderer::clampSampleCount(64) == 64, "sample count at max");
    CHECK(fm::SSAORenderer::clampSampleCount(100) == 64, "sample count above max");

    CHECK_APPROX(fm::SSAORenderer::clampRadius(0.001f), 0.01f, 0.001f, "radius below min");
    CHECK_APPROX(fm::SSAORenderer::clampRadius(2.0f), 2.0f, 0.001f, "radius at max");
    CHECK_APPROX(fm::SSAORenderer::clampRadius(5.0f), 2.0f, 0.001f, "radius above max");

    CHECK_APPROX(fm::SSAORenderer::clampBias(-0.1f), 0.0f, 0.001f, "bias below min");
    CHECK_APPROX(fm::SSAORenderer::clampBias(0.5f), 0.5f, 0.001f, "bias at max");
    CHECK_APPROX(fm::SSAORenderer::clampBias(0.9f), 0.5f, 0.001f, "bias above max");

    CHECK_APPROX(fm::SSAORenderer::clampIntensity(-0.5f), 0.0f, 0.001f, "intensity below min");
    CHECK_APPROX(fm::SSAORenderer::clampIntensity(2.0f), 2.0f, 0.001f, "intensity at max");
    CHECK_APPROX(fm::SSAORenderer::clampIntensity(3.0f), 2.0f, 0.001f, "intensity above max");
}

// ---- Hemisphere directions ----
static void test_hemisphere_directions() {
    std::cout << "-- Hemisphere Directions --\n";
    int count = 16;
    for (int i = 0; i < count; ++i) {
        fm::Vec3 dir = fm::SSAORenderer::hemisphereDirection(i, count);
        // Direction should have non-negative y (above the plane).
        CHECK(dir.y >= 0.0f, "hemisphere direction has non-negative y");
        // Direction should be normalized (approximately).
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        CHECK_APPROX(len, 1.0f, 0.001f, "hemisphere direction normalized");
    }
}

// ---- Random disk directions ----
static void test_random_disk_directions() {
    std::cout << "-- Random Disk Directions --\n";
    int count = 16;
    for (int i = 0; i < count; ++i) {
        fm::Vec3 dir = fm::SSAORenderer::randomDiskDirection(i, count);
        // Direction should have z = 1.0 (perpendicular to screen).
        CHECK_APPROX(dir.z, 1.0f, 0.001f, "disk direction has z=1");
    }
}

// ---- Sample depth: nearest ----
static void test_sample_depth_nearest() {
    std::cout << "-- Sample Depth Nearest --\n";
    fm::SSAOInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.depthBuffer = {0, 0.25, 0.5, 0.75,
                      0.1, 0.35, 0.6, 0.85,
                      0.2, 0.45, 0.7, 0.9,
                      0.3, 0.55, 0.8, 1.0};

    float d = fm::SSAORenderer::sampleDepth(in, 1.0f, 1.0f, false);
    CHECK_APPROX(d, 0.35f, 0.001f, "nearest sample at (1,1)");

    d = fm::SSAORenderer::sampleDepth(in, 0.0f, 0.0f, false);
    CHECK_APPROX(d, 0.0f, 0.001f, "nearest sample at (0,0)");

    d = fm::SSAORenderer::sampleDepth(in, 3.0f, 3.0f, false);
    CHECK_APPROX(d, 1.0f, 0.001f, "nearest sample at (3,3)");
}

// ---- Sample depth: bilinear ----
static void test_sample_depth_bilinear() {
    std::cout << "-- Sample Depth Bilinear --\n";
    fm::SSAOInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.depthBuffer = {0, 0.25, 0.5, 0.75,
                      0.1, 0.35, 0.6, 0.85,
                      0.2, 0.45, 0.7, 0.9,
                      0.3, 0.55, 0.8, 1.0};

    // At exact pixel (1,1): should be 0.35.
    float d = fm::SSAORenderer::sampleDepth(in, 1.0f, 1.0f, true);
    CHECK_APPROX(d, 0.35f, 0.001f, "bilinear at exact pixel");

    // At (1.5, 1.5): interpolate between (1,1)=0.35, (2,1)=0.6, (1,2)=0.45, (2,2)=0.7.
    // Expected: (0.35+0.6)/2 * 0.5 + (0.45+0.7)/2 * 0.5 = 0.475 * 0.5 + 0.575 * 0.5 = 0.525.
    d = fm::SSAORenderer::sampleDepth(in, 1.5f, 1.5f, true);
    CHECK_APPROX(d, 0.525f, 0.001f, "bilinear at (1.5, 1.5)");
}

// ---- Sample depth: out of bounds ----
static void test_sample_depth_bounds() {
    std::cout << "-- Sample Depth Bounds --\n";
    fm::SSAOInput in;
    in.textureWidth = 4;
    in.textureHeight = 4;
    in.depthBuffer = {0, 0.25, 0.5, 0.75,
                      0.1, 0.35, 0.6, 0.85,
                      0.2, 0.45, 0.7, 0.9,
                      0.3, 0.55, 0.8, 1.0};

    // Out of bounds should clamp to edge.
    float d = fm::SSAORenderer::sampleDepth(in, -1.0f, 0.0f, false);
    CHECK_APPROX(d, 0.0f, 0.001f, "out of bounds clamped to left edge");

    d = fm::SSAORenderer::sampleDepth(in, 10.0f, 0.0f, false);
    CHECK_APPROX(d, 0.75f, 0.001f, "out of bounds clamped to right edge");

    d = fm::SSAORenderer::sampleDepth(in, 0.0f, -1.0f, false);
    CHECK_APPROX(d, 0.0f, 0.001f, "out of bounds clamped to top edge");

    d = fm::SSAORenderer::sampleDepth(in, 0.0f, 10.0f, false);
    CHECK_APPROX(d, 0.3f, 0.001f, "out of bounds clamped to bottom edge");
}

// ---- computePixel: disabled ----
static void test_compute_pixel_disabled() {
    std::cout << "-- computePixel Disabled --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = false;
    fm::SSAORenderer renderer(cfg);

    fm::SSAOInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.depth = 0.5f;
    in.screenX = 4.0f;
    in.screenY = 4.0f;
    in.textureWidth = 9;
    in.textureHeight = 9;

    fm::SSAOResult result = renderer.computePixel(in);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "disabled color preserved");
    CHECK_APPROX(result.occlusion, 0.0f, 0.001f, "disabled occlusion 0");
    CHECK_APPROX(result.ambient, 1.0f, 0.001f, "disabled ambient 1");
}

// ---- computePixel: no occlusion (flat depth) ----
static void test_compute_pixel_no_occlusion() {
    std::cout << "-- computePixel No Occlusion --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 8;
    cfg.radius = 0.5f;
    cfg.bias = 0.025f;
    fm::SSAORenderer renderer(cfg);

    // All depths equal: no occluders, no occlusion.
    fm::SSAOInput in;
    in.color = fm::Vec3(0.8f, 0.4f, 0.2f);
    in.depth = 0.5f;
    in.screenX = 4.0f;
    in.screenY = 4.0f;
    in.textureWidth = 9;
    in.textureHeight = 9;
    in.depthBuffer.assign(81, 0.5f);

    fm::SSAOResult result = renderer.computePixel(in);
    CHECK(result.valid, "no occlusion valid");
    CHECK_APPROX(result.occlusion, 0.0f, 0.001f, "flat depth no occlusion");
    CHECK_APPROX(result.ambient, 1.0f, 0.001f, "flat depth ambient 1");
    CHECK_APPROX(result.color.x, 0.8f, 0.001f, "flat depth color preserved");
    CHECK(result.samplesTested == 8, "samples tested");
    CHECK(result.samplesOccluded == 0, "no samples occluded");
}

// ---- computePixel: full occlusion ----
static void test_compute_pixel_full_occlusion() {
    std::cout << "-- computePixel Full Occlusion --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 8;
    cfg.radius = 0.5f;
    cfg.bias = 0.025f;
    cfg.intensity = 1.0f;
    fm::SSAORenderer renderer(cfg);

    // Center pixel depth = 1.0 (far), all neighbors = 0.0 (near).
    // All samples will be closer -> full occlusion.
    fm::SSAOInput in;
    in.color = fm::Vec3(1.0f, 0.5f, 0.3f);
    in.depth = 1.0f;
    in.screenX = 4.0f;
    in.screenY = 4.0f;
    in.textureWidth = 9;
    in.textureHeight = 9;
    in.depthBuffer.assign(81, 0.0f);

    fm::SSAOResult result = renderer.computePixel(in);
    CHECK(result.valid, "full occlusion valid");
    // depthDiff = 1.0 - 0.0 = 1.0, bias = 0.025, occlusion = min(1, 1.0/0.5) = 1.0 per sample.
    CHECK_APPROX(result.occlusion, 1.0f, 0.01f, "full occlusion value");
    CHECK_APPROX(result.ambient, 0.0f, 0.01f, "full occlusion ambient 0");
    CHECK_APPROX(result.color.x, 0.0f, 0.01f, "full occlusion color darkened");
    CHECK(result.samplesOccluded == 8, "all samples occluded");
}

// ---- computePixel: partial occlusion ----
static void test_compute_pixel_partial_occlusion() {
    std::cout << "-- computePixel Partial Occlusion --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 8;
    cfg.radius = 0.5f;
    cfg.bias = 0.025f;
    cfg.intensity = 1.0f;
    fm::SSAORenderer renderer(cfg);

    // Center pixel depth = 0.5, neighbors = 0.3 (some occlusion).
    // depthDiff = 0.5 - 0.3 = 0.2, bias = 0.025, occlusion = min(1, 0.2/0.5) = 0.4.
    fm::SSAOInput in;
    in.color = fm::Vec3(1.0f, 1.0f, 1.0f);
    in.depth = 0.5f;
    in.screenX = 4.0f;
    in.screenY = 4.0f;
    in.textureWidth = 9;
    in.textureHeight = 9;
    in.depthBuffer.assign(81, 0.3f);

    fm::SSAOResult result = renderer.computePixel(in);
    CHECK(result.valid, "partial occlusion valid");
    CHECK_APPROX(result.occlusion, 0.4f, 0.01f, "partial occlusion value");
    CHECK_APPROX(result.ambient, 0.6f, 0.01f, "partial occlusion ambient 0.6");
    CHECK_APPROX(result.color.x, 0.6f, 0.01f, "partial occlusion color darkened");
}

// ---- computePixel: intensity ----
static void test_compute_pixel_intensity() {
    std::cout << "-- computePixel Intensity --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 8;
    cfg.radius = 0.5f;
    cfg.bias = 0.025f;
    cfg.intensity = 2.0f;
    fm::SSAORenderer renderer(cfg);

    fm::SSAOInput in;
    in.color = fm::Vec3(1.0f, 1.0f, 1.0f);
    in.depth = 0.5f;
    in.screenX = 4.0f;
    in.screenY = 4.0f;
    in.textureWidth = 9;
    in.textureHeight = 9;
    in.depthBuffer.assign(81, 0.3f);

    fm::SSAOResult result = renderer.computePixel(in);
    CHECK(result.valid, "intensity valid");
    // occlusion = 0.4, ambient = 1 - 0.4*2 = 0.2.
    CHECK_APPROX(result.ambient, 0.2f, 0.01f, "intensity 2.0 ambient 0.2");
    CHECK_APPROX(result.color.x, 0.2f, 0.01f, "intensity 2.0 color");
}

// ---- computePixel: bias prevents self-occlusion ----
static void test_compute_pixel_bias() {
    std::cout << "-- computePixel Bias --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 8;
    cfg.radius = 0.5f;
    cfg.bias = 0.5f;  // High bias prevents occlusion.
    fm::SSAORenderer renderer(cfg);

    // depthDiff = 0.2, bias = 0.5: 0.2 < 0.5, no occlusion.
    fm::SSAOInput in;
    in.color = fm::Vec3(1.0f, 1.0f, 1.0f);
    in.depth = 0.5f;
    in.screenX = 4.0f;
    in.screenY = 4.0f;
    in.textureWidth = 9;
    in.textureHeight = 9;
    in.depthBuffer.assign(81, 0.3f);

    fm::SSAOResult result = renderer.computePixel(in);
    CHECK(result.valid, "bias valid");
    CHECK_APPROX(result.occlusion, 0.0f, 0.001f, "high bias prevents occlusion");
    CHECK_APPROX(result.color.x, 1.0f, 0.001f, "high bias color preserved");
}

// ---- computePixel: different methods ----
static void test_compute_pixel_methods() {
    std::cout << "-- computePixel Methods --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 8;
    cfg.radius = 0.5f;
    cfg.bias = 0.025f;

    // Hemisphere.
    cfg.method = fm::SSAOMethod::Hemisphere;
    fm::SSAORenderer r1(cfg);
    fm::SSAOInput in1;
    in1.color = fm::Vec3(1, 1, 1);
    in1.depth = 0.5f;
    in1.screenX = 4.0f;
    in1.screenY = 4.0f;
    in1.textureWidth = 9;
    in1.textureHeight = 9;
    in1.depthBuffer.assign(81, 0.3f);
    fm::SSAOResult res1 = r1.computePixel(in1);
    CHECK(res1.valid, "hemisphere valid");
    CHECK(res1.occlusion > 0.0f, "hemisphere has occlusion");

    // Random disk.
    cfg.method = fm::SSAOMethod::RandomDisk;
    fm::SSAORenderer r2(cfg);
    fm::SSAOInput in2 = in1;
    fm::SSAOResult res2 = r2.computePixel(in2);
    CHECK(res2.valid, "random disk valid");
    CHECK(res2.occlusion > 0.0f, "random disk has occlusion");

    // Grid.
    cfg.method = fm::SSAOMethod::Grid;
    fm::SSAORenderer r3(cfg);
    fm::SSAOInput in3 = in1;
    fm::SSAOResult res3 = r3.computePixel(in3);
    CHECK(res3.valid, "grid valid");
    CHECK(res3.occlusion > 0.0f, "grid has occlusion");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 8;
    cfg.radius = 0.5f;
    cfg.bias = 0.025f;
    fm::SSAORenderer renderer(cfg);

    const int w = 5, h = 5;
    std::vector<fm::SSAOInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(1.0f, 1.0f, 1.0f);
            inputs[y * w + x].depth = 0.5f;
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].textureWidth = w;
            inputs[y * w + x].textureHeight = h;
            inputs[y * w + x].depthBuffer.assign(w * h, 0.3f);
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 25, "applyToBuffer size");

    // All pixels should be darkened by the same occlusion.
    bool allDark = true;
    for (int i = 0; i < 25; ++i) {
        if (outColors[i].x >= 1.0f) {
            allDark = false;
            break;
        }
    }
    CHECK(allDark, "all buffer pixels darkened");

    // All values in [0, 1].
    bool inRange = true;
    for (int i = 0; i < 25; ++i) {
        if (outColors[i].x < 0.0f || outColors[i].x > 1.0f ||
            outColors[i].y < 0.0f || outColors[i].y > 1.0f ||
            outColors[i].z < 0.0f || outColors[i].z > 1.0f) {
            inRange = false;
            break;
        }
    }
    CHECK(inRange, "buffer all values in range");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> out2;
    renderer.applyToBuffer(inputs, out2);
    bool passthrough = true;
    for (int i = 0; i < 25; ++i) {
        if (std::fabs(out2[i].x - 1.0f) > 0.001f) {
            passthrough = false;
            break;
        }
    }
    CHECK(passthrough, "disabled buffer passthrough");
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::SSAORenderer renderer;

    CHECK_APPROX(renderer.radius(), 0.5f, 0.001f, "default radius");
    CHECK_APPROX(renderer.bias(), 0.025f, 0.001f, "default bias");
    CHECK(renderer.sampleCount() == 16, "default sample count");
    CHECK(renderer.method() == fm::SSAOMethod::Hemisphere, "default method");
    CHECK_APPROX(renderer.intensity(), 1.0f, 0.001f, "default intensity");
    CHECK(renderer.useBilinear(), "default bilinear");
    CHECK(renderer.isEnabled(), "default enabled");

    renderer.setRadius(1.0f);
    CHECK_APPROX(renderer.radius(), 1.0f, 0.001f, "set radius");
    renderer.setRadius(10.0f);
    CHECK_APPROX(renderer.radius(), 2.0f, 0.001f, "set radius clamped");

    renderer.setBias(0.1f);
    CHECK_APPROX(renderer.bias(), 0.1f, 0.001f, "set bias");
    renderer.setBias(1.0f);
    CHECK_APPROX(renderer.bias(), 0.5f, 0.001f, "set bias clamped");

    renderer.setSampleCount(32);
    CHECK(renderer.sampleCount() == 32, "set sample count");
    renderer.setSampleCount(100);
    CHECK(renderer.sampleCount() == 64, "set sample count clamped");

    renderer.setMethod(fm::SSAOMethod::RandomDisk);
    CHECK(renderer.method() == fm::SSAOMethod::RandomDisk, "set method RandomDisk");
    renderer.setMethod(fm::SSAOMethod::Grid);
    CHECK(renderer.method() == fm::SSAOMethod::Grid, "set method Grid");

    renderer.setIntensity(0.5f);
    CHECK_APPROX(renderer.intensity(), 0.5f, 0.001f, "set intensity");
    renderer.setIntensity(5.0f);
    CHECK_APPROX(renderer.intensity(), 2.0f, 0.001f, "set intensity clamped");

    renderer.setUseBilinear(false);
    CHECK(!renderer.useBilinear(), "set bilinear false");
    renderer.setUseBilinear(true);
    CHECK(renderer.useBilinear(), "set bilinear true");

    renderer.setEnabled(false);
    CHECK(!renderer.isEnabled(), "setEnabled false");
    renderer.setEnabled(true);
    CHECK(renderer.isEnabled(), "setEnabled true");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::SSAOConfig cfg;
    cfg.enabled = true;
    cfg.sampleCount = 16;
    cfg.radius = 2.0f;  // Large radius so samples can cross from right half to left.
    cfg.bias = 0.025f;
    cfg.intensity = 1.0f;
    cfg.method = fm::SSAOMethod::RandomDisk;  // Spreads samples in all screen directions.
    fm::SSAORenderer renderer(cfg);

    const int w = 8, h = 8;
    std::vector<fm::SSAOInput> inputs(w * h);

    // Create a depth buffer with a "step": left half = 0.2 (close),
    // right half = 0.8 (far). Center pixels on the right half will
    // see occluders on the left.
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = fm::Vec3(
                x / float(w),
                y / float(h),
                0.5f);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].textureWidth = w;
            inputs[y * w + x].textureHeight = h;
            inputs[y * w + x].depth = (x < 4) ? 0.2f : 0.8f;

            // Build the shared depth buffer.
            inputs[y * w + x].depthBuffer.resize(w * h);
            for (int dy = 0; dy < h; ++dy) {
                for (int dx = 0; dx < w; ++dx) {
                    inputs[y * w + x].depthBuffer[dy * w + dx] =
                        (dx < 4) ? 0.2f : 0.8f;
                }
            }
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, outColors);
    CHECK(outColors.size() == 64, "full pipeline size");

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

    // Left half (depth 0.2): all neighbors also 0.2, no occlusion.
    int idx_left = 0 * w + 0;
    fm::SSAOResult leftRes = renderer.computePixel(inputs[idx_left]);
    CHECK(leftRes.occlusion < 0.01f, "full pipeline left half no occlusion");

    // Right half (depth 0.8): pixel at (5,0) near boundary, samples reach left half (0.2).
    int idx_right = 0 * w + 5;
    fm::SSAOResult rightRes = renderer.computePixel(inputs[idx_right]);
    CHECK(rightRes.occlusion > 0.0f, "full pipeline right half has occlusion");
    CHECK(rightRes.ambient < 1.0f, "full pipeline right half darkened");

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
    std::cout << "=== SSAO System Tests (Step 29p) ===\n\n";
    test_config();
    test_clamp();
    test_hemisphere_directions();
    test_random_disk_directions();
    test_sample_depth_nearest();
    test_sample_depth_bilinear();
    test_sample_depth_bounds();
    test_compute_pixel_disabled();
    test_compute_pixel_no_occlusion();
    test_compute_pixel_full_occlusion();
    test_compute_pixel_partial_occlusion();
    test_compute_pixel_intensity();
    test_compute_pixel_bias();
    test_compute_pixel_methods();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
