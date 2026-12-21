// ============================================================================
// FM Engine — Tests: DLSS/FSR Upscaling System (Step 31jj)
// ============================================================================

#include "../engine/rendering/Upscaling.h"
#include <iostream>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { \
        ++g_failed; \
        std::cerr << "  [FAIL] " << __FILE__ << ":" << __LINE__ \
                  << ": " #cond << "\n"; \
    } \
} while(0)

static void resetMgr() {
    fm::UpscaleManager::instance().reset();
}

// ============================================================================
// Test: upscaler type names
// ============================================================================

static void test_upscaler_types() {
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::None)) == "None");
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::Bilinear)) == "Bilinear");
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::Bicubic)) == "Bicubic");
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::Lanczos)) == "Lanczos");
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::FSR1)) == "FSR1");
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::FSR2)) == "FSR2");
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::DLSS)) == "DLSS");
    CHECK(std::string(fm::upscalerTypeName(fm::UpscalerType::DLSS_DLR)) == "DLSS_DLR");
}

// ============================================================================
// Test: temporal and AI detection
// ============================================================================

static void test_upscaler_capabilities() {
    CHECK(!fm::upscalerUsesTemporal(fm::UpscalerType::None));
    CHECK(!fm::upscalerUsesTemporal(fm::UpscalerType::Bilinear));
    CHECK(!fm::upscalerUsesTemporal(fm::UpscalerType::FSR1));
    CHECK(fm::upscalerUsesTemporal(fm::UpscalerType::FSR2));
    CHECK(fm::upscalerUsesTemporal(fm::UpscalerType::DLSS));
    CHECK(fm::upscalerUsesTemporal(fm::UpscalerType::DLSS_DLR));

    CHECK(!fm::upscalerUsesAI(fm::UpscalerType::FSR1));
    CHECK(!fm::upscalerUsesAI(fm::UpscalerType::FSR2));
    CHECK(fm::upscalerUsesAI(fm::UpscalerType::DLSS));
    CHECK(fm::upscalerUsesAI(fm::UpscalerType::DLSS_DLR));
}

// ============================================================================
// Test: quality presets
// ============================================================================

static void test_quality_presets() {
    CHECK(fm::upscaleQualityRatio(fm::UpscaleQuality::UltraQuality) == 1.0f);
    CHECK(fm::upscaleQualityRatio(fm::UpscaleQuality::Quality) == 1.5f);
    CHECK(fm::upscaleQualityRatio(fm::UpscaleQuality::Balanced) == 2.0f);
    CHECK(fm::upscaleQualityRatio(fm::UpscaleQuality::Performance) == 3.0f);
    CHECK(fm::upscaleQualityRatio(fm::UpscaleQuality::UltraPerformance) == 4.0f);

    CHECK(std::string(fm::upscaleQualityName(fm::UpscaleQuality::UltraQuality)) == "UltraQuality");
    CHECK(std::string(fm::upscaleQualityName(fm::UpscaleQuality::Performance)) == "Performance");
}

// ============================================================================
// Test: render resolution computation
// ============================================================================

static void test_render_resolution() {
    fm::UpscaleConfig cfg(fm::UpscalerType::FSR2,
                         fm::UpscaleQuality::Balanced);
    cfg.outputWidth = 1920;
    cfg.outputHeight = 1080;
    cfg.computeRenderResolution();

    // 1920/2 = 960, 1080/2 = 540.
    CHECK(cfg.renderWidth == 960);
    CHECK(cfg.renderHeight == 540);
    CHECK(cfg.actualRatio() == 2.0f);
}

static void test_render_resolution_performance() {
    fm::UpscaleConfig cfg(fm::UpscalerType::DLSS,
                         fm::UpscaleQuality::Performance);
    cfg.outputWidth = 1920;
    cfg.outputHeight = 1080;
    cfg.computeRenderResolution();

    // 1920/3 = 640, 1080/3 = 360.
    CHECK(cfg.renderWidth == 640);
    CHECK(cfg.renderHeight == 360);
}

static void test_render_resolution_ultra() {
    fm::UpscaleConfig cfg(fm::UpscalerType::DLSS,
                         fm::UpscaleQuality::UltraQuality);
    cfg.outputWidth = 1920;
    cfg.outputHeight = 1080;
    cfg.computeRenderResolution();

    // Ratio 1.0 = render at full resolution.
    CHECK(cfg.renderWidth == 1920);
    CHECK(cfg.renderHeight == 1080);
    CHECK(cfg.actualRatio() == 1.0f);
}

static void test_render_resolution_min_clamp() {
    fm::UpscaleConfig cfg(fm::UpscalerType::DLSS,
                         fm::UpscaleQuality::UltraPerformance);
    cfg.outputWidth = 400;
    cfg.outputHeight = 300;
    cfg.computeRenderResolution();

    // 400/4 = 100, 300/4 = 75. Clamped to 320x180.
    CHECK(cfg.renderWidth == 320);
    CHECK(cfg.renderHeight == 180);
}

// ============================================================================
// Test: jitter pattern — Halton
// ============================================================================

static void test_halton_jitter() {
    fm::JitterPattern pattern;
    pattern.generateHalton(8, 1.0f);

    CHECK(pattern.size() == 8);
    CHECK(pattern.frameCount == 8);

    // Offsets should be within [-1, 1].
    for (const auto& offset : pattern.offsets) {
        CHECK(offset.x >= -1.0f && offset.x <= 1.0f);
        CHECK(offset.y >= -1.0f && offset.y <= 1.0f);
    }

    // getOffset wraps around.
    auto offset = pattern.getOffset(0);
    CHECK(offset.x >= -1.0f && offset.x <= 1.0f);

    auto offset8 = pattern.getOffset(8);  // wraps to index 0
    CHECK(offset8.x == offset.x);
    CHECK(offset8.y == offset.y);

    // Magnitude scaling.
    fm::JitterPattern scaled;
    scaled.generateHalton(4, 0.5f);
    for (const auto& offset : scaled.offsets) {
        CHECK(offset.x >= -0.5f && offset.x <= 0.5f);
        CHECK(offset.y >= -0.5f && offset.y <= 0.5f);
    }
}

// ============================================================================
// Test: jitter pattern — Poisson
// ============================================================================

static void test_poisson_jitter() {
    fm::JitterPattern pattern;
    pattern.generatePoisson(16, 16, 1.0f);

    CHECK(pattern.size() == 16);

    for (const auto& offset : pattern.offsets) {
        CHECK(offset.x >= -1.0f && offset.x <= 1.0f);
        CHECK(offset.y >= -1.0f && offset.y <= 1.0f);
    }
}

// ============================================================================
// Test: motion vectors
// ============================================================================

static void test_motion_vectors() {
    fm::MotionVector stationary;
    CHECK(stationary.isStationary());

    fm::MotionVector mv(fm::Vec2(0.5f, 0.3f), 0.583f);
    CHECK(!mv.isStationary());
    CHECK(mv.direction.x == 0.5f);
    CHECK(mv.direction.y == 0.3f);
    CHECK(mv.length > 0.0f);

    auto scaled = mv.scaled(2.0f);
    CHECK(scaled.direction.x == 1.0f);
    CHECK(scaled.length == mv.length * 2.0f);
}

// ============================================================================
// Test: upscale manager config
// ============================================================================

static void test_manager_config() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    CHECK(!mgr.isEnabled());
    CHECK(!mgr.isTemporal());
    CHECK(!mgr.isAI());

    fm::UpscaleConfig cfg(fm::UpscalerType::DLSS, fm::UpscaleQuality::Balanced);
    cfg.outputWidth = 1920;
    cfg.outputHeight = 1080;
    mgr.setConfig(cfg);

    CHECK(mgr.isEnabled());
    CHECK(mgr.isTemporal());
    CHECK(mgr.isAI());
    CHECK(mgr.upscalerType() == fm::UpscalerType::DLSS);
    CHECK(mgr.quality() == fm::UpscaleQuality::Balanced);
    CHECK(mgr.outputWidth() == 1920);
    CHECK(mgr.renderWidth() == 960);
    CHECK(mgr.renderHeight() == 540);
    CHECK(mgr.upscaleRatio() == 2.0f);
}

// ============================================================================
// Test: manager set upscaler type
// ============================================================================

static void test_manager_set_type() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::FSR1);
    CHECK(mgr.upscalerType() == fm::UpscalerType::FSR1);
    CHECK(mgr.isEnabled());
    CHECK(!mgr.isTemporal());
    CHECK(!mgr.isAI());

    mgr.setUpscalerType(fm::UpscalerType::FSR2);
    CHECK(mgr.isTemporal());
    CHECK(!mgr.isAI());

    mgr.setUpscalerType(fm::UpscalerType::Bilinear);
    CHECK(!mgr.isTemporal());

    mgr.setUpscalerType(fm::UpscalerType::None);
    CHECK(!mgr.isEnabled());
}

// ============================================================================
// Test: manager set quality
// ============================================================================

static void test_manager_set_quality() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::DLSS);
    mgr.setOutputResolution(1920, 1080);

    mgr.setQuality(fm::UpscaleQuality::Performance);
    CHECK(mgr.quality() == fm::UpscaleQuality::Performance);
    CHECK(mgr.renderWidth() == 640);
    CHECK(mgr.renderHeight() == 360);
    CHECK(mgr.upscaleRatio() == 3.0f);

    mgr.setQuality(fm::UpscaleQuality::UltraQuality);
    CHECK(mgr.renderWidth() == 1920);
    CHECK(mgr.renderHeight() == 1080);
    CHECK(mgr.upscaleRatio() == 1.0f);
}

// ============================================================================
// Test: manager set output resolution
// ============================================================================

static void test_manager_set_resolution() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::FSR2);
    mgr.setQuality(fm::UpscaleQuality::Balanced);
    mgr.setOutputResolution(3840, 2160);

    CHECK(mgr.outputWidth() == 3840);
    CHECK(mgr.outputHeight() == 2160);
    CHECK(mgr.renderWidth() == 1920);
    CHECK(mgr.renderHeight() == 1080);
}

// ============================================================================
// Test: jitter generation in manager
// ============================================================================

static void test_manager_jitter() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::DLSS);
    mgr.generateHaltonJitter(8, 1.0f);

    CHECK(mgr.jitterPattern().size() == 8);

    // The jitter offset should change each frame.
    auto plan1 = mgr.nextFrame();
    auto offset1 = plan1.jitterOffset;

    auto plan2 = mgr.nextFrame();
    auto offset2 = plan2.jitterOffset;

    CHECK(offset1.x >= -1.0f && offset1.x <= 1.0f);
    CHECK(offset2.x >= -1.0f && offset2.x <= 1.0f);
}

// ============================================================================
// Test: nextFrame plan
// ============================================================================

static void test_next_frame_plan() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    fm::UpscaleConfig cfg(fm::UpscalerType::FSR2, fm::UpscaleQuality::Balanced);
    cfg.outputWidth = 1920;
    cfg.outputHeight = 1080;
    cfg.enableJitter = true;
    mgr.setConfig(cfg);
    mgr.generateHaltonJitter(4, 1.0f);

    auto plan = mgr.nextFrame();

    CHECK(plan.isUpscaled);
    CHECK(plan.renderWidth == 960);
    CHECK(plan.renderHeight == 540);
    CHECK(plan.outputWidth == 1920);
    CHECK(plan.outputHeight == 1080);
    CHECK(plan.type == fm::UpscalerType::FSR2);
    CHECK(plan.quality == fm::UpscaleQuality::Balanced);
    CHECK(plan.ratio == 2.0f);
    CHECK(plan.needMotionVectors);
    CHECK(plan.needTemporalHistory);
    CHECK(mgr.frameIndex() == 1);
}

// ============================================================================
// Test: nextFrame with no upscaling
// ============================================================================

static void test_next_frame_no_upscale() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    auto plan = mgr.nextFrame();

    CHECK(!plan.isUpscaled);
    CHECK(plan.ratio == 1.0f);
    CHECK(plan.type == fm::UpscalerType::None);
    CHECK(!plan.needMotionVectors);
    CHECK(!plan.needTemporalHistory);
}

// ============================================================================
// Test: motion vectors in manager
// ============================================================================

static void test_manager_motion_vectors() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::DLSS);

    std::vector<fm::MotionVector> vectors;
    vectors.emplace_back(fm::Vec2(0.5f, 0.0f), 0.5f);
    vectors.emplace_back(fm::Vec2(0.0f, 0.5f), 0.5f);
    vectors.emplace_back(fm::Vec2(0.0f, 0.0f), 0.0f);
    mgr.setMotionVectors(vectors);

    CHECK(mgr.motionVectors().size() == 3);

    float avg = mgr.averageMotionMagnitude();
    CHECK(avg > 0.0f);
    CHECK(avg < 0.5f);  // average of 0.5, 0.5, 0.0 = 0.333

    // No motion vectors.
    mgr.setMotionVectors({});
    CHECK(mgr.averageMotionMagnitude() == 0.0f);
}

// ============================================================================
// Test: temporal history
// ============================================================================

static void test_temporal_history() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::DLSS);
    fm::UpscaleConfig cfg = mgr.config();
    cfg.historyLength = 4;
    mgr.setConfig(cfg);

    // Push several frames.
    for (int i = 0; i < 6; ++i) {
        mgr.nextFrame();
        mgr.pushHistory(mgr.currentFrameState());
    }

    CHECK(mgr.history().size() == 4);  // limited to historyLength
    CHECK(mgr.latestHistory().frameIndex == 6);

    // Clear history.
    mgr.clearHistory();
    CHECK(mgr.history().empty());
}

// ============================================================================
// Test: stats
// ============================================================================

static void test_stats() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::DLSS);
    mgr.setQuality(fm::UpscaleQuality::Balanced);
    mgr.setOutputResolution(1920, 1080);
    mgr.generateHaltonJitter(4, 1.0f);
    mgr.nextFrame();

    std::string s = mgr.stats();
    CHECK(s.find("Upscale Manager Stats") != std::string::npos);
    CHECK(s.find("DLSS") != std::string::npos);
    CHECK(s.find("1920") != std::string::npos);
    CHECK(s.find("960") != std::string::npos);
}

// ============================================================================
// Test: reset
// ============================================================================

static void test_reset() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::DLSS);
    mgr.setOutputResolution(1920, 1080);
    mgr.generateHaltonJitter(4, 1.0f);
    mgr.nextFrame();
    mgr.nextFrame();

    CHECK(mgr.isEnabled());
    CHECK(mgr.frameIndex() == 2);

    mgr.reset();

    CHECK(!mgr.isEnabled());
    CHECK(mgr.frameIndex() == 0);
    CHECK(mgr.jitterPattern().size() == 0);
}

// ============================================================================
// Test: full pipeline
// ============================================================================

static void test_full_pipeline() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    // Setup: DLSS at Balanced quality, 1080p output.
    fm::UpscaleConfig cfg(fm::UpscalerType::DLSS, fm::UpscaleQuality::Balanced);
    cfg.outputWidth = 1920;
    cfg.outputHeight = 1080;
    cfg.enableJitter = true;
    cfg.historyLength = 8;
    mgr.setConfig(cfg);

    CHECK(mgr.isEnabled());
    CHECK(mgr.isTemporal());
    CHECK(mgr.isAI());
    CHECK(mgr.renderWidth() == 960);
    CHECK(mgr.renderHeight() == 540);

    // Generate jitter.
    mgr.generateHaltonJitter(8, 1.0f);
    CHECK(mgr.jitterPattern().size() == 8);

    // Process several frames.
    std::vector<fm::UpscalePlan> plans;
    for (int i = 0; i < 5; ++i) {
        // Simulate motion vectors.
        std::vector<fm::MotionVector> vectors;
        for (int j = 0; j < 100; ++j) {
            vectors.emplace_back(fm::Vec2(0.1f, 0.05f), 0.112f);
        }
        mgr.setMotionVectors(vectors);

        auto plan = mgr.nextFrame();
        plans.push_back(plan);
        mgr.pushHistory(mgr.currentFrameState());
    }

    // Verify plans.
    CHECK(plans.size() == 5);
    for (const auto& plan : plans) {
        CHECK(plan.isUpscaled);
        CHECK(plan.renderWidth == 960);
        CHECK(plan.renderHeight == 540);
        CHECK(plan.needMotionVectors);
        CHECK(plan.needTemporalHistory);
    }

    // Jitter offsets should vary across frames.
    bool anyDifferent = false;
    for (std::size_t i = 1; i < plans.size(); ++i) {
        if (plans[i].jitterOffset.x != plans[0].jitterOffset.x ||
            plans[i].jitterOffset.y != plans[0].jitterOffset.y) {
            anyDifferent = true;
            break;
        }
    }
    CHECK(anyDifferent);

    // History should be limited.
    CHECK(mgr.history().size() <= 8);
    CHECK(mgr.history().size() == 5);

    // Stats.
    std::string s = mgr.stats();
    CHECK(s.find("DLSS") != std::string::npos);
    CHECK(s.find("Frame:") != std::string::npos);

    // Switch to FSR1 (non-temporal).
    mgr.setUpscalerType(fm::UpscalerType::FSR1);
    auto plan = mgr.nextFrame();
    CHECK(plan.type == fm::UpscalerType::FSR1);
    CHECK(!plan.needMotionVectors);
    CHECK(!plan.needTemporalHistory);

    // Switch to None.
    mgr.setUpscalerType(fm::UpscalerType::None);
    plan = mgr.nextFrame();
    CHECK(!plan.isUpscaled);
    CHECK(plan.ratio == 1.0f);
}

// ============================================================================
// Test: thread safety
// ============================================================================

#include <thread>

static void test_thread_safety() {
    resetMgr();
    auto& mgr = fm::UpscaleManager::instance();

    mgr.setUpscalerType(fm::UpscalerType::DLSS);
    mgr.setOutputResolution(1920, 1080);
    mgr.generateHaltonJitter(8, 1.0f);

    std::vector<std::thread> threads;
    constexpr int kNumThreads = 8;

    for (int t = 0; t < kNumThreads; ++t) {
        threads.emplace_back([&mgr]() {
            for (int i = 0; i < 50; ++i) {
                mgr.nextFrame();
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // The manager should still be in a valid state.
    CHECK(mgr.isEnabled());
    CHECK(mgr.frameIndex() > 0);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    test_upscaler_types();
    test_upscaler_capabilities();
    test_quality_presets();
    test_render_resolution();
    test_render_resolution_performance();
    test_render_resolution_ultra();
    test_render_resolution_min_clamp();
    test_halton_jitter();
    test_poisson_jitter();
    test_motion_vectors();
    test_manager_config();
    test_manager_set_type();
    test_manager_set_quality();
    test_manager_set_resolution();
    test_manager_jitter();
    test_next_frame_plan();
    test_next_frame_no_upscale();
    test_manager_motion_vectors();
    test_temporal_history();
    test_stats();
    test_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
