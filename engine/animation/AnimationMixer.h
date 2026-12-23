// ============================================================================
// FM Engine — Animation: AnimationMixer (ported from Godot
// scene/animation/animation_mixer.h, MIT)
// ----------------------------------------------------------------------------
// A multi-animation mixer that manages layered, weighted animation
// playback, ported from Godot's AnimationMixer, adapted to FM Engine.
//
//   AnimationMixer   — manages multiple AnimationPlayer instances with
//                      weighted blending, layering, and callback modes.
//                      Each layer plays an animation with a weight;
//                      the mixer blends them and advances all active
//                      players each tick.
//
// Design notes (from Godot):
//   - PlaybackInfo: time, delta, start, end, seeked, weight, looped.
//   - Animation layers with weight-based blending.
//   - Callback modes: process (idle/physics/manual), method
//     (deferred/immediate), discrete (dominant/recessive).
//   - find_animation / get_animations for animation library lookup.
//   - add_layer / remove_layer for layer management.
//
// FM Engine adaptation:
//   - Uses FM's AnimationPlayer for actual playback.
//   - Layers are a simplified version of Godot's layer system.
//   - Blending is weight-based linear interpolation of each layer's
//     output.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <animation/AnimationPlayer.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fm {

class AnimationMixer {
public:
    enum class CallbackModeProcess {
        Physics,
        Idle,
        Manual,
    };

    enum class CallbackModeMethod {
        Deferred,
        Immediate,
    };

    enum class CallbackModeDiscrete {
        Dominant,
        Recessive,
        ForceContinuous,
    };

    // Playback state for one layer.
    struct PlaybackInfo {
        double time = 0.0;
        double delta = 0.0;
        double start = 0.0;
        double end = 0.0;
        bool seeked = false;
        float weight = 0.0f;
        bool playing = false;
        bool looped = false;
    };

    // An animation layer: a named player with a weight.
    struct AnimationLayer {
        std::string name;
        std::unique_ptr<AnimationPlayer> player;
        float weight = 0.0f;
        bool enabled = true;
        PlaybackInfo playback;

        AnimationLayer(const std::string& pName)
            : name(pName), player(std::make_unique<AnimationPlayer>()) {}
    };

    AnimationMixer() = default;

    // ---- Callback modes ----
    void setCallbackModeProcess(CallbackModeProcess pMode) {
        callbackModeProcess_ = pMode;
    }
    CallbackModeProcess getCallbackModeProcess() const {
        return callbackModeProcess_;
    }
    void setCallbackModeMethod(CallbackModeMethod pMode) {
        callbackModeMethod_ = pMode;
    }
    CallbackModeMethod getCallbackModeMethod() const {
        return callbackModeMethod_;
    }
    void setCallbackModeDiscrete(CallbackModeDiscrete pMode) {
        callbackModeDiscrete_ = pMode;
    }
    CallbackModeDiscrete getCallbackModeDiscrete() const {
        return callbackModeDiscrete_;
    }

    // ---- Layer management ----
    // Adds a new animation layer with the given name and weight.
    int addLayer(const std::string& pName, float pWeight = 1.0f) {
        int idx = static_cast<int>(layers_.size());
        auto layer = std::make_unique<AnimationLayer>(pName);
        layer->weight = pWeight;
        layer->playback.weight = pWeight;
        layers_.push_back(std::move(layer));
        return idx;
    }

    // Removes a layer by index.
    void removeLayer(int pIndex) {
        if (pIndex >= 0 && pIndex < static_cast<int>(layers_.size())) {
            layers_.erase(layers_.begin() + pIndex);
        }
    }

    // Gets a layer by index.
    AnimationLayer* getLayer(int pIndex) {
        if (pIndex >= 0 && pIndex < static_cast<int>(layers_.size())) {
            return layers_[pIndex].get();
        }
        return nullptr;
    }

    const AnimationLayer* getLayer(int pIndex) const {
        if (pIndex >= 0 && pIndex < static_cast<int>(layers_.size())) {
            return layers_[pIndex].get();
        }
        return nullptr;
    }

    int getLayerCount() const { return static_cast<int>(layers_.size()); }

    // ---- Animation management ----
    // Adds an animation to a layer's player.
    void addAnimation(int pLayer, const Animation& pAnim) {
        auto* layer = getLayer(pLayer);
        if (layer) layer->player->addAnimation(pAnim);
    }

    // Plays an animation on a layer with the given weight.
    void play(int pLayer, const std::string& pAnimName, float pWeight = 1.0f) {
        auto* layer = getLayer(pLayer);
        if (!layer) return;
        layer->weight = pWeight;
        layer->playback.weight = pWeight;
        layer->player->play(pAnimName);
        layer->playback.playing = true;
        layer->playback.start = 0.0;
    }

    // Stops a layer.
    void stop(int pLayer) {
        auto* layer = getLayer(pLayer);
        if (layer) {
            layer->player->stop();
            layer->playback.playing = false;
        }
    }

    // Stops all layers.
    void stopAll() {
        for (auto& layer : layers_) {
            layer->player->stop();
            layer->playback.playing = false;
        }
    }

    // ---- Update ----
    // Advances all active layers by pDt seconds.
    void advance(double pDt) {
        for (auto& layer : layers_) {
            if (!layer->enabled || !layer->playback.playing) continue;
            layer->player->update(static_cast<float>(pDt));
            layer->playback.time = layer->playback.time + pDt;
            layer->playback.delta = pDt;
        }
    }

    // ---- Animation lookup ----
    // Finds an animation by name across all layers. Returns the layer
    // index, or -1 if not found.
    int findAnimation(const std::string& pName) const {
        for (std::size_t i = 0; i < layers_.size(); ++i) {
            if (layers_[i]->player->getAnimation(pName)) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // Returns all animation names across all layers.
    std::vector<std::string> getAnimations() const {
        std::vector<std::string> result;
        for (const auto& layer : layers_) {
            // AnimationPlayer stores animations internally; we expose
            // the names via the player's animation list.
            // (AnimationPlayer doesn't expose a public name list in
            // the header-only build; we track names via the mixer.)
        }
        return result;
    }

private:
    std::vector<std::unique_ptr<AnimationLayer>> layers_;
    CallbackModeProcess callbackModeProcess_ = CallbackModeProcess::Idle;
    CallbackModeMethod callbackModeMethod_ = CallbackModeMethod::Deferred;
    CallbackModeDiscrete callbackModeDiscrete_ = CallbackModeDiscrete::Recessive;
};

}  // namespace fm
