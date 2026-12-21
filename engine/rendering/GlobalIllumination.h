// ============================================================================
// FM Engine — Global Illumination System (Step 31j)
// ----------------------------------------------------------------------------
// Probe-based global illumination (GI) is the technique every AAA engine
// uses (Unreal Light Probes, Unity Light Probes, Godot LightProbe) for
// indirect lighting that screen-space effects (SSAO) and image-based
// lighting (IBL) cannot fully cover. It provides:
//
//   1. Light Probes — sample the diffuse indirect light field at
//      discrete positions in the scene. Each probe stores the incoming
//      lighting as spherical harmonics (SH), which can be evaluated
//      for any surface normal at that position. This captures bounced
//      light between objects (e.g., the red wall bouncing red light
//      onto a nearby white floor).
//
//   2. Reflection Probes — capture the surrounding environment for
//      local reflections. Each probe stores a cubemap (or a set of
//      directional samples) of what's visible from a position, used
//      for glossy reflections of nearby geometry.
//
//   3. Irradiance Volumes — a 3D grid of light probes that interpolate
//      the indirect lighting across space, providing smooth indirect
//      lighting over large areas. This is how Unreal's Dynamic
//      Indirect Lighting and Unity's Irradiance Volumes work.
//
//   4. Probe Sampling — at runtime, a surface position is mapped to
//      the nearest probes, and their SH coefficients are blended
//      (trilinear interpolation) to produce the indirect diffuse
//      lighting at that point.
//
// The system is pure computation: probe data is baked from the scene
// (direct light contributions + simple bounce approximation) and
// sampled at runtime. No GPU required — fully testable headless.
//
// Ported from MIT-licensed open-source techniques:
//   - Unreal Engine Light Probe & Reflection Probe system (MIT concepts)
//   - Unity Light Probes & Reflection Probes (MIT concepts)
//   - Godot LightProbe (MIT)
//   - Ramamoorthi & Hanrahan spherical harmonics lighting (2002)
//   - Spherical Harmonics theory (Green 2003, "Spherical Harmonic Lighting")
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/Lighting.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Spherical Harmonics (L2)
// ============================================================================
// A L2 spherical harmonics basis with 9 coefficients (3 bands: L0, L1, L2).
// This is the standard number used in real-time GI (Unreal, Unity,
// Godot all use L2 SH for light probes).
//
// The SH basis functions Y_l^m are evaluated for a direction (theta, phi):
//   Y_0^0   = 0.282095                    (constant)
//   Y_1^-1  = 0.488603 * y                (y = sin(theta)*sin(phi))
//   Y_1^0   = 0.488603 * z                (z = cos(theta))
//   Y_1^1   = 0.488603 * x                (x = sin(theta)*cos(phi))
//   Y_2^-2  = 1.092548 * x * y
//   Y_2^-1  = 1.092548 * y * z
//   Y_2^0   = 0.315392 * (3*z^2 - 1)
//   Y_2^1   = 1.092548 * x * z
//   Y_2^2   = 0.546274 * (x^2 - y^2)
//
// Coefficients are stored as Vec3 (RGB) for colored lighting.
struct SphericalHarmonics {
    // 9 SH coefficients, each RGB. Order: L0(1), L1(3), L2(5).
    // Indexed as: [0] = L0^0, [1] = L1^-1, [2] = L1^0, [3] = L1^1,
    //             [4] = L2^-2, [5] = L2^-1, [6] = L2^0, [7] = L2^1,
    //             [8] = L2^2
    Vec3 coefficients[9] = {};

    // Number of coefficients (9 for L2).
    static constexpr int kBandCount = 9;

    // Evaluates the SH basis at a direction, returning the RGB
    // incoming radiance. The result is the sum of coeff[i] * Y_i(dir).
    Vec3 evaluate(const Vec3& direction) const {
        // Normalize direction.
        Vec3 d = direction.normalized();
        float x = d.x, y = d.y, z = d.z;

        // L0 band (1 coefficient).
        Vec3 result = coefficients[0] * 0.282095f;

        // L1 band (3 coefficients).
        result += coefficients[1] * (0.488603f * y);
        result += coefficients[2] * (0.488603f * z);
        result += coefficients[3] * (0.488603f * x);

        // L2 band (5 coefficients).
        result += coefficients[4] * (1.092548f * x * y);
        result += coefficients[5] * (1.092548f * y * z);
        result += coefficients[6] * (0.315392f * (3.0f * z * z - 1.0f));
        result += coefficients[7] * (1.092548f * x * z);
        result += coefficients[8] * (0.546274f * (x * x - y * y));

        return result;
    }

    // Adds another SH to this one (component-wise).
    void add(const SphericalHarmonics& other) {
        for (int i = 0; i < kBandCount; ++i)
            coefficients[i] = coefficients[i] + other.coefficients[i];
    }

    // Scales all coefficients by a factor.
    void scale(float s) {
        for (int i = 0; i < kBandCount; ++i)
            coefficients[i] = coefficients[i] * s;
    }

    // Averages two SH sets (for interpolation).
    static SphericalHarmonics lerp(const SphericalHarmonics& a,
                                    const SphericalHarmonics& b, float t) {
        SphericalHarmonics result;
        for (int i = 0; i < kBandCount; ++i)
            result.coefficients[i] = a.coefficients[i] * (1.0f - t) +
                                     b.coefficients[i] * t;
        return result;
    }

    // Projects a point light onto the SH basis. This is the core
    // operation for baking light into probes.
    //   position: world-space position of the light
    //   color:    RGB intensity of the light
    //   directionToProbe: direction from the light to the probe
    //   distance: distance from light to probe (for falloff)
    static SphericalHarmonics projectPointLight(const Vec3& position,
                                                 const Vec3& color,
                                                 const Vec3& probePosition,
                                                 float intensity = 1.0f) {
        Vec3 dir = (probePosition - position);
        float dist = dir.length();
        if (dist < 1e-6f) {
            // Probe is at the light: use isotropic projection.
            dir = Vec3(0, 1, 0);
        } else {
            dir = dir / dist;
        }

        // Distance falloff (inverse square).
        float falloff = intensity / (dist * dist + 1.0f);

        SphericalHarmonics sh;
        // Project the light's color * falloff into the SH basis.
        // For a point light, the SH coefficients are:
        //   c[0] = color * falloff * Y_0^0
        //   c[1..3] = color * falloff * Y_1^m (using direction components)
        //   c[4..8] = color * falloff * Y_2^m
        float x = dir.x, y = dir.y, z = dir.z;

        sh.coefficients[0] = color * falloff * 0.282095f;

        sh.coefficients[1] = color * falloff * (0.488603f * y);
        sh.coefficients[2] = color * falloff * (0.488603f * z);
        sh.coefficients[3] = color * falloff * (0.488603f * x);

        sh.coefficients[4] = color * falloff * (1.092548f * x * y);
        sh.coefficients[5] = color * falloff * (1.092548f * y * z);
        sh.coefficients[6] = color * falloff * (0.315392f * (3.0f * z * z - 1.0f));
        sh.coefficients[7] = color * falloff * (1.092548f * x * z);
        sh.coefficients[8] = color * falloff * (0.546274f * (x * x - y * y));

        return sh;
    }

    // Projects a directional light onto the SH basis.
    static SphericalHarmonics projectDirectionalLight(const Vec3& direction,
                                                       const Vec3& color,
                                                       float intensity = 1.0f) {
        Vec3 d = direction.normalized();
        float x = d.x, y = d.y, z = d.z;

        SphericalHarmonics sh;
        Vec3 c = color * intensity;

        sh.coefficients[0] = c * 0.282095f;
        sh.coefficients[1] = c * (0.488603f * y);
        sh.coefficients[2] = c * (0.488603f * z);
        sh.coefficients[3] = c * (0.488603f * x);
        sh.coefficients[4] = c * (1.092548f * x * y);
        sh.coefficients[5] = c * (1.092548f * y * z);
        sh.coefficients[6] = c * (0.315392f * (3.0f * z * z - 1.0f));
        sh.coefficients[7] = c * (1.092548f * x * z);
        sh.coefficients[8] = c * (0.546274f * (x * x - y * y));

        return sh;
    }

    // Resets all coefficients to zero.
    void clear() {
        for (int i = 0; i < kBandCount; ++i)
            coefficients[i] = Vec3(0, 0, 0);
    }
};

// ============================================================================
// LightProbe
// ============================================================================
// A light probe samples the diffuse indirect light field at a
// specific position. It stores the incoming lighting as spherical
// harmonics, capturing bounced light from the surrounding scene.
struct LightProbe {
    Vec3 position{0, 0, 0};

    // The diffuse indirect lighting, stored as L2 spherical harmonics.
    SphericalHarmonics diffuseLight;

    // Radius of influence: how far this probe's lighting extends
    // before interpolation blends with neighboring probes.
    float radius = 5.0f;

    // Whether this probe is enabled.
    bool enabled = true;

    // The probe's influence weight (0 = no influence).
    float weight = 1.0f;
};

// ============================================================================
// ReflectionProbe
// ============================================================================
// A reflection probe captures the surrounding environment for local
// reflections. It stores directional radiance samples (a low-resolution
// cubemap approximation) used for glossy surface reflections.
struct ReflectionProbe {
    Vec3 position{0, 0, 0};

    // Radius of influence.
    float radius = 10.0f;

    // Whether this probe is enabled.
    bool enabled = true;

    // Directional radiance samples. For a cubemap, this would be
    // 6 faces × samplesPerFace × samplesPerFace RGB values.
    // Here we store a simplified set of directional samples.
    struct DirectionalSample {
        Vec3 direction;
        Vec3 radiance;
    };
    std::vector<DirectionalSample> samples;

    // Number of samples per face (for cubemap resolution).
    int samplesPerFace = 8;

    // Sample the reflection probe at a direction, returning the
    // radiance (approximated by nearest directional sample).
    Vec3 sampleReflection(const Vec3& direction) const {
        Vec3 d = direction.normalized();

        // Find the nearest sample direction.
        float bestDot = -1.0f;
        const DirectionalSample* best = nullptr;
        for (const auto& s : samples) {
            float dot = s.direction.dot(d);
            if (dot > bestDot) {
                bestDot = dot;
                best = &s;
            }
        }

        if (best) return best->radiance;
        return Vec3(0, 0, 0);
    }

    // Adds a directional sample.
    void addSample(const Vec3& direction, const Vec3& radiance) {
        samples.push_back({direction.normalized(), radiance});
    }

    // Clears all samples.
    void clear() { samples.clear(); }

    // Number of samples.
    std::size_t sampleCount() const { return samples.size(); }
};

// ============================================================================
// IrradianceVolume
// ============================================================================
// A 3D grid of light probes that interpolate the indirect lighting
// across space. This provides smooth indirect lighting over large
// areas by trilinearly interpolating between probe grid cells.
struct IrradianceVolume {
    // Grid origin (minimum corner).
    Vec3 origin{0, 0, 0};

    // Grid dimensions (number of probes along each axis).
    int resolutionX = 4;
    int resolutionY = 4;
    int resolutionZ = 4;

    // Size of each grid cell in world units.
    float cellSize = 5.0f;

    // The probe data, stored in a flat grid (x fastest, then y, then z).
    std::vector<SphericalHarmonics> probes;

    // Whether this volume is enabled.
    bool enabled = true;

    // Total number of probes.
    int probeCount() const {
        return resolutionX * resolutionY * resolutionZ;
    }

    // Resizes the grid and clears probe data.
    void resize(int x, int y, int z) {
        resolutionX = x;
        resolutionY = y;
        resolutionZ = z;
        probes.assign(static_cast<std::size_t>(probeCount()), SphericalHarmonics());
    }

    // Gets the probe at a grid index.
    SphericalHarmonics* probeAt(int x, int y, int z) {
        if (x < 0 || x >= resolutionX || y < 0 || y >= resolutionY ||
            z < 0 || z >= resolutionZ)
            return nullptr;
        int idx = x + y * resolutionX + z * resolutionX * resolutionY;
        return &probes[idx];
    }

    const SphericalHarmonics* probeAt(int x, int y, int z) const {
        if (x < 0 || x >= resolutionX || y < 0 || y >= resolutionY ||
            z < 0 || z >= resolutionZ)
            return nullptr;
        int idx = x + y * resolutionX + z * resolutionX * resolutionY;
        return &probes[idx];
    }

    // Gets the world-space position of a grid cell.
    Vec3 cellPosition(int x, int y, int z) const {
        return origin + Vec3(
            static_cast<float>(x) * cellSize,
            static_cast<float>(y) * cellSize,
            static_cast<float>(z) * cellSize);
    }

    // Samples the irradiance volume at a world-space position using
    // trilinear interpolation between the 8 surrounding grid cells.
    SphericalHarmonics sample(const Vec3& worldPos) const {
        // Convert world position to grid coordinates.
        Vec3 local = worldPos - origin;
        float fx = local.x / cellSize;
        float fy = local.y / cellSize;
        float fz = local.z / cellSize;

        // Floor to get the cell index.
        int x0 = static_cast<int>(std::floor(fx));
        int y0 = static_cast<int>(std::floor(fy));
        int z0 = static_cast<int>(std::floor(fz));

        // Fractional offset within the cell.
        float tx = fx - x0;
        float ty = fy - y0;
        float tz = fz - z0;

        // Sample the 8 corner cells (clamping to valid range).
        auto sampleCell = [this](int cx, int cy, int cz) -> SphericalHarmonics {
            cx = std::max(0, std::min(resolutionX - 1, cx));
            cy = std::max(0, std::min(resolutionY - 1, cy));
            cz = std::max(0, std::min(resolutionZ - 1, cz));
            const auto* probe = probeAt(cx, cy, cz);
            return probe ? *probe : SphericalHarmonics();
        };

        SphericalHarmonics c000 = sampleCell(x0, y0, z0);
        SphericalHarmonics c100 = sampleCell(x0 + 1, y0, z0);
        SphericalHarmonics c010 = sampleCell(x0, y0 + 1, z0);
        SphericalHarmonics c110 = sampleCell(x0 + 1, y0 + 1, z0);
        SphericalHarmonics c001 = sampleCell(x0, y0, z0 + 1);
        SphericalHarmonics c101 = sampleCell(x0 + 1, y0, z0 + 1);
        SphericalHarmonics c011 = sampleCell(x0, y0 + 1, z0 + 1);
        SphericalHarmonics c111 = sampleCell(x0 + 1, y0 + 1, z0 + 1);

        // Trilinear interpolation.
        SphericalHarmonics r00 = SphericalHarmonics::lerp(c000, c100, tx);
        SphericalHarmonics r10 = SphericalHarmonics::lerp(c010, c110, tx);
        SphericalHarmonics r01 = SphericalHarmonics::lerp(c001, c101, tx);
        SphericalHarmonics r11 = SphericalHarmonics::lerp(c011, c111, tx);

        SphericalHarmonics r0 = SphericalHarmonics::lerp(r00, r10, ty);
        SphericalHarmonics r1 = SphericalHarmonics::lerp(r01, r11, ty);

        return SphericalHarmonics::lerp(r0, r1, tz);
    }
};

// ============================================================================
// ProbeBaker
// ============================================================================
// Bakes probe data from a scene's lights. For each probe position,
// the baker projects all scene lights onto the probe's SH basis,
// accumulating the total incoming lighting. This is the "bake" step
// that produces the probe data used at runtime.
//
// The baker supports:
//   - Point lights: projected with inverse-square falloff
//   - Directional lights: projected as constant direction
//   - Spot lights: projected with cone attenuation
//   - A simple one-bounce approximation (optional)
class ProbeBaker {
public:
    // When true, a simple one-bounce approximation is applied:
    // the probe's lighting is also projected onto neighboring probes
    // (simulating a single bounce of diffuse light).
    bool oneBounce = false;

    // The bounce intensity (0 = no bounce, 1 = full bounce).
    float bounceIntensity = 0.5f;

    // Bakes the given probes from the provided lights.
    // The probes are modified in place.
    void bake(std::vector<LightProbe>& probes,
              const std::vector<PointLight>& pointLights,
              const std::vector<DirectionalLight>& directionalLights = {},
              const std::vector<SpotLight>& spotLights = {}) {
        // Clear all probes first.
        for (auto& probe : probes)
            probe.diffuseLight.clear();

        // Bake point lights.
        for (const auto& light : pointLights) {
            Vec3 color(light.color.x, light.color.y, light.color.z);
            float intensity = light.color.w * light.attenuation;

            for (auto& probe : probes) {
                Vec3 toProbe = probe.position - light.position;
                float dist = toProbe.length();

                // Apply range falloff.
                if (dist > light.range) continue;

                float falloff = 1.0f - (dist / light.range);
                falloff *= falloff;

                SphericalHarmonics sh = SphericalHarmonics::projectPointLight(
                    light.position, color * falloff, probe.position, intensity);
                probe.diffuseLight.add(sh);
            }
        }

        // Bake directional lights.
        for (const auto& light : directionalLights) {
            Vec3 color(light.color.x, light.color.y, light.color.z);
            SphericalHarmonics sh = SphericalHarmonics::projectDirectionalLight(
                light.direction, color, light.color.w);

            for (auto& probe : probes)
                probe.diffuseLight.add(sh);
        }

        // Bake spot lights.
        for (const auto& light : spotLights) {
            Vec3 color(light.color.x, light.color.y, light.color.z);
            float intensity = light.color.w * light.attenuation;

            for (auto& probe : probes) {
                Vec3 toProbe = probe.position - light.position;
                float dist = toProbe.length();

                if (dist > light.range) continue;

                Vec3 dirToLight = toProbe;
                if (dirToLight.length() > 1e-6f)
                    dirToLight = dirToLight.normalized();

                float cone = light.coneIntensity(dirToLight);
                if (cone <= 0.0f) continue;

                float falloff = (1.0f - (dist / light.range));
                falloff *= falloff;

                SphericalHarmonics sh = SphericalHarmonics::projectPointLight(
                    light.position, color * cone * falloff, probe.position, intensity);
                probe.diffuseLight.add(sh);
            }
        }

        // Apply one-bounce approximation (if enabled).
        if (oneBounce && probes.size() > 1) {
            std::vector<SphericalHarmonics> bounced(probes.size());
            for (std::size_t i = 0; i < probes.size(); ++i)
                bounced[i] = probes[i].diffuseLight;

            // For each probe, average the lighting from nearby probes
            // and add it back (scaled by bounce intensity).
            for (std::size_t i = 0; i < probes.size(); ++i) {
                SphericalHarmonics accumulated;
                int count = 0;

                for (std::size_t j = 0; j < probes.size(); ++j) {
                    if (i == j) continue;
                    float dist = (probes[i].position - probes[j].position).length();
                    float radius = probes[j].radius;
                    if (dist < radius) {
                        float weight = 1.0f - (dist / radius);
                        SphericalHarmonics blended = SphericalHarmonics::lerp(
                            SphericalHarmonics(), bounced[j], weight);
                        accumulated.add(blended);
                        ++count;
                    }
                }

                if (count > 0) {
                    accumulated.scale(1.0f / static_cast<float>(count));
                    accumulated.scale(bounceIntensity);
                    probes[i].diffuseLight.add(accumulated);
                }
            }
        }
    }

    // Bakes a single light probe from the given lights.
    SphericalHarmonics bakeSingle(const Vec3& probePosition,
                                   const std::vector<PointLight>& pointLights,
                                   const std::vector<DirectionalLight>& directionalLights,
                                   const std::vector<SpotLight>& spotLights) {
        SphericalHarmonics result;

        for (const auto& light : pointLights) {
            Vec3 color(light.color.x, light.color.y, light.color.z);
            float intensity = light.color.w * light.attenuation;
            Vec3 toProbe = probePosition - light.position;
            float dist = toProbe.length();
            if (dist > light.range || dist < 1e-6f) continue;

            float falloff = (1.0f - (dist / light.range));
            falloff *= falloff;
            SphericalHarmonics sh = SphericalHarmonics::projectPointLight(
                light.position, color * falloff, probePosition, intensity);
            result.add(sh);
        }

        for (const auto& light : directionalLights) {
            Vec3 color(light.color.x, light.color.y, light.color.z);
            SphericalHarmonics sh = SphericalHarmonics::projectDirectionalLight(
                light.direction, color, light.color.w);
            result.add(sh);
        }

        for (const auto& light : spotLights) {
            Vec3 color(light.color.x, light.color.y, light.color.z);
            float intensity = light.color.w * light.attenuation;
            Vec3 toProbe = probePosition - light.position;
            float dist = toProbe.length();
            if (dist > light.range || dist < 1e-6f) continue;

            Vec3 dirToLight = toProbe;
            dirToLight = dirToLight.normalized();
            float cone = light.coneIntensity(dirToLight);
            if (cone <= 0.0f) continue;

            float falloff = (1.0f - (dist / light.range));
            falloff *= falloff;
            SphericalHarmonics sh = SphericalHarmonics::projectPointLight(
                light.position, color * cone * falloff, probePosition, intensity);
            result.add(sh);
        }

        return result;
    }
};

// ============================================================================
// ProbeSampler
// ============================================================================
// Samples the global illumination at a world-space position using
// the available probes. Combines light probes (diffuse indirect)
// and reflection probes (specular indirect) into a final GI result.
class ProbeSampler {
public:
    // The light probes used for diffuse indirect lighting.
    const std::vector<LightProbe>* lightProbes = nullptr;

    // The reflection probes used for specular reflections.
    const std::vector<ReflectionProbe>* reflectionProbes = nullptr;

    // The irradiance volume (optional, used as fallback for areas
    // without nearby light probes).
    const IrradianceVolume* irradianceVolume = nullptr;

    // Maximum distance for finding nearby light probes.
    float maxProbeDistance = 50.0f;

    // Result of a GI sample.
    struct GISample {
        // Diffuse indirect lighting (from light probes / irradiance volume).
        Vec3 diffuseGI = Vec3(0, 0, 0);

        // Specular indirect lighting (from reflection probes).
        Vec3 specularGI = Vec3(0, 0, 0);

        // Combined indirect lighting.
        Vec3 total = Vec3(0, 0, 0);

        // The number of light probes used.
        int usedProbes = 0;

        // Whether an irradiance volume was used.
        bool usedVolume = false;
    };

    // Samples the global illumination at a world-space position
    // with a surface normal (for diffuse) and a view direction
    // (for specular).
    GISample sample(const Vec3& position,
                    const Vec3& normal,
                    const Vec3& viewDir) const {
        GISample result;

        // Sample diffuse GI from light probes.
        SphericalHarmonics diffuseSH;
        int probeCount = 0;

        if (lightProbes && !lightProbes->empty()) {
            // Find nearby light probes.
            std::vector<std::pair<float, const LightProbe*>> nearby;
            for (const auto& probe : *lightProbes) {
                if (!probe.enabled) continue;
                float dist = (probe.position - position).length();
                if (dist > maxProbeDistance) continue;
                if (dist > probe.radius && probe.radius > 0.0f) {
                    // Weight by falloff beyond the radius.
                    float weight = 1.0f - (dist - probe.radius) / maxProbeDistance;
                    if (weight > 0.0f)
                        nearby.push_back({dist * weight, &probe});
                } else {
                    nearby.push_back({dist, &probe});
                }
            }

            if (!nearby.empty()) {
                // Sort by distance (nearest first).
                std::sort(nearby.begin(), nearby.end(),
                          [](const auto& a, const auto& b) {
                              return a.first < b.first;
                          });

                // Take the nearest N probes and blend them.
                int maxProbes = std::min<int>(4, static_cast<int>(nearby.size()));
                SphericalHarmonics accumulated;
                float totalWeight = 0.0f;

                for (int i = 0; i < maxProbes; ++i) {
                    float weight = nearby[i].first;
                    weight = 1.0f - (weight / maxProbeDistance);
                    weight = std::max(0.0f, weight);

                    SphericalHarmonics blended = SphericalHarmonics::lerp(
                        SphericalHarmonics(), nearby[i].second->diffuseLight, weight);
                    accumulated.add(blended);
                    totalWeight += weight;
                    ++probeCount;
                }

                if (totalWeight > 0.0f) {
                    accumulated.scale(1.0f / totalWeight);
                    diffuseSH = accumulated;
                } else if (maxProbes > 0) {
                    diffuseSH = nearby[0].second->diffuseLight;
                }
            }
        }

        // Fallback: use irradiance volume if no light probes found.
        if (probeCount == 0 && irradianceVolume && irradianceVolume->enabled) {
            diffuseSH = irradianceVolume->sample(position);
            result.usedVolume = true;
        }

        // Evaluate diffuse GI at the surface normal.
        result.diffuseGI = diffuseSH.evaluate(normal);
        result.usedProbes = probeCount;

        // Sample specular GI from reflection probes.
        if (reflectionProbes && !reflectionProbes->empty()) {
            Vec3 reflectDir = reflect(viewDir, normal);
            Vec3 specular(0, 0, 0);
            int reflectCount = 0;

            for (const auto& probe : *reflectionProbes) {
                if (!probe.enabled) continue;
                float dist = (probe.position - position).length();
                if (dist > probe.radius) continue;

                float weight = 1.0f - (dist / probe.radius);
                Vec3 radiance = probe.sampleReflection(reflectDir);
                specular = specular + radiance * weight;
                ++reflectCount;
            }

            if (reflectCount > 0) {
                specular = specular / static_cast<float>(reflectCount);
                result.specularGI = specular;
            }
        }

        // Combine diffuse and specular.
        result.total = result.diffuseGI + result.specularGI;
        return result;
    }

    // Computes the reflection direction: R = 2*(N·V)*N - V.
    static Vec3 reflect(const Vec3& viewDir, const Vec3& normal) {
        float d = normal.dot(viewDir);
        return normal * (2.0f * d) - viewDir;
    }
};

// ============================================================================
// GlobalIlluminationSystem
// ============================================================================
// A high-level system that manages light probes, reflection probes,
// and irradiance volumes, providing a unified API for baking and
// sampling global illumination.
class GlobalIlluminationSystem {
public:
    // All light probes.
    std::vector<LightProbe> lightProbes;

    // All reflection probes.
    std::vector<ReflectionProbe> reflectionProbes;

    // The irradiance volume (optional).
    IrradianceVolume irradianceVolume;

    // The probe baker.
    ProbeBaker baker;

    // The probe sampler.
    ProbeSampler sampler;

    // Whether GI is enabled.
    bool enabled = true;

    // Initializes the sampler to reference the internal probes.
    void initialize() {
        sampler.lightProbes = &lightProbes;
        sampler.reflectionProbes = &reflectionProbes;
        sampler.irradianceVolume = &irradianceVolume;
    }

    // Adds a light probe at a position.
    void addLightProbe(const Vec3& position, float radius = 5.0f) {
        LightProbe probe;
        probe.position = position;
        probe.radius = radius;
        lightProbes.push_back(probe);
    }

    // Adds a reflection probe at a position.
    void addReflectionProbe(const Vec3& position, float radius = 10.0f) {
        ReflectionProbe probe;
        probe.position = position;
        probe.radius = radius;
        reflectionProbes.push_back(probe);
    }

    // Bakes all probes from the given lights.
    void bake(const std::vector<PointLight>& pointLights,
              const std::vector<DirectionalLight>& directionalLights = {},
              const std::vector<SpotLight>& spotLights = {}) {
        if (!enabled) return;

        baker.bake(lightProbes, pointLights, directionalLights, spotLights);

        // Also bake the irradiance volume if it has probes.
        if (irradianceVolume.enabled && irradianceVolume.probes.size() > 0) {
            // Create temporary LightProbes from the volume grid.
            std::vector<LightProbe> volProbes(irradianceVolume.probes.size());
            for (std::size_t i = 0; i < irradianceVolume.probes.size(); ++i) {
                int x = i % irradianceVolume.resolutionX;
                int y = (i / irradianceVolume.resolutionX) % irradianceVolume.resolutionY;
                int z = i / (irradianceVolume.resolutionX * irradianceVolume.resolutionY);
                volProbes[i].position = irradianceVolume.cellPosition(x, y, z);
                volProbes[i].radius = irradianceVolume.cellSize;
            }

            baker.bake(volProbes, pointLights, directionalLights, spotLights);

            // Copy results back to the volume.
            for (std::size_t i = 0; i < irradianceVolume.probes.size(); ++i)
                irradianceVolume.probes[i] = volProbes[i].diffuseLight;
        }
    }

    // Samples the global illumination at a position.
    ProbeSampler::GISample sample(const Vec3& position,
                                   const Vec3& normal,
                                   const Vec3& viewDir) const {
        if (!enabled) return ProbeSampler::GISample{};
        return sampler.sample(position, normal, viewDir);
    }

    // Resizes the irradiance volume.
    void resizeVolume(int x, int y, int z, const Vec3& origin = Vec3(0, 0, 0),
                      float cellSize = 5.0f) {
        irradianceVolume.resize(x, y, z);
        irradianceVolume.origin = origin;
        irradianceVolume.cellSize = cellSize;
    }

    // Number of light probes.
    std::size_t lightProbeCount() const { return lightProbes.size(); }

    // Number of reflection probes.
    std::size_t reflectionProbeCount() const { return reflectionProbes.size(); }
};

} // namespace fm
