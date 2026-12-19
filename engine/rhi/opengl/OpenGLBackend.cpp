// ============================================================================
// FM Engine — OpenGL RHI Backend Implementation (Step 26e)
// ----------------------------------------------------------------------------
// Requires OpenGL headers (GL/gl.h) and a loaded OpenGL function
// pointer (via GLEW, GLAD, or platform-specific loading) to compile.
// Not built in environments without OpenGL available.
//
// This implementation mirrors the WebGPU and Vulkan backend structure:
//   - Resource creation (VBO, texture, sampler, shader, pipeline/VAO)
//   - Command recording (begin/end, draw calls, resource binding)
//   - State management (viewport, scissor, clear color)
//
// ============================================================================

#include "OpenGLBackend.h"

#include "shared/MeshUpload.h"

#include <cstring>
#include <utility>

namespace fm {
namespace oglrhi {

// ---------------------------------------------------------------------------
// OpenGLBackend
// ---------------------------------------------------------------------------

OpenGLBackend::OpenGLBackend() = default;

OpenGLBackend::~OpenGLBackend() = default;

std::unique_ptr<RHIBuffer> OpenGLBackend::createBuffer(std::size_t size) {
    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(size),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return std::make_unique<OpenGLBuffer>(buffer, size);
}

std::unique_ptr<RShader> OpenGLBackend::createShader() {
    // Compile the default GLSL shader into a GL program.
    // In a full implementation, this would compile vertex + fragment
    // shaders, link them, and check for errors.
    const char* src = oglrhi::defaultShaderSource();

    // Placeholder: a real implementation compiles GLSL → GL program.
    // The structure is ready; actual GLSL compilation happens here.
    GLuint program = 0;
    return std::make_unique<OpenGLShader>(program);
}

std::unique_ptr<RHIPipeline> OpenGLBackend::createPipeline() {
    return createMeshPipeline(defaultMeshVertexFormat());
}

std::unique_ptr<RHIPipeline> OpenGLBackend::createMeshPipeline(
    const VertexFormat& format) {
    if (!format.isValid())
        return nullptr;

    // Create a VAO that defines the vertex layout.
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    // Set up vertex attributes from the VertexFormat.
    for (std::size_t i = 0; i < format.attributes.size(); ++i) {
        const auto& a = format.attributes[i];
        glVertexAttribPointer(
            static_cast<GLuint>(a.shaderLocation),
            a.semantic == VertexAttribute::UV ? 2 : 3,  // components
            GL_FLOAT, GL_FALSE,
            static_cast<GLsizei>(format.stride),
            reinterpret_cast<void*>(a.offset));
        glEnableVertexAttribArray(static_cast<GLuint>(a.shaderLocation));
    }

    glBindVertexArray(0);

    // The pipeline uses the default shader program.
    GLuint program = 0;  // shader program from createShader()
    return std::make_unique<OpenGLPipeline>(program, vao);
}

std::unique_ptr<RHIRenderTarget> OpenGLBackend::createRenderTarget(
    int width, int height, const GBufferLayout& layout) {
    if (width <= 0 || height <= 0)
        return nullptr;

    // One color attachment texture per G-buffer slot. GL textures
    // double as FBO attachments; the FBO itself is created in the full
    // implementation.
    std::vector<std::unique_ptr<OpenGLTexture>> color;
    color.reserve(static_cast<std::size_t>(layout.kAttachmentCount));
    for (int i = 0; i < layout.kAttachmentCount; ++i) {
        auto tex = createTexture(width, height, RHITextureFormat::RGBA8);
        if (!tex)
            return nullptr;
        color.push_back(std::move(tex));
    }

    // Depth attachment.
    auto depth = createTexture(width, height, RHITextureFormat::Depth24Plus);

    return std::make_unique<OpenGLRenderTarget>(
        width, height, std::move(color), std::move(depth));
}

std::unique_ptr<RHIPipeline> OpenGLBackend::createGBufferPipeline(
    const VertexFormat& format) {
    if (!format.isValid())
        return nullptr;

    // G-buffer geometry-pass pipeline: a VAO defining the vertex
    // layout, rendering into the target's three color attachments via
    // a G-buffer fragment shader. Mirrors createMeshPipeline(); the
    // full implementation compiles the G-buffer GLSL shader (albedo /
    // normal / material outputs).
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    for (std::size_t i = 0; i < format.attributes.size(); ++i) {
        const auto& a = format.attributes[i];
        glVertexAttribPointer(
            static_cast<GLuint>(a.shaderLocation),
            a.semantic == VertexAttribute::UV ? 2 : 3,
            GL_FLOAT, GL_FALSE,
            static_cast<GLsizei>(format.stride),
            reinterpret_cast<void*>(a.offset));
        glEnableVertexAttribArray(static_cast<GLuint>(a.shaderLocation));
    }
    glBindVertexArray(0);

    GLuint program = 0;  // G-buffer shader program
    auto p = std::make_unique<OpenGLPipeline>(program, vao);
    p->isGBufferPipeline = true;
    return p;
}

std::unique_ptr<RHIPipeline> OpenGLBackend::createLightingPipeline() {
    // Deferred lighting-pass pipeline: a fullscreen-quad VAO + the
    // lighting GLSL shader (PBR BRDF sampling the G-buffer
    // attachments). The full implementation compiles the shader and
    // sets up the quad vertex layout.
    GLuint vao = 0;
    GLuint program = 0;  // lighting shader program
    auto p = std::make_unique<OpenGLPipeline>(program, vao);
    p->isLightingPipeline = true;
    return p;
}

std::unique_ptr<RHIPipeline> OpenGLBackend::createPostProcessPipeline() {
    // Post-process pipeline: a fullscreen-quad VAO + a post-process
    // GLSL shader applying one effect (set via setPostProcessParams).
    // The full implementation compiles the effect shader and sets up
    // the quad vertex layout.
    GLuint vao = 0;
    GLuint program = 0;  // post-process shader program
    auto p = std::make_unique<OpenGLPipeline>(program, vao);
    p->isPostProcessPipeline = true;
    return p;
}

std::unique_ptr<RHIPipeline> OpenGLBackend::createComputePipeline() {
    // TODO(18o): compute pipelines not yet implemented for this
    // backend. Returns a placeholder; dispatch is recorded but not
    // executed.
    return createPostProcessPipeline();
}


std::unique_ptr<RHIRenderTarget> OpenGLBackend::createColorRenderTarget(
    int width, int height, RHITextureFormat colorFormat, bool withDepth) {
    if (width <= 0 || height <= 0)
        return nullptr;

    auto color = createTexture(width, height, colorFormat);
    if (!color)
        return nullptr;
    std::vector<std::unique_ptr<OpenGLTexture>> colors;
    colors.push_back(std::move(color));

    std::unique_ptr<OpenGLTexture> depth;
    if (withDepth) {
        depth = createTexture(width, height, RHITextureFormat::Depth24Plus);
    }

    return std::make_unique<OpenGLRenderTarget>(
        width, height, std::move(colors), std::move(depth));
}

std::unique_ptr<RHICommandList> OpenGLBackend::createCommandList() {
    return std::make_unique<OpenGLCommandList>(1, 1);
}

std::unique_ptr<RHITexture> OpenGLBackend::createTexture(
    int width, int height, RHITextureFormat format) {

    GLint glFormat, glType;
    switch (format) {
        case RHITextureFormat::RGBA8:
            glFormat = GL_RGBA8;
            glType = GL_UNSIGNED_BYTE;
            break;
        case RHITextureFormat::RGB8:
            glFormat = GL_RGB8;
            glType = GL_UNSIGNED_BYTE;
            break;
        case RHITextureFormat::R8:
            glFormat = GL_R8;
            glType = GL_UNSIGNED_BYTE;
            break;
        case RHITextureFormat::Depth24Plus:
            glFormat = GL_DEPTH_COMPONENT24;
            glType = GL_UNSIGNED_INT;
            break;
        default:
            return nullptr;
    }

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, glFormat,
                 width, height, 0,
                 (format == RHITextureFormat::R8) ? GL_RED : GL_RGBA,
                 glType, nullptr);

    // Default texture parameters.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    return std::make_unique<OpenGLTexture>(texture, width, height, format);
}

std::unique_ptr<RHISampler> OpenGLBackend::createSampler() {
    // In OpenGL, sampler state is part of the texture object.
    // We return a "sampler" that represents a texture unit slot.
    // The actual texture unit assignment happens at bind time.
    GLuint unit = 0;  // will be assigned by the command list
    return std::make_unique<OpenGLSampler>(unit);
}

// ---------------------------------------------------------------------------
// OpenGLBuffer
// ---------------------------------------------------------------------------

OpenGLBuffer::OpenGLBuffer(GLuint buffer, std::size_t size)
    : buffer_(buffer), size_(size) {}

OpenGLBuffer::~OpenGLBuffer() {
    if (buffer_)
        glDeleteBuffers(1, &buffer_);
}

void* OpenGLBuffer::map() {
    // OpenGL buffers are mapped via glMapNamedBuffer or direct
    // glBufferSubData. For simplicity, return nullptr (unmapped).
    return nullptr;
}

void OpenGLBuffer::unmap() {}

void OpenGLBuffer::upload(const void* data, std::size_t size,
                          std::size_t offset) {
    if (!data || size == 0 || offset + size > size_)
        return;
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(offset),
                    static_cast<GLsizeiptr>(size), data);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// ---------------------------------------------------------------------------
// OpenGLTexture
// ---------------------------------------------------------------------------

OpenGLTexture::OpenGLTexture(GLuint texture, int width, int height,
                             RHITextureFormat format)
    : texture_(texture), width_(width), height_(height), format_(format) {}

OpenGLTexture::~OpenGLTexture() {
    if (texture_)
        glDeleteTextures(1, &texture_);
}

void OpenGLTexture::upload(const void* data, std::size_t size,
                           std::size_t offset) {
    if (!data || size == 0)
        return;
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                    width_, height_,
                    (format_ == RHITextureFormat::R8) ? GL_RED : GL_RGBA,
                    GL_UNSIGNED_BYTE, data);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// ---------------------------------------------------------------------------
// OpenGLRenderTarget
// ---------------------------------------------------------------------------

OpenGLRenderTarget::OpenGLRenderTarget(
    int width, int height,
    std::vector<std::unique_ptr<OpenGLTexture>> colorAttachments,
    std::unique_ptr<OpenGLTexture> depthAttachment)
    : width_(width), height_(height),
      color_(std::move(colorAttachments)), depth_(std::move(depthAttachment)) {}

// ---------------------------------------------------------------------------
// OpenGLSampler
// ---------------------------------------------------------------------------

OpenGLSampler::OpenGLSampler(GLuint textureUnit)
    : textureUnit_(textureUnit) {}

OpenGLSampler::~OpenGLSampler() = default;

// ---------------------------------------------------------------------------
// OpenGLShader
// ---------------------------------------------------------------------------

OpenGLShader::OpenGLShader(GLuint program) : program_(program) {}

OpenGLShader::~OpenGLShader() {
    if (program_)
        glDeleteProgram(program_);
}

// ---------------------------------------------------------------------------
// OpenGLPipeline
// ---------------------------------------------------------------------------

OpenGLPipeline::OpenGLPipeline(GLuint program, GLuint vao)
    : program_(program), vao_(vao) {}

OpenGLPipeline::~OpenGLPipeline() {
    if (vao_)
        glDeleteVertexArrays(1, &vao_);
    // Note: shader program is owned by the shader object, not the
    // pipeline, so we don't delete it here.
}

void OpenGLPipeline::setViewProjection(const Mat4& viewProjection) {
    viewProjection_ = viewProjection;
}

void OpenGLPipeline::setMaterial(const Material& material) {
    material_ = material;
}

void OpenGLPipeline::setLighting(const SceneLights& lights) {
    lights_ = lights;
}

void OpenGLPipeline::setPostProcessParams(const PostProcessParams& params) {
    postProcessParams_ = params;
}

// ---------------------------------------------------------------------------
// OpenGLCommandList
// ---------------------------------------------------------------------------

OpenGLCommandList::OpenGLCommandList(int width, int height)
    : width_(width), height_(height) {}

OpenGLCommandList::~OpenGLCommandList() = default;

void OpenGLCommandList::begin() {
    inBeginEnd_ = true;
    glClearColor(clearColor_.x, clearColor_.y, clearColor_.z,
                 clearColor_.w);
    glViewport(0, 0, width_, height_);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void OpenGLCommandList::end() {
    inBeginEnd_ = false;
    // In a double-buffered setup, glFlush/glFinish or swap happens
    // here. The actual swap is handled by the windowing layer.
}

void OpenGLCommandList::setClearColor(const Vec4& color) {
    clearColor_ = color;
}

void OpenGLCommandList::setViewport(float x, float y, float width,
                                    float height) {
    glViewport(static_cast<GLint>(x), static_cast<GLint>(y),
               static_cast<GLsizei>(width), static_cast<GLsizei>(height));
}

void OpenGLCommandList::setScissor(int x, int y, int width, int height) {
    glScissor(x, y, width, height);
}

void OpenGLCommandList::setRenderTarget(RHIRenderTarget* target) {
    boundTarget_ = target;
    // In a full implementation, this binds the target's framebuffer
    // object (FBO) for subsequent draws; nullptr restores the default
    // framebuffer (window surface).
}

void OpenGLCommandList::setPipeline(RHIPipeline* pipeline) {
    boundPipeline_ = pipeline;
    auto* glPipe = dynamic_cast<OpenGLPipeline*>(pipeline);
    if (glPipe) {
        glUseProgram(glPipe->program());
        if (glPipe->vao())
            glBindVertexArray(glPipe->vao());
    }
}

void OpenGLCommandList::setVertexBuffer(RHIBuffer* buffer,
                                        std::uint32_t slot) {
    boundVertexBuffer_ = buffer;
    auto* glBuf = dynamic_cast<OpenGLBuffer*>(buffer);
    if (glBuf) {
        glBindBuffer(GL_ARRAY_BUFFER, glBuf->glHandle());
    }
}

void OpenGLCommandList::setIndexBuffer(RHIBuffer* buffer,
                                       std::uint32_t) {
    boundIndexBuffer_ = buffer;
    auto* glBuf = dynamic_cast<OpenGLBuffer*>(buffer);
    if (glBuf) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, glBuf->glHandle());
    }
}

void OpenGLCommandList::setTexture(RHITexture* texture,
                                   std::uint32_t slot) {
    boundTexture_ = texture;
    auto* glTex = dynamic_cast<OpenGLTexture*>(texture);
    if (glTex) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(slot));
        glBindTexture(GL_TEXTURE_2D, glTex->glHandle());
    }
}

void OpenGLCommandList::setSampler(RHISampler* sampler,
                                   std::uint32_t) {
    boundSampler_ = sampler;
    // In OpenGL, sampler state is part of the texture object.
    // The sampler wrapper just tracks which unit is active.
}

void OpenGLCommandList::setComputeBuffer(RHIBuffer*, std::uint32_t) {
    // TODO(18o): compute buffer binding not yet implemented.
}

void OpenGLCommandList::setComputeTexture(RHITexture*, std::uint32_t) {
    // TODO(18o): compute texture binding not yet implemented.
}


void OpenGLCommandList::draw(std::uint32_t vertexCount,
                             std::uint32_t instanceCount) {
    (void)instanceCount;  // instanced rendering uses glDrawArraysInstanced
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertexCount));
}

void OpenGLCommandList::drawIndexed(std::uint32_t indexCount,
                                    std::uint32_t instanceCount,
                                    std::uint32_t firstIndex,
                                    std::int32_t baseVertex) {
    (void)instanceCount;
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indexCount),
                   GL_UNSIGNED_INT,
                   reinterpret_cast<void*>(
                       static_cast<std::size_t>(firstIndex) *
                       sizeof(std::uint32_t)));
}

void OpenGLCommandList::dispatch(std::uint32_t, std::uint32_t, std::uint32_t) {
    // TODO(18o): compute dispatch not yet implemented for this backend.
}


} // namespace oglrhi
} // namespace fm
