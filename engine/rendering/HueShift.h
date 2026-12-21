// ============================================================================
// FM Engine — Hue Shift System (Step 29m)
// ----------------------------------------------------------------------------
// Hue shift rotates the hue (color) of an image while preserving the
// saturation and value/lightness. The system converts colors from RGB
// to HSV (or HSL), rotates the hue by a specified angle, and converts
// back to RGB. This is the standard technique for changing colors while
// maintaining their visual character.
//
//   * HueShiftConfig — system configuration: angle, space, wrap mode,
//     enabled.
//   * HueShiftInput — per-pixel inputs: color, screen position.
//   * HueShiftResult — the hue-shifted color result with metadata.
//   * ColorConverter — RGB to HSV/HSL and back.
//   * HueShiftRenderer — the main system applying hue shifts.
//
// Pipeline:
//   1. Convert RGB to HSV (or HSL).
//   2. Add the hue shift angle to the hue component.
//   3. Wrap the hue to [0, 1) (or [0, 360) degrees).
//   4. Convert back to RGB.
//
// Ported from standard RGB-HSV hue rotation techniques (MIT licensed).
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
// HueSpace — color space for hue conversion
// ============================================================================

enum class HueSpace {
    HSV,   // Hue, Saturation, Value (max channel)
    HSL    // Hue, Saturation, Lightness (average)
};

// ============================================================================
// HueShiftConfig — system configuration
// ============================================================================

struct HueShiftConfig {
    float angle = 0.0f;            // hue shift angle in degrees [-360, 360]
    HueSpace space = HueSpace::HSV;  // color space for conversion
    bool wrapHue = true;           // wrap hue to [0, 1]
    bool enabled = true;           // enable hue shift
};

// ============================================================================
// HueShiftInput — per-pixel inputs
// ============================================================================

struct HueShiftInput {
    Vec3 color{0.0f, 0.0f, 0.0f};   // pixel color
    float screenX = 0.0f;           // pixel screen position x
    float screenY = 0.0f;           // pixel screen position y
};

// ============================================================================
// HueShiftResult — hue-shifted color result
// ============================================================================

struct HueShiftResult {
    Vec3 color{0.0f, 0.0f, 0.0f};   // hue-shifted color
    Vec3 originalColor{0.0f, 0.0f, 0.0f};  // original color
    Vec3 hsvColor{0.0f, 0.0f, 0.0f};     // HSV/HSL representation
    float hue = 0.0f;               // original hue
    float shiftedHue = 0.0f;        // shifted hue
    float saturation = 0.0f;        // saturation
    float value = 0.0f;             // value (or lightness)
    bool valid = false;             // result is valid
};

// ============================================================================
// ColorConverter — RGB to HSV/HSL and back
// ============================================================================

class ColorConverter {
public:
    // Convert RGB to HSV.
    // Returns Vec3(h, s, v) where h in [0, 1], s in [0, 1], v in [0, 1].
    static Vec3 rgbToHSV(const Vec3& rgb) {
        float r = rgb.x;
        float g = rgb.y;
        float b = rgb.z;

        float maxVal = std::max(r, std::max(g, b));
        float minVal = std::min(r, std::min(g, b));
        float delta = maxVal - minVal;

        float h = 0.0f;
        float s = 0.0f;
        float v = maxVal;

        if (delta > 0.001f) {
            s = delta / v;

            if (std::fabs(r - maxVal) < 0.001f) {
                h = (g - b) / delta;
                if (g < b) h += 6.0f;
            } else if (std::fabs(g - maxVal) < 0.001f) {
                h = 2.0f + (b - r) / delta;
            } else {
                h = 4.0f + (r - g) / delta;
            }
            h /= 6.0f;
        }

        return Vec3(h, s, v);
    }

    // Convert HSV to RGB.
    static Vec3 hsvToRGB(const Vec3& hsv) {
        float h = hsv.x;
        float s = hsv.y;
        float v = hsv.z;

        if (s < 0.001f) {
            // Grayscale: all channels equal to v.
            return Vec3(v, v, v);
        }

        float h6 = h * 6.0f;
        int i = static_cast<int>(std::floor(h6));
        float f = h6 - i;

        float p = v * (1.0f - s);
        float q = v * (1.0f - s * f);
        float t = v * (1.0f - s * (1.0f - f));

        i = i % 6;
        switch (i) {
            case 0: return Vec3(v, t, p);
            case 1: return Vec3(q, v, p);
            case 2: return Vec3(p, v, t);
            case 3: return Vec3(p, q, v);
            case 4: return Vec3(t, p, v);
            case 5: return Vec3(v, p, q);
            default: return Vec3(v, v, v);
        }
    }

    // Convert RGB to HSL.
    // Returns Vec3(h, s, l) where h in [0, 1], s in [0, 1], l in [0, 1].
    static Vec3 rgbToHSL(const Vec3& rgb) {
        float r = rgb.x;
        float g = rgb.y;
        float b = rgb.z;

        float maxVal = std::max(r, std::max(g, b));
        float minVal = std::min(r, std::min(g, b));
        float delta = maxVal - minVal;

        float h = 0.0f;
        float s = 0.0f;
        float l = (maxVal + minVal) / 2.0f;

        if (delta > 0.001f) {
            if (l < 0.5f) {
                s = delta / (maxVal + minVal);
            } else {
                s = delta / (2.0f - maxVal - minVal);
            }

            if (std::fabs(r - maxVal) < 0.001f) {
                h = (g - b) / delta;
                if (g < b) h += 6.0f;
            } else if (std::fabs(g - maxVal) < 0.001f) {
                h = 2.0f + (b - r) / delta;
            } else {
                h = 4.0f + (r - g) / delta;
            }
            h /= 6.0f;
        }

        return Vec3(h, s, l);
    }

    // Convert HSL to RGB (standard sector-based algorithm).
    static Vec3 hslToRGB(const Vec3& hsl) {
        float h = hsl.x;
        float s = hsl.y;
        float l = hsl.z;

        if (s < 0.001f) {
            // Grayscale.
            return Vec3(l, l, l);
        }

        // C: chroma.
        float c = (1.0f - std::fabs(2.0f * l - 1.0f)) * s;
        // X: chroma * (1 - |(h*6 mod 2) - 1|)
        float h6 = h * 6.0f;
        float x = c * (1.0f - std::fabs(std::fmod(h6, 2.0f) - 1.0f));
        // Offset m.
        float m = l - c / 2.0f;

        float r = 0.0f, g = 0.0f, b = 0.0f;

        if (h6 >= 0.0f && h6 < 1.0f) {       r = c; g = x; b = 0.0f; }
        else if (h6 >= 1.0f && h6 < 2.0f) {  r = x; g = c; b = 0.0f; }
        else if (h6 >= 2.0f && h6 < 3.0f) {  r = 0.0f; g = c; b = x; }
        else if (h6 >= 3.0f && h6 < 4.0f) {  r = 0.0f; g = x; b = c; }
        else if (h6 >= 4.0f && h6 < 5.0f) {  r = x; g = 0.0f; b = c; }
        else if (h6 >= 5.0f && h6 < 6.0f) {  r = c; g = 0.0f; b = x; }

        return Vec3(r + m, g + m, b + m);
    }

    // Convert RGB to HSV/HSL based on space.
    static Vec3 rgbToH(const Vec3& rgb, HueSpace space) {
        if (space == HueSpace::HSV) {
            return rgbToHSV(rgb);
        }
        return rgbToHSL(rgb);
    }

    // Convert HSV/HSL to RGB based on space.
    static Vec3 hToRGB(const Vec3& h, HueSpace space) {
        if (space == HueSpace::HSV) {
            return hsvToRGB(h);
        }
        return hslToRGB(h);
    }
};

// ============================================================================
// HueShiftRenderer — the main hue shift system
// ============================================================================

class HueShiftRenderer {
public:
    explicit HueShiftRenderer(const HueShiftConfig& config = {})
        : config_(config) {}

    const HueShiftConfig& config() const { return config_; }
    void setConfig(const HueShiftConfig& c) { config_ = c; }

    // Normalize an angle to [0, 1] range (in hue units).
    static float normalizeAngle(float angle) {
        // Convert to [0, 1] range.
        float normalized = angle / 360.0f;
        normalized = normalized - std::floor(normalized);
        return normalized;
    }

    // Apply hue shift to a color.
    static Vec3 applyHueShift(const Vec3& color,
                               const HueShiftConfig& config) {
        if (!config.enabled || std::fabs(config.angle) < 0.001f) {
            return color;
        }

        Vec3 h = ColorConverter::rgbToH(color, config.space);

        // Apply hue shift.
        float shift = config.angle / 360.0f;
        float newHue = h.x + shift;

        // Wrap hue.
        if (config.wrapHue) {
            newHue = newHue - std::floor(newHue);
        } else {
            newHue = std::max(0.0f, std::min(1.0f, newHue));
        }

        h.x = newHue;
        return ColorConverter::hToRGB(h, config.space);
    }

    // Compute the hue shift result for a single pixel.
    HueShiftResult computePixel(const HueShiftInput& input) const {
        HueShiftResult result;
        result.originalColor = input.color;
        result.valid = false;

        // Compute original HSV/HSL.
        Vec3 h = ColorConverter::rgbToH(input.color, config_.space);
        result.hue = h.x;
        result.saturation = h.y;
        result.value = h.z;
        result.hsvColor = h;

        if (!config_.enabled || std::fabs(config_.angle) < 0.001f) {
            result.color = input.color;
            result.shiftedHue = h.x;
            result.valid = true;
            return result;
        }

        // Apply hue shift.
        float shift = config_.angle / 360.0f;
        float newHue = h.x + shift;

        if (config_.wrapHue) {
            newHue = newHue - std::floor(newHue);
        } else {
            newHue = std::max(0.0f, std::min(1.0f, newHue));
        }

        result.shiftedHue = newHue;
        h.x = newHue;
        result.hsvColor = h;
        result.color = ColorConverter::hToRGB(h, config_.space);
        result.valid = true;
        return result;
    }

    // Apply hue shift to the entire buffer.
    void applyToBuffer(const std::vector<HueShiftInput>& inputs,
                       std::vector<Vec3>& outColors) const {
        outColors.resize(inputs.size());

        for (std::size_t i = 0; i < inputs.size(); ++i) {
            HueShiftResult result = computePixel(inputs[i]);
            outColors[i] = result.color;
        }
    }

    // Get the hue shift angle.
    float angle() const { return config_.angle; }

    // Set the hue shift angle.
    void setAngle(float a) { config_.angle = a; }

    // Get the color space.
    HueSpace space() const { return config_.space; }

    // Set the color space.
    void setSpace(HueSpace s) { config_.space = s; }

    // Check if enabled.
    bool isEnabled() const { return config_.enabled; }

    // Set enabled.
    void setEnabled(bool e) { config_.enabled = e; }

private:
    HueShiftConfig config_;
};

} // namespace fm
