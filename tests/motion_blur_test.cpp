// ============================================================================
// FM Engine — Motion Blur Tests (Step 28w)
// ----------------------------------------------------------------------------
// Tests for the motion blur system: config, velocity buffer, color
// buffer, sample generation, blur application, camera velocity,
// object velocity, buffer-level blur, and full pipeline.
// ============================================================================

#include "rendering/MotionBlur.h"

#include <cstdio>
#include <cmath>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s\n", msg); } \
} while(0)

#define CHECK_NEAR(a, b, eps, msg) do { \
    float _d = std::fabs((float)(a) - (float)(b)); \
    if (_d < (eps)) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s (got %f, expected %f, diff %f)\n", \
        msg, (float)(a), (float)(b), _d); } \
} while(0)

// ============================================================================
// Config tests
// ============================================================================

static void test_config_defaults() {
    fm::MotionBlurConfig cfg;
    CHECK(cfg.sampleCount == 8, "config default samples");
    CHECK_NEAR(cfg.maxVelocity, 1.0f, 0.001f, "config default maxVel");
    CHECK_NEAR(cfg.blurStrength, 1.0f, 0.001f, "config default blurStrength");
    CHECK_NEAR(cfg.sampleRadius, 0.5f, 0.001f, "config default sampleRadius");
    CHECK(cfg.useGaussian, "config default gaussian");
    CHECK(cfg.enableCameraBlur, "config default camera blur");
    CHECK(cfg.enableObjectBlur, "config default object blur");
    CHECK(cfg.enabled, "config default enabled");
}

static void test_config_set() {
    fm::MotionBlurConfig cfg;
    cfg.sampleCount = 16;
    cfg.maxVelocity = 2.0f;
    cfg.blurStrength = 0.5f;
    cfg.useGaussian = false;
    cfg.enabled = false;

    CHECK(cfg.sampleCount == 16, "config set samples");
    CHECK_NEAR(cfg.maxVelocity, 2.0f, 0.001f, "config set maxVel");
    CHECK_NEAR(cfg.blurStrength, 0.5f, 0.001f, "config set blurStrength");
    CHECK(!cfg.useGaussian, "config set gaussian");
    CHECK(!cfg.enabled, "config set enabled");
}

// ============================================================================
// VelocityBuffer tests
// ============================================================================

static void test_velocity_buffer_creation() {
    fm::VelocityBuffer buffer(10, 10);
    CHECK(buffer.width() == 10, "vel buffer width");
    CHECK(buffer.height() == 10, "vel buffer height");
    CHECK(buffer.size() == 100, "vel buffer size");
}

static void test_velocity_buffer_resize() {
    fm::VelocityBuffer buffer(5, 5);
    buffer.resize(8, 8);
    CHECK(buffer.width() == 8, "vel buffer resize width");
    CHECK(buffer.height() == 8, "vel buffer resize height");
    CHECK(buffer.size() == 64, "vel buffer resize size");
}

static void test_velocity_buffer_set_get() {
    fm::VelocityBuffer buffer(5, 5);
    buffer.setVelocity(2, 3, 0.5f, -0.3f);
    const auto& p = buffer.pixel(2, 3);
    CHECK_NEAR(p.vx, 0.5f, 0.001f, "vel buffer set vx");
    CHECK_NEAR(p.vy, -0.3f, 0.001f, "vel buffer set vy");
}

static void test_velocity_buffer_add() {
    fm::VelocityBuffer buffer(5, 5);
    buffer.setVelocity(2, 3, 0.5f, 0.0f);
    buffer.addVelocity(2, 3, 0.3f, 0.2f);
    const auto& p = buffer.pixel(2, 3);
    CHECK_NEAR(p.vx, 0.8f, 0.001f, "vel buffer add vx");
    CHECK_NEAR(p.vy, 0.2f, 0.001f, "vel buffer add vy");
}

static void test_velocity_buffer_magnitude() {
    fm::VelocityBuffer buffer(5, 5);
    buffer.setVelocity(1, 1, 3.0f, 4.0f);
    CHECK_NEAR(buffer.magnitude(1, 1), 5.0f, 0.001f, "vel buffer magnitude");
}

static void test_velocity_buffer_direction() {
    fm::VelocityBuffer buffer(5, 5);
    buffer.setVelocity(1, 1, 3.0f, 4.0f);
    fm::Vec2 dir = buffer.direction(1, 1);
    CHECK_NEAR(dir.x, 0.6f, 0.01f, "vel buffer direction x");
    CHECK_NEAR(dir.y, 0.8f, 0.01f, "vel buffer direction y");
}

static void test_velocity_buffer_zero_direction() {
    fm::VelocityBuffer buffer(5, 5);
    fm::Vec2 dir = buffer.direction(0, 0);
    CHECK_NEAR(dir.x, 0.0f, 0.001f, "vel buffer zero dir x");
    CHECK_NEAR(dir.y, 0.0f, 0.001f, "vel buffer zero dir y");
}

static void test_velocity_buffer_clear() {
    fm::VelocityBuffer buffer(5, 5);
    buffer.setVelocity(0, 0, 5.0f, 5.0f);
    buffer.clear();
    CHECK_NEAR(buffer.magnitude(0, 0), 0.0f, 0.001f, "vel buffer clear");
}

static void test_velocity_buffer_out_of_bounds() {
    fm::VelocityBuffer buffer(3, 3);
    buffer.setVelocity(-1, 0, 1.0f, 1.0f);  // should not crash
    buffer.setVelocity(5, 5, 1.0f, 1.0f);  // should not crash
    buffer.addVelocity(-1, 0, 1.0f, 1.0f);  // should not crash
    CHECK(buffer.width() == 3, "vel buffer oob width");
}

// ============================================================================
// ColorBuffer tests
// ============================================================================

static void test_color_buffer_creation() {
    fm::ColorBuffer buffer(10, 10);
    CHECK(buffer.width() == 10, "color buffer width");
    CHECK(buffer.height() == 10, "color buffer height");
}

static void test_color_buffer_set_get() {
    fm::ColorBuffer buffer(5, 5);
    buffer.pixel(2, 3).color = fm::Vec3(0.5f, 0.5f, 0.5f);
    const auto& p = buffer.pixel(2, 3);
    CHECK_NEAR(p.color.x, 0.5f, 0.001f, "color buffer set x");
}

static void test_color_buffer_sample() {
    fm::ColorBuffer buffer(5, 5);
    buffer.pixel(2, 2).color = fm::Vec3(0.8f, 0.6f, 0.4f);
    fm::Vec3 c = buffer.sample(2.0f, 2.0f);
    CHECK_NEAR(c.x, 0.8f, 0.001f, "color buffer sample x");
    CHECK_NEAR(c.y, 0.6f, 0.001f, "color buffer sample y");
}

static void test_color_buffer_sample_bilinear() {
    fm::ColorBuffer buffer(5, 5);
    buffer.pixel(0, 0).color = fm::Vec3(0.0f, 0.0f, 0.0f);
    buffer.pixel(1, 0).color = fm::Vec3(1.0f, 0.0f, 0.0f);
    buffer.pixel(0, 1).color = fm::Vec3(0.0f, 1.0f, 0.0f);
    buffer.pixel(1, 1).color = fm::Vec3(1.0f, 1.0f, 1.0f);

    // Sample at (0.5, 0.5) — should be (0.5, 0.5, 0.25).
    fm::Vec3 c = buffer.sampleBilinear(0.5f, 0.5f);
    CHECK_NEAR(c.x, 0.5f, 0.01f, "color buffer bilinear x");
    CHECK_NEAR(c.y, 0.5f, 0.01f, "color buffer bilinear y");
    CHECK_NEAR(c.z, 0.25f, 0.01f, "color buffer bilinear z");
}

static void test_color_buffer_sample_out_of_bounds() {
    fm::ColorBuffer buffer(5, 5);
    // Should clamp, not crash.
    fm::Vec3 c = buffer.sample(-5.0f, -5.0f);
    CHECK_NEAR(c.x, 0.0f, 0.001f, "color buffer oob sample x");
}

// ============================================================================
// Sample generation tests
// ============================================================================

static void test_samples_zero_velocity() {
    fm::MotionBlurRenderer renderer;
    std::vector<fm::MotionBlurSample> samples = renderer.generateSamples(
        fm::Vec2(0, 0), 8);
    CHECK(samples.size() == 1, "samples zero velocity count");
    CHECK_NEAR(samples[0].x, 0.0f, 0.001f, "samples zero velocity x");
    CHECK_NEAR(samples[0].weight, 1.0f, 0.001f, "samples zero velocity weight");
}

static void test_samples_linear_count() {
    fm::MotionBlurConfig cfg;
    cfg.useGaussian = false;
    fm::MotionBlurRenderer renderer(cfg);
    std::vector<fm::MotionBlurSample> samples = renderer.generateSamples(
        fm::Vec2(1.0f, 0.0f), 8);
    CHECK(samples.size() == 8, "samples linear count");
}

static void test_samples_gaussian_count() {
    fm::MotionBlurConfig cfg;
    cfg.useGaussian = true;
    fm::MotionBlurRenderer renderer(cfg);
    std::vector<fm::MotionBlurSample> samples = renderer.generateSamples(
        fm::Vec2(1.0f, 0.0f), 8);
    CHECK(samples.size() == 8, "samples gaussian count");
}

static void test_samples_weights_sum() {
    fm::MotionBlurRenderer renderer;
    float total = renderer.getTotalSampleWeight(8);
    CHECK_NEAR(total, 1.0f, 0.01f, "samples weights sum");
}

static void test_samples_direction() {
    fm::MotionBlurConfig cfg;
    cfg.useGaussian = false;
    cfg.sampleRadius = 1.0f;
    fm::MotionBlurRenderer renderer(cfg);
    std::vector<fm::MotionBlurSample> samples = renderer.generateSamples(
        fm::Vec2(1.0f, 0.0f), 4);
    // Samples should be along the x-axis (vy = 0).
    for (const auto& s : samples) {
        CHECK_NEAR(s.y, 0.0f, 0.001f, "samples direction y=0");
    }
}

static void test_samples_gaussian_center_weight() {
    fm::MotionBlurConfig cfg;
    cfg.useGaussian = true;
    fm::MotionBlurRenderer renderer(cfg);
    std::vector<fm::MotionBlurSample> samples = renderer.generateSamples(
        fm::Vec2(1.0f, 0.0f), 8);
    // The center sample should have the highest weight.
    int maxIdx = 0;
    for (int i = 1; i < static_cast<int>(samples.size()); ++i) {
        if (samples[i].weight > samples[maxIdx].weight)
            maxIdx = i;
    }
    CHECK(maxIdx == 3 || maxIdx == 4, "samples gaussian center weight");
}

// ============================================================================
// Velocity computation tests
// ============================================================================

static void test_camera_velocity() {
    fm::Vec2 vel = fm::MotionBlurRenderer::computeCameraVelocity(
        1.0f, 0.5f, 0.0f, 1.0f);
    CHECK_NEAR(vel.x, 0.5f, 0.01f, "camera velocity x");
    CHECK_NEAR(vel.y, 0.0f, 0.01f, "camera velocity y");
}

static void test_camera_velocity_depth() {
    // Closer objects (smaller depth) have higher velocity.
    fm::Vec2 velNear = fm::MotionBlurRenderer::computeCameraVelocity(
        0.5f, 1.0f, 0.0f, 1.0f);
    fm::Vec2 velFar = fm::MotionBlurRenderer::computeCameraVelocity(
        2.0f, 1.0f, 0.0f, 1.0f);
    CHECK(velNear.x > velFar.x, "camera velocity depth parallax");
}

static void test_camera_velocity_zero_depth() {
    fm::Vec2 vel = fm::MotionBlurRenderer::computeCameraVelocity(
        0.0f, 1.0f, 0.0f, 1.0f);
    CHECK_NEAR(vel.x, 0.0f, 0.001f, "camera velocity zero depth");
}

static void test_object_velocity() {
    fm::Vec3 worldVel(1.0f, 0.5f, 0.0f);
    fm::Vec2 vel = fm::MotionBlurRenderer::computeObjectVelocity(
        worldVel, 1.0f, 1.0f);
    CHECK_NEAR(vel.x, 1.0f, 0.01f, "object velocity x");
    CHECK_NEAR(vel.y, 0.5f, 0.01f, "object velocity y");
}

static void test_object_velocity_depth() {
    fm::Vec3 worldVel(1.0f, 0.0f, 0.0f);
    fm::Vec2 velNear = fm::MotionBlurRenderer::computeObjectVelocity(
        worldVel, 0.5f, 1.0f);
    fm::Vec2 velFar = fm::MotionBlurRenderer::computeObjectVelocity(
        worldVel, 2.0f, 1.0f);
    CHECK(velNear.x > velFar.x, "object velocity depth");
}

// ============================================================================
// Blur application tests
// ============================================================================

static void test_blur_disabled() {
    fm::MotionBlurConfig cfg;
    cfg.enabled = false;
    fm::MotionBlurRenderer renderer(cfg);

    fm::VelocityBuffer vel(3, 3);
    vel.setVelocity(1, 1, 5.0f, 5.0f);
    fm::ColorBuffer color(3, 3);
    color.pixel(1, 1).color = fm::Vec3(0.5f, 0.5f, 0.5f);

    fm::MotionBlurResult result = renderer.applyBlur(1, 1, vel, color);
    CHECK_NEAR(result.color.x, 0.5f, 0.001f, "blur disabled color");
    CHECK(!result.blurred, "blur disabled not blurred");
}

static void test_blur_zero_velocity() {
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(3, 3);
    fm::ColorBuffer color(3, 3);
    color.pixel(1, 1).color = fm::Vec3(0.3f, 0.6f, 0.9f);

    fm::MotionBlurResult result = renderer.applyBlur(1, 1, vel, color);
    CHECK_NEAR(result.color.x, 0.3f, 0.001f, "blur zero vel color x");
    CHECK_NEAR(result.color.y, 0.6f, 0.001f, "blur zero vel color y");
    CHECK(!result.blurred, "blur zero vel not blurred");
}

static void test_blur_with_velocity() {
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(5, 5);
    vel.setVelocity(2, 2, 0.5f, 0.0f);

    fm::ColorBuffer color(5, 5);
    // Fill with uniform color.
    for (int y = 0; y < 5; ++y) {
        for (int x = 0; x < 5; ++x) {
            color.pixel(x, y).color = fm::Vec3(0.5f, 0.5f, 0.5f);
        }
    }

    fm::MotionBlurResult result = renderer.applyBlur(2, 2, vel, color);
    CHECK(result.blurred, "blur with velocity blurred");
    CHECK_NEAR(result.color.x, 0.5f, 0.01f, "blur with velocity color x");
}

static void test_blur_velocity_clamped() {
    fm::MotionBlurRenderer renderer;
    fm::MotionBlurConfig cfg;
    cfg.maxVelocity = 0.5f;
    fm::MotionBlurRenderer renderer2(cfg);

    fm::VelocityBuffer vel(3, 3);
    vel.setVelocity(1, 1, 10.0f, 0.0f);  // should be clamped

    fm::ColorBuffer color(3, 3);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            color.pixel(x, y).color = fm::Vec3(1.0f, 1.0f, 1.0f);

    fm::MotionBlurResult result = renderer2.applyBlur(1, 1, vel, color);
    CHECK(result.blurred, "blur clamped blurred");
    CHECK_NEAR(result.velocity, 0.5f, 0.01f, "blur clamped velocity");
}

static void test_blur_strength() {
    // High blur strength should sample more spread out.
    fm::MotionBlurConfig cfgLow;
    cfgLow.blurStrength = 0.1f;
    fm::MotionBlurRenderer rendererLow(cfgLow);

    fm::MotionBlurConfig cfgHigh;
    cfgHigh.blurStrength = 1.0f;
    fm::MotionBlurRenderer rendererHigh(cfgHigh);

    fm::VelocityBuffer vel(10, 10);
    vel.setVelocity(5, 5, 0.5f, 0.0f);

    fm::ColorBuffer color(10, 10);
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x)
            color.pixel(x, y).color = fm::Vec3(1.0f, 0.0f, 0.0f);

    auto resultLow = rendererLow.applyBlur(5, 5, vel, color);
    auto resultHigh = rendererHigh.applyBlur(5, 5, vel, color);

    CHECK(resultLow.blurred, "blur strength low blurred");
    CHECK(resultHigh.blurred, "blur strength high blurred");
}

static void test_blur_sample_count() {
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(5, 5);
    vel.setVelocity(2, 2, 0.5f, 0.0f);
    fm::ColorBuffer color(5, 5);
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 5; ++x)
            color.pixel(x, y).color = fm::Vec3(0.5f, 0.5f, 0.5f);

    fm::MotionBlurResult result = renderer.applyBlur(2, 2, vel, color);
    CHECK(result.sampleCount > 1, "blur sample count > 1");
}

// ============================================================================
// Buffer-level blur tests
// ============================================================================

static void test_buffer_blur_uniform() {
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(5, 5);
    fm::ColorBuffer color(5, 5);
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 5; ++x)
            color.pixel(x, y).color = fm::Vec3(0.5f, 0.5f, 0.5f);

    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    // With zero velocity, output should match input.
    CHECK_NEAR(out.pixel(2, 2).color.x, 0.5f, 0.001f, "buffer blur uniform x");
}

static void test_buffer_blur_disabled() {
    fm::MotionBlurConfig cfg;
    cfg.enabled = false;
    fm::MotionBlurRenderer renderer(cfg);

    fm::VelocityBuffer vel(3, 3);
    vel.setVelocity(1, 1, 5.0f, 5.0f);
    fm::ColorBuffer color(3, 3);
    color.pixel(1, 1).color = fm::Vec3(0.7f, 0.3f, 0.5f);

    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    CHECK_NEAR(out.pixel(1, 1).color.x, 0.7f, 0.001f, "buffer blur disabled x");
}

static void test_buffer_blur_size_mismatch() {
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(3, 3);
    fm::ColorBuffer color(5, 5);
    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    // Should not crash; out should be empty or unchanged.
    CHECK(out.width() == 0, "buffer blur size mismatch");
}

static void test_buffer_blur_with_velocity() {
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(5, 5);
    // Add velocity to a region.
    for (int y = 2; y <= 4; ++y)
        for (int x = 2; x <= 4; ++x)
            vel.setVelocity(x, y, 0.3f, 0.0f);

    fm::ColorBuffer color(5, 5);
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 5; ++x)
            color.pixel(x, y).color = fm::Vec3(1.0f, 0.0f, 0.0f);

    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    CHECK(out.width() == 5, "buffer blur with vel width");
    CHECK(out.pixel(3, 3).color.x > 0.0f, "buffer blur with vel color");
}

// ============================================================================
// Velocity fill tests
// ============================================================================

static void test_fill_camera_velocity() {
    fm::MotionBlurRenderer renderer;
    fm::VelocityBuffer vel(5, 5);

    // Depth buffer: all depth = 1.0.
    std::vector<float> depth(25, 1.0f);

    renderer.fillCameraVelocity(vel, depth, 5, 5, 0.5f, 0.0f);

    CHECK_NEAR(vel.pixel(2, 2).vx, 0.5f, 0.01f, "fill camera vel x");
}

static void test_fill_camera_velocity_disabled() {
    fm::MotionBlurConfig cfg;
    cfg.enableCameraBlur = false;
    fm::MotionBlurRenderer renderer(cfg);
    fm::VelocityBuffer vel(5, 5);

    std::vector<float> depth(25, 1.0f);
    renderer.fillCameraVelocity(vel, depth, 5, 5, 0.5f, 0.0f);

    CHECK_NEAR(vel.pixel(2, 2).vx, 0.0f, 0.001f, "fill camera vel disabled");
}

static void test_add_object_velocity() {
    fm::MotionBlurRenderer renderer;
    fm::VelocityBuffer vel(5, 5);

    renderer.addObjectVelocity(vel, fm::Vec3(1.0f, 0.0f, 0.0f),
                                1.0f, 1.0f, 2, 2, 4, 4);

    CHECK_NEAR(vel.pixel(3, 3).vx, 1.0f, 0.01f, "add object vel x");
}

static void test_add_object_velocity_disabled() {
    fm::MotionBlurConfig cfg;
    cfg.enableObjectBlur = false;
    fm::MotionBlurRenderer renderer(cfg);
    fm::VelocityBuffer vel(5, 5);

    renderer.addObjectVelocity(vel, fm::Vec3(1.0f, 0.0f, 0.0f),
                                1.0f, 1.0f, 2, 2, 4, 4);

    CHECK_NEAR(vel.pixel(3, 3).vx, 0.0f, 0.001f, "add object vel disabled");
}

// ============================================================================
// Statistics tests
// ============================================================================

static void test_average_velocity() {
    fm::VelocityBuffer vel(3, 3);
    vel.setVelocity(0, 0, 1.0f, 0.0f);
    vel.setVelocity(1, 0, 2.0f, 0.0f);
    vel.setVelocity(2, 0, 3.0f, 0.0f);

    float avg = fm::MotionBlurRenderer::computeAverageVelocity(vel);
    CHECK_NEAR(avg, 0.667f, 0.01f, "average velocity");
}

static void test_max_velocity() {
    fm::VelocityBuffer vel(3, 3);
    vel.setVelocity(0, 0, 1.0f, 0.0f);
    vel.setVelocity(1, 1, 5.0f, 0.0f);
    vel.setVelocity(2, 2, 3.0f, 0.0f);

    float max = fm::MotionBlurRenderer::findMaxVelocity(vel);
    CHECK_NEAR(max, 5.0f, 0.01f, "max velocity");
}

static void test_average_velocity_empty() {
    fm::VelocityBuffer vel;
    float avg = fm::MotionBlurRenderer::computeAverageVelocity(vel);
    CHECK_NEAR(avg, 0.0f, 0.001f, "average velocity empty");
}

// ============================================================================
// Sample positions tests
// ============================================================================

static void test_sample_positions() {
    fm::MotionBlurRenderer renderer;
    std::vector<fm::Vec2> positions = renderer.generateSamplePositions(
        fm::Vec2(1.0f, 0.0f), 4);
    CHECK(positions.size() == 4, "sample positions count");
}

static void test_sample_positions_zero() {
    fm::MotionBlurRenderer renderer;
    std::vector<fm::Vec2> positions = renderer.generateSamplePositions(
        fm::Vec2(0, 0), 4);
    CHECK(positions.size() == 1, "sample positions zero count");
}

// ============================================================================
// Renderer config tests
// ============================================================================

static void test_renderer_default() {
    fm::MotionBlurRenderer renderer;
    CHECK(renderer.config().sampleCount == 8, "renderer default samples");
    CHECK(renderer.config().enabled, "renderer default enabled");
}

static void test_renderer_set_config() {
    fm::MotionBlurRenderer renderer;
    fm::MotionBlurConfig cfg;
    cfg.sampleCount = 12;
    cfg.blurStrength = 0.7f;
    renderer.setConfig(cfg);
    CHECK(renderer.config().sampleCount == 12, "renderer set samples");
    CHECK_NEAR(renderer.config().blurStrength, 0.7f, 0.001f, "renderer set blurStrength");
}

// ============================================================================
// Integrated pipeline test
// ============================================================================

static void test_full_pipeline() {
    fm::MotionBlurRenderer renderer;

    // Create a 10x10 buffer.
    fm::VelocityBuffer vel(10, 10);
    fm::ColorBuffer color(10, 10);

    // Fill color buffer with a gradient.
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            color.pixel(x, y).color = fm::Vec3(
                static_cast<float>(x) / 9.0f,
                static_cast<float>(y) / 9.0f,
                0.5f);
        }
    }

    // Fill velocity buffer with camera motion.
    std::vector<float> depth(100, 1.0f);
    renderer.fillCameraVelocity(vel, depth, 10, 10, 0.3f, 0.1f);

    // Apply motion blur.
    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    CHECK(out.width() == 10, "full pipeline width");
    CHECK(out.height() == 10, "full pipeline height");

    // The output should be valid (non-NaN, non-negative).
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            const auto& c = out.pixel(x, y).color;
            CHECK(c.x >= 0.0f && c.x <= 1.0f, "full pipeline color x valid");
        }
    }
}

static void test_full_pipeline_object_motion() {
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(10, 10);
    fm::ColorBuffer color(10, 10);

    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x)
            color.pixel(x, y).color = fm::Vec3(0.8f, 0.3f, 0.1f);

    // Add object velocity to a region.
    renderer.addObjectVelocity(vel, fm::Vec3(0.5f, 0.0f, 0.0f),
                                1.0f, 1.0f, 3, 3, 7, 7);

    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    CHECK(out.width() == 10, "object motion pipeline width");
}

static void test_full_pipeline_disabled() {
    fm::MotionBlurConfig cfg;
    cfg.enabled = false;
    fm::MotionBlurRenderer renderer(cfg);

    fm::VelocityBuffer vel(5, 5);
    vel.setVelocity(2, 2, 5.0f, 5.0f);
    fm::ColorBuffer color(5, 5);
    color.pixel(2, 2).color = fm::Vec3(0.4f, 0.6f, 0.2f);

    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    CHECK_NEAR(out.pixel(2, 2).color.x, 0.4f, 0.001f, "disabled pipeline x");
    CHECK_NEAR(out.pixel(2, 2).color.y, 0.6f, 0.001f, "disabled pipeline y");
}

static void test_blur_directional_consistency() {
    // Blur should spread along the velocity direction.
    fm::MotionBlurRenderer renderer;

    fm::VelocityBuffer vel(10, 10);
    vel.setVelocity(5, 5, 0.5f, 0.0f);  // horizontal motion

    fm::ColorBuffer color(10, 10);
    // Vertical stripe pattern.
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            color.pixel(x, y).color = fm::Vec3(
                (x % 2 == 0) ? 1.0f : 0.0f, 0.0f, 0.0f);
        }
    }

    fm::ColorBuffer out;
    renderer.applyBlurToBuffer(vel, color, out);

    // The blurred pixel should be between 0 and 1 (averaged).
    float val = out.pixel(5, 5).color.x;
    CHECK(val > 0.0f && val < 1.0f, "blur directional consistency");
}

static void test_velocity_accumulation() {
    // Camera + object velocity should accumulate.
    fm::MotionBlurRenderer renderer;
    fm::VelocityBuffer vel(5, 5);

    std::vector<float> depth(25, 1.0f);
    renderer.fillCameraVelocity(vel, depth, 5, 5, 0.2f, 0.0f);

    // Add object velocity.
    renderer.addObjectVelocity(vel, fm::Vec3(0.3f, 0.0f, 0.0f),
                                1.0f, 1.0f, 0, 0, 4, 4);

    // Both should contribute.
    CHECK_NEAR(vel.pixel(2, 2).vx, 0.5f, 0.02f, "velocity accumulation");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Motion Blur Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();

    // VelocityBuffer
    std::printf("-- VelocityBuffer --\n");
    test_velocity_buffer_creation();
    test_velocity_buffer_resize();
    test_velocity_buffer_set_get();
    test_velocity_buffer_add();
    test_velocity_buffer_magnitude();
    test_velocity_buffer_direction();
    test_velocity_buffer_zero_direction();
    test_velocity_buffer_clear();
    test_velocity_buffer_out_of_bounds();

    // ColorBuffer
    std::printf("-- ColorBuffer --\n");
    test_color_buffer_creation();
    test_color_buffer_set_get();
    test_color_buffer_sample();
    test_color_buffer_sample_bilinear();
    test_color_buffer_sample_out_of_bounds();

    // Sample generation
    std::printf("-- Sample Generation --\n");
    test_samples_zero_velocity();
    test_samples_linear_count();
    test_samples_gaussian_count();
    test_samples_weights_sum();
    test_samples_direction();
    test_samples_gaussian_center_weight();

    // Velocity computation
    std::printf("-- Velocity Computation --\n");
    test_camera_velocity();
    test_camera_velocity_depth();
    test_camera_velocity_zero_depth();
    test_object_velocity();
    test_object_velocity_depth();

    // Blur application
    std::printf("-- Blur Application --\n");
    test_blur_disabled();
    test_blur_zero_velocity();
    test_blur_with_velocity();
    test_blur_velocity_clamped();
    test_blur_strength();
    test_blur_sample_count();

    // Buffer-level blur
    std::printf("-- Buffer Blur --\n");
    test_buffer_blur_uniform();
    test_buffer_blur_disabled();
    test_buffer_blur_size_mismatch();
    test_buffer_blur_with_velocity();

    // Velocity fill
    std::printf("-- Velocity Fill --\n");
    test_fill_camera_velocity();
    test_fill_camera_velocity_disabled();
    test_add_object_velocity();
    test_add_object_velocity_disabled();

    // Statistics
    std::printf("-- Statistics --\n");
    test_average_velocity();
    test_max_velocity();
    test_average_velocity_empty();

    // Sample positions
    std::printf("-- Sample Positions --\n");
    test_sample_positions();
    test_sample_positions_zero();

    // Renderer config
    std::printf("-- Renderer Config --\n");
    test_renderer_default();
    test_renderer_set_config();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_full_pipeline_object_motion();
    test_full_pipeline_disabled();
    test_blur_directional_consistency();
    test_velocity_accumulation();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
