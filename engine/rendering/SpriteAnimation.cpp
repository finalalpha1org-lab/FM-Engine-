// ============================================================================
// FM Engine — Rendering: Sprite Animation Implementation (Step 27m)
// ============================================================================

#include "rendering/SpriteAnimation.h"

#include <cmath>

namespace fm {

void SpriteAnimator::update(float dt) {
    if (!clip_ || !clip_->isValid()) return;

    if (!playing_) return;

    elapsedTime_ += dt;

    float frameDur = clip_->frameDuration();
    if (frameDur <= 0.0f) return;

    // Accumulate frames as float for smooth advance.
    frameAccumulator_ += dt / frameDur;

    selectFrame();
}

void SpriteAnimator::selectFrame() {
    if (!clip_ || !clip_->isValid()) return;

    float numFrames = static_cast<float>(clip_->frames.size());
    float idx = frameAccumulator_;

    if (clip_->direction == SpriteAnimDirection::Reverse) {
        // Reverse: frame 0 is the last frame.
        if (idx >= numFrames) {
            if (clip_->loop == SpriteAnimLoop::Loop) {
                idx = fmod(idx, numFrames);
            } else if (clip_->loop == SpriteAnimLoop::PingPong) {
                // Reverse ping-pong: go back down.
                idx = 2.0f * numFrames - 2.0f - idx;
                playingForward_ = false;
            } else {
                // No loop: clamp to last frame.
                idx = numFrames - 1.0f;
                playing_ = false;
            }
        }
        currentFrame_ = static_cast<std::size_t>(numFrames - 1.0f - fmod(idx, numFrames));
    } else {
        // Forward or ping-pong.
        if (clip_->loop == SpriteAnimLoop::PingPong && numFrames > 1.0f) {
            // Triangle wave: cycle length is 2*(N-1).
            float cycleLen = 2.0f * (numFrames - 1.0f);
            idx = fmod(idx, cycleLen);
            if (idx < numFrames) {
                currentFrame_ = static_cast<std::size_t>(idx);
                playingForward_ = true;
            } else {
                currentFrame_ = static_cast<std::size_t>(2.0f * numFrames - 2.0f - idx);
                playingForward_ = false;
            }
        } else if (idx >= numFrames) {
            if (clip_->loop == SpriteAnimLoop::Loop) {
                idx = fmod(idx, numFrames);
                playingForward_ = true;
                currentFrame_ = static_cast<std::size_t>(idx);
            } else {
                // No loop: clamp to last frame.
                idx = numFrames - 1.0f;
                currentFrame_ = static_cast<std::size_t>(numFrames - 1.0f);
                playing_ = false;
                return;
            }
        } else {
            currentFrame_ = static_cast<std::size_t>(idx);
        }
    }

    currentFrame_ = fm::clamp(currentFrame_, std::size_t(0), clip_->frames.size() - 1);
}

} // namespace fm
