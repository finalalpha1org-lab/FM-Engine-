// ============================================================================
// FM Engine — Tone Mapping & Color Grading Tests (Step 28x)
// ----------------------------------------------------------------------------
// Tests for the tone mapping and color grading system: config,
// operators (Reinhard, ReinhardExtended, ACES, Uncharted2, Gamma,
// Linear), exposure, white balance, saturation, color grading
// (contrast, saturation, hue, temperature, vignette, tinting),
// luminance, sRGB conversion, and full pipeline.
// ============================================================================

#include "rendering/ToneMapping.h"

#include <cstdio>
#include <cmath>
#include <string>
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
    fm::ToneMappingConfig cfg;
    CHECK(cfg.operator_ == fm::ToneMappingOperator::ACES, "config default operator");
    CHECK_NEAR(cfg.exposure, 1.0f, 0.001f, "config default exposure");
    CHECK_NEAR(cfg.whitePoint, 1.0f, 0.001f, "config default whitePoint");
    CHECK_NEAR(cfg.gamma, 2.2f, 0.001f, "config default gamma");
    CHECK_NEAR(cfg.saturation, 1.0f, 0.001f, "config default saturation");
}

static void test_config_set() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Reinhard;
    cfg.exposure = 2.0f;
    cfg.enableWhiteBalance = true;
    cfg.redGain = 1.2f;

    CHECK(cfg.operator_ == fm::ToneMappingOperator::Reinhard, "config set operator");
    CHECK_NEAR(cfg.exposure, 2.0f, 0.001f, "config set exposure");
    CHECK(cfg.enableWhiteBalance, "config set white balance");
    CHECK_NEAR(cfg.redGain, 1.2f, 0.001f, "config set red gain");
}

static void test_grading_config_defaults() {
    fm::ColorGradingConfig cfg;
    CHECK_NEAR(cfg.contrast, 1.0f, 0.001f, "grade config default contrast");
    CHECK_NEAR(cfg.saturation, 1.0f, 0.001f, "grade config default saturation");
    CHECK_NEAR(cfg.hueShift, 0.0f, 0.001f, "grade config default hue");
    CHECK_NEAR(cfg.temperature, 0.0f, 0.001f, "grade config default temp");
    CHECK_NEAR(cfg.vignetteIntensity, 0.0f, 0.001f, "grade config default vignette");
    CHECK(cfg.enableGrading, "grade config default enabled");
}

static void test_grading_config_set() {
    fm::ColorGradingConfig cfg;
    cfg.contrast = 1.5f;
    cfg.saturation = 0.8f;
    cfg.hueShift = 0.5f;
    cfg.temperature = 0.3f;
    cfg.vignetteIntensity = 0.5f;
    cfg.enableGrading = false;

    CHECK_NEAR(cfg.contrast, 1.5f, 0.001f, "grade config set contrast");
    CHECK_NEAR(cfg.saturation, 0.8f, 0.001f, "grade config set saturation");
    CHECK_NEAR(cfg.hueShift, 0.5f, 0.001f, "grade config set hue");
    CHECK_NEAR(cfg.temperature, 0.3f, 0.001f, "grade config set temp");
    CHECK_NEAR(cfg.vignetteIntensity, 0.5f, 0.001f, "grade config set vignette");
    CHECK(!cfg.enableGrading, "grade config set disabled");
}

// ============================================================================
// Luminance tests
// ============================================================================

static void test_luminance_black() {
    float lum = fm::luminance(fm::Vec3(0, 0, 0));
    CHECK_NEAR(lum, 0.0f, 0.001f, "luminance black");
}

static void test_luminance_white() {
    float lum = fm::luminance(fm::Vec3(1, 1, 1));
    CHECK_NEAR(lum, 1.0f, 0.001f, "luminance white");
}

static void test_luminance_red() {
    float lum = fm::luminance(fm::Vec3(1, 0, 0));
    CHECK_NEAR(lum, 0.2126f, 0.001f, "luminance red");
}

static void test_luminance_green() {
    float lum = fm::luminance(fm::Vec3(0, 1, 0));
    CHECK_NEAR(lum, 0.7152f, 0.001f, "luminance green");
}

// ============================================================================
// sRGB conversion tests
// ============================================================================

static void test_srgb_to_linear() {
    fm::Vec3 lin = fm::sRGBToLinear(fm::Vec3(1.0f, 0.5f, 0.0f));
    CHECK_NEAR(lin.x, 1.0f, 0.001f, "srgb to linear white");
    CHECK_NEAR(lin.y, std::pow(0.5f, 2.2f), 0.001f, "srgb to linear mid");
    CHECK_NEAR(lin.z, 0.0f, 0.001f, "srgb to linear black");
}

static void test_linear_to_srgb() {
    fm::Vec3 srgb = fm::linearToSRGB(fm::Vec3(1.0f, 0.5f, 0.0f));
    CHECK_NEAR(srgb.x, 1.0f, 0.001f, "linear to srgb white");
    CHECK_NEAR(srgb.y, std::pow(0.5f, 1.0f / 2.2f), 0.001f, "linear to srgb mid");
    CHECK_NEAR(srgb.z, 0.0f, 0.001f, "linear to srgb black");
}

static void test_srgb_roundtrip() {
    fm::Vec3 original(0.3f, 0.7f, 0.5f);
    fm::Vec3 roundtrip = fm::linearToSRGB(fm::sRGBToLinear(original));
    CHECK_NEAR(roundtrip.x, original.x, 0.01f, "srgb roundtrip x");
    CHECK_NEAR(roundtrip.y, original.y, 0.01f, "srgb roundtrip y");
    CHECK_NEAR(roundtrip.z, original.z, 0.01f, "srgb roundtrip z");
}

// ============================================================================
// Tone mapping operator tests
// ============================================================================

static void test_reinhard() {
    fm::Vec3 result = fm::ToneMapper::reinhard(fm::Vec3(1.0f, 1.0f, 1.0f));
    CHECK_NEAR(result.x, 0.5f, 0.001f, "reinhard white x");
    CHECK_NEAR(result.y, 0.5f, 0.001f, "reinhard white y");
}

static void test_reinhard_zero() {
    fm::Vec3 result = fm::ToneMapper::reinhard(fm::Vec3(0.0f, 0.0f, 0.0f));
    CHECK_NEAR(result.x, 0.0f, 0.001f, "reinhard zero x");
    CHECK_NEAR(result.y, 0.0f, 0.001f, "reinhard zero y");
}

static void test_reinhard_range() {
    // Reinhard should always produce values in [0, 1].
    fm::Vec3 result = fm::ToneMapper::reinhard(fm::Vec3(100.0f, 100.0f, 100.0f));
    CHECK(result.x >= 0.0f && result.x <= 1.0f, "reinhard range high");
}

static void test_reinhard_extended() {
    fm::Vec3 result = fm::ToneMapper::reinhardExtended(
        fm::Vec3(1.0f, 1.0f, 1.0f), 1.0f);
    CHECK(result.x >= 0.0f && result.x <= 1.0f, "reinhard extended range");
    CHECK(result.x > 0.5f, "reinhard extended > 0.5");
}

static void test_aces() {
    fm::Vec3 result = fm::ToneMapper::aces(fm::Vec3(1.0f, 1.0f, 1.0f));
    CHECK(result.x >= 0.0f && result.x <= 1.0f, "aces range");
    CHECK(result.x < 1.0f, "aces compresses white");
}

static void test_aces_zero() {
    fm::Vec3 result = fm::ToneMapper::aces(fm::Vec3(0.0f, 0.0f, 0.0f));
    CHECK_NEAR(result.x, 0.0f, 0.001f, "aces zero x");
}

static void test_aces_high() {
    // ACES should compress high values.
    fm::Vec3 low = fm::ToneMapper::aces(fm::Vec3(0.5f, 0.5f, 0.5f));
    fm::Vec3 high = fm::ToneMapper::aces(fm::Vec3(5.0f, 5.0f, 5.0f));
    CHECK(high.x > low.x, "aces high > low");
    CHECK(high.x < 5.0f, "aces compresses high");
}

static void test_uncharted2() {
    fm::Vec3 result = fm::ToneMapper::uncharted2(fm::Vec3(1.0f, 1.0f, 1.0f));
    CHECK(result.x >= 0.0f && result.x <= 1.0f, "uncharted2 range");
}

static void test_uncharted2_zero() {
    fm::Vec3 result = fm::ToneMapper::uncharted2(fm::Vec3(0.0f, 0.0f, 0.0f));
    CHECK(result.x >= 0.0f && result.x < 0.01f, "uncharted2 zero near 0");
}

static void test_uncharted2_high() {
    fm::Vec3 result = fm::ToneMapper::uncharted2(fm::Vec3(10.0f, 10.0f, 10.0f));
    CHECK(result.x > 0.0f && result.x <= 1.0f, "uncharted2 high range");
}

static void test_gamma() {
    fm::Vec3 result = fm::ToneMapper::gamma(fm::Vec3(1.0f, 0.25f, 0.0f), 2.2f);
    CHECK_NEAR(result.x, 1.0f, 0.001f, "gamma white");
    CHECK_NEAR(result.y, std::pow(0.25f, 1.0f / 2.2f), 0.001f, "gamma mid");
    CHECK_NEAR(result.z, 0.0f, 0.001f, "gamma black");
}

static void test_linear() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Linear;
    cfg.exposure = 1.0f;
    fm::ToneMapper mapper(cfg);
    // Linear still applies exposure: 1 - exp(-0.5) = 0.393.
    fm::Vec3 result = mapper.apply(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_NEAR(result.x, 1.0f - std::exp(-0.5f), 0.01f, "linear exposure x");
}

// ============================================================================
// Exposure tests
// ============================================================================

static void test_exposure() {
    fm::Vec3 result = fm::ToneMapper::applyExposure(fm::Vec3(1.0f, 1.0f, 1.0f), 1.0f);
    CHECK_NEAR(result.x, 1.0f - std::exp(-1.0f), 0.001f, "exposure x");
}

static void test_exposure_zero() {
    fm::Vec3 result = fm::ToneMapper::applyExposure(fm::Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    CHECK_NEAR(result.x, 0.0f, 0.001f, "exposure zero x");
}

static void test_exposure_high() {
    fm::Vec3 low = fm::ToneMapper::applyExposure(fm::Vec3(1.0f, 1.0f, 1.0f), 0.5f);
    fm::Vec3 high = fm::ToneMapper::applyExposure(fm::Vec3(1.0f, 1.0f, 1.0f), 2.0f);
    CHECK(high.x > low.x, "exposure high > low");
}

// ============================================================================
// ToneMapper tests
// ============================================================================

static void test_mapper_default() {
    fm::ToneMapper mapper;
    CHECK(mapper.config().operator_ == fm::ToneMappingOperator::ACES,
          "mapper default operator");
}

static void test_mapper_set_config() {
    fm::ToneMapper mapper;
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Reinhard;
    cfg.exposure = 1.5f;
    mapper.setConfig(cfg);
    CHECK(mapper.config().operator_ == fm::ToneMappingOperator::Reinhard,
          "mapper set operator");
    CHECK_NEAR(mapper.config().exposure, 1.5f, 0.001f, "mapper set exposure");
}

static void test_mapper_apply() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Reinhard;
    fm::ToneMapper mapper(cfg);
    fm::Vec3 result = mapper.apply(fm::Vec3(1.0f, 1.0f, 1.0f));
    CHECK(result.x >= 0.0f && result.x <= 1.0f, "mapper apply range");
}

static void test_mapper_apply_with_result() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::ACES;
    fm::ToneMapper mapper(cfg);
    fm::ToneMappingResult result = mapper.applyWithResult(fm::Vec3(1.0f, 0.5f, 0.25f));
    CHECK_NEAR(result.original.x, 1.0f, 0.001f, "mapper result original x");
    CHECK(result.op == fm::ToneMappingOperator::ACES, "mapper result operator");
    CHECK(result.mapped.x >= 0.0f && result.mapped.x <= 1.0f, "mapper result mapped range");
    CHECK(result.luminance > 0.0f, "mapper result luminance > 0");
}

static void test_mapper_white_balance() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Linear;
    cfg.exposure = 1.0f;
    cfg.enableWhiteBalance = true;
    cfg.redGain = 1.5f;
    cfg.greenGain = 1.0f;
    cfg.blueGain = 0.8f;
    fm::ToneMapper mapper(cfg);

    fm::Vec3 result = mapper.apply(fm::Vec3(1.0f, 1.0f, 1.0f));
    CHECK(result.x > result.z, "white balance red > blue");
}

static void test_mapper_saturation() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Linear;
    cfg.exposure = 1.0f;
    cfg.saturation = 0.0f;  // fully desaturated
    fm::ToneMapper mapper(cfg);

    fm::Vec3 result = mapper.apply(fm::Vec3(1.0f, 0.0f, 0.0f));
    // Should be fully desaturated (gray).
    CHECK_NEAR(result.x, result.y, 0.001f, "saturation 0 x=y");
    CHECK_NEAR(result.y, result.z, 0.001f, "saturation 0 y=z");
}

static void test_mapper_saturation_boost() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Linear;
    cfg.exposure = 1.0f;
    cfg.saturation = 2.0f;  // boost saturation
    fm::ToneMapper mapper(cfg);

    fm::Vec3 result = mapper.apply(fm::Vec3(1.0f, 0.5f, 0.0f));
    CHECK(result.x > result.y, "saturation boost x > y");
    CHECK(result.y > result.z, "saturation boost y > z");
}

static void test_mapper_clamps() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Linear;
    cfg.exposure = 5.0f;
    fm::ToneMapper mapper(cfg);

    fm::Vec3 result = mapper.apply(fm::Vec3(10.0f, 10.0f, 10.0f));
    CHECK(result.x <= 1.0f, "mapper clamps x");
    CHECK(result.y <= 1.0f, "mapper clamps y");
    CHECK(result.z <= 1.0f, "mapper clamps z");
}

static void test_operator_names() {
    CHECK(std::string(fm::ToneMapper::operatorName(fm::ToneMappingOperator::Reinhard)) == "Reinhard",
          "operator name reinhard");
    CHECK(std::string(fm::ToneMapper::operatorName(fm::ToneMappingOperator::ACES)) == "ACES",
          "operator name aces");
    CHECK(std::string(fm::ToneMapper::operatorName(fm::ToneMappingOperator::Uncharted2)) == "Uncharted2",
          "operator name uncharted2");
    CHECK(std::string(fm::ToneMapper::operatorName(fm::ToneMappingOperator::Gamma)) == "Gamma",
          "operator name gamma");
    CHECK(std::string(fm::ToneMapper::operatorName(fm::ToneMappingOperator::Linear)) == "Linear",
          "operator name linear");
}

// ============================================================================
// Color grading tests
// ============================================================================

static void test_grader_default() {
    fm::ColorGrader grader;
    fm::Vec3 result = grader.grade(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_NEAR(result.x, 0.5f, 0.001f, "grader default no change");
}

static void test_grader_disabled() {
    fm::ColorGradingConfig cfg;
    cfg.enableGrading = false;
    cfg.contrast = 2.0f;
    fm::ColorGrader grader(cfg);
    fm::Vec3 result = grader.grade(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_NEAR(result.x, 0.5f, 0.001f, "grader disabled no change");
}

static void test_grader_contrast() {
    fm::ColorGradingConfig cfg;
    cfg.contrast = 1.5f;
    fm::ColorGrader grader(cfg);

    // Mid-gray should stay roughly the same.
    fm::Vec3 mid = grader.grade(fm::Vec3(0.5f, 0.5f, 0.5f));
    CHECK_NEAR(mid.x, 0.5f, 0.01f, "grader contrast mid");

    // Dark should get darker.
    fm::Vec3 dark = grader.grade(fm::Vec3(0.2f, 0.2f, 0.2f));
    CHECK(dark.x < 0.2f, "grader contrast dark darker");

    // Bright should get brighter.
    fm::Vec3 bright = grader.grade(fm::Vec3(0.8f, 0.8f, 0.8f));
    CHECK(bright.x > 0.8f, "grader contrast bright brighter");
}

static void test_grader_saturation() {
    fm::ColorGradingConfig cfg;
    cfg.saturation = 0.0f;
    fm::ColorGrader grader(cfg);

    fm::Vec3 result = grader.grade(fm::Vec3(1.0f, 0.0f, 0.0f));
    CHECK_NEAR(result.x, result.y, 0.01f, "grader saturation 0 x=y");
    CHECK_NEAR(result.y, result.z, 0.01f, "grader saturation 0 y=z");
}

static void test_grader_hue_shift() {
    fm::ColorGradingConfig cfg;
    cfg.hueShift = 3.14159265f / 2.0f;  // 90 degrees
    fm::ColorGrader grader(cfg);

    fm::Vec3 result = grader.grade(fm::Vec3(1.0f, 0.0f, 0.0f));
    // Red shifted 90 degrees should become green-ish.
    CHECK(result.y > result.x, "grader hue shift red to green");
}

static void test_grader_temperature() {
    fm::ColorGradingConfig cfg;
    cfg.temperature = 0.5f;  // warm
    fm::ColorGrader grader(cfg);

    fm::Vec3 result = grader.grade(fm::Vec3(1.0f, 1.0f, 1.0f));
    CHECK(result.x > result.z, "grader temperature warm red > blue");

    // Cool temperature.
    cfg.temperature = -0.5f;
    fm::ColorGrader grader2(cfg);
    fm::Vec3 result2 = grader2.grade(fm::Vec3(1.0f, 1.0f, 1.0f));
    CHECK(result2.z > result2.x, "grader temperature cool blue > red");
}

static void test_grader_vignette_center() {
    fm::ColorGradingConfig cfg;
    cfg.vignetteIntensity = 0.5f;
    cfg.vignetteRadius = 0.5f;
    fm::ColorGrader grader(cfg);

    float v = grader.applyVignette(0.5f, 0.5f);
    CHECK_NEAR(v, 1.0f, 0.01f, "vignette center no effect");
}

static void test_grader_vignette_corner() {
    fm::ColorGradingConfig cfg;
    cfg.vignetteIntensity = 0.8f;
    cfg.vignetteRadius = 0.5f;
    fm::ColorGrader grader(cfg);

    float v = grader.applyVignette(0.0f, 0.0f);
    CHECK(v < 1.0f, "vignette corner darkened");
    CHECK(v >= 0.0f, "vignette corner not negative");
}

static void test_grader_vignette_disabled() {
    fm::ColorGradingConfig cfg;
    cfg.vignetteIntensity = 0.0f;
    fm::ColorGrader grader(cfg);

    float v = grader.applyVignette(0.0f, 0.0f);
    CHECK_NEAR(v, 1.0f, 0.001f, "vignette disabled no effect");
}

static void test_grader_vignette_with_color() {
    fm::ColorGradingConfig cfg;
    cfg.vignetteIntensity = 0.5f;
    cfg.vignetteRadius = 0.5f;
    fm::ColorGrader grader(cfg);

    fm::Vec3 result = grader.gradeWithVignette(
        fm::Vec3(1.0f, 1.0f, 1.0f), 0.0f, 0.0f);
    CHECK(result.x < 1.0f, "vignette with color darkened");
}

static void test_grader_set_config() {
    fm::ColorGrader grader;
    fm::ColorGradingConfig cfg;
    cfg.contrast = 1.3f;
    cfg.saturation = 1.2f;
    grader.setConfig(cfg);
    CHECK_NEAR(grader.config().contrast, 1.3f, 0.001f, "grader set contrast");
    CHECK_NEAR(grader.config().saturation, 1.2f, 0.001f, "grader set saturation");
}

static void test_grader_shadow_tint() {
    fm::ColorGradingConfig cfg;
    cfg.shadowTint = fm::Vec3(0.8f, 0.2f, 0.2f);  // reddish shadows
    fm::ColorGrader grader(cfg);

    fm::Vec3 result = grader.grade(fm::Vec3(0.1f, 0.1f, 0.1f));
    // Shadows should be tinted toward red.
    CHECK(result.x > result.y, "shadow tint red > green");
}

static void test_grader_highlight_tint() {
    fm::ColorGradingConfig cfg;
    cfg.highlightTint = fm::Vec3(0.2f, 0.2f, 0.8f);  // bluish highlights
    fm::ColorGrader grader(cfg);

    fm::Vec3 result = grader.grade(fm::Vec3(0.9f, 0.9f, 0.9f));
    // Highlights should be tinted toward blue.
    CHECK(result.z > result.x, "highlight tint blue > red");
}

// ============================================================================
// Full pipeline tests
// ============================================================================

static void test_full_pipeline() {
    fm::ToneMappingConfig tmCfg;
    tmCfg.operator_ = fm::ToneMappingOperator::ACES;
    tmCfg.exposure = 1.0f;
    fm::ToneMapper mapper(tmCfg);

    fm::ColorGradingConfig gradCfg;
    gradCfg.contrast = 1.1f;
    gradCfg.saturation = 1.0f;
    fm::ColorGrader grader(gradCfg);

    // HDR color.
    fm::Vec3 hdr(2.0f, 1.5f, 0.8f);

    fm::Vec3 result = mapper.applyWithGrading(hdr, grader, 0.5f, 0.5f);

    CHECK(result.x >= 0.0f && result.x <= 1.0f, "full pipeline x range");
    CHECK(result.y >= 0.0f && result.y <= 1.0f, "full pipeline y range");
    CHECK(result.z >= 0.0f && result.z <= 1.0f, "full pipeline z range");
}

static void test_full_pipeline_with_vignette() {
    fm::ToneMappingConfig tmCfg;
    tmCfg.operator_ = fm::ToneMappingOperator::Reinhard;
    fm::ToneMapper mapper(tmCfg);

    fm::ColorGradingConfig gradCfg;
    gradCfg.vignetteIntensity = 0.6f;
    gradCfg.vignetteRadius = 0.5f;
    fm::ColorGrader grader(gradCfg);

    fm::Vec3 center = mapper.applyWithGrading(fm::Vec3(1.0f, 1.0f, 1.0f), grader, 0.5f, 0.5f);
    fm::Vec3 corner = mapper.applyWithGrading(fm::Vec3(1.0f, 1.0f, 1.0f), grader, 0.0f, 0.0f);

    CHECK(center.x > corner.x, "pipeline vignette center > corner");
}

static void test_tone_mapping_preserves_relative() {
    // Brighter colors should remain brighter after tone mapping.
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::ACES;
    fm::ToneMapper mapper(cfg);

    fm::Vec3 dark = mapper.apply(fm::Vec3(0.1f, 0.1f, 0.1f));
    fm::Vec3 mid = mapper.apply(fm::Vec3(0.5f, 0.5f, 0.5f));
    fm::Vec3 bright = mapper.apply(fm::Vec3(2.0f, 2.0f, 2.0f));

    CHECK(dark.x < mid.x, "preserves relative dark < mid");
    CHECK(mid.x < bright.x, "preserves relative mid < bright");
}

static void test_all_operators_range() {
    // All operators should produce values in [0, 1].
    fm::Vec3 hdr(5.0f, 3.0f, 1.0f);
    auto ops = {
        fm::ToneMappingOperator::Reinhard,
        fm::ToneMappingOperator::ReinhardExtended,
        fm::ToneMappingOperator::ACES,
        fm::ToneMappingOperator::Uncharted2,
        fm::ToneMappingOperator::Gamma,
        fm::ToneMappingOperator::Linear
    };

    for (auto op : ops) {
        fm::ToneMappingConfig cfg;
        cfg.operator_ = op;
        fm::ToneMapper mapper(cfg);
        fm::Vec3 result = mapper.apply(hdr);
        CHECK(result.x >= 0.0f && result.x <= 1.0f, "all operators range x");
        CHECK(result.y >= 0.0f && result.y <= 1.0f, "all operators range y");
        CHECK(result.z >= 0.0f && result.z <= 1.0f, "all operators range z");
    }
}

static void test_tone_mapping_black_preserved() {
    // All operators should preserve black (0,0,0) → ~(0,0,0).
    fm::Vec3 hdr(0.0f, 0.0f, 0.0f);
    auto ops = {
        fm::ToneMappingOperator::Reinhard,
        fm::ToneMappingOperator::ACES,
        fm::ToneMappingOperator::Uncharted2,
        fm::ToneMappingOperator::Gamma,
    };

    for (auto op : ops) {
        fm::ToneMappingConfig cfg;
        cfg.operator_ = op;
        fm::ToneMapper mapper(cfg);
        fm::Vec3 result = mapper.apply(hdr);
        CHECK(result.x < 0.01f, "black preserved x");
        CHECK(result.y < 0.01f, "black preserved y");
        CHECK(result.z < 0.01f, "black preserved z");
    }
}

static void test_exposure_and_mapping() {
    // Higher exposure should produce brighter results.
    fm::ToneMappingConfig lowCfg;
    lowCfg.operator_ = fm::ToneMappingOperator::ACES;
    lowCfg.exposure = 0.5f;
    fm::ToneMapper lowMapper(lowCfg);

    fm::ToneMappingConfig highCfg;
    highCfg.operator_ = fm::ToneMappingOperator::ACES;
    highCfg.exposure = 2.0f;
    fm::ToneMapper highMapper(highCfg);

    fm::Vec3 hdr(0.5f, 0.5f, 0.5f);
    fm::Vec3 low = lowMapper.apply(hdr);
    fm::Vec3 high = highMapper.apply(hdr);

    CHECK(high.x > low.x, "exposure and mapping high > low");
}

static void test_grader_combined() {
    // Combined contrast + saturation + temperature.
    fm::ColorGradingConfig cfg;
    cfg.contrast = 1.2f;
    cfg.saturation = 1.1f;
    cfg.temperature = 0.2f;
    fm::ColorGrader grader(cfg);

    fm::Vec3 result = grader.grade(fm::Vec3(0.5f, 0.4f, 0.3f));
    CHECK(result.x >= 0.0f && result.x <= 1.0f, "grader combined x range");
    CHECK(result.y >= 0.0f && result.y <= 1.0f, "grader combined y range");
}

static void test_tone_mapping_result_fields() {
    fm::ToneMappingConfig cfg;
    cfg.operator_ = fm::ToneMappingOperator::Reinhard;
    fm::ToneMapper mapper(cfg);

    fm::ToneMappingResult result = mapper.applyWithResult(fm::Vec3(1.0f, 2.0f, 3.0f));
    CHECK_NEAR(result.original.x, 1.0f, 0.001f, "result original x");
    CHECK_NEAR(result.original.y, 2.0f, 0.001f, "result original y");
    CHECK_NEAR(result.original.z, 3.0f, 0.001f, "result original z");
    CHECK(result.mapped.x >= 0.0f && result.mapped.x <= 1.0f, "result mapped x range");
    CHECK(result.luminance > 0.0f, "result luminance > 0");
    CHECK(result.mappedLuminance >= 0.0f, "result mapped luminance >= 0");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Tone Mapping & Color Grading Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();
    test_grading_config_defaults();
    test_grading_config_set();

    // Luminance
    std::printf("-- Luminance --\n");
    test_luminance_black();
    test_luminance_white();
    test_luminance_red();
    test_luminance_green();

    // sRGB conversion
    std::printf("-- sRGB Conversion --\n");
    test_srgb_to_linear();
    test_linear_to_srgb();
    test_srgb_roundtrip();

    // Tone mapping operators
    std::printf("-- Tone Mapping Operators --\n");
    test_reinhard();
    test_reinhard_zero();
    test_reinhard_range();
    test_reinhard_extended();
    test_aces();
    test_aces_zero();
    test_aces_high();
    test_uncharted2();
    test_uncharted2_zero();
    test_uncharted2_high();
    test_gamma();
    test_linear();

    // Exposure
    std::printf("-- Exposure --\n");
    test_exposure();
    test_exposure_zero();
    test_exposure_high();

    // ToneMapper
    std::printf("-- ToneMapper --\n");
    test_mapper_default();
    test_mapper_set_config();
    test_mapper_apply();
    test_mapper_apply_with_result();
    test_mapper_white_balance();
    test_mapper_saturation();
    test_mapper_saturation_boost();
    test_mapper_clamps();
    test_operator_names();

    // Color grading
    std::printf("-- Color Grading --\n");
    test_grader_default();
    test_grader_disabled();
    test_grader_contrast();
    test_grader_saturation();
    test_grader_hue_shift();
    test_grader_temperature();
    test_grader_vignette_center();
    test_grader_vignette_corner();
    test_grader_vignette_disabled();
    test_grader_vignette_with_color();
    test_grader_set_config();
    test_grader_shadow_tint();
    test_grader_highlight_tint();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_full_pipeline_with_vignette();
    test_tone_mapping_preserves_relative();
    test_all_operators_range();
    test_tone_mapping_black_preserved();
    test_exposure_and_mapping();
    test_grader_combined();
    test_tone_mapping_result_fields();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
