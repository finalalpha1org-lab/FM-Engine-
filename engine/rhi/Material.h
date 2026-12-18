#pragma once
#include "../core/Math.h"

namespace fm {

// PBR (Physically Based Rendering) material parameters.
// Uses the metallic/roughness workflow (Cook-Torrance BRDF):
//   - Albedo:    base surface color (RGB), in [0, 1]
//   - Metallic:  0 = dielectric (plastic, wood, etc.), 1 = metal
//   - Roughness: 0 = perfectly smooth, 1 = completely rough
//   - Normal:    surface normal map (loaded separately as a texture)
//   - AO:        ambient occlusion factor in [0, 1]
struct PBRMaterial {
    Vec4 albedo{1.0f, 1.0f, 1.0f, 1.0f};
    float metallic = 0.0f;
    float roughness = 0.5f;
    float normalScale = 1.0f;
    float ao = 1.0f;

    PBRMaterial() = default;
    explicit PBRMaterial(Vec4 color) : albedo(color) {}
    PBRMaterial(Vec4 color, float metal, float rough)
        : albedo(color), metallic(metal), roughness(rough) {}
};

// A render material: the visual parameters of a surface.
// Extended with PBR (Physically Based Rendering) support — the
// metallic/roughness workflow for realistic surface lighting.
struct Material {
    // Base (albedo) color, RGBA in [0, 1].
    Vec4 baseColor{1.0f, 1.0f, 1.0f, 1.0f};

    // PBR parameters (used when the pipeline uses the PBR shader).
    float metallic = 0.0f;
    float roughness = 0.5f;
    float normalScale = 1.0f;
    float ao = 1.0f;

    // Whether this material uses PBR lighting (vs. basic unlit).
    bool isPBR = false;

    Material() = default;
    explicit Material(Vec4 color) : baseColor(color) {}

    // Constructs a PBR material with the given parameters.
    static Material pbr(Vec4 albedo, float metallic, float roughness) {
        Material m;
        m.baseColor = albedo;
        m.metallic = metallic;
        m.roughness = roughness;
        m.isPBR = true;
        return m;
    }

    // Returns a PBRMaterial with the same parameters.
    PBRMaterial toPBR() const {
        PBRMaterial p;
        p.albedo = baseColor;
        p.metallic = metallic;
        p.roughness = roughness;
        p.normalScale = normalScale;
        p.ao = ao;
        return p;
    }
};

// G-buffer layout for deferred rendering.
// The geometry pass writes these per-pixel values into the G-buffer.
// The lighting pass reads them to compute final colors.
struct GBufferLayout {
    // Number of color attachments (albedo, normal, metallic/roughness/ao).
    static constexpr int kAttachmentCount = 3;

    // Attachment 0: Albedo (RGBA) — base surface color + alpha.
    static constexpr int kAlbedoSlot = 0;

    // Attachment 1: Normal (RGB) — world-space surface normal,
    // encoded as [0,1] for storage (decoded to [-1,1] in lighting).
    static constexpr int kNormalSlot = 1;

    // Attachment 2: Material (RGBA) — R=metallic, G=roughness,
    // B=normalScale, A=ambient occlusion.
    static constexpr int kMaterialSlot = 2;
};

} // namespace fm
