#pragma once
#include "../core/Math.h"

#include <cstdint>

namespace fm {

// A directional light: shines from a direction, affects everything
// equally (no distance falloff).
struct DirectionalLight {
    Vec3 direction{0.0f, -1.0f, 0.0f};  // points from scene toward light
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // RGBA intensity
};

// A point light: emits from a position, falls off with distance.
struct PointLight {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // RGBA intensity
    float range{10.0f};                 // max effective distance
    float attenuation{1.0f};            // falloff strength
};

// Scene lighting: ambient plus one directional and one point light.
// This is the foundation; later steps add more lights and shadows.
struct SceneLights {
    Vec4 ambient{0.1f, 0.1f, 0.1f, 1.0f};
    DirectionalLight directional;
    PointLight point;
};

// Byte layout of the lighting uniform block uploaded to the shader.
// Packed to match the WGSL uniform struct exactly (see the backend
// shader). All members are 4-float aligned.
struct LightingUniforms {
    Vec4 ambient;
    Vec4 dirDirection;   // direction.xyz + padding
    Vec4 dirColor;
    Vec4 pointPosition;  // position.xyz + padding
    Vec4 pointColor;
    Vec4 pointParams;    // x = range, y = attenuation, z/w = padding
};

// Packs scene lighting into the flat uniform layout the shader expects.
inline LightingUniforms packLighting(const SceneLights& lights) {
    LightingUniforms u;
    u.ambient = lights.ambient;
    u.dirDirection = Vec4(lights.directional.direction.x,
                          lights.directional.direction.y,
                          lights.directional.direction.z,
                          0.0f);
    u.dirColor = lights.directional.color;
    u.pointPosition = Vec4(lights.point.position.x,
                           lights.point.position.y,
                           lights.point.position.z,
                           0.0f);
    u.pointColor = lights.point.color;
    u.pointParams = Vec4(lights.point.range, lights.point.attenuation, 0.0f, 0.0f);
    return u;
}

} // namespace fm
