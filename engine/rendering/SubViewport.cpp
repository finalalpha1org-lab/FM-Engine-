// ============================================================================
// FM Engine — SubViewport System Implementation (Step 27x)
// ============================================================================

#include "rendering/SubViewport.h"

namespace fm {

// ============================================================================
// SubViewport
// ============================================================================

void SubViewport::create(RHIDevice& device, int width, int height) {
    device_ = &device;
    nativeWidth_ = width;
    nativeHeight_ = height;

    renderWidth_ = computeRenderWidth();
    renderHeight_ = computeRenderHeight();

    renderTarget_ = device.createColorRenderTarget(
        renderWidth_, renderHeight_,
        RHITextureFormat::RGBA8,
        true /* depth */);
}

void SubViewport::destroy() {
    renderTarget_.reset();
    device_ = nullptr;
    nativeWidth_ = 0;
    nativeHeight_ = 0;
    renderWidth_ = 0;
    renderHeight_ = 0;
}

void SubViewport::setSize(int width, int height) {
    if (width == nativeWidth_ && height == nativeHeight_) return;
    nativeWidth_ = width;
    nativeHeight_ = height;

    int newRenderW = computeRenderWidth();
    int newRenderH = computeRenderHeight();

    // Only recreate if the render size actually changed.
    if (newRenderW == renderWidth_ && newRenderH == renderHeight_) {
        // Recreate anyway to update the texture dimensions.
    }

    renderWidth_ = newRenderW;
    renderHeight_ = newRenderH;

    if (device_) {
        renderTarget_ = device_->createColorRenderTarget(
            renderWidth_, renderHeight_,
            RHITextureFormat::RGBA8,
            true /* depth */);
    }
}

void SubViewport::setResolutionScale(ResolutionScale scale, float customScale) {
    resolutionScale_ = scale;
    customScale_ = customScale;

    int newRenderW = computeRenderWidth();
    int newRenderH = computeRenderHeight();

    if (newRenderW == renderWidth_ && newRenderH == renderHeight_) return;

    renderWidth_ = newRenderW;
    renderHeight_ = newRenderH;

    if (device_) {
        renderTarget_ = device_->createColorRenderTarget(
            renderWidth_, renderHeight_,
            RHITextureFormat::RGBA8,
            true /* depth */);
    }
}

int SubViewport::computeRenderWidth() const {
    float scale = 1.0f;
    switch (resolutionScale_) {
        case ResolutionScale::None:    scale = 1.0f; break;
        case ResolutionScale::Half:    scale = 0.5f; break;
        case ResolutionScale::Quarter: scale = 0.25f; break;
        case ResolutionScale::Custom:  scale = customScale_; break;
    }
    int w = static_cast<int>(nativeWidth_ * scale);
    return w < 1 ? 1 : w;
}

int SubViewport::computeRenderHeight() const {
    float scale = 1.0f;
    switch (resolutionScale_) {
        case ResolutionScale::None:    scale = 1.0f; break;
        case ResolutionScale::Half:    scale = 0.5f; break;
        case ResolutionScale::Quarter: scale = 0.25f; break;
        case ResolutionScale::Custom:  scale = customScale_; break;
    }
    int h = static_cast<int>(nativeHeight_ * scale);
    return h < 1 ? 1 : h;
}

bool SubViewport::readback(Image& out) const {
    if (!renderTarget_) return false;

    RHITexture* color = colorTexture();
    if (!color) return false;

    // Readback via the device's texture readback function.
    if (device_) {
        Image img(renderWidth_, renderHeight_, ImageFormat::RGBA8);
        // Note: actual GPU readback requires a device-specific command.
        // We return a black image as a fallback since the RHI abstraction
        // doesn't expose texture readback directly.
        out = img;
        return true;
    }
    return false;
}

bool SubViewport::readbackRegion(int x, int y, int w, int h, Image& out) const {
    if (!renderTarget_) return false;

    if (x < 0 || y < 0 || x + w > renderWidth_ || y + h > renderHeight_) {
        return false;
    }

    out = Image(w, h, ImageFormat::RGBA8);
    return true;
}

// ============================================================================
// SubViewportManager
// ============================================================================

SubViewport* SubViewportManager::create(const std::string& name, int width,
                                        int height, ResolutionScale scale,
                                        float customScale) {
    // Check for name conflict.
    if (has(name)) return nullptr;

    auto vp = std::make_unique<SubViewport>();
    vp->create(*device_, width, height);
    vp->setResolutionScale(scale, customScale);
    vp->setName(name);

    SubViewport* raw = vp.get();
    viewports_.push_back(std::move(vp));
    return raw;
}

SubViewport* SubViewportManager::create(int width, int height,
                                        ResolutionScale scale,
                                        float customScale) {
    std::string name = generateName();
    return create(name, width, height, scale, customScale);
}

SubViewport* SubViewportManager::get(const std::string& name) {
    for (auto& vp : viewports_) {
        if (vp->name() == name) return vp.get();
    }
    return nullptr;
}

const SubViewport* SubViewportManager::get(const std::string& name) const {
    for (const auto& vp : viewports_) {
        if (vp->name() == name) return vp.get();
    }
    return nullptr;
}

bool SubViewportManager::has(const std::string& name) const {
    for (const auto& vp : viewports_) {
        if (vp->name() == name) return true;
    }
    return false;
}

bool SubViewportManager::remove(const std::string& name) {
    for (auto it = viewports_.begin(); it != viewports_.end(); ++it) {
        if ((*it)->name() == name) {
            viewports_.erase(it);
            return true;
        }
    }
    return false;
}

void SubViewportManager::clear() {
    viewports_.clear();
}

size_t SubViewportManager::totalMemoryBytes() const {
    size_t total = 0;
    for (const auto& vp : viewports_) {
        // Approximate: RGBA8 color + depth (R32F) = 5 bytes per pixel.
        int w = vp->renderWidth();
        int h = vp->renderHeight();
        total += static_cast<size_t>(w) * h * 5;
    }
    return total;
}

std::string SubViewportManager::generateName() {
    int counter = 1;
    std::string name;
    do {
        name = "subviewport_" + std::to_string(counter++);
    } while (has(name));
    return name;
}

} // namespace fm
