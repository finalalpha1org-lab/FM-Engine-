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
};

// Parenting support: an entity's parent in the scene hierarchy.
// A default-constructed Hierarchy has no parent (root level).
struct Hierarchy {
    Entity parent = nullEntity;
};

} // namespace fm
