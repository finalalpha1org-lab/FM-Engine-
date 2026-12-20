// ============================================================================
// Step 28r — Volumetric Lighting / Raymarched Volumetric Fog test
// Tests: PhaseFunction, VolumetricConfig, VolumetricLight,
//        VolumetricDensityField, VolumetricRay, VolumetricSample,
//        VolumetricRenderer (raymarching, Beer-Lambert extinction,
//        in-scattering, transmittance, grid marching, stats),
//        VolumetricStats.
// ============================================================================
#include <rendering/Volumetric.h>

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
// Test: PhaseFunction
// ============================================================================
static void test_phase_function() {
    std::printf("\n-- PhaseFunction --\n");

    // Isotropic.
    fm::PhaseFunction iso;
    iso.type = fm::PhaseFunctionType::Isotropic;
    fm::Vec3 lightDir(0, 0, -1);
    fm::Vec3 viewDir(0, 0, -1);
    float val = iso.evaluate(lightDir, viewDir);
    // Isotropic: 1/(4*pi) ≈ 0.0796
    CHECK(near(val, 1.0f / (4.0f * 3.14159265f), 0.001f));

    // Same value regardless of angle (isotropic).
    fm::Vec3 viewDir2(1, 0, 0);
    float val2 = iso.evaluate(lightDir, viewDir2);
    CHECK(near(val, val2, 0.001f));

    // Henyey-Greenstein with g=0 (isotropic equivalent).
    fm::PhaseFunction hg;
    hg.type = fm::PhaseFunctionType::HenyeyGreenstein;
    hg.g = 0.0f;
    float hgVal = hg.evaluate(lightDir, viewDir);
    // HG with g=0: (1-0) / (4*pi * 1^(3/2)) = 1/(4*pi)
    CHECK(near(hgVal, 1.0f / (4.0f * 3.14159265f), 0.001f));

    // Henyey-Greenstein forward peaking (g > 0).
    fm::PhaseFunction hgForward;
    hgForward.type = fm::PhaseFunctionType::HenyeyGreenstein;
    hgForward.g = 0.8f;
    float forwardVal = hgForward.evaluate(lightDir, viewDir);  // aligned
    float backwardVal = hgForward.evaluate(lightDir, -viewDir); // opposite
    CHECK(forwardVal > backwardVal);

    // Rayleigh.
    fm::PhaseFunction ray;
    ray.type = fm::PhaseFunctionType::Rayleigh;
    float rayAligned = ray.evaluate(lightDir, viewDir);
    float rayPerp = ray.evaluate(lightDir, fm::Vec3(1, 0, 0));
    // Rayleigh: (3/16*pi)*(1+cos^2). At cos=1: (3/16*pi)*2 = 6/(16*pi)
    // At cos=0: (3/16*pi)*1 = 3/(16*pi)
    CHECK(rayAligned > rayPerp);

    // Mie.
    fm::PhaseFunction mie;
    mie.type = fm::PhaseFunctionType::Mie;
    mie.g = 0.76f;
    float mieAligned = mie.evaluate(lightDir, viewDir);
    float mieBack = mie.evaluate(lightDir, -viewDir);
    CHECK(mieAligned > mieBack);
}

// ============================================================================
// Test: VolumetricConfig
// ============================================================================
static void test_config() {
    std::printf("\n-- Config --\n");

    fm::VolumetricConfig cfg;
    CHECK(near(cfg.density, 0.1f));
    CHECK(near(cfg.scattering, 0.8f));
    CHECK(near(cfg.absorption, 0.0f));
    CHECK(cfg.maxSteps == 32);
    CHECK(near(cfg.maxDistance, 100.0f));
    CHECK(near(cfg.stepSize, 1.0f));
    CHECK(cfg.enableMultipleScattering == false);
    CHECK(near(cfg.multipleScatteringWeight, 0.2f));
    CHECK(near(cfg.densityFalloff, 0.0f));
    CHECK(near(cfg.noiseScale, 0.05f));
    CHECK(cfg.noiseOctaves == 4);
    CHECK(cfg.noiseSeed == 42);
    CHECK(cfg.enableNoise == false);
    CHECK(near(cfg.cloudHeight, 0.0f));
    CHECK(near(cfg.cloudThickness, 5.0f));

    fm::VolumetricConfig custom;
    custom.density = 0.5f;
    custom.scattering = 1.0f;
    custom.absorption = 0.2f;
    custom.maxSteps = 64;
    custom.stepSize = 0.5f;
    custom.enableMultipleScattering = true;
    custom.enableNoise = true;
    custom.cloudHeight = 20.0f;
    CHECK(near(custom.density, 0.5f));
    CHECK(near(custom.scattering, 1.0f));
    CHECK(near(custom.absorption, 0.2f));
    CHECK(custom.maxSteps == 64);
    CHECK(near(custom.stepSize, 0.5f));
    CHECK(custom.enableMultipleScattering == true);
    CHECK(custom.enableNoise == true);
    CHECK(near(custom.cloudHeight, 20.0f));
}

// ============================================================================
// Test: VolumetricLight
// ============================================================================
static void test_light() {
    std::printf("\n-- Light --\n");

    fm::VolumetricLight light;
    CHECK(light.direction == fm::Vec3(0, -1, 0));
    CHECK(light.color == fm::Vec3(1, 1, 0.9f));
    CHECK(near(light.intensity, 1.0f));

    fm::VolumetricLight custom;
    custom.direction = fm::Vec3(1, -0.5f, 0);
    custom.color = fm::Vec3(1, 0.5f, 0.3f);
    custom.intensity = 2.0f;
    CHECK(custom.direction == fm::Vec3(1, -0.5f, 0));
    CHECK(custom.color == fm::Vec3(1, 0.5f, 0.3f));
    CHECK(near(custom.intensity, 2.0f));
}

// ============================================================================
// Test: VolumetricDensityField — uniform density
// ============================================================================
static void test_density_uniform() {
    std::printf("\n-- Density: Uniform --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.2f;
    cfg.enableNoise = false;
    cfg.densityFalloff = 0.0f;
    fm::VolumetricDensityField field(cfg);

    // Uniform density everywhere.
    CHECK(near(field.sample(0, 0, 0), 0.2f));
    CHECK(near(field.sample(10, 10, 10), 0.2f));
    CHECK(near(field.sample(-5, 3, 7), 0.2f));

    // Extinction coefficient = scattering + absorption.
    CHECK(near(field.extinctionCoefficient(), 0.8f));  // 0.8 + 0.0
}

// ============================================================================
// Test: VolumetricDensityField — distance falloff
// ============================================================================
static void test_density_falloff() {
    std::printf("\n-- Density: Falloff --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 1.0f;
    cfg.densityFalloff = 0.1f;
    cfg.enableNoise = false;
    fm::VolumetricDensityField field(cfg);

    // At origin: density = 1.0 (no falloff).
    CHECK(near(field.sample(0, 0, 0), 1.0f));

    // At distance 10: density = exp(-0.1*10) = exp(-1) ≈ 0.368.
    float d = field.sample(10, 0, 0);
    CHECK(near(d, std::exp(-1.0f), 0.01f));

    // At distance 20: density = exp(-2) ≈ 0.135.
    d = field.sample(20, 0, 0);
    CHECK(near(d, std::exp(-2.0f), 0.01f));

    // Density should decrease with distance.
    CHECK(field.sample(0, 0, 0) > field.sample(10, 0, 0));
    CHECK(field.sample(10, 0, 0) > field.sample(20, 0, 0));
}

// ============================================================================
// Test: VolumetricDensityField — cloud layer
// ============================================================================
static void test_density_cloud() {
    std::printf("\n-- Density: Cloud Layer --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 1.0f;
    cfg.cloudHeight = 10.0f;
    cfg.cloudThickness = 2.0f;
    cfg.enableNoise = false;
    cfg.densityFalloff = 0.0f;
    fm::VolumetricDensityField field(cfg);

    // At cloud center (y=10): full density.
    CHECK(near(field.sample(0, 10, 0), 1.0f));

    // At cloud edge (y=12): falloff = 1 - 2/2 = 0, so density = 0.
    CHECK(near(field.sample(0, 12, 0), 0.0f));

    // Below cloud (y=0): falloff = 1 - 10/2 = -4, clamped to 0.
    CHECK(near(field.sample(0, 0, 0), 0.0f));

    // isInCloudLayer.
    CHECK(field.isInCloudLayer(10.0f));
    CHECK(field.isInCloudLayer(11.0f));
    CHECK(!field.isInCloudLayer(13.0f));
    CHECK(!field.isInCloudLayer(0.0f));
}

// ============================================================================
// Test: VolumetricDensityField — noise density
// ============================================================================
static void test_density_noise() {
    std::printf("\n-- Density: Noise --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 1.0f;
    cfg.enableNoise = true;
    cfg.noiseScale = 1.0f;
    cfg.noiseOctaves = 4;
    cfg.noiseSeed = 42;
    cfg.cloudHeight = 0.0f;  // no cloud layer
    fm::VolumetricDensityField field(cfg);

    // Noise density should be in [0, density].
    float d = field.sample(0, 0, 0);
    CHECK(d >= 0.0f && d <= 1.0f);

    // Same position, same seed → same density.
    fm::VolumetricDensityField field2(cfg);
    CHECK(near(field2.sample(0, 0, 0), d, 0.001f));

    // Different seed → different density.
    cfg.noiseSeed = 100;
    fm::VolumetricDensityField field3(cfg);
    float d3 = field3.sample(0, 0, 0);
    CHECK(near(d3, field.sample(0, 0, 0), 0.001f) == false);
}

// ============================================================================
// Test: Beer-Lambert transmittance
// ============================================================================
static void test_beer_lambert() {
    std::printf("\n-- Beer-Lambert --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.1f;
    cfg.scattering = 0.8f;
    cfg.absorption = 0.0f;
    fm::VolumetricRenderer renderer(cfg);

    // Transmittance through uniform density.
    // extinction = 0.1 * 0.8 = 0.08
    float t = renderer.computeTransmittance(0.1f, 10.0f);
    // exp(-0.08 * 10) = exp(-0.8) ≈ 0.449
    CHECK(near(t, std::exp(-0.8f), 0.001f));

    // Zero density → full transmittance.
    t = renderer.computeTransmittance(0.0f, 100.0f);
    CHECK(near(t, 1.0f));

    // Infinite density → zero transmittance.
    t = renderer.computeTransmittance(1000.0f, 10.0f);
    CHECK(t < 0.01f);

    // Higher density → lower transmittance.
    float t1 = renderer.computeTransmittance(0.1f, 10.0f);
    float t2 = renderer.computeTransmittance(0.2f, 10.0f);
    CHECK(t2 < t1);
}

// ============================================================================
// Test: Raymarch through empty volume
// ============================================================================
static void test_march_empty() {
    std::printf("\n-- March: Empty --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.0f;  // empty volume
    fm::VolumetricRenderer renderer(cfg);

    fm::VolumetricRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 50.0f;

    fm::VolumetricSample sample = renderer.marchRay(ray);

    // No density → no scattered light, full transmittance.
    CHECK(sample.scatteredLight == fm::Vec3(0, 0, 0));
    CHECK(near(sample.transmittance, 1.0f));
    CHECK(sample.hitDensity == false);
    CHECK(sample.steps > 0);
}

// ============================================================================
// Test: Raymarch through dense volume
// ============================================================================
static void test_march_dense() {
    std::printf("\n-- March: Dense --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.5f;
    cfg.scattering = 1.0f;
    cfg.absorption = 0.0f;
    cfg.maxSteps = 32;
    cfg.stepSize = 1.0f;
    fm::VolumetricRenderer renderer(cfg);

    fm::VolumetricLight light;
    light.direction = fm::Vec3(0, -1, 0);
    light.intensity = 1.0f;
    renderer.setLight(light);

    fm::VolumetricRay ray;
    ray.origin = fm::Vec3(0, 5, 0);
    ray.direction = fm::Vec3(0, -1, 0);
    ray.maxDistance = 20.0f;

    fm::VolumetricSample sample = renderer.marchRay(ray);

    // Should hit density.
    CHECK(sample.hitDensity == true);

    // Should have scattered light (light comes from -Y direction).
    CHECK(sample.scatteredLight.y > 0.0f);

    // Transmittance should be less than 1 (extinction).
    CHECK(sample.transmittance < 1.0f);

    // Transmittance should be positive.
    CHECK(sample.transmittance > 0.0f);
}

// ============================================================================
// Test: Raymarch with absorption
// ============================================================================
static void test_march_absorption() {
    std::printf("\n-- March: Absorption --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.5f;
    cfg.scattering = 0.0f;  // no scattering
    cfg.absorption = 1.0f;  // pure absorption
    fm::VolumetricRenderer renderer(cfg);

    fm::VolumetricRay ray;
    ray.origin = fm::Vec3(0, 0, 0);
    ray.direction = fm::Vec3(0, 0, -1);
    ray.maxDistance = 20.0f;

    fm::VolumetricSample sample = renderer.marchRay(ray);

    // With no scattering, no light should be scattered.
    CHECK(sample.scatteredLight == fm::Vec3(0, 0, 0));

    // But transmittance should be reduced by absorption.
    CHECK(sample.transmittance < 1.0f);
    CHECK(sample.transmittance > 0.0f);
}

// ============================================================================
// Test: Raymarch with light direction
// ============================================================================
static void test_march_light_direction() {
    std::printf("\n-- March: Light Direction --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.5f;
    cfg.scattering = 1.0f;
    fm::VolumetricRenderer renderer(cfg);

    // Light from above.
    fm::VolumetricLight lightUp;
    lightUp.direction = fm::Vec3(0, -1, 0);
    renderer.setLight(lightUp);

    fm::VolumetricRay rayUp;
    rayUp.origin = fm::Vec3(0, 5, 0);
    rayUp.direction = fm::Vec3(0, -1, 0);  // looking down (toward light)
    rayUp.maxDistance = 20.0f;

    fm::VolumetricSample sampleUp = renderer.marchRay(rayUp);

    // Light from below.
    fm::VolumetricLight lightDown;
    lightDown.direction = fm::Vec3(0, 1, 0);
    renderer.setLight(lightDown);

    fm::VolumetricRay rayDown;
    rayDown.origin = fm::Vec3(0, 5, 0);
    rayDown.direction = fm::Vec3(0, -1, 0);  // looking down (away from light)
    rayDown.maxDistance = 20.0f;

    fm::VolumetricSample sampleDown = renderer.marchRay(rayDown);

    // Looking toward the light should scatter more light.
    CHECK(sampleUp.scatteredLight.y > sampleDown.scatteredLight.y);
}

// ============================================================================
// Test: Multiple rays
// ============================================================================
static void test_multiple_rays() {
    std::printf("\n-- Multiple Rays --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.3f;
    cfg.scattering = 1.0f;
    cfg.maxSteps = 16;
    fm::VolumetricRenderer renderer(cfg);

    fm::VolumetricLight light;
    light.direction = fm::Vec3(0, -1, 0);
    renderer.setLight(light);

    std::vector<fm::VolumetricRay> rays;
    for (int i = 0; i < 5; ++i) {
        fm::VolumetricRay ray;
        ray.origin = fm::Vec3(i * 2.0f, 5.0f, 0.0f);
        ray.direction = fm::Vec3(0, -1, 0);
        ray.maxDistance = 20.0f;
        rays.push_back(ray);
    }

    std::vector<fm::VolumetricSample> results = renderer.marchRays(rays);
    CHECK(results.size() == 5);

    // All should have scattered light.
    for (const auto& s : results) {
        CHECK(s.hitDensity == true);
        CHECK(s.scatteredLight.y > 0.0f);
    }

    // Stats.
    CHECK(renderer.stats().rayCount == 5);
    CHECK(renderer.stats().totalSteps >= 5 * 16);
}

// ============================================================================
// Test: Grid marching
// ============================================================================
static void test_grid_march() {
    std::printf("\n-- Grid March --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.3f;
    cfg.scattering = 1.0f;
    cfg.maxSteps = 16;
    cfg.stepSize = 1.0f;
    fm::VolumetricRenderer renderer(cfg);

    fm::VolumetricLight light;
    light.direction = fm::Vec3(0, -1, 0);
    renderer.setLight(light);

    // March a 2x2 grid.
    fm::Vec3 origin(0, 5, 0);
    fm::Vec3 right(1, 0, 0);
    fm::Vec3 up(0, 0, 1);
    auto results = renderer.marchGrid(origin, right, up, 2, 2, 1.0f);

    // 4 rays * 4 values (rgb + transmittance) = 16 floats.
    CHECK(results.size() == 16);

    // Each ray should have non-zero scattered light.
    for (std::size_t i = 0; i < results.size(); i += 4) {
        CHECK(results[i + 1] > 0.0f);  // green channel (light has y=1)
    }
}

// ============================================================================
// Test: Stats
// ============================================================================
static void test_stats() {
    std::printf("\n-- Stats --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.3f;
    cfg.scattering = 1.0f;
    fm::VolumetricRenderer renderer(cfg);

    CHECK(renderer.stats().rayCount == 0);
    CHECK(renderer.stats().totalSteps == 0);
    CHECK(near(renderer.stats().minTransmittance, 1.0f));

    fm::VolumetricRay ray;
    ray.origin = fm::Vec3(0, 5, 0);
    ray.direction = fm::Vec3(0, -1, 0);
    ray.maxDistance = 20.0f;

    renderer.marchRay(ray);

    CHECK(renderer.stats().rayCount == 1);
    CHECK(renderer.stats().totalSteps > 0);

    // Reset stats.
    renderer.resetStats();
    CHECK(renderer.stats().rayCount == 0);
    CHECK(renderer.stats().totalSteps == 0);
    CHECK(near(renderer.stats().minTransmittance, 1.0f));
}

// ============================================================================
// Test: Config update
// ============================================================================
static void test_config_update() {
    std::printf("\n-- Config Update --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.1f;
    cfg.maxSteps = 32;
    fm::VolumetricRenderer renderer(cfg);

    CHECK(near(renderer.config().density, 0.1f));
    CHECK(renderer.config().maxSteps == 32);

    fm::VolumetricConfig newCfg = cfg;
    newCfg.density = 0.5f;
    newCfg.maxSteps = 64;
    renderer.setConfig(newCfg);

    CHECK(near(renderer.config().density, 0.5f));
    CHECK(renderer.config().maxSteps == 64);

    // Density field should also update.
    CHECK(near(renderer.density().sample(0, 0, 0), 0.5f));
}

// ============================================================================
// Test: Transmittance decreases with distance
// ============================================================================
static void test_transmittance_distance() {
    std::printf("\n-- Transmittance Distance --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.2f;
    cfg.scattering = 1.0f;
    fm::VolumetricRenderer renderer(cfg);

    // Longer ray through dense volume → lower transmittance.
    fm::VolumetricRay rayShort;
    rayShort.origin = fm::Vec3(0, 0, 0);
    rayShort.direction = fm::Vec3(0, 0, -1);
    rayShort.maxDistance = 10.0f;

    fm::VolumetricRay rayLong;
    rayLong.origin = fm::Vec3(0, 0, 0);
    rayLong.direction = fm::Vec3(0, 0, -1);
    rayLong.maxDistance = 50.0f;

    fm::VolumetricSample sShort = renderer.marchRay(rayShort);
    fm::VolumetricSample sLong = renderer.marchRay(rayLong);

    CHECK(sLong.transmittance < sShort.transmittance);
}

// ============================================================================
// Test: Scattered light increases with density
// ============================================================================
static void test_scatter_density() {
    std::printf("\n-- Scatter Density --\n");

    auto makeRenderer = [](float density) {
        fm::VolumetricConfig cfg;
        cfg.density = density;
        cfg.scattering = 1.0f;
        cfg.maxSteps = 32;
        fm::VolumetricRenderer r(cfg);
        fm::VolumetricLight light;
        light.direction = fm::Vec3(0, -1, 0);
        r.setLight(light);
        return r;
    };

    fm::VolumetricRenderer rLow = makeRenderer(0.1f);
    fm::VolumetricRenderer rHigh = makeRenderer(0.5f);

    fm::VolumetricRay ray;
    ray.origin = fm::Vec3(0, 5, 0);
    ray.direction = fm::Vec3(0, -1, 0);
    ray.maxDistance = 20.0f;

    fm::VolumetricSample sLow = rLow.marchRay(ray);
    fm::VolumetricSample sHigh = rHigh.marchRay(ray);

    // Higher density → more scattered light.
    CHECK(sHigh.scatteredLight.y > sLow.scatteredLight.y);
}

// ============================================================================
// Test: Multiple scattering
// ============================================================================
static void test_multiple_scattering() {
    std::printf("\n-- Multiple Scattering --\n");

    auto makeRenderer = [](bool enable) {
        fm::VolumetricConfig cfg;
        cfg.density = 0.5f;
        cfg.scattering = 1.0f;
        cfg.enableMultipleScattering = enable;
        cfg.multipleScatteringWeight = 0.3f;
        fm::VolumetricRenderer r(cfg);
        fm::VolumetricLight light;
        light.direction = fm::Vec3(0, -1, 0);
        r.setLight(light);
        return r;
    };

    fm::VolumetricRenderer rOff = makeRenderer(false);
    fm::VolumetricRenderer rOn = makeRenderer(true);

    fm::VolumetricRay ray;
    ray.origin = fm::Vec3(0, 5, 0);
    ray.direction = fm::Vec3(0, -1, 0);
    ray.maxDistance = 20.0f;

    fm::VolumetricSample sOff = rOff.marchRay(ray);
    fm::VolumetricSample sOn = rOn.marchRay(ray);

    // Multiple scattering should add extra scattered light.
    CHECK(sOn.scatteredLight.y >= sOff.scatteredLight.y);
}

// ============================================================================
// Test: Phase function in rendering
// ============================================================================
static void test_phase_in_rendering() {
    std::printf("\n-- Phase in Rendering --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 0.5f;
    cfg.scattering = 1.0f;
    // Forward-biased phase (g = 0.8).
    cfg.phase.type = fm::PhaseFunctionType::HenyeyGreenstein;
    cfg.phase.g = 0.8f;
    fm::VolumetricRenderer renderer(cfg);

    fm::VolumetricLight light;
    light.direction = fm::Vec3(0, -1, 0);
    renderer.setLight(light);

    // Ray looking toward light (aligned).
    fm::VolumetricRay rayAligned;
    rayAligned.origin = fm::Vec3(0, 5, 0);
    rayAligned.direction = fm::Vec3(0, -1, 0);
    rayAligned.maxDistance = 20.0f;

    // Ray looking away from light.
    fm::VolumetricRay rayAway;
    rayAway.origin = fm::Vec3(0, 5, 0);
    rayAway.direction = fm::Vec3(0, 1, 0);
    rayAway.maxDistance = 20.0f;

    fm::VolumetricSample sAligned = renderer.marchRay(rayAligned);
    fm::VolumetricSample sAway = renderer.marchRay(rayAway);

    // Forward phase should scatter more light when looking toward light.
    CHECK(sAligned.scatteredLight.y > sAway.scatteredLight.y);
}

// ============================================================================
// Test: Noise density field changes over space
// ============================================================================
static void test_noise_spatial_variation() {
    std::printf("\n-- Noise Spatial Variation --\n");

    fm::VolumetricConfig cfg;
    cfg.density = 1.0f;
    cfg.enableNoise = true;
    cfg.noiseScale = 0.5f;
    cfg.noiseOctaves = 4;
    cfg.noiseSeed = 42;
    cfg.cloudHeight = 0.0f;
    fm::VolumetricDensityField field(cfg);

    // Different positions should generally have different densities.
    float d0 = field.sample(0, 0, 0);
    float d1 = field.sample(1, 0, 0);
    float d2 = field.sample(0, 1, 0);
    float d3 = field.sample(0, 0, 1);

    // At least some should differ (noise is not uniform).
    bool anyDiff = (std::abs(d0 - d1) > 0.01f) ||
                   (std::abs(d0 - d2) > 0.01f) ||
                   (std::abs(d0 - d3) > 0.01f);
    CHECK(anyDiff);

    // All within [0, density].
    CHECK(d0 >= 0.0f && d0 <= 1.0f);
    CHECK(d1 >= 0.0f && d1 <= 1.0f);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    std::printf("=== Step 28r: Volumetric Lighting / Raymarched Fog ===\n");

    test_phase_function();
    test_config();
    test_light();
    test_density_uniform();
    test_density_falloff();
    test_density_cloud();
    test_density_noise();
    test_beer_lambert();
    test_march_empty();
    test_march_dense();
    test_march_absorption();
    test_march_light_direction();
    test_multiple_rays();
    test_grid_march();
    test_stats();
    test_config_update();
    test_transmittance_distance();
    test_scatter_density();
    test_multiple_scattering();
    test_phase_in_rendering();
    test_noise_spatial_variation();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
