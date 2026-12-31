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
    Diamond,
    Hexagon,
    Cross,
    Ring,
    Triangle,
    Speckle,
    Splatter,
    Brushes,
    Fabric,
    Bark,
    Marble,
    Cracks,
    Chalk,
    Stipple,
    Count
};

enum class StampBlending : uint8_t {
    Normal = 0,
    Lighten,
    Add
};

struct BrushSettings {
    float sizePx = 12.0f;
    float hardness = 0.65f;       // 0..1
    float opacity = 0.90f;        // 0..1 (per-stroke coverage ceiling)
    float flow = 0.85f;           // 0..1 (per-dab deposit)
    float spacing = 0.12f;        // fraction of diameter (0.02..4.0)
    float angleRad = 0.0f;
    bool followPath = false;
    float jitterSize = 0.0f;      // 0..1
    float jitterAngle = 0.0f;     // 0..1
    float jitterFlow = 0.0f;      // 0..1
    float jitterPosition = 0.0f;  // 0..4 (in radii)
    bool alphaInvert = false;
    float alphaContrast = 0.0f;   // 0..1
    StampBlending stampBlend = StampBlending::Normal;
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
        alphaContrast = std::clamp(alphaContrast, 0.0f, 1.0f);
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
        {"chalk",      "Chalk",      "Wear and grunge", BrushAlpha::Chalk,   0.50f, 0.70f, 0.15f, false, 0.00f, 1.00f, 0.00f, 0.00f},
        {"spray",      "Spray",      "Wear and grunge", BrushAlpha::Spray,   0.30f, 0.85f, 0.30f, false, 0.30f, 1.00f, 0.00f, 0.00f},
        {"grunge",     "Grunge",     "Wear and grunge", BrushAlpha::Grunge,  0.30f, 0.85f, 0.40f, false, 0.40f, 1.00f, 0.00f, 0.00f},
        {"splatter",   "Splatter",   "Wear and grunge", BrushAlpha::Splatter,0.70f, 0.90f, 1.20f, false, 0.50f, 1.00f, 0.00f, 1.50f},
        {"scratches",  "Scratches",  "Wear and grunge", BrushAlpha::Streaks, 0.80f, 0.85f, 0.50f, true,  0.00f, 0.10f, 0.00f, 0.00f},
        {"chips",      "Chips",      "Wear and grunge", BrushAlpha::Grunge,  0.85f, 0.95f, 0.80f, false, 0.50f, 1.00f, 0.00f, 1.00f},
        {"cracks",     "Cracks",     "Wear and grunge", BrushAlpha::Cracks,  0.85f, 0.90f, 0.90f, false, 0.00f, 1.00f, 0.00f, 0.00f},
        {"stars",      "Stars",      "Details", BrushAlpha::Star,    0.85f, 0.95f, 1.50f, false, 0.60f, 1.00f, 0.00f, 2.00f},
        {"stitches",   "Stitches",   "Details", BrushAlpha::Square,  0.90f, 0.95f, 0.90f, true,  0.00f, 0.00f, 0.00f, 0.00f},
        {"rivets",     "Rivets",     "Details", BrushAlpha::Ring,    0.92f, 1.00f, 2.00f, false, 0.00f, 0.00f, 0.00f, 0.00f},
        {"fur",        "Fur",        "Details", BrushAlpha::Brushes, 0.50f, 0.70f, 0.30f, true,  0.00f, 0.15f, 0.00f, 0.00f},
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

// Per-dab coverage accumulator matching storytold/texturecraft StampBlending
inline float combineCoverage(float prev, float dab, StampBlending mode) {
    prev = std::clamp(prev, 0.0f, 1.0f);
    dab = std::clamp(dab, 0.0f, 1.0f);
    switch (mode) {
        case StampBlending::Lighten: return std::max(prev, dab);
        case StampBlending::Add:     return std::clamp(prev + dab, 0.0f, 1.0f);
        case StampBlending::Normal:
        default:                     return std::clamp(prev + dab * (1.0f - prev), 0.0f, 1.0f);
    }
}

// Direct translation of storytold/texturecraft crates/paint/src/brush.rs (21 procedural alphas)
inline float sampleBrushAlpha(BrushAlpha alpha, float lx, float ly, float hardness, uint32_t seed,
                              bool invert = false, float contrast = 0.0f) {
    const float r = std::sqrt(lx * lx + ly * ly);
    const float h0 = std::min(std::clamp(hardness, 0.0f, 1.0f), 0.999f);
    auto fall = [h0](float d) { return 1.0f - brushSmoothstep(h0, 1.0f, d); };
    float m = 0.0f;
    switch (alpha) {
        case BrushAlpha::Round:
            m = fall(r);
            break;
        case BrushAlpha::Square:
            m = fall(std::max(std::abs(lx), std::abs(ly)));
            break;
        case BrushAlpha::Spray: {
            float n = brushValueNoise3(lx * 14.0f, ly * 14.0f, static_cast<float>(seed) * 0.37f, seed);
            m = fall(r) * (n > 0.72f ? 1.0f : 0.0f);
            break;
        }
        case BrushAlpha::Grunge: {
            float n = brushFbm3(lx * 2.5f + static_cast<float>(seed) * 0.13f, ly * 2.5f, 0.5f, 5, seed);
            m = fall(r) * std::clamp((n - 0.42f) * 5.0f, 0.0f, 1.0f);
            break;
        }
        case BrushAlpha::Cloud: {
            float n = brushFbm3(lx * 1.8f, ly * 1.8f, static_cast<float>(seed) * 0.21f, 4, seed);
            m = fall(r) * std::clamp(n, 0.0f, 1.0f);
            break;
        }
        case BrushAlpha::Star: {
            float a = std::atan2(ly, lx);
            float k = std::abs(std::cos(a * 2.5f));
            m = fall(r / (0.45f + 0.55f * k * k));
            break;
        }
        case BrushAlpha::Streaks: {
            float n = brushValueNoise3(lx * 0.8f, ly * 18.0f, static_cast<float>(seed) * 0.7f, seed);
            m = fall(r) * std::clamp((n - 0.35f) * 3.0f, 0.0f, 1.0f);
            break;
        }
        case BrushAlpha::Diamond:
            m = fall(std::abs(lx) + std::abs(ly));
            break;
        case BrushAlpha::Hexagon: {
            float px = std::abs(lx), py = std::abs(ly);
            m = fall(std::max(px * 0.8660254f + py * 0.5f, py));
            break;
        }
        case BrushAlpha::Cross: {
            float d = std::min(std::abs(lx), std::abs(ly));
            m = fall(r) * (1.0f - brushSmoothstep(0.20f, 0.36f, d));
            break;
        }
        case BrushAlpha::Ring: {
            float d = std::abs(r - 0.68f) / 0.26f;
            m = fall(d);
            break;
        }
        case BrushAlpha::Triangle: {
            float px = std::abs(lx), py = ly + 0.22f;
            float d = std::max(px * 0.8660254f + py * 0.5f, -py);
            m = fall(d * 1.35f);
            break;
        }
        case BrushAlpha::Speckle: {
            float n = brushValueNoise3(lx * 22.0f, ly * 22.0f, static_cast<float>(seed) * 0.19f, seed);
            m = fall(r) * std::clamp((n - 0.62f) * 6.0f, 0.0f, 1.0f);
            break;
        }
        case BrushAlpha::Splatter: {
            float n1 = brushFbm3(lx * 3.2f, ly * 3.2f, static_cast<float>(seed) * 0.31f, 3, seed);
            float n2 = brushValueNoise3(lx * 16.0f, ly * 16.0f, 1.3f, seed + 17);
            m = fall(r) * ((n1 > 0.58f || n2 > 0.78f) ? 1.0f : 0.0f);
            break;
        }
        case BrushAlpha::Brushes: {
            float b = std::abs(std::sin((ly + 0.12f * brushValueNoise3(lx * 4.0f, ly * 4.0f, 0.0f, seed)) * 22.0f));
            m = fall(r) * brushSmoothstep(0.22f, 0.88f, b);
            break;
        }
        case BrushAlpha::Fabric: {
            float wx = std::abs(std::sin(lx * 18.0f)), wy = std::abs(std::sin(ly * 18.0f));
            m = fall(r) * std::clamp(std::max(wx, wy) * 0.9f, 0.0f, 1.0f);
            break;
        }
        case BrushAlpha::Bark: {
            float w = brushFbm3(lx * 2.0f, ly * 10.0f, static_cast<float>(seed) * 0.11f, 4, seed);
            m = fall(r) * brushSmoothstep(0.32f, 0.76f, w);
            break;
        }
        case BrushAlpha::Marble: {
            float warp = brushFbm3(lx * 2.4f, ly * 2.4f, 0.5f, 4, seed) * 4.5f;
            float vein = 1.0f - std::abs(std::sin((lx * 2.5f + ly * 1.5f) * 2.2f + warp));
            m = fall(r) * std::pow(std::clamp(vein, 0.0f, 1.0f), 2.2f);
            break;
        }
        case BrushAlpha::Cracks: {
            float ridge = 1.0f - std::abs(brushFbm3(lx * 4.5f, ly * 4.5f, static_cast<float>(seed) * 0.43f, 4, seed) * 2.0f - 1.0f);
            m = fall(r) * brushSmoothstep(0.76f, 0.94f, ridge);
            break;
        }
        case BrushAlpha::Chalk: {
            float g = brushFbm3(lx * 6.5f, ly * 6.5f, static_cast<float>(seed) * 0.29f, 4, seed);
            m = fall(r) * std::clamp((g - 0.34f) * 3.1f, 0.0f, 1.0f);
            break;
        }
        case BrushAlpha::Stipple: {
            float d = brushHash3(static_cast<int>(std::floor(lx * 14.0f)), static_cast<int>(std::floor(ly * 14.0f)), static_cast<int>(seed & 255u), 73);
            m = fall(r) * (d > 0.56f ? 1.0f : 0.0f);
            break;
        }
        default:
            m = fall(r);
            break;
    }
    if (contrast > 0.001f) {
        const float k = 1.0f + std::clamp(contrast, 0.0f, 1.0f) * 6.0f;
        m = std::clamp((m - 0.5f) * k + 0.5f, 0.0f, 1.0f);
    }
    if (invert) {
        m = fall(r) * (1.0f - m);
    }
    return std::clamp(m, 0.0f, 1.0f);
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
                const float mask = sampleBrushAlpha(brush.alpha, lx, ly, brush.hardness, seed,
                                                    brush.alphaInvert, brush.alphaContrast);
                if (mask <= 0.001f) continue;
                const float a = std::clamp(mask * brush.opacity * brush.flow, 0.0f, 1.0f);
                const int px = ((static_cast<int>(std::floor(cx)) + dx) % sInt + sInt) % sInt;
                const int py = ((static_cast<int>(std::floor(cy)) + dy) % sInt + sInt) % sInt;
                const size_t idx = (static_cast<size_t>(py) * size + static_cast<size_t>(px)) * 4;
                if (erase) {
                    rgba[idx + 3] = static_cast<uint8_t>(std::round(rgba[idx + 3] * (1.0f - a)));
                } else {
                    const float da = rgba[idx + 3] / 255.0f;
                    const float outA = combineCoverage(da, a, brush.stampBlend);
                    if (outA > 1e-4f) {
                        rgba[idx]     = static_cast<uint8_t>(std::round(std::clamp((r * a + rgba[idx]     * da * (1.0f - a)) / outA, 0.0f, 255.0f)));
                        rgba[idx + 1] = static_cast<uint8_t>(std::round(std::clamp((g * a + rgba[idx + 1] * da * (1.0f - a)) / outA, 0.0f, 255.0f)));
                        rgba[idx + 2] = static_cast<uint8_t>(std::round(std::clamp((b * a + rgba[idx + 2] * da * (1.0f - a)) / outA, 0.0f, 255.0f)));
                        rgba[idx + 3] = static_cast<uint8_t>(std::round(std::clamp(outA, 0.0f, 1.0f) * 255.0f));
                    }
                }
            }
        }
    }
};

// Per-stroke coverage accumulator: overlapping dabs in one stroke never exceed brush.opacity.
struct PaintStrokeSession {
    uint32_t size = 0;
    std::vector<uint8_t> baseRgba;
    std::vector<float> coverage;
    bool active = false;

    void begin(const PaintBuffer& buf) {
        size = buf.size;
        baseRgba = buf.rgba;
        coverage.assign(static_cast<size_t>(size) * size, 0.0f);
        active = true;
    }

    void stampDab(PaintBuffer& buf, float cx, float cy, const BrushSettings& brush,
                  uint8_t r, uint8_t g, uint8_t b, bool erase, uint32_t seed) {
        if (!active || size == 0 || buf.size != size) return;
        const float rad = std::max(1.0f, brush.sizePx * 0.5f);
        const int rCeil = static_cast<int>(std::ceil(rad));
        const float ca = std::cos(brush.angleRad), sa = std::sin(brush.angleRad);
        const int sInt = static_cast<int>(size);
        const float op = std::clamp(brush.opacity, 0.0f, 1.0f);
        const float fl = std::clamp(brush.flow, 0.0f, 1.0f);

        for (int dy = -rCeil; dy <= rCeil; ++dy) {
            for (int dx = -rCeil; dx <= rCeil; ++dx) {
                const float nx = static_cast<float>(dx) / rad;
                const float ny = static_cast<float>(dy) / rad;
                const float lx = nx * ca + ny * sa;
                const float ly = -nx * sa + ny * ca;
                const float mask = sampleBrushAlpha(brush.alpha, lx, ly, brush.hardness, seed,
                                                    brush.alphaInvert, brush.alphaContrast);
                if (mask <= 0.001f) continue;
                const int px = ((static_cast<int>(std::floor(cx)) + dx) % sInt + sInt) % sInt;
                const int py = ((static_cast<int>(std::floor(cy)) + dy) % sInt + sInt) % sInt;
                const size_t pIdx = static_cast<size_t>(py) * size + static_cast<size_t>(px);
                const size_t idx = pIdx * 4;
                coverage[pIdx] = combineCoverage(coverage[pIdx], mask * fl, brush.stampBlend);
                const float effA = std::clamp(coverage[pIdx] * op, 0.0f, 1.0f);
                if (erase) {
                    buf.rgba[idx + 3] = static_cast<uint8_t>(std::round(baseRgba[idx + 3] * (1.0f - effA)));
                } else {
                    const float da = baseRgba[idx + 3] / 255.0f;
                    const float outA = effA + da * (1.0f - effA);
                    if (outA > 1e-4f) {
                        buf.rgba[idx]     = static_cast<uint8_t>(std::round(std::clamp((r * effA + baseRgba[idx]     * da * (1.0f - effA)) / outA, 0.0f, 255.0f)));
                        buf.rgba[idx + 1] = static_cast<uint8_t>(std::round(std::clamp((g * effA + baseRgba[idx + 1] * da * (1.0f - effA)) / outA, 0.0f, 255.0f)));
                        buf.rgba[idx + 2] = static_cast<uint8_t>(std::round(std::clamp((b * effA + baseRgba[idx + 2] * da * (1.0f - effA)) / outA, 0.0f, 255.0f)));
                        buf.rgba[idx + 3] = static_cast<uint8_t>(std::round(std::clamp(outA, 0.0f, 1.0f) * 255.0f));
                    }
                }
            }
        }
    }

    void end() { active = false; }
};

} // namespace fm::material
