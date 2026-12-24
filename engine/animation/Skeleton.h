// ============================================================================
// FM Engine — Skeleton (bone hierarchy + forward kinematics)
// ----------------------------------------------------------------------------
// The skeleton is the bone hierarchy inside a skinned mesh: a tree of
// bones, each with a local transform (position/rotation/scale) relative
// to its parent. Animating the bones moves the mesh vertices they are
// bound (skinned) to — see Skinning.h.
//
// Forward kinematics: a bone's world transform is its parent's world
// transform multiplied by its local transform. The bind pose (the pose the
// mesh was modeled in) provides the inverse-bind matrices needed by the
// skinning math.
//
// This header unifies two APIs that both ship in FM Engine:
//   * Step 18k API (used by Skinning, IK, Retargeting, SkinnedRenderer):
//       addBone(name, parent[, pos]), rootIndex(), localMatrices(),
//       computeWorldMatrices(), worldMatrices(), bindPoseWorldMatrices(),
//       inverseBindMatrices(), validate().
//   * Gap-matrix API (Defold/Cocos2d-x pattern, used by
//     SkeletalAnimationPlayer): findBone(), bones(), per-bone
//     localMatrix/worldMatrix, computeWorldTransforms().
// Both FK entry points update both caches (world_ and Bone::worldMatrix).
//
// Rules: exactly one root bone; bone names are unique; a parent must be
// added before its children (so index order is a valid FK order).
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// One bone in the hierarchy. `parentIndex` is the index of the parent
// bone in the skeleton (-1 for the root bone).
struct Bone {
    std::string name;
    std::int32_t parentIndex = -1;

    // Local transform relative to the parent bone (TRS).
    Vec3 localPosition{0.0f, 0.0f, 0.0f};
    Quat localRotation = Quat::identity();
    Vec3 localScale{1.0f, 1.0f, 1.0f};

    // Cached matrices (filled by computeWorldTransforms/computeWorldMatrices).
    Mat4 localMatrix = Mat4::identity();
    Mat4 worldMatrix = Mat4::identity();

    // Local TRS as a 4x4 matrix (T * R * S), column-major.
    Mat4 toLocalMatrix() const {
        return Mat4::translation(localPosition) *
               Mat4::rotation(localRotation) *
               Mat4::scale(localScale);
    }
    Mat4 computeLocalMatrix() const { return toLocalMatrix(); }
};

// A skeleton: a tree of bones with forward-kinematics support.
class Skeleton {
public:
    // Adds a bone. Returns the bone index, or -1 when: the parent index is
    // out of range, a second root is added, or the name is already used.
    std::int32_t addBone(const std::string& name, std::int32_t parentIndex,
                         const Vec3& localPosition = Vec3{0.0f, 0.0f, 0.0f},
                         const Quat& localRotation = Quat::identity(),
                         const Vec3& localScale = Vec3{1.0f, 1.0f, 1.0f}) {
        if (parentIndex >= static_cast<std::int32_t>(bones_.size()))
            return -1;  // invalid parent reference (must exist already)
        if (parentIndex < 0 && rootIndex_ >= 0)
            return -1;  // a root already exists
        if (findBone(name) >= 0)
            return -1;  // duplicate name
        Bone b;
        b.name = name;
        b.parentIndex = parentIndex < 0 ? -1 : parentIndex;
        b.localPosition = localPosition;
        b.localRotation = localRotation;
        b.localScale = localScale;
        std::int32_t idx = static_cast<std::int32_t>(bones_.size());
        bones_.push_back(std::move(b));
        if (parentIndex < 0)
            rootIndex_ = idx;
        return idx;
    }

    // Returns the bone index for name, or -1 when not found.
    std::int32_t findBone(const std::string& name) const {
        for (std::size_t i = 0; i < bones_.size(); ++i)
            if (bones_[i].name == name) return static_cast<std::int32_t>(i);
        return -1;
    }

    std::size_t boneCount() const { return bones_.size(); }
    std::int32_t rootIndex() const { return rootIndex_; }
    bool empty() const { return bones_.empty(); }
    const std::vector<Bone>& bones() const { return bones_; }
    const Bone& bone(std::size_t index) const { return bones_.at(index); }
    Bone& bone(std::size_t index) { return bones_.at(index); }
    const Bone& bone(int index) const { return bones_.at(static_cast<std::size_t>(index)); }
    Bone& bone(int index) { return bones_.at(static_cast<std::size_t>(index)); }

    // Local TRS matrices for every bone (in bone order).
    std::vector<Mat4> localMatrices() const {
        std::vector<Mat4> out(bones_.size());
        for (std::size_t i = 0; i < bones_.size(); ++i)
            out[i] = bones_[i].toLocalMatrix();
        return out;
    }

    // Forward kinematics. Parents always precede children (enforced by
    // addBone), so a single pass in index order is a valid traversal.
    // World[root] = local[root]; World[i] = World[parent(i)] * local[i].
    // The first call also captures the bind pose (the rest pose, before any
    // animation mutates the bone locals).
    void computeWorldMatrices() {
        world_.assign(bones_.size(), Mat4::identity());
        for (std::size_t i = 0; i < bones_.size(); ++i) {
            Bone& b = bones_[i];
            b.localMatrix = b.toLocalMatrix();
            b.worldMatrix = (b.parentIndex >= 0
                                 ? bones_[static_cast<std::size_t>(b.parentIndex)].worldMatrix
                                 : Mat4::identity()) *
                            b.localMatrix;
            world_[i] = b.worldMatrix;
        }
        if (!bindPoseCaptured_) {
            bindWorld_ = world_;
            bindPoseCaptured_ = true;
        }
    }
    // Gap-matrix name for the same operation.
    void computeWorldTransforms() { computeWorldMatrices(); }

    // The most recently computed world matrices (empty until FK has run).
    const std::vector<Mat4>& worldMatrices() const { return world_; }

    // Bind-pose world matrices: the FK result captured at the first
    // computeWorldMatrices() call. If FK never ran, computes it on a copy.
    std::vector<Mat4> bindPoseWorldMatrices() const {
        if (bindPoseCaptured_)
            return bindWorld_;
        Skeleton copy = *this;
        copy.computeWorldMatrices();
        return copy.bindWorld_;
    }

    // Inverse of each bind-pose world matrix (skinning correction).
    std::vector<Mat4> inverseBindMatrices() const {
        std::vector<Mat4> bind = bindPoseWorldMatrices();
        std::vector<Mat4> out(bind.size());
        for (std::size_t i = 0; i < bind.size(); ++i)
            out[i] = bind[i].inverse();
        return out;
    }

    // Validates the hierarchy: non-empty, every parent index precedes its
    // child (so the graph is acyclic), and there is exactly one root.
    bool validate() const {
        if (bones_.empty() || rootIndex_ < 0)
            return false;
        std::size_t roots = 0;
        for (std::size_t i = 0; i < bones_.size(); ++i) {
            std::int32_t p = bones_[i].parentIndex;
            if (p < 0) { ++roots; continue; }
            if (p >= static_cast<std::int32_t>(i))
                return false;  // parent must come first (no cycles)
        }
        return roots == 1;
    }

private:
    std::vector<Bone> bones_;
    std::int32_t rootIndex_ = -1;
    std::vector<Mat4> world_;      // cached FK results
    std::vector<Mat4> bindWorld_;  // FK result captured at first compute
    bool bindPoseCaptured_ = false;
};

} // namespace fm
