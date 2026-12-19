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

// A spotlight: emits from a position in a cone direction, with an
// inner/outer angle and distance falloff. Like a flashlight or stage
// light.
struct SpotLight {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 direction{0.0f, -1.0f, 0.0f}; // points from light toward scene
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // RGBA intensity
    float range{20.0f};                // max effective distance
    float innerAngle{0.35f};           // inner cone half-angle (radians)
    float outerAngle{0.52f};           // outer cone half-angle (radians)
    float attenuation{1.0f};           // falloff strength

    // Returns the cone intensity at a direction (0 = outside cone,
    // 1 = inside inner cone, smooth interpolation between).
    float coneIntensity(const Vec3& dirToLight) const {
        float cosTheta = dirToLight.dot(direction);
        // Clamp to [0, 1] and compute smooth cone falloff.
        float cosOuter = std::cos(outerAngle);
        float cosInner = std::cos(innerAngle);
        if (cosTheta >= cosInner) return 1.0f;
        if (cosTheta <= cosOuter) return 0.0f;
        // Smooth interpolation between inner and outer cone edges.
        float t = (cosTheta - cosOuter) / (cosInner - cosOuter);
        return t * t;
    }
};

// An area light: emits from a rectangular surface, producing soft
// shadows and realistic soft lighting. Modeled as a rectangle with
// two edge vectors and a normal.
struct AreaLight {
    Vec3 position{0.0f, 0.0f, 0.0f};    // center of the rectangle
    Vec3 normal{0.0f, -1.0f, 0.0f};     // surface normal (points toward scene)
    Vec3 edgeU{1.0f, 0.0f, 0.0f};       // first edge vector (half-width)
    Vec3 edgeV{0.0f, 0.0f, 1.0f};       // second edge vector (half-height)
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // RGBA intensity
    float range{30.0f};                 // max effective distance
};

// Scene lighting: ambient plus one directional, one point, one
// spotlight, and one area light. The new lights default to zero
// intensity so existing scenes are unaffected.
struct SceneLights {
    Vec4 ambient{0.1f, 0.1f, 0.1f, 1.0f};
    DirectionalLight directional;
    PointLight point;
    SpotLight spot;
    AreaLight area;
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
// Only packs the original directional + point lights (backward
// compatible with existing backend shaders). Use packLightingExtended
// for the full set including spot/area.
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

// Extended lighting uniforms: includes spot and area light data.
// Larger than LightingUniforms — used by shaders that support the
// additional light types.
struct LightingUniformsExtended {
    Vec4 ambient;
    Vec4 dirDirection;
    Vec4 dirColor;
    Vec4 pointPosition;
    Vec4 pointColor;
    Vec4 pointParams;
    Vec4 spotPosition;    // position.xyz + padding
    Vec4 spotDirection;   // direction.xyz + padding
    Vec4 spotColor;
    Vec4 spotParams;      // x=range, y=innerAngle, z=outerAngle, w=attenuation
    Vec4 areaPosition;    // position.xyz + padding
    Vec4 areaNormal;      // normal.xyz + padding
    Vec4 areaEdgeU;       // edgeU.xyz + padding
    Vec4 areaEdgeV;       // edgeV.xyz + padding
    Vec4 areaColor;
    Vec4 areaParams;      // x=range, y/z/w = padding
};

// Packs the full scene lighting (directional + point + spot + area)
// into the extended uniform layout.
inline LightingUniformsExtended packLightingExtended(const SceneLights& lights) {
    LightingUniformsExtended u;
    auto base = packLighting(lights);
    u.ambient = base.ambient;
    u.dirDirection = base.dirDirection;
    u.dirColor = base.dirColor;
    u.pointPosition = base.pointPosition;
    u.pointColor = base.pointColor;
    u.pointParams = base.pointParams;

    u.spotPosition = Vec4(lights.spot.position.x, lights.spot.position.y,
                          lights.spot.position.z, 0.0f);
    u.spotDirection = Vec4(lights.spot.direction.x, lights.spot.direction.y,
                           lights.spot.direction.z, 0.0f);
    u.spotColor = lights.spot.color;
    u.spotParams = Vec4(lights.spot.range, lights.spot.innerAngle,
                        lights.spot.outerAngle, lights.spot.attenuation);

    u.areaPosition = Vec4(lights.area.position.x, lights.area.position.y,
                          lights.area.position.z, 0.0f);
    u.areaNormal = Vec4(lights.area.normal.x, lights.area.normal.y,
                        lights.area.normal.z, 0.0f);
    u.areaEdgeU = Vec4(lights.area.edgeU.x, lights.area.edgeU.y,
                       lights.area.edgeU.z, 0.0f);
    u.areaEdgeV = Vec4(lights.area.edgeV.x, lights.area.edgeV.y,
                       lights.area.edgeV.z, 0.0f);
    u.areaColor = lights.area.color;
    u.areaParams = Vec4(lights.area.range, 0.0f, 0.0f, 0.0f);
    return u;
}

} // namespace fm
