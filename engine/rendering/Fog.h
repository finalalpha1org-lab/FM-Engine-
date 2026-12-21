// ============================================================================
// FM Engine — Rendering: Fog System (Step 27i)
// ----------------------------------------------------------------------------
// Atmospheric fog for depth cueing and scene atmosphere. Supports
// linear and exponential fog models with configurable color, density,
// and distance parameters. Designed to be sampled per-fragment in
// shaders via a FogUniforms struct.
//
//   FogType         — enum: Linear, Exponential, ExponentialSquared.
//   FogUniforms     — uniform data for shaders (type, color, params).
//   Fog             — a fog instance with type, color, params, and
//                      the compute function for fog factor.
//
// No engine systems are modified — this is a new rendering-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <cmath>

#include "core/Math.h"

namespace fm {

// ============================================================================
// FogType — fog model enumeration
// ============================================================================

enum class FogType {
    Linear,             // Linear: factor = (end - dist) / (end - start)
    Exponential,        // Exp:    factor = exp(-density * dist)
    ExponentialSquared  // Exp2:  factor = exp(-(density * dist)^2)
};

// ============================================================================
// FogUniforms — shader-ready fog uniform data
// ============================================================================

// A struct that can be uploaded to shader uniforms. Contains all
// fog parameters in a flat layout suitable for UBO or push constants.
struct FogUniforms {
    std::uint32_t type = 0;       // FogType as integer
    fm::Vec4 color{0.8f, 0.8f, 0.9f, 1.0f};  // fog color (rgb + padding)
    fm::Vec4 params{0.0f, 1.0f, 0.0f, 0.0f}; // fog parameters

    // params layout by type:
    //   Linear: params.x = start, params.y = end
    //   Exp:    params.x = density
    //   Exp2:   params.x = density

    std::uint32_t padding1 = 0;
    std::uint32_t padding2 = 0;
    std::uint32_t padding3 = 0;
};

// ============================================================================
// Fog — a fog instance
// ============================================================================

// A fog instance that computes fog factors for fragments based on
// distance. Supports all three fog models with configurable color
// and parameters.
class Fog {
public:
    Fog() = default;

    explicit Fog(FogType type) : type_(type) {}

    // ---- Type ----

    FogType type() const { return type_; }
    void setType(FogType type) { type_ = type; }

    // ---- Color ----

    fm::Vec3 color() const { return color_; }
    void setColor(const fm::Vec3& color) { color_ = color; }
    void setColor(float r, float g, float b) { color_ = fm::Vec3(r, g, b); }

    // ---- Parameters ----

    // For Linear fog: sets the start and end distances.
    void setLinearRange(float start, float end) {
        linearStart_ = start;
        linearEnd_ = end;
    }

    float linearStart() const { return linearStart_; }
    float linearEnd() const { return linearEnd_; }

    // For Exponential / ExponentialSquared fog: sets the density.
    void setDensity(float density) { density_ = density; }
    float density() const { return density_; }

    // ---- Defaults ----

    static Fog linear() {
        Fog f(FogType::Linear);
        f.setLinearRange(10.0f, 100.0f);
        return f;
    }

    static Fog exponential() {
        Fog f(FogType::Exponential);
        f.setDensity(0.02f);
        return f;
    }

    static Fog exponentialSquared() {
        Fog f(FogType::ExponentialSquared);
        f.setDensity(0.02f);
        return f;
    }

    // ---- Computation ----

    // Computes the fog factor for a given distance. Returns a value in
    // [0, 1] where 0 = no fog (close), 1 = full fog (far).
    float computeFactor(float distance) const {
        switch (type_) {
            case FogType::Linear: {
                float range = linearEnd_ - linearStart_;
                if (range <= 0.0f) return 1.0f;
                float f = (distance - linearStart_) / range;
                return fm::clamp(f, 0.0f, 1.0f);
            }
            case FogType::Exponential: {
                return 1.0f - std::exp(-density_ * distance);
            }
            case FogType::ExponentialSquared: {
                float d = density_ * distance;
                return 1.0f - std::exp(-d * d);
            }
        }
        return 0.0f;
    }

    // Returns the fogged color for a fragment at the given distance.
    // Mixes the original color toward the fog color using the factor.
    fm::Vec3 applyFog(const fm::Vec3& fragmentColor, float distance) const {
        float factor = computeFactor(distance);
        // factor = 0 means no fog (fragment visible), 1 = full fog.
        // result = fragmentColor * (1 - factor) + fogColor * factor
        return fragmentColor * (1.0f - factor) + color_ * factor;
    }

    // Returns the fogged alpha for a fragment at the given distance.
    // Fades alpha toward 0 at maximum fog distance.
    float applyAlpha(float fragmentAlpha, float distance) const {
        float factor = computeFactor(distance);
        // factor = 0 means no fog (alpha preserved), 1 = full fog (alpha 0).
        return fragmentAlpha * (1.0f - factor);
    }

    // ---- Uniforms ----

    // Packs the fog state into FogUniforms for shader upload.
    FogUniforms toUniforms() const {
        FogUniforms u;
        u.type = static_cast<std::uint32_t>(type_);
        u.color = fm::Vec4(color_.x, color_.y, color_.z, 1.0f);

        switch (type_) {
            case FogType::Linear:
                u.params = fm::Vec4(linearStart_, linearEnd_, 0.0f, 0.0f);
                break;
            case FogType::Exponential:
            case FogType::ExponentialSquared:
                u.params = fm::Vec4(density_, 0.0f, 0.0f, 0.0f);
                break;
        }
        return u;
    }

    // ---- Enable/disable ----

    bool enabled() const { return enabled_; }
    void setEnabled(bool enabled) { enabled_ = enabled; }

private:
    FogType type_ = FogType::Linear;
    fm::Vec3 color_{0.8f, 0.8f, 0.9f};
    float linearStart_ = 10.0f;
    float linearEnd_ = 100.0f;
    float density_ = 0.02f;
    bool enabled_ = true;
};

} // namespace fm
