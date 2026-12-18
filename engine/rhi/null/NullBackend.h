// ============================================================================
// FM Engine — Null / Headless RHI Backend (Step 26d)
// ----------------------------------------------------------------------------
// A fully functional RHIDevice implementation that performs no actual GPU
// work. Every resource is a lightweight in-memory object. Used for:
//   - Headless rendering (no GPU available)
//   - Contract testing (verifying the RHI interface without a GPU)
//   - Offscreen / server rendering pipelines
//   - Backend switching system fallback
//
// This backend validates the full RHI contract path: buffers, textures,
// samplers, pipelines, command lists, and draw calls — all tracked in
// memory so tests can assert on what was created and what commands
// were recorded.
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

    Mat4 viewProjection() const { return viewProjection_; }
    Material material() const { return material_; }
    SceneLights lighting() const { return lights_; }

private:
    Mat4 viewProjection_;
    Material material_;
    SceneLights lights_;
};

// A null command list: records draw commands and resource bindings.
class NullCommandList final : public RHICommandList {
public:
    // Recorded state for test assertions.
    RHIPipeline* boundPipeline = nullptr;
    RHIBuffer* boundVertexBuffer = nullptr;
    RHIBuffer* boundIndexBuffer = nullptr;
    RHITexture* boundTexture = nullptr;
    RHISampler* boundSampler = nullptr;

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
    };
    std::vector<DrawRecord> draws;

    void begin() override { began = true; }
    void end() override { ended = true; }
    void setClearColor(const Vec4& color) override { clearColor = color; }
    void setViewport(float, float, float, float) override {}
    void setScissor(int, int, int, int) override {}
    void setPipeline(RHIPipeline* pipeline) override {
        boundPipeline = pipeline;
    }
    void setVertexBuffer(RHIBuffer* buffer, std::uint32_t = 0) override {
        boundVertexBuffer = buffer;
    }
    void setIndexBuffer(RHIBuffer* buffer, std::uint32_t = 0) override {
        boundIndexBuffer = buffer;
    }
    void setTexture(RHITexture* texture, std::uint32_t = 0) override {
        boundTexture = texture;
    }
    void setSampler(RHISampler* sampler, std::uint32_t = 0) override {
        boundSampler = sampler;
    }
    void draw(std::uint32_t vertexCount,
              std::uint32_t instanceCount = 1) override {
        draws.push_back({false, vertexCount, instanceCount, 0, 0});
    }
    void drawIndexed(std::uint32_t indexCount,
                     std::uint32_t instanceCount = 1,
                     std::uint32_t firstIndex = 0,
                     std::int32_t baseVertex = 0) override {
        draws.push_back({true, indexCount, instanceCount, firstIndex,
                         baseVertex});
    }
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

private:
    std::vector<std::unique_ptr<RHIBuffer>> buffers_;
    std::vector<std::unique_ptr<RHITexture>> textures_;
    std::vector<std::unique_ptr<RHISampler>> samplers_;
    std::vector<std::unique_ptr<RHIPipeline>> pipelines_;
    std::vector<std::unique_ptr<RHICommandList>> commandLists_;
};

} // namespace nullrhi

} // namespace fm
