// ============================================================================
// FM Engine — Animation: AnimationPlayer (Step 27s)
// ----------------------------------------------------------------------------
// A timeline-based keyframe animation player, ported from Godot's
// `AnimationPlayer` (MIT licensed). Plays named animations with
// multiple tracks, each track holding property keyframes that are
// interpolated over time.
//
//   AnimPropertyKeyframe  — a single (time, value) keyframe on a track
//   AnimationTrack2       — a named track with property keyframes,
//                           easing, and enabled/disabled state
//   Animation            — a named animation: duration + multiple tracks
//   AnimationPlayer      — plays animations: play/pause/stop/seek,
//                           loop modes, speed, crossfade, callbacks
//
// No engine systems are modified — this is a new animation-side
// facility building on the existing Tween and AnimationClip APIs.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/Math.h"

namespace fm {

// ============================================================================
// AnimPropertyKeyframe — a single (time, value) keyframe
// ============================================================================

// A keyframe on a property track: the value at a specific time.
template <typename T>
struct AnimPropertyKeyframe {
    float time = 0.0f;
    T value{};

    AnimPropertyKeyframe() = default;
    AnimPropertyKeyframe(float t, T v) : time(t), value(std::move(v)) {}
};

// ============================================================================
// Easing functions for keyframe interpolation
// ============================================================================

enum class EaseType {
    Linear,
    EaseIn,
    EaseOut,
    EaseInOut,
};

inline float easeValue(float t, EaseType type) {
    switch (type) {
    case EaseType::Linear:
        return t;
    case EaseType::EaseIn:
        return t * t;
    case EaseType::EaseOut:
        return 1.0f - (1.0f - t) * (1.0f - t);
    case EaseType::EaseInOut:
        return t < 0.5f ? 2.0f * t * t
                       : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
    }
    return t;
}


// ============================================================================
// lerpValue — interpolates between two values
// ============================================================================

template <typename T>
T lerpValue(const T& a, const T& b, float t) {
    return a + (b - a) * t;
}

template <>
inline Vec2 lerpValue<Vec2>(const Vec2& a, const Vec2& b, float t) {
    return Vec2(lerpValue(a.x, b.x, t), lerpValue(a.y, b.y, t));
}

template <>
inline Vec3 lerpValue<Vec3>(const Vec3& a, const Vec3& b, float t) {
    return Vec3(lerpValue(a.x, b.x, t),
                lerpValue(a.y, b.y, t),
                lerpValue(a.z, b.z, t));
}

// ============================================================================
// AnimationTrack2 — a named property track with keyframes
// ============================================================================

// A property track: holds keyframes for a property, the target name,
// easing, and enabled state. Keyframes are sorted by time.
template <typename T>
class AnimationTrack2 {
public:
    std::string name;
    std::string targetProperty;  // name of the property being animated
    bool enabled = true;

    std::vector<AnimPropertyKeyframe<T>> keyframes;
    EaseType easing = EaseType::Linear;

    // Adds a keyframe, keeping the track sorted by time.
    void addKeyframe(float time, T value) {
        keyframes.emplace_back(time, std::move(value));
        std::sort(keyframes.begin(), keyframes.end(),
                  [](const AnimPropertyKeyframe<T>& a,
                     const AnimPropertyKeyframe<T>& b) {
                      return a.time < b.time;
                  });
    }

    // Returns true if the track has valid keyframes.
    bool isValid() const { return !keyframes.empty(); }

    // Samples the track at time `t`, returning the interpolated value.
    T sample(float t) const {
        if (keyframes.empty()) return T{};
        if (keyframes.size() == 1) return keyframes[0].value;

        t = fm::clamp(t, 0.0f, keyframes.back().time);

        // Find the two keyframes surrounding t.
        std::size_t i = 0;
        std::size_t lastIdx = keyframes.size() - 1;
        for (; i < keyframes.size() - 1; ++i) {
            if (keyframes[i + 1].time > t) break;
        }
        // Clamp to last valid pair.
        if (i >= keyframes.size() - 1) i = lastIdx - 1;
        // i is the index of the earlier keyframe.
        const auto& k0 = keyframes[i];
        const auto& k1 = keyframes[i + 1];

        float t0 = k0.time;
        float t1 = k1.time;
        float localT = (t1 > t0) ? (t - t0) / (t1 - t0) : 0.0f;
        localT = fm::clamp(localT, 0.0f, 1.0f);
        float easedT = easeValue(localT, easing);

        return lerpValue(k0.value, k1.value, easedT);
    }

    // Returns the duration of this track (time of last keyframe).
    float duration() const {
        if (keyframes.empty()) return 0.0f;
        return keyframes.back().time;
    }
};

// ============================================================================
// Animation — a named animation with multiple tracks
// ============================================================================

// A complete animation: a name, duration, and a set of tracks.
// Tracks can be of different types (float, Vec2, Vec3, etc.) —
// stored as a variant-like structure via separate maps.
struct Animation {
    std::string name;
    float duration = 0.0f;
    bool loop = false;

    // Float tracks (most common: position, rotation, scale, etc.)
    std::vector<AnimationTrack2<float>> floatTracks;
    // Vec2 tracks
    std::vector<AnimationTrack2<Vec2>> vec2Tracks;
    // Vec3 tracks
    std::vector<AnimationTrack2<Vec3>> vec3Tracks;

    // Computes duration from the longest track.
    void computeDuration() {
        float maxT = 0.0f;
        for (const auto& t : floatTracks) maxT = std::max(maxT, t.duration());
        for (const auto& t : vec2Tracks) maxT = std::max(maxT, t.duration());
        for (const auto& t : vec3Tracks) maxT = std::max(maxT, t.duration());
        duration = maxT;
    }

    bool isValid() const {
        return !floatTracks.empty() || !vec2Tracks.empty() || !vec3Tracks.empty();
    }

    // Adds a float track.
    AnimationTrack2<float>& addFloatTrack(const std::string& trackName,
                                          const std::string& propName) {
        floatTracks.emplace_back();
        floatTracks.back().name = trackName;
        floatTracks.back().targetProperty = propName;
        return floatTracks.back();
    }

    // Adds a Vec2 track.
    AnimationTrack2<Vec2>& addVec2Track(const std::string& trackName,
                                        const std::string& propName) {
        vec2Tracks.emplace_back();
        vec2Tracks.back().name = trackName;
        vec2Tracks.back().targetProperty = propName;
        return vec2Tracks.back();
    }

    // Adds a Vec3 track.
    AnimationTrack2<Vec3>& addVec3Track(const std::string& trackName,
                                        const std::string& propName) {
        vec3Tracks.emplace_back();
        vec3Tracks.back().name = trackName;
        vec3Tracks.back().targetProperty = propName;
        return vec3Tracks.back();
    }
};

// ============================================================================
// AnimationPlayer — plays animations with timeline control
// ============================================================================

// Plays named animations with full timeline control: play, pause,
// stop, seek, loop, speed, and callbacks. Each tick advances the
// playback time and samples all tracks.
class AnimationPlayer {
public:
    // Callback types.
    using FinishedCallback = std::function<void()>;
    using StartedCallback = std::function<void()>;
    using StepCallback = std::function<void(float)>;

    AnimationPlayer() = default;

    // ---- Animation management ----

    // Adds an animation to the player.
    void addAnimation(const Animation& anim) {
        animations_[anim.name] = anim;
    }

    // Removes an animation by name.
    void removeAnimation(const std::string& name) {
        animations_.erase(name);
        if (currentAnimationName_ == name) {
            stop();
        }
    }

    // Gets an animation by name. Returns nullptr if not found.
    const Animation* getAnimation(const std::string& name) const {
        auto it = animations_.find(name);
        return it != animations_.end() ? &it->second : nullptr;
    }

    Animation* getAnimationMutable(const std::string& name) {
        auto it = animations_.find(name);
        return it != animations_.end() ? &it->second : nullptr;
    }

    bool hasAnimation(const std::string& name) const {
        return animations_.find(name) != animations_.end();
    }

    std::vector<std::string> animationNames() const {
        std::vector<std::string> names;
        names.reserve(animations_.size());
        for (const auto& [name, _] : animations_) {
            names.push_back(name);
        }
        return names;
    }

    // ---- Playback control ----

    // Plays an animation by name. If already playing the same
    // animation, restarts from the beginning.
    void play(const std::string& name);

    // Plays an animation, fading from the current animation.
    void playWithFade(const std::string& name, float fadeDuration);

    // Plays the current animation from the beginning.
    void restart();

    // Pauses playback.
    void pause();

    // Stops playback and resets to the start.
    void stop();

    // Seeks to a specific time in the current animation.
    void seek(float time);

    // Advances playback by dt seconds.
    void update(float dt);

    bool isPlaying() const { return playing_; }
    bool isPaused() const { return paused_; }
    bool isStopped() const { return !playing_ && !paused_; }

    const std::string& currentAnimationName() const { return currentAnimationName_; }
    float currentTime() const { return currentTime_; }
    float duration() const {
        auto it = animations_.find(currentAnimationName_);
        if (it != animations_.end()) return it->second.duration;
        return 0.0f;
    }

    // Returns the progress of the current animation [0, 1].
    float progress() const {
        float dur = duration();
        if (dur <= 0.0f) return 0.0f;
        return fm::clamp(currentTime_ / dur, 0.0f, 1.0f);
    }

    // ---- Settings ----

    void setSpeed(float speed) { speed_ = speed; }
    float speed() const { return speed_; }

    void setLoop(bool loop) { loop_ = loop; }
    bool loop() const { return loop_; }

    // ---- Callbacks ----

    void setFinishedCallback(FinishedCallback cb) { finishedCallback_ = std::move(cb); }
    void setStartedCallback(StartedCallback cb) { startedCallback_ = std::move(cb); }
    void setStepCallback(StepCallback cb) { stepCallback_ = std::move(cb); }

    // ---- Sampling ----

    // Samples all float tracks at the current time. Returns a map
    // of track name → interpolated value.
    std::map<std::string, float> sampleFloatTracks() const;

    // Samples all Vec2 tracks at the current time.
    std::map<std::string, Vec2> sampleVec2Tracks() const;

    // Samples all Vec3 tracks at the current time.
    std::map<std::string, Vec3> sampleVec3Tracks() const;

    // Samples a specific float track by name.
    bool sampleFloatTrack(const std::string& trackName, float& outValue) const;

    // Samples a specific Vec2 track by name.
    bool sampleVec2Track(const std::string& trackName, Vec2& outValue) const;

    // Samples a specific Vec3 track by name.
    bool sampleVec3Track(const std::string& trackName, Vec3& outValue) const;

private:
    std::unordered_map<std::string, Animation> animations_;
    std::string currentAnimationName_;

    bool playing_ = false;
    bool paused_ = false;
    float currentTime_ = 0.0f;
    float speed_ = 1.0f;
    bool loop_ = false;

    float fadeTime_ = 0.0f;       // remaining fade time
    float fadeDuration_ = 0.0f;   // total fade duration
    std::string previousAnimation_;  // for crossfade
    float previousTime_ = 0.0f;     // previous animation time

    FinishedCallback finishedCallback_;
    StartedCallback startedCallback_;
    StepCallback stepCallback_;
};

} // namespace fm
