// ============================================================================
// FM Engine — Extended Lighting Test (Step 27b)
// ----------------------------------------------------------------------------
// Tests the new SpotLight and AreaLight types, the extended SceneLights,
// cone intensity computation, and the extended uniform packing.
// ============================================================================

#include "rhi/Lighting.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static void test_spotlight_defaults() {
    SECTION("SpotLight: Defaults");
    fm::SpotLight light;
    CHECK(light.position == fm::Vec3(0, 0, 0), "Default position is origin");
    CHECK(light.direction == fm::Vec3(0, -1, 0), "Default direction is down");
    CHECK(light.range == 20.0f, "Default range = 20");
    CHECK(light.innerAngle > 0.0f, "Default inner angle > 0");
    CHECK(light.outerAngle >= light.innerAngle, "Outer angle >= inner angle");
    CHECK(light.attenuation == 1.0f, "Default attenuation = 1");
}

static void test_spotlight_cone_intensity_inside() {
    SECTION("SpotLight: Cone Intensity — Inside Inner Cone");
    fm::SpotLight light;
    light.direction = fm::Vec3(0, 0, 1);
    light.innerAngle = 0.1f;
    light.outerAngle = 0.2f;

    // Direction exactly matching the cone direction → intensity 1.
    float intensity = light.coneIntensity(fm::Vec3(0, 0, 1));
    CHECK(intensity == 1.0f, "Intensity = 1 when direction matches cone");
}

static void test_spotlight_cone_intensity_outside() {
    SECTION("SpotLight: Cone Intensity — Outside Outer Cone");
    fm::SpotLight light;
    light.direction = fm::Vec3(0, 0, 1);
    light.innerAngle = 0.1f;
    light.outerAngle = 0.2f;

    // Direction perpendicular to cone → intensity 0.
    float intensity = light.coneIntensity(fm::Vec3(1, 0, 0));
    CHECK(intensity == 0.0f, "Intensity = 0 when outside outer cone");

    // Direction opposite to cone → intensity 0.
    intensity = light.coneIntensity(fm::Vec3(0, 0, -1));
    CHECK(intensity == 0.0f, "Intensity = 0 when opposite to cone");
}

static void test_spotlight_cone_intensity_edge() {
    SECTION("SpotLight: Cone Intensity — Between Inner/Outer");
    fm::SpotLight light;
    light.direction = fm::Vec3(0, 0, 1);
    light.innerAngle = 0.1f;
    light.outerAngle = 0.2f;

    // A direction between inner and outer edges → 0 < intensity < 1.
    float cosAngle = std::cos(0.15f);  // halfway angle
    fm::Vec3 dir(0, 0, cosAngle);
    dir = dir.normalized();  // not quite — use a proper direction
    // Actually compute: direction at angle 0.15 from cone axis.
    float angle = 0.15f;
    fm::Vec3 coneDir = light.direction.normalized();
    // Perpendicular component.
    fm::Vec3 perp(0, 1, 0);
    fm::Vec3 testDir = fm::Vec3(
        0, std::sin(angle), std::cos(angle)).normalized();

    float intensity = light.coneIntensity(testDir);
    CHECK(intensity > 0.0f && intensity < 1.0f,
          "Intensity between 0 and 1 at edge angle");
}

static void test_arealight_defaults() {
    SECTION("AreaLight: Defaults");
    fm::AreaLight light;
    CHECK(light.position == fm::Vec3(0, 0, 0), "Default position is origin");
    CHECK(light.normal == fm::Vec3(0, -1, 0), "Default normal points down");
    CHECK(light.edgeU == fm::Vec3(1, 0, 0), "Default edgeU is X axis");
    CHECK(light.edgeV == fm::Vec3(0, 0, 1), "Default edgeV is Z axis");
    CHECK(light.range == 30.0f, "Default range = 30");
}

static void test_arealight_custom() {
    SECTION("AreaLight: Custom Configuration");
    fm::AreaLight light;
    light.position = fm::Vec3(5, 10, 5);
    light.normal = fm::Vec3(0, -1, 0);
    light.edgeU = fm::Vec3(2, 0, 0);
    light.edgeV = fm::Vec3(0, 0, 2);
    light.color = fm::Vec4(1, 0.5, 0.2, 1);
    light.range = 50.0f;

    CHECK(light.position == fm::Vec3(5, 10, 5), "Custom position set");
    CHECK(light.edgeU == fm::Vec3(2, 0, 0), "Custom edgeU set");
    CHECK(light.edgeV == fm::Vec3(0, 0, 2), "Custom edgeV set");
    CHECK(light.color == fm::Vec4(1, 0.5, 0.2, 1), "Custom color set");
    CHECK(light.range == 50.0f, "Custom range set");
}

static void test_scene_lights_extended() {
    SECTION("SceneLights: Extended Defaults");
    fm::SceneLights lights;
    CHECK(lights.ambient == fm::Vec4(0.1f, 0.1f, 0.1f, 1.0f), "Ambient default");
    CHECK(lights.directional.direction == fm::Vec3(0, -1, 0), "Directional default");
    CHECK(lights.point.position == fm::Vec3(0, 0, 0), "Point default position");
    CHECK(lights.spot.position == fm::Vec3(0, 0, 0), "Spot default position");
    CHECK(lights.area.position == fm::Vec3(0, 0, 0), "Area default position");
}

static void test_pack_lighting_backward_compat() {
    SECTION("packLighting: Backward Compatible");
    fm::SceneLights lights;
    lights.ambient = fm::Vec4(0.2f, 0.3f, 0.4f, 1.0f);
    lights.directional.direction = fm::Vec3(1, 0, 0);
    lights.directional.color = fm::Vec4(1, 1, 0, 1);
    lights.point.position = fm::Vec3(5, 5, 5);
    lights.point.range = 15.0f;
    lights.point.attenuation = 2.0f;

    fm::LightingUniforms u = fm::packLighting(lights);
    CHECK(u.ambient == fm::Vec4(0.2f, 0.3f, 0.4f, 1.0f), "Ambient packed");
    CHECK(u.dirDirection.x == 1.0f, "Direction x packed");
    CHECK(u.dirColor.z == 0.0f, "Directional color z = 0");
    CHECK(u.pointPosition.x == 5.0f, "Point position x packed");
    CHECK(u.pointParams.x == 15.0f, "Point range packed");
    CHECK(u.pointParams.y == 2.0f, "Point attenuation packed");
}

static void test_pack_lighting_extended() {
    SECTION("packLightingExtended: Full Pack");
    fm::SceneLights lights;
    lights.spot.position = fm::Vec3(1, 2, 3);
    lights.spot.direction = fm::Vec3(0, -1, 0);
    lights.spot.range = 25.0f;
    lights.spot.innerAngle = 0.25f;
    lights.spot.outerAngle = 0.45f;
    lights.spot.attenuation = 1.5f;

    lights.area.position = fm::Vec3(10, 20, 10);
    lights.area.normal = fm::Vec3(0, -1, 0);
    lights.area.edgeU = fm::Vec3(3, 0, 0);
    lights.area.edgeV = fm::Vec3(0, 0, 3);
    lights.area.range = 40.0f;

    fm::LightingUniformsExtended u = fm::packLightingExtended(lights);

    // Spot data.
    CHECK(u.spotPosition.x == 1.0f, "Spot position x packed");
    CHECK(u.spotPosition.y == 2.0f, "Spot position y packed");
    CHECK(u.spotDirection.y == -1.0f, "Spot direction y packed");
    CHECK(u.spotColor.w == 1.0f, "Spot color w packed");
    CHECK(u.spotParams.x == 25.0f, "Spot range packed");
    CHECK(u.spotParams.y == 0.25f, "Spot inner angle packed");
    CHECK(u.spotParams.z == 0.45f, "Spot outer angle packed");
    CHECK(u.spotParams.w == 1.5f, "Spot attenuation packed");

    // Area data.
    CHECK(u.areaPosition.x == 10.0f, "Area position x packed");
    CHECK(u.areaPosition.y == 20.0f, "Area position y packed");
    CHECK(u.areaNormal.y == -1.0f, "Area normal y packed");
    CHECK(u.areaEdgeU.x == 3.0f, "Area edgeU x packed");
    CHECK(u.areaEdgeV.z == 3.0f, "Area edgeV z packed");
    CHECK(u.areaParams.x == 40.0f, "Area range packed");

    // Backward-compatible fields still present.
    CHECK(u.ambient == lights.ambient, "Extended ambient matches");
    CHECK(u.dirDirection == fm::Vec4(0, -1, 0, 0), "Extended dir direction matches");
}

static void test_scene_lights_independent() {
    SECTION("SceneLights: Independent Lights");
    fm::SceneLights lights;
    // Set each light independently.
    lights.directional.color = fm::Vec4(1, 0, 0, 1);
    lights.point.color = fm::Vec4(0, 1, 0, 1);
    lights.spot.color = fm::Vec4(0, 0, 1, 1);
    lights.area.color = fm::Vec4(1, 1, 0, 1);

    CHECK(lights.directional.color.x == 1.0f, "Directional color independent");
    CHECK(lights.point.color.y == 1.0f, "Point color independent");
    CHECK(lights.spot.color.z == 1.0f, "Spot color independent");
    CHECK(lights.area.color.x == 1.0f, "Area color independent");
}

int main() {
    std::printf("=== Extended Lighting Step 27b ===\n");

    test_spotlight_defaults();
    test_spotlight_cone_intensity_inside();
    test_spotlight_cone_intensity_outside();
    test_spotlight_cone_intensity_edge();
    test_arealight_defaults();
    test_arealight_custom();
    test_scene_lights_extended();
    test_pack_lighting_backward_compat();
    test_pack_lighting_extended();
    test_scene_lights_independent();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
