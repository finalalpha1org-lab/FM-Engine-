// ============================================================================
// FM Engine — Backend Bootstrap tests (cross-platform backend selection)
// ----------------------------------------------------------------------------
// Covers:
//   createBackend(BackendType): Null always returns a device; GPU
//     backends (OpenGL/Vulkan/WebGPU) return nullptr when not compiled
//     in (the sandbox build has no FM_ENABLE_* macros).
//   selectBackend(): returns a valid backend; Null when no GPU backend
//     is enabled.
//   createDefaultBackend(): never returns nullptr — falls back to the
//     Null backend when the requested backend is unavailable.
// ============================================================================

#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"

#include <cstdio>
#include <iostream>

using namespace fm;

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; \
    std::printf("FAIL: %s\n", m); } } while (0)

static bool isNullBackend(RHIDevice* dev) {
    return dynamic_cast<nullrhi::NullBackend*>(dev) != nullptr;
}

static void test_create_backend_null() {
    auto dev = createBackend(BackendType::Null);
    CHECK(dev != nullptr, "createBackend(Null) returns a device");
    CHECK(isNullBackend(dev.get()), "createBackend(Null) is a NullBackend");
    std::cout << "  [PASS] test_create_backend_null\n";
}

static void test_create_backend_gpu_not_compiled() {
    // Without FM_ENABLE_OPENGL/VULKAN/WEBGPU, the GPU backends are not
    // compiled in, so createBackend returns nullptr for them.
    CHECK(createBackend(BackendType::OpenGL) == nullptr,
          "createBackend(OpenGL) nullptr when not compiled in");
    CHECK(createBackend(BackendType::Vulkan) == nullptr,
          "createBackend(Vulkan) nullptr when not compiled in");
    CHECK(createBackend(BackendType::WebGPU) == nullptr,
          "createBackend(WebGPU) nullptr when not compiled in");
    std::cout << "  [PASS] test_create_backend_gpu_not_compiled\n";
}

static void test_select_backend() {
    BackendType t = selectBackend();
    // With no FM_ENABLE_* macro, the only available backend is Null.
    CHECK(t == BackendType::Null, "selectBackend() == Null (no GPU enabled)");
    std::cout << "  [PASS] test_select_backend\n";
}

static void test_create_default_backend_fallback() {
    // createDefaultBackend never returns nullptr.
    auto dev = createDefaultBackend(BackendType::Null);
    CHECK(dev != nullptr, "createDefaultBackend(Null) non-null");
    CHECK(isNullBackend(dev.get()), "createDefaultBackend(Null) is NullBackend");

    // Requesting an unavailable GPU backend falls back to Null.
    auto gl = createDefaultBackend(BackendType::OpenGL);
    CHECK(gl != nullptr, "createDefaultBackend(OpenGL) non-null (fallback)");
    CHECK(isNullBackend(gl.get()), "createDefaultBackend(OpenGL) falls back to Null");

    auto vk = createDefaultBackend(BackendType::Vulkan);
    CHECK(vk != nullptr, "createDefaultBackend(Vulkan) non-null (fallback)");
    CHECK(isNullBackend(vk.get()), "createDefaultBackend(Vulkan) falls back to Null");

    auto wg = createDefaultBackend(BackendType::WebGPU);
    CHECK(wg != nullptr, "createDefaultBackend(WebGPU) non-null (fallback)");
    CHECK(isNullBackend(wg.get()), "createDefaultBackend(WebGPU) falls back to Null");

    // Default argument is Null.
    auto def = createDefaultBackend();
    CHECK(def != nullptr && isNullBackend(def.get()),
          "createDefaultBackend() defaults to Null");
    std::cout << "  [PASS] test_create_default_backend_fallback\n";
}

static void test_select_then_default() {
    // The selected backend, run through createDefaultBackend, always
    // yields a working device.
    BackendType t = selectBackend();
    auto dev = createDefaultBackend(t);
    CHECK(dev != nullptr, "createDefaultBackend(selectBackend()) non-null");
    std::cout << "  [PASS] test_select_then_default\n";
}

int main() {
    std::cout << "== Backend Bootstrap tests ==\n";
    test_create_backend_null();
    test_create_backend_gpu_not_compiled();
    test_select_backend();
    test_create_default_backend_fallback();
    test_select_then_default();

    std::cout << "\nBackend bootstrap tests: " << gPass << " passed, "
              << gFail << " failed.\n";
    return gFail == 0 ? 0 : 1;
}
