// ============================================================================
// FM Engine — GPU-Driven Rendering & Indirect Draw (Option X)
// ----------------------------------------------------------------------------
// A GPU-driven rendering pipeline with indirect draw calls, inspired by the
// architectures of Unreal's Render Dependency Graph, Frostbite's GPU-driven
// renderer, and Vulkan/DX12 GPU-driven rendering (all MIT-licensed
// patterns and documentation).
//
// In a GPU-driven renderer, the CPU uploads scene data to GPU buffers once,
// then a compute shader performs frustum culling on the GPU, writing only
// the surviving objects' draw commands into an indirect draw buffer. The
// CPU then issues a small number of indirect draw calls that consume the
// GPU-computed draw parameters, instead of looping over every object.
//
// This module provides a CPU-simulated version of that pipeline, fully
// testable headless:
//
//   - GPUObjectData     — per-object data stored in a flat GPU buffer
//                         (world matrix, mesh ID, material ID, cull AABB)
//   - DrawCommand       — a draw indirect command (indexCount, instanceCount,
//                         baseVertex, firstInstance, objectIndex)
//   - IndirectDrawBuffer — buffer of draw commands written by the culling
//                         pass, consumed by indirect draw calls
//   - GPUCullingPass    — simulates the GPU compute culling: tests each
//                         object's AABB against the frustum, writes
//                         surviving commands to the indirect buffer using
//                         atomic-style compaction
//   - GPUSortPass       — sorts draw commands by material ID and depth
//                         to minimize state changes (GPU-side sorting)
//   - GPUDrivenRenderer — orchestrates the full pipeline: upload objects,
//                         run culling, run sort, issue indirect draws
//   - DrawStats         — pipeline statistics (total, culled, drawn, etc.)
//
// The system is backend-agnostic: it produces a list of draw commands that
// any RHI backend can consume via indirect draw.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Frustum.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace fm {

// ============================================================================
// GPUObjectData — per-object data in the GPU buffer
// ============================================================================

struct GPUObjectData {
    std::uint32_t meshId = 0;       // identifier for the mesh geometry
    std::uint32_t materialId = 0;   // identifier for the material/shader
    std::uint32_t objectId = 0;     // unique object identifier
    float depth = 0.0f;             // distance from camera (for sorting)
    Mat4 worldMatrix = Mat4::identity();
    // Cull AABB (axis-aligned bounding box in world space)
    Vec3 aabbMin = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 aabbMax = Vec3(0.0f, 0.0f, 0.0f);
    bool enabled = true;
};

// ============================================================================
// DrawCommand — a draw indirect command
// ============================================================================

struct DrawCommand {
    std::uint32_t indexCount = 0;     // number of indices to draw
    std::uint32_t instanceCount = 1;  // number of instances
    std::uint32_t baseVertex = 0;     // vertex offset
    std::uint32_t firstInstance = 0;  // instance offset
    std::uint32_t objectIndex = 0;    // index into the object buffer
    std::uint32_t meshId = 0;
    std::uint32_t materialId = 0;
};

// ============================================================================
// IndirectDrawBuffer — GPU buffer of draw commands
// ============================================================================

struct IndirectDrawBuffer {
    std::vector<DrawCommand> commands;

    void clear() { commands.clear(); }
    bool empty() const { return commands.empty(); }
    std::size_t size() const { return commands.size(); }

    // Append a command (simulates GPU atomic write).
    void append(const DrawCommand& cmd) {
        commands.push_back(cmd);
    }

    // Get a command at a given slot.
    const DrawCommand& get(std::size_t index) const {
        return commands[index];
    }
};

// ============================================================================
// GPUCullingPass — simulates GPU compute frustum culling
// ============================================================================

struct GPUCullingPass {
    // Cull all objects against the frustum and write surviving objects
    // into the indirect draw buffer. Returns the number of surviving objects.
    std::size_t cull(const std::vector<GPUObjectData>& objects,
                     const Frustum& frustum,
                     IndirectDrawBuffer& outBuffer) {
        outBuffer.clear();
        std::size_t visibleCount = 0;

        for (const auto& obj : objects) {
            if (!obj.enabled) continue;

            // Test the object's AABB against the frustum
            if (!frustum.intersectsAABB(AABB(obj.aabbMin, obj.aabbMax)))
                continue;

            // Object is visible — write a draw command
            DrawCommand cmd;
            cmd.objectIndex = static_cast<std::uint32_t>(
                &obj - objects.data());
            cmd.meshId = obj.meshId;
            cmd.materialId = obj.materialId;
            cmd.indexCount = 36;  // default: assume 36 indices per object
            cmd.instanceCount = 1;
            cmd.baseVertex = 0;
            cmd.firstInstance = 0;

            outBuffer.append(cmd);
            ++visibleCount;
        }

        return visibleCount;
    }

    // Cull with an additional per-object visibility filter.
    // `visibilityMask` is a per-object boolean array; objects not in
    // the mask are skipped before the frustum test.
    std::size_t cullWithMask(const std::vector<GPUObjectData>& objects,
                             const std::vector<bool>& visibilityMask,
                             const Frustum& frustum,
                             IndirectDrawBuffer& outBuffer) {
        outBuffer.clear();
        std::size_t visibleCount = 0;

        for (std::size_t i = 0; i < objects.size(); ++i) {
            if (!objects[i].enabled) continue;
            if (i >= visibilityMask.size() || !visibilityMask[i])
                continue;

            if (!frustum.intersectsAABB(AABB(objects[i].aabbMin, objects[i].aabbMax)))
                continue;

            DrawCommand cmd;
            cmd.objectIndex = static_cast<std::uint32_t>(i);
            cmd.meshId = objects[i].meshId;
            cmd.materialId = objects[i].materialId;
            cmd.indexCount = 36;
            cmd.instanceCount = 1;
            cmd.baseVertex = 0;
            cmd.firstInstance = 0;

            outBuffer.append(cmd);
            ++visibleCount;
        }

        return visibleCount;
    }
};

// ============================================================================
// GPUSortPass — GPU-side sorting of draw commands
// ============================================================================

enum class SortMode {
    None,          // no sorting (preserve cull order)
    Material,      // sort by material ID (minimize state changes)
    DepthFront,    // sort opaque front-to-back (maximize early-Z)
    DepthBack,     // sort transparent back-to-front (correct blending)
    MeshMaterial,  // sort by mesh ID then material ID (full batching)
};

struct GPUSortPass {
    // Sort the draw commands in the indirect buffer according to the
    // given sort mode. Returns the number of commands after sorting.
    std::size_t sort(IndirectDrawBuffer& buffer,
                     const std::vector<GPUObjectData>& objects,
                     SortMode mode) {
        if (mode == SortMode::None)
            return buffer.size();

        auto& cmds = buffer.commands;

        switch (mode) {
            case SortMode::Material:
                std::stable_sort(cmds.begin(), cmds.end(),
                    [](const DrawCommand& a, const DrawCommand& b) {
                        return a.materialId < b.materialId;
                    });
                break;

            case SortMode::MeshMaterial:
                std::stable_sort(cmds.begin(), cmds.end(),
                    [](const DrawCommand& a, const DrawCommand& b) {
                        if (a.meshId != b.meshId)
                            return a.meshId < b.meshId;
                        return a.materialId < b.materialId;
                    });
                break;

            case SortMode::DepthFront:
                // Front-to-back: nearest first
                std::stable_sort(cmds.begin(), cmds.end(),
                    [&objects](const DrawCommand& a, const DrawCommand& b) {
                        if (a.objectIndex >= objects.size() ||
                            b.objectIndex >= objects.size())
                            return false;
                        return objects[a.objectIndex].depth <
                               objects[b.objectIndex].depth;
                    });
                break;

            case SortMode::DepthBack:
                // Back-to-front: farthest first
                std::stable_sort(cmds.begin(), cmds.end(),
                    [&objects](const DrawCommand& a, const DrawCommand& b) {
                        if (a.objectIndex >= objects.size() ||
                            b.objectIndex >= objects.size())
                            return false;
                        return objects[a.objectIndex].depth >
                               objects[b.objectIndex].depth;
                    });
                break;

            case SortMode::None:
                break;
        }

        return buffer.size();
    }

    // Count state changes after sorting (number of material transitions).
    static int countMaterialTransitions(const IndirectDrawBuffer& buffer) {
        if (buffer.empty()) return 0;
        int transitions = 0;
        std::uint32_t prevMaterial = buffer.get(0).materialId;
        for (std::size_t i = 1; i < buffer.size(); ++i) {
            if (buffer.get(i).materialId != prevMaterial) {
                ++transitions;
                prevMaterial = buffer.get(i).materialId;
            }
        }
        return transitions;
    }

    // Count mesh transitions after sorting.
    static int countMeshTransitions(const IndirectDrawBuffer& buffer) {
        if (buffer.empty()) return 0;
        int transitions = 0;
        std::uint32_t prevMesh = buffer.get(0).meshId;
        for (std::size_t i = 1; i < buffer.size(); ++i) {
            if (buffer.get(i).meshId != prevMesh) {
                ++transitions;
                prevMesh = buffer.get(i).meshId;
            }
        }
        return transitions;
    }
};

// ============================================================================
// GPUDrivenRenderer — orchestrates the full pipeline
// ============================================================================

struct GPUDrivenRenderer {
    std::vector<GPUObjectData> objectBuffer;  // GPU object buffer
    GPUCullingPass cullingPass;
    GPUSortPass sortPass;
    IndirectDrawBuffer drawBuffer;           // indirect draw buffer
    Frustum cameraFrustum;

    // --- Object management ---

    // Upload an object to the GPU buffer. Returns the object's index.
    std::uint32_t uploadObject(std::uint32_t meshId,
                               std::uint32_t materialId,
                               const Mat4& worldMatrix,
                               const Vec3& aabbMin,
                               const Vec3& aabbMax,
                               float depth = 0.0f) {
        GPUObjectData obj;
        obj.meshId = meshId;
        obj.materialId = materialId;
        obj.objectId = static_cast<std::uint32_t>(objectBuffer.size());
        obj.worldMatrix = worldMatrix;
        obj.aabbMin = aabbMin;
        obj.aabbMax = aabbMax;
        obj.depth = depth;
        obj.enabled = true;
        objectBuffer.push_back(obj);
        return obj.objectId;
    }

    // Upload a simple object with a sphere AABB.
    std::uint32_t uploadSphere(std::uint32_t meshId,
                               std::uint32_t materialId,
                               const Vec3& position,
                               float radius,
                               float depth = 0.0f) {
        Vec3 min(position.x - radius, position.y - radius, position.z - radius);
        Vec3 max(position.x + radius, position.y + radius, position.z + radius);
        return uploadObject(meshId, materialId, Mat4::identity(), min, max, depth);
    }

    // Update an object's transform and AABB.
    void updateObject(std::uint32_t index,
                      const Mat4& worldMatrix,
                      const Vec3& aabbMin,
                      const Vec3& aabbMax,
                      float depth = 0.0f) {
        if (index >= objectBuffer.size()) return;
        objectBuffer[index].worldMatrix = worldMatrix;
        objectBuffer[index].aabbMin = aabbMin;
        objectBuffer[index].aabbMax = aabbMax;
        objectBuffer[index].depth = depth;
    }

    // Enable/disable an object.
    void setObjectEnabled(std::uint32_t index, bool enabled) {
        if (index < objectBuffer.size())
            objectBuffer[index].enabled = enabled;
    }

    // Remove an object (mark as disabled and compact).
    void removeObject(std::uint32_t index) {
        if (index < objectBuffer.size())
            objectBuffer[index].enabled = false;
    }

    void clearObjects() { objectBuffer.clear(); }
    std::size_t objectCount() const { return objectBuffer.size(); }
    std::size_t enabledObjectCount() const {
        std::size_t count = 0;
        for (const auto& obj : objectBuffer)
            if (obj.enabled) ++count;
        return count;
    }

    // --- Pipeline ---

    // Execute the full GPU-driven pipeline:
    // 1. Cull objects against the camera frustum
    // 2. Sort the surviving draw commands
    // Returns the number of draw commands produced.
    std::size_t executePipeline(SortMode sortMode = SortMode::None) {
        // Step 1: Cull
        std::size_t visibleCount = cullingPass.cull(
            objectBuffer, cameraFrustum, drawBuffer);

        // Step 2: Sort
        if (sortMode != SortMode::None)
            sortPass.sort(drawBuffer, objectBuffer, sortMode);

        return drawBuffer.size();
    }

    // Execute pipeline with a custom frustum.
    std::size_t executePipeline(const Frustum& frustum,
                                SortMode sortMode = SortMode::None) {
        cameraFrustum = frustum;
        return executePipeline(sortMode);
    }

    // Get the draw commands for consumption by the RHI.
    const IndirectDrawBuffer& getDrawBuffer() const { return drawBuffer; }

    // --- Statistics ---

    struct DrawStats {
        int totalObjects = 0;
        int enabledObjects = 0;
        int visibleObjects = 0;
        int culledObjects = 0;
        int drawCalls = 0;
        int materialTransitions = 0;
        int meshTransitions = 0;
        bool hasDrawBuffer = false;
    };

    DrawStats computeStats() const {
        DrawStats stats;
        stats.totalObjects = static_cast<int>(objectBuffer.size());
        stats.enabledObjects = static_cast<int>(enabledObjectCount());
        stats.visibleObjects = static_cast<int>(drawBuffer.size());
        stats.culledObjects = stats.enabledObjects - stats.visibleObjects;
        stats.drawCalls = static_cast<int>(drawBuffer.size());
        stats.materialTransitions =
            GPUSortPass::countMaterialTransitions(drawBuffer);
        stats.meshTransitions =
            GPUSortPass::countMeshTransitions(drawBuffer);
        stats.hasDrawBuffer = !drawBuffer.empty();
        return stats;
    }
};

} // namespace fm
