#pragma once
// FM Engine — Skeleton (bone hierarchy).
//
// Skeletal animation support, following the skeletal-animation pattern of
// Defold (Apache-2.0 — spine/skeletal animation) and Cocos2d-x (BSD).
// A skeleton is a named bone hierarchy; world transforms are computed
// from local transforms and the parent chain.

#include "core/Math.h"

#include <string>
#include <vector>

namespace fm {

struct Bone {
    std::string name;
    int parentIndex = -1; // -1 = root bone

    fm::Vec3 localPosition{0.0f, 0.0f, 0.0f};
    fm::Quat localRotation = fm::Quat::identity();
    fm::Vec3 localScale{1.0f, 1.0f, 1.0f};

    fm::Mat4 localMatrix;
    fm::Mat4 worldMatrix;

    fm::Mat4 computeLocalMatrix() const {
        return fm::Mat4::translation(localPosition) *
               fm::Mat4::rotation(localRotation) *
               fm::Mat4::scale(localScale);
    }
};

class Skeleton {
public:
    // Adds a bone. Returns the bone index, or -1 on duplicate name.
    int addBone(const std::string& p_name, int p_parentIndex,
                const fm::Vec3& p_localPosition = {},
                const fm::Quat& p_localRotation = fm::Quat::identity(),
                const fm::Vec3& p_localScale = {1.0f, 1.0f, 1.0f}) {
        if (findBone(p_name) >= 0) return -1;
        if (p_parentIndex >= 0 && p_parentIndex >= (int)bones_.size()) {
            return -1;
        }
        Bone bone;
        bone.name = p_name;
        bone.parentIndex = p_parentIndex;
        bone.localPosition = p_localPosition;
        bone.localRotation = p_localRotation;
        bone.localScale = p_localScale;
        bones_.push_back(std::move(bone));
        return (int)bones_.size() - 1;
    }

    // Returns the bone index for p_name, or -1 when not found.
    int findBone(const std::string& p_name) const {
        for (size_t i = 0; i < bones_.size(); ++i) {
            if (bones_[i].name == p_name) return static_cast<int>(i);
        }
        return -1;
    }

    Bone& bone(int p_index) { return bones_.at(p_index); }
    const Bone& bone(int p_index) const { return bones_.at(p_index); }

    size_t boneCount() const { return bones_.size(); }
    const std::vector<Bone>& bones() const { return bones_; }

    // Recomputes every bone's local matrix, then walks the hierarchy in
    // index order (parents always precede children by construction) to
    // compute world matrices.
    void computeWorldTransforms() {
        for (Bone& b : bones_) {
            b.localMatrix = b.computeLocalMatrix();
        }
        for (Bone& b : bones_) {
            if (b.parentIndex >= 0) {
                b.worldMatrix = bones_[b.parentIndex].worldMatrix * b.localMatrix;
            } else {
                b.worldMatrix = b.localMatrix;
            }
        }
    }

private:
    std::vector<Bone> bones_;
};

} // namespace fm
