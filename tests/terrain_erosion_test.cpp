// ============================================================================
// FM Engine — Terrain Erosion System Tests (Step 29b)
// ----------------------------------------------------------------------------
// Tests for the terrain erosion system: config, heightmap, gradient,
// slope, statistics, thermal erosion, hydraulic erosion, combined
// erosion, and full pipeline.
// ============================================================================

#include "rendering/TerrainErosion.h"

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
    fm::ErosionConfig cfg;
    CHECK(cfg.type == fm::ErosionType::Combined, "config default type");
    CHECK(cfg.iterations == 10, "config default iterations");
    CHECK(cfg.thermalIterations == 5, "config default thermal iters");
    CHECK(cfg.hydraulicIterations == 5, "config default hydraulic iters");
    CHECK(cfg.particleCount == 100, "config default particle count");
    CHECK(cfg.enableThermal, "config default thermal enabled");
    CHECK(cfg.enableHydraulic, "config default hydraulic enabled");
}

static void test_config_set() {
    fm::ErosionConfig cfg;
    cfg.type = fm::ErosionType::Thermal;
    cfg.iterations = 20;
    cfg.particleCount = 200;
    cfg.enableHydraulic = false;

    CHECK(cfg.type == fm::ErosionType::Thermal, "config set type");
    CHECK(cfg.iterations == 20, "config set iterations");
    CHECK(cfg.particleCount == 200, "config set particle count");
    CHECK(!cfg.enableHydraulic, "config set hydraulic disabled");
}

// ============================================================================
// HeightMap tests
// ============================================================================

static void test_heightmap_creation() {
    fm::ErosionHeightMap map(10, 10);
    CHECK(map.width() == 10, "heightmap width");
    CHECK(map.height() == 10, "heightmap height");
    CHECK(map.size() == 100, "heightmap size");
}

static void test_heightmap_resize() {
    fm::ErosionHeightMap map(5, 5);
    map.resize(8, 8);
    CHECK(map.width() == 8, "heightmap resize width");
    CHECK(map.height() == 8, "heightmap resize height");
}

static void test_heightmap_set_get() {
    fm::ErosionHeightMap map(5, 5);
    map.setHeight(2, 3, 0.7f);
    CHECK_NEAR(map.height(2, 3), 0.7f, 0.001f, "heightmap set get");
}

static void test_heightmap_clamped() {
    fm::ErosionHeightMap map(5, 5);
    map.setHeight(0, 0, 0.3f);
    CHECK_NEAR(map.getHeightClamped(0, 0), 0.3f, 0.001f, "heightmap clamped corner");
    // Out of bounds should clamp.
    CHECK_NEAR(map.getHeightClamped(-1, 0), 0.3f, 0.001f, "heightmap clamped oob");
    CHECK_NEAR(map.getHeightClamped(10, 10), map.height(4, 4), 0.001f, "heightmap clamped far");
}

static void test_heightmap_gradient() {
    fm::ErosionHeightMap map(5, 5);
    // Set up a simple slope: height increases with x.
    for (int x = 0; x < 5; ++x) {
        for (int y = 0; y < 5; ++y) {
            map.setHeight(x, y, static_cast<float>(x) * 0.1f);
        }
    }
    fm::Vec2 g = map.gradient(2, 2);
    CHECK_NEAR(g.x, 0.1f, 0.001f, "heightmap gradient x");
    CHECK_NEAR(g.y, 0.0f, 0.001f, "heightmap gradient y");
}

static void test_heightmap_slope() {
    fm::ErosionHeightMap map(5, 5);
    for (int x = 0; x < 5; ++x) {
        for (int y = 0; y < 5; ++y) {
            map.setHeight(x, y, static_cast<float>(x) * 0.1f);
        }
    }
    CHECK_NEAR(map.slope(2, 2), 0.1f, 0.001f, "heightmap slope");
}

static void test_heightmap_slope_flat() {
    fm::ErosionHeightMap map(5, 5);
    for (int x = 0; x < 5; ++x) {
        for (int y = 0; y < 5; ++y) {
            map.setHeight(x, y, 0.5f);
        }
    }
    CHECK_NEAR(map.slope(2, 2), 0.0f, 0.001f, "heightmap slope flat");
}

static void test_heightmap_min_max_avg() {
    fm::ErosionHeightMap map(3, 3);
    map.setHeight(0, 0, 0.1f);
    map.setHeight(1, 1, 0.9f);
    map.setHeight(2, 2, 0.5f);

    CHECK_NEAR(map.minHeight(), 0.1f, 0.001f, "heightmap min");
    CHECK_NEAR(map.maxHeight(), 0.9f, 0.001f, "heightmap max");
    CHECK_NEAR(map.avgHeight(), 0.5f, 0.01f, "heightmap avg");
}

static void test_heightmap_avg_slope() {
    fm::ErosionHeightMap map(5, 5);
    // Flat terrain.
    for (int x = 0; x < 5; ++x)
        for (int y = 0; y < 5; ++y)
            map.setHeight(x, y, 0.5f);
    CHECK_NEAR(map.avgSlope(), 0.0f, 0.001f, "heightmap avg slope flat");
}

static void test_heightmap_copy() {
    fm::ErosionHeightMap map(5, 5);
    map.setHeight(2, 2, 0.7f);
    fm::ErosionHeightMap copy = map.copy();
    CHECK_NEAR(copy.height(2, 2), 0.7f, 0.001f, "heightmap copy");
    CHECK(copy.width() == 5, "heightmap copy width");
}

static void test_heightmap_get_heights() {
    fm::ErosionHeightMap map(3, 3);
    map.setHeight(0, 0, 0.5f);
    const auto& heights = map.getHeights();
    CHECK(heights.size() == 9, "heightmap get heights size");
    CHECK_NEAR(heights[0], 0.5f, 0.001f, "heightmap get heights value");
}

// ============================================================================
// Stats tests
// ============================================================================

static void test_stats_defaults() {
    fm::ErosionStats stats;
    CHECK(stats.iterations == 0, "stats default iterations");
    CHECK(stats.thermalPasses == 0, "stats default thermal");
    CHECK(stats.hydraulicPasses == 0, "stats default hydraulic");
    CHECK_NEAR(stats.totalSedimentMoved, 0.0f, 0.001f, "stats default sediment");
}

// ============================================================================
// Thermal erosion tests
// ============================================================================

static void test_thermal_disabled() {
    fm::ErosionConfig cfg;
    cfg.enableThermal = false;
    fm::ThermalEroder eroder(cfg);

    fm::ErosionHeightMap map(5, 5);
    float change = eroder.erode(map);
    CHECK_NEAR(change, 0.0f, 0.001f, "thermal disabled no change");
}

static void test_thermal_flat() {
    fm::ThermalEroder eroder;
    fm::ErosionHeightMap map(5, 5);
    // Flat terrain — no erosion.
    for (int x = 0; x < 5; ++x)
        for (int y = 0; y < 5; ++y)
            map.setHeight(x, y, 0.5f);

    float change = eroder.erode(map);
    CHECK_NEAR(change, 0.0f, 0.001f, "thermal flat no change");
}

static void test_thermal_reduces_slope() {
    fm::ErosionConfig cfg;
    cfg.enableHydraulic = false;
    cfg.thermalErosionRate = 0.5f;
    cfg.thermalInertia = 1.0f;
    cfg.thermalRadius = 2.0f;
    cfg.thermalMinSlope = 0.0f;
    cfg.thermalMaxSlope = 1.0f;
    fm::ThermalEroder eroder(cfg);

    fm::ErosionHeightMap map(7, 7);
    // Create a steep peak in the center.
    for (int x = 0; x < 7; ++x) {
        for (int y = 0; y < 7; ++y) {
            float dx = x - 3.0f;
            float dy = y - 3.0f;
            float dist = std::sqrt(dx * dx + dy * dy);
            map.setHeight(x, y, std::max(0.0f, 1.0f - dist * 0.3f));
        }
    }

    float slopeBefore = map.avgSlope();
    float change = eroder.erode(map);
    float slopeAfter = map.avgSlope();

    CHECK(change > 0.0f, "thermal reduces slope change > 0");
    CHECK(slopeAfter < slopeBefore, "thermal reduces slope");
}

static void test_thermal_config_set() {
    fm::ThermalEroder eroder;
    fm::ErosionConfig cfg;
    cfg.thermalErosionRate = 0.3f;
    cfg.thermalInertia = 0.5f;
    eroder.setConfig(cfg);
    CHECK_NEAR(eroder.config().thermalErosionRate, 0.3f, 0.001f, "thermal config set rate");
    CHECK_NEAR(eroder.config().thermalInertia, 0.5f, 0.001f, "thermal config set inertia");
}

// ============================================================================
// Hydraulic erosion tests
// ============================================================================

static void test_hydraulic_disabled() {
    fm::ErosionConfig cfg;
    cfg.enableHydraulic = false;
    fm::HydraulicEroder eroder(cfg);

    fm::ErosionHeightMap map(5, 5);
    float sediment = eroder.erode(map);
    CHECK_NEAR(sediment, 0.0f, 0.001f, "hydraulic disabled no sediment");
}

static void test_hydraulic_flat() {
    fm::HydraulicEroder eroder;
    fm::ErosionHeightMap map(5, 5);
    // Flat terrain — no water flow.
    for (int x = 0; x < 5; ++x)
        for (int y = 0; y < 5; ++y)
            map.setHeight(x, y, 0.5f);

    float sediment = eroder.erode(map);
    CHECK_NEAR(sediment, 0.0f, 0.01f, "hydraulic flat no sediment");
}

static void test_hydraulic_creates_channels() {
    fm::ErosionConfig cfg;
    cfg.particleCount = 50;
    cfg.enableThermal = false;
    cfg.minSlope = 0.0f;
    cfg.erosionRate = 0.5f;
    cfg.depositionRate = 0.3f;
    fm::HydraulicEroder eroder(cfg);

    fm::ErosionHeightMap map(16, 16);
    // Create a sloped terrain.
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            map.setHeight(x, y, 1.0f - static_cast<float>(x) / 15.0f * 0.8f);
        }
    }

    float sediment = eroder.erode(map);
    CHECK(sediment >= 0.0f, "hydraulic channels valid");
}

static void test_hydraulic_config_set() {
    fm::HydraulicEroder eroder;
    fm::ErosionConfig cfg;
    cfg.particleCount = 200;
    cfg.erosionRate = 0.5f;
    eroder.setConfig(cfg);
    CHECK(eroder.config().particleCount == 200, "hydraulic config set count");
    CHECK_NEAR(eroder.config().erosionRate, 0.5f, 0.001f, "hydraulic config set rate");
}

// ============================================================================
// Combined erosion tests
// ============================================================================

static void test_combined_disabled() {
    fm::ErosionConfig cfg;
    cfg.enableThermal = false;
    cfg.enableHydraulic = false;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(5, 5);
    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations > 0, "combined disabled iterations");
    CHECK(stats.thermalPasses == 0, "combined disabled thermal");
    CHECK(stats.hydraulicPasses == 0, "combined disabled hydraulic");
}

static void test_combined_thermal_only() {
    fm::ErosionConfig cfg;
    cfg.enableThermal = true;
    cfg.enableHydraulic = false;
    cfg.iterations = 3;
    cfg.thermalIterations = 2;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(7, 7);
    // Peak in the center.
    for (int x = 0; x < 7; ++x) {
        for (int y = 0; y < 7; ++y) {
            float dx = x - 3.0f;
            float dy = y - 3.0f;
            float dist = std::sqrt(dx * dx + dy * dy);
            map.setHeight(x, y, std::max(0.0f, 1.0f - dist * 0.3f));
        }
    }

    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations == 3, "combined thermal iterations");
    CHECK(stats.thermalPasses == 6, "combined thermal passes");
    CHECK(stats.hydraulicPasses == 0, "combined thermal no hydraulic");
}

static void test_combined_hydraulic_only() {
    fm::ErosionConfig cfg;
    cfg.enableThermal = false;
    cfg.enableHydraulic = true;
    cfg.iterations = 2;
    cfg.hydraulicIterations = 3;
    cfg.particleCount = 20;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(10, 10);
    for (int x = 0; x < 10; ++x)
        for (int y = 0; y < 10; ++y)
            map.setHeight(x, y, 1.0f - static_cast<float>(x) / 9.0f * 0.5f);

    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations == 2, "combined hydraulic iterations");
    CHECK(stats.hydraulicPasses == 6, "combined hydraulic passes");
    CHECK(stats.thermalPasses == 0, "combined hydraulic no thermal");
    CHECK(stats.particlesSimulated > 0, "combined hydraulic particles");
}

static void test_combined_both() {
    fm::ErosionConfig cfg;
    cfg.enableThermal = true;
    cfg.enableHydraulic = true;
    cfg.iterations = 2;
    cfg.thermalIterations = 2;
    cfg.hydraulicIterations = 2;
    cfg.particleCount = 20;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(10, 10);
    for (int x = 0; x < 10; ++x) {
        for (int y = 0; y < 10; ++y) {
            float dx = x - 5.0f;
            float dy = y - 5.0f;
            float dist = std::sqrt(dx * dx + dy * dy);
            map.setHeight(x, y, std::max(0.0f, 1.0f - dist * 0.15f));
        }
    }

    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations == 2, "combined both iterations");
    CHECK(stats.thermalPasses == 4, "combined both thermal");
    CHECK(stats.hydraulicPasses == 4, "combined both hydraulic");
    CHECK(stats.particlesSimulated > 0, "combined both particles");
}

static void test_combined_stats_fields() {
    fm::ErosionConfig cfg;
    cfg.iterations = 2;
    cfg.thermalIterations = 1;
    cfg.hydraulicIterations = 1;
    cfg.particleCount = 10;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(8, 8);
    for (int x = 0; x < 8; ++x)
        for (int y = 0; y < 8; ++y)
            map.setHeight(x, y, static_cast<float>(x) * 0.1f);

    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations == 2, "stats fields iterations");
    CHECK(stats.thermalPasses > 0, "stats fields thermal");
    CHECK(stats.hydraulicPasses > 0, "stats fields hydraulic");
    CHECK(stats.avgSlopeBefore >= 0.0f, "stats fields slope before");
    CHECK(stats.avgSlopeAfter >= 0.0f, "stats fields slope after");
}

static void test_erode_copy() {
    fm::ErosionConfig cfg;
    cfg.iterations = 2;
    cfg.thermalIterations = 1;
    cfg.hydraulicIterations = 1;
    cfg.particleCount = 10;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(8, 8);
    for (int x = 0; x < 8; ++x)
        for (int y = 0; y < 8; ++y)
            map.setHeight(x, y, static_cast<float>(x) * 0.1f);

    fm::ErosionHeightMap out;
    fm::ErosionStats stats = eroder.erodeCopy(map, out);
    CHECK(stats.iterations == 2, "erode copy iterations");
    CHECK(out.width() == 8, "erode copy width");
    // Original should be unchanged.
    CHECK_NEAR(map.height(0, 0), 0.0f, 0.001f, "erode copy original unchanged");
}

static void test_eroder_set_config() {
    fm::TerrainEroder eroder;
    fm::ErosionConfig cfg;
    cfg.iterations = 5;
    cfg.thermalIterations = 3;
    eroder.setConfig(cfg);
    CHECK(eroder.config().iterations == 5, "eroder set config iterations");
    CHECK(eroder.config().thermalIterations == 3, "eroder set config thermal");
}

static void test_eroder_accessors() {
    fm::TerrainEroder eroder;
    CHECK(eroder.thermalEroder().config().enableThermal, "eroder thermal accessor");
    CHECK(eroder.hydraulicEroder().config().enableHydraulic, "eroder hydraulic accessor");
}

// ============================================================================
// Full pipeline tests
// ============================================================================

static void test_full_pipeline() {
    fm::ErosionConfig cfg;
    cfg.iterations = 5;
    cfg.thermalIterations = 2;
    cfg.hydraulicIterations = 2;
    cfg.particleCount = 50;
    fm::TerrainEroder eroder(cfg);

    // Create a noisy terrain.
    fm::ErosionHeightMap map(20, 20);
    for (int x = 0; x < 20; ++x) {
        for (int y = 0; y < 20; ++y) {
            float h = 0.5f +
                      0.3f * std::sin(x * 0.3f) * std::cos(y * 0.3f) +
                      0.2f * std::sin(x * 0.7f + y * 0.5f);
            map.setHeight(x, y, h);
        }
    }

    float slopeBefore = map.avgSlope();
    fm::ErosionStats stats = eroder.erode(map);
    float slopeAfter = map.avgSlope();

    CHECK(stats.iterations == 5, "full pipeline iterations");
    CHECK(stats.thermalPasses > 0, "full pipeline thermal");
    CHECK(stats.hydraulicPasses > 0, "full pipeline hydraulic");
    CHECK(stats.particlesSimulated > 0, "full pipeline particles");
    // Erosion should generally reduce slope.
    CHECK(slopeAfter <= slopeBefore + 0.01f, "full pipeline slope reduced");
}

static void test_full_pipeline_thermal_only() {
    fm::ErosionConfig cfg;
    cfg.enableThermal = true;
    cfg.enableHydraulic = false;
    cfg.iterations = 10;
    cfg.thermalIterations = 3;
    cfg.thermalErosionRate = 0.3f;
    cfg.thermalInertia = 1.0f;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(15, 15);
    // Create peaks and valleys.
    for (int x = 0; x < 15; ++x) {
        for (int y = 0; y < 15; ++y) {
            float dx = x - 7.0f;
            float dy = y - 7.0f;
            float dist = std::sqrt(dx * dx + dy * dy);
            map.setHeight(x, y, std::max(0.0f, 1.0f - dist * 0.1f));
        }
    }

    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations == 10, "thermal only iterations");
    CHECK(stats.hydraulicPasses == 0, "thermal only no hydraulic");
}

static void test_full_pipeline_hydraulic_only() {
    fm::ErosionConfig cfg;
    cfg.enableThermal = false;
    cfg.enableHydraulic = true;
    cfg.iterations = 5;
    cfg.hydraulicIterations = 3;
    cfg.particleCount = 100;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(16, 16);
    // Sloped terrain.
    for (int x = 0; x < 16; ++x) {
        for (int y = 0; y < 16; ++y) {
            map.setHeight(x, y, 1.0f - static_cast<float>(x) / 15.0f * 0.7f);
        }
    }

    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations == 5, "hydraulic only iterations");
    CHECK(stats.thermalPasses == 0, "hydraulic only no thermal");
    CHECK(stats.particlesSimulated > 0, "hydraulic only particles");
}

static void test_erosion_preserves_heights() {
    // Erosion should not create extreme height values.
    fm::ErosionConfig cfg;
    cfg.iterations = 3;
    cfg.thermalIterations = 2;
    cfg.hydraulicIterations = 2;
    cfg.particleCount = 30;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(12, 12);
    for (int x = 0; x < 12; ++x) {
        for (int y = 0; y < 12; ++y) {
            float h = 0.3f + 0.4f * std::sin(x * 0.5f) * std::cos(y * 0.5f);
            map.setHeight(x, y, h);
        }
    }

    eroder.erode(map);

    float min = map.minHeight();
    float max = map.maxHeight();
    CHECK(min >= -1.0f, "erosion preserves min height");
    CHECK(max <= 2.0f, "erosion preserves max height");
}

static void test_multiple_erosion_passes() {
    fm::ErosionConfig cfg;
    cfg.iterations = 1;
    cfg.thermalIterations = 1;
    cfg.hydraulicIterations = 1;
    cfg.particleCount = 10;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(10, 10);
    for (int x = 0; x < 10; ++x)
        for (int y = 0; y < 10; ++y)
            map.setHeight(x, y, static_cast<float>(x) * 0.1f);

    auto s1 = eroder.erode(map);

    // Erosion is active (sediment moved).
    CHECK(s1.totalSedimentMoved > 0.0f, "multiple erosion passes sediment 1");
}

static void test_small_heightmap() {
    fm::ErosionConfig cfg;
    cfg.iterations = 2;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(3, 3);
    fm::ErosionStats stats = eroder.erode(map);
    // Should not crash.
    CHECK(stats.iterations == 2, "small heightmap iterations");
}

static void test_single_cell_heightmap() {
    fm::ErosionConfig cfg;
    cfg.iterations = 1;
    fm::TerrainEroder eroder(cfg);

    fm::ErosionHeightMap map(1, 1);
    fm::ErosionStats stats = eroder.erode(map);
    CHECK(stats.iterations == 1, "single cell heightmap iterations");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Terrain Erosion System Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();

    // HeightMap
    std::printf("-- HeightMap --\n");
    test_heightmap_creation();
    test_heightmap_resize();
    test_heightmap_set_get();
    test_heightmap_clamped();
    test_heightmap_gradient();
    test_heightmap_slope();
    test_heightmap_slope_flat();
    test_heightmap_min_max_avg();
    test_heightmap_avg_slope();
    test_heightmap_copy();
    test_heightmap_get_heights();

    // Stats
    std::printf("-- Stats --\n");
    test_stats_defaults();

    // Thermal erosion
    std::printf("-- Thermal Erosion --\n");
    test_thermal_disabled();
    test_thermal_flat();
    test_thermal_reduces_slope();
    test_thermal_config_set();

    // Hydraulic erosion
    std::printf("-- Hydraulic Erosion --\n");
    test_hydraulic_disabled();
    test_hydraulic_flat();
    test_hydraulic_creates_channels();
    test_hydraulic_config_set();

    // Combined erosion
    std::printf("-- Combined Erosion --\n");
    test_combined_disabled();
    test_combined_thermal_only();
    test_combined_hydraulic_only();
    test_combined_both();
    test_combined_stats_fields();
    test_erode_copy();
    test_eroder_set_config();
    test_eroder_accessors();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_full_pipeline_thermal_only();
    test_full_pipeline_hydraulic_only();
    test_erosion_preserves_heights();
    test_multiple_erosion_passes();
    test_small_heightmap();
    test_single_cell_heightmap();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
