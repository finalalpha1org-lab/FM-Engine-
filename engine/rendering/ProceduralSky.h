// ============================================================================
// FM Engine — ProceduralSky System (Step 27y)
// ----------------------------------------------------------------------------
// A full atmospheric sky rendering system: physically-based sky dome
// with Rayleigh/Mie scattering, sun and moon disks with glow, a star
// field, procedural cloud layers, and time-of-day transitions.
// Ported from Godot's ProceduralSky (MIT licensed).
//
//   SkyParams         — all configurable parameters (colors, sun/moon
//                       properties, cloud settings, scattering)
//   ProceduralSky     — the sky renderer: samples the sky dome in any
//                       direction, computes sun/moon, stars, clouds
//                       and atmospheric scattering
//   SkyTimeOfDay      — time-of-day state machine: sunrise, noon,
//                       sunset, night, with smooth transitions
//
// The system is pure CPU-side: it computes radiance values for any
// direction, ready for the renderer to sample or bake into a cubemap.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include "core/Math.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// SkyParams — all configurable sky parameters
// ============================================================================

// Physically-based atmosphere scattering parameters.
struct AtmosphereParams {
    // Rayleigh scattering coefficients (blue sky color).
    // Rayleigh scattering is stronger at shorter wavelengths.
    Vec3 rayleigh{5.5e-6f, 13.0e-6f, 33.0e-6f};
    // Mie scattering coefficients (sun glow / haze).
    // Mie scattering is wavelength-independent (white).
    Vec3 mie{3.3e-5f, 3.3e-5f, 3.3e-5f};
    // Sun/Mie directional asymmetry (0 = isotropic, 1 = forward).
    float mieDirectionalG = 0.8f;

    // Atmosphere scale height and depth.
    float scaleHeight = 8500.0f;     // meters
    float atmosphereDepth = 10000.0f;  // meters
};

// Sun disk parameters.
struct SunParams {
    Vec3   direction{0.0f, 1.0f, 0.0f};  // unit vector toward sun
    Vec3   color{1.0f, 0.95f, 0.8f};    // sun radiance color
    float  angularRadius = 0.04f;       // sun disk half-angle (radians)
    float  intensity = 1.0f;           // sun intensity multiplier
    float  glowRadius = 0.15f;         // glow falloff radius (radians)
    float  glowIntensity = 0.5f;       // glow intensity
};

// Moon disk parameters.
struct MoonParams {
    Vec3   direction{0.0f, 0.5f, -1.0f};  // unit vector toward moon
    Vec3   color{0.8f, 0.85f, 1.0f};    // moon radiance color
    float  angularRadius = 0.02f;       // moon disk half-angle (radians)
    float  intensity = 0.3f;            // moon intensity
    float  glowRadius = 0.1f;           // glow falloff radius
    float  glowIntensity = 0.2f;        // glow intensity
};

// Star field parameters.
struct StarParams {
    bool   enabled = true;
    int    starCount = 2000;           // number of stars
    float  starSize = 0.003f;          // star angular size
    float  starBrightness = 1.0f;      // overall brightness
    Vec3   starColor{0.8f, 0.85f, 1.0f};  // star tint
};

// Cloud layer parameters.
struct CloudParams {
    bool   enabled = true;
    Vec3   coverage{0.5f, 0.5f, 0.5f};   // cloud coverage tint
    float  density = 0.5f;              // cloud density
    float  scale = 1.0f;                // cloud texture scale
    float  speed = 0.001f;              // cloud drift speed
    float  seed = 0.0f;                  // noise seed
    Vec3   sunTint{1.0f, 0.95f, 0.8f};  // how clouds react to sun
};

// Ground color (below horizon).
struct GroundParams {
    Vec3   color{0.1f, 0.1f, 0.12f};
    float  height = -100.0f;            // ground height (meters)
};

// All sky parameters combined.
struct SkyParams {
    AtmosphereParams atmosphere;
    SunParams        sun;
    MoonParams       moon;
    StarParams       stars;
    CloudParams      clouds;
    GroundParams     ground;
};

// ============================================================================
// SkySample — a sample of the sky at a given direction
// ============================================================================

// A complete sample of the sky in a given direction: the full radiance
// including atmosphere, sun, moon, stars, and clouds.
struct SkySample {
    Vec3  radiance{0.0f, 0.0f, 0.0f};   // total radiance (linear RGB)
    Vec3  atmosphere{0.0f, 0.0f, 0.0f}; // atmosphere scattering contribution
    Vec3  sunContribution{0.0f, 0.0f, 0.0f};
    Vec3  moonContribution{0.0f, 0.0f, 0.0f};
    Vec3  starContribution{0.0f, 0.0f, 0.0f};
    Vec3  cloudContribution{0.0f, 0.0f, 0.0f};
    bool  hasSun = false;
    bool  hasMoon = false;
    bool  hasStar = false;
    bool  hasCloud = false;
};

// ============================================================================
// ProceduralSky — the sky renderer
// ============================================================================

// A procedural sky dome. Computes atmospheric scattering, sun, moon,
// stars, and clouds for any world direction. Pure CPU-side, ready for
// the renderer to sample.
class ProceduralSky {
public:
    ProceduralSky() = default;

    // ---- Parameters ----

    SkyParams& params() { return params_; }
    const SkyParams& params() const { return params_; }

    void setAtmosphere(const AtmosphereParams& a) { params_.atmosphere = a; }
    void setSun(const SunParams& s) { params_.sun = s; }
    void setMoon(const MoonParams& m) { params_.moon = m; }
    void setStars(const StarParams& s) { params_.stars = s; }
    void setClouds(const CloudParams& c) { params_.clouds = c; }
    void setGround(const GroundParams& g) { params_.ground = g; }

    // ---- Direction utilities ----

    // Elevation angle in radians (0 = horizon, +PI/2 = zenith,
    // -PI/2 = nadir).
    static float elevationAngle(const Vec3& dir);

    // Azimuth angle in radians [0, 2*PI).
    static float azimuthAngle(const Vec3& dir);

    // Angle between two unit vectors in radians.
    static float angleBetween(const Vec3& a, const Vec3& b);

    // Normalizes a vector (returns zero vector for degenerate input).
    static Vec3 normalize(const Vec3& v);

    // ---- Sampling ----

    // Samples the complete sky in a given direction (unit vector).
    // Returns the full SkySample with all contributions.
    SkySample sample(const Vec3& direction) const;

    // Samples just the atmosphere scattering in a direction.
    Vec3 sampleAtmosphere(const Vec3& dir) const;

    // Samples just the sun contribution in a direction.
    Vec3 sampleSun(const Vec3& dir) const;

    // Samples just the moon contribution in a direction.
    Vec3 sampleMoon(const Vec3& dir) const;

    // Samples just the star contribution in a direction.
    Vec3 sampleStars(const Vec3& dir) const;

    // Samples just the cloud contribution in a direction.
    Vec3 sampleClouds(const Vec3& dir) const;

    // Samples the ground color in a direction (below horizon).
    Vec3 sampleGround(const Vec3& dir) const;

    // ---- Utilities ----

    // Checks if a direction points at the sun (within angular radius).
    bool isSunVisible(const Vec3& dir) const;

    // Checks if a direction points at the moon (within angular radius).
    bool isMoonVisible(const Vec3& dir) const;

    // Computes the sun's current elevation (0 = horizon, +90 = zenith).
    float sunElevation() const;

    // Computes the moon's current elevation.
    float moonElevation() const;

    // Whether it is currently daytime (sun above horizon).
    bool isDaytime() const;

    // Whether it is currently nighttime (sun below horizon).
    bool isNighttime() const;

    // Average sky radiance (useful for ambient lighting).
    Vec3 averageRadiance(int samples = 64) const;

    // ---- Default presets ----

    // Applies a "clear day" preset.
    void applyClearDay();

    // Applies a "sunset" preset.
    void applySunset();

    // Applies a "night" preset.
    void applyNight();

    // Applies a "foggy" preset.
    void applyFoggy();

    // ---- Cloud noise ----

    // Computes a simple hash-based noise for cloud simulation.
    // Returns a value in [0, 1].
    static float cloudNoise(float x, float y, float seed);

    // Samples cloud density at a world direction. Returns [0, 1].
    float cloudDensityAt(const Vec3& dir) const;

private:
    SkyParams params_;

    // Internal: computes Rayleigh scattering optical depth.
    float rayleighOpticalDepth(float elevation) const;

    // Internal: computes Mie scattering optical depth.
    float mieOpticalDepth(float elevation) const;

    // Internal: generates star positions (Fibonacci sphere).
    // Called lazily on first star sample.
    void generateStars() const;

    // Internal: star positions (unit vectors) and brightness.
    struct Star {
        Vec3  direction;
        float brightness;
        float size;
    };
    mutable std::vector<Star> stars_;
    mutable bool starsGenerated_ = false;
};

// ============================================================================
// SkyTimeOfDay — time-of-day state machine
// ============================================================================

// Represents a time of day as an angle (0 = midnight, PI = noon).
enum class TimeOfDay {
    Midnight,
    Sunrise,
    Morning,
    Noon,
    Afternoon,
    Sunset,
    Evening,
    Night,
};

// Time-of-day state machine: manages the sun/moon positions based on
// a time value (0-24 hours) and provides smooth transitions.
class SkyTimeOfDay {
public:
    SkyTimeOfDay() = default;

    // ---- Time control ----

    // Sets the time in hours (0 = midnight, 12 = noon).
    void setTime(float hours);

    // Gets the current time in hours (0-24).
    float time() const { return time_; }

    // Advances time by the given number of hours.
    void advance(float hours);

    // Pauses/resumes time progression.
    void setPaused(bool paused) { paused_ = paused; }
    bool isPaused() const { return paused_; }

    // ---- Time of day detection ----

    // Returns the current time of day category.
    TimeOfDay currentTimeOfDay() const;

    // Converts hours to a TimeOfDay enum.
    static TimeOfDay hoursToTimeOfDay(float hours);

    // Converts a TimeOfDay enum to representative hours.
    static float timeOfDayToHours(TimeOfDay tod);

    // ---- Sky integration ----

    // Updates a ProceduralSky's sun/moon directions based on the
    // current time. The sun rises in +X, passes through zenith at
    // noon, and sets in -X.
    void updateSky(ProceduralSky& sky) const;

    // ---- Sun/moon positions ----

    // Returns the sun direction for the current time (unit vector).
    Vec3 sunDirection() const;

    // Returns the moon direction for the current time (unit vector).
    Vec3 moonDirection() const;

    // Sun elevation angle (radians). Negative = below horizon.
    float sunElevation() const;

    // Moon elevation angle (radians).
    float moonElevation() const;

    // ---- Presets ----

    // Sets time to a specific preset.
    void setToSunrise();
    void setToNoon();
    void setToSunset();
    void setToMidnight();

private:
    float time_ = 12.0f;  // default noon
    bool  paused_ = false;
};

} // namespace fm
