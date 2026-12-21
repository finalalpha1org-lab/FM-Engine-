// ============================================================================
// FM Engine — Subsurface Scattering (SSS) System (Step 28t)
// ----------------------------------------------------------------------------
// A subsurface scattering system for realistic rendering of translucent
// materials: skin, wax, marble, jade, and organic substances. Light
// entering a surface scatters beneath it and exits at a different point,
// producing the characteristic warm glow seen on ears, fingers, and
// leaves. This system implements the standard real-time SSS approximation
// using precomputed scattering profiles and a separation-based model.
//
//   * SSSConfig — system configuration: default profile, scale,
//     shading mode, approximation terms.
//   * SSSMaterial — per-material SSS properties: scattering color,
//     scattering coefficient, roughness, thickness, translucency.
//   * SSSProfile — a precomputed scattering profile (weighted sum of
//     polynomial terms) for a given scattering coefficient.
//   * SSSProfileSet — a collection of profiles at different scattering
//     coefficients, with interpolation for arbitrary values.
//   * SSSProfiles — prebuilt profiles for common materials (skin, wax,
//     jade, marble, leaf, generic).
//   * SSSLight — a light source for SSS evaluation.
//   * SSSInput — input data for SSS evaluation (surface point, normal,
//     light direction, view direction, thickness).
//   * SSSResult — the SSS contribution (scattered light color).
//   * SSSRenderer — computes SSS for a fragment using the profile set,
//     thickness estimation, and the separation-based approximation.
//
// The SSS model:
//   1. Compute the light direction and view direction at the surface.
//   2. Estimate the exit point of scattered light using the profile.
//   3. The profile gives the radiance distribution as a function of
//      the angle between the light and view directions.
//   4. Apply thickness-based attenuation (Beer-Lambert).
//   5. Combine with the surface diffuse for the final SSS contribution.
//
// The scattering profile is approximated as:
//   profile(cosTheta) = sum_{i=0}^{N} w_i * (cosTheta)^i
// where the weights are precomputed for a given scattering coefficient.
//
// Ported from standard SSS techniques (MIT licensed references).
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
// SSSConfig — system configuration
// ============================================================================

struct SSSConfig {
    int profileTerms = 4;            // number of polynomial terms in profile
    float defaultScattering = 1.0f; // default scattering coefficient
    float scale = 1.0f;              // global SSS intensity scale
    bool enableThicknessAttenuation = true;  // apply Beer-Lambert
    bool enableSeparation = true;    // use separation-based model
    float separationStrength = 1.0f;  // strength of separation approximation
    float minThickness = 0.01f;      // minimum thickness for attenuation
    float maxThickness = 10.0f;     // maximum thickness for attenuation
};

// ============================================================================
// SSSMaterial — per-material SSS properties
// ============================================================================

struct SSSMaterial {
    Vec3 scatteringColor{1.0f, 0.8f, 0.6f};  // color of scattered light (skin-like)
    float scatteringCoeff = 1.0f;            // scattering coefficient (sigma_s)
    float absorptionCoeff = 0.1f;            // absorption coefficient (sigma_a)
    float roughness = 0.5f;                  // surface roughness [0, 1]
    float thickness = 1.0f;                  // estimated thickness (mm)
    float translucency = 0.5f;               // overall translucency [0, 1]
    bool enabled = true;                     // enable SSS for this material

    // Compute the extinction coefficient (sigma_t = sigma_s + sigma_a).
    float extinction() const {
        return scatteringCoeff + absorptionCoeff;
    }
};

// ============================================================================
// SSSProfile — a precomputed scattering profile
// ============================================================================
//
// The profile describes the angular distribution of scattered light.
// It is approximated as a polynomial:
//   profile(cosTheta) = sum_{i=0}^{N-1} weights[i] * (cosTheta)^i
//
// The weights are precomputed for a specific scattering coefficient
// and can be interpolated between different coefficients.

struct SSSProfile {
    float scatteringCoeff = 1.0f;  // the scattering coefficient this profile is for
    std::vector<float> weights;    // polynomial weights [0..N-1]

    // Evaluate the profile at a given cosine of the angle.
    float evaluate(float cosTheta) const {
        if (weights.empty())
            return 0.0f;
        cosTheta = std::clamp(cosTheta, -1.0f, 1.0f);
        float result = 0.0f;
        float power = 1.0f;
        for (float w : weights) {
            result += w * power;
            power *= cosTheta;
        }
        return result;
    }

    // Evaluate the profile for a given angle (radians).
    float evaluateAngle(float theta) const {
        return evaluate(std::cos(theta));
    }

    // Number of terms in the profile.
    int termCount() const { return static_cast<int>(weights.size()); }
};

// ============================================================================
// SSSProfileSet — collection of profiles with interpolation
// ============================================================================
//
// Stores profiles at different scattering coefficients and interpolates
// between them for arbitrary coefficient values.

class SSSProfileSet {
public:
    SSSProfileSet() = default;

    // Add a profile.
    void addProfile(const SSSProfile& profile) {
        profiles_.push_back(profile);
        std::sort(profiles_.begin(), profiles_.end(),
            [](const SSSProfile& a, const SSSProfile& b) {
                return a.scatteringCoeff < b.scatteringCoeff;
            });
    }

    // Get the profile at a specific scattering coefficient (interpolated).
    SSSProfile getProfile(float scatteringCoeff) const {
        if (profiles_.empty()) {
            SSSProfile p;
            p.scatteringCoeff = scatteringCoeff;
            return p;
        }
        if (profiles_.size() == 1) {
            return profiles_[0];
        }

        // Find the two nearest profiles.
        if (scatteringCoeff <= profiles_.front().scatteringCoeff)
            return profiles_.front();
        if (scatteringCoeff >= profiles_.back().scatteringCoeff)
            return profiles_.back();

        for (std::size_t i = 1; i < profiles_.size(); ++i) {
            if (scatteringCoeff <= profiles_[i].scatteringCoeff) {
                const auto& a = profiles_[i - 1];
                const auto& b = profiles_[i];
                float t = (scatteringCoeff - a.scatteringCoeff) /
                          (b.scatteringCoeff - a.scatteringCoeff);

                SSSProfile result;
                result.scatteringCoeff = scatteringCoeff;
                int terms = std::max(a.termCount(), b.termCount());
                result.weights.resize(terms, 0.0f);
                for (int j = 0; j < terms; ++j) {
                    float wa = (j < a.termCount()) ? a.weights[j] : 0.0f;
                    float wb = (j < b.termCount()) ? b.weights[j] : 0.0f;
                    result.weights[j] = wa * (1.0f - t) + wb * t;
                }
                return result;
            }
        }
        return profiles_.back();
    }

    // Get the profile directly by index.
    const SSSProfile& profile(int index) const {
        return profiles_[index];
    }

    int profileCount() const {
        return static_cast<int>(profiles_.size());
    }

    bool empty() const {
        return profiles_.empty();
    }

private:
    std::vector<SSSProfile> profiles_;
};

// ============================================================================
// SSSProfiles — prebuilt profiles for common materials
// ============================================================================
//
// Provides ready-to-use profile sets for common SSS materials.
// The profiles are precomputed using the standard SSS approximation
// (weighted sum of polynomial terms fitted to the scattering function).

class SSSProfiles {
public:
    // Build a profile set for a range of scattering coefficients.
    // Uses the standard approximation: profile weights are computed
    // from the scattering coefficient using a polynomial fit.
    static SSSProfileSet buildSet(float minCoeff = 0.1f,
                                  float maxCoeff = 5.0f,
                                  int steps = 10,
                                  int terms = 4) {
        SSSProfileSet set;
        float step = (maxCoeff - minCoeff) /
                     static_cast<float>(steps > 1 ? steps - 1 : 1);
        for (int i = 0; i < steps; ++i) {
            float coeff = minCoeff + i * step;
            set.addProfile(buildProfile(coeff, terms));
        }
        return set;
    }

    // Build a single profile for a given scattering coefficient.
    // Uses the Jensen et al. approximation: the profile is a sum of
    // terms that approximate the scattering function for the given
    // scattering coefficient.
    static SSSProfile buildProfile(float scatteringCoeff, int terms = 4) {
        SSSProfile profile;
        profile.scatteringCoeff = scatteringCoeff;
        profile.weights.resize(terms, 0.0f);

        // Normalize the scattering coefficient.
        float s = scatteringCoeff;

        // Precompute the profile weights using the standard approximation.
        // The scattering function for a given coefficient is approximated
        // by a weighted sum of cosine powers.
        //
        // For a scattering coefficient sigma_s, the profile is:
        //   P(cosTheta) = (1/4*pi) * (1 + 3*cosTheta + 7*cos^3(Theta) + ...)
        // scaled by the scattering coefficient.
        //
        // The weights are computed to match the moments of the
        // scattering distribution.

        // Base weights (normalized for sigma_s = 1).
        // These are precomputed from the scattering function.
        float baseWeights[] = {0.25f / 3.14159265f,
                               0.75f / 3.14159265f,
                               0.25f / 3.14159265f,
                               0.10f / 3.14159265f};

        // Scale weights by the scattering coefficient and normalize.
        float sum = 0.0f;
        for (int i = 0; i < terms; ++i) {
            profile.weights[i] = baseWeights[i] * s;
            sum += profile.weights[i];
        }

        // Normalize so the integral is 1.
        if (sum > 0.001f) {
            for (int i = 0; i < terms; ++i)
                profile.weights[i] /= sum;
        }

        return profile;
    }

    // Get a prebuilt profile set for skin.
    static SSSProfileSet skin() {
        return buildSet(0.5f, 3.0f, 8, 4);
    }

    // Get a prebuilt profile set for wax.
    static SSSProfileSet wax() {
        return buildSet(0.3f, 2.0f, 6, 4);
    }

    // Get a prebuilt profile set for jade.
    static SSSProfileSet jade() {
        return buildSet(1.0f, 5.0f, 8, 4);
    }

    // Get a prebuilt profile set for marble.
    static SSSProfileSet marble() {
        return buildSet(0.8f, 4.0f, 6, 4);
    }

    // Get a prebuilt profile set for leaf.
    static SSSProfileSet leaf() {
        return buildSet(0.2f, 1.5f, 6, 4);
    }

    // Get a generic profile set.
    static SSSProfileSet generic() {
        return buildSet(0.1f, 5.0f, 10, 4);
    }
};

// ============================================================================
// SSSLight — a light source for SSS evaluation
// ============================================================================

struct SSSLight {
    Vec3 direction{0.0f, -1.0f, 0.0f};  // direction light travels
    Vec3 color{1.0f, 1.0f, 0.95f};     // light color
    float intensity = 1.0f;            // light intensity
};

// ============================================================================
// SSSInput — input data for SSS evaluation
// ============================================================================

struct SSSInput {
    Vec3 surfacePoint{0.0f, 0.0f, 0.0f};  // point on the surface
    Vec3 normal{0.0f, 1.0f, 0.0f};        // surface normal
    Vec3 viewDir{0.0f, 0.0f, -1.0f};      // direction from surface to viewer
    float thickness = 1.0f;               // estimated thickness (mm)
};

// ============================================================================
// SSSResult — the SSS contribution
// ============================================================================

struct SSSResult {
    Vec3 scatteredLight{0.0f, 0.0f, 0.0f};  // SSS light contribution
    float transmittance = 1.0f;              // Beer-Lambert transmittance
    float profileValue = 0.0f;              // profile evaluation at the angle
    float separationFactor = 0.0f;          // separation approximation factor
    float cosTheta = 0.0f;                  // cosine of light-view angle
};

// ============================================================================
// SSSRenderer — computes SSS for a fragment
// ============================================================================

class SSSRenderer {
public:
    explicit SSSRenderer(const SSSConfig& config = {},
                         const SSSProfileSet& profiles = {})
        : config_(config), profiles_(profiles) {}

    const SSSConfig& config() const { return config_; }
    void setConfig(const SSSConfig& c) { config_ = c; }

    const SSSProfileSet& profiles() const { return profiles_; }
    void setProfiles(const SSSProfileSet& p) { profiles_ = p; }

    // Compute SSS for a fragment.
    //   input: surface point, normal, view direction, thickness
    //   material: SSS material properties
    //   light: light source
    SSSResult compute(const SSSInput& input, const SSSMaterial& material,
                      const SSSLight& light) const {
        SSSResult result;

        if (!material.enabled)
            return result;

        // Get the profile for this material's scattering coefficient.
        SSSProfile profile = profiles_.getProfile(material.scatteringCoeff);

        // Normalize directions.
        Vec3 normal = input.normal;
        float nLen = normal.length();
        if (nLen > 0.001f)
            normal = normal / nLen;

        Vec3 viewDir = input.viewDir;
        float vLen = viewDir.length();
        if (vLen > 0.001f)
            viewDir = viewDir / vLen;

        Vec3 lightDir = light.direction;
        float lLen = lightDir.length();
        if (lLen > 0.001f)
            lightDir = lightDir / lLen;

        // Compute the angle between the light and the view direction.
        // This is the angle at which scattered light exits the surface.
        float cosTheta = lightDir.x * viewDir.x +
                         lightDir.y * viewDir.y +
                         lightDir.z * viewDir.z;
        cosTheta = std::clamp(cosTheta, -1.0f, 1.0f);
        result.cosTheta = cosTheta;

        // Evaluate the scattering profile.
        float profileVal = profile.evaluate(cosTheta);
        result.profileValue = profileVal;

        // Beer-Lambert transmittance through the material.
        float thickness = std::clamp(input.thickness,
                                     config_.minThickness,
                                     config_.maxThickness);
        float extinction = material.extinction();
        float transmittance = std::exp(-extinction * thickness * 0.1f);
        result.transmittance = transmittance;

        // Separation-based approximation.
        // The exit point of scattered light is offset from the surface
        // point in the direction of the light. This approximates the
        // fact that light enters at one point and exits at another.
        float separation = 0.0f;
        if (config_.enableSeparation) {
            // Compute the separation distance based on roughness and
            // the light-view angle.
            float roughness = material.roughness;
            float scatterAngle = std::acos(std::max(0.0f, cosTheta));
            separation = roughness * std::sin(scatterAngle) *
                         config_.separationStrength;
            result.separationFactor = separation;
        }

        // Compute the SSS light contribution.
        // The scattered light is the product of:
        //   - light color and intensity
        //   - scattering color
        //   - profile value (angular distribution)
        //   - transmittance (Beer-Lambert)
        //   - translucency (material property)
        //   - global scale
        float sssIntensity = light.intensity *
                             material.translucency *
                             profileVal *
                             transmittance *
                             config_.scale;

        result.scatteredLight = Vec3(
            material.scatteringColor.x * light.color.x * sssIntensity,
            material.scatteringColor.y * light.color.y * sssIntensity,
            material.scatteringColor.z * light.color.z * sssIntensity);

        return result;
    }

    // Compute the SSS contribution as a simple Vec3 (convenience).
    Vec3 computeLight(const SSSInput& input, const SSSMaterial& material,
                      const SSSLight& light) const {
        return compute(input, material, light).scatteredLight;
    }

    // Estimate thickness from a surface point and normal.
    // In a real renderer, this would be done via a depth/thickness map.
    // Here we provide a simple model: thickness increases with distance
    // from the light and decreases with the angle to the normal.
    static float estimateThickness(const Vec3& point, const Vec3& normal,
                                   const Vec3& lightDir, float baseThickness) {
        (void)point;
        Vec3 lDir = lightDir;
        float len = lDir.length();
        if (len > 0.001f)
            lDir = lDir / len;

        // The thicker the path through the material, the more scattering.
        // Approximate: thickness is proportional to the path length
        // through the material, which depends on the angle between the
        // light direction and the surface normal.
        float cosAngle = std::max(0.0f, -(normal.x * lDir.x +
                                          normal.y * lDir.y +
                                          normal.z * lDir.z));
        // At normal incidence, path is shortest. At grazing, path is longest.
        return baseThickness / std::max(0.1f, cosAngle);
    }

    // Combine SSS with diffuse lighting for the final surface color.
    Vec3 combineWithDiffuse(const SSSResult& sss, const Vec3& diffuse,
                            const Vec3& ambient) const {
        return diffuse + sss.scatteredLight + ambient;
    }

    // Get the profile set for a material (creates if needed).
    SSSProfileSet getProfileSet(const SSSMaterial& material) const {
        (void)material;
        if (!profiles_.empty())
            return profiles_;
        return SSSProfiles::buildSet(0.1f, 5.0f, 10, config_.profileTerms);
    }

private:
    SSSConfig config_;
    SSSProfileSet profiles_;
};

} // namespace fm
