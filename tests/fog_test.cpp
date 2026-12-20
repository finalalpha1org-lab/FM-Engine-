// ============================================================================
// FM Engine — Fog System Test (Step 27i)
// ----------------------------------------------------------------------------
// Tests the Fog class: fog factor computation for all three models
// (Linear, Exponential, ExponentialSquared), color application,
// alpha fading, uniform packing, enable/disable, and defaults.
// ============================================================================

#include "rendering/Fog.h"

#include <cmath>
#include <cstdio>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static void test_defaults() {
    SECTION("Fog: Defaults");
    fm::Fog fog;
    CHECK(fog.type() == fm::FogType::Linear, "Default type is Linear");
    CHECK(fog.color() == fm::Vec3(0.8f, 0.8f, 0.9f), "Default color");
    CHECK(fog.linearStart() == 10.0f, "Default linear start = 10");
    CHECK(fog.linearEnd() == 100.0f, "Default linear end = 100");
    CHECK(fog.density() == 0.02f, "Default density = 0.02");
    CHECK(fog.enabled(), "Default enabled = true");
}

static void test_type_setters() {
    SECTION("Fog: Type Setters");
    fm::Fog fog;
    fog.setType(fm::FogType::Exponential);
    CHECK(fog.type() == fm::FogType::Exponential, "Type set to Exponential");

    fog.setType(fm::FogType::ExponentialSquared);
    CHECK(fog.type() == fm::FogType::ExponentialSquared, "Type set to ExponentialSquared");

    fog.setType(fm::FogType::Linear);
    CHECK(fog.type() == fm::FogType::Linear, "Type set to Linear");
}

static void test_color_setters() {
    SECTION("Fog: Color Setters");
    fm::Fog fog;
    fog.setColor(fm::Vec3(1.0f, 0.5f, 0.2f));
    CHECK(fog.color() == fm::Vec3(1.0f, 0.5f, 0.2f), "setColor Vec3");

    fog.setColor(0.1f, 0.2f, 0.3f);
    CHECK(fog.color() == fm::Vec3(0.1f, 0.2f, 0.3f), "setColor rgb");
}

static void test_linear_range() {
    SECTION("Fog: Linear Range");
    fm::Fog fog;
    fog.setLinearRange(20.0f, 80.0f);
    CHECK(fog.linearStart() == 20.0f, "Linear start set");
    CHECK(fog.linearEnd() == 80.0f, "Linear end set");
}

static void test_density_setter() {
    SECTION("Fog: Density Setter");
    fm::Fog fog;
    fog.setDensity(0.05f);
    CHECK(fog.density() == 0.05f, "Density set");
}

static void test_linear_factor() {
    SECTION("Fog: Linear Factor");
    fm::Fog fog(fm::FogType::Linear);
    fog.setLinearRange(10.0f, 100.0f);

    CHECK(fog.computeFactor(0.0f) == 0.0f, "Distance 0 = no fog");
    CHECK(fog.computeFactor(10.0f) == 0.0f, "Distance at start = no fog");
    CHECK(fog.computeFactor(55.0f) > 0.4f && fog.computeFactor(55.0f) < 0.6f,
          "Distance at midpoint = ~0.5");
    CHECK(fog.computeFactor(100.0f) == 1.0f, "Distance at end = full fog");
    CHECK(fog.computeFactor(150.0f) == 1.0f, "Distance beyond end = full fog");
    CHECK(fog.computeFactor(5.0f) == 0.0f, "Distance before start = no fog");
}

static void test_linear_factor_custom_range() {
    SECTION("Fog: Linear Factor Custom Range");
    fm::Fog fog(fm::FogType::Linear);
    fog.setLinearRange(50.0f, 200.0f);

    CHECK(fog.computeFactor(0.0f) == 0.0f, "Before start = 0");
    CHECK(fog.computeFactor(50.0f) == 0.0f, "At start = 0");
    CHECK(fog.computeFactor(125.0f) > 0.3f && fog.computeFactor(125.0f) < 0.7f,
          "At midpoint = ~0.5");
    CHECK(fog.computeFactor(200.0f) == 1.0f, "At end = 1");
}

static void test_exponential_factor() {
    SECTION("Fog: Exponential Factor");
    fm::Fog fog(fm::FogType::Exponential);
    fog.setDensity(0.02f);

    float f0 = fog.computeFactor(0.0f);
    CHECK(f0 < 0.01f, "Distance 0 = no fog");

    float f50 = fog.computeFactor(50.0f);
    CHECK(f50 > 0.0f && f50 < 1.0f, "Distance 50 = partial fog");

    // exp(-0.02 * 50) = exp(-1) ≈ 0.3679
    float expected = 1.0f - std::exp(-1.0f);
    CHECK(std::fabs(f50 - expected) < 0.001f, "Exponential factor matches 1-exp(-d*density)");

    float f200 = fog.computeFactor(200.0f);
    CHECK(f200 > 0.95f, "Distance 200 = near full fog");
}

static void test_exponential_squared_factor() {
    SECTION("Fog: ExponentialSquared Factor");
    fm::Fog fog(fm::FogType::ExponentialSquared);
    fog.setDensity(0.02f);

    float f0 = fog.computeFactor(0.0f);
    CHECK(f0 < 0.01f, "Distance 0 = no fog");

    // 1 - exp(-(0.02*50)^2) = 1 - exp(-(1)^2) = 1 - exp(-1) ≈ 0.6321
    float expected = 1.0f - std::exp(-1.0f);
    float f50 = fog.computeFactor(50.0f);
    CHECK(std::fabs(f50 - expected) < 0.001f, "Exp2 factor matches 1-exp(-(d*density)^2)");

    float f200 = fog.computeFactor(200.0f);
    CHECK(f200 > 0.95f, "Distance 200 = near full fog");
}

static void test_apply_fog_color() {
    SECTION("Fog: Apply Fog Color");
    fm::Fog fog(fm::FogType::Linear);
    fog.setColor(0.0f, 0.0f, 0.0f);  // black fog
    fog.setLinearRange(0.0f, 100.0f);

    fm::Vec3 color = fog.applyFog(fm::Vec3(1.0f, 0.5f, 0.2f), 0.0f);
    CHECK(color == fm::Vec3(1.0f, 0.5f, 0.2f), "No fog at distance 0");

    color = fog.applyFog(fm::Vec3(1.0f, 0.5f, 0.2f), 100.0f);
    CHECK(color == fm::Vec3(0.0f, 0.0f, 0.0f), "Full fog at distance 100");

    color = fog.applyFog(fm::Vec3(1.0f, 0.5f, 0.2f), 50.0f);
    CHECK(color == fm::Vec3(0.5f, 0.25f, 0.1f), "Half fog at midpoint");
}

static void test_apply_fog_color_white() {
    SECTION("Fog: Apply Fog Color (White)");
    fm::Fog fog(fm::FogType::Exponential);
    fog.setColor(1.0f, 1.0f, 1.0f);  // white fog
    fog.setDensity(0.02f);

    fm::Vec3 color = fog.applyFog(fm::Vec3(1.0f, 0.0f, 0.0f), 0.0f);
    CHECK(color == fm::Vec3(1.0f, 0.0f, 0.0f), "No fog: red stays red");

    // At high distance, color approaches white.
    color = fog.applyFog(fm::Vec3(1.0f, 0.0f, 0.0f), 200.0f);
    CHECK(color.x > 0.9f && color.y > 0.9f && color.z > 0.9f,
          "Far: color approaches fog color");
}

static void test_apply_alpha() {
    SECTION("Fog: Apply Alpha");
    fm::Fog fog(fm::FogType::Linear);
    fog.setLinearRange(0.0f, 100.0f);

    CHECK(fog.applyAlpha(1.0f, 0.0f) == 1.0f, "Alpha at distance 0 = 1.0");
    CHECK(fog.applyAlpha(1.0f, 100.0f) == 0.0f, "Alpha at distance 100 = 0.0");
    CHECK(fog.applyAlpha(0.5f, 50.0f) == 0.25f, "Alpha at midpoint = 0.25");

    // Exponential alpha.
    fm::Fog expFog(fm::FogType::Exponential);
    expFog.setDensity(0.02f);
    float a = expFog.applyAlpha(1.0f, 50.0f);
    CHECK(a > 0.0f && a < 1.0f, "Exp alpha at distance 50 is between 0 and 1");
}

static void test_uniforms_linear() {
    SECTION("Fog: Uniforms Linear");
    fm::Fog fog(fm::FogType::Linear);
    fog.setColor(0.5f, 0.6f, 0.7f);
    fog.setLinearRange(15.0f, 120.0f);

    fm::FogUniforms u = fog.toUniforms();
    CHECK(u.type == static_cast<std::uint32_t>(fm::FogType::Linear), "Type in uniforms");
    CHECK(u.color == fm::Vec4(0.5f, 0.6f, 0.7f, 1.0f), "Color in uniforms");
    CHECK(u.params.x == 15.0f, "Linear start in uniforms");
    CHECK(u.params.y == 120.0f, "Linear end in uniforms");
}

static void test_uniforms_exponential() {
    SECTION("Fog: Uniforms Exponential");
    fm::Fog fog(fm::FogType::Exponential);
    fog.setDensity(0.03f);

    fm::FogUniforms u = fog.toUniforms();
    CHECK(u.type == static_cast<std::uint32_t>(fm::FogType::Exponential), "Type in uniforms");
    CHECK(u.params.x == 0.03f, "Density in uniforms");
}

static void test_uniforms_exponential_squared() {
    SECTION("Fog: Uniforms ExponentialSquared");
    fm::Fog fog(fm::FogType::ExponentialSquared);
    fog.setDensity(0.04f);

    fm::FogUniforms u = fog.toUniforms();
    CHECK(u.type == static_cast<std::uint32_t>(fm::FogType::ExponentialSquared), "Type in uniforms");
    CHECK(u.params.x == 0.04f, "Density in uniforms");
}

static void test_enable_disable() {
    SECTION("Fog: Enable/Disable");
    fm::Fog fog;
    CHECK(fog.enabled(), "Enabled by default");

    fog.setEnabled(false);
    CHECK(!fog.enabled(), "Disabled after setEnabled(false)");

    fog.setEnabled(true);
    CHECK(fog.enabled(), "Re-enabled after setEnabled(true)");
}

static void test_default_factories() {
    SECTION("Fog: Default Factories");
    fm::Fog linear = fm::Fog::linear();
    CHECK(linear.type() == fm::FogType::Linear, "linear() creates Linear fog");
    CHECK(linear.linearStart() == 10.0f, "linear() start = 10");
    CHECK(linear.linearEnd() == 100.0f, "linear() end = 100");

    fm::Fog exp = fm::Fog::exponential();
    CHECK(exp.type() == fm::FogType::Exponential, "exponential() creates Exp fog");
    CHECK(exp.density() == 0.02f, "exponential() density = 0.02");

    fm::Fog exp2 = fm::Fog::exponentialSquared();
    CHECK(exp2.type() == fm::FogType::ExponentialSquared, "exponentialSquared() creates Exp2");
    CHECK(exp2.density() == 0.02f, "exponentialSquared() density = 0.02");
}

static void test_exponential_density_effect() {
    SECTION("Fog: Exponential Density Effect");
    fm::Fog lowDensity(fm::FogType::Exponential);
    lowDensity.setDensity(0.01f);

    fm::Fog highDensity(fm::FogType::Exponential);
    highDensity.setDensity(0.05f);

    float low = lowDensity.computeFactor(100.0f);
    float high = highDensity.computeFactor(100.0f);
    CHECK(high > low, "Higher density = more fog at same distance");

    // Lower density should have less fog at same distance.
    CHECK(low > 0.0f && low < high, "Low density has less fog than high density");
}

static void test_linear_inverted_range() {
    SECTION("Fog: Linear Inverted Range");
    fm::Fog fog(fm::FogType::Linear);
    fog.setLinearRange(100.0f, 10.0f);  // inverted

    // With inverted range, range is negative, so factor should be 1 (full fog).
    CHECK(fog.computeFactor(50.0f) == 1.0f, "Inverted range = full fog");
}

static void test_apply_fog_disabled() {
    SECTION("Fog: Apply Fog When Disabled");
    // The apply functions still compute based on parameters regardless
    // of enabled state — enabled is a flag for the renderer to skip
    // fog processing entirely. The math is always available.
    fm::Fog fog(fm::FogType::Linear);
    fog.setEnabled(false);
    fog.setLinearRange(0.0f, 100.0f);

    // The factor is still computable — the renderer decides to skip.
    CHECK(fog.computeFactor(50.0f) > 0.4f, "Factor still computable when disabled");
}

int main() {
    std::printf("=== Fog System Step 27i ===\n");

    test_defaults();
    test_type_setters();
    test_color_setters();
    test_linear_range();
    test_density_setter();
    test_linear_factor();
    test_linear_factor_custom_range();
    test_exponential_factor();
    test_exponential_squared_factor();
    test_apply_fog_color();
    test_apply_fog_color_white();
    test_apply_alpha();
    test_uniforms_linear();
    test_uniforms_exponential();
    test_uniforms_exponential_squared();
    test_enable_disable();
    test_default_factories();
    test_exponential_density_effect();
    test_linear_inverted_range();
    test_apply_fog_disabled();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
