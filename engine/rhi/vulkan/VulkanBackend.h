// ============================================================================
// FM Engine — Vulkan RHI Backend (Step 26d)
// ----------------------------------------------------------------------------
// Implements the RHI abstract interface on top of the Vulkan graphics API.
// This backend targets PC platforms (Windows, Linux, Android).
//
// Vulkan is a low-level API, so this backend manages:
//   - VkInstance / VkPhysicalDevice / VkDevice creation
//   - VkBuffer, VkImage, VkSampler, VkPipeline, VkCommandBuffer resources
//   - Queue submission and synchronization
//
// The implementation mirrors the WebGPU backend structure. The .cpp
// requires the Vulkan SDK headers (vulkan/vulkan.h) to compile — it
// is not built in environments without Vulkan available.
//
// Vertex layout (matching the default mesh vertex format):
//   position: vec3 at offset 0, location 0
//   normal:   vec3 at offset 12, location 1
//   uv:       vec2 at offset 24, location 2
//   stride:   32 bytes
//
// ============================================================================
#pragma once

#include "../RHI.h"

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// Vulkan backend for the Render Hardware Interface.
//
// Implements the abstract RHI on top of the Vulkan API. The engine
// keeps rendering through RHI; this backend is the PC/desktop
// implementation.
//
// Device creation requires a VkInstance and a logical VkDevice.
// Use VulkanBackend::createAsync() for GPU-aware device selection,
// or construct directly with pre-created Vulkan handles.

namespace vkrhi {

// Built-in default GLSL shader source (SPIR-V compiled at pipeline
// creation time). Mirrors the WebGPU default shader: position +
// normal + UV vertex inputs, ambient/directional/point lighting,
// shadow map test, diffuse texture sampling.
inline const char* defaultShaderSource() {
    return R"GLSL(
#version 450

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

layout(std140, binding = 0) uniform Globals {
    mat4 vp;
    mat4 shadowMat;
    vec4 baseColor;
    vec4 ambient;
    vec4 dirDir;
    vec4 dirColor;
    vec4 pointPos;
    vec4 pointColor;
    vec4 pointParams;
};

layout(binding = 1) uniform sampler2D shadowTex;
layout(binding = 2) uniform sampler2D diffuseTex;

layout(location = 0) out vec4 outColor;

void main() {
    gl_Position = vp * vec4(aPosition, 1.0);
    vec3 normal = normalize(aNormal);

    vec3 dir = normalize(-dirDir.xyz);
    float ndl = max(dot(normal, dir), 0.0);
    vec3 lighting = ambient.rgb + dirColor.rgb * ndl;

    vec3 toPoint = aPosition - pointPos.xyz;
    float dist = length(toPoint);
    float range = pointParams.x;
    if (range > 0.0 && dist < range) {
        float factor = clamp(1.0 - pow(dist / range, pointParams.y + 1.0), 0.0, 1.0);
        vec3 pldir = normalize(-toPoint);
        lighting = lighting + pointColor.rgb * max(dot(normal, pldir), 0.0) * factor;
    }

    vec4 shadowPos = shadowMat * vec4(aPosition, 1.0);
    vec3 shadowCoord = shadowPos.xyz / shadowPos.w * 0.5 + 0.5;
    float shadowDepth = texture(shadowTex, shadowCoord.xy).r;
    float shadow = shadowPos.z / shadowPos.w <= shadowDepth + 0.001 ? 1.0 : 0.25;

    vec3 texColor = texture(diffuseTex, aUV).rgb;
    outColor = baseColor * vec4(texColor, 1.0) * vec4(lighting, 1.0) * shadow;
}
)GLSL";
}

} // namespace vkrhi

class VulkanBuffer;
class VulkanShader;
class VulkanPipeline;
class VulkanCommandList;
class VulkanTexture;
class VulkanSampler;

// Concrete RHIDevice backed by a Vulkan logical device.
class VulkanBackend final : public RHIDevice {
public:
    // Wraps an already-acquired Vulkan device. Ownership of the
    // instance/physical device/device handles transfers to the backend.
    VulkanBackend(VkInstance instance, VkPhysicalDevice physicalDevice,
                  VkDevice device, VkQueue graphicsQueue,
                  std::uint32_t queueFamilyIndex,
                  std::uint32_t targetWidth = 1,
                  std::uint32_t targetHeight = 1);
    ~VulkanBackend() override;

    VulkanBackend(const VulkanBackend&) = delete;
    VulkanBackend& operator=(const VulkanBackend&) = delete;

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
    std::unique_ptr<RHIPipeline> createComputePipeline() override;
    std::unique_ptr<RHIRenderTarget> createColorRenderTarget(
        int width, int height, RHITextureFormat colorFormat,
        bool withDepth) override;
    std::unique_ptr<RHICommandList> createCommandList() override;
    std::unique_ptr<RHITexture> createTexture(int width, int height,
                                              RHITextureFormat format) override;
    std::unique_ptr<RHISampler> createSampler() override;

    // Access to the underlying Vulkan handles.
    VkInstance instance() const { return instance_; }
    VkPhysicalDevice physicalDevice() const { return physicalDevice_; }
    VkDevice device() const { return device_; }
    VkQueue queue() const { return queue_; }
    std::uint32_t queueFamilyIndex() const { return queueFamilyIndex_; }

    // Async factory: creates the Vulkan instance, selects a GPU,
    // and creates a logical device. Calls onReady with the backend
    // or onError with a message.
    static void createAsync(
        std::function<void(std::unique_ptr<VulkanBackend>)> onReady,
        std::function<void(std::string)> onError);

private:
    VkInstance instance_;
    VkPhysicalDevice physicalDevice_;
    VkDevice device_;
    VkQueue queue_;
    std::uint32_t queueFamilyIndex_;
    std::uint32_t targetWidth_;
    std::uint32_t targetHeight_;
};

// Vulkan-backed GPU buffer.
class VulkanBuffer final : public RHIBuffer {
public:
    VulkanBuffer(VkDevice device, VkBuffer buffer, VkDeviceMemory memory,
                 std::size_t size);
    ~VulkanBuffer() override;

    std::size_t size() const override { return size_; }
    void* map() override;
    void unmap() override;
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    VkBuffer vkHandle() const { return buffer_; }

private:
    VkDevice device_;
    VkBuffer buffer_;
    VkDeviceMemory memory_;
    std::size_t size_;
    void* mapped_ = nullptr;
};

// Vulkan-backed GPU texture.
class VulkanTexture final : public RHITexture {
public:
    VulkanTexture(VkDevice device, VkImage image, VkImageView imageView,
                  VkDeviceMemory memory, int width, int height,
                  RHITextureFormat format);
    ~VulkanTexture() override;

    bool isValid() const override { return image_ != VK_NULL_HANDLE; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    RHITextureFormat format() const override { return format_; }
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    VkImage vkHandle() const { return image_; }
    VkImageView vkView() const { return imageView_; }

private:
    VkDevice device_;
    VkImage image_;
    VkImageView imageView_;
    VkDeviceMemory memory_;
    int width_;
    int height_;
    RHITextureFormat format_;
};

// Vulkan-backed render target: a set of attachment textures (G-buffer
// color attachments + depth). Owns its attachments. The actual
// VkFramebuffer/VkRenderPass wiring happens in the full implementation.
class VulkanRenderTarget final : public RHIRenderTarget {
public:
    VulkanRenderTarget(int width, int height,
                       std::vector<std::unique_ptr<VulkanTexture>> colorAttachments,
                       std::unique_ptr<VulkanTexture> depthAttachment);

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

private:
    int width_;
    int height_;
    std::vector<std::unique_ptr<VulkanTexture>> color_;
    std::unique_ptr<VulkanTexture> depth_;
};

// Vulkan-backed sampler.
class VulkanSampler final : public RHISampler {
public:
    VulkanSampler(VkDevice device, VkSampler sampler);
    ~VulkanSampler() override;

    bool isValid() const override { return sampler_ != VK_NULL_HANDLE; }

    VkSampler vkHandle() const { return sampler_; }

private:
    VkDevice device_;
    VkSampler sampler_;
};

// Vulkan-backed shader (SPIR-V module).
class VulkanShader final : public RShader {
public:
    VulkanShader(VkDevice device, VkShaderModule module);
    ~VulkanShader() override;

    bool isValid() const override { return module_ != VK_NULL_HANDLE; }

    VkShaderModule vkHandle() const { return module_; }

private:
    VkDevice device_;
    VkShaderModule module_;
};

// Vulkan-backed render pipeline.
class VulkanPipeline final : public RHIPipeline {
public:
    VulkanPipeline(VkDevice device, VkRenderPipeline pipeline,
                   VkPipelineLayout layout, VkDescriptorSet descriptorSet);
    ~VulkanPipeline() override;

    bool isValid() const override { return pipeline_ != VK_NULL_HANDLE; }
    void setViewProjection(const Mat4& viewProjection) override;
    void setMaterial(const Material& material) override;
    void setLighting(const SceneLights& lights) override;
    void setPostProcessParams(const PostProcessParams& params) override;

    // Pipeline kind (set by the factory method that created it).
    bool isGBufferPipeline = false;
    bool isLightingPipeline = false;
    bool isPostProcessPipeline = false;

    VkRenderPipeline vkHandle() const { return pipeline_; }
    VkPipelineLayout vkLayout() const { return layout_; }
    VkDescriptorSet vkDescriptorSet() const { return descriptorSet_; }

private:
    VkDevice device_;
    VkRenderPipeline pipeline_;
    VkPipelineLayout layout_;
    VkDescriptorSet descriptorSet_;

    Mat4 viewProjection_;
    Material material_;
    SceneLights lights_;
    PostProcessParams postProcessParams_;
};

// Vulkan-backed command list (wraps a VkCommandBuffer).
class VulkanCommandList final : public RHICommandList {
public:
    VulkanCommandList(VkDevice device, VkCommandBuffer commandBuffer,
                      VkFramebuffer framebuffer, VkRenderPass renderPass,
                      VkExtent2D extent);
    ~VulkanCommandList() override;

    void begin() override;
    void end() override;
    void setClearColor(const Vec4& color) override;
    void setViewport(float x, float y, float width, float height) override;
    void setScissor(int x, int y, int width, int height) override;
    void setRenderTarget(RHIRenderTarget* target) override;
    void setPipeline(RHIPipeline* pipeline) override;
    void setVertexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override;
    void setIndexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override;
    void setTexture(RHITexture* texture, std::uint32_t slot = 0) override;
    void setSampler(RHISampler* sampler, std::uint32_t slot = 0) override;
    void setComputeBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override;
    void setComputeTexture(RHITexture* texture, std::uint32_t slot = 0) override;
    void draw(std::uint32_t vertexCount,
              std::uint32_t instanceCount = 1) override;
    void drawIndexed(std::uint32_t indexCount,
                     std::uint32_t instanceCount = 1,
                     std::uint32_t firstIndex = 0,
                     std::int32_t baseVertex = 0) override;
    void dispatch(std::uint32_t groupsX, std::uint32_t groupsY = 1, std::uint32_t groupsZ = 1) override;

private:
    VkDevice device_;
    VkCommandBuffer commandBuffer_;
    VkFramebuffer framebuffer_;
    VkRenderPass renderPass_;
    VkExtent2D extent_;

    Vec4 clearColor_{0.0f, 0.0f, 0.0f, 1.0f};
    RHIRenderTarget* boundTarget_ = nullptr;
    RHIPipeline* boundPipeline_ = nullptr;
    RHIBuffer* boundVertexBuffer_ = nullptr;
    RHIBuffer* boundIndexBuffer_ = nullptr;
    RHITexture* boundTexture_ = nullptr;
    RHISampler* boundSampler_ = nullptr;
};

} // namespace fm
