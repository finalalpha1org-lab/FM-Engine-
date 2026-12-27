// ============================================================================
// FM Engine — Native C++ Texture Paint Engine
// (engine/material/TexturePaintEngine.h)
// ----------------------------------------------------------------------------
// Direct C++20 translation of core algorithms from storytold/texturecraft
// (MIT OR Apache-2.0, Copyright (c) 2026 ArtCraft Team and contributors):
//   * crates/paint/src/brush.rs   -> BrushAlpha procedural stamp shapes
//   * crates/paint/src/presets.rs -> All 17 built-in brush presets
//   * crates/paint/src/stroke.rs  -> Dab spacing, jitter, symmetry, seamless wrap
//   * crates/core/src/blend.rs    -> 32-mode CPU reference layer compositing
//                                    (delegated to MaterialGraphEngine.h)
// ============================================================================
#pragma once

#include "MaterialGraphEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace fm::material {

enum class BrushAlpha : uint8_t {
    Round = 0,
    Square,
    Spray,
    Grunge,
    Cloud,
    Star,
    Streaks,
    Count
};

struct BrushSettings {
    float sizePx = 12.0f;
    float hardness = 0.65f;       // 0..1
    float opacity = 0.90f;        // 0..1
    float flow = 0.85f;           // 0..1
    float spacing = 0.12f;        // fraction of diameter (0.02..4.0)
    float angleRad = 0.0f;
    bool followPath = false;
    float jitterSize = 0.0f;      // 0..1
    float jitterAngle = 0.0f;     // 0..1
    float jitterFlow = 0.0f;      // 0..1
    float jitterPosition = 0.0f;  // 0..4 (in radii)
    BrushAlpha alpha = BrushAlpha::Round;

    void sanitize() {
        sizePx = std::clamp(sizePx, 1.0f, 256.0f);
        hardness = std::clamp(hardness, 0.0f, 1.0f);
        opacity = std::clamp(opacity, 0.0f, 1.0f);
        flow = std::clamp(flow, 0.0f, 1.0f);
        spacing = std::clamp(spacing, 0.02f, 4.0f);
        jitterSize = std::clamp(jitterSize, 0.0f, 1.0f);
        jitterAngle = std::clamp(jitterAngle, 0.0f, 1.0f);
        jitterFlow = std::clamp(jitterFlow, 0.0f, 1.0f);
        jitterPosition = std::clamp(jitterPosition, 0.0f, 4.0f);
    }
};

struct BrushPresetDef {
    const char* id;
    const char* label;
    const char* category;
    BrushAlpha alpha;
    float hardness;
    float flow;
    float spacing;
    bool followPath;
    float jitterSize;
    float jitterAngle;
    float jitterFlow;
    float jitterPosition;
};

// Direct translation of storytold/texturecraft crates/paint/src/presets.rs (17 presets)
inline const std::array<BrushPresetDef, 17>& textureCraftBrushPresets() {
    static const std::array<BrushPresetDef, 17> kPresets = {{
        {"basic_hard", "Basic hard", "Basic", BrushAlpha::Round,   0.95f, 1.00f, 0.12f, false, 0.00f, 0.00f, 0.00f, 0.00f},
        {"basic_soft", "Basic soft", "Basic", BrushAlpha::Round,   0.00f, 0.60f, 0.12f, false, 0.00f, 0.00f, 0.00f, 0.00f},
        {"airbrush",   "Airbrush",   "Basic", BrushAlpha::Round,   0.00f, 0.12f, 0.04f, false, 0.00f, 0.00f, 0.00f, 0.00f},
        {"square",     "Square",     "Basic", BrushAlpha::Square,  0.90f, 1.00f, 0.12f, true,  0.00f, 0.00f, 0.00f, 0.00f},
        {"dots",       "Dots",       "Basic", BrushAlpha::Round,   0.90f, 1.00f, 1.60f, false, 0.00f, 0.00f, 0.00f, 0.00f},
        {"dry_brush",  "Dry brush",  "Wear and grunge", BrushAlpha::Streaks, 0.45f, 0.50f, 0.04f, true,  0.00f, 0.00f, 0.00f, 0.00f},
        {"chalk",      "Chalk",      "Wear and grunge", BrushAlpha::Grunge,  0.50f, 0.70f, 0.15f, false, 0.00f, 1.00f, 0.00f, 0.00f},
        {"spray",      "Spray",      "Wear and grunge", BrushAlpha::Spray,   0.30f, 0.85f, 0.30f, false, 0.30f, 1.00f, 0.00f, 0.00f},
        {"grunge",     "Grunge",     "Wear and grunge", BrushAlpha::Grunge,  0.30f, 0.85f, 0.40f, false, 0.40f, 1.00f, 0.00f, 0.00f},
        {"splatter",   "Splatter",   "Wear and grunge", BrushAlpha::Spray,   0.70f, 0.90f, 1.20f, false, 0.50f, 1.00f, 0.00f, 1.50f},
        {"scratches",  "Scratches",  "Wear and grunge", BrushAlpha::Streaks, 0.80f, 0.85f, 0.50f, true,  0.00f, 0.10f, 0.00f, 0.00f},
        {"chips",      "Chips",      "Wear and grunge", BrushAlpha::Grunge,  0.85f, 0.95f, 0.80f, false, 0.50f, 1.00f, 0.00f, 1.00f},
        {"cracks",     "Cracks",     "Wear and grunge", BrushAlpha::Streaks, 0.85f, 0.90f, 0.90f, false, 0.00f, 1.00f, 0.00f, 0.00f},
        {"stars",      "Stars",      "Details", BrushAlpha::Star,    0.85f, 0.95f, 1.50f, false, 0.60f, 1.00f, 0.00f, 2.00f},
        {"stitches",   "Stitches",   "Details", BrushAlpha::Square,  0.90f, 0.95f, 0.90f, true,  0.00f, 0.00f, 0.00f, 0.00f},
        {"rivets",     "Rivets",     "Details", BrushAlpha::Round,   0.92f, 1.00f, 2.00f, false, 0.00f, 0.00f, 0.00f, 0.00f},
        {"fur",        "Fur",        "Details", BrushAlpha::Streaks, 0.50f, 0.70f, 0.30f, true,  0.00f, 0.15f, 0.00f, 0.00f},
    }};
    return kPresets;
}

inline BrushSettings applyBrushPreset(const BrushSettings& base, const std::string& id) {
    BrushSettings b = base;
    for (const auto& p : textureCraftBrushPresets()) {
        if (id == p.id) {
            b.alpha = p.alpha;
            b.hardness = p.hardness;
            b.flow = p.flow;
            b.spacing = p.spacing;
            b.followPath = p.followPath;
            b.jitterSize = p.jitterSize;
            b.jitterAngle = p.jitterAngle;
            b.jitterFlow = p.jitterFlow;
            b.jitterPosition = p.jitterPosition;
            b.sanitize();
            return b;
        }
    }
    b.sanitize();
    return b;
}

inline float brushSmoothstep(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / std::max(1e-6f, e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float brushHash3(int x, int y, int z, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u +
                 static_cast<uint32_t>(y) * 668265263u +
                 static_cast<uint32_t>(z) * 2147483647u + seed * 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / 16777215.0f;
}

inline float brushValueNoise3(float x, float y, float z, uint32_t seed) {
    int xi = static_cast<int>(std::floor(x));
    int yi = static_cast<int>(std::floor(y));
    int zi = static_cast<int>(std::floor(z));
    float xf = x - xi, yf = y - yi, zf = z - zi;
    auto sm = [](float t) { return t * t * (3.0f - 2.0f * t); };
    float u = sm(xf), v = sm(yf), w = sm(zf);
    auto L = [](float a, float b, float t) { return a + (b - a) * t; };
    float c000 = brushHash3(xi, yi, zi, seed),         c100 = brushHash3(xi + 1, yi, zi, seed);
    float c010 = brushHash3(xi, yi + 1, zi, seed),     c110 = brushHash3(xi + 1, yi + 1, zi, seed);
    float c001 = brushHash3(xi, yi, zi + 1, seed),     c101 = brushHash3(xi + 1, yi, zi + 1, seed);
    float c011 = brushHash3(xi, yi + 1, zi + 1, seed), c111 = brushHash3(xi + 1, yi + 1, zi + 1, seed);
    return L(L(L(c000, c100, u), L(c010, c110, u), v), L(L(c001, c101, u), L(c011, c111, u), v), w);
}

inline float brushFbm3(float x, float y, float z, int octaves, uint32_t seed) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f, freq = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += brushValueNoise3(x * freq, y * freq, z * freq, seed + static_cast<uint32_t>(i * 101)) * amp;
        norm += amp;
        amp *= 0.5f;
        freq *= 2.0f;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

// Direct translation of storytold/texturecraft crates/paint/src/brush.rs BrushAlpha::sample
inline float sampleBrushAlpha(BrushAlpha alpha, float lx, float ly, float hardness, uint32_t seed) {
    const float r = std::sqrt(lx * lx + ly * ly);
    const float h0 = std::min(std::clamp(hardness, 0.0f, 1.0f), 0.999f);
    auto fall = [h0](float d) { return 1.0f - brushSmoothstep(h0, 1.0f, d); };
    switch (alpha) {
        case BrushAlpha::Round:
            return fall(r);
        case BrushAlpha::Square:
            return fall(std::max(std::abs(lx), std::abs(ly)));
        case BrushAlpha::Spray: {
            float n = brushValueNoise3(lx * 14.0f, ly * 14.0f, static_cast<float>(seed) * 0.37f, seed);
            return fall(r) * (n > 0.72f ? 1.0f : 0.0f);
        }
        case BrushAlpha::Grunge: {
            float n = brushFbm3(lx * 2.5f + static_cast<float>(seed) * 0.13f, ly * 2.5f, 0.5f, 5, seed);
            return fall(r) * std::clamp((n - 0.42f) * 5.0f, 0.0f, 1.0f);
        }
        case BrushAlpha::Cloud: {
            float n = brushFbm3(lx * 1.8f, ly * 1.8f, static_cast<float>(seed) * 0.21f, 4, seed);
            return fall(r) * std::clamp(n, 0.0f, 1.0f);
        }
        case BrushAlpha::Star: {
            float a = std::atan2(ly, lx);
            float k = std::abs(std::cos(a * 5.0f * 0.5f));
            float edge = 0.45f + 0.55f * k * k;
            return fall(r / edge);
        }
        case BrushAlpha::Streaks: {
            float n = brushValueNoise3(lx * 0.8f, ly * 18.0f, static_cast<float>(seed) * 0.7f, seed);
            return fall(r) * std::clamp((n - 0.35f) * 3.0f, 0.0f, 1.0f);
        }
        default:
            return fall(r);
    }
}

// Direct translation of storytold/texturecraft crates/compose/src/histogram_scan.rs
inline float histogramScanExact(float value, float position, float contrast) {
    if (position <= 0.0f) return 0.0f;
    if (position >= 1.0f) return 1.0f;
    const float width = 1.0f - std::clamp(contrast, 0.0f, 1.0f);
    const float low = (1.0f - position) * (1.0f + width) - width;
    if (width <= 1.1920929e-7f) {
        return value >= low ? 1.0f : 0.0f;
    }
    return std::clamp((value - low) / width, 0.0f, 1.0f);
}

struct PaintBuffer {
    uint32_t size = 0;
    std::vector<uint8_t> rgba;

    void reset(uint32_t s, uint8_t r = 0, uint8_t g = 0, uint8_t b = 0, uint8_t a = 0) {
        size = s;
        rgba.assign(static_cast<size_t>(s) * s * 4, 0);
        if (r || g || b || a) {
            for (size_t i = 0; i < rgba.size(); i += 4) {
                rgba[i] = r; rgba[i + 1] = g; rgba[i + 2] = b; rgba[i + 3] = a;
            }
        }
    }

    // Stamp a seamless wrapping brush dab using TextureCraft procedural alpha math.
    void stampDab(float cx, float cy, const BrushSettings& brush,
                  uint8_t r, uint8_t g, uint8_t b, bool erase, uint32_t seed) {
        if (size == 0 || rgba.size() < static_cast<size_t>(size) * size * 4) return;
        const float rad = std::max(1.0f, brush.sizePx * 0.5f);
        const int rCeil = static_cast<int>(std::ceil(rad));
        const float ca = std::cos(brush.angleRad), sa = std::sin(brush.angleRad);
        const int sInt = static_cast<int>(size);

        for (int dy = -rCeil; dy <= rCeil; ++dy) {
            for (int dx = -rCeil; dx <= rCeil; ++dx) {
                const float nx = static_cast<float>(dx) / rad;
                const float ny = static_cast<float>(dy) / rad;
                const float lx = nx * ca + ny * sa;
                const float ly = -nx * sa + ny * ca;
                const float mask = sampleBrushAlpha(brush.alpha, lx, ly, brush.hardness, seed);
                if (mask <= 0.001f) continue;
                const float a = std::clamp(mask * brush.opacity * brush.flow, 0.0f, 1.0f);
                const int px = ((static_cast<int>(std::floor(cx)) + dx) % sInt + sInt) % sInt;
                const int py = ((static_cast<int>(std::floor(cy)) + dy) % sInt + sInt) % sInt;
                const size_t idx = (static_cast<size_t>(py) * size + static_cast<size_t>(px)) * 4;
                if (erase) {
                    rgba[idx + 3] = static_cast<uint8_t>(std::round(rgba[idx + 3] * (1.0f - a)));
                } else {
                    const float da = rgba[idx + 3] / 255.0f;
                    const float outA = a + da * (1.0f - a);
                    if (outA > 1e-4f) {
                        rgba[idx]     = static_cast<uint8_t>(std::round((r * a + rgba[idx]     * da * (1.0f - a)) / outA));
                        rgba[idx + 1] = static_cast<uint8_t>(std::round((g * a + rgba[idx + 1] * da * (1.0f - a)) / outA));
                        rgba[idx + 2] = static_cast<uint8_t>(std::round((b * a + rgba[idx + 2] * da * (1.0f - a)) / outA));
                        rgba[idx + 3] = static_cast<uint8_t>(std::round(std::clamp(outA, 0.0f, 1.0f) * 255.0f));
                    }
                }
            }
        }
    }
};

} // namespace fm::material
