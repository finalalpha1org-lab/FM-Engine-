// ============================================================================
// FM Engine — Math: Bezier Curve System (Step 27n)
// ----------------------------------------------------------------------------
// Provides Bezier curve evaluation for 2D and 3D, plus a Path abstraction
// that chains multiple curve segments for complex paths (e.g. camera
// paths, sprite movement, AI patrol routes).
//
//   BezierCurve2D   — 2D Bezier curve with N control points
//   BezierCurve3D   — 3D Bezier curve with N control points
//   Path            — a chain of curve segments with traversal
//   BezierUtils     — de Casteljau evaluation helper
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstddef>
#include <vector>

#include "core/Math.h"

namespace fm {

// ============================================================================
// Bezier evaluation helpers (de Casteljau)
// ============================================================================

// Evaluates a 1D linear interpolation between two values at parameter t
// in [0, 1].
template <typename T>
T lerpValue(const T& a, const T& b, float t) {
    return a + (b - a) * t;
}

// De Casteljau evaluation for a 1D scalar Bezier curve.
// points: control values, t: parameter in [0, 1].
template <typename T>
T bezierEvaluate(const std::vector<T>& points, float t) {
    std::size_t n = points.size();
    if (n == 0) return T{};
    if (n == 1) return points[0];

    std::vector<T> tmp = points;
    for (std::size_t level = 1; level < n; ++level) {
        for (std::size_t i = 0; i < n - level; ++i) {
            tmp[i] = lerpValue(tmp[i], tmp[i + 1], t);
        }
    }
    return tmp[0];
}

// ============================================================================
// BezierCurve2D — N-control-point 2D Bezier curve
// ============================================================================

// A 2D Bezier curve defined by control points. Evaluated via
// de Casteljau's algorithm for arbitrary control-point count.
struct BezierCurve2D {
    std::vector<Vec2> controlPoints;

    BezierCurve2D() = default;

    explicit BezierCurve2D(const std::vector<Vec2>& points) : controlPoints(points) {}

    void setControlPoints(const std::vector<Vec2>& points) {
        controlPoints = points;
    }

    const std::vector<Vec2>& getControlPoints() const { return controlPoints; }

    bool isValid() const { return controlPoints.size() >= 2; }

    // Evaluates the curve at parameter t in [0, 1].
    Vec2 evaluate(float t) const {
        if (controlPoints.empty()) return Vec2(0.0f, 0.0f);
        if (controlPoints.size() == 1) return controlPoints[0];

        t = fm::clamp(t, 0.0f, 1.0f);

        // De Casteljau on 2D points.
        std::vector<Vec2> tmp = controlPoints;
        std::size_t n = controlPoints.size();
        for (std::size_t level = 1; level < n; ++level) {
            for (std::size_t i = 0; i < n - level; ++i) {
                tmp[i] = fm::lerp(tmp[i], tmp[i + 1], t);
            }
        }
        return tmp[0];
    }

    // Returns the derivative (tangent) at parameter t in [0, 1].
    Vec2 derivative(float t) const {
        if (controlPoints.size() < 2) return Vec2(0.0f, 0.0f);
        t = fm::clamp(t, 0.0f, 1.0f);

        // The derivative of a Bezier curve is a Bezier curve of degree
        // n-1 with control points (n-1)*(P_{i+1} - P_i).
        std::vector<Vec2> derivPoints;
        for (std::size_t i = 0; i < controlPoints.size() - 1; ++i) {
            derivPoints.push_back((controlPoints[i + 1] - controlPoints[i]) *
                                   (static_cast<float>(controlPoints.size() - 1)));
        }
        // Evaluate the derivative curve at t.
        std::vector<Vec2> tmp = derivPoints;
        std::size_t n = derivPoints.size();
        for (std::size_t level = 1; level < n; ++level) {
            for (std::size_t i = 0; i < n - level; ++i) {
                tmp[i] = fm::lerp(tmp[i], tmp[i + 1], t);
            }
        }
        return tmp[0];
    }

    // Samples the curve at n+1 evenly spaced parameters, returning the
    // sampled points.
    std::vector<Vec2> sample(int n) const {
        std::vector<Vec2> result;
        if (n < 2) {
            result.push_back(evaluate(0.0f));
            result.push_back(evaluate(1.0f));
            return result;
        }
        for (int i = 0; i <= n; ++i) {
            result.push_back(evaluate(static_cast<float>(i) / static_cast<float>(n)));
        }
        return result;
    }

    // Approximate arc length via sampling.
    float arcLength(int samples = 100) const {
        if (controlPoints.size() < 2) return 0.0f;
        Vec2 prev = evaluate(0.0f);
        float length = 0.0f;
        for (int i = 1; i <= samples; ++i) {
            Vec2 cur = evaluate(static_cast<float>(i) / static_cast<float>(samples));
            length += (cur - prev).length();
            prev = cur;
        }
        return length;
    }
};

// ============================================================================
// BezierCurve3D — N-control-point 3D Bezier curve
// ============================================================================

// A 3D Bezier curve defined by control points. Evaluated via
// de Casteljau's algorithm for arbitrary control-point count.
struct BezierCurve3D {
    std::vector<Vec3> controlPoints;

    BezierCurve3D() = default;

    explicit BezierCurve3D(const std::vector<Vec3>& points) : controlPoints(points) {}

    void setControlPoints(const std::vector<Vec3>& points) {
        controlPoints = points;
    }

    const std::vector<Vec3>& getControlPoints() const { return controlPoints; }

    bool isValid() const { return controlPoints.size() >= 2; }

    // Evaluates the curve at parameter t in [0, 1].
    Vec3 evaluate(float t) const {
        if (controlPoints.empty()) return Vec3(0.0f, 0.0f, 0.0f);
        if (controlPoints.size() == 1) return controlPoints[0];

        t = fm::clamp(t, 0.0f, 1.0f);

        // De Casteljau on 3D points.
        std::vector<Vec3> tmp = controlPoints;
        std::size_t n = controlPoints.size();
        for (std::size_t level = 1; level < n; ++level) {
            for (std::size_t i = 0; i < n - level; ++i) {
                tmp[i] = fm::lerp(tmp[i], tmp[i + 1], t);
            }
        }
        return tmp[0];
    }

    // Returns the derivative (tangent) at parameter t in [0, 1].
    Vec3 derivative(float t) const {
        if (controlPoints.size() < 2) return Vec3(0.0f, 0.0f, 0.0f);
        t = fm::clamp(t, 0.0f, 1.0f);

        std::vector<Vec3> derivPoints;
        for (std::size_t i = 0; i < controlPoints.size() - 1; ++i) {
            derivPoints.push_back((controlPoints[i + 1] - controlPoints[i]) *
                                   (static_cast<float>(controlPoints.size() - 1)));
        }
        std::vector<Vec3> tmp = derivPoints;
        std::size_t n = derivPoints.size();
        for (std::size_t level = 1; level < n; ++level) {
            for (std::size_t i = 0; i < n - level; ++i) {
                tmp[i] = fm::lerp(tmp[i], tmp[i + 1], t);
            }
        }
        return tmp[0];
    }

    // Samples the curve at n+1 evenly spaced parameters.
    std::vector<Vec3> sample(int n) const {
        std::vector<Vec3> result;
        if (n < 2) {
            result.push_back(evaluate(0.0f));
            result.push_back(evaluate(1.0f));
            return result;
        }
        for (int i = 0; i <= n; ++i) {
            result.push_back(evaluate(static_cast<float>(i) / static_cast<float>(n)));
        }
        return result;
    }

    // Approximate arc length via sampling.
    float arcLength(int samples = 100) const {
        if (controlPoints.size() < 2) return 0.0f;
        Vec3 prev = evaluate(0.0f);
        float length = 0.0f;
        for (int i = 1; i <= samples; ++i) {
            Vec3 cur = evaluate(static_cast<float>(i) / static_cast<float>(samples));
            length += (cur - prev).length();
            prev = cur;
        }
        return length;
    }
};

// ============================================================================
// Path — a chain of 2D Bezier segments for traversal
// ============================================================================

// A chain of 2D Bezier curve segments. Provides traversal along the
// entire path, computing the position at a given distance (0 to
// totalLength).
class Path {
public:
    // Add a Bezier segment. The start of the first segment should
    // match the start of the path; each subsequent segment's start
    // should match the previous segment's end.
    void addSegment(const BezierCurve2D& curve) {
        segments_.push_back(curve);
        recomputeLengths();
    }

    // Add a segment from control points.
    void addSegment(const std::vector<Vec2>& controlPoints) {
        segments_.emplace_back(controlPoints);
        recomputeLengths();
    }

    void clear() {
        segments_.clear();
        segmentLengths_.clear();
        cumulativeLengths_.clear();
        totalLength_ = 0.0f;
    }

    std::size_t segmentCount() const { return segments_.size(); }
    float totalLength() const { return totalLength_; }

    // Returns the position along the path at parameter t in [0, 1],
    // where t maps proportionally to arc length.
    Vec2 evaluate(float t) const {
        if (segments_.empty()) return Vec2(0.0f, 0.0f);
        t = fm::clamp(t, 0.0f, 1.0f);

        if (segments_.size() == 1) {
            return segments_[0].evaluate(t);
        }

        // Map t to a distance along the path.
        float dist = t * totalLength_;
        return evaluateAtDistance(dist);
    }

    // Returns the position along the path at the given arc distance.
    Vec2 evaluateAtDistance(float distance) const {
        if (segments_.empty()) return Vec2(0.0f, 0.0f);
        if (totalLength_ <= 0.0f) return segments_[0].evaluate(0.0f);

        distance = fm::clamp(distance, 0.0f, totalLength_);

        // Find the segment containing this distance.
        for (std::size_t i = 0; i < segments_.size(); ++i) {
            if (distance <= cumulativeLengths_[i]) {
                float segStart = (i > 0) ? cumulativeLengths_[i - 1] : 0.0f;
                float localDist = distance - segStart;
                float localT = segmentLengths_[i] > 0.0f
                                   ? localDist / segmentLengths_[i]
                                   : 0.0f;
                return segments_[i].evaluate(localT);
            }
        }

        // Distance exceeds total: return last point.
        return segments_.back().evaluate(1.0f);
    }

    // Returns the tangent (normalized direction) at parameter t in [0, 1].
    Vec2 tangentAtDistance(float distance) const {
        if (segments_.empty()) return Vec2(1.0f, 0.0f);
        if (totalLength_ <= 0.0f) return Vec2(1.0f, 0.0f);

        distance = fm::clamp(distance, 0.0f, totalLength_);

        for (std::size_t i = 0; i < segments_.size(); ++i) {
            if (distance <= cumulativeLengths_[i]) {
                float segStart = (i > 0) ? cumulativeLengths_[i - 1] : 0.0f;
                float localDist = distance - segStart;
                float localT = segmentLengths_[i] > 0.0f
                                   ? localDist / segmentLengths_[i]
                                   : 0.0f;
                Vec2 deriv = segments_[i].derivative(localT);
                float len = deriv.length();
                if (len > 0.001f) return deriv / len;
                return Vec2(1.0f, 0.0f);
            }
        }
        return Vec2(1.0f, 0.0f);
    }

    // Returns the point at parameter t as a 3D point (z = 0).
    Vec3 evaluate3D(float t) const {
        Vec2 p = evaluate(t);
        return Vec3(p.x, p.y, 0.0f);
    }

private:
    std::vector<BezierCurve2D> segments_;
    std::vector<float> segmentLengths_;
    std::vector<float> cumulativeLengths_;
    float totalLength_ = 0.0f;

    void recomputeLengths() {
        segmentLengths_.clear();
        cumulativeLengths_.clear();
        totalLength_ = 0.0f;

        for (const auto& seg : segments_) {
            float len = seg.arcLength();
            segmentLengths_.push_back(len);
            totalLength_ += len;
            cumulativeLengths_.push_back(totalLength_);
        }
    }
};

} // namespace fm
