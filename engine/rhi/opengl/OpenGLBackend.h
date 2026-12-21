// ============================================================================
// FM Engine — OpenGL RHI Backend (Step 26e)
// ----------------------------------------------------------------------------
// Implements the RHI abstract interface on top of the OpenGL graphics API.
// This backend targets PC platforms (Windows, Linux, macOS) where
// OpenGL is available.
//
// OpenGL is a stateful immediate-mode-ish API (modern GL uses objects:
// VAO, VBO, IBO, textures, samplers, shader programs, FBOs). This
// backend manages all of these and maps them to the RHI abstractions.
//
// Vertex layout (matching the default mesh vertex format):
//   position: vec3 at offset 0, location 0
//   normal:   vec3 at offset 12, location 1
//   uv:       vec2 at offset 24, location 2
//   stride:   32 bytes
//
// The .cpp requires OpenGL headers (GL/gl.h, GL/glext.h) to compile
// — it is not built in environments without OpenGL available.
//
// ============================================================================
#pragma once

#include "../RHI.h"

#include <GL/gl.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// OpenGL backend for the Render Hardware Interface.
//
// Implements the abstract RHI on top of the OpenGL API. The engine
// keeps rendering through RHI; this backend is the PC/desktop
// OpenGL implementation.
//
// Requires an OpenGL context (GLFW, SDL, GLEW/GLAD, etc.) to be
// active. The backend wraps GL objects and manages their lifetime.

namespace oglrhi {

// Built-in default GLSL shader source. Mirrors the WebGPU and Vulkan
// default shaders: position + normal + UV vertex inputs,
// ambient/directional/point lighting, shadow map test, diffuse
// texture sampling.
inline const char* defaultShaderSource() {
    return R"GLSL(
#version 330 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

uniform mat4 vp;
uniform mat4 shadowMat;
uniform vec4 baseColor;
uniform vec4 ambient;
uniform vec4 dirDir;
uniform vec4 dirColor;
uniform vec4 pointPos;
uniform vec4 pointColor;
uniform vec4 pointParams;

uniform sampler2D shadowTex;
uniform sampler2D diffuseTex;

out vec4 outColor;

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

} // namespace oglrhi

class OpenGLBuffer;
class OpenGLTexture;
class OpenGLSampler;
class OpenGLShader;
class OpenGLPipeline;
class OpenGLCommandList;

// Concrete RHIDevice backed by an OpenGL context.
class OpenGLBackend final : public RHIDevice {
public:
    // Wraps an already-active OpenGL context. The backend assumes
    // the current context is the one it will render to.
    OpenGLBackend();
    ~OpenGLBackend() override;

    OpenGLBackend(const OpenGLBackend&) = delete;
    OpenGLBackend& operator=(const OpenGLBackend&) = delete;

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

private:
    // OpenGL context handles are tracked implicitly via GL object
    // IDs (GLuint). No explicit device handle needed — the active
    // context is used.
};

// OpenGL-backed GPU buffer (VBO).
class OpenGLBuffer final : public RHIBuffer {
public:
    OpenGLBuffer(GLuint buffer, std::size_t size);
    ~OpenGLBuffer() override;

    std::size_t size() const override { return size_; }
    void* map() override;
    void unmap() override;
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    GLuint glHandle() const { return buffer_; }

private:
    GLuint buffer_;
    std::size_t size_;
};

// OpenGL-backed GPU texture (GL texture).
class OpenGLTexture final : public RHITexture {
public:
    OpenGLTexture(GLuint texture, int width, int height,
                  RHITextureFormat format);
    ~OpenGLTexture() override;

    bool isValid() const override { return texture_ != 0; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    RHITextureFormat format() const override { return format_; }
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override;

    GLuint glHandle() const { return texture_; }

private:
    GLuint texture_;
    int width_;
    int height_;
    RHITextureFormat format_;
};

// OpenGL-backed render target: a framebuffer object (FBO) with a set
// of attachment textures (G-buffer color attachments + depth). Owns
// its attachments; the FBO is created in the full implementation.
class OpenGLRenderTarget final : public RHIRenderTarget {
public:
    OpenGLRenderTarget(int width, int height,
                       std::vector<std::unique_ptr<OpenGLTexture>> colorAttachments,
                       std::unique_ptr<OpenGLTexture> depthAttachment);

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
    std::vector<std::unique_ptr<OpenGLTexture>> color_;
    std::unique_ptr<OpenGLTexture> depth_;
};

// OpenGL-backed sampler. In core GL 3.3+, samplers are bound with
// textures via GL_TEXTURE_* units. This wraps the texture unit slot.
class OpenGLSampler final : public RHISampler {
public:
    OpenGLSampler(GLuint textureUnit);
    ~OpenGLSampler() override;

    bool isValid() const override { return textureUnit_ < 32; }

    GLuint textureUnit() const { return textureUnit_; }

private:
    GLuint textureUnit_;
};

// OpenGL-backed shader (GLSL program).
class OpenGLShader final : public RShader {
public:
    OpenGLShader(GLuint program);
    ~OpenGLShader() override;

    bool isValid() const override { return program_ != 0; }

    GLuint glHandle() const { return program_; }

private:
    GLuint program_;
};

// OpenGL-backed render pipeline. In OpenGL, the "pipeline" is the
// combination of a shader program + vertex array object (VAO) that
// defines the vertex layout.
class OpenGLPipeline final : public RHIPipeline {
public:
    OpenGLPipeline(GLuint program, GLuint vao);
    ~OpenGLPipeline() override;

    bool isValid() const override { return program_ != 0; }
    void setViewProjection(const Mat4& viewProjection) override;
    void setMaterial(const Material& material) override;
    void setLighting(const SceneLights& lights) override;
    void setPostProcessParams(const PostProcessParams& params) override;

    // Pipeline kind (set by the factory method that created it).
    bool isGBufferPipeline = false;
    bool isLightingPipeline = false;
    bool isPostProcessPipeline = false;

    GLuint program() const { return program_; }
    GLuint vao() const { return vao_; }

private:
    GLuint program_;
    GLuint vao_;

    Mat4 viewProjection_;
    Material material_;
    SceneLights lights_;
    PostProcessParams postProcessParams_;
};

// OpenGL-backed command list. OpenGL is immediate-mode, so the
// command list is a thin wrapper that records GL calls and tracks
// the current bound state for proper resource management.
class OpenGLCommandList final : public RHICommandList {
public:
    OpenGLCommandList(int width, int height);
    ~OpenGLCommandList() override;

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
    int width_;
    int height_;

    Vec4 clearColor_{0.0f, 0.0f, 0.0f, 1.0f};
    bool inBeginEnd_ = false;

    RHIRenderTarget* boundTarget_ = nullptr;
    RHIPipeline* boundPipeline_ = nullptr;
    RHIBuffer* boundVertexBuffer_ = nullptr;
    RHIBuffer* boundIndexBuffer_ = nullptr;
    RHITexture* boundTexture_ = nullptr;
    RHISampler* boundSampler_ = nullptr;
};

} // namespace fm
