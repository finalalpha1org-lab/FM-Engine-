// ============================================================================
// FM Engine — web editor frame recording through the RHI
// (engine/editor/WebRenderPass.h)
// ----------------------------------------------------------------------------
// Turns the frame WebEditorHost::renderPrepare() produced (camera, draw
// records, grid/icon lines, gizmo overlay) into RHI commands on ANY
// RHICommandList. In the browser the command list is the WebGL2 command
// stream (engine/rhi/webgl2/WebGL2CommandStream.h) replayed by
// web-preview/js/renderer.js; natively the same recording runs against the
// Null backend, so tests can check both produce identical draw counts.
//
// Per mesh instance:
//   pipeline(LitMesh).setMaterial(albedo)            (deferred state)
//   setVertexBuffer(mesh vertices, 0)
//   setIndexBuffer(mesh indices)
//   setVertexBuffer(draw record i, 1)                (instance data view)
//   drawIndexed(mesh index count)
// Particles are one instanced draw (4 vertices x particle count).
// Lines and the overlay are one non-indexed draw each.
// ============================================================================
#pragma once

#include "WebEditor.h"
#include "../rhi/RHI.h"

#include <cstring>
#include <functional>

namespace fm {
namespace web {

struct WebFrameBindings {
    std::function<RHIBuffer*(int meshId)> meshVertices;
    std::function<RHIBuffer*(int meshId)> meshIndices;
    std::function<RHIBuffer*(int drawIndex)> drawRecord;  // view of record i
    RHIBuffer* lines = nullptr;
    RHIBuffer* overlay = nullptr;
    RHIBuffer* particles = nullptr;          // particle records (kParticleStride floats each)
    RHIPipeline* meshPipeline = nullptr;
    RHIPipeline* linePipeline = nullptr;
    RHIPipeline* overlayPipeline = nullptr;
    RHIPipeline* particlePipeline = nullptr;
};

// Records the frame last prepared by host.renderPrepare(w, h).
// Returns false (and records nothing past begin/end) if a draw references a
// mesh id outside the library, which would be a host bug.
inline bool recordEditorFrame(const WebEditorHost& host, RHICommandList& cl, const WebFrameBindings& b) {
    const float* cam = host.cameraBuffer();
    Mat4 view, proj;
    std::memcpy(&view.m[0][0], cam, 16 * sizeof(float));
    std::memcpy(&proj.m[0][0], cam + 16, 16 * sizeof(float));
    const Mat4 viewProj = proj * view;
    bool ok = true;

    cl.begin();
    cl.setRenderTarget(nullptr);  // default framebuffer
    cl.setClearColor(Vec4{cam[44], cam[45], cam[46], cam[47]});
    cl.setViewport(0.0f, 0.0f, cam[52], cam[53]);

    const int draws = host.drawCount();
    if (draws > 0) {
        b.meshPipeline->setViewProjection(viewProj);
        cl.setPipeline(b.meshPipeline);
        const float* d = host.drawBuffer();
        for (int i = 0; i < draws; ++i) {
            const float* rec = d + i * WebEditorHost::kDrawStride;
            const int mid = static_cast<int>(rec[20]);
            const PrimitiveMeshData* mesh = host.mesh(mid);
            if (!mesh) { ok = false; break; }
            if (mesh->indices.empty()) continue;  // freed / not yet built generated slot
            b.meshPipeline->setMaterial(Material(Vec4{rec[16], rec[17], rec[18], rec[19]}));
            cl.setVertexBuffer(b.meshVertices(mid), 0);
            cl.setIndexBuffer(b.meshIndices(mid));
            cl.setVertexBuffer(b.drawRecord(i), 1);
            cl.drawIndexed(static_cast<std::uint32_t>(mesh->indices.size()));
        }
    }
    // Fluid / foam particles: one instanced draw (4-vertex quad per particle).
    if (ok && host.particleCount() > 0 && b.particlePipeline && b.particles) {
        b.particlePipeline->setViewProjection(viewProj);
        cl.setPipeline(b.particlePipeline);
        cl.setVertexBuffer(b.particles, 0);
        cl.draw(4u, static_cast<std::uint32_t>(host.particleCount()));
    }
    if (ok && host.lineVertexCount() > 0) {
        b.linePipeline->setViewProjection(viewProj);
        cl.setPipeline(b.linePipeline);
        cl.setVertexBuffer(b.lines, 0);
        cl.draw(static_cast<std::uint32_t>(host.lineVertexCount()));
    }
    if (ok && host.overlayVertexCount() > 0) {
        b.overlayPipeline->setViewProjection(viewProj);
        cl.setPipeline(b.overlayPipeline);
        cl.setVertexBuffer(b.overlay, 0);
        cl.draw(static_cast<std::uint32_t>(host.overlayVertexCount()));
    }
    cl.end();
    return ok;
}

} // namespace web
} // namespace fm
