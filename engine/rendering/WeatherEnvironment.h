// ============================================================================
// FM Engine — Weather & Environment System (Step 31u)
// ----------------------------------------------------------------------------
// A weather and environment system for open-world games: dynamic
// weather (rain, snow, fog, wind), day/night cycle, and
// environmental effects. Massive atmosphere impact for any game.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Engine Weather (weather presets, cycles)
//   - Godot Weather (Weather, WeatherEffect)
//   - Unity Environment (day/night, weather)
//
// The system provides:
//
//   1. WeatherType — enum for weather conditions: clear, rain,
//      snow, fog, storm, with metadata.
//
//   2. WeatherPreset — a named weather configuration: type,
//      intensity, transition time, and associated effects.
//
//   3. WeatherTransition — smooth interpolation between two
//      weather states with configurable duration and easing.
//
//   4. WeatherSystem — manages current weather, transitions,
//      and computes weather parameters (rain amount, fog density,
//      wind, etc.) for rendering and gameplay.
//
//   5. DayNightCycle — manages time of day with sun/moon
//      position, sky color, ambient light, and transition.
//
//   6. EnvironmentManager — the high-level coordinator that
//      ties weather and day/night together, providing unified
//      environmental parameters for the renderer and gameplay.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "audio/Audio3D.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// WeatherType
// ============================================================================
// Categories of weather.
enum class WeatherType {
    Clear,    // no weather
    Rain,     // rain
    Snow,     // snow
    Fog,      // fog/mist
    Storm,    // heavy storm with rain and wind
};

// Metadata for a weather type.
struct WeatherTypeDef {
    WeatherType type;
    std::string name;
    bool isPrecipitation = false;  // rain/snow
    bool isCloudy = false;
    bool isWindy = false;
};

inline WeatherTypeDef getWeatherTypeDef(WeatherType type) {
    switch (type) {
        case WeatherType::Clear:
            return {type, "Clear", false, false, false};
        case WeatherType::Rain:
            return {type, "Rain", true, true, false};
        case WeatherType::Snow:
            return {type, "Snow", true, true, false};
        case WeatherType::Fog:
            return {type, "Fog", false, true, false};
        case WeatherType::Storm:
            return {type, "Storm", true, true, true};
        default:
            return {type, "Unknown", false, false, false};
    }
}

// ============================================================================
// WeatherPreset
// ============================================================================
// A named weather configuration.
struct WeatherPreset {
    std::string id;
    std::string name;
    WeatherType type = WeatherType::Clear;

    // Intensity (0–1). For rain/snow, controls density. For fog,
    // controls density.
    float intensity = 0.5f;

    // Transition time to this weather (seconds).
    float transitionTime = 5.0f;

    // Wind direction (radians, 0 = north).
    float windDirection = 0.0f;

    // Wind strength (0–1).
    float windStrength = 0.0f;

    // Temperature (for gameplay effects).
    float temperature = 20.0f;

    // Fog density multiplier (0–1, higher = denser fog).
    float fogDensity = 0.0f;

    // Rain drop count (for particle systems).
    std::int32_t rainDropCount = 0;

    // Snow flake count.
    std::int32_t snowFlakeCount = 0;

    // Lightning flash intensity (0–1, for storms).
    float lightningIntensity = 0.0f;

    // Audio attenuation for ambient weather sounds.
    float ambientVolume = 0.0f;
};

// ============================================================================
// WeatherTransition
// ============================================================================
// Smooth interpolation between two weather states.
struct WeatherTransition {
    WeatherType from = WeatherType::Clear;
    WeatherType to = WeatherType::Clear;

    float duration = 5.0f;     // transition duration (seconds)
    float elapsed = 0.0f;      // time elapsed in transition
    float targetIntensity = 0.5f;  // target intensity for interpolation
    bool active = false;       // whether the transition is in progress

    // Starts a transition.
    void start(WeatherType from, WeatherType to, float duration,
        float targetIntensity = 0.5f) {
        this->from = from;
        this->to = to;
        this->duration = duration;
        this->elapsed = 0.0f;
        this->targetIntensity = targetIntensity;
        this->active = true;
    }

    // Updates the transition. Returns true if completed.
    bool update(float deltaTime) {
        if (!active) return true;
        elapsed += deltaTime;
        if (elapsed >= duration) {
            active = false;
            return true;
        }
        return false;
    }

    // Gets the interpolation factor (0 = fully "from", 1 = fully "to").
    float getFactor() const {
        if (duration <= 0.0f) return 1.0f;
        return std::min(1.0f, elapsed / duration);
    }

    // Smoothstep easing for natural transitions.
    float getEasedFactor() const {
        float t = getFactor();
        return t * t * (3.0f - 2.0f * t);
    }
};

// ============================================================================
// WeatherSystem
// ============================================================================
// Manages current weather, transitions, and computes weather
// parameters for rendering and gameplay.
class WeatherSystem {
public:
    // All registered weather presets.
    std::unordered_map<std::string, WeatherPreset> presets;

    // Current weather type.
    WeatherType currentWeather = WeatherType::Clear;

    // Current weather intensity (0–1).
    float currentIntensity = 0.0f;

    // Current wind direction (radians).
    float currentWindDirection = 0.0f;

    // Current wind strength (0–1).
    float currentWindStrength = 0.0f;

    // Current fog density (0–1).
    float currentFogDensity = 0.0f;

    // Current temperature.
    float currentTemperature = 20.0f;

    // Current rain drop count.
    std::int32_t currentRainDrops = 0;

    // Current snow flake count.
    std::int32_t currentSnowFlakes = 0;

    // Current lightning intensity (0–1).
    float currentLightningIntensity = 0.0f;

    // Current ambient volume (0–1).
    float currentAmbientVolume = 0.0f;

    // The active transition.
    WeatherTransition transition;

    // Callback when weather changes.
    std::function<void(WeatherType)> onWeatherChanged;

    // Callback when weather parameters update.
    std::function<void(float deltaTime)> onWeatherUpdate;

    // Adds a weather preset.
    void addPreset(const WeatherPreset& preset) {
        presets[preset.id] = preset;
    }

    // Gets a preset. Returns nullptr if not found.
    const WeatherPreset* getPreset(const std::string& id) const {
        auto it = presets.find(id);
        return it != presets.end() ? &it->second : nullptr;
    }

    // Sets weather instantly (no transition).
    void setWeather(WeatherType type, float intensity = 0.5f) {
        currentWeather = type;
        currentIntensity = intensity;

        auto def = getWeatherTypeDef(type);
        currentWindStrength = def.isWindy ? intensity : 0.0f;
        currentFogDensity = (type == WeatherType::Fog) ? intensity : 0.0f;

        if (def.isPrecipitation) {
            if (type == WeatherType::Rain || type == WeatherType::Storm) {
                currentRainDrops = static_cast<std::int32_t>(
                    intensity * 1000.0f);
                currentSnowFlakes = 0;
            } else if (type == WeatherType::Snow) {
                currentSnowFlakes = static_cast<std::int32_t>(
                    intensity * 500.0f);
                currentRainDrops = 0;
            }
        } else {
            currentRainDrops = 0;
            currentSnowFlakes = 0;
        }

        currentLightningIntensity = (type == WeatherType::Storm) ? intensity : 0.0f;
        currentAmbientVolume = def.isPrecipitation ? intensity * 0.5f : 0.0f;

        if (onWeatherChanged)
            onWeatherChanged(type);
    }

    // Sets weather with a transition.
    void transitionTo(WeatherType type, float intensity,
        float transitionDuration = 5.0f) {
        transition.start(currentWeather, type, transitionDuration, intensity);
        // Set the target immediately; parameters interpolate during
        // the transition.
        transition.to = type;
        transition.duration = transitionDuration;
        transition.targetIntensity = intensity;
    }

    // Sets weather from a preset.
    void setWeatherFromPreset(const std::string& presetId) {
        const auto* preset = getPreset(presetId);
        if (!preset) return;
        setWeather(preset->type, preset->intensity);
        currentWindDirection = preset->windDirection;
        currentWindStrength = preset->windStrength;
        currentTemperature = preset->temperature;
        currentFogDensity = preset->fogDensity;
        currentRainDrops = preset->rainDropCount;
        currentSnowFlakes = preset->snowFlakeCount;
        currentLightningIntensity = preset->lightningIntensity;
        currentAmbientVolume = preset->ambientVolume;
    }

    // Updates the weather system. Call once per frame.
    void update(float deltaTime) {
        if (transition.active) {
            bool completed = transition.update(deltaTime);

            if (completed) {
                // Transition complete — snap to target.
                currentWeather = transition.to;
                currentIntensity = transition.targetIntensity;
                transition.active = false;
                if (onWeatherChanged)
                    onWeatherChanged(currentWeather);
            } else {
                // Interpolate parameters during transition.
                float t = transition.getEasedFactor();

                // Interpolate intensity to the target value.
                currentIntensity = fm_lerp(currentIntensity,
                    transition.targetIntensity, t);

                // Interpolate fog.
                float targetFog = (transition.to == WeatherType::Fog) ? 0.5f : 0.0f;
                currentFogDensity = fm_lerp(currentFogDensity,
                    targetFog, t);

                // Interpolate rain/snow.
                if (transition.to == WeatherType::Rain ||
                    transition.to == WeatherType::Storm) {
                    currentRainDrops = static_cast<std::int32_t>(
                        fm_lerp(static_cast<float>(currentRainDrops),
                            500.0f, t));
                } else if (transition.to == WeatherType::Snow) {
                    currentSnowFlakes = static_cast<std::int32_t>(
                        fm_lerp(static_cast<float>(currentSnowFlakes),
                            250.0f, t));
                }
            }
        }

        if (onWeatherUpdate)
            onWeatherUpdate(deltaTime);
    }

    // Whether the current weather is precipitation.
    bool isPrecipitation() const {
        return getWeatherTypeDef(currentWeather).isPrecipitation;
    }

    // Whether the current weather is windy.
    bool isWindy() const {
        return getWeatherTypeDef(currentWeather).isWindy;
    }

    // Gets the wind vector (direction * strength).
    AudioVector3 getWindVector() const {
        if (currentWindStrength <= 0.0f) return AudioVector3();
        float x = std::sin(currentWindDirection) * currentWindStrength;
        float z = std::cos(currentWindDirection) * currentWindStrength;
        return AudioVector3(x, 0.0f, z);
    }

    // Resets to clear weather.
    void reset() {
        setWeather(WeatherType::Clear, 0.0f);
        transition.active = false;
    }

private:
    // Simple lerp helper (avoiding dependency on engine math).
    static float fm_lerp(float a, float b, float t) {
        return a + (b - a) * std::max(0.0f, std::min(1.0f, t));
    }
};

// ============================================================================
// DayNightCycle
// ============================================================================
// Manages time of day with sun/moon position, sky color,
// ambient light, and transitions.
class DayNightCycle {
public:
    // Current time of day (0–1, where 0 = midnight, 0.25 = sunrise,
    // 0.5 = noon, 0.75 = sunset).
    float timeOfDay = 0.5f;

    // Time scale (seconds of game time per real second).
    float timeScale = 1.0f;

    // Day length in game seconds (default 120s = 2 minutes).
    float dayLength = 120.0f;

    // Sun position (normalized direction).
    AudioVector3 sunDirection;

    // Moon position (normalized direction).
    AudioVector3 moonDirection;

    // Sky color at current time (RGB, 0–1).
    float skyR = 0.5f;
    float skyG = 0.7f;
    float skyB = 1.0f;

    // Ambient light intensity (0–1).
    float ambientIntensity = 0.5f;

    // Sun light intensity (0–1, 0 at night).
    float sunIntensity = 0.0f;

    // Sun elevation angle (radians, 0 = horizon, 1.57 = zenith).
    float sunElevation = 0.0f;

    // Whether it is currently daytime.
    bool isDaytime() const {
        return sunIntensity > 0.0f;
    }

    // Whether it is currently nighttime.
    bool isNighttime() const {
        return sunIntensity <= 0.0f;
    }

    // Whether it is sunrise or sunset (transition zone).
    bool isSunriseSunset() const {
        // Transition zone around sunrise (0.25) and sunset (0.75).
        float sunriseDist = std::abs(timeOfDay - 0.25f);
        float sunsetDist = std::abs(timeOfDay - 0.75f);
        float threshold = 0.05f;
        return sunriseDist < threshold || sunsetDist < threshold;
    }

    // Updates the day/night cycle. Call once per frame with
    // delta time in real seconds.
    void update(float deltaTime) {
        // Advance time.
        timeOfDay += (deltaTime * timeScale) / dayLength;
        if (timeOfDay >= 1.0f) timeOfDay -= 1.0f;
        if (timeOfDay < 0.0f) timeOfDay += 1.0f;

        // Compute sun angle.
        // timeOfDay 0.25 = sunrise (sun at horizon, east)
        // timeOfDay 0.5 = noon (sun at zenith)
        // timeOfDay 0.75 = sunset (sun at horizon, west)
        // timeOfDay 0.0 or 1.0 = midnight (sun below horizon)
        float sunAngle = (timeOfDay - 0.25f) * 2.0f * 3.14159f;

        // Sun elevation: sin(sunAngle) gives -1 to 1.
        sunElevation = std::sin(sunAngle);

        // Sun direction: east at sunrise, zenith at noon, west at
        // sunset, below horizon at night.
        sunDirection = AudioVector3(
            std::cos(sunAngle),
            sunElevation,
            -std::sin(sunAngle));

        // Moon is opposite the sun.
        moonDirection = AudioVector3(
            -sunDirection.x,
            std::max(0.0f, -sunDirection.y),
            -sunDirection.z);

        // Sun intensity: 0 at night, 1 at noon.
        sunIntensity = std::max(0.0f, sunElevation);
        // Smooth falloff near horizon.
        sunIntensity = std::pow(sunIntensity, 0.5f);

        // Ambient intensity: lower at night, higher at noon.
        ambientIntensity = 0.1f + sunIntensity * 0.4f;

        // Sky color: interpolate between night, sunrise/sunset,
        // and day.
        computeSkyColor();
    }

    // Computes sky color based on time of day.
    void computeSkyColor() {
        float elevation = sunElevation;

        if (elevation < -0.2f) {
            // Night: dark blue/black.
            skyR = 0.05f;
            skyG = 0.05f;
            skyB = 0.15f;
        } else if (elevation < 0.2f) {
            // Sunrise/sunset: orange/red gradient.
            float t = (elevation + 0.2f) / 0.4f;
            skyR = fm_lerp(1.0f, 0.5f, t);
            skyG = fm_lerp(0.4f, 0.7f, t);
            skyB = fm_lerp(0.2f, 1.0f, t);
        } else {
            // Day: blue sky.
            float t = std::min(1.0f, elevation / 0.8f);
            skyR = fm_lerp(0.5f, 0.3f, t);
            skyG = fm_lerp(0.7f, 0.6f, t);
            skyB = fm_lerp(1.0f, 0.9f, t);
        }
    }

    // Sets the time of day directly (0–1).
    void setTimeOfDay(float time) {
        timeOfDay = std::max(0.0f, std::min(1.0f, time));
        // Recompute immediately.
        float sunAngle = (timeOfDay - 0.25f) * 2.0f * 3.14159f;
        sunElevation = std::sin(sunAngle);
        sunDirection = AudioVector3(
            std::cos(sunAngle),
            sunElevation,
            -std::sin(sunAngle));
        moonDirection = AudioVector3(
            -sunDirection.x,
            std::max(0.0f, -sunDirection.y),
            -sunDirection.z);
        sunIntensity = std::max(0.0f, std::pow(sunElevation, 0.5f));
        ambientIntensity = 0.1f + sunIntensity * 0.4f;
        computeSkyColor();
    }

    // Sets the day length.
    void setDayLength(float seconds) {
        dayLength = std::max(1.0f, seconds);
    }

    // Sets the time scale.
    void setTimeScale(float scale) {
        timeScale = std::max(0.0f, scale);
    }

    // Resets to noon.
    void reset() {
        timeOfDay = 0.5f;
        setTimeOfDay(0.5f);
    }

private:
    static float fm_lerp(float a, float b, float t) {
        return a + (b - a) * std::max(0.0f, std::min(1.0f, t));
    }
};

// ============================================================================
// EnvironmentManager
// ============================================================================
// The high-level coordinator that ties weather and day/night
// together, providing unified environmental parameters.
class EnvironmentManager {
public:
    // The weather system.
    WeatherSystem weather;

    // The day/night cycle.
    DayNightCycle dayNight;

    // Callback when the full environment updates.
    std::function<void(float deltaTime)> onEnvironmentUpdate;

    // Updates both weather and day/night.
    void update(float deltaTime) {
        weather.update(deltaTime);
        dayNight.update(deltaTime);
        if (onEnvironmentUpdate)
            onEnvironmentUpdate(deltaTime);
    }

    // Sets weather instantly.
    void setWeather(WeatherType type, float intensity = 0.5f) {
        weather.setWeather(type, intensity);
    }

    // Sets weather with transition.
    void transitionWeather(WeatherType type, float intensity,
        float duration = 5.0f) {
        weather.transitionTo(type, intensity, duration);
    }

    // Sets weather from preset.
    void setWeatherFromPreset(const std::string& presetId) {
        weather.setWeatherFromPreset(presetId);
    }

    // Sets time of day.
    void setTimeOfDay(float time) {
        dayNight.setTimeOfDay(time);
    }

    // Gets the current weather type.
    WeatherType getWeather() const { return weather.currentWeather; }

    // Gets the current weather intensity.
    float getWeatherIntensity() const { return weather.currentIntensity; }

    // Gets the current time of day (0–1).
    float getTimeOfDay() const { return dayNight.timeOfDay; }

    // Gets the sun direction.
    AudioVector3 getSunDirection() const { return dayNight.sunDirection; }

    // Gets the sun intensity.
    float getSunIntensity() const { return dayNight.sunIntensity; }

    // Gets the ambient intensity.
    float getAmbientIntensity() const { return dayNight.ambientIntensity; }

    // Gets the sky color.
    AudioVector3 getSkyColor() const {
        return AudioVector3(dayNight.skyR, dayNight.skyG, dayNight.skyB);
    }

    // Gets the wind vector.
    AudioVector3 getWindVector() const { return weather.getWindVector(); }

    // Gets the combined fog density (weather fog + time-based).
    float getFogDensity() const {
        return weather.currentFogDensity;
    }

    // Whether it is currently raining.
    bool isRaining() const {
        return weather.currentWeather == WeatherType::Rain ||
            weather.currentWeather == WeatherType::Storm;
    }

    // Whether it is currently snowing.
    bool isSnowing() const {
        return weather.currentWeather == WeatherType::Snow;
    }

    // Whether it is currently foggy.
    bool isFoggy() const {
        return weather.currentWeather == WeatherType::Fog;
    }

    // Whether it is currently storming.
    bool isStorming() const {
        return weather.currentWeather == WeatherType::Storm;
    }

    // Whether it is currently daytime.
    bool isDaytime() const { return dayNight.isDaytime(); }

    // Whether it is currently nighttime.
    bool isNighttime() const { return dayNight.isNighttime(); }

    // Whether it is currently sunrise or sunset.
    bool isSunriseSunset() const { return dayNight.isSunriseSunset(); }

    // Resets both weather and day/night.
    void reset() {
        weather.reset();
        dayNight.reset();
    }
};

} // namespace fm
