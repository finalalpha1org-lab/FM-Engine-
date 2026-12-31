// ============================================================================
// FM Engine — Native C++ Procedural Material Node Graph Engine
// (engine/material/MaterialGraphEngine.h)
// ----------------------------------------------------------------------------
// Clean C++ port of the core procedural material architecture from:
//   * MaterialCraft (storytold/materialcraft, MIT OR Apache-2.0)
//       - Deterministic CPU DAG evaluation on whole-number seamless lattices
//       - Content-addressed node hash cache (only downstream edits re-cook)
//       - 36 procedural nodes incl. Shape, TileGenerator, HSL, Curve, Distance,
//         GrayscaleConversion, DirectionalBlur, GradientDynamic, EdgeDamage,
//         SlopeBlur, ChannelShuffle, Warp, DirectionalWarp, Blur, HistogramScan,
//         HeightBlend, Transform2D, NormalFromHeight, AOFromHeight
//       - WGSL shader emission + portable .mcmat JSON serialization
//   * TextureCraft (storytold/texturecraft, MIT OR Apache-2.0)
//       - Full 32 blend-mode compositor math (Normal .. NormalDetail)
//
// Zero external dependencies; compiles identically on PC (C++), WASM, and tests.
// ============================================================================
#pragma once

#include "../core/Image.h"
#include "../core/Math.h"
#include "../rhi/Material.h"
#include "../../shared/Json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// Full 32 TextureCraft-class per-channel blend modes (Normal .. NormalDetail).
enum class MaterialBlendMode {
    Normal = 0,
    Dissolve,
    Darken,
    Multiply,
    ColorBurn,
    LinearBurn,
    DarkerColor,
    Lighten,
    Screen,
    ColorDodge,
    LinearDodge,
    Add,
    LighterColor,
    Overlay,
    SoftLight,
    HardLight,
    VividLight,
    LinearLight,
    PinLight,
    HardMix,
    Difference,
    Exclusion,
    Subtract,
    Divide,
    Hue,
    Saturation,
    Color,
    Luminosity,
    Min,
    Max,
    HeightBlend,
    NormalDetail,
};

inline const std::vector<std::string>& allBlendModeNames() {
    static const std::vector<std::string> names = {
        "normal", "dissolve", "darken", "multiply", "color_burn", "linear_burn",
        "darker_color", "lighten", "screen", "color_dodge", "linear_dodge", "add",
        "lighter_color", "overlay", "soft_light", "hard_light", "vivid_light",
        "linear_light", "pin_light", "hard_mix", "difference", "exclusion",
        "subtract", "divide", "hue", "saturation", "color", "luminosity",
        "min", "max", "height_blend", "normal_detail"
    };
    return names;
}

inline const char* blendModeName(MaterialBlendMode m) {
    const auto& n = allBlendModeNames();
    int i = int(m);
    if (i >= 0 && i < int(n.size())) return n[std::size_t(i)].c_str();
    return "normal";
}

inline MaterialBlendMode blendModeFromName(const std::string& s) {
    const auto& n = allBlendModeNames();
    for (std::size_t i = 0; i < n.size(); ++i) {
        if (s == n[i]) return static_cast<MaterialBlendMode>(i);
    }
    if (s == "softlight") return MaterialBlendMode::SoftLight;
    if (s == "hardlight") return MaterialBlendMode::HardLight;
    if (s == "heightblend") return MaterialBlendMode::HeightBlend;
    if (s == "normal_map_detail" || s == "rnm") return MaterialBlendMode::NormalDetail;
    return MaterialBlendMode::Normal;
}

inline float blendLuminance(float r, float g, float b) {
    return 0.3f * r + 0.59f * g + 0.11f * b; // Exact W3C / TextureCraft crates/core/src/blend.rs
}

inline Vec4 setLuminanceRGB(float r, float g, float b, float l) {
    float d = l - blendLuminance(r, g, b);
    r += d; g += d; b += d;
    float lum = blendLuminance(r, g, b);
    float mn = std::min({r, g, b});
    float mx = std::max({r, g, b});
    if (mn < 0.0f && lum > mn) {
        float s = lum / (lum - mn);
        r = lum + (r - lum) * s; g = lum + (g - lum) * s; b = lum + (b - lum) * s;
    }
    if (mx > 1.0f && mx > lum) {
        float s = (1.0f - lum) / (mx - lum);
        r = lum + (r - lum) * s; g = lum + (g - lum) * s; b = lum + (b - lum) * s;
    }
    return Vec4(fm::clamp(r, 0.0f, 1.0f), fm::clamp(g, 0.0f, 1.0f), fm::clamp(b, 0.0f, 1.0f), 1.0f);
}

inline float rgbSat(float r, float g, float b) {
    return std::max({r, g, b}) - std::min({r, g, b});
}

inline Vec4 setSatRGB(float r, float g, float b, float s) {
    float c[3] = {r, g, b};
    int idx[3] = {0, 1, 2};
    if (c[idx[0]] > c[idx[1]]) std::swap(idx[0], idx[1]);
    if (c[idx[1]] > c[idx[2]]) std::swap(idx[1], idx[2]);
    if (c[idx[0]] > c[idx[1]]) std::swap(idx[0], idx[1]);
    if (c[idx[2]] > c[idx[0]]) {
        c[idx[1]] = ((c[idx[1]] - c[idx[0]]) * s) / (c[idx[2]] - c[idx[0]]);
        c[idx[2]] = s;
    } else {
        c[idx[1]] = 0.0f;
        c[idx[2]] = 0.0f;
    }
    c[idx[0]] = 0.0f;
    return Vec4(c[0], c[1], c[2], 1.0f);
}

inline float blendScalar32(MaterialBlendMode mode, float a, float b) {
    switch (mode) {
        case MaterialBlendMode::Normal:
        case MaterialBlendMode::Dissolve:
        case MaterialBlendMode::HeightBlend:   return b;
        case MaterialBlendMode::Darken:
        case MaterialBlendMode::Min:           return std::min(a, b);
        case MaterialBlendMode::Multiply:      return a * b;
        case MaterialBlendMode::ColorBurn:
            return b <= 0.0001f ? 0.0f : fm::clamp(1.0f - (1.0f - a) / b, 0.0f, 1.0f);
        case MaterialBlendMode::LinearBurn:    return fm::clamp(a + b - 1.0f, 0.0f, 1.0f);
        case MaterialBlendMode::Lighten:
        case MaterialBlendMode::Max:           return std::max(a, b);
        case MaterialBlendMode::Screen:        return 1.0f - (1.0f - a) * (1.0f - b);
        case MaterialBlendMode::ColorDodge:
            return b >= 0.9999f ? 1.0f : fm::clamp(a / (1.0f - b), 0.0f, 1.0f);
        case MaterialBlendMode::LinearDodge:
        case MaterialBlendMode::Add:           return fm::clamp(a + b, 0.0f, 1.0f);
        case MaterialBlendMode::Overlay:
            return a < 0.5f ? (2.0f * a * b) : (1.0f - 2.0f * (1.0f - a) * (1.0f - b));
        case MaterialBlendMode::SoftLight: {
            // Exact W3C piecewise soft-light from TextureCraft crates/core/src/blend.rs
            float aa = fm::clamp(a, 0.0f, 1.0f);
            float bb = fm::clamp(b, 0.0f, 1.0f);
            if (bb <= 0.5f) return aa - (1.0f - 2.0f * bb) * aa * (1.0f - aa);
            float d = aa <= 0.25f ? ((16.0f * aa - 12.0f) * aa + 4.0f) * aa : std::sqrt(aa);
            return aa + (2.0f * bb - 1.0f) * (d - aa);
        }
        case MaterialBlendMode::HardLight:
            return b < 0.5f ? (2.0f * a * b) : (1.0f - 2.0f * (1.0f - a) * (1.0f - b));
        case MaterialBlendMode::VividLight: {
            if (b < 0.5f) {
                float b2 = 2.0f * b;
                return b2 <= 0.0001f ? 0.0f : fm::clamp(1.0f - (1.0f - a) / b2, 0.0f, 1.0f);
            }
            float b2 = 2.0f * (b - 0.5f);
            return b2 >= 0.9999f ? 1.0f : fm::clamp(a / (1.0f - b2), 0.0f, 1.0f);
        }
        case MaterialBlendMode::LinearLight:   return fm::clamp(a + 2.0f * b - 1.0f, 0.0f, 1.0f);
        case MaterialBlendMode::PinLight:
            return b < 0.5f ? std::min(a, 2.0f * b) : std::max(a, 2.0f * b - 1.0f);
        case MaterialBlendMode::HardMix:       return (a + b >= 1.0f) ? 1.0f : 0.0f;
        case MaterialBlendMode::Difference:    return std::fabs(a - b);
        case MaterialBlendMode::Exclusion:     return a + b - 2.0f * a * b;
        case MaterialBlendMode::Subtract:      return fm::clamp(a - b, 0.0f, 1.0f);
        case MaterialBlendMode::Divide:
            return b <= 0.0001f ? 1.0f : fm::clamp(a / b, 0.0f, 1.0f);
        default:                               return b;
    }
}

// Reoriented Normal Mapping (RNM) used by TextureCraft's "normal_detail" blend mode.
inline Vec4 blendNormalDetailRNM(const Vec4& baseN, const Vec4& detN) {
    Vec3 t(baseN.x * 2.0f - 1.0f, baseN.y * 2.0f - 1.0f, baseN.z * 2.0f - 1.0f + 1.0f);
    Vec3 u(detN.x * -2.0f + 1.0f, detN.y * -2.0f + 1.0f, detN.z * 2.0f - 1.0f);
    float d = t.x * u.x + t.y * u.y + t.z * u.z;
    float tz = std::max(0.0001f, t.z);
    Vec3 r(t.x * d / tz - u.x, t.y * d / tz - u.y, t.z * d / tz - u.z);
    float len = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
    if (len > 1e-5f) { r.x /= len; r.y /= len; r.z /= len; }
    else { r = Vec3(0.0f, 0.0f, 1.0f); }
    return Vec4(fm::clamp(r.x * 0.5f + 0.5f, 0.0f, 1.0f),
                fm::clamp(r.y * 0.5f + 0.5f, 0.0f, 1.0f),
                fm::clamp(r.z * 0.5f + 0.5f, 0.0f, 1.0f), 1.0f);
}

inline Vec4 blendColor32(const Vec4& dst, const Vec4& src, MaterialBlendMode mode, float alpha, std::uint32_t pixHash = 0) {
    if (alpha <= 0.0001f) return dst;
    Vec4 res;
    if (mode == MaterialBlendMode::Dissolve) {
        float h = float(pixHash & 0xFFFFu) / 65535.0f;
        return h <= alpha ? src : dst;
    } else if (mode == MaterialBlendMode::DarkerColor) {
        res = blendLuminance(src.x, src.y, src.z) < blendLuminance(dst.x, dst.y, dst.z) ? src : dst;
    } else if (mode == MaterialBlendMode::LighterColor) {
        res = blendLuminance(src.x, src.y, src.z) > blendLuminance(dst.x, dst.y, dst.z) ? src : dst;
    } else if (mode == MaterialBlendMode::Hue) {
        Vec4 s = setSatRGB(src.x, src.y, src.z, rgbSat(dst.x, dst.y, dst.z));
        res = setLuminanceRGB(s.x, s.y, s.z, blendLuminance(dst.x, dst.y, dst.z));
    } else if (mode == MaterialBlendMode::Saturation) {
        Vec4 s = setSatRGB(dst.x, dst.y, dst.z, rgbSat(src.x, src.y, src.z));
        res = setLuminanceRGB(s.x, s.y, s.z, blendLuminance(dst.x, dst.y, dst.z));
    } else if (mode == MaterialBlendMode::Color) {
        res = setLuminanceRGB(src.x, src.y, src.z, blendLuminance(dst.x, dst.y, dst.z));
    } else if (mode == MaterialBlendMode::Luminosity) {
        res = setLuminanceRGB(dst.x, dst.y, dst.z, blendLuminance(src.x, src.y, src.z));
    } else if (mode == MaterialBlendMode::NormalDetail) {
        res = blendNormalDetailRNM(dst, src);
    } else {
        res = Vec4(blendScalar32(mode, dst.x, src.x),
                   blendScalar32(mode, dst.y, src.y),
                   blendScalar32(mode, dst.z, src.z), 1.0f);
    }
    return Vec4(lerp(dst.x, res.x, alpha),
                lerp(dst.y, res.y, alpha),
                lerp(dst.z, res.z, alpha), 1.0f);
}

// ---------------------------------------------------------------------------
// MaterialCraft-parity Procedural DAG Node Graph Engine
// ---------------------------------------------------------------------------
struct MaterialGraphNode {
    std::string id;
    std::string kind = "FBMNoise";
    std::string title;
    float x = 0.0f;
    float y = 0.0f;
    JsonValue params = JsonValue::makeObject({});
};

struct MaterialGraphWire {
    std::string from;
    std::string outPin = "out";
    std::string to;
    std::string inPin = "in";
};

struct BakedGraphMaps {
    int width = 0;
    int height = 0;
    Image albedo;     // RGBA8
    Image normal;     // RGBA8
    Image roughness;  // L8
    Image metallic;   // L8
    Image ao;         // L8
    Image heightMap;  // L8
    PBRMaterial summary;
    std::size_t cacheHits = 0;
    std::size_t nodesCooked = 0;
};

class MaterialGraphEngine {
public:
    static const std::vector<std::string>& supportedKinds() {
        static const std::vector<std::string> kinds = {
            "SolidColor", "FBMNoise", "Voronoi", "Brick", "Checker", "Wood",
            "Stripes", "Ripples", "Grunge", "Shape", "TileGenerator",
            "ColorRamp", "Levels", "HistogramScan", "Invert", "HSL",
            "GrayscaleConversion", "Curve",
            "Math", "ChannelShuffle", "Blend", "HeightBlend",
            "Warp", "DirectionalWarp", "Blur", "DirectionalBlur", "SlopeBlur",
            "Sharpen", "Emboss", "EdgeDamage", "Distance", "GradientDynamic",
            "Transform2D", "NormalFromHeight", "AOFromHeight", "OutputPBR"
        };
        return kinds;
    }

    static std::string resolveKind(const std::string& raw) {
        for (const auto& k : supportedKinds()) if (k == raw) return k;
        if (raw == "Noise" || raw == "UVTransform") return "FBMNoise";
        if (raw == "CurvatureMask") return "HistogramScan";
        if (raw == "PBRBlend") return "Blend";
        if (raw == "PBR") return "OutputPBR";
        if (raw == "Color") return "SolidColor";
        return "FBMNoise";
    }

    static bool wouldCreateCycle(const std::vector<MaterialGraphWire>& wires,
                                 const std::string& fromId,
                                 const std::string& toId) {
        if (fromId == toId) return true;
        std::unordered_set<std::string> visited;
        std::vector<std::string> stack{toId};
        while (!stack.empty()) {
            std::string cur = std::move(stack.back());
            stack.pop_back();
            if (cur == fromId) return true;
            if (!visited.insert(cur).second) continue;
            for (const auto& w : wires) if (w.from == cur) stack.push_back(w.to);
        }
        return false;
    }

    static bool parseGraph(const std::string& nodesJson,
                           const std::string& wiresJson,
                           std::vector<MaterialGraphNode>& outNodes,
                           std::vector<MaterialGraphWire>& outWires) {
        outNodes.clear();
        outWires.clear();
        JsonValue nv, wv;
        if (parseJson(nodesJson, nv) && nv.type() == JsonValue::Type::Array) {
            for (const auto& item : nv.asArray()) {
                if (item.type() != JsonValue::Type::Object) continue;
                MaterialGraphNode n;
                if (auto* x = item.find("id")) if (x->type() == JsonValue::Type::String) n.id = x->asString();
                if (auto* x = item.find("kind")) if (x->type() == JsonValue::Type::String) n.kind = resolveKind(x->asString());
                else if (auto* t = item.find("type")) if (t->type() == JsonValue::Type::String) n.kind = resolveKind(t->asString());
                if (auto* x = item.find("title")) if (x->type() == JsonValue::Type::String) n.title = x->asString();
                if (auto* x = item.find("x")) if (x->type() == JsonValue::Type::Number) n.x = float(x->asNumber());
                if (auto* x = item.find("y")) if (x->type() == JsonValue::Type::Number) n.y = float(x->asNumber());
                if (auto* x = item.find("params")) if (x->type() == JsonValue::Type::Object) n.params = *x;
                if (!n.id.empty()) outNodes.push_back(std::move(n));
            }
        }
        if (parseJson(wiresJson, wv) && wv.type() == JsonValue::Type::Array) {
            for (const auto& item : wv.asArray()) {
                if (item.type() != JsonValue::Type::Object) continue;
                MaterialGraphWire w;
                if (auto* x = item.find("from")) if (x->type() == JsonValue::Type::String) w.from = x->asString();
                if (auto* x = item.find("out")) if (x->type() == JsonValue::Type::String) w.outPin = x->asString();
                if (auto* x = item.find("to")) if (x->type() == JsonValue::Type::String) w.to = x->asString();
                if (auto* x = item.find("in")) if (x->type() == JsonValue::Type::String) w.inPin = x->asString();
                if (!w.from.empty() && !w.to.empty() && w.from != w.to) outWires.push_back(std::move(w));
            }
        }
        return !outNodes.empty();
    }

    // Evaluates a DAG with content-addressed caching keyed by FNV-1a hash.
    BakedGraphMaps evaluate(const std::vector<MaterialGraphNode>& nodes,
                            const std::vector<MaterialGraphWire>& wires,
                            int width, int height) {
        const int W = std::max(4, width);
        const int H = std::max(4, height);
        const std::size_t total = std::size_t(W) * std::size_t(H);

        BakedGraphMaps out;
        out.width = W;
        out.height = H;
        out.albedo = Image(W, H, ImageFormat::RGBA8);
        out.normal = Image(W, H, ImageFormat::RGBA8);
        out.roughness = Image(W, H, ImageFormat::L8);
        out.metallic = Image(W, H, ImageFormat::L8);
        out.ao = Image(W, H, ImageFormat::L8);
        out.heightMap = Image(W, H, ImageFormat::L8);

        std::unordered_map<std::string, const MaterialGraphNode*> nodeMap;
        for (const auto& n : nodes) nodeMap[n.id] = &n;
        std::unordered_map<std::string, const MaterialGraphWire*> inWire;
        for (const auto& w : wires) inWire[w.to + ":" + w.inPin] = &w;

        using FloatBuf = std::vector<float>; // W*H*4 RGBA
        std::unordered_map<std::string, FloatBuf> passCache;
        std::unordered_map<std::string, std::uint64_t> passHash;
        std::unordered_set<std::string> visiting;

        auto pNum = [](const JsonValue& obj, const char* key, float def) -> float {
            if (auto* v = obj.find(key)) if (v->type() == JsonValue::Type::Number) return float(v->asNumber());
            return def;
        };
        auto pBool = [](const JsonValue& obj, const char* key, bool def) -> bool {
            if (auto* v = obj.find(key)) if (v->type() == JsonValue::Type::Bool) return v->asBool();
            return def;
        };
        auto pStr = [](const JsonValue& obj, const char* key, const std::string& def) -> std::string {
            if (auto* v = obj.find(key)) if (v->type() == JsonValue::Type::String) return v->asString();
            return def;
        };
        auto pCol = [](const JsonValue& obj, const char* key, std::array<float, 3> def) -> std::array<float, 3> {
            if (auto* v = obj.find(key)) {
                if (v->type() == JsonValue::Type::Array && v->asArray().size() >= 3) {
                    const auto& a = v->asArray();
                    return {float(a[0].asNumber()), float(a[1].asNumber()), float(a[2].asNumber())};
                }
            }
            return def;
        };

        auto sampleBilinear = [&](const FloatBuf& b, float u, float v, int ch) -> float {
            u = u - std::floor(u);
            v = v - std::floor(v);
            float fx = u * float(W) - 0.5f;
            float fy = v * float(H) - 0.5f;
            int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
            float tx = fx - float(x0), ty = fy - float(y0);
            auto at = [&](int x, int y) {
                int wx = ((x % W) + W) % W;
                int wy = ((y % H) + H) % H;
                return b[(std::size_t(wy) * std::size_t(W) + std::size_t(wx)) * 4 + std::size_t(ch)];
            };
            float top = lerp(at(x0, y0), at(x0 + 1, y0), tx);
            float bot = lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), tx);
            return lerp(top, bot, ty);
        };

        auto evalNode = [&](auto&& self, const std::string& nodeId) -> const FloatBuf& {
            auto itP = passCache.find(nodeId);
            if (itP != passCache.end()) return itP->second;
            static FloatBuf empty;
            auto itN = nodeMap.find(nodeId);
            if (itN == nodeMap.end() || !visiting.insert(nodeId).second) {
                empty.assign(total * 4, 0.5f);
                return empty;
            }
            const MaterialGraphNode& n = *itN->second;
            const JsonValue& p = n.params;

            // Compute content-addressed FNV-1a hash from node kind, params, dims, and upstream hashes
            std::uint64_t hKey = fnv1a(n.kind + "|" + std::to_string(W) + "x" + std::to_string(H) + "|" + serializeJson(p));
            auto getIn = [&](const char* pin) -> const FloatBuf* {
                auto iw = inWire.find(nodeId + ":" + pin);
                if (iw == inWire.end()) return nullptr;
                const FloatBuf& fb = self(self, iw->second->from);
                auto ih = passHash.find(iw->second->from);
                if (ih != passHash.end()) {
                    hKey ^= ih->second + 0x9e3779b97f4a7c15ULL + (hKey << 6) + (hKey >> 2);
                }
                return &fb;
            };

            const FloatBuf* inMain = nullptr;
            const FloatBuf* inA = nullptr;
            const FloatBuf* inB = nullptr;
            const FloatBuf* inWarp = nullptr;
            const FloatBuf* inMask = nullptr;
            if (n.kind == "ColorRamp" || n.kind == "Levels" || n.kind == "HistogramScan" ||
                n.kind == "Invert" || n.kind == "HSL" || n.kind == "GrayscaleConversion" ||
                n.kind == "Curve" || n.kind == "Blur" || n.kind == "DirectionalBlur" ||
                n.kind == "Sharpen" || n.kind == "EdgeDamage" || n.kind == "Distance" ||
                n.kind == "Transform2D" || n.kind == "NormalFromHeight" || n.kind == "AOFromHeight") {
                inMain = getIn("in");
            } else if (n.kind == "Math") {
                inA = getIn("a"); inB = getIn("b");
            } else if (n.kind == "ChannelShuffle") {
                inMain = getIn("in"); inB = getIn("b");
            } else if (n.kind == "Blend" || n.kind == "HeightBlend") {
                inA = getIn("a"); inB = getIn("b"); inMask = getIn("mask");
            } else if (n.kind == "Warp" || n.kind == "DirectionalWarp" || n.kind == "Emboss") {
                inMain = getIn("in"); inWarp = getIn("warp");
            } else if (n.kind == "SlopeBlur") {
                inMain = getIn("in"); inWarp = getIn("slope");
            } else if (n.kind == "GradientDynamic") {
                inMain = getIn("in"); inWarp = getIn("grad");
            } else if (n.kind == "OutputPBR") {
                inMain = getIn("albedo");
            }

            // Content-addressed cache lookup across cook calls
            auto itC = persistentCache_.find(hKey);
            if (itC != persistentCache_.end()) {
                out.cacheHits++;
                visiting.erase(nodeId);
                passHash[nodeId] = hKey;
                return passCache.emplace(nodeId, itC->second).first->second;
            }

            out.nodesCooked++;
            FloatBuf buf(total * 4, 1.0f);
            auto setGray = [&](std::size_t i, float v) {
                v = fm::clamp(v, 0.0f, 1.0f);
                buf[i] = buf[i + 1] = buf[i + 2] = v; buf[i + 3] = 1.0f;
            };

            if (n.kind == "SolidColor") {
                auto c = pCol(p, "color", {0.65f, 0.68f, 0.74f});
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    buf[i] = c[0]; buf[i + 1] = c[1]; buf[i + 2] = c[2]; buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "FBMNoise") {
                float sc = pNum(p, "scale", 4.0f), g = pNum(p, "gain", 0.5f);
                int oct = std::max(1, std::min(6, int(pNum(p, "octaves", 4.0f))));
                int seed = int(pNum(p, "seed", 42.0f));
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
                    setGray((std::size_t(y) * W + x) * 4, fbmTile(float(x) / W, float(y) / H, sc, oct, g, seed));
            } else if (n.kind == "Voronoi") {
                float sc = pNum(p, "scale", 5.0f);
                int seed = int(pNum(p, "seed", 19.0f));
                bool inv = pBool(p, "invert", false);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
                    setGray((std::size_t(y) * W + x) * 4, voronoiTile(float(x) / W, float(y) / H, sc, seed, inv));
            } else if (n.kind == "Brick") {
                float sx = pNum(p, "scaleX", 4.0f), sy = pNum(p, "scaleY", 4.0f), mor = pNum(p, "mortar", 0.08f);
                int seed = int(pNum(p, "seed", 7.0f));
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
                    setGray((std::size_t(y) * W + x) * 4, brickPattern(float(x) / W, float(y) / H, sx, sy, mor, seed));
            } else if (n.kind == "Checker") {
                int sc = std::max(1, int(std::round(pNum(p, "scale", 4.0f))));
                float con = fm::clamp(pNum(p, "contrast", 0.9f), 0.1f, 1.0f);
                float lo = 0.5f - con * 0.45f, hi = 0.5f + con * 0.45f;
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    int cx = int(std::floor((float(x) / W) * sc));
                    int cy = int(std::floor((float(y) / H) * sc));
                    setGray((std::size_t(y) * W + x) * 4, ((cx + cy) & 1) ? hi : lo);
                }
            } else if (n.kind == "Wood") {
                float sc = pNum(p, "scale", 3.0f), rings = pNum(p, "rings", 6.0f), wob = pNum(p, "wobble", 1.8f);
                int seed = int(pNum(p, "seed", 12.0f));
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float u = float(x) / W, v = float(y) / H;
                    float wv = fbmTile(u, v, sc, 3, 0.55f, seed) * wob;
                    setGray((std::size_t(y) * W + x) * 4, 0.5f + 0.48f * std::sin((u * rings + wv) * 6.2831853f));
                }
            } else if (n.kind == "Stripes") {
                float sc = pNum(p, "scale", 10.0f), wp = pNum(p, "warp", 0.4f);
                float ang = pNum(p, "angle", 0.0f) * 0.0174532925f;
                int seed = int(pNum(p, "seed", 33.0f));
                float ca = std::cos(ang), sa = std::sin(ang);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float u = float(x) / W, v = float(y) / H;
                    float ru = u * ca - v * sa, rv = u * sa + v * ca;
                    float wv = fbmTile(u, v, std::max(2.0f, std::round(sc * 0.3f)), 3, 0.5f, seed) * wp;
                    float val = 0.5f + 0.42f * std::sin((ru * sc + wv) * 6.2831853f) * 0.65f +
                                0.2f * tileNoise(ru * 2.0f, rv * sc * 2.0f, std::max(4, int(std::round(sc * 2.0f))), seed + 17);
                    setGray((std::size_t(y) * W + x) * 4, val);
                }
            } else if (n.kind == "Ripples") {
                float sc = pNum(p, "scale", 3.0f), freq = pNum(p, "freq", 8.0f);
                int seed = int(pNum(p, "seed", 5.0f));
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float u = float(x) / W, v = float(y) / H;
                    float d = std::hypot(u - 0.5f, v - 0.5f) * sc;
                    float wv = fbmTile(u, v, sc, 2, 0.5f, seed) * 0.35f;
                    setGray((std::size_t(y) * W + x) * 4, 0.5f + 0.48f * std::sin((d + wv) * freq * 3.14159265f));
                }
            } else if (n.kind == "Grunge") {
                float sc = pNum(p, "scale", 5.0f), det = pNum(p, "roughness", 0.65f);
                int seed = int(pNum(p, "seed", 77.0f));
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float u = float(x) / W, v = float(y) / H;
                    float a = fbmTile(u, v, sc, 4, 0.58f, seed);
                    float b = voronoiTile(u, v, std::max(2.0f, std::round(sc * 1.4f)), seed + 13, false);
                    setGray((std::size_t(y) * W + x) * 4, a * (1.0f - det * 0.4f) + b * (det * 0.4f));
                }
            } else if (n.kind == "ColorRamp") {
                auto cA = pCol(p, "colorA", {0.15f, 0.17f, 0.22f});
                auto cB = pCol(p, "colorB", {0.85f, 0.85f, 0.85f});
                float pA = fm::clamp(pNum(p, "posA", 0.2f), 0.0f, 0.98f);
                float pB = fm::clamp(pNum(p, "posB", 0.8f), pA + 0.01f, 1.0f);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    float f = inMain ? (*inMain)[i] : (float(x) / W);
                    float t = smoothstep(pA, pB, f);
                    buf[i] = lerp(cA[0], cB[0], t);
                    buf[i + 1] = lerp(cA[1], cB[1], t);
                    buf[i + 2] = lerp(cA[2], cB[2], t);
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "Levels") {
                float lo = fm::clamp(pNum(p, "low", 0.15f), 0.0f, 0.98f);
                float hi = fm::clamp(pNum(p, "high", 0.85f), lo + 0.01f, 1.0f);
                float invG = 1.0f / fm::clamp(pNum(p, "gamma", 1.0f), 0.15f, 4.0f);
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float v = inMain ? (*inMain)[i] : 0.5f;
                    setGray(i, std::pow(fm::clamp((v - lo) / (hi - lo), 0.0f, 1.0f), invG));
                }
            } else if (n.kind == "HistogramScan") {
                // Exact translation of TextureCraft crates/compose/src/histogram_scan.rs
                float pos = fm::clamp(pNum(p, "position", 0.5f), 0.0f, 1.0f);
                float con = fm::clamp(pNum(p, "contrast", 0.5f), 0.0f, 1.0f);
                float width = 1.0f - con;
                float low = (1.0f - pos) * (1.0f + width) - width;
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float v = inMain ? (*inMain)[i] : 0.5f;
                    float o = 0.0f;
                    if (pos <= 0.0f) o = 0.0f;
                    else if (pos >= 1.0f) o = 1.0f;
                    else if (width <= 1.1920929e-7f) o = (v >= low) ? 1.0f : 0.0f;
                    else o = fm::clamp((v - low) / width, 0.0f, 1.0f);
                    setGray(i, o);
                }
            } else if (n.kind == "Invert") {
                float amt = fm::clamp(pNum(p, "amount", 1.0f), 0.0f, 1.0f);
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float r = inMain ? (*inMain)[i] : 0.5f;
                    float g1 = inMain ? (*inMain)[i + 1] : 0.5f;
                    float b = inMain ? (*inMain)[i + 2] : 0.5f;
                    buf[i] = lerp(r, 1.0f - r, amt);
                    buf[i + 1] = lerp(g1, 1.0f - g1, amt);
                    buf[i + 2] = lerp(b, 1.0f - b, amt);
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "Math") {
                std::string op = pStr(p, "op", "multiply");
                float vb = pNum(p, "valueB", 0.5f);
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float a = inA ? (*inA)[i] : 0.5f;
                    float b = inB ? (*inB)[i] : vb;
                    float o = a;
                    if (op == "add") o = a + b;
                    else if (op == "subtract") o = a - b;
                    else if (op == "multiply") o = a * b;
                    else if (op == "min") o = std::min(a, b);
                    else if (op == "max") o = std::max(a, b);
                    else if (op == "power") o = std::pow(fm::clamp(a, 0.0f, 1.0f), fm::clamp(b, 0.05f, 8.0f));
                    setGray(i, o);
                }
            } else if (n.kind == "Blend") {
                MaterialBlendMode mode = blendModeFromName(pStr(p, "mode", "normal"));
                float op = fm::clamp(pNum(p, "opacity", 0.7f), 0.0f, 1.0f);
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float t = fm::clamp((inMask ? (*inMask)[i] : 1.0f) * op, 0.0f, 1.0f);
                    Vec4 dst(inA ? (*inA)[i] : 0.4f, inA ? (*inA)[i + 1] : 0.4f, inA ? (*inA)[i + 2] : 0.4f, 1.0f);
                    Vec4 src(inB ? (*inB)[i] : 0.7f, inB ? (*inB)[i + 1] : 0.7f, inB ? (*inB)[i + 2] : 0.7f, 1.0f);
                    Vec4 o = blendColor32(dst, src, mode, t, std::uint32_t(i));
                    buf[i] = o.x; buf[i + 1] = o.y; buf[i + 2] = o.z; buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "HeightBlend") {
                float offset = pNum(p, "offset", 0.0f);
                float contrast = std::max(0.01f, pNum(p, "contrast", 0.25f));
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float a = inA ? (*inA)[i] : 0.5f;
                    float b = inB ? (*inB)[i] : 0.5f;
                    float m = inMask ? (*inMask)[i] : 0.5f;
                    float d = (b + offset) - (a + (1.0f - m) * 0.25f);
                    float w = smoothstep(-contrast, contrast, d);
                    setGray(i, lerp(a, b, w));
                }
            } else if (n.kind == "Warp" || n.kind == "DirectionalWarp") {
                float intensity = pNum(p, "intensity", 0.08f);
                float ang = (n.kind == "DirectionalWarp" ? pNum(p, "angle", 0.0f) : 0.0f) * 0.0174532925f;
                float dxDir = std::cos(ang), dyDir = std::sin(ang);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    float u = float(x) / W, v = float(y) / H;
                    if (inMain) {
                        float wv = inWarp ? ((*inWarp)[i] - 0.5f) * 2.0f : 0.0f;
                        float nu = u + (n.kind == "DirectionalWarp" ? dxDir * wv : wv) * intensity;
                        float nv = v + (n.kind == "DirectionalWarp" ? dyDir * wv : wv * 0.7f) * intensity;
                        buf[i] = sampleBilinear(*inMain, nu, nv, 0);
                        buf[i + 1] = sampleBilinear(*inMain, nu, nv, 1);
                        buf[i + 2] = sampleBilinear(*inMain, nu, nv, 2);
                        buf[i + 3] = 1.0f;
                    } else setGray(i, 0.5f);
                }
            } else if (n.kind == "Blur") {
                int rad = std::max(1, std::min(6, int(std::round(pNum(p, "radius", 2.0f)))));
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    if (!inMain) { setGray(i, 0.5f); continue; }
                    float sr = 0, sg = 0, sb = 0, sw = 0;
                    for (int oy = -rad; oy <= rad; ++oy) for (int ox = -rad; ox <= rad; ++ox) {
                        float w = std::exp(-float(ox * ox + oy * oy) / (2.0f * rad * rad + 0.5f));
                        int wx = ((x + ox) % W + W) % W, wy = ((y + oy) % H + H) % H;
                        std::size_t k = (std::size_t(wy) * W + wx) * 4;
                        sr += (*inMain)[k] * w; sg += (*inMain)[k + 1] * w; sb += (*inMain)[k + 2] * w; sw += w;
                    }
                    buf[i] = sr / sw; buf[i + 1] = sg / sw; buf[i + 2] = sb / sw; buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "Sharpen") {
                // Exact translation of MaterialCraft crates/nodes/src/atomic/sharpen.rs (4-neighbor Laplacian)
                float intensity = fm::clamp(pNum(p, "intensity", 1.0f), 0.0f, 10.0f);
                float shortSide = float(std::min(W, H));
                float hw = intensity * shortSide / float(std::max(1, W));
                float vw = intensity * shortSide / float(std::max(1, H));
                float cw = 1.0f + 2.0f * (hw + vw);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    if (!inMain) { setGray(i, 0.5f); continue; }
                    int xl = ((x - 1) % W + W) % W, xr = (x + 1) % W;
                    int yt = ((y - 1) % H + H) % H, yb = (y + 1) % H;
                    for (int ch = 0; ch < 3; ++ch) {
                        float c = (*inMain)[i + ch];
                        float l = (*inMain)[(std::size_t(y) * W + xl) * 4 + ch];
                        float r = (*inMain)[(std::size_t(y) * W + xr) * 4 + ch];
                        float t = (*inMain)[(std::size_t(yt) * W + x) * 4 + ch];
                        float b = (*inMain)[(std::size_t(yb) * W + x) * 4 + ch];
                        buf[i + ch] = fm::clamp(c * cw - hw * (l + r) - vw * (t + b), 0.0f, 1.0f);
                    }
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "Emboss") {
                // Exact translation of MaterialCraft crates/nodes/src/atomic/emboss.rs
                float intensity = fm::clamp(pNum(p, "intensity", 5.0f), 0.0f, 32.0f) * (float(std::min(W, H)) / 256.0f);
                float ang = pNum(p, "angle", 0.0f) * 0.0174532925f;
                float lx = std::cos(ang) * intensity, ly = std::sin(ang) * intensity;
                auto hi = pCol(p, "highlight", {1.0f, 1.0f, 1.0f});
                auto sh = pCol(p, "shadow", {0.0f, 0.0f, 0.0f});
                float shW[3] = {1.0f - sh[0], 1.0f - sh[1], 1.0f - sh[2]};
                float hiW[3] = {hi[0], hi[1], hi[2]};
                auto sH = [&](int x, int y) {
                    const auto* src = inWarp ? inWarp : inMain;
                    if (!src) return 0.5f;
                    int wx = ((x % W) + W) % W, wy = ((y % H) + H) % H;
                    return (*src)[(std::size_t(wy) * W + wx) * 4];
                };
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    float c = sH(x, y);
                    float dx = c - sH(x - 1, y);
                    float dy = c - sH(x, y - 1);
                    float light = ly * dy + lx * dx;
                    const float* w = (light >= 0.0f) ? hiW : shW;
                    for (int ch = 0; ch < 3; ++ch) {
                        float base = inMain ? (*inMain)[i + ch] : c;
                        buf[i + ch] = fm::clamp(base + light * w[ch], 0.0f, 1.0f);
                    }
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "Transform2D") {
                float sc = std::max(0.1f, pNum(p, "scale", 1.0f));
                float ox = pNum(p, "offsetX", 0.0f), oy = pNum(p, "offsetY", 0.0f);
                float ang = pNum(p, "angle", 0.0f) * 0.0174532925f;
                float ca = std::cos(ang), sa = std::sin(ang);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    if (!inMain) { setGray(i, 0.5f); continue; }
                    float u = (float(x) / W - 0.5f) * sc, v = (float(y) / H - 0.5f) * sc;
                    float ru = u * ca - v * sa + 0.5f + ox;
                    float rv = u * sa + v * ca + 0.5f + oy;
                    buf[i] = sampleBilinear(*inMain, ru, rv, 0);
                    buf[i + 1] = sampleBilinear(*inMain, ru, rv, 1);
                    buf[i + 2] = sampleBilinear(*inMain, ru, rv, 2);
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "NormalFromHeight") {
                // Exact translation of MaterialCraft crates/nodes/src/atomic/normal.rs (backward differences)
                float rawInt = fm::clamp(pNum(p, "intensity", 1.5f), 0.0f, 10.0f);
                float str = rawInt * float(W) / 256.0f * 2.0f;
                bool directx = pBool(p, "directx", false);
                auto sH = [&](int x, int y) {
                    if (!inMain) return 0.5f;
                    int wx = ((x % W) + W) % W, wy = ((y % H) + H) % H;
                    return (*inMain)[(std::size_t(wy) * W + wx) * 4];
                };
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float h = sH(x, y);
                    float dx = h - sH(x - 1, y);
                    float dy = h - sH(x, y - 1);
                    float nx = -dx * str, ny = dy * str, nz = 1.0f;
                    if (directx) ny = -ny;
                    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    buf[i] = (nx / len) * 0.5f + 0.5f;
                    buf[i + 1] = (ny / len) * 0.5f + 0.5f;
                    buf[i + 2] = (nz / len) * 0.5f + 0.5f;
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "AOFromHeight") {
                float depth = fm::clamp(pNum(p, "depth", 1.0f), 0.1f, 4.0f);
                auto sH = [&](int x, int y) {
                    if (!inMain) return 0.5f;
                    int wx = ((x % W) + W) % W, wy = ((y % H) + H) % H;
                    return (*inMain)[(std::size_t(wy) * W + wx) * 4];
                };
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float c = sH(x, y), occ = 0.0f;
                    const int dirs[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
                    for (auto& d : dirs) {
                        for (int s = 1; s <= 3; ++s) {
                            float nh = sH(x + d[0] * s, y + d[1] * s);
                            occ += std::max(0.0f, nh - c) / float(s);
                        }
                    }
                    setGray((std::size_t(y) * W + x) * 4, fm::clamp(1.0f - (occ / 8.0f) * depth * 1.4f, 0.0f, 1.0f));
                }
            } else if (n.kind == "Shape") {
                std::string shape = pStr(p, "shape", "circle");
                float sc = std::max(0.1f, pNum(p, "scale", 0.72f));
                float soft = fm::clamp(pNum(p, "softness", 0.08f), 0.005f, 0.5f);
                float ang = pNum(p, "angle", 0.0f) * 0.0174532925f;
                float ca = std::cos(ang), sa = std::sin(ang);
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float px0 = (float(x) / W - 0.5f) * 2.0f;
                    float py0 = (float(y) / H - 0.5f) * 2.0f;
                    float rx = (px0 * ca - py0 * sa) / sc;
                    float ry = (px0 * sa + py0 * ca) / sc;
                    float d = std::hypot(rx, ry);
                    if (shape == "square") d = std::max(std::fabs(rx), std::fabs(ry));
                    else if (shape == "diamond") d = std::fabs(rx) + std::fabs(ry);
                    else if (shape == "hexagon") d = std::max(std::fabs(rx) * 0.8660254f + std::fabs(ry) * 0.5f, std::fabs(ry));
                    else if (shape == "ring") d = std::fabs(std::hypot(rx, ry) - 0.68f) / 0.28f;
                    else if (shape == "cross") d = std::max(std::min(std::fabs(rx), std::fabs(ry)) / 0.34f, std::max(std::fabs(rx), std::fabs(ry)));
                    else if (shape == "star") {
                        float a = std::atan2(ry, rx);
                        float k = std::fabs(std::cos(a * 2.5f));
                        d = std::hypot(rx, ry) / (0.45f + 0.55f * k * k);
                    }
                    setGray((std::size_t(y) * W + x) * 4, 1.0f - smoothstep(1.0f - soft, 1.0f + soft * 0.1f, d));
                }
            } else if (n.kind == "TileGenerator") {
                int cx = std::max(1, int(std::round(pNum(p, "countX", 4.0f))));
                int cy = std::max(1, int(std::round(pNum(p, "countY", 4.0f))));
                float gap = fm::clamp(pNum(p, "gap", 0.08f), 0.0f, 0.42f);
                float jit = fm::clamp(pNum(p, "jitter", 0.25f), 0.0f, 1.0f);
                int seed = int(pNum(p, "seed", 17.0f));
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float fx = (float(x) / W) * float(cx);
                    float fy = (float(y) / H) * float(cy);
                    int ix = int(std::floor(fx)), iy = int(std::floor(fy));
                    float lx = fx - float(ix), ly = fy - float(iy);
                    float rnd = hash2(wrapInt(ix, cx), wrapInt(iy, cy), seed);
                    float mask = (lx < gap || lx > 1.0f - gap || ly < gap || ly > 1.0f - gap) ? 0.0f : 1.0f;
                    float bevel = smoothstep(gap, gap + 0.08f, lx) * smoothstep(gap, gap + 0.08f, 1.0f - lx) *
                                  smoothstep(gap, gap + 0.08f, ly) * smoothstep(gap, gap + 0.08f, 1.0f - ly);
                    setGray((std::size_t(y) * W + x) * 4, mask * (1.0f - jit * 0.55f + jit * 0.55f * rnd) * (0.65f + 0.35f * bevel));
                }
            } else if (n.kind == "HSL") {
                float hShift = pNum(p, "hueShift", 0.0f);
                float sat = fm::clamp(pNum(p, "saturation", 1.0f), 0.0f, 2.0f);
                float light = fm::clamp(pNum(p, "lightness", 0.0f), -0.8f, 0.8f);
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float r = inMain ? (*inMain)[i] : 0.5f;
                    float g1 = inMain ? (*inMain)[i + 1] : 0.5f;
                    float b = inMain ? (*inMain)[i + 2] : 0.5f;
                    auto rgb = shiftHslRgb(r, g1, b, hShift, sat, light);
                    buf[i] = rgb[0]; buf[i + 1] = rgb[1]; buf[i + 2] = rgb[2]; buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "GrayscaleConversion") {
                std::string mode = pStr(p, "mode", "luma");
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float r = inMain ? (*inMain)[i] : 0.5f;
                    float g1 = inMain ? (*inMain)[i + 1] : 0.5f;
                    float b = inMain ? (*inMain)[i + 2] : 0.5f;
                    float v = 0.2126f * r + 0.7152f * g1 + 0.0722f * b;
                    if (mode == "average") v = (r + g1 + b) / 3.0f;
                    else if (mode == "max") v = std::max({r, g1, b});
                    else if (mode == "red") v = r;
                    else if (mode == "green") v = g1;
                    else if (mode == "blue") v = b;
                    setGray(i, v);
                }
            } else if (n.kind == "Curve") {
                float p0 = fm::clamp(pNum(p, "shadow", 0.0f), 0.0f, 1.0f);
                float p1 = fm::clamp(pNum(p, "mid", 0.5f), 0.0f, 1.0f);
                float p2 = fm::clamp(pNum(p, "highlight", 1.0f), 0.0f, 1.0f);
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    for (int ch = 0; ch < 3; ++ch) {
                        float t = fm::clamp(inMain ? (*inMain)[i + ch] : 0.5f, 0.0f, 1.0f);
                        float u = 1.0f - t;
                        buf[i + ch] = fm::clamp(u * u * p0 + 2.0f * u * t * p1 + t * t * p2, 0.0f, 1.0f);
                    }
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "DirectionalBlur") {
                float ang = pNum(p, "angle", 0.0f) * 0.0174532925f;
                float dist = fm::clamp(pNum(p, "distance", 0.06f), 0.0f, 0.35f);
                int samples = std::max(3, std::min(15, int(std::round(pNum(p, "samples", 7.0f)))));
                float dx = std::cos(ang) * dist, dy = std::sin(ang) * dist;
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    if (!inMain) { setGray(i, 0.5f); continue; }
                    float sr = 0, sg = 0, sb = 0;
                    for (int s = 0; s < samples; ++s) {
                        float t = float(s) / float(samples - 1) - 0.5f;
                        float nu = float(x) / W + dx * t;
                        float nv = float(y) / H + dy * t;
                        sr += sampleBilinear(*inMain, nu, nv, 0);
                        sg += sampleBilinear(*inMain, nu, nv, 1);
                        sb += sampleBilinear(*inMain, nu, nv, 2);
                    }
                    float invS = 1.0f / float(samples);
                    buf[i] = sr * invS; buf[i + 1] = sg * invS; buf[i + 2] = sb * invS; buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "Distance") {
                float thr = fm::clamp(pNum(p, "threshold", 0.5f), 0.02f, 0.98f);
                int rad = std::max(1, std::min(8, int(std::round(pNum(p, "radius", 5.0f)))));
                auto sH = [&](int x, int y) {
                    if (!inMain) return 0.5f;
                    return (*inMain)[(std::size_t(wrapInt(y, H)) * W + wrapInt(x, W)) * 4];
                };
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float minD = float(rad + 1);
                    for (int oy = -rad; oy <= rad; ++oy) for (int ox = -rad; ox <= rad; ++ox) {
                        if (sH(x + ox, y + oy) >= thr) {
                            float d = std::hypot(float(ox), float(oy));
                            if (d < minD) minD = d;
                        }
                    }
                    setGray((std::size_t(y) * W + x) * 4, fm::clamp(1.0f - minD / float(rad), 0.0f, 1.0f));
                }
            } else if (n.kind == "GradientDynamic") {
                float pA = fm::clamp(pNum(p, "posA", 0.0f), 0.0f, 0.98f);
                float pB = fm::clamp(pNum(p, "posB", 1.0f), pA + 0.01f, 1.0f);
                float inten = fm::clamp(pNum(p, "intensity", 1.0f), 0.0f, 1.0f);
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    float f = inMain ? (*inMain)[i] : 0.5f;
                    float t = smoothstep(pA, pB, f);
                    int gx = std::max(0, std::min(W - 1, int(std::floor(t * float(W - 1)))));
                    std::size_t gi = std::size_t(gx) * 4;
                    float gr = inWarp ? (*inWarp)[gi] : t;
                    float gg = inWarp ? (*inWarp)[gi + 1] : t;
                    float gb = inWarp ? (*inWarp)[gi + 2] : t;
                    float br = inMain ? (*inMain)[i] : f;
                    float bg = inMain ? (*inMain)[i + 1] : f;
                    float bb = inMain ? (*inMain)[i + 2] : f;
                    buf[i] = lerp(br, gr, inten);
                    buf[i + 1] = lerp(bg, gg, inten);
                    buf[i + 2] = lerp(bb, gb, inten);
                    buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "EdgeDamage") {
                int rad = std::max(1, std::min(5, int(std::round(pNum(p, "width", 1.5f)))));
                float wear = fm::clamp(pNum(p, "wear", 0.65f), 0.0f, 1.0f);
                float con = fm::clamp(pNum(p, "contrast", 0.55f), 0.05f, 1.0f);
                auto sH = [&](int x, int y) {
                    if (!inMain) return 0.5f;
                    return (*inMain)[(std::size_t(wrapInt(y, H)) * W + wrapInt(x, W)) * 4];
                };
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    float c = sH(x, y);
                    float avg = (sH(x - rad, y) + sH(x + rad, y) + sH(x, y - rad) + sH(x, y + rad)) * 0.25f;
                    float conv = std::max(0.0f, c - avg) * (2.5f + wear * 5.0f);
                    float nv = fbmTile(float(x) / W, float(y) / H, 6.0f, 3, 0.55f, 73);
                    setGray((std::size_t(y) * W + x) * 4, smoothstep(0.18f - con * 0.14f, 0.35f + (1.0f - con) * 0.35f, conv + (nv - 0.45f) * wear * 0.35f));
                }
            } else if (n.kind == "SlopeBlur") {
                const FloatBuf* sMap = inWarp ? inWarp : inMain;
                float intensity = fm::clamp(pNum(p, "intensity", 0.12f), 0.0f, 0.6f);
                int samples = std::max(2, std::min(8, int(std::round(pNum(p, "samples", 4.0f)))));
                std::string mode = pStr(p, "mode", "blur");
                auto sH = [&](int x, int y) {
                    if (!sMap) return 0.5f;
                    return (*sMap)[(std::size_t(wrapInt(y, H)) * W + wrapInt(x, W)) * 4];
                };
                for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                    std::size_t i = (std::size_t(y) * W + x) * 4;
                    if (!inMain) { setGray(i, 0.5f); continue; }
                    float gx = sH(x + 1, y) - sH(x - 1, y);
                    float gy = sH(x, y + 1) - sH(x, y - 1);
                    float sr = (mode == "min") ? 1.0f : 0.0f, sg = sr, sb = sr;
                    for (int s = 0; s < samples; ++s) {
                        float t = float(s + 1) / float(samples);
                        float su = float(x) / W + gx * intensity * t;
                        float sv = float(y) / H + gy * intensity * t;
                        float r = sampleBilinear(*inMain, su, sv, 0);
                        float g1 = sampleBilinear(*inMain, su, sv, 1);
                        float b = sampleBilinear(*inMain, su, sv, 2);
                        if (mode == "min") { sr = std::min(sr, r); sg = std::min(sg, g1); sb = std::min(sb, b); }
                        else if (mode == "max") { sr = std::max(sr, r); sg = std::max(sg, g1); sb = std::max(sb, b); }
                        else { sr += r; sg += g1; sb += b; }
                    }
                    if (mode == "blur") { float invS = 1.0f / float(samples); sr *= invS; sg *= invS; sb *= invS; }
                    buf[i] = sr; buf[i + 1] = sg; buf[i + 2] = sb; buf[i + 3] = 1.0f;
                }
            } else if (n.kind == "ChannelShuffle") {
                std::string rSrc = pStr(p, "rSrc", "r");
                std::string gSrc = pStr(p, "gSrc", "g");
                std::string bSrc = pStr(p, "bSrc", "b");
                auto pick = [&](const std::string& src, std::size_t i) {
                    float r = inMain ? (*inMain)[i] : 0.5f;
                    float g1 = inMain ? (*inMain)[i + 1] : 0.5f;
                    float b = inMain ? (*inMain)[i + 2] : 0.5f;
                    if (src == "r") return r;
                    if (src == "g") return g1;
                    if (src == "b") return b;
                    if (src == "luma") return 0.2126f * r + 0.7152f * g1 + 0.0722f * b;
                    if (src == "aux") return inB ? (*inB)[i] : 0.5f;
                    if (src == "one") return 1.0f;
                    if (src == "zero") return 0.0f;
                    return r;
                };
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    buf[i] = pick(rSrc, i);
                    buf[i + 1] = pick(gSrc, i);
                    buf[i + 2] = pick(bSrc, i);
                    buf[i + 3] = 1.0f;
                }
            } else { // OutputPBR
                auto da = pCol(p, "albedo", {0.62f, 0.68f, 0.78f});
                for (std::size_t i = 0; i < total * 4; i += 4) {
                    buf[i] = inMain ? (*inMain)[i] : da[0];
                    buf[i + 1] = inMain ? (*inMain)[i + 1] : da[1];
                    buf[i + 2] = inMain ? (*inMain)[i + 2] : da[2];
                    buf[i + 3] = 1.0f;
                }
            }

            if (persistentCache_.size() > 64) persistentCache_.clear();
            persistentCache_[hKey] = buf;
            visiting.erase(nodeId);
            passHash[nodeId] = hKey;
            return passCache.emplace(nodeId, std::move(buf)).first->second;
        };

        const MaterialGraphNode* outNode = nullptr;
        for (const auto& n : nodes) if (n.kind == "OutputPBR") { outNode = &n; break; }
        auto outPinBuf = [&](const char* pin) -> const FloatBuf* {
            if (!outNode) return nullptr;
            auto iw = inWire.find(outNode->id + ":" + pin);
            return iw == inWire.end() ? nullptr : &evalNode(evalNode, iw->second->from);
        };

        const FloatBuf* albF = outPinBuf("albedo");
        const FloatBuf* rghF = outPinBuf("roughness");
        const FloatBuf* metF = outPinBuf("metallic");
        const FloatBuf* hgtF = outPinBuf("height");
        const FloatBuf* aoF  = outPinBuf("ao");
        const FloatBuf* nrmF = outPinBuf("normal");

        JsonValue emptyObj = JsonValue::makeObject({});
        const JsonValue& op = outNode ? outNode->params : emptyObj;
        auto defAlb = pCol(op, "albedo", {0.62f, 0.68f, 0.78f});
        float defRgh = fm::clamp(pNum(op, "roughness", 0.5f), 0.04f, 1.0f);
        float defMet = fm::clamp(pNum(op, "metallic", 0.0f), 0.0f, 1.0f);
        float defAo  = fm::clamp(pNum(op, "ao", 0.95f), 0.1f, 1.0f);
        float nStr   = fm::clamp(pNum(op, "normalStrength", 1.5f), 0.0f, 6.0f) * 0.45f;

        std::vector<float> hScalar(total, 0.5f);
        double sumR = 0, sumG = 0, sumB = 0, sumM = 0, sumRough = 0, sumAO = 0;
        for (std::size_t idx = 0; idx < total; ++idx) {
            std::size_t i = idx * 4;
            int x = int(idx % std::size_t(W)), y = int(idx / std::size_t(W));
            float r = fm::clamp(albF ? (*albF)[i] : defAlb[0], 0.0f, 1.0f);
            float g = fm::clamp(albF ? (*albF)[i + 1] : defAlb[1], 0.0f, 1.0f);
            float b = fm::clamp(albF ? (*albF)[i + 2] : defAlb[2], 0.0f, 1.0f);
            float rv = fm::clamp(rghF ? (*rghF)[i] : defRgh, 0.04f, 1.0f);
            float mv = fm::clamp(metF ? (*metF)[i] : defMet, 0.0f, 1.0f);
            float hv = fm::clamp(hgtF ? (*hgtF)[i] : 0.5f, 0.0f, 1.0f);
            float av = fm::clamp(aoF ? (0.45f + 0.55f * (*aoF)[i]) : defAo, 0.0f, 1.0f);
            hScalar[idx] = hv;

            out.albedo.put_pixel(x, y, std::uint8_t(r * 255.0f), std::uint8_t(g * 255.0f), std::uint8_t(b * 255.0f), 255);
            out.roughness.put_pixel(x, y, std::uint8_t(rv * 255.0f), 0, 0, 255);
            out.metallic.put_pixel(x, y, std::uint8_t(mv * 255.0f), 0, 0, 255);
            out.heightMap.put_pixel(x, y, std::uint8_t(hv * 255.0f), 0, 0, 255);
            out.ao.put_pixel(x, y, std::uint8_t(av * 255.0f), 0, 0, 255);
            sumR += r; sumG += g; sumB += b; sumM += mv; sumRough += rv; sumAO += av;
        }

        auto sH = [&](int x, int y) {
            int wx = ((x % W) + W) % W, wy = ((y % H) + H) % H;
            return hScalar[std::size_t(wy) * std::size_t(W) + std::size_t(wx)];
        };
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                std::size_t i = (std::size_t(y) * W + x) * 4;
                if (nrmF) {
                    out.normal.put_pixel(x, y,
                        std::uint8_t(fm::clamp((*nrmF)[i], 0.0f, 1.0f) * 255.0f),
                        std::uint8_t(fm::clamp((*nrmF)[i + 1], 0.0f, 1.0f) * 255.0f),
                        std::uint8_t(fm::clamp((*nrmF)[i + 2], 0.0f, 1.0f) * 255.0f), 255);
                } else {
                    float dx = (sH(x + 1, y - 1) + 2 * sH(x + 1, y) + sH(x + 1, y + 1)) -
                               (sH(x - 1, y - 1) + 2 * sH(x - 1, y) + sH(x - 1, y + 1));
                    float dy = (sH(x - 1, y + 1) + 2 * sH(x, y + 1) + sH(x + 1, y + 1)) -
                               (sH(x - 1, y - 1) + 2 * sH(x, y - 1) + sH(x + 1, y - 1));
                    float nx = -dx * nStr, ny = -dy * nStr, nz = 1.0f;
                    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    out.normal.put_pixel(x, y,
                        std::uint8_t(((nx / len) * 0.5f + 0.5f) * 255.0f),
                        std::uint8_t(((ny / len) * 0.5f + 0.5f) * 255.0f),
                        std::uint8_t(((nz / len) * 0.5f + 0.5f) * 255.0f), 255);
                }
            }
        }
        double inv = 1.0 / double(total);
        out.summary.albedo = Vec4(float(sumR * inv), float(sumG * inv), float(sumB * inv), 1.0f);
        out.summary.metallic = float(sumM * inv);
        out.summary.roughness = float(sumRough * inv);
        out.summary.ao = float(sumAO * inv);
        out.summary.normalScale = nStr;
        return out;
    }

    void clearCache() { persistentCache_.clear(); }

private:
    std::unordered_map<std::uint64_t, std::vector<float>> persistentCache_;

    static std::uint64_t fnv1a(const std::string& s) {
        std::uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
        return h;
    }
    static std::array<float, 3> shiftHslRgb(float r, float g, float b, float hueShift, float satScale, float lightShift) {
        float mx = std::max({r, g, b}), mn = std::min({r, g, b});
        float h = 0.0f, s = 0.0f, l = (mx + mn) * 0.5f;
        float d = mx - mn;
        if (d > 1e-6f) {
            s = l > 0.5f ? d / (2.0f - mx - mn) : d / (mx + mn);
            if (mx == r) h = (g - b) / d + (g < b ? 6.0f : 0.0f);
            else if (mx == g) h = (b - r) / d + 2.0f;
            else h = (r - g) / d + 4.0f;
            h /= 6.0f;
        }
        h = h + hueShift;
        h = h - std::floor(h);
        s = fm::clamp(s * satScale, 0.0f, 1.0f);
        l = fm::clamp(l + lightShift, 0.0f, 1.0f);
        if (s <= 1e-6f) return {l, l, l};
        float q = l < 0.5f ? l * (1.0f + s) : l + s - l * s;
        float p = 2.0f * l - q;
        auto hue2rgb = [&](float t) {
            if (t < 0.0f) t += 1.0f;
            if (t > 1.0f) t -= 1.0f;
            if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
            if (t < 0.5f) return q;
            if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
            return p;
        };
        return {fm::clamp(hue2rgb(h + 1.0f / 3.0f), 0.0f, 1.0f),
                fm::clamp(hue2rgb(h), 0.0f, 1.0f),
                fm::clamp(hue2rgb(h - 1.0f / 3.0f), 0.0f, 1.0f)};
    }
    static float smoothstep(float e0, float e1, float x) {
        float t = fm::clamp((x - e0) / (e1 - e0 == 0.0f ? 1e-6f : (e1 - e0)), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
    static int wrapInt(int i, int p) {
        int m = std::max(1, p);
        return ((i % m) + m) % m;
    }
    static float hash2(int ix, int iy, int seed) {
        std::uint32_t n = std::uint32_t(ix) * 374761393u + std::uint32_t(iy) * 668265263u + std::uint32_t(seed) * 1442695041u;
        n = (n ^ (n >> 13)) * 1274126177u;
        return float((n ^ (n >> 16)) & 0xFFFFFFFFu) / 4294967295.0f;
    }
    static float tileNoise(float x, float y, float period, int seed) {
        int p = std::max(1, int(std::round(period)));
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        float fx = x - float(ix), fy = y - float(iy);
        float ux = fx * fx * (3.0f - 2.0f * fx), uy = fy * fy * (3.0f - 2.0f * fy);
        int x0 = wrapInt(ix, p), x1 = wrapInt(ix + 1, p);
        int y0 = wrapInt(iy, p), y1 = wrapInt(iy + 1, p);
        float a = hash2(x0, y0, seed), b = hash2(x1, y0, seed);
        float c = hash2(x0, y1, seed), d = hash2(x1, y1, seed);
        return lerp(lerp(a, b, ux), lerp(c, d, ux), uy);
    }
    static float fbmTile(float u, float v, float scale, int octaves, float gain, int seed) {
        float sum = 0.0f, amp = 0.5f, norm = 0.0f;
        float freq = std::max(1.0f, std::round(scale));
        int oct = std::max(1, std::min(6, octaves));
        float g = fm::clamp(gain, 0.15f, 0.9f);
        for (int o = 0; o < oct; ++o) {
            sum += tileNoise(u * freq, v * freq, freq, seed + o * 31) * amp;
            norm += amp; amp *= g; freq *= 2.0f;
        }
        return sum / (norm > 0.0f ? norm : 1.0f);
    }
    static float voronoiTile(float u, float v, float scale, int seed, bool invert) {
        int p = std::max(1, int(std::round(scale)));
        float x = u * float(p), y = v * float(p);
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        float minD = 9.0f;
        for (int oy = -1; oy <= 1; ++oy) {
            for (int ox = -1; ox <= 1; ++ox) {
                int cx = wrapInt(ix + ox, p), cy = wrapInt(iy + oy, p);
                float px = float(ix + ox) + hash2(cx, cy, seed);
                float py = float(iy + oy) + hash2(cx, cy, seed + 59);
                float d = std::hypot(x - px, y - py);
                if (d < minD) minD = d;
            }
        }
        float val = fm::clamp(1.0f - minD * 1.12f, 0.0f, 1.0f);
        return invert ? (1.0f - val) : val;
    }
    static float brickPattern(float u, float v, float scaleX, float scaleY, float mortar, int seed) {
        int cols = std::max(1, int(std::round(scaleX)));
        int rows = std::max(1, int(std::round(scaleY)));
        float fy = v * float(rows);
        int r = int(std::floor(fy));
        float fx = u * float(cols) + ((r & 1) ? 0.5f : 0.0f);
        float bx = fx - std::floor(fx), by = fy - float(r);
        float m = fm::clamp(mortar, 0.01f, 0.3f);
        if (bx < m || bx > 1.0f - m || by < m * 1.2f || by > 1.0f - m * 1.2f) return 0.08f;
        float variation = hash2(wrapInt(int(std::floor(fx)), cols), wrapInt(r, rows), seed);
        float edge = smoothstep(m, m + 0.06f, bx) * smoothstep(m, m + 0.06f, 1.0f - bx) *
                     smoothstep(m * 1.2f, m * 1.2f + 0.06f, by) * smoothstep(m * 1.2f, m * 1.2f + 0.06f, 1.0f - by);
        return fm::clamp((0.68f + 0.28f * variation) * (0.65f + 0.35f * edge), 0.0f, 1.0f);
    }
};

} // namespace fm
