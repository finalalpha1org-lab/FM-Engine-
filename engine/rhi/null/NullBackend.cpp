// ============================================================================
// FM Engine — Null / Headless RHI Backend Implementation (Step 26d,
// extended Step 18b: render targets + deferred pipelines)
// ============================================================================

#include "NullBackend.h"

#include <cmath>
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

std::unique_ptr<RHIPipeline> NullBackend::createPostProcessPipeline() {
    auto p = std::make_unique<NullPipeline>();
    p->isPostProcessPipeline = true;
    pipelines_.push_back(std::move(p));
    return std::move(pipelines_.back());
}

std::unique_ptr<RHIPipeline> NullBackend::createComputePipeline() {
    auto p = std::make_unique<NullPipeline>();
    p->isComputePipeline_ = true;
    pipelines_.push_back(std::move(p));
    return std::move(pipelines_.back());
}

std::unique_ptr<RHIRenderTarget> NullBackend::createColorRenderTarget(
    int width, int height, RHITextureFormat colorFormat, bool withDepth) {
    if (width <= 0 || height <= 0)
        return nullptr;

    auto color = std::make_unique<NullTexture>(
        width, height, colorFormat);
    std::vector<std::unique_ptr<NullTexture>> colors;
    colors.push_back(std::move(color));

    std::unique_ptr<NullTexture> depth;
    if (withDepth) {
        depth = std::make_unique<NullTexture>(
            width, height, RHITextureFormat::Depth24Plus);
    }

    auto target = std::make_unique<NullRenderTarget>(
        width, height, std::move(colors), std::move(depth));
    renderTargets_.push_back(std::move(target));
    return std::move(renderTargets_.back());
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

// ---------------------------------------------------------------------------
// NullCommandList — post-process pass simulation
// ---------------------------------------------------------------------------

namespace {

// Reads a float RGBA pixel from a NullTexture (RGBA8 = 4 bytes/pixel).
Vec4 readPixel(NullTexture* tex, int x, int y) {
    if (!tex)
        return Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    int w = tex->width();
    int h = tex->height();
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= w) x = w - 1;
    if (y >= h) y = h - 1;
    const std::uint8_t* px = tex->pixelData().data();
    std::size_t idx = (static_cast<std::size_t>(y) * w + x) * 4;
    return Vec4(px[idx] / 255.0f, px[idx + 1] / 255.0f,
                px[idx + 2] / 255.0f, px[idx + 3] / 255.0f);
}

// Writes a float RGBA pixel to a NullTexture (RGBA8), clamped to [0,1].
void writePixel(NullTexture* tex, int x, int y, const Vec4& c) {
    if (!tex)
        return;
    int w = tex->width();
    int h = tex->height();
    if (x < 0 || y < 0 || x >= w || y >= h)
        return;
    std::uint8_t* px = tex->pixelData().data();
    std::size_t idx = (static_cast<std::size_t>(y) * w + x) * 4;
    px[idx]     = toByte(c.x);
    px[idx + 1] = toByte(c.y);
    px[idx + 2] = toByte(c.z);
    px[idx + 3] = toByte(c.w);
}

// Clamps a float to [0, 1].
float clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

// Reinhard tone mapping.
Vec3 reinhard(const Vec3& c) {
    return Vec3(c.x / (1.0f + c.x), c.y / (1.0f + c.y),
                c.z / (1.0f + c.z));
}

// ACES filmic tone mapping approximation.
Vec3 aces(const Vec3& c) {
    const float a = 2.51f, b = 0.03f, c1 = 2.43f, d = 0.59f, e = 0.14f;
    Vec3 x(c.x * (a * c.x + b) / (c.x * (c1 * c.x + d) + e),
           c.y * (a * c.y + b) / (c.y * (c1 * c.y + d) + e),
           c.z * (a * c.z + b) / (c.z * (c1 * c.z + d) + e));
    return Vec3(clamp01(x.x), clamp01(x.y), clamp01(x.z));
}

// 3x3 color grading matrix multiply (row-major).
Vec3 gradeColor(const Vec3& c, const float m[9]) {
    return Vec3(m[0] * c.x + m[1] * c.y + m[2] * c.z,
                m[3] * c.x + m[4] * c.y + m[5] * c.z,
                m[6] * c.x + m[7] * c.y + m[8] * c.z);
}

// Ordered Bayer 4x4 dither value in [-1, 1].
float bayerDither(int x, int y) {
    static const float bayer[16] = {
         0.0f,  8.0f,  2.0f, 10.0f,
        12.0f,  4.0f, 14.0f,  6.0f,
         3.0f, 11.0f,  1.0f,  9.0f,
        15.0f,  7.0f, 13.0f,  5.0f,
    };
    return (bayer[(y & 3) * 4 + (x & 3)] / 16.0f) * 2.0f - 1.0f;
}

} // namespace

void NullCommandList::simulatePostProcess() {
    // Only post-process pipelines trigger the post-process simulation.
    auto* pipe = dynamic_cast<NullPipeline*>(boundPipeline);
    if (!pipe || !pipe->isPostProcessPipeline)
        return;
    auto* target = dynamic_cast<NullRenderTarget*>(boundTarget);
    if (!target || target->colorAttachmentCount() < 1)
        return;
    NullTexture* input = dynamic_cast<NullTexture*>(boundTextures[0]);
    if (!input)
        return;
    NullTexture* depth = dynamic_cast<NullTexture*>(boundTextures[1]);
    NullTexture* history = dynamic_cast<NullTexture*>(boundTextures[2]);
    NullTexture* output = target->nullColorAttachment(0);
    if (!output)
        return;

    const PostProcessParams& p = pipe->postProcessParams();
    PostEffect effect = PostEffect::None;
    if (!p.chain.empty())
        effect = p.chain.front();

    const int w = input->width();
    const int h = input->height();

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            Vec4 c = readPixel(input, x, y);
            Vec3 rgb(c.x, c.y, c.z);

            switch (effect) {
                case PostEffect::None:
                    // Passthrough: copy input → output.
                    break;

                case PostEffect::ToneMapping: {
                    Vec3 exposed(rgb.x * p.exposure, rgb.y * p.exposure,
                                 rgb.z * p.exposure);
                    rgb = (p.toneMappingMode == 1) ? aces(exposed)
                                                  : reinhard(exposed);
                    break;
                }

                case PostEffect::Gamma: {
                    float g = 1.0f / p.gamma;
                    rgb = Vec3(std::pow(clamp01(rgb.x), g),
                               std::pow(clamp01(rgb.y), g),
                               std::pow(clamp01(rgb.z), g));
                    break;
                }

                case PostEffect::ColorGrading:
                    rgb = gradeColor(rgb, p.gradingMatrix);
                    break;

                case PostEffect::Bloom: {
                    // Bright-pass: keep only luminance above the threshold.
                    float lum = (rgb.x + rgb.y + rgb.z) / 3.0f;
                    float bright = clamp01((lum - p.bloomThreshold) * 3.0f);
                    // Simple 3x3 box blur of the bright contribution.
                    float blur = 0.0f;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            Vec4 s = readPixel(input, x + dx, y + dy);
                            float sl = (s.x + s.y + s.z) / 3.0f;
                            blur += clamp01((sl - p.bloomThreshold) * 3.0f);
                        }
                    }
                    blur /= 9.0f;
                    rgb = Vec3(clamp01(rgb.x + blur * p.bloomIntensity),
                               clamp01(rgb.y + blur * p.bloomIntensity),
                               clamp01(rgb.z + blur * p.bloomIntensity));
                    (void)bright;
                    break;
                }

                case PostEffect::SSAO: {
                    // Sample depth in a small radius; occlusion = fraction
                    // of samples closer to the camera than the center.
                    if (depth) {
                        float centerDepth = readPixel(depth, x, y).x;
                        float occ = 0.0f;
                        int count = 0;
                        for (int dy = -1; dy <= 1; ++dy) {
                            for (int dx = -1; dx <= 1; ++dx) {
                                if (dx == 0 && dy == 0)
                                    continue;
                                float d = readPixel(depth, x + dx, y + dy).x;
                                if (d < centerDepth - 0.02f)
                                    occ += 1.0f;
                                ++count;
                            }
                        }
                        float ao = 1.0f - (occ / count) * p.ssaoIntensity;
                        ao = clamp01(ao);
                        rgb = Vec3(rgb.x * ao, rgb.y * ao, rgb.z * ao);
                    }
                    break;
                }

                case PostEffect::MotionBlur: {
                    // Directional blur along +X, weighted by strength.
                    float blur = 0.0f;
                    int taps = 0;
                    for (int t = -2; t <= 2; ++t) {
                        if (t == 0)
                            continue;
                        Vec4 s = readPixel(input, x + t, y);
                        blur += (s.x + s.y + s.z) / 3.0f;
                        ++taps;
                    }
                    if (taps > 0) {
                        blur /= taps;
                        float a = p.motionBlurStrength;
                        rgb = Vec3(clamp01(rgb.x * (1.0f - a) + blur * a),
                                   clamp01(rgb.y * (1.0f - a) + blur * a),
                                   clamp01(rgb.z * (1.0f - a) + blur * a));
                    }
                    break;
                }

                case PostEffect::DepthOfField: {
                    // Blur based on distance from the focus depth.
                    if (depth) {
                        float d = readPixel(depth, x, y).x;
                        float coc = clamp01(std::abs(d - p.dofFocus));
                        float blur = 0.0f;
                        int taps = 0;
                        for (int t = -2; t <= 2; ++t) {
                            if (t == 0)
                                continue;
                            Vec4 s = readPixel(input, x + t, y);
                            blur += (s.x + s.y + s.z) / 3.0f;
                            ++taps;
                        }
                        if (taps > 0) {
                            blur /= taps;
                            rgb = Vec3(clamp01(rgb.x * (1.0f - coc) + blur * coc),
                                       clamp01(rgb.y * (1.0f - coc) + blur * coc),
                                       clamp01(rgb.z * (1.0f - coc) + blur * coc));
                        }
                    }
                    break;
                }

                case PostEffect::ChromaticAberration: {
                    // Offset R/B channels radially from the screen center.
                    float cx = (w - 1) * 0.5f;
                    float cy = (h - 1) * 0.5f;
                    float dx = x - cx;
                    float dy = y - cy;
                    float dist = std::sqrt(dx * dx + dy * dy);
                    float off = p.chromaticAberration * dist;
                    Vec4 r = readPixel(input, x + static_cast<int>(off), y);
                    Vec4 b = readPixel(input, x - static_cast<int>(off), y);
                    rgb = Vec3(r.x, rgb.y, b.z);
                    break;
                }

                case PostEffect::Vignette: {
                    float cx = (w - 1) * 0.5f;
                    float cy = (h - 1) * 0.5f;
                    float dx = x - cx;
                    float dy = y - cy;
                    float dist = std::sqrt(dx * dx + dy * dy);
                    float maxDist = std::sqrt(cx * cx + cy * cy);
                    float v = 1.0f - p.vignetteIntensity *
                                  (dist / (maxDist > 0.0f ? maxDist : 1.0f));
                    v = clamp01(v);
                    rgb = Vec3(rgb.x * v, rgb.y * v, rgb.z * v);
                    break;
                }

                case PostEffect::Dithering: {
                    float n = bayerDither(x, y) * p.ditherStrength;
                    rgb = Vec3(clamp01(rgb.x + n), clamp01(rgb.y + n),
                               clamp01(rgb.z + n));
                    break;
                }

                case PostEffect::TemporalAA: {
                    // Blend toward the history texture.
                    if (history) {
                        Vec4 hist = readPixel(history, x, y);
                        float a = 1.0f - p.taaBlend;
                        rgb = Vec3(rgb.x * a + hist.x * p.taaBlend,
                                   rgb.y * a + hist.y * p.taaBlend,
                                   rgb.z * a + hist.z * p.taaBlend);
                    }
                    break;
                }
            }

            writePixel(output, x, y,
                       Vec4(clamp01(rgb.x), clamp01(rgb.y),
                            clamp01(rgb.z), c.w));
        }
    }
}

} // namespace nullrhi
} // namespace fm
