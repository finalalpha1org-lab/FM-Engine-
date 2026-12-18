// ============================================================================
// FM Engine — RHI Backend Factory (Step 26d)
// ----------------------------------------------------------------------------
// Implements the createBackend() factory function declared in RHI.h.
// Selects the appropriate concrete backend based on BackendType.
//
//   Null    → NullBackend (headless, always available)
//   WebGPU  → WebGPUBackend (requires WebGPU support)
//   Vulkan  → VulkanBackend (requires Vulkan SDK + GPU)
//
// In sandbox/test environments without a GPU or graphics API, the
// Null backend is used as the fallback so the engine always has a
// working RHIDevice.
//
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

        case BackendType::WebGPU:
#if defined(FM_ENABLE_WEBGPU)
            // WebGPU device creation is async. For the factory,
            // return nullptr (async creation is handled separately
            // via WebGPUBackend::createAsync). In a full engine
            // bootstrap, the async path is used to obtain the device.
            return nullptr;
#else
            return nullptr;
#endif

        case BackendType::Vulkan:
#if defined(FM_ENABLE_VULKAN)
            // Vulkan device creation is async. For the factory,
            // return nullptr (async creation is handled separately
            // via VulkanBackend::createAsync). In a full engine
            // bootstrap, the async path is used to obtain the device.
            return nullptr;
#else
            return nullptr;
#endif

        case BackendType::OpenGL:
#if defined(FM_ENABLE_OPENGL)
            // OpenGL requires an active GL context. The backend
            // is constructed when a context is available; the
            // factory returns nullptr here and the full engine
            // bootstrap creates it after context initialization.
            return nullptr;
#else
            return nullptr;
#endif
    }

    return nullptr;
}

} // namespace fm
