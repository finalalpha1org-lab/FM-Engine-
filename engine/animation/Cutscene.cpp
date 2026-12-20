// ============================================================================
// FM Engine — Cutscene Implementation (Step 28a)
// ============================================================================

#include "animation/Cutscene.h"

#include <algorithm>
#include <sstream>

namespace fm {

// ============================================================================
// CutsceneClip
// ============================================================================

float CutsceneClip::duration() const {
    float end = endTime();
    if (tracks_.empty()) return 0.0f;
    return end + tailDuration_;
}

size_t CutsceneClip::findNextTrackIndex(float time) const {
    for (size_t i = 0; i < tracks_.size(); ++i) {
        if (tracks_[i].time >= time - 1e-4f) return i;
    }
    return tracks_.size();
}

// ============================================================================
// CutscenePlayer
// ============================================================================

void CutscenePlayer::play() {
    if (!clip_ || clip_->empty()) return;

    if (state_ == ClipState::Paused) {
        state_ = ClipState::Playing;
        if (events_.onResumed) events_.onResumed();
        return;
    }

    // Restart from beginning.
    currentTime_ = 0.0f;
    nextTrackIndex_ = clip_->findNextTrackIndex(currentTime_);
    loopsPlayed_ = 0;
    state_ = ClipState::Playing;

    if (events_.onStarted) events_.onStarted();
}

void CutscenePlayer::playFrom(float time) {
    if (!clip_ || clip_->empty()) return;

    currentTime_ = time;
    nextTrackIndex_ = clip_->findNextTrackIndex(currentTime_);
    loopsPlayed_ = 0;
    state_ = ClipState::Playing;

    if (events_.onStarted) events_.onStarted();
}

void CutscenePlayer::pause() {
    if (state_ != ClipState::Playing) return;
    state_ = ClipState::Paused;
    if (events_.onPaused) events_.onPaused();
}

void CutscenePlayer::resume() {
    if (state_ != ClipState::Paused) return;
    state_ = ClipState::Playing;
    if (events_.onResumed) events_.onResumed();
}

void CutscenePlayer::reset() {
    currentTime_ = 0.0f;
    nextTrackIndex_ = 0;
}

void CutscenePlayer::stop() {
    state_ = ClipState::Idle;
    currentTime_ = 0.0f;
    nextTrackIndex_ = 0;
    if (events_.onStopped) events_.onStopped();
}

void CutscenePlayer::restart() {
    stop();
    play();
}

float CutscenePlayer::progress() const {
    float dur = duration();
    if (dur <= 0.0f) return 0.0f;
    return fm::clamp(currentTime_ / dur, 0.0f, 1.0f);
}

void CutscenePlayer::fireTrack(const CutsceneTrack& track) {
    switch (track.type) {
        case TrackType::Animation: {
            if (!animPlayer_) return;
            if (track.action == TrackAction::Start) {
                animPlayer_->play(track.animationName);
            } else if (track.action == TrackAction::Stop) {
                animPlayer_->stop();
            }
            break;
        }
        case TrackType::Scene: {
            if (!sceneManager_) return;
            if (track.action == TrackAction::Start) {
                sceneManager_->transitionTo(track.sceneName,
                    TransitionType::Instant, 0.0f);
            }
            break;
        }
        case TrackType::Camera: {
            cameraPosition_ = track.cameraPosition;
            cameraRotation_ = track.cameraRotation;
            break;
        }
        case TrackType::Event: {
            if (track.eventCallback) {
                track.eventCallback();
            }
            break;
        }
        case TrackType::Audio: {
            // Audio track integration — left for AudioStreamPlayer.
            // The callback mechanism handles it via Event type if needed.
            break;
        }
        case TrackType::Wait: {
            // No action — just a time marker.
            break;
        }
    }

    if (events_.onTrackFired) {
        events_.onTrackFired(track.name);
    }
}

bool CutscenePlayer::checkFinished() {
    float dur = duration();
    if (currentTime_ >= dur && dur > 0.0f) {
        if (clip_->loop()) {
            if (clip_->loopCount() > 0) {
                // Loop count mode: loop N times then stop.
                loopsPlayed_++;
                if (loopsPlayed_ < clip_->loopCount()) {
                    currentTime_ = clip_->startTime();
                    nextTrackIndex_ = clip_->findNextTrackIndex(currentTime_);
                    return false;
                }
            } else {
                // Loop forever.
                loopsPlayed_++;
                currentTime_ = clip_->startTime();
                nextTrackIndex_ = clip_->findNextTrackIndex(currentTime_);
                return false;
            }
        }

        // Finished.
        state_ = ClipState::Finished;
        if (events_.onFinished) events_.onFinished();
        return true;
    }
    return false;
}

void CutscenePlayer::update(float dt) {
    if (state_ != ClipState::Playing || !clip_ || clip_->empty()) {
        return;
    }

    currentTime_ += dt;

    // Fire all tracks whose time is <= currentTime.
    const auto& tracks = clip_->tracks();
    while (nextTrackIndex_ < tracks.size()) {
        const CutsceneTrack& track = tracks[nextTrackIndex_];
        if (track.time > currentTime_) break;
        fireTrack(track);
        ++nextTrackIndex_;
    }

    // Check if finished.
    checkFinished();

    if (events_.onTimeChanged) {
        events_.onTimeChanged(currentTime_);
    }
}

// ============================================================================
// Serialization
// ============================================================================

std::string CutscenePlayer::serialize() const {
    if (!clip_) return "";
    std::ostringstream oss;
    oss << "CUTSCENE " << clip_->name << "\n";
    oss << "DURATION " << clip_->duration() << "\n";
    oss << "LOOP " << (clip_->loop() ? 1 : 0) << "\n";
    oss << "LOOPCOUNT " << clip_->loopCount() << "\n";
    oss << "TAILDURATION " << clip_->tailDuration() << "\n";
    oss << "TRACKS\n";
    for (const auto& t : clip_->tracks()) {
        oss << "TRACK " << t.name << "\n";
        oss << "TYPE " << static_cast<int>(t.type) << "\n";
        oss << "ACTION " << static_cast<int>(t.action) << "\n";
        oss << "TIME " << t.time << "\n";
        oss << "DURATION " << t.duration << "\n";
        if (!t.animationName.empty())
            oss << "ANIM " << t.animationName << "\n";
        if (!t.sceneName.empty())
            oss << "SCENE " << t.sceneName << "\n";
        if (!t.audioName.empty())
            oss << "AUDIO " << t.audioName << "\n";
        oss << "CAM " << t.cameraPosition.x << " " << t.cameraPosition.y
            << " " << t.cameraPosition.z << " "
            << t.cameraRotation.x << " " << t.cameraRotation.y
            << " " << t.cameraRotation.z << "\n";
        oss << "ENDTRACK\n";
    }
    oss << "END\n";
    return oss.str();
}

bool CutscenePlayer::deserialize(const std::string& data, CutsceneClip& out) {
    std::istringstream iss(data);

    // Safe float parse helper.
    auto safeFloat = [](const std::string& s, float defaultVal) -> float {
        try { return std::stof(s); } catch (...) { return defaultVal; }
    };
    // Safe int parse helper.
    auto safeInt = [](const std::string& s, int defaultVal) -> int {
        try { return std::stoi(s); } catch (...) { return defaultVal; }
    };
    std::string line;
    std::string clipName;
    float duration = 0.0f;
    bool loop = false;
    int loopCount = 0;
    float tailDuration = 0.0f;

    // Read header.
    if (!std::getline(iss, line) || line.substr(0, 9) != "CUTSCENE ")
        return false;
    clipName = line.substr(9);

    while (std::getline(iss, line)) {
        if (line == "TRACKS") {
            // Read tracks.
            while (std::getline(iss, line)) {
                if (line == "END") break;
                if (line.substr(0, 6) != "TRACK ") continue;

                CutsceneTrack t;
                t.name = line.substr(6);

                while (std::getline(iss, line)) {
                    if (line == "ENDTRACK") break;
                    if (line.substr(0, 5) == "TYPE ")
                        t.type = static_cast<TrackType>(safeInt(line.substr(5), 0));
                    else if (line.substr(0, 7) == "ACTION ")
                        t.action = static_cast<TrackAction>(safeInt(line.substr(7), 0));
                    else if (line.substr(0, 5) == "TIME ")
                        t.time = safeFloat(line.substr(5), 0.0f);
                    else if (line.substr(0, 8) == "DURATION")
                        t.duration = safeFloat(line.substr(9), 0.0f);
                    else if (line.substr(0, 5) == "ANIM ")
                        t.animationName = line.substr(5);
                    else if (line.substr(0, 7) == "SCENE ")
                        t.sceneName = line.substr(7);
                    else if (line.substr(0, 6) == "AUDIO ")
                        t.audioName = line.substr(6);
                    else if (line.substr(0, 4) == "CAM ") {
                        std::istringstream css(line.substr(4));
                        css >> t.cameraPosition.x >> t.cameraPosition.y
                            >> t.cameraPosition.z
                            >> t.cameraRotation.x >> t.cameraRotation.y
                            >> t.cameraRotation.z;
                    }
                }
                out.addTrack(std::move(t));
            }
        } else if (line.substr(0, 9) == "DURATION ") {
            duration = safeFloat(line.substr(9), 0.0f);
        } else if (line.substr(0, 5) == "LOOP ") {
            loop = line.substr(5) == "1";
        } else if (line.substr(0, 10) == "LOOPCOUNT ") {
            loopCount = safeInt(line.substr(10), 0);
        } else if (line.substr(0, 13) == "TAILDURATION ") {
            tailDuration = safeFloat(line.substr(13), 0.0f);
        }
    }

    out.name = clipName;
    out.setLoop(loop);
    out.setLoopCount(loopCount);
    out.setTailDuration(tailDuration);
    return true;
}

} // namespace fm
