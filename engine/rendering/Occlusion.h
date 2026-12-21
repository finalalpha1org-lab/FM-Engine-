// ============================================================================
// FM Engine — Occlusion Culling (Step 18q)
// ----------------------------------------------------------------------------
// Depth-prepass occlusion culling: objects hidden behind closer geometry
// are skipped, complementing the frustum cull (18d). This is the first
// tier of occlusion culling; hierarchical Z (Hi-Z) traversal is a later
// upgrade on top of the same DepthBuffer + OcclusionCuller API.
//
// Design (mirrors a real GPU depth-prepass pipeline, CPU-simulated so it
// runs on the Null backend and is fully testable):
//
//   1. Depth prepass — rasterize occluder geometry into a depth buffer.
//      Each occluder's screen-space rect is filled with its nearest-corner
//      NDC depth (closest surface wins per pixel, min-depth write).
//   2. Occlusion test — for each candidate AABB, project its 8 corners to
//      screen space, sample the depth buffer across its screen footprint,
//      and if every sample is closer than the box's nearest corner, the
//      box is occluded and skipped.
//
// Depth convention: NDC z (OpenGL perspective), near = -1, far = +1.
// Closer surfaces have smaller (more negative) NDC z, so a depth buffer
// keeps the minimum NDC z per pixel, and a box is occluded at a sample
// when the buffer holds a value smaller than the box's nearest-corner
// NDC z.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Frustum.h"
#include "Culling.h"

#include <algorithm>
#include <vector>

namespace fm {

// ---------------------------------------------------------------------------
// Screen-space depth buffer (CPU simulation of a GPU depth buffer).
// Stores NDC z per pixel; the closest surface (min NDC z) wins on write.
// ---------------------------------------------------------------------------
class DepthBuffer {
public:
    DepthBuffer() = default;
    DepthBuffer(int width, int height)
        : width_(width), height_(height),
          depths_(static_cast<std::size_t>(width) *
                  static_cast<std::size_t>(height), 1.0f) {}

    int width() const { return width_; }
    int height() const { return height_; }
    std::size_t pixelCount() const {
        return static_cast<std::size_t>(width_) *
               static_cast<std::size_t>(height_);
    }

    // Fills every pixel with `farNDC` (default +1 = "nothing occludes").
    void clear(float farNDC = 1.0f) {
        std::fill(depths_.begin(), depths_.end(), farNDC);
    }

    // Writes `ndcZ` at (x,y), keeping the closest (smallest NDC z) value.
    // Out-of-bounds writes are ignored.
    void writePixel(int x, int y, float ndcZ) {
        if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
        std::size_t idx = static_cast<std::size_t>(y) * width_ + x;
        if (ndcZ < depths_[idx]) depths_[idx] = ndcZ;
    }

    // Reads the stored NDC z at (x,y). Out-of-bounds returns far (+1).
    float readPixel(int x, int y) const {
        if (x < 0 || y < 0 || x >= width_ || y >= height_) return 1.0f;
        return depths_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Minimum NDC z (closest surface) over the rectangle [x0,y0]..[x1,y1],
    // clamped to the buffer. Returns far (+1) if the rect is empty.
    float sampleMin(int x0, int y0, int x1, int y1) const {
        x0 = std::clamp(x0, 0, width_ - 1);
        y0 = std::clamp(y0, 0, height_ - 1);
        x1 = std::clamp(x1, 0, width_ - 1);
        y1 = std::clamp(y1, 0, height_ - 1);
        float minZ = 1.0f;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                float z = depths_[static_cast<std::size_t>(y) * width_ + x];
                if (z < minZ) minZ = z;
            }
        }
        return minZ;
    }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<float> depths_;
};

// ---------------------------------------------------------------------------
// Projected world point: screen pixel + NDC z, plus a validity flag for
// points in front of the camera (clip.w > 0).
// ---------------------------------------------------------------------------
struct ProjectedPoint {
    bool valid = false;   // in front of the camera (clip.w > 0)
    int px = 0;           // screen pixel x
    int py = 0;           // screen pixel y
    float ndcZ = 0.0f;    // NDC z (depth)
};

// Projects a world-space point through a view-projection matrix to a
// screen pixel and NDC z. Points behind the camera (clip.w <= 0) are
// marked invalid. Screen pixels are clamped to [0, screenW-1]/[0, H-1].
inline ProjectedPoint projectToScreen(const Mat4& viewProjection,
                                     const Vec3& world,
                                     int screenW, int screenH) {
    ProjectedPoint out;
    Vec4 clip = viewProjection * Vec4(world.x, world.y, world.z, 1.0f);
    if (clip.w <= 1e-6f) {
        out.valid = false;
        return out;
    }
    float ndcX = clip.x / clip.w;
    float ndcY = clip.y / clip.w;
    float ndcZ = clip.z / clip.w;
    out.ndcZ = ndcZ;
    out.px = static_cast<int>((ndcX * 0.5f + 0.5f) * screenW);
    out.py = static_cast<int>((ndcY * 0.5f + 0.5f) * screenH);
    out.px = std::clamp(out.px, 0, screenW - 1);
    out.py = std::clamp(out.py, 0, screenH - 1);
    out.valid = true;
    return out;
}

// ---------------------------------------------------------------------------
// Aggregated result of projecting an AABB's 8 corners to screen space.
// Used by both the depth-prepass rasterizer and the occlusion test to
// avoid duplicating the projection + bounding-rect logic.
// ---------------------------------------------------------------------------
struct ProjectedCorners {
    bool anyValid = false;   // at least one corner in front of the camera
    bool allValid = true;    // every corner in front of the camera
    float minNdcZ = 1.0f;    // nearest (smallest) corner NDC depth
    int minPx = 0, minPy = 0;
    int maxPx = 0, maxPy = 0;

    // True when the projected corners span a non-empty screen rect.
    bool hasFootprint() const {
        return maxPx >= minPx && maxPy >= minPy;
    }
};

// Projects an AABB's 8 corners through a view-projection and aggregates
// the validity flags, nearest NDC depth, and screen-space bounding rect.
inline ProjectedCorners projectCorners(const AABB& box,
                                       const Mat4& viewProjection,
                                       int screenW, int screenH) {
    ProjectedCorners out;
    out.minPx = screenW;
    out.minPy = screenH;
    for (int i = 0; i < 8; ++i) {
        ProjectedPoint p =
            projectToScreen(viewProjection, box.corner(i), screenW, screenH);
        if (!p.valid) {
            out.allValid = false;
            continue;
        }
        out.anyValid = true;
        if (p.ndcZ < out.minNdcZ) out.minNdcZ = p.ndcZ;
        out.minPx = std::min(out.minPx, p.px);
        out.minPy = std::min(out.minPy, p.py);
        out.maxPx = std::max(out.maxPx, p.px);
        out.maxPy = std::max(out.maxPy, p.py);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Occluder: geometry rasterized into the depth buffer during the prepass.
// ---------------------------------------------------------------------------
struct Occluder {
    AABB bounds;             // world-space occluder volume
};

// ---------------------------------------------------------------------------
// Occlusion culler: depth-prepass rasterization + AABB occlusion tests.
// ---------------------------------------------------------------------------
class OcclusionCuller {
public:
    // Depth prepass: rasterizes each occluder into `db`. For each
    // occluder, the 8 corners are projected to screen space; the
    // screen-space bounding rect is filled with the occluder's nearest
    // (min) corner NDC z, keeping the closest depth per pixel.
    void rasterize(DepthBuffer& db,
                   const std::vector<Occluder>& occluders,
                   const Mat4& viewProjection,
                   int screenW, int screenH) {
        for (const Occluder& occ : occluders) {
            ProjectedCorners pc =
                projectCorners(occ.bounds, viewProjection, screenW, screenH);
            if (!pc.anyValid || !pc.hasFootprint()) continue;  // behind camera
            // Fill the screen rect with the occluder's nearest depth.
            for (int y = pc.minPy; y <= pc.maxPy; ++y) {
                for (int x = pc.minPx; x <= pc.maxPx; ++x) {
                    db.writePixel(x, y, pc.minNdcZ);
                }
            }
        }
    }

    // Tests whether an AABB is fully occluded by the depth buffer.
    // Projects the box's 8 corners, computes the screen-space rect, and
    // samples the buffer across it. The box is occluded when every
    // sampled pixel holds a depth closer (smaller NDC z) than the box's
    // nearest-corner NDC z. A box straddling the camera plane (any
    // corner behind) is never occluded.
    bool isOccluded(const DepthBuffer& db,
                    const AABB& box,
                    const Mat4& viewProjection,
                    int screenW, int screenH) const {
        ProjectedCorners pc =
            projectCorners(box, viewProjection, screenW, screenH);
        // Straddles the camera plane → visible.
        if (!pc.allValid) return false;
        // No screen footprint → visible.
        if (!pc.hasFootprint()) return false;

        // A box is occluded only if EVERY sampled pixel is closer than
        // the box's nearest corner.
        for (int y = pc.minPy; y <= pc.maxPy; ++y) {
            for (int x = pc.minPx; x <= pc.maxPx; ++x) {
                if (db.readPixel(x, y) >= pc.minNdcZ) {
                    return false;  // a pixel sees the box → not occluded
                }
            }
        }
        return true;
    }

    // Convenience: returns the items that survive occlusion culling
    // (those whose AABB is not occluded). `items` are assumed to have
    // already passed the frustum test.
    std::vector<CullItem> cull(const DepthBuffer& db,
                               const std::vector<CullItem>& items,
                               const Mat4& viewProjection,
                               int screenW, int screenH) const {
        std::vector<CullItem> visible;
        visible.reserve(items.size());
        for (const CullItem& item : items) {
            if (!isOccluded(db, item.bounds, viewProjection,
                            screenW, screenH)) {
                visible.push_back(item);
            }
        }
        return visible;
    }
};

// ---------------------------------------------------------------------------
// Combined cull: frustum + LOD (18d) then occlusion (18q).
//
// Pipeline:
//   1. Build the frustum from the view-projection.
//   2. Rasterize occluders into the depth buffer (depth prepass).
//   3. Frustum + LOD cull via Culler → candidates.
//   4. Occlusion cull the candidates → final visible set.
//
// Returns a CullResult with culledCount (frustum) and occludedCount
// (occlusion) populated.
// ---------------------------------------------------------------------------
inline CullResult cullWithOcclusion(const Frustum& frustum,
                                    OcclusionCuller& occlusion,
                                    DepthBuffer& depthBuffer,
                                    const std::vector<Occluder>& occluders,
                                    const std::vector<CullItem>& items,
                                    const std::vector<LODGroup>& groups,
                                    const Mat4& viewProjection,
                                    int screenW, int screenH) {
    // Depth prepass.
    occlusion.rasterize(depthBuffer, occluders, viewProjection,
                        screenW, screenH);

    // Frustum + LOD.
    CullResult result = Culler().cull(frustum, items, groups);

    // Occlusion on the frustum survivors.
    std::vector<CullItem> occluded =
        occlusion.cull(depthBuffer, result.visible,
                       viewProjection, screenW, screenH);
    result.occludedCount = result.visible.size() - occluded.size();
    result.visible = std::move(occluded);
    return result;
}

} // namespace fm
