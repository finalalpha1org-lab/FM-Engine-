// ============================================================================
// FM Engine — built-in primitive meshes for editors / runtimes
// ----------------------------------------------------------------------------
// Unit-sized render meshes (box, sphere, cylinder, plane, torus, quad) generated
// by ProceduralMesh (engine/rendering/ProceduralMesh.h) and post-processed
// for direct GPU upload:
//   * unwelded triangles with angle-threshold auto-smoothing (Godot
//     SurfaceTool::generate_normals with a smoothing angle): box faces are
//     flat, sphere/torus smooth, cylinder smooth sides + flat caps;
//   * outward (CCW) winding, verified per triangle;
//   * normalized to fit [-0.5, 0.5]^3 (plane: 1x1 in XZ at y = 0), matching
//     Godot's default BoxMesh/SphereMesh/CylinderMesh/PlaneMesh sizes.
//
// Implemented in PrimitiveMeshes.cpp — a separate translation unit because
// ProceduralMesh.h (via rendering/Frustum.h) and editor/Gizmo.h both define
// fm::AABB.
// ============================================================================
#pragma once
#include "../core/Math.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

struct PrimitiveMeshData {
    std::string name;               // "box", "sphere", "cylinder", "plane", "torus", "quad"
    std::vector<float> vertices;    // interleaved: px py pz nx ny nz
    std::vector<std::uint32_t> indices;
    Vec3 boundsMin{0.0f, 0.0f, 0.0f};
    Vec3 boundsMax{0.0f, 0.0f, 0.0f};

    std::size_t vertexCount() const { return vertices.size() / 6; }
};

// Builds every built-in primitive, in a fixed order (index = mesh id).
std::vector<PrimitiveMeshData> buildPrimitiveMeshes();

// Index of a primitive by name in buildPrimitiveMeshes(), or -1.
int primitiveMeshIndex(const std::string& name);

// Names in mesh-id order.
const std::vector<std::string>& primitiveMeshNames();

} // namespace fm
