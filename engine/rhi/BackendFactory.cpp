// ============================================================================
// FM Engine — RHI Backend Factory (Step 26d)
// ----------------------------------------------------------------------------
// Implements the createBackend() factory and the backend bootstrap
// (selectBackend / createDefaultBackend) declared in RHI.h.
//
// Backend selection:
//   Null    → NullBackend (headless, always available)
//   OpenGL  → OpenGLBackend (PC: Windows, Linux, macOS) — constructed
//             when FM_ENABLE_OPENGL is defined and GL headers are present.
//   Vulkan  → VulkanBackend (PC/Android) — device creation is async
//             (VkInstance/physical/logical device); use the backend's
//             createAsync() path from a full engine bootstrap.
//   WebGPU  → WebGPUBackend (web/cross-platform) — device creation is
//             async; use the backend's createAsync() path.
//
// In sandbox/test environments without a GPU or graphics API, the Null
// backend is the fallback so the engine always has a working RHIDevice.
// createDefaultBackend() never returns nullptr: it tries the requested
// backend and falls back to Null on failure.
// ============================================================================

#include "RHI.h"

#include "null/NullBackend.h"

#if defined(FM_ENABLE_WEBGPU)
#include "webgpu/WebGPUBackend.h"
#endif

#if defined(FM_ENABLE_VULKAN)
#include "vulkan/VulkanBackend.h"
#endif

#if defined(FM_ENABLE_OPENGL)
#include "opengl/OpenGLBackend.h"
#endif

namespace fm {

std::unique_ptr<RHIDevice> createBackend(BackendType type) {
    switch (type) {
        case BackendType::Null:
            return std::make_unique<nullrhi::NullBackend>();

        case BackendType::OpenGL:
#if defined(FM_ENABLE_OPENGL)
            // The OpenGL backend's constructor is default; GL calls happen
            // when resources are created, so a current GL context is needed
            // before createBuffer/createPipeline. Construct the device here;
            // a full bootstrap makes the context current first.
            return std::make_unique<oglrhi::OpenGLBackend>();
#else
            return nullptr;
#endif

        case BackendType::Vulkan:
#if defined(FM_ENABLE_VULKAN)
            // Vulkan device creation is async (instance → physical device
            // → logical device). The factory cannot synchronously build a
            // ready device; use VulkanBackend::createAsync() in a full
            // engine bootstrap.
            return nullptr;
#else
            return nullptr;
#endif

        case BackendType::WebGPU:
#if defined(FM_ENABLE_WEBGPU)
            // WebGPU device creation is async. Use
            // WebGPUBackend::createAsync() in a full engine bootstrap.
            return nullptr;
#else
            return nullptr;
#endif
    }

    return nullptr;
}

BackendType selectBackend() {
    // Compile-time preference: whichever GPU backend is enabled and
    // supported on the platform is preferred; Null is the always-
    // available fallback.
#if defined(FM_ENABLE_OPENGL)
    return BackendType::OpenGL;
#elif defined(FM_ENABLE_VULKAN)
    return BackendType::Vulkan;
#elif defined(FM_ENABLE_WEBGPU)
    return BackendType::WebGPU;
#else
    return BackendType::Null;
#endif
}

std::unique_ptr<RHIDevice> createDefaultBackend(BackendType type) {
    // Try the requested backend; if it is not compiled in or fails to
    // initialize, fall back to the Null backend (always available) so
    // the engine always has a working device.
    std::unique_ptr<RHIDevice> device = createBackend(type);
    if (device)
        return device;
    return std::make_unique<nullrhi::NullBackend>();
}

void createWebGPUBackendAsync(
    std::function<void(std::unique_ptr<RHIDevice>)> onReady,
    std::function<void(std::string)> onError) {
#if defined(FM_ENABLE_WEBGPU)
    // WebGPU device creation is async: instance → adapter → device
    // requests complete through callbacks. Forward to the backend's
    // createAsync and adapt the WebGPUBackend to the RHIDevice interface.
    WebGPUBackend::createAsync(
        [onReady = std::move(onReady)](std::unique_ptr<WebGPUBackend> backend) {
            onReady(std::move(backend));
        },
        [onError = std::move(onError)](std::string message) {
            onError(std::move(message));
        });
#else
    (void)onReady;
    (void)onError;
    onError("WebGPU backend is not compiled in (define FM_ENABLE_WEBGPU)");
#endif
}

} // namespace fm
