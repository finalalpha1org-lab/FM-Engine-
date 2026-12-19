// ============================================================================
// FM Engine — FERNITE: Virtualized Geometry (Nanite-style)
// ----------------------------------------------------------------------------
// FERNITE is the engine's virtualized-geometry system — our take on
// Unreal Engine 5's Nanite. Instead of drawing a mesh as one blob of
// triangles, the mesh is decomposed into spatially-coherent triangle
// clusters (meshlets), organized into a cluster hierarchy, and the
// renderer selects per-region detail by SCREEN-SPACE ERROR rather than
// fixed distance bands.
//
// Core ideas (mirroring Nanite):
//
//   - Clusters: the mesh is partitioned into contiguous groups of
//     triangles (spatial-grid clustering). Each cluster is one draw
//     unit with its own AABB.
//   - Cluster hierarchy: clusters are merged bottom-up into a tree
//     (parent = union of children). The root is the whole mesh;
//     leaves are the finest clusters.
//   - Screen-space-error LOD: for a node at view distance d with
//     bounding-sphere radius r, the projected error is
//
//         error = r / d * (viewportHeight / (2 * tan(fov/2)))
//
//     If error <= pixelThreshold (default ~1 px), the node's detail
//     is indistinguishable from finer detail on screen, so the node
//     is drawn and its children are skipped. Near geometry descends
//     to fine clusters; distant geometry collapses to coarse nodes.
//     This gives smooth, pop-free LOD driven by actual on-screen
//     geometry size — no distance bands, no popping.
//   - Frustum culling at every node (subtree skip).
//
// Two consumption paths:
//
//   1. FerniteRenderer: per-frame screen-error selection (primary).
//   2. toLODGroup(): adapts the hierarchy into the engine's distance-
//      based LODGroup/LODLevel scheme, so FERNITE also works as an
//      additional LOD method with the existing Culler (18d) —
//      renderFerniteLevel() draws a whole hierarchy level.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"
#include "Culling.h"  // LODGroup (adapter)
#include "Frustum.h"  // Frustum, AABB

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fm {

// Build parameters for the cluster hierarchy.
struct FerniteBuildParams {
    std::uint32_t maxTrianglesPerCluster = 128;  // leaf cluster size cap
    std::uint32_t gridResolution = 16;           // spatial grid cells per axis
};

// A cluster: a contiguous range of triangles in the hierarchy's merged
// index buffer, with world-space bounds.
struct FerniteCluster {
    std::uint32_t triangleOffset = 0;  // first triangle (3 indices) in merged buffer
    std::uint32_t triangleCount = 0;
    AABB bounds;                       // world-space AABB of the cluster
    Vec3 centroid;                     // bounds center (distance/LOD helpers)
};

// One node of the FERNITE hierarchy. Leaves hold one cluster; internal
// nodes hold the union of their children's clusters (contiguous triangle
// range in the merged index buffer).
struct FerniteNode {
    FerniteCluster cluster;
    std::vector<std::int32_t> children;  // node indices (empty = leaf)
    std::uint32_t level = 0;             // 0 = root (coarsest), max = leaves
    bool isLeaf() const { return children.empty(); }
};

// The hierarchy for one mesh. Node 0 is the root.
struct FerniteHierarchy {
    std::vector<FerniteNode> nodes;
    std::vector<std::uint32_t> mergedIndices;  // merged triangle indices (3 per tri)
    std::uint32_t triangleCount = 0;          // total triangles

    std::size_t nodeCount() const { return nodes.size(); }
    bool empty() const { return triangleCount == 0; }

    std::size_t leafCount() const {
        std::size_t n = 0;
        for (const FerniteNode& node : nodes)
            if (node.isLeaf()) ++n;
        return n;
    }
    std::uint32_t maxLevel() const {
        std::uint32_t m = 0;
        for (const FerniteNode& node : nodes)
            m = std::max(m, node.level);
        return m;
    }
};

// Union of two AABBs.
inline AABB unionAABB(const AABB& a, const AABB& b) {
    AABB out = a;
    for (int i = 0; i < 8; ++i)
        out.expand(b.corner(i));
    return out;
}

// Builds a FERNITE hierarchy from a triangle soup. `positions` is a
// vertex array (3 floats per vertex); `indices` is a triangle list (3
// uint32 per triangle). Returns an empty hierarchy on bad input.
//
// Build steps:
//   1. Compute the mesh AABB.
//   2. Assign each triangle to a spatial-grid cell (by centroid).
//   3. Pack cells (deterministic order) into clusters of at most
//      maxTrianglesPerCluster triangles.
//   4. Write the leaves + the merged index buffer (clusters in build
//      order → contiguous triangle ranges).
//   5. Merge adjacent nodes bottom-up (tournament tree) into a single
//      root; parent ranges stay contiguous because children are
//      adjacent in the merged buffer.
FerniteHierarchy buildFerniteHierarchy(const float* positions,
                                       std::size_t vertexCount,
                                       const std::uint32_t* indices,
                                       std::uint32_t triangleCount,
                                       const FerniteBuildParams& params = {});

// Bounding-sphere radius of a node's bounds (half the AABB diagonal).
inline float ferniteNodeRadius(const AABB& bounds) {
    Vec3 ext = bounds.extents();
    return 0.5f * std::sqrt(ext.x * ext.x + ext.y * ext.y + ext.z * ext.z);
}

// Projected screen-space error (in pixels) of a node's bounds at the
// given camera position: error = r / d * projScale, where r is the
// bounding-sphere radius, d the camera→bounds-center distance, and
// projScale = viewportHeight / (2 * tan(fov/2)).
inline float ferniteScreenError(const AABB& bounds, const Vec3& cameraPos,
                                float viewportHeight, float fovY) {
    Vec3 toBounds = bounds.center() - cameraPos;
    float distance = std::max(toBounds.length(), 1e-4f);
    float projScale = viewportHeight / (2.0f * std::tan(fovY * 0.5f));
    return ferniteNodeRadius(bounds) * projScale / distance;
}

// Selects the nodes to draw for one frame: frustum-culls the hierarchy
// and applies screen-space-error LOD from the root down. Returns node
// indices (into hierarchy.nodes), in selection order. An empty mesh
// yields an empty selection.
std::vector<std::int32_t> selectFerniteLod(const FerniteHierarchy& mesh,
                                           const Frustum& frustum,
                                           const Vec3& cameraPos,
                                           float viewportHeight, float fovY,
                                           float pixelErrorThreshold = 1.0f);

// Renderer: draws the mesh's visible clusters with screen-space-error
// LOD. `indexBuffer` must contain the hierarchy's mergedIndices (the
// caller uploads it once at mesh load); vertex buffers are bound by
// the caller as needed. One draw call per selected node.
class FerniteRenderer {
public:
    explicit FerniteRenderer(RHIDevice& device) : device_(device) {}

    void render(RHICommandList& cmd, const FerniteHierarchy& mesh,
                RHIPipeline* pipeline, RHIBuffer* indexBuffer,
                const Mat4& viewProjection, const Frustum& frustum,
                const Vec3& cameraPos, float viewportHeight, float fovY,
                float pixelErrorThreshold = 1.0f) {
        if (!pipeline || !indexBuffer || mesh.empty())
            return;

        std::vector<std::int32_t> selected = selectFerniteLod(
            mesh, frustum, cameraPos, viewportHeight, fovY,
            pixelErrorThreshold);

        pipeline->setViewProjection(viewProjection);
        cmd.setPipeline(pipeline);
        cmd.setIndexBuffer(indexBuffer);
        for (std::int32_t idx : selected) {
            const FerniteNode& node = mesh.nodes[idx];
            if (node.cluster.triangleCount == 0)
                continue;
            cmd.drawIndexed(node.cluster.triangleCount * 3, 1,
                            node.cluster.triangleOffset * 3, 0);
        }
    }

private:
    RHIDevice& device_;
};

// Draws all nodes at the given hierarchy level (frustum-culled). This
// is the distance-based consumption path: the caller picks a level via
// selectLOD/LODGroup and renders that whole level.
inline void renderFerniteLevel(RHICommandList& cmd,
                               const FerniteHierarchy& mesh,
                               std::uint32_t level, RHIPipeline* pipeline,
                               RHIBuffer* indexBuffer,
                               const Mat4& viewProjection,
                               const Frustum& frustum) {
    if (!pipeline || !indexBuffer || mesh.empty())
        return;

    pipeline->setViewProjection(viewProjection);
    cmd.setPipeline(pipeline);
    cmd.setIndexBuffer(indexBuffer);
    for (const FerniteNode& node : mesh.nodes) {
        if (node.level != level || node.cluster.triangleCount == 0)
            continue;
        if (!frustum.intersectsAABB(node.cluster.bounds))
            continue;
        cmd.drawIndexed(node.cluster.triangleCount * 3, 1,
                        node.cluster.triangleOffset * 3, 0);
    }
}

// Adapts a FERNITE hierarchy into the engine's LODGroup scheme (18d),
// so FERNITE works as an additional LOD method with the existing
// Culler. Each hierarchy level becomes one LODLevel; a level's
// maxDistance is the view distance at which that level's nodes reach
// the pixel error threshold (max over the level's nodes — the level
// stays active until even its largest node is sub-pixel). LOD 0 is the
// finest level (leaves); the last LOD is the coarsest (root).
inline LODGroup toLODGroup(const FerniteHierarchy& mesh,
                           float viewportHeight, float fovY,
                           float pixelErrorThreshold = 1.0f) {
    LODGroup group;
    if (mesh.empty())
        return group;

    float projScale = viewportHeight / (2.0f * std::tan(fovY * 0.5f));
    std::uint32_t finest = mesh.maxLevel();
    std::vector<float> levelMax(static_cast<std::size_t>(finest) + 1, 0.0f);
    for (const FerniteNode& node : mesh.nodes) {
        float dist = ferniteNodeRadius(node.cluster.bounds) * projScale /
                     pixelErrorThreshold;
        levelMax[node.level] = std::max(levelMax[node.level], dist);
    }
    // LODGroup orders levels finest → coarsest.
    for (std::uint32_t lvl = finest; lvl > 0; --lvl)
        group.add(levelMax[lvl], 0);
    group.add(levelMax[0], 0);
    return group;
}

} // namespace fm
