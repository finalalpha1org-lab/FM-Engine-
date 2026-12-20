// ============================================================================
// FM Engine — ProceduralSky Implementation (Step 27y)
// ============================================================================

#include "rendering/ProceduralSky.h"

#include <algorithm>

namespace fm {

// ============================================================================
// ProceduralSky — direction utilities
// ============================================================================

float ProceduralSky::elevationAngle(const Vec3& dir) {
    return std::asin(std::clamp(dir.y, -1.0f, 1.0f));
}

float ProceduralSky::azimuthAngle(const Vec3& dir) {
    return std::atan2(dir.z, dir.x);
}

float ProceduralSky::angleBetween(const Vec3& a, const Vec3& b) {
    float dot = std::clamp(a.dot(b), -1.0f, 1.0f);
    return std::acos(dot);
}

Vec3 ProceduralSky::normalize(const Vec3& v) {
    float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len < 1e-8f) return Vec3(0.0f, 0.0f, 0.0f);
    return Vec3(v.x / len, v.y / len, v.z / len);
}

// ============================================================================
// ProceduralSky — optical depth
// ============================================================================

float ProceduralSky::rayleighOpticalDepth(float elevation) const {
    // Optical depth increases as we look through more atmosphere
    // (lower elevation = longer path through atmosphere).
    // Uses the scale height and the zenith angle.
    float zenithAngle = std::acos(std::clamp(elevation, -1.0f, 1.0f));
    float cosZenith = std::cos(zenithAngle);

    // Approximate optical depth using Chapman's approximation.
    // For a horizontal atmosphere: optical depth = 1 / cos(zenith)
    // but only above the horizon. Below horizon, use a large value.
    if (elevation < 0.0f) {
        // Below horizon — atmosphere is opaque.
        return 10.0f;
    }

    // Chapman function approximation.
    float secZenith = 1.0f / std::max(cosZenith, 0.001f);
    return std::min(secZenith, 40.0f);
}

float ProceduralSky::mieOpticalDepth(float elevation) const {
    if (elevation < 0.0f) return 10.0f;
    float zenithAngle = std::acos(std::clamp(elevation, -1.0f, 1.0f));
    float cosZenith = std::cos(zenithAngle);
    float secZenith = 1.0f / std::max(cosZenith, 0.001f);
    return std::min(secZenith, 40.0f);
}

// ============================================================================
// ProceduralSky — star generation
// ============================================================================

void ProceduralSky::generateStars() const {
    if (starsGenerated_) return;
    starsGenerated_ = true;

    const int count = params_.stars.starCount;
    const float phi = 3.0f * 1.61803398875f;  // golden angle

    stars_.clear();
    stars_.reserve(count);

    for (int i = 0; i < count; ++i) {
        // Fibonacci sphere for uniform distribution.
        float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / count;
        float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
        float theta = phi * static_cast<float>(i);

        Star star;
        star.direction = Vec3(std::cos(theta) * r, y, std::sin(theta) * r);

        // Random brightness (some stars brighter).
        float brightness = 0.3f + static_cast<float>(i % 10) / 10.0f * 0.7f;
        if (i % 37 == 0) brightness = 1.0f;  // occasional bright star
        star.brightness = brightness * params_.stars.starBrightness;
        star.size = params_.stars.starSize * (0.5f + brightness * 0.5f);

        stars_.push_back(star);
    }
}

// ============================================================================
// ProceduralSky — cloud noise
// ============================================================================

float ProceduralSky::cloudNoise(float x, float y, float seed) {
    // Simple hash-based pseudo-noise.
    float nx = std::sin(x * 12.9898f + y * 78.233f + seed) * 43758.5453f;
    float ny = std::sin(y * 12.9898f + x * 78.233f - seed) * 43758.5453f;
    float nx2 = std::sin(nx * 12.9898f + ny * 78.233f) * 43758.5453f;
    float result = nx2 - std::floor(nx2);
    return result;
}

float ProceduralSky::cloudDensityAt(const Vec3& dir) const {
    if (!params_.clouds.enabled) return 0.0f;

    // Sample the cloud layer at the direction's projected position.
    float elev = elevationAngle(dir);
    if (elev < 0.01f) return 0.0f;  // no clouds below horizon

    float az = azimuthAngle(dir);
    float scale = params_.clouds.scale;
    float sx = az * scale;
    float sy = elev * scale * 2.0f;

    // Multi-octave noise.
    float noise = 0.0f;
    float amp = 1.0f;
    float freq = 1.0f;
    for (int oct = 0; oct < 3; ++oct) {
        noise += cloudNoise(sx * freq, sy * freq,
                            params_.clouds.seed + oct * 17.0f) * amp;
        amp *= 0.5f;
        freq *= 2.0f;
    }
    noise = std::clamp(noise / 1.75f, 0.0f, 1.0f);

    // Threshold for cloud coverage.
    float threshold = 1.0f - params_.clouds.density;
    float density = std::max(0.0f, (noise - threshold) /
                                  std::max(1.0f - threshold, 0.01f));

    return density;
}

// ============================================================================
// ProceduralSky — sampling
// ============================================================================

Vec3 ProceduralSky::sampleAtmosphere(const Vec3& dir) const {
    Vec3 d = normalize(dir);
    float elev = elevationAngle(d);

    if (elev < 0.0f) {
        // Below horizon — atmosphere contributes to ground haze.
        return params_.ground.color * 0.1f;
    }

    float rayleighDepth = rayleighOpticalDepth(elev);
    float mieDepth = mieOpticalDepth(elev);

    // Rayleigh scattering — blue sky.
    Vec3 rayleigh(params_.atmosphere.rayleigh.x * rayleighDepth,
                  params_.atmosphere.rayleigh.y * rayleighDepth,
                  params_.atmosphere.rayleigh.z * rayleighDepth);

    // Mie scattering — white/haze.
    Vec3 mie(params_.atmosphere.mie.x * mieDepth,
             params_.atmosphere.mie.y * mieDepth,
             params_.atmosphere.mie.z * mieDepth);

    // Sun direction for phase function.
    float cosAngle = std::clamp(d.dot(params_.sun.direction), -1.0f, 1.0f);

    // Rayleigh phase: (1 + cos^2(theta)) / 2
    float rayleighPhase = (1.0f + cosAngle * cosAngle) * 0.5f;

    // Mie phase: Henyey-Greenstein.
    float g = params_.atmosphere.mieDirectionalG;
    float miePhase = (1.0f - g * g) /
        (4.0f * 3.14159265f * std::pow(1.0f + g * g - 2.0f * g * cosAngle, 1.5f) + 1e-8f);

    Vec3 rayleighContribution = Vec3(rayleigh.x * rayleighPhase,
                                     rayleigh.y * rayleighPhase,
                                     rayleigh.z * rayleighPhase);
    Vec3 mieContribution = Vec3(mie.x * miePhase,
                                mie.y * miePhase,
                                mie.z * miePhase);

    // Combine.
    Vec3 atmosphere = rayleighContribution + mieContribution;

    // Boost brightness for visible effect (atmosphere params are tiny).
    atmosphere = atmosphere * 50000.0f;

    // Fade in at horizon.
    float horizonFade = std::clamp(elev * 5.0f, 0.0f, 1.0f);
    Vec3 horizonColor = params_.ground.color * 0.3f;
    atmosphere = Vec3(
        atmosphere.x * horizonFade + horizonColor.x * (1.0f - horizonFade),
        atmosphere.y * horizonFade + horizonColor.y * (1.0f - horizonFade),
        atmosphere.z * horizonFade + horizonColor.z * (1.0f - horizonFade));

    return atmosphere;
}

Vec3 ProceduralSky::sampleSun(const Vec3& dir) const {
    Vec3 d = normalize(dir);
    float ang = angleBetween(d, params_.sun.direction);

    if (ang < params_.sun.angularRadius) {
        // Inside the sun disk — full intensity.
        float falloff = 1.0f - ang / params_.sun.angularRadius;
        falloff = std::pow(falloff, 0.5f);
        return Vec3(params_.sun.color.x * params_.sun.intensity * falloff,
                    params_.sun.color.y * params_.sun.intensity * falloff,
                    params_.sun.color.z * params_.sun.intensity * falloff);
    }

    if (ang < params_.sun.angularRadius + params_.sun.glowRadius) {
        // Sun glow halo.
        float glowDist = ang - params_.sun.angularRadius;
        float glowFactor = 1.0f - glowDist / params_.sun.glowRadius;
        glowFactor = std::pow(glowFactor, 2.0f);
        return Vec3(params_.sun.color.x * params_.sun.glowIntensity * glowFactor,
                    params_.sun.color.y * params_.sun.glowIntensity * glowFactor,
                    params_.sun.color.z * params_.sun.glowIntensity * glowFactor);
    }

    return Vec3(0.0f, 0.0f, 0.0f);
}

Vec3 ProceduralSky::sampleMoon(const Vec3& dir) const {
    Vec3 d = normalize(dir);
    float ang = angleBetween(d, params_.moon.direction);

    if (ang < params_.moon.angularRadius) {
        float falloff = 1.0f - ang / params_.moon.angularRadius;
        falloff = std::pow(falloff, 0.5f);
        return Vec3(params_.moon.color.x * params_.moon.intensity * falloff,
                    params_.moon.color.y * params_.moon.intensity * falloff,
                    params_.moon.color.z * params_.moon.intensity * falloff);
    }

    if (ang < params_.moon.angularRadius + params_.moon.glowRadius) {
        float glowDist = ang - params_.moon.angularRadius;
        float glowFactor = 1.0f - glowDist / params_.moon.glowRadius;
        glowFactor = std::pow(glowFactor, 2.0f);
        return Vec3(params_.moon.color.x * params_.moon.glowIntensity * glowFactor,
                    params_.moon.color.y * params_.moon.glowIntensity * glowFactor,
                    params_.moon.color.z * params_.moon.glowIntensity * glowFactor);
    }

    return Vec3(0.0f, 0.0f, 0.0f);
}

Vec3 ProceduralSky::sampleStars(const Vec3& dir) const {
    if (!params_.stars.enabled) return Vec3(0.0f, 0.0f, 0.0f);

    generateStars();
    Vec3 d = normalize(dir);

    // Check all stars for proximity.
    Vec3 best(0.0f, 0.0f, 0.0f);
    for (const auto& star : stars_) {
        float ang = angleBetween(d, star.direction);
        if (ang < star.size) {
            float brightness = star.brightness * (1.0f - ang / star.size);
            best = Vec3(
                params_.stars.starColor.x * brightness,
                params_.stars.starColor.y * brightness,
                params_.stars.starColor.z * brightness);
        }
    }

    // Stars only visible at night (sun below horizon).
    float sunElev = sunElevation();
    if (sunElev > -0.1f) {
        // Fade stars out as sun rises.
        float fade = std::clamp(-sunElev * 10.0f, 0.0f, 1.0f);
        best = Vec3(best.x * fade, best.y * fade, best.z * fade);
    }

    return best;
}

Vec3 ProceduralSky::sampleClouds(const Vec3& dir) const {
    if (!params_.clouds.enabled) return Vec3(0.0f, 0.0f, 0.0f);

    Vec3 d = normalize(dir);
    float elev = elevationAngle(d);

    if (elev < 0.01f) return Vec3(0.0f, 0.0f, 0.0f);

    float density = cloudDensityAt(d);
    if (density <= 0.0f) return Vec3(0.0f, 0.0f, 0.0f);

    // Base cloud color, tinted by sun.
    Vec3 sunTint = params_.clouds.sunTint;
    float sunElev = sunElevation();
    float sunFactor = std::clamp((sunElev + 0.2f) * 2.0f, 0.0f, 1.0f);

    Vec3 cloudColor = Vec3(
        params_.clouds.coverage.x * (0.5f + sunTint.x * sunFactor * 0.5f),
        params_.clouds.coverage.y * (0.5f + sunTint.y * sunFactor * 0.5f),
        params_.clouds.coverage.z * (0.5f + sunTint.z * sunFactor * 0.5f));

    return Vec3(cloudColor.x * density,
                cloudColor.y * density,
                cloudColor.z * density);
}

Vec3 ProceduralSky::sampleGround(const Vec3& dir) const {
    Vec3 d = normalize(dir);
    float elev = elevationAngle(d);

    if (elev > 0.0f) return Vec3(0.0f, 0.0f, 0.0f);

    // Below horizon — ground color.
    return params_.ground.color;
}

SkySample ProceduralSky::sample(const Vec3& direction) const {
    SkySample result;

    Vec3 d = normalize(direction);

    result.atmosphere = sampleAtmosphere(d);
    result.sunContribution = sampleSun(d);
    result.moonContribution = sampleMoon(d);
    result.starContribution = sampleStars(d);
    result.cloudContribution = sampleClouds(d);
    result.radiance = Vec3(
        result.atmosphere.x + result.sunContribution.x +
            result.moonContribution.x + result.starContribution.x +
            result.cloudContribution.x,
        result.atmosphere.y + result.sunContribution.y +
            result.moonContribution.y + result.starContribution.y +
            result.cloudContribution.y,
        result.atmosphere.z + result.sunContribution.z +
            result.moonContribution.z + result.starContribution.z +
            result.cloudContribution.z);

    result.hasSun = result.sunContribution.x > 0.01f ||
                    result.sunContribution.y > 0.01f ||
                    result.sunContribution.z > 0.01f;
    result.hasMoon = result.moonContribution.x > 0.01f ||
                     result.moonContribution.y > 0.01f ||
                     result.moonContribution.z > 0.01f;
    result.hasStar = result.starContribution.x > 0.01f ||
                     result.starContribution.y > 0.01f ||
                     result.starContribution.z > 0.01f;
    result.hasCloud = result.cloudContribution.x > 0.01f ||
                      result.cloudContribution.y > 0.01f ||
                      result.cloudContribution.z > 0.01f;

    return result;
}

// ============================================================================
// ProceduralSky — visibility checks
// ============================================================================

bool ProceduralSky::isSunVisible(const Vec3& dir) const {
    return angleBetween(normalize(dir), params_.sun.direction)
           < params_.sun.angularRadius;
}

bool ProceduralSky::isMoonVisible(const Vec3& dir) const {
    return angleBetween(normalize(dir), params_.moon.direction)
           < params_.moon.angularRadius;
}

float ProceduralSky::sunElevation() const {
    return elevationAngle(params_.sun.direction);
}

float ProceduralSky::moonElevation() const {
    return elevationAngle(params_.moon.direction);
}

bool ProceduralSky::isDaytime() const {
    return sunElevation() > 0.0f;
}

bool ProceduralSky::isNighttime() const {
    return sunElevation() < 0.0f;
}

Vec3 ProceduralSky::averageRadiance(int samples) const {
    Vec3 sum(0.0f, 0.0f, 0.0f);
    float phi = 3.0f * 1.61803398875f;

    for (int i = 0; i < samples; ++i) {
        float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / samples;
        float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
        float theta = phi * static_cast<float>(i);
        Vec3 dir(std::cos(theta) * r, y, std::sin(theta) * r);
        SkySample s = sample(dir);
        sum = Vec3(sum.x + s.radiance.x,
                   sum.y + s.radiance.y,
                   sum.z + s.radiance.z);
    }

    return Vec3(sum.x / samples, sum.y / samples, sum.z / samples);
}

// ============================================================================
// ProceduralSky — presets
// ============================================================================

void ProceduralSky::applyClearDay() {
    SkyParams p;
    p.sun.direction = ProceduralSky::normalize(Vec3(0.0f, 0.7f, 0.7f));
    p.sun.color = Vec3(1.0f, 0.98f, 0.95f);
    p.sun.intensity = 1.2f;
    p.sun.glowIntensity = 0.3f;
    p.moon.direction = Vec3(0.0f, -0.5f, -1.0f);
    p.moon.intensity = 0.0f;
    p.stars.enabled = false;
    p.clouds.enabled = false;
    p.atmosphere.rayleigh = Vec3(5.5e-6f, 13.0e-6f, 33.0e-6f);
    p.atmosphere.mie = Vec3(3.3e-5f, 3.3e-5f, 3.3e-5f);
    p.ground.color = Vec3(0.15f, 0.18f, 0.12f);
    params_ = p;
    starsGenerated_ = false;
}

void ProceduralSky::applySunset() {
    SkyParams p;
    p.sun.direction = Vec3(1.0f, 0.15f, 0.0f);
    p.sun.color = Vec3(1.0f, 0.4f, 0.1f);
    p.sun.intensity = 1.5f;
    p.sun.glowRadius = 0.3f;
    p.sun.glowIntensity = 0.8f;
    p.moon.direction = Vec3(0.0f, 0.3f, -1.0f);
    p.moon.intensity = 0.1f;
    p.stars.enabled = false;
    p.clouds.enabled = true;
    p.clouds.coverage = Vec3(0.8f, 0.4f, 0.2f);
    p.clouds.density = 0.6f;
    p.clouds.sunTint = Vec3(1.0f, 0.3f, 0.05f);
    p.atmosphere.rayleigh = Vec3(8.0e-6f, 18.0e-6f, 48.0e-6f);
    p.atmosphere.mie = Vec3(5.0e-5f, 4.0e-5f, 3.0e-5f);
    p.ground.color = Vec3(0.1f, 0.08f, 0.06f);
    params_ = p;
    starsGenerated_ = false;
}

void ProceduralSky::applyNight() {
    SkyParams p;
    p.sun.direction = Vec3(0.0f, -1.0f, 0.0f);
    p.sun.intensity = 0.0f;
    p.sun.glowIntensity = 0.0f;
    p.moon.direction = Vec3(0.0f, 0.8f, 0.6f);
    p.moon.color = Vec3(0.7f, 0.75f, 1.0f);
    p.moon.intensity = 0.4f;
    p.moon.glowIntensity = 0.15f;
    p.stars.enabled = true;
    p.stars.starCount = 3000;
    p.stars.starBrightness = 1.0f;
    p.clouds.enabled = true;
    p.clouds.coverage = Vec3(0.1f, 0.12f, 0.15f);
    p.clouds.density = 0.4f;
    p.atmosphere.rayleigh = Vec3(2.0e-6f, 4.0e-6f, 10.0e-6f);
    p.atmosphere.mie = Vec3(1.0e-5f, 1.0e-5f, 1.0e-5f);
    p.ground.color = Vec3(0.02f, 0.02f, 0.04f);
    params_ = p;
    starsGenerated_ = false;
}

void ProceduralSky::applyFoggy() {
    SkyParams p;
    p.sun.direction = Vec3(0.0f, 0.5f, 0.8f);
    p.sun.color = Vec3(0.9f, 0.92f, 0.9f);
    p.sun.intensity = 0.5f;
    p.sun.glowRadius = 0.5f;
    p.sun.glowIntensity = 0.3f;
    p.moon.direction = Vec3(0.0f, -0.5f, -1.0f);
    p.moon.intensity = 0.0f;
    p.stars.enabled = false;
    p.clouds.enabled = true;
    p.clouds.coverage = Vec3(0.7f, 0.72f, 0.7f);
    p.clouds.density = 0.9f;
    p.clouds.sunTint = Vec3(0.9f, 0.92f, 0.95f);
    p.atmosphere.rayleigh = Vec3(1.0e-5f, 1.2e-5f, 1.4e-5f);
    p.atmosphere.mie = Vec3(1.0e-4f, 1.0e-4f, 1.0e-4f);
    p.ground.color = Vec3(0.4f, 0.42f, 0.4f);
    params_ = p;
    starsGenerated_ = false;
}

// ============================================================================
// SkyTimeOfDay
// ============================================================================

void SkyTimeOfDay::setTime(float hours) {
    time_ = hours;
    if (time_ < 0.0f) time_ += 24.0f;
    time_ = std::fmod(time_, 24.0f);
}

void SkyTimeOfDay::advance(float hours) {
    if (!paused_) setTime(time_ + hours);
}

TimeOfDay SkyTimeOfDay::hoursToTimeOfDay(float hours) {
    hours = std::fmod(hours, 24.0f);
    if (hours < 0.0f) hours += 24.0f;

    if (hours < 5.0f) return TimeOfDay::Night;
    if (hours < 7.0f) return TimeOfDay::Sunrise;
    if (hours < 9.0f) return TimeOfDay::Morning;
    if (hours < 13.0f) return TimeOfDay::Noon;
    if (hours < 17.0f) return TimeOfDay::Afternoon;
    if (hours < 19.0f) return TimeOfDay::Sunset;
    if (hours < 21.0f) return TimeOfDay::Evening;
    return TimeOfDay::Night;
}

TimeOfDay SkyTimeOfDay::currentTimeOfDay() const {
    return hoursToTimeOfDay(time_);
}

float SkyTimeOfDay::timeOfDayToHours(TimeOfDay tod) {
    switch (tod) {
        case TimeOfDay::Midnight: return 0.0f;
        case TimeOfDay::Sunrise:  return 6.0f;
        case TimeOfDay::Morning:  return 8.0f;
        case TimeOfDay::Noon:     return 12.0f;
        case TimeOfDay::Afternoon: return 15.0f;
        case TimeOfDay::Sunset:   return 18.0f;
        case TimeOfDay::Evening:  return 20.0f;
        case TimeOfDay::Night:    return 22.0f;
    }
    return 12.0f;
}

Vec3 SkyTimeOfDay::sunDirection() const {
    // Convert time to an angle around the Y axis.
    // 6h = sunrise (sun at +X horizon), 12h = noon (sun at +Y zenith),
    // 18h = sunset (sun at -X horizon), 0h = midnight (sun at -Y nadir).
    float angle = (time_ - 6.0f) / 24.0f * 2.0f * 3.14159265f;
    // Sun path: rises in +X, arcs through +Y, sets in -X.
    float sunY = std::sin(angle);
    float sunX = std::cos(angle);
    return ProceduralSky::normalize(Vec3(sunX, sunY, 0.0f));
}

Vec3 SkyTimeOfDay::moonDirection() const {
    // Moon is opposite the sun, offset slightly.
    Vec3 sun = sunDirection();
    return ProceduralSky::normalize(Vec3(-sun.x, -sun.y, sun.z));
}

float SkyTimeOfDay::sunElevation() const {
    return ProceduralSky::elevationAngle(sunDirection());
}

float SkyTimeOfDay::moonElevation() const {
    return ProceduralSky::elevationAngle(moonDirection());
}

void SkyTimeOfDay::updateSky(ProceduralSky& sky) const {
    SunParams sun = sky.params().sun;
    sun.direction = sunDirection();

    // Sun intensity fades in/out near horizon.
    float elev = sunElevation();
    float intensity = std::clamp((elev + 0.1f) * 5.0f, 0.0f, 1.0f);
    sun.intensity = intensity * sky.params().sun.intensity;

    // Sun color shifts to orange/red near horizon.
    if (elev < 0.2f && elev > -0.2f) {
        float t = std::clamp((0.2f - elev) / 0.4f, 0.0f, 1.0f);
        sun.color = Vec3(
            sky.params().sun.color.x,
            sky.params().sun.color.y * (1.0f - t * 0.4f),
            sky.params().sun.color.z * (1.0f - t * 0.5f));
    } else {
        sun.color = sky.params().sun.color;
    }

    sky.setSun(sun);

    // Moon.
    MoonParams moon = sky.params().moon;
    moon.direction = moonDirection();
    float moonElev = moonElevation();
    float moonIntensity = std::clamp((moonElev + 0.1f) * 5.0f, 0.0f, 1.0f);
    moon.intensity = moonIntensity * sky.params().moon.intensity;
    sky.setMoon(moon);
}

void SkyTimeOfDay::setToSunrise() { setTime(6.0f); }
void SkyTimeOfDay::setToNoon()   { setTime(12.0f); }
void SkyTimeOfDay::setToSunset() { setTime(18.0f); }
void SkyTimeOfDay::setToMidnight() { setTime(0.0f); }

} // namespace fm
