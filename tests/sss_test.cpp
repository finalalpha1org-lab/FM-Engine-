// ============================================================================
// Step 28t — Subsurface Scattering (SSS) System test
// Tests: SSSConfig, SSSMaterial, SSSProfile, SSSProfileSet,
//        SSSProfiles (prebuilt), SSSLight, SSSInput, SSSResult,
//        SSSRenderer (compute, computeLight, estimateThickness,
//        combineWithDiffuse, getProfileSet).
// ============================================================================
#include <rendering/SSS.h>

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
// Test: SSSConfig
// ============================================================================
static void test_config() {
    std::printf("\n-- Config --\n");

    fm::SSSConfig cfg;
    CHECK(cfg.profileTerms == 4);
    CHECK(near(cfg.defaultScattering, 1.0f));
    CHECK(near(cfg.scale, 1.0f));
    CHECK(cfg.enableThicknessAttenuation == true);
    CHECK(cfg.enableSeparation == true);
    CHECK(near(cfg.separationStrength, 1.0f));
    CHECK(near(cfg.minThickness, 0.01f));
    CHECK(near(cfg.maxThickness, 10.0f));

    fm::SSSConfig custom;
    custom.profileTerms = 8;
    custom.scale = 2.0f;
    custom.enableThicknessAttenuation = false;
    custom.enableSeparation = false;
    custom.separationStrength = 0.5f;
    CHECK(custom.profileTerms == 8);
    CHECK(near(custom.scale, 2.0f));
    CHECK(custom.enableThicknessAttenuation == false);
    CHECK(custom.enableSeparation == false);
    CHECK(near(custom.separationStrength, 0.5f));
}

// ============================================================================
// Test: SSSMaterial
// ============================================================================
static void test_material() {
    std::printf("\n-- Material --\n");

    fm::SSSMaterial m;
    CHECK(near(m.scatteringColor.x, 1.0f));
    CHECK(near(m.scatteringColor.y, 0.8f));
    CHECK(near(m.scatteringColor.z, 0.6f));
    CHECK(near(m.scatteringCoeff, 1.0f));
    CHECK(near(m.absorptionCoeff, 0.1f));
    CHECK(near(m.roughness, 0.5f));
    CHECK(near(m.thickness, 1.0f));
    CHECK(near(m.translucency, 0.5f));
    CHECK(m.enabled == true);

    // Extinction = scattering + absorption.
    CHECK(near(m.extinction(), 1.1f));

    fm::SSSMaterial custom;
    custom.scatteringColor = fm::Vec3(0.5f, 0.3f, 0.2f);
    custom.scatteringCoeff = 2.0f;
    custom.absorptionCoeff = 0.3f;
    custom.translucency = 0.8f;
    custom.enabled = false;
    CHECK(custom.scatteringColor == fm::Vec3(0.5f, 0.3f, 0.2f));
    CHECK(near(custom.scatteringCoeff, 2.0f));
    CHECK(near(custom.absorptionCoeff, 0.3f));
    CHECK(near(custom.translucency, 0.8f));
    CHECK(custom.enabled == false);
    CHECK(near(custom.extinction(), 2.3f));
}

// ============================================================================
// Test: SSSProfile
// ============================================================================
static void test_profile() {
    std::printf("\n-- Profile --\n");

    fm::SSSProfile p;
    p.scatteringCoeff = 1.0f;
    p.weights = {0.2f, 0.3f, 0.25f, 0.15f, 0.1f};

    CHECK(near(p.scatteringCoeff, 1.0f));
    CHECK(p.termCount() == 5);

    // Evaluate at cosTheta = 1 (light and view aligned).
    float val = p.evaluate(1.0f);
    CHECK(near(val, 0.2f + 0.3f + 0.25f + 0.15f + 0.1f));

    // Evaluate at cosTheta = 0 (perpendicular).
    val = p.evaluate(0.0f);
    CHECK(near(val, 0.2f));  // only the first term contributes

    // Evaluate at cosTheta = -1.
    val = p.evaluate(-1.0f);
    CHECK(near(val, 0.2f - 0.3f + 0.25f - 0.15f + 0.1f));

    // evaluateAngle.
    val = p.evaluateAngle(0.0f);  // theta = 0 → cosTheta = 1
    CHECK(near(val, 0.2f + 0.3f + 0.25f + 0.15f + 0.1f));

    val = p.evaluateAngle(3.14159265f / 2.0f);  // theta = pi/2 → cosTheta = 0
    CHECK(near(val, 0.2f));
}

// ============================================================================
// Test: SSSProfileSet
// ============================================================================
static void test_profile_set() {
    std::printf("\n-- Profile Set --\n");

    fm::SSSProfileSet set;

    fm::SSSProfile p1;
    p1.scatteringCoeff = 0.5f;
    p1.weights = {0.5f, 0.3f, 0.2f};
    set.addProfile(p1);

    fm::SSSProfile p2;
    p2.scatteringCoeff = 2.0f;
    p2.weights = {0.4f, 0.35f, 0.25f};
    set.addProfile(p2);

    CHECK(set.profileCount() == 2);
    CHECK(!set.empty());

    // Get profile at exact coefficient.
    auto p = set.getProfile(0.5f);
    CHECK(near(p.scatteringCoeff, 0.5f));
    CHECK(near(p.weights[0], 0.5f));

    p = set.getProfile(2.0f);
    CHECK(near(p.scatteringCoeff, 2.0f));
    CHECK(near(p.weights[0], 0.4f));

    // Get profile at intermediate coefficient (interpolated).
    p = set.getProfile(1.25f);
    CHECK(near(p.scatteringCoeff, 1.25f));
    // t = (1.25 - 0.5) / (2.0 - 0.5) = 0.75/1.5 = 0.5
    // weight0 = 0.5*(1-0.5) + 0.4*0.5 = 0.25 + 0.2 = 0.45
    CHECK(near(p.weights[0], 0.45f, 0.01f));

    // Get profile below range.
    p = set.getProfile(0.1f);
    CHECK(near(p.scatteringCoeff, 0.5f));  // clamped to lowest

    // Get profile above range.
    p = set.getProfile(5.0f);
    CHECK(near(p.scatteringCoeff, 2.0f));  // clamped to highest

    // Empty set.
    fm::SSSProfileSet emptySet;
    CHECK(emptySet.empty());
    p = emptySet.getProfile(1.0f);
    CHECK(p.weights.empty());
}

// ============================================================================
// Test: SSSProfiles (prebuilt)
// ============================================================================
static void test_profiles_prebuilt() {
    std::printf("\n-- Profiles Prebuilt --\n");

    // Skin.
    auto skin = fm::SSSProfiles::skin();
    CHECK(skin.profileCount() > 0);
    auto p = skin.getProfile(1.0f);
    CHECK(p.termCount() == 4);

    // Wax.
    auto wax = fm::SSSProfiles::wax();
    CHECK(wax.profileCount() > 0);

    // Jade.
    auto jade = fm::SSSProfiles::jade();
    CHECK(jade.profileCount() > 0);

    // Marble.
    auto marble = fm::SSSProfiles::marble();
    CHECK(marble.profileCount() > 0);

    // Leaf.
    auto leaf = fm::SSSProfiles::leaf();
    CHECK(leaf.profileCount() > 0);

    // Generic.
    auto generic = fm::SSSProfiles::generic();
    CHECK(generic.profileCount() > 0);

    // buildSet.
    auto custom = fm::SSSProfiles::buildSet(0.5f, 3.0f, 5, 4);
    CHECK(custom.profileCount() == 5);
    CHECK(custom.profile(0).scatteringCoeff == 0.5f);
    CHECK(custom.profile(4).scatteringCoeff == 3.0f);

    // buildProfile.
    auto profile = fm::SSSProfiles::buildProfile(1.0f, 4);
    CHECK(near(profile.scatteringCoeff, 1.0f));
    CHECK(profile.termCount() == 4);
    // Weights should be normalized (sum to ~1).
    float sum = 0.0f;
    for (float w : profile.weights) sum += w;
    CHECK(near(sum, 1.0f, 0.01f));
}

// ============================================================================
// Test: SSSLight
// ============================================================================
static void test_light() {
    std::printf("\n-- Light --\n");

    fm::SSSLight light;
    CHECK(light.direction == fm::Vec3(0, -1, 0));
    CHECK(light.color == fm::Vec3(1, 1, 0.95f));
    CHECK(near(light.intensity, 1.0f));

    fm::SSSLight custom;
    custom.direction = fm::Vec3(1, -0.5f, 0);
    custom.color = fm::Vec3(1, 0.5f, 0.3f);
    custom.intensity = 2.0f;
    CHECK(custom.direction == fm::Vec3(1, -0.5f, 0));
    CHECK(custom.color == fm::Vec3(1, 0.5f, 0.3f));
    CHECK(near(custom.intensity, 2.0f));
}

// ============================================================================
// Test: SSSRenderer — basic compute
// ============================================================================
static void test_renderer_compute() {
    std::printf("\n-- Renderer Compute --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.surfacePoint = fm::Vec3(0, 0, 0);
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 1.0f;

    fm::SSSMaterial material;
    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);
    light.intensity = 1.0f;

    fm::SSSResult result = renderer.compute(input, material, light);

    CHECK(near(result.cosTheta, 0.0f, 0.01f));  // light and view are perpendicular
    CHECK(result.profileValue > 0.0f);
    CHECK(result.transmittance > 0.0f);
    CHECK(result.transmittance < 1.0f);  // Beer-Lambert attenuation
    CHECK(result.scatteredLight.x > 0.0f);
    CHECK(result.scatteredLight.y > 0.0f);
    CHECK(result.scatteredLight.z > 0.0f);
}

// ============================================================================
// Test: SSSRenderer — disabled material
// ============================================================================
static void test_disabled_material() {
    std::printf("\n-- Disabled Material --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 1.0f;

    fm::SSSMaterial material;
    material.enabled = false;
    fm::SSSLight light;

    fm::SSSResult result = renderer.compute(input, material, light);
    CHECK(result.scatteredLight == fm::Vec3(0, 0, 0));
    CHECK(result.transmittance == 1.0f);
}

// ============================================================================
// Test: SSSRenderer — cosine theta
// ============================================================================
static void test_cos_theta() {
    std::printf("\n-- Cos Theta --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.thickness = 1.0f;

    fm::SSSMaterial material;
    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);

    // Light and view aligned: cosTheta = 1.
    input.viewDir = fm::Vec3(0, -1, 0);
    fm::SSSResult result = renderer.compute(input, material, light);
    CHECK(near(result.cosTheta, 1.0f, 0.01f));

    // Light and view opposite: cosTheta = -1.
    input.viewDir = fm::Vec3(0, 1, 0);
    result = renderer.compute(input, material, light);
    CHECK(near(result.cosTheta, -1.0f, 0.01f));

    // Light and view perpendicular: cosTheta = 0.
    input.viewDir = fm::Vec3(1, 0, 0);
    result = renderer.compute(input, material, light);
    CHECK(near(result.cosTheta, 0.0f, 0.01f));
}

// ============================================================================
// Test: SSSRenderer — thickness attenuation
// ============================================================================
static void test_thickness_attenuation() {
    std::printf("\n-- Thickness Attenuation --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);

    fm::SSSMaterial material;
    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);

    // Thin material: high transmittance.
    input.thickness = 0.1f;
    fm::SSSResult thin = renderer.compute(input, material, light);

    // Thick material: low transmittance.
    input.thickness = 5.0f;
    fm::SSSResult thick = renderer.compute(input, material, light);

    CHECK(thin.transmittance > thick.transmittance);

    // Thickness beyond max should be clamped to maxThickness (10).
    input.thickness = 100.0f;
    fm::SSSResult clamped = renderer.compute(input, material, light);
    // Thickness 50 also clamped to 10, so should equal the 100 result.
    input.thickness = 50.0f;
    fm::SSSResult clamped2 = renderer.compute(input, material, light);
    CHECK(near(clamped.transmittance, clamped2.transmittance, 0.01f));
}

// ============================================================================
// Test: SSSRenderer — scattering color
// ============================================================================
static void test_scattering_color() {
    std::printf("\n-- Scattering Color --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 0.5f;

    fm::SSSMaterial material;
    material.scatteringColor = fm::Vec3(1, 0, 0);  // red
    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);
    light.intensity = 1.0f;

    fm::SSSResult result = renderer.compute(input, material, light);

    // Scattered light should be red-dominant.
    CHECK(result.scatteredLight.x > result.scatteredLight.y);
    CHECK(result.scatteredLight.x > result.scatteredLight.z);
    CHECK(result.scatteredLight.y < 0.01f);  // green ≈ 0
    CHECK(result.scatteredLight.z < 0.01f);  // blue ≈ 0
}

// ============================================================================
// Test: SSSRenderer — translucency
// ============================================================================
static void test_translucency() {
    std::printf("\n-- Translucency --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 0.5f;

    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);
    light.intensity = 1.0f;

    // Low translucency.
    fm::SSSMaterial low;
    low.translucency = 0.1f;
    fm::SSSResult rLow = renderer.compute(input, low, light);

    // High translucency.
    fm::SSSMaterial high;
    high.translucency = 0.9f;
    fm::SSSResult rHigh = renderer.compute(input, high, light);

    // Higher translucency → more scattered light.
    CHECK(rHigh.scatteredLight.x > rLow.scatteredLight.x);
    CHECK(rHigh.scatteredLight.y > rLow.scatteredLight.y);
}

// ============================================================================
// Test: SSSRenderer — light intensity
// ============================================================================
static void test_light_intensity() {
    std::printf("\n-- Light Intensity --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 0.5f;

    fm::SSSMaterial material;

    // Low intensity.
    fm::SSSLight lowLight;
    lowLight.direction = fm::Vec3(0, -1, 0);
    lowLight.intensity = 0.5f;
    fm::SSSResult rLow = renderer.compute(input, material, lowLight);

    // High intensity.
    fm::SSSLight highLight;
    highLight.direction = fm::Vec3(0, -1, 0);
    highLight.intensity = 2.0f;
    fm::SSSResult rHigh = renderer.compute(input, material, highLight);

    // Higher intensity → more scattered light.
    CHECK(rHigh.scatteredLight.x > rLow.scatteredLight.x);
}

// ============================================================================
// Test: SSSRenderer — computeLight convenience
// ============================================================================
static void test_compute_light() {
    std::printf("\n-- Compute Light --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 0.5f;

    fm::SSSMaterial material;
    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);

    fm::Vec3 sssLight = renderer.computeLight(input, material, light);
    CHECK(sssLight.x > 0.0f);
    CHECK(sssLight.y > 0.0f);
}

// ============================================================================
// Test: SSSRenderer — estimateThickness
// ============================================================================
static void test_estimate_thickness() {
    std::printf("\n-- Estimate Thickness --\n");

    // Normal incidence: light aligned with -normal.
    fm::Vec3 normal(0, 1, 0);
    fm::Vec3 lightDir(0, -1, 0);
    float t = fm::SSSRenderer::estimateThickness(fm::Vec3(0, 0, 0),
                                                 normal, lightDir, 1.0f);
    // cosAngle = 1 (light opposite to normal), so thickness = 1.0 / 1 = 1.0
    CHECK(near(t, 1.0f, 0.01f));

    // Grazing incidence: light perpendicular to normal.
    lightDir = fm::Vec3(1, 0, 0);
    t = fm::SSSRenderer::estimateThickness(fm::Vec3(0, 0, 0),
                                           normal, lightDir, 1.0f);
    // cosAngle ≈ 0, so thickness = 1.0 / 0.1 = 10.0 (clamped)
    CHECK(t >= 10.0f);

    // Half angle.
    lightDir = fm::Vec3(0, -0.5f, 0.866f);  // 60 degrees from normal
    t = fm::SSSRenderer::estimateThickness(fm::Vec3(0, 0, 0),
                                           normal, lightDir, 2.0f);
    // cosAngle = 0.5, thickness = 2.0 / 0.5 = 4.0
    CHECK(near(t, 4.0f, 0.1f));
}

// ============================================================================
// Test: SSSRenderer — combineWithDiffuse
// ============================================================================
static void test_combine_with_diffuse() {
    std::printf("\n-- Combine With Diffuse --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    fm::SSSResult sss;
    sss.scatteredLight = fm::Vec3(0.2f, 0.1f, 0.05f);

    fm::Vec3 diffuse = fm::Vec3(0.3f, 0.3f, 0.3f);
    fm::Vec3 ambient = fm::Vec3(0.05f, 0.05f, 0.05f);

    fm::Vec3 combined = renderer.combineWithDiffuse(sss, diffuse, ambient);
    CHECK(near(combined.x, 0.3f + 0.2f + 0.05f, 0.01f));
    CHECK(near(combined.y, 0.3f + 0.1f + 0.05f, 0.01f));
    CHECK(near(combined.z, 0.3f + 0.05f + 0.05f, 0.01f));
}

// ============================================================================
// Test: SSSRenderer — getProfileSet
// ============================================================================
static void test_get_profile_set() {
    std::printf("\n-- Get Profile Set --\n");

    // With existing profiles.
    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    auto result = renderer.getProfileSet(fm::SSSMaterial{});
    CHECK(result.profileCount() == profiles.profileCount());

    // Without existing profiles.
    fm::SSSRenderer renderer2(fm::SSSConfig{});
    result = renderer2.getProfileSet(fm::SSSMaterial{});
    CHECK(result.profileCount() > 0);
}

// ============================================================================
// Test: SSSRenderer — config update
// ============================================================================
static void test_config_update() {
    std::printf("\n-- Config Update --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    CHECK(renderer.config().profileTerms == 4);

    fm::SSSConfig newCfg;
    newCfg.profileTerms = 8;
    newCfg.scale = 2.0f;
    renderer.setConfig(newCfg);

    CHECK(renderer.config().profileTerms == 8);
    CHECK(near(renderer.config().scale, 2.0f));

    // Scale should affect the result.
    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 0.5f;

    fm::SSSMaterial material;
    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);

    fm::SSSResult result = renderer.compute(input, material, light);
    CHECK(result.scatteredLight.x > 0.0f);
}

// ============================================================================
// Test: SSSRenderer — profiles update
// ============================================================================
static void test_profiles_update() {
    std::printf("\n-- Profiles Update --\n");

    fm::SSSRenderer renderer;
    CHECK(renderer.profiles().empty());

    auto profiles = fm::SSSProfiles::skin();
    renderer.setProfiles(profiles);
    CHECK(!renderer.profiles().empty());
    CHECK(renderer.profiles().profileCount() == profiles.profileCount());
}

// ============================================================================
// Test: SSSRenderer — separation
// ============================================================================
static void test_separation() {
    std::printf("\n-- Separation --\n");

    auto profiles = fm::SSSProfiles::skin();

    // With separation enabled.
    fm::SSSConfig cfg;
    cfg.enableSeparation = true;
    fm::SSSRenderer renderer(cfg, profiles);

    fm::SSSInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0, -1);
    input.thickness = 0.5f;

    fm::SSSMaterial material;
    material.roughness = 0.8f;
    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);

    fm::SSSResult result = renderer.compute(input, material, light);
    CHECK(result.separationFactor > 0.0f);

    // With separation disabled.
    cfg.enableSeparation = false;
    fm::SSSRenderer renderer2(cfg, profiles);
    result = renderer2.compute(input, material, light);
    CHECK(near(result.separationFactor, 0.0f));
}

// ============================================================================
// Test: SSSRenderer — full pipeline
// ============================================================================
static void test_full_pipeline() {
    std::printf("\n-- Full Pipeline --\n");

    auto profiles = fm::SSSProfiles::skin();
    fm::SSSRenderer renderer(fm::SSSConfig{}, profiles);

    // Simulate a skin fragment with light from above.
    fm::SSSInput input;
    input.surfacePoint = fm::Vec3(0, 1.7f, 0);  // head height
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 0.3f, -1);  // looking slightly down
    input.thickness = 2.0f;  // ear thickness

    fm::SSSMaterial skin;
    skin.scatteringColor = fm::Vec3(1.0f, 0.6f, 0.4f);  // warm skin tone
    skin.scatteringCoeff = 1.5f;
    skin.translucency = 0.6f;

    fm::SSSLight light;
    light.direction = fm::Vec3(0, -1, 0);
    light.intensity = 1.0f;

    fm::SSSResult sss = renderer.compute(input, skin, light);

    // SSS should contribute warm light.
    CHECK(sss.scatteredLight.x > 0.0f);
    CHECK(sss.scatteredLight.x > sss.scatteredLight.z);  // warm (red > blue)

    // Diffuse + SSS + ambient.
    fm::Vec3 diffuse = fm::Vec3(0.2f, 0.15f, 0.1f);
    fm::Vec3 ambient = fm::Vec3(0.05f, 0.05f, 0.05f);
    fm::Vec3 final = renderer.combineWithDiffuse(sss, diffuse, ambient);

    CHECK(final.x > 0.2f);
    CHECK(final.y > 0.15f);
    CHECK(final.z > 0.1f);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    std::printf("=== Step 28t: Subsurface Scattering (SSS) ===\n");

    test_config();
    test_material();
    test_profile();
    test_profile_set();
    test_profiles_prebuilt();
    test_light();
    test_renderer_compute();
    test_disabled_material();
    test_cos_theta();
    test_thickness_attenuation();
    test_scattering_color();
    test_translucency();
    test_light_intensity();
    test_compute_light();
    test_estimate_thickness();
    test_combine_with_diffuse();
    test_get_profile_set();
    test_config_update();
    test_profiles_update();
    test_separation();
    test_full_pipeline();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
