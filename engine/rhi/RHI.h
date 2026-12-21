#pragma once
#include "../core/Math.h"
#include "Material.h"
#include "Lighting.h"
#include "PostProcess.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// FM Engine Render Hardware Interface (RHI).
//
// The engine renders only through this abstract interface. Concrete
// backends (Vulkan, DX12, WebGPU, ...) implement it; engine code never
// depends on any specific graphics API.
//
// Backend switching: use BackendType + createBackend() to obtain a
// concrete RHIDevice. The engine selects a backend at startup and
// renders through the returned device; switching backends later only
// requires creating a new device.

namespace fm {

class RHIBuffer;
class RShader;
class RHIPipeline;
class RHICommandList;

// Identifies a concrete graphics backend implementation.
enum class BackendType {
    WebGPU,    // WebGPU C API — web / cross-platform
    Vulkan,    // Vulkan — PC (Windows, Linux, Android)
    OpenGL,    // OpenGL — PC (Windows, Linux, macOS)
    Null,      // Headless / no-GPU (testing, offscreen)
};

// Vertex attribute semantic: what a vertex attribute represents.
enum class VertexAttribute {
    Position,  // vec3 — world/local position
    Normal,    // vec3 — surface normal
    UV,        // vec2 — texture coordinate
};

// Describes a single vertex attribute within a vertex format.
struct VertexAttributeDesc {
    VertexAttribute semantic;
    std::uint32_t offset = 0;   // byte offset within the vertex stride
    std::uint32_t shaderLocation = 0;  // shader input location
};

// Describes the layout of a vertex buffer: stride + attributes.
struct VertexFormat {
    std::uint32_t stride = 0;  // bytes per vertex
    std::vector<VertexAttributeDesc> attributes;

    // Adds an attribute and updates the stride.
    void add(VertexAttribute semantic, std::uint32_t shaderLocation) {
        VertexAttributeDesc desc;
        desc.semantic = semantic;
        desc.shaderLocation = shaderLocation;
        desc.offset = stride;
        attributes.push_back(desc);
        // Stride grows by the component size of the semantic.
        switch (semantic) {
            case VertexAttribute::Position: stride += 12; break;  // vec3
            case VertexAttribute::Normal:    stride += 12; break;  // vec3
            case VertexAttribute::UV:        stride += 8;  break;  // vec2
        }
    }

    bool isValid() const {
        return stride > 0 && !attributes.empty();
    }
};

// Texture pixel format for RHI-side textures.
enum class RHITextureFormat {
    RGBA8,        // 32-bit RGBA, 4 bytes/pixel
    RGB8,         // 24-bit RGB, 3 bytes/pixel
    R8,           // 8-bit luminance, 1 byte/pixel
    Depth24Plus,  // 24-bit depth + 8-bit stencil
};

// A GPU-side texture: holds pixel data on the GPU.
class RHITexture {
public:
    virtual ~RHITexture() = default;

    virtual bool isValid() const = 0;

    // Texture dimensions in texels.
    virtual int width() const = 0;
    virtual int height() const = 0;

    // Texture pixel format.
    virtual RHITextureFormat format() const = 0;

    // Uploads CPU pixel data to the texture. Copies `size` bytes from
    // `data` into the texture's pixel region at the given byte offset.
    virtual void upload(const void* data, std::size_t size,
                        std::size_t offset = 0) = 0;
};

class RHISampler {
public:
    virtual ~RHISampler() = default;
    virtual bool isValid() const = 0;
};

// A render target: a set of attachments that draw calls render into.
// Used for the G-buffer (deferred rendering) and offscreen passes.
// The target owns its attachment textures; the caller binds it with
// RHICommandList::setRenderTarget().
class RHIRenderTarget {
public:
    virtual ~RHIRenderTarget() = default;

    // Render target dimensions in pixels.
    virtual int width() const = 0;
    virtual int height() const = 0;

    // Number of color attachments.
    virtual std::uint32_t colorAttachmentCount() const = 0;

    // Texture of the i-th color attachment (nullptr if absent).
    virtual RHITexture* colorAttachment(std::uint32_t index) const = 0;

    // Depth attachment texture (may be nullptr).
    virtual RHITexture* depthAttachment() const = 0;
};

// The rendering device: creates and owns GPU resources.
class RHIDevice {
public:
    virtual ~RHIDevice() = default;

    // Creates a GPU buffer with the given byte size.
    virtual std::unique_ptr<RHIBuffer> createBuffer(std::size_t size) = 0;

    // Creates a shader from compiled source/binary.
    virtual std::unique_ptr<RShader> createShader() = 0;

    // Creates a render pipeline (vertex format, shader stages, state).
    virtual std::unique_ptr<RHIPipeline> createPipeline() = 0;

    // Creates a mesh render pipeline with the given vertex format.
    // The pipeline's shader expects the attributes described by `format`.
    virtual std::unique_ptr<RHIPipeline> createMeshPipeline(
        const VertexFormat& format) = 0;

    // Creates a G-buffer render target with the given size and layout.
    // Attachment 0 is albedo, 1 is normal, 2 is material (see
    // GBufferLayout). The target owns its attachment textures.
    virtual std::unique_ptr<RHIRenderTarget> createRenderTarget(
        int width, int height, const GBufferLayout& layout) = 0;

    // Creates a deferred G-buffer geometry-pass pipeline: renders meshes
    // and writes albedo/normal/material into the bound render target's
    // attachments. Uses the same vertex format as createMeshPipeline.
    virtual std::unique_ptr<RHIPipeline> createGBufferPipeline(
        const VertexFormat& format) = 0;

    // Creates a deferred lighting-pass pipeline: renders a fullscreen
    // quad and computes PBR lighting from the bound render target's
    // G-buffer attachments into the active color target.
    virtual std::unique_ptr<RHIPipeline> createLightingPipeline() = 0;

    // Creates a post-processing pipeline: renders a fullscreen quad
    // applying one post-process effect (see PostProcess.h) to the
    // bound input texture, writing the result to the active color
    // target. Effect + parameters are set via
    // RHIPipeline::setPostProcessParams().
    virtual std::unique_ptr<RHIPipeline> createPostProcessPipeline() = 0;

    // Creates a simple render target with a single color attachment
    // (and optional depth attachment) for post-processing ping-pong
    // passes. The target owns its attachment textures.
    virtual std::unique_ptr<RHIRenderTarget> createColorRenderTarget(
        int width, int height, RHITextureFormat colorFormat,
        bool withDepth) = 0;

    // Creates a compute pipeline: a pipeline whose shader runs as a
    // GPU compute kernel, dispatched via RHICommandList::dispatch
    // rather than drawn. Compute pipelines bind storage buffers and
    // textures through setComputeBuffer / setComputeTexture.
    virtual std::unique_ptr<RHIPipeline> createComputePipeline() = 0;

    // Creates a command list for recording draw commands.
    virtual std::unique_ptr<RHICommandList> createCommandList() = 0;

    // Creates a GPU texture with the given dimensions and format.
    virtual std::unique_ptr<RHITexture> createTexture(int width, int height,
                                                      RHITextureFormat format) = 0;

    // Creates a GPU sampler with default (linear/clamp) settings.
    virtual std::unique_ptr<RHISampler> createSampler() = 0;
};

// A GPU-side buffer (vertices, indices, uniforms...).
class RHIBuffer {
public:
    virtual ~RHIBuffer() = default;

    virtual std::size_t size() const = 0;

    // Maps the buffer for CPU writes. Returns nullptr if mapping is
    // not supported for this buffer.
    virtual void* map() = 0;
    virtual void unmap() = 0;

    // Uploads CPU data to the buffer. Copies `size` bytes from `data`
    // into the buffer at the given byte offset. Used to fill vertex
    // and index buffers after creation.
    virtual void upload(const void* data, std::size_t size,
                        std::size_t offset = 0) = 0;
};

// A compiled shader program.
class RShader {
public:
    virtual ~RShader() = default;

    virtual bool isValid() const = 0;
};

// A render pipeline: vertex layout, shader stages and fixed-function state.
class RHIPipeline {
public:
    virtual ~RHIPipeline() = default;

    virtual bool isValid() const = 0;

    // True for compute pipelines (created via createComputePipeline),
    // false for graphics pipelines. Compute pipelines are dispatched
    // via RHICommandList::dispatch rather than drawn.
    virtual bool isComputePipeline() const { return false; }

    // Sets the view-projection matrix used by the pipeline's shader.
    virtual void setViewProjection(const Mat4& viewProjection) = 0;

    // Sets the material (base color) used by the pipeline's shader.
    virtual void setMaterial(const Material& material) = 0;

    // Sets the scene lighting used by the pipeline's shader.
    virtual void setLighting(const SceneLights& lights) = 0;

    // Sets the post-process effect + parameters used by a
    // post-processing pipeline (see PostProcess.h). Ignored by
    // non-post-process pipelines.
    virtual void setPostProcessParams(const PostProcessParams& params) = 0;
};

// Records rendering commands (draw calls and resource binding).
class RHITexture;
class RHISampler;

class RHICommandList {
public:
    virtual ~RHICommandList() = default;

    virtual void begin() = 0;
    virtual void end() = 0;

    // Sets the color used to clear the render target at begin().
    virtual void setClearColor(const Vec4& color) = 0;

    // Sets the viewport rectangle.
    virtual void setViewport(float x, float y, float width, float height) = 0;
    // Sets the scissor rectangle.
    virtual void setScissor(int x, int y, int width, int height) = 0;

    // Binds the render target used by subsequent draws. nullptr
    // renders to the default framebuffer.
    virtual void setRenderTarget(RHIRenderTarget* target) = 0;

    // Binds the pipeline used by subsequent draw calls.
    virtual void setPipeline(RHIPipeline* pipeline) = 0;

    // Binds a vertex buffer to the given input slot.
    virtual void setVertexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) = 0;

    // Binds an index buffer to the given slot (default 0).
    virtual void setIndexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) = 0;

    // Binds a texture to the given slot.
    virtual void setTexture(RHITexture* texture, std::uint32_t slot = 0) = 0;
    // Binds a sampler to the given slot.
    virtual void setSampler(RHISampler* sampler, std::uint32_t slot = 0) = 0;

    // Binds a buffer for use by the compute pipeline at the given
    // compute slot. Compute pipelines read/write storage buffers.
    virtual void setComputeBuffer(RHIBuffer* buffer,
                                  std::uint32_t slot = 0) = 0;

    // Binds a texture for use by the compute pipeline at the given
    // compute slot (read-only storage texture).
    virtual void setComputeTexture(RHITexture* texture,
                                   std::uint32_t slot = 0) = 0;

    // Records a draw call.
    virtual void draw(std::uint32_t vertexCount,
                      std::uint32_t instanceCount = 1) = 0;

    // Records an indexed draw call. Draws `indexCount` indices from the
    // bound index buffer, starting at `firstIndex`, with `baseVertex`
    // added to each index to get the vertex offset.
    virtual void drawIndexed(std::uint32_t indexCount,
                             std::uint32_t instanceCount = 1,
                             std::uint32_t firstIndex = 0,
                             std::int32_t baseVertex = 0) = 0;

    // Records a compute dispatch: launches a compute pipeline over a
    // 3D grid of work groups (groupsX × groupsY × groupsZ). Each group
    // covers `groupSize` work items (threads) in the backend's
    // compute shader. Requires a compute pipeline to be bound.
    virtual void dispatch(std::uint32_t groupsX,
                          std::uint32_t groupsY = 1,
                          std::uint32_t groupsZ = 1) = 0;
};

// Forward declarations for texture/sampler resources.
class RHITexture;
class RHISampler;

// Creates a concrete RHIDevice for the given backend type.
// Returns nullptr if the backend is unavailable on this platform or
// initialization fails.
std::unique_ptr<RHIDevice> createBackend(BackendType type);

// Selects the best available backend for the current platform and build
// configuration. Preference order (when compiled in and supported):
// OpenGL (PC), Vulkan (PC/Android), WebGPU (web), else Null. The
// choice is compile-time: whichever backend is enabled via the
// FM_ENABLE_* macros is preferred.
BackendType selectBackend();

// Creates a ready RHIDevice for `type`, falling back to the Null
// backend (always available) if the requested backend is not compiled
// in or fails to initialize. Use this for a robust bootstrap that
// never returns nullptr.
std::unique_ptr<RHIDevice> createDefaultBackend(
    BackendType type = BackendType::Null);

// Kicks off async WebGPU device creation (WebGPU instance → adapter →
// device) and invokes onReady with the created device, or onError with
// a message. Only available when the engine is built with
// FM_ENABLE_WEBGPU and a WebGPU runtime (browser/Dawn) provides the
// wgpu* implementation.
void createWebGPUBackendAsync(
    std::function<void(std::unique_ptr<RHIDevice>)> onReady,
    std::function<void(std::string)> onError);

} // namespace fm
