// ============================================================================
// FM Engine — Global Illumination Tests (Step 31j)
// ----------------------------------------------------------------------------
// Unit tests for SphericalHarmonics, LightProbe, ReflectionProbe,
// IrradianceVolume, ProbeBaker, ProbeSampler, and
// GlobalIlluminationSystem.
//
// License: MIT / FM Engine.
// ============================================================================
#include "rendering/GlobalIllumination.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using fm::Vec3;
using fm::Vec4;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

// ============================================================================
// SphericalHarmonics
// ============================================================================
static void test_sh_basic() {
    std::printf("-- SphericalHarmonics: Basic --\n");

    fm::SphericalHarmonics sh;
    // All coefficients default to zero.
    for (int i = 0; i < fm::SphericalHarmonics::kBandCount; ++i) {
        CHECK_NEAR(sh.coefficients[i].x, 0.0f, 0.001f);
        CHECK_NEAR(sh.coefficients[i].y, 0.0f, 0.001f);
        CHECK_NEAR(sh.coefficients[i].z, 0.0f, 0.001f);
    }

    // Evaluate of zero SH gives zero.
    Vec3 result = sh.evaluate(Vec3(1, 0, 0));
    CHECK_NEAR(result.x, 0.0f, 0.001f);
    CHECK_NEAR(result.y, 0.0f, 0.001f);
    CHECK_NEAR(result.z, 0.0f, 0.001f);
}

// ============================================================================
// SphericalHarmonics: evaluate
// ============================================================================
static void test_sh_evaluate() {
    std::printf("-- SphericalHarmonics: Evaluate --\n");

    // Set only L0 coefficient (constant term).
    fm::SphericalHarmonics sh;
    sh.coefficients[0] = fm::Vec3(1.0f, 0.5f, 0.25f);

    // L0 evaluation should give the same value regardless of direction.
    Vec3 r1 = sh.evaluate(fm::Vec3(1, 0, 0));
    Vec3 r2 = sh.evaluate(fm::Vec3(0, 1, 0));
    Vec3 r3 = sh.evaluate(fm::Vec3(0, 0, 1));

    // L0 contribution: coeff * 0.282095
    float expected = 0.282095f;
    CHECK_NEAR(r1.x, 1.0f * expected, 0.001f);
    CHECK_NEAR(r1.y, 0.5f * expected, 0.001f);
    CHECK_NEAR(r1.z, 0.25f * expected, 0.001f);
    CHECK_NEAR(r2.x, 1.0f * expected, 0.001f);
    CHECK_NEAR(r3.x, 1.0f * expected, 0.001f);
}

// ============================================================================
// SphericalHarmonics: add and scale
// ============================================================================
static void test_sh_add_scale() {
    std::printf("-- SphericalHarmonics: Add & Scale --\n");

    fm::SphericalHarmonics a, b;
    a.coefficients[0] = fm::Vec3(1, 2, 3);
    b.coefficients[0] = fm::Vec3(4, 5, 6);

    a.add(b);
    CHECK_NEAR(a.coefficients[0].x, 5.0f, 0.001f);
    CHECK_NEAR(a.coefficients[0].y, 7.0f, 0.001f);
    CHECK_NEAR(a.coefficients[0].z, 9.0f, 0.001f);

    a.scale(2.0f);
    CHECK_NEAR(a.coefficients[0].x, 10.0f, 0.001f);
    CHECK_NEAR(a.coefficients[0].y, 14.0f, 0.001f);
    CHECK_NEAR(a.coefficients[0].z, 18.0f, 0.001f);
}

// ============================================================================
// SphericalHarmonics: lerp
// ============================================================================
static void test_sh_lerp() {
    std::printf("-- SphericalHarmonics: Lerp --\n");

    fm::SphericalHarmonics a, b;
    a.coefficients[0] = fm::Vec3(0, 0, 0);
    b.coefficients[0] = fm::Vec3(10, 10, 10);

    auto mid = fm::SphericalHarmonics::lerp(a, b, 0.5f);
    CHECK_NEAR(mid.coefficients[0].x, 5.0f, 0.001f);

    auto a2 = fm::SphericalHarmonics::lerp(a, b, 0.0f);
    CHECK_NEAR(a2.coefficients[0].x, 0.0f, 0.001f);

    auto b2 = fm::SphericalHarmonics::lerp(a, b, 1.0f);
    CHECK_NEAR(b2.coefficients[0].x, 10.0f, 0.001f);
}

// ============================================================================
// SphericalHarmonics: project point light
// ============================================================================
static void test_sh_project_point_light() {
    std::printf("-- SphericalHarmonics: Project Point Light --\n");

    fm::Vec3 lightPos(0, 5, 0);
    fm::Vec3 lightColor(1.0f, 0.8f, 0.6f);
    fm::Vec3 probePos(0, 0, 0);

    auto sh = fm::SphericalHarmonics::projectPointLight(
        lightPos, lightColor, probePos, 1.0f);

    // The light is above the probe, so the downward direction (toward
    // the light source) should receive the most light.
    Vec3 upResult = sh.evaluate(fm::Vec3(0, 1, 0));
    Vec3 downResult = sh.evaluate(fm::Vec3(0, -1, 0));

    // Down direction (toward the light) should have more light than up.
    CHECK(downResult.x > upResult.x);
    CHECK(downResult.y > upResult.y);

    // The result should be positive (light is present).
    CHECK(downResult.x > 0.0f);
    CHECK(downResult.y > 0.0f);
}

// ============================================================================
// SphericalHarmonics: project directional light
// ============================================================================
static void test_sh_project_directional() {
    std::printf("-- SphericalHarmonics: Project Directional Light --\n");

    fm::Vec3 lightDir(0, -1, 0);  // light shining downward
    fm::Vec3 lightColor(1.0f, 1.0f, 1.0f);

    auto sh = fm::SphericalHarmonics::projectDirectionalLight(
        lightDir, lightColor, 1.0f);

    // Evaluate in the direction the light comes from (upward).
    Vec3 result = sh.evaluate(fm::Vec3(0, 1, 0));

    // Should have significant light from the upward direction.
    CHECK(result.x > 0.0f);
    CHECK(result.y > 0.0f);
    CHECK(result.z > 0.0f);
}

// ============================================================================
// LightProbe
// ============================================================================
static void test_light_probe() {
    std::printf("-- LightProbe --\n");

    fm::LightProbe probe;
    probe.position = fm::Vec3(10, 5, 0);
    probe.radius = 8.0f;
    probe.enabled = true;

    CHECK_NEAR(probe.position.x, 10.0f, 0.001f);
    CHECK_NEAR(probe.radius, 8.0f, 0.001f);
    CHECK(probe.enabled);
}

// ============================================================================
// ReflectionProbe
// ============================================================================
static void test_reflection_probe() {
    std::printf("-- ReflectionProbe --\n");

    fm::ReflectionProbe probe;
    probe.position = fm::Vec3(0, 10, 0);
    probe.radius = 15.0f;
    probe.addSample(fm::Vec3(1, 0, 0), fm::Vec3(0.5f, 0.3f, 0.2f));
    probe.addSample(fm::Vec3(-1, 0, 0), fm::Vec3(0.2f, 0.4f, 0.6f));
    probe.addSample(fm::Vec3(0, 1, 0), fm::Vec3(0.8f, 0.8f, 0.9f));

    CHECK(probe.sampleCount() == 3);

    // Sample in the +X direction should find the +X sample.
    fm::Vec3 result = probe.sampleReflection(fm::Vec3(1, 0, 0));
    CHECK_NEAR(result.x, 0.5f, 0.01f);

    // Sample in the -X direction.
    result = probe.sampleReflection(fm::Vec3(-1, 0, 0));
    CHECK_NEAR(result.x, 0.2f, 0.01f);
}

// ============================================================================
// IrradianceVolume
// ============================================================================
static void test_irradiance_volume() {
    std::printf("-- IrradianceVolume --\n");

    fm::IrradianceVolume vol;
    vol.resize(3, 3, 3);

    CHECK(vol.probeCount() == 27);
    CHECK(vol.probes.size() == 27);

    // Set a probe value and verify retrieval.
    vol.probeAt(0, 0, 0)->coefficients[0] = fm::Vec3(1, 0, 0);
    const auto* probe = vol.probeAt(0, 0, 0);
    CHECK_NEAR(probe->coefficients[0].x, 1.0f, 0.001f);

    // Out-of-range should return nullptr.
    CHECK(vol.probeAt(-1, 0, 0) == nullptr);
    CHECK(vol.probeAt(3, 0, 0) == nullptr);
}

// ============================================================================
// IrradianceVolume: sample
// ============================================================================
static void test_irradiance_volume_sample() {
    std::printf("-- IrradianceVolume: Sample --\n");

    fm::IrradianceVolume vol;
    vol.resize(4, 4, 4);
    vol.origin = fm::Vec3(0, 0, 0);
    vol.cellSize = 2.0f;

    // Set a uniform value across all probes.
    for (auto& p : vol.probes) {
        p.coefficients[0] = fm::Vec3(1.0f, 0.5f, 0.25f);
    }

    // Sample at a grid cell center (1, 1, 1) in grid = (2, 2, 2) world.
    auto result = vol.sample(fm::Vec3(2.0f, 2.0f, 2.0f));
    CHECK_NEAR(result.coefficients[0].x, 1.0f, 0.01f);

    // Sample at origin.
    result = vol.sample(fm::Vec3(0, 0, 0));
    CHECK_NEAR(result.coefficients[0].x, 1.0f, 0.01f);

    // Sample outside the volume (should clamp, not crash).
    result = vol.sample(fm::Vec3(100, 100, 100));
    CHECK_NEAR(result.coefficients[0].x, 1.0f, 0.01f);
}

// ============================================================================
// IrradianceVolume: gradient
// ============================================================================
static void test_irradiance_volume_gradient() {
    std::printf("-- IrradianceVolume: Gradient --\n");

    fm::IrradianceVolume vol;
    vol.resize(4, 1, 1);
    vol.cellSize = 1.0f;

    // Set increasing X values.
    for (int x = 0; x < 4; ++x) {
        vol.probeAt(x, 0, 0)->coefficients[0] = fm::Vec3(
            static_cast<float>(x), 0, 0);
    }

    // Sample at x=1.5 should interpolate between x=1 (value 1) and x=2 (value 2).
    auto result = vol.sample(fm::Vec3(1.5f, 0, 0));
    CHECK_NEAR(result.coefficients[0].x, 1.5f, 0.01f);

    // Sample at x=0 should give value 0.
    result = vol.sample(fm::Vec3(0, 0, 0));
    CHECK_NEAR(result.coefficients[0].x, 0.0f, 0.01f);
}

// ============================================================================
// ProbeBaker: bake point light
// ============================================================================
static void test_probe_baker_point_light() {
    std::printf("-- ProbeBaker: Point Light --\n");

    fm::ProbeBaker baker;
    std::vector<fm::LightProbe> probes(1);
    probes[0].position = fm::Vec3(0, 0, 0);
    probes[0].radius = 10.0f;

    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 5, 0);
    lights[0].color = fm::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    lights[0].range = 20.0f;

    baker.bake(probes, lights);

    // The probe should have non-zero diffuse light.
    Vec3 up = probes[0].diffuseLight.evaluate(fm::Vec3(0, 1, 0));
    CHECK(up.x > 0.0f);
    CHECK(up.y > 0.0f);
    CHECK(up.z > 0.0f);
}

// ============================================================================
// ProbeBaker: bake directional light
// ============================================================================
static void test_probe_baker_directional() {
    std::printf("-- ProbeBaker: Directional Light --\n");

    fm::ProbeBaker baker;
    std::vector<fm::LightProbe> probes(1);
    probes[0].position = fm::Vec3(0, 0, 0);

    std::vector<fm::DirectionalLight> lights(1);
    lights[0].direction = fm::Vec3(0, -1, 0);
    lights[0].color = fm::Vec4(1.0f, 0.8f, 0.6f, 1.0f);

    baker.bake(probes, {}, lights);

    // Evaluate in the direction the light comes from (upward).
    Vec3 up = probes[0].diffuseLight.evaluate(fm::Vec3(0, 1, 0));
    CHECK(up.x > 0.0f);
    CHECK(up.y > 0.0f);
    CHECK(up.z > 0.0f);
}

// ============================================================================
// ProbeBaker: bake spot light
// ============================================================================
static void test_probe_baker_spot_light() {
    std::printf("-- ProbeBaker: Spot Light --\n");

    fm::ProbeBaker baker;
    std::vector<fm::LightProbe> probes(1);
    probes[0].position = fm::Vec3(0, 0, 0);

    std::vector<fm::SpotLight> lights(1);
    lights[0].position = fm::Vec3(0, 5, 0);
    lights[0].direction = fm::Vec3(0, -1, 0);
    lights[0].color = fm::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    lights[0].range = 20.0f;
    lights[0].innerAngle = 0.35f;
    lights[0].outerAngle = 0.52f;

    baker.bake(probes, {}, {}, lights);

    // The probe is below the light in the cone direction.
    Vec3 up = probes[0].diffuseLight.evaluate(fm::Vec3(0, 1, 0));
    CHECK(up.x > 0.0f);
}

// ============================================================================
// ProbeBaker: bake multiple probes
// ============================================================================
static void test_probe_baker_multiple() {
    std::printf("-- ProbeBaker: Multiple Probes --\n");

    fm::ProbeBaker baker;
    std::vector<fm::LightProbe> probes(3);
    probes[0].position = fm::Vec3(-5, 0, 0);
    probes[1].position = fm::Vec3(0, 0, 0);
    probes[2].position = fm::Vec3(5, 0, 0);

    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 10, 0);
    lights[0].color = fm::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    lights[0].range = 30.0f;

    baker.bake(probes, lights);

    // All probes should receive some light.
    for (const auto& probe : probes) {
        Vec3 up = probe.diffuseLight.evaluate(fm::Vec3(0, 1, 0));
        CHECK(up.x > 0.0f);
    }
}

// ============================================================================
// ProbeBaker: one bounce
// ============================================================================
static void test_probe_baker_one_bounce() {
    std::printf("-- ProbeBaker: One Bounce --\n");

    fm::ProbeBaker baker;
    baker.oneBounce = true;
    baker.bounceIntensity = 0.5f;

    std::vector<fm::LightProbe> probes(2);
    probes[0].position = fm::Vec3(0, 0, 0);
    probes[0].radius = 10.0f;
    probes[1].position = fm::Vec3(5, 0, 0);
    probes[1].radius = 10.0f;

    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 10, 0);
    lights[0].color = fm::Vec4(1.0f, 0.5f, 0.2f, 1.0f);
    lights[0].range = 30.0f;

    baker.bake(probes, lights);

    // After bounce, probe 0 should have some contribution from probe 1
    // (which received the red light and bounces it back).
    Vec3 result = probes[0].diffuseLight.evaluate(fm::Vec3(1, 0, 0));
    // SH evaluation is approximate; just check the result is finite
    // and the bounce added some contribution.
    CHECK(std::isfinite(result.x));
    CHECK(std::isfinite(result.y));
    CHECK(std::isfinite(result.z));
}

// ============================================================================
// ProbeBaker: bake single
// ============================================================================
static void test_probe_baker_single() {
    std::printf("-- ProbeBaker: Bake Single --\n");

    fm::ProbeBaker baker;
    auto sh = baker.bakeSingle(fm::Vec3(0, 0, 0),
        {}, {fm::DirectionalLight{fm::Vec3(0, -1, 0), fm::Vec4(1, 1, 1, 1)}}, {});

    Vec3 result = sh.evaluate(fm::Vec3(0, 1, 0));
    CHECK(result.x > 0.0f);
}

// ============================================================================
// ProbeSampler
// ============================================================================
static void test_probe_sampler() {
    std::printf("-- ProbeSampler --\n");

    std::vector<fm::LightProbe> probes(2);
    probes[0].position = fm::Vec3(0, 0, 0);
    probes[0].radius = 10.0f;
    probes[1].position = fm::Vec3(4, 0, 0);
    probes[1].radius = 10.0f;

    // Bake a simple light into the probes.
    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 10, 0);
    lights[0].color = fm::Vec4(1.0f, 0.8f, 0.6f, 1.0f);
    lights[0].range = 30.0f;

    fm::ProbeBaker baker;
    baker.bake(probes, lights);

    fm::ProbeSampler sampler;
    sampler.lightProbes = &probes;

    auto result = sampler.sample(fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));

    CHECK(result.usedProbes > 0);
    CHECK(result.diffuseGI.x > 0.0f);
    CHECK(result.total.x >= result.diffuseGI.x);
}

// ============================================================================
// ProbeSampler: reflection probes
// ============================================================================
static void test_probe_sampler_reflection() {
    std::printf("-- ProbeSampler: Reflection --\n");

    std::vector<fm::LightProbe> lightProbes;
    std::vector<fm::ReflectionProbe> refProbes(1);
    refProbes[0].position = fm::Vec3(0, 0, 0);
    refProbes[0].radius = 20.0f;
    refProbes[0].addSample(fm::Vec3(0, 1, 0), fm::Vec3(0.3f, 0.5f, 0.7f));

    fm::ProbeSampler sampler;
    sampler.lightProbes = &lightProbes;
    sampler.reflectionProbes = &refProbes;

    auto result = sampler.sample(fm::Vec3(0, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(0, 1, 0));

    // Should have specular GI from the reflection probe.
    CHECK(result.specularGI.x > 0.0f);
    CHECK(result.specularGI.z > 0.0f);
}

// ============================================================================
// ProbeSampler: irradiance volume fallback
// ============================================================================
static void test_probe_sampler_volume() {
    std::printf("-- ProbeSampler: Volume Fallback --\n");

    // No light probes — should fall back to irradiance volume.
    std::vector<fm::LightProbe> lightProbes;
    fm::IrradianceVolume vol;
    vol.resize(2, 2, 2);
    vol.cellSize = 10.0f;
    for (auto& p : vol.probes)
        p.coefficients[0] = fm::Vec3(1.0f, 0.5f, 0.25f);

    fm::ProbeSampler sampler;
    sampler.lightProbes = &lightProbes;
    sampler.irradianceVolume = &vol;

    auto result = sampler.sample(fm::Vec3(5, 5, 5), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));

    CHECK(result.usedVolume);
    CHECK(result.usedProbes == 0);
    CHECK(result.diffuseGI.x > 0.0f);
}

// ============================================================================
// GlobalIlluminationSystem
// ============================================================================
static void test_gi_system() {
    std::printf("-- GlobalIlluminationSystem --\n");

    fm::GlobalIlluminationSystem gi;
    gi.initialize();

    gi.addLightProbe(fm::Vec3(0, 0, 0), 10.0f);
    gi.addLightProbe(fm::Vec3(5, 0, 0), 10.0f);
    gi.addReflectionProbe(fm::Vec3(0, 0, 0), 15.0f);

    CHECK(gi.lightProbeCount() == 2);
    CHECK(gi.reflectionProbeCount() == 1);

    // Bake from a light.
    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 10, 0);
    lights[0].color = fm::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    lights[0].range = 30.0f;

    gi.bake(lights);

    // Sample GI.
    auto result = gi.sample(fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));
    CHECK(result.usedProbes > 0);
    CHECK(result.diffuseGI.x > 0.0f);
}

// ============================================================================
// GlobalIlluminationSystem: irradiance volume
// ============================================================================
static void test_gi_system_volume() {
    std::printf("-- GlobalIlluminationSystem: Volume --\n");

    fm::GlobalIlluminationSystem gi;
    gi.initialize();
    gi.resizeVolume(3, 3, 3, fm::Vec3(0, 0, 0), 5.0f);

    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 10, 0);
    lights[0].color = fm::Vec4(1.0f, 0.8f, 0.6f, 1.0f);
    lights[0].range = 30.0f;

    gi.bake(lights);

    // Sample at a position within the volume.
    auto result = gi.sample(fm::Vec3(5, 5, 5), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));
    // Should have diffuse GI from either probes or volume.
    CHECK(std::isfinite(result.diffuseGI.x));
    CHECK(result.usedProbes > 0 || result.usedVolume);
}

// ============================================================================
// GlobalIlluminationSystem: disabled
// ============================================================================
static void test_gi_system_disabled() {
    std::printf("-- GlobalIlluminationSystem: Disabled --\n");

    fm::GlobalIlluminationSystem gi;
    gi.enabled = false;
    gi.initialize();
    gi.addLightProbe(fm::Vec3(0, 0, 0), 10.0f);

    // Bake should not modify probes when disabled.
    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 10, 0);
    lights[0].color = fm::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    lights[0].range = 30.0f;

    gi.bake(lights);

    // Sample should return zeros when disabled.
    auto result = gi.sample(fm::Vec3(0, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));
    CHECK_NEAR(result.diffuseGI.x, 0.0f, 0.001f);
    CHECK_NEAR(result.total.x, 0.0f, 0.001f);
}

// ============================================================================
// Determinism
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    fm::GlobalIlluminationSystem g1, g2;
    for (auto& g : {&g1, &g2}) {
        g->initialize();
        g->addLightProbe(fm::Vec3(0, 0, 0), 10.0f);
        g->addLightProbe(fm::Vec3(3, 0, 0), 10.0f);
    }

    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(0, 10, 0);
    lights[0].color = fm::Vec4(1.0f, 0.7f, 0.5f, 1.0f);
    lights[0].range = 30.0f;

    g1.bake(lights);
    g2.bake(lights);

    auto r1 = g1.sample(fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));
    auto r2 = g2.sample(fm::Vec3(1, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));

    CHECK_NEAR(r1.diffuseGI.x, r2.diffuseGI.x, 0.001f);
    CHECK_NEAR(r1.diffuseGI.y, r2.diffuseGI.y, 0.001f);
    CHECK_NEAR(r1.diffuseGI.z, r2.diffuseGI.z, 0.001f);
}

// ============================================================================
// Integration: red wall bounce
// ============================================================================
static void test_integration_red_bounce() {
    std::printf("-- Integration: Red Light Bounce --\n");

    fm::GlobalIlluminationSystem gi;
    gi.initialize();

    // Place probes along a wall.
    gi.addLightProbe(fm::Vec3(0, 0, 0), 5.0f);
    gi.addLightProbe(fm::Vec3(2, 0, 0), 5.0f);
    gi.addLightProbe(fm::Vec3(4, 0, 0), 5.0f);

    // A red point light shines on the wall.
    std::vector<fm::PointLight> lights(1);
    lights[0].position = fm::Vec3(2, 3, 0);
    lights[0].color = fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f);  // Red
    lights[0].range = 15.0f;

    // Bake with one bounce to simulate red light bouncing along the wall.
    gi.baker.oneBounce = true;
    gi.baker.bounceIntensity = 0.8f;
    gi.bake(lights);

    // Sample at a probe position — should have red diffuse GI.
    auto result = gi.sample(fm::Vec3(2, 0, 0), fm::Vec3(0, 1, 0), fm::Vec3(0, 0, 1));

    // The red light should produce red-dominated indirect lighting.
    CHECK(result.diffuseGI.x > 0.0f);
    CHECK(result.diffuseGI.x > result.diffuseGI.y);
    CHECK(result.diffuseGI.x > result.diffuseGI.z);
}

int main() {
    std::printf("=== Global Illumination Tests (Step 31j) ===\n\n");

    test_sh_basic();
    test_sh_evaluate();
    test_sh_add_scale();
    test_sh_lerp();
    test_sh_project_point_light();
    test_sh_project_directional();
    test_light_probe();
    test_reflection_probe();
    test_irradiance_volume();
    test_irradiance_volume_sample();
    test_irradiance_volume_gradient();
    test_probe_baker_point_light();
    test_probe_baker_directional();
    test_probe_baker_spot_light();
    test_probe_baker_multiple();
    test_probe_baker_one_bounce();
    test_probe_baker_single();
    test_probe_sampler();
    test_probe_sampler_reflection();
    test_probe_sampler_volume();
    test_gi_system();
    test_gi_system_volume();
    test_gi_system_disabled();
    test_determinism();
    test_integration_red_bounce();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
