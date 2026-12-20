// ============================================================================
// FM Engine — Morph Target System (Step 29a)
// ----------------------------------------------------------------------------
// Morph targets (also called blend shapes) allow vertex displacement
// from a base mesh to one or more target shapes. Each morph target
// stores a set of vertex offsets, and a weight (0-1) controls how
// much each target contributes. The system blends multiple morph
// targets together, producing a deformed mesh from the base.
//
//   * MorphTargetConfig — system configuration: max targets,
//     enable normals, enable clipping.
//   * MorphTarget — a single morph target: name, vertex offsets,
//     normal offsets, weight, enabled.
//   * MorphTargetSet — a collection of morph targets with weights,
//     plus the base mesh vertex count.
//   * MorphTargetResult — the blended result: offset vertices,
//     normals, and per-target weights.
//   * MorphTargetBlender — the main blender: adds targets, sets
//     weights, blends vertices, and computes normals.
//
// Pipeline:
//   1. Store the base mesh vertex positions and normals.
//   2. For each morph target, store the delta (offset) from base.
//   3. To blend: for each vertex, sum (weight_i * delta_i) across
//      all enabled targets.
//   4. Add the summed offset to the base vertex position.
//   5. Optionally recompute normals from the blended vertices.
//
// Ported from standard morph target techniques (MIT licensed refs).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>

namespace fm {

// ============================================================================
// MorphTargetConfig — system configuration
// ============================================================================

struct MorphTargetConfig {
    int maxTargets = 64;          // maximum number of morph targets
    bool enableNormals = true;    // compute blended normals
    bool enableClipping = true;   // clip weights to [0, 1]
    bool enableSorting = false;   // sort targets by weight (for efficiency)
    float epsilon = 0.0001f;      // threshold for zero offsets
};

// ============================================================================
// MorphTarget — a single morph target
// ============================================================================

struct MorphTarget {
    std::string name;                       // target name
    std::vector<Vec3> vertexDeltas;        // offset from base per vertex
    std::vector<Vec3> normalDeltas;        // normal offset from base (optional)
    float weight = 0.0f;                   // blend weight [0, 1]
    bool enabled = true;                   // enable this target
    bool hasNormals = false;               // has normal deltas

    // Check if this target has data for a vertex.
    bool hasVertexDelta(int index) const {
        return index >= 0 && index < static_cast<int>(vertexDeltas.size());
    }

    // Get the vertex delta at a specific index.
    Vec3 getVertexDelta(int index) const {
        if (!hasVertexDelta(index)) return Vec3(0, 0, 0);
        return vertexDeltas[index];
    }

    // Get the normal delta at a specific index.
    Vec3 getNormalDelta(int index) const {
        if (!hasNormals || index < 0 || index >= static_cast<int>(normalDeltas.size()))
            return Vec3(0, 0, 0);
        return normalDeltas[index];
    }

    // Check if this target is valid (has vertex data).
    bool valid() const {
        return !vertexDeltas.empty();
    }

    // Resize the target to the given vertex count.
    void resize(int vertexCount) {
        vertexDeltas.assign(vertexCount, Vec3(0, 0, 0));
        normalDeltas.assign(vertexCount, Vec3(0, 0, 0));
        hasNormals = false;
    }

    // Set a vertex delta.
    void setVertexDelta(int index, const Vec3& delta) {
        if (index >= 0 && index < static_cast<int>(vertexDeltas.size())) {
            vertexDeltas[index] = delta;
        }
    }

    // Set a normal delta.
    void setNormalDelta(int index, const Vec3& delta) {
        if (index >= 0 && index < static_cast<int>(normalDeltas.size())) {
            normalDeltas[index] = delta;
            hasNormals = true;
        }
    }
};

// ============================================================================
// MorphTargetResult — the blended result
// ============================================================================

struct MorphTargetResult {
    std::vector<Vec3> blendedVertices;     // blended vertex positions
    std::vector<Vec3> blendedNormals;      // blended normals (if enabled)
    std::vector<float> activeWeights;      // weights of active targets
    float totalWeight = 0.0f;              // sum of all weights
    int activeTargetCount = 0;             // number of enabled, non-zero targets
    int vertexCount = 0;                   // number of vertices blended
    bool valid = false;                    // result is valid
};

// ============================================================================
// MorphTargetBlender — the main blender
// ============================================================================

class MorphTargetBlender {
public:
    explicit MorphTargetBlender(const MorphTargetConfig& config = {})
        : config_(config) {}

    const MorphTargetConfig& config() const { return config_; }
    void setConfig(const MorphTargetConfig& c) { config_ = c; }

    // Add a morph target to the set.
    int addTarget(const MorphTarget& target) {
        if (static_cast<int>(targets_.size()) >= config_.maxTargets) {
            return -1;  // max targets reached
        }
        targets_.push_back(target);
        return static_cast<int>(targets_.size()) - 1;
    }

    // Add a target by name with a given vertex count.
    int addTarget(const std::string& name, int vertexCount) {
        if (static_cast<int>(targets_.size()) >= config_.maxTargets) {
            return -1;
        }
        MorphTarget target;
        target.name = name;
        target.resize(vertexCount);
        targets_.push_back(target);
        return static_cast<int>(targets_.size()) - 1;
    }

    // Remove a morph target by index.
    void removeTarget(int index) {
        if (index >= 0 && index < static_cast<int>(targets_.size())) {
            targets_.erase(targets_.begin() + index);
        }
    }

    // Remove a morph target by name.
    void removeTargetByName(const std::string& name) {
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            if (targets_[i].name == name) {
                targets_.erase(targets_.begin() + i);
                return;
            }
        }
    }

    void clearTargets() {
        targets_.clear();
    }

    int targetCount() const { return static_cast<int>(targets_.size()); }
    MorphTarget& target(int index) { return targets_[index]; }
    const MorphTarget& target(int index) const { return targets_[index]; }
    const std::vector<MorphTarget>& targets() const { return targets_; }

    // Set the weight of a target.
    void setWeight(int index, float weight) {
        if (index >= 0 && index < static_cast<int>(targets_.size())) {
            if (config_.enableClipping) {
                targets_[index].weight = std::max(0.0f, std::min(1.0f, weight));
            } else {
                targets_[index].weight = weight;
            }
        }
    }

    // Set the enabled state of a target.
    void setEnabled(int index, bool enabled) {
        if (index >= 0 && index < static_cast<int>(targets_.size())) {
            targets_[index].enabled = enabled;
        }
    }

    // Get the total weight (sum of all enabled target weights).
    float totalWeight() const {
        float total = 0.0f;
        for (const auto& t : targets_) {
            if (t.enabled) total += t.weight;
        }
        return total;
    }

    // Get the number of active targets (enabled and weight > 0).
    int activeTargetCount() const {
        int count = 0;
        for (const auto& t : targets_) {
            if (t.enabled && std::fabs(t.weight) > config_.epsilon)
                count++;
        }
        return count;
    }

    // Blend the morph targets into a result.
    // baseVertices: the base mesh vertex positions.
    // baseNormals: the base mesh normals (optional, for normal blending).
    MorphTargetResult blend(const std::vector<Vec3>& baseVertices,
                            const std::vector<Vec3>& baseNormals = {}) const {
        MorphTargetResult result;
        result.vertexCount = static_cast<int>(baseVertices.size());

        if (baseVertices.empty()) {
            result.valid = false;
            return result;
        }

        // Initialize with base vertices.
        result.blendedVertices = baseVertices;

        // Initialize normals if available.
        bool hasNormals = !baseNormals.empty() && config_.enableNormals;
        if (hasNormals) {
            result.blendedNormals = baseNormals;
        }

        // Blend each morph target.
        for (const auto& t : targets_) {
            if (!t.enabled) continue;
            if (std::fabs(t.weight) < config_.epsilon) continue;

            result.activeTargetCount++;
            result.totalWeight += t.weight;
            result.activeWeights.push_back(t.weight);

            // Apply vertex deltas.
            for (int i = 0; i < result.vertexCount; ++i) {
                if (t.hasVertexDelta(i)) {
                    Vec3 delta = t.getVertexDelta(i);
                    result.blendedVertices[i].x += delta.x * t.weight;
                    result.blendedVertices[i].y += delta.y * t.weight;
                    result.blendedVertices[i].z += delta.z * t.weight;
                }
            }

            // Apply normal deltas.
            if (hasNormals && t.hasNormals) {
                for (int i = 0; i < static_cast<int>(result.blendedNormals.size()); ++i) {
                    Vec3 delta = t.getNormalDelta(i);
                    result.blendedNormals[i].x += delta.x * t.weight;
                    result.blendedNormals[i].y += delta.y * t.weight;
                    result.blendedNormals[i].z += delta.z * t.weight;
                }
            }
        }

        result.valid = true;
        return result;
    }

    // Blend and recompute normals from the blended vertices.
    // This is a simplified normal recomputation using cross products
    // of adjacent triangles.
    MorphTargetResult blendAndRecomputeNormals(const std::vector<Vec3>& baseVertices,
                                               const std::vector<int>& indices) const {
        MorphTargetResult result = blend(baseVertices);

        if (!result.valid || indices.size() % 3 != 0) {
            return result;
        }

        // Initialize normals to zero.
        result.blendedNormals.assign(result.vertexCount, Vec3(0, 0, 0));

        // Accumulate face normals.
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            int i0 = indices[i];
            int i1 = indices[i + 1];
            int i2 = indices[i + 2];

            if (i0 < 0 || i1 < 0 || i2 < 0 ||
                i0 >= result.vertexCount || i1 >= result.vertexCount ||
                i2 >= result.vertexCount) continue;

            Vec3 v0 = result.blendedVertices[i0];
            Vec3 v1 = result.blendedVertices[i1];
            Vec3 v2 = result.blendedVertices[i2];

            Vec3 edge1 = Vec3(v1.x - v0.x, v1.y - v0.y, v1.z - v0.z);
            Vec3 edge2 = Vec3(v2.x - v0.x, v2.y - v0.y, v2.z - v0.z);

            Vec3 normal = edge1.cross(edge2);

            result.blendedNormals[i0].x += normal.x;
            result.blendedNormals[i0].y += normal.y;
            result.blendedNormals[i0].z += normal.z;
            result.blendedNormals[i1].x += normal.x;
            result.blendedNormals[i1].y += normal.y;
            result.blendedNormals[i1].z += normal.z;
            result.blendedNormals[i2].x += normal.x;
            result.blendedNormals[i2].y += normal.y;
            result.blendedNormals[i2].z += normal.z;
        }

        // Normalize all normals.
        for (auto& n : result.blendedNormals) {
            float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (len > 0.001f) {
                n.x /= len;
                n.y /= len;
                n.z /= len;
            } else {
                n = Vec3(0, 1, 0);
            }
        }

        return result;
    }

    // Get a single blended vertex position.
    Vec3 getBlendedVertex(int index, const std::vector<Vec3>& baseVertices) const {
        if (index < 0 || index >= static_cast<int>(baseVertices.size()))
            return Vec3(0, 0, 0);

        Vec3 result = baseVertices[index];

        for (const auto& t : targets_) {
            if (!t.enabled || std::fabs(t.weight) < config_.epsilon) continue;
            if (t.hasVertexDelta(index)) {
                Vec3 delta = t.getVertexDelta(index);
                result.x += delta.x * t.weight;
                result.y += delta.y * t.weight;
                result.z += delta.z * t.weight;
            }
        }

        return result;
    }

    // Reset all weights to zero.
    void resetWeights() {
        for (auto& t : targets_) {
            t.weight = 0.0f;
        }
    }

    // Set all weights to the same value.
    void setAllWeights(float weight) {
        for (auto& t : targets_) {
            if (config_.enableClipping) {
                t.weight = std::max(0.0f, std::min(1.0f, weight));
            } else {
                t.weight = weight;
            }
        }
    }

    // Find a target by name. Returns -1 if not found.
    int findTargetByName(const std::string& name) const {
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            if (targets_[i].name == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // Get the maximum vertex count across all targets.
    int maxVertexCount() const {
        int max = 0;
        for (const auto& t : targets_) {
            if (static_cast<int>(t.vertexDeltas.size()) > max)
                max = static_cast<int>(t.vertexDeltas.size());
        }
        return max;
    }

    // Check if the blender is valid (has at least one target).
    bool valid() const {
        return !targets_.empty();
    }

private:
    MorphTargetConfig config_;
    std::vector<MorphTarget> targets_;
};

} // namespace fm
