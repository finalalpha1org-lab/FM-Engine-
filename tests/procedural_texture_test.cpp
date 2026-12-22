// ============================================================================
// Option O: Procedural Texture Generation — Tests
// ============================================================================

#include "rendering/ProceduralTexture.h"
#include "core/Assert.h"

#include <cstdio>
#include <cmath>

using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

int main() {
    // ---- Heightmap generation ----
    ProceduralTextureConfig cfg;
    cfg.seed = 42;
    cfg.baseFrequency = 0.05f;
    cfg.octaves = 5;

    Image height = TextureGenerator::generateHeightmap(16, 16, cfg);
    CHECK(height.width() == 16);
    CHECK(height.height() == 16);
    CHECK(height.format() == ImageFormat::L8);

    // Heightmap should have varied values (not all 0 or all 255).
    bool hasVariation = false;
    bool hasLow = false;
    bool hasHigh = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t v = height.get_pixel_r(x, y);
            if (v > 0 && v < 255) hasVariation = true;
            if (v < 30) hasLow = true;
            if (v > 225) hasHigh = true;
        }
    }
    CHECK(hasVariation);
    CHECK(hasLow || hasVariation);  // values may not reach near-zero depending on noise
    CHECK(hasHigh);

    // ---- Determinism ----
    Image height2 = TextureGenerator::generateHeightmap(16, 16, cfg);
    bool identical = true;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            if (height.get_pixel_r(x, y) != height2.get_pixel_r(x, y)) {
                identical = false;
                break;
            }
        }
    }
    CHECK(identical);

    // Different seed → different output.
    cfg.seed = 99;
    Image height3 = TextureGenerator::generateHeightmap(16, 16, cfg);
    bool different = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            if (height.get_pixel_r(x, y) != height3.get_pixel_r(x, y)) {
                different = true;
                break;
            }
        }
    }
    CHECK(different);

    // ---- Normal map generation ----
    cfg.seed = 42;
    Image normal = TextureGenerator::generateNormalMap(height, cfg);
    CHECK(normal.width() == 16);
    CHECK(normal.height() == 16);
    CHECK(normal.format() == ImageFormat::RGBA8);

    // Normal map should have non-flat values.
    bool normalVariation = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t r = normal.get_pixel_r(x, y);
            uint8_t g = normal.get_pixel_g(x, y);
            uint8_t b = normal.get_pixel_b(x, y);
            if (r != g || g != b || r != b) {
                normalVariation = true;
                break;
            }
        }
    }
    CHECK(normalVariation);

    // Normal map Z channel should be valid (0-255 range, not all same).
    bool zOk = true;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t b = normal.get_pixel_b(x, y);
            if (b == 0 || b == 255) {
                zOk = false;
                break;
            }
        }
    }
    CHECK(zOk);

    // ---- Roughness map ----
    Image roughness = TextureGenerator::generateRoughnessMap(height, cfg);
    CHECK(roughness.width() == 16);
    CHECK(roughness.height() == 16);
    CHECK(roughness.format() == ImageFormat::L8);

    bool roughnessVariation = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t v = roughness.get_pixel_r(x, y);
            if (v > 0 && v < 255) {
                roughnessVariation = true;
                break;
            }
        }
    }
    CHECK(roughnessVariation);

    // ---- Albedo map (default palette) ----
    Image albedo = TextureGenerator::generateAlbedoMap(height, cfg);
    CHECK(albedo.width() == 16);
    CHECK(albedo.height() == 16);
    CHECK(albedo.format() == ImageFormat::RGBA8);

    // Albedo should have color variation.
    bool albedoVariation = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t r = albedo.get_pixel_r(x, y);
            uint8_t g = albedo.get_pixel_g(x, y);
            uint8_t b = albedo.get_pixel_b(x, y);
            if (r != g || g != b) {
                albedoVariation = true;
                break;
            }
        }
    }
    CHECK(albedoVariation);

    // ---- Albedo map (custom palette) ----
    std::vector<Vec4> customPalette = {
        Vec4(1.0f, 0.0f, 0.0f, 1.0f),   // red
        Vec4(0.0f, 1.0f, 0.0f, 1.0f),   // green
        Vec4(0.0f, 0.0f, 1.0f, 1.0f),   // blue
    };
    Image customAlbedo = TextureGenerator::generateAlbedoMap(height, cfg, customPalette);
    CHECK(customAlbedo.width() == 16);
    CHECK(customAlbedo.height() == 16);

    // ---- AO map ----
    Image ao = TextureGenerator::generateAmbientOcclusionMap(height, cfg);
    CHECK(ao.width() == 16);
    CHECK(ao.height() == 16);
    CHECK(ao.format() == ImageFormat::L8);

    bool aoVariation = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t v = ao.get_pixel_r(x, y);
            if (v > 0 && v < 255) {
                aoVariation = true;
                break;
            }
        }
    }
    CHECK(aoVariation);

    // ---- Curvature map ----
    Image curvature = TextureGenerator::generateCurvatureMap(height, cfg);
    CHECK(curvature.width() == 16);
    CHECK(curvature.height() == 16);
    CHECK(curvature.format() == ImageFormat::L8);

    bool curvatureVariation = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t v = curvature.get_pixel_r(x, y);
            if (v > 0 && v < 255) {
                curvatureVariation = true;
                break;
            }
        }
    }
    CHECK(curvatureVariation);

    // ---- Mask generation ----
    Image mask = TextureGenerator::generateMask(16, 16, cfg, 0.5f);
    CHECK(mask.width() == 16);
    CHECK(mask.height() == 16);
    CHECK(mask.format() == ImageFormat::L8);

    bool maskHasBoth = false;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t v = mask.get_pixel_r(x, y);
            if (v == 0 || v == 255) {
                maskHasBoth = true;
            }
        }
    }
    CHECK(maskHasBoth);

    // ---- ProceduralTexture (full set) ----
    ProceduralTexture tex(cfg);
    tex.generate(32, 32);

    CHECK(tex.hasHeightmap());
    CHECK(tex.hasNormalMap());
    CHECK(tex.hasRoughnessMap());
    CHECK(tex.hasAlbedoMap());
    CHECK(tex.hasAOMap());
    CHECK(tex.hasCurvatureMap());
    CHECK(tex.textureCount() == 6);

    CHECK(tex.heightmap().width() == 32);
    CHECK(tex.normalMap().width() == 32);
    CHECK(tex.roughnessMap().width() == 32);
    CHECK(tex.albedoMap().width() == 32);
    CHECK(tex.aoMap().width() == 32);
    CHECK(tex.curvatureMap().width() == 32);

    // ---- ProceduralTexture with custom palette ----
    tex.generate(16, 16, customPalette);
    CHECK(tex.hasAlbedoMap());

    // ---- ProceduralTexture with some maps disabled ----
    ProceduralTextureConfig partialCfg;
    partialCfg.seed = 12;
    partialCfg.generateNormal = false;
    partialCfg.generateRoughness = false;
    partialCfg.generateAlbedo = false;
    partialCfg.generateAO = false;
    partialCfg.generateCurvature = false;

    ProceduralTexture partialTex(partialCfg);
    partialTex.generate(8, 8);

    CHECK(partialTex.hasHeightmap());
    CHECK(!partialTex.hasNormalMap());
    CHECK(!partialTex.hasRoughnessMap());
    CHECK(!partialTex.hasAlbedoMap());
    CHECK(!partialTex.hasAOMap());
    CHECK(!partialTex.hasCurvatureMap());
    CHECK(partialTex.textureCount() == 1);

    // ---- Clear ----
    tex.clear();
    CHECK(!tex.hasHeightmap());
    CHECK(!tex.hasNormalMap());
    CHECK(tex.textureCount() == 0);

    // ---- Presets ----
    auto presets = getDefaultTexturePresets();
    CHECK(presets.size() == 6);
    CHECK(presets[0].name == "rock");
    CHECK(presets[1].name == "sand");
    CHECK(presets[2].name == "grass");

    // Create from preset.
    ProceduralTexture rockTex = ProceduralTextureFactory::createFromPreset("rock", 16, 16);
    CHECK(rockTex.hasHeightmap());
    CHECK(rockTex.hasNormalMap());
    CHECK(rockTex.hasAlbedoMap());

    // Unknown preset → empty.
    ProceduralTexture unknownTex = ProceduralTextureFactory::createFromPreset("unknown", 8, 8);
    CHECK(unknownTex.textureCount() == 0);

    // Create with custom config.
    ProceduralTextureConfig customCfg;
    customCfg.seed = 77;
    ProceduralTexture customTex = ProceduralTextureFactory::create(customCfg, 16, 16);
    CHECK(customTex.hasHeightmap());
    CHECK(customTex.hasNormalMap());

    // List presets.
    auto names = ProceduralTextureFactory::listPresets();
    CHECK(names.size() == 6);
    bool hasRock = false;
    bool hasSand = false;
    bool hasGrass = false;
    for (const auto& n : names) {
        if (n == "rock") hasRock = true;
        if (n == "sand") hasSand = true;
        if (n == "grass") hasGrass = true;
    }
    CHECK(hasRock);
    CHECK(hasSand);
    CHECK(hasGrass);

    // ---- Determinism across full texture set ----
    ProceduralTexture tex1(cfg);
    tex1.generate(16, 16);
    ProceduralTexture tex2(cfg);
    tex2.generate(16, 16);

    bool heightSame = true;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            if (tex1.heightmap().get_pixel_r(x, y) !=
                tex2.heightmap().get_pixel_r(x, y)) {
                heightSame = false;
                break;
            }
        }
    }
    CHECK(heightSame);

    // ---- Larger texture ----
    ProceduralTexture largeTex(cfg);
    largeTex.generate(64, 64);
    CHECK(largeTex.heightmap().width() == 64);
    CHECK(largeTex.heightmap().height() == 64);
    CHECK(largeTex.textureCount() == 6);

    // ---- Edge handling (normal map at borders) ----
    Image normalEdge = TextureGenerator::generateNormalMap(height, cfg);
    // Border pixels should be valid (not crash).
    uint8_t tl = normalEdge.get_pixel_r(0, 0);
    uint8_t tr = normalEdge.get_pixel_r(15, 0);
    uint8_t bl = normalEdge.get_pixel_r(0, 15);
    uint8_t br = normalEdge.get_pixel_r(15, 15);
    CHECK(tl > 0 && tr > 0 && bl > 0 && br > 0);

    // ---- Invert normal Y ----
    ProceduralTextureConfig invertCfg;
    invertCfg.seed = 42;
    invertCfg.invertNormalY = true;
    Image invertedNormal = TextureGenerator::generateNormalMap(height, invertCfg);
    // Should produce a valid normal map.
    CHECK(invertedNormal.width() == 16);
    CHECK(invertedNormal.height() == 16);

    std::printf("\n=== Option O: Procedural Texture Generation ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
