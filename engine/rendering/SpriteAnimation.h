// ============================================================================
// FM Engine — Rendering: Sprite Animation System (Step 27m)
// ----------------------------------------------------------------------------
// Frame-based sprite animation on top of SpriteAtlas and SpriteRenderer2D.
// Plays through a sequence of atlas frames at a configurable frame rate,
// supporting play, pause, stop, loop, and direction (forward/reverse/
// ping-pong).
//
//   SpriteAnimationClip  — a named sequence of frames with frame rate,
//                          loop mode, and playback state.
//   SpriteAnimator      — plays a clip, updates the current frame each
//                          tick, and exposes the active SpriteRegion
//                          and Sprite2D for rendering.
//
// No engine systems are modified — this is a new rendering-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/Math.h"
#include "rendering/SpriteAtlas.h"
#include "rendering/SpriteRenderer2D.h"

namespace fm {

// ============================================================================
// SpriteAnimationClip — a sequence of frames to animate
// ============================================================================

// Playback direction for a sprite animation.
enum class SpriteAnimDirection {
    Forward,    // Play frames 0 → last
    Reverse,    // Play frames last → 0
    PingPong,   // Forward then reverse, alternating
};

// Loop behavior.
enum class SpriteAnimLoop {
    None,        // Stop at the last frame
    Loop,        // Repeat from the beginning
    PingPong,    // Alternate direction each loop
};

// A named sequence of atlas frame regions to play back as an animation.
struct SpriteAnimationClip {
    std::string name;
    std::vector<SpriteRegion> frames;  // ordered frame regions in the atlas
    float frameRate = 12.0f;           // frames per second
    SpriteAnimLoop loop = SpriteAnimLoop::Loop;
    SpriteAnimDirection direction = SpriteAnimDirection::Forward;

    bool isValid() const { return !frames.empty(); }
    float frameDuration() const {
        return (isValid() && frameRate > 0.0f) ? 1.0f / frameRate : 0.0f;
    }
    float totalDuration() const {
        return isValid() ? frames.size() * frameDuration() : 0.0f;
    }
};

// ============================================================================
// SpriteAnimator — plays a sprite animation clip
// ============================================================================

// Plays a SpriteAnimationClip frame by frame. Each update() advances
// the playback time and selects the current frame. The active frame's
// SpriteRegion and a Sprite2D (with position, size, rotation, tint)
// are exposed for the renderer to draw.
class SpriteAnimator {
public:
    SpriteAnimator() = default;

    explicit SpriteAnimator(const SpriteAnimationClip* clip) {
        setClip(clip);
    }

    // ---- Clip ----

    void setClip(const SpriteAnimationClip* clip) {
        clip_ = clip;
        reset();
    }

    const SpriteAnimationClip* clip() const { return clip_; }

    // ---- Playback control ----

    void play() {
        if (clip_ && clip_->isValid()) {
            playing_ = true;
            hasStarted_ = true;
        }
    }
    void pause() { playing_ = false; }
    void stop() {
        playing_ = false;
        hasStarted_ = false;
        elapsedTime_ = 0.0f;
        currentFrame_ = 0;
        frameAccumulator_ = 0.0f;
        playingForward_ = true;
    }

    void reset() { stop(); }

    bool isPlaying() const { return playing_; }
    bool isPaused() const { return !playing_ && hasStarted_; }
    bool isStopped() const { return !playing_ && !hasStarted_; }

    // ---- State ----

    float elapsedTime() const { return elapsedTime_; }
    std::size_t currentFrame() const { return currentFrame_; }
    std::size_t totalFrames() const { return clip_ ? clip_->frames.size() : 0; }

    // ---- Frame access ----

    // Returns the SpriteRegion of the current frame, or an invalid one.
    SpriteRegion currentRegion() const {
        if (!clip_ || currentFrame_ >= clip_->frames.size())
            return SpriteRegion{};
        return clip_->frames[currentFrame_];
    }

    // Builds a Sprite2D from the current frame with the given transform
    // and tint. Returns a Sprite2D ready for SpriteRenderer2D.
    Sprite2D buildSprite(const Vec3& position, const Vec2& size,
                          float rotation = 0.0f,
                          const Vec4& tint = Vec4(1.0f, 1.0f, 1.0f, 1.0f)) const {
        Sprite2D sprite;
        sprite.position = position;
        sprite.size = size;
        sprite.rotation = rotation;
        sprite.tint = tint;
        sprite.region = currentRegion();
        return sprite;
    }

    // ---- Update ----

    // Advances the animation by dt seconds. Updates the current frame
    // based on the clip's frame rate and loop settings.
    void update(float dt);

    // Gets the progress of the current loop cycle [0, 1].
    float loopProgress() const {
        if (!clip_ || !clip_->isValid()) return 0.0f;
        float frameDur = clip_->frameDuration();
        if (frameDur <= 0.0f) return 0.0f;
        float cycleTime = frameDur * static_cast<float>(clip_->frames.size());
        if (cycleTime <= 0.0f) return 0.0f;
        return fm::clamp(elapsedTime_ / cycleTime, 0.0f, 1.0f);
    }

private:
    const SpriteAnimationClip* clip_ = nullptr;

    bool playing_ = false;
    bool hasStarted_ = false;

    float elapsedTime_ = 0.0f;
    float frameAccumulator_ = 0.0f;  // float frame count for smooth advance
    std::size_t currentFrame_ = 0;
    bool playingForward_ = true;

    void selectFrame();
};

} // namespace fm
