// ============================================================================
// FM Engine — Shadow Mapping (Step 18t)
// ----------------------------------------------------------------------------
// Directional-light shadow mapping: geometry is projected from the
// light's viewpoint into a depth map ("shadow map"); fragments sample
// that map to determine whether the light reaches them (shadow test,
// PCF — percentage closer filtering).
//
// Pipeline:
//   1. ShadowCamera — an orthographic camera fitted around a light
//      target (direction + radius + near/far). Its view-projection
//      maps world space into light/clip space.
//   2. ShadowMap — owns the depth texture and renders geometry into
//      it. The RHI shadow pass issues draw calls (real backends write
//      depth); a CPU rasterization path writes depth pixels directly,
//      mirroring the depth prepass and keeping the system testable
//      headless (Null backend).
//   3. sampleShadow() — PCF shadow test: a fragment's light-space
//      position is compared against the stored depth map with a bias,
//      returning 0 (fully lit) .. 1 (fully shadowed).
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"

#include <cstdint>
#include <vector>

namespace fm {

// Configuration for a directional-light shadow camera.
struct ShadowCameraConfig {
    // Direction from the scene toward the light (unit-ish).
    Vec3 lightDirection{0.0f, -1.0f, 0.0f};

    // Light target: the center of the shadow region.
    Vec3 target{0.0f, 0.0f, 0.0f};

    // Half-extent of the orthographic shadow region (world units).
    float radius = 50.0f;

    float near = 0.01f;
    float far = 0.0f;  // 0 → auto-set to 2*radius by projection()
};

// An orthographic camera looking from the light toward the target.
// The view basis aligns the light direction with the camera's +Z axis,
// so the depth buffer stores distance along the light direction —
// exactly what a shadow test needs.
struct ShadowCamera {
    ShadowCameraConfig config;

    // Eye position: the light sits one radius behind the target along
    // the light direction.
    Vec3 eyePosition() const {
        return config.target - config.lightDirection * config.radius;
    }

    // Orthonormal camera basis: zAxis = light direction (pointing back
    // toward the light), xAxis / yAxis perpendicular.
    void basis(Vec3& xAxis, Vec3& yAxis, Vec3& zAxis) const {
        zAxis = config.lightDirection;
        float len = std::sqrt(zAxis.x * zAxis.x + zAxis.y * zAxis.y +
                              zAxis.z * zAxis.z);
        if (len < 1e-6f) {
            zAxis = Vec3(0.0f, -1.0f, 0.0f);
            len = 1.0f;
        }
        zAxis.x /= len; zAxis.y /= len; zAxis.z /= len;

        // Pick a world up not parallel to zAxis.
        Vec3 up = (std::abs(zAxis.y) > 0.999f) ? Vec3(0.0f, 0.0f, 1.0f)
                                               : Vec3(0.0f, 1.0f, 0.0f);
        // xAxis = normalize(up × zAxis)
        Vec3 x = Vec3(up.y * zAxis.z - up.z * zAxis.y,
                      up.z * zAxis.x - up.x * zAxis.z,
                      up.x * zAxis.y - up.y * zAxis.x);
        float xl = std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
        if (xl < 1e-6f) {
            x = Vec3(1.0f, 0.0f, 0.0f);
            xl = 1.0f;
        }
        xAxis = Vec3(x.x / xl, x.y / xl, x.z / xl);
        // yAxis = zAxis × xAxis
        Vec3 y = Vec3(zAxis.y * xAxis.z - zAxis.z * xAxis.y,
                      zAxis.z * xAxis.x - zAxis.x * xAxis.z,
                      zAxis.x * xAxis.y - zAxis.y * xAxis.x);
        yAxis = y;
    }

    // World → light space: translate by -eye, then rotate into the
    // camera basis (rows = xAxis, yAxis, zAxis).
    Mat4 view() const {
        Vec3 x, y, z;
        basis(x, y, z);
        Vec3 eye = eyePosition();
        Mat4 m;
        // Column-major: m[col][row]; translation in column 3.
        m.m[0][0] = x.x;  m.m[0][1] = y.x;  m.m[0][2] = z.x; m.m[0][3] = 0.0f;
        m.m[1][0] = x.y;  m.m[1][1] = y.y;  m.m[1][2] = z.y; m.m[1][3] = 0.0f;
        m.m[2][0] = x.z;  m.m[2][1] = y.z;  m.m[2][2] = z.z; m.m[2][3] = 0.0f;
        m.m[3][0] = -(x.x * eye.x + x.y * eye.y + x.z * eye.z);
        m.m[3][1] = -(y.x * eye.x + y.y * eye.y + y.z * eye.z);
        m.m[3][2] = -(z.x * eye.x + z.y * eye.y + z.z * eye.z);
        m.m[3][3] = 1.0f;
        return m;
    }

    // Light-space orthographic projection over [-radius, +radius] in
    // x/y, depth along the light direction over [near, far].
    Mat4 projection() const {
        const float r = config.radius;
        float near = config.near > 0.0f ? config.near : 0.01f;
        float far = config.far > 0.0f ? config.far : 2.0f * r;
        return Mat4::ortho(-r, r, -r, r, near, far);
    }

    Mat4 viewProjection() const { return projection() * view(); }

    // Effective near/far for depth normalization.
    float depthNear() const {
        return config.near > 0.0f ? config.near : 0.01f;
    }
    float depthFar() const {
        return config.far > 0.0f ? config.far : 2.0f * config.radius;
    }

    // Normalized depth [0,1] of a world position: 0 = at the near
    // plane (closest to the light), 1 = at the far plane. Computed
    // from view-space z (dot with the light axis) so it does not depend
    // on the projection's clip-space depth convention.
    float normalizedDepth(const Vec3& worldPos) const {
        Vec3 x, y, z;
        basis(x, y, z);
        Vec3 eye = eyePosition();
        float viewZ = (worldPos.x - eye.x) * z.x +
                      (worldPos.y - eye.y) * z.y +
                      (worldPos.z - eye.z) * z.z;
        float near = depthNear(), far = depthFar();
        float d = (viewZ - near) / (far - near);
        return d < 0.0f ? 0.0f : (d > 1.0f ? 1.0f : d);
    }
};

// One geometry item for the shadow pass: world-space vertices.
struct ShadowDrawItem {
    const std::vector<Vec3>* positions = nullptr;
    RHIBuffer* indexBuffer = nullptr;       // GPU path (RHI draws)
    const std::vector<std::uint32_t>* indices = nullptr;  // CPU path
    std::uint32_t indexCount = 0;
};

// A shadow map: depth texture + shadow pass + PCF sampling.
class ShadowMap {
public:
    // Creates a shadow map of the given resolution (square, depth
    // format). depthValues holds normalized depth [0,1] (0 = near).
    explicit ShadowMap(RHIDevice& device, int resolution)
        : device_(device), resolution_(resolution > 0 ? resolution : 1) {
        depthTexture_ = device_.createTexture(resolution_, resolution_,
                                              RHITextureFormat::Depth24Plus);
    }

    bool valid() const { return depthTexture_ != nullptr; }
    int resolution() const { return resolution_; }

    // Test/debug access: normalized depth at a pixel (0 = near, 1 =
    // far, -1 = empty/never written).
    float debugDepth(int x, int y) const {
        if (x < 0 || x >= resolution_ || y < 0 || y >= resolution_ ||
            depthValues_.empty())
            return -1.0f;
        return depthValues_[static_cast<std::size_t>(y) * resolution_ + x];
    }
    RHITexture* depthTexture() const {
        return depthTexture_ ? depthTexture_.get() : nullptr;
    }

    // RHI shadow pass: binds the depth render target and issues draws.
    // Real backends rasterize geometry into the depth attachment.
    void renderShadowPass(RHICommandList& cmd,
                          const std::vector<ShadowDrawItem>& items,
                          const ShadowCamera& cam) {
        (void)cam;  // the shadow pass issues depth draws; the camera's
                    // view-projection is applied by the depth pipeline.
        if (!depthRenderTarget_) {
            depthRenderTarget_ = device_.createColorRenderTarget(
                resolution_, resolution_, RHITextureFormat::Depth24Plus,
                true);
        }
        if (!depthRenderTarget_)
            return;
        cmd.setRenderTarget(depthRenderTarget_.get());
        cmd.begin();
        cmd.setClearColor(Vec4(1.0f, 1.0f, 1.0f, 1.0f));  // far plane
        // Note: the Null backend records the draws; depth writes happen
        // in real backends (or via rasterize() on the CPU path).
        for (const ShadowDrawItem& item : items) {
            if (!item.positions || item.indexCount == 0)
                continue;
            cmd.setIndexBuffer(item.indexBuffer);
            cmd.drawIndexed(item.indexCount, 1, 0, 0);
        }
        cmd.end();
    }

    // CPU rasterization path: projects each triangle into light space
    // and writes normalized depth into the depth texture. Mirrors the
    // depth prepass so the shadow map is testable headless.
    void rasterize(const std::vector<ShadowDrawItem>& items,
                   const ShadowCamera& cam) {
        if (!valid())
            return;
        // Ensure the CPU depth map exists.
        depthValues_.assign(
            static_cast<std::size_t>(resolution_) * resolution_, 1.0f);
        // Clear the depth map to 1.0 (far).

        Mat4 vp = cam.viewProjection();

        for (const ShadowDrawItem& item : items) {
            if (!item.positions || item.indexCount < 3)
                continue;

            // Convert world-space vertices to light-space clip coords
            // (x/y) and carry the normalized depth in the z slot.
            std::vector<Vec4> clip;
            clip.reserve(item.positions->size());
            for (const Vec3& p : *item.positions) {
                Vec4 c = vp * Vec4(p.x, p.y, p.z, 1.0f);
                if (c.w <= 1e-6f)
                    continue;  // behind the light
                float ndepth = cam.normalizedDepth(p);
                clip.push_back(Vec4(c.x / c.w, c.y / c.w, ndepth, 1.0f));
            }

            // Rasterize triangles (three consecutive indices per
            // triangle). Without an index list, treat the triangles
            // as sequential (0,1,2 / 3,4,5 / ...).
            const std::vector<std::uint32_t>& idx =
                item.indices ? *item.indices
                             : sequentialIndices(item.indexCount);
            for (std::uint32_t i = 0; i + 2 < item.indexCount; i += 3) {
                std::uint32_t a = idx[i];
                std::uint32_t b = idx[i + 1];
                std::uint32_t c = idx[i + 2];
                if (a >= clip.size() || b >= clip.size() ||
                    c >= clip.size())
                    continue;
                rasterizeTriangle(clip[a], clip[b], clip[c]);
            }
        }
    }

    // Writes one depth-only triangle into the depth map. a/b/c are
    // clip-space positions (for the screen footprint) with their
    // normalized depths stored in a.z/b.z/c.z (reinterpreted as float
    // depth carried in the Vec4's z channel via the depth field).
    void rasterizeTriangle(const Vec4& a, const Vec4& b, const Vec4& c) {
        // Bounding box in pixel space (a.x/a.y are clip xy).
        float minX = std::min({a.x, b.x, c.x});
        float maxX = std::max({a.x, b.x, c.x});
        float minY = std::min({a.y, b.y, c.y});
        float maxY = std::max({a.y, b.y, c.y});
        if (maxX - minX < 1e-6f || maxY - minY < 1e-6f)
            return;  // degenerate

        int x0 = static_cast<int>(std::floor((minX * 0.5f + 0.5f) * resolution_));
        int x1 = static_cast<int>(std::ceil((maxX * 0.5f + 0.5f) * resolution_));
        int y0 = static_cast<int>(std::floor((minY * 0.5f + 0.5f) * resolution_));
        int y1 = static_cast<int>(std::ceil((maxY * 0.5f + 0.5f) * resolution_));

        for (int y = y0; y <= y1; ++y) {
            if (y < 0 || y >= resolution_)
                continue;
            float py = (static_cast<float>(y) + 0.5f) / resolution_ * 2.0f - 1.0f;
            for (int x = x0; x <= x1; ++x) {
                if (x < 0 || x >= resolution_)
                    continue;
                float px = (static_cast<float>(x) + 0.5f) / resolution_ * 2.0f - 1.0f;
                // Standard edge-function barycentric test. w0 is the
                // edge opposite vertex a (edge bc), w1 opposite b (edge
                // ca), w2 opposite c (edge ab). For a counter-clockwise
                // triangle all three are >= 0 for interior points; we
                // accept both windings.
                float w0 = (c.x - b.x) * (py - b.y) - (c.y - b.y) * (px - b.x);
                float w1 = (a.x - c.x) * (py - c.y) - (a.y - c.y) * (px - c.x);
                float w2 = (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x);
                bool inside = (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) ||
                              (w0 <= 0.0f && w1 <= 0.0f && w2 <= 0.0f);
                if (inside) {
                    // Interpolate normalized depth (linear in screen space
                    // for an orthographic projection).
                    float denom = w0 + w1 + w2;
                    float depth = (w0 * a.z + w1 * b.z + w2 * c.z) /
                                  (std::abs(denom) > 1e-8f ? denom : 1.0f);
                    std::size_t idx = static_cast<std::size_t>(y) * resolution_ + x;
                    if (depth < depthValues_[idx])
                        depthValues_[idx] = depth;
                }
            }
        }
    }

    // PCF shadow test. Transforms `worldPos` into light space, samples
    // the depth map with a 3x3 (or radius-based) filter, and returns
    // the shadow factor: 0 = fully lit, 1 = fully shadowed.
    float sampleShadow(const Vec3& worldPos, const ShadowCamera& cam,
                       float bias = 0.005f) const {
        if (!valid())
            return 0.0f;

        Vec4 clip = cam.viewProjection() *
                    Vec4(worldPos.x, worldPos.y, worldPos.z, 1.0f);
        if (clip.w <= 1e-6f)
            return 1.0f;  // behind the light → shadowed
        float nx = clip.x / clip.w;
        float ny = clip.y / clip.w;

        // Pixel coordinates.
        float px = (nx * 0.5f + 0.5f) * resolution_;
        float py = (ny * 0.5f + 0.5f) * resolution_;

        // Fragment depth, normalized like the stored values.
        float fragDepth = cam.normalizedDepth(worldPos);

        // 3x3 PCF taps.
        float shadow = 0.0f;
        int taps = 0;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int x = static_cast<int>(std::floor(px + dx));
                int y = static_cast<int>(std::floor(py + dy));
                if (x < 0 || x >= resolution_ || y < 0 || y >= resolution_)
                    continue;
                std::size_t idx = static_cast<std::size_t>(y) * resolution_ + x;
                // Shadowed when the fragment is farther from the light
                // than the stored surface (depth > stored + bias).
                if (fragDepth - bias > depthValues_[idx])
                    shadow += 1.0f;
                ++taps;
            }
        }
        return taps > 0 ? shadow / static_cast<float>(taps) : 0.0f;
    }

private:
    // Builds a sequential index list (0,1,2,...) when a draw item
    // carries no explicit indices.
    static const std::vector<std::uint32_t>& sequentialIndices(
        std::uint32_t count) {
        static std::vector<std::uint32_t> seq;
        seq.resize(count);
        for (std::uint32_t i = 0; i < count; ++i)
            seq[i] = i;
        return seq;
    }

    RHIDevice& device_;
    int resolution_;
    std::unique_ptr<RHITexture> depthTexture_;
    std::unique_ptr<RHIRenderTarget> depthRenderTarget_;
    std::vector<float> depthValues_;  // CPU-side depth map [0,1]
};

} // namespace fm
