// ============================================================================
// FM Engine — GPU-Driven Rendering & Indirect Draw Tests (Option X)
// ============================================================================
#include "rendering/GPUDrivenRenderer.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _d = fabsf((float)(a) - (float)(b)); \
    if (_d < eps) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s ~= %s (line %d, diff %.4f)\n", #a, #b, __LINE__, _d); } \
} while(0)

// --- GPUObjectData ---

void testObjectData() {
    GPUObjectData obj;
    CHECK(obj.meshId == 0);
    CHECK(obj.materialId == 0);
    CHECK(obj.objectId == 0);
    CHECK_NEAR(obj.depth, 0.0f, 1e-5f);
    CHECK(obj.enabled == true);

    obj.meshId = 5;
    obj.materialId = 10;
    obj.objectId = 42;
    obj.depth = 100.0f;
    CHECK(obj.meshId == 5);
    CHECK(obj.materialId == 10);
    CHECK(obj.objectId == 42);
    CHECK_NEAR(obj.depth, 100.0f, 1e-5f);
}

// --- DrawCommand ---

void testDrawCommand() {
    DrawCommand cmd;
    CHECK(cmd.indexCount == 0);
    CHECK(cmd.instanceCount == 1);
    CHECK(cmd.baseVertex == 0);
    CHECK(cmd.firstInstance == 0);
    CHECK(cmd.objectIndex == 0);

    cmd.indexCount = 36;
    cmd.instanceCount = 5;
    cmd.baseVertex = 10;
    cmd.firstInstance = 2;
    cmd.objectIndex = 7;
    cmd.meshId = 3;
    cmd.materialId = 9;
    CHECK(cmd.indexCount == 36);
    CHECK(cmd.instanceCount == 5);
    CHECK(cmd.baseVertex == 10);
    CHECK(cmd.firstInstance == 2);
    CHECK(cmd.objectIndex == 7);
    CHECK(cmd.meshId == 3);
    CHECK(cmd.materialId == 9);
}

// --- IndirectDrawBuffer ---

void testDrawBuffer() {
    IndirectDrawBuffer buffer;
    CHECK(buffer.empty());
    CHECK(buffer.size() == 0);

    DrawCommand cmd1;
    cmd1.meshId = 1;
    buffer.append(cmd1);
    CHECK(buffer.size() == 1);
    CHECK(buffer.empty() == false);

    DrawCommand cmd2;
    cmd2.meshId = 2;
    buffer.append(cmd2);
    CHECK(buffer.size() == 2);
    CHECK(buffer.get(0).meshId == 1);
    CHECK(buffer.get(1).meshId == 2);

    buffer.clear();
    CHECK(buffer.empty());
    CHECK(buffer.size() == 0);
}

// --- GPUCullingPass ---

void testCulling() {
    GPUCullingPass pass;

    // Create a frustum that covers a region around origin
    Frustum frustum;
    // Use identity view matrix — frustum covers a default region
    frustum.extractFromViewProjection(Mat4::identity());

    // Create objects: some inside, some outside
    std::vector<GPUObjectData> objects;

    GPUObjectData inside;
    inside.meshId = 1;
    inside.materialId = 1;
    inside.aabbMin = Vec3(-1.0f, -1.0f, -1.0f);
    inside.aabbMax = Vec3(1.0f, 1.0f, 1.0f);
    inside.enabled = true;
    objects.push_back(inside);

    GPUObjectData outside;
    outside.meshId = 2;
    outside.materialId = 2;
    outside.aabbMin = Vec3(1000.0f, 1000.0f, 1000.0f);
    outside.aabbMax = Vec3(1002.0f, 1002.0f, 1002.0f);
    outside.enabled = true;
    objects.push_back(outside);

    GPUObjectData disabled;
    disabled.meshId = 3;
    disabled.materialId = 3;
    disabled.aabbMin = Vec3(-1.0f, -1.0f, -1.0f);
    disabled.aabbMax = Vec3(1.0f, 1.0f, 1.0f);
    disabled.enabled = false;
    objects.push_back(disabled);

    IndirectDrawBuffer outBuffer;
    std::size_t visible = pass.cull(objects, frustum, outBuffer);

    // Only the first object should be visible (inside frustum, enabled)
    CHECK(visible == 1);
    CHECK(outBuffer.size() == 1);
    if (outBuffer.size() == 1) {
        CHECK(outBuffer.get(0).meshId == 1);
        CHECK(outBuffer.get(0).materialId == 1);
        CHECK(outBuffer.get(0).objectIndex == 0);
    }

    // All objects outside frustum → none visible
    std::vector<GPUObjectData> farObjects;
    GPUObjectData far;
    far.aabbMin = Vec3(10000.0f, 10000.0f, 10000.0f);
    far.aabbMax = Vec3(10002.0f, 10002.0f, 10002.0f);
    farObjects.push_back(far);

    IndirectDrawBuffer emptyBuffer;
    std::size_t noneVisible = pass.cull(farObjects, frustum, emptyBuffer);
    CHECK(noneVisible == 0);
    CHECK(emptyBuffer.empty());

    // Empty objects → empty buffer
    IndirectDrawBuffer emptyOut;
    std::size_t zero = pass.cull({}, frustum, emptyOut);
    CHECK(zero == 0);
    CHECK(emptyOut.empty());

    // cullWithMask
    std::vector<bool> mask = {true, true, false};
    IndirectDrawBuffer maskedBuffer;
    std::size_t maskedVisible = pass.cullWithMask(objects, mask, frustum, maskedBuffer);
    // Object 0 is visible (in frustum, enabled, mask=true)
    // Object 1 is outside frustum
    // Object 2 is disabled
    CHECK(maskedVisible == 1);
    CHECK(maskedBuffer.size() == 1);
}

// --- GPUSortPass ---

void testSorting() {
    GPUSortPass sortPass;

    // Create objects with different materials and depths
    std::vector<GPUObjectData> objects;
    for (int i = 0; i < 5; ++i) {
        GPUObjectData obj;
        obj.meshId = static_cast<std::uint32_t>(i % 2);
        obj.materialId = static_cast<std::uint32_t>(i % 3);
        obj.depth = static_cast<float>(i * 10);
        objects.push_back(obj);
    }

    // Create draw commands matching the objects
    IndirectDrawBuffer buffer;
    for (int i = 0; i < 5; ++i) {
        DrawCommand cmd;
        cmd.objectIndex = static_cast<std::uint32_t>(i);
        cmd.meshId = objects[i].meshId;
        cmd.materialId = objects[i].materialId;
        buffer.append(cmd);
    }

    // No sort → preserve order
    std::size_t n = sortPass.sort(buffer, objects, SortMode::None);
    CHECK(n == 5);
    CHECK(buffer.get(0).objectIndex == 0);
    CHECK(buffer.get(1).objectIndex == 1);

    // Sort by material
    sortPass.sort(buffer, objects, SortMode::Material);
    // Materials: 0, 1, 2, 0, 1 → sorted: 0, 0, 1, 1, 2
    CHECK(buffer.get(0).materialId == 0);
    CHECK(buffer.get(1).materialId == 0);
    CHECK(buffer.get(2).materialId == 1);
    CHECK(buffer.get(3).materialId == 1);
    CHECK(buffer.get(4).materialId == 2);

    // Count material transitions: 0→1→2 = 2 transitions
    CHECK(GPUSortPass::countMaterialTransitions(buffer) == 2);

    // Sort by mesh then material
    sortPass.sort(buffer, objects, SortMode::MeshMaterial);
    // After sort: mesh 0 (mat 0, 2), mesh 1 (mat 0, 1, 1)
    // Mesh transitions: 1
    CHECK(GPUSortPass::countMeshTransitions(buffer) == 1);

    // Sort by depth front-to-back
    sortPass.sort(buffer, objects, SortMode::DepthFront);
    // Depths: 0, 10, 20, 30, 40 → already in order
    CHECK(buffer.get(0).objectIndex == 0);
    CHECK(buffer.get(4).objectIndex == 4);

    // Sort by depth back-to-front
    sortPass.sort(buffer, objects, SortMode::DepthBack);
    CHECK(buffer.get(0).objectIndex == 4);
    CHECK(buffer.get(4).objectIndex == 0);

    // Empty buffer sort
    IndirectDrawBuffer emptyBuffer;
    std::size_t emptySorted = sortPass.sort(emptyBuffer, objects, SortMode::Material);
    CHECK(emptySorted == 0);

    // Empty buffer transitions
    CHECK(GPUSortPass::countMaterialTransitions(emptyBuffer) == 0);
    CHECK(GPUSortPass::countMeshTransitions(emptyBuffer) == 0);

    // Single element buffer
    IndirectDrawBuffer single;
    DrawCommand one;
    one.materialId = 5;
    one.meshId = 3;
    single.append(one);
    CHECK(GPUSortPass::countMaterialTransitions(single) == 0);
    CHECK(GPUSortPass::countMeshTransitions(single) == 0);
}

// --- GPUDrivenRenderer ---

void testRenderer() {
    GPUDrivenRenderer renderer;

    // Upload objects
    std::uint32_t obj0 = renderer.uploadSphere(1, 1, Vec3(0.0f, 0.0f, 0.0f), 1.0f, 10.0f);
    std::uint32_t obj1 = renderer.uploadSphere(2, 2, Vec3(5.0f, 0.0f, 0.0f), 1.0f, 20.0f);
    std::uint32_t obj2 = renderer.uploadSphere(1, 3, Vec3(0.0f, 5.0f, 0.0f), 1.0f, 30.0f);

    CHECK(renderer.objectCount() == 3);
    CHECK(renderer.enabledObjectCount() == 3);
    CHECK(obj0 == 0);
    CHECK(obj1 == 1);
    CHECK(obj2 == 2);

    // Check object data
    CHECK(renderer.objectBuffer[0].meshId == 1);
    CHECK(renderer.objectBuffer[0].materialId == 1);
    CHECK_NEAR(renderer.objectBuffer[0].depth, 10.0f, 1e-5f);

    // Execute pipeline with identity frustum
    std::size_t visible = renderer.executePipeline(SortMode::None);
    CHECK(visible == 3);
    CHECK(renderer.getDrawBuffer().size() == 3);

    // Stats
    auto stats = renderer.computeStats();
    CHECK(stats.totalObjects == 3);
    CHECK(stats.enabledObjects == 3);
    CHECK(stats.visibleObjects == 3);
    CHECK(stats.culledObjects == 0);
    CHECK(stats.drawCalls == 3);
    CHECK(stats.hasDrawBuffer == true);

    // Sort by material
    renderer.executePipeline(SortMode::Material);
    auto sortedStats = renderer.computeStats();
    CHECK(sortedStats.visibleObjects == 3);
    // Materials: 1, 2, 3 → 2 transitions
    CHECK(sortedStats.materialTransitions == 2);

    // Disable an object
    renderer.setObjectEnabled(1, false);
    CHECK(renderer.enabledObjectCount() == 2);

    renderer.executePipeline(SortMode::None);
    auto disabledStats = renderer.computeStats();
    CHECK(disabledStats.enabledObjects == 2);
    CHECK(disabledStats.visibleObjects == 2);
    CHECK(disabledStats.culledObjects == 0);

    // Update object
    renderer.setObjectEnabled(1, true);
    renderer.updateObject(1, Mat4::identity(),
                          Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f),
                          50.0f);
    CHECK_NEAR(renderer.objectBuffer[1].depth, 50.0f, 1e-5f);

    // Remove object
    renderer.removeObject(0);
    CHECK(renderer.objectBuffer[0].enabled == false);

    // Clear all
    renderer.clearObjects();
    CHECK(renderer.objectCount() == 0);
    CHECK(renderer.enabledObjectCount() == 0);
}

// --- Pipeline with custom frustum ---

void testCustomFrustum() {
    GPUDrivenRenderer renderer;

    // Create objects within the unit cube (identity frustum covers ±1)
    renderer.uploadSphere(1, 1, Vec3(0.0f, 0.0f, -0.5f), 0.3f, 10.0f);
    renderer.uploadSphere(2, 2, Vec3(0.3f, 0.0f, -0.3f), 0.2f, 5.0f);
    renderer.uploadSphere(3, 3, Vec3(0.0f, 0.3f, -0.1f), 0.2f, 0.0f);

    // Create a frustum looking down -Z
    Frustum frustum;
    frustum.extractFromViewProjection(Mat4::identity());

    // Execute with custom frustum
    std::size_t visible = renderer.executePipeline(frustum, SortMode::None);
    CHECK(visible == 3);

    // Stats with custom frustum
    auto stats = renderer.computeStats();
    CHECK(stats.totalObjects == 3);
}

// --- Edge cases ---

void testEdgeCases() {
    // Empty renderer
    GPUDrivenRenderer empty;
    std::size_t visible = empty.executePipeline(SortMode::None);
    CHECK(visible == 0);
    auto stats = empty.computeStats();
    CHECK(stats.totalObjects == 0);
    CHECK(stats.drawCalls == 0);
    CHECK(stats.hasDrawBuffer == false);

    // Update invalid object
    GPUDrivenRenderer renderer;
    renderer.uploadSphere(1, 1, Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    renderer.updateObject(999, Mat4::identity(), Vec3(), Vec3());
    renderer.setObjectEnabled(999, false);
    renderer.removeObject(999);
    CHECK(renderer.objectCount() == 1);

    // Pipeline with no sort
    renderer.executePipeline(SortMode::None);
    CHECK(renderer.getDrawBuffer().size() == 1);

    // All objects disabled
    renderer.setObjectEnabled(0, false);
    renderer.executePipeline(SortMode::Material);
    auto disStats = renderer.computeStats();
    CHECK(disStats.enabledObjects == 0);
    CHECK(disStats.visibleObjects == 0);
    CHECK(disStats.culledObjects == 0);

    // Sort modes on empty buffer
    GPUDrivenRenderer empty2;
    empty2.executePipeline(SortMode::DepthFront);
    empty2.executePipeline(SortMode::DepthBack);
    empty2.executePipeline(SortMode::MeshMaterial);
    CHECK(empty2.getDrawBuffer().empty());

    // Large object count — all within unit cube
    GPUDrivenRenderer big;
    for (int i = 0; i < 100; ++i) {
        big.uploadSphere(
            static_cast<std::uint32_t>(i % 5),
            static_cast<std::uint32_t>(i % 7),
            Vec3(0.0f, 0.0f, 0.0f),
            0.1f,
            static_cast<float>(i));
    }
    CHECK(big.objectCount() == 100);
    big.executePipeline(SortMode::MeshMaterial);
    auto bigStats = big.computeStats();
    CHECK(bigStats.totalObjects == 100);
    CHECK(bigStats.visibleObjects == 100);
    // After mesh+material sort, transitions should be small
    CHECK(bigStats.meshTransitions < 10);
    CHECK(bigStats.materialTransitions < 50);
}

int main() {
    printf("=== Option X: GPU-Driven Rendering & Indirect Draw ===\n");

    testObjectData();
    testDrawCommand();
    testDrawBuffer();
    testCulling();
    testSorting();
    testRenderer();
    testCustomFrustum();
    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
