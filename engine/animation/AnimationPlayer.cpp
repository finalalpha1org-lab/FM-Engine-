// ============================================================================
// FM Engine — Animation: AnimationPlayer Implementation (Step 27s)
// ============================================================================

#include "animation/AnimationPlayer.h"

#include <algorithm>

namespace fm {

// ============================================================================
// Playback control
// ============================================================================

void AnimationPlayer::play(const std::string& name) {
    auto it = animations_.find(name);
    if (it == animations_.end()) return;

    // If already playing the same animation, restart.
    if (playing_ && currentAnimationName_ == name) {
        restart();
        return;
    }

    previousAnimation_ = currentAnimationName_;
    previousTime_ = currentTime_;
    currentAnimationName_ = name;
    currentTime_ = 0.0f;
    playing_ = true;
    paused_ = false;

    if (startedCallback_) {
        startedCallback_();
    }
}

void AnimationPlayer::playWithFade(const std::string& name, float fadeDuration) {
    auto it = animations_.find(name);
    if (it == animations_.end()) return;

    if (fadeDuration <= 0.0f) {
        play(name);
        return;
    }

    previousAnimation_ = currentAnimationName_;
    previousTime_ = currentTime_;
    currentAnimationName_ = name;
    currentTime_ = 0.0f;
    playing_ = true;
    paused_ = false;
    fadeTime_ = fadeDuration;
    fadeDuration_ = fadeDuration;

    if (startedCallback_) {
        startedCallback_();
    }
}

void AnimationPlayer::restart() {
    if (currentAnimationName_.empty()) return;
    currentTime_ = 0.0f;
    playing_ = true;
    paused_ = false;

    if (startedCallback_) {
        startedCallback_();
    }
}

void AnimationPlayer::pause() {
    if (playing_) {
        playing_ = false;
        paused_ = true;
    }
}

void AnimationPlayer::stop() {
    playing_ = false;
    paused_ = false;
    currentTime_ = 0.0f;
    currentAnimationName_.clear();
    fadeTime_ = 0.0f;
    fadeDuration_ = 0.0f;
    previousAnimation_.clear();
    previousTime_ = 0.0f;
}

void AnimationPlayer::seek(float time) {
    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) return;

    float dur = it->second.duration;
    if (dur <= 0.0f) return;

    currentTime_ = fm::clamp(time, 0.0f, dur);
}

void AnimationPlayer::update(float dt) {
    if (!playing_) return;

    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) {
        stop();
        return;
    }

    float dur = it->second.duration;
    if (dur <= 0.0f) return;

    // Advance time, scaled by speed.
    currentTime_ += dt * speed_;

    // Handle loop.
    if (currentTime_ >= dur) {
        if (loop_ || it->second.loop) {
            currentTime_ = std::fmod(currentTime_, dur);
        } else {
            currentTime_ = dur;
            playing_ = false;
            if (finishedCallback_) {
                finishedCallback_();
            }
            return;
        }
    }

    // Handle fade completion.
    if (fadeTime_ > 0.0f) {
        fadeTime_ = std::max(0.0f, fadeTime_ - dt);
    }

    if (stepCallback_) {
        stepCallback_(currentTime_);
    }
}

// ============================================================================
// Sampling
// ============================================================================

std::map<std::string, float> AnimationPlayer::sampleFloatTracks() const {
    std::map<std::string, float> result;
    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) return result;

    for (const auto& track : it->second.floatTracks) {
        if (!track.enabled) continue;
        result[track.name] = track.sample(currentTime_);
    }
    return result;
}

std::map<std::string, Vec2> AnimationPlayer::sampleVec2Tracks() const {
    std::map<std::string, Vec2> result;
    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) return result;

    for (const auto& track : it->second.vec2Tracks) {
        if (!track.enabled) continue;
        result[track.name] = track.sample(currentTime_);
    }
    return result;
}

std::map<std::string, Vec3> AnimationPlayer::sampleVec3Tracks() const {
    std::map<std::string, Vec3> result;
    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) return result;

    for (const auto& track : it->second.vec3Tracks) {
        if (!track.enabled) continue;
        result[track.name] = track.sample(currentTime_);
    }
    return result;
}

bool AnimationPlayer::sampleFloatTrack(const std::string& trackName,
                                       float& outValue) const {
    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) return false;

    for (const auto& track : it->second.floatTracks) {
        if (track.name == trackName && track.enabled) {
            outValue = track.sample(currentTime_);
            return true;
        }
    }
    return false;
}

bool AnimationPlayer::sampleVec2Track(const std::string& trackName,
                                      Vec2& outValue) const {
    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) return false;

    for (const auto& track : it->second.vec2Tracks) {
        if (track.name == trackName && track.enabled) {
            outValue = track.sample(currentTime_);
            return true;
        }
    }
    return false;
}

bool AnimationPlayer::sampleVec3Track(const std::string& trackName,
                                      Vec3& outValue) const {
    auto it = animations_.find(currentAnimationName_);
    if (it == animations_.end()) return false;

    for (const auto& track : it->second.vec3Tracks) {
        if (track.name == trackName && track.enabled) {
            outValue = track.sample(currentTime_);
            return true;
        }
    }
    return false;
}

} // namespace fm
