#pragma once
#include "../core/Math.h"
#include "Material.h"
#include "Lighting.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <memory>

// FM Engine Render Hardware Interface (RHI).
//
// The engine renders only through this abstract interface. Concrete
// backends (Vulkan, DX12, WebGPU, ...) implement it; engine code never
// depends on any specific graphics API.

namespace fm {

class RHIBuffer;
class RShader;
class RHIPipeline;
class RHICommandList;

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

    // Creates a command list for recording draw commands.
    virtual std::unique_ptr<RHICommandList> createCommandList() = 0;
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

    // Sets the view-projection matrix used by the pipeline's shader.
    virtual void setViewProjection(const Mat4& viewProjection) = 0;

    // Sets the material (base color) used by the pipeline's shader.
    virtual void setMaterial(const Material& material) = 0;

    // Sets the scene lighting used by the pipeline's shader.
    virtual void setLighting(const SceneLights& lights) = 0;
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

    // Binds the pipeline used by subsequent draw calls.
    virtual void setPipeline(RHIPipeline* pipeline) = 0;

    // Binds a vertex buffer to the given input slot.
    virtual void setVertexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) = 0;

    // Binds a texture to the given slot.
    virtual void setTexture(RHITexture* texture, std::uint32_t slot = 0) = 0;
    // Binds a sampler to the given slot.
    virtual void setSampler(RHISampler* sampler, std::uint32_t slot = 0) = 0;

    // Records a draw call.
    virtual void draw(std::uint32_t vertexCount,
                      std::uint32_t instanceCount = 1) = 0;
};

// Forward declarations for texture/sampler resources.
class RHITexture {
public:
    virtual ~RHITexture() = default;
    virtual bool isValid() const = 0;
};

class RHISampler {
public:
    virtual ~RHISampler() = default;
    virtual bool isValid() const = 0;
};

} // namespace fm
