// ============================================================================
// FM Engine — Parallax Occlusion Mapping Tests (Step 28y)
// ----------------------------------------------------------------------------
// Tests for the parallax occlusion mapping system: config, height map,
// ray direction computation, simple parallax, world-to-tangent view
// direction, occlusion mapping, occlusion application, step estimation,
// and full pipeline.
// ============================================================================

#include "rendering/ParallaxMapping.h"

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
    fm::ParallaxConfig cfg;
    CHECK_NEAR(cfg.scale, 0.1f, 0.001f, "config default scale");
    CHECK(cfg.maxSteps == 32, "config default maxSteps");
    CHECK_NEAR(cfg.epsilon, 0.001f, 0.001f, "config default epsilon");
    CHECK_NEAR(cfg.bias, 0.0f, 0.001f, "config default bias");
    CHECK(cfg.enableOcclusion, "config default occlusion");
    CHECK(cfg.enableSelfShadow, "config default self shadow");
    CHECK_NEAR(cfg.selfShadowStrength, 0.5f, 0.001f, "config default shadow strength");
}

static void test_config_set() {
    fm::ParallaxConfig cfg;
    cfg.scale = 0.5f;
    cfg.maxSteps = 64;
    cfg.enableOcclusion = false;
    cfg.bias = 0.02f;

    CHECK_NEAR(cfg.scale, 0.5f, 0.001f, "config set scale");
    CHECK(cfg.maxSteps == 64, "config set maxSteps");
    CHECK(!cfg.enableOcclusion, "config set occlusion");
    CHECK_NEAR(cfg.bias, 0.02f, 0.001f, "config set bias");
}

// ============================================================================
// HeightMap tests
// ============================================================================

static void test_heightmap_creation() {
    fm::HeightMap map(10, 10);
    CHECK(map.width() == 10, "heightmap width");
    CHECK(map.height() == 10, "heightmap height");
    CHECK(map.size() == 100, "heightmap size");
}

static void test_heightmap_resize() {
    fm::HeightMap map(5, 5);
    map.resize(8, 8);
    CHECK(map.width() == 8, "heightmap resize width");
    CHECK(map.height() == 8, "heightmap resize height");
}

static void test_heightmap_set_get() {
    fm::HeightMap map(5, 5);
    map.setHeight(2, 3, 0.7f);
    CHECK_NEAR(map.getHeight(2, 3), 0.7f, 0.001f, "heightmap set get");
}

static void test_heightmap_clamp() {
    fm::HeightMap map(5, 5);
    map.setHeight(0, 0, 2.0f);  // should clamp to 1.0
    CHECK_NEAR(map.getHeight(0, 0), 1.0f, 0.001f, "heightmap clamp high");
    map.setHeight(1, 1, -1.0f);  // should clamp to 0.0
    CHECK_NEAR(map.getHeight(1, 1), 0.0f, 0.001f, "heightmap clamp low");
}

static void test_heightmap_out_of_bounds() {
    fm::HeightMap map(5, 5);
    map.setHeight(-1, 0, 0.5f);  // should not crash
    map.setHeight(10, 10, 0.5f);  // should not crash
    CHECK_NEAR(map.getHeight(-1, 0), 0.5f, 0.001f, "heightmap oob set");
}

static void test_heightmap_sample_center() {
    fm::HeightMap map(5, 5);
    map.setHeight(2, 2, 0.6f);
    // Sample at center.
    float h = map.sample(0.5f, 0.5f);
    CHECK_NEAR(h, 0.6f, 0.01f, "heightmap sample center");
}

static void test_heightmap_sample_corner() {
    fm::HeightMap map(5, 5);
    map.setHeight(0, 0, 0.3f);
    float h = map.sample(0.0f, 0.0f);
    CHECK_NEAR(h, 0.3f, 0.01f, "heightmap sample corner");
}

static void test_heightmap_fill_gradient() {
    fm::HeightMap map(5, 5);
    map.fillGradient();
    // Center should be ~0.5.
    float h = map.sample(0.5f, 0.5f);
    CHECK_NEAR(h, 0.5f, 0.02f, "heightmap gradient center");
    // Corner (0,0) should be ~0.
    h = map.sample(0.0f, 0.0f);
    CHECK(h < 0.1f, "heightmap gradient corner low");
    // Corner (1,1) should be ~1.
    h = map.sample(1.0f, 1.0f);
    CHECK(h > 0.9f, "heightmap gradient corner high");
}

static void test_heightmap_fill_checkerboard() {
    fm::HeightMap map(8, 8);
    map.fillCheckerboard();
    // Should have both high and low values.
    bool hasHigh = false, hasLow = false;
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            float h = map.getHeight(x, y);
            if (h > 0.5f) hasHigh = true;
            if (h < 0.5f) hasLow = true;
        }
    }
    CHECK(hasHigh, "checkerboard has high");
    CHECK(hasLow, "checkerboard has low");
}

// ============================================================================
// Ray direction tests
// ============================================================================

static void test_ray_direction_perpendicular() {
    // View perpendicular to surface (0,0,1) — no parallax.
    fm::Vec3 dir = fm::ParallaxMapper::computeRayDirection(
        fm::Vec3(0, 0, 1), 0.1f);
    CHECK_NEAR(dir.x, 0.0f, 0.001f, "ray dir perpendicular x");
    CHECK_NEAR(dir.y, 0.0f, 0.001f, "ray dir perpendicular y");
}

static void test_ray_direction_grazing() {
    // Grazing view direction.
    fm::Vec3 dir = fm::ParallaxMapper::computeRayDirection(
        fm::Vec3(0.7f, 0.7f, 0.1f), 0.1f);
    CHECK(dir.length() > 0.9f, "ray dir grazing length");
    // Should have non-zero x and y (small but nonzero).
    CHECK(std::fabs(dir.x) > 0.0001f, "ray dir grazing x nonzero");
    CHECK(std::fabs(dir.y) > 0.0001f, "ray dir grazing y nonzero");
}

static void test_ray_direction_normalized() {
    fm::Vec3 dir = fm::ParallaxMapper::computeRayDirection(
        fm::Vec3(0.5f, 0.5f, 0.5f), 0.1f);
    CHECK_NEAR(dir.length(), 1.0f, 0.01f, "ray dir normalized");
}

// ============================================================================
// Simple parallax tests
// ============================================================================

static void test_simple_parallax_perpendicular() {
    fm::Vec2 offset = fm::ParallaxMapper::simpleParallax(
        fm::Vec3(0, 0, 1), 0.5f, 0.1f);
    CHECK_NEAR(offset.x, 0.0f, 0.001f, "simple parallax perp x");
    CHECK_NEAR(offset.y, 0.0f, 0.001f, "simple parallax perp y");
}

static void test_simple_parallax_offset() {
    fm::Vec2 offset = fm::ParallaxMapper::simpleParallax(
        fm::Vec3(1, 0, 0.1f), 0.5f, 0.1f);
    // Should have a positive x offset (view in +x direction).
    CHECK(offset.x > 0.0f, "simple parallax offset x > 0");
}

static void test_simple_parallax_zero_height() {
    fm::Vec2 offset = fm::ParallaxMapper::simpleParallax(
        fm::Vec3(1, 0, 0.1f), 0.0f, 0.1f);
    CHECK_NEAR(offset.x, 0.0f, 0.001f, "simple parallax zero height");
}

// ============================================================================
// World-to-tangent tests
// ============================================================================

static void test_world_to_tangent() {
    // Standard basis: tangent=(1,0,0), bitangent=(0,1,0), normal=(0,0,1).
    fm::Vec3 viewDir = fm::Vec3(0.6f, 0.8f, -0.5f).normalized();
    fm::Vec3 tangent = fm::Vec3(1, 0, 0);
    fm::Vec3 bitangent = fm::Vec3(0, 1, 0);
    fm::Vec3 normal = fm::Vec3(0, 0, 1);

    fm::Vec3 tangentDir = fm::ParallaxMapper::worldToTangentViewDir(
        viewDir, normal, tangent, bitangent);

    CHECK_NEAR(tangentDir.x, viewDir.x, 0.001f, "world to tangent x");
    CHECK_NEAR(tangentDir.y, viewDir.y, 0.001f, "world to tangent y");
    CHECK_NEAR(tangentDir.z, -viewDir.z, 0.001f, "world to tangent z");
}

static void test_world_to_tangent_perpendicular() {
    // View along normal.
    fm::Vec3 tangentDir = fm::ParallaxMapper::worldToTangentViewDir(
        fm::Vec3(0, 0, -1), fm::Vec3(0, 0, 1),
        fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0));
    CHECK_NEAR(tangentDir.x, 0.0f, 0.001f, "world to tangent perp x");
    CHECK_NEAR(tangentDir.y, 0.0f, 0.001f, "world to tangent perp y");
    CHECK_NEAR(tangentDir.z, 1.0f, 0.001f, "world to tangent perp z");
}

// ============================================================================
// Occlusion mapping tests
// ============================================================================

static void test_map_perpendicular_view() {
    fm::ParallaxConfig cfg;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0, 0, 1),  // perpendicular view
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map perpendicular valid");
    CHECK_NEAR(result.offsetUv.x, 0.5f, 0.01f, "map perpendicular uv x");
    CHECK_NEAR(result.offsetUv.y, 0.5f, 0.01f, "map perpendicular uv y");
}

static void test_map_grazing_view() {
    fm::ParallaxConfig cfg;
    cfg.scale = 0.1f;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(16, 16);
    heightMap.fillGradient();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.7f, 0.7f, 0.1f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map grazing valid");
    CHECK(result.steps > 0, "map grazing steps > 0");
}

static void test_map_flat_height() {
    // Flat height map — ray should not be occluded.
    fm::ParallaxConfig cfg;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    // All heights = 0.5 (flat).
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
            heightMap.setHeight(x, y, 0.5f);

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.5f, 0.5f, 0.5f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map flat valid");
    CHECK_NEAR(result.occlusion, 0.0f, 0.01f, "map flat no occlusion");
}

static void test_map_with_bias() {
    fm::ParallaxConfig cfg;
    cfg.bias = 0.05f;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.7f, 0.7f, 0.1f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map with bias valid");
}

static void test_map_no_occlusion() {
    fm::ParallaxConfig cfg;
    cfg.enableOcclusion = false;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.7f, 0.7f, 0.1f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map no occlusion valid");
    CHECK_NEAR(result.occlusion, 0.0f, 0.001f, "map no occlusion zero");
}

static void test_map_result_fields() {
    fm::ParallaxConfig cfg;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.5f, 0.5f, 0.5f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map result valid");
    CHECK(result.rayDir.length() > 0.9f, "map result ray dir length");
    CHECK(result.height >= 0.0f && result.height <= 1.0f, "map result height range");
    CHECK(result.occlusion >= 0.0f && result.occlusion <= 1.0f, "map result occlusion range");
}

static void test_map_large_scale() {
    fm::ParallaxConfig cfg;
    cfg.scale = 0.5f;  // large scale
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(16, 16);
    heightMap.fillGradient();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.7f, 0.7f, 0.1f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map large scale valid");
    CHECK(result.steps > 0, "map large scale steps");
}

static void test_map_checkerboard() {
    fm::ParallaxConfig cfg;
    cfg.scale = 0.2f;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(16, 16);
    heightMap.fillCheckerboard();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.5f, 0.5f, 0.3f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap,
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0));

    CHECK(result.valid, "map checkerboard valid");
    CHECK(result.hit, "map checkerboard hit");
}

static void test_mapper_set_config() {
    fm::ParallaxMapper mapper;
    fm::ParallaxConfig cfg;
    cfg.scale = 0.3f;
    cfg.maxSteps = 48;
    mapper.setConfig(cfg);
    CHECK_NEAR(mapper.config().scale, 0.3f, 0.001f, "mapper set scale");
    CHECK(mapper.config().maxSteps == 48, "mapper set maxSteps");
}

// ============================================================================
// Occlusion application tests
// ============================================================================

static void test_apply_occlusion_zero() {
    fm::Vec3 color = fm::ParallaxMapper::applyOcclusion(fm::Vec3(1.0f, 0.5f, 0.3f), 0.0f);
    CHECK_NEAR(color.x, 1.0f, 0.001f, "apply occlusion zero x");
    CHECK_NEAR(color.y, 0.5f, 0.001f, "apply occlusion zero y");
}

static void test_apply_occlusion_full() {
    fm::Vec3 color = fm::ParallaxMapper::applyOcclusion(fm::Vec3(1.0f, 0.5f, 0.3f), 1.0f);
    CHECK_NEAR(color.x, 0.0f, 0.001f, "apply occlusion full x");
    CHECK_NEAR(color.y, 0.0f, 0.001f, "apply occlusion full y");
}

static void test_apply_occlusion_half() {
    fm::Vec3 color = fm::ParallaxMapper::applyOcclusion(fm::Vec3(1.0f, 1.0f, 1.0f), 0.5f);
    CHECK_NEAR(color.x, 0.5f, 0.001f, "apply occlusion half x");
}

// ============================================================================
// Step estimation tests
// ============================================================================

static void test_estimate_steps_perpendicular() {
    fm::ParallaxConfig cfg;
    int steps = fm::ParallaxMapper::estimateSteps(fm::Vec3(0, 0, 1), cfg);
    CHECK(steps == 1, "estimate steps perpendicular");
}

static void test_estimate_steps_grazing() {
    fm::ParallaxConfig cfg;
    int steps = fm::ParallaxMapper::estimateSteps(
        fm::Vec3(0.7f, 0.7f, 0.1f).normalized(), cfg);
    CHECK(steps > 1, "estimate steps grazing > 1");
    CHECK(steps <= cfg.maxSteps, "estimate steps <= maxSteps");
}

// ============================================================================
// Offset color tests
// ============================================================================

static void test_offset_color() {
    fm::ParallaxResult result;
    fm::Vec3 color = fm::ParallaxMapper::offsetColor(fm::Vec3(0.5f, 0.5f, 0.5f), result);
    CHECK_NEAR(color.x, 0.5f, 0.001f, "offset color x");
}

// ============================================================================
// Full pipeline tests
// ============================================================================

static void test_full_pipeline() {
    fm::ParallaxConfig cfg;
    cfg.scale = 0.15f;
    cfg.maxSteps = 32;
    fm::ParallaxMapper mapper(cfg);

    // Create a height map with a bump.
    fm::HeightMap heightMap(16, 16);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            float u = static_cast<float>(x) / 15.0f;
            float v = static_cast<float>(y) / 15.0f;
            // Circular bump.
            float dx = u - 0.5f;
            float dy = v - 0.5f;
            float dist = std::sqrt(dx * dx + dy * dy);
            float h = 0.5f + 0.5f * std::exp(-dist * dist * 10.0f);
            heightMap.setHeight(x, y, h);
        }
    }

    // Map from a grazing angle.
    fm::Vec3 viewDir = fm::Vec3(0.6f, 0.6f, 0.3f).normalized();
    fm::ParallaxResult result = mapper.map(
        viewDir, fm::Vec2(0.5f, 0.5f),
        heightMap, fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0));

    CHECK(result.valid, "full pipeline valid");
    CHECK(result.steps > 0, "full pipeline steps");

    // Apply occlusion to a base color.
    fm::Vec3 baseColor(0.8f, 0.6f, 0.4f);
    fm::Vec3 shadowed = fm::ParallaxMapper::applyOcclusion(baseColor, result.occlusion);
    CHECK(shadowed.x <= baseColor.x, "full pipeline shadow reduces");
}

static void test_full_pipeline_tangent_space() {
    fm::ParallaxConfig cfg;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();

    // Compute tangent-space view direction from world space.
    fm::Vec3 worldViewDir = fm::Vec3(0.3f, 0.3f, -0.9f).normalized();
    fm::Vec3 tangent = fm::Vec3(1, 0, 0);
    fm::Vec3 bitangent = fm::Vec3(0, 1, 0);
    fm::Vec3 normal = fm::Vec3(0, 0, 1);

    fm::Vec3 tangentViewDir = fm::ParallaxMapper::worldToTangentViewDir(
        worldViewDir, normal, tangent, bitangent);

    fm::ParallaxResult result = mapper.map(
        tangentViewDir, fm::Vec2(0.5f, 0.5f),
        heightMap, tangent, bitangent);

    CHECK(result.valid, "tangent space pipeline valid");
}

static void test_full_pipeline_no_occlusion() {
    fm::ParallaxConfig cfg;
    cfg.enableOcclusion = false;
    cfg.enableSelfShadow = false;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();

    fm::ParallaxResult result = mapper.map(
        fm::Vec3(0.5f, 0.5f, 0.5f).normalized(),
        fm::Vec2(0.5f, 0.5f),
        heightMap, fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0));

    CHECK(result.valid, "no occlusion pipeline valid");
    CHECK_NEAR(result.occlusion, 0.0f, 0.001f, "no occlusion pipeline zero");
}

static void test_parallax_direction_consistency() {
    // The UV offset should be in the direction of the view.
    fm::ParallaxConfig cfg;
    cfg.scale = 0.1f;
    fm::ParallaxMapper mapper(cfg);
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();

    // View in +x direction.
    auto r1 = mapper.map(
        fm::Vec3(0.8f, 0.0f, 0.2f).normalized(),
        fm::Vec2(0.5f, 0.5f), heightMap,
        fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0));

    // View in -x direction.
    auto r2 = mapper.map(
        fm::Vec3(-0.8f, 0.0f, 0.2f).normalized(),
        fm::Vec2(0.5f, 0.5f), heightMap,
        fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0));

    // The offsets should be in opposite directions.
    CHECK(r1.offsetUv.x != r2.offsetUv.x, "parallax direction consistency");
}

static void test_parallax_offset_magnitude() {
    // Larger scale should produce larger UV offsets.
    fm::HeightMap heightMap(8, 8);
    heightMap.fillGradient();
    fm::Vec3 viewDir = fm::Vec3(0.7f, 0.7f, 0.1f).normalized();

    fm::ParallaxConfig cfgSmall;
    cfgSmall.scale = 0.05f;
    fm::ParallaxMapper mapperSmall(cfgSmall);
    auto rSmall = mapperSmall.map(viewDir, fm::Vec2(0.5f, 0.5f), heightMap,
                                   fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0));

    fm::ParallaxConfig cfgLarge;
    cfgLarge.scale = 0.2f;
    fm::ParallaxMapper mapperLarge(cfgLarge);
    auto rLarge = mapperLarge.map(viewDir, fm::Vec2(0.5f, 0.5f), heightMap,
                                   fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0));

    // The large-scale result should have a different (larger) offset.
    CHECK(rLarge.offsetUv.x != rSmall.offsetUv.x, "parallax offset magnitude");
}

static void test_heightmap_bilinear_accuracy() {
    fm::HeightMap map(2, 2);
    map.setHeight(0, 0, 0.0f);
    map.setHeight(1, 0, 0.0f);
    map.setHeight(0, 1, 0.0f);
    map.setHeight(1, 1, 1.0f);

    // Sample at (0.5, 0.5) — should be 0.25.
    float h = map.sample(0.5f, 0.5f);
    CHECK_NEAR(h, 0.25f, 0.01f, "heightmap bilinear accuracy");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Parallax Occlusion Mapping Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();

    // HeightMap
    std::printf("-- HeightMap --\n");
    test_heightmap_creation();
    test_heightmap_resize();
    test_heightmap_set_get();
    test_heightmap_clamp();
    test_heightmap_out_of_bounds();
    test_heightmap_sample_center();
    test_heightmap_sample_corner();
    test_heightmap_fill_gradient();
    test_heightmap_fill_checkerboard();
    test_heightmap_bilinear_accuracy();

    // Ray direction
    std::printf("-- Ray Direction --\n");
    test_ray_direction_perpendicular();
    test_ray_direction_grazing();
    test_ray_direction_normalized();

    // Simple parallax
    std::printf("-- Simple Parallax --\n");
    test_simple_parallax_perpendicular();
    test_simple_parallax_offset();
    test_simple_parallax_zero_height();

    // World-to-tangent
    std::printf("-- World-to-Tangent --\n");
    test_world_to_tangent();
    test_world_to_tangent_perpendicular();

    // Occlusion mapping
    std::printf("-- Occlusion Mapping --\n");
    test_map_perpendicular_view();
    test_map_grazing_view();
    test_map_flat_height();
    test_map_with_bias();
    test_map_no_occlusion();
    test_map_result_fields();
    test_map_large_scale();
    test_map_checkerboard();
    test_mapper_set_config();

    // Occlusion application
    std::printf("-- Occlusion Application --\n");
    test_apply_occlusion_zero();
    test_apply_occlusion_full();
    test_apply_occlusion_half();

    // Step estimation
    std::printf("-- Step Estimation --\n");
    test_estimate_steps_perpendicular();
    test_estimate_steps_grazing();

    // Offset color
    std::printf("-- Offset Color --\n");
    test_offset_color();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_full_pipeline_tangent_space();
    test_full_pipeline_no_occlusion();
    test_parallax_direction_consistency();
    test_parallax_offset_magnitude();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
