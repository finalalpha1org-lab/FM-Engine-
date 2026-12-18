// ============================================================================
// FM Engine — Null / Headless RHI Backend Implementation (Step 26d)
// ============================================================================

#include "NullBackend.h"

#include <utility>

namespace fm {
namespace nullrhi {

// ---------------------------------------------------------------------------
// NullBuffer
// ---------------------------------------------------------------------------

NullBuffer::NullBuffer(std::size_t size)
    : size_(size), data_(size, 0) {}

void NullBuffer::upload(const void* data, std::size_t size,
                        std::size_t offset) {
    if (!data || size == 0 || offset + size > size_)
        return;
    std::memcpy(data_.data() + offset, data, size);
}

// ---------------------------------------------------------------------------
// NullTexture
// ---------------------------------------------------------------------------

NullTexture::NullTexture(int width, int height, RHITextureFormat format)
    : width_(width), height_(height), format_(format) {
    std::size_t bpp = 4;
    switch (format) {
        case RHITextureFormat::RGBA8: bpp = 4; break;
        case RHITextureFormat::RGB8:  bpp = 3; break;
        case RHITextureFormat::R8:    bpp = 1; break;
        case RHITextureFormat::Depth24Plus: bpp = 4; break;
    }
    pixels_.resize(static_cast<std::size_t>(width) * height * bpp, 0);
}

void NullTexture::upload(const void* data, std::size_t size,
                         std::size_t offset) {
    if (!data || size == 0 || offset + size > pixels_.size())
        return;
    std::memcpy(pixels_.data() + offset, data, size);
}

// ---------------------------------------------------------------------------
// NullBackend
// ---------------------------------------------------------------------------

NullBackend::NullBackend() = default;

std::unique_ptr<RHIBuffer> NullBackend::createBuffer(std::size_t size) {
    auto buf = std::make_unique<NullBuffer>(size);
    buffers_.push_back(std::move(buf));
    return std::move(buffers_.back());
}

std::unique_ptr<RShader> NullBackend::createShader() {
    return std::make_unique<NullShader>();
}

std::unique_ptr<RHIPipeline> NullBackend::createPipeline() {
    auto p = std::make_unique<NullPipeline>();
    pipelines_.push_back(std::move(p));
    return std::move(pipelines_.back());
}

std::unique_ptr<RHIPipeline> NullBackend::createMeshPipeline(
    const VertexFormat&) {
    auto p = std::make_unique<NullPipeline>();
    pipelines_.push_back(std::move(p));
    return std::move(pipelines_.back());
}

std::unique_ptr<RHICommandList> NullBackend::createCommandList() {
    auto cmd = std::make_unique<NullCommandList>();
    commandLists_.push_back(std::move(cmd));
    return std::move(commandLists_.back());
}

std::unique_ptr<RHITexture> NullBackend::createTexture(
    int width, int height, RHITextureFormat format) {
    auto tex = std::make_unique<NullTexture>(width, height, format);
    textures_.push_back(std::move(tex));
    return std::move(textures_.back());
}

std::unique_ptr<RHISampler> NullBackend::createSampler() {
    auto samp = std::make_unique<NullSampler>();
    samplers_.push_back(std::move(samp));
    return std::move(samplers_.back());
}

} // namespace nullrhi
} // namespace fm
