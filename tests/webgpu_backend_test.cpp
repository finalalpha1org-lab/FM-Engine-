// ============================================================================
// FM Engine — WebGPU Backend Test (Step 18a-boot / WebGPU completion)
// ----------------------------------------------------------------------------
// Validates the WebGPU backend's structure and WGSL shader sources without
// a GPU: the shader source functions are inline in WebGPUBackend.h, so this
// test compiles the header and checks the shaders structurally (entry
// points, brace balance, required WGSL constructs). Class-structure checks
// use std::is_base_of (compile-time only). The actual wgpu* implementation
// is provided by the WebGPU runtime (browser/Dawn) at link time in a real
// app; this test deliberately links no GPU implementation.
// ============================================================================

#include "rhi/webgpu/WebGPUBackend.h"

#include <cstdio>
#include <string>
#include <type_traits>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const char* what) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

bool contains(const std::string& s, const std::string& needle) {
    return s.find(needle) != std::string::npos;
}

// Rough WGSL structural sanity: braces/brackets/parens balance and the
// source is non-empty with a trailing newline.
bool balanced(const std::string& src) {
    int braces = 0, brackets = 0, parens = 0;
    for (char c : src) {
        if (c == '{') ++braces;
        else if (c == '}') --braces;
        else if (c == '[') ++brackets;
        else if (c == ']') --brackets;
        else if (c == '(') ++parens;
        else if (c == ')') --parens;
        if (braces < 0 || brackets < 0 || parens < 0)
            return false;
    }
    return braces == 0 && brackets == 0 && parens == 0;
}

void test_default_shader() {
    const std::string src = fm::webgpu::defaultShaderSource();
    check(!src.empty(), "defaultShaderSource non-empty");
    check(balanced(src), "defaultShaderSource braces balance");
    check(contains(src, "struct Globals"), "default: Globals struct");
    check(contains(src, "@vertex"), "default: @vertex entry");
    check(contains(src, "fn vs_main"), "default: vs_main entry");
    check(contains(src, "@fragment"), "default: @fragment entry");
    check(contains(src, "fn fs_main"), "default: fs_main entry");
    check(contains(src, "mat4x4<f32>"), "default: mat4x4 uniform");
    check(contains(src, "textureSample"), "default: texture sampling");
}

void test_pbr_shader() {
    const std::string src = fm::webgpu::pbrShaderSource();
    check(!src.empty(), "pbrShaderSource non-empty");
    check(balanced(src), "pbrShaderSource braces balance");
    check(contains(src, "struct Globals"), "pbr: Globals struct");
    check(contains(src, "fn vs_main"), "pbr: vs_main entry");
    check(contains(src, "fn fs_forward"), "pbr: fs_forward entry");
    check(contains(src, "fn fs_gbuffer"), "pbr: fs_gbuffer entry");
    check(contains(src, "fn fs_lighting"), "pbr: fs_lighting entry");
    check(contains(src, "@builtin(position)"), "pbr: builtin position");
    check(contains(src, "textureSample"), "pbr: texture sampling");
    check(contains(src, "pow("), "pbr: tone-mapping pow");
}

void test_backend_class_structure() {
    // Class hierarchy checks are compile-time only (no ODR-use of
    // member functions, so no wgpu* symbols are pulled in).
    check((std::is_base_of<fm::RHIDevice, fm::WebGPUBackend>::value),
          "WebGPUBackend derives from RHIDevice");
    check((std::is_base_of<fm::RHIPipeline, fm::WebGPUPipeline>::value),
          "WebGPUPipeline derives from RHIPipeline");
    check((std::is_base_of<fm::RHICommandList, fm::WebGPUCommandList>::value),
          "WebGPUCommandList derives from RHICommandList");
    check((std::is_base_of<fm::RHIBuffer, fm::WebGPUBuffer>::value),
          "WebGPUBuffer derives from RHIBuffer");
    check((std::is_base_of<fm::RHITexture, fm::WebGPUTexture>::value),
          "WebGPUTexture derives from RHITexture");
    check((std::is_base_of<fm::RHIRenderTarget, fm::WebGPURenderTarget>::value),
          "WebGPURenderTarget derives from RHIRenderTarget");
    check((std::is_base_of<fm::RHISampler, fm::WebGPUSampler>::value),
          "WebGPUSampler derives from RHISampler");
}

} // namespace

int main() {
    test_default_shader();
    test_pbr_shader();
    test_backend_class_structure();

    std::printf("webgpu_backend_test: %d checks, %d failures\n",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
