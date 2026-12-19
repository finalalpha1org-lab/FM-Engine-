// FM Engine — Step 26b: RHI Mesh Upload tests.
//
// Covers:
//   VertexFormat: add() stride builder, isValid(), attribute descriptors
//   VertexAttribute enum and VertexAttributeDesc layout
//   MeshUpload: packMesh (vertex + index packing), PackedMeshData validity
//   uploadMesh: creates RHIBuffer pair and uploads data
//   Mock RHI device: createBuffer, buffer upload, createMeshPipeline,
//                   setIndexBuffer, drawIndexed contract
//   Full integration: Mesh → pack → upload → draw call

#include "rhi/RHI.h"
#include "shared/Mesh.h"
#include "shared/MeshUpload.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace fm;

// ============================================================
// Mock RHI implementation for contract testing
// ============================================================

struct MockBuffer : public RHIBuffer {
    std::vector<std::uint8_t> data;
    bool uploaded = false;
    std::size_t uploadSize = 0;
    std::size_t uploadOffset = 0;

    MockBuffer(std::size_t size) : data(size, 0) {}

    void upload(const void* src, std::size_t size,
                std::size_t offset = 0) override {
        if (!src || size == 0 || offset + size > data.size())
            return;
        std::memcpy(data.data() + offset, src, size);
        uploaded = true;
        uploadSize = size;
        uploadOffset = offset;
    }

    std::size_t size() const override { return data.size(); }
    void* map() override { return data.data(); }
    void unmap() override {}
};

struct MockShader : public RShader {
    bool isValid() const override { return true; }
};

struct MockPipeline : public RHIPipeline {
    bool isValid() const override { return true; }
    bool isComputePipeline() const override { return isComputePipeline_; }
    void setViewProjection(const Mat4&) override {}
    void setMaterial(const Material&) override {}
    void setLighting(const SceneLights&) override {}
    void setPostProcessParams(const PostProcessParams&) override {}
    bool isComputePipeline_ = false;
};

struct MockCommandList : public RHICommandList {
    RHIBuffer* vertexBuffer = nullptr;
    RHIBuffer* indexBuffer = nullptr;
    std::uint32_t indexSlot = 0;
    bool drawIndexedCalled = false;
    std::uint32_t drawIndexCount = 0;
    std::uint32_t drawInstanceCount = 0;
    std::uint32_t drawFirstIndex = 0;
    std::int32_t drawBaseVertex = 0;

    void begin() override {}
    void end() override {}
    void setClearColor(const Vec4&) override {}
    void setViewport(float, float, float, float) override {}
    void setScissor(int, int, int, int) override {}
    void setRenderTarget(RHIRenderTarget*) override {}
    void setPipeline(RHIPipeline*) override {}
    void setVertexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override {
        vertexBuffer = buffer;
    }
    void setIndexBuffer(RHIBuffer* buffer, std::uint32_t slot = 0) override {
        indexBuffer = buffer;
        indexSlot = slot;
    }
    void setTexture(RHITexture*, std::uint32_t) override {}
    void setSampler(RHISampler*, std::uint32_t) override {}
    void setComputeBuffer(RHIBuffer*, std::uint32_t) override {}
    void setComputeTexture(RHITexture*, std::uint32_t) override {}
    void draw(std::uint32_t vertexCount,
              std::uint32_t instanceCount = 1) override {}
    void drawIndexed(std::uint32_t indexCount,
                     std::uint32_t instanceCount = 1,
                     std::uint32_t firstIndex = 0,
                     std::int32_t baseVertex = 0) override {
        drawIndexedCalled = true;
        drawIndexCount = indexCount;
        drawInstanceCount = instanceCount;
        drawFirstIndex = firstIndex;
        drawBaseVertex = baseVertex;
    }
    void dispatch(std::uint32_t, std::uint32_t = 1, std::uint32_t = 1) override {}
};

struct MockDevice : public RHIDevice {
    std::vector<std::unique_ptr<RHIBuffer>> buffers;
    std::vector<std::unique_ptr<RHIPipeline>> pipelines;
    std::vector<std::unique_ptr<RHICommandList>> commandLists;
    std::size_t bufferCreateCount = 0;
    std::size_t pipelineCreateCount = 0;
    VertexFormat lastPipelineFormat;

    std::unique_ptr<RHIBuffer> createBuffer(std::size_t size) override {
        ++bufferCreateCount;
        auto buf = std::make_unique<MockBuffer>(size);
        buffers.push_back(std::move(buf));
        return std::move(buffers.back());
    }

    std::unique_ptr<RShader> createShader() override {
        return std::make_unique<MockShader>();
    }

    std::unique_ptr<RHIPipeline> createPipeline() override {
        ++pipelineCreateCount;
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createMeshPipeline(
        const VertexFormat& format) override {
        ++pipelineCreateCount;
        lastPipelineFormat = format;
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIRenderTarget> createRenderTarget(
        int, int, const GBufferLayout&) override {
        return nullptr;
    }

    std::unique_ptr<RHIPipeline> createGBufferPipeline(
        const VertexFormat&) override {
        ++pipelineCreateCount;
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createLightingPipeline() override {
        ++pipelineCreateCount;
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createPostProcessPipeline() override {
        ++pipelineCreateCount;
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createComputePipeline() override {
        ++pipelineCreateCount;
        auto p = std::make_unique<MockPipeline>();
        p->isComputePipeline_ = true;
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIRenderTarget> createColorRenderTarget(
        int, int, RHITextureFormat, bool) override {
        return nullptr;
    }

    std::unique_ptr<RHICommandList> createCommandList() override {
        auto cmd = std::make_unique<MockCommandList>();
        commandLists.push_back(std::move(cmd));
        return std::move(commandLists.back());
    }

    std::unique_ptr<RHITexture> createTexture(int, int,
                                              RHITextureFormat) override {
        return nullptr;
    }

    std::unique_ptr<RHISampler> createSampler() override {
        return nullptr;
    }
};

// ============================================================
// VertexFormat contract
// ============================================================

static void test_vertex_format_empty_invalid() {
    VertexFormat fmt;
    assert(fmt.stride == 0);
    assert(fmt.attributes.empty());
    assert(!fmt.isValid());
    std::cout << "  [PASS] test_vertex_format_empty_invalid\n";
}

static void test_vertex_format_position_only() {
    VertexFormat fmt;
    fmt.add(VertexAttribute::Position, 0);
    assert(fmt.stride == 12);
    assert(fmt.attributes.size() == 1);
    assert(fmt.attributes[0].semantic == VertexAttribute::Position);
    assert(fmt.attributes[0].offset == 0);
    assert(fmt.attributes[0].shaderLocation == 0);
    assert(fmt.isValid());
    std::cout << "  [PASS] test_vertex_format_position_only\n";
}

static void test_vertex_format_full_mesh() {
    VertexFormat fmt;
    fmt.add(VertexAttribute::Position, 0);
    fmt.add(VertexAttribute::Normal, 1);
    fmt.add(VertexAttribute::UV, 2);
    // Position(12) + Normal(12) + UV(8) = 32
    assert(fmt.stride == 32);
    assert(fmt.attributes.size() == 3);

    assert(fmt.attributes[0].offset == 0);      // position
    assert(fmt.attributes[1].offset == 12);     // normal
    assert(fmt.attributes[2].offset == 24);     // uv

    assert(fmt.attributes[0].shaderLocation == 0);
    assert(fmt.attributes[1].shaderLocation == 1);
    assert(fmt.attributes[2].shaderLocation == 2);

    assert(fmt.attributes[0].semantic == VertexAttribute::Position);
    assert(fmt.attributes[1].semantic == VertexAttribute::Normal);
    assert(fmt.attributes[2].semantic == VertexAttribute::UV);

    assert(fmt.isValid());
    std::cout << "  [PASS] test_vertex_format_full_mesh\n";
}

static void test_vertex_format_duplicate_attribute() {
    VertexFormat fmt;
    fmt.add(VertexAttribute::Position, 0);
    fmt.add(VertexAttribute::Position, 1);
    assert(fmt.stride == 24);
    assert(fmt.attributes.size() == 2);
    assert(fmt.isValid());
    std::cout << "  [PASS] test_vertex_format_duplicate_attribute\n";
}

static void test_default_mesh_vertex_format() {
    VertexFormat fmt = defaultMeshVertexFormat();
    assert(fmt.isValid());
    assert(fmt.stride == 32);
    assert(fmt.attributes.size() == 3);
    assert(fmt.attributes[0].semantic == VertexAttribute::Position);
    assert(fmt.attributes[1].semantic == VertexAttribute::Normal);
    assert(fmt.attributes[2].semantic == VertexAttribute::UV);
    std::cout << "  [PASS] test_default_mesh_vertex_format\n";
}

// ============================================================
// PackedMeshData + packMesh
// ============================================================

static void make_triangle_mesh(fm::Mesh& mesh) {
    mesh.info.name = "triangle";

    fm::Vertex v0;
    v0.position = {0.0f, 0.0f, 0.0f};
    v0.normal   = {0.0f, 0.0f, 1.0f};
    v0.uv       = {0.0f, 0.0f};

    fm::Vertex v1;
    v1.position = {1.0f, 0.0f, 0.0f};
    v1.normal   = {0.0f, 0.0f, 1.0f};
    v1.uv       = {1.0f, 0.0f};

    fm::Vertex v2;
    v2.position = {0.5f, 1.0f, 0.0f};
    v2.normal   = {0.0f, 0.0f, 1.0f};
    v2.uv       = {0.5f, 1.0f};

    mesh.vertices = {v0, v1, v2};
    mesh.indices  = {0, 1, 2};
}

static void test_pack_mesh_full_format() {
    fm::Mesh mesh;
    make_triangle_mesh(mesh);

    PackedMeshData out;
    bool ok = meshupload::packMesh(mesh, out);
    assert(ok);
    assert(out.isValid());
    assert(out.vertexCount == 3);
    assert(out.indexCount == 3);
    assert(out.format.stride == 32);
    assert(out.format.attributes.size() == 3);

    assert(out.vertexData.size() == 96);  // 3 * 32
    assert(out.indexData.size() == 12);   // 3 * 4

    float* p = reinterpret_cast<float*>(out.vertexData.data());
    assert(p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f);
    assert(p[3] == 0.0f && p[4] == 0.0f && p[5] == 1.0f);
    assert(p[6] == 0.0f && p[7] == 0.0f);

    float* p2 = reinterpret_cast<float*>(out.vertexData.data() + 32);
    assert(p2[0] == 1.0f && p2[1] == 0.0f && p2[2] == 0.0f);

    std::uint32_t* idx = reinterpret_cast<std::uint32_t*>(out.indexData.data());
    assert(idx[0] == 0 && idx[1] == 1 && idx[2] == 2);

    std::cout << "  [PASS] test_pack_mesh_full_format\n";
}

static void test_pack_mesh_position_only_format() {
    fm::Mesh mesh;
    make_triangle_mesh(mesh);

    VertexFormat fmt;
    fmt.add(VertexAttribute::Position, 0);

    PackedMeshData out;
    bool ok = meshupload::packMesh(mesh, fmt, out);
    assert(ok);
    assert(out.isValid());
    assert(out.format.stride == 12);
    assert(out.vertexData.size() == 36);  // 3 * 12
    assert(out.indexData.size() == 12);

    float* p = reinterpret_cast<float*>(out.vertexData.data());
    assert(p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f);
    assert(p[3] == 1.0f && p[4] == 0.0f && p[5] == 0.0f);

    std::cout << "  [PASS] test_pack_mesh_position_only_format\n";
}

static void test_pack_mesh_empty_mesh() {
    fm::Mesh mesh;
    PackedMeshData out;
    bool ok = meshupload::packMesh(mesh, out);
    assert(!ok);
    assert(!out.isValid());
    std::cout << "  [PASS] test_pack_mesh_empty_mesh\n";
}

static void test_pack_mesh_invalid_format() {
    fm::Mesh mesh;
    make_triangle_mesh(mesh);

    VertexFormat empty;
    PackedMeshData out;
    bool ok = meshupload::packMesh(mesh, empty, out);
    assert(!ok);
    assert(!out.isValid());
    std::cout << "  [PASS] test_pack_mesh_invalid_format\n";
}

static void test_pack_mesh_vertex_only_no_indices() {
    fm::Mesh mesh;
    mesh.info.name = "vertices_no_indices";
    fm::Vertex v0;
    v0.position = {0, 0, 0};
    v0.normal   = {0, 0, 1};
    v0.uv       = {0, 0};
    mesh.vertices = {v0};
    // No indices → mesh.isValid() is false → packMesh returns false
    PackedMeshData out;
    bool ok = meshupload::packMesh(mesh, out);
    assert(!ok);
    assert(!out.isValid());
    std::cout << "  [PASS] test_pack_mesh_vertex_only_no_indices\n";
}

// ============================================================
// uploadMesh with mock device
// ============================================================

static void test_upload_mesh_creates_buffers() {
    fm::Mesh mesh;
    make_triangle_mesh(mesh);

    PackedMeshData data;
    assert(meshupload::packMesh(mesh, data));

    MockDevice device;
    auto result = meshupload::uploadMesh(device, data);
    RHIBuffer* vb = result.first;
    RHIBuffer* ib = result.second;
    assert(vb != nullptr);
    assert(ib != nullptr);
    assert(vb != ib);
    assert(device.bufferCreateCount == 2);

    auto* mockVb = dynamic_cast<MockBuffer*>(vb);
    assert(mockVb != nullptr);
    assert(mockVb->uploaded);
    assert(mockVb->data.size() == data.vertexData.size());

    auto* mockIb = dynamic_cast<MockBuffer*>(ib);
    assert(mockIb != nullptr);
    assert(mockIb->uploaded);
    assert(mockIb->data.size() == data.indexData.size());

    delete vb;
    delete ib;

    std::cout << "  [PASS] test_upload_mesh_creates_buffers\n";
}

static void test_upload_mesh_invalid_data() {
    MockDevice device;
    PackedMeshData empty;
    auto result = meshupload::uploadMesh(device, empty);
    assert(result.first == nullptr);
    assert(result.second == nullptr);
    assert(device.bufferCreateCount == 0);
    std::cout << "  [PASS] test_upload_mesh_invalid_data\n";
}

// ============================================================
// Mock device: createMeshPipeline + draw call integration
// ============================================================

static void test_create_mesh_pipeline_with_format() {
    MockDevice device;
    VertexFormat fmt = defaultMeshVertexFormat();
    auto pipeline = device.createMeshPipeline(fmt);
    assert(pipeline != nullptr);
    assert(pipeline->isValid());
    assert(device.pipelineCreateCount == 1);
    assert(device.lastPipelineFormat.stride == 32);
    assert(device.lastPipelineFormat.attributes.size() == 3);

    std::cout << "  [PASS] test_create_mesh_pipeline_with_format\n";
}

static void test_full_draw_indexed_pipeline() {
    MockDevice device;

    // 1. Create a mesh pipeline with default format
    VertexFormat fmt = defaultMeshVertexFormat();
    auto pipeline = device.createMeshPipeline(fmt);
    assert(pipeline != nullptr);

    // 2. Pack and upload a mesh
    fm::Mesh mesh;
    make_triangle_mesh(mesh);
    PackedMeshData data;
    assert(meshupload::packMesh(mesh, data));

    auto buffers = meshupload::uploadMesh(device, data);
    RHIBuffer* vb = buffers.first;
    RHIBuffer* ib = buffers.second;
    assert(vb != nullptr && ib != nullptr);

    // 3. Create command list, set buffers, draw
    auto cmd = device.createCommandList();
    assert(cmd != nullptr);
    auto* mockCmd = dynamic_cast<MockCommandList*>(cmd.get());
    assert(mockCmd != nullptr);

    cmd->setVertexBuffer(vb, 0);
    cmd->setIndexBuffer(ib, 0);
    cmd->drawIndexed(data.indexCount, 1, 0, 0);

    assert(mockCmd->vertexBuffer == vb);
    assert(mockCmd->indexBuffer == ib);
    assert(mockCmd->drawIndexedCalled);
    assert(mockCmd->drawIndexCount == 3);
    assert(mockCmd->drawInstanceCount == 1);
    assert(mockCmd->drawFirstIndex == 0);
    assert(mockCmd->drawBaseVertex == 0);

    delete vb;
    delete ib;

    std::cout << "  [PASS] test_full_draw_indexed_pipeline\n";
}

static void test_draw_indexed_with_offsets() {
    MockDevice device;
    auto cmd = device.createCommandList();
    assert(cmd != nullptr);
    auto* mockCmd = dynamic_cast<MockCommandList*>(cmd.get());
    assert(mockCmd != nullptr);

    cmd->drawIndexed(6, 3, 4, 5);
    assert(mockCmd->drawIndexedCalled);
    assert(mockCmd->drawIndexCount == 6);
    assert(mockCmd->drawInstanceCount == 3);
    assert(mockCmd->drawFirstIndex == 4);
    assert(mockCmd->drawBaseVertex == 5);

    std::cout << "  [PASS] test_draw_indexed_with_offsets\n";
}

// ============================================================
// Integration: full mesh-upload pipeline
// ============================================================

static void test_full_mesh_upload_pipeline() {
    fm::Mesh mesh;
    make_triangle_mesh(mesh);

    PackedMeshData data;
    assert(meshupload::packMesh(mesh, data));
    assert(data.isValid());

    VertexFormat expected = defaultMeshVertexFormat();
    assert(data.format.stride == expected.stride);
    assert(data.format.attributes.size() == expected.attributes.size());
    for (std::size_t i = 0; i < expected.attributes.size(); ++i) {
        assert(data.format.attributes[i].semantic == expected.attributes[i].semantic);
        assert(data.format.attributes[i].offset == expected.attributes[i].offset);
        assert(data.format.attributes[i].shaderLocation ==
               expected.attributes[i].shaderLocation);
    }

    assert(data.vertexCount == mesh.vertices.size());
    assert(data.indexCount == mesh.indices.size());

    std::cout << "  [PASS] test_full_mesh_upload_pipeline\n";
}

static void test_mesh_with_multiple_triangles() {
    fm::Mesh mesh;
    mesh.info.name = "quad";

    fm::Vertex v0{}; v0.position = {0,0,0}; v0.normal = {0,0,1}; v0.uv = {0,0};
    fm::Vertex v1{}; v1.position = {1,0,0}; v1.normal = {0,0,1}; v1.uv = {1,0};
    fm::Vertex v2{}; v2.position = {1,1,0}; v2.normal = {0,0,1}; v2.uv = {1,1};
    fm::Vertex v3{}; v3.position = {0,1,0}; v3.normal = {0,0,1}; v3.uv = {0,1};

    mesh.vertices = {v0, v1, v2, v3};
    mesh.indices  = {0, 1, 2,  0, 2, 3};

    PackedMeshData data;
    assert(meshupload::packMesh(mesh, data));
    assert(data.vertexCount == 4);
    assert(data.indexCount == 6);
    assert(data.vertexData.size() == 4 * 32);
    assert(data.indexData.size() == 6 * 4);

    float* p3 = reinterpret_cast<float*>(data.vertexData.data() + 3 * 32);
    assert(p3[6] == 0.0f);  // u
    assert(p3[7] == 1.0f);  // v

    std::uint32_t* idx = reinterpret_cast<std::uint32_t*>(data.indexData.data());
    assert(idx[3] == 0);
    assert(idx[4] == 2);
    assert(idx[5] == 3);

    std::cout << "  [PASS] test_mesh_with_multiple_triangles\n";
}

// ============================================================
// Runner
// ============================================================

int main() {
    std::cout << "=== Step 26b: RHI Mesh Upload Tests ===\n\n";

    // VertexFormat
    test_vertex_format_empty_invalid();
    test_vertex_format_position_only();
    test_vertex_format_full_mesh();
    test_vertex_format_duplicate_attribute();
    test_default_mesh_vertex_format();

    // PackedMeshData + packMesh
    test_pack_mesh_full_format();
    test_pack_mesh_position_only_format();
    test_pack_mesh_empty_mesh();
    test_pack_mesh_invalid_format();
    test_pack_mesh_vertex_only_no_indices();

    // uploadMesh
    test_upload_mesh_creates_buffers();
    test_upload_mesh_invalid_data();

    // Mock device: pipeline + draw
    test_create_mesh_pipeline_with_format();
    test_full_draw_indexed_pipeline();
    test_draw_indexed_with_offsets();

    // Integration
    test_full_mesh_upload_pipeline();
    test_mesh_with_multiple_triangles();

    std::cout << "\n=== All RHI Mesh Upload tests passed! ===\n";
    return 0;
}
