// ============================================================================
// FM Engine — Deferred (G-buffer) Renderer (Step 18b)
// ----------------------------------------------------------------------------
// Engine-side deferred rendering path over the RHI. Renders geometry into
// a G-buffer (albedo / normal / material attachments) and then computes
// PBR lighting in a single fullscreen lighting pass.
//
// Backend-agnostic: works over any RHIDevice (WebGPU, Vulkan, OpenGL,
// Null). The Null backend simulates the G-buffer write so the full data
// flow is exercisable and testable headless.
//
// Binding slots (match the WebGPU PBR shader):
//   G-buffer pass:  1 = sampler, 2 = diffuse texture, 3 = normal texture
//   Lighting pass:  1 = albedo attachment, 2 = normal attachment,
//                   3 = material attachment, 4 = sampler
//
// ============================================================================
#pragma once

#include "../rhi/RHI.h"
#include "Frustum.h"
#include "shared/MeshUpload.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace fm {

// One drawable item in the deferred geometry pass.
struct DeferredDrawItem {
    RHIBuffer* geometry = nullptr;      // vertex buffer
    RHIBuffer* indexBuffer = nullptr;   // optional (indexed draws)
    Material material;
    RHITexture* albedoTexture = nullptr;  // optional diffuse map
    RHITexture* normalTexture = nullptr;  // optional normal map
    std::uint32_t vertexCount = 0;
    std::uint32_t indexCount = 0;     // for indexed draws
    std::uint32_t instanceCount = 1;
    std::uint32_t firstIndex = 0;
    std::int32_t baseVertex = 0;

    // ---- Culling / LOD (Step 18d) ----
    // Optional world-space AABB for frustum culling. An empty/invalid
    // AABB (min > max) disables culling for this item.
    AABB bounds;
    bool hasBounds = false;
    float viewDistance = 0.0f;  // camera → item center distance (LOD)
    std::uint32_t lod = 0;       // selected LOD level (set by Culler)
};

// Deferred (G-buffer) renderer: renders geometry into a G-buffer and
// then computes PBR lighting in a single fullscreen lighting pass.
class DeferredRenderer {
public:
    explicit DeferredRenderer(RHIDevice& device, int width = 1, int height = 1);
    ~DeferredRenderer();

    DeferredRenderer(const DeferredRenderer&) = delete;
    DeferredRenderer& operator=(const DeferredRenderer&) = delete;

    // Recreates the G-buffer at a new size (e.g. on viewport resize).
    void resize(int width, int height);

    // Renders the given items: geometry pass into the G-buffer, then
    // the lighting pass into the default framebuffer.
    void render(RHICommandList& cmd,
                const std::vector<DeferredDrawItem>& items,
                const SceneLights& lights,
                const Mat4& viewProjection);

    // Accessors (mainly for tests / inspection).
    RHIRenderTarget* gbuffer() const { return gbuffer_.get(); }
    RHIPipeline* gbufferPipeline() const { return gbufferPipeline_.get(); }
    RHIPipeline* lightingPipeline() const { return lightingPipeline_.get(); }
    RHISampler* sampler() const { return sampler_.get(); }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    // Creates the fullscreen-triangle vertex buffer for the lighting
    // pass (3 vec2 positions covering the screen).
    void createQuad();

    RHIDevice& device_;
    std::unique_ptr<RHIRenderTarget> gbuffer_;
    std::unique_ptr<RHIPipeline> gbufferPipeline_;
    std::unique_ptr<RHIPipeline> lightingPipeline_;
    std::unique_ptr<RHISampler> sampler_;
    std::unique_ptr<RHIBuffer> quad_;
    int width_;
    int height_;
};

// ---------------------------------------------------------------------------
// Implementation
// ---------------------------------------------------------------------------

inline DeferredRenderer::DeferredRenderer(RHIDevice& device, int width, int height)
    : device_(device), width_(width), height_(height) {
    gbuffer_ = device_.createRenderTarget(width_, height_, GBufferLayout{});
    gbufferPipeline_ = device_.createGBufferPipeline(defaultMeshVertexFormat());
    lightingPipeline_ = device_.createLightingPipeline();
    sampler_ = device_.createSampler();
    createQuad();
}

inline DeferredRenderer::~DeferredRenderer() = default;

inline void DeferredRenderer::resize(int width, int height) {
    if (width <= 0 || height <= 0)
        return;
    width_ = width;
    height_ = height;
    gbuffer_ = device_.createRenderTarget(width_, height_, GBufferLayout{});
}

inline void DeferredRenderer::createQuad() {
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

inline void DeferredRenderer::render(
    RHICommandList& cmd,
    const std::vector<DeferredDrawItem>& items,
    const SceneLights& lights,
    const Mat4& viewProjection) {
    if (!gbuffer_ || !gbufferPipeline_ || !lightingPipeline_)
        return;

    // ---- Geometry pass: write albedo / normal / material into the
    // G-buffer attachments.
    cmd.setRenderTarget(gbuffer_.get());
    cmd.begin();
    cmd.setClearColor(Vec4(0.0f, 0.0f, 0.0f, 0.0f));
    for (const auto& item : items) {
        if (!item.geometry || item.vertexCount == 0)
            continue;

        gbufferPipeline_->setViewProjection(viewProjection);
        gbufferPipeline_->setMaterial(item.material);
        gbufferPipeline_->setLighting(lights);

        cmd.setPipeline(gbufferPipeline_.get());
        cmd.setVertexBuffer(item.geometry);
        cmd.setSampler(sampler_.get(), 1);
        if (item.albedoTexture)
            cmd.setTexture(item.albedoTexture, 2);
        if (item.normalTexture)
            cmd.setTexture(item.normalTexture, 3);

        if (item.indexBuffer && item.indexCount > 0) {
            cmd.setIndexBuffer(item.indexBuffer);
            cmd.drawIndexed(item.indexCount, item.instanceCount,
                            item.firstIndex, item.baseVertex);
        } else {
            cmd.draw(item.vertexCount, item.instanceCount);
        }
    }
    cmd.end();

    // ---- Lighting pass: fullscreen quad sampling the G-buffer
    // attachments into the default framebuffer.
    cmd.setRenderTarget(nullptr);
    cmd.begin();
    cmd.setClearColor(Vec4(0.0f, 0.0f, 0.0f, 1.0f));

    lightingPipeline_->setViewProjection(viewProjection);
    lightingPipeline_->setLighting(lights);

    cmd.setPipeline(lightingPipeline_.get());
    if (quad_)
        cmd.setVertexBuffer(quad_.get());
    cmd.setTexture(gbuffer_->colorAttachment(GBufferLayout::kAlbedoSlot), 1);
    cmd.setTexture(gbuffer_->colorAttachment(GBufferLayout::kNormalSlot), 2);
    cmd.setTexture(gbuffer_->colorAttachment(GBufferLayout::kMaterialSlot), 3);
    cmd.setSampler(sampler_.get(), 4);
    cmd.draw(3);
    cmd.end();
}

} // namespace fm
