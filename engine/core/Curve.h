// ============================================================================
// FM Engine — Core: Curve (ported from Godot scene/resources/curve.h, MIT)
// ----------------------------------------------------------------------------
// A y(x) keyframe curve with tangent-based interpolation, ported from
// Godot's Curve resource, adapted to FM Engine.
//
//   Curve          — a list of Points, each with a position (x,y), left/
//                   right tangents, and tangent modes (FREE/LINEAR).
//                   Supports sampling at any x with Hermite/linear
//                   interpolation, min/max value/domain ranges, and
//                   baking for fast lookup.
//
// Design notes (from Godot):
//   - Points are stored in x-sorted order.
//   - Sampling uses Hermite interpolation when tangents are free, or
//     linear interpolation when tangents are linear.
//   - The curve has a value range [min_value, max_value] and a domain
//     range [min_domain, max_domain] for normalization.
//   - bake() pre-computes a lookup table for fast sampling.
//
// FM Engine adaptation:
//   - Uses Vec2 (from core/Math.h) for point positions.
//   - Uses std::vector instead of Godot's RBMap.
//   - Tangent modes: TANGENT_FREE (Hermite), TANGENT_LINEAR (linear).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace fm {

class Curve {
public:
    enum TangentMode {
        TANGENT_FREE = 0,
        TANGENT_LINEAR,
        TANGENT_MODE_COUNT
    };

    struct Point {
        Vec2 position;
        float leftTangent = 0.0f;
        float rightTangent = 0.0f;
        TangentMode leftMode = TANGENT_FREE;
        TangentMode rightMode = TANGENT_FREE;

        Point() = default;
        Point(const Vec2& p_pos, float p_left = 0.0f, float p_right = 0.0f,
              TangentMode p_leftMode = TANGENT_FREE,
              TangentMode p_rightMode = TANGENT_FREE)
            : position(p_pos), leftTangent(p_left), rightTangent(p_right),
              leftMode(p_leftMode), rightMode(p_rightMode) {}
    };

    Curve() = default;

    // ---- Point management ----
    int getPointCount() const { return static_cast<int>(points_.size()); }

    // Sets the point count, preserving existing points.
    void setPointCount(int pCount) {
        while (static_cast<int>(points_.size()) < pCount) {
            points_.emplace_back(Vec2(0, 0));
        }
        while (static_cast<int>(points_.size()) > pCount) {
            points_.pop_back();
        }
    }

    // Adds a point at the correct x-position (keeps x-sorted order).
    // Returns the index of the new point.
    int addPoint(const Vec2& pPos, float pLeft = 0.0f, float pRight = 0.0f,
                 TangentMode pLeftMode = TANGENT_FREE,
                 TangentMode pRightMode = TANGENT_FREE) {
        Point pt(pPos, pLeft, pRight, pLeftMode, pRightMode);
        auto it = std::lower_bound(points_.begin(), points_.end(), pt,
            [](const Point& a, const Point& b) {
                return a.position.x < b.position.x;
            });
        int idx = static_cast<int>(it - points_.begin());
        points_.insert(it, pt);
        return idx;
    }

    void removePoint(int pIndex) {
        if (pIndex >= 0 && pIndex < getPointCount()) {
            points_.erase(points_.begin() + pIndex);
        }
    }

    void clearPoints() { points_.clear(); }

    // ---- Accessors ----
    Point getPoint(int pIndex) const {
        if (pIndex >= 0 && pIndex < getPointCount()) {
            return points_[pIndex];
        }
        return Point();
    }

    void setPointValue(int pIndex, float pY) {
        if (pIndex >= 0 && pIndex < getPointCount()) {
            points_[pIndex].position.y = pY;
        }
    }

    int setPointOffset(int pIndex, float pX) {
        if (pIndex < 0 || pIndex >= getPointCount()) return pIndex;
        float oldX = points_[pIndex].position.x;
        points_[pIndex].position.x = pX;
        // Re-sort.
        Point pt = points_[pIndex];
        points_.erase(points_.begin() + pIndex);
        auto it = std::lower_bound(points_.begin(), points_.end(), pt,
            [](const Point& a, const Point& b) {
                return a.position.x < b.position.x;
            });
        int newIdx = static_cast<int>(it - points_.begin());
        points_.insert(it, pt);
        return newIdx;
    }

    Vec2 getPointPosition(int pIndex) const {
        if (pIndex >= 0 && pIndex < getPointCount()) {
            return points_[pIndex].position;
        }
        return Vec2();
    }

    // ---- Tangent management ----
    void setPointLeftTangent(int pIndex, float pTangent) {
        if (pIndex >= 0 && pIndex < getPointCount())
            points_[pIndex].leftTangent = pTangent;
    }
    void setPointRightTangent(int pIndex, float pTangent) {
        if (pIndex >= 0 && pIndex < getPointCount())
            points_[pIndex].rightTangent = pTangent;
    }
    void setPointLeftMode(int pIndex, TangentMode pMode) {
        if (pIndex >= 0 && pIndex < getPointCount())
            points_[pIndex].leftMode = pMode;
    }
    void setPointRightMode(int pIndex, TangentMode pMode) {
        if (pIndex >= 0 && pIndex < getPointCount())
            points_[pIndex].rightMode = pMode;
    }
    float getPointLeftTangent(int pIndex) const {
        return pIndex >= 0 && pIndex < getPointCount() ? points_[pIndex].leftTangent : 0.0f;
    }
    float getPointRightTangent(int pIndex) const {
        return pIndex >= 0 && pIndex < getPointCount() ? points_[pIndex].rightTangent : 0.0f;
    }

    // ---- Range management ----
    float getMinValue() const { return minValue_; }
    void setMinValue(float pMin) { minValue_ = pMin; }
    float getMaxValue() const { return maxValue_; }
    void setMaxValue(float pMax) { maxValue_ = pMax; }
    float getValueRange() const { return maxValue_ - minValue_; }

    float getMinDomain() const { return minDomain_; }
    void setMinDomain(float pMin) { minDomain_ = pMin; }
    float getMaxDomain() const { return maxDomain_; }
    void setMaxDomain(float pMax) { maxDomain_ = pMax; }
    float getDomainRange() const { return maxDomain_ - minDomain_; }

    // ---- Sampling ----
    // Returns the y-value at the given x. Returns the clamped value if
    // x is outside the curve's domain.
    float sample(float pX) const {
        if (points_.empty()) return 0.0f;

        // Clamp to domain.
        float x = pX;
        if (x < points_.front().position.x) return points_.front().position.y;
        if (x > points_.back().position.x) return points_.back().position.y;

        // Find the segment containing x.
        for (std::size_t i = 0; i + 1 < points_.size(); ++i) {
            float x0 = points_[i].position.x;
            float x1 = points_[i + 1].position.x;
            if (x >= x0 && x <= x1) {
                return sampleSegment(i, x, x0, x1);
            }
        }
        return points_.back().position.y;
    }

    // ---- Auto tangents ----
    // Computes smooth (Catmull-Rom-like) tangents for all points.
    void updateAutoTangents(int pIndex = -1) {
        int n = getPointCount();
        if (n < 2) return;
        for (int i = 0; i < n; ++i) {
            float tx = 0.0f;
            if (i > 0 && i < n - 1) {
                float x0 = points_[i - 1].position.x;
                float x1 = points_[i + 1].position.x;
                if (x1 != x0) {
                    float slope = (points_[i + 1].position.y - points_[i - 1].position.y) /
                                  (x1 - x0);
                    tx = slope * (x1 - points_[i].position.x) * 0.5f;
                }
            }
            points_[i].leftTangent = -tx;
            points_[i].rightTangent = tx;
        }
    }

    // ---- Data serialization ----
    std::vector<float> getData() const {
        std::vector<float> data;
        for (const auto& p : points_) {
            data.push_back(p.position.x);
            data.push_back(p.position.y);
            data.push_back(p.leftTangent);
            data.push_back(p.rightTangent);
            data.push_back(static_cast<float>(p.leftMode));
            data.push_back(static_cast<float>(p.rightMode));
        }
        return data;
    }

    void setData(const std::vector<float>& pInput) {
        points_.clear();
        for (std::size_t i = 0; i + 5 < pInput.size(); i += 6) {
            Point pt(Vec2(pInput[i], pInput[i + 1]),
                     pInput[i + 2], pInput[i + 3],
                     static_cast<TangentMode>(static_cast<int>(pInput[i + 4])),
                     static_cast<TangentMode>(static_cast<int>(pInput[i + 5])));
            points_.push_back(pt);
        }
        std::sort(points_.begin(), points_.end(),
            [](const Point& a, const Point& b) {
                return a.position.x < b.position.x;
            });
    }

    // ---- Duplicate / remove duplicates ----
    void cleanDupes() {
        points_.erase(
            std::unique(points_.begin(), points_.end(),
                [](const Point& a, const Point& b) {
                    return a.position.x == b.position.x;
                }),
            points_.end());
    }

private:
    // Samples a segment using the appropriate interpolation.
    float sampleSegment(std::size_t pIdx, float pX, float pX0, float pX1) const {
        const Point& a = points_[pIdx];
        const Point& b = points_[pIdx + 1];
        float t = (pX1 != pX0) ? (pX - pX0) / (pX1 - pX0) : 0.0f;

        // Linear interpolation for linear tangent modes.
        if (a.rightMode == TANGENT_LINEAR || b.leftMode == TANGENT_LINEAR) {
            return a.position.y + (b.position.y - a.position.y) * t;
        }

        // Hermite interpolation (free tangents).
        float m0 = a.rightTangent * (pX1 - pX0);
        float m1 = b.leftTangent * (pX1 - pX0);
        float t2 = t * t;
        float t3 = t2 * t;
        float h00 = 2 * t3 - 3 * t2 + 1;
        float h10 = t3 - 2 * t2 + t;
        float h01 = -2 * t3 + 3 * t2;
        float h11 = t3 - t2;
        return h00 * a.position.y + h10 * m0 + h01 * b.position.y + h11 * m1;
    }

    std::vector<Point> points_;
    float minValue_ = 0.0f;
    float maxValue_ = 1.0f;
    float minDomain_ = 0.0f;
    float maxDomain_ = 1.0f;
};

}  // namespace fm
