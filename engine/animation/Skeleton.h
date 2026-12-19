// ============================================================================
// FM Engine — Skeleton (Step 18k: skeletal animation foundation)
// ----------------------------------------------------------------------------
// The skeleton is the bone hierarchy inside a skinned mesh: a tree of
// bones, each with a local transform (position/rotation/scale) relative
// to its parent. Animating the bones moves the mesh vertices they are
// bound (skinned) to — see Skinning.h.
//
// Forward kinematics: a bone's world transform is its parent's world
// transform multiplied by its local transform. Starting from the root,
// walking the tree in depth-first order yields every bone's world
// matrix. The bind pose (the pose the mesh was modeled in) provides the
// inverse-bind matrices needed by the skinning math.
// ============================================================================
#pragma once

#include "../core/Math.h"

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

    // Local TRS as a 4x4 matrix (T * R * S), column-major.
    Mat4 toLocalMatrix() const {
        return Mat4::translation(localPosition) *
               Mat4::rotation(localRotation) *
               Mat4::scale(localScale);
    }
};

// A skeleton: a tree of bones with forward-kinematics support.
class Skeleton {
public:
    // Adds a bone. Returns the bone index. The skeleton must have a
    // single root (a bone with parentIndex = -1); adding a second root
    // is a no-op that returns -1.
    std::int32_t addBone(const std::string& name, std::int32_t parentIndex) {
        return addBone(name, parentIndex, Vec3{0.0f, 0.0f, 0.0f});
    }

    // Adds a bone with an initial local position. Returns the bone
    // index. The skeleton must have a single root (a bone with
    // parentIndex = -1); adding a second root is a no-op that returns
    // -1.
    std::int32_t addBone(const std::string& name, std::int32_t parentIndex,
                         const Vec3& localPosition) {
        if (parentIndex >= 0 && parentIndex >= static_cast<std::int32_t>(bones_.size()))
            return -1;  // invalid parent reference
        if (parentIndex < 0 && rootIndex_ >= 0)
            return -1;  // a root already exists
        std::int32_t idx = static_cast<std::int32_t>(bones_.size());
        bones_.push_back(Bone{name, parentIndex, localPosition,
                              Quat::identity(), {1.0f, 1.0f, 1.0f}});
        if (parentIndex < 0)
            rootIndex_ = idx;
        return idx;
    }

    std::size_t boneCount() const { return bones_.size(); }
    std::int32_t rootIndex() const { return rootIndex_; }
    bool empty() const { return bones_.empty(); }
    const Bone& bone(std::size_t index) const { return bones_[index]; }
    Bone& bone(std::size_t index) { return bones_[index]; }

    // Local TRS matrices for every bone (in bone order).
    std::vector<Mat4> localMatrices() const {
        std::vector<Mat4> out(bones_.size());
        for (std::size_t i = 0; i < bones_.size(); ++i)
            out[i] = bones_[i].toLocalMatrix();
        return out;
    }

    // Forward kinematics: recomputes every bone's world matrix from
    // the current local transforms. World[root] = local[root];
    // World[i] = World[parent(i)] * local[i]. Results are cached in
    // world_ and exposed via worldMatrices().
    void computeWorldMatrices() {
        world_.assign(bones_.size(), Mat4::identity());
        if (bones_.empty())
            return;
        // Capture the bind pose on the first FK run: the local
        // transforms are the rest pose until an animation mutates
        // them, so the first world matrices ARE the bind pose.
        if (!bindPoseCaptured_) {
            bindWorld_ = world_;
            bindPoseCaptured_ = true;
        }
        // Depth-first traversal from the root so parents are processed
        // before their children.
        std::vector<std::int32_t> stack{rootIndex_};
        std::vector<bool> visited(bones_.size(), false);
        while (!stack.empty()) {
            std::int32_t idx = stack.back();
            stack.pop_back();
            if (idx < 0 || idx >= static_cast<std::int32_t>(bones_.size()))
                continue;
            if (visited[idx])
                continue;
            visited[idx] = true;
            const Bone& b = bones_[idx];
            world_[idx] = (b.parentIndex >= 0 ? world_[b.parentIndex]
                                              : Mat4::identity()) *
                          b.toLocalMatrix();
            for (std::size_t i = 0; i < bones_.size(); ++i) {
                if (static_cast<std::int32_t>(i) != idx &&
                    bones_[i].parentIndex == idx && !visited[i])
                    stack.push_back(static_cast<std::int32_t>(i));
            }
        }
    }

    // The most recently computed world matrices (identity if
    // computeWorldMatrices() has not run yet).
    const std::vector<Mat4>& worldMatrices() const { return world_; }

    // Bind-pose world matrices: the FK result captured at the first
    // computeWorldMatrices() call, before any animation mutates the
    // bone locals. Used to derive the inverse-bind matrices for
    // skinning.
    std::vector<Mat4> bindPoseWorldMatrices() const {
        if (bindPoseCaptured_)
            return bindWorld_;
        // Never computed yet: run FK on the current (rest) locals and
        // capture.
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

    // Validates the hierarchy: every parent index is in range, there is
    // exactly one root, and the graph is acyclic.
    bool validate() const {
        if (bones_.empty())
            return false;
        if (rootIndex_ < 0)
            return false;
        std::vector<bool> hasParent(bones_.size(), false);
        for (std::size_t i = 0; i < bones_.size(); ++i) {
            std::int32_t p = bones_[i].parentIndex;
            if (p >= 0) {
                if (p >= static_cast<std::int32_t>(bones_.size()))
                    return false;
                hasParent[i] = true;
            }
        }
        // Exactly one root.
        std::size_t roots = 0;
        for (std::size_t i = 0; i < bones_.size(); ++i)
            if (!hasParent[i])
                ++roots;
        if (roots != 1)
            return false;
        // Acyclic: every non-root bone is reachable from the root.
        std::vector<bool> reachable(bones_.size(), false);
        std::vector<std::int32_t> stack{rootIndex_};
        while (!stack.empty()) {
            std::int32_t idx = stack.back();
            stack.pop_back();
            if (idx < 0 || idx >= static_cast<std::int32_t>(bones_.size()))
                continue;
            if (reachable[idx])
                continue;
            reachable[idx] = true;
            for (std::size_t i = 0; i < bones_.size(); ++i) {
                if (static_cast<std::int32_t>(i) != idx &&
                    bones_[i].parentIndex == idx)
                    stack.push_back(static_cast<std::int32_t>(i));
            }
        }
        for (std::size_t i = 0; i < bones_.size(); ++i)
            if (!reachable[i])
                return false;
        return true;
    }

private:
    std::vector<Bone> bones_;
    std::int32_t rootIndex_ = -1;
    std::vector<Mat4> world_;      // cached FK results
    std::vector<Mat4> bindWorld_;  // FK result captured at first compute
    bool bindPoseCaptured_ = false;
};

} // namespace fm
