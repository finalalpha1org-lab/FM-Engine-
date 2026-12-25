#pragma once
// FM Engine — Video playback.
//
// Mirrors FIFE's movie system (fifengine/fifengine, LGPL-2.1): FFmpeg-based
// playback with `Engine::playMovie()` and a FifeGUI VideoWidget, gated by
// ENABLE_MOVIE at build time.
//
// FM Engine adaptation:
//   - This is the engine-level video player API and state machine:
//     load/play/pause/stop/seek with position/duration/looping control.
//   - The decode backend is intentionally pluggable. The default backend
//     is a null backend that tracks state without decoding (so the API is
//     fully testable and the engine builds without FFmpeg). A real decode
//     backend (FFmpeg native, or HTML5 video + WebCodecs for the web build)
//     implements fm::VideoBackend and is injected via setBackend().

#include <cmath>
#include <functional>
#include <memory>
#include <string>

namespace fm {

// Backend interface: performs the actual decode/render work.
class VideoBackend {
public:
    virtual ~VideoBackend() = default;
    // Opens the media at p_path; returns false on failure.
    virtual bool open(const std::string& p_path) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void seek(double p_seconds) = 0;
    // Advances playback by p_dt seconds; returns the new position.
    virtual double update(double p_dt) = 0;
    virtual double duration() const = 0;
};

// A no-decoding backend: tracks state, reports zero duration. Used as the
// default so the engine builds and tests without any media library.
class NullVideoBackend : public VideoBackend {
public:
    bool open(const std::string& p_path) override {
        path_ = p_path;
        return !p_path.empty();
    }
    void play() override { playing_ = true; }
    void pause() override { playing_ = false; }
    void seek(double p_seconds) override { position_ = p_seconds; }
    double update(double p_dt) override {
        if (playing_) position_ += p_dt;
        return position_;
    }
    double duration() const override { return duration_; }

    void setDuration(double p_seconds) { duration_ = p_seconds; }

private:
    std::string path_;
    bool playing_ = false;
    double position_ = 0.0;
    double duration_ = 0.0;
};

class VideoPlayer {
public:
    enum class State {
        Idle,       // nothing loaded
        Loading,    // open() in progress
        Ready,      // loaded, not playing
        Playing,
        Paused,
        Seeking,    // seek in progress
        Failed      // last open() failed
    };

    // Injects a decode backend. Passing nullptr restores the null backend.
    void setBackend(std::unique_ptr<VideoBackend> p_backend) {
        backend_ = std::move(p_backend);
    }

    VideoBackend* backend() { return backend_.get(); }

    // Loads media at p_path. On success state becomes Ready.
    bool load(const std::string& p_path) {
        if (backend_->open(p_path)) {
            position_ = 0.0;
            state_ = State::Ready;
            return true;
        }
        state_ = State::Failed;
        return false;
    }

    void play() {
        if (state_ == State::Ready || state_ == State::Paused) {
            backend_->play();
            state_ = State::Playing;
        }
    }

    void pause() {
        if (state_ == State::Playing) {
            backend_->pause();
            state_ = State::Paused;
        }
    }

    void stop() {
        backend_->pause();
        position_ = 0.0;
        backend_->seek(0.0);
        state_ = state_ == State::Failed ? State::Failed : State::Ready;
    }

    // Seeks to p_seconds (clamped to [0, duration]).
    void seek(double p_seconds) {
        double d = backend_->duration();
        double t = p_seconds;
        if (t < 0.0) t = 0.0;
        if (d > 0.0 && t > d) t = d;
        const State priorState = state_;
        state_ = State::Seeking;
        backend_->seek(t);
        position_ = t;
        if (priorState == State::Playing) {
            // A seek during playback resumes immediately.
            state_ = State::Playing;
        } else {
            state_ = State::Paused;
        }
    }

    // Advances playback by p_dt seconds. Wraps modulo the duration when
    // looping.
    void update(double p_dt) {
        if (state_ != State::Playing) return;
        double d = backend_->duration();
        position_ = backend_->update(p_dt);
        if (looping_ && d > 0.0 && position_ >= d) {
            position_ = std::fmod(position_, d);
            backend_->seek(position_);
        }
    }

    State state() const { return state_; }
    double position() const { return position_; }
    double duration() const { return backend_->duration(); }

    void setLooping(bool p_looping) { looping_ = p_looping; }
    bool isLooping() const { return looping_; }

private:
    std::unique_ptr<VideoBackend> backend_ = std::make_unique<NullVideoBackend>();
    State state_ = State::Idle;
    double position_ = 0.0;
    bool looping_ = false;
};

} // namespace fm
