// ============================================================================
// FM Engine — Culling & LOD System (Step 18d)
// ----------------------------------------------------------------------------
// Engine-side frustum culling and level-of-detail selection.
//
//  - LODGroup: a set of LOD levels, each with a maximum view distance.
//    The LODSelector picks the highest-quality level whose distance
//    threshold the object's view distance falls under.
//  - CullItem: a drawable with an AABB (for culling) and a distance
//    (for LOD). The Culler filters a list of items against a camera
//    frustum and records the selected LOD per surviving item.
//
// Culling is pure engine logic (camera + scene data); the renderer
// consumes the surviving list. Integrates with DeferredRenderer via
// the AABB + distance fields on DeferredDrawItem.
// ============================================================================
#pragma once

#include "Frustum.h"

#include <cstdint>
#include <vector>

namespace fm {

// One level of detail. `maxDistance` is the furthest view distance at
// which this level is selected (levels are ordered high→low quality).
struct LODLevel {
    float maxDistance = 0.0f;  // exclusive upper bound
    std::uint32_t meshIndex = 0;  // index into the LOD's mesh variants
};

// A set of LOD levels, ordered from highest quality (index 0) to
// lowest. The selector picks the first level whose maxDistance the
// view distance does not exceed.
struct LODGroup {
    std::vector<LODLevel> levels;

    bool empty() const { return levels.empty(); }
    std::size_t count() const { return levels.size(); }

    // Adds a level. Levels should be added highest-quality first.
    void add(float maxDistance, std::uint32_t meshIndex = 0) {
        levels.push_back(LODLevel{maxDistance, meshIndex});
    }
};

// Selects the active LOD index for a given view distance.
// Returns 0 (highest quality) if the distance is within the first
// level (viewDistance < maxDistance), or levels.size()-1 for anything
// beyond the last level's maxDistance. Empty group → 0.
inline std::size_t selectLOD(const LODGroup& group, float viewDistance) {
    if (group.empty())
        return 0;
    for (std::size_t i = 0; i < group.levels.size(); ++i) {
        if (viewDistance < group.levels[i].maxDistance)
            return i;
    }
    return group.levels.size() - 1;
}

// A drawable item eligible for culling. Carries an AABB (culling) and
// a view distance (LOD). Mirrors the fields DeferredRenderer needs.
struct CullItem {
    AABB bounds;
    float distance = 0.0f;     // view distance (camera → item center)
    std::uint32_t lodGroup = 0;  // index into the caller's LODGroup list
    std::uint32_t lod = 0;       // selected LOD level (filled by Culler)
};

// Result of a cull pass: the surviving items, each with its LOD set.
struct CullResult {
    std::vector<CullItem> visible;
    std::size_t totalCount = 0;      // items before culling
    std::size_t culledCount = 0;     // items removed by the frustum test
    std::size_t occludedCount = 0;   // items removed by occlusion culling
};

// Frustum + LOD culler. Given a camera frustum and a list of items,
// produces the visible subset with LOD selection applied.
class Culler {
public:
    // Runs the cull pass. `groups` maps lodGroup index → LODGroup.
    CullResult cull(const Frustum& frustum,
                    const std::vector<CullItem>& items,
                    const std::vector<LODGroup>& groups) {
        CullResult result;
        result.totalCount = items.size();
        result.visible.reserve(items.size());

        for (const CullItem& item : items) {
            // Frustum cull: skip items whose AABB is outside the view.
            if (!frustum.intersectsAABB(item.bounds)) {
                ++result.culledCount;
                continue;
            }
            CullItem kept = item;
            // LOD selection by view distance.
            if (kept.lodGroup < groups.size())
                kept.lod = static_cast<std::uint32_t>(
                    selectLOD(groups[kept.lodGroup], kept.distance));
            result.visible.push_back(kept);
        }
        return result;
    }
};

} // namespace fm
