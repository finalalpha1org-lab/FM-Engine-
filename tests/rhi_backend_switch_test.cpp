// FM Engine — Step 26d: RHI Backend Switching + Null Backend tests.
//
// Covers:
//   BackendType enum: WebGPU, Vulkan, Null
//   createBackend() factory: returns appropriate backend per type
//   NullBackend: full RHIDevice contract
//     - createBuffer, createShader, createPipeline, createMeshPipeline
//     - createCommandList, createTexture, createSampler
//   NullBuffer: upload, map, unmap, size
//   NullTexture: upload, dimensions, format
//   NullCommandList: begin/end, setPipeline, setVertexBuffer,
//                   setIndexBuffer, setTexture, setSampler, draw, drawIndexed
//   NullPipeline: setViewProjection, setMaterial, setLighting
//   Backend switching: create Null backend, render through it,
//                   verify all commands recorded correctly
//   Integration: full mesh + texture render pipeline through Null backend

#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"
#include "shared/Mesh.h"
#include "shared/MeshUpload.h"
#include "shared/Texture.h"
#include "shared/TextureUpload.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

using namespace fm;

// ============================================================
// BackendType enum
// ============================================================

static void test_backend_type_values() {
    assert(static_cast<int>(BackendType::WebGPU) == 0);
    assert(static_cast<int>(BackendType::Vulkan) == 1);
    assert(static_cast<int>(BackendType::OpenGL) == 2);
    assert(static_cast<int>(BackendType::Null) == 3);
    std::cout << "  [PASS] test_backend_type_values\n";
}

// ============================================================
// createBackend factory
// ============================================================

static void test_create_backend_null() {
    auto backend = createBackend(BackendType::Null);
    assert(backend != nullptr);
    std::cout << "  [PASS] test_create_backend_null\n";
}

static void test_create_backend_webgpu_unavailable() {
    // Without WebGPU headers in sandbox, createBackend(WebGPU)
    // should return nullptr gracefully.
    auto backend = createBackend(BackendType::WebGPU);
    assert(backend == nullptr);
    std::cout << "  [PASS] test_create_backend_webgpu_unavailable\n";
}

static void test_create_backend_vulkan_unavailable() {
    // Without Vulkan SDK in sandbox, createBackend(Vulkan)
    // should return nullptr gracefully.
    auto backend = createBackend(BackendType::Vulkan);
    assert(backend == nullptr);
    std::cout << "  [PASS] test_create_backend_vulkan_unavailable\n";
}

static void test_create_backend_opengl_unavailable() {
    // Without OpenGL headers in sandbox, createBackend(OpenGL)
    // should return nullptr gracefully.
    auto backend = createBackend(BackendType::OpenGL);
    assert(backend == nullptr);
    std::cout << "  [PASS] test_create_backend_opengl_unavailable\n";
}

// ============================================================
// NullBackend: resource creation
// ============================================================

static void test_null_backend_create_buffer() {
    nullrhi::NullBackend backend;
    auto buf = backend.createBuffer(256);
    assert(buf != nullptr);
    assert(buf->size() == 256);
    assert(backend.buffers().size() == 1);
    std::cout << "  [PASS] test_null_backend_create_buffer\n";
}

static void test_null_backend_create_texture() {
    nullrhi::NullBackend backend;
    auto tex = backend.createTexture(128, 64, RHITextureFormat::RGBA8);
    assert(tex != nullptr);
    assert(tex->isValid());
    assert(tex->width() == 128);
    assert(tex->height() == 64);
    assert(tex->format() == RHITextureFormat::RGBA8);
    assert(backend.textures().size() == 1);
    std::cout << "  [PASS] test_null_backend_create_texture\n";
}

static void test_null_backend_create_sampler() {
    nullrhi::NullBackend backend;
    auto samp = backend.createSampler();
    assert(samp != nullptr);
    assert(samp->isValid());
    assert(backend.samplers().size() == 1);
    std::cout << "  [PASS] test_null_backend_create_sampler\n";
}

static void test_null_backend_create_pipeline() {
    nullrhi::NullBackend backend;
    auto pipe = backend.createPipeline();
    assert(pipe != nullptr);
    assert(pipe->isValid());
    assert(backend.pipelines().size() == 1);
    std::cout << "  [PASS] test_null_backend_create_pipeline\n";
}

static void test_null_backend_create_mesh_pipeline() {
    nullrhi::NullBackend backend;
    VertexFormat fmt = defaultMeshVertexFormat();
    auto pipe = backend.createMeshPipeline(fmt);
    assert(pipe != nullptr);
    assert(pipe->isValid());
    assert(backend.pipelines().size() == 1);
    std::cout << "  [PASS] test_null_backend_create_mesh_pipeline\n";
}

static void test_null_backend_create_command_list() {
    nullrhi::NullBackend backend;
    auto cmd = backend.createCommandList();
    assert(cmd != nullptr);
    assert(backend.commandLists().size() == 1);
    std::cout << "  [PASS] test_null_backend_create_command_list\n";
}

// ============================================================
// NullBuffer: upload + map
// ============================================================

static void test_null_buffer_upload() {
    nullrhi::NullBackend backend;
    auto buf = backend.createBuffer(64);
    std::uint8_t data[64];
    for (int i = 0; i < 64; ++i)
        data[i] = static_cast<std::uint8_t>(i);
    buf->upload(data, sizeof(data));

    auto* nullBuf = dynamic_cast<nullrhi::NullBuffer*>(buf.get());
    assert(nullBuf != nullptr);
    for (int i = 0; i < 64; ++i)
        assert(nullBuf->cpuData()[i] == i);
    std::cout << "  [PASS] test_null_buffer_upload\n";
}

static void test_null_buffer_upload_offset() {
    nullrhi::NullBackend backend;
    auto buf = backend.createBuffer(32);
    std::uint8_t data[8] = {10, 20, 30, 40, 50, 60, 70, 80};
    buf->upload(data, sizeof(data), 16);

    auto* nullBuf = dynamic_cast<nullrhi::NullBuffer*>(buf.get());
    assert(nullBuf != nullptr);
    assert(nullBuf->cpuData()[16] == 10);
    assert(nullBuf->cpuData()[23] == 80);
    // Untouched region should be zero
    assert(nullBuf->cpuData()[0] == 0);
    std::cout << "  [PASS] test_null_buffer_upload_offset\n";
}

static void test_null_buffer_upload_null() {
    nullrhi::NullBackend backend;
    auto buf = backend.createBuffer(16);
    buf->upload(nullptr, 10);  // should not crash
    buf->upload(nullptr, 0);   // should not crash
    std::cout << "  [PASS] test_null_buffer_upload_null\n";
}

static void test_null_buffer_upload_overflow() {
    nullrhi::NullBackend backend;
    auto buf = backend.createBuffer(8);
    std::uint8_t data[32] = {0};
    buf->upload(data, sizeof(data));  // too big, should not crash
    auto* nullBuf = dynamic_cast<nullrhi::NullBuffer*>(buf.get());
    assert(nullBuf != nullptr);
    // Buffer should remain unchanged (all zeros)
    for (auto v : nullBuf->cpuData())
        assert(v == 0);
    std::cout << "  [PASS] test_null_buffer_upload_overflow\n";
}

static void test_null_buffer_map() {
    nullrhi::NullBackend backend;
    auto buf = backend.createBuffer(32);
    void* mapped = buf->map();
    assert(mapped != nullptr);
    buf->unmap();
    std::cout << "  [PASS] test_null_buffer_map\n";
}

// ============================================================
// NullTexture: upload
// ============================================================

static void test_null_texture_upload() {
    nullrhi::NullBackend backend;
    auto tex = backend.createTexture(4, 4, RHITextureFormat::RGBA8);
    std::uint8_t pixels[64];
    for (int i = 0; i < 64; ++i)
        pixels[i] = static_cast<std::uint8_t>(i * 4);
    tex->upload(pixels, sizeof(pixels));

    auto* nullTex = dynamic_cast<nullrhi::NullTexture*>(tex.get());
    assert(nullTex != nullptr);
    assert(nullTex->pixelData()[0] == 0);
    assert(nullTex->pixelData()[63] == 252);
    std::cout << "  [PASS] test_null_texture_upload\n";
}

static void test_null_texture_upload_null() {
    nullrhi::NullBackend backend;
    auto tex = backend.createTexture(8, 8, RHITextureFormat::R8);
    tex->upload(nullptr, 64);
    tex->upload(nullptr, 0);
    std::cout << "  [PASS] test_null_texture_upload_null\n";
}

// ============================================================
// NullCommandList: command recording
// ============================================================

static void test_null_command_list_begin_end() {
    nullrhi::NullBackend backend;
    auto cmd = backend.createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->begin();
    assert(nullCmd->began);
    cmd->end();
    assert(nullCmd->ended);

    std::cout << "  [PASS] test_null_command_list_begin_end\n";
}

static void test_null_command_list_set_clear_color() {
    nullrhi::NullBackend backend;
    auto cmd = backend.createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->setClearColor(Vec4(0.1f, 0.2f, 0.3f, 0.4f));
    assert(nullCmd->clearColor.x == 0.1f);
    assert(nullCmd->clearColor.y == 0.2f);
    assert(nullCmd->clearColor.z == 0.3f);
    assert(nullCmd->clearColor.w == 0.4f);

    std::cout << "  [PASS] test_null_command_list_set_clear_color\n";
}

static void test_null_command_list_bind_resources() {
    nullrhi::NullBackend backend;
    auto pipe = backend.createPipeline();
    auto buf = backend.createBuffer(64);
    auto idxBuf = backend.createBuffer(32);
    auto tex = backend.createTexture(4, 4, RHITextureFormat::RGBA8);
    auto samp = backend.createSampler();
    auto cmd = backend.createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->setPipeline(pipe.get());
    cmd->setVertexBuffer(buf.get(), 0);
    cmd->setIndexBuffer(idxBuf.get(), 0);
    cmd->setTexture(tex.get(), 0);
    cmd->setSampler(samp.get(), 0);

    assert(nullCmd->boundPipeline == pipe.get());
    assert(nullCmd->boundVertexBuffer == buf.get());
    assert(nullCmd->boundIndexBuffer == idxBuf.get());
    assert(nullCmd->boundTexture == tex.get());
    assert(nullCmd->boundSampler == samp.get());

    std::cout << "  [PASS] test_null_command_list_bind_resources\n";
}

static void test_null_command_list_draw() {
    nullrhi::NullBackend backend;
    auto cmd = backend.createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->draw(3, 1);
    assert(nullCmd->draws.size() == 1);
    assert(!nullCmd->draws[0].indexed);
    assert(nullCmd->draws[0].count == 3);
    assert(nullCmd->draws[0].instanceCount == 1);

    std::cout << "  [PASS] test_null_command_list_draw\n";
}

static void test_null_command_list_draw_indexed() {
    nullrhi::NullBackend backend;
    auto cmd = backend.createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->drawIndexed(6, 2, 3, 5);
    assert(nullCmd->draws.size() == 1);
    assert(nullCmd->draws[0].indexed);
    assert(nullCmd->draws[0].count == 6);
    assert(nullCmd->draws[0].instanceCount == 2);
    assert(nullCmd->draws[0].firstIndex == 3);
    assert(nullCmd->draws[0].baseVertex == 5);

    std::cout << "  [PASS] test_null_command_list_draw_indexed\n";
}

static void test_null_command_list_multiple_draws() {
    nullrhi::NullBackend backend;
    auto cmd = backend.createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->draw(3, 1);
    cmd->drawIndexed(6, 1, 0, 0);
    cmd->draw(10, 2);
    cmd->drawIndexed(15, 3, 2, 1);

    assert(nullCmd->draws.size() == 4);
    assert(!nullCmd->draws[0].indexed);
    assert(nullCmd->draws[1].indexed);
    assert(!nullCmd->draws[2].indexed);
    assert(nullCmd->draws[3].indexed);

    std::cout << "  [PASS] test_null_command_list_multiple_draws\n";
}

// ============================================================
// NullPipeline: state
// ============================================================

static void test_null_pipeline_state() {
    nullrhi::NullBackend backend;
    auto pipe = backend.createPipeline();
    auto* nullPipe = dynamic_cast<nullrhi::NullPipeline*>(pipe.get());
    assert(nullPipe != nullptr);

    Mat4 vp = Mat4::identity();
    Material mat;
    mat.baseColor = Vec4(1.0f, 0.5f, 0.25f, 1.0f);
    SceneLights lights;

    pipe->setViewProjection(vp);
    pipe->setMaterial(mat);
    pipe->setLighting(lights);

    // Mat4 has no operator==; verify identity element m[0][0] = 1.0
    assert(nullPipe->viewProjection().m[0][0] == vp.m[0][0]);
    assert(nullPipe->material().baseColor.x == 1.0f);
    assert(nullPipe->material().baseColor.y == 0.5f);

    std::cout << "  [PASS] test_null_pipeline_state\n";
}

// ============================================================
// Backend switching: create, render, verify
// ============================================================

static void test_backend_switching_null() {
    // Create a Null backend through the factory, render a full
    // pipeline through it, verify all commands recorded.
    auto backend = createBackend(BackendType::Null);
    assert(backend != nullptr);

    // Create a mesh pipeline
    VertexFormat fmt = defaultMeshVertexFormat();
    auto pipeline = backend->createMeshPipeline(fmt);
    assert(pipeline != nullptr);

    // Pack and upload a mesh
    Mesh mesh;
    mesh.info.name = "triangle";
    Vertex v0; v0.position = {0,0,0}; v0.normal = {0,0,1}; v0.uv = {0,0};
    Vertex v1; v1.position = {1,0,0}; v1.normal = {0,0,1}; v1.uv = {1,0};
    Vertex v2; v2.position = {0.5f,1,0}; v2.normal = {0,0,1}; v2.uv = {0.5f,1};
    mesh.vertices = {v0, v1, v2};
    mesh.indices = {0, 1, 2};

    PackedMeshData meshData;
    assert(meshupload::packMesh(mesh, meshData));

    auto buffers = meshupload::uploadMesh(*backend, meshData);
    assert(buffers.first != nullptr);
    assert(buffers.second != nullptr);

    // Create a texture + sampler
    auto texture = backend->createTexture(4, 4, RHITextureFormat::RGBA8);
    auto sampler = backend->createSampler();
    assert(texture != nullptr && sampler != nullptr);

    // Record a render
    auto cmd = backend->createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->begin();
    cmd->setClearColor(Vec4(0.0f, 0.0f, 0.0f, 1.0f));
    cmd->setPipeline(pipeline.get());
    cmd->setVertexBuffer(buffers.first, 0);
    cmd->setIndexBuffer(buffers.second, 0);
    cmd->setTexture(texture.get(), 0);
    cmd->setSampler(sampler.get(), 0);
    cmd->drawIndexed(meshData.indexCount, 1, 0, 0);
    cmd->end();

    // Verify the recorded commands
    assert(nullCmd->began);
    assert(nullCmd->ended);
    assert(nullCmd->boundPipeline == pipeline.get());
    assert(nullCmd->boundVertexBuffer == buffers.first);
    assert(nullCmd->boundIndexBuffer == buffers.second);
    assert(nullCmd->boundTexture == texture.get());
    assert(nullCmd->boundSampler == sampler.get());
    assert(nullCmd->draws.size() == 1);
    assert(nullCmd->draws[0].indexed);
    assert(nullCmd->draws[0].count == 3);

    // Clean up raw pointers from uploadMesh
    delete buffers.first;
    delete buffers.second;

    std::cout << "  [PASS] test_backend_switching_null\n";
}

static void test_backend_switching_null_texture() {
    // Create a Null backend, upload a texture via TextureUpload,
    // bind it in a command list, verify.
    auto backend = createBackend(BackendType::Null);
    assert(backend != nullptr);

    // Create a texture from fm::Texture
    Texture tex;
    tex.width = 2;
    tex.height = 2;
    tex.format = TextureFormat::RGBA8;
    tex.pixels = {255, 0, 0, 255,  0, 255, 0, 255,
                  0, 0, 255, 255, 255, 255, 0, 255};

    RHITexture* rhiTex = texupload::uploadTexture(*backend, tex);
    assert(rhiTex != nullptr);

    RHISampler* samp = texupload::createSampler(*backend);
    assert(samp != nullptr);

    auto cmd = backend->createCommandList();
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    cmd->setTexture(rhiTex, 0);
    cmd->setSampler(samp, 0);

    assert(nullCmd->boundTexture == rhiTex);
    assert(nullCmd->boundSampler == samp);

    delete rhiTex;
    delete samp;

    std::cout << "  [PASS] test_backend_switching_null_texture\n";
}

static void test_backend_switching_multiple_backends() {
    // Create two independent Null backends and verify they don't
    // share resources.
    auto backend1 = createBackend(BackendType::Null);
    auto backend2 = createBackend(BackendType::Null);
    assert(backend1 != nullptr);
    assert(backend2 != nullptr);
    assert(backend1 != backend2);

    auto buf1 = backend1->createBuffer(100);
    auto buf2 = backend2->createBuffer(200);
    assert(buf1->size() == 100);
    assert(buf2->size() == 200);

    auto* nullBuf1 = dynamic_cast<nullrhi::NullBuffer*>(buf1.get());
    auto* nullBuf2 = dynamic_cast<nullrhi::NullBuffer*>(buf2.get());
    assert(nullBuf1 != nullptr);
    assert(nullBuf2 != nullptr);
    assert(nullBuf1 != nullBuf2);

    std::cout << "  [PASS] test_backend_switching_multiple_backends\n";
}

// ============================================================
// Runner
// ============================================================

int main() {
    std::cout << "=== Step 26d: RHI Backend Switching + Null Backend Tests ===\n\n";

    // BackendType enum
    test_backend_type_values();

    // Factory
    test_create_backend_null();
    test_create_backend_webgpu_unavailable();
    test_create_backend_vulkan_unavailable();
    test_create_backend_opengl_unavailable();

    // NullBackend resource creation
    test_null_backend_create_buffer();
    test_null_backend_create_texture();
    test_null_backend_create_sampler();
    test_null_backend_create_pipeline();
    test_null_backend_create_mesh_pipeline();
    test_null_backend_create_command_list();

    // NullBuffer
    test_null_buffer_upload();
    test_null_buffer_upload_offset();
    test_null_buffer_upload_null();
    test_null_buffer_upload_overflow();
    test_null_buffer_map();

    // NullTexture
    test_null_texture_upload();
    test_null_texture_upload_null();

    // NullCommandList
    test_null_command_list_begin_end();
    test_null_command_list_set_clear_color();
    test_null_command_list_bind_resources();
    test_null_command_list_draw();
    test_null_command_list_draw_indexed();
    test_null_command_list_multiple_draws();

    // NullPipeline
    test_null_pipeline_state();

    // Backend switching
    test_backend_switching_null();
    test_backend_switching_null_texture();
    test_backend_switching_multiple_backends();

    std::cout << "\n=== All RHI Backend Switching tests passed! ===\n";
    return 0;
}
