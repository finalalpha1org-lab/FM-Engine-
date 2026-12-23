// ============================================================================
// FM Engine — SceneRenderer (Unified Render Pipeline)
// ----------------------------------------------------------------------------
// The unifying render layer that ties together every engine rendering
// subsystem into a single per-frame pipeline, mirroring the architecture
// of Godot's RendererSceneRender, Unreal Engine's renderer + RDG pass
// chain, and Unity's ScriptableRenderPipeline::Render().
//
// One call — SceneRenderer::render() — runs the full frame:
//
//   1. Cull     — compute the visible set from the camera frustum and
//                 scene draw items (frustum AABB culling).
//   2. Shadow   — render the depth-only shadow pass from the directional
//                 light's viewpoint (ShadowMap).
//   3. Geometry — render visible geometry into the G-buffer (DeferredRenderer).
//   4. Lighting — PBR lighting pass from the G-buffer + SceneLights.
//   5. Post     — run the post-processing chain (tone map, bloom, SSAO…)
//                 through the ping-pong targets (PostProcessor).
//
// All of this flows through the RHI abstraction, so it renders identically
// on any backend (Null for tests/headless, OpenGL, Vulkan, WebGPU). No
// graphics-API code lives here — the backends supply the GPU resources.
//
// This is the missing "render everything in one frame" layer: the
// subsystems (DeferredRenderer, ShadowMap, PostProcessor, culling) were
// all present and working, but not composed into a single scene render.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"
#include "../rhi/Lighting.h"
#include "DeferredRenderer.h"
#include "ShadowMap.h"
#include "PostProcessing.h"
#include "Frustum.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace fm {

// ============================================================================
// SceneRenderer — the unified per-frame scene render pipeline
// ============================================================================

class SceneRenderer {
public:
    // Creates a renderer bound to the given RHI device at the given
    // framebuffer size. Creates the subsystem renderers (deferred,
    // shadow map, post-processor) and their resources.
    SceneRenderer(RHIDevice& device, int width = 1, int height = 1);
    ~SceneRenderer();

    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;

    // Recreates all subsystem resources at a new framebuffer size.
    // Call on viewport resize.
    void resize(int width, int height);

    // Sets the shadow map resolution (recreated on call). Default 1024.
    void setShadowResolution(int resolution) {
        shadowResolution_ = resolution;
        shadow_ = std::make_unique<ShadowMap>(device_, shadowResolution_);
    }

    // ---- Per-frame render ----
    //
    // Runs the full frame pipeline for one camera view. `drawItems` is
    // the geometry list (items carrying AABB bounds are frustum-culled;
    // items without bounds are always kept). `lights` supplies the
    // lighting uniforms and the shadow camera. `view` / `projection`
    // are the camera matrices.
    //
    // The lit scene is rendered into an internal scene-color target and
    // the post-processing chain writes the final image to the default
    // framebuffer (outputTarget = nullptr). Returns the number of
    // geometry draw calls issued (for stats / debugging).
    std::uint32_t render(RHICommandList& cmd,
                         const std::vector<DeferredDrawItem>& drawItems,
                         const SceneLights& lights,
                         const Mat4& view,
                         const Mat4& projection,
                         const PostProcessParams& postParams = PostProcessParams{});

    // ---- Subsystem accessors (for inspection / debugging) ----
    DeferredRenderer& deferred() { return *deferred_; }
    const DeferredRenderer& deferred() const { return *deferred_; }
    ShadowMap& shadow() { return *shadow_; }
    const ShadowMap& shadow() const { return *shadow_; }
    PostProcessor& post() { return *post_; }
    const PostProcessor& post() const { return *post_; }

    int width() const { return width_; }
    int height() const { return height_; }

private:
    // Builds the shadow camera from the directional light and computes
    // the visible set by culling items against the view frustum.
    ShadowCamera makeShadowCamera(const SceneLights& lights) const;
    std::vector<DeferredDrawItem> cull(const std::vector<DeferredDrawItem>& items,
                                       const Mat4& viewProjection) const;

    RHIDevice& device_;
    int width_;
    int height_;
    int shadowResolution_ = 1024;

    std::unique_ptr<DeferredRenderer> deferred_;
    std::unique_ptr<ShadowMap> shadow_;
    std::unique_ptr<PostProcessor> post_;
    // Internal scene-color render target: the DeferredRenderer writes the
    // lit scene here, and the PostProcessor reads it as its input.
    std::unique_ptr<RHIRenderTarget> sceneTarget_;
};

// ============================================================================
// Implementation
// ============================================================================

inline SceneRenderer::SceneRenderer(RHIDevice& device, int width, int height)
    : device_(device), width_(width), height_(height) {
    deferred_ = std::make_unique<DeferredRenderer>(device_, width_, height_);
    post_     = std::make_unique<PostProcessor>(device_, width_, height_);
    shadow_   = std::make_unique<ShadowMap>(device_, shadowResolution_);
    // Scene color target: a single-color render target that holds the lit
    // scene before the post-process chain consumes it.
    sceneTarget_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
}

inline SceneRenderer::~SceneRenderer() = default;

inline void SceneRenderer::resize(int width, int height) {
    width_ = width;
    height_ = height;
    deferred_->resize(width_, height_);
    post_->resize(width_, height_);
    // Recreate the scene color target at the new size.
    sceneTarget_ = device_.createColorRenderTarget(
        width_, height_, RHITextureFormat::RGBA8, false);
    // Shadow map resolution is independent of the framebuffer.
}

inline ShadowCamera SceneRenderer::makeShadowCamera(const SceneLights& lights) const {
    ShadowCamera cam;
    // Frame the shadow region around the scene origin using the
    // directional light's direction. A full scene-bounds fit would use
    // scene AABB; here we use a generous orthographic region so the
    // shadow pass covers the viewport.
    cam.config.lightDirection = lights.directional.direction;
    cam.config.target         = Vec3(0.0f, 0.0f, 0.0f);
    cam.config.radius         = 50.0f;   // covers a large region by default
    cam.config.near           = 0.1f;
    cam.config.far            = 0.0f;    // 0 → auto-set to 2*radius
    return cam;
}

inline std::vector<DeferredDrawItem> SceneRenderer::cull(
    const std::vector<DeferredDrawItem>& items,
    const Mat4& viewProjection) const {
    std::vector<DeferredDrawItem> visible;
    visible.reserve(items.size());

    // Frustum culling: only items with valid AABB bounds are tested,
    // mirroring Godot's renderer_scene_cull / Unreal's occlusion-culling
    // decision. Items without bounds are always kept (the higher-level
    // culler has not run, so we trust the caller's list).
    Frustum frustum;
    frustum.extractFromViewProjection(viewProjection);

    for (const auto& item : items) {
        if (!item.hasBounds || !item.bounds.isValid()) {
            visible.push_back(item);
            continue;
        }
        if (frustum.intersectsAABB(item.bounds)) {
            visible.push_back(item);
        }
    }
    return visible;
}

inline std::uint32_t SceneRenderer::render(
    RHICommandList& cmd,
    const std::vector<DeferredDrawItem>& drawItems,
    const SceneLights& lights,
    const Mat4& view,
    const Mat4& projection,
    const PostProcessParams& postParams) {

    const Mat4 viewProjection = projection * view;

    // 1. Cull the draw list against the camera frustum.
    std::vector<DeferredDrawItem> visible = cull(drawItems, viewProjection);

    // 2. Shadow pass — render depth-only geometry from the directional
    //    light's viewpoint into the shadow map. The GPU path issues
    //    indexed draws via the item's index buffer.
    const ShadowCamera shadowCam = makeShadowCamera(lights);
    std::vector<ShadowDrawItem> shadowItems;
    shadowItems.reserve(visible.size());
    for (const auto& item : visible) {
        ShadowDrawItem si;
        si.indexBuffer = item.indexBuffer;  // GPU draw path
        si.indexCount  = item.indexCount;   // index count for drawIndexed
        shadowItems.push_back(si);
    }
    shadow_->renderShadowPass(cmd, shadowItems, shadowCam);

    // 3 + 4. Deferred render — bind the scene color target so the
    //       DeferredRenderer's geometry + lighting passes write into it.
    if (sceneTarget_) {
        cmd.setRenderTarget(sceneTarget_.get());
    }
    deferred_->render(cmd, visible, lights, viewProjection);

    // 5. Post-processing chain — tone map, bloom, SSAO, etc., applied to
    //    the lit scene color, output to the default framebuffer.
    post_->render(cmd, sceneTarget_.get(), nullptr, postParams);

    return static_cast<std::uint32_t>(visible.size());
}

} // namespace fm
