// ============================================================================
// FM Engine — Animation: AnimationBlendSpace1D (ported from Godot
// scene/animation/animation_blend_space_1d.h, MIT)
// ----------------------------------------------------------------------------
// A 1D blend space that blends animations based on a single scalar
// parameter, ported from Godot's AnimationNodeBlendSpace1D, adapted
// to FM Engine.
//
//   AnimationBlendSpace1D  — holds a set of blend points, each
//                             associated with an animation and a position
//                             on the 1D axis. Given a blend position,
//                             computes weights for each point and blends
//                             the animations.
//
// Design notes (from Godot):
//   - BlendMode: INTERPOLATED (smooth blend), DISCRETE (nearest),
//                DISCRETE_CARRY (nearest, carries momentum).
//   - SyncMode: NONE (freeze inactive), INDEPENDENT (advance with
//                 weight=0), CYCLIC_MUTABLE, CYCLIC_CONSTANT.
//   - Blend points: name, position (0..max_space), animation.
//   - MAX_BLEND_POINTS = 64.
//
// FM Engine adaptation:
//   - Uses FM's AnimationPlayer for each blend point's animation.
//   - Blend weights computed from the blend position and point
//     positions.
//   - Simplified sync modes: NONE and INDEPENDENT are supported.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <animation/AnimationPlayer.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fm {

class AnimationBlendSpace1D {
public:
    enum BlendMode {
        BLEND_MODE_INTERPOLATED,
        BLEND_MODE_DISCRETE,
        BLEND_MODE_DISCRETE_CARRY,
    };

    enum SyncMode {
        SYNC_MODE_NONE,
        SYNC_MODE_INDEPENDENT,
    };

    static constexpr int MAX_BLEND_POINTS = 64;

    struct BlendPoint {
        std::string name;
        std::unique_ptr<AnimationPlayer> player;
        float position = 0.0f;

        BlendPoint() : player(std::make_unique<AnimationPlayer>()) {}
    };

    AnimationBlendSpace1D() = default;

    // ---- Blend points ----
    int getBlendPointCount() const { return static_cast<int>(blendPoints_.size()); }

    // Adds a blend point at the given position on the axis.
    // Returns the index, or -1 if the space is full.
    int addBlendPoint(const std::string& pName, float pPosition,
                      const Animation& pAnim = Animation()) {
        if (static_cast<int>(blendPoints_.size()) >= MAX_BLEND_POINTS) {
            return -1;
        }
        auto pt = std::make_unique<BlendPoint>();
        pt->name = pName;
        pt->position = pPosition;
        pt->player->addAnimation(pAnim);
        int idx = static_cast<int>(blendPoints_.size());
        blendPoints_.push_back(std::move(pt));
        return idx;
    }

    void removeBlendPoint(int pIndex) {
        if (pIndex >= 0 && pIndex < static_cast<int>(blendPoints_.size())) {
            blendPoints_.erase(blendPoints_.begin() + pIndex);
        }
    }

    BlendPoint* getBlendPoint(int pIndex) {
        if (pIndex >= 0 && pIndex < static_cast<int>(blendPoints_.size())) {
            return blendPoints_[pIndex].get();
        }
        return nullptr;
    }

    // ---- Axis ----
    void setMaxSpace(float pMax) { maxSpace_ = pMax; }
    float getMaxSpace() const { return maxSpace_; }
    void setMinSpace(float pMin) { minSpace_ = pMin; }
    float getMinSpace() const { return minSpace_; }
    void setSnap(float pSnap) { snap_ = pSnap; }
    float getSnap() const { return snap_; }
    void setValueLabel(const std::string& pLabel) { valueLabel_ = pLabel; }
    const std::string& getValueLabel() const { return valueLabel_; }

    // ---- Blend mode / sync mode ----
    void setBlendMode(BlendMode pMode) { blendMode_ = pMode; }
    BlendMode getBlendMode() const { return blendMode_; }
    void setSyncMode(SyncMode pMode) { syncMode_ = pMode; }
    SyncMode getSyncMode() const { return syncMode_; }

    // ---- Blend computation ----
    // Sets the current blend position and computes the blend weights.
    // Returns a vector of weights (same length as blend points).
    std::vector<float> computeWeights(float pPosition) {
        std::vector<float> weights(blendPoints_.size(), 0.0f);
        if (blendPoints_.empty()) return weights;

        // Clamp position to the axis.
        float pos = pPosition;
        if (pos < minSpace_) pos = minSpace_;
        if (pos > maxSpace_) pos = maxSpace_;

        if (blendMode_ == BLEND_MODE_DISCRETE ||
            blendMode_ == BLEND_MODE_DISCRETE_CARRY) {
            // Find the nearest point.
            int nearest = 0;
            float minDist = std::abs(blendPoints_[0]->position - pos);
            for (std::size_t i = 1; i < blendPoints_.size(); ++i) {
                float dist = std::abs(blendPoints_[i]->position - pos);
                if (dist < minDist) {
                    minDist = dist;
                    nearest = static_cast<int>(i);
                }
            }
            weights[nearest] = 1.0f;
        } else {
            // INTERPOLATED: find the two points surrounding pos.
            for (std::size_t i = 0; i + 1 < blendPoints_.size(); ++i) {
                float p0 = blendPoints_[i]->position;
                float p1 = blendPoints_[i + 1]->position;
                if (pos >= p0 && pos <= p1) {
                    float t = (p1 != p0) ? (pos - p0) / (p1 - p0) : 0.0f;
                    weights[i] = 1.0f - t;
                    weights[i + 1] = t;
                    break;
                }
            }
            // If pos is before the first point or after the last,
            // clamp to the first/last.
            if (pos < blendPoints_.front()->position) {
                std::fill(weights.begin(), weights.end(), 0.0f);
                weights[0] = 1.0f;
            } else if (pos > blendPoints_.back()->position) {
                std::fill(weights.begin(), weights.end(), 0.0f);
                weights.back() = 1.0f;
            }
        }

        return weights;
    }

    // Plays the animations on the blend points with the computed
    // weights, and advances all active players.
    void advance(float pPosition, double pDt) {
        auto weights = computeWeights(pPosition);
        for (std::size_t i = 0; i < blendPoints_.size(); ++i) {
            auto& pt = blendPoints_[i];
            if (weights[i] > 0.0f) {
                if (!pt->player->isPlaying()) {
                    // Play the first animation if one is set.
                    // (In a full implementation, this would play the
                    // point's configured animation.)
                }
                pt->player->update(static_cast<float>(pDt));
            } else if (syncMode_ == SYNC_MODE_INDEPENDENT) {
                // Advance even with weight 0.
                pt->player->update(static_cast<float>(pDt));
            }
        }
    }

private:
    std::vector<std::unique_ptr<BlendPoint>> blendPoints_;
    float maxSpace_ = 1.0f;
    float minSpace_ = -1.0f;
    float snap_ = 0.1f;
    std::string valueLabel_ = "value";
    BlendMode blendMode_ = BLEND_MODE_INTERPOLATED;
    SyncMode syncMode_ = SYNC_MODE_NONE;
};

}  // namespace fm
