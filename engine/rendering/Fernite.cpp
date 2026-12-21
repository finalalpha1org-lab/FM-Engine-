// ============================================================================
// FM Engine — FERNITE: Virtualized Geometry (implementation)
// ----------------------------------------------------------------------------
// See Fernite.h for the design. This file implements the cluster-build
// (spatial-grid clustering + tournament-tree hierarchy merge) and the
// per-frame screen-space-error LOD selection.
// ============================================================================

#include "rendering/Fernite.h"

namespace fm {

namespace {

// Distance from camera to a node's bounds center (never zero).
inline float nodeDistance(const AABB& bounds, const Vec3& cameraPos) {
    return std::max((bounds.center() - cameraPos).length(), 1e-4f);
}

} // namespace

FerniteHierarchy buildFerniteHierarchy(const float* positions,
                                       std::size_t vertexCount,
                                       const std::uint32_t* indices,
                                       std::uint32_t triangleCount,
                                       const FerniteBuildParams& params) {
    FerniteHierarchy hierarchy;
    if (!positions || !indices || triangleCount == 0 || vertexCount == 0)
        return hierarchy;

    hierarchy.triangleCount = triangleCount;

    // 1. Mesh AABB from the vertex soup.
    AABB meshBounds;
    for (std::size_t v = 0; v < vertexCount; ++v)
        meshBounds.expand(Vec3(positions[3 * v], positions[3 * v + 1],
                               positions[3 * v + 2]));
    if (!meshBounds.isValid())
        return hierarchy;  // degenerate mesh

    // 2. Spatial grid: assign each triangle to a cell by centroid.
    const std::uint32_t res = std::max(2u, params.gridResolution);
    Vec3 extents = meshBounds.extents();
    float cellSize = std::max({extents.x, extents.y, extents.z}) /
                     static_cast<float>(res);
    if (cellSize <= 0.0f)
        cellSize = 1.0f;

    const std::size_t cellCount =
        static_cast<std::size_t>(res) * res * res;
    std::vector<std::vector<std::uint32_t>> cells(cellCount);
    for (std::uint32_t t = 0; t < triangleCount; ++t) {
        const std::uint32_t* tri = &indices[3 * t];
        Vec3 c0(positions[3 * tri[0]], positions[3 * tri[0] + 1],
                positions[3 * tri[0] + 2]);
        Vec3 c1(positions[3 * tri[1]], positions[3 * tri[1] + 1],
                positions[3 * tri[1] + 2]);
        Vec3 c2(positions[3 * tri[2]], positions[3 * tri[2] + 1],
                positions[3 * tri[2] + 2]);
        Vec3 centroid = (c0 + c1 + c2) * (1.0f / 3.0f);

        int cx = static_cast<int>(std::floor((centroid.x - meshBounds.min.x) / cellSize));
        int cy = static_cast<int>(std::floor((centroid.y - meshBounds.min.y) / cellSize));
        int cz = static_cast<int>(std::floor((centroid.z - meshBounds.min.z) / cellSize));
        cx = std::clamp(cx, 0, static_cast<int>(res) - 1);
        cy = std::clamp(cy, 0, static_cast<int>(res) - 1);
        cz = std::clamp(cz, 0, static_cast<int>(res) - 1);
        cells[((static_cast<std::size_t>(cz) * res) + cy) * res + cx].push_back(t);
    }

    // 3. Cluster packing: deterministic cell order (z, y, x). Each
    // cluster holds up to maxTrianglesPerCluster triangles; a single
    // cell larger than the cap is split across clusters.
    struct Cluster {
        std::vector<std::uint32_t> tris;
        AABB bounds;
    };
    std::vector<Cluster> clusters;
    Cluster current;
    auto flushCluster = [&]() {
        if (!current.tris.empty()) {
            clusters.push_back(std::move(current));
            current = Cluster{};
        }
    };

    auto triangleBounds = [&](std::uint32_t t) -> AABB {
        const std::uint32_t* tri = &indices[3 * t];
        // AABB default-constructs to the origin, so start from the
        // first vertex instead of expanding an origin-centered box.
        std::uint32_t v0 = tri[0];
        Vec3 p0(positions[3 * v0], positions[3 * v0 + 1],
                positions[3 * v0 + 2]);
        AABB b(p0, p0);
        for (int k = 1; k < 3; ++k) {
            std::uint32_t vi = tri[k];
            b.expand(Vec3(positions[3 * vi], positions[3 * vi + 1],
                          positions[3 * vi + 2]));
        }
        return b;
    };

    for (std::uint32_t cz = 0; cz < res; ++cz)
        for (std::uint32_t cy = 0; cy < res; ++cy)
            for (std::uint32_t cx = 0; cx < res; ++cx) {
                const std::vector<std::uint32_t>& cell =
                    cells[((static_cast<std::size_t>(cz) * res) + cy) * res + cx];
                for (std::uint32_t t : cell) {
                    if (current.tris.empty())
                        current.bounds = triangleBounds(t);
                    else
                        current.bounds = unionAABB(current.bounds, triangleBounds(t));
                    current.tris.push_back(t);
                    if (current.tris.size() >= params.maxTrianglesPerCluster)
                        flushCluster();
                }
            }
    flushCluster();
    if (clusters.empty())
        return hierarchy;

    // 4. Leaves + merged index buffer (clusters in build order → the
    // merged buffer holds each cluster's triangle indices contiguously).
    for (const Cluster& cl : clusters) {
        FerniteNode leaf;
        leaf.cluster.triangleOffset =
            static_cast<std::uint32_t>(hierarchy.mergedIndices.size() / 3);
        leaf.cluster.triangleCount =
            static_cast<std::uint32_t>(cl.tris.size());
        leaf.cluster.bounds = cl.bounds;
        leaf.cluster.centroid = cl.bounds.center();
        for (std::uint32_t t : cl.tris) {
            hierarchy.mergedIndices.push_back(indices[3 * t]);
            hierarchy.mergedIndices.push_back(indices[3 * t + 1]);
            hierarchy.mergedIndices.push_back(indices[3 * t + 2]);
        }
        hierarchy.nodes.push_back(std::move(leaf));
    }

    // 5. Tournament-tree merge: pair adjacent nodes level by level until
    // a single root remains. Adjacent ranges stay contiguous, so a
    // parent's range is simply the union of its children's ranges.
    std::vector<std::int32_t> level;
    for (std::size_t i = 0; i < hierarchy.nodes.size(); ++i)
        level.push_back(static_cast<std::int32_t>(i));

    while (level.size() > 1) {
        std::vector<std::int32_t> next;
        next.reserve((level.size() + 1) / 2);
        for (std::size_t i = 0; i < level.size(); i += 2) {
            if (i + 1 < level.size()) {
                const FerniteNode& a = hierarchy.nodes[level[i]];
                const FerniteNode& b = hierarchy.nodes[level[i + 1]];
                FerniteNode parent;
                parent.cluster.triangleOffset = a.cluster.triangleOffset;
                parent.cluster.triangleCount =
                    a.cluster.triangleCount + b.cluster.triangleCount;
                parent.cluster.bounds =
                    unionAABB(a.cluster.bounds, b.cluster.bounds);
                parent.cluster.centroid = parent.cluster.bounds.center();
                parent.children = {level[i], level[i + 1]};
                parent.level = a.level + 1;
                hierarchy.nodes.push_back(std::move(parent));
                next.push_back(static_cast<std::int32_t>(hierarchy.nodes.size() - 1));
            } else {
                // Odd node carries up unchanged.
                next.push_back(level[i]);
            }
        }
        level = std::move(next);
    }

    // Root is the last surviving level node; move it to index 0 and fix
    // up all child references (swap-style: old root -> 0, old 0 -> root,
    // every other index unchanged).
    std::int32_t root = level[0];
    if (root != 0) {
        for (FerniteNode& node : hierarchy.nodes) {
            for (std::int32_t& c : node.children) {
                if (c == root)
                    c = 0;
                else if (c == 0)
                    c = root;
            }
        }
        std::swap(hierarchy.nodes[0], hierarchy.nodes[root]);
    }

    // Assign levels top-down from the root: root = 0, children =
    // parent + 1. (The bottom-up merge above leaves leaves at level 0.)
    {
        hierarchy.nodes[0].level = 0;
        std::vector<std::int32_t> stack{0};
        while (!stack.empty()) {
            std::int32_t idx = stack.back();
            stack.pop_back();
            FerniteNode& node = hierarchy.nodes[idx];
            for (std::int32_t child : node.children) {
                hierarchy.nodes[child].level = node.level + 1;
                stack.push_back(child);
            }
        }
    }

    return hierarchy;
}

std::vector<std::int32_t> selectFerniteLod(const FerniteHierarchy& mesh,
                                           const Frustum& frustum,
                                           const Vec3& cameraPos,
                                           float viewportHeight, float fovY,
                                           float pixelErrorThreshold) {
    std::vector<std::int32_t> selected;
    if (mesh.empty())
        return selected;

    // Recursive screen-error + frustum traversal.
    struct Traverse {
        const FerniteHierarchy& mesh;
        const Frustum& frustum;
        const Vec3& cameraPos;
        float viewportHeight;
        float fovY;
        float threshold;
        std::vector<std::int32_t>& out;

        void visit(std::int32_t nodeIndex) {
            const FerniteNode& node = mesh.nodes[nodeIndex];
            // Frustum cull: skip the whole subtree.
            if (!frustum.intersectsAABB(node.cluster.bounds))
                return;
            // Screen-space error: if the node's detail is sub-pixel,
            // drawing it is indistinguishable from drawing its children.
            float error = ferniteScreenError(node.cluster.bounds, cameraPos,
                                             viewportHeight, fovY);
            if (error <= threshold || node.isLeaf()) {
                out.push_back(nodeIndex);
                return;
            }
            for (std::int32_t child : node.children)
                visit(child);
        }
    };

    Traverse t{mesh, frustum, cameraPos, viewportHeight, fovY,
               pixelErrorThreshold, selected};
    t.visit(0);
    return selected;
}

} // namespace fm
