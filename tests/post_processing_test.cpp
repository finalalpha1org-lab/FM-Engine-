// ============================================================================
// FM Engine — Step 18c: Post-Processing tests
// ----------------------------------------------------------------------------
// Covers:
//   PostProcessParams defaults + chain
//   NullBackend post-process contract: createPostProcessPipeline kind,
//     createColorRenderTarget (color + depth attachments, invalid sizes)
//   RHIPipeline::setPostProcessParams stores params
//   PostProcessor construction: ping-pong + history targets, pipeline,
//     quad buffer, sampler
//   Empty chain: single passthrough (scene → output)
//   Each effect via the Null CPU simulation:
//     ToneMapping (Reinhard + ACES), Gamma, ColorGrading, Bloom, SSAO,
//     MotionBlur, DepthOfField, ChromaticAberration, Vignette, Dithering,
//     TemporalAA (history blend + history update)
//   Full multi-effect chain, resize, draw-record verification
// ============================================================================

#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"
#include "rendering/PostProcessing.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <vector>

using namespace fm;

static int g_checks = 0;
#define CHECK(cond) do { ++g_checks; assert(cond); } while (0)

// ============================================================
// Helpers
// ============================================================

static nullrhi::NullTexture* nullColor(RHIRenderTarget* target,
                                        std::uint32_t slot = 0) {
    return static_cast<nullrhi::NullTexture*>(target->colorAttachment(slot));
}

// Fills an RGBA8 NullTexture with a solid color.
static void fillSolid(nullrhi::NullTexture* tex, float r, float g, float b,
                      float a = 1.0f) {
    std::size_t count = static_cast<std::size_t>(tex->width()) * tex->height();
    std::vector<std::uint8_t> px(count * 4);
    auto byte = [](float v) -> std::uint8_t {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<std::uint8_t>(v * 255.0f + 0.5f);
    };
    for (std::size_t i = 0; i < count; ++i) {
        px[i * 4 + 0] = byte(r);
        px[i * 4 + 1] = byte(g);
        px[i * 4 + 2] = byte(b);
        px[i * 4 + 3] = byte(a);
    }
    tex->upload(px.data(), px.size());
}

// Fills a depth NullTexture with a solid depth value (R channel).
static void fillDepth(nullrhi::NullTexture* tex, float depth) {
    std::size_t count = static_cast<std::size_t>(tex->width()) * tex->height();
    std::vector<std::uint8_t> px(count * 4, 0);
    auto byte = [](float v) -> std::uint8_t {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<std::uint8_t>(v * 255.0f + 0.5f);
    };
    std::uint8_t d = byte(depth);
    for (std::size_t i = 0; i < count; ++i)
        px[i * 4 + 0] = d;
    tex->upload(px.data(), px.size());
}

static Vec4 readPixel(nullrhi::NullTexture* tex, int x, int y) {
    int w = tex->width();
    int h = tex->height();
    CHECK(x >= 0 && y >= 0 && x < w && y < h);
    const std::uint8_t* px = tex->pixelData().data();
    std::size_t idx = (static_cast<std::size_t>(y) * w + x) * 4;
    return Vec4(px[idx] / 255.0f, px[idx + 1] / 255.0f,
                px[idx + 2] / 255.0f, px[idx + 3] / 255.0f);
}

// Creates a scene target + output target of the given size.
struct ScenePair {
    std::unique_ptr<RHIRenderTarget> scene;
    std::unique_ptr<RHIRenderTarget> output;
    nullrhi::NullBackend* dev = nullptr;
};

static ScenePair makeScenePair(nullrhi::NullBackend& dev, int w, int h,
                               bool withDepth = true) {
    ScenePair sp;
    sp.dev = &dev;
    sp.scene = dev.createColorRenderTarget(w, h, RHITextureFormat::RGBA8,
                                           withDepth);
    sp.output = dev.createColorRenderTarget(w, h, RHITextureFormat::RGBA8,
                                            false);
    return sp;
}

// ============================================================
// PostProcessParams
// ============================================================

static void test_params_defaults() {
    PostProcessParams p;
    CHECK(p.chain.empty());
    CHECK(p.exposure == 1.0f);
    CHECK(p.toneMappingMode == 0);
    CHECK(p.gamma == 2.2f);
    // Identity grading matrix.
    CHECK(p.gradingMatrix[0] == 1.0f && p.gradingMatrix[4] == 1.0f &&
          p.gradingMatrix[8] == 1.0f);
    CHECK(p.bloomThreshold == 0.8f);
    CHECK(p.ssaoIntensity == 1.0f);
    CHECK(p.taaBlend == 0.9f);
    std::cout << "  [PASS] test_params_defaults\n";
}

// ============================================================
// Null backend post-process contract
// ============================================================

static void test_null_postprocess_pipeline() {
    nullrhi::NullBackend dev;
    auto pipe = dev.createPostProcessPipeline();
    CHECK(pipe != nullptr);
    auto* npipe = static_cast<nullrhi::NullPipeline*>(pipe.get());
    CHECK(npipe->isPostProcessPipeline);
    CHECK(!npipe->isGBufferPipeline);
    CHECK(!npipe->isLightingPipeline);

    // setPostProcessParams stores the params.
    PostProcessParams params;
    params.chain = {PostEffect::Gamma};
    params.gamma = 1.5f;
    npipe->setPostProcessParams(params);
    PostProcessParams stored = npipe->postProcessParams();
    CHECK(stored.chain.size() == 1);
    CHECK(stored.chain[0] == PostEffect::Gamma);
    CHECK(stored.gamma == 1.5f);
    std::cout << "  [PASS] test_null_postprocess_pipeline\n";
}

static void test_null_color_render_target() {
    nullrhi::NullBackend dev;

    // With depth.
    auto t1 = dev.createColorRenderTarget(8, 8, RHITextureFormat::RGBA8, true);
    CHECK(t1 != nullptr);
    CHECK(t1->width() == 8 && t1->height() == 8);
    CHECK(t1->colorAttachmentCount() == 1);
    CHECK(t1->colorAttachment(0) != nullptr);
    CHECK(t1->depthAttachment() != nullptr);
    CHECK(t1->colorAttachment(0)->format() == RHITextureFormat::RGBA8);

    // Without depth.
    auto t2 = dev.createColorRenderTarget(4, 4, RHITextureFormat::RGBA8,
                                          false);
    CHECK(t2 != nullptr);
    CHECK(t2->depthAttachment() == nullptr);

    // Invalid sizes.
    CHECK(dev.createColorRenderTarget(0, 8, RHITextureFormat::RGBA8, false) ==
          nullptr);
    CHECK(dev.createColorRenderTarget(8, 0, RHITextureFormat::RGBA8, false) ==
          nullptr);
    std::cout << "  [PASS] test_null_color_render_target\n";
}

// ============================================================
// PostProcessor construction
// ============================================================

static void test_postprocessor_construction() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 6, 4);
    CHECK(pp.width() == 6 && pp.height() == 4);
    CHECK(pp.pingA() != nullptr && pp.pingB() != nullptr);
    CHECK(pp.history() != nullptr);
    CHECK(pp.pingA()->width() == 6 && pp.pingA()->height() == 4);
    CHECK(pp.pipeline() != nullptr);
    CHECK(pp.quad() != nullptr);
    CHECK(pp.sampler() != nullptr);
    // Ping-pong targets have a single color attachment, no depth.
    CHECK(pp.pingA()->colorAttachmentCount() == 1);
    CHECK(pp.pingA()->depthAttachment() == nullptr);
    std::cout << "  [PASS] test_postprocessor_construction\n";
}

static void test_postprocessor_resize() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    pp.resize(10, 8);
    CHECK(pp.width() == 10 && pp.height() == 8);
    CHECK(pp.pingA()->width() == 10 && pp.pingA()->height() == 8);
    CHECK(pp.pingB()->width() == 10 && pp.pingB()->height() == 8);
    CHECK(pp.history()->width() == 10 && pp.history()->height() == 8);
    // Invalid resize is ignored.
    pp.resize(0, 0);
    CHECK(pp.width() == 10 && pp.height() == 8);
    std::cout << "  [PASS] test_postprocessor_resize\n";
}

// ============================================================
// Empty chain: passthrough
// ============================================================

static void test_empty_chain_passthrough() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4);
    fillSolid(nullColor(sp.scene.get()), 0.2f, 0.4f, 0.6f, 1.0f);

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), PostProcessParams{});

    // Output equals the scene (passthrough).
    Vec4 c = readPixel(nullColor(sp.output.get()), 1, 1);
    CHECK(std::abs(c.x - 0.2f) < 0.01f);
    CHECK(std::abs(c.y - 0.4f) < 0.01f);
    CHECK(std::abs(c.z - 0.6f) < 0.01f);
    // One draw recorded.
    auto* ncmd = static_cast<nullrhi::NullCommandList*>(cmd.get());
    CHECK(ncmd->draws.size() == 1);
    std::cout << "  [PASS] test_empty_chain_passthrough\n";
}

// ============================================================
// Tone mapping
// ============================================================

static void test_tone_mapping_reinhard() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4);
    fillSolid(nullColor(sp.scene.get()), 1.0f, 0.5f, 0.25f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::ToneMapping};
    params.toneMappingMode = 0;  // Reinhard
    params.exposure = 1.0f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // Reinhard: v/(1+v). 1.0 → 0.5, 0.5 → 1/3, 0.25 → 0.2.
    Vec4 c = readPixel(nullColor(sp.output.get()), 1, 1);
    CHECK(std::abs(c.x - 0.5f) < 0.01f);
    CHECK(std::abs(c.y - 0.3333f) < 0.01f);
    CHECK(std::abs(c.z - 0.2f) < 0.01f);
    std::cout << "  [PASS] test_tone_mapping_reinhard\n";
}

static void test_tone_mapping_aces() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4);
    fillSolid(nullColor(sp.scene.get()), 1.0f, 1.0f, 1.0f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::ToneMapping};
    params.toneMappingMode = 1;  // ACES

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // ACES maps white below 1.0 (filmic rolloff).
    Vec4 c = readPixel(nullColor(sp.output.get()), 1, 1);
    CHECK(c.x < 0.95f && c.x > 0.5f);
    std::cout << "  [PASS] test_tone_mapping_aces\n";
}

// ============================================================
// Gamma
// ============================================================

static void test_gamma() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4);
    fillSolid(nullColor(sp.scene.get()), 0.5f, 0.5f, 0.5f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::Gamma};
    params.gamma = 2.2f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // gamma 2.2: 0.5^(1/2.2) ≈ 0.7297.
    Vec4 c = readPixel(nullColor(sp.output.get()), 1, 1);
    CHECK(std::abs(c.x - 0.7297f) < 0.01f);
    std::cout << "  [PASS] test_gamma\n";
}

// ============================================================
// Color grading
// ============================================================

static void test_color_grading() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4);
    fillSolid(nullColor(sp.scene.get()), 1.0f, 0.0f, 0.0f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::ColorGrading};
    // Swap R and B channels.
    params.gradingMatrix[0] = 0.0f; params.gradingMatrix[1] = 0.0f;
    params.gradingMatrix[2] = 1.0f;
    params.gradingMatrix[6] = 1.0f; params.gradingMatrix[7] = 0.0f;
    params.gradingMatrix[8] = 0.0f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    Vec4 c = readPixel(nullColor(sp.output.get()), 1, 1);
    CHECK(std::abs(c.x - 0.0f) < 0.01f);  // R → 0
    CHECK(std::abs(c.z - 1.0f) < 0.01f);  // B → 1
    std::cout << "  [PASS] test_color_grading\n";
}

// ============================================================
// Bloom
// ============================================================

static void test_bloom() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 5, 5);
    ScenePair sp = makeScenePair(dev, 5, 5);
    // Bright center pixel, dark elsewhere.
    nullrhi::NullTexture* sceneTex = nullColor(sp.scene.get());
    fillSolid(sceneTex, 0.0f, 0.0f, 0.0f, 1.0f);
    auto write = [](nullrhi::NullTexture* t, int x, int y, float r, float g,
                    float b) {
        int w = t->width();
        std::uint8_t* px = t->pixelData().data();
        std::size_t idx = (static_cast<std::size_t>(y) * w + x) * 4;
        px[idx] = static_cast<std::uint8_t>(r * 255.0f + 0.5f);
        px[idx + 1] = static_cast<std::uint8_t>(g * 255.0f + 0.5f);
        px[idx + 2] = static_cast<std::uint8_t>(b * 255.0f + 0.5f);
        px[idx + 3] = 255;
    };
    write(sceneTex, 2, 2, 1.0f, 1.0f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::Bloom};
    params.bloomThreshold = 0.5f;
    params.bloomIntensity = 1.0f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // The bright center stays bright; a dark neighbor picks up bloom.
    Vec4 center = readPixel(nullColor(sp.output.get()), 2, 2);
    Vec4 neighbor = readPixel(nullColor(sp.output.get()), 3, 2);
    CHECK(center.x > 0.9f);
    CHECK(neighbor.x > 0.0f);  // received some bloom
    std::cout << "  [PASS] test_bloom\n";
}

// ============================================================
// SSAO
// ============================================================

static void test_ssao() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4, true);
    fillSolid(nullColor(sp.scene.get()), 1.0f, 1.0f, 1.0f, 1.0f);
    // Uniform depth → no occlusion → no darkening.
    fillDepth(static_cast<nullrhi::NullTexture*>(sp.scene->depthAttachment()),
              0.5f);

    PostProcessParams params;
    params.chain = {PostEffect::SSAO};
    params.ssaoIntensity = 1.0f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    Vec4 c = readPixel(nullColor(sp.output.get()), 1, 1);
    // Uniform depth: no occlusion, color preserved.
    CHECK(std::abs(c.x - 1.0f) < 0.02f);
    std::cout << "  [PASS] test_ssao\n";
}

// ============================================================
// Motion blur
// ============================================================

static void test_motion_blur() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 5, 5);
    ScenePair sp = makeScenePair(dev, 5, 5);
    nullrhi::NullTexture* sceneTex = nullColor(sp.scene.get());
    fillSolid(sceneTex, 0.0f, 0.0f, 0.0f, 1.0f);
    auto write = [](nullrhi::NullTexture* t, int x, int y, float r, float g,
                    float b) {
        int w = t->width();
        std::uint8_t* px = t->pixelData().data();
        std::size_t idx = (static_cast<std::size_t>(y) * w + x) * 4;
        px[idx] = static_cast<std::uint8_t>(r * 255.0f + 0.5f);
        px[idx + 1] = static_cast<std::uint8_t>(g * 255.0f + 0.5f);
        px[idx + 2] = static_cast<std::uint8_t>(b * 255.0f + 0.5f);
        px[idx + 3] = 255;
    };
    write(sceneTex, 2, 2, 1.0f, 1.0f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::MotionBlur};
    params.motionBlurStrength = 0.5f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // With half strength, the center keeps half its value and blends
    // with the (dark) neighbor average: 1.0 * 0.5 + 0 * 0.5 = 0.5.
    Vec4 c = readPixel(nullColor(sp.output.get()), 2, 2);
    CHECK(std::abs(c.x - 0.5f) < 0.02f);
    std::cout << "  [PASS] test_motion_blur\n";
}

// ============================================================
// Depth of field
// ============================================================

static void test_dof() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 5, 5);
    ScenePair sp = makeScenePair(dev, 5, 5, true);
    nullrhi::NullTexture* sceneTex = nullColor(sp.scene.get());
    fillSolid(sceneTex, 1.0f, 1.0f, 1.0f, 1.0f);
    fillDepth(static_cast<nullrhi::NullTexture*>(sp.scene->depthAttachment()),
              1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::DepthOfField};
    params.dofFocus = 0.0f;  // focus at depth 0 → depth 1 is out of focus

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // coc = |1 - 0| = 1 → full blur. Uniform color → blur is identity,
    // but the color is preserved (blur of a constant field is constant).
    Vec4 c = readPixel(nullColor(sp.output.get()), 2, 2);
    CHECK(std::abs(c.x - 1.0f) < 0.02f);
    std::cout << "  [PASS] test_dof\n";
}

// ============================================================
// Chromatic aberration
// ============================================================

static void test_chromatic_aberration() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 9, 9);
    ScenePair sp = makeScenePair(dev, 9, 9);
    // Horizontal gradient: R on the left, B on the right.
    nullrhi::NullTexture* sceneTex = nullColor(sp.scene.get());
    int w = sceneTex->width();
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * 9 * 4);
    for (int y = 0; y < 9; ++y) {
        for (int x = 0; x < w; ++x) {
            std::size_t idx = (static_cast<std::size_t>(y) * w + x) * 4;
            float t = static_cast<float>(x) / (w - 1);
            px[idx] = static_cast<std::uint8_t>((1.0f - t) * 255.0f + 0.5f);
            px[idx + 1] = 0;
            px[idx + 2] = static_cast<std::uint8_t>(t * 255.0f + 0.5f);
            px[idx + 3] = 255;
        }
    }
    sceneTex->upload(px.data(), px.size());

    PostProcessParams params;
    params.chain = {PostEffect::ChromaticAberration};
    params.chromaticAberration = 0.3f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // Near the right edge, the R channel is offset toward the center,
    // so it reads a darker value than the original.
    Vec4 c = readPixel(nullColor(sp.output.get()), 8, 4);
    CHECK(c.x < 0.2f);  // R pulled from a darker (left) sample
    std::cout << "  [PASS] test_chromatic_aberration\n";
}

// ============================================================
// Vignette
// ============================================================

static void test_vignette() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 9, 9);
    ScenePair sp = makeScenePair(dev, 9, 9);
    fillSolid(nullColor(sp.scene.get()), 1.0f, 1.0f, 1.0f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::Vignette};
    params.vignetteIntensity = 0.5f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    Vec4 center = readPixel(nullColor(sp.output.get()), 4, 4);
    Vec4 corner = readPixel(nullColor(sp.output.get()), 0, 0);
    CHECK(center.x > 0.9f);   // center untouched
    CHECK(corner.x < center.x);  // corner darkened
    std::cout << "  [PASS] test_vignette\n";
}

// ============================================================
// Dithering
// ============================================================

static void test_dithering() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 8, 8);
    ScenePair sp = makeScenePair(dev, 8, 8);
    fillSolid(nullColor(sp.scene.get()), 0.5f, 0.5f, 0.5f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::Dithering};
    params.ditherStrength = 0.02f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // Dithering adds ordered noise around 0.5; neighboring pixels differ.
    Vec4 a = readPixel(nullColor(sp.output.get()), 0, 0);
    Vec4 b = readPixel(nullColor(sp.output.get()), 1, 0);
    CHECK(std::abs(a.x - 0.5f) < 0.05f);
    CHECK(std::abs(b.x - 0.5f) < 0.05f);
    // Bayer pattern: (0,0) and (1,0) have different dither values.
    CHECK(a.x != b.x);
    std::cout << "  [PASS] test_dithering\n";
}

// ============================================================
// TemporalAA
// ============================================================

static void test_temporal_aa() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4);

    PostProcessParams params;
    params.chain = {PostEffect::TemporalAA};
    params.taaBlend = 0.9f;

    auto cmd = dev.createCommandList();

    // Frame 1: history is empty (black) → output = 0.1 * scene.
    fillSolid(nullColor(sp.scene.get()), 1.0f, 1.0f, 1.0f, 1.0f);
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);
    Vec4 after1 = readPixel(nullColor(sp.output.get()), 1, 1);
    CHECK(std::abs(after1.x - 0.1f) < 0.02f);  // 0.1*1 + 0.9*0

    // History was updated from the output.
    nullrhi::NullTexture* hist = nullColor(pp.history());
    Vec4 h = readPixel(hist, 1, 1);
    CHECK(std::abs(h.x - 0.1f) < 0.02f);

    // Frame 2: same scene → output blends toward history (0.1 + 0.9*0.1).
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);
    Vec4 after2 = readPixel(nullColor(sp.output.get()), 1, 1);
    CHECK(std::abs(after2.x - 0.19f) < 0.02f);
    std::cout << "  [PASS] test_temporal_aa\n";
}

// ============================================================
// Full multi-effect chain
// ============================================================

static void test_full_chain() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 8, 8);
    ScenePair sp = makeScenePair(dev, 8, 8, true);
    fillSolid(nullColor(sp.scene.get()), 0.8f, 0.6f, 0.4f, 1.0f);
    fillDepth(static_cast<nullrhi::NullTexture*>(sp.scene->depthAttachment()),
              0.5f);

    PostProcessParams params;
    params.chain = {PostEffect::ToneMapping, PostEffect::Gamma,
                    PostEffect::ColorGrading, PostEffect::Vignette,
                    PostEffect::Dithering};
    params.toneMappingMode = 0;  // Reinhard
    params.vignetteIntensity = 0.2f;
    params.ditherStrength = 0.01f;

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // One draw per chain effect (5).
    auto* ncmd = static_cast<nullrhi::NullCommandList*>(cmd.get());
    CHECK(ncmd->draws.size() == 5);
    // Output has valid pixels.
    Vec4 c = readPixel(nullColor(sp.output.get()), 4, 4);
    CHECK(c.x >= 0.0f && c.x <= 1.0f);
    CHECK(c.y >= 0.0f && c.y <= 1.0f);
    CHECK(c.z >= 0.0f && c.z <= 1.0f);
    std::cout << "  [PASS] test_full_chain\n";
}

// ============================================================
// Draw-record verification (ping-pong target usage)
// ============================================================

static void test_chain_draw_records() {
    nullrhi::NullBackend dev;
    PostProcessor pp(dev, 4, 4);
    ScenePair sp = makeScenePair(dev, 4, 4);
    fillSolid(nullColor(sp.scene.get()), 0.5f, 0.5f, 0.5f, 1.0f);

    PostProcessParams params;
    params.chain = {PostEffect::Gamma, PostEffect::Gamma,
                    PostEffect::Gamma};

    auto cmd = dev.createCommandList();
    pp.render(*cmd, sp.scene.get(), sp.output.get(), params);

    // 3 draws; the first two target ping-pong, the last the output.
    auto* ncmd = static_cast<nullrhi::NullCommandList*>(cmd.get());
    CHECK(ncmd->draws.size() == 3);
    CHECK(ncmd->draws[0].target == pp.pingB());
    CHECK(ncmd->draws[1].target == pp.pingA());
    CHECK(ncmd->draws[2].target == sp.output.get());
    std::cout << "  [PASS] test_chain_draw_records\n";
}

// ============================================================
// Main
// ============================================================

int main() {
    std::cout << "== Post-processing tests ==\n";
    test_params_defaults();
    test_null_postprocess_pipeline();
    test_null_color_render_target();
    test_postprocessor_construction();
    test_postprocessor_resize();
    test_empty_chain_passthrough();
    test_tone_mapping_reinhard();
    test_tone_mapping_aces();
    test_gamma();
    test_color_grading();
    test_bloom();
    test_ssao();
    test_motion_blur();
    test_dof();
    test_chromatic_aberration();
    test_vignette();
    test_dithering();
    test_temporal_aa();
    test_full_chain();
    test_chain_draw_records();

    std::cout << "\nAll post-processing tests passed (" << g_checks
              << " checks).\n";
    return 0;
}
