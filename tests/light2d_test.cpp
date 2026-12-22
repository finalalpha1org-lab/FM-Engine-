// ============================================================================
// FM Engine — 2D Lighting & Shadow System Tests (Option U)
// ============================================================================
#include "rendering/Light2D.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _d = fabsf((float)(a) - (float)(b)); \
    if (_d < eps) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s ~= %s (line %d, diff %.4f)\n", #a, #b, __LINE__, _d); } \
} while(0)

// --- Light2D base ---

void testLight2D() {
    Light2D light;
    CHECK(light.enabled == true);
    CHECK(light.editorOnly == false);
    CHECK(light.color == Vec3(1.0f, 1.0f, 1.0f));
    CHECK_NEAR(light.energy, 1.0f, 1e-5f);
    CHECK(light.blendMode == Light2DBlendMode::Add);
    CHECK(light.isValid() == true);

    light.enabled = false;
    CHECK(light.isValid() == false);
    light.enabled = true;

    light.blendMode = Light2DBlendMode::Sub;
    CHECK(light.blendMode == Light2DBlendMode::Sub);
    light.blendMode = Light2DBlendMode::Mix;
    CHECK(light.blendMode == Light2DBlendMode::Mix);

    // Cull masks
    CHECK(light.itemCullMask == 1);
    CHECK(light.shadowItemCullMask == 1);
    light.itemCullMask = 3;
    CHECK(light.itemCullMask == 3);

    // Shadow settings
    CHECK(light.shadowEnabled == false);
    light.shadowEnabled = true;
    CHECK(light.shadowEnabled == true);
    CHECK(light.shadowFilter == ShadowFilter::None);
    light.shadowFilter = ShadowFilter::PCF5;
    CHECK(light.shadowFilter == ShadowFilter::PCF5);
    light.shadowFilter = ShadowFilter::PCF13;
    CHECK(light.shadowFilter == ShadowFilter::PCF13);

    // Layer ranges
    CHECK(light.zMin == -1024);
    CHECK(light.zMax == 1024);
    CHECK(light.layerMin == 0);
    CHECK(light.layerMax == 0);

    // Texture
    CHECK(light.textureScale == 1.0f);
    CHECK(light.height == 0.0f);
}

// --- PointLight2D ---

void testPointLight() {
    PointLight2D light;
    light.position = Vec2(0.0f, 0.0f);
    light.range = 100.0f;
    light.color = Vec3(1.0f, 0.5f, 0.25f);
    light.energy = 2.0f;

    // At center: full energy
    Vec3 atCenter = light.sampleLight(Vec2(0.0f, 0.0f));
    CHECK_NEAR(atCenter.x, 2.0f, 1e-4f);
    CHECK_NEAR(atCenter.y, 1.0f, 1e-4f);
    CHECK_NEAR(atCenter.z, 0.5f, 1e-4f);

    // Outside range: zero
    Vec3 outside = light.sampleLight(Vec2(200.0f, 0.0f));
    CHECK_NEAR(outside.x, 0.0f, 1e-5f);
    CHECK_NEAR(outside.y, 0.0f, 1e-5f);
    CHECK_NEAR(outside.z, 0.0f, 1e-5f);

    // Halfway: less than center
    Vec3 halfWay = light.sampleLight(Vec2(50.0f, 0.0f));
    CHECK(halfWay.x < atCenter.x);
    CHECK(halfWay.x > 0.0f);

    // distanceTo
    CHECK_NEAR(light.distanceTo(Vec2(30.0f, 40.0f)), 50.0f, 1e-4f);

    // isPointInRange
    CHECK(light.isPointInRange(Vec2(50.0f, 0.0f)) == true);
    CHECK(light.isPointInRange(Vec2(150.0f, 0.0f)) == false);

    // Zero range
    PointLight2D zeroLight;
    zeroLight.range = 0.0f;
    Vec3 z = zeroLight.sampleLight(Vec2(0.0f, 0.0f));
    CHECK_NEAR(z.x, 0.0f, 1e-5f);
}

// --- DirectionalLight2D ---

void testDirectionalLight() {
    DirectionalLight2D light;
    light.direction = Vec2(0.0f, 1.0f);
    light.color = Vec3(0.8f, 0.8f, 1.0f);
    light.energy = 1.5f;

    // Direction normalized
    CHECK_NEAR(light.direction.x, 0.0f, 1e-5f);
    CHECK_NEAR(light.direction.y, 1.0f, 1e-5f);

    // sampleLight returns color × energy (no falloff)
    Vec3 contrib = light.sampleLight(Vec2(100.0f, 200.0f));
    CHECK_NEAR(contrib.x, 0.8f * 1.5f, 1e-5f);
    CHECK_NEAR(contrib.y, 0.8f * 1.5f, 1e-5f);
    CHECK_NEAR(contrib.z, 1.0f * 1.5f, 1e-5f);

    // projectAlongDirection
    CHECK_NEAR(light.projectAlongDirection(Vec2(0.0f, 100.0f)), 100.0f, 1e-4f);
    CHECK_NEAR(light.projectAlongDirection(Vec2(100.0f, 0.0f)), 0.0f, 1e-4f);

    // Non-normalized direction gets normalized
    DirectionalLight2D dir2;
    dir2.setDirection(Vec2(3.0f, 4.0f));
    float expectedLen = 5.0f;
    CHECK_NEAR(dir2.direction.x, 3.0f / expectedLen, 1e-4f);
    CHECK_NEAR(dir2.direction.y, 4.0f / expectedLen, 1e-4f);

    // Zero direction stays zero
    DirectionalLight2D dir3;
    dir3.direction = Vec2(0.0f, 0.0f);
    CHECK_NEAR(dir3.direction.x, 0.0f, 1e-5f);
    CHECK_NEAR(dir3.direction.y, 0.0f, 1e-5f);
}

// --- LightOccluder2D ---

void testOccluder() {
    LightOccluder2D occ;

    // Invalid by default (no polygon)
    CHECK(occ.isValid() == false);

    // Unit square polygon
    occ.polygon = {Vec2(0.0f, 0.0f), Vec2(1.0f, 0.0f),
                   Vec2(1.0f, 1.0f), Vec2(0.0f, 1.0f)};
    occ.enabled = true;
    CHECK(occ.isValid() == true);

    // Signed area (CCW = positive)
    float area = occ.signedArea();
    CHECK_NEAR(area, 1.0f, 1e-4f);
    CHECK(occ.isCounterClockwise() == true);
    CHECK(occ.isClockwise() == false);

    // CW polygon
    LightOccluder2D occCW;
    occCW.polygon = {Vec2(0.0f, 0.0f), Vec2(0.0f, 1.0f),
                     Vec2(1.0f, 1.0f), Vec2(1.0f, 0.0f)};
    CHECK(occCW.isClockwise() == true);
    CHECK(occCW.isCounterClockwise() == false);

    // containsPoint
    CHECK(occ.containsPoint(Vec2(0.5f, 0.5f)) == true);
    CHECK(occ.containsPoint(Vec2(2.0f, 0.5f)) == false);
    CHECK(occ.containsPoint(Vec2(-1.0f, 0.5f)) == false);

    // rayIntersect: ray from (0.5, -1) going up (0, 1) hits the square
    float t = occ.rayIntersect(Vec2(0.5f, -1.0f), Vec2(0.0f, 1.0f));
    CHECK(t > 0.0f);
    CHECK_NEAR(t, 1.0f, 1e-3f); // hits at y=0

    // Ray going away from polygon: no hit
    float t2 = occ.rayIntersect(Vec2(0.5f, 2.0f), Vec2(0.0f, 1.0f));
    CHECK(t2 < 0.0f);

    // Ray going away from polygon: no hit
    float t3 = occ.rayIntersect(Vec2(0.5f, 2.0f), Vec2(0.0f, 1.0f));
    CHECK(t3 < 0.0f);

    // Cull mode
    CHECK(occ.cullMode == OccluderCullMode::Disabled);
    occ.cullMode = OccluderCullMode::Clockwise;
    CHECK(occ.cullMode == OccluderCullMode::Clockwise);
    occ.cullMode = OccluderCullMode::CounterClockwise;
    CHECK(occ.cullMode == OccluderCullMode::CounterClockwise);

    // Disabled occluder
    occ.enabled = false;
    CHECK(occ.isValid() == false);
    occ.enabled = true;
}

// --- CanvasModulate ---

void testCanvasModulate() {
    CanvasModulate modulate;
    CHECK(modulate.color == Vec3(1.0f, 1.0f, 1.0f));

    // Default modulate doesn't change colors
    Vec3 result = modulate.apply(Vec3(0.5f, 0.3f, 0.2f));
    CHECK_NEAR(result.x, 0.5f, 1e-5f);
    CHECK_NEAR(result.y, 0.3f, 1e-5f);
    CHECK_NEAR(result.z, 0.2f, 1e-5f);

    // Half-dark modulate
    modulate.color = Vec3(0.5f, 0.5f, 0.5f);
    result = modulate.apply(Vec3(0.5f, 0.5f, 0.5f));
    CHECK_NEAR(result.x, 0.25f, 1e-5f);
    CHECK_NEAR(result.y, 0.25f, 1e-5f);
    CHECK_NEAR(result.z, 0.25f, 1e-5f);

    // Shadow color
    CanvasModulate dark;
    dark.color = Vec3(0.2f, 0.3f, 0.4f);
    Vec3 shadow = dark.shadowColor();
    CHECK_NEAR(shadow.x, 0.8f, 1e-5f);
    CHECK_NEAR(shadow.y, 0.7f, 1e-5f);
    CHECK_NEAR(shadow.z, 0.6f, 1e-5f);
}

// --- Shadow2D ---

void testShadow2D() {
    // Point light with shadow
    PointLight2D light;
    light.position = Vec2(0.0f, 0.0f);
    light.range = 200.0f;
    light.color = Vec3(1.0f, 1.0f, 1.0f);
    light.energy = 1.0f;
    light.shadowEnabled = true;
    light.shadowColor = Vec3(0.0f, 0.0f, 0.0f);

    // Occluder: vertical wall between light and point
    LightOccluder2D wall;
    wall.polygon = {Vec2(50.0f, -50.0f), Vec2(50.0f, 50.0f),
                    Vec2(52.0f, 50.0f), Vec2(52.0f, -50.0f)};
    wall.enabled = true;

    std::vector<LightOccluder2D> occluders = {wall};

    // Point behind the wall (ray from light passes through wall)
    bool inShadow = Shadow2D::isPointInShadow(
        light, Vec2(100.0f, 0.0f), occluders);
    CHECK(inShadow == true);

    // Point not behind the wall
    bool inLight = Shadow2D::isPointInShadow(
        light, Vec2(-100.0f, 0.0f), occluders);
    CHECK(inLight == false);

    // Shadow disabled
    light.shadowEnabled = false;
    inShadow = Shadow2D::isPointInShadow(
        light, Vec2(100.0f, 0.0f), occluders);
    CHECK(inShadow == false);
    light.shadowEnabled = true;

    // computeShadowedLight: in shadow returns zero
    Vec3 shadowed = Shadow2D::computeShadowedLight(
        light, Vec2(100.0f, 0.0f), occluders);
    CHECK_NEAR(shadowed.x, 0.0f, 1e-4f);
    CHECK_NEAR(shadowed.y, 0.0f, 1e-4f);
    CHECK_NEAR(shadowed.z, 0.0f, 1e-4f);

    // computeShadowedLight: in light returns full contribution
    Vec3 lit = Shadow2D::computeShadowedLight(
        light, Vec2(-50.0f, 0.0f), occluders);
    CHECK(lit.x > 0.0f);

    // At light source: no shadow
    bool atSource = Shadow2D::isPointInShadow(
        light, Vec2(0.0f, 0.0f), occluders);
    CHECK(atSource == false);

    // --- Directional light shadows ---
    DirectionalLight2D dirLight;
    dirLight.direction = Vec2(0.0f, 1.0f); // light goes up
    dirLight.color = Vec3(1.0f, 1.0f, 1.0f);
    dirLight.shadowEnabled = true;
    dirLight.shadowColor = Vec3(0.0f, 0.0f, 0.0f);

    // Occluder above the point
    LightOccluder2D dirWall;
    dirWall.polygon = {Vec2(-50.0f, 100.0f), Vec2(50.0f, 100.0f),
                       Vec2(50.0f, 102.0f), Vec2(-50.0f, 102.0f)};
    std::vector<LightOccluder2D> dirOccluders = {dirWall};

    // Point below the occluder (light from above blocked)
    bool dirShadow = Shadow2D::isPointInShadow(
        dirLight, Vec2(0.0f, 50.0f), dirOccluders);
    CHECK(dirShadow == true);

    // Point above the occluder: not in shadow
    bool dirLit = Shadow2D::isPointInShadow(
        dirLight, Vec2(0.0f, 150.0f), dirOccluders);
    CHECK(dirLit == false);

    // Directional shadow disabled
    dirLight.shadowEnabled = false;
    dirShadow = Shadow2D::isPointInShadow(
        dirLight, Vec2(0.0f, 50.0f), dirOccluders);
    CHECK(dirShadow == false);
}

// --- LightManager2D ---

void testLightManager() {
    LightManager2D manager;

    // Add point light
    PointLight2D pl = manager.addPointLight(Vec2(0.0f, 0.0f), 100.0f,
                                            Vec3(1.0f, 1.0f, 1.0f));
    CHECK(manager.pointLights.size() == 1);
    CHECK(pl.id > 0);

    // Add directional light
    DirectionalLight2D dl = manager.addDirectionalLight(
        Vec2(0.0f, 1.0f), Vec3(0.8f, 0.8f, 1.0f));
    CHECK(manager.directionalLights.size() == 1);
    CHECK(dl.id > 0);

    // Stats
    auto stats = manager.computeStats();
    CHECK(stats.pointLightCount == 1);
    CHECK(stats.directionalLightCount == 1);
    CHECK(stats.enabledLightCount == 2);
    CHECK(stats.shadowEnabledCount == 0);
    CHECK(stats.occluderCount == 0);
    CHECK(stats.hasCanvasModulate == false);

    // Add occluder
    manager.addOccluder({Vec2(0.0f, 0.0f), Vec2(10.0f, 0.0f),
                         Vec2(10.0f, 10.0f), Vec2(0.0f, 10.0f)});
    stats = manager.computeStats();
    CHECK(stats.occluderCount == 1);

    // Compute lighting at center
    Vec3 light = manager.computeLighting(Vec2(0.0f, 0.0f));
    // Should be point light (full) + directional (full)
    CHECK(light.x > 0.0f);
    CHECK(light.y > 0.0f);

    // Outside point light range
    manager.pointLights[0].range = 50.0f;
    Vec3 farLight = manager.computeLighting(Vec2(200.0f, 0.0f));
    // Only directional contributes
    CHECK(farLight.x < light.x);

    // Enable shadow
    manager.pointLights[0].shadowEnabled = true;
    manager.pointLights[0].shadowColor = Vec3(0.0f, 0.0f, 0.0f);
    manager.occluders[0].polygon = {Vec2(0.0f, -50.0f), Vec2(10.0f, -50.0f),
                                    Vec2(10.0f, 50.0f), Vec2(0.0f, 50.0f)};
    stats = manager.computeStats();
    CHECK(stats.shadowEnabledCount == 1);

    // Point in shadow
    Vec3 shadowed = manager.computeLighting(Vec2(50.0f, 0.0f));
    CHECK(shadowed.x < light.x);

    // Canvas modulate
    manager.setCanvasModulate(Vec3(0.5f, 0.5f, 0.5f));
    Vec3 sceneColor = manager.computeSceneColor(Vec2(0.0f, 0.0f),
                                                Vec3(0.2f, 0.2f, 0.2f));
    // After modulation: (0.2 + light) × 0.5
    CHECK(sceneColor.x <= 0.5f);
    stats = manager.computeStats();
    CHECK(stats.hasCanvasModulate == true);

    // computeSpriteLight
    Vec3 spriteLight = manager.computeSpriteLight(Vec2(0.0f, 0.0f));
    CHECK(spriteLight.x > 0.0f);

    // Sort by height
    manager.pointLights[0].height = 10.0f;
    manager.pointLights.push_back(manager.addPointLight());
    manager.pointLights[1].height = 5.0f;
    auto sorted = manager.sortLightsByHeight();
    CHECK(sorted[0].height < sorted[1].height);

    // Cull lights for rect
    auto culled = manager.cullLightsForRect(Vec2(0.0f, 0.0f), 10.0f);
    CHECK(culled.size() <= manager.pointLights.size());

    // Mask matching
    CHECK(LightManager2D::maskMatches(1, 1) == true);
    CHECK(LightManager2D::maskMatches(1, 2) == false);
    CHECK(LightManager2D::maskMatches(3, 1) == true);
    CHECK(LightManager2D::maskMatches(3, 2) == true);
    CHECK(LightManager2D::maskMatches(3, 4) == false);

    // Clear
    manager.clear();
    CHECK(manager.pointLights.empty());
    CHECK(manager.directionalLights.empty());
    CHECK(manager.occluders.empty());
    stats = manager.computeStats();
    CHECK(stats.pointLightCount == 0);
    CHECK(stats.directionalLightCount == 0);
}

// --- Integration: multiple lights and shadows ---

void testMultipleLights() {
    LightManager2D manager;

    // Two point lights
    manager.addPointLight(Vec2(-100.0f, 0.0f), 150.0f,
                          Vec3(1.0f, 0.0f, 0.0f));
    manager.addPointLight(Vec2(100.0f, 0.0f), 150.0f,
                          Vec3(0.0f, 0.0f, 1.0f));

    // Point between both lights
    Vec3 center = manager.computeLighting(Vec2(0.0f, 0.0f));
    // Both lights contribute
    CHECK(center.x > 0.0f);
    CHECK(center.z > 0.0f);
    CHECK(center.y < 1e-4f); // no green contribution

    // Point on left: more red
    Vec3 left = manager.computeLighting(Vec2(-100.0f, 0.0f));
    CHECK(left.x > left.z);

    // Point on right: more blue
    Vec3 right = manager.computeLighting(Vec2(100.0f, 0.0f));
    CHECK(right.z > right.x);
}

// --- Edge cases ---

void testEdgeCases() {
    // Empty manager
    LightManager2D empty;
    Vec3 noLight = empty.computeLighting(Vec2(0.0f, 0.0f));
    CHECK_NEAR(noLight.x, 0.0f, 1e-5f);
    CHECK_NEAR(noLight.y, 0.0f, 1e-5f);
    CHECK_NEAR(noLight.z, 0.0f, 1e-5f);

    // Disabled lights
    LightManager2D mgr;
    mgr.addPointLight(Vec2(0.0f, 0.0f), 100.0f, Vec3(1.0f, 1.0f, 1.0f));
    mgr.pointLights[0].enabled = false;
    Vec3 dark = mgr.computeLighting(Vec2(0.0f, 0.0f));
    CHECK_NEAR(dark.x, 0.0f, 1e-4f);

    // Occluder with light mask mismatch
    PointLight2D light;
    light.position = Vec2(0.0f, 0.0f);
    light.range = 200.0f;
    light.shadowEnabled = true;
    light.shadowItemCullMask = 1; // light only matches mask 1

    LightOccluder2D occ;
    occ.polygon = {Vec2(50.0f, -50.0f), Vec2(50.0f, 50.0f),
                   Vec2(52.0f, 50.0f), Vec2(52.0f, -50.0f)};
    occ.lightMask = 2; // occluder has mask 2, doesn't match light mask 1
    std::vector<LightOccluder2D> occluders = {occ};

    bool shadowed = Shadow2D::isPointInShadow(
        light, Vec2(100.0f, 0.0f), occluders);
    CHECK(shadowed == false); // mask mismatch → no shadow

    // Matching mask (modify the copy inside the vector)
    occluders[0].lightMask = 1;
    shadowed = Shadow2D::isPointInShadow(
        light, Vec2(100.0f, 0.0f), occluders);
    CHECK(shadowed == true);

    // Triangle occluder
    LightOccluder2D tri;
    tri.polygon = {Vec2(0.0f, 0.0f), Vec2(100.0f, 0.0f), Vec2(50.0f, 100.0f)};
    CHECK(tri.isValid() == true);
    CHECK(tri.containsPoint(Vec2(50.0f, 30.0f)) == true);
    CHECK(tri.containsPoint(Vec2(50.0f, -10.0f)) == false);

    // Point light with shadow color
    PointLight2D pl;
    pl.position = Vec2(0.0f, 0.0f);
    pl.range = 200.0f;
    pl.color = Vec3(1.0f, 1.0f, 1.0f);
    pl.shadowEnabled = true;
    pl.shadowColor = Vec3(0.3f, 0.3f, 0.3f);

    LightOccluder2D wall;
    wall.polygon = {Vec2(50.0f, -50.0f), Vec2(50.0f, 50.0f),
                    Vec2(52.0f, 50.0f), Vec2(52.0f, -50.0f)};
    std::vector<LightOccluder2D> walls = {wall};

    Vec3 partialShadow = Shadow2D::computeShadowedLight(
        pl, Vec2(100.0f, 0.0f), walls);
    // In shadow: light falloff × shadow color
    // falloff at dist 100, range 200: (1-(10000/40000)^2)^2 = (1-0.0625)^2 = 0.87890625
    // 1.0 × 0.87890625 × 0.3 = 0.263671875
    CHECK_NEAR(partialShadow.x, 0.263671875f, 1e-4f);
}

int main() {
    printf("=== Option U: 2D Lighting & Shadow System ===\n");

    testLight2D();
    testPointLight();
    testDirectionalLight();
    testOccluder();
    testCanvasModulate();
    testShadow2D();
    testLightManager();
    testMultipleLights();
    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
