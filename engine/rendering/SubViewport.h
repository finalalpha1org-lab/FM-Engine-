// ============================================================================
// FM Engine — SubViewport System (Step 27x)
// ----------------------------------------------------------------------------
// Off-screen rendering system that manages render targets for effects
// like minimaps, camera buffers, UI overlays, and post-processing chains.
// Ported from Godot's SubViewport (MIT licensed).
//
//   SubViewport      — an off-screen render target with resolution
//                      scaling, clear settings, and render pass control
//   SubViewportManager — manages multiple sub-viewports, handles
//                      creation/destroy, and coordinate tracking
//
// SubViewports render to their own RHIRenderTarget instead of the
// default framebuffer, enabling texture-based effects and compositing.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include "core/Image.h"
#include "core/Math.h"
#include "rhi/RHI.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// SubViewport — off-screen render target
// ============================================================================

// Resolution scale modes for sub-viewports.
enum class ResolutionScale {
    None,    // render at native resolution (1:1)
    Half,    // render at half resolution (0.5x)
    Quarter, // render at quarter resolution (0.25x)
    Custom,  // render at custom scale
};

// Clear color and depth settings for a sub-viewport render pass.
struct ClearSettings {
    Vec4 color{0.0f, 0.0f, 0.0f, 1.0f};   // clear color (RGBA)
    bool depth = true;                      // clear depth buffer
    bool stencil = false;                   // clear stencil buffer
    float depthValue = 1.0f;               // depth clear value
};

// A sub-viewport is an off-screen render target. It owns an
// RHIRenderTarget (created via RHIDevice) and provides configuration
// for resolution, clearing, and rendering control.
class SubViewport {
public:
    SubViewport() = default;
    ~SubViewport() = default;

    // Non-copyable: owns unique RHI resources.
    SubViewport(const SubViewport&) = delete;
    SubViewport& operator=(const SubViewport&) = delete;
    SubViewport(SubViewport&&) noexcept = default;
    SubViewport& operator=(SubViewport&&) noexcept = default;

    // ---- Creation ----

    // Creates a sub-viewport backed by the given RHI device.
    // `width` and `height` are the native (1:1) dimensions.
    void create(RHIDevice& device, int width, int height);

    // Destroys the render target and releases resources.
    void destroy();

    bool isValid() const { return renderTarget_ != nullptr; }

    // ---- Dimensions ----

    int nativeWidth() const { return nativeWidth_; }
    int nativeHeight() const { return nativeHeight_; }

    // Actual render resolution (may be scaled down).
    int renderWidth() const { return renderWidth_; }
    int renderHeight() const { return renderHeight_; }

    // Sets the native size. Recreates the render target if the
    // resolved render size changes.
    void setSize(int width, int height);

    // Sets the resolution scale. Recreates the render target if
    // the render size changes.
    void setResolutionScale(ResolutionScale scale, float customScale = 1.0f);

    ResolutionScale resolutionScale() const { return resolutionScale_; }
    float customScale() const { return customScale_; }

    // Computes the effective render resolution from the scale.
    int computeRenderWidth() const;
    int computeRenderHeight() const;

    // ---- Render target ----

    // Returns the underlying RHI render target (may be nullptr).
    RHIRenderTarget* renderTarget() const { return renderTarget_.get(); }

    // Returns the color texture (may be nullptr).
    RHITexture* colorTexture() const {
        return renderTarget_ ? renderTarget_->colorAttachment(0) : nullptr;
    }

    // Returns the depth texture (may be nullptr).
    RHITexture* depthTexture() const {
        return renderTarget_ ? renderTarget_->depthAttachment() : nullptr;
    }

    // ---- Clear settings ----

    void setClearColor(const Vec4& color) { clear_.color = color; }
    Vec4 clearColor() const { return clear_.color; }

    void setClearDepth(bool enable) { clear_.depth = enable; }
    bool clearDepth() const { return clear_.depth; }

    void setClearStencil(bool enable) { clear_.stencil = enable; }
    bool clearStencil() const { return clear_.stencil; }

    void setDepthClearValue(float value) { clear_.depthValue = value; }
    float depthClearValue() const { return clear_.depthValue; }

    ClearSettings clearSettings() const { return clear_; }

    // ---- Rendering control ----

    // Whether the sub-viewport is active (rendering enabled).
    void setActive(bool active) { active_ = active; }
    bool isActive() const { return active_; }

    // Whether to clear the render target before rendering.
    void setClearEnabled(bool enable) { clearEnabled_ = enable; }
    bool isClearEnabled() const { return clearEnabled_; }

    // Whether to render the sub-viewport (master toggle).
    void setRenderEnabled(bool enable) { renderEnabled_ = enable; }
    bool isRenderEnabled() const { return renderEnabled_; }

    // ---- Name ----

    void setName(const std::string& name) { name_ = name; }
    const std::string& name() const { return name_; }

    // ---- Readback ----

    // Reads the color texture into an Image. Returns false if the
    // sub-viewport is invalid or the readback fails.
    bool readback(Image& out) const;

    // Reads a region of the color texture into an Image.
    bool readbackRegion(int x, int y, int w, int h, Image& out) const;

private:
    RHIDevice* device_ = nullptr;
    std::unique_ptr<RHIRenderTarget> renderTarget_;

    int nativeWidth_ = 0;
    int nativeHeight_ = 0;
    int renderWidth_ = 0;
    int renderHeight_ = 0;

    ResolutionScale resolutionScale_ = ResolutionScale::None;
    float customScale_ = 1.0f;

    ClearSettings clear_;
    bool active_ = true;
    bool clearEnabled_ = true;
    bool renderEnabled_ = true;
    std::string name_;
};

// ============================================================================
// SubViewportManager — manages multiple sub-viewports
// ============================================================================

// Manages a collection of sub-viewports. Handles creation, destruction,
// and lookup. Ensures names are unique.
class SubViewportManager {
public:
    explicit SubViewportManager(RHIDevice& device) : device_(&device) {}

    // ---- Creation ----

    // Creates a new sub-viewport with the given name and size.
    // Returns nullptr if the name is already taken.
    SubViewport* create(const std::string& name, int width, int height,
                        ResolutionScale scale = ResolutionScale::None,
                        float customScale = 1.0f);

    // Creates a sub-viewport without a name (auto-generated).
    SubViewport* create(int width, int height,
                        ResolutionScale scale = ResolutionScale::None,
                        float customScale = 1.0f);

    // ---- Lookup ----

    SubViewport* get(const std::string& name);
    const SubViewport* get(const std::string& name) const;

    bool has(const std::string& name) const;

    // ---- Destroy ----

    bool remove(const std::string& name);

    // Removes all sub-viewports.
    void clear();

    // ---- Iteration ----

    const std::vector<std::unique_ptr<SubViewport>>& viewports() const { return viewports_; }
    size_t count() const { return viewports_.size(); }
    bool empty() const { return viewports_.empty(); }

    // ---- Stats ----

    // Total memory used by all sub-viewports (bytes, approximate).
    size_t totalMemoryBytes() const;

private:
    RHIDevice* device_;
    std::vector<std::unique_ptr<SubViewport>> viewports_;

    // Generates a unique auto-name.
    std::string generateName();
};

} // namespace fm
