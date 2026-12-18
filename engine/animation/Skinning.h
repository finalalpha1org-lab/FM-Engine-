// ============================================================================
// FM Engine — Skinning (Step 18k)
// ----------------------------------------------------------------------------
// Skinning binds mesh vertices to skeleton bones: every vertex lists up
// to four (bone index, weight) pairs, and the vertex's final position
// is the weighted sum of its bones' skinning transforms applied to the
// bind position:
//
//     skinnedPos = Σ w_i · (boneWorld_i · inverseBind_i · bindPos)
//
// where boneWorld_i is the bone's current world matrix (from forward
// kinematics) and inverseBind_i the inverse of its bind-pose world
// matrix (corrects for the bone's rest position). Normals are
// transformed by the inverse-transpose of the combined linear part so
// they stay perpendicular to the skinned surface under non-uniform
// scaling.
//
// This module provides the data model plus CPU-side skinning math —
// the same math a skinned vertex shader performs on the GPU, computed
// on the CPU so the pipeline is complete and testable headless (the
// Null backend path).
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Skeleton.h"

#include <cstdint>
#include <vector>

namespace fm {

// Maximum number of bones that can influence one vertex (standard
// four-bone skinning).
inline constexpr std::size_t kMaxSkinBones = 4;

// One (bone, weight) influence on a vertex.
struct SkinJoint {
    std::int32_t boneIndex = -1;
    float weight = 0.0f;
};

// Per-mesh skinning data: 4 joints per vertex (joints.size() ==
// vertexCount * kMaxSkinBones).
struct SkinData {
    int vertexCount = 0;
    std::vector<SkinJoint> joints;  // 4 joints per vertex, in order

    bool valid() const {
        return vertexCount > 0 &&
               joints.size() == static_cast<std::size_t>(vertexCount) * kMaxSkinBones;
    }

    // The 4 joints influencing vertex `v`.
    const SkinJoint* jointsForVertex(int v) const {
        return joints.data() + static_cast<std::size_t>(v) * kMaxSkinBones;
    }
};

// 3x3 inverse-transpose of the linear part of a skinning matrix.
// Used to transform normals correctly under skinning.
inline Mat4 normalMatrix3(const Mat4& m) {
    // Linear part as a row-major 3x3: element (row r, col c) is
    // m.m[c][r] (column-major storage).
    float a[3][3];
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r)
            a[r][c] = m.m[c][r];

    // Inverse via the adjugate: inv = adj / det, with
    // adj[i][j] = cofactor[j][i].
    float c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    float c01 = -(a[1][0] * a[2][2] - a[1][2] * a[2][0]);
    float c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    float c10 = -(a[0][1] * a[2][2] - a[0][2] * a[2][1]);
    float c11 = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    float c12 = -(a[0][0] * a[2][1] - a[0][1] * a[2][0]);
    float c20 = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    float c21 = -(a[0][0] * a[1][2] - a[0][2] * a[1][0]);
    float c22 = a[0][0] * a[1][1] - a[0][1] * a[1][0];

    float det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
    if (std::abs(det) < 1e-12f)
        return Mat4::identity();  // singular → identity (no flip)

    // inverse = adjugate / det; adj = transpose of the cofactor matrix.
    float inv[3][3];
    inv[0][0] = c00 / det;
    inv[0][1] = c10 / det;
    inv[0][2] = c20 / det;
    inv[1][0] = c01 / det;
    inv[1][1] = c11 / det;
    inv[1][2] = c21 / det;
    inv[2][0] = c02 / det;
    inv[2][1] = c12 / det;
    inv[2][2] = c22 / det;

    // Transpose: `inv` is row-major; storing its transpose into a
    // column-major Mat4 means out.m[c][r] = inv[c][r] (column c of the
    // transpose is row c of the inverse). Normal matrix = inverse-
    // transpose.
    Mat4 out;
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r)
            out.m[c][r] = inv[c][r];
    return out;
}

// Computes per-bone skinning matrices: skin[i] = boneWorld_i ·
// inverseBind_i. `boneWorlds` must have one matrix per bone (matching
// the skeleton's bone count); `inverseBind` likewise.
inline std::vector<Mat4> computeSkinMatrices(
    const std::vector<Mat4>& boneWorlds,
    const std::vector<Mat4>& inverseBind) {
    std::vector<Mat4> out(boneWorlds.size());
    for (std::size_t i = 0; i < boneWorlds.size(); ++i) {
        if (i < inverseBind.size())
            out[i] = boneWorlds[i] * inverseBind[i];
        else
            out[i] = boneWorlds[i];
    }
    return out;
}

// Skins one position: weighted sum of the skinning matrices applied to
// the bind position. Weights are normalized to sum to 1.
inline Vec3 skinPosition(const Vec3& bindPos, const SkinJoint* joints,
                         const std::vector<Mat4>& skinMatrices) {
    float weightSum = 0.0f;
    Vec3 result{0.0f, 0.0f, 0.0f};
    for (std::size_t i = 0; i < kMaxSkinBones; ++i) {
        const SkinJoint& j = joints[i];
        if (j.boneIndex < 0 || j.weight == 0.0f)
            continue;
        if (static_cast<std::size_t>(j.boneIndex) >= skinMatrices.size())
            continue;
        Vec4 transformed =
            skinMatrices[j.boneIndex] * Vec4(bindPos.x, bindPos.y, bindPos.z, 1.0f);
        result += Vec3(transformed.x, transformed.y, transformed.z) * j.weight;
        weightSum += j.weight;
    }
    if (weightSum > 1e-12f)
        result = result / weightSum;
    return result;
}

// Skins one normal: the normals are transformed by the inverse-transpose
// of the combined linear part of the weighted skinning matrices.
inline Vec3 skinNormal(const Vec3& bindNormal, const SkinJoint* joints,
                       const std::vector<Mat4>& skinMatrices) {
    float weightSum = 0.0f;
    // Accumulate the weighted linear parts from a zero base (the
    // linear part of the combined matrix; normals are direction
    // vectors, so the translation row/column stay untouched).
    float linear[3][3] = {{0.0f, 0.0f, 0.0f},
                          {0.0f, 0.0f, 0.0f},
                          {0.0f, 0.0f, 0.0f}};
    for (std::size_t i = 0; i < kMaxSkinBones; ++i) {
        const SkinJoint& j = joints[i];
        if (j.boneIndex < 0 || j.weight == 0.0f)
            continue;
        if (static_cast<std::size_t>(j.boneIndex) >= skinMatrices.size())
            continue;
        const Mat4& m = skinMatrices[j.boneIndex];
        for (int c = 0; c < 3; ++c)
            for (int r = 0; r < 3; ++r)
                linear[r][c] += m.m[c][r] * j.weight;
        weightSum += j.weight;
    }
    if (weightSum > 1e-12f) {
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                linear[r][c] /= weightSum;
    }
    // Rebuild as a column-major Mat4 (linear part in the upper-left).
    Mat4 combined = Mat4::identity();
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r)
            combined.m[c][r] = linear[r][c];
    Mat4 normalMat = normalMatrix3(combined);
    Vec4 transformed = normalMat *
            Vec4(bindNormal.x, bindNormal.y, bindNormal.z, 0.0f);
    return Vec3(transformed.x, transformed.y, transformed.z).normalized();
}

// Skins a whole mesh: positions and normals for every vertex.
inline void skinMesh(const std::vector<Vec3>& positions,
                     const std::vector<Vec3>& normals,
                     const SkinData& skin,
                     const std::vector<Mat4>& skinMatrices,
                     std::vector<Vec3>& outPositions,
                     std::vector<Vec3>& outNormals) {
    outPositions.assign(positions.size(), Vec3{0.0f, 0.0f, 0.0f});
    outNormals.assign(normals.size(), Vec3{0.0f, 0.0f, 0.0f});
    for (int v = 0; v < skin.vertexCount; ++v) {
        const SkinJoint* joints = skin.jointsForVertex(v);
        if (v < static_cast<int>(positions.size()))
            outPositions[v] = skinPosition(positions[v], joints, skinMatrices);
        if (v < static_cast<int>(normals.size()))
            outNormals[v] = skinNormal(normals[v], joints, skinMatrices);
    }
}

} // namespace fm
