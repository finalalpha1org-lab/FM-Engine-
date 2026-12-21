// ============================================================================
// FM Engine — Skinned Renderer (Step 18k)
// ----------------------------------------------------------------------------
// Draws skinned geometry through the RHI. Each draw item carries the
// mesh's CPU-side vertex data (positions + normals), the skinning data,
// and the skeleton whose world matrices the Animator has already
// updated for the current frame.
//
// The renderer performs CPU skinning — the same math a skinned vertex
// shader does on the GPU — packs the skinned vertices into a GPU buffer
// (position + normal + UV, matching the default mesh vertex format),
// uploads it, and issues an indexed draw. This keeps the full pipeline
// functional on every backend (the Null backend records the draws, so
// the flow is testable headless); a GPU skinning path can later feed
// the same bone matrices to a skinned shader.
// ============================================================================
#pragma once

#include "../animation/Skinning.h"
#include "../rhi/RHI.h"

#include <cstdint>
#include <vector>

namespace fm {

// One skinned draw: mesh geometry + skinning + skeleton.
struct SkinnedDrawItem {
    const std::vector<Vec3>* positions = nullptr;  // bind-pose vertices
    const std::vector<Vec3>* normals = nullptr;    // bind-pose normals
    RHIBuffer* indexBuffer = nullptr;
    std::uint32_t indexCount = 0;
    RHIPipeline* pipeline = nullptr;
    Material material;
    const SkinData* skin = nullptr;
    const Skeleton* skeleton = nullptr;
};

// Skins and draws a list of skinned meshes.
class SkinnedRenderer {
public:
    explicit SkinnedRenderer(RHIDevice& device) : device_(device) {}

    void render(RHICommandList& cmd,
                const std::vector<SkinnedDrawItem>& items,
                const Mat4& viewProjection) {
        for (const SkinnedDrawItem& item : items) {
            if (!item.pipeline || !item.indexBuffer || !item.skin ||
                !item.skeleton || !item.positions || item.indexCount == 0)
                continue;
            if (!item.skin->valid())
                continue;
            if (item.skin->vertexCount != static_cast<int>(item.positions->size()))
                continue;

            // Bone world matrices: the Animator updated the skeleton for
            // this frame (fall back to a bind-pose FK if not computed).
            std::vector<Mat4> boneWorlds = item.skeleton->worldMatrices();
            if (boneWorlds.size() != item.skeleton->boneCount())
                boneWorlds = item.skeleton->bindPoseWorldMatrices();

            // Per-bone skinning matrices: boneWorld · inverseBind.
            std::vector<Mat4> inverseBind = item.skeleton->inverseBindMatrices();
            std::vector<Mat4> skinMatrices =
                computeSkinMatrices(boneWorlds, inverseBind);

            // CPU skinning.
            std::vector<Vec3> skinnedPositions;
            std::vector<Vec3> skinnedNormals;
            skinMesh(*item.positions, item.normals ? *item.normals
                                                    : std::vector<Vec3>{},
                     *item.skin, skinMatrices, skinnedPositions,
                     skinnedNormals);

            // Pack into the GPU vertex layout (pos + normal + uv), 32B
            // per vertex, matching the default mesh vertex format.
            std::vector<std::uint8_t> bytes(
                skinnedPositions.size() * 32, 0);
            for (std::size_t v = 0; v < skinnedPositions.size(); ++v) {
                float* row = reinterpret_cast<float*>(bytes.data() + v * 32);
                row[0] = skinnedPositions[v].x;
                row[1] = skinnedPositions[v].y;
                row[2] = skinnedPositions[v].z;
                if (v < skinnedNormals.size()) {
                    row[3] = skinnedNormals[v].x;
                    row[4] = skinnedNormals[v].y;
                    row[5] = skinnedNormals[v].z;
                }
                // UV channel left zero (skinned draws carry no UV data).
            }

            std::unique_ptr<RHIBuffer> vertexBuffer =
                device_.createBuffer(bytes.size());
            if (!vertexBuffer)
                continue;
            vertexBuffer->upload(bytes.data(), bytes.size());

            item.pipeline->setViewProjection(viewProjection);
            item.pipeline->setMaterial(item.material);
            cmd.setPipeline(item.pipeline);
            cmd.setVertexBuffer(vertexBuffer.get(), 0);
            cmd.setIndexBuffer(item.indexBuffer);
            cmd.drawIndexed(item.indexCount, 1, 0, 0);
        }
    }

private:
    RHIDevice& device_;
};

} // namespace fm
