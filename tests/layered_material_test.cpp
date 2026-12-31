#include "material/LayeredMaterial.h"
#include "material/TexturePaintEngine.h"

#include <cmath>
#include <iostream>
#include <string>

static int g_pass = 0;
static int g_fail = 0;

static void check(bool ok, const char* msg) {
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "FAIL: " << msg << "\n";
    }
}

int main() {
    using namespace fm;

    LayeredMaterial mat;
    check(mat.layerCount() == 1, "default material starts with 1 base layer");

    mat.applyPreset("mossy_brick");
    check(mat.layerCount() == 3, "mossy_brick preset loads 3 layers");
    check(mat.layers()[1].maskType == MaterialMaskType::CavityDirt, "layer 2 uses cavity dirt mask");
    check(mat.layers()[2].blendMode == MaterialBlendMode::HeightBlend, "layer 3 uses HeightBlend");

    // Reorder & modify layers
    check(mat.moveLayer("layer_3", -1), "move layer up succeeds");
    check(mat.layers()[1].id == "layer_3", "layer_3 moved to index 1");

    MaterialLayer extra;
    extra.id = "layer_edge";
    extra.name = "Edge Polish";
    extra.blendMode = MaterialBlendMode::Screen;
    extra.maskType = MaterialMaskType::EdgeWear;
    extra.opacity = 0.5f;
    extra.roughness = 0.15f;
    mat.addLayer(extra);
    check(mat.layerCount() == 4, "added extra edge wear layer");

    // Bake all PBR channels + Sobel normal map
    BakedMaterialMaps maps = mat.bakeChannels(32, 32);
    check(maps.width == 32 && maps.height == 32, "baked dimensions 32x32");
    check(maps.albedo.data_size() == 32 * 32 * 4, "albedo RGBA8 size matches");
    check(maps.normal.data_size() == 32 * 32 * 4, "normal RGBA8 size matches");
    check(maps.roughness.data_size() == 32 * 32, "roughness L8 size matches");
    check(maps.metallic.data_size() == 32 * 32, "metallic L8 size matches");
    check(maps.ao.data_size() == 32 * 32, "ao L8 size matches");
    check(maps.heightMap.data_size() == 32 * 32, "height L8 size matches");
    check(maps.summary.roughness >= 0.0f && maps.summary.roughness <= 1.0f, "summary roughness bounded");

    // Check normal variation across brick mortar edges
    bool hasNormalRelief = false;
    for (int y = 0; y < 32 && !hasNormalRelief; ++y) {
        for (int x = 0; x < 32; ++x) {
            if (maps.normal.get_pixel_r(x, y) != 127 || maps.normal.get_pixel_g(x, y) != 127) {
                hasNormalRelief = true;
                break;
            }
        }
    }
    check(hasNormalRelief, "Sobel normal map contains tangent relief variation");

    // WGSL shader emission integration with MaterialNodes.h
    std::string wgsl = mat.emitWgslShader();
    check(wgsl.find("fn materialEval") != std::string::npos, "WGSL shader includes materialEval");
    check(wgsl.find("NoiseFbm") != std::string::npos || wgsl.find("fbm") != std::string::npos, "WGSL shader includes FBM noise");

    // Brushed steel metallic check
    mat.applyPreset("brushed_steel");
    BakedMaterialMaps steelMaps = mat.bakeChannels(16, 16);
    check(steelMaps.summary.metallic > 0.85f, "brushed_steel is strongly metallic");
    check(steelMaps.summary.roughness < 0.45f, "brushed_steel has low roughness");

    // JSON round-trip (.mcmat format)
    std::string json = mat.toJson();
    JsonValue parsed;
    check(parseJson(json, parsed), "layered material JSON parses");
    LayeredMaterial restored;
    check(LayeredMaterial::fromValue(parsed, restored), "layered material JSON restores");
    check(restored.name == "Brushed Steel", "restored material name");
    check(restored.layerCount() == mat.layerCount(), "restored layer count matches");
    check(restored.layers()[1].maskType == MaterialMaskType::EdgeWear, "restored edge wear mask");

    check(mat.removeLayer("layer_2"), "remove layer succeeds when > 1 layer");
    check(!mat.removeLayer("layer_1"), "cannot remove final remaining layer");

    // ---- surface params, patterns, ids (material maker step) ----
    {
        LayeredMaterial m;
        m.applyPreset("mossy_brick");
        check(m.preset == "mossy_brick", "preset recorded");
        LayeredMaterial unk; unk.applyPreset("nope");
        check(unk.preset == "clean_pbr", "unknown preset falls back to clean_pbr");
        auto sumAO = [](const BakedMaterialMaps& b) {
            long s = 0; for (int i = 0; i < b.width * b.height; ++i) s += b.ao.data()[i]; return s;
        };
        m.aoStrength = 0.0f;
        const BakedMaterialMaps noAO = m.bakeChannels(16, 16);
        check(sumAO(noAO) == long(255) * 16 * 16, "aoStrength 0 -> no occlusion");
        m.aoStrength = 1.0f;
        const BakedMaterialMaps a1 = m.bakeChannels(16, 16);
        m.uvScale = 2.0f;
        const BakedMaterialMaps a2 = m.bakeChannels(16, 16);
        bool differs = false;
        for (int i = 0; i < 16 * 16 * 4 && !differs; ++i) differs = a1.albedo.data()[i] != a2.albedo.data()[i];
        check(differs, "global uvScale changes the bake");
        check(LayeredMaterial::canonicalPattern("worley") == "voronoi" && LayeredMaterial::canonicalPattern("noise") == "fbm" &&
              LayeredMaterial::canonicalPattern("bogus") == "fbm" && LayeredMaterial::canonicalPattern("ripples") == "ripples",
              "pattern aliases");
        for (const char* pn : {"checker", "stripes", "ripples", "grunge"}) {
            MaterialLayer L; L.pattern = pn; L.uvScale = 4.0f;
            float lo = 1.0f, hi = 0.0f;
            for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
                float v = LayeredMaterial::samplePatternForTest(L, (x + 0.5f) / 16.0f, (y + 0.5f) / 16.0f);
                lo = std::min(lo, v); hi = std::max(hi, v);
            }
            check(lo >= 0.0f && hi <= 1.0f && hi - lo > 0.2f, (std::string("pattern varies in [0,1]: ") + pn).c_str());
        }
        m.emissive = Vec4(1.0f, 0.5f, 0.0f, 1.0f); m.emissiveEnergy = 2.0f; m.normalStrength = 1.5f; m.version = 7;
        LayeredMaterial r;
        check(LayeredMaterial::fromValue(m.toJsonValue(), r), "surface params round-trip parse");
        check(r.uvScale == 2.0f && r.normalStrength == 1.5f && r.emissiveEnergy == 2.0f && r.emissive.y == 0.5f &&
              r.version == 7 && r.preset == "mossy_brick", "surface params restored");
        MaterialLayer extra; extra.id.clear();
        const std::string newId = r.addLayer(extra).id;
        int same = 0; for (const auto& l : r.layers()) same += l.id == newId ? 1 : 0;
        check(same == 1, "new layer id does not collide after load");
    }

    // ---- MaterialSource: MaterialCraft / TextureCraft maps under the layer stack ----
    {
        LayeredMaterial m;
        m.applyPreset("clean_pbr");
        check(!m.removeLayer(m.layers().front().id), "no source: the last layer stays");
        m.source.kind = "materialcraft";
        m.source.document = "res://materials/materialcraft/Brick.mcraft";
        m.source.graph = 0;
        m.clearLayers();
        check(m.layerCount() == 0, "source-backed material may have no layers");

        const int S = 8;
        std::vector<std::uint8_t> red(S * S * 4), rough(S * S * 4), flatN(S * S * 4), tilted(S * S * 4);
        for (int i = 0; i < S * S; ++i) {
            red[i * 4 + 0] = 200; red[i * 4 + 1] = 40; red[i * 4 + 2] = 20; red[i * 4 + 3] = 255;
            const std::uint8_t r = std::uint8_t((i % S) < S / 2 ? 50 : 230);
            rough[i * 4 + 0] = rough[i * 4 + 1] = rough[i * 4 + 2] = r; rough[i * 4 + 3] = 255;
            flatN[i * 4 + 0] = 128; flatN[i * 4 + 1] = 128; flatN[i * 4 + 2] = 255; flatN[i * 4 + 3] = 255;
            tilted[i * 4 + 0] = 220; tilted[i * 4 + 1] = 128; tilted[i * 4 + 2] = 200; tilted[i * 4 + 3] = 255;
        }
        check(!m.source.setPlane("baseColor", S, red.data(), red.size() - 1), "plane size is validated");
        check(!m.source.setPlane("albedo", S, red.data(), red.size()), "unknown channel rejected");
        check(m.source.setPlane("baseColor", S, red.data(), red.size()) &&
              m.source.setPlane("roughness", S, rough.data(), rough.size()), "planes accepted");

        BakedMaterialMaps b = m.bakeChannels(S, S);
        const std::uint8_t* px = b.albedo.data();
        check(px[0] == 200 && px[1] == 40 && px[2] == 20, "albedo comes from the source baseColor");
        check(b.roughness.data()[0] == 50 && b.roughness.data()[S - 1] == 230, "roughness texels follow the source plane");
        check(b.metallic.data()[0] == 0, "missing channel keeps the default");

        m.source.setPlane("normal", S, tilted.data(), tilted.size());
        b = m.bakeChannels(S, S);
        check(b.normal.data()[0] > 200 && b.normal.data()[1] >= 126 && b.normal.data()[1] <= 130,
              "source normal is used when no layer adds relief");

        // A layer on top blends over the source instead of replacing it.
        MaterialLayer coat; coat.id.clear(); coat.pattern = "solid"; coat.opacity = 0.5f;
        coat.baseColor = coat.accentColor = Vec4(0.0f, 0.0f, 1.0f, 1.0f);
        m.addLayer(coat);
        b = m.bakeChannels(S, S);
        check(b.albedo.data()[0] > 80 && b.albedo.data()[0] < 120 && b.albedo.data()[2] > 120, "layer composites over the source");

        // A different plane size drops the stale planes.
        std::vector<std::uint8_t> big(16 * 16 * 4, 255);
        m.source.setPlane("height", 16, big.data(), big.size());
        check(m.source.size == 16 && m.source.planes.size() == 1, "resized source keeps one consistent size");

        m.source.files["baseColor"] = "res://textures/materialcraft/Brick_baseColor.png";
        m.source.revision = "rev-1";
        LayeredMaterial r;
        check(LayeredMaterial::fromValue(m.toJsonValue(), r), "source round-trip parse");
        check(r.source.kind == "materialcraft" && r.source.document == m.source.document && r.source.graph == 0 &&
              r.source.revision == "rev-1" && r.source.files.at("baseColor") == m.source.files.at("baseColor"),
              "source reference restored");
        check(r.source.planes.empty() && r.source.size == 0, "planes are runtime data (not serialized)");
        check(r.layerCount() == 1, "layers over the source restored");

        LayeredMaterial only;
        only.source.kind = "materialcraft"; only.source.document = "res://a.mcraft"; only.clearLayers();
        LayeredMaterial only2;
        check(LayeredMaterial::fromValue(only.toJsonValue(), only2) && only2.layerCount() == 0 && only2.source.active(),
              "empty stack round-trips for a source-backed material");

        JsonValue bad = JsonValue::makeObject({{"source", JsonValue::makeObject({{"kind", JsonValue::makeString("bogus")}})}});
        LayeredMaterial b2;
        check(LayeredMaterial::fromValue(bad, b2) && !b2.source.active(), "unknown source kind ignored");
        (void)flatN;
    }

    // ---- MaterialCraft C++ DAG + cache + 32 TextureCraft blend modes ----
    {
        check(MaterialGraphEngine::supportedKinds().size() == 36, "36 MaterialCraft-parity node kinds registered");
        check(allBlendModeNames().size() == 32, "all 32 TextureCraft blend modes registered");
        // Exact Rust blend.rs SoftLight W3C check
        check(std::fabs(blendScalar32(MaterialBlendMode::SoftLight, 0.25f, 0.3f) - (0.25f - 0.4f * 0.25f * 0.75f)) < 1e-5f, "SoftLight matches W3C (dark)");
        check(std::fabs(blendScalar32(MaterialBlendMode::SoftLight, 0.5f, 0.7f) - (0.5f + 0.4f * (std::sqrt(0.5f) - 0.5f))) < 1e-5f, "SoftLight matches W3C (light)");
        // Exact Rust histogram_scan.rs boundary check
        check(fm::material::histogramScanExact(1.0f, 0.0f, 1.0f) == 0.0f, "histogramScan position 0 is black");
        check(fm::material::histogramScanExact(0.0f, 1.0f, 1.0f) == 1.0f, "histogramScan position 1 is white");
        check(std::fabs(fm::material::histogramScanExact(0.7f, 0.5f, 0.5f) - 0.9f) < 1e-5f, "histogramScan mid ramp exact");
        // TexturePaintEngine.h C++ brush presets & 21 alpha shapes
        check(static_cast<int>(fm::material::BrushAlpha::Count) == 21, "21 procedural brush alphas ported to C++");
        check(fm::material::textureCraftBrushPresets().size() == 17, "all 17 TextureCraft brush presets ported to C++");
        {
            fm::material::BrushSettings bs = fm::material::applyBrushPreset({}, "spray");
            check(bs.alpha == fm::material::BrushAlpha::Spray && bs.jitterAngle > 0.5f, "brush preset applies alpha & jitter");
            fm::material::PaintBuffer pb;
            pb.reset(32, 0, 0, 0, 0);
            bs.sizePx = 12.0f;
            pb.stampDab(16.0f, 16.0f, bs, 255, 128, 64, false, 7u);
            int sprayAlphaSum = 0;
            for (std::size_t i = 3; i < pb.rgba.size(); i += 4) sprayAlphaSum += pb.rgba[i];
            check(sprayAlphaSum > 0, "spray brush stamps procedural speckles");
            pb.reset(32, 0, 0, 0, 0);
            bs = fm::material::applyBrushPreset({}, "basic_hard");
            bs.sizePx = 12.0f;
            pb.stampDab(0.0f, 0.0f, bs, 255, 128, 64, false, 7u);
            check(pb.rgba[3] > 0 && pb.rgba[(31 * 32 + 31) * 4 + 3] > 0, "seamless stamp wraps across tile seam");

            // Overlapping dabs in a single stroke must NOT exceed brush.opacity
            pb.reset(32, 0, 0, 0, 0);
            bs = fm::material::applyBrushPreset({}, "basic_hard");
            bs.sizePx = 10.0f;
            bs.opacity = 0.5f;
            bs.flow = 1.0f;
            fm::material::PaintStrokeSession sess;
            sess.begin(pb);
            for (int k = 0; k < 5; ++k) sess.stampDab(pb, 16.0f, 16.0f, bs, 255, 0, 0, false, 1u);
            sess.end();
            uint8_t centerA = pb.rgba[(16 * 32 + 16) * 4 + 3];
            check(centerA >= 120 && centerA <= 132, "PaintStrokeSession caps overlapping stroke opacity at ~50%");
        }
        for (const auto& modeName : allBlendModeNames()) {
            MaterialBlendMode bm = blendModeFromName(modeName);
            Vec4 out = blendColor32(Vec4(0.35f, 0.55f, 0.75f, 1.0f), Vec4(0.65f, 0.25f, 0.45f, 1.0f), bm, 0.7f, 12345u);
            check(out.x >= 0.0f && out.x <= 1.0f && out.y >= 0.0f && out.y <= 1.0f && out.z >= 0.0f && out.z <= 1.0f,
                  (std::string("blend mode bounded: ") + modeName).c_str());
        }

        LayeredMaterial gm;
        gm.useGraph = true;
        gm.graphNodesJson = R"([
            {"id":"b","kind":"Brick","params":{"scaleX":4,"scaleY":4,"mortar":0.08,"seed":7}},
            {"id":"n","kind":"FBMNoise","params":{"scale":4,"octaves":3,"gain":0.5,"seed":19}},
            {"id":"w","kind":"Warp","params":{"intensity":0.08}},
            {"id":"h","kind":"HistogramScan","params":{"position":0.5,"contrast":0.7}},
            {"id":"sh","kind":"Sharpen","params":{"intensity":0.6}},
            {"id":"em","kind":"Emboss","params":{"intensity":4.0,"angle":45}},
            {"id":"nrm","kind":"NormalFromHeight","params":{"intensity":1.8,"directx":true}},
            {"id":"ao","kind":"AOFromHeight","params":{"depth":1.2}},
            {"id":"out","kind":"OutputPBR","params":{"albedo":[0.7,0.3,0.2],"roughness":0.6,"metallic":0.1}}
        ])";
        gm.graphWiresJson = R"([
            {"from":"b","out":"out","to":"w","in":"in"},
            {"from":"n","out":"out","to":"w","in":"warp"},
            {"from":"w","out":"out","to":"h","in":"in"},
            {"from":"h","out":"out","to":"out","in":"height"},
            {"from":"h","out":"out","to":"nrm","in":"in"},
            {"from":"nrm","out":"out","to":"out","in":"normal"},
            {"from":"h","out":"out","to":"ao","in":"in"},
            {"from":"ao","out":"out","to":"out","in":"ao"},
            {"from":"h","out":"out","to":"out","in":"albedo"}
        ])";
        BakedMaterialMaps gMaps = gm.bakeChannels(16, 16);
        check(gMaps.width == 16 && gMaps.height == 16, "C++ DAG bakeChannels dimensions match");
        check(gMaps.albedo.data_size() == 16 * 16 * 4, "C++ DAG albedo buffer valid");

        MaterialGraphEngine eng;
        std::vector<MaterialGraphNode> gn;
        std::vector<MaterialGraphWire> gw;
        check(MaterialGraphEngine::parseGraph(gm.graphNodesJson, gm.graphWiresJson, gn, gw), "C++ DAG parses JSON");
        BakedGraphMaps cook1 = eng.evaluate(gn, gw, 16, 16);
        BakedGraphMaps cook2 = eng.evaluate(gn, gw, 16, 16);
        check(cook1.nodesCooked > 0, "C++ DAG initial cook processes nodes");
        check(cook2.cacheHits > 0 && cook2.nodesCooked == 0, "C++ DAG repeat cook hits content-addressed cache");

        // Smoke test the 11 newly added C++ MaterialCraft kernels
        LayeredMaterial gm2;
        gm2.useGraph = true;
        gm2.graphNodesJson = R"([
            {"id":"sh","kind":"Shape","params":{"shape":"polygon","scale":0.7,"sides":6}},
            {"id":"tg","kind":"TileGenerator","params":{"xAmount":3,"yAmount":3,"gap":0.08}},
            {"id":"hsl","kind":"HSL","params":{"hue":0.15,"saturation":1.2,"lightness":0.05}},
            {"id":"gs","kind":"GrayscaleConversion","params":{"r":0.3,"g":0.59,"b":0.11}},
            {"id":"cv","kind":"Curve","params":{"low":0.1,"mid":0.65,"high":0.95}},
            {"id":"db","kind":"DirectionalBlur","params":{"angle":45,"radius":1}},
            {"id":"ds","kind":"Distance","params":{"threshold":0.5,"range":0.4}},
            {"id":"gd","kind":"GradientDynamic","params":{"contrast":1.1}},
            {"id":"ed","kind":"EdgeDamage","params":{"width":0.15,"strength":0.6}},
            {"id":"sb","kind":"SlopeBlur","params":{"intensity":0.04,"samples":4}},
            {"id":"cs","kind":"ChannelShuffle","params":{"rSrc":1,"gSrc":2,"bSrc":0}},
            {"id":"out","kind":"OutputPBR","params":{"albedo":[0.5,0.5,0.5],"roughness":0.5,"metallic":0}}
        ])";
        gm2.graphWiresJson = R"([
            {"from":"sh","out":"out","to":"ds","in":"in"},
            {"from":"ds","out":"out","to":"db","in":"in"},
            {"from":"db","out":"out","to":"cv","in":"in"},
            {"from":"tg","out":"out","to":"hsl","in":"in"},
            {"from":"hsl","out":"out","to":"cs","in":"in"},
            {"from":"cs","out":"out","to":"gs","in":"in"},
            {"from":"gs","out":"out","to":"gd","in":"in"},
            {"from":"cv","out":"out","to":"gd","in":"grad"},
            {"from":"gd","out":"out","to":"ed","in":"in"},
            {"from":"ed","out":"out","to":"sb","in":"in"},
            {"from":"cv","out":"out","to":"sb","in":"slope"},
            {"from":"sb","out":"out","to":"out","in":"albedo"},
            {"from":"cv","out":"out","to":"out","in":"height"}
        ])";
        BakedMaterialMaps gMaps2 = gm2.bakeChannels(16, 16);
        check(gMaps2.width == 16 && gMaps2.height == 16 && gMaps2.albedo.data_size() == 16 * 16 * 4,
              "C++ DAG evaluates all 11 newly added MaterialCraft kernels");
    }

    // ---- real PBR bake: seamless, anti-repetition, relief-driven masks ----
    {
        const int S = 64;
        auto px = [&](const Image& im, int x, int y) { return int(im.data()[(std::size_t(y) * S + x) * 4]); };
        // Every procedural pattern tiles: the wrap seam is no rougher than the interior.
        for (const auto& pn : LayeredMaterial::patternNames()) {
            LayeredMaterial m;
            m.layers()[0].pattern = pn;
            m.layers()[0].uvScale = 3.0f;
            m.layers()[0].variation = 0.0f;
            m.uvScale = 1.0f;
            const BakedMaterialMaps b = m.bakeChannels(S, S);
            double seam = 0, inner = 0;
            for (int y = 0; y < S; ++y) {
                seam += std::abs(px(b.albedo, S - 1, y) - px(b.albedo, 0, y));
                inner += std::abs(px(b.albedo, S / 2, y) - px(b.albedo, S / 2 - 1, y));
                seam += std::abs(px(b.albedo, y, S - 1) - px(b.albedo, y, 0));
                inner += std::abs(px(b.albedo, y, S / 2) - px(b.albedo, y, S / 2 - 1));
            }
            check(seam <= inner * 2.5 + 2 * S, (std::string("seamless wrap: ") + pn).c_str());
            if (pn != "solid") {
                MaterialLayer L; L.pattern = pn; L.uvScale = 4.0f;
                float lo = 1.0f, hi = 0.0f;
                for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
                    float v = LayeredMaterial::samplePatternForTest(L, (x + 0.5f) / 32.0f, (y + 0.5f) / 32.0f);
                    lo = std::min(lo, v); hi = std::max(hi, v);
                }
                check(lo >= 0.0f && hi <= 1.0f && hi - lo > 0.15f, (std::string("pattern in [0,1] with contrast: ") + pn).c_str());
            }
        }
        // Variation: with 0 the 4 tiles of a 4x pattern are identical, with variation they differ.
        {
            LayeredMaterial m;
            m.layers()[0].pattern = "tiles"; m.layers()[0].uvScale = 4.0f; m.layers()[0].variation = 0.0f; m.uvScale = 1.0f;
            BakedMaterialMaps a = m.bakeChannels(S, S);
            long same = 0;
            for (int y = 0; y < S / 4; ++y) for (int x = 0; x < S / 4; ++x) same += std::abs(px(a.albedo, x, y) - px(a.albedo, x + S / 4, y));
            m.layers()[0].variation = 0.8f;
            BakedMaterialMaps b = m.bakeChannels(S, S);
            long diff = 0;
            for (int y = 0; y < S / 4; ++y) for (int x = 0; x < S / 4; ++x) diff += std::abs(px(b.albedo, x, y) - px(b.albedo, x + S / 4, y));
            check(diff > same * 1.3 + 200, "variation breaks tile repetition");
        }
        // Edge wear follows relief (bevelled tile borders), not the UV border.
        {
            LayeredMaterial m;
            m.layers()[0].pattern = "tiles"; m.layers()[0].uvScale = 2.0f; m.layers()[0].variation = 0.0f; m.uvScale = 1.0f;
            m.layers()[0].baseColor = m.layers()[0].accentColor = Vec4(0, 0, 0, 1);
            MaterialLayer wear; wear.id.clear(); wear.pattern = "solid"; wear.baseColor = wear.accentColor = Vec4(1, 1, 1, 1);
            wear.maskType = MaterialMaskType::EdgeWear; wear.maskThreshold = 0.5f; wear.maskContrast = 6.0f;
            m.addLayer(wear);
            BakedMaterialMaps b = m.bakeChannels(S, S);
            // tile centre (flat top) stays dark; the inner rim of the bevel gets worn
            const int c = S / 4;
            int rimMax = 0;
            for (int x = 0; x < S / 2; ++x) rimMax = std::max(rimMax, px(b.albedo, x, c));
            check(px(b.albedo, c, c) < 60, "flat tile top is not worn");
            check(rimMax > 120, "convex bevel edge is worn");
        }
        // Masks: new height mask + names round-trip; variation serialized; old files keep their look.
        check(maskTypeFromName("height") == MaterialMaskType::Height && std::string(maskTypeName(MaterialMaskType::Height)) == "height", "height mask name");
        {
            LayeredMaterial m; m.applyPreset("cliff_rock");
            m.layers()[0].variation = 0.42f;
            LayeredMaterial r;
            check(LayeredMaterial::fromValue(m.toJsonValue(), r) && std::fabs(r.layers()[0].variation - 0.42f) < 1e-6f, "variation round-trips");
            JsonValue old;
            parseJson("{\"layers\":[{\"id\":\"layer_1\",\"pattern\":\"brick\"}]}", old);
            LayeredMaterial o;
            check(LayeredMaterial::fromValue(old, o) && o.layers()[0].variation == 0.0f, "files without variation load with variation 0");
        }
        for (const auto& pn : LayeredMaterial::presetNames()) {
            LayeredMaterial m; m.applyPreset(pn);
            check(m.preset == pn, (std::string("preset known: ") + pn).c_str());
            const BakedMaterialMaps b = m.bakeChannels(32, 32);
            check(b.summary.roughness > 0.0f && b.summary.roughness <= 1.0f, (std::string("preset bakes: ") + pn).c_str());
        }
        // Normals keep their strength across resolutions (texel-scaled Sobel).
        {
            LayeredMaterial m; m.applyPreset("cliff_rock");
            auto tilt = [](const BakedMaterialMaps& b) {
                double t = 0; const int n = b.width * b.height;
                for (int i = 0; i < n; ++i) t += std::abs(int(b.normal.data()[i * 4]) - 128) + std::abs(int(b.normal.data()[i * 4 + 1]) - 128);
                return t / n;
            };
            const double t64 = tilt(m.bakeChannels(64, 64)), t256 = tilt(m.bakeChannels(256, 256));
            check(t256 > t64 * 0.4 && t256 < t64 * 2.5, "normal strength is resolution independent");
        }
    }

    std::cout << "layered_material_test: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}
