#pragma once
#include "../core/Math.h"

namespace fm {

// A render material: the visual parameters of a surface. For the
// foundation this is a simple unlit/lit base color; the material/shader
// system grows in later steps (PBR, textures, etc.).
struct Material {
    // Base (albedo) color, RGBA in [0, 1].
    Vec4 baseColor{1.0f, 1.0f, 1.0f, 1.0f};

    Material() = default;
    explicit Material(Vec4 color) : baseColor(color) {}
};

} // namespace fm
