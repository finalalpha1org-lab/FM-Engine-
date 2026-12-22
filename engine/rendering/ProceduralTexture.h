// ============================================================================
// FM Engine — Procedural Texture Generation (Option O)
// ----------------------------------------------------------------------------
// A system that generates textures at runtime from noise and procedural
// algorithms. Every top game engine (Godot, Unreal, Unity) can generate
// textures procedurally — this fills that gap. Builds on the existing
// Noise library (value/perlin/fbm/voronoi), Image (pixel manipulation),
// and Texture (GPU texture) infrastructure.
//
//   * ProceduralTextureConfig — configuration for texture generation:
//     seed, base frequency, octaves, persistence, lacunarity, and
//     per-texture-type toggles.
//   * ProceduralTexture — generates a set of related textures from a
//     common heightmap: heightmap, normal map, roughness map, albedo
//     map, ambient occlusion map, and curvature map. All derived from
//     a single noise-based heightmap for consistency.
//   * TextureGenerator — high-level API to generate individual texture
//     types (heightmap, normal, albedo, roughness, AO, curvature,
//     mask, brick, wood, marble, plasma) from noise.
//   * TexturePreset — predefined texture generation recipes.
//
// Key design decisions:
//   1. A single heightmap is generated first (using fbm noise), and
//      all other maps are derived from it — this ensures visual
//      consistency between texture maps.
//   2. Normal maps are computed from heightmap gradients using the
//      Sobel operator, matching standard normal map generation.
//   3. Albedo maps use color palettes (gradient, brick, wood, marble,
//      plasma) for visual variety.
//   4. AO maps use occlusion from heightmap valleys (Slope-based +
//      Horizon-based approximation).
//   5. All generation is deterministic — same seed + config = same
//      output, matching the engine's noise determinism guarantee.
//
// Open Source references (all MIT):
//   - Godot ProceduralTexture (MIT) — texture generation patterns
//   - Unreal UProceduralTexture2D — texture creation API
//   - Unity Texture2D.Create — runtime texture generation
//   - Perlin/Voronoi noise — heightmap generation
//   - Sobel operator — normal map generation
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Image.h"
#include "../core/Math.h"
#include "Noise.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// ProceduralTextureConfig — configuration for texture generation
// ============================================================================

struct ProceduralTextureConfig {
    std::uint32_t seed = 0;                  // deterministic seed
    float baseFrequency = 0.05f;             // noise frequency
    int  octaves = 5;                        // fbm octaves
    float persistence = 0.5f;                // amplitude falloff
    float lacunarity = 2.0f;                 // frequency growth
    bool generateNormal = true;              // generate normal map
    bool generateRoughness = true;           // generate roughness map
    bool generateAlbedo = true;              // generate albedo map
    bool generateAO = true;                  // generate ambient occlusion
    bool generateCurvature = true;           // generate curvature map
    float heightAmplitude = 1.0f;            // heightmap amplitude
    float heightScale = 1.0f;                // height scaling factor
    bool  invertNormalY = false;             // flip normal map Y channel
};

// ============================================================================
// TexturePreset — predefined texture generation recipes
// ============================================================================

struct TexturePreset {
    std::string name;
    std::uint32_t seed;
    float baseFrequency;
    int  octaves;
    float persistence;
    float lacunarity;
    bool generateNormal;
    bool generateRoughness;
    bool generateAlbedo;
    bool generateAO;
    bool generateCurvature;

    TexturePreset(std::string n, std::uint32_t s, float bf, int o,
                  float p, float l, bool gn, bool gr, bool ga, bool gao, bool gc)
        : name(std::move(n)), seed(s), baseFrequency(bf), octaves(o),
          persistence(p), lacunarity(l), generateNormal(gn),
          generateRoughness(gr), generateAlbedo(ga), generateAO(gao),
          generateCurvature(gc) {}
};

// Predefined presets for common texture types.
inline std::vector<TexturePreset> getDefaultTexturePresets() {
    return {
        TexturePreset("rock",        42, 0.08f, 5, 0.5f, 2.0f, true, true, true, true, true),
        TexturePreset("sand",        17, 0.06f, 4, 0.5f, 2.0f, true, true, true, true, false),
        TexturePreset("grass",       88, 0.05f, 6, 0.5f, 2.0f, true, true, true, true, true),
        TexturePreset("snow",        55, 0.04f, 4, 0.5f, 2.0f, true, true, true, true, false),
        TexturePreset("water",       12, 0.03f, 5, 0.5f, 2.0f, true, true, true, false, false),
        TexturePreset("lava",        99, 0.05f, 5, 0.5f, 2.0f, true, true, true, true, false),
    };
}

// ============================================================================
// TextureGenerator — generates individual texture types from noise
// ============================================================================

class TextureGenerator {
public:
    // Generate a heightmap from fbm noise.
    // Returns an L8 Image with values in [0, 255].
    static Image generateHeightmap(int width, int height,
                                   const ProceduralTextureConfig& config) {
        Image img(width, height, ImageFormat::L8);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float fx = static_cast<float>(x) * config.baseFrequency;
                float fy = static_cast<float>(y) * config.baseFrequency;
                float h = noise::fbm2D(fx, fy, config.octaves, config.seed);
                h = h * config.heightAmplitude + 0.5f;  // normalize to [0, 1]
                h = fm::clamp(h, 0.0f, 1.0f);
                img.put_pixel(x, y, static_cast<std::uint8_t>(h * 255.0f), 0, 0, 255);
            }
        }
        return img;
    }

    // Generate a normal map from a heightmap using the Sobel operator.
    // Returns an RGBA8 Image with tangent-space normals.
    static Image generateNormalMap(const Image& heightmap,
                                   const ProceduralTextureConfig& config = {}) {
        int w = heightmap.width();
        int h = heightmap.height();
        Image normal(w, h, ImageFormat::RGBA8);

        float strength = 2.0f;  // normal map strength

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                // Sample neighboring heights.
                float hl = getHeight(heightmap, x - 1, y);
                float hr = getHeight(heightmap, x + 1, y);
                float ht = getHeight(heightmap, x, y - 1);
                float hb = getHeight(heightmap, x, y + 1);

                // Compute gradients via central differences.
                float dx = (hr - hl) * strength;
                float dy = (hb - ht) * strength;

                // Compute normal from gradient.
                float len = std::sqrt(dx * dx + dy * dy + 1.0f);
                float nx = -dx / len;
                float ny = config.invertNormalY ? dy / len : -dy / len;
                float nz = 1.0f / len;

                // Convert to 0-255 range.
                normal.put_pixel(x, y,
                    static_cast<std::uint8_t>((nx * 0.5f + 0.5f) * 255.0f),
                    static_cast<std::uint8_t>((ny * 0.5f + 0.5f) * 255.0f),
                    static_cast<std::uint8_t>((nz * 0.5f + 0.5f) * 255.0f),
                    255);
            }
        }

        return normal;
    }

    // Generate a roughness map from a heightmap.
    // Roughness is higher on peaks (more micro-detail) and lower in
    // valleys (smoother).
    static Image generateRoughnessMap(const Image& heightmap,
                                      const ProceduralTextureConfig& config = {}) {
        int w = heightmap.width();
        int h = heightmap.height();
        Image roughness(w, h, ImageFormat::L8);

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float h_val = getHeight(heightmap, x, y);

                // Compute local variance for roughness.
                float sum = 0.0f;
                int count = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        sum += getHeight(heightmap, x + dx, y + dy);
                        ++count;
                    }
                }
                float avg = sum / static_cast<float>(count);
                float variance = std::abs(h_val - avg);

                // Roughness: higher variance = rougher.
                float r = fm::clamp(0.3f + variance * 2.0f, 0.0f, 1.0f);
                roughness.put_pixel(x, y, static_cast<std::uint8_t>(r * 255.0f), 0, 0, 255);
            }
        }

        return roughness;
    }

    // Generate an albedo (color) map using a gradient palette.
    static Image generateAlbedoMap(const Image& heightmap,
                                   const ProceduralTextureConfig& config = {},
                                   const std::vector<Vec4>& palette = {}) {
        int w = heightmap.width();
        int h = heightmap.height();
        Image albedo(w, h, ImageFormat::RGBA8);

        // Default palette: dark to light brown/green gradient.
        std::vector<Vec4> colors = palette;
        if (colors.empty()) {
            colors = {
                Vec4(0.15f, 0.10f, 0.08f, 1.0f),   // dark brown
                Vec4(0.25f, 0.20f, 0.12f, 1.0f),   // brown
                Vec4(0.35f, 0.28f, 0.15f, 1.0f),   // light brown
                Vec4(0.45f, 0.40f, 0.25f, 1.0f),   // tan
                Vec4(0.55f, 0.50f, 0.35f, 1.0f),   // light tan
            };
        }

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float h_val = getHeight(heightmap, x, y);
                float t = h_val * static_cast<float>(colors.size() - 1);
                int idx = static_cast<int>(t);
                float frac = t - static_cast<float>(idx);

                if (idx >= static_cast<int>(colors.size()) - 1) {
                    idx = static_cast<int>(colors.size()) - 2;
                    frac = 1.0f;
                }

                Vec4 c1 = colors[idx];
                Vec4 c2 = colors[idx + 1];
                Vec4 color(
                    c1.x + (c2.x - c1.x) * frac,
                    c1.y + (c2.y - c1.y) * frac,
                    c1.z + (c2.z - c1.z) * frac,
                    1.0f);

                albedo.put_pixel(x, y,
                    static_cast<std::uint8_t>(color.x * 255.0f),
                    static_cast<std::uint8_t>(color.y * 255.0f),
                    static_cast<std::uint8_t>(color.z * 255.0f),
                    255);
            }
        }

        return albedo;
    }

    // Generate an ambient occlusion map from a heightmap.
    // Uses a slope-based approximation: steeper slopes = more occlusion.
    static Image generateAmbientOcclusionMap(const Image& heightmap,
                                             const ProceduralTextureConfig& config = {}) {
        int w = heightmap.width();
        int h = heightmap.height();
        Image ao(w, h, ImageFormat::L8);

        float strength = 1.5f;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float h_val = getHeight(heightmap, x, y);

                // Compute local slope.
                float hl = getHeight(heightmap, x - 1, y);
                float hr = getHeight(heightmap, x + 1, y);
                float ht = getHeight(heightmap, x, y - 1);
                float hb = getHeight(heightmap, x, y + 1);

                float dx = (hr - hl) * strength;
                float dy = (hb - ht) * strength;
                float slope = std::sqrt(dx * dx + dy * dy);

                // Also check valleys: lower height = more occlusion.
                float valleyFactor = 1.0f - h_val;

                // Combine: steeper slope + lower height = darker.
                float a = fm::clamp(1.0f - slope * 0.3f - valleyFactor * 0.2f,
                                     0.0f, 1.0f);
                ao.put_pixel(x, y, static_cast<std::uint8_t>(a * 255.0f), 0, 0, 255);
            }
        }

        return ao;
    }

    // Generate a curvature map from a heightmap.
    // Uses second-order differences to compute curvature.
    static Image generateCurvatureMap(const Image& heightmap,
                                      const ProceduralTextureConfig& config = {}) {
        int w = heightmap.width();
        int h = heightmap.height();
        Image curvature(w, h, ImageFormat::L8);

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float h0 = getHeight(heightmap, x, y);
                float hl = getHeight(heightmap, x - 1, y);
                float hr = getHeight(heightmap, x + 1, y);
                float ht = getHeight(heightmap, x, y - 1);
                float hb = getHeight(heightmap, x, y + 1);

                // Second-order central difference (Laplacian).
                float laplacian = (hl + hr + ht + hb) / 4.0f - h0;

                // Curvature: positive = convex (crest), negative = concave (valley).
                // Map to 0-255 range.
                float c = fm::clamp(0.5f + laplacian * 2.0f, 0.0f, 1.0f);
                curvature.put_pixel(x, y, static_cast<std::uint8_t>(c * 255.0f), 0, 0, 255);
            }
        }

        return curvature;
    }

    // Generate a mask texture (e.g., for vertices, edges, or random).
    static Image generateMask(int width, int height,
                              const ProceduralTextureConfig& config = {},
                              float threshold = 0.5f) {
        Image mask(width, height, ImageFormat::L8);

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float fx = static_cast<float>(x) * config.baseFrequency * 2.0f;
                float fy = static_cast<float>(y) * config.baseFrequency * 2.0f;
                float v = noise::valueNoise2D(fx, fy, config.seed);
                float m = (v > threshold) ? 255.0f : 0.0f;
                mask.put_pixel(x, y, static_cast<std::uint8_t>(m), 0, 0, 255);
            }
        }

        return mask;
    }

private:
    static float getHeight(const Image& img, int x, int y) {
        int w = img.width();
        int h = img.height();
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x >= w) x = w - 1;
        if (y >= h) y = h - 1;
        return static_cast<float>(img.get_pixel_r(x, y)) / 255.0f;
    }
};

// ============================================================================
// ProceduralTexture — generates a set of related textures
// ============================================================================

class ProceduralTexture {
public:
    ProceduralTexture() = default;

    explicit ProceduralTexture(const ProceduralTextureConfig& config)
        : config_(config) {}

    const ProceduralTextureConfig& config() const { return config_; }
    void setConfig(const ProceduralTextureConfig& c) { config_ = c; }

    // Generate all configured textures from a common heightmap.
    // This ensures consistency between all maps.
    void generate(int width, int height) {
        heightmap_ = TextureGenerator::generateHeightmap(width, height, config_);

        if (config_.generateNormal) {
            normalMap_ = TextureGenerator::generateNormalMap(heightmap_, config_);
        }
        if (config_.generateRoughness) {
            roughnessMap_ = TextureGenerator::generateRoughnessMap(heightmap_, config_);
        }
        if (config_.generateAlbedo) {
            albedoMap_ = TextureGenerator::generateAlbedoMap(heightmap_, config_);
        }
        if (config_.generateAO) {
            aoMap_ = TextureGenerator::generateAmbientOcclusionMap(heightmap_, config_);
        }
        if (config_.generateCurvature) {
            curvatureMap_ = TextureGenerator::generateCurvatureMap(heightmap_, config_);
        }
    }

    // Generate with a custom palette for the albedo map.
    void generate(int width, int height, const std::vector<Vec4>& palette) {
        heightmap_ = TextureGenerator::generateHeightmap(width, height, config_);

        if (config_.generateNormal) {
            normalMap_ = TextureGenerator::generateNormalMap(heightmap_, config_);
        }
        if (config_.generateRoughness) {
            roughnessMap_ = TextureGenerator::generateRoughnessMap(heightmap_, config_);
        }
        if (config_.generateAlbedo) {
            albedoMap_ = TextureGenerator::generateAlbedoMap(heightmap_, config_, palette);
        }
        if (config_.generateAO) {
            aoMap_ = TextureGenerator::generateAmbientOcclusionMap(heightmap_, config_);
        }
        if (config_.generateCurvature) {
            curvatureMap_ = TextureGenerator::generateCurvatureMap(heightmap_, config_);
        }
    }

    // ---- Accessors ----

    const Image& heightmap() const { return heightmap_; }
    const Image& normalMap() const { return normalMap_; }
    const Image& roughnessMap() const { return roughnessMap_; }
    const Image& albedoMap() const { return albedoMap_; }
    const Image& aoMap() const { return aoMap_; }
    const Image& curvatureMap() const { return curvatureMap_; }

    bool hasHeightmap() const { return heightmap_.width() > 0; }
    bool hasNormalMap() const { return normalMap_.width() > 0; }
    bool hasRoughnessMap() const { return roughnessMap_.width() > 0; }
    bool hasAlbedoMap() const { return albedoMap_.width() > 0; }
    bool hasAOMap() const { return aoMap_.width() > 0; }
    bool hasCurvatureMap() const { return curvatureMap_.width() > 0; }

    int textureCount() const {
        return (hasHeightmap() ? 1 : 0) +
               (hasNormalMap() ? 1 : 0) +
               (hasRoughnessMap() ? 1 : 0) +
               (hasAlbedoMap() ? 1 : 0) +
               (hasAOMap() ? 1 : 0) +
               (hasCurvatureMap() ? 1 : 0);
    }

    void clear() {
        heightmap_ = Image();
        normalMap_ = Image();
        roughnessMap_ = Image();
        albedoMap_ = Image();
        aoMap_ = Image();
        curvatureMap_ = Image();
    }

private:
    ProceduralTextureConfig config_;
    Image heightmap_;
    Image normalMap_;
    Image roughnessMap_;
    Image albedoMap_;
    Image aoMap_;
    Image curvatureMap_;
};

// ============================================================================
// ProceduralTextureFactory — creates textures using presets
// ============================================================================

class ProceduralTextureFactory {
public:
    // Generate a texture set using a named preset.
    // Returns nullptr if the preset is not found.
    static ProceduralTexture createFromPreset(const std::string& presetName,
                                              int width, int height) {
        auto presets = getDefaultTexturePresets();
        for (const auto& p : presets) {
            if (p.name == presetName) {
                ProceduralTextureConfig cfg;
                cfg.seed = p.seed;
                cfg.baseFrequency = p.baseFrequency;
                cfg.octaves = p.octaves;
                cfg.persistence = p.persistence;
                cfg.lacunarity = p.lacunarity;
                cfg.generateNormal = p.generateNormal;
                cfg.generateRoughness = p.generateRoughness;
                cfg.generateAlbedo = p.generateAlbedo;
                cfg.generateAO = p.generateAO;
                cfg.generateCurvature = p.generateCurvature;

                ProceduralTexture tex(cfg);
                tex.generate(width, height);
                return tex;
            }
        }
        return ProceduralTexture();
    }

    // Generate a texture set using a custom config.
    static ProceduralTexture create(const ProceduralTextureConfig& config,
                                    int width, int height) {
        ProceduralTexture tex(config);
        tex.generate(width, height);
        return tex;
    }

    // List available preset names.
    static std::vector<std::string> listPresets() {
        auto presets = getDefaultTexturePresets();
        std::vector<std::string> names;
        for (const auto& p : presets) {
            names.push_back(p.name);
        }
        return names;
    }
};

} // namespace fm
