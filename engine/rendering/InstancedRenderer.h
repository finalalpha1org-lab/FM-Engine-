// ============================================================================
// FM Engine — Instanced Rendering (Step 18l)
// ----------------------------------------------------------------------------
// Draws many copies of the same geometry in a single draw call, with
// per-instance transforms (and optional tint). This is the workhorse
// for drawing repeated geometry at scale — trees, crowds, particles,
// foliage — where drawing each instance individually would blow up the
// draw-call count.
//
// Design (world-class, composes with the culling pipeline):
//
//   - InstanceData holds a per-instance world matrix, an optional RGBA
//     tint, and a world-space AABB (used for per-instance frustum
//     culling). Only the matrix + tint are packed into the GPU instance
//     buffer; the AABB is engine-side.
//   - The InstancedRenderer culls in two tiers:
//       1. Quick reject: if the item's group bounds (union of all
//          instance bounds) are outside the frustum, skip the item.
//       2. Per-instance cull: test each instance's AABB against the
//          frustum and compact the survivors into a fresh instance
//          buffer, so only visible instances are drawn.
//   - The geometry buffer binds at vertex slot 0; the packed instance
//     buffer binds at slot 1. The draw is issued with the survivor
//     count as instanceCount.
//
// The RHI already supports instanceCount on draw()/drawIndexed(); this
// module adds the engine-side data model, packing, culling and the
// instanced draw orchestration. The Null backend records instanceCount
// in its DrawRecord, so the full flow is testable headless.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"
#include "Frustum.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

// Per-instance data: world transform, optional tint, and a world-space
// AABB used for per-instance frustum culling.
struct InstanceData {
    Mat4 worldMatrix = Mat4::identity();
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    AABB bounds;  // world-space AABB of this instance (culling only)
};

// Bytes per instance in the GPU instance buffer: Mat4 (16 floats = 64B)
// followed by Vec4 tint (4 floats = 16B).
inline constexpr std::size_t kInstanceStride = 64 + 16;

// Packs instance data into a contiguous byte buffer for the GPU instance
// buffer. Per instance: 64-byte world matrix then 16-byte RGBA tint.
inline std::vector<std::uint8_t> packInstanceBuffer(
    const std::vector<InstanceData>& instances) {
    std::vector<std::uint8_t> out(instances.size() * kInstanceStride, 0);
    std::size_t idx = 0;
    for (const InstanceData& inst : instances) {
        std::memcpy(out.data() + idx, inst.worldMatrix.m, sizeof(Mat4));
        idx += sizeof(Mat4);
        std::memcpy(out.data() + idx, &inst.color, sizeof(Vec4));
        idx += sizeof(Vec4);
    }
    return out;
}

// One instanced draw: a single geometry buffer drawn N times, each
// instance transformed by its own world matrix (and tinted).
struct InstancedDrawItem {
    RHIBuffer* geometry = nullptr;     // vertex buffer (binds at slot 0)
    RHIBuffer* indexBuffer = nullptr;  // optional (indexed draws)
    std::uint32_t vertexCount = 0;     // for non-indexed draws
    std::uint32_t indexCount = 0;      // for indexed draws
    RHIPipeline* pipeline = nullptr;   // pipeline to bind
    Material material;                 // base material
    std::vector<InstanceData> instances;  // per-instance data

    // Culling: union of all instance bounds, for a quick frustum reject
    // before per-instance culling. hasBounds = false disables culling
    // (draws every instance).
    AABB groupBounds;
    bool hasBounds = false;

    std::uint32_t instanceCount() const {
        return static_cast<std::uint32_t>(instances.size());
    }
};

// Instanced renderer: culls instances against a frustum, compacts the
// survivors into an instance buffer, and issues instanced draws.
class InstancedRenderer {
public:
    explicit InstancedRenderer(RHIDevice& device) : device_(device) {}

    // Renders all instanced items. `viewProjection` is passed to each
    // pipeline's shader; `frustum` drives per-instance culling (items
    // with hasBounds = false are drawn unconditionally).
    void render(RHICommandList& cmd,
                const std::vector<InstancedDrawItem>& items,
                const Mat4& viewProjection,
                const Frustum& frustum) {
        for (const InstancedDrawItem& item : items) {
            if (!item.geometry || !item.pipeline || item.instances.empty())
                continue;

            // Tier 1: quick frustum reject on the group bounds.
            if (item.hasBounds && !frustum.intersectsAABB(item.groupBounds))
                continue;

            // Tier 2: per-instance frustum cull, compacting survivors.
            std::vector<InstanceData> visible;
            if (item.hasBounds) {
                visible.reserve(item.instances.size());
                for (const InstanceData& inst : item.instances) {
                    if (frustum.intersectsAABB(inst.bounds))
                        visible.push_back(inst);
                }
            } else {
                visible = item.instances;
            }
            if (visible.empty()) continue;

            // Pack + upload the instance buffer (binds at vertex slot 1).
            std::vector<std::uint8_t> bytes = packInstanceBuffer(visible);
            std::unique_ptr<RHIBuffer> instanceBuffer =
                device_.createBuffer(bytes.size());
            if (!instanceBuffer) continue;
            instanceBuffer->upload(bytes.data(), bytes.size());

            // Bind geometry (slot 0) + instance buffer (slot 1) + draw.
            item.pipeline->setViewProjection(viewProjection);
            item.pipeline->setMaterial(item.material);
            cmd.setPipeline(item.pipeline);
            cmd.setVertexBuffer(item.geometry, 0);
            cmd.setVertexBuffer(instanceBuffer.get(), 1);

            std::uint32_t survivors =
                static_cast<std::uint32_t>(visible.size());
            if (item.indexBuffer && item.indexCount > 0) {
                cmd.setIndexBuffer(item.indexBuffer);
                cmd.drawIndexed(item.indexCount, survivors, 0, 0);
            } else {
                cmd.draw(item.vertexCount, survivors);
            }
        }
    }

private:
    RHIDevice& device_;
};

} // namespace fm
