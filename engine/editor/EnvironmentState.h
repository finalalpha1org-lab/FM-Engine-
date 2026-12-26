// ============================================================================
// FM Engine — World Environment, Sky, GI & Path Tracing State
// ----------------------------------------------------------------------------
// Godot-style Environment resource + editor tab model tying together:
//   - ProceduralSky / Atmospheric Rayleigh + Mie scattering & Sun/Clouds
//   - Global Illumination (IBL, VoxelGI, SDFGI, Light Probes) & multi-bounce
//   - ReSTIR Path Tracing configuration & denoiser controls
//   - Tone mapping, Bloom, Fog, SSAO & Vignette post-processing
//
// Runs identically in PC C++ and WebAssembly (WebEditor.h).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rendering/Environment.h"
#include "../rendering/GlobalIllumination.h"
#include "../rendering/ProceduralSky.h"
#include "../../shared/Json.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace fm {

struct GIKernelSummary {
    bool baked = false;
    int bounces = 2;
    int sampleCount = 64;
    Vec3 skyAverageRadiance{0.2f, 0.35f, 0.6f};
    Vec3 groundBounceRadiance{0.12f, 0.14f, 0.18f};
    float totalIndirectEnergy = 0.0f;
};

struct WorldEnvironmentSettings {
    // ---- Sky & Direct Sunlight ----
    std::string skyPreset = "studio"; // studio | clear_day | sunset | night | overcast | custom
    float sunElevation = 28.0f;       // degrees [-20 .. 90]
    float sunAzimuth = 145.0f;        // degrees [0 .. 360]
    float sunEnergy = 1.75f;          // directional sunlight intensity [0 .. 10]
    Vec3 sunColor{1.0f, 0.96f, 0.88f};
    Vec3 zenithColor{0.18f, 0.42f, 0.82f};
    Vec3 horizonColor{0.68f, 0.80f, 0.92f};
    Vec3 groundColor{0.11f, 0.12f, 0.15f};
    float rayleigh = 1.6f;
    float mie = 0.005f;
    bool cloudsEnabled = true;
    float cloudCoverage = 0.35f;
    float cloudDensity = 0.45f;
    std::string weatherType = "clear"; // clear | rain | snow | fog | storm
    float weatherIntensity = 0.0f;

    // ---- Global Illumination & Path Tracing ----
    std::string giMode = "ibl";       // disabled | ibl | voxel_gi | sdfgi | path_tracing
    int giBounces = 3;                // [1 .. 8]
    float giIntensity = 1.0f;         // [0 .. 3]
    int ptSamplesPerPixel = 4;        // [1 .. 64]
    bool ptDenoiser = true;
    bool ptTemporalReuse = true;

    // ---- Post-Processing & Tonemapping ----
    std::string tonemap = "aces";     // aces | neutral | agx | reinhard | linear
    float exposure = 1.08f;           // [0.2 .. 3.0]
    float bloomIntensity = 0.25f;     // [0 .. 2.0]
    float bloomThreshold = 0.86f;     // [0 .. 2.0]
    float fogDensity = 0.0f;          // [0 .. 0.08]
    Vec3 fogColor{0.62f, 0.74f, 0.86f};
    bool ssaoEnabled = false;
    float ssaoIntensity = 0.5f;
    float vignette = 0.0f;

    void applyPreset(const std::string& preset) {
        skyPreset = preset.empty() ? "studio" : preset;
        if (skyPreset == "clear_day") {
            sunElevation = 36.0f;
            sunAzimuth = 140.0f;
            sunEnergy = 2.0f;
            sunColor = Vec3(1.0f, 0.96f, 0.90f);
            zenithColor = Vec3(0.18f, 0.45f, 0.86f);
            horizonColor = Vec3(0.72f, 0.84f, 0.95f);
            groundColor = Vec3(0.16f, 0.17f, 0.20f);
            rayleigh = 1.6f;
            mie = 0.005f;
            cloudsEnabled = true;
            cloudCoverage = 0.32f;
            fogDensity = 0.003f;
            fogColor = Vec3(0.65f, 0.78f, 0.90f);
            exposure = 1.06f;
            bloomIntensity = 0.26f;
        } else if (skyPreset == "sunset") {
            sunElevation = 5.0f;
            sunAzimuth = 215.0f;
            sunEnergy = 2.2f;
            sunColor = Vec3(1.0f, 0.62f, 0.32f);
            zenithColor = Vec3(0.14f, 0.18f, 0.38f);
            horizonColor = Vec3(0.95f, 0.52f, 0.30f);
            groundColor = Vec3(0.12f, 0.09f, 0.12f);
            rayleigh = 3.2f;
            mie = 0.015f;
            cloudsEnabled = true;
            cloudCoverage = 0.48f;
            fogDensity = 0.008f;
            fogColor = Vec3(0.78f, 0.49f, 0.41f);
            exposure = 1.02f;
            bloomIntensity = 0.42f;
        } else if (skyPreset == "night") {
            sunElevation = -10.0f;
            sunAzimuth = 65.0f;
            sunEnergy = 0.38f;
            sunColor = Vec3(0.55f, 0.68f, 0.95f);
            zenithColor = Vec3(0.02f, 0.04f, 0.10f);
            horizonColor = Vec3(0.06f, 0.10f, 0.20f);
            groundColor = Vec3(0.02f, 0.02f, 0.04f);
            rayleigh = 0.35f;
            mie = 0.003f;
            cloudsEnabled = true;
            cloudCoverage = 0.22f;
            fogDensity = 0.006f;
            fogColor = Vec3(0.05f, 0.08f, 0.16f);
            exposure = 0.92f;
            bloomIntensity = 0.35f;
        } else if (skyPreset == "overcast") {
            sunElevation = 42.0f;
            sunAzimuth = 120.0f;
            sunEnergy = 1.05f;
            sunColor = Vec3(0.84f, 0.88f, 0.92f);
            zenithColor = Vec3(0.36f, 0.42f, 0.48f);
            horizonColor = Vec3(0.58f, 0.63f, 0.68f);
            groundColor = Vec3(0.18f, 0.20f, 0.22f);
            rayleigh = 0.8f;
            mie = 0.022f;
            cloudsEnabled = true;
            cloudCoverage = 0.85f;
            fogDensity = 0.014f;
            fogColor = Vec3(0.55f, 0.60f, 0.66f);
            exposure = 1.05f;
            bloomIntensity = 0.18f;
        } else {
            // studio dark
            sunElevation = 32.0f;
            sunAzimuth = 145.0f;
            sunEnergy = 1.75f;
            sunColor = Vec3(1.0f, 0.95f, 0.86f);
            zenithColor = Vec3(0.12f, 0.16f, 0.22f);
            horizonColor = Vec3(0.20f, 0.24f, 0.30f);
            groundColor = Vec3(0.09f, 0.10f, 0.12f);
            rayleigh = 1.0f;
            mie = 0.004f;
            cloudsEnabled = false;
            fogDensity = 0.0f;
            fogColor = Vec3(0.14f, 0.16f, 0.21f);
            exposure = 1.08f;
            bloomIntensity = 0.25f;
        }
    }

    // Unit direction pointing FROM scene TOWARD the sun.
    Vec3 sunDirection() const {
        const float elevRad = sunElevation * 0.0174532925f;
        const float azimRad = sunAzimuth * 0.0174532925f;
        const float cosE = std::cos(elevRad);
        return Vec3(
            cosE * std::cos(azimRad),
            std::sin(elevRad),
            cosE * std::sin(azimRad)
        ).normalized();
    }

    // Builds DirectionalLight3D Euler pitch/yaw rotation (degrees, +Z forward) matching sun direction.
    Vec3 directionalLightEulerDeg() const {
        // Light rays point opposite sunDirection (from sun down onto scene).
        return Vec3(-std::max(-85.0f, sunElevation), 90.0f - sunAzimuth, 0.0f);
    }

    // Converts into a headless C++ SkyConfig + Environment + IrradianceMap to compute GI bounce radiance.
    GIKernelSummary evaluateGI() const {
        GIKernelSummary out;
        SkyConfig cfg;
        cfg.zenith = zenithColor;
        cfg.horizon = horizonColor;
        cfg.ground = groundColor;
        cfg.sunDirection = sunDirection();
        cfg.sunColor = sunColor * sunEnergy;
        Environment env(cfg);

        out.skyAverageRadiance = env.averageRadiance(64);
        IrradianceMap irr(env, 6);
        Vec3 upIrr = irr.sample(Vec3(0.0f, 1.0f, 0.0f));
        Vec3 downIrr = irr.sample(Vec3(0.0f, -1.0f, 0.0f));

        // Multi-bounce energy accumulation using albedo ~0.42 diffuse conservation.
        const int bCount = std::max(1, std::min(8, giBounces));
        float bounceGain = 1.0f;
        float r = 0.42f;
        for (int b = 1; b < bCount; ++b) {
            bounceGain += std::pow(r, float(b));
        }
        const float scale = (giMode == "disabled") ? 0.0f : (giIntensity * bounceGain);
        out.groundBounceRadiance = Vec3(
            (upIrr.x * 0.55f + downIrr.x * 0.45f) * scale,
            (upIrr.y * 0.55f + downIrr.y * 0.45f) * scale,
            (upIrr.z * 0.55f + downIrr.z * 0.45f) * scale
        );
        out.totalIndirectEnergy =
            (out.groundBounceRadiance.x + out.groundBounceRadiance.y + out.groundBounceRadiance.z) / 3.0f;
        out.bounces = bCount;
        out.sampleCount = (giMode == "path_tracing") ? (ptSamplesPerPixel * bCount * 16) : 64;
        out.baked = (giMode != "disabled");
        return out;
    }

    struct PathTracingParams {
        int samplesPerPixel = 4;
        int maxBounces = 3;
        bool enableDenoising = true;
        bool enableTemporalReuse = true;
        float exposure = 1.08f;
        Vec3 backgroundColor{0.18f, 0.42f, 0.82f};
    };

    PathTracingParams toPathTracingConfig() const {
        PathTracingParams pt;
        pt.samplesPerPixel = std::max(1, std::min(64, ptSamplesPerPixel));
        pt.maxBounces = std::max(1, std::min(8, giBounces));
        pt.enableDenoising = ptDenoiser;
        pt.enableTemporalReuse = ptTemporalReuse;
        pt.exposure = exposure;
        pt.backgroundColor = zenithColor;
        return pt;
    }

    JsonValue toJsonValue() const {
        auto v3 = [](const Vec3& c) {
            return JsonValue::makeArray({
                JsonValue::makeNumber(c.x),
                JsonValue::makeNumber(c.y),
                JsonValue::makeNumber(c.z),
            });
        };
        return JsonValue::makeObject({
            {"skyPreset", JsonValue::makeString(skyPreset)},
            {"sunElevation", JsonValue::makeNumber(sunElevation)},
            {"sunAzimuth", JsonValue::makeNumber(sunAzimuth)},
            {"sunEnergy", JsonValue::makeNumber(sunEnergy)},
            {"sunColor", v3(sunColor)},
            {"zenithColor", v3(zenithColor)},
            {"horizonColor", v3(horizonColor)},
            {"groundColor", v3(groundColor)},
            {"rayleigh", JsonValue::makeNumber(rayleigh)},
            {"mie", JsonValue::makeNumber(mie)},
            {"cloudsEnabled", JsonValue::makeBool(cloudsEnabled)},
            {"cloudCoverage", JsonValue::makeNumber(cloudCoverage)},
            {"cloudDensity", JsonValue::makeNumber(cloudDensity)},
            {"weatherType", JsonValue::makeString(weatherType)},
            {"weatherIntensity", JsonValue::makeNumber(weatherIntensity)},
            {"giMode", JsonValue::makeString(giMode)},
            {"giBounces", JsonValue::makeNumber(giBounces)},
            {"giIntensity", JsonValue::makeNumber(giIntensity)},
            {"ptSamplesPerPixel", JsonValue::makeNumber(ptSamplesPerPixel)},
            {"ptDenoiser", JsonValue::makeBool(ptDenoiser)},
            {"ptTemporalReuse", JsonValue::makeBool(ptTemporalReuse)},
            {"tonemap", JsonValue::makeString(tonemap)},
            {"exposure", JsonValue::makeNumber(exposure)},
            {"bloomIntensity", JsonValue::makeNumber(bloomIntensity)},
            {"bloomThreshold", JsonValue::makeNumber(bloomThreshold)},
            {"fogDensity", JsonValue::makeNumber(fogDensity)},
            {"fogColor", v3(fogColor)},
            {"ssaoEnabled", JsonValue::makeBool(ssaoEnabled)},
            {"ssaoIntensity", JsonValue::makeNumber(ssaoIntensity)},
            {"vignette", JsonValue::makeNumber(vignette)},
        });
    }

    std::string toJson() const {
        return serializeJson(toJsonValue());
    }

    static bool fromValue(const JsonValue& v, WorldEnvironmentSettings& out) {
        if (v.type() != JsonValue::Type::Object) return false;
        auto s = [&](const char* k, std::string& dst) {
            if (auto* x = v.find(k)) if (x->type() == JsonValue::Type::String) dst = x->asString();
        };
        auto f = [&](const char* k, float& dst) {
            if (auto* x = v.find(k)) if (x->type() == JsonValue::Type::Number && std::isfinite(x->asNumber())) dst = float(x->asNumber());
        };
        auto i = [&](const char* k, int& dst) {
            if (auto* x = v.find(k)) if (x->type() == JsonValue::Type::Number) dst = int(x->asNumber());
        };
        auto b = [&](const char* k, bool& dst) {
            if (auto* x = v.find(k)) if (x->type() == JsonValue::Type::Bool) dst = x->asBool();
        };
        auto v3 = [&](const char* k, Vec3& dst) {
            if (auto* x = v.find(k)) {
                if (x->type() == JsonValue::Type::Array && x->asArray().size() >= 3) {
                    const auto& a = x->asArray();
                    dst = Vec3(float(a[0].asNumber()), float(a[1].asNumber()), float(a[2].asNumber()));
                }
            }
        };
        s("skyPreset", out.skyPreset);
        f("sunElevation", out.sunElevation);
        f("sunAzimuth", out.sunAzimuth);
        f("sunEnergy", out.sunEnergy);
        v3("sunColor", out.sunColor);
        v3("zenithColor", out.zenithColor);
        v3("horizonColor", out.horizonColor);
        v3("groundColor", out.groundColor);
        f("rayleigh", out.rayleigh);
        f("mie", out.mie);
        b("cloudsEnabled", out.cloudsEnabled);
        f("cloudCoverage", out.cloudCoverage);
        f("cloudDensity", out.cloudDensity);
        s("weatherType", out.weatherType);
        f("weatherIntensity", out.weatherIntensity);
        s("giMode", out.giMode);
        i("giBounces", out.giBounces);
        f("giIntensity", out.giIntensity);
        i("ptSamplesPerPixel", out.ptSamplesPerPixel);
        b("ptDenoiser", out.ptDenoiser);
        b("ptTemporalReuse", out.ptTemporalReuse);
        s("tonemap", out.tonemap);
        f("exposure", out.exposure);
        f("bloomIntensity", out.bloomIntensity);
        f("bloomThreshold", out.bloomThreshold);
        f("fogDensity", out.fogDensity);
        v3("fogColor", out.fogColor);
        b("ssaoEnabled", out.ssaoEnabled);
        f("ssaoIntensity", out.ssaoIntensity);
        f("vignette", out.vignette);
        return true;
    }
};

} // namespace fm
