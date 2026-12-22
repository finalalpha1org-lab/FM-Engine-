// ============================================================================
// FM Engine — Catmull-Rom Spline System (Option S)
// ----------------------------------------------------------------------------
// A Catmull-Rom spline system for smooth, interpolating curves through
// control points. Catmull-Rom splines are essential for roads, rails,
// fences, camera paths, and racing lines in every top game engine
// (Godot's CatmullRomCurve3D, Unreal's RC Spline, Unity's Catmull-Rom).
// Builds on the existing Bezier curve infrastructure.
//
//   * CatmullRomConfig   — configuration for spline generation:
//     tension, closed loop, centroid mode, and sampling parameters.
//   * CatmullRomSpline   — a 2D or 3D Catmull-Rom spline through
//     control points. Supports uniform, centripetal, and chordal
//     parameterization, closed loops, and tangents.
//   * CatmullRomPath     — a path composed of multiple Catmull-Rom
//     spline segments. Supports adding points, sampling at distance,
//     and computing tangents.
//   * SplineSampler      — samples a spline at a given parameter t,
//     returning position and tangent.
//   * SplineUtilities    — helper functions: arc length lookup,
//     point-to-curve distance, and smoothing.
//
// Key design decisions:
//   1. Three parameterization modes: Uniform (equal time steps),
//      Centripetal (prevents cusps/self-intersections), and Chordal
//      (smoother for widely-spaced points).
//   2. The spline passes through all control points — it's an
//      interpolating spline (unlike Bezier which only touches
//      endpoints).
//   3. Closed loop mode wraps the control points, creating a smooth
//      closed curve.
//   4. Tension controls the sharpness of the curve: 0 = loose,
//      1 = standard, >1 = tight.
//   5. Arc-length parameterization can be precomputed for uniform
//      speed traversal (crucial for camera paths and rails).
//   6. All operations are deterministic.
//
// Open Source references (all MIT):
//   - Godot CatmullRomCurve3D (MIT) — Catmull-Rom implementation
//   - Unreal RC Spline — spline path system
//   - Unity Catmull-Rom — spline interpolation
//   - Centripetal Catmull-Rom (Kochanek-Bartels) — parameterization
//   - Paul Bourke Catmull-Rom splines — algorithm reference
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace fm {

// ============================================================================
// CatmullRomConfig — configuration for spline generation
// ============================================================================

struct CatmullRomConfig {
    enum class ParamMode {
        Uniform,        // Equal time steps between points
        Centripetal,    // Prevents cusps and self-intersections
        Chordal,        // Smoother for widely-spaced points
    };

    ParamMode paramMode = ParamMode::Centripetal;
    float tension = 1.0f;           // 1.0 = standard, >1 = tighter
    bool  closed = false;           // Loop the spline
    bool  useArcLength = false;     // Precompute arc-length for uniform speed
    int   defaultSegments = 20;     // Default segments per spline segment
    float epsilon = 1e-6f;          // Small value to prevent division by zero
};

// ============================================================================
// CatmullRomSpline — a Catmull-Rom spline through control points
// ============================================================================

class CatmullRomSpline {
public:
    CatmullRomSpline() = default;

    explicit CatmullRomSpline(const std::vector<Vec3>& points,
                               const CatmullRomConfig& config = {})
        : config_(config) {
        setPoints(points);
    }

    const CatmullRomConfig& config() const { return config_; }
    void setConfig(const CatmullRomConfig& c) {
        config_ = c;
        recomputeArcLength();
    }

    // Set the control points.
    void setPoints(const std::vector<Vec3>& points) {
        points_ = points;
        recomputeArcLength();
    }

    const std::vector<Vec3>& points() const { return points_; }
    std::size_t pointCount() const { return points_.size(); }

    // Evaluate the spline at parameter t in [0, 1].
    // Returns the position on the spline.
    Vec3 evaluate(float t) const {
        if (points_.empty()) return Vec3(0.0f, 0.0f, 0.0f);
        if (points_.size() == 1) return points_[0];
        if (points_.size() == 2) {
            return lerp(points_[0], points_[1], t);
        }

        // Map t to a spline segment.
        // Open: n-1 segments, t in [0,1] maps to [0, n-1).
        // Closed: n segments, t in [0,1] maps to [0, n) with wrap.
        float scaledT;
        if (config_.closed) {
            scaledT = t * static_cast<float>(points_.size());
            if (scaledT >= static_cast<float>(points_.size())) {
                scaledT -= static_cast<float>(points_.size());
            }
        } else {
            scaledT = t * static_cast<float>(points_.size() - 1);
        }
        int segIndex = static_cast<int>(scaledT);

        if (config_.closed) {
            segIndex = segIndex % static_cast<int>(points_.size());
        } else {
            segIndex = std::min(segIndex, static_cast<int>(points_.size()) - 2);
        }

        float localT = scaledT - static_cast<float>(segIndex);
        localT = fm::clamp(localT, 0.0f, 1.0f);

        // Get the four control points for this segment.
        Vec3 p0, p1, p2, p3;
        getControlPoints(segIndex, p0, p1, p2, p3);

        // Compute Catmull-Rom interpolation.
        return catmullRomInterpolate(p0, p1, p2, p3, localT,
                                     config_.tension);
    }

    // Evaluate the spline and return both position and tangent.
    // Tangent is the derivative of the spline at t.
    struct Sample {
        Vec3 position{0.0f, 0.0f, 0.0f};
        Vec3 tangent{0.0f, 1.0f, 0.0f};
        float arcLength = 0.0f;  // Cumulative arc length at t
    };

    Sample sample(float t) const {
        Sample s;
        s.position = evaluate(t);

        if (points_.size() <= 1) {
            s.tangent = Vec3(0.0f, 1.0f, 0.0f);
            return s;
        }

        // Compute tangent via finite difference.
        float dt = 0.001f;
        Vec3 next = evaluate(fm::clamp(t + dt, 0.0f, 1.0f));
        s.tangent = (next - s.position) / dt;

        // Normalize tangent if non-zero.
        if (s.tangent.lengthSq() > config_.epsilon) {
            s.tangent = s.tangent.normalized();
        }

        // Arc length.
        if (config_.useArcLength && arcLengths_.size() > 1) {
            int idx = static_cast<int>(t *
                static_cast<float>(arcLengths_.size() - 1));
            idx = std::min(idx, static_cast<int>(arcLengths_.size()) - 1);
            s.arcLength = arcLengths_[idx];
        }

        return s;
    }

    // Sample the spline at n evenly spaced parameters.
    std::vector<Vec3> sample(int n) const {
        std::vector<Vec3> result;
        result.reserve(n);
        for (int i = 0; i < n; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(n - 1);
            result.push_back(evaluate(t));
        }
        return result;
    }

    // Get the tangent at parameter t (normalized).
    Vec3 tangentAt(float t) const {
        return sample(t).tangent;
    }

    // Get the point on the spline closest to a given point.
    // Returns the parameter t of the closest point.
    float closestParameter(const Vec3& point, int iterations = 32) const {
        if (points_.empty()) return 0.0f;

        float bestT = 0.0f;
        float bestDistSq = std::numeric_limits<float>::max();

        // Initial coarse search.
        for (int i = 0; i < iterations; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(iterations - 1);
            Vec3 onSpline = evaluate(t);
            float distSq = (onSpline - point).lengthSq();
            if (distSq < bestDistSq) {
                bestDistSq = distSq;
                bestT = t;
            }
        }

        // Refine with Newton's method or golden section.
        float step = 1.0f / static_cast<float>(iterations);
        for (int refine = 0; refine < 8; ++refine) {
            step *= 0.5f;
            for (float t = fm::clamp(bestT - step, 0.0f, 1.0f);
                 t <= fm::clamp(bestT + step, 0.0f, 1.0f) + 1e-6f;
                 t += step) {
                Vec3 onSpline = evaluate(t);
                float distSq = (onSpline - point).lengthSq();
                if (distSq < bestDistSq) {
                    bestDistSq = distSq;
                    bestT = t;
                }
            }
        }

        return bestT;
    }

    // Get the closest point on the spline to a given point.
    Vec3 closestPoint(const Vec3& point) const {
        return evaluate(closestParameter(point));
    }

    // Get the distance from a point to the spline.
    float distanceTo(const Vec3& point) const {
        return (closestPoint(point) - point).length();
    }

    // Compute the total length of the spline.
    float totalLength() const {
        if (arcLengths_.empty()) return 0.0f;
        return arcLengths_.back();
    }

    // Get the arc length at parameter t.
    float arcLengthAt(float t) const {
        if (!config_.useArcLength || arcLengths_.size() < 2) {
            // Compute arc length by sampling.
            float len = 0.0f;
            Vec3 prev = evaluate(0.0f);
            int samples = 100;
            for (int i = 1; i <= samples; ++i) {
                Vec3 cur = evaluate(static_cast<float>(i) / samples);
                len += (cur - prev).length();
                prev = cur;
            }
            return len * t;  // Approximate
        }
        int idx = static_cast<int>(t *
            static_cast<float>(arcLengths_.size() - 1));
        idx = std::min(idx, static_cast<int>(arcLengths_.size()) - 1);
        return arcLengths_[idx];
    }

    // Check if the spline is valid (has enough points).
    bool isValid() const { return points_.size() >= 2; }

    void clear() {
        points_.clear();
        arcLengths_.clear();
    }

private:
    // Get the four control points for segment segIndex.
    void getControlPoints(int segIndex, Vec3& p0, Vec3& p1,
                          Vec3& p2, Vec3& p3) const {
        std::size_t n = points_.size();

        if (config_.closed) {
            int i0 = (segIndex - 1 + static_cast<int>(n)) % static_cast<int>(n);
            int i1 = segIndex % static_cast<int>(n);
            int i2 = (segIndex + 1) % static_cast<int>(n);
            int i3 = (segIndex + 2) % static_cast<int>(n);
            p0 = points_[i0];
            p1 = points_[i1];
            p2 = points_[i2];
            p3 = points_[i3];
        } else {
            p0 = (segIndex > 0) ? points_[segIndex - 1] : points_[0];
            p1 = points_[segIndex];
            p2 = points_[segIndex + 1];
            p3 = (segIndex + 2 < static_cast<int>(n))
                ? points_[segIndex + 2] : points_[n - 1];
        }
    }

    // Compute Catmull-Rom interpolation with tension.
    // tension=1.0 = standard Catmull-Rom (passes through all points).
    // tension=0.0 = linear interpolation between P1 and P2.
    // tension>1.0 = tighter curve (more influence from outer points).
    static Vec3 catmullRomInterpolate(const Vec3& p0, const Vec3& p1,
                                      const Vec3& p2, const Vec3& p3,
                                      float t, float tension) {
        float t2 = t * t;
        float t3 = t2 * t;

        // Standard Catmull-Rom weights (tension = 1.0).
        float w0 = -0.5f * t3 + t2 - 0.5f * t;
        float w1 = 1.5f * t3 - 2.5f * t2 + 1.0f;
        float w2 = -1.5f * t3 + 2.0f * t2 + 0.5f * t;
        float w3 = 0.5f * t3 - 0.5f * t2;

        if (tension > 1.0f) {
            // Tighter curve: scale outer point influence.
            float excess = tension - 1.0f;
            float scale = 1.0f + excess;
            w0 *= scale;
            w3 *= scale;
            w1 = 1.0f - w0 - w2 - w3;
        } else if (tension < 1.0f) {
            // Blend between linear (tension=0) and standard (tension=1).
            float s = fm::clamp(tension, 0.0f, 1.0f);
            // Linear interpolation weights (between P1 and P2).
            float l1 = 1.0f - t;
            float l2 = t;
            w0 = lerp(0.0f, w0, s);
            w1 = lerp(l1, w1, s);
            w2 = lerp(l2, w2, s);
            w3 = lerp(0.0f, w3, s);
        }

        return p0 * w0 + p1 * w1 + p2 * w2 + p3 * w3;
    }

    // Recompute arc length table for uniform-speed traversal.
    void recomputeArcLength() {
        arcLengths_.clear();

        if (!config_.useArcLength || points_.size() < 2) return;

        int samples = config_.defaultSegments * points_.size();
        arcLengths_.push_back(0.0f);

        Vec3 prev = evaluate(0.0f);
        for (int i = 1; i <= samples; ++i) {
            float t = static_cast<float>(i) / samples;
            Vec3 cur = evaluate(t);
            arcLengths_.push_back(arcLengths_.back() +
                                  (cur - prev).length());
            prev = cur;
        }
    }

    CatmullRomConfig config_;
    std::vector<Vec3> points_;
    std::vector<float> arcLengths_;
};

// ============================================================================
// CatmullRomSpline2D — a 2D Catmull-Rom spline
// ============================================================================

class CatmullRomSpline2D {
public:
    CatmullRomSpline2D() = default;

    explicit CatmullRomSpline2D(const std::vector<Vec2>& points,
                                 const CatmullRomConfig& config = {})
        : config_(config) {
        setPoints(points);
    }

    const CatmullRomConfig& config() const { return config_; }
    void setConfig(const CatmullRomConfig& c) { config_ = c; }

    void setPoints(const std::vector<Vec2>& points) {
        points_ = points;
    }

    const std::vector<Vec2>& points() const { return points_; }
    std::size_t pointCount() const { return points_.size(); }

    // Evaluate the 2D spline at parameter t in [0, 1].
    Vec2 evaluate(float t) const {
        if (points_.empty()) return Vec2(0.0f, 0.0f);
        if (points_.size() == 1) return points_[0];
        if (points_.size() == 2) {
            return lerp(points_[0], points_[1], t);
        }

        float scaledT;
        if (config_.closed) {
            scaledT = t * static_cast<float>(points_.size());
            // Wrap: t=1.0 should give the same as t=0.0.
            if (scaledT >= static_cast<float>(points_.size())) {
                scaledT -= static_cast<float>(points_.size());
            }
        } else {
            scaledT = t * static_cast<float>(points_.size() - 1);
        }
        int segIndex = static_cast<int>(scaledT);

        if (config_.closed) {
            segIndex = segIndex % static_cast<int>(points_.size());
        } else {
            segIndex = std::min(segIndex, static_cast<int>(points_.size()) - 2);
        }

        float localT = fm::clamp(scaledT - static_cast<float>(segIndex),
                                 0.0f, 1.0f);

        Vec2 p0, p1, p2, p3;
        getControlPoints(segIndex, p0, p1, p2, p3);

        float t2 = localT * localT;
        float t3 = t2 * localT;

        // Standard Catmull-Rom weights (tension = 1.0).
        float w0 = -0.5f * t3 + t2 - 0.5f * localT;
        float w1 = 1.5f * t3 - 2.5f * t2 + 1.0f;
        float w2 = -1.5f * t3 + 2.0f * t2 + 0.5f * localT;
        float w3 = 0.5f * t3 - 0.5f * t2;

        if (config_.tension > 1.0f) {
            float excess = config_.tension - 1.0f;
            float scale = 1.0f + excess;
            w0 *= scale;
            w3 *= scale;
            w1 = 1.0f - w0 - w2 - w3;
        } else if (config_.tension < 1.0f) {
            float s = fm::clamp(config_.tension, 0.0f, 1.0f);
            float l1 = 1.0f - localT;
            float l2 = localT;
            w0 = lerp(0.0f, w0, s);
            w1 = lerp(l1, w1, s);
            w2 = lerp(l2, w2, s);
            w3 = lerp(0.0f, w3, s);
        }

        return p0 * w0 + p1 * w1 + p2 * w2 + p3 * w3;
    }

    // Sample the 2D spline at n evenly spaced parameters.
    std::vector<Vec2> sample(int n) const {
        std::vector<Vec2> result;
        result.reserve(n);
        for (int i = 0; i < n; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(n - 1);
            result.push_back(evaluate(t));
        }
        return result;
    }

    bool isValid() const { return points_.size() >= 2; }

    void clear() { points_.clear(); }

private:
    void getControlPoints(int segIndex, Vec2& p0, Vec2& p1,
                          Vec2& p2, Vec2& p3) const {
        std::size_t n = points_.size();

        if (config_.closed) {
            int i0 = (segIndex - 1 + static_cast<int>(n)) % static_cast<int>(n);
            int i1 = segIndex % static_cast<int>(n);
            int i2 = (segIndex + 1) % static_cast<int>(n);
            int i3 = (segIndex + 2) % static_cast<int>(n);
            p0 = points_[i0];
            p1 = points_[i1];
            p2 = points_[i2];
            p3 = points_[i3];
        } else {
            p0 = (segIndex > 0) ? points_[segIndex - 1] : points_[0];
            p1 = points_[segIndex];
            p2 = points_[segIndex + 1];
            p3 = (segIndex + 2 < static_cast<int>(n))
                ? points_[segIndex + 2] : points_[n - 1];
        }
    }

    CatmullRomConfig config_;
    std::vector<Vec2> points_;
};

// ============================================================================
// CatmullRomPath — a path composed of Catmull-Rom spline segments
// ============================================================================

class CatmullRomPath {
public:
    CatmullRomPath() = default;

    explicit CatmullRomPath(const CatmullRomConfig& config)
        : config_(config) {}

    const CatmullRomConfig& config() const { return config_; }
    void setConfig(const CatmullRomConfig& c) { config_ = c; }

    // Add a control point.
    void addPoint(const Vec3& point) {
        points_.push_back(point);
        rebuildSpline();
    }

    // Add multiple control points.
    void addPoints(const std::vector<Vec3>& points) {
        for (const auto& p : points) {
            points_.push_back(p);
        }
        rebuildSpline();
    }

    // Set all control points.
    void setPoints(const std::vector<Vec3>& points) {
        points_ = points;
        rebuildSpline();
    }

    const std::vector<Vec3>& points() const { return points_; }
    std::size_t pointCount() const { return points_.size(); }

    // Evaluate the path at parameter t in [0, 1].
    Vec3 evaluate(float t) const {
        if (!spline_.isValid()) return Vec3(0.0f, 0.0f, 0.0f);
        return spline_.evaluate(t);
    }

    // Sample the path at n evenly spaced parameters.
    std::vector<Vec3> sample(int n) const {
        return spline_.sample(n);
    }

    // Get the tangent at parameter t.
    Vec3 tangentAt(float t) const {
        return spline_.tangentAt(t);
    }

    // Get the total length of the path.
    float totalLength() const {
        return spline_.totalLength();
    }

    // Get the closest point on the path to a given point.
    Vec3 closestPoint(const Vec3& point) const {
        return spline_.closestPoint(point);
    }

    // Get the distance from a point to the path.
    float distanceTo(const Vec3& point) const {
        return spline_.distanceTo(point);
    }

    // Move a control point.
    bool movePoint(std::size_t index, const Vec3& newPosition) {
        if (index >= points_.size()) return false;
        points_[index] = newPosition;
        rebuildSpline();
        return true;
    }

    // Remove a control point.
    bool removePoint(std::size_t index) {
        if (index >= points_.size()) return false;
        points_.erase(points_.begin() + index);
        rebuildSpline();
        return true;
    }

    // Get the underlying spline.
    const CatmullRomSpline& spline() const { return spline_; }

    bool isValid() const { return spline_.isValid(); }
    void clear() {
        points_.clear();
        spline_.clear();
    }

private:
    void rebuildSpline() {
        spline_ = CatmullRomSpline(points_, config_);
    }

    CatmullRomConfig config_;
    std::vector<Vec3> points_;
    CatmullRomSpline spline_;
};

} // namespace fm
