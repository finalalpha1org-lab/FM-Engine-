// ============================================================================
// FM Engine — Mesh Upload Helper (Step 26b)
// ----------------------------------------------------------------------------
// Bridges fm::Mesh data to the RHI: builds the vertex format, packs
// vertices into the GPU-ready byte layout, and creates the vertex/index
// buffer data for upload.
//
// This helper is backend-agnostic — it produces the CPU-side data and
// the VertexFormat descriptor. The actual GPU upload happens through
// RHIBuffer::upload() on whatever backend is active.
//
// Vertex layout (default):
//   offset 0:  position (vec3, 12 bytes)
//   offset 12: normal   (vec3, 12 bytes)
//   offset 24: uv       (vec2,  8 bytes)
//   stride:     32 bytes per vertex
//
// ============================================================================
#pragma once

#include "core/Math.h"
#include "rhi/RHI.h"
#include "Mesh.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

// Default vertex format for mesh rendering: position + normal + UV.
// 32-byte stride, 3 attributes at shader locations 0, 1, 2.
inline VertexFormat defaultMeshVertexFormat() {
    VertexFormat format;
    format.add(VertexAttribute::Position, 0);
    format.add(VertexAttribute::Normal, 1);
    format.add(VertexAttribute::UV, 2);
    return format;
}

// Packed vertex data ready for GPU upload.
struct PackedMeshData {
    std::vector<std::uint8_t> vertexData;   // packed vertex buffer
    std::vector<std::uint8_t> indexData;   // index buffer (Uint32)
    VertexFormat format;                   // the vertex format used
    std::uint32_t vertexCount = 0;
    std::uint32_t indexCount = 0;

    bool isValid() const {
        return !vertexData.empty() && !indexData.empty() &&
               format.isValid() && vertexCount > 0 && indexCount > 0;
    }
};

// ----------------------------------------------------------------------
// Packs a Mesh into GPU-ready byte data using the given vertex format.
// The vertex format determines the byte layout and stride.
// Returns true on success.
// ----------------------------------------------------------------------

namespace meshupload {

// Packs mesh vertices into the vertex format's byte layout.
inline bool packMesh(const Mesh& mesh, const VertexFormat& format,
                     PackedMeshData& out) {
    out = PackedMeshData{};
    out.format = format;

    if (!mesh.isValid()) return false;
    if (!format.isValid()) return false;

    // Build a lookup: semantic -> component count.
    auto componentCount = [](VertexAttribute s) -> int {
        switch (s) {
            case VertexAttribute::Position: return 3;
            case VertexAttribute::Normal:   return 3;
            case VertexAttribute::UV:       return 2;
        }
        return 0;
    };

    out.vertexData.resize(mesh.vertices.size() * format.stride);
    out.vertexCount = static_cast<std::uint32_t>(mesh.vertices.size());

    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const Vertex& v = mesh.vertices[i];
        std::uint8_t* dst = out.vertexData.data() + i * format.stride;

        for (const auto& attr : format.attributes) {
            int comps = componentCount(attr.semantic);
            float vals[3] = {0, 0, 0};

            switch (attr.semantic) {
                case VertexAttribute::Position:
                    vals[0] = v.position.x;
                    vals[1] = v.position.y;
                    vals[2] = v.position.z;
                    break;
                case VertexAttribute::Normal:
                    vals[0] = v.normal.x;
                    vals[1] = v.normal.y;
                    vals[2] = v.normal.z;
                    break;
                case VertexAttribute::UV:
                    vals[0] = v.uv.x;
                    vals[1] = v.uv.y;
                    break;
            }

            std::memcpy(dst + attr.offset, vals,
                        static_cast<std::size_t>(comps) * 4);
        }
    }

    // Pack indices as Uint32.
    out.indexData.resize(mesh.indices.size() * 4);
    for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
        std::uint32_t idx = mesh.indices[i];
        std::memcpy(out.indexData.data() + i * 4, &idx, 4);
    }
    out.indexCount = static_cast<std::uint32_t>(mesh.indices.size());

    return out.isValid();
}

// Convenience: packs a mesh with the default mesh vertex format.
inline bool packMesh(const Mesh& mesh, PackedMeshData& out) {
    return packMesh(mesh, defaultMeshVertexFormat(), out);
}

// Creates GPU buffers from packed mesh data. Calls device->createBuffer()
// for vertex and index buffers, then uploads the data.
// Returns a pair of (vertexBuffer, indexBuffer) — either may be null
// if the device is unavailable or allocation fails.
inline std::pair<RHIBuffer*, RHIBuffer*> uploadMesh(
    RHIDevice& device, const PackedMeshData& data) {

    RHIBuffer* vertexBuffer = nullptr;
    RHIBuffer* indexBuffer = nullptr;

    if (!data.isValid()) return {nullptr, nullptr};

    // Vertex buffer.
    {
        auto vbuf = device.createBuffer(data.vertexData.size());
        if (vbuf) {
            vbuf->upload(data.vertexData.data(), data.vertexData.size());
            vertexBuffer = vbuf.release();
        }
    }

    // Index buffer.
    {
        auto ibuf = device.createBuffer(data.indexData.size());
        if (ibuf) {
            ibuf->upload(data.indexData.data(), data.indexData.size());
            indexBuffer = ibuf.release();
        }
    }

    return {vertexBuffer, indexBuffer};
}

} // namespace meshupload

} // namespace fm
