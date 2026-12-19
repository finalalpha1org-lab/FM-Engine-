// ============================================================================
// FM Engine — Null / Headless RHI Backend (Step 26d, extended Step 18b)
// ----------------------------------------------------------------------------
// A fully functional RHIDevice implementation that performs no actual GPU
// work. Every resource is a lightweight in-memory object. Used for:
//   - Headless rendering (no GPU available)
//   - Contract testing (verifying the RHI interface without a GPU)
//   - Offscreen / server rendering pipelines
//   - Backend switching system fallback
//
// This backend validates the full RHI contract path: buffers, textures,
// samplers, pipelines, render targets, command lists, and draw calls —
// all tracked in memory so tests can assert on what was created and what
// commands were recorded.
//
// Deferred rendering (Step 18b): the G-buffer geometry pass is
// simulated — when a G-buffer pipeline draws into a bound render target,
// the target's attachment textures are filled with deterministic values
// derived from the pipeline's material (albedo / encoded normal /
// packed material params), so the deferred data flow is fully
// exercisable and verifiable headless.
//
// ============================================================================
#pragma once

#include "../RHI.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace fm {

namespace nullrhi {

// A null GPU buffer: stores uploaded data in memory, no GPU work.
class NullBuffer final : public RHIBuffer {
public:
    NullBuffer(std::size_t size);

    std::size_t size() const override { return size_; }
    void* map() override { return data_.data(); }
    void unmap() override {}
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    std::vector<std::uint8_t>& cpuData() { return data_; }

private:
    std::size_t size_;
    std::vector<std::uint8_t> data_;
};

// A null GPU texture: stores pixel data in memory.
class NullTexture final : public RHITexture {
public:
    NullTexture(int width, int height, RHITextureFormat format);

    bool isValid() const override { return true; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    RHITextureFormat format() const override { return format_; }
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    std::vector<std::uint8_t>& pixelData() { return pixels_; }

private:
    int width_;
    int height_;
    RHITextureFormat format_;
    std::vector<std::uint8_t> pixels_;
};

// A null sampler: always valid.
class NullSampler final : public RHISampler {
public:
    bool isValid() const override { return true; }
};

// A null shader: always valid.
class NullShader final : public RShader {
public:
    bool isValid() const override { return true; }
};

// A null render target: a set of in-memory attachment textures
// (G-buffer color attachments + depth). Owns its attachments.
class NullRenderTarget final : public RHIRenderTarget {
public:
    NullRenderTarget(int width, int height,
                     std::vector<std::unique_ptr<NullTexture>> colorAttachments,
                     std::unique_ptr<NullTexture> depthAttachment);

    int width() const override { return width_; }
    int height() const override { return height_; }
    std::uint32_t colorAttachmentCount() const override {
        return static_cast<std::uint32_t>(color_.size());
    }
    RHITexture* colorAttachment(std::uint32_t index) const override {
        if (index >= color_.size())
            return nullptr;
        return color_[index].get();
    }
    RHITexture* depthAttachment() const override {
        return depth_.get();
    }

    // Direct access for tests / G-buffer fill simulation.
    std::vector<std::unique_ptr<NullTexture>>& colorTextures() { return color_; }
    NullTexture* nullColorAttachment(std::uint32_t index) const {
        if (index >= color_.size())
            return nullptr;
        return color_[index].get();
    }
    NullTexture* nullDepthAttachment() const { return depth_.get(); }

private:
    int width_;
    int height_;
    std::vector<std::unique_ptr<NullTexture>> color_;
    std::unique_ptr<NullTexture> depth_;
};

// A null pipeline: tracks state set by the application.
class NullPipeline final : public RHIPipeline {
public:
    bool isValid() const override { return true; }
    void setViewProjection(const Mat4& viewProjection) override {
        viewProjection_ = viewProjection;
    }
    void setMaterial(const Material& material) override {
        material_ = material;
    }
    void setLighting(const SceneLights& lights) override {
        lights_ = lights;
    }
    void setPostProcessParams(const PostProcessParams& params) override {
        postProcessParams_ = params;
    }

    // Pipeline kind (set by the factory method that created it).
    bool isGBufferPipeline = false;
    bool isLightingPipeline = false;
    bool isPostProcessPipeline = false;
    bool isComputePipeline_ = false;

    bool isComputePipeline() const override { return isComputePipeline_; }

    Mat4 viewProjection() const { return viewProjection_; }
    Material material() const { return material_; }
    SceneLights lighting() const { return lights_; }

    // Post-process effect + parameters (set via setPostProcessParams).
    PostProcessParams postProcessParams() const { return postProcessParams_; }

private:
    Mat4 viewProjection_;
    Material material_;
    SceneLights lights_;
    PostProcessParams postProcessParams_;
};

// A null command list: records draw commands and resource bindings.
class NullCommandList final : public RHICommandList {
public:
    // Recorded state for test assertions.
    RHIRenderTarget* boundTarget = nullptr;
    RHIPipeline* boundPipeline = nullptr;
    RHIBuffer* boundVertexBuffer = nullptr;
    RHIBuffer* boundIndexBuffer = nullptr;
    RHITexture* boundTexture = nullptr;
    RHISampler* boundSampler = nullptr;

    // Per-slot texture bindings (post-process passes bind input texture
    // at slot 0, depth at slot 1, history at slot 2). Slot 0 mirrors
    // boundTexture for backward compatibility.
    RHITexture* boundTextures[4] = {nullptr, nullptr, nullptr, nullptr};

    // Per-slot compute buffer bindings (storage buffers for compute).
    RHIBuffer* computeBuffers[4] = {nullptr, nullptr, nullptr, nullptr};
    // Per-slot compute texture bindings (read-only storage textures).
    RHITexture* computeTextures[4] = {nullptr, nullptr, nullptr, nullptr};

    bool began = false;
    bool ended = false;
    Vec4 clearColor{0, 0, 0, 1};

    // Draw call records.
    struct DrawRecord {
        bool indexed;
        std::uint32_t count;
        std::uint32_t instanceCount;
        std::uint32_t firstIndex;
        std::int32_t baseVertex;
        RHIRenderTarget* target = nullptr;  // target active at draw time
    };
    std::vector<DrawRecord> draws;

    // Compute dispatch records.
    struct DispatchRecord {
        std::uint32_t groupsX;
        std::uint32_t groupsY;
        std::uint32_t groupsZ;
        RHIPipeline* pipeline = nullptr;  // compute pipeline at dispatch
    };
    std::vector<DispatchRecord> dispatches;

    void begin() override { began = true; }
    void end() override { ended = true; }
    void setClearColor(const Vec4& color) override { clearColor = color; }
    void setViewport(float, float, float, float) override {}
    void setScissor(int, int, int, int) override {}
    void setRenderTarget(RHIRenderTarget* target) override {
        boundTarget = target;
    }
    void setPipeline(RHIPipeline* pipeline) override {
        boundPipeline = pipeline;
    }
    void setVertexBuffer(RHIBuffer* buffer, std::uint32_t = 0) override {
        boundVertexBuffer = buffer;
    }
    void setIndexBuffer(RHIBuffer* buffer, std::uint32_t = 0) override {
        boundIndexBuffer = buffer;
    }
    void setTexture(RHITexture* texture, std::uint32_t slot = 0) override {
        boundTexture = texture;
        if (slot < 4)
            boundTextures[slot] = texture;
    }
    void setSampler(RHISampler* sampler, std::uint32_t = 0) override {
        boundSampler = sampler;
    }
    void setComputeBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override {
        if (slot < 4)
            computeBuffers[slot] = buffer;
    }
    void setComputeTexture(RHITexture* texture,
                           std::uint32_t slot = 0) override {
        if (slot < 4)
            computeTextures[slot] = texture;
    }
    void draw(std::uint32_t vertexCount,
              std::uint32_t instanceCount = 1) override {
        // Simulate the G-buffer geometry pass: fill the bound target's
        // attachments with the pipeline's material values.
        simulateGBufferWrite();
        // Simulate a post-process pass: apply the bound pipeline's
        // effect to the bound input texture, writing into the target.
        simulatePostProcess();
        draws.push_back({false, vertexCount, instanceCount, 0, 0, boundTarget});
    }
    void drawIndexed(std::uint32_t indexCount,
                     std::uint32_t instanceCount = 1,
                     std::uint32_t firstIndex = 0,
                     std::int32_t baseVertex = 0) override {
        simulateGBufferWrite();
        simulatePostProcess();
        draws.push_back({true, indexCount, instanceCount, firstIndex,
                         baseVertex, boundTarget});
    }
    void dispatch(std::uint32_t groupsX, std::uint32_t groupsY = 1,
                  std::uint32_t groupsZ = 1) override {
        // Record the dispatch. The Null backend does not execute real
        // compute kernels; tests assert on the recorded dispatch and
        // the bound compute resources.
        dispatches.push_back({groupsX, groupsY, groupsZ, boundPipeline});
    }

private:
    // Fills the bound render target's G-buffer attachments with
    // deterministic values from the bound pipeline's material, mimicking
    // what the geometry pass shader would write per pixel.
    void simulateGBufferWrite();

    // Applies the bound post-process pipeline's effect to the input
    // texture (slot 0) and writes the result into the bound target's
    // color attachment 0. Mirrors what the fullscreen-quad post-process
    // shader would compute per pixel.
    void simulatePostProcess();
};

// A null RHIDevice: creates all null resources.
class NullBackend final : public RHIDevice {
public:
    NullBackend();

    std::unique_ptr<RHIBuffer> createBuffer(std::size_t size) override;
    std::unique_ptr<RShader> createShader() override;
    std::unique_ptr<RHIPipeline> createPipeline() override;
    std::unique_ptr<RHIPipeline> createMeshPipeline(
        const VertexFormat& format) override;
    std::unique_ptr<RHIRenderTarget> createRenderTarget(
        int width, int height, const GBufferLayout& layout) override;
    std::unique_ptr<RHIPipeline> createGBufferPipeline(
        const VertexFormat& format) override;
    std::unique_ptr<RHIPipeline> createLightingPipeline() override;
    std::unique_ptr<RHIPipeline> createPostProcessPipeline() override;
    std::unique_ptr<RHIPipeline> createComputePipeline() override;
    std::unique_ptr<RHIRenderTarget> createColorRenderTarget(
        int width, int height, RHITextureFormat colorFormat,
        bool withDepth) override;
    std::unique_ptr<RHICommandList> createCommandList() override;
    std::unique_ptr<RHITexture> createTexture(int width, int height,
                                              RHITextureFormat format) override;
    std::unique_ptr<RHISampler> createSampler() override;

    // Access to created resources (for test assertions).
    std::vector<std::unique_ptr<RHIBuffer>>& buffers() { return buffers_; }
    std::vector<std::unique_ptr<RHITexture>>& textures() { return textures_; }
    std::vector<std::unique_ptr<RHISampler>>& samplers() { return samplers_; }
    std::vector<std::unique_ptr<RHIPipeline>>& pipelines() { return pipelines_; }
    std::vector<std::unique_ptr<RHICommandList>>& commandLists() {
        return commandLists_;
    }
    std::vector<std::unique_ptr<RHIRenderTarget>>& renderTargets() {
        return renderTargets_;
    }

private:
    std::vector<std::unique_ptr<RHIBuffer>> buffers_;
    std::vector<std::unique_ptr<RHITexture>> textures_;
    std::vector<std::unique_ptr<RHISampler>> samplers_;
    std::vector<std::unique_ptr<RHIPipeline>> pipelines_;
    std::vector<std::unique_ptr<RHICommandList>> commandLists_;
    std::vector<std::unique_ptr<RHIRenderTarget>> renderTargets_;
};

} // namespace nullrhi

} // namespace fm
