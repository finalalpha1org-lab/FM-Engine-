// ============================================================================
// FM Engine — Image-Based Lighting (Step 18p)
// ----------------------------------------------------------------------------
// Image-based lighting (IBL) computes indirect lighting from an
// environment map instead of only direct lights. This is the core of
// modern PBR rendering (Unreal, Godot, Unity all do this):
//
//   * Environment — the surrounding radiance field. A procedural sky
//     (gradient + sun disk) is provided for headless use; real
//     backends sample an environment texture (cubemap/equirect).
//   * IrradianceMap — the diffuse indirect light. For each surface
//     direction, the environment is convolved with a cosine-weighted
//     hemisphere kernel and precomputed. `sample(normal)` returns the
//     irradiance incident on a surface with that normal.
//   * PrefilteredEnv — the specular indirect light. A roughness-
//     blurred version of the environment for reflections: smooth
//     surfaces reflect sharp sky features, rough surfaces reflect a
//     blurred average. `sample(reflectDir, roughness)` returns the
//     prefiltered radiance.
//   * IBLLighting — combines diffuse irradiance and specular
//     prefiltered radiance into the final indirect lighting for a
//     PBR material, using the split-sum approximation (the standard
//      real-time PBR approach).
//
// All convolution is done CPU-side (deterministic, testable headless)
// and mirrors what a GPU irradiance/prefilter pass would compute.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/Material.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace fm {

// The number of direction samples used for irradiance convolution
// (per hemisphere hemisphere-sample count). Higher = smoother.
static constexpr int kIrradianceSamples = 32;

// Sky configuration for the procedural environment: a vertical
// gradient with an optional sun disk.
struct SkyConfig {
    Vec3 zenith{0.2f, 0.4f, 0.8f};       // top of the sky
    Vec3 horizon{0.7f, 0.8f, 0.9f};     // horizon band
    Vec3 ground{0.1f, 0.1f, 0.12f};     // below horizon
    Vec3 sunDirection{0.0f, 1.0f, 0.0f};  // sun direction (unit)
    Vec3 sunColor{1.0f, 0.95f, 0.8f};    // sun radiance
    float sunAngularRadius = 0.04f;       // sun disk half-angle (rad)
};

// A procedural sky environment: a vertical gradient with an optional
// sun disk. Samples return radiance (linear RGB) in the given world
// direction (unit vector).
class Environment {
public:
    explicit Environment(const SkyConfig& cfg = SkyConfig())
        : config_(cfg) {}

    const SkyConfig& config() const { return config_; }

    // Samples the environment radiance in the given direction (unit
    // vector). Returns linear RGB radiance.
    Vec3 sample(const Vec3& dir) const {
        // Clamp direction to unit length.
        float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        if (len < 1e-6f)
            return config_.horizon;
        Vec3 d = Vec3(dir.x / len, dir.y / len, dir.z / len);

        float t = d.y;  // -1 (down) .. +1 (up)
        Vec3 sky;
        if (t > 0.0f) {
            // Above horizon: blend zenith → horizon.
            float s = t;  // 0 at horizon, 1 at zenith
            sky = Vec3(config_.horizon.x + (config_.zenith.x - config_.horizon.x) * s,
                       config_.horizon.y + (config_.zenith.y - config_.horizon.y) * s,
                       config_.horizon.z + (config_.zenith.z - config_.horizon.z) * s);
        } else {
            // Below horizon: blend horizon → ground.
            float s = -t;  // 0 at horizon, 1 at ground
            sky = Vec3(config_.horizon.x + (config_.ground.x - config_.horizon.x) * s,
                       config_.horizon.y + (config_.ground.y - config_.horizon.y) * s,
                       config_.horizon.z + (config_.ground.z - config_.horizon.z) * s);
        }

        // Add the sun disk if the direction points toward the sun.
        float dotSun = d.x * config_.sunDirection.x +
                       d.y * config_.sunDirection.y +
                       d.z * config_.sunDirection.z;
        float angDist = std::acos(std::max(-1.0f, std::min(1.0f, dotSun)));
        if (angDist < config_.sunAngularRadius) {
            // Inside the sun disk — add sun radiance.
            sky = sky + config_.sunColor;
        }
        return sky;
    }

    // Average radiance over all directions (useful for tests /
    // fallback ambient).
    Vec3 averageRadiance(int samples = 128) const {
        // Fibonacci sphere sampling for uniform directions.
        Vec3 sum(0.0f, 0.0f, 0.0f);
        float phi = 3.0f * 1.61803398875f;  // golden angle
        for (int i = 0; i < samples; ++i) {
            float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / samples;
            float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
            float theta = phi * static_cast<float>(i);
            Vec3 dir(std::cos(theta) * r, y, std::sin(theta) * r);
            Vec3 rad = sample(dir);
            sum = Vec3(sum.x + rad.x, sum.y + rad.y, sum.z + rad.z);
        }
        return Vec3(sum.x / samples, sum.y / samples, sum.z / samples);
    }

private:
    SkyConfig config_;
};

// Precomputed diffuse irradiance. For a set of direction samples, the
// environment is convolved with a cosine lobe over the hemisphere
// around each direction. `sample(normal)` returns the irradiance
// (irradiance = radiance × cos θ integrated over the hemisphere).
class IrradianceMap {
public:
    explicit IrradianceMap(const Environment& env, int resolution = 8)
        : resolution_(resolution > 0 ? resolution : 1), env_(env) {
        build();
    }

    int resolution() const { return resolution_; }

    // Returns the irradiance incident on a surface with the given
    // world-space normal (unit vector). Linear RGB.
    Vec3 sample(const Vec3& normal) const {
        // Find the nearest precomputed direction sample.
        int idx = nearestDirectionIndex(normal);
        if (idx < 0)
            return Vec3(0.0f, 0.0f, 0.0f);
        return irradiance_[idx];
    }

    // The raw precomputed irradiance values (one per direction sample).
    const std::vector<Vec3>& values() const { return irradiance_; }

private:
    int resolution_;
    const Environment& env_;
    std::vector<Vec3> directions_;  // unit directions
    std::vector<Vec3> irradiance_;  // irradiance per direction

    // Builds the direction samples and convolves the environment.
    void build() {
        // Fibonacci sphere for the direction samples.
        int n = resolution_ * resolution_;
        directions_.resize(n);
        float phi = 3.0f * 1.61803398875f;
        for (int i = 0; i < n; ++i) {
            float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / n;
            float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
            float theta = phi * static_cast<float>(i);
            directions_[i] = Vec3(std::cos(theta) * r, y, std::sin(theta) * r);
        }

        // Convolve: for each direction, integrate radiance × cos θ
        // over the hemisphere around that direction.
        irradiance_.resize(n, Vec3(0.0f, 0.0f, 0.0f));

        // Cosine-weighted hemisphere samples (uniform in the
        // hemisphere, weighted by cos θ).
        std::vector<Vec3> hemi;
        std::vector<float> hemiWeight;
        hemi.reserve(kIrradianceSamples);
        hemiWeight.reserve(kIrradianceSamples);
        float phiH = 3.0f * 1.61803398875f;
        for (int i = 0; i < kIrradianceSamples; ++i) {
            float y = std::sqrt(static_cast<float>(i + 0.5f) / kIrradianceSamples);
            float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
            float theta = phiH * static_cast<float>(i);
            Vec3 d(std::cos(theta) * r, y, std::sin(theta) * r);
            hemi.push_back(d);
            // Cosine weight: cos(angle from normal) = y (for hemisphere
            // around +Y). For a general normal, computed below.
            hemiWeight.push_back(y);
        }
        float weightSum = 0.0f;
        for (float w : hemiWeight)
            weightSum += w;
        if (weightSum < 1e-6f)
            weightSum = 1.0f;

        for (int i = 0; i < n; ++i) {
            Vec3 nDir = directions_[i];
            Vec3 sum(0.0f, 0.0f, 0.0f);
            for (int j = 0; j < kIrradianceSamples; ++j) {
                Vec3 h = hemi[j];
                // Transform hemisphere sample into the direction's frame
                // and compute the cosine weight.
                // Build an orthonormal basis with nDir as the "up".
                Vec3 up = (std::abs(nDir.y) < 0.999f)
                              ? Vec3(0.0f, 1.0f, 0.0f)
                              : Vec3(0.0f, 0.0f, 1.0f);
                Vec3 xAxis = Vec3(up.y * nDir.z - up.z * nDir.y,
                                  up.z * nDir.x - up.x * nDir.z,
                                  up.x * nDir.y - up.y * nDir.x);
                float xl = std::sqrt(xAxis.x * xAxis.x + xAxis.y * xAxis.y +
                                     xAxis.z * xAxis.z);
                if (xl > 1e-6f)
                    xAxis = Vec3(xAxis.x / xl, xAxis.y / xl, xAxis.z / xl);
                Vec3 yAxis = Vec3(nDir.y * xAxis.z - nDir.z * xAxis.y,
                                  nDir.z * xAxis.x - nDir.x * xAxis.z,
                                  nDir.x * xAxis.y - nDir.y * xAxis.x);

                // World-space sample direction: map the hemisphere's
                // local (X, Y, Z) to world (xAxis, nDir, yAxis).
                Vec3 worldDir = Vec3(
                    xAxis.x * h.x + nDir.x * h.y + yAxis.x * h.z,
                    xAxis.y * h.x + nDir.y * h.y + yAxis.y * h.z,
                    xAxis.z * h.x + nDir.z * h.y + yAxis.z * h.z);

                // Cosine weight = dot(worldDir, nDir).
                float cosTheta = worldDir.x * nDir.x + worldDir.y * nDir.y +
                                 worldDir.z * nDir.z;
                if (cosTheta <= 0.0f)
                    continue;

                Vec3 rad = env_.sample(worldDir);
                sum = Vec3(sum.x + rad.x * cosTheta * hemiWeight[j],
                           sum.y + rad.y * cosTheta * hemiWeight[j],
                           sum.z + rad.z * cosTheta * hemiWeight[j]);
            }
            // Normalize by the weight sum.
            irradiance_[i] = Vec3(sum.x / weightSum, sum.y / weightSum,
                                  sum.z / weightSum);
        }
    }

    // Finds the index of the direction sample closest to `normal`.
    int nearestDirectionIndex(const Vec3& normal) const {
        if (directions_.empty())
            return -1;
        int best = 0;
        float bestDot = -2.0f;
        for (std::size_t i = 0; i < directions_.size(); ++i) {
            float d = directions_[i].x * normal.x +
                      directions_[i].y * normal.y +
                      directions_[i].z * normal.z;
            if (d > bestDot) {
                bestDot = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }
};

// Prefiltered environment for specular IBL reflections. The
// environment is blurred at several roughness levels; `sample`
// blends between them by roughness. Smooth surfaces (low roughness)
// reflect sharp sky features; rough surfaces reflect a blurred average.
class PrefilteredEnv {
public:
    // Number of roughness mip levels.
    static constexpr int kMipLevels = 5;

    explicit PrefilteredEnv(const Environment& env, int resolution = 16)
        : resolution_(resolution > 0 ? resolution : 1), env_(env) {
        build();
    }

    int resolution() const { return resolution_; }

    // Returns the prefiltered radiance for a reflection direction and
    // roughness. `reflectDir` is the reflected view direction (unit).
    Vec3 sample(const Vec3& reflectDir, float roughness) const {
        // Clamp roughness to [0, 1].
        float r = roughness < 0.0f ? 0.0f
                  : (roughness > 1.0f ? 1.0f : roughness);

        // Map roughness to a mip level. Smooth (r=0) → sharpest level
        // (level 0); rough (r=1) → blurred level (kMipLevels-1).
        float levelFloat = r * (kMipLevels - 1);
        int level0 = static_cast<int>(levelFloat);
        int level1 = std::min(level0 + 1, kMipLevels - 1);
        float frac = levelFloat - level0;

        // Sample both mip levels and blend.
        Vec3 r0 = sampleLevel(reflectDir, level0);
        Vec3 r1 = sampleLevel(reflectDir, level1);
        return Vec3(r0.x + (r1.x - r0.x) * frac,
                    r0.y + (r1.y - r0.y) * frac,
                    r0.z + (r1.z - r0.z) * frac);
    }

    // The radiance at a specific mip level (for testing).
    Vec3 sampleLevel(const Vec3& reflectDir, int level) const {
        if (level < 0 || level >= kMipLevels)
            return Vec3(0.0f, 0.0f, 0.0f);
        return levels_[level][nearestDirectionIndex(reflectDir)];
    }

    const std::vector<Vec3>& level(int level) const {
        return levels_[level];
    }

private:
    int resolution_;
    const Environment& env_;
    std::vector<Vec3> directions_;
    // levels_[level][i] = prefiltered radiance for direction i at roughness level.
    std::vector<std::vector<Vec3>> levels_;

    void build() {
        // Fibonacci sphere directions (shared across levels).
        int n = resolution_ * resolution_;
        directions_.resize(n);
        float phi = 3.0f * 1.61803398875f;
        for (int i = 0; i < n; ++i) {
            float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / n;
            float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
            float theta = phi * static_cast<float>(i);
            directions_[i] = Vec3(std::cos(theta) * r, y, std::sin(theta) * r);
        }

        levels_.assign(kMipLevels, std::vector<Vec3>(n, Vec3(0.0f, 0.0f, 0.0f)));

        for (int lvl = 0; lvl < kMipLevels; ++lvl) {
            // Roughness for this level: smooth → rough.
            float roughness = static_cast<float>(lvl) / (kMipLevels - 1);
            // Disk radius grows with roughness (rougher = wider blur).
            float diskRadius = 0.02f + roughness * 0.45f;
            int diskSamples = 1 + static_cast<int>(roughness * 16.0f);

            for (int i = 0; i < n; ++i) {
                Vec3 d = directions_[i];
                Vec3 sum(0.0f, 0.0f, 0.0f);
                int count = 0;
                for (int s = 0; s < diskSamples; ++s) {
                    // Sample a disk of directions around d with the
                    // given radius (spherical cap approximation).
                    Vec3 sampleDir = sampleAround(d, diskRadius);
                    Vec3 rad = env_.sample(sampleDir);
                    sum = Vec3(sum.x + rad.x, sum.y + rad.y, sum.z + rad.z);
                    ++count;
                }
                if (count > 0)
                    levels_[lvl][i] = Vec3(sum.x / count, sum.y / count,
                                           sum.z / count);
            }
        }
    }

    // Returns a direction sampled within a spherical cap of the given
    // angular radius around `dir`.
    Vec3 sampleAround(const Vec3& dir, float radius) const {
        // Random-ish but deterministic: use a hash of the index. We
        // approximate by sampling a small cone.
        // Build an orthonormal basis around dir.
        Vec3 up = (std::abs(dir.y) < 0.999f)
                      ? Vec3(0.0f, 1.0f, 0.0f)
                      : Vec3(0.0f, 0.0f, 1.0f);
        Vec3 xAxis = Vec3(up.y * dir.z - up.z * dir.y,
                          up.z * dir.x - up.x * dir.z,
                          up.x * dir.y - up.y * dir.x);
        float xl = std::sqrt(xAxis.x * xAxis.x + xAxis.y * xAxis.y +
                             xAxis.z * xAxis.z);
        if (xl > 1e-6f)
            xAxis = Vec3(xAxis.x / xl, xAxis.y / xl, xAxis.z / xl);
        Vec3 yAxis = Vec3(dir.y * xAxis.z - dir.z * xAxis.y,
                          dir.z * xAxis.x - dir.x * xAxis.z,
                          dir.x * xAxis.y - dir.y * xAxis.x);

        // Sample within the cap: angle ∈ [0, radius], uniform area.
        float angle = radius * std::sqrt(static_cast<float>(sampleCounter_ % 100) / 100.0f);
        float cosA = std::cos(angle);
        float sinA = std::sin(angle);
        float phi = static_cast<float>(sampleCounter_) * 2.39996323f;  // golden angle
        Vec3 offset = Vec3(
            xAxis.x * sinA * std::cos(phi) + yAxis.x * sinA * std::sin(phi) + dir.x * cosA,
            xAxis.y * sinA * std::cos(phi) + yAxis.y * sinA * std::sin(phi) + dir.y * cosA,
            xAxis.z * sinA * std::cos(phi) + yAxis.z * sinA * std::sin(phi) + dir.z * cosA);
        ++sampleCounter_;
        return offset;
    }

    int nearestDirectionIndex(const Vec3& dir) const {
        if (directions_.empty())
            return -1;
        int best = 0;
        float bestDot = -2.0f;
        for (std::size_t i = 0; i < directions_.size(); ++i) {
            float d = directions_[i].x * dir.x +
                      directions_[i].y * dir.y +
                      directions_[i].z * dir.z;
            if (d > bestDot) {
                bestDot = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    mutable int sampleCounter_ = 0;
};

// The final indirect lighting for a PBR surface: the combination of
// diffuse irradiance and specular prefiltered reflections.
struct IBLLighting {
    Vec3 diffuse;    // indirect diffuse light (linear RGB)
    Vec3 specular;   // indirect specular light (linear RGB)
    Vec3 total;      // diffuse + specular
};

// Computes the IBL contribution for a PBR material at a surface point.
// Uses the split-sum approximation:
//
//   diffuse  = irradiance(normal) × (1 - metallic) × albedo / π
//   specular = prefilteredEnv(reflectDir, roughness) × brdf
//
// where `brdf` is the specular BRDF factor (Cook-Torrance, split-sum).
// For metals, the diffuse term is dropped and the specular takes the
// metal's albedo tint.
inline IBLLighting computeIBL(const Environment& env,
                              const IrradianceMap& irradiance,
                              const PrefilteredEnv& prefiltered,
                              const Vec3& normal,
                              const Vec3& viewDir,
                              const Material& material) {
    IBLLighting result;
    result.diffuse = Vec3(0.0f, 0.0f, 0.0f);
    result.specular = Vec3(0.0f, 0.0f, 0.0f);

    // The environment is used by the irradiance/prefiltered maps; the
    // direct env reference is kept for the GPU path (which may sample
    // the environment texture directly for high-frequency reflections).
    (void)env;

    // Ensure normal is unit.
    float nLen = std::sqrt(normal.x * normal.x + normal.y * normal.y +
                           normal.z * normal.z);
    if (nLen < 1e-6f)
        return result;
    Vec3 n = Vec3(normal.x / nLen, normal.y / nLen, normal.z / nLen);

    // Reflected view direction: r = reflect(-viewDir, normal).
    Vec3 v = viewDir;
    float vLen = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (vLen > 1e-6f)
        v = Vec3(v.x / vLen, v.y / vLen, v.z / vLen);
    Vec3 r = Vec3(
        2.0f * (n.x * v.x + n.y * v.y + n.z * v.z) * n.x - v.x,
        2.0f * (n.x * v.x + n.y * v.y + n.z * v.z) * n.y - v.y,
        2.0f * (n.x * v.x + n.y * v.y + n.z * v.z) * n.z - v.z);

    // Diffuse irradiance.
    Vec3 irrad = irradiance.sample(n);
    // Dielectric diffuse: albedo / π (energy conservation).
    // Metals have no diffuse.
    float oneMinusMetal = 1.0f - material.metallic;
    Vec3 albedo = Vec3(material.baseColor.x, material.baseColor.y,
                       material.baseColor.z);
    result.diffuse = Vec3(
        irrad.x * albedo.x * oneMinusMetal / 3.14159265f,
        irrad.y * albedo.y * oneMinusMetal / 3.14159265f,
        irrad.z * albedo.z * oneMinusMetal / 3.14159265f);

    // Specular prefiltered reflection.
    Vec3 prefilteredRad = prefiltered.sample(r, material.roughness);
    // Simplified specular BRDF factor (split-sum LUT approximation):
    // F0 for dielectric = 0.04; for metal = albedo.
    float f0 = (material.metallic > 0.5f)
                   ? (albedo.x + albedo.y + albedo.z) / 3.0f
                   : 0.04f;
    // BRDF factor decreases with roughness (smooth = strong, rough = weak).
    float rough = material.roughness;
    float brdfFactor = f0 * (1.0f - rough) + 0.04f * rough;
    // Metals tint the specular by albedo.
    Vec3 specTint = (material.metallic > 0.5f) ? albedo : Vec3(1.0f, 1.0f, 1.0f);
    result.specular = Vec3(
        prefilteredRad.x * specTint.x * brdfFactor,
        prefilteredRad.y * specTint.y * brdfFactor,
        prefilteredRad.z * specTint.z * brdfFactor);

    result.total = Vec3(result.diffuse.x + result.specular.x,
                        result.diffuse.y + result.specular.y,
                        result.diffuse.z + result.specular.z);
    return result;
}

} // namespace fm
