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

// Built-in default WGSL shader: a lit mesh with position, normal, and
// UV attributes. Computes ambient + directional + point
// lighting modulated by the material base color, and applies a basic
// shadow-map test. Binding 0 is a uniform Globals block, binding 1 is
// the shadow-map depth texture, binding 2 is a sampler.
inline const char* defaultShaderSource() {
    return
        "struct Globals {\n"
        "    vp: mat4x4<f32>,\n"
        "    shadowMat: mat4x4<f32>,\n"
        "    baseColor: vec4<f32>,\n"
        "    ambient: vec4<f32>,\n"
        "    dirDir: vec4<f32>,\n"
        "    dirColor: vec4<f32>,\n"
        "    pointPos: vec4<f32>,\n"
        "    pointColor: vec4<f32>,\n"
        "    pointParams: vec4<f32>,\n"
        "};\n"
        "struct VertexOut {\n"
        "    @builtin(position) position: vec4f,\n"
        "    @location(0) color: vec4f,\n"
        "    @location(1) worldPos: vec3f,\n"
        "    @location(2) shadowPos: vec4f,\n"
        "    @location(3) uv: vec2f,\n"
        "};\n"
        "@group(0) @binding(0) var<uniform> g: Globals;\n"
        "@group(0) @binding(1) var shadowTex: texture_2d<f32>;\n"
        "@group(0) @binding(2) var samp: sampler;\n"
        "@group(0) @binding(3) var diffuseTex: texture_2d<f32>;\n"
        "@vertex\n"
        "fn vs_main(@location(0) position: vec3f,\n"
        "           @location(1) normal: vec3f,\n"
        "           @location(2) uv: vec2f) -> VertexOut {\n"
        "    var out: VertexOut;\n"
        "    out.position = g.vp * vec4f(position, 1.0);\n"
        "    out.worldPos = position;\n"
        "    out.shadowPos = g.shadowMat * vec4f(position, 1.0);\n"
        "    out.color = g.baseColor;\n"
        "    out.uv = uv;\n"
        "    return out;\n"
        "}\n"
        "@fragment\n"
        "fn fs_main(in: VertexOut) -> @location(0) vec4f {\n"
        "    var normal = normalize(vec3f(0.0, 0.0, 1.0));\n"
        "    // Directional light.\n"
        "    var dir = normalize(-g.dirDir.xyz);\n"
        "    var ndl = max(dot(normal, dir), 0.0);\n"
        "    var lighting = g.ambient + g.dirColor * ndl;\n"
        "    // Point light with distance falloff.\n"
        "    var toPoint = in.worldPos - g.pointPos.xyz;\n"
        "    var dist = length(toPoint);\n"
        "    var range = g.pointParams.x;\n"
        "    if (range > 0.0 && dist < range) {\n"
        "        var factor = clamp(1.0 - pow(dist / range, g.pointParams.y + 1.0), 0.0, 1.0);\n"
        "        var pldir = normalize(-toPoint);\n"
        "        lighting = lighting + g.pointColor * max(dot(normal, pldir), 0.0) * factor;\n"
        "    }\n"
        "    // Shadow test against the shadow map.\n"
        "    var shadowCoord = in.shadowPos.xy / in.shadowPos.w * 0.5 + 0.5;\n"
        "    var shadowDepth = textureSample(shadowTex, samp, shadowCoord.xy).r;\n"
        "    var shadow = in.shadowPos.z / in.shadowPos.w <= shadowDepth + 0.001 ? 1.0 : 0.25;\n"
        "    // Diffuse texture modulation.\n"
        "    var texColor = textureSample(diffuseTex, samp, in.uv);\n"
        "    return in.color * texColor.rgb * lighting * shadow;\n"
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
    std::unique_ptr<RHIPipeline> createMeshPipeline(
        const VertexFormat& format) override;
    std::unique_ptr<RHICommandList> createCommandList() override;
    std::unique_ptr<RHITexture> createTexture(int width, int height,
                                              RHITextureFormat format) override;
    std::unique_ptr<RHISampler> createSampler() override;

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
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    WGPUBuffer wgpuHandle() const { return buffer_; }

private:
    WGPUDevice device_;
    WGPUBuffer buffer_;
    std::size_t size_;
};

// GPU texture backed by a WGPUTexture.
class WebGPUTexture final : public RHITexture {
public:
    WebGPUTexture(WGPUDevice device, WGPUTexture texture, int width,
                  int height, RHITextureFormat format)
        : device_(device), texture_(texture), width_(width), height_(height),
          format_(format) {}
    ~WebGPUTexture() override;

    bool isValid() const override { return texture_ != nullptr; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    RHITextureFormat format() const override { return format_; }
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    WGPUTexture wgpuHandle() const { return texture_; }

private:
    WGPUDevice device_;
    WGPUTexture texture_;
    int width_;
    int height_;
    RHITextureFormat format_;
};

// GPU sampler backed by a WGPUSampler.
class WebGPUSampler final : public RHISampler {
public:
    WebGPUSampler(WGPUDevice device, WGPUSampler sampler)
        : device_(device), sampler_(sampler) {}
    ~WebGPUSampler() override;

    bool isValid() const override { return sampler_ != nullptr; }

    WGPUSampler wgpuHandle() const { return sampler_; }

private:
    WGPUDevice device_;
    WGPUSampler sampler_;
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
// buffer (view-projection, material, lighting, shadow matrix), the
// shadow-map depth texture + view, and a sampler.
class WebGPUPipeline final : public RHIPipeline {
public:
    WebGPUPipeline(WGPUDevice device, WGPURenderPipeline pipeline,
                   WGPURenderPipeline shadowPipeline,
                   WGPUBuffer uniformBuffer, WGPUBindGroup bindGroup,
                   WGPUTexture shadowTexture, WGPUTextureView shadowView,
                   WGPUSampler sampler);
    ~WebGPUPipeline() override;

    bool isValid() const override { return pipeline_ != nullptr; }
    void setViewProjection(const Mat4& viewProjection) override;
    void setMaterial(const Material& material) override;
    void setLighting(const SceneLights& lights) override;

    // Sets the shadow matrix (light view-projection) used by the shader.
    void setShadowMatrix(const Mat4& shadowMatrix);

    // Renders the geometry's depth into the shadow map from the light's
    // perspective. Call before the main render pass.
    void renderShadowMap(RHIBuffer* geometry, std::uint32_t vertexCount);

    WGPURenderPipeline wgpuHandle() const { return pipeline_; }
    WGPUBindGroup bindGroup() const { return bindGroup_; }

private:
    void writeUniforms();

    WGPUDevice device_;
    WGPURenderPipeline pipeline_;
    WGPURenderPipeline shadowPipeline_ = nullptr;
    WGPUBuffer uniformBuffer_;
    WGPUBindGroup bindGroup_;
    WGPUTexture shadowTexture_;
    WGPUTextureView shadowView_;
    WGPUSampler sampler_;

    // Cached uniform values (written to the GPU in writeUniforms()).
    Mat4 viewProjection_;
    Material material_;
    SceneLights lights_;
    Mat4 shadowMatrix_;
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
    void setIndexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override;
    void setTexture(RHITexture* texture, std::uint32_t slot = 0) override;
    void setSampler(RHISampler* sampler, std::uint32_t slot = 0) override;
    void draw(std::uint32_t vertexCount, std::uint32_t instanceCount = 1) override;
    void drawIndexed(std::uint32_t indexCount,
                     std::uint32_t instanceCount = 1,
                     std::uint32_t firstIndex = 0,
                     std::int32_t baseVertex = 0) override;

private:
    WGPUDevice device_;
    WGPUCommandEncoder encoder_;
    WGPUTextureView renderTarget_;
    WGPURenderPassEncoder pass_ = nullptr;
    Vec4 clearColor_{0.0f, 0.0f, 0.0f, 1.0f};
};

} // namespace fm
