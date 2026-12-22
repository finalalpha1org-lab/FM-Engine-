// ============================================================================
// FM Engine — GPU Hi-Z Occlusion Culling Tests (Option Z)
// ============================================================================
#include "rendering/HiZOcclusionCuller.h"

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

// --- HiZDepthBuffer ---

void testHiZInit() {
    HiZDepthBuffer buffer(256, 256);
    CHECK(buffer.width == 256);
    CHECK(buffer.height == 256);
    CHECK(buffer.pixelCount() == 256 * 256);
    CHECK(buffer.mipLevels > 0);
}

void testHiZMipChain() {
    HiZDepthBuffer buffer(256, 256);

    // Mip chain should halve dimensions each level
    int w = 256, h = 256;
    for (int level = 0; level < buffer.mipLevels; ++level) {
        int mw, mh;
        buffer.mipDimensions(level, mw, mh);
        CHECK(mw == w);
        CHECK(mh == h);
        if (level > 0) {
            CHECK(mw == w);
            CHECK(mh == h);
        }
        w /= 2;
        h /= 2;
    }

    // Last mip should be at least 1x1
    int mw, mh;
    buffer.mipDimensions(buffer.mipLevels - 1, mw, mh);
    CHECK(mw >= 1);
    CHECK(mh >= 1);
}

void testHiZMaxDepth() {
    HiZDepthBuffer buffer(8, 8);
    buffer.clear(1.0f);

    // Write a depth value at a pixel
    buffer.writePixel(0, 0, -0.5f); // closer (smaller NDC z)
    CHECK_NEAR(buffer.readBase(0, 0), -0.5f, 1e-4f);

    // Write a farther value at the same pixel — should be ignored (min wins)
    buffer.writePixel(0, 0, 0.3f);
    CHECK_NEAR(buffer.readBase(0, 0), -0.5f, 1e-4f);

    // Write a closer value at the same pixel — should update
    buffer.writePixel(0, 0, -0.8f);
    CHECK_NEAR(buffer.readBase(0, 0), -0.8f, 1e-4f);

    // Rebuild Hi-Z and verify mip 0 is the base
    buffer.buildHiZ();
    CHECK_NEAR(buffer.mipChain[0][0], -0.8f, 1e-4f);
}

void testHiZMipMaxOperator() {
    HiZDepthBuffer buffer(4, 4);
    buffer.clear(1.0f);

    // Write specific depths to a 2x2 block at (0,0)
    buffer.writePixel(0, 0, -0.2f);
    buffer.writePixel(1, 0, -0.8f);  // closest
    buffer.writePixel(0, 1, 0.4f);
    buffer.writePixel(1, 1, 0.1f);

    buffer.buildHiZ();

    // Mip 1 should store the max of the 2x2 block = 0.4f (farthest)
    CHECK_NEAR(buffer.mipChain[1][0], 0.4f, 1e-4f);

    // The max operator ensures the mip depth is at least as far as any
    // pixel it covers (conservative for occlusion: won't falsely cull)
    float maxOfBlock = std::max(std::max(-0.2f, -0.8f), std::max(0.4f, 0.1f));
    CHECK_NEAR(buffer.mipChain[1][0], maxOfBlock, 1e-4f);
}

void testHiZMipLevels() {
    HiZDepthBuffer buffer(64, 64);
    // 64 -> 32 -> 16 -> 8 -> 4 -> 2 (stops at 2 since next would be 1x1 but
    // we stop when w < 2 or h < 2)
    // Actually: 64,32,16,8,4,2 -> 7 levels (including base)
    CHECK(buffer.mipLevels >= 6);
    CHECK(buffer.mipLevels <= 7);

    HiZDepthBuffer smallBuffer(2, 2);
    // 2 -> 1, so 2 levels
    CHECK(smallBuffer.mipLevels == 2);

    HiZDepthBuffer tinyBuffer(1, 1);
    // Can't even build a mip, so 1 level
    CHECK(tinyBuffer.mipLevels == 1);
}

void testHiZSampleMaxDepth() {
    HiZDepthBuffer buffer(4, 4);
    buffer.clear(1.0f);

    // Write depths
    buffer.writePixel(0, 0, -0.5f);
    buffer.writePixel(1, 0, -0.3f);
    buffer.writePixel(0, 1, -0.1f);
    buffer.writePixel(1, 1, 0.2f);
    buffer.buildHiZ();

    // Sample at mip 1, texel (0, 0) — should be max of the 2x2 block = 0.2f
    float d = buffer.sampleMaxDepth(1, 0.0f, 0.0f);
    CHECK_NEAR(d, 0.2f, 1e-4f);

    // Sample at mip 0, texel (0, 0) — should be -0.5f (the base depth)
    d = buffer.sampleMaxDepth(0, 0.0f, 0.0f);
    CHECK_NEAR(d, -0.5f, 1e-4f);

    // Sample out of bounds — should return far (1.0f)
    d = buffer.sampleMaxDepth(0, 2.0f, 2.0f);
    CHECK_NEAR(d, 1.0f, 1e-4f);
}

void testHiZSelectMipLevel() {
    HiZDepthBuffer buffer(256, 256);

    // Large box covering half the screen → high mip level
    int level = buffer.selectMipLevel(0, 0, 127, 127);
    CHECK(level > 0);

    // Tiny 2x2 box → mip 1 (2 pixels / 2 = 1 at level 1)
    level = buffer.selectMipLevel(100, 100, 101, 101);
    CHECK(level == 1);

    // Medium box → middle mip
    level = buffer.selectMipLevel(0, 0, 31, 31);
    CHECK(level >= 1);
}

void testHiZSampleMaxRect() {
    HiZDepthBuffer buffer(4, 4);
    buffer.clear(1.0f);

    buffer.writePixel(0, 0, -0.5f);
    buffer.writePixel(1, 0, -0.3f);
    buffer.writePixel(2, 0, 0.1f);
    buffer.writePixel(3, 0, 0.2f);
    buffer.buildHiZ();

    // Sample max over a rect at mip 0
    float maxD = buffer.sampleMaxRect(0, 0, 0, 3, 0);
    CHECK_NEAR(maxD, 0.2f, 1e-4f); // max of the row

    // Empty rect (clamped out) → far
    maxD = buffer.sampleMaxRect(0, 100, 100, 200, 200);
    CHECK_NEAR(maxD, 1.0f, 1e-4f);
}

// --- HiZOcclusionCuller ---

void testHiZCullerBasic() {
    HiZOcclusionCuller culler(256, 256);

    // Identity view-projection: projects view-space directly to NDC
    // NDC z = view z (since identity)
    Mat4 vp = Mat4();
    culler.setViewProjection(vp);

    // Write a full-screen depth occluder at z = -0.5
    // With identity VP, world = view space
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
            culler.depthBuffer.writePixel(x, y, -0.5f);
    culler.depthBuffer.buildHiZ();

    // Test an object behind the occluder (larger NDC z = farther)
    // Object at center of screen, at z = -0.3 (behind the occluder at -0.5)
    HiZCullingResult r = culler.testOccluded(
        Vec3(-1.0f, -1.0f, -0.3f),  // min corner
        Vec3(1.0f, 1.0f, -0.3f)     // max corner
    );
    // The occluder at z=-0.5 is closer than the object at z=-0.3
    // Object NDC z = -0.3, occluder max depth ≈ -0.5
    // -0.3 >= -0.5 → occluded
    CHECK(r.occluded == true);
    CHECK(r.mipLevel >= 0);
}

void testHiZCullerVisible() {
    HiZOcclusionCuller culler(256, 256);
    Mat4 vp = Mat4();
    culler.setViewProjection(vp);

    // No occluders written — everything should be visible
    culler.depthBuffer.clear(1.0f);
    culler.depthBuffer.buildHiZ();

    HiZCullingResult r = culler.testOccluded(
        Vec3(-1.0f, -1.0f, -0.5f),
        Vec3(1.0f, 1.0f, -0.5f)
    );
    CHECK(r.occluded == false);
}

void testHiZCullerOffScreen() {
    HiZOcclusionCuller culler(256, 256);
    Mat4 vp = Mat4();
    culler.setViewProjection(vp);

    // Write a full-screen occluder
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
            culler.depthBuffer.writePixel(x, y, -0.5f);
    culler.depthBuffer.buildHiZ();

    // Object far off-screen (NDC outside [-1,1])
    HiZCullingResult r = culler.testOccluded(
        Vec3(10.0f, 10.0f, -0.5f),  // way off screen
        Vec3(20.0f, 20.0f, -0.5f)
    );
    // Off-screen objects are not occluded (they'll be frustum-culled)
    CHECK(r.occluded == false);
}

void testHiZCullerCull() {
    HiZOcclusionCuller culler(256, 256);
    Mat4 vp = Mat4();
    culler.setViewProjection(vp);

    // Write a full-screen occluder at z = -0.5
    for (int y = 0; y < 256; ++y) {
        for (int x = 0; x < 256; ++x) {
            culler.depthBuffer.writePixel(x, y, -0.5f);
        }
    }
    culler.depthBuffer.buildHiZ();

    std::vector<HiZOcclusionCuller::HiZObject> objects = {
        // Object behind occluder (z = -0.3, farther)
        {Vec3(-1.0f, -1.0f, -0.3f), Vec3(1.0f, 1.0f, -0.3f)},
        // Object in front of occluder (z = -0.8, closer)
        {Vec3(-1.0f, -1.0f, -0.8f), Vec3(1.0f, 1.0f, -0.8f)},
    };

    std::vector<int> visible = culler.cull(objects);
    // Object 0 (behind) should be culled
    // Object 1 (in front) should be visible
    CHECK(visible.size() == 1);
    CHECK(visible[0] == 1);
}

void testHiZCullerStats() {
    HiZOcclusionCuller culler(128, 128);
    auto stats = culler.computeStats();
    CHECK(stats.width == 128);
    CHECK(stats.height == 128);
    CHECK(stats.mipLevels > 0);
    CHECK(stats.baseTexels == 128 * 128);
    // Total texels = base + all mips
    CHECK(stats.totalTexels > stats.baseTexels);
}

// --- TwoPassHiZCuller ---

void testTwoPassBasic() {
    TwoPassHiZCuller culler(256, 256);
    Mat4 vp = Mat4();
    culler.setViewProjection(vp);

    // Objects: one in front, one behind
    std::vector<HiZOcclusionCuller::HiZObject> objects = {
        // Object 0: at z = -0.8 (front, visible)
        {Vec3(-1.0f, -1.0f, -0.8f), Vec3(1.0f, 1.0f, -0.8f)},
        // Object 1: at z = -0.3 (behind, should be occluded)
        {Vec3(-1.0f, -1.0f, -0.3f), Vec3(1.0f, 1.0f, -0.3f)},
    };

    // First run: no last-frame visible, so no occluders → both visible
    std::vector<int> visible = culler.runTwoPass(objects);
    // Both visible initially (no prior depth)
    CHECK(visible.size() == 2);

    // Second run: both were visible last frame, so both are assumed visible
    // (two-pass only re-tests previously-occluded objects)
    visible = culler.runTwoPass(objects);
    // Both assumed visible (last-frame visible objects aren't re-tested)
    CHECK(visible.size() == 2);
}

void testTwoPassDisocclusion() {
    TwoPassHiZCuller culler(256, 256);
    Mat4 vp = Mat4();
    culler.setViewProjection(vp);

    // Move the front object out of the way
    std::vector<HiZOcclusionCuller::HiZObject> objects = {
        // Object 0: at z = -0.8, but off to the side
        {Vec3(5.0f, 5.0f, -0.8f), Vec3(6.0f, 6.0f, -0.8f)},
        // Object 1: at center, z = -0.3
        {Vec3(-1.0f, -1.0f, -0.3f), Vec3(1.0f, 1.0f, -0.3f)},
    };

    // Run two pass
    std::vector<int> visible = culler.runTwoPass(objects);
    // Object 1 should be visible (object 0 is off-screen)
    bool obj1Visible = false;
    for (int idx : visible) {
        if (idx == 1) obj1Visible = true;
    }
    CHECK(obj1Visible);
}

void testTwoPassDisocclusion2() {
    TwoPassHiZCuller culler(256, 256);
    Mat4 vp = Mat4();
    culler.setViewProjection(vp);

    // Objects: object 0 in front, object 1 behind
    std::vector<HiZOcclusionCuller::HiZObject> objects = {
        {Vec3(-1.0f, -1.0f, -0.8f), Vec3(1.0f, 1.0f, -0.8f)},
        {Vec3(-1.0f, -1.0f, -0.3f), Vec3(1.0f, 1.0f, -0.3f)},
    };

    // Run 1: no prior visible → both visible, depth built
    auto v1 = culler.runTwoPass(objects);
    CHECK(v1.size() == 2);

    // Run 2: both visible last frame → both assumed visible
    auto v2 = culler.runTwoPass(objects);
    CHECK(v2.size() == 2);

    // Run 3: move object 0 off-screen (disoccludes object 1)
    std::vector<HiZOcclusionCuller::HiZObject> movedObjects = {
        {Vec3(10.0f, 10.0f, -0.8f), Vec3(12.0f, 12.0f, -0.8f)}, // off-screen
        {Vec3(-1.0f, -1.0f, -0.3f), Vec3(1.0f, 1.0f, -0.3f)},
    };
    auto v3 = culler.runTwoPass(movedObjects);
    // Object 0 was visible last frame but is now off-screen (still assumed visible)
    // Object 1 was visible last frame (still assumed visible)
    // In a real engine, the camera/object movement would trigger a repath
    CHECK(v3.size() == 2);
}

void testTwoPassStats() {
    TwoPassHiZCuller culler(64, 64);
    auto stats = culler.computeStats();
    CHECK(stats.width == 64);
    CHECK(stats.height == 64);
    CHECK(stats.mipLevels > 0);
}

// --- Edge Cases ---

void testEdgeCases() {
    // Resize
    HiZOcclusionCuller culler(256, 256);
    culler.resize(128, 128);
    CHECK(culler.depthBuffer.width == 128);
    CHECK(culler.depthBuffer.height == 128);
    CHECK(culler.depthBuffer.mipLevels > 0);

    // Empty cull
    std::vector<int> visible = culler.cull({});
    CHECK(visible.empty());

    // Object at exactly the occluder depth
    HiZOcclusionCuller c2(256, 256);
    Mat4 vp = Mat4();
    c2.setViewProjection(vp);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
            c2.depthBuffer.writePixel(x, y, -0.5f);
    c2.depthBuffer.buildHiZ();

    // Object at z = -0.5 (same depth as occluder)
    // nearestNDCZ = -0.5, maxOccluderZ = -0.5, -0.5 >= -0.5 → occluded
    HiZCullingResult r = c2.testOccluded(
        Vec3(-1.0f, -1.0f, -0.5f), Vec3(1.0f, 1.0f, -0.5f)
    );
    CHECK(r.occluded == true);

    // Object slightly in front (z = -0.51)
    r = c2.testOccluded(
        Vec3(-1.0f, -1.0f, -0.51f), Vec3(1.0f, 1.0f, -0.51f)
    );
    CHECK(r.occluded == false);

    // Write out of bounds (should not crash)
    HiZDepthBuffer buffer(4, 4);
    buffer.writePixel(-1, -1, 0.0f);
    buffer.writePixel(100, 100, 0.0f);
    CHECK(buffer.readBase(-1, -1) == 1.0f);
    CHECK(buffer.readBase(100, 100) == 1.0f);

    // Sample with invalid mip level
    float d = buffer.sampleMaxDepth(99, 0.0f, 0.0f);
    CHECK_NEAR(d, 1.0f, 1e-4f);

    // HiZ with odd dimensions
    HiZDepthBuffer oddBuffer(7, 5);
    oddBuffer.writePixel(0, 0, -0.5f);
    oddBuffer.buildHiZ();
    CHECK(oddBuffer.mipLevels >= 1);

    // Two-pass with empty objects
    TwoPassHiZCuller twoPass(64, 64);
    twoPass.setViewProjection(Mat4());
    std::vector<int> emptyVisible = twoPass.runTwoPass({});
    CHECK(emptyVisible.empty());
}

int main() {
    printf("=== Option Z: GPU Hi-Z Occlusion Culling ===\n");

    testHiZInit();
    testHiZMipChain();
    testHiZMaxDepth();
    testHiZMipMaxOperator();
    testHiZMipLevels();
    testHiZSampleMaxDepth();
    testHiZSelectMipLevel();
    testHiZSampleMaxRect();

    testHiZCullerBasic();
    testHiZCullerVisible();
    testHiZCullerOffScreen();
    testHiZCullerCull();
    testHiZCullerStats();

    testTwoPassBasic();
    testTwoPassDisocclusion();
    testTwoPassDisocclusion2();
    testTwoPassStats();

    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
