// ============================================================================
// FM Engine — Clear Coat Material System Tests (Step 28z)
// ----------------------------------------------------------------------------
// Tests for the clear coat system: config, materials, inputs, PBR
// helpers (fresnel, distribution, geometry), clear coat layer, base
// color, full shading, clear coat shader, and clear coat renderer.
// ============================================================================

#include "rendering/ClearCoat.h"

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
    fm::ClearCoatConfig cfg;
    CHECK_NEAR(cfg.defaultRoughness, 0.1f, 0.001f, "config default roughness");
    CHECK_NEAR(cfg.defaultF0, 0.04f, 0.001f, "config default f0");
    CHECK_NEAR(cfg.defaultThickness, 1.0f, 0.001f, "config default thickness");
    CHECK(cfg.enableFresnel, "config default fresnel");
    CHECK(cfg.enableThicknessAttenuation, "config default thickness atten");
    CHECK(cfg.enableSpecular, "config default specular");
    CHECK(cfg.enabled, "config default enabled");
}

static void test_config_set() {
    fm::ClearCoatConfig cfg;
    cfg.defaultRoughness = 0.2f;
    cfg.defaultF0 = 0.06f;
    cfg.defaultThickness = 2.0f;
    cfg.enableFresnel = false;
    cfg.enabled = false;

    CHECK_NEAR(cfg.defaultRoughness, 0.2f, 0.001f, "config set roughness");
    CHECK_NEAR(cfg.defaultF0, 0.06f, 0.001f, "config set f0");
    CHECK_NEAR(cfg.defaultThickness, 2.0f, 0.001f, "config set thickness");
    CHECK(!cfg.enableFresnel, "config set fresnel");
    CHECK(!cfg.enabled, "config set enabled");
}

// ============================================================================
// Material tests
// ============================================================================

static void test_material_defaults() {
    fm::ClearCoatMaterial mat;
    CHECK_NEAR(mat.roughness, 0.1f, 0.001f, "material default roughness");
    CHECK_NEAR(mat.f0, 0.04f, 0.001f, "material default f0");
    CHECK_NEAR(mat.thickness, 1.0f, 0.001f, "material default thickness");
    CHECK(mat.enabled, "material default enabled");
    CHECK(mat.enableFresnel, "material default fresnel");
    CHECK(mat.enableSpecular, "material default specular");
}

static void test_material_set() {
    fm::ClearCoatMaterial mat;
    mat.roughness = 0.3f;
    mat.f0 = 0.08f;
    mat.thickness = 3.0f;
    mat.tint = fm::Vec3(0.9f, 0.8f, 0.7f);
    mat.enabled = false;

    CHECK_NEAR(mat.roughness, 0.3f, 0.001f, "material set roughness");
    CHECK_NEAR(mat.f0, 0.08f, 0.001f, "material set f0");
    CHECK_NEAR(mat.thickness, 3.0f, 0.001f, "material set thickness");
    CHECK_NEAR(mat.tint.x, 0.9f, 0.001f, "material set tint x");
    CHECK(!mat.enabled, "material set disabled");
}

static void test_material_create_from_config() {
    fm::ClearCoatConfig cfg;
    cfg.defaultRoughness = 0.25f;
    cfg.defaultF0 = 0.05f;
    cfg.defaultThickness = 1.5f;
    cfg.defaultTint = fm::Vec3(1.0f, 0.9f, 0.8f);

    fm::ClearCoatMaterial mat = fm::ClearCoatShader::createMaterial(cfg);
    CHECK_NEAR(mat.roughness, 0.25f, 0.001f, "create from config roughness");
    CHECK_NEAR(mat.f0, 0.05f, 0.001f, "create from config f0");
    CHECK_NEAR(mat.thickness, 1.5f, 0.001f, "create from config thickness");
}

static void test_material_create_custom() {
    fm::ClearCoatMaterial mat = fm::ClearCoatShader::createMaterial(
        0.15f, 0.04f, 2.0f, fm::Vec3(1.0f, 0.5f, 0.0f));
    CHECK_NEAR(mat.roughness, 0.15f, 0.001f, "create custom roughness");
    CHECK_NEAR(mat.f0, 0.04f, 0.001f, "create custom f0");
    CHECK_NEAR(mat.thickness, 2.0f, 0.001f, "create custom thickness");
    CHECK_NEAR(mat.tint.y, 0.5f, 0.001f, "create custom tint y");
}

// ============================================================================
// PBR helper tests
// ============================================================================

static void test_saturate() {
    CHECK_NEAR(fm::saturate(-0.5f), 0.0f, 0.001f, "saturate negative");
    CHECK_NEAR(fm::saturate(0.5f), 0.5f, 0.001f, "saturate mid");
    CHECK_NEAR(fm::saturate(2.0f), 1.0f, 0.001f, "saturate positive");
}

static void test_fresnel_schlick() {
    // At 0 degrees (facing), fresnel should be F0.
    float f = fm::fresnelSchlick(1.0f, 0.04f);
    CHECK_NEAR(f, 0.04f, 0.001f, "fresnel schlick facing");

    // At 90 degrees (grazing), fresnel should be 1.0.
    f = fm::fresnelSchlick(0.0f, 0.04f);
    CHECK_NEAR(f, 1.0f, 0.001f, "fresnel schlick grazing");
}

static void test_fresnel_schlick_roughness() {
    float f = fm::fresnelSchlickRoughness(1.0f, 0.04f, 0.1f);
    CHECK(f >= 0.0f && f <= 1.0f, "fresnel schlick roughness range");
}

static void test_distribution_ggx() {
    float d = fm::distributionGGX(1.0f, 0.5f);
    CHECK(d > 0.0f, "distribution ggx positive");

    // At grazing angles, should be small.
    float d2 = fm::distributionGGX(0.1f, 0.5f);
    CHECK(d2 < d, "distribution ggx grazing smaller");
}

static void test_geometry_schlick_ggx() {
    float g = fm::geometrySchlickGGX(1.0f, 0.5f);
    CHECK(g > 0.0f, "geometry schlick ggx positive");

    float g2 = fm::geometrySchlickGGX(0.01f, 0.5f);
    CHECK(g2 < g, "geometry schlick ggx grazing smaller");
}

static void test_geometry_smith() {
    float g = fm::geometrySmith(1.0f, 1.0f, 0.5f);
    CHECK(g > 0.0f && g <= 1.0f, "geometry smith range");
}

// ============================================================================
// Input tests
// ============================================================================

static void test_input_defaults() {
    fm::ClearCoatInput input;
    CHECK_NEAR(input.baseColor.x, 0.8f, 0.001f, "input default base color x");
    CHECK_NEAR(input.baseRoughness, 0.5f, 0.001f, "input default base roughness");
    CHECK_NEAR(input.baseMetallic, 0.0f, 0.001f, "input default base metallic");
    CHECK_NEAR(input.normal.y, 1.0f, 0.001f, "input default normal y");
}

// ============================================================================
// Clear coat layer tests
// ============================================================================

static void test_layer_disabled() {
    fm::ClearCoatConfig cfg;
    cfg.enabled = false;
    fm::ClearCoatShader shader(cfg);

    fm::ClearCoatInput input;
    fm::ClearCoatMaterial mat;

    fm::ClearCoatLayer layer = shader.computeLayer(input, mat);
    CHECK(!layer.valid, "layer disabled invalid");
}

static void test_layer_material_disabled() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    fm::ClearCoatMaterial mat;
    mat.enabled = false;

    fm::ClearCoatLayer layer = shader.computeLayer(input, mat);
    CHECK(!layer.valid, "layer material disabled invalid");
}

static void test_layer_valid() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    fm::ClearCoatMaterial mat;

    fm::ClearCoatLayer layer = shader.computeLayer(input, mat);
    CHECK(layer.valid, "layer valid");
    CHECK_NEAR(layer.roughness, mat.roughness, 0.001f, "layer roughness");
    CHECK_NEAR(layer.f0, mat.f0, 0.001f, "layer f0");
}

static void test_layer_fresnel() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    input.viewDir = fm::Vec3(0, 1, 0);  // facing
    input.normal = fm::Vec3(0, 1, 0);

    fm::ClearCoatMaterial mat;
    mat.f0 = 0.04f;

    fm::ClearCoatLayer layer = shader.computeLayer(input, mat);
    CHECK(layer.fresnel >= 0.0f && layer.fresnel <= 1.0f, "layer fresnel range");
    CHECK_NEAR(layer.fresnel, 0.04f, 0.01f, "layer fresnel facing");
}

static void test_layer_fresnel_grazing() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    input.viewDir = fm::Vec3(1, 0, 0);  // grazing
    input.normal = fm::Vec3(0, 1, 0);

    fm::ClearCoatMaterial mat;
    mat.f0 = 0.04f;

    fm::ClearCoatLayer layer = shader.computeLayer(input, mat);
    CHECK(layer.fresnel > 0.5f, "layer fresnel grazing high");
}

static void test_layer_thickness_attenuation() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;

    fm::ClearCoatMaterial thin;
    thin.thickness = 0.1f;
    auto thinLayer = shader.computeLayer(input, thin);

    fm::ClearCoatMaterial thick;
    thick.thickness = 10.0f;
    auto thickLayer = shader.computeLayer(input, thick);

    CHECK(thinLayer.thicknessAtten > thickLayer.thicknessAtten,
          "layer thickness attenuation thin > thick");
}

static void test_layer_thickness_disabled() {
    fm::ClearCoatConfig cfg;
    cfg.enableThicknessAttenuation = false;
    fm::ClearCoatShader shader(cfg);

    fm::ClearCoatInput input;
    fm::ClearCoatMaterial mat;
    mat.thickness = 10.0f;

    fm::ClearCoatLayer layer = shader.computeLayer(input, mat);
    CHECK_NEAR(layer.thicknessAtten, 1.0f, 0.001f, "layer thickness disabled");
}

// ============================================================================
// Base color tests
// ============================================================================

static void test_base_color_facing() {
    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(1.0f, 1.0f, 1.0f);
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);  // light from above
    input.viewDir = fm::Vec3(0, 1, 0);  // camera from above
    input.ambientColor = fm::Vec3(0.0f, 0.0f, 0.0f);

    fm::Vec3 result = fm::ClearCoatShader::computeBaseColor(input);
    // Should be bright (full light).
    CHECK(result.x > 0.5f, "base color facing bright");
}

static void test_base_color_dark() {
    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.2f, 0.2f, 0.2f);
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 0, 1);  // light from the side (no NdotL)
    input.viewDir = fm::Vec3(0, 1, 0);
    input.ambientColor = fm::Vec3(0.0f, 0.0f, 0.0f);

    fm::Vec3 result = fm::ClearCoatShader::computeBaseColor(input);
    // Should be dark (no direct light).
    CHECK(result.x < 0.1f, "base color dark");
}

static void test_base_color_with_ambient() {
    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(1.0f, 1.0f, 1.0f);
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 0, 1);  // no direct light
    input.viewDir = fm::Vec3(0, 1, 0);
    input.ambientColor = fm::Vec3(0.3f, 0.3f, 0.3f);

    fm::Vec3 result = fm::ClearCoatShader::computeBaseColor(input);
    CHECK(result.x > 0.2f, "base color with ambient");
}

// ============================================================================
// Shading tests
// ============================================================================

static void test_shade_disabled() {
    fm::ClearCoatConfig cfg;
    cfg.enabled = false;
    fm::ClearCoatShader shader(cfg);

    fm::ClearCoatInput input;
    fm::ClearCoatMaterial mat;

    fm::ClearCoatResult result = shader.shade(input, mat);
    CHECK(result.valid, "shade disabled valid");
    CHECK_NEAR(result.clearCoatIntensity, 0.0f, 0.001f, "shade disabled intensity");
    // Final color should match base color.
    CHECK_NEAR(result.finalColor.x, result.baseColor.x, 0.001f, "shade disabled matches base");
}

static void test_shade_enabled() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.8f, 0.6f, 0.4f);
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 1, 0);

    fm::ClearCoatMaterial mat;
    mat.roughness = 0.05f;  // very smooth clear coat

    fm::ClearCoatResult result = shader.shade(input, mat);
    CHECK(result.valid, "shade enabled valid");
    CHECK(result.finalColor.x >= 0.0f && result.finalColor.x <= 1.0f, "shade enabled x range");
}

static void test_shade_grazing() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.5f, 0.5f, 0.5f);
    input.normal = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0.9f, 0.1f, 0.0f);  // grazing
    input.lightDir = fm::Vec3(0, 1, 0);

    fm::ClearCoatMaterial mat;

    fm::ClearCoatResult result = shader.shade(input, mat);
    CHECK(result.valid, "shade grazing valid");
    // Grazing angle should produce higher fresnel.
    CHECK(result.fresnel > 0.1f, "shade grazing high fresnel");
}

static void test_shade_rough_coat() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 1, 0);

    fm::ClearCoatMaterial smooth;
    smooth.roughness = 0.01f;
    auto rSmooth = shader.shade(input, smooth);

    fm::ClearCoatMaterial rough;
    rough.roughness = 0.9f;
    auto rRough = shader.shade(input, rough);

    // Smooth clear coat should have higher specular intensity.
    CHECK(rSmooth.clearCoatIntensity >= rRough.clearCoatIntensity,
          "shade rough coat smooth >= rough");
}

static void test_shade_tint() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0.9f, 0.1f, 0.0f);
    input.baseColor = fm::Vec3(0.0f, 0.0f, 0.0f);  // black base
    input.ambientColor = fm::Vec3(0.0f, 0.0f, 0.0f);

    fm::ClearCoatMaterial redTint;
    redTint.tint = fm::Vec3(1.0f, 0.0f, 0.0f);
    redTint.roughness = 0.01f;
    auto rRed = shader.shade(input, redTint);

    fm::ClearCoatMaterial blueTint;
    blueTint.tint = fm::Vec3(0.0f, 0.0f, 1.0f);
    blueTint.roughness = 0.01f;
    auto rBlue = shader.shade(input, blueTint);

    // Red tint should have more red, blue tint more blue.
    CHECK(rRed.finalColor.x > rRed.finalColor.z, "shade tint red");
    CHECK(rBlue.finalColor.z > rBlue.finalColor.x, "shade tint blue");
}

static void test_shade_result_fields() {
    fm::ClearCoatShader shader;
    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.8f, 0.6f, 0.4f);
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 1, 0);

    fm::ClearCoatMaterial mat;

    fm::ClearCoatResult result = shader.shade(input, mat);
    CHECK(result.valid, "result fields valid");
    CHECK(result.baseColor.x > 0.0f, "result base color > 0");
    CHECK(result.clearCoatIntensity >= 0.0f, "result intensity >= 0");
    CHECK(result.finalColor.x >= 0.0f && result.finalColor.x <= 1.0f, "result final range");
}

static void test_get_f0() {
    fm::ClearCoatConfig cfg;
    cfg.defaultF0 = 0.04f;

    fm::ClearCoatMaterial mat;
    mat.f0 = 0.08f;
    CHECK_NEAR(fm::ClearCoatShader::getF0(mat, cfg), 0.08f, 0.001f, "get f0 material");

    fm::ClearCoatMaterial matDefault;
    matDefault.f0 = 0.0f;  // use config default
    CHECK_NEAR(fm::ClearCoatShader::getF0(matDefault, cfg), 0.04f, 0.001f, "get f0 config");
}

static void test_get_roughness() {
    fm::ClearCoatMaterial mat;
    mat.roughness = 0.5f;
    CHECK_NEAR(fm::ClearCoatShader::getRoughness(mat), 0.5f, 0.001f, "get roughness");

    mat.roughness = 2.0f;  // should clamp to 1.0
    CHECK_NEAR(fm::ClearCoatShader::getRoughness(mat), 1.0f, 0.001f, "get roughness clamp");

    mat.roughness = 0.0f;  // should clamp to 0.001
    CHECK_NEAR(fm::ClearCoatShader::getRoughness(mat), 0.001f, 0.001f, "get roughness min");
}

// ============================================================================
// ClearCoatRenderer tests
// ============================================================================

static void test_renderer_default() {
    fm::ClearCoatRenderer renderer;
    CHECK(renderer.config().enabled, "renderer default enabled");
    CHECK(renderer.materialCount() == 0, "renderer default no materials");
}

static void test_renderer_set_config() {
    fm::ClearCoatRenderer renderer;
    fm::ClearCoatConfig cfg;
    cfg.defaultRoughness = 0.3f;
    cfg.enabled = false;
    renderer.setConfig(cfg);
    CHECK_NEAR(renderer.config().defaultRoughness, 0.3f, 0.001f, "renderer set roughness");
    CHECK(!renderer.config().enabled, "renderer set enabled");
}

static void test_renderer_add_material() {
    fm::ClearCoatRenderer renderer;
    int idx = renderer.addMaterial(fm::ClearCoatMaterial{});
    CHECK(idx == 0, "renderer add material index");
    CHECK(renderer.materialCount() == 1, "renderer add material count");
}

static void test_renderer_add_default() {
    fm::ClearCoatRenderer renderer;
    int idx = renderer.addDefaultMaterial();
    CHECK(idx == 0, "renderer add default index");
    CHECK(renderer.materialCount() == 1, "renderer add default count");
}

static void test_renderer_remove_material() {
    fm::ClearCoatRenderer renderer;
    renderer.addMaterial(fm::ClearCoatMaterial{});
    renderer.addMaterial(fm::ClearCoatMaterial{});
    renderer.addMaterial(fm::ClearCoatMaterial{});
    CHECK(renderer.materialCount() == 3, "renderer remove before count");
    renderer.removeMaterial(1);
    CHECK(renderer.materialCount() == 2, "renderer remove after count");
}

static void test_renderer_clear_materials() {
    fm::ClearCoatRenderer renderer;
    renderer.addMaterial(fm::ClearCoatMaterial{});
    renderer.addMaterial(fm::ClearCoatMaterial{});
    renderer.clearMaterials();
    CHECK(renderer.materialCount() == 0, "renderer clear count");
}

static void test_renderer_shade() {
    fm::ClearCoatRenderer renderer;
    renderer.addMaterial(fm::ClearCoatMaterial{});

    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.8f, 0.6f, 0.4f);
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 1, 0);

    fm::ClearCoatResult result = renderer.shade(0, input);
    CHECK(result.valid, "renderer shade valid");
}

static void test_renderer_shade_invalid_index() {
    fm::ClearCoatRenderer renderer;
    fm::ClearCoatInput input;
    fm::ClearCoatResult result = renderer.shade(0, input);
    CHECK(result.valid, "renderer shade invalid index valid");
    CHECK_NEAR(result.clearCoatIntensity, 0.0f, 0.001f, "renderer shade invalid intensity");
}

static void test_renderer_shade_with_material() {
    fm::ClearCoatRenderer renderer;
    fm::ClearCoatInput input;
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 1, 0);

    fm::ClearCoatMaterial mat;
    fm::ClearCoatResult result = renderer.shadeWith(mat, input);
    CHECK(result.valid, "renderer shade with material valid");
}

static void test_renderer_stats() {
    fm::ClearCoatRenderer renderer;
    renderer.addMaterial(fm::ClearCoatMaterial{});
    renderer.addMaterial(fm::ClearCoatMaterial{});

    CHECK(renderer.stats().enabledMaterials == 2, "renderer stats enabled");

    fm::ClearCoatInput input;
    renderer.shade(0, input);
    renderer.shade(1, input);

    CHECK(renderer.stats().shadeCalls == 2, "renderer stats shade calls");
}

static void test_renderer_reset_stats() {
    fm::ClearCoatRenderer renderer;
    renderer.addMaterial(fm::ClearCoatMaterial{});

    fm::ClearCoatInput input;
    renderer.shade(0, input);

    CHECK(renderer.stats().shadeCalls == 1, "renderer reset before");
    renderer.resetStats();
    CHECK(renderer.stats().shadeCalls == 0, "renderer reset after");
}

static void test_renderer_shader_access() {
    fm::ClearCoatRenderer renderer;
    CHECK(renderer.shader().config().enabled, "renderer shader access");
}

// ============================================================================
// Integrated pipeline tests
// ============================================================================

static void test_full_pipeline() {
    fm::ClearCoatRenderer renderer;

    // Add a car-paint material.
    fm::ClearCoatMaterial carPaint;
    carPaint.roughness = 0.05f;  // very smooth
    carPaint.f0 = 0.04f;
    carPaint.thickness = 2.0f;
    carPaint.tint = fm::Vec3(0.9f, 0.9f, 1.0f);
    int idx = renderer.addMaterial(carPaint);

    // Shade from a grazing angle.
    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.8f, 0.1f, 0.1f);  // red base
    input.baseRoughness = 0.4f;
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0.3f, 0.9f, 0.3f).normalized();
    input.viewDir = fm::Vec3(0.8f, 0.2f, 0.0f).normalized();
    input.ambientColor = fm::Vec3(0.1f, 0.1f, 0.12f);

    fm::ClearCoatResult result = renderer.shade(idx, input);

    CHECK(result.valid, "full pipeline valid");
    CHECK(result.finalColor.x >= 0.0f && result.finalColor.x <= 1.0f, "full pipeline x range");
    CHECK(result.fresnel > 0.0f, "full pipeline fresnel > 0");
}

static void test_full_pipeline_disabled() {
    fm::ClearCoatConfig cfg;
    cfg.enabled = false;
    fm::ClearCoatRenderer renderer(cfg);

    renderer.addMaterial(fm::ClearCoatMaterial{});

    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.8f, 0.6f, 0.4f);
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 1, 0);

    fm::ClearCoatResult result = renderer.shade(0, input);
    CHECK(result.valid, "disabled pipeline valid");
    CHECK_NEAR(result.clearCoatIntensity, 0.0f, 0.001f, "disabled pipeline intensity");
}

static void test_clear_coat_adds_specular() {
    // Clear coat should add specular on top of base color.
    fm::ClearCoatShader shader;

    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(0.0f, 0.0f, 0.0f);  // black base
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0.9f, 0.1f, 0.0f).normalized();  // grazing
    input.ambientColor = fm::Vec3(0.0f, 0.0f, 0.0f);

    fm::ClearCoatMaterial mat;
    mat.roughness = 0.01f;  // very smooth

    fm::ClearCoatResult result = shader.shade(input, mat);

    // With clear coat, there should be some specular highlight.
    CHECK(result.finalColor.x > 0.0f, "clear coat adds specular");
}

static void test_thickness_reduces_base() {
    // Thicker clear coat should reduce the base color contribution.
    fm::ClearCoatShader shader;

    fm::ClearCoatInput input;
    input.baseColor = fm::Vec3(1.0f, 0.0f, 0.0f);  // pure red base
    input.normal = fm::Vec3(0, 1, 0);
    input.lightDir = fm::Vec3(0, 1, 0);
    input.viewDir = fm::Vec3(0, 1, 0);  // facing (low fresnel)
    input.ambientColor = fm::Vec3(0.0f, 0.0f, 0.0f);

    fm::ClearCoatMaterial thin;
    thin.thickness = 0.1f;
    auto rThin = shader.shade(input, thin);

    fm::ClearCoatMaterial thick;
    thick.thickness = 10.0f;
    auto rThick = shader.shade(input, thick);

    // Thick should attenuate the base red more.
    CHECK(rThick.finalColor.x <= rThin.finalColor.x,
          "thickness reduces base more");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Clear Coat Material System Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();

    // Material
    std::printf("-- Material --\n");
    test_material_defaults();
    test_material_set();
    test_material_create_from_config();
    test_material_create_custom();

    // PBR helpers
    std::printf("-- PBR Helpers --\n");
    test_saturate();
    test_fresnel_schlick();
    test_fresnel_schlick_roughness();
    test_distribution_ggx();
    test_geometry_schlick_ggx();
    test_geometry_smith();

    // Input
    std::printf("-- Input --\n");
    test_input_defaults();

    // Clear coat layer
    std::printf("-- Clear Coat Layer --\n");
    test_layer_disabled();
    test_layer_material_disabled();
    test_layer_valid();
    test_layer_fresnel();
    test_layer_fresnel_grazing();
    test_layer_thickness_attenuation();
    test_layer_thickness_disabled();

    // Base color
    std::printf("-- Base Color --\n");
    test_base_color_facing();
    test_base_color_dark();
    test_base_color_with_ambient();

    // Shading
    std::printf("-- Shading --\n");
    test_shade_disabled();
    test_shade_enabled();
    test_shade_grazing();
    test_shade_rough_coat();
    test_shade_tint();
    test_shade_result_fields();
    test_get_f0();
    test_get_roughness();

    // Renderer
    std::printf("-- Renderer --\n");
    test_renderer_default();
    test_renderer_set_config();
    test_renderer_add_material();
    test_renderer_add_default();
    test_renderer_remove_material();
    test_renderer_clear_materials();
    test_renderer_shade();
    test_renderer_shade_invalid_index();
    test_renderer_shade_with_material();
    test_renderer_stats();
    test_renderer_reset_stats();
    test_renderer_shader_access();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_full_pipeline_disabled();
    test_clear_coat_adds_specular();
    test_thickness_reduces_base();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
