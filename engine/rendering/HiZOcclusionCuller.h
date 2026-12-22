// ============================================================================
// FM Engine — GPU Hi-Z Occlusion Culling (Option Z)
// ----------------------------------------------------------------------------
// Hierarchical Z-Buffer (Hi-Z) occlusion culling, the technique used by
// Unreal Engine 5's Nanite, Frostbite, and Doom Eternal. Instead of testing
// each object's AABB against the full resolution depth buffer pixel-by-pixel
// (as the basic OcclusionCuller does), this system builds a mip chain of
// the depth buffer using the **max** operator (each mip level stores the
// farthest depth among the 2x2 block it covers). A larger bounding box
// then samples a higher mip level where one read covers a bigger screen
// area, making the test much cheaper while remaining conservative: if the
// box's nearest corner is behind the max depth at that mip, the box is
// guaranteed occluded.
//
// Inspired by:
//   - Unreal Engine 5 Nanite two-pass Hi-Z occlusion culling
//     (Karis et al., SIGGRAPH 2021, "Nanite: Virtualized Geometry")
//   - Frostbite's "Patch-based Occlusion Culling for Hardware Tessellation"
//     (Seppi et al., 2016)
//   - "Experiments in GPU-based occlusion culling" (Interplay of Light, 2017)
//   - "March of the Froblins" (SIGGRAPH 2008)
//
// Design (CPU-simulated so it runs on the Null backend and is fully testable):
//
//   HiZDepthBuffer   — depth buffer + mip chain. The base level is a full-
//                      resolution depth buffer. Each mip level halves both
//                      dimensions and stores the **max** NDC z of each 2x2
//                      block (farthest = most permissive for occluders).
//
//   buildHiZ()       — constructs the mip chain from the base depth buffer.
//
//   sampleMaxDepth() — reads the max depth at a given mip level and texel
//                      coordinates (clamped to buffer bounds).
//
//   selectMipLevel() — given a screen-space AABB footprint, picks the
//                      smallest mip level whose texel footprint still
//                      covers the entire box (conservative: never tests
//                      with a too-fine mip that might miss occluders).
//
//   testOccluded()   — tests an object's AABB against the Hi-Z buffer.
//                      Projects the box corners to screen space, computes
//                      the screen-space rect, selects the appropriate mip,
//                      samples the max depth at the four corners of the
//                      rect at that mip, and if the box's nearest corner
//                      NDC z is greater than (behind) all four max-depth
//                      samples, the box is occluded.
//
//   HiZOcclusionCuller — the full culler: holds a HiZDepthBuffer, accepts
//                      candidate objects with view-space AABBs, and produces
//                      a visibility list (visible / occluded).
//
//   TwoPassHiZCuller — two-pass variant (Nanite-style): pass 1 draws last
//                      frame's visible objects and builds the Hi-Z from
//                      their depth; pass 2 tests remaining objects against
//                      the Hi-Z. Objects occluded in pass 1 may be
//                      disoccluded in pass 2 after the new Hi-Z is built.
//
// Depth convention: NDC z (OpenGL perspective), near = -1, far = +1.
// Closer surfaces have smaller (more negative) NDC z. The Hi-Z mip chain
// stores the **max** (farthest) depth per block, so a box is occluded when
// its nearest corner NDC z >= max depth at the sampled mip.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Frustum.h"
#include "Culling.h"
#include "Occlusion.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fm {

// ============================================================================
// HiZDepthBuffer — depth buffer with a hierarchical Z (Hi-Z) mip chain
// ============================================================================

struct HiZDepthBuffer {
    int width = 0;
    int height = 0;

    // Base level (mip 0): full-resolution depth buffer.
    std::vector<float> baseDepths;

    // Mip chain: each level is half width x half height of the previous.
    // Stores the **max** NDC z of each 2x2 block (farthest depth).
    std::vector<std::vector<float>> mipChain;

    // Number of mip levels (including base).
    int mipLevels = 0;

    // Construct a Hi-Z buffer of the given resolution, cleared to far.
    HiZDepthBuffer() = default;
    HiZDepthBuffer(int w, int h) : width(w), height(h) {
        init(w, h);
    }

    void init(int w, int h) {
        width = w;
        height = h;
        baseDepths.assign(static_cast<std::size_t>(w) * h, 1.0f);
        mipChain.clear();
        buildHiZ();
    }

    std::size_t pixelCount() const {
        return static_cast<std::size_t>(width) * height;
    }

    // Clear the base buffer to far NDC (+1).
    void clear(float farNDC = 1.0f) {
        std::fill(baseDepths.begin(), baseDepths.end(), farNDC);
        // Rebuild the mip chain (all far).
        buildHiZ();
    }

    // Write a depth value at (x, y), keeping the closest (min NDC z).
    void writePixel(int x, int y, float ndcZ) {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        std::size_t idx = static_cast<std::size_t>(y) * width + x;
        if (ndcZ < baseDepths[idx]) baseDepths[idx] = ndcZ;
    }

    // Read the base-level depth at (x, y).
    float readBase(int x, int y) const {
        if (x < 0 || y < 0 || x >= width || y >= height) return 1.0f;
        return baseDepths[static_cast<std::size_t>(y) * width + x];
    }

    // Build the full Hi-Z mip chain from the base depth buffer.
    // Each mip level is half the dimensions of the previous, storing the
    // max NDC z of each 2x2 block.
    void buildHiZ() {
        mipChain.clear();

        // Level 0 = base depths
        mipChain.push_back(baseDepths);

        int w = width;
        int h = height;

        while (w >= 2 && h >= 2) {
            int newW = w / 2;
            int newH = h / 2;
            std::vector<float> mip(static_cast<std::size_t>(newW) * newH, 1.0f);

            const float* src = mipChain.back().data();
            float* dst = mip.data();

            for (int y = 0; y < newH; ++y) {
                for (int x = 0; x < newW; ++x) {
                    // 2x2 block: take the max (farthest) NDC z.
                    float d00 = src[static_cast<std::size_t>(2 * y) * w + 2 * x];
                    float d10 = src[static_cast<std::size_t>(2 * y) * w + 2 * x + 1];
                    float d01 = src[static_cast<std::size_t>(2 * y + 1) * w + 2 * x];
                    float d11 = src[static_cast<std::size_t>(2 * y + 1) * w + 2 * x + 1];
                    float maxD = std::max(std::max(d00, d10), std::max(d01, d11));
                    dst[static_cast<std::size_t>(y) * newW + x] = maxD;
                }
            }

            mipChain.push_back(mip);
            w = newW;
            h = newH;
        }

        mipLevels = static_cast<int>(mipChain.size());
    }

    // Get the dimensions of a mip level.
    void mipDimensions(int level, int& outW, int& outH) const {
        int w = width;
        int h = height;
        for (int i = 0; i < level; ++i) {
            w /= 2;
            h /= 2;
        }
        outW = w;
        outH = h;
    }

    // Sample the max depth at a given mip level and texel coordinates.
    // Coordinates are clamped to the mip level's bounds.
    float sampleMaxDepth(int level, float u, float v) const {
        int mw, mh;
        mipDimensions(level, mw, mh);
        if (mw <= 0 || mh <= 0) return 1.0f;

        int x = static_cast<int>(u * mw);
        int y = static_cast<int>(v * mh);
        x = std::clamp(x, 0, mw - 1);
        y = std::clamp(y, 0, mh - 1);

        if (level >= mipLevels) return 1.0f;
        return mipChain[level][static_cast<std::size_t>(y) * mw + x];
    }

    // Sample the max depth over a rectangle [x0,y0]..[x1,y1] at a mip level.
    // Returns the maximum of all texels in the clamped rect.
    float sampleMaxRect(int level, int x0, int y0, int x1, int y1) const {
        int mw, mh;
        mipDimensions(level, mw, mh);
        if (mw <= 0 || mh <= 0) return 1.0f;

        x0 = std::clamp(x0, 0, mw - 1);
        y0 = std::clamp(y0, 0, mh - 1);
        x1 = std::clamp(x1, 0, mw - 1);
        y1 = std::clamp(y1, 0, mh - 1);

        const float* data = mipChain[level].data();
        float maxD = -1.0f; // smaller than any valid NDC z
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                float d = data[static_cast<std::size_t>(y) * mw + x];
                if (d > maxD) maxD = d;
            }
        }
        return maxD;
    }

    // Compute the mip level for a screen-space AABB footprint.
    // The mip is chosen so that one texel at that level covers at least
    // the entire box footprint (conservative: never uses a too-fine mip
    // that could miss occluders). Uses the standard Hi-Z approach:
    // mip = ceil(log2(max(boxW, boxH))).
    int selectMipLevel(int boxX0, int boxY0, int boxX1, int boxY1) const {
        int boxW = boxX1 - boxX0 + 1;
        int boxH = boxY1 - boxY0 + 1;
        int maxDim = std::max(boxW, boxH);

        int level = 0;
        while (maxDim > 1 && level < mipLevels - 1) {
            maxDim /= 2;
            ++level;
        }
        return level;
    }
};

// ============================================================================
// HiZCullingResult — result of a Hi-Z occlusion test
// ============================================================================

struct HiZCullingResult {
    bool occluded = false;
    int mipLevel = 0;
    float nearestNDCZ = 0.0f;
    float maxOccluderZ = 0.0f;
    int screenX0 = 0;
    int screenY0 = 0;
    int screenX1 = 0;
    int screenY1 = 0;
};

// ============================================================================
// HiZOcclusionCuller — full Hi-Z occlusion culler
// ============================================================================

struct HiZOcclusionCuller {
    HiZDepthBuffer depthBuffer;
    Mat4 viewProjection;

    HiZOcclusionCuller() = default;
    explicit HiZOcclusionCuller(int w, int h) : depthBuffer(w, h) {}

    void setViewProjection(const Mat4& vp) { viewProjection = vp; }

    void resize(int w, int h) {
        depthBuffer.init(w, h);
    }

    // Project a 3D point to screen space (0..1 UV).
    Vec2 projectToScreen(const Vec3& p) const {
        Vec4 clip = viewProjection * Vec4(p.x, p.y, p.z, 1.0f);
        if (std::fabs(clip.w) < 1e-6f) return Vec2(0.0f, 0.0f);
        float ndcX = clip.x / clip.w;
        float ndcY = clip.y / clip.w;
        float ndcZ = clip.z / clip.w;
        // Clamp NDC to [-1, 1]; if behind camera, the point is not visible
        ndcX = std::clamp(ndcX, -1.0f, 1.0f);
        ndcY = std::clamp(ndcY, -1.0f, 1.0f);
        // Convert to 0..1 UV
        float u = (ndcX + 1.0f) * 0.5f;
        float v = (ndcY + 1.0f) * 0.5f;
        // Store ndcZ for the point — we need it for the depth test.
        // We'll return it via a separate call or store it.
        // For simplicity, we recompute in testOccluded.
        (void)ndcZ;
        return Vec2(u, v);
    }

    // Project a 3D point to NDC and screen UV simultaneously.
    // Returns screen UV; the NDC z is written to `outNDCZ`.
    Vec2 projectToScreenWithZ(const Vec3& p, float& outNDCZ) const {
        Vec4 clip = viewProjection * Vec4(p.x, p.y, p.z, 1.0f);
        if (std::fabs(clip.w) < 1e-6f) {
            outNDCZ = 1.0f;
            return Vec2(0.0f, 0.0f);
        }
        float ndcX = clip.x / clip.w;
        float ndcY = clip.y / clip.w;
        outNDCZ = clip.z / clip.w;
        ndcX = std::clamp(ndcX, -1.0f, 1.0f);
        ndcY = std::clamp(ndcY, -1.0f, 1.0f);
        float u = (ndcX + 1.0f) * 0.5f;
        float v = (ndcY + 1.0f) * 0.5f;
        return Vec2(u, v);
    }

    // Test if an AABB is occluded by the Hi-Z buffer.
    // `boxMin` and `boxMax` are the AABB corners in world/view space.
    // Returns a detailed result.
    HiZCullingResult testOccluded(const Vec3& boxMin, const Vec3& boxMax) const {
        HiZCullingResult result;

        // Project all 8 corners of the AABB
        float minNDCZ = 1.0f;  // closest (smallest) NDC z among corners
        float minU = 1.0f, minV = 0.0f;
        float maxU = 0.0f, maxV = 1.0f;

        bool anyInFront = false;
        bool anyOnScreen = false;

        for (int cz = 0; cz < 2; ++cz) {
            for (int cy = 0; cy < 2; ++cy) {
                for (int cx = 0; cx < 2; ++cx) {
                    Vec3 corner(
                        cx == 0 ? boxMin.x : boxMax.x,
                        cy == 0 ? boxMin.y : boxMax.y,
                        cz == 0 ? boxMin.z : boxMax.z
                    );
                    Vec4 clip = viewProjection * Vec4(corner.x, corner.y, corner.z, 1.0f);
                    float ndcZ;
                    Vec2 uv;
                    if (std::fabs(clip.w) < 1e-6f) {
                        ndcZ = 1.0f;
                        uv = Vec2(0.0f, 0.0f);
                    } else {
                        float ndcX = clip.x / clip.w;
                        float ndcY = clip.y / clip.w;
                        ndcZ = clip.z / clip.w;
                        // Check if corner is within NDC bounds (on-screen)
                        if (ndcX >= -1.0f && ndcX <= 1.0f &&
                            ndcY >= -1.0f && ndcY <= 1.0f &&
                            ndcZ >= -1.0f && ndcZ <= 1.0f) {
                            anyOnScreen = true;
                            anyInFront = true;
                        }
                        ndcX = std::clamp(ndcX, -1.0f, 1.0f);
                        ndcY = std::clamp(ndcY, -1.0f, 1.0f);
                        uv = Vec2((ndcX + 1.0f) * 0.5f, (ndcY + 1.0f) * 0.5f);
                    }

                    if (ndcZ < minNDCZ) minNDCZ = ndcZ;
                    if (uv.x < minU) { minU = uv.x; minV = uv.y; }
                    if (uv.x > maxU) { maxU = uv.x; maxV = uv.y; }
                    if (uv.y < minV) minV = uv.y;
                    if (uv.y > maxV) maxV = uv.y;
                }
            }
        }

        result.nearestNDCZ = minNDCZ;
        result.screenX0 = static_cast<int>(minU * depthBuffer.width);
        result.screenY0 = static_cast<int>(minV * depthBuffer.height);
        result.screenX1 = static_cast<int>(maxU * depthBuffer.width);
        result.screenY1 = static_cast<int>(maxV * depthBuffer.height);

        // Clamp screen rect to buffer
        result.screenX0 = std::clamp(result.screenX0, 0, depthBuffer.width - 1);
        result.screenY0 = std::clamp(result.screenY0, 0, depthBuffer.height - 1);
        result.screenX1 = std::clamp(result.screenX1, 0, depthBuffer.width - 1);
        result.screenY1 = std::clamp(result.screenY1, 0, depthBuffer.height - 1);

        // If the box is entirely off-screen or behind the far plane, not occluded
        if (!anyOnScreen || minNDCZ >= 1.0f) {
            result.occluded = false;
            result.maxOccluderZ = -1.0f;
            return result;
        }

        // Select the mip level
        result.mipLevel = depthBuffer.selectMipLevel(
            result.screenX0, result.screenY0,
            result.screenX1, result.screenY1);

        // Sample the max occluder depth at the four corners of the screen rect
        // at the selected mip level.
        float d00 = depthBuffer.sampleMaxDepth(result.mipLevel,
            (result.screenX0 + 0.5f) / depthBuffer.width,
            (result.screenY0 + 0.5f) / depthBuffer.height);
        float d01 = depthBuffer.sampleMaxDepth(result.mipLevel,
            (result.screenX1 + 0.5f) / depthBuffer.width,
            (result.screenY0 + 0.5f) / depthBuffer.height);
        float d10 = depthBuffer.sampleMaxDepth(result.mipLevel,
            (result.screenX0 + 0.5f) / depthBuffer.width,
            (result.screenY1 + 0.5f) / depthBuffer.height);
        float d11 = depthBuffer.sampleMaxDepth(result.mipLevel,
            (result.screenX1 + 0.5f) / depthBuffer.width,
            (result.screenY1 + 0.5f) / depthBuffer.height);

        float maxOccluderZ = std::max(std::max(d00, d01), std::max(d10, d11));
        result.maxOccluderZ = maxOccluderZ;

        // The box is occluded if its nearest corner is behind (greater than)
        // the max occluder depth at the sampled mip.
        // Near = smaller NDC z, far = larger NDC z.
        // If nearestNDCZ >= maxOccluderZ, the box is at or behind the occluders.
        result.occluded = (minNDCZ >= maxOccluderZ);

        return result;
    }

    // Cull a list of AABBs against the Hi-Z buffer.
    // Returns indices of visible (non-occluded) objects.
    struct HiZObject {
        Vec3 aabbMin;
        Vec3 aabbMax;
    };

    std::vector<int> cull(const std::vector<HiZObject>& objects) const {
        std::vector<int> visible;
        visible.reserve(objects.size());

        for (std::size_t i = 0; i < objects.size(); ++i) {
            HiZCullingResult r = testOccluded(objects[i].aabbMin, objects[i].aabbMax);
            if (!r.occluded) {
                visible.push_back(static_cast<int>(i));
            }
        }

        return visible;
    }

    // Stats
    struct HiZStats {
        int width = 0;
        int height = 0;
        int mipLevels = 0;
        std::size_t totalTexels = 0;
        std::size_t baseTexels = 0;
    };

    HiZStats computeStats() const {
        HiZStats stats;
        stats.width = depthBuffer.width;
        stats.height = depthBuffer.height;
        stats.mipLevels = depthBuffer.mipLevels;
        stats.baseTexels = depthBuffer.pixelCount();

        stats.totalTexels = depthBuffer.pixelCount();
        for (const auto& mip : depthBuffer.mipChain) {
            stats.totalTexels += mip.size();
        }
        return stats;
    }
};

// ============================================================================
// TwoPassHiZCuller — Nanite-style two-pass Hi-Z occlusion culling
// ============================================================================

struct TwoPassHiZCuller {
    HiZOcclusionCuller culler;
    std::vector<int> lastFrameVisible;   // indices visible last frame
    std::vector<int> lastFrameOccluded;  // indices occluded last frame

    TwoPassHiZCuller() = default;
    explicit TwoPassHiZCuller(int w, int h) : culler(w, h) {}

    void setViewProjection(const Mat4& vp) { culler.setViewProjection(vp); }
    void resize(int w, int h) { culler.resize(w, h); }

    // Pass 1: "Draw what was visible last frame" — rasterize their depth
    // into the depth buffer, then build the Hi-Z mip chain.
    void pass1BuildHiZ(const std::vector<HiZOcclusionCuller::HiZObject>& objects,
                        const std::vector<int>& visibleIndices) {
        culler.depthBuffer.clear(1.0f);

        for (int idx : visibleIndices) {
            if (idx < 0 || idx >= static_cast<int>(objects.size())) continue;
            const auto& obj = objects[idx];
            // Rasterize the AABB's screen-space rect into the depth buffer.
            // Fill every pixel in the rect with the nearest-corner NDC z.
            HiZCullingResult r = culler.testOccluded(obj.aabbMin, obj.aabbMax);
            float minNDCZ = r.nearestNDCZ;

            // Fill the full screen-space rect
            for (int y = r.screenY0; y <= r.screenY1; ++y) {
                for (int x = r.screenX0; x <= r.screenX1; ++x) {
                    culler.depthBuffer.writePixel(x, y, minNDCZ);
                }
            }
        }

        culler.depthBuffer.buildHiZ();
    }

    // Pass 2: Test all objects against the Hi-Z built in pass 1.
    // Objects that were visible last frame (and drawn in pass 1) are
    // assumed visible and not re-tested. Returns the full visible list
    // (last-frame visible + newly visible).
    std::vector<int> pass2Test(const std::vector<HiZOcclusionCuller::HiZObject>& objects) {
        std::vector<int> visible;
        lastFrameOccluded.clear();

        // Start with last-frame visible objects (they're drawn, not re-tested)
        visible = lastFrameVisible;

        // Test remaining objects against the Hi-Z
        for (std::size_t i = 0; i < objects.size(); ++i) {
            // Skip objects that were visible last frame (already drawn)
            bool wasVisible = false;
            for (int idx : lastFrameVisible) {
                if (idx == static_cast<int>(i)) { wasVisible = true; break; }
            }
            if (wasVisible) continue;

            HiZCullingResult r = culler.testOccluded(objects[i].aabbMin, objects[i].aabbMax);
            if (!r.occluded) {
                visible.push_back(static_cast<int>(i));
            } else {
                lastFrameOccluded.push_back(static_cast<int>(i));
            }
        }

        lastFrameVisible = visible;
        return visible;
    }

    // Full two-pass: build Hi-Z from last frame's visible, then test all.
    std::vector<int> runTwoPass(const std::vector<HiZOcclusionCuller::HiZObject>& objects) {
        pass1BuildHiZ(objects, lastFrameVisible);
        return pass2Test(objects);
    }

    // Stats
    HiZOcclusionCuller::HiZStats computeStats() const {
        return culler.computeStats();
    }
};

} // namespace fm
