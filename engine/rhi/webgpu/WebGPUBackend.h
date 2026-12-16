#pragma once
#include "../RHI.h"

#include <webgpu.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>

namespace fm {

// WebGPU backend for the Render Hardware Interface.
//
// Implements the abstract RHI on top of the WebGPU C API. The engine
// keeps rendering through RHI; this backend is one concrete
// implementation (the one used for the Web/cross-platform workflow).
//
// Device creation is async in WebGPU, so use WebGPUBackend::createAsync()
// which chains instance -> adapter -> device and hands back a ready
// backend. Once created, the backend creates buffers, shaders,
// pipelines and command lists synchronously.

namespace webgpu {

// Built-in default WGSL shader (a simple unlit triangle transformed by
// a view-projection matrix). Used by the RHI's parameterless
// createShader()/createPipeline(). Binding 0 is a uniform mat4x4.
inline const char* defaultShaderSource() {
    return
        "struct VertexOut {\n"
        "    @builtin(position) position: vec4f,\n"
        "    @location(0) color: vec4f,\n"
        "};\n"
        "@group(0) @binding(0) var<uniform> vp: mat4x4<f32>;\n"
        "@vertex\n"
        "fn vs_main(@location(0) position: vec3f) -> VertexOut {\n"
        "    var out: VertexOut;\n"
        "    out.position = vp * vec4f(position, 1.0);\n"
        "    out.color = vec4f(1.0, 0.5, 0.0, 1.0);\n"
        "    return out;\n"
        "}\n"
        "@fragment\n"
        "fn fs_main(in: VertexOut) -> @location(0) vec4f {\n"
        "    return in.color;\n"
        "}\n";
}

} // namespace webgpu

class WebGPUBuffer;
class WebGPUShader;
class WebGPUPipeline;
class WebGPUCommandList;

// Concrete RHIDevice backed by a WebGPU device.
class WebGPUBackend final : public RHIDevice {
public:
    // Wraps an already-acquired WebGPU device. Ownership of the
    // instance/adapter/device handles transfers to the backend.
    WebGPUBackend(WGPUInstance instance, WGPUAdapter adapter, WGPUDevice device,
                  std::uint32_t targetWidth = 1, std::uint32_t targetHeight = 1);
    ~WebGPUBackend() override;

    WebGPUBackend(const WebGPUBackend&) = delete;
    WebGPUBackend& operator=(const WebGPUBackend&) = delete;

    // RHIDevice
    std::unique_ptr<RHIBuffer> createBuffer(std::size_t size) override;
    std::unique_ptr<RShader> createShader() override;
    std::unique_ptr<RHIPipeline> createPipeline() override;
    std::unique_ptr<RHICommandList> createCommandList() override;

    // Access to the underlying WebGPU handles (for surface creation,
    // queue submission, etc. in later steps).
    WGPUDevice device() const { return device_; }
    WGPUInstance instance() const { return instance_; }

    // Async factory: creates the WebGPU instance, requests an adapter
    // and device, then invokes onReady with the backend (or onError
    // with a message). Exactly one of the two is called.
    static void createAsync(
        std::function<void(std::unique_ptr<WebGPUBackend>)> onReady,
        std::function<void(std::string)> onError);

private:
    void createRenderTarget(std::uint32_t width, std::uint32_t height);

    WGPUInstance instance_;
    WGPUAdapter adapter_;
    WGPUDevice device_;

    WGPUTexture renderTargetTexture_ = nullptr;
    WGPUTextureView renderTargetView_ = nullptr;
};

// GPU buffer backed by a WGPUBuffer.
class WebGPUBuffer final : public RHIBuffer {
public:
    WebGPUBuffer(WGPUDevice device, WGPUBuffer buffer, std::size_t size)
        : device_(device), buffer_(buffer), size_(size) {}
    ~WebGPUBuffer() override;

    std::size_t size() const override { return size_; }
    void* map() override;
    void unmap() override;

    WGPUBuffer wgpuHandle() const { return buffer_; }

private:
    WGPUDevice device_;
    WGPUBuffer buffer_;
    std::size_t size_;
};

// Shader backed by a WGPUShaderModule compiled from WGSL.
class WebGPUShader final : public RShader {
public:
    WebGPUShader(WGPUDevice device, WGPUShaderModule module)
        : device_(device), module_(module) {}
    ~WebGPUShader() override;

    bool isValid() const override { return module_ != nullptr; }

    WGPUShaderModule wgpuHandle() const { return module_; }

private:
    WGPUDevice device_;
    WGPUShaderModule module_;
};

// Render pipeline backed by a WGPURenderPipeline. Owns a uniform
// buffer holding the view-projection matrix (binding 0).
class WebGPUPipeline final : public RHIPipeline {
public:
    WebGPUPipeline(WGPUDevice device, WGPURenderPipeline pipeline,
                   WGPUBuffer uniformBuffer, WGPUBindGroup bindGroup);
    ~WebGPUPipeline() override;

    bool isValid() const override { return pipeline_ != nullptr; }
    void setViewProjection(const Mat4& viewProjection) override;

    WGPURenderPipeline wgpuHandle() const { return pipeline_; }
    WGPUBindGroup bindGroup() const { return bindGroup_; }

private:
    WGPUDevice device_;
    WGPURenderPipeline pipeline_;
    WGPUBuffer uniformBuffer_;
    WGPUBindGroup bindGroup_;
};

// Command list backed by a WGPUCommandEncoder + an active render pass
// against the backend's offscreen render target.
class WebGPUCommandList final : public RHICommandList {
public:
    WebGPUCommandList(WGPUDevice device, WGPUCommandEncoder encoder,
                      WGPUTextureView renderTarget);
    ~WebGPUCommandList() override;

    void begin() override;
    void end() override;
    void setClearColor(const Vec4& color) override;
    void setPipeline(RHIPipeline* pipeline) override;
    void setVertexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override;
    void draw(std::uint32_t vertexCount, std::uint32_t instanceCount = 1) override;

private:
    WGPUDevice device_;
    WGPUCommandEncoder encoder_;
    WGPUTextureView renderTarget_;
    WGPURenderPassEncoder pass_ = nullptr;
    Vec4 clearColor_{0.0f, 0.0f, 0.0f, 1.0f};
};

} // namespace fm
