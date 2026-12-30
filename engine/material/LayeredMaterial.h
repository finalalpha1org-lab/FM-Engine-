// ============================================================================
// FM Engine — Layered PBR Material & Smart Mask System
// ----------------------------------------------------------------------------
// Inspired by TextureCraft + MaterialCraft (ArtCraft open-source ecosystem)
// and Material Maker (RodZill4, MIT):
//   - Non-destructive layer-by-layer PBR stack (Albedo, Metallic, Roughness,
//     Height, AO, Emissive)
//   - Blend modes: Normal, Multiply, Screen, Overlay, Add, Subtract, SoftLight,
//     HeightBlend
//   - Procedural fill layers powered by Noise/Voronoi/FBM + Smart Masks
//     (EdgeWear, CavityDirt, Slope, Noise, Checker)
//   - Seamless integration with FlowGraph material graphs (MaterialNodes.h)
//     for multi-channel RGBA8 map baking + Sobel Normal synthesis + WGSL output
//   - Full JSON package serialization (.mcmat-compatible structure)
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Image.h"
#include "../core/Math.h"
#include "../rendering/MaterialNodes.h"
#include "../rendering/Noise.h"
#include "../rhi/Material.h"
#include "../../shared/Json.h"

#include "MaterialGraphEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {


enum class MaterialMaskType {
    None = 0,
    EdgeWear,    // convex curvature of the height below (+ breakup noise)
    CavityDirt,  // concave curvature / crevices of the height below
    Slope,       // steepness of the height below (gradient magnitude)
    Noise,       // tileable fBm
    Checker,
    Height,      // the height below (peaks)
};

inline const char* maskTypeName(MaterialMaskType t) {
    switch (t) {
        case MaterialMaskType::None:       return "none";
        case MaterialMaskType::EdgeWear:   return "edge_wear";
        case MaterialMaskType::CavityDirt: return "cavity_dirt";
        case MaterialMaskType::Slope:      return "slope";
        case MaterialMaskType::Noise:      return "noise";
        case MaterialMaskType::Checker:    return "checker";
        case MaterialMaskType::Height:     return "height";
    }
    return "none";
}

inline MaterialMaskType maskTypeFromName(const std::string& s) {
    if (s == "edge_wear")   return MaterialMaskType::EdgeWear;
    if (s == "cavity_dirt") return MaterialMaskType::CavityDirt;
    if (s == "slope")       return MaterialMaskType::Slope;
    if (s == "noise")       return MaterialMaskType::Noise;
    if (s == "checker")     return MaterialMaskType::Checker;
    if (s == "height")      return MaterialMaskType::Height;
    return MaterialMaskType::None;
}

// Single layer in a TextureCraft / MaterialCraft stack.
struct MaterialLayer {
    std::string id = "layer_1";
    std::string name = "Base Layer";
    std::string pattern = "solid"; // solid | fbm | voronoi | brick | wood | scratches | marble | weave
    bool visible = true;
    float opacity = 1.0f;
    MaterialBlendMode blendMode = MaterialBlendMode::Normal;

    // PBR channel values for this fill / procedural layer
    Vec4 baseColor{0.75f, 0.75f, 0.78f, 1.0f};
    Vec4 accentColor{0.35f, 0.37f, 0.42f, 1.0f};
    float metallic = 0.0f;
    float roughness = 0.55f;
    float height = 0.5f;
    float ao = 1.0f;
    float normalStrength = 1.8f;

    // UV & procedural noise params
    float uvScale = 4.0f;
    float uvRotationDeg = 0.0f;
    std::uint32_t seed = 42;
    int octaves = 4;

    // Procedural Smart Mask
    MaterialMaskType maskType = MaterialMaskType::None;
    bool maskInvert = false;
    float maskThreshold = 0.45f;
    float maskContrast = 2.0f;

    // Breaks visible repetition: per-cell (brick / tile / plank / stone) and
    // low-frequency macro variation of colour, roughness and height (0 = off).
    // Ignored by the "solid" pattern.
    float variation = 0.3f;
};

// ----------------------------------------------------------------------------
// Tileable noise for the layer bake. Every lattice is wrapped with an integer
// period, so a baked map tiles without seams (Material Maker / Substance
// "tileable" generators work the same way). Pure functions of (x, y, seed).
// ----------------------------------------------------------------------------
namespace matnoise {
inline std::uint32_t hash3(int x, int y, std::uint32_t seed) {
    std::uint32_t h = std::uint32_t(x) * 0x8da6b343u ^ std::uint32_t(y) * 0xd8163841u ^ (seed + 0x9e3779b9u) * 0xcb1ab31fu;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    return h;
}
inline float rand01(int x, int y, std::uint32_t seed) { return float(hash3(x, y, seed) & 0xffffffu) / float(0x1000000); }
inline int wrapi(int v, int p) { return p <= 0 ? v : ((v % p) + p) % p; }
inline float fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
// Value noise in [0,1], period (px, py) lattice cells.
inline float value(float x, float y, int px, int py, std::uint32_t seed) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = int(fx), iy = int(fy);
    const float tx = fade(x - fx), ty = fade(y - fy);
    const int x0 = wrapi(ix, px), x1 = wrapi(ix + 1, px), y0 = wrapi(iy, py), y1 = wrapi(iy + 1, py);
    const float a = rand01(x0, y0, seed), b = rand01(x1, y0, seed), c = rand01(x0, y1, seed), d = rand01(x1, y1, seed);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}
// Gradient (Perlin) noise in about [-1,1] with period (px, py).
inline float perlin(float x, float y, int px, int py, std::uint32_t seed) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = int(fx), iy = int(fy);
    const float rx = x - fx, ry = y - fy;
    auto g = [&](int cx, int cy, float dx, float dy) {
        const std::uint32_t hh = hash3(wrapi(cx, px), wrapi(cy, py), seed);
        const float ang = float(hh & 0xffffu) * (6.2831853f / 65536.0f);
        return std::cos(ang) * dx + std::sin(ang) * dy;
    };
    const float n00 = g(ix, iy, rx, ry), n10 = g(ix + 1, iy, rx - 1, ry);
    const float n01 = g(ix, iy + 1, rx, ry - 1), n11 = g(ix + 1, iy + 1, rx - 1, ry - 1);
    const float tx = fade(rx), ty = fade(ry);
    const float a = n00 + (n10 - n00) * tx, b = n01 + (n11 - n01) * tx;
    return (a + (b - a) * ty) * 1.41421356f;
}
// fBm in [0,1]: `period` cells at the base octave, doubling each octave.
inline float fbm(float x, float y, int period, int octaves, std::uint32_t seed, float gain = 0.5f) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    int p = std::max(1, period);
    for (int o = 0; o < std::max(1, octaves); ++o) {
        sum += perlin(x, y, p, p, seed + std::uint32_t(o) * 1013u) * amp;
        norm += amp;
        x *= 2.0f; y *= 2.0f; p *= 2; amp *= gain;
    }
    return fm::clamp(0.5f + 0.5f * sum / norm * 1.6f, 0.0f, 1.0f);
}
// Ridged multifractal in [0,1] (rock, cracks in stone).
inline float ridged(float x, float y, int period, int octaves, std::uint32_t seed) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f, prev = 1.0f;
    int p = std::max(1, period);
    for (int o = 0; o < std::max(1, octaves); ++o) {
        float n = 1.0f - std::fabs(perlin(x, y, p, p, seed + std::uint32_t(o) * 7919u));
        n *= n;
        sum += n * amp * prev;
        prev = n;
        norm += amp;
        x *= 2.0f; y *= 2.0f; p *= 2; amp *= 0.5f;
    }
    return fm::clamp(sum / norm, 0.0f, 1.0f);
}
struct Cells { float f1 = 1.0f, f2 = 1.0f; float id = 0.0f; };
// Worley / Voronoi with period (p, p): distances to the nearest two feature points + cell id.
inline Cells voronoi(float x, float y, int p, std::uint32_t seed, float jitter = 0.9f) {
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    Cells c;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            const int cx = ix + dx, cy = iy + dy;
            const int wx = wrapi(cx, p), wy = wrapi(cy, p);
            const float ox = 0.5f + (rand01(wx, wy, seed) - 0.5f) * jitter;
            const float oy = 0.5f + (rand01(wx, wy, seed ^ 0x51ed27u) - 0.5f) * jitter;
            const float ddx = float(cx) + ox - x, ddy = float(cy) + oy - y;
            const float d = std::sqrt(ddx * ddx + ddy * ddy);
            if (d < c.f1) { c.f2 = c.f1; c.f1 = d; c.id = rand01(wx, wy, seed ^ 0xa511e9u); }
            else if (d < c.f2) c.f2 = d;
        }
    return c;
}
inline float sstep(float a, float b, float x) {
    const float t = fm::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
} // namespace matnoise

// One pattern sample: the 0..1 value (accent -> base colour, low -> high) and
// a 0..1 id of the cell it belongs to (brick, tile, plank, stone), used for
// per-cell variation. Patterns without cells report a smooth noise there.
struct PatternSample { float value = 1.0f; float cell = 0.5f; };

// Channel maps authored outside the layer stack: a MaterialCraft node graph cooked by the
// MaterialCraft bridge (tools/materialcraft-bridge), or maps painted in TextureCraft. The source
// is the bottom of the stack; visible layers composite on top of it.
//
// Only the reference (kind, document, graph, revision, exported files) is serialized. The RGBA8
// planes are runtime data: the editor re-cooks the source document and uploads them again.
struct MaterialSource {
    std::string kind;      // "" (none) | "materialcraft" | "texturecraft"
    std::string document;  // res:// path of the source document (.mcraft / .mcmat / ...)
    int graph = -1;        // graph index inside the document (-1 = the document's open graph)
    std::string revision;  // opaque cook key from the editor (detects stale planes)
    int size = 0;          // side of every plane in pixels
    // channel -> size*size*4 RGBA8, channels as MaterialCraft names them:
    // baseColor normal roughness metallic height ambientOcclusion emissive opacity
    std::map<std::string, std::vector<std::uint8_t>> planes;
    std::map<std::string, std::string> files;  // channel -> res:// exported image (runtime / export)

    static const std::vector<std::string>& channelNames() {
        static const std::vector<std::string> names = {
            "baseColor", "normal", "roughness", "metallic", "height", "ambientOcclusion", "emissive", "opacity"};
        return names;
    }
    static bool isKnownChannel(const std::string& c) {
        const auto& n = channelNames();
        return std::find(n.begin(), n.end(), c) != n.end();
    }
    bool active() const { return !kind.empty(); }
    bool hasPlanes() const { return size > 0 && !planes.empty(); }
    bool has(const std::string& channel) const { return size > 0 && planes.count(channel) != 0; }

    // Stores one plane. Every plane shares one size: a different size drops the others.
    bool setPlane(const std::string& channel, int side, const std::uint8_t* rgba, std::size_t len) {
        if (!isKnownChannel(channel) || side <= 0 || side > 8192 || !rgba) return false;
        const std::size_t want = std::size_t(side) * std::size_t(side) * 4;
        if (len != want) return false;
        if (side != size) { planes.clear(); size = side; }
        planes[channel].assign(rgba, rgba + len);
        return true;
    }

    // Nearest-texel sample with wrap-around (the maps tile), returning normalised RGBA.
    Vec4 sample(const std::string& channel, float u, float v) const {
        auto it = planes.find(channel);
        if (it == planes.end() || size <= 0) return Vec4(0.0f, 0.0f, 0.0f, 0.0f);
        u -= std::floor(u); v -= std::floor(v);
        int x = std::min(size - 1, int(u * float(size)));
        int y = std::min(size - 1, int(v * float(size)));
        const std::uint8_t* p = &it->second[(std::size_t(y) * std::size_t(size) + std::size_t(x)) * 4];
        return Vec4(p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, p[3] / 255.0f);
    }
};

struct BakedMaterialMaps {
    int width = 0;
    int height = 0;
    Image albedo;     // RGBA8
    Image normal;     // RGBA8 (tangent space)
    Image roughness;  // L8
    Image metallic;   // L8
    Image ao;         // L8
    Image heightMap;  // L8
    PBRMaterial summary;
};

class LayeredMaterial {
public:
    std::string id = "mat_default";
    std::string name = "Default Material";
    std::string category = "Custom";
    int resolution = 128;

    // Material-level "Surface & Export" parameters (applied on top of the stack).
    float uvScale = 1.0f;         // global tiling multiplier for every layer
    float normalStrength = 1.0f;  // multiplier on the Sobel normal weight
    float aoStrength = 1.0f;      // 0 = no occlusion, 1 = baked AO, 2 = doubled
    Vec4 emissive{0.0f, 0.0f, 0.0f, 1.0f};
    float emissiveEnergy = 0.0f;
    // Edit counter: bumped by every editor mutation so previews can cache bakes.
    std::uint64_t version = 1;
    std::string preset = "clean_pbr";  // last smart-material preset applied
    MaterialSource source;               // optional bottom-of-stack maps (MaterialCraft / TextureCraft)
    bool useGraph = false;             // true when Material Nodes graph overrides layer stack
    std::string graphNodesJson = "[]"; // JSON array of MaterialNode descriptors
    std::string graphWiresJson = "[]"; // JSON array of wire links {from,out,to,in}

    // Procedural fill patterns understood by samplePattern() (UI lists come from here).
    static const std::vector<std::string>& patternNames() {
        static const std::vector<std::string> names = {
            "solid", "fbm", "voronoi", "brick", "wood", "scratches", "marble", "weave",
            "checker", "stripes", "ripples", "grunge",
            "tiles", "planks", "hexagons", "cracks", "rock", "rust", "cobblestone", "fabric"};
        return names;
    }
    static bool isKnownPattern(const std::string& p) {
        const auto& n = patternNames();
        return std::find(n.begin(), n.end(), p) != n.end();
    }
    // Normalises legacy / alias names ("worley" -> "voronoi", "noise" -> "fbm").
    static std::string canonicalPattern(const std::string& p) {
        if (p == "worley" || p == "cells") return "voronoi";
        if (p == "noise" || p == "perlin" || p.empty()) return "fbm";
        return isKnownPattern(p) ? p : std::string("fbm");
    }

    LayeredMaterial() {
        applyPreset("clean_pbr");
    }

    const std::vector<MaterialLayer>& layers() const { return layers_; }
    std::vector<MaterialLayer>& layers() { return layers_; }
    std::size_t layerCount() const { return layers_.size(); }

    MaterialLayer* findLayer(const std::string& layerId) {
        for (auto& l : layers_) if (l.id == layerId) return &l;
        return nullptr;
    }

    MaterialLayer& addLayer(MaterialLayer layer) {
        if (layer.id.empty()) {
            layer.id = "layer_" + std::to_string(nextLayerUid_++);
        }
        layers_.push_back(std::move(layer));
        return layers_.back();
    }

    bool removeLayer(const std::string& layerId) {
        if (layers_.size() <= 1 && !source.active()) return false;
        auto it = std::remove_if(layers_.begin(), layers_.end(),
                                 [&](const MaterialLayer& l) { return l.id == layerId; });
        if (it == layers_.end()) return false;
        layers_.erase(it, layers_.end());
        return true;
    }

    bool moveLayer(const std::string& layerId, int delta) {
        int idx = -1;
        for (int i = 0; i < int(layers_.size()); ++i) {
            if (layers_[std::size_t(i)].id == layerId) { idx = i; break; }
        }
        if (idx < 0) return false;
        int nextIdx = std::max(0, std::min(int(layers_.size()) - 1, idx + delta));
        if (nextIdx == idx) return false;
        std::swap(layers_[std::size_t(idx)], layers_[std::size_t(nextIdx)]);
        return true;
    }

    // TextureCraft / MaterialCraft smart material presets
    static const std::vector<std::string>& presetNames() {
        static const std::vector<std::string> names = {
            "clean_pbr", "mossy_brick", "brushed_steel", "aged_wood", "volcanic_rock", "painted_metal",
            "ceramic_tiles", "oak_planks", "cobblestone_path", "rusty_iron", "cliff_rock", "denim_fabric", "sci_fi_hex"};
        return names;
    }

    // A source-backed material may have no layers (the source is the whole material).
    void clearLayers() {
        if (!source.active()) return;
        layers_.clear();
    }

    void applyPreset(const std::string& presetName) {
        {
            const auto& pn = presetNames();
            preset = std::find(pn.begin(), pn.end(), presetName) != pn.end() ? presetName : std::string("clean_pbr");
        }
        layers_.clear();
        nextLayerUid_ = 1;
        if (presetName == "mossy_brick") {
            name = "Mossy Brick";
            category = "Masonry";
            MaterialLayer l1;
            l1.id = "layer_1"; l1.name = "Clay Brick"; l1.pattern = "brick";
            l1.baseColor = Vec4(0.56f, 0.24f, 0.17f, 1.0f);
            l1.accentColor = Vec4(0.32f, 0.29f, 0.27f, 1.0f); // mortar
            l1.roughness = 0.82f; l1.metallic = 0.0f; l1.height = 0.65f;
            l1.uvScale = 5.0f; l1.normalStrength = 2.6f;

            MaterialLayer l2;
            l2.id = "layer_2"; l2.name = "Cavity Grime"; l2.pattern = "fbm";
            l2.blendMode = MaterialBlendMode::Multiply; l2.opacity = 0.65f;
            l2.baseColor = Vec4(0.38f, 0.35f, 0.30f, 1.0f);
            l2.accentColor = Vec4(0.18f, 0.16f, 0.14f, 1.0f);
            l2.roughness = 0.92f; l2.height = 0.25f; l2.ao = 0.55f;
            l2.maskType = MaterialMaskType::CavityDirt; l2.maskThreshold = 0.42f;

            MaterialLayer l3;
            l3.id = "layer_3"; l3.name = "Top Moss"; l3.pattern = "fbm";
            l3.blendMode = MaterialBlendMode::HeightBlend; l3.opacity = 0.85f;
            l3.baseColor = Vec4(0.22f, 0.44f, 0.18f, 1.0f);
            l3.accentColor = Vec4(0.14f, 0.29f, 0.11f, 1.0f);
            l3.roughness = 0.90f; l3.height = 0.78f;
            l3.maskType = MaterialMaskType::Noise; l3.maskThreshold = 0.54f; l3.seed = 77;
            addLayer(std::move(l1));
            addLayer(std::move(l2));
            addLayer(std::move(l3));
        } else if (presetName == "brushed_steel") {
            name = "Brushed Steel";
            category = "Metal";
            MaterialLayer l1;
            l1.id = "layer_1"; l1.name = "Steel Base"; l1.pattern = "scratches";
            l1.baseColor = Vec4(0.68f, 0.71f, 0.75f, 1.0f);
            l1.accentColor = Vec4(0.52f, 0.55f, 0.60f, 1.0f);
            l1.metallic = 0.96f; l1.roughness = 0.28f; l1.height = 0.50f;
            l1.uvScale = 8.0f; l1.normalStrength = 1.1f;

            MaterialLayer l2;
            l2.id = "layer_2"; l2.name = "Edge Polish"; l2.pattern = "solid";
            l2.blendMode = MaterialBlendMode::Screen; l2.opacity = 0.45f;
            l2.baseColor = Vec4(0.88f, 0.91f, 0.96f, 1.0f);
            l2.metallic = 1.0f; l2.roughness = 0.14f; l2.height = 0.62f;
            l2.maskType = MaterialMaskType::EdgeWear; l2.maskThreshold = 0.52f;
            addLayer(std::move(l1));
            addLayer(std::move(l2));
        } else if (presetName == "aged_wood") {
            name = "Aged Wood Planks";
            category = "Wood";
            MaterialLayer l1;
            l1.id = "layer_1"; l1.name = "Oak Grain"; l1.pattern = "wood";
            l1.baseColor = Vec4(0.48f, 0.30f, 0.17f, 1.0f);
            l1.accentColor = Vec4(0.28f, 0.16f, 0.08f, 1.0f);
            l1.metallic = 0.0f; l1.roughness = 0.68f; l1.height = 0.55f;
            l1.uvScale = 6.0f; l1.normalStrength = 1.8f;

            MaterialLayer l2;
            l2.id = "layer_2"; l2.name = "Worn Varnish"; l2.pattern = "fbm";
            l2.blendMode = MaterialBlendMode::SoftLight; l2.opacity = 0.55f;
            l2.baseColor = Vec4(0.62f, 0.44f, 0.25f, 1.0f);
            l2.accentColor = Vec4(0.36f, 0.24f, 0.14f, 1.0f);
            l2.roughness = 0.42f; l2.height = 0.60f;
            l2.maskType = MaterialMaskType::Noise; l2.maskThreshold = 0.48f; l2.seed = 29;
            addLayer(std::move(l1));
            addLayer(std::move(l2));
        } else if (presetName == "volcanic_rock") {
            name = "Volcanic Basalt";
            category = "Nature";
            MaterialLayer l1;
            l1.id = "layer_1"; l1.name = "Basalt Crust"; l1.pattern = "voronoi";
            l1.baseColor = Vec4(0.20f, 0.21f, 0.24f, 1.0f);
            l1.accentColor = Vec4(0.08f, 0.09f, 0.11f, 1.0f);
            l1.metallic = 0.05f; l1.roughness = 0.88f; l1.height = 0.62f;
            l1.uvScale = 5.0f; l1.normalStrength = 2.8f;

            MaterialLayer l2;
            l2.id = "layer_2"; l2.name = "Magma Veins"; l2.pattern = "voronoi";
            l2.blendMode = MaterialBlendMode::Add; l2.opacity = 0.85f;
            l2.baseColor = Vec4(1.0f, 0.36f, 0.08f, 1.0f);
            l2.accentColor = Vec4(0.15f, 0.04f, 0.01f, 1.0f);
            l2.roughness = 0.45f; l2.height = 0.20f;
            l2.maskType = MaterialMaskType::CavityDirt; l2.maskThreshold = 0.35f; l2.seed = 99;
            addLayer(std::move(l1));
            addLayer(std::move(l2));
        } else if (presetName == "painted_metal") {
            name = "Painted Industrial Metal";
            category = "Smart Material";
            MaterialLayer l1;
            l1.id = "layer_1"; l1.name = "Raw Steel"; l1.pattern = "scratches";
            l1.baseColor = Vec4(0.60f, 0.64f, 0.69f, 1.0f);
            l1.accentColor = Vec4(0.45f, 0.48f, 0.54f, 1.0f);
            l1.metallic = 0.94f; l1.roughness = 0.32f; l1.height = 0.45f;
            l1.uvScale = 7.0f;

            MaterialLayer l2;
            l2.id = "layer_2"; l2.name = "Safety Coat"; l2.pattern = "fbm";
            l2.blendMode = MaterialBlendMode::Normal; l2.opacity = 0.95f;
            l2.baseColor = Vec4(0.18f, 0.46f, 0.72f, 1.0f);
            l2.accentColor = Vec4(0.14f, 0.38f, 0.62f, 1.0f);
            l2.metallic = 0.12f; l2.roughness = 0.48f; l2.height = 0.68f;
            l2.maskType = MaterialMaskType::EdgeWear; l2.maskInvert = true; l2.maskThreshold = 0.34f;
            addLayer(std::move(l1));
            addLayer(std::move(l2));
        } else if (presetName == "ceramic_tiles") {
            name = "Ceramic Tiles"; category = "Interior";
            MaterialLayer l1; l1.id = "layer_1"; l1.name = "Glazed Tiles"; l1.pattern = "tiles";
            l1.baseColor = Vec4(0.86f, 0.87f, 0.84f, 1.0f); l1.accentColor = Vec4(0.42f, 0.41f, 0.38f, 1.0f);
            l1.roughness = 0.18f; l1.height = 0.7f; l1.uvScale = 4.0f; l1.normalStrength = 2.2f; l1.variation = 0.18f;
            MaterialLayer l2; l2.id = "layer_2"; l2.name = "Grout Dirt"; l2.pattern = "fbm"; l2.blendMode = MaterialBlendMode::Multiply;
            l2.opacity = 0.7f; l2.baseColor = Vec4(0.62f, 0.58f, 0.52f, 1.0f); l2.accentColor = Vec4(0.35f, 0.32f, 0.28f, 1.0f);
            l2.roughness = 0.85f; l2.height = 0.3f; l2.maskType = MaterialMaskType::CavityDirt; l2.maskThreshold = 0.3f; l2.maskContrast = 3.0f;
            addLayer(std::move(l1)); addLayer(std::move(l2));
        } else if (presetName == "oak_planks") {
            name = "Oak Floor Planks"; category = "Wood";
            MaterialLayer l1; l1.id = "layer_1"; l1.name = "Oak Planks"; l1.pattern = "planks";
            l1.baseColor = Vec4(0.62f, 0.42f, 0.24f, 1.0f); l1.accentColor = Vec4(0.36f, 0.22f, 0.11f, 1.0f);
            l1.roughness = 0.55f; l1.height = 0.6f; l1.uvScale = 4.0f; l1.normalStrength = 1.6f; l1.variation = 0.45f;
            MaterialLayer l2; l2.id = "layer_2"; l2.name = "Satin Varnish"; l2.pattern = "scratches"; l2.blendMode = MaterialBlendMode::Overlay;
            l2.opacity = 0.35f; l2.baseColor = Vec4(0.7f, 0.6f, 0.5f, 1.0f); l2.accentColor = Vec4(0.5f, 0.42f, 0.34f, 1.0f);
            l2.roughness = 0.3f; l2.height = 0.62f; l2.uvScale = 3.0f;
            addLayer(std::move(l1)); addLayer(std::move(l2));
        } else if (presetName == "cobblestone_path") {
            name = "Cobblestone Path"; category = "Nature";
            MaterialLayer l1; l1.id = "layer_1"; l1.name = "Stones"; l1.pattern = "cobblestone";
            l1.baseColor = Vec4(0.52f, 0.5f, 0.47f, 1.0f); l1.accentColor = Vec4(0.2f, 0.18f, 0.16f, 1.0f);
            l1.roughness = 0.78f; l1.height = 0.75f; l1.uvScale = 3.0f; l1.normalStrength = 3.0f; l1.variation = 0.5f;
            MaterialLayer l2; l2.id = "layer_2"; l2.name = "Moss in Gaps"; l2.pattern = "fbm"; l2.blendMode = MaterialBlendMode::Normal;
            l2.opacity = 0.85f; l2.baseColor = Vec4(0.24f, 0.36f, 0.14f, 1.0f); l2.accentColor = Vec4(0.12f, 0.2f, 0.08f, 1.0f);
            l2.roughness = 0.92f; l2.height = 0.35f; l2.maskType = MaterialMaskType::CavityDirt; l2.maskThreshold = 0.42f; l2.maskContrast = 3.5f; l2.seed = 9;
            MaterialLayer l3; l3.id = "layer_3"; l3.name = "Worn Tops"; l3.pattern = "fbm"; l3.blendMode = MaterialBlendMode::Screen;
            l3.opacity = 0.35f; l3.baseColor = Vec4(0.7f, 0.68f, 0.64f, 1.0f); l3.accentColor = Vec4(0.55f, 0.53f, 0.5f, 1.0f);
            l3.roughness = 0.6f; l3.height = 0.75f; l3.maskType = MaterialMaskType::EdgeWear; l3.maskThreshold = 0.5f;
            addLayer(std::move(l1)); addLayer(std::move(l2)); addLayer(std::move(l3));
        } else if (presetName == "rusty_iron") {
            name = "Rusty Iron"; category = "Metal";
            MaterialLayer l1; l1.id = "layer_1"; l1.name = "Iron"; l1.pattern = "scratches";
            l1.baseColor = Vec4(0.56f, 0.57f, 0.58f, 1.0f); l1.accentColor = Vec4(0.4f, 0.41f, 0.43f, 1.0f);
            l1.metallic = 0.95f; l1.roughness = 0.38f; l1.height = 0.5f; l1.uvScale = 5.0f;
            MaterialLayer l2; l2.id = "layer_2"; l2.name = "Rust"; l2.pattern = "rust"; l2.blendMode = MaterialBlendMode::HeightBlend;
            l2.opacity = 1.0f; l2.baseColor = Vec4(0.55f, 0.24f, 0.09f, 1.0f); l2.accentColor = Vec4(0.25f, 0.1f, 0.04f, 1.0f);
            l2.metallic = 0.05f; l2.roughness = 0.9f; l2.height = 0.62f; l2.uvScale = 2.0f; l2.normalStrength = 2.4f;
            l2.maskType = MaterialMaskType::Noise; l2.maskThreshold = 0.46f; l2.maskContrast = 4.0f; l2.seed = 5;
            addLayer(std::move(l1)); addLayer(std::move(l2));
        } else if (presetName == "cliff_rock") {
            name = "Cliff Rock"; category = "Nature";
            MaterialLayer l1; l1.id = "layer_1"; l1.name = "Rock"; l1.pattern = "rock";
            l1.baseColor = Vec4(0.55f, 0.52f, 0.48f, 1.0f); l1.accentColor = Vec4(0.24f, 0.22f, 0.2f, 1.0f);
            l1.roughness = 0.85f; l1.height = 0.7f; l1.uvScale = 2.0f; l1.normalStrength = 3.2f; l1.octaves = 6; l1.variation = 0.4f;
            MaterialLayer l2; l2.id = "layer_2"; l2.name = "Cracks"; l2.pattern = "cracks"; l2.blendMode = MaterialBlendMode::Multiply;
            l2.opacity = 0.8f; l2.baseColor = Vec4(1, 1, 1, 1); l2.accentColor = Vec4(0.25f, 0.23f, 0.21f, 1.0f);
            l2.roughness = 0.9f; l2.height = 0.55f; l2.uvScale = 3.0f;
            MaterialLayer l3; l3.id = "layer_3"; l3.name = "Lichen"; l3.pattern = "grunge"; l3.blendMode = MaterialBlendMode::Normal;
            l3.opacity = 0.7f; l3.baseColor = Vec4(0.6f, 0.58f, 0.32f, 1.0f); l3.accentColor = Vec4(0.38f, 0.38f, 0.2f, 1.0f);
            l3.roughness = 0.95f; l3.height = 0.72f; l3.maskType = MaterialMaskType::Height; l3.maskThreshold = 0.62f; l3.maskContrast = 5.0f;
            addLayer(std::move(l1)); addLayer(std::move(l2)); addLayer(std::move(l3));
        } else if (presetName == "denim_fabric") {
            name = "Denim"; category = "Fabric";
            MaterialLayer l1; l1.id = "layer_1"; l1.name = "Twill"; l1.pattern = "fabric";
            l1.baseColor = Vec4(0.24f, 0.33f, 0.52f, 1.0f); l1.accentColor = Vec4(0.12f, 0.17f, 0.3f, 1.0f);
            l1.roughness = 0.9f; l1.height = 0.55f; l1.uvScale = 16.0f; l1.normalStrength = 1.4f; l1.variation = 0.2f;
            MaterialLayer l2; l2.id = "layer_2"; l2.name = "Fade"; l2.pattern = "fbm"; l2.blendMode = MaterialBlendMode::Screen;
            l2.opacity = 0.4f; l2.baseColor = Vec4(0.6f, 0.66f, 0.78f, 1.0f); l2.accentColor = Vec4(0.2f, 0.24f, 0.32f, 1.0f);
            l2.roughness = 0.9f; l2.height = 0.55f; l2.uvScale = 1.0f;
            addLayer(std::move(l1)); addLayer(std::move(l2));
        } else if (presetName == "sci_fi_hex") {
            name = "Sci-Fi Hex Panels"; category = "Smart Material";
            MaterialLayer l1; l1.id = "layer_1"; l1.name = "Hex Plates"; l1.pattern = "hexagons";
            l1.baseColor = Vec4(0.42f, 0.45f, 0.5f, 1.0f); l1.accentColor = Vec4(0.08f, 0.09f, 0.11f, 1.0f);
            l1.metallic = 0.85f; l1.roughness = 0.34f; l1.height = 0.7f; l1.uvScale = 5.0f; l1.normalStrength = 2.6f; l1.variation = 0.35f;
            MaterialLayer l2; l2.id = "layer_2"; l2.name = "Edge Wear"; l2.pattern = "solid"; l2.blendMode = MaterialBlendMode::Normal;
            l2.opacity = 0.8f; l2.baseColor = Vec4(0.78f, 0.8f, 0.84f, 1.0f); l2.metallic = 1.0f; l2.roughness = 0.2f; l2.height = 0.7f;
            l2.maskType = MaterialMaskType::EdgeWear; l2.maskThreshold = 0.55f; l2.maskContrast = 4.0f;
            addLayer(std::move(l1)); addLayer(std::move(l2));
        } else {
            name = "Standard PBR";
            category = "Basic";
            MaterialLayer l1;
            l1.id = "layer_1"; l1.name = "Base Fill"; l1.pattern = "solid";
            l1.baseColor = Vec4(0.76f, 0.79f, 0.84f, 1.0f);
            l1.accentColor = Vec4(0.66f, 0.69f, 0.74f, 1.0f);
            l1.metallic = 0.10f; l1.roughness = 0.45f; l1.height = 0.5f;
            addLayer(std::move(l1));
        }
        nextLayerUid_ = int(layers_.size()) + 1;
    }

    // Evaluates either the MaterialCraft-parity DAG (when useGraph is true) or the stacked
    // TextureCraft layers into full PBR channels (Albedo, Normal, Roughness, Metallic, AO, Height).
    BakedMaterialMaps bakeChannels(int width, int height) const {
        const int w = std::max(4, width);
        const int h = std::max(4, height);
        if (useGraph && !graphNodesJson.empty()) {
            std::vector<MaterialGraphNode> gNodes;
            std::vector<MaterialGraphWire> gWires;
            if (MaterialGraphEngine::parseGraph(graphNodesJson, graphWiresJson, gNodes, gWires)) {
                static MaterialGraphEngine s_graphEngine;
                BakedGraphMaps gm = s_graphEngine.evaluate(gNodes, gWires, w, h);
                BakedMaterialMaps out;
                out.width = gm.width;
                out.height = gm.height;
                out.albedo = std::move(gm.albedo);
                out.normal = std::move(gm.normal);
                out.roughness = std::move(gm.roughness);
                out.metallic = std::move(gm.metallic);
                out.ao = std::move(gm.ao);
                out.heightMap = std::move(gm.heightMap);
                out.summary = gm.summary;
                return out;
            }
        }
        BakedMaterialMaps out;
        out.width = w;
        out.height = h;
        out.albedo = Image(w, h, ImageFormat::RGBA8);
        out.normal = Image(w, h, ImageFormat::RGBA8);
        out.roughness = Image(w, h, ImageFormat::L8);
        out.metallic = Image(w, h, ImageFormat::L8);
        out.ao = Image(w, h, ImageFormat::L8);
        out.heightMap = Image(w, h, ImageFormat::L8);

        const std::size_t nPix = std::size_t(w) * std::size_t(h);
        std::vector<Vec4> accCol(nPix, Vec4(0.5f, 0.5f, 0.5f, 1.0f));
        std::vector<float> accMetal(nPix, 0.0f);
        std::vector<float> accRough(nPix, 0.5f);
        std::vector<float> accAO(nPix, 1.0f);
        std::vector<float> accHeight(nPix, 0.5f);

        bool firstApplied = false;
        float normalWeight = 1.6f;

        const float globalUv = std::max(0.05f, uvScale);

        // Bottom of the stack: the authored source maps (tiled by the material uvScale).
        const bool srcColor = source.has("baseColor");
        const bool srcNormal = source.has("normal");
        std::vector<float> srcHeight;
        if (source.hasPlanes()) {
            if (srcNormal) srcHeight.assign(nPix, 0.5f);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const float u = (float(x) + 0.5f) / float(w) * globalUv;
                    const float v = (float(y) + 0.5f) / float(h) * globalUv;
                    const std::size_t idx = std::size_t(y) * std::size_t(w) + std::size_t(x);
                    if (srcColor) { Vec4 c = source.sample("baseColor", u, v); accCol[idx] = Vec4(c.x, c.y, c.z, 1.0f); }
                    if (source.has("roughness")) accRough[idx] = source.sample("roughness", u, v).x;
                    if (source.has("metallic")) accMetal[idx] = source.sample("metallic", u, v).x;
                    if (source.has("ambientOcclusion")) accAO[idx] = source.sample("ambientOcclusion", u, v).x;
                    if (source.has("height")) accHeight[idx] = source.sample("height", u, v).x;
                    if (srcNormal) srcHeight[idx] = accHeight[idx];
                }
            }
            firstApplied = true;
        }
        for (const auto& srcLayer : layers_) {
            if (!srcLayer.visible || srcLayer.opacity <= 0.001f) continue;
            MaterialLayer layer = srcLayer;
            layer.uvScale *= globalUv;
            normalWeight = std::max(normalWeight, layer.normalStrength);
            const std::vector<float> maskF = firstApplied ? maskField(layer, accHeight, w, h) : std::vector<float>(nPix, 1.0f);
            const float var = layer.pattern == "solid" ? 0.0f : fm::clamp(layer.variation, 0.0f, 1.0f);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const float u = (float(x) + 0.5f) / float(w);
                    const float v = (float(y) + 0.5f) / float(h);
                    const std::size_t idx = std::size_t(y) * std::size_t(w) + std::size_t(x);

                    const PatternSample ps = samplePatternEx(layer, u, v);
                    const float pat = ps.value;
                    float mask = maskF[idx];
                    float alpha = fm::clamp(layer.opacity * mask, 0.0f, 1.0f);

                    Vec4 layerCol(
                        lerp(layer.accentColor.x, layer.baseColor.x, pat),
                        lerp(layer.accentColor.y, layer.baseColor.y, pat),
                        lerp(layer.accentColor.z, layer.baseColor.z, pat),
                        1.0f
                    );
                    float layerH = fm::clamp(layer.height * (0.65f + 0.35f * pat), 0.0f, 1.0f);
                    float layerR = fm::clamp(layer.roughness + (1.0f - pat) * 0.08f, 0.04f, 1.0f);
                    float layerM = fm::clamp(layer.metallic, 0.0f, 1.0f);
                    float layerAO = fm::clamp(layer.ao * (0.82f + 0.18f * pat), 0.0f, 1.0f);
                    if (var > 0.0f) {
                        // Anti-repetition: one low-frequency field across the whole map (it does
                        // not repeat with the pattern) plus a random offset per cell.
                        const float macro = matnoise::fbm(u * 2.0f, v * 2.0f, 2, 3, layer.seed ^ 0xbeefu) - 0.5f;
                        const float cell = ps.cell - 0.5f;
                        const float k = 1.0f + var * (macro * 0.55f + cell * 0.4f);
                        const float hueShift = var * cell * 0.06f;
                        layerCol = Vec4(fm::clamp(layerCol.x * k * (1.0f + hueShift), 0.0f, 1.0f),
                                        fm::clamp(layerCol.y * k, 0.0f, 1.0f),
                                        fm::clamp(layerCol.z * k * (1.0f - hueShift), 0.0f, 1.0f), 1.0f);
                        layerR = fm::clamp(layerR + var * (macro * 0.18f + cell * 0.12f), 0.04f, 1.0f);
                        layerH = fm::clamp(layerH + var * cell * 0.06f * pat, 0.0f, 1.0f);
                    }

                    if (!firstApplied) {
                        accCol[idx] = layerCol;
                        accMetal[idx] = layerM;
                        accRough[idx] = layerR;
                        accAO[idx] = layerAO;
                        accHeight[idx] = layerH;
                        continue;
                    }

                    if (layer.blendMode == MaterialBlendMode::HeightBlend) {
                        float delta = (layerH * mask) - accHeight[idx];
                        alpha = fm::clamp(alpha * fm::clamp(delta * 4.0f + 0.5f, 0.0f, 1.0f), 0.0f, 1.0f);
                    }

                    accCol[idx] = blendColor(accCol[idx], layerCol, layer.blendMode, alpha);
                    accMetal[idx] = lerp(accMetal[idx], layerM, alpha);
                    accRough[idx] = lerp(accRough[idx], layerR, alpha);
                    accAO[idx] = lerp(accAO[idx], layerAO, alpha);
                    accHeight[idx] = lerp(accHeight[idx], layerH, alpha);
                }
            }
            firstApplied = true;
        }

        normalWeight *= std::max(0.0f, normalStrength);
        // Height differences between neighbouring texels shrink as the map grows:
        // scale the Sobel kernel so a material looks the same at 64 and 1024 px.
        const float texelK = std::max(0.25f, float(w) / 256.0f);
        normalWeight *= texelK;
        const float aoK = fm::clamp(aoStrength, 0.0f, 2.0f);
        // Write final RGBA8 / L8 buffers + accumulate summary stats + compute Sobel Normal map
        double sumR = 0, sumG = 0, sumB = 0, sumM = 0, sumRough = 0, sumAO = 0;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const std::size_t idx = std::size_t(y) * std::size_t(w) + std::size_t(x);
                const Vec4& c = accCol[idx];
                const float m = fm::clamp(accMetal[idx], 0.0f, 1.0f);
                const float r = fm::clamp(accRough[idx], 0.0f, 1.0f);
                const float a = fm::clamp(1.0f - (1.0f - accAO[idx]) * aoK, 0.0f, 1.0f);
                const float ht = fm::clamp(accHeight[idx], 0.0f, 1.0f);

                out.albedo.put_pixel(x, y,
                    static_cast<std::uint8_t>(fm::clamp(c.x, 0.0f, 1.0f) * 255.0f),
                    static_cast<std::uint8_t>(fm::clamp(c.y, 0.0f, 1.0f) * 255.0f),
                    static_cast<std::uint8_t>(fm::clamp(c.z, 0.0f, 1.0f) * 255.0f),
                    255);
                out.roughness.put_pixel(x, y, static_cast<std::uint8_t>(r * 255.0f), 0, 0, 255);
                out.metallic.put_pixel(x, y, static_cast<std::uint8_t>(m * 255.0f), 0, 0, 255);
                out.ao.put_pixel(x, y, static_cast<std::uint8_t>(a * 255.0f), 0, 0, 255);
                out.heightMap.put_pixel(x, y, static_cast<std::uint8_t>(ht * 255.0f), 0, 0, 255);

                sumR += c.x; sumG += c.y; sumB += c.z;
                sumM += m; sumRough += r; sumAO += a;

                // Sobel normal from wrapping height neighbors
                auto hAt = [&](int px, int py) {
                    int wx = ((px % w) + w) % w;
                    int wy = ((py % h) + h) % h;
                    return accHeight[std::size_t(wy) * std::size_t(w) + std::size_t(wx)];
                };
                float dx = (hAt(x + 1, y) - hAt(x - 1, y)) * normalWeight;
                float dy = (hAt(x, y + 1) - hAt(x, y - 1)) * normalWeight;
                float nx, ny, nz;
                if (srcNormal) {
                    // The source normal already encodes the source height: only the relief the
                    // layers added on top (accHeight - srcHeight) perturbs it.
                    auto sAt = [&](int px, int py) {
                        int wx = ((px % w) + w) % w;
                        int wy = ((py % h) + h) % h;
                        const std::size_t i = std::size_t(wy) * std::size_t(w) + std::size_t(wx);
                        return accHeight[i] - srcHeight[i];
                    };
                    dx = (sAt(x + 1, y) - sAt(x - 1, y)) * normalWeight;
                    dy = (sAt(x, y + 1) - sAt(x, y - 1)) * normalWeight;
                    const float u = (float(x) + 0.5f) / float(w) * globalUv;
                    const float v = (float(y) + 0.5f) / float(h) * globalUv;
                    const Vec4 sn = source.sample("normal", u, v);
                    nx = sn.x * 2.0f - 1.0f - dx;
                    ny = sn.y * 2.0f - 1.0f - dy;
                    nz = std::max(0.001f, sn.z * 2.0f - 1.0f);
                    const float l = std::sqrt(nx * nx + ny * ny + nz * nz);
                    nx /= l; ny /= l; nz /= l;
                } else {
                    float len = std::sqrt(dx * dx + dy * dy + 1.0f);
                    nx = -dx / len; ny = -dy / len; nz = 1.0f / len;
                }
                out.normal.put_pixel(x, y,
                    static_cast<std::uint8_t>((nx * 0.5f + 0.5f) * 255.0f),
                    static_cast<std::uint8_t>((ny * 0.5f + 0.5f) * 255.0f),
                    static_cast<std::uint8_t>((nz * 0.5f + 0.5f) * 255.0f),
                    255);
            }
        }
        const double inv = 1.0 / double(nPix);
        out.summary.albedo = Vec4(float(sumR * inv), float(sumG * inv), float(sumB * inv), 1.0f);
        out.summary.metallic = float(sumM * inv);
        out.summary.roughness = float(sumRough * inv);
        out.summary.ao = float(sumAO * inv);
        out.summary.normalScale = normalWeight;
        return out;
    }

    // Builds an equivalent FlowGraph using MaterialNodes.h and emits WGSL shader source.
    std::string emitWgslShader() const {
        registerMaterialNodes();
        FlowGraph g;
        int uvIdx = g.addNode(createFlowNode("MaterialUVInput"));
        int nIdx = g.addNode(createFlowNode("NoiseFbm"));
        int outIdx = g.addNode(createFlowNode("PBRMaterialOutput"));
        if (auto* fbm = g.node(nIdx)) {
            int oct = layers_.empty() ? 4 : layers_[0].octaves;
            int seed = layers_.empty() ? 42 : int(layers_[0].seed);
            fbm->params = JsonValue::makeObject({
                {"octaves", JsonValue::makeNumber(oct)},
                {"seed", JsonValue::makeNumber(seed)},
                {"frequency", JsonValue::makeNumber(layers_.empty() ? 4.0 : layers_[0].uvScale)},
            });
        }
        if (auto* outNode = g.node(outIdx)) {
            Vec4 col = layers_.empty() ? Vec4(0.8f, 0.8f, 0.8f, 1.0f) : layers_.back().baseColor;
            float met = layers_.empty() ? 0.0f : layers_.back().metallic;
            float rgh = layers_.empty() ? 0.5f : layers_.back().roughness;
            outNode->inputs[0].vec4Value = col;
            outNode->inputs[1].floatValue = met;
            outNode->inputs[2].floatValue = rgh;
        }
        g.addWire(uvIdx, 0, nIdx, 0);
        g.addWire(nIdx, 0, outIdx, 3);
        return emitMaterialShader(g);
    }

    // Test hook: the pattern kernel is private.
    static float samplePatternForTest(const MaterialLayer& l, float u, float v) { return samplePattern(l, u, v); }

    JsonValue toJsonValue() const {
        auto v4 = [](const Vec4& c) {
            return JsonValue::makeArray({
                JsonValue::makeNumber(c.x),
                JsonValue::makeNumber(c.y),
                JsonValue::makeNumber(c.z),
                JsonValue::makeNumber(c.w),
            });
        };
        std::vector<JsonValue> arr;
        arr.reserve(layers_.size());
        for (const auto& l : layers_) {
            arr.push_back(JsonValue::makeObject({
                {"id", JsonValue::makeString(l.id)},
                {"name", JsonValue::makeString(l.name)},
                {"pattern", JsonValue::makeString(l.pattern)},
                {"visible", JsonValue::makeBool(l.visible)},
                {"opacity", JsonValue::makeNumber(l.opacity)},
                {"blendMode", JsonValue::makeString(blendModeName(l.blendMode))},
                {"baseColor", v4(l.baseColor)},
                {"accentColor", v4(l.accentColor)},
                {"metallic", JsonValue::makeNumber(l.metallic)},
                {"roughness", JsonValue::makeNumber(l.roughness)},
                {"height", JsonValue::makeNumber(l.height)},
                {"ao", JsonValue::makeNumber(l.ao)},
                {"normalStrength", JsonValue::makeNumber(l.normalStrength)},
                {"uvScale", JsonValue::makeNumber(l.uvScale)},
                {"uvRotationDeg", JsonValue::makeNumber(l.uvRotationDeg)},
                {"seed", JsonValue::makeNumber(double(l.seed))},
                {"octaves", JsonValue::makeNumber(l.octaves)},
                {"maskType", JsonValue::makeString(maskTypeName(l.maskType))},
                {"maskInvert", JsonValue::makeBool(l.maskInvert)},
                {"maskThreshold", JsonValue::makeNumber(l.maskThreshold)},
                {"maskContrast", JsonValue::makeNumber(l.maskContrast)},
                {"variation", JsonValue::makeNumber(l.variation)},
            }));
        }
        return JsonValue::makeObject({
            {"id", JsonValue::makeString(id)},
            {"name", JsonValue::makeString(name)},
            {"category", JsonValue::makeString(category)},
            {"resolution", JsonValue::makeNumber(resolution)},
            {"uvScale", JsonValue::makeNumber(uvScale)},
            {"normalStrength", JsonValue::makeNumber(normalStrength)},
            {"aoStrength", JsonValue::makeNumber(aoStrength)},
            {"emissive", v4(emissive)},
            {"emissiveEnergy", JsonValue::makeNumber(emissiveEnergy)},
            {"version", JsonValue::makeNumber(double(version))},
            {"preset", JsonValue::makeString(preset)},
            {"useGraph", JsonValue::makeBool(useGraph)},
            {"graphNodes", [&]() {
                JsonValue parsed = JsonValue::makeArray({});
                if (parseJson(graphNodesJson, parsed) && parsed.type() == JsonValue::Type::Array) return parsed;
                return JsonValue::makeArray({});
            }()},
            {"graphWires", [&]() {
                JsonValue parsed = JsonValue::makeArray({});
                if (parseJson(graphWiresJson, parsed) && parsed.type() == JsonValue::Type::Array) return parsed;
                return JsonValue::makeArray({});
            }()},
            {"layers", JsonValue::makeArray(std::move(arr))},
            {"source", sourceJson()},
        });
    }

    std::string toJson() const {
        return serializeJson(toJsonValue());
    }

    JsonValue sourceJson() const {
        if (!source.active()) return JsonValue();
        std::vector<std::pair<std::string, JsonValue>> files;
        for (const auto& kv : source.files) files.emplace_back(kv.first, JsonValue::makeString(kv.second));
        std::vector<JsonValue> loaded;
        for (const auto& kv : source.planes) loaded.push_back(JsonValue::makeString(kv.first));
        return JsonValue::makeObject({
            {"kind", JsonValue::makeString(source.kind)},
            {"document", JsonValue::makeString(source.document)},
            {"graph", JsonValue::makeNumber(source.graph)},
            {"revision", JsonValue::makeString(source.revision)},
            {"size", JsonValue::makeNumber(source.size)},
            {"files", JsonValue::makeObject(std::move(files))},
            // Runtime only (ignored on load): which planes are uploaded right now.
            {"loaded", JsonValue::makeArray(std::move(loaded))},
        });
    }

    // Reads {kind, document, graph, revision, files}; planes are never read from JSON.
    static void sourceFromValue(const JsonValue& v, MaterialSource& src) {
        src = MaterialSource{};
        if (v.type() != JsonValue::Type::Object) return;
        if (auto* x = v.find("kind")) if (x->type() == JsonValue::Type::String) src.kind = x->asString();
        if (src.kind != "materialcraft" && src.kind != "texturecraft") { src = MaterialSource{}; return; }
        if (auto* x = v.find("document")) if (x->type() == JsonValue::Type::String) src.document = x->asString();
        if (auto* x = v.find("graph")) if (x->type() == JsonValue::Type::Number) src.graph = std::max(-1, int(x->asNumber()));
        if (auto* x = v.find("revision")) if (x->type() == JsonValue::Type::String) src.revision = x->asString();
        if (auto* x = v.find("files")) {
            if (x->type() == JsonValue::Type::Object) {
                for (const auto& ch : MaterialSource::channelNames()) {
                    if (auto* f = x->find(ch)) if (f->type() == JsonValue::Type::String) src.files[ch] = f->asString();
                }
            }
        }
    }

    static bool fromValue(const JsonValue& v, LayeredMaterial& out) {
        if (v.type() != JsonValue::Type::Object) return false;
        if (auto* x = v.find("id")) if (x->type() == JsonValue::Type::String) out.id = x->asString();
        if (auto* x = v.find("name")) if (x->type() == JsonValue::Type::String) out.name = x->asString();
        if (auto* x = v.find("category")) if (x->type() == JsonValue::Type::String) out.category = x->asString();
        if (auto* x = v.find("resolution")) if (x->type() == JsonValue::Type::Number) out.resolution = std::max(16, int(x->asNumber()));
        auto num = [&](const char* k, float& dst, float lo, float hi) {
            if (auto* x = v.find(k)) if (x->type() == JsonValue::Type::Number) dst = fm::clamp(float(x->asNumber()), lo, hi);
        };
        num("uvScale", out.uvScale, 0.05f, 32.0f);
        num("normalStrength", out.normalStrength, 0.0f, 8.0f);
        num("aoStrength", out.aoStrength, 0.0f, 2.0f);
        num("emissiveEnergy", out.emissiveEnergy, 0.0f, 16.0f);
        if (auto* x = v.find("emissive")) {
            if (x->type() == JsonValue::Type::Array && x->asArray().size() >= 3) {
                const auto& e = x->asArray();
                out.emissive = Vec4(float(e[0].asNumber()), float(e[1].asNumber()), float(e[2].asNumber()), 1.0f);
            }
        }
        if (auto* x = v.find("preset")) if (x->type() == JsonValue::Type::String) out.preset = x->asString();
        if (auto* x = v.find("useGraph")) if (x->type() == JsonValue::Type::Bool) out.useGraph = x->asBool();
        if (auto* x = v.find("graphNodes")) if (x->type() == JsonValue::Type::Array) out.graphNodesJson = serializeJson(*x);
        if (auto* x = v.find("graphWires")) if (x->type() == JsonValue::Type::Array) out.graphWiresJson = serializeJson(*x);
        if (auto* x = v.find("version")) if (x->type() == JsonValue::Type::Number && x->asNumber() >= 1.0) out.version = std::uint64_t(x->asNumber());
        if (auto* x = v.find("source")) sourceFromValue(*x, out.source);
        if (auto* arr = v.find("layers")) {
            const bool emptyOk = out.source.active();
            if (arr->type() == JsonValue::Type::Array && (!arr->asArray().empty() || emptyOk)) {
                out.layers_.clear();
                for (const auto& item : arr->asArray()) {
                    if (item.type() != JsonValue::Type::Object) continue;
                    MaterialLayer l;
                    auto s = [&](const char* k, std::string& dst) {
                        if (auto* p = item.find(k)) if (p->type() == JsonValue::Type::String) dst = p->asString();
                    };
                    auto f = [&](const char* k, float& dst) {
                        if (auto* p = item.find(k)) if (p->type() == JsonValue::Type::Number) dst = float(p->asNumber());
                    };
                    auto b = [&](const char* k, bool& dst) {
                        if (auto* p = item.find(k)) if (p->type() == JsonValue::Type::Bool) dst = p->asBool();
                    };
                    auto v4 = [&](const char* k, Vec4& dst) {
                        if (auto* p = item.find(k)) {
                            if (p->type() == JsonValue::Type::Array && p->asArray().size() >= 3) {
                                const auto& a = p->asArray();
                                dst = Vec4(float(a[0].asNumber()), float(a[1].asNumber()),
                                           float(a[2].asNumber()), a.size() >= 4 ? float(a[3].asNumber()) : 1.0f);
                            }
                        }
                    };
                    s("id", l.id); s("name", l.name); s("pattern", l.pattern);
                    l.pattern = canonicalPattern(l.pattern);
                    b("visible", l.visible); f("opacity", l.opacity);
                    std::string bm, mt;
                    s("blendMode", bm); l.blendMode = blendModeFromName(bm);
                    v4("baseColor", l.baseColor); v4("accentColor", l.accentColor);
                    f("metallic", l.metallic); f("roughness", l.roughness);
                    f("height", l.height); f("ao", l.ao); f("normalStrength", l.normalStrength);
                    f("uvScale", l.uvScale); f("uvRotationDeg", l.uvRotationDeg);
                    if (auto* p = item.find("seed")) if (p->type() == JsonValue::Type::Number) l.seed = std::uint32_t(std::max(0.0, p->asNumber()));
                    if (auto* p = item.find("octaves")) if (p->type() == JsonValue::Type::Number) l.octaves = std::max(1, int(p->asNumber()));
                    s("maskType", mt); l.maskType = maskTypeFromName(mt);
                    b("maskInvert", l.maskInvert); f("maskThreshold", l.maskThreshold); f("maskContrast", l.maskContrast);
                    if (item.find("variation")) f("variation", l.variation); else l.variation = 0.0f;  // older files: unchanged look
                    if (l.id.rfind("layer_", 0) == 0) {
                        int n = std::atoi(l.id.c_str() + 6);
                        if (n >= out.nextLayerUid_) out.nextLayerUid_ = n + 1;
                    }
                    out.layers_.push_back(std::move(l));
                }
            }
        }
        return true;
    }

private:
    std::vector<MaterialLayer> layers_;
    int nextLayerUid_ = 1;

    static float samplePattern(const MaterialLayer& l, float u, float v) { return samplePatternEx(l, u, v).value; }

    // Integer lattice period for a layer: patterns repeat exactly `period`
    // times across the baked map, so the map tiles without seams.
    static int patternPeriod(const MaterialLayer& l, bool even = false) {
        int p = std::max(1, int(std::lround(l.uvScale)));
        if (even && (p & 1)) ++p;
        return p;
    }

    static PatternSample samplePatternEx(const MaterialLayer& l, float u, float v) {
        using namespace matnoise;
        const std::string& pat = l.pattern;
        const bool evenGrid = pat == "checker" || pat == "weave" || pat == "brick" || pat == "planks" || pat == "hexagons" || pat == "fabric";
        const int P = patternPeriod(l, evenGrid);
        // Rotation keeps the period only for multiples of 90 degrees; other angles trade seams for direction.
        float ru = u, rv = v;
        const float ang = l.uvRotationDeg * 0.0174532925f;
        if (std::fabs(l.uvRotationDeg) > 0.01f) {
            const float ca = std::cos(ang), sa = std::sin(ang);
            ru = (u - 0.5f) * ca - (v - 0.5f) * sa + 0.5f;
            rv = (u - 0.5f) * sa + (v - 0.5f) * ca + 0.5f;
        }
        const float su = ru * float(P), sv = rv * float(P);
        const std::uint32_t sd = l.seed;
        const int oct = std::max(1, std::min(8, l.octaves));
        PatternSample r;
        r.cell = fbm(ru * 2.0f, rv * 2.0f, 2, 2, sd ^ 0x77u);

        if (pat == "solid") { r.value = 1.0f; return r; }
        if (pat == "brick") {
            // 2 rows per unit, staggered; soft bevelled edges for real normals.
            const float fy = sv * 2.0f;
            const int row = int(std::floor(fy));
            const float fx = su + ((row & 1) ? 0.5f : 0.0f);
            const int col = int(std::floor(fx));
            const float bx = fx - float(col), by = fy - float(row);
            const float edge = std::min(std::min(bx, 1.0f - bx) * 2.0f, std::min(by, 1.0f - by)) ;
            const float bevel = sstep(0.03f, 0.11f, edge);
            const float grain = fbm(su * 4.0f, sv * 4.0f, P * 4, 3, sd) - 0.5f;
            r.cell = rand01(wrapi(col, P), wrapi(row, 2 * P), sd);
            r.value = fm::clamp(0.12f + (0.68f + grain * 0.3f) * bevel, 0.0f, 1.0f);
            return r;
        }
        if (pat == "tiles") {
            const int cx = int(std::floor(su)), cy = int(std::floor(sv));
            const float tx = su - float(cx), ty = sv - float(cy);
            const float edge = std::min(std::min(tx, 1.0f - tx), std::min(ty, 1.0f - ty));
            const float bevel = sstep(0.025f, 0.08f, edge);
            const float glaze = fbm(su * 3.0f, sv * 3.0f, P * 3, 2, sd) - 0.5f;
            r.cell = rand01(wrapi(cx, P), wrapi(cy, P), sd);
            r.value = fm::clamp(0.1f + (0.82f + glaze * 0.12f) * bevel, 0.0f, 1.0f);
            return r;
        }
        if (pat == "planks") {
            // planks run along u; 4 per unit across, staggered ends.
            const float fy = sv * 4.0f;
            const int row = int(std::floor(fy));
            const float off = rand01(wrapi(row, 4 * P), 7, sd);
            const float fx = su * 0.5f + off;
            const int col = int(std::floor(fx));
            const float bx = fx - float(col), by = fy - float(row);
            const float gap = std::min(std::min(bx, 1.0f - bx) * 4.0f, std::min(by, 1.0f - by));
            const float seam = sstep(0.02f, 0.07f, gap);
            const float id = rand01(wrapi(col, std::max(1, P / 2)), wrapi(row, 4 * P), sd ^ 0x1234u);
            const float wob = fbm(su * 1.0f, sv * 8.0f, P, 3, sd + std::uint32_t(id * 97.0f)) * 3.0f;
            const float rings = 0.5f + 0.5f * std::sin((sv * 24.0f + wob + id * 10.0f) * 3.1415926f);
            r.cell = id;
            r.value = fm::clamp(0.08f + (0.45f + 0.5f * rings) * seam, 0.0f, 1.0f);
            return r;
        }
        if (pat == "wood") {
            const float wobble = fbm(su * 1.0f, sv * 3.0f, P, 3, sd) * 2.4f;
            const float ring = std::sin((su * 3.0f + wobble) * 6.283185f) * 0.5f + 0.5f;
            const float fibre = fbm(su * 2.0f, sv * 32.0f, P * 2, 2, sd + 5u);
            r.value = fm::clamp(0.25f + 0.6f * ring + 0.15f * fibre, 0.0f, 1.0f);
            return r;
        }
        if (pat == "scratches") {
            const float streak = value(su * 1.0f, sv * 16.0f, P, P * 16, sd);
            const float fine = fbm(su * 3.0f, sv * 3.0f, P * 3, 2, sd + 7u);
            const float lines = 1.0f - sstep(0.0f, 0.04f, std::fabs(value(su * 2.0f, sv * 48.0f, P * 2, P * 48, sd + 3u) - 0.5f));
            r.value = fm::clamp(streak * 0.6f + fine * 0.25f + 0.3f - lines * 0.25f, 0.0f, 1.0f);
            return r;
        }
        if (pat == "voronoi") {
            const Cells c = voronoi(su * 2.0f, sv * 2.0f, P * 2, sd);
            r.cell = c.id;
            r.value = fm::clamp(1.0f - c.f1 * 0.9f, 0.0f, 1.0f);
            return r;
        }
        if (pat == "cobblestone") {
            const Cells c = voronoi(su, sv, P, sd, 0.75f);
            const float edge = c.f2 - c.f1;
            const float dome = sstep(0.02f, 0.35f, edge);
            const float surf = fbm(su * 4.0f, sv * 4.0f, P * 4, 3, sd + 11u) - 0.5f;
            r.cell = c.id;
            r.value = fm::clamp(0.08f + (0.7f + surf * 0.3f) * dome, 0.0f, 1.0f);
            return r;
        }
        if (pat == "cracks") {
            const Cells c = voronoi(su, sv, P, sd);
            const float crack = 1.0f - sstep(0.0f, 0.05f + 0.03f * fbm(su * 4.0f, sv * 4.0f, P * 4, 2, sd), c.f2 - c.f1);
            r.cell = c.id;
            r.value = fm::clamp(1.0f - crack, 0.0f, 1.0f);
            return r;
        }
        if (pat == "hexagons") {
            // Hex lattice that is periodic in the unit square: Nx columns, Ny (even) rows.
            const float rowH = 0.8660254f;
            const int Nx = 2 * P;
            int Ny = std::max(2, int(std::lround(float(Nx) / rowH)));
            if (Ny & 1) ++Ny;
            const float hx = ru * float(Nx), hy = rv * float(Ny) * rowH;
            const int j0 = int(std::floor(hy / rowH));
            float d1 = 1e9f, d2 = 1e9f;
            int bi = 0, bj = 0;
            for (int j = j0 - 1; j <= j0 + 1; ++j) {
                const float off = (wrapi(j, Ny) & 1) ? 0.5f : 0.0f;
                const int i0 = int(std::floor(hx - off));
                for (int i = i0 - 1; i <= i0 + 1; ++i) {
                    const float cx = float(i) + 0.5f + off, cy = float(j) * rowH + rowH * 0.5f;
                    const float d = std::sqrt((hx - cx) * (hx - cx) + (hy - cy) * (hy - cy));
                    if (d < d1) { d2 = d1; d1 = d; bi = i; bj = j; } else if (d < d2) d2 = d;
                }
            }
            const float bevel = sstep(0.03f, 0.12f, d2 - d1);
            r.cell = rand01(wrapi(bi, Nx), wrapi(bj, Ny), sd);
            r.value = fm::clamp(0.1f + 0.85f * bevel, 0.0f, 1.0f);
            return r;
        }
        if (pat == "rock") {
            const float rdg = ridged(su, sv, P, oct, sd);
            const float base = fbm(su * 0.5f, sv * 0.5f, std::max(1, P / 2), 3, sd + 3u);
            r.value = fm::clamp(rdg * 0.7f + base * 0.3f, 0.0f, 1.0f);
            return r;
        }
        if (pat == "rust") {
            const float blotch = fbm(su, sv, P, oct, sd);
            const float pits = voronoi(su * 6.0f, sv * 6.0f, P * 6, sd + 1u).f1;
            r.value = fm::clamp(blotch * 0.8f + sstep(0.0f, 0.5f, pits) * 0.2f, 0.0f, 1.0f);
            return r;
        }
        if (pat == "fabric") {
            // twill: diagonal over-under threads
            const float t = su * 2.0f, w = sv * 2.0f;
            const int ix = int(std::floor(t)), iy = int(std::floor(w));
            const bool over = ((ix + iy) & 3) < 2;
            const float ft = t - float(ix), fw = w - float(iy);
            const float thread = over ? std::sin(ft * 3.1415926f) : std::sin(fw * 3.1415926f);
            const float fuzz = value(su * 24.0f, sv * 24.0f, P * 24, P * 24, sd) * 0.15f;
            r.value = fm::clamp(0.2f + 0.65f * thread + fuzz, 0.0f, 1.0f);
            return r;
        }
        if (pat == "marble") {
            const float n = fbm(su, sv, P, oct, sd);
            r.value = fm::clamp(std::fabs(std::sin((su + n * 2.5f) * 3.1415926f)), 0.0f, 1.0f);
            return r;
        }
        if (pat == "weave") {
            const int ix = int(std::floor(su * 2.0f)), iy = int(std::floor(sv * 2.0f));
            const float wx = su * 2.0f - std::floor(su * 2.0f);
            const float wy = sv * 2.0f - std::floor(sv * 2.0f);
            r.value = ((ix + iy) & 1) ? (1.0f - std::fabs(wx - 0.5f) * 1.6f) : (1.0f - std::fabs(wy - 0.5f) * 1.6f);
            return r;
        }
        if (pat == "checker") {
            const int cx = int(std::floor(su)) & 1, cy = int(std::floor(sv)) & 1;
            r.value = (cx ^ cy) ? 0.85f : 0.15f;
            return r;
        }
        if (pat == "stripes") {
            const float t = su - std::floor(su);
            r.value = fm::clamp(0.5f + 0.5f * std::cos(t * 6.283185f), 0.0f, 1.0f);
            return r;
        }
        if (pat == "ripples") {
            const float du = su - std::floor(su) - 0.5f, dv = sv - std::floor(sv) - 0.5f;
            const float rad = std::sqrt(du * du + dv * dv);
            r.value = fm::clamp(0.5f + 0.5f * std::sin(rad * 40.0f), 0.0f, 1.0f);
            return r;
        }
        if (pat == "grunge") {
            const float a2 = fbm(su * 2.0f, sv * 2.0f, P * 2, std::max(2, oct), sd);
            const float b2 = voronoi(su * 3.0f, sv * 3.0f, P * 3, sd + 13u).f1;
            r.value = fm::clamp(a2 * 0.7f + (1.0f - b2) * 0.3f, 0.0f, 1.0f);
            return r;
        }
        // default: fbm
        r.value = fbm(su, sv, P, oct, sd);
        return r;
    }

    // Per-pixel mask of one layer over the whole map. Edge wear / cavity /
    // slope / height read the height accumulated by the layers below
    // (curvature = height - blurred height), so wear follows real relief
    // instead of UV borders.
    static std::vector<float> maskField(const MaterialLayer& l, const std::vector<float>& h, int w, int hgt) {
        const std::size_t n = std::size_t(w) * std::size_t(hgt);
        std::vector<float> m(n, 1.0f);
        if (l.maskType == MaterialMaskType::None) return m;
        auto at = [&](const std::vector<float>& f, int x, int y) {
            x = ((x % w) + w) % w; y = ((y % hgt) + hgt) % hgt;
            return f[std::size_t(y) * std::size_t(w) + std::size_t(x)];
        };
        std::vector<float> blur;
        const bool needCurv = l.maskType == MaterialMaskType::EdgeWear || l.maskType == MaterialMaskType::CavityDirt;
        if (needCurv) {
            const int rad = std::max(1, w / 96);
            std::vector<float> tmp(n);
            blur.assign(n, 0.0f);
            for (int y = 0; y < hgt; ++y)
                for (int x = 0; x < w; ++x) {
                    float s2 = 0.0f;
                    for (int k = -rad; k <= rad; ++k) s2 += at(h, x + k, y);
                    tmp[std::size_t(y) * w + x] = s2 / float(2 * rad + 1);
                }
            for (int y = 0; y < hgt; ++y)
                for (int x = 0; x < w; ++x) {
                    float s2 = 0.0f;
                    for (int k = -rad; k <= rad; ++k) s2 += at(tmp, x, y + k);
                    blur[std::size_t(y) * w + x] = s2 / float(2 * rad + 1);
                }
        }
        const int P = patternPeriod(l);
        const float gradK = float(w) / 64.0f;
        for (int y = 0; y < hgt; ++y)
            for (int x = 0; x < w; ++x) {
                const std::size_t i = std::size_t(y) * std::size_t(w) + std::size_t(x);
                const float u = (float(x) + 0.5f) / float(w), v = (float(y) + 0.5f) / float(hgt);
                float val = 1.0f;
                switch (l.maskType) {
                case MaterialMaskType::EdgeWear: {
                    const float curv = (h[i] - blur[i]) * 10.0f;
                    const float chip = matnoise::fbm(u * 8.0f, v * 8.0f, 8, 3, l.seed);
                    val = fm::clamp((curv * 0.8f + chip * 0.35f + 0.15f - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
                    break;
                }
                case MaterialMaskType::CavityDirt: {
                    const float cav = (blur[i] - h[i]) * 10.0f + (0.5f - h[i]) * 0.6f;
                    const float grime = matnoise::fbm(u * 6.0f, v * 6.0f, 6, 3, l.seed + 3u);
                    val = fm::clamp((cav + grime * 0.25f + 0.4f - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
                    break;
                }
                case MaterialMaskType::Slope: {
                    const float gx = (at(h, x + 1, y) - at(h, x - 1, y)) * gradK, gy = (at(h, x, y + 1) - at(h, x, y - 1)) * gradK;
                    val = fm::clamp((std::sqrt(gx * gx + gy * gy) - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
                    break;
                }
                case MaterialMaskType::Height:
                    val = fm::clamp((h[i] - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
                    break;
                case MaterialMaskType::Checker: {
                    const int cx = int(std::floor(u * float(P))) & 1, cy = int(std::floor(v * float(P))) & 1;
                    val = (cx ^ cy) ? 1.0f : 0.0f;
                    break;
                }
                default: {
                    const float nz = matnoise::fbm(u * float(P), v * float(P), P, 4, l.seed);
                    val = fm::clamp((nz - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
                    break;
                }
                }
                m[i] = l.maskInvert ? 1.0f - val : val;
            }
        return m;
    }

    static Vec4 blendColor(const Vec4& dst, const Vec4& src, MaterialBlendMode mode, float alpha) {
        return blendColor32(dst, src, mode, alpha);
    }
};

} // namespace fm
