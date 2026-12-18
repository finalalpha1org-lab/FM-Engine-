// ============================================================================
// FM Engine — Post-Processing (Step 18c)
// ----------------------------------------------------------------------------
// Engine-side post-processing pass chain over the RHI. Composes an ordered
// chain of fullscreen passes (see PostProcess.h for the effect list); each
// pass samples the previous result and writes the next. Uses ping-pong
// render targets so consecutive passes read one texture and write another.
//
// Backend-agnostic: works over any RHIDevice (WebGPU, Vulkan, OpenGL,
// Null). The Null backend simulates each effect on the CPU (mirroring the
// G-buffer fill simulation) so the full chain is exercisable and testable
// headless.
//
// Input convention:
//   - `sceneTarget` holds the rendered scene: color attachment 0 is the
//     scene color, the depth attachment (if any) is used by SSAO / DOF.
//   - The chain renders through internal ping-pong targets; the final
//     pass writes to `outputTarget` (nullptr = default framebuffer).
//   - TemporalAA blends against an internal history target, which is
//     updated from the final result after every frame.
//
// Binding slots (match the post-process shader):
//   0 = input texture, 1 = depth texture (SSAO/DOF), 2 = history (TAA)
// ============================================================================
#pragma once

#include "../rhi/RHI.h"

#include <algorithm>
#include <cstdint>
#include <memory>

namespace fm {

// Post-processing pass chain renderer. Owns ping-pong color render
// targets, a post-process pipeline, a fullscreen-quad buffer, a sampler,
// and a history target for TemporalAA.
class PostProcessor {
public:
    explicit PostProcessor(RHIDevice& device, int width = 1, int height = 1);
    ~PostProcessor();

    PostProcessor(const PostProcessor&) = delete;
    PostProcessor& operator=(const PostProcessor&) = delete;

    // Recreates the ping-pong + history targets at a new size (e.g. on
    // viewport resize).
    void resize(int width, int height);

    // Renders the post-process chain: `sceneTarget` is the rendered
    // scene, `outputTarget` receives the final result (nullptr =
    // default framebuffer). `params.chain` holds the ordered effects.
    void render(RHICommandList& cmd,
                RHIRenderTarget* sceneTarget,
                RHIRenderTarget* outputTarget,
                const PostProcessParams& params);

    // Accessors (mainly for tests / inspection).
    RHIRenderTarget* pingA() const { return pingA_.get(); }
    RHIRenderTarget* pingB() const { return pingB_.get(); }
    RHIRenderTarget* history() const { return history_.get(); }
    RHIPipeline* pipeline() const { return pipeline_.get(); }
    RHISampler* sampler() const { return sampler_.get(); }
    RHIBuffer* quad() const { return quad_.get(); }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    // Creates the fullscreen-triangle vertex buffer (3 vec2 positions
    // covering the screen).
    void createQuad();

    RHIDevice& device_;
    std::unique_ptr<RHIRenderTarget> pingA_;
    std::unique_ptr<RHIRenderTarget> pingB_;
    std::unique_ptr<RHIRenderTarget> history_;
    std::unique_ptr<RHIPipeline> pipeline_;
    std::unique_ptr<RHISampler> sampler_;
    std::unique_ptr<RHIBuffer> quad_;
    int width_;
    int height_;
};

// ---------------------------------------------------------------------------
// Implementation
// ---------------------------------------------------------------------------

inline PostProcessor::PostProcessor(RHIDevice& device, int width, int height)
    : device_(device), width_(width), height_(height) {
    pingA_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
    pingB_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
    history_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
    pipeline_ = device_.createPostProcessPipeline();
    sampler_ = device_.createSampler();
    createQuad();
}

inline PostProcessor::~PostProcessor() = default;

inline void PostProcessor::resize(int width, int height) {
    if (width <= 0 || height <= 0)
        return;
    width_ = width;
    height_ = height;
    pingA_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
    pingB_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
    history_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
}

inline void PostProcessor::createQuad() {
    // Fullscreen triangle: covers the screen with a single triangle,
    // no index buffer needed. Positions in clip space.
    const float quadVertices[6] = {
        -1.0f, -1.0f,
         3.0f, -1.0f,
        -1.0f,  3.0f,
    };
    quad_ = device_.createBuffer(sizeof(quadVertices));
    if (quad_)
        quad_->upload(quadVertices, sizeof(quadVertices));
}

inline void PostProcessor::render(
    RHICommandList& cmd,
    RHIRenderTarget* sceneTarget,
    RHIRenderTarget* outputTarget,
    const PostProcessParams& params) {
    if (!pipeline_ || !quad_ || !sceneTarget)
        return;

    const bool hasTAA = std::find(params.chain.begin(), params.chain.end(),
                                  PostEffect::TemporalAA) != params.chain.end();

    // ---- Empty chain: single passthrough (scene → output).
    if (params.chain.empty()) {
        PostProcessParams passParams;  // chain empty → PostEffect::None
        cmd.setRenderTarget(outputTarget);
        cmd.begin();
        cmd.setClearColor(Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        pipeline_->setPostProcessParams(passParams);
        cmd.setPipeline(pipeline_.get());
        cmd.setVertexBuffer(quad_.get());
        cmd.setTexture(sceneTarget->colorAttachment(0), 0);
        cmd.draw(3);
        cmd.end();
        return;
    }

    // ---- Ping-pong through the chain.
    RHITexture* prevResult = sceneTarget->colorAttachment(0);
    for (std::size_t i = 0; i < params.chain.size(); ++i) {
        const PostEffect effect = params.chain[i];
        const bool last = (i + 1 == params.chain.size());

        // Output target: the final pass writes to `outputTarget`
        // (default framebuffer if null); intermediate passes ping-pong.
        RHIRenderTarget* dst = last
            ? outputTarget
            : ((i % 2 == 0) ? pingB_.get() : pingA_.get());

        // Single-effect params for this pass.
        PostProcessParams passParams = params;
        passParams.chain = {effect};

        cmd.setRenderTarget(dst);
        cmd.begin();
        cmd.setClearColor(Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        pipeline_->setPostProcessParams(passParams);
        cmd.setPipeline(pipeline_.get());
        cmd.setVertexBuffer(quad_.get());

        // Input texture: scene (first pass) or previous ping result.
        cmd.setTexture(prevResult, 0);

        // Depth for SSAO / DOF (slot 1).
        if ((effect == PostEffect::SSAO || effect == PostEffect::DepthOfField)) {
            if (RHITexture* depth = sceneTarget->depthAttachment())
                cmd.setTexture(depth, 1);
        }
        // History for TemporalAA (slot 2).
        if (effect == PostEffect::TemporalAA && history_) {
            if (RHITexture* hist = history_->colorAttachment(0))
                cmd.setTexture(hist, 2);
        }

        cmd.draw(3);
        cmd.end();

        prevResult = (dst && dst->colorAttachmentCount() > 0)
            ? dst->colorAttachment(0)
            : nullptr;
    }

    // ---- Update the TAA history from the final result.
    if (hasTAA && history_ && outputTarget &&
        outputTarget->colorAttachmentCount() > 0) {
        PostProcessParams copyParams;  // passthrough
        cmd.setRenderTarget(history_.get());
        cmd.begin();
        cmd.setClearColor(Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        pipeline_->setPostProcessParams(copyParams);
        cmd.setPipeline(pipeline_.get());
        cmd.setVertexBuffer(quad_.get());
        cmd.setTexture(outputTarget->colorAttachment(0), 0);
        cmd.draw(3);
        cmd.end();
    }
}

} // namespace fm
