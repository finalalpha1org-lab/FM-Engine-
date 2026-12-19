// ============================================================================
// FM Engine — Terrain Renderer (Step 18n)
// ----------------------------------------------------------------------------
// Draws heightfield terrain chunks through the RHI. The caller has
// already generated chunk meshes at the desired LOD (Terrain::
// buildChunk) and culled/LOD-selected them (18d Culler); this renderer
// uploads each chunk's vertex/index data and issues one indexed draw
// per chunk.
//
// Vertex layout (32 bytes per vertex, matching the engine's default
// mesh layout): position (3) + normal (3) + uv (2) floats.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"
#include "Terrain.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

// One terrain draw: chunk meshes + pipeline state.
struct TerrainDrawItem {
    const std::vector<TerrainChunk>* chunks = nullptr;
    RHIPipeline* pipeline = nullptr;
    Material material;
};

// Renders terrain chunks through the RHI (one indexed draw per chunk).
class TerrainRenderer {
public:
    explicit TerrainRenderer(RHIDevice& device) : device_(device) {}

    void render(RHICommandList& cmd, const TerrainDrawItem& item,
                const Mat4& viewProjection) {
        if (!item.chunks || !item.pipeline)
            return;

        item.pipeline->setViewProjection(viewProjection);
        item.pipeline->setMaterial(item.material);
        cmd.setPipeline(item.pipeline);

        for (const TerrainChunk& chunk : *item.chunks) {
            if (chunk.vertices.empty() || chunk.indices.empty())
                continue;

            // Pack vertices into the GPU layout: pos(3) + normal(3) +
            // uv(2) floats = 32 bytes.
            std::vector<std::uint8_t> bytes(
                chunk.vertices.size() * 32, 0);
            for (std::size_t v = 0; v < chunk.vertices.size(); ++v) {
                const Vertex& vert = chunk.vertices[v];
                float* row = reinterpret_cast<float*>(bytes.data() + v * 32);
                row[0] = vert.position.x;
                row[1] = vert.position.y;
                row[2] = vert.position.z;
                row[3] = vert.normal.x;
                row[4] = vert.normal.y;
                row[5] = vert.normal.z;
                row[6] = vert.uv.x;
                row[7] = vert.uv.y;
            }

            std::vector<std::uint8_t> indexBytes(
                chunk.indices.size() * sizeof(std::uint32_t), 0);
            std::memcpy(indexBytes.data(), chunk.indices.data(),
                        indexBytes.size());

            std::unique_ptr<RHIBuffer> vertexBuffer =
                device_.createBuffer(bytes.size());
            if (!vertexBuffer)
                continue;
            vertexBuffer->upload(bytes.data(), bytes.size());

            std::unique_ptr<RHIBuffer> indexBuffer =
                device_.createBuffer(indexBytes.size());
            if (!indexBuffer)
                continue;
            indexBuffer->upload(indexBytes.data(), indexBytes.size());

            cmd.setVertexBuffer(vertexBuffer.get(), 0);
            cmd.setIndexBuffer(indexBuffer.get());
            cmd.drawIndexed(static_cast<std::uint32_t>(chunk.indices.size()),
                            1, 0, 0);
        }
    }

private:
    RHIDevice& device_;
};

} // namespace fm
