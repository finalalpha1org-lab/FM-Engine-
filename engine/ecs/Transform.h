#pragma once
#include "../core/Math.h"
#include "Entity.h"

// FM Engine ECS — transform and hierarchy components.

namespace fm {

// Location, orientation and scale of an entity in the world.
// `toMatrix()` builds the classic TRS matrix (translation * rotation *
// scale), which can be used to position/render the entity.
struct Transform {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat rotation = Quat::identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};

    // Builds the world transform matrix: T * R * S.
    Mat4 toMatrix() const {
        Mat4 translation = Mat4::translation(position);
        Mat4 rotationMatrix = Mat4::rotation(rotation);
        Mat4 scaleMatrix = Mat4::scale(scale);
        return translation * rotationMatrix * scaleMatrix;
    }

    // ---- Convenience accessors ----
    Vec3 getPosition() const { return position; }
    Quat getRotation() const { return rotation; }
    Vec3 getScale() const { return scale; }

    void setPosition(const Vec3& p) { position = p; }
    void setRotation(const Quat& r) { rotation = r; }
    void setScale(const Vec3& s) { scale = s; }

    // ---- Look at ----
    // Orients this transform's +Z axis toward the given world-space target.
    // The world-space up direction is used to determine roll.
    void lookAt(const Vec3& target, const Vec3& up = Vec3(0.0f, 1.0f, 0.0f)) {
        rotation = Quat::lookAt(position, target, up);
    }

    // ---- Inverse transform ----
    // Returns a transform that undoes this one. Computed analytically:
    // inv(T * R * S) = S^-1 * R^-1 * T^-1, where:
    //   T^-1 = translation(-position)
    //   R^-1 = conjugate(rotation)
    //   S^-1 = scale(1/scale)
    Transform inverse() const {
        Transform t;
        // Inverse scale
        t.scale = Vec3(
            scale.x > 1e-12f ? 1.0f / scale.x : 0.0f,
            scale.y > 1e-12f ? 1.0f / scale.y : 0.0f,
            scale.z > 1e-12f ? 1.0f / scale.z : 0.0f);
        // Inverse rotation (quaternion conjugate)
        t.rotation = rotation.conjugate();
        // Inverse translation: M^-1 = S^-1 * R^-1 * T(-pos).
        // The translation of the product is S^-1 * (R^-1 * (-pos)).
        Vec3 invRotPos = t.rotation.rotate(-position);
        t.position = fm::Vec3(
            t.scale.x * invRotPos.x,
            t.scale.y * invRotPos.y,
            t.scale.z * invRotPos.z);
        return t;
    }
};

// Parenting support: an entity's parent in the scene hierarchy.
// A default-constructed Hierarchy has no parent (root level).
struct Hierarchy {
    Entity parent = nullEntity;
};

} // namespace fm
