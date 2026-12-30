// ============================================================================
// FM Engine — RHI command-stream backend for WebGL2 (engine/rhi/webgl2/)
// ----------------------------------------------------------------------------
// A WebAssembly module cannot call WebGL directly; the browser owns the GL
// context. This backend implements the RHI command list (engine/rhi/RHI.h)
// by encoding every call into a flat uint32 command stream that the WebGL2
// executor in web-preview/js/renderer.js replays verbatim. Engine code keeps
// rendering through RHICommandList / RHIPipeline / RHIBuffer exactly as on
// native backends; only the final GL calls happen in JavaScript.
//
// Stream format (little-endian uint32 words; F = float32 bit pattern):
//   OP_BEGIN                                       1 word
//   OP_END                                         1
//   OP_CLEAR        r g b a (F)                    5
//   OP_VIEWPORT     x y w h (F)                    5
//   OP_PIPELINE     kind                           2   (PipelineKind)
//   OP_VIEW_PROJ    16 x F, column-major           17
//   OP_MATERIAL     r g b a (F)                    5   (baseColor)
//   OP_VERTEX_BUF   slot bufferId byteOffset       4
//   OP_INDEX_BUF    bufferId                       2
//   OP_DRAW         vertexCount instanceCount      3
//   OP_DRAW_INDEXED indexCount instanceCount firstIndex baseVertex   5
//   OP_UNSUPPORTED  rhiCall                        2   (executor throws)
//
// Buffer ids name resources the JS side already owns:
//   kMeshVertexBase + i / kMeshIndexBase + i — mesh library entry i
//     (uploaded once from fm_editor_mesh_*),
//   kLines / kOverlay — the per-frame line + gizmo vertex buffers,
//   kParticles — the per-frame particle buffer (fm_editor_particle_*),
//     drawn as OP_DRAW 4 vertices x particleCount instances,
//   kDraws — the per-frame draw-record buffer; binding it at vertex slot 1
//     with a byte offset selects one record (model matrix, flags) as the
//     instance data of the next draw.
// Pipeline state (view-projection, material) is deferred like a real GPU
// API: setters mark the bound pipeline dirty and the state is emitted at
// the next draw.
// ============================================================================
#pragma once

#include "../RHI.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace fm {
namespace webgl2 {

enum Op : std::uint32_t {
    OP_BEGIN = 1,
    OP_END = 2,
    OP_CLEAR = 3,
    OP_VIEWPORT = 4,
    OP_PIPELINE = 5,
    OP_VIEW_PROJ = 6,
    OP_MATERIAL = 7,
    OP_VERTEX_BUF = 8,
    OP_INDEX_BUF = 9,
    OP_DRAW = 10,
    OP_DRAW_INDEXED = 11,
    OP_UNSUPPORTED = 255,
};

// RHI calls the WebGL2 executor does not implement yet (reported, never
// silently dropped).
enum UnsupportedCall : std::uint32_t {
    CALL_SCISSOR = 1,
    CALL_RENDER_TARGET = 2,
    CALL_TEXTURE = 3,
    CALL_SAMPLER = 4,
    CALL_COMPUTE_BUFFER = 5,
    CALL_COMPUTE_TEXTURE = 6,
    CALL_DISPATCH = 7,
};

enum BufferId : std::uint32_t {
    kLines = 1,
    kOverlay = 2,
    kDraws = 3,
    kParticles = 4,   // per-frame particle records (x y z radius r g b a)
    kMeshVertexBase = 0x10000,
    kMeshIndexBase = 0x20000,
};

// What the executor binds for OP_PIPELINE.
enum class PipelineKind : std::uint32_t {
    LitMesh = 0,      // depth test + write, lit/unshaded/selected shading
    Lines = 1,        // depth test, no depth write, alpha blend
    Overlay = 2,      // no depth test (transform gizmo), alpha blend
    Particles = 3,    // instanced camera-facing sphere impostors, depth test + write
};

// A buffer that lives on the JS/GPU side, referenced by id (+ byte offset
// for views into per-frame buffers). The CPU shadow keeps RHIBuffer
// semantics (map/upload) for code that writes through the interface.
class StreamBuffer final : public RHIBuffer {
public:
    StreamBuffer(std::uint32_t id, std::size_t size, std::uint32_t byteOffset = 0)
        : id_(id), offset_(byteOffset), shadow_(size) {}
    std::size_t size() const override { return shadow_.size(); }
    void* map() override { return shadow_.data(); }
    void unmap() override {}
    void upload(const void* data, std::size_t size, std::size_t offset = 0) override {
        if (!data || offset > shadow_.size()) return;
        std::size_t n = size < shadow_.size() - offset ? size : shadow_.size() - offset;
        std::memcpy(shadow_.data() + offset, data, n);
    }
    std::uint32_t id() const { return id_; }
    std::uint32_t byteOffset() const { return offset_; }
    void setByteOffset(std::uint32_t o) { offset_ = o; }

private:
    std::uint32_t id_;
    std::uint32_t offset_;
    std::vector<std::uint8_t> shadow_;
};

class StreamPipeline final : public RHIPipeline {
public:
    explicit StreamPipeline(PipelineKind kind) : kind_(kind) {}
    bool isValid() const override { return true; }
    void setViewProjection(const Mat4& vp) override { vp_ = vp; vpDirty_ = true; }
    void setMaterial(const Material& m) override { material_ = m; materialDirty_ = true; }
    void setLighting(const SceneLights& l) override { lights_ = l; }
    void setPostProcessParams(const PostProcessParams& p) override { post_ = p; }

    PipelineKind kind() const { return kind_; }
    const Mat4& viewProjection() const { return vp_; }
    const Material& material() const { return material_; }

private:
    friend class CommandStream;
    PipelineKind kind_;
    Mat4 vp_;
    Material material_;
    SceneLights lights_;
    PostProcessParams post_;
    bool vpDirty_ = true;
    bool materialDirty_ = true;
};

class CommandStream final : public RHICommandList {
public:
    struct Stats {
        std::uint32_t draws = 0;          // OP_DRAW
        std::uint32_t indexedDraws = 0;   // OP_DRAW_INDEXED
        std::uint64_t indices = 0;        // sum of indexCount * instances
        std::uint64_t vertices = 0;       // sum of vertexCount * instances
        std::uint32_t pipelineBinds = 0;
        std::uint32_t unsupported = 0;
    };

    // Clears the stream for a new frame.
    void reset() {
        words_.clear();
        stats_ = Stats{};
        pipeline_ = nullptr;
    }
    const std::vector<std::uint32_t>& words() const { return words_; }
    const Stats& stats() const { return stats_; }

    void begin() override { put(OP_BEGIN); }
    void end() override { put(OP_END); }
    void setClearColor(const Vec4& c) override { put(OP_CLEAR); putF(c.x); putF(c.y); putF(c.z); putF(c.w); }
    void setViewport(float x, float y, float w, float h) override { put(OP_VIEWPORT); putF(x); putF(y); putF(w); putF(h); }
    void setScissor(int, int, int, int) override { unsupported(CALL_SCISSOR); }
    void setRenderTarget(RHIRenderTarget* t) override {
        if (t) unsupported(CALL_RENDER_TARGET);  // nullptr = default framebuffer
    }
    void setPipeline(RHIPipeline* p) override {
        pipeline_ = dynamic_cast<StreamPipeline*>(p);
        if (!pipeline_) { unsupported(CALL_RENDER_TARGET); return; }
        put(OP_PIPELINE);
        put(static_cast<std::uint32_t>(pipeline_->kind()));
        pipeline_->vpDirty_ = pipeline_->materialDirty_ = true;  // new binding: re-emit state
        ++stats_.pipelineBinds;
    }
    void setVertexBuffer(RHIBuffer* b, std::uint32_t slot = 0) override {
        auto* sb = dynamic_cast<StreamBuffer*>(b);
        if (!sb) return;
        put(OP_VERTEX_BUF); put(slot); put(sb->id()); put(sb->byteOffset());
    }
    void setIndexBuffer(RHIBuffer* b, std::uint32_t = 0) override {
        auto* sb = dynamic_cast<StreamBuffer*>(b);
        if (!sb) return;
        put(OP_INDEX_BUF); put(sb->id());
    }
    void setTexture(RHITexture*, std::uint32_t = 0) override { unsupported(CALL_TEXTURE); }
    void setSampler(RHISampler*, std::uint32_t = 0) override { unsupported(CALL_SAMPLER); }
    void setComputeBuffer(RHIBuffer*, std::uint32_t = 0) override { unsupported(CALL_COMPUTE_BUFFER); }
    void setComputeTexture(RHITexture*, std::uint32_t = 0) override { unsupported(CALL_COMPUTE_TEXTURE); }
    void draw(std::uint32_t vertexCount, std::uint32_t instanceCount = 1) override {
        flushState();
        put(OP_DRAW); put(vertexCount); put(instanceCount);
        ++stats_.draws;
        stats_.vertices += std::uint64_t(vertexCount) * instanceCount;
    }
    void drawIndexed(std::uint32_t indexCount, std::uint32_t instanceCount = 1,
                     std::uint32_t firstIndex = 0, std::int32_t baseVertex = 0) override {
        flushState();
        put(OP_DRAW_INDEXED); put(indexCount); put(instanceCount); put(firstIndex); put(static_cast<std::uint32_t>(baseVertex));
        ++stats_.indexedDraws;
        stats_.indices += std::uint64_t(indexCount) * instanceCount;
    }
    void dispatch(std::uint32_t, std::uint32_t = 1, std::uint32_t = 1) override { unsupported(CALL_DISPATCH); }

private:
    void put(std::uint32_t w) { words_.push_back(w); }
    void putF(float f) { std::uint32_t w; std::memcpy(&w, &f, 4); words_.push_back(w); }
    void unsupported(UnsupportedCall c) { put(OP_UNSUPPORTED); put(c); ++stats_.unsupported; }
    void flushState() {
        if (!pipeline_) return;
        if (pipeline_->vpDirty_) {
            put(OP_VIEW_PROJ);
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r) putF(pipeline_->vp_.m[c][r]);
            pipeline_->vpDirty_ = false;
        }
        if (pipeline_->materialDirty_ && pipeline_->kind() == PipelineKind::LitMesh) {
            const Vec4& c = pipeline_->material_.baseColor;
            put(OP_MATERIAL); putF(c.x); putF(c.y); putF(c.z); putF(c.w);
            pipeline_->materialDirty_ = false;
        }
    }

    std::vector<std::uint32_t> words_;
    Stats stats_;
    StreamPipeline* pipeline_ = nullptr;
};

} // namespace webgl2
} // namespace fm
