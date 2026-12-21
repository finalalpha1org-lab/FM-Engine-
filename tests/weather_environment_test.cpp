// ============================================================================
// FM Engine — Weather & Environment System Tests (Step 31u)
// ----------------------------------------------------------------------------
// Tests for WeatherType, WeatherPreset, WeatherTransition,
// WeatherSystem, DayNightCycle, and EnvironmentManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "rendering/WeatherEnvironment.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

using fm::WeatherType;
using fm::WeatherPreset;
using fm::WeatherTransition;
using fm::WeatherSystem;
using fm::DayNightCycle;
using fm::EnvironmentManager;
using fm::AudioVector3;

// ============================================================================
// WeatherType
// ============================================================================
static void test_weather_type() {
    std::printf("-- WeatherType --\n");

    auto clear = fm::getWeatherTypeDef(WeatherType::Clear);
    CHECK(clear.type == WeatherType::Clear);
    CHECK(clear.name == "Clear");
    CHECK(!clear.isPrecipitation);
    CHECK(!clear.isCloudy);
    CHECK(!clear.isWindy);

    auto rain = fm::getWeatherTypeDef(WeatherType::Rain);
    CHECK(rain.isPrecipitation);
    CHECK(rain.isCloudy);
    CHECK(!rain.isWindy);

    auto snow = fm::getWeatherTypeDef(WeatherType::Snow);
    CHECK(snow.isPrecipitation);
    CHECK(snow.isCloudy);

    auto fog = fm::getWeatherTypeDef(WeatherType::Fog);
    CHECK(!fog.isPrecipitation);
    CHECK(fog.isCloudy);

    auto storm = fm::getWeatherTypeDef(WeatherType::Storm);
    CHECK(storm.isPrecipitation);
    CHECK(storm.isCloudy);
    CHECK(storm.isWindy);
}

// ============================================================================
// WeatherPreset
// ============================================================================
static void test_weather_preset() {
    std::printf("-- WeatherPreset --\n");

    WeatherPreset rainPreset;
    rainPreset.id = "heavy_rain";
    rainPreset.name = "Heavy Rain";
    rainPreset.type = WeatherType::Rain;
    rainPreset.intensity = 0.8f;
    rainPreset.transitionTime = 3.0f;
    rainPreset.windDirection = 1.57f;  // east
    rainPreset.windStrength = 0.3f;
    rainPreset.rainDropCount = 800;
    rainPreset.ambientVolume = 0.4f;

    WeatherSystem sys;
    sys.addPreset(rainPreset);

    CHECK(sys.getPreset("heavy_rain") != nullptr);
    CHECK(sys.getPreset("nonexistent") == nullptr);

    // Apply preset.
    sys.setWeatherFromPreset("heavy_rain");
    CHECK(sys.currentWeather == WeatherType::Rain);
    CHECK_NEAR(sys.currentIntensity, 0.8f, 0.001f);
    CHECK_NEAR(sys.currentWindDirection, 1.57f, 0.001f);
    CHECK_NEAR(sys.currentWindStrength, 0.3f, 0.001f);
    CHECK(sys.currentRainDrops == 800);
    CHECK_NEAR(sys.currentAmbientVolume, 0.4f, 0.001f);
}

// ============================================================================
// WeatherTransition
// ============================================================================
static void test_weather_transition() {
    std::printf("-- WeatherTransition --\n");

    WeatherTransition trans;
    CHECK(!trans.active);

    // Start transition.
    trans.start(WeatherType::Clear, WeatherType::Rain, 5.0f);
    CHECK(trans.active);
    CHECK_NEAR(trans.getFactor(), 0.0f, 0.001f);
    CHECK_NEAR(trans.getEasedFactor(), 0.0f, 0.001f);

    // Update halfway.
    trans.update(2.5f);
    CHECK_NEAR(trans.getFactor(), 0.5f, 0.001f);
    CHECK_NEAR(trans.getEasedFactor(), 0.5f, 0.01f);  // smoothstep

    // Update to completion.
    bool completed = trans.update(2.5f);
    CHECK(completed);
    CHECK(!trans.active);
    CHECK_NEAR(trans.getFactor(), 1.0f, 0.001f);
}

// ============================================================================
// WeatherSystem: set and update
// ============================================================================
static void test_weather_system_set() {
    std::printf("-- WeatherSystem: Set --\n");

    WeatherSystem sys;

    // Set rain.
    sys.setWeather(WeatherType::Rain, 0.7f);
    CHECK(sys.currentWeather == WeatherType::Rain);
    CHECK_NEAR(sys.currentIntensity, 0.7f, 0.001f);
    CHECK(sys.isPrecipitation());
    CHECK(sys.currentRainDrops > 0);
    CHECK(sys.currentSnowFlakes == 0);

    // Set snow.
    sys.setWeather(WeatherType::Snow, 0.5f);
    CHECK(sys.currentWeather == WeatherType::Snow);
    CHECK(sys.currentSnowFlakes > 0);
    CHECK(sys.currentRainDrops == 0);

    // Set fog.
    sys.setWeather(WeatherType::Fog, 0.8f);
    CHECK(sys.currentWeather == WeatherType::Fog);
    CHECK_NEAR(sys.currentFogDensity, 0.8f, 0.001f);
    CHECK(!sys.isPrecipitation());

    // Set storm.
    sys.setWeather(WeatherType::Storm, 0.9f);
    CHECK(sys.currentWeather == WeatherType::Storm);
    CHECK(sys.isWindy());
    CHECK_NEAR(sys.currentLightningIntensity, 0.9f, 0.001f);
    CHECK(sys.currentRainDrops > 0);

    // Set clear.
    sys.setWeather(WeatherType::Clear, 0.0f);
    CHECK(sys.currentWeather == WeatherType::Clear);
    CHECK_NEAR(sys.currentIntensity, 0.0f, 0.001f);
    CHECK(sys.currentRainDrops == 0);
    CHECK(sys.currentSnowFlakes == 0);
}

// ============================================================================
// WeatherSystem: wind vector
// ============================================================================
static void test_weather_wind() {
    std::printf("-- WeatherSystem: Wind --\n");

    WeatherSystem sys;

    // No wind with clear weather.
    sys.setWeather(WeatherType::Clear, 0.0f);
    auto wind = sys.getWindVector();
    CHECK_NEAR(wind.length(), 0.0f, 0.001f);

    // Set storm with wind.
    sys.currentWindDirection = 0.0f;  // north
    sys.currentWindStrength = 0.5f;
    wind = sys.getWindVector();
    CHECK_NEAR(wind.x, 0.0f, 0.001f);
    CHECK_NEAR(wind.z, 0.5f, 0.001f);

    // Wind from east.
    sys.currentWindDirection = 1.5708f;  // 90 degrees = east
    sys.currentWindStrength = 0.5f;
    wind = sys.getWindVector();
    CHECK_NEAR(wind.x, 0.5f, 0.001f);
    CHECK_NEAR(wind.z, 0.0f, 0.001f);
}

// ============================================================================
// WeatherSystem: transition
// ============================================================================
static void test_weather_system_transition() {
    std::printf("-- WeatherSystem: Transition --\n");

    WeatherSystem sys;
    std::vector<WeatherType> changes;
    sys.onWeatherChanged = [&](WeatherType type) {
        changes.push_back(type);
    };

    // Start with clear.
    sys.setWeather(WeatherType::Clear, 0.0f);

    // Transition to rain.
    sys.transitionTo(WeatherType::Rain, 0.6f, 4.0f);
    CHECK(sys.transition.active);

    // Update 2 seconds — halfway.
    sys.update(2.0f);
    CHECK(sys.transition.active);
    CHECK_NEAR(sys.currentIntensity, 0.3f, 0.1f);  // roughly halfway

    // Update remaining 2 seconds — transition complete.
    sys.update(2.0f);
    CHECK(!sys.transition.active);
    CHECK(sys.currentWeather == WeatherType::Rain);
}

// ============================================================================
// DayNightCycle: time of day
// ============================================================================
static void test_daynight_basic() {
    std::printf("-- DayNightCycle: Basic --\n");

    DayNightCycle cycle;
    cycle.setTimeScale(0.0f);  // don't advance time automatically

    // Set to noon.
    cycle.setTimeOfDay(0.5f);
    CHECK(cycle.isDaytime());
    CHECK(!cycle.isNighttime());
    CHECK_NEAR(cycle.sunIntensity, 1.0f, 0.01f);
    CHECK_NEAR(cycle.sunElevation, 1.0f, 0.01f);

    // Set to midnight.
    cycle.setTimeOfDay(0.0f);
    CHECK(cycle.isNighttime());
    CHECK(!cycle.isDaytime());
    CHECK_NEAR(cycle.sunIntensity, 0.0f, 0.001f);

    // Set to sunrise.
    cycle.setTimeOfDay(0.25f);
    CHECK_NEAR(cycle.sunElevation, 0.0f, 0.01f);  // at horizon
    CHECK_NEAR(cycle.sunIntensity, 0.0f, 0.01f);  // just at horizon

    // Set to sunset.
    cycle.setTimeOfDay(0.75f);
    CHECK_NEAR(cycle.sunElevation, 0.0f, 0.01f);
}

// ============================================================================
// DayNightCycle: sun direction
// ============================================================================
static void test_daynight_sun_direction() {
    std::printf("-- DayNightCycle: Sun Direction --\n");

    DayNightCycle cycle;
    cycle.setTimeScale(0.0f);

    // Noon: sun should be straight up (zenith).
    cycle.setTimeOfDay(0.5f);
    CHECK_NEAR(cycle.sunDirection.y, 1.0f, 0.01f);

    // Sunrise: sun should be at horizon, east.
    cycle.setTimeOfDay(0.25f);
    CHECK_NEAR(cycle.sunDirection.y, 0.0f, 0.01f);
    // Sun should be roughly on the x axis (east).
    CHECK(std::abs(cycle.sunDirection.x) > 0.5f);

    // Sunset: sun at horizon, west.
    cycle.setTimeOfDay(0.75f);
    CHECK_NEAR(cycle.sunDirection.y, 0.0f, 0.01f);

    // Moon direction is opposite sun at night.
    cycle.setTimeOfDay(0.0f);
    CHECK_NEAR(cycle.moonDirection.y, 1.0f, 0.01f);  // moon up at midnight
}

// ============================================================================
// DayNightCycle: sky color
// ============================================================================
static void test_daynight_sky_color() {
    std::printf("-- DayNightCycle: Sky Color --\n");

    DayNightCycle cycle;
    cycle.setTimeScale(0.0f);

    // Night: dark blue.
    cycle.setTimeOfDay(0.0f);
    CHECK(cycle.skyB > cycle.skyR);  // blue dominant
    CHECK(cycle.skyR < 0.2f);  // dark

    // Noon: blue sky.
    cycle.setTimeOfDay(0.5f);
    CHECK(cycle.skyB > cycle.skyR);  // blue dominant
    CHECK(cycle.skyB > cycle.skyG);

    // Sunrise: warm colors.
    cycle.setTimeOfDay(0.25f);
    CHECK(cycle.skyR > cycle.skyB);  // red/orange dominant
}

// ============================================================================
// DayNightCycle: update and day length
// ============================================================================
static void test_daynight_update() {
    std::printf("-- DayNightCycle: Update --\n");

    DayNightCycle cycle;
    cycle.setDayLength(100.0f);  // 100 seconds per day
    cycle.setTimeScale(1.0f);

    // Start at noon.
    cycle.setTimeOfDay(0.5f);
    float startTime = cycle.timeOfDay;

    // Advance 25 seconds — should be 0.25 through the day.
    cycle.update(25.0f);
    CHECK_NEAR(cycle.timeOfDay, 0.75f, 0.01f);

    // Advance 50 seconds — should wrap past midnight to 0.25.
    cycle.update(50.0f);
    // timeOfDay should wrap around (0.75 + 0.5 = 1.25 → 0.25).
    CHECK_NEAR(cycle.timeOfDay, 0.25f, 0.01f);
}

// ============================================================================
// EnvironmentManager: basic
// ============================================================================
static void test_env_manager_basic() {
    std::printf("-- EnvironmentManager: Basic --\n");

    EnvironmentManager env;

    // Set weather and time.
    env.setWeather(WeatherType::Rain, 0.6f);
    env.setTimeOfDay(0.5f);

    CHECK(env.getWeather() == WeatherType::Rain);
    CHECK_NEAR(env.getWeatherIntensity(), 0.6f, 0.001f);
    CHECK_NEAR(env.getTimeOfDay(), 0.5f, 0.001f);
    CHECK(env.isRaining());
    CHECK(env.isDaytime());

    // Change weather.
    env.setWeather(WeatherType::Snow, 0.5f);
    CHECK(env.isSnowing());
    CHECK(!env.isRaining());

    // Change time to night.
    env.setTimeOfDay(0.0f);
    CHECK(env.isNighttime());
    CHECK(!env.isDaytime());
}

// ============================================================================
// EnvironmentManager: update
// ============================================================================
static void test_env_manager_update() {
    std::printf("-- EnvironmentManager: Update --\n");

    EnvironmentManager env;

    // Set to noon, clear weather, fast time.
    env.setWeather(WeatherType::Clear, 0.0f);
    env.setTimeOfDay(0.5f);
    env.dayNight.setTimeScale(10.0f);
    env.dayNight.setDayLength(100.0f);

    // Update 5 seconds — time advances 50 game seconds = half day.
    env.update(5.0f);

    // Should be near midnight (0.5 + 0.5 = 1.0 → 0.0).
    CHECK(env.getTimeOfDay() < 0.1f || env.getTimeOfDay() > 0.9f);

    // Sun intensity should vary during the day.
    CHECK(env.getSunIntensity() >= 0.0f && env.getSunIntensity() <= 1.0f);
}

// ============================================================================
// EnvironmentManager: weather transitions
// ============================================================================
static void test_env_manager_transitions() {
    std::printf("-- EnvironmentManager: Transitions --\n");

    EnvironmentManager env;
    env.setWeather(WeatherType::Clear, 0.0f);

    // Transition to storm.
    env.transitionWeather(WeatherType::Storm, 0.8f, 4.0f);
    CHECK(env.weather.transition.active);

    // Update half the transition time.
    env.update(2.0f);
    CHECK(env.weather.transition.active);
    CHECK(env.isStorming() || env.weather.currentIntensity > 0.0f);

    // Complete the transition.
    env.update(2.0f);
    CHECK(!env.weather.transition.active);
    CHECK(env.getWeather() == WeatherType::Storm);
    CHECK(env.isStorming());
}

// ============================================================================
// Integration: full environment scenario
// ============================================================================
static void test_integration_scenario() {
    std::printf("-- Integration: Environment Scenario --\n");

    EnvironmentManager env;

    // Set up weather presets.
    WeatherPreset clearPreset;
    clearPreset.id = "clear";
    clearPreset.name = "Clear";
    clearPreset.type = WeatherType::Clear;
    env.weather.addPreset(clearPreset);

    WeatherPreset rainPreset;
    rainPreset.id = "rain";
    rainPreset.name = "Rain";
    rainPreset.type = WeatherType::Rain;
    rainPreset.intensity = 0.7f;
    rainPreset.rainDropCount = 700;
    rainPreset.ambientVolume = 0.35f;
    env.weather.addPreset(rainPreset);

    WeatherPreset fogPreset;
    fogPreset.id = "fog";
    fogPreset.name = "Fog";
    fogPreset.type = WeatherType::Fog;
    fogPreset.intensity = 0.9f;
    fogPreset.fogDensity = 0.9f;
    env.weather.addPreset(fogPreset);

    // Start: clear day.
    env.setWeatherFromPreset("clear");
    env.setTimeOfDay(0.5f);
    env.dayNight.setTimeScale(2.0f);
    env.dayNight.setDayLength(200.0f);

    CHECK(env.getWeather() == WeatherType::Clear);
    CHECK(env.isDaytime());
    CHECK_NEAR(env.getSunIntensity(), 1.0f, 0.01f);

    // Transition to rain.
    env.transitionWeather(WeatherType::Rain, 0.7f, 3.0f);
    env.update(3.0f);
    CHECK(env.isRaining());
    CHECK_NEAR(env.getWeatherIntensity(), 0.7f, 0.1f);

    // Advance time to sunset.
    env.setTimeOfDay(0.75f);
    CHECK(env.isSunriseSunset() || !env.isDaytime());
    CHECK_NEAR(env.getSunIntensity(), 0.0f, 0.1f);

    // Transition to fog at night.
    env.transitionWeather(WeatherType::Fog, 0.9f, 3.0f);
    env.update(3.0f);
    CHECK(env.isFoggy());
    CHECK(env.isNighttime());

    // Advance to sunrise.
    env.setTimeOfDay(0.25f);
    CHECK(env.isSunriseSunset());

    // Clear weather at sunrise.
    env.setWeather(WeatherType::Clear, 0.0f);
    CHECK(!env.isRaining());
    CHECK(!env.isFoggy());

    // Verify sky color transitions.
    auto sky = env.getSkyColor();
    CHECK(sky.x >= 0.0f && sky.x <= 1.0f);
    CHECK(sky.y >= 0.0f && sky.y <= 1.0f);
    CHECK(sky.z >= 0.0f && sky.z <= 1.0f);
}

int main() {
    std::printf("=== Weather & Environment System Tests (Step 31u) ===\n\n");

    test_weather_type();
    test_weather_preset();
    test_weather_transition();
    test_weather_system_set();
    test_weather_wind();
    test_weather_system_transition();
    test_daynight_basic();
    test_daynight_sun_direction();
    test_daynight_sky_color();
    test_daynight_update();
    test_env_manager_basic();
    test_env_manager_update();
    test_env_manager_transitions();
    test_integration_scenario();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
