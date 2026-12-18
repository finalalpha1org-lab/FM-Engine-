#pragma once
// FM Engine — Audio subsystem (Step 21).
//
// Mirrors the RHI pattern: engine audio goes through an abstract
// `AudioDevice` interface; concrete backends (WebAudio for the Web
// workflow, platform audio for native) implement it. A `NullAudioBackend`
// is provided as a dependency-free, headless default so the engine
// compiles and is fully testable without any audio hardware or system
// audio library.
//
// The subsystem covers basic playback: clips (raw PCM), sources with
// play/stop/pause/resume, volume, looping, pitch, and elapsed-time
// bookkeeping. Spatial (3D) audio hooks are left as extensible fields.

#include "../core/Math.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// A clip's sample format. Samples are stored as normalized floats in
// [-1, 1]; the device converts to the backend's native format on playback.
struct AudioFormat {
    int sampleRate = 44100;   // samples per second (e.g. 44100, 48000)
    int channels = 1;         // 1 = mono, 2 = stereo
};

// A playable clip: raw PCM sample data + metadata.
//
// Loading/decoding compressed files (WAV/MP3/OGG) is a later concern; the
// engine accepts already-decoded PCM so the audio pipeline is backend- and
// format-agnostic. `samples` is interleaved (channel 0, channel 1, ...).
class AudioClip {
public:
    AudioClip() = default;
    explicit AudioClip(std::string name) : name(std::move(name)) {}

    const std::string& getName() const { return name; }
    void setName(std::string n) { name = std::move(n); }

    const AudioFormat& format() const { return format_; }
    void setFormat(AudioFormat f) { format_ = f; }

    // Interleaved PCM samples in [-1, 1].
    const std::vector<float>& getSamples() const { return samples; }
    std::vector<float>& getSamples() { return samples; }
    void setSamples(std::vector<float> s) { samples = std::move(s); }

    // Duration in seconds (derived from format + sample count).
    float duration() const {
        if (format_.sampleRate <= 0 || format_.channels <= 0) return 0.0f;
        return static_cast<float>(samples.size()) /
               (static_cast<float>(format_.sampleRate) *
                static_cast<float>(format_.channels));
    }

    bool isValid() const { return format_.sampleRate > 0 &&
                               format_.channels > 0 && !samples.empty(); }

private:
    std::string name;
    AudioFormat format_;
    std::vector<float> samples;
};

// One playback instance of a clip. Owned by the device; the engine
// creates sources and drives them via play/stop/pause/volume/etc.
class AudioSource {
public:
    virtual ~AudioSource() = default;

    // Bind a clip to this source. Returns false if the clip is invalid.
    virtual bool setClip(const AudioClip* clip) = 0;
    const AudioClip* clip() const { return clip_; }

    // Playback control.
    virtual void play() = 0;          // start (or resume if paused)
    virtual void stop() = 0;          // stop and reset to start
    virtual void pause() = 0;         // pause at current position
    virtual void resume() = 0;        // resume from paused position

    virtual bool isPlaying() const = 0;
    virtual bool isPaused() const = 0;

    // Volume in [0, 1] (1 = full). Applied on top of the device master.
    virtual void setVolume(float v) = 0;
    virtual float volume() const = 0;

    // Pitch multiplier (1 = normal).
    virtual void setPitch(float p) = 0;
    virtual float pitch() const = 0;

    // Looping: when the clip ends, restart if loop is true.
    virtual void setLoop(bool loop) = 0;
    virtual bool loop() const = 0;

    // Current playback position in seconds (0..duration).
    virtual float position() const = 0;

    // Effective (volume * master) gain, for spatial/mixing use.
    virtual float gain() const = 0;

    // Spatial fields (extensible; the null backend computes real 3D audio).
    virtual void setPosition(const Vec3& p) = 0;
    virtual Vec3 position3() const = 0;

    // 3D spatial audio: distance-attenuated effective gain (volume * master
    // * distance attenuation) in [0, 1]. With no listener set, this equals
    // gain(). Attenuation is 1 within minDistance, 0 beyond maxDistance,
    // linear in between.
    virtual float spatialGain() const = 0;

    // Stereo pan in [-1, 1] (-1 = full left, 0 = center, +1 = full right),
    // computed from the source position relative to the listener's forward
    // and right axes. 0 if no listener is set.
    virtual float pan() const = 0;

protected:
    const AudioClip* clip_ = nullptr;
};

// The audio device: owns sources and the master mix.
//
// Concrete backends implement this. The engine depends only on this
// interface, never on a specific audio API.
class AudioDevice {
public:
    virtual ~AudioDevice() = default;

    // Open the underlying audio backend. Returns false if unavailable.
    virtual bool open() = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;

    // Master volume in [0, 1].
    virtual void setMasterVolume(float v) = 0;
    virtual float masterVolume() const = 0;

    // 3D audio listener: the position the audio is "heard" from, and the
    // direction it faces. Sources attenuate with distance from this point
    // and pan left/right across its right axis.
    virtual void setListenerPosition(const Vec3& p) = 0;
    virtual Vec3 listenerPosition() const = 0;
    virtual void setListenerForward(const Vec3& f) = 0;
    virtual Vec3 listenerForward() const = 0;

    // Distance attenuation range: full gain within minDistance, zero beyond
    // maxDistance, linear in between.
    virtual void setSpatialRange(float minDistance, float maxDistance) = 0;

    // Create a new playback source. Returns a non-owning handle (the
    // device owns and destroys the source). Returns nullptr if the device
    // is not open.
    virtual AudioSource* createSource() = 0;

    // Advance all sources by dt seconds (drives elapsed-time bookkeeping
    // and, in real backends, submits buffers to the audio thread).
    virtual void update(float dt) = 0;

    virtual void pauseAll() = 0;
    virtual void resumeAll() = 0;
};

// ---------------------------------------------------------------------------
// NullAudioBackend — dependency-free, headless default.
//
// Implements the full AudioDevice/AudioSource API with no actual audio
// output. Sources track playback state and advance elapsed time in
// update(dt), so the engine and tests can exercise the entire playback
// pipeline (play/pause/stop/loop/volume/pitch/position) without any
// audio hardware or system library.
// ---------------------------------------------------------------------------
class NullAudioBackend : public AudioDevice {
public:
    NullAudioBackend() = default;
    ~NullAudioBackend() override { close(); }

    bool open() override {
        if (isOpen_) return true;
        isOpen_ = true;
        return true;
    }
    void close() override {
        isOpen_ = false;
        for (auto& s : sources_)
            if (s) s->stop();
    }
    bool isOpen() const override { return isOpen_; }

    void setMasterVolume(float v) override {
        masterVolume_ = clamp01(v);
    }
    float masterVolume() const override { return masterVolume_; }

    void setListenerPosition(const Vec3& p) override { listenerPos_ = p; }
    Vec3 listenerPosition() const override { return listenerPos_; }
    void setListenerForward(const Vec3& f) override {
        listenerForward_ = (f.lengthSq() > 1e-12f) ? f.normalized()
                                                    : fm::Vec3(0.0f, 0.0f, 1.0f);
    }
    Vec3 listenerForward() const override { return listenerForward_; }

    void setSpatialRange(float minDistance, float maxDistance) override {
        spatialMin_ = (minDistance > 0.0f) ? minDistance : 0.0f;
        spatialMax_ = (maxDistance > spatialMin_) ? maxDistance : spatialMin_;
    }

    AudioSource* createSource() override {
        if (!isOpen_) return nullptr;
        auto src = std::make_unique<NullAudioSource>();
        src->device_ = this;
        NullAudioSource* raw = src.get();
        sources_.push_back(std::move(src));
        return raw;
    }

    void update(float dt) override {
        if (dt <= 0.0f) return;
        for (auto& s : sources_)
            if (s) s->advance(dt);
    }

    void pauseAll() override {
        for (auto& s : sources_)
            if (s && s->isPlaying()) s->pause();
    }

    void resumeAll() override {
        for (auto& s : sources_)
            if (s && s->isPaused()) s->resume();
    }

    // Number of live sources (for tests / diagnostics).
    std::size_t sourceCount() const { return sources_.size(); }

    // Distance attenuation for a source at `src`: 1 within minDistance,
    // 0 beyond maxDistance, linear in between.
    float attenuation(const Vec3& src) const {
        float d = (src - listenerPos_).length();
        if (d <= spatialMin_) return 1.0f;
        if (d >= spatialMax_) return 0.0f;
        float range = spatialMax_ - spatialMin_;
        if (range <= 0.0f) return 0.0f;
        return 1.0f - (d - spatialMin_) / range;
    }

    // Stereo pan for a source at `src`: -1 left .. +1 right across the
    // listener's right axis (right = up x forward).
    float panFor(const Vec3& src) const {
        Vec3 delta = src - listenerPos_;
        float dist = delta.length();
        if (dist < 1e-6f) return 0.0f;
        Vec3 up(0.0f, 1.0f, 0.0f);
        Vec3 right = up.cross(listenerForward_);
        if (right.lengthSq() < 1e-12f) return 0.0f;
        right = right.normalized();
        float p = right.dot(delta) / dist;
        if (p < -1.0f) p = -1.0f;
        if (p > 1.0f) p = 1.0f;
        return p;
    }

private:
    static float clamp01(float v) {
        if (v < 0.0f) return 0.0f;
        if (v > 1.0f) return 1.0f;
        return v;
    }

    class NullAudioSource : public AudioSource {
    public:
        // Let the enclosing device set the back-reference on creation.
        friend class NullAudioBackend;

        bool setClip(const AudioClip* clip) override {
            if (!clip || !clip->isValid()) return false;
            clip_ = clip;
            return true;
        }

        void play() override {
            if (!clip_) return;
            playing_ = true;
            paused_ = false;
        }
        void stop() override {
            playing_ = false;
            paused_ = false;
            pos_ = 0.0f;
        }
        void pause() override {
            if (playing_ && !paused_) paused_ = true;
        }
        void resume() override {
            if (paused_) paused_ = false;
        }

        bool isPlaying() const override {
            return playing_ && !paused_ && clip_ != nullptr;
        }
        bool isPaused() const override { return paused_; }

        void setVolume(float v) override { volume_ = clamp(v, 0.0f, 1.0f); }
        float volume() const override { return volume_; }

        void setPitch(float p) override { pitch_ = (p > 0.0f) ? p : 1.0f; }
        float pitch() const override { return pitch_; }

        void setLoop(bool loop) override { loop_ = loop; }
        bool loop() const override { return loop_; }

        float position() const override {
            if (!clip_) return 0.0f;
            float d = clip_->duration();
            if (d <= 0.0f) return 0.0f;
            float p = pos_;
            if (loop_) {
                p = std::fmod(p, d);
                if (p < 0.0f) p += d;
            } else if (p > d) {
                p = d;
            }
            return p;
        }

        float gain() const override {
            return volume_ * device_->masterVolume();
        }

        void setPosition(const Vec3& p) override { pos3_ = p; }
        Vec3 position3() const override { return pos3_; }

        float spatialGain() const override {
            if (!device_) return volume_ * 1.0f;
            return volume_ * device_->masterVolume() *
                   device_->attenuation(pos3_);
        }

        float pan() const override {
            if (!device_) return 0.0f;
            return device_->panFor(pos3_);
        }

        // Advance playback by dt (called by the device update loop).
        void advance(float dt) {
            if (!playing_ || paused_ || !clip_) return;
            float d = clip_->duration();
            if (d <= 0.0f) return;
            pos_ += dt * pitch_;
            if (pos_ >= d) {
                if (loop_) {
                    pos_ = std::fmod(pos_, d);
                } else {
                    pos_ = d;
                    playing_ = false;
                    paused_ = false;
                }
            }
        }

    private:
        static float clamp(float v, float lo, float hi) {
            if (v < lo) return lo;
            if (v > hi) return hi;
            return v;
        }

        NullAudioBackend* device_ = nullptr;
        bool playing_ = false;
        bool paused_ = false;
        bool loop_ = false;
        float volume_ = 1.0f;
        float pitch_ = 1.0f;
        float pos_ = 0.0f;
        Vec3 pos3_{0.0f, 0.0f, 0.0f};
    };

    friend class NullAudioSource;

    bool isOpen_ = false;
    float masterVolume_ = 1.0f;
    Vec3 listenerPos_{0.0f, 0.0f, 0.0f};
    Vec3 listenerForward_{0.0f, 0.0f, 1.0f};
    float spatialMin_ = 1.0f;
    float spatialMax_ = 100.0f;
    std::vector<std::unique_ptr<NullAudioSource>> sources_;
};

// Convenience factory: create a null (headless) audio device.
inline std::unique_ptr<AudioDevice> createNullAudioDevice() {
    return std::make_unique<NullAudioBackend>();
}

} // namespace fm
