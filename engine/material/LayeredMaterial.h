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

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

enum class MaterialBlendMode {
    Normal = 0,
    Multiply,
    Screen,
    Overlay,
    Add,
    Subtract,
    SoftLight,
    HeightBlend,
};

inline const char* blendModeName(MaterialBlendMode m) {
    switch (m) {
        case MaterialBlendMode::Normal:      return "normal";
        case MaterialBlendMode::Multiply:    return "multiply";
        case MaterialBlendMode::Screen:      return "screen";
        case MaterialBlendMode::Overlay:     return "overlay";
        case MaterialBlendMode::Add:         return "add";
        case MaterialBlendMode::Subtract:    return "subtract";
        case MaterialBlendMode::SoftLight:   return "soft_light";
        case MaterialBlendMode::HeightBlend: return "height_blend";
    }
    return "normal";
}

inline MaterialBlendMode blendModeFromName(const std::string& s) {
    if (s == "multiply")     return MaterialBlendMode::Multiply;
    if (s == "screen")       return MaterialBlendMode::Screen;
    if (s == "overlay")      return MaterialBlendMode::Overlay;
    if (s == "add")          return MaterialBlendMode::Add;
    if (s == "subtract")     return MaterialBlendMode::Subtract;
    if (s == "soft_light")   return MaterialBlendMode::SoftLight;
    if (s == "height_blend") return MaterialBlendMode::HeightBlend;
    return MaterialBlendMode::Normal;
}

enum class MaterialMaskType {
    None = 0,
    EdgeWear,
    CavityDirt,
    Slope,
    Noise,
    Checker,
};

inline const char* maskTypeName(MaterialMaskType t) {
    switch (t) {
        case MaterialMaskType::None:       return "none";
        case MaterialMaskType::EdgeWear:   return "edge_wear";
        case MaterialMaskType::CavityDirt: return "cavity_dirt";
        case MaterialMaskType::Slope:      return "slope";
        case MaterialMaskType::Noise:      return "noise";
        case MaterialMaskType::Checker:    return "checker";
    }
    return "none";
}

inline MaterialMaskType maskTypeFromName(const std::string& s) {
    if (s == "edge_wear")   return MaterialMaskType::EdgeWear;
    if (s == "cavity_dirt") return MaterialMaskType::CavityDirt;
    if (s == "slope")       return MaterialMaskType::Slope;
    if (s == "noise")       return MaterialMaskType::Noise;
    if (s == "checker")     return MaterialMaskType::Checker;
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
};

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

    // Procedural fill patterns understood by samplePattern() (UI lists come from here).
    static const std::vector<std::string>& patternNames() {
        static const std::vector<std::string> names = {
            "solid", "fbm", "voronoi", "brick", "wood", "scratches", "marble", "weave",
            "checker", "stripes", "ripples", "grunge"};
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
            "clean_pbr", "mossy_brick", "brushed_steel", "aged_wood", "volcanic_rock", "painted_metal"};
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

    // Evaluates the stacked layers into full PBR channels (Albedo, Normal, Roughness, Metallic, AO, Height).
    BakedMaterialMaps bakeChannels(int width, int height) const {
        const int w = std::max(4, width);
        const int h = std::max(4, height);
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
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const float u = (float(x) + 0.5f) / float(w);
                    const float v = (float(y) + 0.5f) / float(h);
                    const std::size_t idx = std::size_t(y) * std::size_t(w) + std::size_t(x);

                    float pat = samplePattern(layer, u, v);
                    float mask = sampleMask(layer, u, v, accHeight[idx]);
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

    static float samplePattern(const MaterialLayer& l, float u, float v) {
        const float ang = l.uvRotationDeg * 0.0174532925f;
        const float ca = std::cos(ang), sa = std::sin(ang);
        const float ru = (u - 0.5f) * ca - (v - 0.5f) * sa + 0.5f;
        const float rv = (u - 0.5f) * sa + (v - 0.5f) * ca + 0.5f;
        const float su = ru * l.uvScale;
        const float sv = rv * l.uvScale;

        if (l.pattern == "solid") {
            return 1.0f;
        }
        if (l.pattern == "brick") {
            float fy = sv * 2.0f;
            int row = int(std::floor(fy));
            float fx = su + ((row & 1) ? 0.5f : 0.0f);
            float bx = fx - std::floor(fx);
            float by = fy - std::floor(fy);
            bool mortar = (bx < 0.07f || bx > 0.93f || by < 0.11f || by > 0.89f);
            float grain = noise::fbm2D(su * 2.0f, sv * 2.0f, 3, l.seed) * 0.18f;
            return mortar ? 0.12f : fm::clamp(0.75f + grain, 0.0f, 1.0f);
        }
        if (l.pattern == "wood") {
            float wobble = noise::fbm2D(su * 0.8f, sv * 2.5f, 3, l.seed) * 2.4f;
            float ring = std::sin((su * 3.0f + wobble) * 6.283185f) * 0.5f + 0.5f;
            return fm::clamp(0.3f + 0.7f * ring, 0.0f, 1.0f);
        }
        if (l.pattern == "scratches") {
            float streak = noise::valueNoise2D(su * 0.6f, sv * 14.0f, l.seed);
            float fine = noise::fbm2D(su * 3.0f, sv * 3.0f, 2, l.seed + 7);
            return fm::clamp(streak * 0.75f + fine * 0.25f + 0.35f, 0.0f, 1.0f);
        }
        if (l.pattern == "voronoi") {
            float f1 = noise::voronoiF1(su * 1.5f, sv * 1.5f, l.seed);
            return fm::clamp(1.0f - f1 * 0.9f, 0.0f, 1.0f);
        }
        if (l.pattern == "marble") {
            float n = noise::fbm2D(su, sv, std::max(1, l.octaves), l.seed);
            return fm::clamp(std::abs(std::sin((su + n * 2.5f) * 3.1415926f)), 0.0f, 1.0f);
        }
        if (l.pattern == "weave") {
            int ix = int(std::floor(su * 2.0f)), iy = int(std::floor(sv * 2.0f));
            float wx = su * 2.0f - std::floor(su * 2.0f);
            float wy = sv * 2.0f - std::floor(sv * 2.0f);
            return ((ix + iy) & 1) ? (1.0f - std::abs(wx - 0.5f) * 1.6f) : (1.0f - std::abs(wy - 0.5f) * 1.6f);
        }
        if (l.pattern == "checker") {
            int cx = int(std::floor(su)) & 1, cy = int(std::floor(sv)) & 1;
            return (cx ^ cy) ? 0.85f : 0.15f;
        }
        if (l.pattern == "stripes") {
            float t = su - std::floor(su);
            return fm::clamp(0.5f + 0.5f * std::cos(t * 6.283185f), 0.0f, 1.0f);
        }
        if (l.pattern == "ripples") {
            float du = su - std::floor(su) - 0.5f, dv = sv - std::floor(sv) - 0.5f;
            float r = std::sqrt(du * du + dv * dv);
            return fm::clamp(0.5f + 0.5f * std::sin(r * 40.0f), 0.0f, 1.0f);
        }
        if (l.pattern == "grunge") {
            float a = noise::fbm2D(su * 1.7f, sv * 1.7f, std::max(2, l.octaves), l.seed) * 0.5f + 0.5f;
            float b = noise::voronoiF1(su * 3.0f, sv * 3.0f, l.seed + 13);
            return fm::clamp(a * 0.7f + (1.0f - b) * 0.3f, 0.0f, 1.0f);
        }
        // default fbm
        float f = noise::fbm2D(su, sv, std::max(1, l.octaves), l.seed);
        return fm::clamp(f * 0.5f + 0.5f, 0.0f, 1.0f);
    }

    static float sampleMask(const MaterialLayer& l, float u, float v, float baseHeight) {
        if (l.maskType == MaterialMaskType::None) return 1.0f;
        float val = 1.0f;
        if (l.maskType == MaterialMaskType::EdgeWear) {
            float edgeDist = std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v));
            float wear = fm::clamp(1.0f - edgeDist * 4.5f, 0.0f, 1.0f);
            float chip = noise::fbm2D(u * 9.0f, v * 9.0f, 3, l.seed) * 0.5f + 0.5f;
            val = fm::clamp((wear * 0.65f + chip * 0.35f - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
        } else if (l.maskType == MaterialMaskType::CavityDirt) {
            val = fm::clamp((1.0f - baseHeight - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
        } else if (l.maskType == MaterialMaskType::Slope) {
            val = fm::clamp((v - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
        } else if (l.maskType == MaterialMaskType::Checker) {
            int cx = int(std::floor(u * l.uvScale)) & 1;
            int cy = int(std::floor(v * l.uvScale)) & 1;
            val = (cx ^ cy) ? 1.0f : 0.0f;
        } else {
            float n = noise::fbm2D(u * l.uvScale, v * l.uvScale, 4, l.seed) * 0.5f + 0.5f;
            val = fm::clamp((n - l.maskThreshold) * l.maskContrast + 0.5f, 0.0f, 1.0f);
        }
        return l.maskInvert ? (1.0f - val) : val;
    }

    static Vec4 blendColor(const Vec4& dst, const Vec4& src, MaterialBlendMode mode, float alpha) {
        auto ch = [&](float a, float b) -> float {
            switch (mode) {
                case MaterialBlendMode::Normal:      return b;
                case MaterialBlendMode::Multiply:    return a * b;
                case MaterialBlendMode::Screen:      return 1.0f - (1.0f - a) * (1.0f - b);
                case MaterialBlendMode::Overlay:     return (a < 0.5f) ? (2.0f * a * b) : (1.0f - 2.0f * (1.0f - a) * (1.0f - b));
                case MaterialBlendMode::Add:         return fm::clamp(a + b, 0.0f, 1.0f);
                case MaterialBlendMode::Subtract:    return fm::clamp(a - b, 0.0f, 1.0f);
                case MaterialBlendMode::SoftLight:   return (1.0f - 2.0f * b) * a * a + 2.0f * b * a;
                case MaterialBlendMode::HeightBlend: return b;
            }
            return b;
        };
        return Vec4(
            lerp(dst.x, ch(dst.x, src.x), alpha),
            lerp(dst.y, ch(dst.y, src.y), alpha),
            lerp(dst.z, ch(dst.z, src.z), alpha),
            1.0f
        );
    }
};

} // namespace fm
