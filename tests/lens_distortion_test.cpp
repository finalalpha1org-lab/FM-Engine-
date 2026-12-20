// ============================================================================
// FM Engine — Lens Distortion System Tests (Step 29f)
// ============================================================================
#include "rendering/LensDistortion.h"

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
    fm::LensDistortionConfig cfg;
    CHECK_APPROX(cfg.distortionAmount, 0.1f, 0.001f, "default distortion");
    CHECK_APPROX(cfg.chromaticAberration, 0.0f, 0.001f, "default chromatic aberration");
    CHECK_APPROX(cfg.centerX, 0.5f, 0.001f, "default center x");
    CHECK_APPROX(cfg.centerY, 0.5f, 0.001f, "default center y");
    CHECK_APPROX(cfg.radialFalloff, 2.0f, 0.001f, "default radial falloff");
    CHECK_APPROX(cfg.chromaticFalloff, 1.0f, 0.001f, "default chromatic falloff");
    CHECK(cfg.useBarrel, "default use barrel");
    CHECK(!cfg.useChromaticAberration, "default no chromatic aberration");
    CHECK(cfg.enabled, "default enabled");
    CHECK(cfg.sampleCount == 1, "default sample count");
}

// ---- ColorBuffer2DLD ----
static void test_color_buffer() {
    std::cout << "-- ColorBuffer2DLD --\n";
    fm::ColorBuffer2DLD buf(8, 6);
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

    // Bilinear sample at exact pixel position.
    fm::ColorBuffer2DLD buf2(4, 4);
    buf2.setPixel(0, 0, fm::Vec3(0.0f, 0.0f, 0.0f));
    buf2.setPixel(1, 0, fm::Vec3(1.0f, 0.0f, 0.0f));
    buf2.setPixel(0, 1, fm::Vec3(0.0f, 1.0f, 0.0f));
    buf2.setPixel(1, 1, fm::Vec3(1.0f, 1.0f, 0.0f));

    c = buf2.sampleBilinear(0.5f, 0.5f);
    CHECK_APPROX(c.x, 0.5f, 0.001f, "bilinear mid x");
    CHECK_APPROX(c.y, 0.5f, 0.001f, "bilinear mid y");

    c = buf2.sampleBilinear(0.0f, 0.0f);
    CHECK_APPROX(c.x, 0.0f, 0.001f, "bilinear at 0,0 x");

    c = buf2.sampleBilinear(1.0f, 0.0f);
    CHECK_APPROX(c.x, 1.0f, 0.001f, "bilinear at 1,0 x");
}

// ---- Offset computation ----
static void test_offset() {
    std::cout << "-- Offset Computation --\n";
    // Center at 0.5, 0.5.
    auto offset = fm::LensDistortionSampler::computeOffset(0.5f, 0.5f, 0.5f, 0.5f);
    CHECK_APPROX(offset.x, 0.0f, 0.001f, "offset at center x");
    CHECK_APPROX(offset.y, 0.0f, 0.001f, "offset at center y");

    // Corner offset.
    offset = fm::LensDistortionSampler::computeOffset(1.0f, 1.0f, 0.5f, 0.5f);
    CHECK_APPROX(offset.x, 0.5f, 0.001f, "offset corner x");
    CHECK_APPROX(offset.y, 0.5f, 0.001f, "offset corner y");

    // Negative corner.
    offset = fm::LensDistortionSampler::computeOffset(0.0f, 0.0f, 0.5f, 0.5f);
    CHECK_APPROX(offset.x, -0.5f, 0.001f, "offset negative corner x");
    CHECK_APPROX(offset.y, -0.5f, 0.001f, "offset negative corner y");
}

// ---- Radial distance ----
static void test_radial_distance() {
    std::cout << "-- Radial Distance --\n";
    float r = fm::LensDistortionSampler::computeRadialDistance(0.3f, 0.4f);
    CHECK_APPROX(r, 0.5f, 0.001f, "radial distance 0.3,0.4");

    r = fm::LensDistortionSampler::computeRadialDistance(0.0f, 0.0f);
    CHECK_APPROX(r, 0.0f, 0.001f, "radial distance at origin");

    r = fm::LensDistortionSampler::computeRadialDistance(1.0f, 0.0f);
    CHECK_APPROX(r, 1.0f, 0.001f, "radial distance along x");
}

// ---- Radial distortion ----
static void test_radial_distortion() {
    std::cout << "-- Radial Distortion --\n";
    fm::LensDistortionConfig cfg;
    cfg.enabled = true;
    cfg.distortionAmount = 0.1f;
    cfg.radialFalloff = 2.0f;

    // No distortion at center.
    auto distorted = fm::LensDistortionSampler::applyRadialDistortion(0.0f, 0.0f, cfg);
    CHECK_APPROX(distorted.x, 0.0f, 0.001f, "distortion at center x");
    CHECK_APPROX(distorted.y, 0.0f, 0.001f, "distortion at center y");

    // Barrel distortion (positive): offsets are scaled UP (outward).
    float dx = 0.3f, dy = 0.4f;
    distorted = fm::LensDistortionSampler::applyRadialDistortion(dx, dy, cfg);
    float r = std::sqrt(dx * dx + dy * dy);  // 0.5
    float factor = 1.0f + cfg.distortionAmount * std::pow(r, cfg.radialFalloff);
    CHECK_APPROX(distorted.x, dx * factor, 0.001f, "barrel distortion x");
    CHECK_APPROX(distorted.y, dy * factor, 0.001f, "barrel distortion y");
    CHECK(distorted.x > dx, "barrel distortion scales up x");
    CHECK(distorted.y > dy, "barrel distortion scales up y");

    // Pincushion distortion (negative): offsets are scaled DOWN.
    cfg.distortionAmount = -0.1f;
    distorted = fm::LensDistortionSampler::applyRadialDistortion(dx, dy, cfg);
    CHECK(distorted.x < dx, "pincushion distortion scales down x");
    CHECK(distorted.y < dy, "pincushion distortion scales down y");

    // Zero distortion: no change.
    cfg.distortionAmount = 0.0f;
    distorted = fm::LensDistortionSampler::applyRadialDistortion(dx, dy, cfg);
    CHECK_APPROX(distorted.x, dx, 0.001f, "zero distortion x unchanged");
    CHECK_APPROX(distorted.y, dy, 0.001f, "zero distortion y unchanged");

    // Disabled: no change.
    cfg.enabled = false;
    cfg.distortionAmount = 0.1f;
    distorted = fm::LensDistortionSampler::applyRadialDistortion(dx, dy, cfg);
    CHECK_APPROX(distorted.x, dx, 0.001f, "disabled no distortion x");
    CHECK_APPROX(distorted.y, dy, 0.001f, "disabled no distortion y");
}

// ---- Sample position ----
static void test_sample_position() {
    std::cout << "-- Sample Position --\n";
    fm::LensDistortionConfig cfg;
    cfg.enabled = true;
    cfg.distortionAmount = 0.1f;
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;

    // At center: no displacement.
    auto pos = fm::LensDistortionSampler::computeSamplePosition(0.5f, 0.5f, cfg);
    CHECK_APPROX(pos.x, 0.5f, 0.001f, "sample position at center x");
    CHECK_APPROX(pos.y, 0.5f, 0.001f, "sample position at center y");

    // At corner: barrel distortion pushes outward.
    pos = fm::LensDistortionSampler::computeSamplePosition(1.0f, 1.0f, cfg);
    CHECK(pos.x > 1.0f, "barrel sample position corner x > 1");
    CHECK(pos.y > 1.0f, "barrel sample position corner y > 1");

    // Pincushion: pulls inward.
    cfg.distortionAmount = -0.1f;
    pos = fm::LensDistortionSampler::computeSamplePosition(1.0f, 1.0f, cfg);
    CHECK(pos.x < 1.0f, "pincushion sample position corner x < 1");
    CHECK(pos.y < 1.0f, "pincushion sample position corner y < 1");
}

// ---- Chromatic aberration offset ----
static void test_chromatic_offset() {
    std::cout << "-- Chromatic Aberration Offset --\n";
    fm::LensDistortionConfig cfg;
    cfg.useChromaticAberration = true;
    cfg.chromaticAberration = 0.1f;
    cfg.chromaticFalloff = 1.0f;

    // Red channel: positive radial offset.
    auto offset = fm::LensDistortionSampler::computeChromaticOffset(0.3f, 0.4f, 0, cfg);
    float r = std::sqrt(0.3f * 0.3f + 0.4f * 0.4f);  // 0.5
    float expected = 0.1f * std::pow(r, 1.0f) / r;  // aberration / r
    CHECK_APPROX(offset.x, 0.3f * expected, 0.001f, "chromatic red x");
    CHECK_APPROX(offset.y, 0.4f * expected, 0.001f, "chromatic red y");

    // Green channel: zero offset.
    offset = fm::LensDistortionSampler::computeChromaticOffset(0.3f, 0.4f, 1, cfg);
    CHECK_APPROX(offset.x, 0.0f, 0.001f, "chromatic green x");
    CHECK_APPROX(offset.y, 0.0f, 0.001f, "chromatic green y");

    // Blue channel: negative radial offset.
    offset = fm::LensDistortionSampler::computeChromaticOffset(0.3f, 0.4f, 2, cfg);
    CHECK(offset.x < 0.0f, "chromatic blue x negative");
    CHECK(offset.y < 0.0f, "chromatic blue y negative");

    // No chromatic aberration: zero offset.
    cfg.chromaticAberration = 0.0f;
    offset = fm::LensDistortionSampler::computeChromaticOffset(0.3f, 0.4f, 0, cfg);
    CHECK_APPROX(offset.x, 0.0f, 0.001f, "no aberration zero x");
    CHECK_APPROX(offset.y, 0.0f, 0.001f, "no aberration zero y");
}

// ---- Sample with aberration ----
static void test_sample_aberration() {
    std::cout << "-- Sample With Aberration --\n";
    fm::LensDistortionConfig cfg;
    cfg.enabled = true;
    cfg.useChromaticAberration = true;
    cfg.chromaticAberration = 0.05f;
    fm::LensDistortionSampler sampler(cfg);

    // Create a buffer with distinct color channels at the center.
    fm::ColorBuffer2DLD buf(8, 8);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            buf.setPixel(x, y, fm::Vec3(
                static_cast<float>(x) / 7.0f,
                static_cast<float>(y) / 7.0f,
                0.5f));
        }
    }

    // Sample at center (no aberration effect at center since r=0).
    fm::Vec3 result = sampler.sampleWithAberration(buf, 4.0f, 4.0f, 0.5f, 0.5f);
    CHECK_APPROX(result.x, 4.0f / 7.0f, 0.01f, "sample aberration center x");
    CHECK_APPROX(result.y, 4.0f / 7.0f, 0.01f, "sample aberration center y");
    CHECK_APPROX(result.z, 0.5f, 0.001f, "sample aberration center z");

    // With chromatic aberration disabled, channels are not offset.
    cfg.useChromaticAberration = false;
    sampler.setConfig(cfg);
    result = sampler.sampleWithAberration(buf, 4.0f, 4.0f, 0.5f, 0.5f);
    CHECK_APPROX(result.x, 4.0f / 7.0f, 0.01f, "no aberration center x");
}

// ---- computePixel ----
static void test_compute_pixel() {
    std::cout << "-- computePixel --\n";
    fm::LensDistortionConfig cfg;
    cfg.enabled = true;
    cfg.distortionAmount = 0.1f;
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;
    fm::LensDistortionRenderer renderer(cfg);

    // Create a uniform buffer.
    fm::ColorBuffer2DLD buf(8, 8);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            buf.setPixel(x, y, fm::Vec3(1.0f, 0.5f, 0.0f));
        }
    }

    // At center: no distortion, color preserved.
    fm::LensDistortionInput centerIn;
    centerIn.color = fm::Vec3(1.0f, 0.5f, 0.0f);
    centerIn.screenX = 4;
    centerIn.screenY = 4;
    centerIn.normalizedX = 0.5f;
    centerIn.normalizedY = 0.5f;

    fm::LensDistortionResult result = renderer.computePixel(centerIn, buf);
    CHECK(result.valid, "computePixel center valid");
    CHECK_APPROX(result.radialDistance, 0.0f, 0.001f, "computePixel center radial distance");
    CHECK_APPROX(result.sampleX, 4.0f, 0.1f, "computePixel center sample x");
    CHECK_APPROX(result.sampleY, 4.0f, 0.1f, "computePixel center sample y");

    // At corner: distortion pushes sample outward.
    fm::LensDistortionInput cornerIn;
    cornerIn.color = fm::Vec3(1.0f, 0.5f, 0.0f);
    cornerIn.screenX = 7;
    cornerIn.screenY = 7;
    cornerIn.normalizedX = 7.0f / 8.0f;
    cornerIn.normalizedY = 7.0f / 8.0f;

    result = renderer.computePixel(cornerIn, buf);
    CHECK(result.valid, "computePixel corner valid");
    CHECK(result.radialDistance > 0.0f, "computePixel corner radial distance > 0");
    // With barrel distortion, sample position should be further out.
    CHECK(result.sampleX > 7.0f, "computePixel corner sample x > 7 (barrel)");

    // Disabled: no distortion.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    result = renderer.computePixel(cornerIn, buf);
    CHECK(result.valid, "disabled valid");
    CHECK_APPROX(result.sampleX, 7.0f, 0.01f, "disabled sample x preserved");
    CHECK_APPROX(result.sampleY, 7.0f, 0.01f, "disabled sample y preserved");
}

// ---- applyToBuffer ----
static void test_apply_to_buffer() {
    std::cout << "-- applyToBuffer --\n";
    fm::LensDistortionConfig cfg;
    cfg.enabled = true;
    cfg.distortionAmount = 0.1f;
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;
    fm::LensDistortionRenderer renderer(cfg);

    const int w = 8, h = 8;
    // Create a buffer with a gradient.
    fm::ColorBuffer2DLD buf(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            buf.setPixel(x, y, fm::Vec3(
                static_cast<float>(x) / w,
                static_cast<float>(y) / h,
                0.5f));
        }
    }

    // Create inputs.
    std::vector<fm::LensDistortionInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = buf.getPixel(x, y);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].normalizedX = x / float(w);
            inputs[y * w + x].normalizedY = y / float(h);
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, buf, outColors);
    CHECK(outColors.size() == 64, "applyToBuffer output size");

    // Center pixel should be nearly unchanged (no distortion at center).
    CHECK_APPROX(outColors[4 * w + 4].x, 4.0f / 8.0f, 0.05f, "applyToBuffer center preserved");

    // Corner-adjacent pixels should have distortion applied.
    // At the very corner (0,0), the sample position clamps to itself.
    // Check a pixel near the edge that will sample from a different location.
    bool edgeChanged = false;
    for (int i = 0; i < 8; ++i) {
        // Check top row pixels (not the very corner which clamps).
        std::size_t idx = static_cast<std::size_t>(i) * w;
        if (outColors[idx].x != inputs[idx].color.x ||
            outColors[idx].y != inputs[idx].color.y) {
            edgeChanged = true;
            break;
        }
    }
    CHECK(edgeChanged, "applyToBuffer edge changed");

    // Disabled: pass through.
    cfg.enabled = false;
    renderer.setConfig(cfg);
    std::vector<fm::Vec3> outColors2;
    renderer.applyToBuffer(inputs, buf, outColors2);
    CHECK(outColors2.size() == 64, "disabled output size");
    for (int i = 0; i < 64; ++i) {
        CHECK_APPROX(outColors2[i].x, inputs[i].color.x, 0.001f, "disabled preserved x");
    }
}

// ---- Accessors ----
static void test_accessors() {
    std::cout << "-- Accessors --\n";
    fm::LensDistortionConfig cfg;
    fm::LensDistortionRenderer renderer(cfg);

    CHECK_APPROX(renderer.distortionAmount(), 0.1f, 0.001f, "default distortion getter");
    CHECK_APPROX(renderer.chromaticAberration(), 0.0f, 0.001f, "default aberration getter");

    auto center = renderer.distortionCenter();
    CHECK_APPROX(center.x, 0.5f, 0.001f, "default center x getter");
    CHECK_APPROX(center.y, 0.5f, 0.001f, "default center y getter");

    renderer.setDistortionAmount(0.2f);
    CHECK_APPROX(renderer.distortionAmount(), 0.2f, 0.001f, "set distortion");

    renderer.setChromaticAberration(0.1f);
    CHECK_APPROX(renderer.chromaticAberration(), 0.1f, 0.001f, "set aberration");

    renderer.setDistortionCenter(0.4f, 0.6f);
    center = renderer.distortionCenter();
    CHECK_APPROX(center.x, 0.4f, 0.001f, "set center x");
    CHECK_APPROX(center.y, 0.6f, 0.001f, "set center y");

    CHECK(&renderer.sampler() != nullptr, "sampler accessible");
}

// ---- Full pipeline ----
static void test_full_pipeline() {
    std::cout << "-- Full Pipeline --\n";
    fm::LensDistortionConfig cfg;
    cfg.enabled = true;
    cfg.distortionAmount = 0.15f;
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;
    cfg.useChromaticAberration = true;
    cfg.chromaticAberration = 0.05f;
    fm::LensDistortionRenderer renderer(cfg);

    const int w = 16, h = 16;
    // Create a buffer with a cross pattern.
    fm::ColorBuffer2DLD buf(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (x == 8 || y == 8) {
                buf.setPixel(x, y, fm::Vec3(1.0f, 1.0f, 1.0f));
            } else {
                buf.setPixel(x, y, fm::Vec3(0.0f, 0.0f, 0.0f));
            }
        }
    }

    std::vector<fm::LensDistortionInput> inputs(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            inputs[y * w + x].color = buf.getPixel(x, y);
            inputs[y * w + x].screenX = x;
            inputs[y * w + x].screenY = y;
            inputs[y * w + x].normalizedX = x / float(w);
            inputs[y * w + x].normalizedY = y / float(h);
        }
    }

    std::vector<fm::Vec3> outColors;
    renderer.applyToBuffer(inputs, buf, outColors);
    CHECK(outColors.size() == 256, "full pipeline output size");

    // Center pixel (on the cross) should remain bright.
    CHECK(outColors[8 * w + 8].x > 0.5f, "full pipeline center bright");

    // Corner pixels should have distortion applied.
    fm::LensDistortionResult cornerResult = renderer.computePixel(inputs[0], buf);
    CHECK(cornerResult.valid, "full pipeline corner valid");
    CHECK(cornerResult.radialDistance > 0.3f, "full pipeline corner radial distance");
    CHECK(cornerResult.sampleX < 0.0f || cornerResult.sampleX > 16.0f ||
          cornerResult.sampleY < 0.0f || cornerResult.sampleY > 16.0f,
          "full pipeline corner sample outside buffer");

    // With chromatic aberration, channels should differ at edges.
    // The red and blue channels sample at different positions.
    bool channelsDiffer = false;
    for (int i = 0; i < 256; ++i) {
        if (std::fabs(outColors[i].x - outColors[i].z) > 0.001f) {
            channelsDiffer = true;
            break;
        }
    }
    CHECK(channelsDiffer, "full pipeline chromatic aberration channels differ");
}

// ---- Pincushion pipeline ----
static void test_pincushion_pipeline() {
    std::cout << "-- Pincushion Pipeline --\n";
    fm::LensDistortionConfig cfg;
    cfg.enabled = true;
    cfg.distortionAmount = -0.15f;  // pincushion
    cfg.centerX = 0.5f;
    cfg.centerY = 0.5f;
    fm::LensDistortionRenderer renderer(cfg);

    const int w = 8, h = 8;
    fm::ColorBuffer2DLD buf(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            buf.setPixel(x, y, fm::Vec3(
                static_cast<float>(x) / 7.0f,
                static_cast<float>(y) / 7.0f,
                0.5f));
        }
    }

    // Corner pixel: pincushion pulls sample inward.
    fm::LensDistortionInput cornerIn;
    cornerIn.color = buf.getPixel(7, 7);
    cornerIn.screenX = 7;
    cornerIn.screenY = 7;
    cornerIn.normalizedX = 7.0f / 8.0f;
    cornerIn.normalizedY = 7.0f / 8.0f;

    fm::LensDistortionResult result = renderer.computePixel(cornerIn, buf);
    CHECK(result.valid, "pincushion valid");
    CHECK(result.sampleX < 7.0f, "pincushion sample x < 7 (pulled inward)");
    CHECK(result.sampleY < 7.0f, "pincushion sample y < 7 (pulled inward)");
}

int main() {
    std::cout << "=== Lens Distortion System Tests (Step 29f) ===\n\n";
    test_config();
    test_color_buffer();
    test_offset();
    test_radial_distance();
    test_radial_distortion();
    test_sample_position();
    test_chromatic_offset();
    test_sample_aberration();
    test_compute_pixel();
    test_apply_to_buffer();
    test_accessors();
    test_full_pipeline();
    test_pincushion_pipeline();

    std::cout << "\n--- Results: " << g_passed << " passed, "
              << (g_checks - g_passed) << " failed ---\n";
    return (g_passed == g_checks) ? 0 : 1;
}
