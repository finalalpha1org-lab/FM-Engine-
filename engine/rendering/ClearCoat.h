// ============================================================================
// FM Engine — Clear Coat Material System (Step 28z)
// ----------------------------------------------------------------------------
// Clear coat adds a transparent top layer over a base PBR material,
// modeling the effect of a clear topcoat over a colored base — common
// for cars, armor, painted surfaces, and lacquered wood. The clear
// coat layer has its own roughness, F0, and thickness, and contributes
// a specular reflection layer on top of the base PBR shading.
//
//   * ClearCoatConfig — system configuration: default roughness,
//     F0, thickness, enable fresnel, enable thickness attenuation.
//   * ClearCoatMaterial — per-material clear coat properties:
//     roughness, F0, thickness, tint, enabled.
//   * ClearCoatInput — shading inputs: base color, base roughness,
//     base metallic, view direction, light direction, light color,
//     normal.
//   * ClearCoatLayer — computed clear coat layer result.
//   * ClearCoatResult — full clear coat shading result.
//   * ClearCoatShader — the main shader: computes the clear coat
//     specular, fresnel, and combines with the base PBR color.
//
// Pipeline:
//   1. Compute the clear coat specular using the Smith-GGX clear coat
//      roughness and the light/view directions.
//   2. Compute the clear coat fresnel (Schlick approximation).
//   3. Compute the base PBR color (simplified).
//   4. Combine: the clear coat adds a specular layer on top,
//      attenuating the base color by the fresnel transmission.
//
// Ported from standard clear coat PBR techniques (MIT licensed refs).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// ClearCoatConfig — system configuration
// ============================================================================

struct ClearCoatConfig {
    float defaultRoughness = 0.1f;   // default clear coat roughness
    float defaultF0 = 0.04f;         // default clear coat F0 (dielectric)
    float defaultThickness = 1.0f;   // default clear coat thickness
    Vec3 defaultTint{1.0f, 1.0f, 1.0f};  // default clear coat tint
    bool enableFresnel = true;       // enable clear coat fresnel
    bool enableThicknessAttenuation = true; // attenuate by thickness
    bool enableSpecular = true;      // enable clear coat specular
    bool enabled = true;             // enable clear coat system
};

// ============================================================================
// ClearCoatMaterial — per-material clear coat properties
// ============================================================================

struct ClearCoatMaterial {
    float roughness = 0.1f;          // clear coat roughness [0, 1]
    float f0 = 0.04f;                // clear coat F0 (dielectric)
    float thickness = 1.0f;          // clear coat thickness (mm)
    Vec3 tint{1.0f, 1.0f, 1.0f};    // clear coat tint color
    bool enabled = true;             // enable clear coat for this material
    bool enableFresnel = true;       // enable fresnel for this material
    bool enableSpecular = true;      // enable specular for this material
};

// ============================================================================
// ClearCoatInput — shading inputs
// ============================================================================

struct ClearCoatInput {
    Vec3 baseColor{0.8f, 0.8f, 0.8f};  // base PBR albedo
    float baseRoughness = 0.5f;        // base PBR roughness
    float baseMetallic = 0.0f;         // base PBR metallic
    Vec3 normal{0.0f, 1.0f, 0.0f};     // surface normal
    Vec3 viewDir{0.0f, 1.0f, 0.0f};    // view direction (toward camera)
    Vec3 lightDir{0.0f, 1.0f, 0.0f};   // light direction (toward light)
    Vec3 lightColor{1.0f, 1.0f, 1.0f}; // light color/intensity
    Vec3 ambientColor{0.1f, 0.1f, 0.1f}; // ambient light
};

// ============================================================================
// ClearCoatLayer — computed clear coat layer
// ============================================================================

struct ClearCoatLayer {
    Vec3 specular{0.0f, 0.0f, 0.0f};  // clear coat specular contribution
    float fresnel = 0.04f;            // clear coat fresnel (Schlick)
    float roughness = 0.1f;           // clear coat roughness used
    float f0 = 0.04f;                 // clear coat F0 used
    float thicknessAtten = 1.0f;      // thickness attenuation factor
    bool valid = false;               // layer is valid
};

// ============================================================================
// ClearCoatResult — full clear coat shading result
// ============================================================================

struct ClearCoatResult {
    Vec3 baseColor{0.0f, 0.0f, 0.0f};     // base PBR color
    Vec3 clearCoatColor{0.0f, 0.0f, 0.0f}; // clear coat color
    Vec3 finalColor{0.0f, 0.0f, 0.0f};    // combined final color
    float fresnel = 0.0f;                // clear coat fresnel
    float clearCoatIntensity = 0.0f;     // clear coat intensity
    Vec3 lightDir{0.0f, 0.0f, 0.0f};     // light direction used
    Vec3 viewDir{0.0f, 0.0f, 0.0f};      // view direction used
    bool valid = false;                  // result is valid
};

// ============================================================================
// Helpers: PBR / Smith-GGX
// ============================================================================

inline float saturate(float x) {
    return std::max(0.0f, std::min(1.0f, x));
}

// Schlick fresnel approximation.
inline float fresnelSchlick(float cosTheta, float f0) {
    return f0 + (1.0f - f0) * std::pow(1.0f - cosTheta, 5.0f);
}

// Schlick fresnel with roughness.
inline float fresnelSchlickRoughness(float cosTheta, float f0, float roughness) {
    return f0 + (1.0f - f0) * std::pow(1.0f - cosTheta, 5.0f) *
           (1.0f - roughness * 0.5f);
}

// Smith-GGX distribution.
inline float distributionGGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH2 = NdotH * NdotH;
    float denom = NdotH2 * (a2 - 1.0f) + 1.0f;
    return a2 / (3.14159265f * denom * denom);
}

// Smith-GGX geometry function (Schlick-GGX).
inline float geometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0f;
    float k = (r * r) / 8.0f;
    return NdotV / (NdotV * (1.0f - k) + k);
}

// Smith-GGX geometry function (Smith).
inline float geometrySmith(float NdotV, float NdotL, float roughness) {
    return geometrySchlickGGX(NdotV, roughness) *
           geometrySchlickGGX(NdotL, roughness);
}

// ============================================================================
// ClearCoatShader — the main clear coat shader
// ============================================================================

class ClearCoatShader {
public:
    explicit ClearCoatShader(const ClearCoatConfig& config = {})
        : config_(config) {}

    const ClearCoatConfig& config() const { return config_; }
    void setConfig(const ClearCoatConfig& c) { config_ = c; }

    // Compute the clear coat layer (specular + fresnel).
    ClearCoatLayer computeLayer(const ClearCoatInput& input,
                                const ClearCoatMaterial& material) const {
        ClearCoatLayer layer;

        if (!config_.enabled || !material.enabled) {
            layer.valid = false;
            return layer;
        }

        layer.roughness = material.roughness;
        layer.f0 = material.f0;

        // Compute angles.
        Vec3 N = input.normal.normalized();
        Vec3 V = input.viewDir.normalized();
        Vec3 L = input.lightDir.normalized();

        float NdotV = std::max(0.0f, N.x * V.x + N.y * V.y + N.z * V.z);
        float NdotL = std::max(0.0f, N.x * L.x + N.y * L.y + N.z * L.z);

        Vec3 H = (V + L);
        float hLen = H.length();
        if (hLen < 0.001f) {
            layer.valid = false;
            return layer;
        }
        H = H / hLen;
        float NdotH = std::max(0.0f, N.x * H.x + N.y * H.y + N.z * H.z);
        float VdotH = std::max(0.0f, V.x * H.x + V.y * H.y + V.z * H.z);

        // Fresnel.
        if (material.enableFresnel && config_.enableFresnel) {
            layer.fresnel = fresnelSchlick(NdotV, material.f0);
        } else {
            layer.fresnel = material.f0;
        }

        // Clear coat specular (using Smith-GGX).
        if (material.enableSpecular && config_.enableSpecular) {
            float D = distributionGGX(NdotH, material.roughness);
            float G = geometrySmith(NdotV, NdotL, material.roughness);
            float spec = (D * G * layer.fresnel) /
                         std::max(0.001f, VdotH);

            layer.specular = Vec3(
                spec * input.lightColor.x * material.tint.x,
                spec * input.lightColor.y * material.tint.y,
                spec * input.lightColor.z * material.tint.z);
        }

        // Thickness attenuation.
        if (config_.enableThicknessAttenuation) {
            // Thicker clear coat attenuates the base color more.
            float thickNorm = std::min(material.thickness, 10.0f) / 10.0f;
            layer.thicknessAtten = 1.0f - thickNorm * 0.3f;
        } else {
            layer.thicknessAtten = 1.0f;
        }

        layer.valid = true;
        return layer;
    }

    // Compute the base PBR color (simplified — diffuse + specular).
    static Vec3 computeBaseColor(const ClearCoatInput& input) {
        Vec3 N = input.normal.normalized();
        Vec3 L = input.lightDir.normalized();
        Vec3 V = input.viewDir.normalized();

        float NdotL = std::max(0.0f, N.x * L.x + N.y * L.y + N.z * L.z);
        float NdotV = std::max(0.0f, N.x * V.x + N.y * V.y + N.z * V.z);

        // Diffuse (Lambert).
        Vec3 diffuse = Vec3(
            input.baseColor.x * NdotL,
            input.baseColor.y * NdotL,
            input.baseColor.z * NdotL);

        // Simple specular (Blinn-Phong for the base layer).
        Vec3 H = (V + L);
        float hLen = H.length();
        if (hLen > 0.001f) {
            H = H / hLen;
            float NdotH = std::max(0.0f, N.x * H.x + N.y * H.y + N.z * H.z);
            float spec = std::pow(NdotH, 256.0f / (input.baseRoughness + 0.01f));
            float fresnel = fresnelSchlick(NdotV, 0.04f);
            diffuse.x += spec * fresnel * input.lightColor.x;
            diffuse.y += spec * fresnel * input.lightColor.y;
            diffuse.z += spec * fresnel * input.lightColor.z;
        }

        // Add ambient.
        diffuse.x += input.ambientColor.x * input.baseColor.x;
        diffuse.y += input.ambientColor.y * input.baseColor.y;
        diffuse.z += input.ambientColor.z * input.baseColor.z;

        return diffuse;
    }

    // Compute the full clear coat shading result.
    ClearCoatResult shade(const ClearCoatInput& input,
                          const ClearCoatMaterial& material) const {
        ClearCoatResult result;

        result.lightDir = input.lightDir;
        result.viewDir = input.viewDir;

        if (!config_.enabled || !material.enabled) {
            // No clear coat — just base color.
            result.baseColor = computeBaseColor(input);
            result.finalColor = result.baseColor;
            result.valid = true;
            return result;
        }

        // Compute base PBR color.
        result.baseColor = computeBaseColor(input);

        // Compute clear coat layer.
        ClearCoatLayer layer = computeLayer(input, material);

        if (layer.valid) {
            result.fresnel = layer.fresnel;

            // The clear coat color: specular + tint attenuation.
            result.clearCoatColor = layer.specular;

            // Combine: clear coat adds specular on top, but the fresnel
            // reflects some of the clear coat's own specular back.
            // The base color is attenuated by the clear coat.
            Vec3 attenuated = Vec3(
                result.baseColor.x * layer.thicknessAtten,
                result.baseColor.y * layer.thicknessAtten,
                result.baseColor.z * layer.thicknessAtten);

            // The clear coat reflects a portion of the light (fresnel),
            // and transmits the rest to the base.
            // finalColor = clearCoatSpecular * fresnel + baseColor * (1 - fresnel)
            result.finalColor = Vec3(
                attenuated.x * (1.0f - layer.fresnel) + layer.specular.x * layer.fresnel,
                attenuated.y * (1.0f - layer.fresnel) + layer.specular.y * layer.fresnel,
                attenuated.z * (1.0f - layer.fresnel) + layer.specular.z * layer.fresnel);

            // Also add ambient to the clear coat.
            result.finalColor.x += input.ambientColor.x * layer.fresnel;
            result.finalColor.y += input.ambientColor.y * layer.fresnel;
            result.finalColor.z += input.ambientColor.z * layer.fresnel;

            result.clearCoatIntensity = layer.fresnel;
        } else {
            result.finalColor = result.baseColor;
            result.clearCoatIntensity = 0.0f;
        }

        // Clamp.
        result.finalColor.x = std::max(0.0f, std::min(1.0f, result.finalColor.x));
        result.finalColor.y = std::max(0.0f, std::min(1.0f, result.finalColor.y));
        result.finalColor.z = std::max(0.0f, std::min(1.0f, result.finalColor.z));

        result.valid = true;
        return result;
    }

    // Get the clear coat F0 for a given material (with config default).
    static float getF0(const ClearCoatMaterial& material,
                       const ClearCoatConfig& config) {
        return material.f0 > 0.0f ? material.f0 : config.defaultF0;
    }

    // Get the clear coat roughness for a given material (clamped).
    static float getRoughness(const ClearCoatMaterial& material) {
        return std::max(0.001f, std::min(1.0f, material.roughness));
    }

    // Create a default material from config.
    static ClearCoatMaterial createMaterial(const ClearCoatConfig& config) {
        ClearCoatMaterial mat;
        mat.roughness = config.defaultRoughness;
        mat.f0 = config.defaultF0;
        mat.thickness = config.defaultThickness;
        mat.tint = config.defaultTint;
        mat.enabled = config.enabled;
        mat.enableFresnel = config.enableFresnel;
        mat.enableSpecular = config.enableSpecular;
        return mat;
    }

    // Create a material with custom properties.
    static ClearCoatMaterial createMaterial(float roughness, float f0,
                                             float thickness, const Vec3& tint) {
        ClearCoatMaterial mat;
        mat.roughness = roughness;
        mat.f0 = f0;
        mat.thickness = thickness;
        mat.tint = tint;
        return mat;
    }

private:
    ClearCoatConfig config_;
};

// ============================================================================
// ClearCoatStats — statistics
// ============================================================================

struct ClearCoatStats {
    int shadeCalls = 0;          // number of shade calls
    int enabledMaterials = 0;    // number of enabled materials
    float maxFresnel = 0.0f;     // maximum fresnel observed
    float avgFresnel = 0.0f;     // average fresnel
};

// ============================================================================
// ClearCoatRenderer — manages multiple materials and stats
// ============================================================================

class ClearCoatRenderer {
public:
    explicit ClearCoatRenderer(const ClearCoatConfig& config = {})
        : config_(config), shader_(config) {}

    const ClearCoatConfig& config() const { return config_; }
    void setConfig(const ClearCoatConfig& c) {
        config_ = c;
        shader_.setConfig(c);
    }

    const ClearCoatShader& shader() const { return shader_; }

    // Add a material and get its index.
    int addMaterial(const ClearCoatMaterial& material) {
        materials_.push_back(material);
        updateStats();
        return static_cast<int>(materials_.size()) - 1;
    }

    // Add a material from config defaults.
    int addDefaultMaterial() {
        materials_.push_back(ClearCoatShader::createMaterial(config_));
        updateStats();
        return static_cast<int>(materials_.size()) - 1;
    }

    void removeMaterial(int index) {
        if (index >= 0 && index < static_cast<int>(materials_.size())) {
            materials_.erase(materials_.begin() + index);
            updateStats();
        }
    }

    void clearMaterials() {
        materials_.clear();
        updateStats();
    }

    int materialCount() const { return static_cast<int>(materials_.size()); }
    ClearCoatMaterial& material(int index) { return materials_[index]; }
    const ClearCoatMaterial& material(int index) const { return materials_[index]; }

    // Shade with a material by index.
    ClearCoatResult shade(int materialIndex, const ClearCoatInput& input) {
        ClearCoatResult result;
        if (materialIndex < 0 || materialIndex >= materialCount()) {
            // No valid material — compute base only.
            result.baseColor = ClearCoatShader::computeBaseColor(input);
            result.finalColor = result.baseColor;
            result.valid = true;
            return result;
        }

        result = shader_.shade(input, materials_[materialIndex]);
        stats_.shadeCalls++;

        // Track fresnel.
        if (result.fresnel > stats_.maxFresnel)
            stats_.maxFresnel = result.fresnel;

        return result;
    }

    // Shade with a specific material (not from the list).
    ClearCoatResult shadeWith(const ClearCoatMaterial& material,
                               const ClearCoatInput& input) {
        ClearCoatResult result = shader_.shade(input, material);
        stats_.shadeCalls++;
        return result;
    }

    // Get stats.
    const ClearCoatStats& stats() const { return stats_; }

    // Reset stats.
    void resetStats() {
        stats_.shadeCalls = 0;
        stats_.enabledMaterials = 0;
        stats_.maxFresnel = 0.0f;
        stats_.avgFresnel = 0.0f;
        updateStats();
    }

private:
    void updateStats() {
        stats_.enabledMaterials = 0;
        for (const auto& m : materials_) {
            if (m.enabled) stats_.enabledMaterials++;
        }
    }

    ClearCoatConfig config_;
    ClearCoatShader shader_;
    std::vector<ClearCoatMaterial> materials_;
    ClearCoatStats stats_;
};

} // namespace fm
