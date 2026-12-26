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

    std::cout << "layered_material_test: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}
