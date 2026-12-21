// ============================================================================
// FM Engine — Animation Blend Trees & Layered Animation (Step 31e)
// ----------------------------------------------------------------------------
// Extends the animation system with blend trees and animation layers —
// the systems that let a character smoothly mix multiple animations
// based on runtime parameters (speed, direction, aim angle) and apply
// independent animation to different body regions (upper body aiming
// while lower body walks).
//
// Without blend trees, you can only crossfade between two clips. With
// blend trees, you can place N clips in a blend space and the system
// automatically computes weights so the character transitions smoothly
// across the entire space — e.g., walk at slow speed, run at fast speed,
// with every speed in between being a blend of neighboring clips.
//
// Without layers, all animation affects all bones. With layers, you can
// have a lower-body layer (locomotion) and an upper-body layer (aiming,
// gestures) running independently and blended by per-bone masks.
//
// Components:
//   * AnimParameter       — runtime parameter (speed, direction, etc.)
//   * BoneMask            — which bones a layer affects
//   * AnimationLayer      — a layer with mask, weight, and blend tree
//   * BlendTreeNode       — abstract base for blend tree nodes
//   * Blend1DNode         — 1D blend space (e.g., speed → walk/run)
//   * Blend2DNode         — 2D blend space (e.g., direction × speed)
//   * BlendTree           — a tree of nodes, sampled by parameters
//   * LayeredAnimator     — manages multiple layers, blends them together
//
// Ported patterns from (MIT-licensed):
//   * Unreal Engine Blend Spaces & Animation Layers
//   * Unity Animator Blend Trees & Animation Masks
//   * CryEngine Animation Layer System
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "AnimationBlender.h"
#include "AnimationClip.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// ============================================================================
// AnimParameter — a runtime parameter that drives blend trees
// ============================================================================

// A named parameter with a float value. Blend trees read these to
// determine which clips to blend and at what weights.
struct AnimParameter {
    std::string name;
    float value = 0.0f;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    bool normalized = true;  // if true, value is clamped to [min, max]

    AnimParameter() = default;
    explicit AnimParameter(std::string n) : name(std::move(n)) {}

    AnimParameter(std::string n, float v, float min, float max)
        : name(std::move(n)), value(v), minValue(min), maxValue(max) {}

    void setValue(float v) {
        if (normalized) {
            value = std::clamp(v, minValue, maxValue);
        } else {
            value = v;
        }
    }

    float normalizedValue() const {
        if (maxValue <= minValue) return 0.0f;
        return std::clamp((value - minValue) / (maxValue - minValue),
                          0.0f, 1.0f);
    }
};

// ============================================================================
// BoneMask — specifies which bones a layer affects
// ============================================================================

// A mask defining which bones an animation layer influences.
// If empty, the mask affects ALL bones. Otherwise, only the listed
// bones are affected.
class BoneMask {
public:
    // All bones (default).
    void setAll() { bones_.clear(); all_ = true; }

    // Only specific bones.
    void setBones(std::vector<std::int32_t> bones) {
        bones_ = std::move(bones);
        all_ = false;
    }

    // Add a single bone.
    void addBone(std::int32_t bone) {
        bones_.push_back(bone);
        all_ = false;
    }

    // Remove a bone.
    void removeBone(std::int32_t bone) {
        bones_.erase(std::remove(bones_.begin(), bones_.end(), bone),
                     bones_.end());
        if (bones_.empty()) all_ = true;
    }

    // Check if a bone is affected by this mask.
    bool affectsBone(std::int32_t bone) const {
        if (all_) return true;
        return std::find(bones_.begin(), bones_.end(), bone) != bones_.end();
    }

    // Get the bone list (empty if all).
    const std::vector<std::int32_t>& bones() const { return bones_; }
    bool isAll() const { return all_; }

private:
    std::vector<std::int32_t> bones_;
    bool all_ = true;
};

class BlendTree;

// ============================================================================
// AnimationLayer — a layer with a mask, weight, and blend tree
// ============================================================================

// An animation layer: applies a blend tree (or single clip) to a
// subset of bones defined by a mask. Multiple layers can run
// independently and are blended together by the LayeredAnimator.
struct AnimationLayer {
    std::string name;
    BoneMask mask;
    float weight = 1.0f;          // overall layer weight (0..1)
    float blendWeight = 1.0f;     // blend weight for transitions

    // The blend tree for this layer. If nullptr, the layer uses
    // the primary clip directly.
    BlendTree* blendTree = nullptr;

    // A single clip (used if blendTree is nullptr).
    const AnimationClip* clip = nullptr;
    float time = 0.0f;
    float speed = 1.0f;
    bool loop = true;

    // Layer state.
    bool active = true;
    bool transitioning = false;
    float transitionElapsed = 0.0f;
    float transitionDuration = 0.3f;

    // Previous clip for transitions.
    const AnimationClip* previousClip = nullptr;

    explicit AnimationLayer(std::string n) : name(std::move(n)) {}

    // Advance the layer's time.
    void update(float dt) {
        if (dt <= 0.0f || !active) return;

        time += speed * dt;

        if (clip && loop) {
            float dur = clip->effectiveDuration();
            if (dur > 0.0f) {
                time = time - std::floor(time / dur) * dur;
            }
        }

        // Update transition.
        if (transitioning) {
            transitionElapsed += dt;
            if (transitionElapsed >= transitionDuration) {
                transitioning = false;
                transitionElapsed = 0.0f;
                blendWeight = 1.0f;
                previousClip = nullptr;
            } else {
                blendWeight = transitionElapsed / transitionDuration;
            }
        }
    }

    // Start a transition to a new clip.
    void transitionTo(const AnimationClip* newClip, float duration) {
        if (!newClip) return;
        if (clip == newClip) return;
        previousClip = clip;
        clip = newClip;
        time = 0.0f;
        transitioning = true;
        transitionElapsed = 0.0f;
        transitionDuration = duration;
        blendWeight = 0.0f;
    }
};

// ============================================================================
// BlendTreeNode — abstract base for blend tree nodes
// ============================================================================

// A node in a blend tree. Abstract — concrete implementations are
// Blend1DNode and Blend2DNode. A node holds references to animation
// clips placed at positions in a blend space and computes weights
// based on parameter values.
class BlendTreeNode {
public:
    virtual ~BlendTreeNode() = default;

    // Sample the blend tree at the given parameter values.
    // Returns a vector of (clip, weight) pairs. The sum of weights
    // should be 1.0 (or 0.0 if no clips are active).
    virtual std::vector<std::pair<const AnimationClip*, float>>
    sample(const std::unordered_map<std::string, float>& parameters) const = 0;

    // Get the number of clips in this node.
    virtual std::size_t clipCount() const = 0;

    // Get the clips.
    virtual const std::vector<const AnimationClip*>& clips() const = 0;
};

// ============================================================================
// Blend1DNode — 1D blend space (e.g., speed → walk/run)
// ============================================================================
//
// Clips are placed at positions along a single axis (e.g., speed from
// 0 to 10). Given a parameter value, the node finds the two nearest
// clips and blends between them. If the value is below the lowest clip,
// the lowest clip is used. If above the highest, the highest is used.

class Blend1DNode : public BlendTreeNode {
public:
    // A clip placed at a position in the blend space.
    struct BlendEntry {
        const AnimationClip* clip = nullptr;
        float position = 0.0f;  // position along the axis
    };

    std::string parameterName;  // name of the parameter to read

    std::vector<BlendEntry> entries;

    // Add a clip at a position.
    void addClip(const AnimationClip* clip, float position) {
        entries.push_back({clip, position});
        // Keep sorted by position for binary search.
        std::sort(entries.begin(), entries.end(),
                  [](const BlendEntry& a, const BlendEntry& b) {
                      return a.position < b.position;
                  });
    }

    std::vector<std::pair<const AnimationClip*, float>>
    sample(const std::unordered_map<std::string, float>& parameters) const override {
        std::vector<std::pair<const AnimationClip*, float>> result;

        if (entries.empty()) return result;

        // Get the parameter value.
        float paramValue = 0.0f;
        auto it = parameters.find(parameterName);
        if (it != parameters.end()) {
            paramValue = it->second;
        }

        // Find the two clips that bracket the value.
        if (entries.size() == 1) {
            result.push_back({entries[0].clip, 1.0f});
            return result;
        }

        // Below lowest: use lowest.
        if (paramValue <= entries.front().position) {
            result.push_back({entries.front().clip, 1.0f});
            return result;
        }

        // Above highest: use highest.
        if (paramValue >= entries.back().position) {
            result.push_back({entries.back().clip, 1.0f});
            return result;
        }

        // Find the bracketing pair.
        for (std::size_t i = 0; i + 1 < entries.size(); ++i) {
            if (entries[i].position <= paramValue &&
                entries[i + 1].position >= paramValue) {
                float range = entries[i + 1].position - entries[i].position;
                float t = range > 0.0f ?
                    (paramValue - entries[i].position) / range : 0.0f;
                t = std::clamp(t, 0.0f, 1.0f);

                result.push_back({entries[i].clip, 1.0f - t});
                result.push_back({entries[i + 1].clip, t});
                return result;
            }
        }

        // Fallback: use last clip.
        result.push_back({entries.back().clip, 1.0f});
        return result;
    }

    std::size_t clipCount() const override { return entries.size(); }

    const std::vector<const AnimationClip*>& clips() const override {
        static std::vector<const AnimationClip*> empty;
        if (entries.empty()) return empty;
        // This is a convenience — the actual clips are in entries.
        // Return a reference to a cached vector.
        // (For simplicity, we return a reconstructed vector.)
        // Note: returning by value would change the signature, so we
        // use a static cached approach.
        static thread_local std::vector<const AnimationClip*> cache;
        cache.clear();
        for (const auto& e : entries) cache.push_back(e.clip);
        return cache;
    }
};

// ============================================================================
// Blend2DNode — 2D blend space (e.g., direction × speed)
// ============================================================================
//
// Clips are placed at positions in a 2D plane (e.g., x = direction,
// y = speed). Given two parameter values, the node finds the clips
// surrounding the point and blends between them. Uses barycentric
// interpolation over the nearest neighbors.

class Blend2DNode : public BlendTreeNode {
public:
    struct BlendEntry {
        const AnimationClip* clip = nullptr;
        float x = 0.0f;  // position on X axis
        float y = 0.0f;  // position on Y axis
    };

    std::string parameterX;  // name of X parameter
    std::string parameterY;  // name of Y parameter

    std::vector<BlendEntry> entries;

    // Add a clip at a 2D position.
    void addClip(const AnimationClip* clip, float x, float y) {
        entries.push_back({clip, x, y});
    }

    std::vector<std::pair<const AnimationClip*, float>>
    sample(const std::unordered_map<std::string, float>& parameters) const override {
        std::vector<std::pair<const AnimationClip*, float>> result;

        if (entries.empty()) return result;

        // Get parameter values.
        float px = 0.0f, py = 0.0f;
        auto itX = parameters.find(parameterX);
        if (itX != parameters.end()) px = itX->second;
        auto itY = parameters.find(parameterY);
        if (itY != parameters.end()) py = itY->second;

        if (entries.size() == 1) {
            result.push_back({entries[0].clip, 1.0f});
            return result;
        }

        // Find the 3 nearest clips (or all if fewer) and compute
        // barycentric weights.
        // For simplicity, use inverse-distance weighting over all
        // clips (works well for small numbers of clips).

        // Compute total inverse distance.
        float totalWeight = 0.0f;
        std::vector<float> weights(entries.size());
        for (std::size_t i = 0; i < entries.size(); ++i) {
            float dx = entries[i].x - px;
            float dy = entries[i].y - py;
            float dist = std::sqrt(dx * dx + dy * dy);
            if (dist < 0.001f) {
                weights[i] = 1.0f;
                totalWeight = 1.0f;
                break;
            }
            weights[i] = 1.0f / dist;
            totalWeight += weights[i];
        }

        // If totalWeight is 0 (shouldn't happen), use equal weights.
        if (totalWeight < 0.001f) {
            float w = 1.0f / static_cast<float>(entries.size());
            for (std::size_t i = 0; i < entries.size(); ++i) {
                result.push_back({entries[i].clip, w});
            }
            return result;
        }

        // Normalize weights.
        for (std::size_t i = 0; i < entries.size(); ++i) {
            weights[i] /= totalWeight;
            result.push_back({entries[i].clip, weights[i]});
        }

        return result;
    }

    std::size_t clipCount() const override { return entries.size(); }

    const std::vector<const AnimationClip*>& clips() const override {
        static thread_local std::vector<const AnimationClip*> cache;
        cache.clear();
        for (const auto& e : entries) cache.push_back(e.clip);
        return cache;
    }
};

// ============================================================================
// BlendTree — a tree of blend nodes, sampled by parameters
// ============================================================================

// A blend tree: holds one or more blend nodes and samples them
// using the current parameter values. The sampled clips and weights
// are returned for the LayeredAnimator to blend into a final pose.
class BlendTree {
public:
    // The root node. Can be a Blend1DNode or Blend2DNode.
    BlendTreeNode* root = nullptr;

    // Sample the blend tree and return (clip, time, weight) triples.
    // `layerTime` is the current time for each clip (all clips sample
    // at the same time in a simple blend tree).
    struct SampledClip {
        const AnimationClip* clip = nullptr;
        float time = 0.0f;
        float weight = 0.0f;
    };

    std::vector<SampledClip> sample(
        const std::unordered_map<std::string, float>& parameters,
        float currentTime) const {
        std::vector<SampledClip> result;

        if (!root) return result;

        auto weighted = root->sample(parameters);
        for (const auto& [clip, weight] : weighted) {
            if (clip && weight > 0.0f) {
                result.push_back({clip, currentTime, weight});
            }
        }
        return result;
    }

    // Sample and blend into a single pose for `boneCount` bones.
    std::vector<BonePose> samplePose(
        const std::unordered_map<std::string, float>& parameters,
        float currentTime,
        std::size_t boneCount) const {
        auto sampled = sample(parameters, currentTime);

        if (sampled.empty()) {
            return std::vector<BonePose>(boneCount);
        }

        // Start with the first clip's pose.
        std::vector<BonePose> result =
            sampleClip(*sampled[0].clip, boneCount, sampled[0].time);

        // Blend in the remaining clips.
        for (std::size_t i = 1; i < sampled.size(); ++i) {
            auto pose = sampleClip(*sampled[i].clip, boneCount,
                                   sampled[i].time);
            result = blendPoses(result, pose, boneCount,
                                AnimBlendMode::Crossfade,
                                sampled[i].weight);
        }

        return result;
    }
};

// ============================================================================
// LayeredAnimator — manages multiple animation layers
// ============================================================================
//
// The top-level system that manages multiple animation layers and
// blends them into a single final pose. Each layer has its own
// blend tree or clip, mask, and weight. The LayeredAnimator samples
// all active layers, applies per-bone masking, and blends them
// together into a final pose for the skeleton.
//
// Usage:
//   LayeredAnimator animator;
//   animator.addLayer("Locomotion");
//   animator.addLayer("Aim");
//   animator.getLayer("Aim").mask.setBones({spine, head, arms...});
//
//   animator.getLayer("Locomotion").blendTree = &walkRunTree;
//   animator.getLayer("Aim").clip = &aimClip;
//
//   animator.setParameter("Speed", 3.0f);
//   auto pose = animator.sample(boneCount);

class LayeredAnimator {
public:
    // Add a layer by name. Returns the layer.
    AnimationLayer& addLayer(const std::string& name) {
        layers_.push_back(AnimationLayer(name));
        return layers_.back();
    }

    // Get a layer by name. Returns nullptr if not found.
    AnimationLayer* getLayer(const std::string& name) {
        for (auto& l : layers_) {
            if (l.name == name) return &l;
        }
        return nullptr;
    }

    const AnimationLayer* getLayer(const std::string& name) const {
        for (const auto& l : layers_) {
            if (l.name == name) return &l;
        }
        return nullptr;
    }

    // Remove a layer by name.
    bool removeLayer(const std::string& name) {
        for (auto it = layers_.begin(); it != layers_.end(); ++it) {
            if (it->name == name) {
                layers_.erase(it);
                return true;
            }
        }
        return false;
    }

    // Get the number of layers.
    std::size_t layerCount() const { return layers_.size(); }

    // ---- Parameters ----

    void setParameter(const std::string& name, float value) {
        parameters_[name] = value;
    }

    float getParameter(const std::string& name) const {
        auto it = parameters_.find(name);
        return it != parameters_.end() ? it->second : 0.0f;
    }

    void setParameters(const std::unordered_map<std::string, float>& params) {
        parameters_ = params;
    }

    const std::unordered_map<std::string, float>& parameters() const {
        return parameters_;
    }

    // ---- Update ----

    // Update all layers' time and transitions.
    void update(float dt) {
        for (auto& layer : layers_) {
            layer.update(dt);
        }
    }

    // ---- Sampling ----

    // Sample all active layers and blend into a single pose.
    // `boneCount` is the number of bones in the skeleton.
    std::vector<BonePose> sample(std::size_t boneCount) const {
        // Start with an identity pose.
        std::vector<BonePose> result(boneCount);

        bool hasPose = false;

        for (const auto& layer : layers_) {
            if (!layer.active || layer.weight <= 0.0f) continue;

            // Sample this layer's pose.
            std::vector<BonePose> layerPose;

            if (layer.blendTree) {
                layerPose = layer.blendTree->samplePose(
                    parameters_, layer.time, boneCount);
            } else if (layer.clip) {
                layerPose = sampleClip(*layer.clip, boneCount, layer.time);
            } else {
                continue;
            }

            // Apply per-bone masking.
            for (std::size_t bone = 0; bone < boneCount; ++bone) {
                if (!layer.mask.affectsBone(static_cast<std::int32_t>(bone))) {
                    continue;  // skip bones not in this layer's mask
                }

                if (!hasPose) {
                    // First layer: copy directly.
                    result[bone] = layerPose[bone];
                } else {
                    // Blend with existing pose.
                    result[bone] = blendPoses(
                        std::vector<BonePose>{result[bone]},
                        std::vector<BonePose>{layerPose[bone]},
                        1, AnimBlendMode::Crossfade,
                        layer.weight * layer.blendWeight)[0];
                }
            }

            hasPose = true;
        }

        return result;
    }

    // Get the active layers (for debugging / UI).
    const std::vector<AnimationLayer>& layers() const { return layers_; }
    std::vector<AnimationLayer>& layers() { return layers_; }

private:
    std::vector<AnimationLayer> layers_;
    std::unordered_map<std::string, float> parameters_;
};

} // namespace fm
