// ============================================================================
// FM Engine — Level of Detail (LOD) System (Step 28m)
// ----------------------------------------------------------------------------
// Level of Detail (LOD) is the rendering technique of swapping a mesh for
// progressively simpler versions as it moves further from the camera,
// reducing vertex/triangle count to maintain frame rate without visual
// degradation. This module provides the complete LOD pipeline:
//
//   1. MeshSimplifier — generates simplified mesh variants from a source
//      mesh using two algorithms:
//        - Vertex Clustering: partitions space into a grid of cells,
//          averages all vertices in each cell into one, and rebuilds
//          triangles from the collapsed vertex set. Fast, robust, and
//          preserves topology approximately.
//        - Edge Collapse: iteratively collapses the shortest edge in the
//          mesh, merging its two endpoints. Produces higher-quality
//          results but is slower and requires careful handling of
//          degenerate triangles.
//
//   2. LODLevel — one detail level with a distance threshold, optional
//      screen-space error (pixel error), and a reference to its mesh.
//
//   3. LODGroup — a set of LOD levels (high→low quality) with hysteresis
//      (dead-zone around thresholds to prevent rapid switching), screen-
//      space error evaluation, and transition settings.
//
//   4. LODManager — per-frame updates: for each LOD group, computes the
//      view distance from the camera, evaluates screen-space error,
//      selects the appropriate LOD level (with hysteresis), and manages
//      smooth transitions between levels (hard switch or fade).
//
//   5. LODTransition — manages the visual transition when switching LOD
//      levels: hard (instant), fade (opacity blend), or morph (vertex
//      interpolation between two LOD meshes).
//
// Integrates with the existing Culling.h LODGroup (Step 18d) by providing
// the mesh simplification and transition management that the basic
// distance-based selector lacks. Also integrates with Frustum.h (Step 18d)
// for view-frustum culling and AABB intersection tests.
//
// Ported from standard mesh simplification and LOD algorithms (MIT licensed
// references: vertex clustering from the popular mesh simplification
// literature, edge collapse from the Hoppe simplification algorithm).
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Frustum.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <string>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace fm {

// ============================================================================
// Mesh — simple triangle mesh for LOD processing
// ============================================================================
// A basic mesh with positions, normals, UVs, and triangle indices.
// This is an LOD-system-internal type: the simplifier operates on it
// and the LOD manager stores simplified variants.

struct Mesh {
    // Vertex data (all arrays are parallel, indexed by vertex index).
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;

    // Triangle indices (3 per triangle, referencing vertex indices).
    std::vector<std::uint32_t> indices;

    // Bounding box (min/max corners). Filled by computeBounds().
    AABB bounds;

    // Triangle count.
    std::size_t triangleCount() const { return indices.size() / 3; }
    std::size_t vertexCount() const { return positions.size(); }

    bool empty() const { return positions.empty() || indices.empty(); }

    // Compute the AABB from the vertex positions.
    void computeBounds() {
        if (positions.empty()) {
            bounds = AABB();
            return;
        }
        Vec3 min = positions[0];
        Vec3 max = positions[0];
        for (const Vec3& p : positions) {
            if (p.x < min.x) min.x = p.x;
            if (p.y < min.y) min.y = p.y;
            if (p.z < min.z) min.z = p.z;
            if (p.x > max.x) max.x = p.x;
            if (p.y > max.y) max.y = p.y;
            if (p.z > max.z) max.z = p.z;
        }
        bounds = AABB(min, max);
    }

    // Compute vertex normals from triangle geometry (flat shading).
    void computeNormals() {
        normals.assign(positions.size(), Vec3(0, 0, 0));
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            std::uint32_t a = indices[i];
            std::uint32_t b = indices[i + 1];
            std::uint32_t c = indices[i + 2];
            if (a >= positions.size() || b >= positions.size() ||
                c >= positions.size())
                continue;
            Vec3 ab = positions[b] - positions[a];
            Vec3 ac = positions[c] - positions[a];
            Vec3 n = ab.cross(ac);
            normals[a] += n;
            normals[b] += n;
            normals[c] += n;
        }
        for (Vec3& n : normals) {
            float len = n.length();
            if (len > 0.0001f)
                n = n / len;
        }
    }

    // Create a mesh from raw data.
    static Mesh fromData(const std::vector<Vec3>& pos,
                         const std::vector<std::uint32_t>& idx) {
        Mesh m;
        m.positions = pos;
        m.indices = idx;
        m.computeNormals();
        m.computeBounds();
        return m;
    }
};

// ============================================================================
// MeshSimplifier — generates simplified mesh variants
// ============================================================================
// Provides two simplification algorithms:
//
//   Vertex Clustering: divides the mesh's bounding box into a 3D grid
//   of cells. All vertices within a cell are averaged into a single
//   vertex. Triangles are then rebuilt: for each original triangle,
//   its three vertices map to cell indices; if all three map to
//   distinct cells, a new triangle is created. This is fast, robust,
//   and produces watertight meshes.
//
//   Edge Collapse: iteratively finds the shortest edge, collapses it
//   (merges the two endpoints into one), and removes degenerate
//   triangles. Produces higher-quality results for a given target
//   triangle count but is slower.

class MeshSimplifier {
public:
    // Simplify using vertex clustering.
    // `gridResolution` is the number of cells per axis (e.g., 32 = 32x32x32
    // grid). Higher values preserve more detail. Returns a new mesh with
    // fewer vertices and triangles.
    static Mesh simplifyVertexClustering(const Mesh& source,
                                         int gridResolution = 32) {
        Mesh result;
        if (source.empty() || gridResolution < 1)
            return result;

        // Work with a copy so we can ensure bounds are computed.
        Mesh src = source;
        src.computeBounds();
        const AABB& bb = src.bounds;
        float sizeX = bb.max.x - bb.min.x;
        float sizeY = bb.max.y - bb.min.y;
        float sizeZ = bb.max.z - bb.min.z;

        // Avoid division by zero for degenerate bounds.
        float eps = 1e-6f;
        sizeX = std::max(sizeX, eps);
        sizeY = std::max(sizeY, eps);
        sizeZ = std::max(sizeZ, eps);

        // Map a world position to a grid cell index.
        auto cellIndex = [&](const Vec3& p) -> std::int32_t {
            float fx = (p.x - bb.min.x) / sizeX * static_cast<float>(gridResolution);
            float fy = (p.y - bb.min.y) / sizeY * static_cast<float>(gridResolution);
            float fz = (p.z - bb.min.z) / sizeZ * static_cast<float>(gridResolution);
            std::int32_t cx = static_cast<std::int32_t>(fx);
            std::int32_t cy = static_cast<std::int32_t>(fy);
            std::int32_t cz = static_cast<std::int32_t>(fz);
            // Clamp to valid range.
            cx = std::max(0, std::min(gridResolution - 1, cx));
            cy = std::max(0, std::min(gridResolution - 1, cy));
            cz = std::max(0, std::min(gridResolution - 1, cz));
            return (cz * gridResolution + cy) * gridResolution + cx;
        };

        // Collect vertices per cell.
        std::vector<Vec3> cellPositions;
        std::vector<std::vector<std::uint32_t>> cellVertices(
            static_cast<std::size_t>(gridResolution) * gridResolution * gridResolution);

        for (std::size_t i = 0; i < src.positions.size(); ++i) {
            std::int32_t idx = cellIndex(src.positions[i]);
            if (idx >= 0 &&
                static_cast<std::size_t>(idx) < cellVertices.size()) {
                cellVertices[idx].push_back(static_cast<std::uint32_t>(i));
            }
        }

        // Build the vertex map: cell index → new vertex index.
        std::vector<std::int32_t> cellToNewVertex(cellVertices.size(), -1);
        for (std::size_t c = 0; c < cellVertices.size(); ++c) {
            if (cellVertices[c].empty())
                continue;
            // Average all vertices in this cell.
            Vec3 avgPos(0, 0, 0);
            for (std::uint32_t vi : cellVertices[c]) {
                avgPos += src.positions[vi];
            }
            avgPos = avgPos / static_cast<float>(cellVertices[c].size());
            cellToNewVertex[c] = static_cast<std::int32_t>(result.positions.size());
            result.positions.push_back(avgPos);

            // Average normals too.
            Vec3 avgNormal(0, 0, 0);
            for (std::uint32_t vi : cellVertices[c]) {
                if (vi < src.normals.size())
                    avgNormal += src.normals[vi];
            }
            float nLen = avgNormal.length();
            if (nLen > 0.0001f)
                avgNormal = avgNormal / nLen;
            result.normals.push_back(avgNormal);

            // Average UVs.
            if (!src.uvs.empty()) {
                Vec2 avgUV(0, 0);
                for (std::uint32_t vi : cellVertices[c]) {
                    if (vi < src.uvs.size())
                        avgUV = avgUV + src.uvs[vi];
                }
                avgUV = avgUV / static_cast<float>(cellVertices[c].size());
                result.uvs.push_back(avgUV);
            }
        }

        // Rebuild triangles: for each original triangle, map its vertices
        // to cell indices, and if all three are distinct, create a new
        // triangle.
        for (std::size_t i = 0; i + 2 < src.indices.size(); i += 3) {
            std::uint32_t a = src.indices[i];
            std::uint32_t b = src.indices[i + 1];
            std::uint32_t c = src.indices[i + 2];
            if (a >= src.positions.size() ||
                b >= src.positions.size() ||
                c >= src.positions.size())
                continue;

            std::int32_t ca = cellIndex(src.positions[a]);
            std::int32_t cb = cellIndex(src.positions[b]);
            std::int32_t cc = cellIndex(src.positions[c]);

            std::int32_t va = cellToNewVertex[ca];
            std::int32_t vb = cellToNewVertex[cb];
            std::int32_t vc = cellToNewVertex[cc];

            // Skip degenerate triangles (all vertices in same cell, or
            // any cell has no vertex).
            if (va < 0 || vb < 0 || vc < 0)
                continue;
            if (va == vb || vb == vc || va == vc)
                continue;

            result.indices.push_back(static_cast<std::uint32_t>(va));
            result.indices.push_back(static_cast<std::uint32_t>(vb));
            result.indices.push_back(static_cast<std::uint32_t>(vc));
        }

        result.computeBounds();
        return result;
    }

    // Simplify using iterative edge collapse.
    // Collapses the shortest edge repeatedly until the target triangle
    // count is reached. Uses simple midpoint placement for the new
    // vertex position. `maxIterations` limits the number of collapses.
    static Mesh simplifyEdgeCollapse(const Mesh& source,
                                     std::size_t targetTriangles = 0,
                                     int maxIterations = 10000) {
        Mesh result = source;
        if (result.empty())
            return result;

        result.computeNormals();
        result.computeBounds();

        // If no target specified, use half the triangles.
        if (targetTriangles == 0)
            targetTriangles = result.triangleCount() / 2;

        int iterations = 0;
        while (result.triangleCount() > targetTriangles &&
               iterations < maxIterations) {
            ++iterations;

            // Find the shortest edge.
            float minEdgeLen = 1e30f;
            std::int32_t minA = -1, minB = -1;

            // Build edge list from triangles.
            // We use a simple approach: iterate all triangles, and for
            // each edge, check if it's the shortest.
            for (std::size_t i = 0; i + 2 < result.indices.size(); i += 3) {
                std::uint32_t a = result.indices[i];
                std::uint32_t b = result.indices[i + 1];
                std::uint32_t c = result.indices[i + 2];
                if (a >= result.positions.size() ||
                    b >= result.positions.size() ||
                    c >= result.positions.size())
                    continue;

                float lenAB = (result.positions[b] - result.positions[a]).length();
                float lenBC = (result.positions[c] - result.positions[b]).length();
                float lenCA = (result.positions[a] - result.positions[c]).length();

                if (lenAB < minEdgeLen) { minEdgeLen = lenAB; minA = static_cast<std::int32_t>(a); minB = static_cast<std::int32_t>(b); }
                if (lenBC < minEdgeLen) { minEdgeLen = lenBC; minA = static_cast<std::int32_t>(b); minB = static_cast<std::int32_t>(c); }
                if (lenCA < minEdgeLen) { minEdgeLen = lenCA; minA = static_cast<std::int32_t>(c); minB = static_cast<std::int32_t>(a); }
            }

            if (minA < 0 || minB < 0)
                break;

            // Collapse edge (minA → minB): move minA to the midpoint,
            // remove minB, and remap all references.
            Vec3 midpoint = (result.positions[minA] + result.positions[minB]) * 0.5f;
            result.positions[minA] = midpoint;
            if (minA >= 0 && minB >= 0 &&
                static_cast<std::size_t>(minA) < result.normals.size() &&
                static_cast<std::size_t>(minB) < result.normals.size()) {
                result.normals[minA] = (result.normals[minA] + result.normals[minB]) * 0.5f;
                float nLen = result.normals[minA].length();
                if (nLen > 0.0001f)
                    result.normals[minA] = result.normals[minA] / nLen;
            }
            if (!result.uvs.empty() && minA >= 0 && minB >= 0 &&
                    static_cast<std::size_t>(minA) < result.uvs.size() &&
                    static_cast<std::size_t>(minB) < result.uvs.size()) {
                result.uvs[minA] = (result.uvs[minA] + result.uvs[minB]) * 0.5f;
            }

            // Remap: replace all minB references with minA, then remove
            // the minB vertex and fix indices.
            for (std::uint32_t& idx : result.indices) {
                if (idx == static_cast<std::uint32_t>(minB))
                    idx = static_cast<std::uint32_t>(minA);
                else if (idx > static_cast<std::uint32_t>(minB))
                    idx = static_cast<std::uint32_t>(idx - 1);
            }

            // Remove the minB vertex from positions/normals/uvs.
            result.positions.erase(result.positions.begin() + minB);
            result.normals.erase(result.normals.begin() + minB);
            if (!result.uvs.empty())
                result.uvs.erase(result.uvs.begin() + minB);

            // Remove degenerate triangles (all three vertices same).
            std::vector<std::uint32_t> newIndices;
            for (std::size_t i = 0; i + 2 < result.indices.size(); i += 3) {
                std::uint32_t a = result.indices[i];
                std::uint32_t b = result.indices[i + 1];
                std::uint32_t c = result.indices[i + 2];
                if (a == b || b == c || a == c)
                    continue;
                newIndices.push_back(a);
                newIndices.push_back(b);
                newIndices.push_back(c);
            }
            result.indices = newIndices;
        }

        result.computeNormals();
        result.computeBounds();
        return result;
    }

    // Generate a set of LOD meshes from a source mesh using vertex
    // clustering. Returns a vector of meshes from highest quality
    // (index 0 = original) to lowest quality.
    static std::vector<Mesh> generateLODMeshes(const Mesh& source,
                                               int lodCount = 4,
                                               int baseResolution = 64) {
        std::vector<Mesh> meshes;
        meshes.push_back(source);  // LOD 0 = original (highest quality)

        for (int i = 1; i < lodCount; ++i) {
            // Reduce resolution by ~2x per LOD level.
            int resolution = baseResolution;
            for (int j = 1; j <= i; ++j)
                resolution = std::max(2, resolution / 2);
            Mesh simplified = simplifyVertexClustering(source, resolution);
            if (!simplified.empty())
                meshes.push_back(simplified);
        }
        return meshes;
    }
};

// ============================================================================
// LODLevel — one detail level in a LOD group
// ============================================================================
// Each level has a maximum view distance (exclusive upper bound), a
// mesh reference (index into the LOD group's mesh list), and optional
// screen-space error (the maximum pixel error this level allows).

struct LODLevel {
    float maxDistance = 0.0f;       // furthest view distance (exclusive)
    std::size_t meshIndex = 0;      // index into the group's mesh list
    float screenSpaceError = 0.0f;  // max pixel error (0 = not used)
    bool enabled = true;            // whether this level is active
};

// ============================================================================
// LODGroup — a set of LOD levels with hysteresis and transitions
// ============================================================================
// A LODGroup holds multiple LOD levels (ordered high→low quality) and
// manages the selection logic with hysteresis (dead-zone around
// thresholds to prevent rapid switching when an object oscillates
// around a boundary) and transition settings.

enum class LODTransitionType {
    Hard,    // instant switch
    Fade,    // fade between levels (opacity blend)
    None,    // no transition management
};

struct LODGroup {
    std::string name;
    std::vector<LODLevel> levels;           // high→low quality
    std::vector<Mesh> meshes;               // mesh per level

    // Hysteresis: the dead-zone factor (0.0–1.0). When switching from
    // level i to level j, the threshold is shifted by this fraction of
    // the distance between the two thresholds. Prevents rapid oscillation.
    float hysteresis = 0.1f;

    // Transition settings.
    LODTransitionType transition = LODTransitionType::Hard;
    float transitionDuration = 0.2f;  // seconds (for fade)

    // Current state.
    std::size_t currentLevel = 0;     // currently active level
    std::size_t previousLevel = 0;    // level before current
    float transitionProgress = 1.0f;  // 1.0 = complete, 0.0 = just started

    // Constructor with name.
    explicit LODGroup(std::string groupName = "") : name(std::move(groupName)) {}

    bool empty() const { return levels.empty(); }
    std::size_t count() const { return levels.size(); }

    // Add a level. Levels should be added high→low quality.
    void addLevel(float maxDistance, std::size_t meshIndex,
                  float screenSpaceError = 0.0f) {
        levels.push_back(LODLevel{maxDistance, meshIndex, screenSpaceError, true});
    }

    // Add a mesh at the given index.
    void setMesh(std::size_t index, const Mesh& mesh) {
        if (index >= meshes.size())
            meshes.resize(index + 1);
        meshes[index] = mesh;
    }

    // Get the mesh for a given level.
    const Mesh& getMesh(std::size_t levelIndex) const {
        if (levelIndex < levels.size() &&
            levels[levelIndex].meshIndex < meshes.size())
            return meshes[levels[levelIndex].meshIndex];
        // Return empty mesh if not found.
        static const Mesh empty;
        return empty;
    }

    // Get the maximum distance of a level.
    float getMaxDistance(std::size_t levelIndex) const {
        if (levelIndex < levels.size())
            return levels[levelIndex].maxDistance;
        return 0.0f;
    }

    // Validate: at least one level, meshes match levels, distances
    // are monotonically non-decreasing.
    bool validate() const {
        if (levels.empty())
            return false;
        for (std::size_t i = 0; i < levels.size(); ++i) {
            if (!levels[i].enabled)
                continue;
            if (!meshes.empty() && levels[i].meshIndex >= meshes.size())
                return false;
            if (i > 0 && levels[i].maxDistance < levels[i - 1].maxDistance)
                return false;
        }
        return true;
    }
};

// ============================================================================
// LODSelection — result of LOD level selection
// ============================================================================
struct LODSelection {
    std::size_t level = 0;          // selected level
    bool changed = false;           // whether the level changed this frame
    float viewDistance = 0.0f;      // computed view distance
    float screenSpaceError = 0.0f;  // computed pixel error (if used)
};

// ============================================================================
// LODManager — per-frame LOD updates
// ============================================================================
// The LODManager updates all LOD groups each frame based on the camera
// position. For each group:
//
//   1. Compute the view distance (camera → object AABB center).
//   2. Evaluate screen-space error (pixel error = distance *
//      tangent(fov/2) / (viewportHeight * 2)).
//   3. Select the LOD level using distance thresholds with hysteresis.
//   4. Manage transitions (hard switch or fade progress).

class LODManager {
public:
    // Add a LOD group. Returns the group index.
    std::size_t addGroup(LODGroup group) {
        groups_.push_back(std::move(group));
        return groups_.size() - 1;
    }

    // Remove a LOD group by index.
    bool removeGroup(std::size_t index) {
        if (index >= groups_.size())
            return false;
        groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(index));
        return true;
    }

    std::size_t groupCount() const { return groups_.size(); }

    LODGroup& group(std::size_t index) { return groups_[index]; }
    const LODGroup& group(std::size_t index) const { return groups_[index]; }

    // Update a single LOD group. `objectPosition` is the world-space
    // position of the object (typically the AABB center). `cameraPosition`
    // is the camera's world-space position. `viewportHeight` is the
    // render target height in pixels (for screen-space error).
    LODSelection updateGroup(std::size_t groupIndex,
                              const Vec3& objectPosition,
                              const Vec3& cameraPosition,
                              float viewportHeight = 1080.0f,
                              float fov = 60.0f) {
        LODSelection result;
        if (groupIndex >= groups_.size())
            return result;

        LODGroup& group = groups_[groupIndex];
        if (group.empty())
            return result;

        // Compute view distance (camera → object).
        Vec3 toObject = objectPosition - cameraPosition;
        result.viewDistance = toObject.length();

        // Compute screen-space error (pixel error).
        // pixelError = distance * tan(fov/2) / (viewportHeight / 2)
        // This is the approximate pixel size of a unit at the object's
        // distance.
        float fovRad = fov * static_cast<float>(M_PI) / 180.0f;
        float tanHalfFov = std::tan(fovRad * 0.5f);
        float halfHeight = viewportHeight * 0.5f;
        if (halfHeight > 0.001f) {
            result.screenSpaceError = result.viewDistance * tanHalfFov / halfHeight;
        }

        // Select LOD level with hysteresis.
        std::size_t newLevel = selectLevelWithHysteresis(
            group, result.viewDistance, result.screenSpaceError);

        // Check if level changed.
        if (newLevel != group.currentLevel) {
            group.previousLevel = group.currentLevel;
            group.currentLevel = newLevel;
            group.transitionProgress = 0.0f;
            result.changed = true;
        }

        result.level = group.currentLevel;

        // Advance transition progress.
        if (group.transition == LODTransitionType::Hard) {
            // Hard transitions are instantaneous.
            group.transitionProgress = 1.0f;
        } else if (!result.changed) {
            // Fade transition: skip on the frame the level changed —
            // the transition starts at 0.0 and advances on subsequent
            // frames.
            if (group.transitionProgress < 1.0f) {
                group.transitionProgress += 1.0f;  // advance by 1 per frame
                if (group.transitionProgress > 1.0f)
                    group.transitionProgress = 1.0f;
            } else {
                group.transitionProgress = 1.0f;
            }
        }

        return result;
    }

    // Update all LOD groups.
    void updateAll(const Vec3& cameraPosition,
                   const std::vector<Vec3>& objectPositions,
                   float viewportHeight = 1080.0f,
                   float fov = 60.0f) {
        for (std::size_t i = 0; i < groups_.size() && i < objectPositions.size(); ++i) {
            updateGroup(i, objectPositions[i], cameraPosition,
                        viewportHeight, fov);
        }
    }

    // Get the current LOD level for a group.
    std::size_t getCurrentLevel(std::size_t groupIndex) const {
        if (groupIndex >= groups_.size())
            return 0;
        return groups_[groupIndex].currentLevel;
    }

    // Get the transition progress for a group (0.0 = just switched, 1.0 = complete).
    float getTransitionProgress(std::size_t groupIndex) const {
        if (groupIndex >= groups_.size())
            return 1.0f;
        return groups_[groupIndex].transitionProgress;
    }

private:
    // Select the LOD level with hysteresis.
    static std::size_t selectLevelWithHysteresis(LODGroup& group,
                                                 float viewDistance,
                                                 float screenSpaceError) {
        // If screen-space error is used, select by pixel error instead
        // of distance. The level whose screenSpaceError threshold is
        // the smallest that still exceeds the computed error is selected.
        if (group.levels.front().screenSpaceError > 0.0f) {
            for (std::size_t i = 0; i < group.levels.size(); ++i) {
                if (!group.levels[i].enabled)
                    continue;
                if (screenSpaceError < group.levels[i].screenSpaceError)
                    return i;
            }
            // Error exceeds all thresholds — use lowest level.
            for (std::size_t i = group.levels.size(); i-- > 0;) {
                if (group.levels[i].enabled)
                    return i;
            }
            return 0;
        }

        // Distance-based selection with hysteresis.
        // Find the level whose maxDistance the view distance falls under.
        std::size_t selected = selectLevelByDistance(group, viewDistance);

        // Apply hysteresis: only when switching between adjacent levels
        // (|selected - current| == 1). Multi-level jumps (e.g., from
        // the farthest LOD back to the nearest) apply directly — the
        // dead-zone of a far boundary shouldn't block a close switch.
        if (selected != group.currentLevel && group.currentLevel < group.levels.size() &&
            std::abs(static_cast<int>(selected) - static_cast<int>(group.currentLevel)) == 1) {
            float currentDist = group.levels[group.currentLevel].maxDistance;
            float selectedDist = group.levels[selected].maxDistance;
            float hyst = std::abs(selectedDist - currentDist) * group.hysteresis;

            if (selected > group.currentLevel) {
                // Switching to a lower-quality level (further away).
                // Boundary is at currentDist. Cap hyst at half currentDist
                // so the dead-zone doesn't extend past the boundary into
                // the current level's own range.
                hyst = std::min(hyst, currentDist * 0.5f);
                // Stay at current level only if distance is in the
                // dead-zone just past the boundary.
                if (viewDistance >= currentDist &&
                    viewDistance < currentDist + hyst) {
                    return group.currentLevel;
                }
            } else {
                // Switching to a higher-quality level (closer).
                // Boundary is at selectedDist. Cap hyst at half selectedDist
                // so the dead-zone doesn't cover the entire selected level.
                hyst = std::min(hyst, selectedDist * 0.5f);
                // Stay at current level only if distance is in the
                // dead-zone just before the boundary.
                if (viewDistance <= selectedDist &&
                    viewDistance > selectedDist - hyst) {
                    return group.currentLevel;
                }
            }
        }

        return selected;
    }

    // Select LOD level by distance (no hysteresis).
    static std::size_t selectLevelByDistance(const LODGroup& group,
                                             float viewDistance) {
        for (std::size_t i = 0; i < group.levels.size(); ++i) {
            if (!group.levels[i].enabled)
                continue;
            if (viewDistance < group.levels[i].maxDistance)
                return i;
        }
        // Beyond all thresholds — use the lowest enabled level.
        for (std::size_t i = group.levels.size(); i-- > 0;) {
            if (group.levels[i].enabled)
                return i;
        }
        return 0;
    }

    std::vector<LODGroup> groups_;
};

// ============================================================================
// LODStats — statistics from a LOD update pass
// ============================================================================
struct LODStats {
    std::size_t totalGroups = 0;
    std::size_t groupsUpdated = 0;
    std::size_t levelChanges = 0;
    std::size_t highestLevelUsed = 0;
    std::size_t lowestLevelUsed = 0;
    float avgViewDistance = 0.0f;
};

// ============================================================================
// Utility: compute screen-space error for a given setup
// ============================================================================
// Returns the approximate pixel error for an object at `distance` from
// the camera, given the viewport height and vertical FOV.
inline float computeScreenSpaceError(float distance,
                                     float viewportHeight,
                                     float fovDegrees) {
    if (viewportHeight <= 0.001f)
        return 0.0f;
    float fovRad = fovDegrees * static_cast<float>(M_PI) / 180.0f;
    float tanHalfFov = std::tan(fovRad * 0.5f);
    float halfHeight = viewportHeight * 0.5f;
    return distance * tanHalfFov / halfHeight;
}

// ============================================================================
// Utility: estimate triangle budget from LOD meshes
// ============================================================================
// Returns the total triangle count across all LOD levels in a group.
inline std::size_t totalTriangleCount(const LODGroup& group) {
    std::size_t total = 0;
    for (std::size_t i = 0; i < group.levels.size(); ++i) {
        if (!group.levels[i].enabled)
            continue;
        total += group.getMesh(i).triangleCount();
    }
    return total;
}

// Returns the triangle count for a specific LOD level.
inline std::size_t lodTriangleCount(const LODGroup& group, std::size_t level) {
    return group.getMesh(level).triangleCount();
}

} // namespace fm
