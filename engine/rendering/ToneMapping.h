// ============================================================================
// FM Engine — Tone Mapping & Color Grading (Step 28x)
// ----------------------------------------------------------------------------
// Tone mapping converts HDR (high dynamic range) colors to LDR (low
// dynamic range) for display, while color grading adjusts the
// appearance of the final image. This system provides several standard
// tone mapping operators and a color grading pipeline.
//
//   * ToneMappingConfig — system configuration: operator type,
//     exposure, white balance, gamma.
//   * ToneMappingOperator — enum of available operators.
//   * ColorGradingConfig — grading configuration: contrast,
//     saturation, hue shift, color temperature, vignette.
//   * ColorGrade — applies grading to a color.
//   * ToneMapper — applies tone mapping to HDR colors.
//   * ToneMappingResult — result with original and mapped colors.
//
// Tone mapping operators (all MIT licensed):
//   - Reinhard: simple photometric tone mapping.
//   - Reinhard Extended: extended range with white point.
//   - ACES: ACES filmic approximation (used in many engines).
//   - Uncharted 2: filmic curve from the Uncharted 2 engine.
//   - Gamma: simple gamma correction (no range compression).
//
// Color grading:
//   - Contrast adjustment (s-curve).
//   - Saturation adjustment.
//   - Hue shift (rotate RGB).
//   - Color temperature (warm/cool).
//   - Vignette (radial darkening).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// ToneMappingOperator — available tone mapping operators
// ============================================================================

enum class ToneMappingOperator {
    Reinhard,        // simple Reinhard
    ReinhardExtended,  // Reinhard with white point
    ACES,           // ACES filmic approximation
    Uncharted2,     // Uncharted 2 filmic curve
    Gamma,          // simple gamma correction
    Linear          // no tone mapping (passthrough)
};

// ============================================================================
// ToneMappingConfig — tone mapping configuration
// ============================================================================

struct ToneMappingConfig {
    ToneMappingOperator operator_ = ToneMappingOperator::ACES;
    float exposure = 1.0f;         // exposure multiplier
    float whitePoint = 1.0f;       // white point for Reinhard Extended
    float gamma = 2.2f;            // gamma for display
    float saturation = 1.0f;       // saturation multiplier
    bool enableWhiteBalance = false;
    float redGain = 1.0f;          // white balance red gain
    float greenGain = 1.0f;        // white balance green gain
    float blueGain = 1.0f;         // white balance blue gain
};

// ============================================================================
// ColorGradingConfig — color grading configuration
// ============================================================================

struct ColorGradingConfig {
    float contrast = 1.0f;         // contrast [0, 2], 1 = no change
    float saturation = 1.0f;       // saturation [0, 2], 1 = no change
    float hueShift = 0.0f;         // hue shift in radians
    float temperature = 0.0f;      // color temperature [-1, 1], 0 = neutral
    float vignetteIntensity = 0.0f; // vignette intensity [0, 1]
    float vignetteRadius = 0.5f;   // vignette radius [0, 1]
    float vignetteSoftness = 0.5f; // vignette softness [0, 1]
    Vec3 shadowTint{1.0f, 1.0f, 1.0f};   // shadow color tint
    Vec3 highlightTint{1.0f, 1.0f, 1.0f}; // highlight color tint
    bool enableGrading = true;
};

// ============================================================================
// ToneMappingResult — result of tone mapping
// ============================================================================

struct ToneMappingResult {
    Vec3 original{0.0f, 0.0f, 0.0f};  // original HDR color
    Vec3 mapped{0.0f, 0.0f, 0.0f};   // tone-mapped LDR color
    float luminance = 0.0f;           // original luminance
    float mappedLuminance = 0.0f;     // mapped luminance
    ToneMappingOperator op = ToneMappingOperator::Linear;
};

// ============================================================================
// Helper: luminance computation
// ============================================================================

inline float luminance(const Vec3& c) {
    return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
}

inline Vec3 sRGBToLinear(const Vec3& c) {
    // Convert sRGB to linear (approximate, using gamma 2.2).
    Vec3 result;
    result.x = std::pow(c.x, 2.2f);
    result.y = std::pow(c.y, 2.2f);
    result.z = std::pow(c.z, 2.2f);
    return result;
}

inline Vec3 linearToSRGB(const Vec3& c) {
    // Convert linear to sRGB (approximate, using gamma 1/2.2).
    Vec3 result;
    result.x = std::pow(std::max(c.x, 0.0f), 1.0f / 2.2f);
    result.y = std::pow(std::max(c.y, 0.0f), 1.0f / 2.2f);
    result.z = std::pow(std::max(c.z, 0.0f), 1.0f / 2.2f);
    return result;
}

// ============================================================================
// ColorGrader — applies color grading to a color
// ============================================================================

class ColorGrader {
public:
    explicit ColorGrader(const ColorGradingConfig& config = {})
        : config_(config) {}

    const ColorGradingConfig& config() const { return config_; }
    void setConfig(const ColorGradingConfig& c) { config_ = c; }

    // Apply color grading to a color.
    // Input is assumed to be in linear space (after tone mapping).
    Vec3 grade(const Vec3& color) const {
        if (!config_.enableGrading)
            return color;

        Vec3 result = color;

        // 1. Contrast (s-curve around 0.5).
        if (config_.contrast != 1.0f) {
            result.x = contrastAdjust(result.x, config_.contrast);
            result.y = contrastAdjust(result.y, config_.contrast);
            result.z = contrastAdjust(result.z, config_.contrast);
        }

        // 2. Saturation.
        if (config_.saturation != 1.0f) {
            float lum = luminance(result);
            result.x = lum + (result.x - lum) * config_.saturation;
            result.y = lum + (result.y - lum) * config_.saturation;
            result.z = lum + (result.z - lum) * config_.saturation;
        }

        // 3. Hue shift (rotate RGB).
        if (config_.hueShift != 0.0f) {
            result = rotateHue(result, config_.hueShift);
        }

        // 4. Color temperature.
        if (config_.temperature != 0.0f) {
            result = applyTemperature(result, config_.temperature);
        }

        // 5. Shadow/highlight tinting.
        float lum = luminance(result);
        if (lum < 0.5f) {
            float t = 1.0f - lum * 2.0f;
            result.x = result.x * (1.0f - t) + result.x * config_.shadowTint.x * t;
            result.y = result.y * (1.0f - t) + result.y * config_.shadowTint.y * t;
            result.z = result.z * (1.0f - t) + result.z * config_.shadowTint.z * t;
        } else {
            float t = (lum - 0.5f) * 2.0f;
            result.x = result.x * (1.0f - t) + result.x * config_.highlightTint.x * t;
            result.y = result.y * (1.0f - t) + result.y * config_.highlightTint.y * t;
            result.z = result.z * (1.0f - t) + result.z * config_.highlightTint.z * t;
        }

        return result;
    }

    // Apply vignette at a screen position.
    // Returns a multiplier (1 = no vignette, 0 = full black).
    float applyVignette(float x, float y) const {
        if (config_.vignetteIntensity <= 0.0f) return 1.0f;

        float cx = 0.5f;
        float cy = 0.5f;
        float dx = x - cx;
        float dy = y - cy;
        float dist = std::sqrt(dx * dx + dy * dy);

        // Normalize distance to [0, 1] based on radius.
        float normalizedDist = dist / config_.vignetteRadius;
        normalizedDist = std::max(0.0f, std::min(normalizedDist, 1.0f));

        // Smoothstep falloff.
        float softness = 1.0f - config_.vignetteSoftness;
        float vignette = 1.0f - smoothstep(softness, 1.0f, normalizedDist);
        vignette = 1.0f - config_.vignetteIntensity * (1.0f - vignette);
        return std::max(0.0f, vignette);
    }

    // Apply vignette to a color at a screen position.
    Vec3 gradeWithVignette(const Vec3& color, float x, float y) const {
        float v = applyVignette(x, y);
        return Vec3(color.x * v, color.y * v, color.z * v);
    }

private:
    static float contrastAdjust(float c, float contrast) {
        // S-curve: (c - 0.5) * contrast + 0.5
        return (c - 0.5f) * contrast + 0.5f;
    }

    static Vec3 rotateHue(const Vec3& c, float angle) {
        // Convert to HSV, rotate H, convert back (simplified).
        float r = c.x, g = c.y, b = c.z;
        float max_ = std::max({r, g, b});
        float min_ = std::min({r, g, b});
        float delta = max_ - min_;

        if (delta < 0.001f)
            return c;  // grayscale, no hue

        float h, s, v;
        v = max_;
        s = delta / max_;

        if (delta < 0.001f) {
            h = 0.0f;
        } else if (max_ == r) {
            h = std::fmod((g - b) / delta, 6.0f);
        } else if (max_ == g) {
            h = (b - r) / delta + 2.0f;
        } else {
            h = (r - g) / delta + 4.0f;
        }
        h *= 60.0f;
        if (h < 0.0f) h += 360.0f;

        // Convert to radians, shift, convert back.
        h += angle * 180.0f / 3.14159265f;
        h = std::fmod(h, 360.0f);
        if (h < 0.0f) h += 360.0f;

        // HSV to RGB.
        float c2 = v * s;
        float x2 = c2 * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
        float m = v - c2;
        float r2, g2, b2;

        if (h < 60.0f) { r2 = c2; g2 = x2; b2 = 0.0f; }
        else if (h < 120.0f) { r2 = x2; g2 = c2; b2 = 0.0f; }
        else if (h < 180.0f) { r2 = 0.0f; g2 = c2; b2 = x2; }
        else if (h < 240.0f) { r2 = 0.0f; g2 = x2; b2 = c2; }
        else if (h < 300.0f) { r2 = x2; g2 = 0.0f; b2 = c2; }
        else { r2 = c2; g2 = 0.0f; b2 = x2; }

        return Vec3(r2 + m, g2 + m, b2 + m);
    }

    static Vec3 applyTemperature(const Vec3& c, float temp) {
        // Warm (positive) → boost red, reduce blue.
        // Cool (negative) → boost blue, reduce red.
        float r = c.x + temp * 0.2f;
        float b = c.z - temp * 0.2f;
        float g = c.y;
        r = std::max(0.0f, std::min(1.0f, r));
        g = std::max(0.0f, std::min(1.0f, g));
        b = std::max(0.0f, std::min(1.0f, b));
        return Vec3(r, g, b);
    }

    static float smoothstep(float edge0, float edge1, float x) {
        float t = std::max(0.0f, std::min(1.0f, (x - edge0) / (edge1 - edge0)));
        return t * t * (3.0f - 2.0f * t);
    }

    ColorGradingConfig config_;
};

// ============================================================================
// ToneMapper — applies tone mapping to HDR colors
// ============================================================================

class ToneMapper {
public:
    explicit ToneMapper(const ToneMappingConfig& config = {})
        : config_(config) {}

    const ToneMappingConfig& config() const { return config_; }
    void setConfig(const ToneMappingConfig& c) { config_ = c; }

    // Apply exposure to an HDR color.
    static Vec3 applyExposure(const Vec3& color, float exposure) {
        return Vec3(
            1.0f - std::exp(-color.x * exposure),
            1.0f - std::exp(-color.y * exposure),
            1.0f - std::exp(-color.z * exposure));
    }

    // Reinhard tone mapping.
    static Vec3 reinhard(const Vec3& color) {
        return Vec3(
            color.x / (1.0f + color.x),
            color.y / (1.0f + color.y),
            color.z / (1.0f + color.z));
    }

    // Reinhard extended with white point.
    static Vec3 reinhardExtended(const Vec3& color, float whitePoint) {
        float w = whitePoint;
        return Vec3(
            (color.x * (1.0f + color.x / (w * w))) / (1.0f + color.x),
            (color.y * (1.0f + color.y / (w * w))) / (1.0f + color.y),
            (color.z * (1.0f + color.z / (w * w))) / (1.0f + color.z));
    }

    // ACES filmic tone mapping (approximation).
    static Vec3 aces(const Vec3& color) {
        const float a = 2.51f;
        const float b = 0.03f;
        const float c = 2.43f;
        const float d = 0.59f;
        const float e = 0.14f;
        return Vec3(
            std::clamp((color.x * (a * color.x + b)) /
                       (color.x * (c * color.x + d) + e), 0.0f, 1.0f),
            std::clamp((color.y * (a * color.y + b)) /
                       (color.y * (c * color.y + d) + e), 0.0f, 1.0f),
            std::clamp((color.z * (a * color.z + b)) /
                       (color.z * (c * color.z + d) + e), 0.0f, 1.0f));
    }

    // Uncharted 2 filmic tone mapping.
    static float uncharted2Helper(float x) {
        float A = 0.15f;
        float B = 0.50f;
        float C = 0.10f;
        float D = 0.20f;
        float E = 0.02f;
        float F = 0.30f;
        return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / D;
    }

    static Vec3 uncharted2(const Vec3& color) {
        const float W = 11.2f;  // white point
        Vec3 curr = Vec3(
            uncharted2Helper(color.x * 2.0f),
            uncharted2Helper(color.y * 2.0f),
            uncharted2Helper(color.z * 2.0f));
        Vec3 white = Vec3(uncharted2Helper(W), uncharted2Helper(W), uncharted2Helper(W));
        float scale = 1.0f / white.x;
        Vec3 result(curr.x * scale, curr.y * scale, curr.z * scale);
        // Clamp to [0, 1] — the subtract term can produce negatives at 0.
        result.x = std::max(0.0f, std::min(1.0f, result.x));
        result.y = std::max(0.0f, std::min(1.0f, result.y));
        result.z = std::max(0.0f, std::min(1.0f, result.z));
        return result;
    }

    // Gamma correction.
    static Vec3 gamma(const Vec3& color, float gammaVal) {
        return Vec3(
            std::pow(std::max(color.x, 0.0f), 1.0f / gammaVal),
            std::pow(std::max(color.y, 0.0f), 1.0f / gammaVal),
            std::pow(std::max(color.z, 0.0f), 1.0f / gammaVal));
    }

    // Apply the configured tone mapping operator to a color.
    Vec3 apply(const Vec3& color) const {
        Vec3 exposed = applyExposure(color, config_.exposure);

        Vec3 result;
        switch (config_.operator_) {
            case ToneMappingOperator::Reinhard:
                result = reinhard(exposed);
                break;
            case ToneMappingOperator::ReinhardExtended:
                result = reinhardExtended(exposed, config_.whitePoint);
                break;
            case ToneMappingOperator::ACES:
                result = aces(exposed);
                break;
            case ToneMappingOperator::Uncharted2:
                result = uncharted2(exposed);
                break;
            case ToneMappingOperator::Gamma:
                result = gamma(exposed, config_.gamma);
                break;
            case ToneMappingOperator::Linear:
            default:
                result = exposed;
                break;
        }

        // White balance.
        if (config_.enableWhiteBalance) {
            result.x *= config_.redGain;
            result.y *= config_.greenGain;
            result.z *= config_.blueGain;
        }

        // Saturation.
        if (config_.saturation != 1.0f) {
            float lum = luminance(result);
            result.x = lum + (result.x - lum) * config_.saturation;
            result.y = lum + (result.y - lum) * config_.saturation;
            result.z = lum + (result.z - lum) * config_.saturation;
        }

        // Clamp to [0, 1].
        result.x = std::max(0.0f, std::min(1.0f, result.x));
        result.y = std::max(0.0f, std::min(1.0f, result.y));
        result.z = std::max(0.0f, std::min(1.0f, result.z));

        return result;
    }

    // Apply tone mapping with result.
    ToneMappingResult applyWithResult(const Vec3& color) const {
        ToneMappingResult result;
        result.original = color;
        result.op = config_.operator_;
        result.luminance = luminance(color);
        result.mapped = apply(color);
        result.mappedLuminance = luminance(result.mapped);
        return result;
    }

    // Apply tone mapping and then color grading.
    Vec3 applyWithGrading(const Vec3& color, const ColorGrader& grader,
                           float screenX = 0.0f, float screenY = 0.0f) const {
        Vec3 mapped = apply(color);
        Vec3 graded = grader.grade(mapped);
        return grader.gradeWithVignette(graded, screenX, screenY);
    }

    // Get a description string for the operator.
    static const char* operatorName(ToneMappingOperator op) {
        switch (op) {
            case ToneMappingOperator::Reinhard: return "Reinhard";
            case ToneMappingOperator::ReinhardExtended: return "ReinhardExtended";
            case ToneMappingOperator::ACES: return "ACES";
            case ToneMappingOperator::Uncharted2: return "Uncharted2";
            case ToneMappingOperator::Gamma: return "Gamma";
            case ToneMappingOperator::Linear: return "Linear";
        }
        return "Unknown";
    }

private:
    ToneMappingConfig config_;
};

} // namespace fm
