// ============================================================================
// FM Engine — ProceduralSky Test (Step 27y)
// ----------------------------------------------------------------------------
// Tests SkyParams, ProceduralSky, and SkyTimeOfDay: direction utilities,
// atmospheric sampling, sun/moon/stars/clouds, presets, time-of-day
// transitions, and visibility checks.
// ============================================================================

#include "rendering/ProceduralSky.h"

#include <cmath>
#include <cstdio>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;
static const float EPS_LARGE = 0.01f;

// ---- Direction utilities ----

static void test_elevation_angle() {
    SECTION("ProceduralSky: Elevation Angle");
    CHECK(std::fabs(fm::ProceduralSky::elevationAngle(fm::Vec3(0, 1, 0)) -
                    1.5708f) < EPS_LARGE, "Zenith elevation = PI/2");
    CHECK(std::fabs(fm::ProceduralSky::elevationAngle(fm::Vec3(1, 0, 0)) -
                    0.0f) < EPS, "Horizon elevation = 0");
    CHECK(std::fabs(fm::ProceduralSky::elevationAngle(fm::Vec3(0, -1, 0)) +
                    1.5708f) < EPS_LARGE, "Nadir elevation = -PI/2");
}

static void test_azimuth_angle() {
    SECTION("ProceduralSky: Azimuth Angle");
    CHECK(std::fabs(fm::ProceduralSky::azimuthAngle(fm::Vec3(1, 0, 0)) -
                    0.0f) < EPS, "Azimuth +X = 0");
    CHECK(std::fabs(fm::ProceduralSky::azimuthAngle(fm::Vec3(0, 0, 1)) -
                    1.5708f) < EPS_LARGE, "Azimuth +Z = PI/2");
    CHECK(std::fabs(fm::ProceduralSky::azimuthAngle(fm::Vec3(-1, 0, 0)) -
                    3.14159265f) < EPS_LARGE, "Azimuth -X = PI");
}

static void test_angle_between() {
    SECTION("ProceduralSky: Angle Between");
    CHECK(std::fabs(fm::ProceduralSky::angleBetween(fm::Vec3(1, 0, 0),
                        fm::Vec3(1, 0, 0))) < EPS, "Same direction = 0");
    CHECK(std::fabs(fm::ProceduralSky::angleBetween(fm::Vec3(1, 0, 0),
                        fm::Vec3(0, 1, 0)) - 1.5708f) < EPS_LARGE,
          "Perpendicular = PI/2");
    CHECK(std::fabs(fm::ProceduralSky::angleBetween(fm::Vec3(1, 0, 0),
                        fm::Vec3(-1, 0, 0)) - 3.14159265f) < EPS_LARGE,
          "Opposite = PI");
}

static void test_normalize() {
    SECTION("ProceduralSky: Normalize");
    fm::Vec3 n = fm::ProceduralSky::normalize(fm::Vec3(3, 4, 0));
    CHECK(std::fabs(n.x - 0.6f) < EPS, "Normalized x = 0.6");
    CHECK(std::fabs(n.y - 0.8f) < EPS, "Normalized y = 0.8");

    fm::Vec3 zero = fm::ProceduralSky::normalize(fm::Vec3(0, 0, 0));
    CHECK(zero == fm::Vec3(0, 0, 0), "Zero vector stays zero");
}

// ---- SkyParams defaults ----

static void test_sky_params_defaults() {
    SECTION("ProceduralSky: Default Params");
    fm::SkyParams p;
    CHECK(p.sun.direction == fm::Vec3(0, 1, 0), "Default sun at zenith");
    CHECK(p.moon.direction == fm::Vec3(0, 0.5f, -1), "Default moon direction");
    CHECK(p.stars.enabled, "Stars enabled by default");
    CHECK(p.clouds.enabled, "Clouds enabled by default");
    CHECK(std::fabs(p.atmosphere.rayleigh.z - 33.0e-6f) < EPS,
          "Default rayleigh z = 33e-6");
}

// ---- Atmosphere sampling ----

static void test_atmosphere_zenith() {
    SECTION("ProceduralSky: Atmosphere Zenith");
    fm::ProceduralSky sky;
    sky.applyClearDay();
    fm::Vec3 atm = sky.sampleAtmosphere(fm::Vec3(0, 1, 0));
    // Zenith should be blue-ish (higher blue than red).
    CHECK(atm.z > atm.x, "Zenith atmosphere is blue-dominant");
    CHECK(atm.z > atm.y, "Zenith atmosphere blue > green");
}

static void test_atmosphere_horizon() {
    SECTION("ProceduralSky: Atmosphere Horizon");
    fm::ProceduralSky sky;
    sky.applyClearDay();
    fm::Vec3 atm = sky.sampleAtmosphere(fm::Vec3(1, 0, 0));
    // Horizon should be brighter than zenith (more atmosphere path).
    fm::Vec3 zenithAtm = sky.sampleAtmosphere(fm::Vec3(0, 1, 0));
    CHECK(atm.x > 0.0f, "Horizon atmosphere has positive radiance");
}

static void test_atmosphere_below_horizon() {
    SECTION("ProceduralSky: Atmosphere Below Horizon");
    fm::ProceduralSky sky;
    sky.applyClearDay();
    fm::Vec3 atm = sky.sampleAtmosphere(fm::Vec3(0, -1, 0));
    // Below horizon should be dark.
    CHECK(atm.x < 0.5f, "Below horizon is dark");
}

// ---- Sun sampling ----

static void test_sun_disk() {
    SECTION("ProceduralSky: Sun Disk");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    // Sample directly at sun.
    fm::Vec3 sunDir = sky.params().sun.direction;
    fm::Vec3 sun = sky.sampleSun(sunDir);
    CHECK(sun.x > 0.0f && sun.y > 0.0f && sun.z > 0.0f,
          "Sun disk has positive radiance");

    // Sample away from sun.
    fm::Vec3 away = fm::Vec3(-sunDir.x, sunDir.y, -sunDir.z);
    fm::Vec3 noSun = sky.sampleSun(away);
    CHECK(noSun.x < 0.001f && noSun.y < 0.001f && noSun.z < 0.001f,
          "No sun contribution far from sun");
}

static void test_sun_glow() {
    SECTION("ProceduralSky: Sun Glow");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    fm::Vec3 sunDir = sky.params().sun.direction;
    // Sample just outside the sun disk but within glow radius.
    fm::Vec3 offset = fm::Vec3(0.1f, 0.0f, 0.0f);
    fm::Vec3 glowDir = fm::ProceduralSky::normalize(sunDir + offset);
    fm::Vec3 glow = sky.sampleSun(glowDir);
    CHECK(glow.x >= 0.0f, "Glow has non-negative radiance");
}

// ---- Moon sampling ----

static void test_moon_disk() {
    SECTION("ProceduralSky: Moon Disk");
    fm::ProceduralSky sky;
    sky.applyNight();

    fm::Vec3 moonDir = sky.params().moon.direction;
    fm::Vec3 moon = sky.sampleMoon(moonDir);
    CHECK(moon.x > 0.0f && moon.y > 0.0f && moon.z > 0.0f,
          "Moon disk has positive radiance");
}

static void test_moon_far() {
    SECTION("ProceduralSky: Moon Far");
    fm::ProceduralSky sky;
    sky.applyNight();

    fm::Vec3 moonDir = sky.params().moon.direction;
    fm::Vec3 away = fm::Vec3(-moonDir.x, moonDir.y, -moonDir.z);
    fm::Vec3 noMoon = sky.sampleMoon(away);
    CHECK(noMoon.x < 0.001f, "No moon contribution far from moon");
}

// ---- Star sampling ----

static void test_stars_disabled() {
    SECTION("ProceduralSky: Stars Disabled");
    fm::ProceduralSky sky;
    sky.applyClearDay();
    // Clear day has stars disabled.
    CHECK(!sky.params().stars.enabled, "Stars disabled in clear day");

    fm::Vec3 stars = sky.sampleStars(fm::Vec3(0, 1, 0));
    CHECK(stars.x == 0.0f && stars.y == 0.0f && stars.z == 0.0f,
          "No stars when disabled");
}

static void test_stars_night() {
    SECTION("ProceduralSky: Stars Night");
    fm::ProceduralSky sky;
    sky.applyNight();

    CHECK(sky.params().stars.enabled, "Stars enabled in night");

    // Stars should be visible at night with sun below horizon.
    // Check at least one direction has stars.
    bool foundStar = false;
    for (int i = 0; i < 100 && !foundStar; ++i) {
        float y = static_cast<float>(i) / 100.0f;
        float r = std::sqrt(1.0f - y * y);
        fm::Vec3 dir(r, y, 0.5f * (1.0f - y));
        fm::Vec3 stars = sky.sampleStars(fm::ProceduralSky::normalize(dir));
        if (stars.x > 0.01f || stars.y > 0.01f || stars.z > 0.01f) {
            foundStar = true;
        }
    }
    CHECK(foundStar, "Stars visible at night");
}

// ---- Cloud sampling ----

static void test_clouds_disabled() {
    SECTION("ProceduralSky: Clouds Disabled");
    fm::ProceduralSky sky;
    sky.params().clouds.enabled = false;

    fm::Vec3 clouds = sky.sampleClouds(fm::Vec3(0, 0.5f, 0.5f));
    CHECK(clouds.x == 0.0f && clouds.y == 0.0f && clouds.z == 0.0f,
          "No clouds when disabled");
}

static void test_clouds_below_horizon() {
    SECTION("ProceduralSky: Clouds Below Horizon");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    fm::Vec3 clouds = sky.sampleClouds(fm::Vec3(0, -1, 0));
    CHECK(clouds.x == 0.0f && clouds.y == 0.0f && clouds.z == 0.0f,
          "No clouds below horizon");
}

static void test_cloud_density() {
    SECTION("ProceduralSky: Cloud Density");
    fm::ProceduralSky sky;
    sky.applyClearDay();
    sky.params().clouds.enabled = true;

    // Density should be in [0, 1].
    for (int i = 0; i < 50; ++i) {
        float y = 0.01f + static_cast<float>(i) / 50.0f * 0.9f;
        float r = std::sqrt(1.0f - y * y);
        fm::Vec3 dir(r, y, 0.5f);
        float density = sky.cloudDensityAt(dir);
        CHECK(density >= 0.0f && density <= 1.0f, "Cloud density in [0,1]");
    }
}

// ---- Ground sampling ----

static void test_ground_above_horizon() {
    SECTION("ProceduralSky: Ground Above Horizon");
    fm::ProceduralSky sky;
    fm::Vec3 ground = sky.sampleGround(fm::Vec3(0, 1, 0));
    CHECK(ground.x == 0.0f && ground.y == 0.0f && ground.z == 0.0f,
          "No ground above horizon");
}

static void test_ground_below_horizon() {
    SECTION("ProceduralSky: Ground Below Horizon");
    fm::ProceduralSky sky;
    sky.params().ground.color = fm::Vec3(0.2f, 0.3f, 0.4f);

    fm::Vec3 ground = sky.sampleGround(fm::Vec3(0, -1, 0));
    CHECK(std::fabs(ground.x - 0.2f) < EPS, "Ground color below horizon");
    CHECK(std::fabs(ground.z - 0.4f) < EPS, "Ground z color");
}

// ---- Full sample ----

static void test_full_sample() {
    SECTION("ProceduralSky: Full Sample");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    fm::SkySample sample = sky.sample(fm::Vec3(0, 1, 0));
    CHECK(sample.radiance.x >= 0.0f, "Sample radiance non-negative");
    CHECK(sample.radiance.y >= 0.0f, "Sample radiance non-negative");
    CHECK(sample.radiance.z >= 0.0f, "Sample radiance non-negative");
    CHECK(!sample.hasSun, "No sun at zenith with sun at different angle");
}

static void test_full_sample_sun() {
    SECTION("ProceduralSky: Full Sample With Sun");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    fm::Vec3 sunDir = sky.params().sun.direction;
    fm::SkySample sample = sky.sample(sunDir);
    CHECK(sample.hasSun, "Sun visible when sampling sun direction");
    CHECK(sample.sunContribution.x > 0.0f, "Sun contribution in sample");
}

// ---- Visibility checks ----

static void test_is_sun_visible() {
    SECTION("ProceduralSky: Is Sun Visible");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    fm::Vec3 sunDir = sky.params().sun.direction;
    CHECK(sky.isSunVisible(sunDir), "Sun visible at sun direction");
    CHECK(!sky.isSunVisible(fm::Vec3(-sunDir.x, sunDir.y, -sunDir.z)),
          "Sun not visible at opposite direction");
}

static void test_is_moon_visible() {
    SECTION("ProceduralSky: Is Moon Visible");
    fm::ProceduralSky sky;
    sky.applyNight();

    fm::Vec3 moonDir = sky.params().moon.direction;
    CHECK(sky.isMoonVisible(moonDir), "Moon visible at moon direction");
}

static void test_is_daytime() {
    SECTION("ProceduralSky: Is Daytime");
    fm::ProceduralSky sky;
    sky.applyClearDay();
    CHECK(sky.isDaytime(), "Clear day is daytime");
    CHECK(!sky.isNighttime(), "Clear day is not nighttime");

    sky.applyNight();
    CHECK(!sky.isDaytime(), "Night is not daytime");
    CHECK(sky.isNighttime(), "Night is nighttime");
}

// ---- Sun/moon elevation ----

static void test_sun_elevation() {
    SECTION("ProceduralSky: Sun Elevation");
    fm::ProceduralSky sky;
    sky.applyClearDay();
    CHECK(sky.sunElevation() > 0.0f, "Clear day sun above horizon");

    sky.applyNight();
    CHECK(sky.sunElevation() < 0.0f, "Night sun below horizon");
}

// ---- Average radiance ----

static void test_average_radiance() {
    SECTION("ProceduralSky: Average Radiance");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    fm::Vec3 avg = sky.averageRadiance(32);
    CHECK(avg.x >= 0.0f && avg.y >= 0.0f && avg.z >= 0.0f,
          "Average radiance non-negative");
    CHECK(avg.z > avg.x, "Average radiance is blue-dominant (clear day)");
}

// ---- Presets ----

static void test_preset_clear_day() {
    SECTION("ProceduralSky: Clear Day Preset");
    fm::ProceduralSky sky;
    sky.applyClearDay();

    CHECK(sky.isDaytime(), "Clear day is daytime");
    CHECK(!sky.params().stars.enabled, "Stars disabled");
    CHECK(!sky.params().clouds.enabled, "Clouds disabled");
}

static void test_preset_sunset() {
    SECTION("ProceduralSky: Sunset Preset");
    fm::ProceduralSky sky;
    sky.applySunset();

    CHECK(sky.params().clouds.enabled, "Sunset has clouds");
    CHECK(sky.params().sun.intensity > 1.0f, "Sunset has high sun intensity");
    CHECK(sky.params().sun.color.y < sky.params().sun.color.x,
          "Sunset sun is orange (red > green)");
}

static void test_preset_night() {
    SECTION("ProceduralSky: Night Preset");
    fm::ProceduralSky sky;
    sky.applyNight();

    CHECK(sky.isNighttime(), "Night is nighttime");
    CHECK(sky.params().stars.enabled, "Stars enabled in night");
    CHECK(sky.params().moon.intensity > 0.0f, "Moon has intensity in night");
}

static void test_preset_foggy() {
    SECTION("ProceduralSky: Foggy Preset");
    fm::ProceduralSky sky;
    sky.applyFoggy();

    CHECK(sky.params().clouds.enabled, "Foggy has clouds");
    CHECK(sky.params().clouds.density > 0.8f, "Foggy has high cloud density");
    CHECK(sky.params().atmosphere.mie.x > sky.params().atmosphere.rayleigh.x,
          "Foggy has more Mie than Rayleigh");
}

// ---- SkyTimeOfDay ----

static void test_time_of_day_detection() {
    SECTION("SkyTimeOfDay: Detection");
    CHECK(fm::SkyTimeOfDay::hoursToTimeOfDay(0.0f) == fm::TimeOfDay::Night,
          "0h = Night");
    CHECK(fm::SkyTimeOfDay::hoursToTimeOfDay(6.0f) == fm::TimeOfDay::Sunrise,
          "6h = Sunrise");
    CHECK(fm::SkyTimeOfDay::hoursToTimeOfDay(12.0f) == fm::TimeOfDay::Noon,
          "12h = Noon");
    CHECK(fm::SkyTimeOfDay::hoursToTimeOfDay(18.0f) == fm::TimeOfDay::Sunset,
          "18h = Sunset");
    CHECK(fm::SkyTimeOfDay::hoursToTimeOfDay(22.0f) == fm::TimeOfDay::Night,
          "22h = Night");
}

static void test_time_of_day_roundtrip() {
    SECTION("SkyTimeOfDay: Roundtrip");
    CHECK(std::fabs(fm::SkyTimeOfDay::timeOfDayToHours(fm::TimeOfDay::Noon) -
                    12.0f) < EPS, "Noon → 12h");
    CHECK(std::fabs(fm::SkyTimeOfDay::timeOfDayToHours(fm::TimeOfDay::Sunrise) -
                    6.0f) < EPS, "Sunrise → 6h");
}

static void test_sun_direction_at_noon() {
    SECTION("SkyTimeOfDay: Sun Direction Noon");
    fm::SkyTimeOfDay time;
    time.setToNoon();

    fm::Vec3 sunDir = time.sunDirection();
    CHECK(std::fabs(sunDir.y - 1.0f) < EPS_LARGE, "Noon sun at zenith (+Y)");
    CHECK(std::fabs(sunDir.x) < EPS_LARGE, "Noon sun no X offset");
}

static void test_sun_direction_at_sunset() {
    SECTION("SkyTimeOfDay: Sun Direction Sunset");
    fm::SkyTimeOfDay time;
    time.setToSunset();

    fm::Vec3 sunDir = time.sunDirection();
    CHECK(sunDir.y < 0.0f, "Sunset sun below horizon");
}

static void test_moon_direction_opposite_sun() {
    SECTION("SkyTimeOfDay: Moon Opposite Sun");
    fm::SkyTimeOfDay time;
    time.setToNoon();

    fm::Vec3 sunDir = time.sunDirection();
    fm::Vec3 moonDir = time.moonDirection();
    float dot = sunDir.dot(moonDir);
    CHECK(dot < 0.0f, "Moon is roughly opposite the sun");
}

static void test_sun_elevation_noon() {
    SECTION("SkyTimeOfDay: Sun Elevation Noon");
    fm::SkyTimeOfDay time;
    time.setToNoon();
    CHECK(time.sunElevation() > 0.5f, "Noon sun high above horizon");
}

static void test_advance_time() {
    SECTION("SkyTimeOfDay: Advance Time");
    fm::SkyTimeOfDay time;
    time.setToNoon();
    time.advance(6.0f);
    CHECK(std::fabs(time.time() - 18.0f) < EPS, "Advance 6h from noon = 18h");
}

static void test_advance_wrap() {
    SECTION("SkyTimeOfDay: Advance Wrap");
    fm::SkyTimeOfDay time;
    time.setTime(23.0f);
    time.advance(2.0f);
    CHECK(std::fabs(time.time() - 1.0f) < EPS, "Advance wraps past midnight");
}

static void test_paused() {
    SECTION("SkyTimeOfDay: Paused");
    fm::SkyTimeOfDay time;
    time.setToNoon();
    time.setPaused(true);
    time.advance(6.0f);
    CHECK(std::fabs(time.time() - 12.0f) < EPS, "Advance blocked when paused");

    time.setPaused(false);
    time.advance(6.0f);
    CHECK(std::fabs(time.time() - 18.0f) < EPS, "Advance works when unpaused");
}

static void test_update_sky() {
    SECTION("SkyTimeOfDay: Update Sky");
    fm::SkyTimeOfDay time;
    fm::ProceduralSky sky;
    sky.applyClearDay();

    time.setToNoon();
    time.updateSky(sky);

    // Sun should be at zenith at noon.
    CHECK(std::fabs(sky.params().sun.direction.y - 1.0f) < EPS_LARGE,
          "Updated sky sun at zenith at noon");

    // At midnight, sun should be below horizon.
    time.setToMidnight();
    time.updateSky(sky);
    CHECK(sky.params().sun.direction.y < -0.5f,
          "Updated sky sun below horizon at midnight");
}

static void test_update_sky_sun_intensity() {
    SECTION("SkyTimeOfDay: Updated Sky Sun Intensity");
    fm::SkyTimeOfDay time;
    fm::ProceduralSky sky;
    sky.applyClearDay();
    sky.params().sun.intensity = 1.2f;

    time.setToNoon();
    time.updateSky(sky);
    CHECK(sky.params().sun.intensity > 1.0f,
          "Sun intensity high at noon");

    time.setToMidnight();
    time.updateSky(sky);
    CHECK(sky.params().sun.intensity < 0.1f,
          "Sun intensity near zero at midnight");
}

// ---- Parameter access ----

static void test_param_access() {
    SECTION("ProceduralSky: Param Access");
    fm::ProceduralSky sky;

    fm::SunParams sun;
    sun.direction = fm::Vec3(1, 0, 0);
    sky.setSun(sun);
    CHECK(sky.params().sun.direction == fm::Vec3(1, 0, 0),
          "Sun direction set via setter");

    fm::AtmosphereParams atm;
    atm.rayleigh = fm::Vec3(1e-5f, 2e-5f, 3e-5f);
    sky.setAtmosphere(atm);
    CHECK(std::fabs(sky.params().atmosphere.rayleigh.z - 3e-5f) < EPS,
          "Atmosphere set via setter");
}

int main() {
    std::printf("=== ProceduralSky Step 27y ===\n");

    test_elevation_angle();
    test_azimuth_angle();
    test_angle_between();
    test_normalize();
    test_sky_params_defaults();
    test_atmosphere_zenith();
    test_atmosphere_horizon();
    test_atmosphere_below_horizon();
    test_sun_disk();
    test_sun_glow();
    test_moon_disk();
    test_moon_far();
    test_stars_disabled();
    test_stars_night();
    test_clouds_disabled();
    test_clouds_below_horizon();
    test_cloud_density();
    test_ground_above_horizon();
    test_ground_below_horizon();
    test_full_sample();
    test_full_sample_sun();
    test_is_sun_visible();
    test_is_moon_visible();
    test_is_daytime();
    test_sun_elevation();
    test_average_radiance();
    test_preset_clear_day();
    test_preset_sunset();
    test_preset_night();
    test_preset_foggy();
    test_time_of_day_detection();
    test_time_of_day_roundtrip();
    test_sun_direction_at_noon();
    test_sun_direction_at_sunset();
    test_moon_direction_opposite_sun();
    test_sun_elevation_noon();
    test_advance_time();
    test_advance_wrap();
    test_paused();
    test_update_sky();
    test_update_sky_sun_intensity();
    test_param_access();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
