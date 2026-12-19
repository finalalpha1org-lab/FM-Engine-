// ============================================================================
// FM Engine — Step 18l: Instanced Rendering tests
// ----------------------------------------------------------------------------
// Covers:
//   packInstanceBuffer: byte layout, stride, matrix + tint packing
//   InstancedRenderer: unculled instanced draw (draw + drawIndexed)
//     records the correct instanceCount on the Null command list
//   Per-instance frustum culling: only visible instances are drawn
//   Quick group reject: an item whose group bounds miss the frustum is
//     skipped entirely
//   hasBounds=false: draws every instance without culling
// ============================================================================

#include "rendering/InstancedRenderer.h"
#include "rendering/Frustum.h"
#include "rhi/null/NullBackend.h"
#include "shared/MeshUpload.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <vector>

using namespace fm;

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; \
    std::printf("FAIL: %s\n", m); } } while (0)

// Camera at origin looking -Z: view = identity, viewProjection = proj.
static Mat4 testViewProjection() {
    Mat4 proj = Mat4::perspective(90.0f * 3.14159265f / 180.0f, 1.0f,
                                  0.1f, 100.0f);
    return proj;  // view is identity
}

// ============================================================
// packInstanceBuffer
// ============================================================

static void test_pack_instance_buffer() {
    CHECK(kInstanceStride == 80, "instance stride is 80 bytes");

    std::vector<InstanceData> instances(3);
    // Identity matrix + red tint for all three.
    for (auto& inst : instances) {
        inst.worldMatrix = Mat4::identity();
        inst.color = Vec4(1.0f, 0.0f, 0.0f, 1.0f);
    }

    auto bytes = packInstanceBuffer(instances);
    CHECK(bytes.size() == 3 * 80, "packed buffer size");

    // First instance: identity matrix (m[0][0] = 1.0f) then red tint.
    float m00 = *reinterpret_cast<const float*>(bytes.data() + 0);
    CHECK(std::abs(m00 - 1.0f) < 1e-6f, "packed matrix m[0][0] == 1.0");
    float r = *reinterpret_cast<const float*>(bytes.data() + 64);
    CHECK(std::abs(r - 1.0f) < 1e-6f, "packed tint R == 1.0");
    float g = *reinterpret_cast<const float*>(bytes.data() + 68);
    CHECK(std::abs(g - 0.0f) < 1e-6f, "packed tint G == 0.0");

    // Second instance starts at offset 80.
    float m00b = *reinterpret_cast<const float*>(bytes.data() + 80);
    CHECK(std::abs(m00b - 1.0f) < 1e-6f, "second instance matrix m[0][0]");
    std::cout << "  [PASS] test_pack_instance_buffer\n";
}

// ============================================================
// Helpers: build a Null backend + geometry + pipeline + command list
// ============================================================

struct NullSetup {
    nullrhi::NullBackend dev;
    std::unique_ptr<RHIBuffer> geometry;
    std::unique_ptr<RHIBuffer> indexBuffer;
    std::unique_ptr<RHIPipeline> pipeline;
    std::unique_ptr<RHICommandList> cmd;

    NullSetup() {
        // A tiny vertex buffer (3 vertices) + a 3-index index buffer.
        geometry = dev.createBuffer(3 * 12);  // 3 vec3 positions
        float verts[9] = {-1, -1, 0, 1, -1, 0, 0, 1, 0};
        geometry->upload(verts, sizeof(verts));

        indexBuffer = dev.createBuffer(3 * 4);
        std::uint32_t indices[3] = {0, 1, 2};
        indexBuffer->upload(indices, sizeof(indices));

        pipeline = dev.createGBufferPipeline(defaultMeshVertexFormat());
        cmd = dev.createCommandList();
    }

    // Records a non-indexed instanced draw and returns the record.
    const nullrhi::NullCommandList::DrawRecord& drawAt(std::size_t i) const {
        return static_cast<nullrhi::NullCommandList*>(cmd.get())->draws[i];
    }
    std::size_t drawCount() const {
        return static_cast<nullrhi::NullCommandList*>(cmd.get())->draws.size();
    }
};

// ============================================================
// Unculled instanced draw
// ============================================================

static void test_instanced_draw_no_cull() {
    NullSetup s;
    InstancedRenderer renderer(s.dev);

    InstancedDrawItem item;
    item.geometry = s.geometry.get();
    item.vertexCount = 3;
    item.pipeline = s.pipeline.get();
    item.hasBounds = false;  // no culling

    // 5 instances, all drawn.
    for (int i = 0; i < 5; ++i) {
        InstanceData inst;
        inst.worldMatrix = Mat4::translation(Vec3(0.0f, 0.0f, -5.0f));
        item.instances.push_back(inst);
    }

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    s.cmd->begin();
    renderer.render(*s.cmd, {item}, testViewProjection(), frustum);
    s.cmd->end();

    CHECK(s.drawCount() == 1, "one draw recorded");
    CHECK(s.drawAt(0).instanceCount == 5, "instanceCount == 5 (no cull)");
    CHECK(!s.drawAt(0).indexed, "non-indexed draw");
    std::cout << "  [PASS] test_instanced_draw_no_cull\n";
}

// ============================================================
// Indexed instanced draw
// ============================================================

static void test_instanced_draw_indexed() {
    NullSetup s;
    InstancedRenderer renderer(s.dev);

    InstancedDrawItem item;
    item.geometry = s.geometry.get();
    item.indexBuffer = s.indexBuffer.get();
    item.indexCount = 3;
    item.pipeline = s.pipeline.get();
    item.hasBounds = false;

    for (int i = 0; i < 4; ++i) {
        InstanceData inst;
        inst.worldMatrix = Mat4::translation(Vec3(0.0f, 0.0f, -5.0f));
        item.instances.push_back(inst);
    }

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    s.cmd->begin();
    renderer.render(*s.cmd, {item}, testViewProjection(), frustum);
    s.cmd->end();

    CHECK(s.drawCount() == 1, "one draw recorded");
    CHECK(s.drawAt(0).indexed, "indexed draw");
    CHECK(s.drawAt(0).instanceCount == 4, "indexed instanceCount == 4");
    std::cout << "  [PASS] test_instanced_draw_indexed\n";
}

// ============================================================
// Per-instance frustum culling
// ============================================================

static void test_instanced_per_instance_cull() {
    NullSetup s;
    InstancedRenderer renderer(s.dev);

    InstancedDrawItem item;
    item.geometry = s.geometry.get();
    item.vertexCount = 3;
    item.pipeline = s.pipeline.get();
    item.hasBounds = true;

    // 5 instances: 3 in front (z=-5..-7, visible), 2 behind (z=+5,+10,
    // culled by the frustum).
    const float zVisible[3] = {-5.0f, -6.0f, -7.0f};
    for (float z : zVisible) {
        InstanceData inst;
        inst.worldMatrix = Mat4::translation(Vec3(0.0f, 0.0f, z));
        inst.bounds = AABB(Vec3(-1, -1, z - 1), Vec3(1, 1, z + 1));
        item.instances.push_back(inst);
    }
    for (float z : {5.0f, 10.0f}) {
        InstanceData inst;
        inst.worldMatrix = Mat4::translation(Vec3(0.0f, 0.0f, z));
        inst.bounds = AABB(Vec3(-1, -1, z - 1), Vec3(1, 1, z + 1));
        item.instances.push_back(inst);
    }
    // Group bounds = union of all.
    item.groupBounds = AABB(Vec3(-1, -1, -8), Vec3(1, 1, 11));

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    s.cmd->begin();
    renderer.render(*s.cmd, {item}, testViewProjection(), frustum);
    s.cmd->end();

    CHECK(s.drawCount() == 1, "one draw recorded");
    CHECK(s.drawAt(0).instanceCount == 3, "only 3 visible instances drawn");
    std::cout << "  [PASS] test_instanced_per_instance_cull\n";
}

// ============================================================
// Quick group reject
// ============================================================

static void test_instanced_group_reject() {
    NullSetup s;
    InstancedRenderer renderer(s.dev);

    InstancedDrawItem item;
    item.geometry = s.geometry.get();
    item.vertexCount = 3;
    item.pipeline = s.pipeline.get();
    item.hasBounds = true;

    // All instances far off to the side (outside the frustum).
    for (int i = 0; i < 4; ++i) {
        InstanceData inst;
        inst.worldMatrix = Mat4::translation(Vec3(50.0f, 0.0f, -5.0f));
        inst.bounds = AABB(Vec3(49, -1, -6), Vec3(51, 1, -4));
        item.instances.push_back(inst);
    }
    item.groupBounds = AABB(Vec3(49, -1, -6), Vec3(51, 1, -4));

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    s.cmd->begin();
    renderer.render(*s.cmd, {item}, testViewProjection(), frustum);
    s.cmd->end();

    CHECK(s.drawCount() == 0, "group-rejected item draws nothing");
    std::cout << "  [PASS] test_instanced_group_reject\n";
}

// ============================================================
// Multiple items
// ============================================================

static void test_instanced_multiple_items() {
    NullSetup s;
    InstancedRenderer renderer(s.dev);

    InstancedDrawItem a, b;
    a.geometry = s.geometry.get();
    a.vertexCount = 3;
    a.pipeline = s.pipeline.get();
    a.hasBounds = false;
    for (int i = 0; i < 3; ++i) {
        InstanceData inst;
        inst.worldMatrix = Mat4::translation(Vec3(0, 0, -5));
        a.instances.push_back(inst);
    }

    b.geometry = s.geometry.get();
    b.vertexCount = 3;
    b.pipeline = s.pipeline.get();
    b.hasBounds = false;
    for (int i = 0; i < 2; ++i) {
        InstanceData inst;
        inst.worldMatrix = Mat4::translation(Vec3(0, 0, -6));
        b.instances.push_back(inst);
    }

    Frustum frustum;
    frustum.extractFromViewProjection(testViewProjection());

    s.cmd->begin();
    renderer.render(*s.cmd, {a, b}, testViewProjection(), frustum);
    s.cmd->end();

    CHECK(s.drawCount() == 2, "two items -> two draws");
    CHECK(s.drawAt(0).instanceCount == 3, "item a instanceCount == 3");
    CHECK(s.drawAt(1).instanceCount == 2, "item b instanceCount == 2");
    std::cout << "  [PASS] test_instanced_multiple_items\n";
}

// ============================================================
// Main
// ============================================================

int main() {
    std::cout << "== Instanced Rendering (18l) tests ==\n";
    test_pack_instance_buffer();
    test_instanced_draw_no_cull();
    test_instanced_draw_indexed();
    test_instanced_per_instance_cull();
    test_instanced_group_reject();
    test_instanced_multiple_items();

    std::cout << "\nInstanced rendering tests: " << gPass << " passed, "
              << gFail << " failed.\n";
    return gFail == 0 ? 0 : 1;
}
