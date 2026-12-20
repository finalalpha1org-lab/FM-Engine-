// ============================================================================
// FM Engine — Contact Shadows (Step 28v)
// ----------------------------------------------------------------------------
// Contact shadows darken the area where objects touch a surface,
// grounding them visually. Unlike shadow mapping (which casts shadows
// from a height), contact shadows focus on the immediate contact
// region, producing the soft darkening seen at the base of objects.
//
// This system uses a projected approach: geometry is projected along
// the light direction onto a ground plane, producing a planar silhouette
// that is then rendered as a soft shadow mask with a penumbra falloff.
//
//   * ContactShadowConfig — system configuration: light direction,
//     softness, radius, sample count, bias.
//   * ContactShadowPlane — ground plane definition (point + normal).
//   * ContactShadowGeometry — a triangle or AABB to project onto
//     the plane (vertex-based silhouette projection).
//   * ContactShadowResult — computed shadow value (0 = lit, 1 = fully
//     shadowed), screen-space footprint, and sampling stats.
//   * ContactShadowRenderer — projects geometry onto the plane,
//     builds a shadow mask, applies soft penumbra sampling, and
//     combines with base shading.
//
// Pipeline:
//   1. Project each geometry vertex along the light direction onto
//      the ground plane.
//   2. Compute the projected silhouette (planar polygon).
//   3. Rasterize the silhouette into a shadow mask (grid of samples).
//   4. Apply soft penumbra: blur the mask with a Gaussian-like kernel
//      controlled by the softness parameter.
//   5. Sample the shadow at a query point to get the shadow value.
//
// Ported from standard contact shadow techniques (MIT licensed refs).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// ContactShadowConfig — system configuration
// ============================================================================

struct ContactShadowConfig {
    Vec3 lightDirection{0.0f, -1.0f, 0.0f};  // direction toward the light
    float softness = 0.5f;                   // penumbra softness [0, 1]
    float radius = 2.0f;                     // shadow mask radius (world units)
    int shadowSamples = 16;                  // samples per query point
    float bias = 0.01f;                      // shadow bias (to avoid self-shadowing)
    float maxDistance = 10.0f;               // max distance from plane for shadow
    float falloffExponent = 2.0f;            // distance falloff exponent
    bool enableSoftness = true;              // enable penumbra softness
    bool enableDistanceFalloff = true;       // enable distance-based falloff
};

// ============================================================================
// ContactShadowPlane — ground plane definition
// ============================================================================

struct ContactShadowPlane {
    Vec3 point{0.0f, 0.0f, 0.0f};    // a point on the plane
    Vec3 normal{0.0f, 1.0f, 0.0f};   // plane normal (points up)

    // Compute the signed distance from a point to the plane.
    // Positive = above the plane, negative = below.
    float signedDistance(const Vec3& p) const {
        Vec3 d = p - point;
        return d.x * normal.x + d.y * normal.y + d.z * normal.z;
    }

    // Project a point onto the plane along the given direction.
    // Returns true if the projection is valid (direction not parallel).
    bool project(const Vec3& p, const Vec3& dir, Vec3& out) const {
        // Solve: p + t * dir is on the plane.
        // (p + t * dir - point) . normal = 0
        // t = (point - p) . normal / (dir . normal)
        float denom = dir.x * normal.x + dir.y * normal.y + dir.z * normal.z;
        if (std::fabs(denom) < 0.0001f)
            return false;  // direction is parallel to plane

        Vec3 toPlane = point - p;
        float t = (toPlane.x * normal.x + toPlane.y * normal.y +
                   toPlane.z * normal.z) / denom;
        out.x = p.x + dir.x * t;
        out.y = p.y + dir.y * t;
        out.z = p.z + dir.z * t;
        return true;
    }

    // Project a point along the light direction onto the plane.
    bool projectAlongLight(const Vec3& p, const Vec3& lightDir, Vec3& out) const {
        return project(p, lightDir, out);
    }
};

// ============================================================================
// ContactShadowGeometry — geometry to project
// ============================================================================

struct ContactShadowTriangle {
    Vec3 v0{0.0f, 0.0f, 0.0f};
    Vec3 v1{0.0f, 0.0f, 0.0f};
    Vec3 v2{0.0f, 0.0f, 0.0f};
};

struct ContactShadowAABB {
    Vec3 min{0.0f, 0.0f, 0.0f};
    Vec3 max{0.0f, 0.0f, 0.0f};

    Vec3 center() const {
        return Vec3((min.x + max.x) * 0.5f,
                    (min.y + max.y) * 0.5f,
                    (min.z + max.z) * 0.5f);
    }

    Vec3 size() const {
        return Vec3(max.x - min.x, max.y - min.y, max.z - min.z);
    }

    // Get the 8 corners of the AABB.
    std::vector<Vec3> corners() const {
        std::vector<Vec3> c(8);
        c[0] = Vec3(min.x, min.y, min.z);
        c[1] = Vec3(max.x, min.y, min.z);
        c[2] = Vec3(min.x, max.y, min.z);
        c[3] = Vec3(max.x, max.y, min.z);
        c[4] = Vec3(min.x, min.y, max.z);
        c[5] = Vec3(max.x, min.y, max.z);
        c[6] = Vec3(min.x, max.y, max.z);
        c[7] = Vec3(max.x, max.y, max.z);
        return c;
    }
};

// ============================================================================
// ContactShadowResult — computed shadow result
// ============================================================================

struct ContactShadowResult {
    float shadowValue = 0.0f;    // 0 = fully lit, 1 = fully shadowed
    Vec3 shadowPosition{0, 0, 0}; // projected position on the plane
    int shadowSampleCount = 0;   // number of shadow samples used
    float maxDistance = 0.0f;    // max distance from plane for this result
    bool isShadowed = false;     // convenience: shadowValue > 0.5
};

// ============================================================================
// ContactShadowRenderer — projects geometry and computes shadow masks
// ============================================================================

class ContactShadowRenderer {
public:
    explicit ContactShadowRenderer(const ContactShadowConfig& config = {})
        : config_(config) {}

    const ContactShadowConfig& config() const { return config_; }
    void setConfig(const ContactShadowConfig& c) { config_ = c; }

    // Project a triangle's vertices onto the plane along the light
    // direction. Returns the projected triangle (or invalid if any
    // projection fails).
    bool projectTriangle(const ContactShadowTriangle& tri,
                         const ContactShadowPlane& plane,
                         ContactShadowTriangle& out) const {
        Vec3 p0, p1, p2;
        if (!plane.projectAlongLight(tri.v0, config_.lightDirection, p0))
            return false;
        if (!plane.projectAlongLight(tri.v1, config_.lightDirection, p1))
            return false;
        if (!plane.projectAlongLight(tri.v2, config_.lightDirection, p2))
            return false;
        out.v0 = p0;
        out.v1 = p1;
        out.v2 = p2;
        return true;
    }

    // Project an AABB's corners onto the plane and return the
    // projected polygon (convex hull of deduplicated corners). The
    // projected AABB is always convex.
    bool projectAABB(const ContactShadowAABB& aabb,
                     const ContactShadowPlane& plane,
                     std::vector<Vec3>& outPolygon) const {
        std::vector<Vec3> corners = aabb.corners();

        // Project all corners and deduplicate.
        std::vector<Vec3> projected;
        for (const Vec3& corner : corners) {
            Vec3 proj;
            if (!plane.projectAlongLight(corner, config_.lightDirection, proj))
                return false;
            bool found = false;
            for (const Vec3& existing : projected) {
                if (std::fabs(existing.x - proj.x) < 0.0001f &&
                    std::fabs(existing.y - proj.y) < 0.0001f &&
                    std::fabs(existing.z - proj.z) < 0.0001f) {
                    found = true;
                    break;
                }
            }
            if (!found)
                projected.push_back(proj);
        }

        // Compute convex hull in the plane's local 2D coordinates.
        outPolygon = convexHull(projected, plane);
        return true;
    }

    // Compute the convex hull of projected points using Graham scan.
    // Returns hull vertices in CCW order in the plane's local frame.
    static std::vector<Vec3> convexHull(const std::vector<Vec3>& points,
                                         const ContactShadowPlane& plane) {
        if (points.size() < 3) return points;

        // Build local basis vectors on the plane.
        Vec3 normal = plane.normal.normalized();
        Vec3 up(0, 1, 0);
        if (std::fabs(normal.x * up.x + normal.y * up.y + normal.z * up.z) > 0.999f) {
            up = Vec3(1, 0, 0);
        }
        Vec3 u = (up - normal * (up.x * normal.x + up.y * normal.y + up.z * normal.z)).normalized();
        Vec3 v = normal.cross(u);

        // Convert to 2D.
        struct Pt { float x, y; Vec3 origin; };
        std::vector<Pt> pts;
        for (const Vec3& p : points) {
            Vec3 rel = p - plane.point;
            Pt pt;
            pt.x = rel.x * u.x + rel.y * u.y + rel.z * u.z;
            pt.y = rel.x * v.x + rel.y * v.y + rel.z * v.z;
            pt.origin = p;
            pts.push_back(pt);
        }

        // Find the lowest-then-leftmost point (pivot).
        int pivot = 0;
        for (std::size_t i = 1; i < pts.size(); ++i) {
            if (pts[i].y < pts[pivot].y ||
                (pts[i].y == pts[pivot].y && pts[i].x < pts[pivot].x))
                pivot = static_cast<int>(i);
        }
        std::swap(pts[0], pts[pivot]);

        // Sort by polar angle around pivot.
        std::sort(pts.begin() + 1, pts.end(),
            [&](const Pt& a, const Pt& b) {
                float ax = a.x - pts[0].x;
                float ay = a.y - pts[0].y;
                float bx = b.x - pts[0].x;
                float by = b.y - pts[0].y;
                return std::atan2(ay, ax) < std::atan2(by, bx);
            });

        // Graham scan.
        std::vector<Pt> hull;
        hull.push_back(pts[0]);
        hull.push_back(pts[1]);

        for (std::size_t i = 2; i < pts.size(); ++i) {
            while (hull.size() >= 2) {
                Pt& last = hull.back();
                Pt& prev = hull[hull.size() - 2];
                float cx = last.x - prev.x;
                float cy = last.y - prev.y;
                float bx = pts[i].x - last.x;
                float by = pts[i].y - last.y;
                // Cross product: if <= 0, pop (clockwise or collinear).
                if (cx * by - cy * bx <= 0.0f) {
                    hull.pop_back();
                } else {
                    break;
                }
            }
            hull.push_back(pts[i]);
        }

        // Convert back to 3D.
        std::vector<Vec3> result;
        for (const Pt& p : hull)
            result.push_back(p.origin);
        return result;
    }

    // Point-in-polygon test (2D, in the plane's local coordinates).
    // The polygon vertices are projected onto the plane's local XZ
    // basis (or the two basis vectors perpendicular to the normal).
    static bool pointInPolygon(const Vec3& point,
                               const ContactShadowPlane& plane,
                               const std::vector<Vec3>& polygon) {
        if (polygon.size() < 3) return false;

        // Build local basis vectors on the plane.
        Vec3 normal = plane.normal.normalized();
        Vec3 up(0, 1, 0);
        if (std::fabs(normal.x * up.x + normal.y * up.y + normal.z * up.z) > 0.999f) {
            up = Vec3(1, 0, 0);
        }
        Vec3 u = (up - normal * (up.x * normal.x + up.y * normal.y + up.z * normal.z)).normalized();
        Vec3 v = normal.cross(u);

        // Convert polygon and point to 2D.
        std::vector<float> px, py;
        for (const Vec3& p : polygon) {
            Vec3 rel = p - plane.point;
            px.push_back(rel.x * u.x + rel.y * u.y + rel.z * u.z);
            py.push_back(rel.x * v.x + rel.y * v.y + rel.z * v.z);
        }
        Vec3 relP = point - plane.point;
        float ox = relP.x * u.x + relP.y * u.y + relP.z * u.z;
        float oy = relP.x * v.x + relP.y * v.y + relP.z * v.z;

        // Ray-casting point-in-polygon.
        int polyN = static_cast<int>(polygon.size());
        bool inside = false;
        for (int i = 0, j = polyN - 1; i < polyN; j = i++) {
            if (((py[i] > oy) != (py[j] > oy)) &&
                (ox < (px[j] - px[i]) * (oy - py[i]) /
                       (py[j] - py[i]) + px[i])) {
                inside = !inside;
            }
        }
        return inside;
    }

    // Compute the shadow value at a query point on the plane.
    // Uses ray casting from the point toward the light and checks
    // if any geometry blocks it (simple projection-based test).
    ContactShadowResult compute(const Vec3& queryPoint,
                                const ContactShadowPlane& plane,
                                const std::vector<ContactShadowTriangle>& geometry,
                                const std::vector<ContactShadowAABB>& aabbs) const {
        ContactShadowResult result;
        result.shadowPosition = queryPoint;

        // Check distance from the plane.
        float dist = plane.signedDistance(queryPoint);
        if (dist < -config_.bias || dist > config_.maxDistance) {
            result.shadowValue = 0.0f;
            result.isShadowed = false;
            return result;
        }

        // If the query point is above the plane, project it onto the plane
        // along the light direction.
        Vec3 projPoint;
        if (!plane.projectAlongLight(queryPoint, config_.lightDirection, projPoint)) {
            result.shadowValue = 0.0f;
            return result;
        }
        result.shadowPosition = projPoint;

        // Build a list of projected polygons from all geometry.
        std::vector<std::vector<Vec3>> polygons;

        for (const auto& tri : geometry) {
            ContactShadowTriangle projTri;
            if (projectTriangle(tri, plane, projTri)) {
                std::vector<Vec3> poly = {projTri.v0, projTri.v1, projTri.v2};
                polygons.push_back(poly);
            }
        }

        for (const auto& aabb : aabbs) {
            std::vector<Vec3> poly;
            if (projectAABB(aabb, plane, poly)) {
                polygons.push_back(poly);
            }
        }

        if (polygons.empty()) {
            result.shadowValue = 0.0f;
            return result;
        }

        // Sample the shadow: check if the projected point is inside
        // any projected polygon.
        float totalShadow = 0.0f;
        int sampleCount = 0;

        for (int s = 0; s < config_.shadowSamples; ++s) {
            // Jitter the sample position around the projected point.
            float angle = 2.0f * 3.14159265f * s / config_.shadowSamples;
            float radius = config_.softness * config_.radius * 0.3f;
            Vec3 sampleOffset(
                std::cos(angle) * radius,
                0.0f,
                std::sin(angle) * radius);

            Vec3 samplePoint = projPoint + sampleOffset;

            bool shadowed = false;
            for (const auto& poly : polygons) {
                if (pointInPolygon(samplePoint, plane, poly)) {
                    shadowed = true;
                    break;
                }
            }

            if (shadowed) totalShadow += 1.0f;
            sampleCount++;
        }

        result.shadowSampleCount = sampleCount;
        result.shadowValue = totalShadow / static_cast<float>(sampleCount);

        // Apply distance falloff.
        if (config_.enableDistanceFalloff) {
            float falloff = 1.0f - dist / config_.maxDistance;
            falloff = std::pow(std::max(falloff, 0.0f), config_.falloffExponent);
            result.shadowValue *= falloff;
        }

        result.maxDistance = dist;
        result.isShadowed = result.shadowValue > 0.5f;
        return result;
    }

    // Compute shadow for a single triangle geometry.
    ContactShadowResult computeTriangle(const Vec3& queryPoint,
                                         const ContactShadowPlane& plane,
                                         const ContactShadowTriangle& tri) const {
        return compute(queryPoint, plane, {tri}, {});
    }

    // Compute shadow for a single AABB geometry.
    ContactShadowResult computeAABB(const Vec3& queryPoint,
                                    const ContactShadowPlane& plane,
                                    const ContactShadowAABB& aabb) const {
        return compute(queryPoint, plane, {}, {aabb});
    }

    // Get the projected triangle vertices on the plane.
    std::vector<Vec3> projectedTriangleVertices(const ContactShadowTriangle& tri,
                                                 const ContactShadowPlane& plane) const {
        std::vector<Vec3> result;
        ContactShadowTriangle proj;
        if (projectTriangle(tri, plane, proj)) {
            result = {proj.v0, proj.v1, proj.v2};
        }
        return result;
    }

    // Get the projected AABB polygon on the plane.
    std::vector<Vec3> projectedAABBPolygon(const ContactShadowAABB& aabb,
                                            const ContactShadowPlane& plane) const {
        std::vector<Vec3> poly;
        projectAABB(aabb, plane, poly);
        return poly;
    }

    // Combine a contact shadow value with a base diffuse color.
    Vec3 applyShadow(const Vec3& baseColor, float shadowValue) const {
        return baseColor * (1.0f - shadowValue);
    }

    // Combine with ambient (soft shadow, not full black).
    Vec3 applyShadowWithAmbient(const Vec3& baseColor, float shadowValue,
                                const Vec3& ambientColor) const {
        return baseColor * (1.0f - shadowValue) + ambientColor * shadowValue;
    }

private:
    ContactShadowConfig config_;
};

// ============================================================================
// ContactShadowCuller — helper for organizing geometry by contact regions
// ============================================================================

struct ContactShadowRegion {
    Vec3 center{0.0f, 0.0f, 0.0f};     // region center on the plane
    float radius = 1.0f;               // region radius
    std::vector<ContactShadowTriangle> triangles;
    std::vector<ContactShadowAABB> aabbs;
};

class ContactShadowCuller {
public:
    // Add a triangle to the nearest region, or create a new one.
    void addTriangle(const ContactShadowTriangle& tri,
                     const ContactShadowPlane& plane,
                     float maxRegionRadius = 5.0f) {
        Vec3 proj;
        if (!plane.projectAlongLight(tri.v0, fm::Vec3(0, -1, 0), proj))
            return;

        // Find nearest existing region.
        int nearest = -1;
        float minDist = maxRegionRadius;
        for (std::size_t i = 0; i < regions_.size(); ++i) {
            Vec3 d = proj - regions_[i].center;
            float dist = d.length();
            if (dist < minDist) {
                minDist = dist;
                nearest = static_cast<int>(i);
            }
        }

        if (nearest >= 0) {
            regions_[nearest].triangles.push_back(tri);
        } else {
            ContactShadowRegion region;
            region.center = proj;
            region.radius = maxRegionRadius;
            region.triangles.push_back(tri);
            regions_.push_back(region);
        }
    }

    // Add an AABB to the nearest region, or create a new one.
    void addAABB(const ContactShadowAABB& aabb,
                 const ContactShadowPlane& plane,
                 float maxRegionRadius = 5.0f) {
        Vec3 proj;
        if (!plane.projectAlongLight(aabb.center(), fm::Vec3(0, -1, 0), proj))
            return;

        int nearest = -1;
        float minDist = maxRegionRadius;
        for (std::size_t i = 0; i < regions_.size(); ++i) {
            Vec3 d = proj - regions_[i].center;
            float dist = d.length();
            if (dist < minDist) {
                minDist = dist;
                nearest = static_cast<int>(i);
            }
        }

        if (nearest >= 0) {
            regions_[nearest].aabbs.push_back(aabb);
        } else {
            ContactShadowRegion region;
            region.center = proj;
            region.radius = maxRegionRadius;
            region.aabbs.push_back(aabb);
            regions_.push_back(region);
        }
    }

    int regionCount() const { return static_cast<int>(regions_.size()); }
    const std::vector<ContactShadowRegion>& regions() const { return regions_; }

    void clear() { regions_.clear(); }

private:
    std::vector<ContactShadowRegion> regions_;
};

} // namespace fm
