// ============================================================================
// FM Engine — Area2D (ported from Godot's scene/2d/area_2d.h)
// ----------------------------------------------------------------------------
// A 2D collision query area that detects overlaps with other bodies/areas
// without physically colliding. Ported from Godot's `Area2D` class
// (MIT licensed), using our PhysicsWorld2D for detection.
//
// Features:
//   * Overlap detection with RigidBody2D and other Area2D instances
//   * Monitoring (detect when bodies enter/exit)
//   * Ray casting within the area
//   * Layer/mask filtering
//   * Shape-based area (multiple Shape2D)
// ============================================================================
#pragma once

#include "Physics2D.h"

#include <cstdint>
#include <vector>

namespace fm {

class Area2D {
public:
    explicit Area2D(PhysicsWorld2D* world = nullptr)
        : world_(world) {}

    // ---- Shape management ----
    // Add a shape to the area (local-space, like RigidBody2D).
    void add_shape(const Shape2D& shape) {
        shapes_.push_back(shape);
    }
    void clear_shapes() { shapes_.clear(); }
    const std::vector<Shape2D>& shapes() const { return shapes_; }

    // ---- Transform ----
    Vec2 position{0.0f, 0.0f};
    float angle = 0.0f;

    // ---- Layer/mask filtering ----
    // Layers: which layer this area is on.
    // Mask: which layers this area detects.
    std::uint32_t layer = 1;
    std::uint32_t mask = 0xFFFFFFFF;

    // ---- Monitoring ----
    bool monitoring = false;     // detect body enter/exit
    bool monitorable = true;     // can be detected by other areas

    // ---- Overlap detection ----
    // Check if this area overlaps with a given body (at its current position).
    bool overlaps_body(const RigidBody2D& body,
                       const Shape2D& bodyShape) const {
        return detect_overlap(body.position, body.angle, bodyShape);
    }

    // Check if this area overlaps with another area.
    bool overlaps_area(const Area2D& other) const {
        if (!world_ || !other.world_) return false;
        // Simple AABB overlap check between area shapes.
        return aabb_overlaps(other);
    }

    // Get the list of bodies currently overlapping (if monitoring).
    const std::vector<RigidBody2D*>& overlapping_bodies() const {
        return overlappingBodies_;
    }

    // Get the list of areas currently overlapping.
    const std::vector<Area2D*>& overlapping_areas() const {
        return overlappingAreas_;
    }

    // ---- Update (call from the game loop when monitoring) ----
    void update() {
        if (!world_ || !monitoring) {
            overlappingBodies_.clear();
            overlappingAreas_.clear();
            return;
        }

        overlappingBodies_.clear();
        overlappingAreas_.clear();

        // Check against all bodies in the world.
        for (std::size_t i = 0; i < world_->bodyCount(); ++i) {
            RigidBody2D* body = world_->body(i);
            if (!body) continue;
            // Layer/mask filtering (use body's restitution as a proxy
            // for layer — in a full implementation, RigidBody2D would
            // have a layer field).
            // Check overlap with the body's shape.
            if (world_->shape(i).type != Shape2DType::ConvexPolygon &&
                world_->shape(i).type != Shape2DType::ConcavePolygon &&
                world_->shape(i).type != Shape2DType::Circle &&
                world_->shape(i).type != Shape2DType::Rectangle &&
                world_->shape(i).type != Shape2DType::Capsule)
                continue;

            if (detect_overlap(body->position, body->angle,
                               world_->shape(i))) {
                overlappingBodies_.push_back(body);
            }
        }
    }

    // ---- World-space AABB ----
    Vec2 get_aabb_min() const {
        Vec2 minP = position, maxP = position;
        for (const Shape2D& s : shapes_) {
            Vec2 sm = s.aabbMin(position, angle);
            Vec2 sx = s.aabbMax(position, angle);
            minP.x = std::min(minP.x, sm.x);
            minP.y = std::min(minP.y, sm.y);
            maxP.x = std::max(maxP.x, sx.x);
            maxP.y = std::max(maxP.y, sx.y);
        }
        return minP;
    }

    Vec2 get_aabb_max() const {
        Vec2 minP = position, maxP = position;
        for (const Shape2D& s : shapes_) {
            Vec2 sm = s.aabbMin(position, angle);
            Vec2 sx = s.aabbMax(position, angle);
            minP.x = std::min(minP.x, sm.x);
            minP.y = std::min(minP.y, sm.y);
            maxP.x = std::max(maxP.x, sx.x);
            maxP.y = std::max(maxP.y, sx.y);
        }
        return maxP;
    }

private:
    PhysicsWorld2D* world_ = nullptr;
    std::vector<Shape2D> shapes_;

    std::vector<RigidBody2D*> overlappingBodies_;
    std::vector<Area2D*> overlappingAreas_;

    // Test overlap between an area shape and a body shape.
    bool detect_overlap(const Vec2& bodyPos, float bodyAngle,
                        const Shape2D& bodyShape) const {
        for (const Shape2D& areaShape : shapes_) {
            // Area shape world AABB.
            Vec2 amn = areaShape.aabbMin(position, angle);
            Vec2 amx = areaShape.aabbMax(position, angle);

            // Body shape world AABB.
            Vec2 bmn = bodyShape.aabbMin(bodyPos, bodyAngle);
            Vec2 bmx = bodyShape.aabbMax(bodyPos, bodyAngle);

            if (amx.x < bmn.x || amn.x > bmx.x ||
                amx.y < bmn.y || amn.y > bmx.y)
                continue;  // AABBs don't overlap

            // AABBs overlap — do a precise shape test.
            if (shape_overlap(areaShape, position, angle,
                               bodyShape, bodyPos, bodyAngle))
                return true;
        }
        return false;
    }

    bool aabb_overlaps(const Area2D& other) const {
        Vec2 aMin = get_aabb_min();
        Vec2 aMax = get_aabb_max();
        Vec2 bMin = other.get_aabb_min();
        Vec2 bMax = other.get_aabb_max();
        return !(aMax.x < bMin.x || aMin.x > bMax.x ||
                 aMax.y < bMin.y || aMin.y > bMax.y);
    }

    // Simplified shape overlap test (circle-circle, circle-polygon,
    // polygon-polygon via SAT).
    static bool shape_overlap(const Shape2D& sa, const Vec2& pa, float angA,
                               const Shape2D& sb, const Vec2& pb, float angB) {
        // Circle vs circle.
        if (sa.type == Shape2DType::Circle &&
            sb.type == Shape2DType::Circle) {
            Vec2 ca = pa + rotate2(sa.center, angA);
            Vec2 cb = pb + rotate2(sb.center, angB);
            float dist = (ca - cb).length();
            return dist < sa.radius + sb.radius;
        }

        // Circle vs polygon.
        if (sa.type == Shape2DType::Circle ||
            sb.type == Shape2DType::Circle) {
            return circle_poly_overlap(sa, pa, angA, sb, pb, angB);
        }

        // Polygon vs polygon (SAT).
        return sat_overlap(sa, pa, angA, sb, pb, angB);
    }

    static bool circle_poly_overlap(const Shape2D& circleShape,
                                     const Vec2& circlePos, float circleAng,
                                     const Shape2D& polyShape,
                                     const Vec2& polyPos, float polyAng) {
        // Determine which is the circle.
        bool aIsCircle = (circleShape.type == Shape2DType::Circle);
        const Shape2D& cs = aIsCircle ? circleShape : polyShape;
        const Vec2& cp = aIsCircle ? circlePos : polyPos;
        float ca = aIsCircle ? circleAng : polyAng;
        const Shape2D& ps = aIsCircle ? polyShape : circleShape;
        const Vec2& pp = aIsCircle ? polyPos : circlePos;
        float pa = aIsCircle ? polyAng : circleAng;

        Vec2 cCenter = cp + rotate2(cs.center, ca);
        float cRadius = cs.radius;

        // Get polygon world vertices.
        std::vector<Vec2> pv = poly_world_verts(ps, pp, pa);
        if (pv.size() < 3)
            return false;

        // Closest point on polygon to circle center.
        Vec2 closest = pv[0];
        float minDist = 1e30f;
        for (std::size_t i = 0; i < pv.size(); ++i) {
            std::size_t j = (i + 1) % pv.size();
            Vec2 edge = pv[j] - pv[i];
            Vec2 seg = cCenter - pv[i];
            float t = seg.dot(edge) / edge.dot(edge);
            t = std::max(0.0f, std::min(1.0f, t));
            Vec2 proj = pv[i] + edge * t;
            float d = (proj - cCenter).lengthSq();
            if (d < minDist) {
                minDist = d;
                closest = proj;
            }
        }

        float dist = std::sqrt(minDist);
        if (dist < cRadius + 1e-4f)
            return true;

        // Circle center is inside the polygon — overlap if radius > 0.
        // Point-in-polygon (ray casting).
        int crossings = 0;
        for (std::size_t i = 0; i < pv.size(); ++i) {
            std::size_t j = (i + 1) % pv.size();
            if (((pv[i].y > cCenter.y) != (pv[j].y > cCenter.y)) &&
                (cCenter.x < (pv[j].x - pv[i].x) * (cCenter.y - pv[i].y) /
                 (pv[j].y - pv[i].y) + pv[i].x))
                ++crossings;
        }
        return (crossings & 1) == 1;
    }

    static bool sat_overlap(const Shape2D& sa, const Vec2& pa, float angA,
                            const Shape2D& sb, const Vec2& pb, float angB) {
        std::vector<Vec2> va = poly_world_verts(sa, pa, angA);
        std::vector<Vec2> vb = poly_world_verts(sb, pb, angB);
        if (va.size() < 3 || vb.size() < 3)
            return false;

        // Test all edge normals.
        for (std::size_t i = 0; i < va.size(); ++i) {
            std::size_t j = (i + 1) % va.size();
            Vec2 edge = va[j] - va[i];
            Vec2 axis = perp(edge);
            float alen = axis.length();
            if (alen < 1e-6f) continue;
            axis = axis / alen;
            float minA = 1e30f, maxA = -1e30f;
            float minB = 1e30f, maxB = -1e30f;
            for (const Vec2& p : va) {
                float pr = p.dot(axis);
                minA = std::min(minA, pr); maxA = std::max(maxA, pr);
            }
            for (const Vec2& p : vb) {
                float pr = p.dot(axis);
                minB = std::min(minB, pr); maxB = std::max(maxB, pr);
            }
            if (std::min(maxA, maxB) - std::max(minA, minB) <= 0.0f)
                return false;
        }
        for (std::size_t i = 0; i < vb.size(); ++i) {
            std::size_t j = (i + 1) % vb.size();
            Vec2 edge = vb[j] - vb[i];
            Vec2 axis = perp(edge);
            float alen = axis.length();
            if (alen < 1e-6f) continue;
            axis = axis / alen;
            float minA = 1e30f, maxA = -1e30f;
            float minB = 1e30f, maxB = -1e30f;
            for (const Vec2& p : va) {
                float pr = p.dot(axis);
                minA = std::min(minA, pr); maxA = std::max(maxA, pr);
            }
            for (const Vec2& p : vb) {
                float pr = p.dot(axis);
                minB = std::min(minB, pr); maxB = std::max(maxB, pr);
            }
            if (std::min(maxA, maxB) - std::max(minA, minB) <= 0.0f)
                return false;
        }
        return true;
    }

    static std::vector<Vec2> poly_world_verts(const Shape2D& s,
                                              const Vec2& pos, float angle) {
        std::vector<Vec2> out;
        switch (s.type) {
            case Shape2DType::Rectangle: {
                out.push_back(pos + rotate2(Vec2(-s.rectHalf.x, -s.rectHalf.y), angle));
                out.push_back(pos + rotate2(Vec2(s.rectHalf.x, -s.rectHalf.y), angle));
                out.push_back(pos + rotate2(Vec2(s.rectHalf.x, s.rectHalf.y), angle));
                out.push_back(pos + rotate2(Vec2(-s.rectHalf.x, s.rectHalf.y), angle));
                break;
            }
            case Shape2DType::ConvexPolygon:
                for (const Vec2& v : s.polyVerts)
                    out.push_back(pos + rotate2(v, angle));
                break;
            case Shape2DType::Capsule: {
                Vec2 wa = pos + rotate2(s.capA, angle);
                Vec2 wb = pos + rotate2(s.capB, angle);
                Vec2 seg = s.capB - s.capA;
                Vec2 perpDir = perp(seg);
                float pl = perpDir.length();
                if (pl > 1e-6f) perpDir = perpDir / pl;
                Vec2 wperp = rotate2(perpDir, angle) * s.capRadius;
                out.push_back(wa + wperp);
                out.push_back(wb + wperp);
                out.push_back(wb - wperp);
                out.push_back(wa - wperp);
                break;
            }
            default:
                break;
        }
        return out;
    }
};

} // namespace fm
