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
        "struct Globals {
"
        "    vp: mat4x4<f32>,
"
        "    shadowMat: mat4x4<f32>,
"
        "    baseColor: vec4<f32>,
"
        "    ambient: vec4<f32>,
"
        "    dirDir: vec4<f32>,
"
        "    dirColor: vec4<f32>,
"
        "    pointPos: vec4<f32>,
"
        "    pointColor: vec4<f32>,
"
        "    pointParams: vec4<f32>,
"
        "};
"
        "struct VertexOut {
"
        "    @builtin(position) position: vec4f,
"
        "    @location(0) color: vec4f,
"
        "    @location(1) worldPos: vec3f,
"
        "    @location(2) shadowPos: vec4f,
"
        "    @location(3) uv: vec2f,
"
        "};
"
        "@group(0) @binding(0) var<uniform> g: Globals;
"
        "@group(0) @binding(1) var shadowTex: texture_2d<f32>;
"
        "@group(0) @binding(2) var samp: sampler;
"
        "@group(0) @binding(3) var diffuseTex: texture_2d<f32>;
"
        "@vertex
"
        "fn vs_main(@location(0) position: vec3f,
"
        "           @location(1) normal: vec3f,
"
        "           @location(2) uv: vec2f) -> VertexOut {
"
        "    var out: VertexOut;
"
        "    out.position = g.vp * vec4f(position, 1.0);
"
        "    out.worldPos = position;
"
        "    out.shadowPos = g.shadowMat * vec4f(position, 1.0);
"
        "    out.color = g.baseColor;
"
        "    out.uv = uv;
"
        "    return out;
"
        "}
"
        "@fragment
"
        "fn fs_main(in: VertexOut) -> @location(0) vec4f {
"
        "    var normal = normalize(vec3f(0.0, 0.0, 1.0));
"
        "    // Directional light.
"
        "    var dir = normalize(-g.dirDir.xyz);
"
        "    var ndl = max(dot(normal, dir), 0.0);
"
        "    var lighting = g.ambient + g.dirColor * ndl;
"
        "    // Point light with distance falloff.
"
        "    var toPoint = in.worldPos - g.pointPos.xyz;
"
        "    var dist = length(toPoint);
"
        "    var range = g.pointParams.x;
"
        "    if (range > 0.0 && dist < range) {
"
        "        var factor = clamp(1.0 - pow(dist / range, g.pointParams.y + 1.0), 0.0, 1.0);
"
        "        var pldir = normalize(-toPoint);
"
        "        lighting = lighting + g.pointColor * max(dot(normal, pldir), 0.0) * factor;
"
        "    }
"
        "    // Shadow test against the shadow map.
"
        "    var shadowCoord = in.shadowPos.xy / in.shadowPos.w * 0.5 + 0.5;
"
        "    var shadowDepth = textureSample(shadowTex, samp, shadowCoord.xy).r;
"
        "    var shadow = in.shadowPos.z / in.shadowPos.w <= shadowDepth + 0.001 ? 1.0 : 0.25;
"
        "    // Diffuse texture modulation.
"
        "    var texColor = textureSample(diffuseTex, samp, in.uv);
"
        "    return in.color * texColor.rgb * lighting * shadow;
"
        "}
";
}

// Built-in PBR WGSL shader (Step 18b): a single module hosting the
// entry points used by the deferred rendering path.
//   - vs_main:     vertex shader shared by all passes (position, normal,
//                  UV inputs; world position/normal/UV outputs).
//   - fs_forward:  forward PBR lighting (Cook-Torrance BRDF) with
//                  ambient + directional + point lights, shadow-map
//                  test and diffuse/normal textures. One color target.
//   - fs_gbuffer:  G-buffer geometry pass: writes albedo (target 0),
//                  encoded world normal (target 1) and packed material
//                  params (target 2) into the render target attachments.
//   - fs_lighting: deferred lighting pass over a fullscreen quad:
//                  samples the G-buffer attachments and evaluates the
//                  same Cook-Torrance BRDF, with Reinhard tone mapping
//                  and gamma correction on output.
//
// Uniform block (Globals) layout — 64 floats, 256 bytes:
//   [0..15]   vp (mat4x4, column-major)
//   [16..31]  shadowMat (mat4x4, column-major)
//   [32..35]  baseColor (vec4)
//   [36..39]  materialParams (vec4): metallic, roughness, normalScale, ao
//   [40..43]  ambient (vec4)
//   [44..47]  dirDir (vec4)
//   [48..51]  dirColor (vec4)
//   [52..55]  pointPos (vec4)
//   [56..59]  pointColor (vec4)
//   [60..63]  pointParams (vec4)
//
// Binding layouts:
//   forward:    0 = uniforms, 1 = shadowTex, 2 = samp,
//               3 = diffuseTex, 4 = normalTex
//   gbuffer:    0 = uniforms, 1 = samp, 2 = diffuseTex, 3 = normalTex
//   lighting:   0 = uniforms, 1 = albedoTex, 2 = normalTex,
//               3 = materialTex, 4 = samp
inline const char* pbrShaderSource() {
    return
        "struct Globals {
"
        "    vp: mat4x4<f32>,
"
        "    shadowMat: mat4x4<f32>,
"
        "    baseColor: vec4<f32>,
"
        "    materialParams: vec4<f32>,
"
        "    ambient: vec4<f32>,
"
        "    dirDir: vec4<f32>,
"
        "    dirColor: vec4<f32>,
"
        "    pointPos: vec4<f32>,
"
        "    pointColor: vec4<f32>,
"
        "    pointParams: vec4<f32>,
"
        "};
"
        "struct VertexOut {
"
        "    @builtin(position) position: vec4f,
"
        "    @location(0) color: vec4f,
"
        "    @location(1) worldPos: vec3f,
"
        "    @location(2) shadowPos: vec4f,
"
        "    @location(3) uv: vec2f,
"
        "    @location(4) normal: vec3f,
"
        "};
"
        "@group(0) @binding(0) var<uniform> g: Globals;
"
        "@group(0) @binding(1) var shadowTex: texture_2d<f32>;
"
        "@group(0) @binding(2) var samp: sampler;
"
        "@group(0) @binding(3) var diffuseTex: texture_2d<f32>;
"
        "@group(0) @binding(4) var normalTex: texture_2d<f32>;
"
        "@group(0) @binding(5) var albedoTex: texture_2d<f32>;
"
        "@group(0) @binding(6) var materialTex: texture_2d<f32>;
"
        "
"
        "fn schlick(f0: vec3f, vdoth: f32) -> vec3f {
"
        "    return f0 + (vec3f(1.0) - f0) * pow(clamp(1.0 - vdoth, 0.0, 1.0), 5.0);
"
        "}
"
        "fn distributionGGX(n: vec3f, h: vec3f, rough: f32) -> f32 {
"
        "    let a = rough * rough;
"
        "    let a2 = a * a;
"
        "    let ndh = max(dot(n, h), 0.0);
"
        "    let denom = (ndh * ndh) * (a2 - 1.0) + 1.0;
"
        "    return a2 / (3.14159265 * denom * denom);
"
        "}
"
        "fn geometrySmith(n: vec3f, v: vec3f, l: vec3f, rough: f32) -> f32 {
"
        "    let k = ((rough + 1.0) * (rough + 1.0)) / 8.0;
"
        "    let nv = max(dot(n, v), 0.0);
"
        "    let nl = max(dot(n, l), 0.0);
"
        "    return nl / (nv * (1.0 - k) + k + 0.0001);
"
        "}
"
        "fn pbrLight(albedo: vec3f, normal: vec3f, viewDir: vec3f,
"
        "            metallic: f32, roughness: f32,
"
        "            lightDir: vec3f, lightColor: vec3f) -> vec3f {
"
        "    let ndl = max(dot(normal, lightDir), 0.0);
"
        "    if (ndl <= 0.0) { return vec3f(0.0); }
"
        "    let h = normalize(viewDir + lightDir);
"
        "    let f0 = mix(vec3f(0.04), albedo, metallic);
"
        "    let spec = distributionGGX(normal, h, roughness)
"
        "        * geometrySmith(normal, viewDir, lightDir, roughness)
"
        "        * schlick(f0, max(dot(viewDir, h), 0.0));
"
        "    let kd = (vec3f(1.0) - f0) * (1.0 - metallic);
"
        "    return (kd * albedo / 3.14159265 + spec) * lightColor * ndl;
"
        "}
"
        "@vertex
"
        "fn vs_main(@location(0) position: vec3f,
"
        "           @location(1) normal: vec3f,
"
        "           @location(2) uv: vec2f) -> VertexOut {
"
        "    var out: VertexOut;
"
        "    out.position = g.vp * vec4f(position, 1.0);
"
        "    out.worldPos = position;
"
        "    out.shadowPos = g.shadowMat * vec4f(position, 1.0);
"
        "    out.color = g.baseColor;
"
        "    out.uv = uv;
"
        "    out.normal = normal;
"
        "    return out;
"
        "}
"
        "
"
        "// Fullscreen-quad vertex shader for the lighting pass.
"
        "@vertex
"
        "fn vs_quad(@location(0) pos: vec2f) -> @builtin(position) vec4f {
"
        "    return vec4f(pos, 0.0, 1.0);
"
        "}
"
        "
"
        "@fragment
"
        "fn fs_forward(in: VertexOut) -> @location(0) vec4f {
"
        "    var albedo = g.baseColor.rgb;
"
        "    var texColor = textureSample(diffuseTex, samp, in.uv).rgb;
"
        "    albedo *= texColor;
"
        "    var normal = normalize(in.normal);
"
        "    // Normal map blend (tangent-space normal in world Z).
"
        "    var nTex = textureSample(normalTex, samp, in.uv).rgb * 2.0 - 1.0;
"
        "    normal = normalize(normal + nTex * g.materialParams.z);
"
        "    var viewDir = normalize(-in.worldPos);
"
        "    var metallic = g.materialParams.x;
"
        "    var roughness = max(g.materialParams.y, 0.04);
"
        "    var lighting = g.ambient.rgb * albedo * g.materialParams.w;
"
        "    // Directional light.
"
        "    lighting += pbrLight(albedo, normal, viewDir, metallic, roughness,
"
        "                        normalize(-g.dirDir.xyz), g.dirColor.rgb);
"
        "    // Point light with distance falloff.
"
        "    var toPoint = in.worldPos - g.pointPos.xyz;
"
        "    var dist = length(toPoint);
"
        "    var range = g.pointParams.x;
"
        "    if (range > 0.0 && dist < range) {
"
        "        var factor = clamp(1.0 - pow(dist / range, g.pointParams.y + 1.0), 0.0, 1.0);
"
        "        lighting += pbrLight(albedo, normal, viewDir, metallic, roughness,
"
        "                            normalize(-toPoint), g.pointColor.rgb) * factor;
"
        "    }
"
        "    // Shadow test against the shadow map.
"
        "    var shadowCoord = in.shadowPos.xy / in.shadowPos.w * 0.5 + 0.5;
"
        "    var shadowDepth = textureSample(shadowTex, samp, shadowCoord.xy).r;
"
        "    var shadow = in.shadowPos.z / in.shadowPos.w <= shadowDepth + 0.001 ? 1.0 : 0.25;
"
        "    return vec4f(lighting * shadow, g.baseColor.a);
"
        "}
"
        "
"
        "@fragment
"
        "fn fs_gbuffer(in: VertexOut) -> @location(0) vec4f,
"
        "                   @location(1) vec4f,
"
        "                   @location(2) vec4f {
"
        "    var albedo = g.baseColor;
"
        "    var texColor = textureSample(diffuseTex, samp, in.uv);
"
        "    albedo.rgb *= texColor.rgb;
"
        "    var normal = normalize(in.normal);
"
        "    var nTex = textureSample(normalTex, samp, in.uv).rgb * 2.0 - 1.0;
"
        "    normal = normalize(normal + nTex * g.materialParams.z);
"
        "    // Encode the world normal to [0, 1] for RGBA8 storage.
"
        "    var normalOut = normal * 0.5 + 0.5;
"
        "    var materialOut = vec4f(g.materialParams.x, g.materialParams.y,
"
        "                           g.materialParams.z, g.materialParams.w);
"
        "    return albedo, vec4f(normalOut, 1.0), materialOut;
"
        "}
"
        "
"
        "@fragment
"
        "fn fs_lighting(@location(0) uv: vec2f) -> @location(0) vec4f {
"
        "    var albedo = textureSample(albedoTex, samp, uv).rgb;
"
        "    var normalEnc = textureSample(normalTex, samp, uv).rgb;
"
        "    var material = textureSample(materialTex, samp, uv);
"
        "    var normal = normalize(normalEnc * 2.0 - 1.0);
"
        "    var metallic = material.r;
"
        "    var roughness = max(material.g, 0.04);
"
        "    var ao = material.a;
"
        "    var viewDir = normalize(vec3f(0.0, 0.0, 1.0));
"
        "    var lighting = g.ambient.rgb * albedo * ao;
"
        "    lighting += pbrLight(albedo, normal, viewDir, metallic, roughness,
"
        "                        normalize(-g.dirDir.xyz), g.dirColor.rgb);
"
        "    var toPoint = vec3f(uv, 0.0) * 100.0 - g.pointPos.xyz;
"
        "    var dist = length(toPoint);
"
        "    var range = g.pointParams.x;
"
        "    if (range > 0.0 && dist < range) {
"
        "        var factor = clamp(1.0 - pow(dist / range, g.pointParams.y + 1.0), 0.0, 1.0);
"
        "        lighting += pbrLight(albedo, normal, viewDir, metallic, roughness,
"
        "                            normalize(-toPoint), g.pointColor.rgb) * factor;
"
        "    }
"
        "    // Reinhard tone mapping + gamma correction.
"
        "    var mapped = lighting / (lighting + vec3f(1.0));
"
        "    return vec4f(pow(mapped, vec3f(1.0 / 2.2)), 1.0);
"
        "}
";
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
    std::unique_ptr<RHIRenderTarget> createRenderTarget(
        int width, int height, const GBufferLayout& layout) override;
    std::unique_ptr<RHIPipeline> createGBufferPipeline(
        const VertexFormat& format) override;
    std::unique_ptr<RHIPipeline> createLightingPipeline() override;
    std::unique_ptr<RHIPipeline> createPostProcessPipeline() override;
    std::unique_ptr<RHIRenderTarget> createColorRenderTarget(
        int width, int height, RHITextureFormat colorFormat,
        bool withDepth) override;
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

// A render target backed by WebGPU textures: a set of color
// attachments (G-buffer: albedo, normal, material) plus a depth
// attachment. Attachment textures are created with both
// RenderAttachment and TextureBinding usage so the lighting pass can
// sample them.
class WebGPURenderTarget final : public RHIRenderTarget {
public:
    WebGPURenderTarget(WGPUDevice device, std::uint32_t width,
                       std::uint32_t height,
                       std::vector<std::unique_ptr<WebGPUTexture>> colorAttachments,
                       std::unique_ptr<WebGPUTexture> depthAttachment);
    ~WebGPURenderTarget() override;

    int width() const override { return static_cast<int>(width_); }
    int height() const override { return static_cast<int>(height_); }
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

    // WebGPU texture views for render-pass attachments and sampling.
    WGPUTextureView colorView(std::uint32_t index) const {
        if (index >= colorViews_.size())
            return nullptr;
        return colorViews_[index];
    }
    WGPUTextureView depthView() const { return depthView_; }

private:
    WGPUDevice device_;
    std::uint32_t width_;
    std::uint32_t height_;
    std::vector<std::unique_ptr<WebGPUTexture>> color_;
    std::unique_ptr<WebGPUTexture> depth_;
    std::vector<WGPUTextureView> colorViews_;
    WGPUTextureView depthView_ = nullptr;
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
// shader module it was built from, and (for forward pipelines) the
// shadow-map depth texture + view and a sampler.
class WebGPUPipeline final : public RHIPipeline {
public:
    WebGPUPipeline(WGPUDevice device, WGPUShaderModule shaderModule,
                   WGPURenderPipeline pipeline,
                   WGPURenderPipeline shadowPipeline,
                   WGPUBuffer uniformBuffer, WGPUBindGroup bindGroup,
                   WGPUTexture shadowTexture, WGPUTextureView shadowView,
                   WGPUSampler sampler);
    ~WebGPUPipeline() override;

    bool isValid() const override { return pipeline_ != nullptr; }
    void setViewProjection(const Mat4& viewProjection) override;
    void setMaterial(const Material& material) override;
    void setLighting(const SceneLights& lights) override;
    void setPostProcessParams(const PostProcessParams& params) override;

    // Sets the shadow matrix (light view-projection) used by the shader.
    void setShadowMatrix(const Mat4& shadowMatrix);

    // Renders the geometry's depth into the shadow map from the light's
    // perspective. Call before the main render pass.
    void renderShadowMap(RHIBuffer* geometry, std::uint32_t vertexCount);

    // Pipeline kind (set by the factory method that created it).
    bool isGBufferPipeline = false;
    bool isLightingPipeline = false;
    bool isPostProcessPipeline = false;

    WGPURenderPipeline wgpuHandle() const { return pipeline_; }
    WGPUBindGroup bindGroup() const { return bindGroup_; }

private:
    void writeUniforms();

    WGPUDevice device_;
    WGPUShaderModule shaderModule_;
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
    PostProcessParams postProcessParams_;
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
    void setRenderTarget(RHIRenderTarget* target) override;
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
    RHIRenderTarget* boundTarget_ = nullptr;
    WebGPURenderTarget* boundWebGPUTarget_ = nullptr;
    WGPURenderPassEncoder pass_ = nullptr;
    Vec4 clearColor_{0.0f, 0.0f, 0.0f, 1.0f};
};

} // namespace fm
