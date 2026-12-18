// ============================================================================
// FM Engine — Null / Headless RHI Backend Implementation (Step 26d,
// extended Step 18b: render targets + deferred pipelines)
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
// NullRenderTarget
// ---------------------------------------------------------------------------

NullRenderTarget::NullRenderTarget(
    int width, int height,
    std::vector<std::unique_ptr<NullTexture>> colorAttachments,
    std::unique_ptr<NullTexture> depthAttachment)
    : width_(width), height_(height),
      color_(std::move(colorAttachments)), depth_(std::move(depthAttachment)) {}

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

std::unique_ptr<RHIRenderTarget> NullBackend::createRenderTarget(
    int width, int height, const GBufferLayout& layout) {
    if (width <= 0 || height <= 0)
        return nullptr;

    // One RGBA8 color attachment per G-buffer slot.
    std::vector<std::unique_ptr<NullTexture>> color;
    color.reserve(static_cast<std::size_t>(layout.kAttachmentCount));
    for (int i = 0; i < layout.kAttachmentCount; ++i) {
        color.push_back(std::make_unique<NullTexture>(
            width, height, RHITextureFormat::RGBA8));
    }

    // Depth attachment.
    auto depth = std::make_unique<NullTexture>(
        width, height, RHITextureFormat::Depth24Plus);

    auto target = std::make_unique<NullRenderTarget>(
        width, height, std::move(color), std::move(depth));
    renderTargets_.push_back(std::move(target));
    return std::move(renderTargets_.back());
}

std::unique_ptr<RHIPipeline> NullBackend::createGBufferPipeline(
    const VertexFormat& format) {
    if (!format.isValid())
        return nullptr;
    auto p = std::make_unique<NullPipeline>();
    p->isGBufferPipeline = true;
    pipelines_.push_back(std::move(p));
    return std::move(pipelines_.back());
}

std::unique_ptr<RHIPipeline> NullBackend::createLightingPipeline() {
    auto p = std::make_unique<NullPipeline>();
    p->isLightingPipeline = true;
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

// ---------------------------------------------------------------------------
// NullCommandList — G-buffer fill simulation
// ---------------------------------------------------------------------------

namespace {

// Clamps a float to [0, 1] and converts to a byte (rounded).
std::uint8_t toByte(float v) {
    if (v < 0.0f)
        v = 0.0f;
    if (v > 1.0f)
        v = 1.0f;
    return static_cast<std::uint8_t>(v * 255.0f + 0.5f);
}

} // namespace

void NullCommandList::simulateGBufferWrite() {
    // Only the G-buffer geometry pass writes attachments: a G-buffer
    // pipeline bound with a render target that has G-buffer attachments.
    auto* gbufPipe = dynamic_cast<NullPipeline*>(boundPipeline);
    auto* target = dynamic_cast<NullRenderTarget*>(boundTarget);
    if (!gbufPipe || !gbufPipe->isGBufferPipeline || !target)
        return;
    if (target->colorAttachmentCount() < GBufferLayout::kAttachmentCount)
        return;

    const Material& m = gbufPipe->material();
    const std::uint8_t albedo[4] = {
        toByte(m.baseColor.x), toByte(m.baseColor.y),
        toByte(m.baseColor.z), toByte(m.baseColor.w),
    };
    // Encoded world normal for a flat +Z surface: [0.5, 0.5, 1.0].
    const std::uint8_t normalEnc[4] = {
        toByte(0.5f), toByte(0.5f), toByte(1.0f), toByte(1.0f),
    };
    const std::uint8_t materialParams[4] = {
        toByte(m.metallic), toByte(m.roughness),
        toByte(m.normalScale), toByte(m.ao),
    };

    auto fill = [](NullTexture* tex, const std::uint8_t* rgb) {
        if (!tex)
            return;
        std::size_t pixelCount =
            static_cast<std::size_t>(tex->width()) * tex->height();
        std::vector<std::uint8_t>& px = tex->pixelData();
        for (std::size_t i = 0; i < pixelCount; ++i) {
            px[i * 4 + 0] = rgb[0];
            px[i * 4 + 1] = rgb[1];
            px[i * 4 + 2] = rgb[2];
            px[i * 4 + 3] = rgb[3];
        }
    };

    fill(target->nullColorAttachment(GBufferLayout::kAlbedoSlot), albedo);
    fill(target->nullColorAttachment(GBufferLayout::kNormalSlot), normalEnc);
    fill(target->nullColorAttachment(GBufferLayout::kMaterialSlot),
         materialParams);
}

} // namespace nullrhi
} // namespace fm
