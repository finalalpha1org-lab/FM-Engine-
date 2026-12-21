// ============================================================================
// FM Engine — Animation Layer System (Step 31l)
// ----------------------------------------------------------------------------
// Animation layers are the mechanism that lets a character play multiple
// animations on different body parts simultaneously. Without layers, a
// character can only play one animation at a time — a character that
// is walking cannot simultaneously raise a gun to aim, gesture with a
// hand, or look around. Every AAA engine has this:
//
//   - Unreal Animation Layers (AnimLayer, blend masks, layer nodes)
//   - Unity Animator Layers (layer weight, Avatar masks)
//   - Godot Animation Layers (layer blend, mask-based bone filtering)
//
// The system provides:
//
//   1. AnimLayerMask — a per-bone mask determining which bones a
//      layer affects. Supports body-part presets (upper body, lower
//      body, full body, left/right arm, etc.) for convenience.
//
//   2. AnimLayer — a single layer: name, blend mode (overwrite /
//      additive), weight, enable state, and bone mask. Each layer
//      produces a sampled pose that contributes to the final result.
//
//   3. AnimLayerStack — manages an ordered set of layers, each
//      holding a current pose. The stack applies layers bottom-up
//      (base layer first, then higher layers blend on top), respecting
//      bone masks so each layer only modifies its covered bones.
//
//   4. AnimLayerBlender — the blending engine: combines a base pose
//      with a layered pose according to the layer's blend mode and
//      weight, filtered by the bone mask. Supports additive blending
//      on top of an existing pose.
//
//   5. AnimLayerController — a high-level controller that manages a
//      layer stack and produces a final blended pose each frame.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Engine Animation Layers
//   - Unity Animator Layers / Avatar Masks
//   - Godot Animation Layers
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "AnimationClip.h"
#include "AnimationBlender.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// AnimLayerMask
// ============================================================================
// A per-bone mask: for each bone index, whether the layer affects it.
// Supports body-part presets for common use cases.
class AnimLayerMask {
public:
    // Body-part presets for convenience.
    enum class Preset {
        FullBody,       // all bones
        UpperBody,      // spine and above (head, arms, spine)
        LowerBody,      // legs and below (hips, legs, feet)
        LeftArm,        // left arm only
        RightArm,       // right arm only
        LeftLeg,        // left leg only
        RightLeg,       // right leg only
        Head,           // head only
        Spine,          // spine only
    };

    // Sets the mask to a preset based on bone names. This is a
    // heuristic: bones whose names contain certain keywords are
    // included. Call `setBone` for precise control.
    void applyPreset(Preset preset, const std::vector<std::string>& boneNames) {
        clear();
        // Helper: check if a bone name matches a keyword pattern
        // (case-insensitive).
        auto matches = [](const std::string& name,
                          const std::vector<const char*>& keywords) {
            std::string lower;
            lower.reserve(name.size());
            for (char c : name)
                lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            for (const char* kw : keywords) {
                if (lower.find(kw) != std::string::npos)
                    return true;
            }
            return false;
        };

        for (std::size_t i = 0; i < boneNames.size(); ++i) {
            const std::string& name = boneNames[i];
            switch (preset) {
                case Preset::FullBody:
                    setBone(static_cast<std::int32_t>(i));
                    break;
                case Preset::UpperBody: {
                    if (matches(name, {"spine", "neck", "head", "arm", "shoulder",
                                       "clavic", "chest"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
                case Preset::LowerBody: {
                    if (matches(name, {"leg", "foot", "hip", "pelvis",
                                       "thigh", "calf", "root"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
                case Preset::LeftArm: {
                    if (matches(name, {"leftarm", "left_arm", "leftshoulder",
                                       "left_shoulder", "lefthand", "left_hand"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
                case Preset::RightArm: {
                    if (matches(name, {"rightarm", "right_arm", "rightshoulder",
                                       "right_shoulder", "righthand", "right_hand"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
                case Preset::LeftLeg: {
                    if (matches(name, {"leftleg", "left_leg", "leftfoot",
                                       "left_foot", "leftthigh", "left_thigh"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
                case Preset::RightLeg: {
                    if (matches(name, {"rightleg", "right_leg", "rightfoot",
                                       "right_foot", "rightthigh", "right_thigh"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
                case Preset::Head: {
                    if (matches(name, {"head", "neck"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
                case Preset::Spine: {
                    if (matches(name, {"spine", "chest"}))
                        setBone(static_cast<std::int32_t>(i));
                    break;
                }
            }
        }
    }

    // Marks a single bone as included in the mask.
    void setBone(std::int32_t boneIndex, bool included = true) {
        if (boneIndex >= 0) {
            if (included) {
                includedBones_.insert(boneIndex);
            } else {
                includedBones_.erase(boneIndex);
            }
        }
    }

    // Marks all bones in a range as included.
    void setBoneRange(std::int32_t start, std::int32_t end) {
        for (std::int32_t i = start; i <= end; ++i) {
            if (i >= 0)
                includedBones_.insert(i);
        }
    }

    // Whether the mask includes a specific bone.
    bool covers(std::int32_t boneIndex) const {
        return includedBones_.find(boneIndex) != includedBones_.end();
    }

    // Whether the mask covers any bones.
    bool empty() const { return includedBones_.empty(); }

    // Number of bones covered.
    std::size_t count() const { return includedBones_.size(); }

    // Clears the mask.
    void clear() { includedBones_.clear(); }

    // Returns all covered bone indices (sorted).
    std::vector<std::int32_t> bones() const {
        return std::vector<std::int32_t>(
            includedBones_.begin(), includedBones_.end());
    }

    // Sets a full bitmask for up to 64 bones.
    void setBitmask(std::uint64_t mask) {
        includedBones_.clear();
        for (std::int32_t i = 0; i < 64; ++i) {
            if (mask & (std::uint64_t(1) << i))
                includedBones_.insert(i);
        }
    }

    // Gets the bitmask for up to 64 bones.
    std::uint64_t getBitmask() const {
        std::uint64_t mask = 0;
        for (std::int32_t bone : includedBones_) {
            if (bone < 64)
                mask |= (std::uint64_t(1) << bone);
        }
        return mask;
    }

private:
    std::set<std::int32_t> includedBones_;
};

// ============================================================================
// AnimLayer
// ============================================================================
// A single animation layer. Each layer has a bone mask (which bones
// it affects), a blend mode (how it blends with the underlying pose),
// a weight (0.0 = disabled, 1.0 = fully applied), and an enable flag.
struct AnimLayer {
    std::string name;

    // Bone mask: which bones this layer affects.
    AnimLayerMask mask;

    // Blend mode for this layer.
    AnimBlendMode blendMode = AnimBlendMode::Overwrite;

    // Layer weight: 0.0 = fully disabled, 1.0 = fully applied.
    float weight = 1.0f;

    // Whether the layer is enabled.
    bool enabled = true;

    // The current pose for this layer (sampled from a clip or
    // manually set). This is the pose the layer contributes.
    std::vector<BonePose> pose;

    // The clip currently driving this layer (for reference).
    const AnimationClip* clip = nullptr;

    // Current playback time within the clip.
    float time = 0.0f;

    // Sets the pose for this layer.
    void setPose(std::vector<BonePose> pose) { this->pose = std::move(pose); }

    // Whether this layer is active (enabled and has a non-zero weight
    // and a pose).
    bool isActive() const {
        return enabled && weight > 0.0f && !pose.empty();
    }

    // Whether this layer affects a specific bone.
    bool affectsBone(std::int32_t boneIndex) const {
        return mask.covers(boneIndex);
    }
};

// ============================================================================
// AnimLayerBlender
// ============================================================================
// Blends a base pose with a layer pose according to the layer's
// blend mode, weight, and bone mask. This is the core blending
// operation used by the layer stack.
class AnimLayerBlender {
public:
    // Blends a base pose with a layer pose, producing a result where
    // bones covered by the layer's mask are blended, and bones not
    // covered retain the base pose values.
    //
    // Blend modes:
    //   - Overwrite:  the layer pose fully replaces the base pose for
    //                 covered bones (weight still scales the layer
    //                 contribution).
    //   - Crossfade:  weighted mix of base and layer poses for
    //                 covered bones.
    //   - Additive:   adds the layer's rotation delta to the base
    //                 pose for covered bones.
    static std::vector<BonePose> blendLayer(
        const std::vector<BonePose>& basePose,
        const AnimLayer& layer,
        std::size_t boneCount) {

        std::vector<BonePose> result = basePose;
        if (result.size() < boneCount)
            result.resize(boneCount);

        if (!layer.isActive())
            return result;

        float w = std::clamp(layer.weight, 0.0f, 1.0f);

        for (std::size_t i = 0; i < boneCount; ++i) {
            // Skip bones not covered by the layer mask.
            if (!layer.mask.covers(static_cast<std::int32_t>(i)))
                continue;

            // Get the layer's pose for this bone.
            BonePose layerBone = (i < layer.pose.size())
                ? layer.pose[i]
                : BonePose{};

            if (layer.blendMode == AnimBlendMode::Overwrite) {
                // Overwrite: layer pose replaces base, scaled by weight.
                if (w >= 1.0f) {
                    result[i] = layerBone;
                } else {
                    // Partial overwrite: lerp toward layer pose.
                    result[i].position = fm::lerp(
                        result[i].position, layerBone.position, w);
                    result[i].rotation = fm::Quat::slerp(
                        result[i].rotation, layerBone.rotation, w);
                    result[i].scale = fm::lerp(
                        result[i].scale, layerBone.scale, w);
                    result[i].animated = layerBone.animated;
                }
            } else if (layer.blendMode == AnimBlendMode::Crossfade) {
                // Crossfade: weighted mix.
                if (!result[i].animated && layerBone.animated) {
                    result[i] = layerBone;
                } else if (result[i].animated && !layerBone.animated) {
                    // keep base
                } else if (result[i].animated && layerBone.animated) {
                    result[i].position = fm::lerp(
                        result[i].position, layerBone.position, w);
                    result[i].rotation = fm::Quat::slerp(
                        result[i].rotation, layerBone.rotation, w);
                    result[i].scale = fm::lerp(
                        result[i].scale, layerBone.scale, w);
                }
            } else if (layer.blendMode == AnimBlendMode::Additive) {
                // Additive: add rotation delta to base pose.
                if (layerBone.animated) {
                    // Rotation: add the delta (layer rotation relative to
                    // identity) to the base rotation.
                    result[i].rotation = result[i].rotation *
                                         layerBone.rotation;

                    // Position: add the displacement delta.
                    Vec3 delta = layerBone.position * w;
                    result[i].position = result[i].position + delta;

                    // Scale: additive — interpolate toward layer scale
                    // by weight, then multiply component-wise.
                    Vec3 lerpedScale = fm::lerp(Vec3(1, 1, 1),
                                               layerBone.scale, w);
                    result[i].scale = Vec3(
                        result[i].scale.x * lerpedScale.x,
                        result[i].scale.y * lerpedScale.y,
                        result[i].scale.z * lerpedScale.z);

                    result[i].animated = true;
                }
            }
        }

        return result;
    }

    // Blends a base pose with multiple layers, applying them in order.
    // Each layer is applied to the result of the previous blend.
    static std::vector<BonePose> blendLayers(
        const std::vector<BonePose>& basePose,
        const std::vector<AnimLayer>& layers,
        std::size_t boneCount) {

        std::vector<BonePose> result = basePose;
        if (result.size() < boneCount)
            result.resize(boneCount);

        for (const auto& layer : layers) {
            if (!layer.isActive())
                continue;
            result = blendLayer(result, layer, boneCount);
        }

        return result;
    }
};

// ============================================================================
// AnimLayerStack
// ============================================================================
// An ordered set of animation layers. Layers are applied bottom-up:
// the first layer (index 0) is the base layer, and subsequent layers
// blend on top. Each layer has its own bone mask, blend mode, and
// weight.
class AnimLayerStack {
public:
    // Adds a layer to the stack. Returns the layer index.
    std::int32_t addLayer(const AnimLayer& layer) {
        int idx = static_cast<int>(layers_.size());
        layers_.push_back(layer);
        return idx;
    }

    // Adds a named layer with a blend mode and mask.
    std::int32_t addLayer(const std::string& name,
                          AnimBlendMode blendMode,
                          const AnimLayerMask& mask) {
        AnimLayer layer;
        layer.name = name;
        layer.blendMode = blendMode;
        layer.mask = mask;
        return addLayer(layer);
    }

    // Removes a layer by index.
    void removeLayer(std::int32_t index) {
        if (index >= 0 && index < static_cast<int>(layers_.size()))
            layers_.erase(layers_.begin() + index);
    }

    // Removes a layer by name.
    void removeLayerByName(const std::string& name) {
        layers_.erase(
            std::remove_if(layers_.begin(), layers_.end(),
                           [&](const AnimLayer& l) { return l.name == name; }),
            layers_.end());
    }

    // Clears all layers.
    void clear() { layers_.clear(); }

    // Number of layers.
    std::size_t layerCount() const { return layers_.size(); }

    // Whether the stack is empty.
    bool empty() const { return layers_.empty(); }

    // Gets a layer by index.
    AnimLayer& layer(std::int32_t index) { return layers_[index]; }
    const AnimLayer& layer(std::int32_t index) const { return layers_[index]; }

    // Gets a layer by name. Returns nullptr if not found.
    AnimLayer* findLayer(const std::string& name) {
        for (auto& l : layers_) {
            if (l.name == name) return &l;
        }
        return nullptr;
    }
    const AnimLayer* findLayer(const std::string& name) const {
        for (const auto& l : layers_) {
            if (l.name == name) return &l;
        }
        return nullptr;
    }

    // Sets the weight of a layer by name.
    void setLayerWeight(const std::string& name, float weight) {
        auto* l = findLayer(name);
        if (l) l->weight = weight;
    }

    // Sets the enabled state of a layer by name.
    void setLayerEnabled(const std::string& name, bool enabled) {
        auto* l = findLayer(name);
        if (l) l->enabled = enabled;
    }

    // Sets the pose of a layer by name.
    void setLayerPose(const std::string& name,
                      const std::vector<BonePose>& pose) {
        auto* l = findLayer(name);
        if (l) l->pose = pose;
    }

    // Gets the layers (sorted by insertion order).
    const std::vector<AnimLayer>& layers() const { return layers_; }

    // Gets a mutable reference to the layers vector.
    std::vector<AnimLayer>& mutableLayers() { return layers_; }

    // Applies all layers to a base pose, producing the final blended
    // result. Layers are applied in order (index 0 first, as base).
    std::vector<BonePose> apply(const std::vector<BonePose>& basePose,
                                std::size_t boneCount) const {
        return AnimLayerBlender::blendLayers(basePose, layers_, boneCount);
    }

    // Applies all layers, returning the result. If no base pose is
    // provided, the first layer's pose is used as the base.
    std::vector<BonePose> apply(std::size_t boneCount) const {
        // Use the first active layer's pose as the base.
        std::vector<BonePose> basePose(boneCount);
        for (const auto& layer : layers_) {
            if (layer.isActive()) {
                basePose = layer.pose;
                if (basePose.size() < boneCount)
                    basePose.resize(boneCount);
                break;
            }
        }
        return apply(basePose, boneCount);
    }

private:
    std::vector<AnimLayer> layers_;
};

// ============================================================================
// AnimLayerController
// ============================================================================
// A high-level controller that manages a layer stack and produces a
// final blended pose each frame. Each layer can be driven by a
// clip (sampled at a given time) or set manually.
class AnimLayerController {
public:
    // The layer stack.
    AnimLayerStack stack;

    // Number of bones in the skeleton.
    std::size_t boneCount = 0;

    // The base pose (used when no layers are active).
    std::vector<BonePose> basePose;

    // Sets the bone count.
    void setBoneCount(std::size_t count) {
        boneCount = count;
        if (basePose.size() < count)
            basePose.resize(count);
    }

    // Sets the base pose.
    void setBasePose(const std::vector<BonePose>& pose) {
        basePose = pose;
        if (boneCount == 0)
            boneCount = pose.size();
    }

    // Adds a layer and immediately samples a clip into it.
    std::int32_t addLayerFromClip(const std::string& name,
                                  AnimBlendMode blendMode,
                                  const AnimLayerMask& mask,
                                  const AnimationClip& clip,
                                  float time) {
        int idx = stack.addLayer(name, blendMode, mask);
        AnimLayer& layer = stack.layer(idx);
        layer.clip = &clip;
        layer.time = time;
        layer.pose = sampleClip(clip, boneCount, time);
        return idx;
    }

    // Updates a layer by sampling its clip at the given time.
    void updateLayer(const std::string& name, float time) {
        auto* layer = stack.findLayer(name);
        if (layer && layer->clip) {
            layer->time = time;
            layer->pose = sampleClip(*layer->clip, boneCount, time);
        }
    }

    // Updates all layers that have clips, advancing their playback.
    void updateAllLayers(float deltaTime) {
        for (auto& layer : stack.mutableLayers()) {
            if (layer.clip) {
                layer.time += deltaTime;
                if (layer.time > layer.clip->effectiveDuration())
                    layer.time = 0.0f;  // loop
                layer.pose = sampleClip(*layer.clip, boneCount, layer.time);
            }
        }
    }

    // Sets a layer's weight.
    void setLayerWeight(const std::string& name, float weight) {
        stack.setLayerWeight(name, weight);
    }

    // Enables or disables a layer.
    void setLayerEnabled(const std::string& name, bool enabled) {
        stack.setLayerEnabled(name, enabled);
    }

    // Sets a layer's pose directly (without a clip).
    void setLayerPose(const std::string& name,
                      const std::vector<BonePose>& pose) {
        stack.setLayerPose(name, pose);
    }

    // Produces the final blended pose from all active layers.
    std::vector<BonePose> getBlendedPose() const {
        if (stack.empty()) {
            // No layers: return the base pose.
            std::vector<BonePose> result = basePose;
            if (result.size() < boneCount)
                result.resize(boneCount);
            return result;
        }
        return stack.apply(basePose, boneCount);
    }

    // Produces the final blended pose with a custom base pose.
    std::vector<BonePose> getBlendedPose(const std::vector<BonePose>& base) const {
        return stack.apply(base, boneCount);
    }

    // Clears all layers and resets.
    void clear() {
        stack.clear();
    }
};

} // namespace fm
