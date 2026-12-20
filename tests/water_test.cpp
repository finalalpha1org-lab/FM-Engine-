// ============================================================================
// Step 28q — Water / Ocean Wave Simulation System test
// Tests: WaveSpec, WaterConfig, WaterSurface (wave evaluation, height,
//        normals, displacement, grid sampling, height field, presets,
//        stats, time handling), WaterStats.
// ============================================================================
#include <rendering/Water.h>

#include <cmath>
#include <cstdio>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

static bool near(float a, float b, float eps = 0.01f) {
    return std::abs(a - b) < eps;
}

// ============================================================================
// Test: WaveSpec
// ============================================================================
static void test_wave_spec() {
    std::printf("\n-- WaveSpec --\n");

    fm::WaveSpec w;
    CHECK(w.direction == fm::Vec3(1, 0, 0));
    CHECK(near(w.wavelength, 10.0f));
    CHECK(near(w.amplitude, 1.0f));
    CHECK(near(w.steepness, 1.0f));
    CHECK(near(w.phase, 0.0f));
    CHECK(near(w.speed, 1.0f));
    CHECK(near(w.angularFrequency(), 2.0f * 3.14159265f / 10.0f));

    fm::WaveSpec w2;
    w2.wavelength = 5.0f;
    CHECK(near(w2.angularFrequency(), 2.0f * 3.14159265f / 5.0f));
}

// ============================================================================
// Test: WaterConfig
// ============================================================================
static void test_water_config() {
    std::printf("\n-- WaterConfig --\n");

    fm::WaterConfig cfg;
    CHECK(cfg.maxWaves == 4);
    CHECK(near(cfg.globalSteepness, 1.0f));
    CHECK(near(cfg.timeScale, 1.0f));
    CHECK(cfg.computeNormals == true);
    CHECK(cfg.computeDisplacement == true);
    CHECK(cfg.enableChop == true);
    CHECK(near(cfg.minWavelength, 0.5f));
    CHECK(near(cfg.maxWavelength, 200.0f));
    CHECK(near(cfg.maxWaveHeight, 50.0f));

    fm::WaterConfig custom;
    custom.maxWaves = 8;
    custom.globalSteepness = 0.5f;
    custom.timeScale = 2.0f;
    custom.computeNormals = false;
    custom.computeDisplacement = false;
    custom.enableChop = false;
    CHECK(custom.maxWaves == 8);
    CHECK(near(custom.globalSteepness, 0.5f));
    CHECK(near(custom.timeScale, 2.0f));
    CHECK(custom.computeNormals == false);
    CHECK(custom.computeDisplacement == false);
    CHECK(custom.enableChop == false);
}

// ============================================================================
// Test: Wave management
// ============================================================================
static void test_wave_management() {
    std::printf("\n-- Wave Management --\n");

    fm::WaterConfig cfg;
    cfg.maxWaves = 4;
    fm::WaterSurface water(cfg);

    CHECK(water.waveCount() == 0);

    fm::WaveSpec w1;
    w1.direction = fm::Vec3(1, 0, 0);
    w1.wavelength = 10.0f;
    int idx1 = water.addWave(w1);
    CHECK(idx1 == 0);
    CHECK(water.waveCount() == 1);

    fm::WaveSpec w2;
    w2.direction = fm::Vec3(0, 0, 1);
    w2.wavelength = 5.0f;
    int idx2 = water.addWave(w2);
    CHECK(idx2 == 1);
    CHECK(water.waveCount() == 2);

    // Remove a wave.
    water.removeWave(0);
    CHECK(water.waveCount() == 1);
    CHECK(water.wave(0).wavelength == 5.0f);

    // Add more to test max.
    fm::WaveSpec w3;
    int idx3 = water.addWave(w3);
    CHECK(idx3 == 1);

    fm::WaveSpec w4;
    int idx4 = water.addWave(w4);
    CHECK(idx4 == 2);

    // Add one more to reach max (4).
    fm::WaveSpec w5;
    int idx5 = water.addWave(w5);
    CHECK(idx5 == 3);

    // Max reached — addWave should return -1.
    int idx6 = water.addWave(fm::WaveSpec{});
    CHECK(idx6 == -1);

    // Clear.
    water.clearWaves();
    CHECK(water.waveCount() == 0);

    // Can add again after clear.
    int idx7 = water.addWave(w1);
    CHECK(idx7 == 0);
}

// ============================================================================
// Test: Single wave height evaluation
// ============================================================================
static void test_single_wave_height() {
    std::printf("\n-- Single Wave Height --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;  // no horizontal displacement
    cfg.computeNormals = false;       // no normals
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 2.0f;
    w.steepness = 0.0f;
    w.speed = 1.0f;
    w.phase = 0.0f;
    water.addWave(w);

    // At x=0, z=0, t=0: theta = 0, sin(0) = 0 → height = 0.
    water.setTime(0.0f);
    CHECK(near(water.heightAt(0.0f, 0.0f), 0.0f));

    // At x=0, z=0, t=0: theta = 0. Height = 0.
    // At x = wavelength/4 = 2.5, t=0: theta = (2*pi/10)*2.5 = pi/2,
    // sin(pi/2) = 1 → height = amplitude = 2.0.
    CHECK(near(water.heightAt(2.5f, 0.0f), 2.0f));

    // At x = wavelength/2 = 5, t=0: theta = pi, sin(pi) = 0 → height = 0.
    CHECK(near(water.heightAt(5.0f, 0.0f), 0.0f));

    // At x = 3*wavelength/4 = 7.5, t=0: theta = 3*pi/2, sin = -1 → height = -2.
    CHECK(near(water.heightAt(7.5f, 0.0f), -2.0f));
}

// ============================================================================
// Test: Wave propagation over time
// ============================================================================
static void test_wave_time() {
    std::printf("\n-- Wave Time --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 0.0f;
    w.speed = w.angularFrequency();  // crest moves 1 unit/sec
    water.addWave(w);

    // At t=0, x=2.5: height = 1.0 (crest).
    water.setTime(0.0f);
    float h0 = water.heightAt(2.5f, 0.0f);
    CHECK(near(h0, 1.0f));

    // At t=1, the wave has moved 1 unit (speed/w = 1).
    // So the crest is now at x = 2.5 + 1 = 3.5.
    // Check that height at x=3.5 is 1.0.
    water.setTime(1.0f);
    float h1 = water.heightAt(3.5f, 0.0f);
    CHECK(near(h1, 1.0f));

    // And height at x=2.5 is now less than 1.
    float h2 = water.heightAt(2.5f, 0.0f);
    CHECK(h2 < 1.0f);
}

// ============================================================================
// Test: Multiple waves sum
// ============================================================================
static void test_multiple_waves_sum() {
    std::printf("\n-- Multiple Waves Sum --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    // Two waves with same direction, different wavelengths.
    fm::WaveSpec w1;
    w1.direction = fm::Vec3(1, 0, 0);
    w1.wavelength = 10.0f;
    w1.amplitude = 1.0f;
    w1.steepness = 0.0f;
    water.addWave(w1);

    fm::WaveSpec w2;
    w2.direction = fm::Vec3(1, 0, 0);
    w2.wavelength = 5.0f;
    w2.amplitude = 0.5f;
    w2.steepness = 0.0f;
    water.addWave(w2);

    water.setTime(0.0f);

    // At x=0: both sin(0) = 0 → height = 0.
    CHECK(near(water.heightAt(0.0f, 0.0f), 0.0f));

    // totalAmplitude should be 1.0 + 0.5 = 1.5.
    CHECK(near(water.totalAmplitude(), 1.5f));

    // The maximum possible height is the sum of amplitudes.
    // Find a position where both waves peak.
    // Wave 1 peaks at x = 2.5, 7.5, 12.5, ...
    // Wave 2 peaks at x = 1.25, 3.75, 6.25, ...
    // At x=2.5: wave1 sin = 1, wave2 sin(pi) = 0 → height = 1.0.
    CHECK(near(water.heightAt(2.5f, 0.0f), 1.0f));
}

// ============================================================================
// Test: Surface normal
// ============================================================================
static void test_surface_normal() {
    std::printf("\n-- Surface Normal --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = true;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 2.0f;
    w.steepness = 0.0f;
    water.addWave(w);

    water.setTime(0.0f);

    // At a crest (x=2.5): surface is flat (sin is max, cos = 0),
    // so normal should be (0, 1, 0).
    fm::Vec3 n = water.normalAt(2.5f, 0.0f);
    CHECK(near(n.x, 0.0f, 0.05f));
    CHECK(near(n.y, 1.0f, 0.05f));
    CHECK(near(n.z, 0.0f, 0.05f));

    // At a trough (x=7.5): also flat (sin is min, cos = 0).
    n = water.normalAt(7.5f, 0.0f);
    CHECK(near(n.x, 0.0f, 0.05f));
    CHECK(near(n.y, 1.0f, 0.05f));

    // At the zero-crossing (x=0): slope is maximum.
    // dh/dx = A * w * cos(0) = 2.0 * (2*pi/10) * 1 = 4*pi/10 ≈ 1.257.
    // normal = normalize(-dh/dx, 1, -dh/dz) = normalize(-1.257, 1, 0).
    n = water.normalAt(0.0f, 0.0f);
    CHECK(n.x < 0.0f);  // normal tilts in -x direction (wave goes +x)
    CHECK(n.y > 0.0f);
    CHECK(near(n.z, 0.0f, 0.05f));
}

// ============================================================================
// Test: Horizontal displacement (chop)
// ============================================================================
static void test_displacement() {
    std::printf("\n-- Displacement --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = true;
    cfg.enableChop = true;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 2.0f;
    w.steepness = 1.0f;
    water.addWave(w);

    water.setTime(0.0f);

    // At a crest (x=2.5): cos = 0, so no horizontal displacement.
    fm::Vec3 pos = water.positionAt(2.5f, 0.0f);
    CHECK(near(pos.x, 2.5f, 0.01f));
    CHECK(near(pos.z, 0.0f, 0.01f));

    // At zero-crossing (x=0): cos = 1, so displacement is max.
    // dx = -A * steep * D.x * cos(0) = -2.0 * 1.0 * 1.0 * 1.0 = -2.0.
    pos = water.positionAt(0.0f, 0.0f);
    CHECK(near(pos.x, -2.0f, 0.01f));
    CHECK(near(pos.z, 0.0f, 0.01f));

    // With chop disabled, no horizontal displacement.
    fm::WaterConfig cfg2;
    cfg2.computeDisplacement = true;
    cfg2.enableChop = false;
    fm::WaterSurface water2(cfg2);
    water2.addWave(w);
    water2.setTime(0.0f);
    pos = water2.positionAt(0.0f, 0.0f);
    CHECK(near(pos.x, 0.0f, 0.01f));
}

// ============================================================================
// Test: Full evaluate
// ============================================================================
static void test_evaluate() {
    std::printf("\n-- Evaluate --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = true;
    cfg.computeNormals = true;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 0.5f;
    water.addWave(w);
    water.setTime(0.0f);

    fm::Vec3 disp, normal;
    float height;
    water.evaluate(0.0f, 0.0f, disp, height, normal);

    // At x=0: sin = 0, cos = 1.
    CHECK(near(height, 0.0f));
    CHECK(near(disp.y, 0.0f));

    // Displacement: dx = -1.0 * 0.5 * 1.0 * 1.0 = -0.5.
    CHECK(near(disp.x, -0.5f, 0.01f));

    // Normal should be tilted.
    CHECK(normal.y > 0.0f);
    CHECK(near(normal.z, 0.0f, 0.05f));
}

// ============================================================================
// Test: Time scale
// ============================================================================
static void test_time_scale() {
    std::printf("\n-- Time Scale --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    cfg.timeScale = 2.0f;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 0.0f;
    w.speed = w.angularFrequency();  // crest moves 1 unit/sec
    water.addWave(w);

    // With timeScale=2, time=1.0 means effective time = 2.0.
    water.setTime(1.0f);

    // At t_eff = 2.0: crest was at x=2.5 at t=0, moved by speed*t = 2.
    // So crest is now at x = 2.5 + 2 = 4.5.
    CHECK(near(water.heightAt(4.5f, 0.0f), 1.0f));
}

// ============================================================================
// Test: Grid sampling
// ============================================================================
static void test_grid_sampling() {
    std::printf("\n-- Grid Sampling --\n");

    fm::WaterConfig cfg;
    fm::WaterSurface water(cfg);
    water.setCalmOcean();
    water.setTime(0.0f);

    // Sample a 4x4 grid (5x5 = 25 vertices).
    auto grid = water.sampleGrid(0.0f, 0.0f, 10.0f, 10.0f, 4, 4);

    // Each vertex has 6 floats (pos.xyz + normal.xyz).
    CHECK(grid.size() == 25 * 6);

    // Vertex (0, 0) should have position near (0, 0, 0) + displacement.
    CHECK(grid.size() > 0);

    // Normals should be valid unit vectors.
    for (std::size_t i = 0; i < grid.size(); i += 6) {
        float nx = grid[i + 3];
        float ny = grid[i + 4];
        float nz = grid[i + 5];
        float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        CHECK(near(len, 1.0f, 0.01f));
    }
}

// ============================================================================
// Test: Height field sampling
// ============================================================================
static void test_height_field() {
    std::printf("\n-- Height Field --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 0.0f;
    water.addWave(w);
    water.setTime(0.0f);

    // Sample a 1x1 grid (2x2 = 4 heights).
    auto heights = water.sampleHeights(0.0f, 0.0f, 10.0f, 10.0f, 1, 1);
    CHECK(heights.size() == 4);

    // Height at (0, 0) = 0, at (10, 0) = sin(2*pi) = 0.
    CHECK(near(heights[0], 0.0f));
    CHECK(near(heights[1], 0.0f));
    CHECK(near(heights[2], 0.0f));
    CHECK(near(heights[3], 0.0f));

    // Sample a finer grid to check intermediate values.
    heights = water.sampleHeights(0.0f, 0.0f, 10.0f, 10.0f, 4, 4);
    CHECK(heights.size() == 25);

    // Height at x=2.5 (grid step 2.5) should be 1.0.
    // Index (1, 0) = row 0, col 1 = index 1 in flat array.
    CHECK(near(heights[1], 1.0f));
}

// ============================================================================
// Test: Presets
// ============================================================================
static void test_presets() {
    std::printf("\n-- Presets --\n");

    fm::WaterSurface water;

    // Calm ocean.
    water.setCalmOcean();
    CHECK(water.waveCount() == 2);
    CHECK(near(water.wave(0).wavelength, 50.0f));
    CHECK(near(water.wave(1).wavelength, 30.0f));

    // Stormy ocean.
    water.setStormyOcean();
    CHECK(water.waveCount() == 4);
    CHECK(near(water.wave(0).amplitude, 4.0f));
    CHECK(near(water.wave(1).amplitude, 3.0f));
    CHECK(near(water.wave(2).amplitude, 2.0f));
    CHECK(near(water.wave(3).amplitude, 1.5f));

    // Pond.
    water.setPond();
    CHECK(water.waveCount() == 2);
    CHECK(near(water.wave(0).wavelength, 5.0f));
    CHECK(near(water.wave(0).amplitude, 0.1f));
}

// ============================================================================
// Test: Stats
// ============================================================================
static void test_stats() {
    std::printf("\n-- Stats --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 2.0f;
    w.steepness = 0.0f;
    water.addWave(w);

    water.setTime(0.0f);

    CHECK(water.stats().waveCount == 1);
    CHECK(water.stats().sampleCount == 0);

    // Evaluate a few points.
    water.heightAt(2.5f, 0.0f);  // crest = 2.0
    water.heightAt(7.5f, 0.0f);  // trough = -2.0
    water.heightAt(0.0f, 0.0f);  // zero = 0.0

    CHECK(water.stats().sampleCount == 3);
    CHECK(near(water.stats().maxHeight, 2.0f));
    CHECK(near(water.stats().minHeight, -2.0f));
    CHECK(near(water.stats().lastHeight, 0.0f));

    // Reset stats.
    water.resetStats();
    CHECK(water.stats().sampleCount == 0);
    CHECK(near(water.stats().maxHeight, 0.0f));
    CHECK(near(water.stats().minHeight, 0.0f));
}

// ============================================================================
// Test: heightAtTime
// ============================================================================
static void test_height_at_time() {
    std::printf("\n-- Height At Time --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 0.0f;
    w.speed = w.angularFrequency();  // crest moves 1 unit/sec
    water.addWave(w);

    water.setTime(0.0f);

    // heightAtTime should not change the system's time.
    float h = water.heightAtTime(2.5f, 0.0f, 0.0f);
    CHECK(near(h, 1.0f));
    CHECK(near(water.time(), 0.0f));

    // At t=1, crest moves to x=3.5.
    h = water.heightAtTime(3.5f, 0.0f, 1.0f);
    CHECK(near(h, 1.0f));

    // System time still unchanged.
    CHECK(near(water.time(), 0.0f));
}

// ============================================================================
// Test: No displacement / no normals
// ============================================================================
static void test_disabled_features() {
    std::printf("\n-- Disabled Features --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    cfg.enableChop = false;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 1.0f;
    water.addWave(w);
    water.setTime(0.0f);

    fm::Vec3 disp, normal;
    float height;
    water.evaluate(0.0f, 0.0f, disp, height, normal);

    // No displacement: disp.x should remain 0.
    CHECK(near(disp.x, 0.0f, 0.01f));
    CHECK(near(disp.z, 0.0f, 0.01f));

    // No normals: normal should be default (0, 1, 0).
    CHECK(near(normal.x, 0.0f));
    CHECK(near(normal.y, 1.0f));
    CHECK(near(normal.z, 0.0f));

    // Height should still work.
    CHECK(near(height, 0.0f));
}

// ============================================================================
// Test: Wave direction normalization
// ============================================================================
static void test_direction_normalization() {
    std::printf("\n-- Direction Normalization --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    // Unnormalized direction.
    fm::WaveSpec w;
    w.direction = fm::Vec3(3.0f, 0.0f, 4.0f);  // length 5
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 0.0f;
    water.addWave(w);
    water.setTime(0.0f);

    // Should work correctly with normalized direction (3/5, 4/5).
    // theta = (0.6*x + 0.8*z) * (2*pi/10)
    // At x = 10/(2*pi) * (pi/2) / 0.6 ≈ 2.618, z=0: theta = pi/2, height = 1.
    float x = (3.14159265f / 2.0f) / (0.6f * 2.0f * 3.14159265f / 10.0f);
    CHECK(near(water.heightAt(x, 0.0f), 1.0f, 0.01f));
}

// ============================================================================
// Test: Wave wavelength clamping
// ============================================================================
static void test_wavelength_clamping() {
    std::printf("\n-- Wavelength Clamping --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    cfg.minWavelength = 1.0f;
    cfg.maxWavelength = 20.0f;
    fm::WaterSurface water(cfg);

    // Wave with wavelength below min — should be skipped.
    fm::WaveSpec wSmall;
    wSmall.wavelength = 0.5f;
    wSmall.amplitude = 10.0f;
    water.addWave(wSmall);

    // Wave with wavelength above max — should be skipped.
    fm::WaveSpec wBig;
    wBig.wavelength = 100.0f;
    wBig.amplitude = 10.0f;
    water.addWave(wBig);

    // Wave within range — should work.
    fm::WaveSpec wOk;
    wOk.wavelength = 10.0f;
    wOk.amplitude = 1.0f;
    water.addWave(wOk);

    water.setTime(0.0f);

    // Only the valid wave should contribute. Height at x=2.5 = 1.0.
    CHECK(near(water.heightAt(2.5f, 0.0f), 1.0f));
}

// ============================================================================
// Test: Config update
// ============================================================================
static void test_config_update() {
    std::printf("\n-- Config Update --\n");

    fm::WaterConfig cfg;
    cfg.maxWaves = 4;
    cfg.globalSteepness = 1.0f;
    fm::WaterSurface water(cfg);

    CHECK(water.config().maxWaves == 4);

    fm::WaterConfig newCfg = cfg;
    newCfg.maxWaves = 8;
    newCfg.globalSteepness = 0.5f;
    water.setConfig(newCfg);

    CHECK(water.config().maxWaves == 8);
    CHECK(near(water.config().globalSteepness, 0.5f));
}

// ============================================================================
// Test: Global steepness
// ============================================================================
static void test_global_steepness() {
    std::printf("\n-- Global Steepness --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = true;
    cfg.computeNormals = false;
    cfg.enableChop = true;
    fm::WaterSurface water1(cfg);
    fm::WaterSurface water2(cfg);
    water2.setConfig(cfg);
    fm::WaterConfig cfg2 = cfg;
    cfg2.globalSteepness = 2.0f;
    water2.setConfig(cfg2);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 1.0f;
    water1.addWave(w);
    water2.addWave(w);
    water1.setTime(0.0f);
    water2.setTime(0.0f);

    // Steepness doesn't affect height, only displacement.
    // Height should be the same.
    CHECK(near(water1.heightAt(2.5f, 0.0f), 1.0f));
    CHECK(near(water2.heightAt(2.5f, 0.0f), 1.0f));

    // But displacement should differ.
    fm::Vec3 pos1 = water1.positionAt(0.0f, 0.0f);
    fm::Vec3 pos2 = water2.positionAt(0.0f, 0.0f);
    CHECK(near(pos1.x, -1.0f, 0.01f));
    CHECK(near(pos2.x, -2.0f, 0.01f));
}

// ============================================================================
// Test: Wave continuity (smooth surface)
// ============================================================================
static void test_continuity() {
    std::printf("\n-- Continuity --\n");

    fm::WaterConfig cfg;
    cfg.computeDisplacement = false;
    cfg.computeNormals = false;
    fm::WaterSurface water(cfg);

    fm::WaveSpec w;
    w.direction = fm::Vec3(1, 0, 0);
    w.wavelength = 10.0f;
    w.amplitude = 1.0f;
    w.steepness = 0.0f;
    water.addWave(w);
    water.setTime(0.0f);

    // The surface should be continuous: small changes in x produce
    // small changes in height.
    float h1 = water.heightAt(5.0f, 0.0f);
    float h2 = water.heightAt(5.01f, 0.0f);
    float diff = std::abs(h2 - h1);
    CHECK(diff < 0.1f);

    // Larger step should produce larger change.
    float h3 = water.heightAt(5.5f, 0.0f);
    float diff2 = std::abs(h3 - h1);
    CHECK(diff2 > diff);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    std::printf("=== Step 28q: Water / Ocean Wave Simulation ===\n");

    test_wave_spec();
    test_water_config();
    test_wave_management();
    test_single_wave_height();
    test_wave_time();
    test_multiple_waves_sum();
    test_surface_normal();
    test_displacement();
    test_evaluate();
    test_time_scale();
    test_grid_sampling();
    test_height_field();
    test_presets();
    test_stats();
    test_height_at_time();
    test_disabled_features();
    test_direction_normalization();
    test_wavelength_clamping();
    test_config_update();
    test_global_steepness();
    test_continuity();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
