#include "material/LayeredMaterial.h"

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

    std::cout << "layered_material_test: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}
