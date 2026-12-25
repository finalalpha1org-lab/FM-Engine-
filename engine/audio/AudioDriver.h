// ============================================================================
// FM Engine — AudioDriver layer (port of Godot servers/audio/audio_driver.*,
// audio_driver_dummy.*, and the shared ideology of drivers/alsa,
// drivers/pulseaudio, drivers/wasapi, drivers/coreaudio)
// ----------------------------------------------------------------------------
// Godot (MIT) splits audio output into three layers:
//
//   AudioServer      — mixes buses into float stereo frames
//   AudioDriver      — owns the output device, the mix thread and the lock;
//                      asks the server for int32 frames ("audio_server_process")
//                      and converts them to whatever the device wants
//   AudioDriverManager — ordered driver list with Dummy always last; tries the
//                      requested driver first, then every other one in order
//
// FM's engine/audio/Audio.h only had an `AudioDevice` interface (volume +
// listener). This header adds the missing driver layer:
//
//   * AudioDriver           — abstract API (1:1 with Godot's virtuals), mix
//                             timing (time since / to next mix), input ring
//                             buffer, speaker-mode <-> channel mapping and
//                             profiling ticks.
//   * AudioDriverDummy      — Godot's dummy: optional thread that sleeps for
//                             buffer_frames/mix_rate, or manual mix_audio().
//   * AudioDriverManager    — Godot's manager (MAX 10, Dummy last, fallback).
//   * AudioDriverStream     — the ALSA thread_func generalised over an
//                             AudioOutputBackend (open/write/recover/close),
//                             with Pulse/WASAPI channel rules (odd device
//                             channel counts get +1 and the last two engine
//                             channels are down-mixed), WASAPI sample format
//                             conversion (PCM 8/16/24/32 + float32) and the
//                             in-thread output device switch with fallback to
//                             "Default".
//   * MemoryAudioBackend    — scriptable in-memory device (EAGAIN, recoverable
//                             and fatal errors, failing devices) for tests.
//   * WavFileAudioBackend   — writes the device stream to a .wav file
//                             (offline render / "movie writer" use-case).
//
// Deliberate differences from Godot:
//   * Godot's AudioDriverDummy::get_channels() uses {2,4,8,16}, which reports 8
//     channels for 5.1 and 16 for 7.1. FM uses the correct
//     getTotalChannelsBySpeakerMode() table {2,4,6,8} everywhere.
//   * The clock and the mix source are injectable so everything is testable
//     without real hardware.
// ============================================================================
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fm {

// ----------------------------------------------------------------------------
// Small helpers (core/math/math_funcs_binary.h)
// ----------------------------------------------------------------------------
namespace audio_math {

constexpr std::uint32_t nextPowerOf2(std::uint32_t n) {
    if (n == 0) return 0;
    --n;
    n |= n >> 1; n |= n >> 2; n |= n >> 4; n |= n >> 8; n |= n >> 16;
    return n + 1;
}
constexpr std::uint32_t previousPowerOf2(std::uint32_t n) {
    n |= n >> 1; n |= n >> 2; n |= n >> 4; n |= n >> 8; n |= n >> 16;
    return n - (n >> 1);
}
constexpr std::uint32_t closestPowerOf2(std::uint32_t n) {
    std::uint32_t nx = nextPowerOf2(n);
    std::uint32_t px = previousPowerOf2(n);
    return (nx - n) > (n - px) ? px : nx;
}

// ALSA / PulseAudio: buffer_frames = closest_power_of_2(latency * rate / 1000).
inline std::uint32_t bufferFramesForLatency(int latencyMs, int mixRate) {
    long long f = (long long)latencyMs * mixRate / 1000;
    if (f < 1) f = 1;
    return closestPowerOf2((std::uint32_t)f);
}

// AudioServer::_driver_process: float [-1,1] -> int32, 20 significant bits
// shifted into the top of the word.
inline std::int32_t floatToInt32Sample(float v) {
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    if (std::isnan(v)) v = 0.0f;
    std::int32_t q = (std::int32_t)(v * ((1 << 20) - 1));
    std::int32_t a = q < 0 ? -q : q;
    return (q < 0 ? -1 : 1) * (a << 11);
}

}  // namespace audio_math

// ----------------------------------------------------------------------------
// Device sample formats (WASAPI read_sample / write_sample)
// ----------------------------------------------------------------------------
enum class AudioSampleFormat { PCM, Float };

struct AudioDeviceFormat {
    AudioSampleFormat format = AudioSampleFormat::PCM;
    int bitsPerSample = 16;  // PCM: 8, 16, 24, 32. Float: 32.
    int channels = 2;        // channels the device actually has
    int bytesPerSample() const { return bitsPerSample / 8; }
    int frameSize() const { return bytesPerSample() * channels; }
};

namespace audio_convert {

// WASAPI write_sample(): engine int32 -> device sample at index i.
inline void writeSample(const AudioDeviceFormat& f, std::uint8_t* buffer, int i,
                        std::int32_t sample) {
    if (f.format == AudioSampleFormat::PCM) {
        switch (f.bitsPerSample) {
            case 8: ((std::int8_t*)buffer)[i] = (std::int8_t)(sample >> 24); break;
            case 16: {
                std::int16_t s = (std::int16_t)(sample >> 16);
                std::memcpy(buffer + i * 2, &s, 2);
            } break;
            case 24:
                buffer[i * 3 + 2] = (std::uint8_t)(sample >> 24);
                buffer[i * 3 + 1] = (std::uint8_t)(sample >> 16);
                buffer[i * 3 + 0] = (std::uint8_t)(sample >> 8);
                break;
            case 32: std::memcpy(buffer + i * 4, &sample, 4); break;
            default: break;
        }
    } else {
        float v = (float)(sample >> 16) / 32768.f;
        std::memcpy(buffer + i * 4, &v, 4);
    }
}

// WASAPI read_sample(): device sample at index i -> engine int32.
inline std::int32_t readSample(const AudioDeviceFormat& f, const std::uint8_t* buffer, int i) {
    if (f.format == AudioSampleFormat::PCM) {
        std::int32_t sample = 0;
        switch (f.bitsPerSample) {
            case 8: sample = (std::int32_t)((std::uint32_t)buffer[i] << 24); break;
            case 16: {
                std::int16_t s;
                std::memcpy(&s, buffer + i * 2, 2);
                sample = (std::int32_t)((std::uint32_t)(std::int32_t)s << 16);
            } break;
            case 24:
                sample |= (std::int32_t)((std::uint32_t)(std::int32_t)(std::int8_t)buffer[i * 3 + 2] << 24);
                sample |= (std::int32_t)((std::uint32_t)buffer[i * 3 + 1] << 16);
                sample |= (std::int32_t)((std::uint32_t)buffer[i * 3 + 0] << 8);
                break;
            case 32: std::memcpy(&sample, buffer + i * 4, 4); break;
            default: break;
        }
        return sample;
    }
    float v;
    std::memcpy(&v, buffer + i * 4, 4);
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    // Godot: int32_t(v * 32768.0) << 16, which overflows for v == 1.0; FM
    // scales by 32767 and shifts unsigned so full-scale input stays defined.
    std::int32_t q = (std::int32_t)(v * 32767.0f);
    return (std::int32_t)((std::uint32_t)q << 16);
}

// PulseAudio / WASAPI channel negotiation: odd device channel counts get the
// engine running one more channel (mono, 2.1, 5.0, 7.0); even counts up to 8 are
// used as-is; anything else falls back to stereo.
inline int engineChannelsForDevice(int deviceChannels, bool* supported = nullptr) {
    if (supported) *supported = true;
    switch (deviceChannels) {
        case 1: case 3: case 5: case 7: return deviceChannels + 1;
        case 2: case 4: case 6: case 8: return deviceChannels;
        default:
            if (supported) *supported = false;
            return 2;
    }
}

// WASAPI thread_func conversion: engine frames (engineChannels interleaved
// int32) -> device frames. When the device has one channel fewer, all channels
// but the last two pass through and the last two are averaged (stereo -> mono,
// 3.1 -> 2.1, ...). Otherwise min(channels) are copied and extra device
// channels are zero-filled.
inline void convertFrames(const std::int32_t* in, int engineChannels, int frames,
                          const AudioDeviceFormat& dev, std::uint8_t* out) {
    if (engineChannels == dev.channels) {
        for (int i = 0; i < frames * engineChannels; i++) writeSample(dev, out, i, in[i]);
        return;
    }
    int r = 0;
    if (engineChannels == dev.channels + 1) {
        int lastChan = dev.channels - 1;
        for (int i = 0; i < frames; i++) {
            for (int j = 0; j < lastChan; j++) writeSample(dev, out, i * dev.channels + j, in[r++]);
            std::int32_t l = in[r++];
            std::int32_t rr = in[r++];
            std::int32_t c = (std::int32_t)(((std::int64_t)l + (std::int64_t)rr) / 2);
            writeSample(dev, out, i * dev.channels + lastChan, c);
        }
        return;
    }
    int common = std::min(engineChannels, dev.channels);
    for (int i = 0; i < frames; i++) {
        for (int j = 0; j < common; j++) writeSample(dev, out, i * dev.channels + j, in[r + j]);
        for (int j = common; j < dev.channels; j++) writeSample(dev, out, i * dev.channels + j, 0);
        r += engineChannels;
    }
}

// WASAPI / PulseAudio capture: device frames -> stereo int32 for the input
// ring buffer (mono is duplicated, >2 channels keep the first two).
inline void captureToStereo(const std::uint8_t* data, int frames, const AudioDeviceFormat& dev,
                            std::vector<std::int32_t>& outLR) {
    for (int j = 0; j < frames; j++) {
        std::int32_t l = 0, r = 0;
        if (dev.channels >= 2) {
            l = readSample(dev, data, j * dev.channels);
            r = readSample(dev, data, j * dev.channels + 1);
        } else if (dev.channels == 1) {
            l = r = readSample(dev, data, j);
        }
        outLR.push_back(l);
        outLR.push_back(r);
    }
}

// ALSA device list entries are "name;description". The open call strips the
// description.
inline std::string deviceOpenName(const std::string& listEntry) {
    std::size_t p = listEntry.find(';');
    return p == std::string::npos ? listEntry : listEntry.substr(0, p);
}

}  // namespace audio_convert

// ----------------------------------------------------------------------------
// AudioDriver
// ----------------------------------------------------------------------------
class AudioDriver {
public:
    enum class Error { OK = 0, FAILED = 1, ERR_CANT_OPEN = 19, ERR_UNAVAILABLE = 2 };

    enum SpeakerMode {
        SPEAKER_MODE_STEREO = 0,
        SPEAKER_SURROUND_31 = 1,
        SPEAKER_SURROUND_51 = 2,
        SPEAKER_SURROUND_71 = 3,
    };

    // Mix source. `frames` frames of `channels` interleaved int32 samples must
    // be written (this is AudioServer::_driver_process). When unset, silence.
    using ProcessCallback = std::function<void(int frames, int channels, std::int32_t* out)>;
    // Convenience: float stereo-pair source, converted with Godot's quantiser.
    using FloatMixCallback = std::function<void(int frames, int channels, float* out)>;
    using TicksFunc = std::function<std::uint64_t()>;

    static constexpr int DEFAULT_MIX_RATE = 44100;
    static constexpr int DEFAULT_OUTPUT_LATENCY_MS = 15;

    AudioDriver() = default;
    virtual ~AudioDriver() = default;
    AudioDriver(const AudioDriver&) = delete;
    AudioDriver& operator=(const AudioDriver&) = delete;

    static AudioDriver*& singletonRef() { static AudioDriver* s = nullptr; return s; }
    static AudioDriver* getSingleton() { return singletonRef(); }
    void setSingleton() { singletonRef() = this; }

    // ---- Virtual API (Godot) ----
    virtual const char* getName() const = 0;
    virtual Error init() = 0;
    virtual void start() = 0;
    virtual bool canOutputDeviceSleep() const { return false; }
    virtual bool setOutputDeviceSleep(bool) { return false; }
    virtual int getMixRate() const = 0;
    virtual int getInputMixRate() const { return getMixRate(); }
    virtual SpeakerMode getSpeakerMode() const = 0;
    virtual float getLatency() { return 0.0f; }
    virtual void lock() = 0;
    virtual void unlock() = 0;
    virtual void finish() = 0;

    virtual std::vector<std::string> getOutputDeviceList() { return {"Default"}; }
    virtual std::string getOutputDevice() { return "Default"; }
    virtual void setOutputDevice(const std::string&) {}

    virtual Error inputStart() { return Error::FAILED; }
    virtual Error inputStop() { return Error::FAILED; }
    virtual std::vector<std::string> getInputDeviceList() { return {"Default"}; }
    virtual std::string getInputDevice() { return "Default"; }
    virtual void setInputDevice(const std::string&) {}

    // Sample playback (web driver feature). Drivers without it warn.
    virtual bool supportsSamplePlayback() const { return false; }
    virtual void startSamplePlayback(int /*playbackId*/) {
        warnings_.push_back("Trying to play a sample from a driver that doesn't support sample playback.");
    }

    // ---- Non-virtual helpers ----
    SpeakerMode getSpeakerModeByTotalChannels(int channels) const {
        switch (channels) {
            case 4: return SPEAKER_SURROUND_31;
            case 6: return SPEAKER_SURROUND_51;
            case 8: return SPEAKER_SURROUND_71;
        }
        return SPEAKER_MODE_STEREO;
    }
    static int getTotalChannelsBySpeakerMode(SpeakerMode m) {
        switch (m) {
            case SPEAKER_MODE_STEREO: return 2;
            case SPEAKER_SURROUND_31: return 4;
            case SPEAKER_SURROUND_51: return 6;
            case SPEAKER_SURROUND_71: return 8;
        }
        return 2;
    }

    // Useful for video -> audio sync.
    double getTimeSinceLastMix() {
        lock();
        std::uint64_t last = lastMixTime_;
        unlock();
        return (double)(ticksUsec() - last) / 1000000.0;
    }
    double getTimeToNextMix() {
        lock();
        std::uint64_t last = lastMixTime_;
        std::uint64_t frames = lastMixFrames_;
        unlock();
        double total = (double)(ticksUsec() - last) / 1000000.0;
        double mixBuffer = (double)frames / (double)std::max(1, getMixRate());
        return mixBuffer - total;
    }

    const std::vector<std::int32_t>& getInputBuffer() const { return inputBuffer_; }
    unsigned getInputPosition() const { return inputPosition_; }
    unsigned getInputSize() const { return inputSize_; }

    // Reads up to `frames` stereo frames out of the ring buffer (oldest first)
    // and consumes them. This is what AudioEffectCapture / microphone streams
    // do on top of Godot's raw buffer accessors.
    int readInput(std::int32_t* outLR, int frames) {
        lock();
        int avail = (int)inputSize_ / 2;
        int n = std::min(frames, avail);
        int size = (int)inputBuffer_.size();
        int start = ((int)inputPosition_ - (int)inputSize_ + size) % std::max(1, size);
        for (int i = 0; i < n * 2; i++) outLR[i] = inputBuffer_[(start + i) % size];
        inputSize_ -= (unsigned)(n * 2);
        unlock();
        return n;
    }

    std::uint64_t getProfilingTime() const { return profTime_.load(); }
    void resetProfilingTime() { profTime_.store(0); }
    std::uint64_t getMixCount() const { return mixCount_.load(); }

    void setProcessCallback(ProcessCallback cb) {
        lock();
        process_ = std::move(cb);
        unlock();
    }
    void setFloatMixCallback(FloatMixCallback cb) {
        if (!cb) { setProcessCallback(nullptr); return; }
        auto scratch = std::make_shared<std::vector<float>>();
        setProcessCallback([cb, scratch](int frames, int channels, std::int32_t* out) {
            scratch->assign((std::size_t)frames * channels, 0.0f);
            cb(frames, channels, scratch->data());
            for (std::size_t i = 0; i < scratch->size(); i++)
                out[i] = audio_math::floatToInt32Sample((*scratch)[i]);
        });
    }
    void setTicksFunction(TicksFunc f) { ticks_ = std::move(f); }

    // Project setting "audio/driver/mix_rate". <= 0 falls back to 44100 except
    // on the web, where 0 means "browser default".
    void setConfiguredMixRate(int rate, bool web = false) { configuredMixRate_ = rate; web_ = web; }
    void setConfiguredOutputLatency(int ms) { configuredLatencyMs_ = std::max(1, ms); }
    void setInputEnabled(bool e) { inputEnabled_ = e; }
    bool isInputEnabled() const { return inputEnabled_; }

    const std::vector<std::string>& warnings() const { return warnings_; }
    const std::vector<std::string>& errors() const { return errors_; }

protected:
    std::uint64_t ticksUsec() const {
        if (ticks_) return ticks_();
        return (std::uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    void audioServerProcess(int frames, std::int32_t* buffer, int channels,
                            bool updateMixTime = true) {
        if (updateMixTime) updateMixTime_(frames);
        mixCount_++;
        if (process_) process_(frames, channels, buffer);
        else std::fill(buffer, buffer + (std::size_t)frames * channels, 0);
    }

    void updateMixTime_(int frames) {
        lastMixFrames_ = (std::uint64_t)frames;
        lastMixTime_ = ticksUsec();
    }

    void inputBufferInit(int driverBufferFrames) {
        const int inputBufferChannels = 2;
        inputBuffer_.assign((std::size_t)driverBufferFrames * inputBufferChannels * 4, 0);
        inputPosition_ = 0;
        inputSize_ = 0;
    }

    void inputBufferWrite(std::int32_t sample) {
        if ((std::size_t)inputPosition_ < inputBuffer_.size()) {
            inputBuffer_[inputPosition_++] = sample;
            if ((std::size_t)inputPosition_ >= inputBuffer_.size()) inputPosition_ = 0;
            if ((std::size_t)inputSize_ < inputBuffer_.size()) inputSize_++;
        } else {
            warnings_.push_back("input_buffer_write: Invalid input_position=" +
                                std::to_string(inputPosition_) + " input_buffer.size()=" +
                                std::to_string(inputBuffer_.size()));
        }
    }

    int getConfiguredMixRate() {
        int rate = configuredMixRate_;
        if (web_) return std::max(0, rate);
        if (rate <= 0) {
            warnings_.push_back("Invalid mix rate of " + std::to_string(rate) +
                                ", defaulting mix rate to value " + std::to_string(DEFAULT_MIX_RATE) + ".");
            rate = DEFAULT_MIX_RATE;
        }
        return rate;
    }
    int getConfiguredOutputLatency() const { return configuredLatencyMs_; }

    void startCountingTicks() { profTicks_.store(ticksUsec()); }
    void stopCountingTicks() { profTime_ += ticksUsec() - profTicks_.load(); }

    std::vector<std::int32_t> inputBuffer_;
    unsigned inputPosition_ = 0;
    unsigned inputSize_ = 0;
    std::vector<std::string> warnings_;
    std::vector<std::string> errors_;

private:
    std::uint64_t lastMixTime_ = 0;
    std::uint64_t lastMixFrames_ = 0;
    std::atomic<std::uint64_t> profTicks_{0};
    std::atomic<std::uint64_t> profTime_{0};
    std::atomic<std::uint64_t> mixCount_{0};
    ProcessCallback process_;
    TicksFunc ticks_;
    int configuredMixRate_ = DEFAULT_MIX_RATE;
    int configuredLatencyMs_ = DEFAULT_OUTPUT_LATENCY_MS;
    bool web_ = false;
    bool inputEnabled_ = false;
};

// ----------------------------------------------------------------------------
// AudioDriverDummy
// ----------------------------------------------------------------------------
class AudioDriverDummy : public AudioDriver {
public:
    const char* getName() const override { return "Dummy"; }

    Error init() override {
        active_.store(false);
        exitThread_.store(false);
        if (mixRate_ == -1) mixRate_ = getConfiguredMixRate();
        channels_ = (std::uint32_t)getChannels();
        samplesIn_.assign((std::size_t)bufferFrames_ * channels_, 0);
        if (useThreads_) thread_ = std::thread([this] { threadFunc(); });
        return Error::OK;
    }
    void start() override { active_.store(true); }
    int getMixRate() const override { return mixRate_; }
    SpeakerMode getSpeakerMode() const override { return speakerMode_; }
    void lock() override { mutex_.lock(); }
    void unlock() override { mutex_.unlock(); }

    void finish() override {
        if (useThreads_) {
            exitThread_.store(true);
            if (thread_.joinable()) thread_.join();
        }
        samplesIn_.clear();
    }

    void setUseThreads(bool t) { useThreads_ = t; }
    void setSpeakerMode(SpeakerMode m) { speakerMode_ = m; }
    void setMixRate(int r) { mixRate_ = r; }
    void setBufferFrames(std::uint32_t f) { bufferFrames_ = std::max<std::uint32_t>(1, f); }
    std::uint32_t getBufferFrames() const { return bufferFrames_; }
    int getChannels() const { return getTotalChannelsBySpeakerMode(speakerMode_); }
    bool isActive() const { return active_.load(); }

    // Manual (non-threaded) mixing — used by the movie writer / offline render.
    // Returns false (and records an error) when misused like Godot's ERR_FAIL.
    bool mixAudio(int frames, std::int32_t* buffer) {
        if (!active_.load()) { errors_.push_back("mix_audio: driver not active"); return false; }
        if (useThreads_) { errors_.push_back("mix_audio: driver uses threads"); return false; }
        std::uint32_t todo = (std::uint32_t)frames;
        while (todo) {
            std::uint32_t toMix = std::min(bufferFrames_, todo);
            lock();
            audioServerProcess((int)toMix, samplesIn_.data(), (int)channels_);
            unlock();
            std::uint32_t total = toMix * channels_;
            std::copy(samplesIn_.begin(), samplesIn_.begin() + total, buffer);
            todo -= toMix;
            buffer += total;
        }
        return true;
    }

    ~AudioDriverDummy() override {
        exitThread_.store(true);
        if (thread_.joinable()) thread_.join();
    }

private:
    void threadFunc() {
        std::uint64_t usdelay = (std::uint64_t)((bufferFrames_ / (float)std::max(1, mixRate_)) * 1000000);
        while (!exitThread_.load()) {
            if (active_.load()) {
                lock();
                startCountingTicks();
                audioServerProcess((int)bufferFrames_, samplesIn_.data(), (int)channels_);
                stopCountingTicks();
                unlock();
            }
            std::this_thread::sleep_for(std::chrono::microseconds(usdelay));
        }
    }

    std::recursive_mutex mutex_;
    std::thread thread_;
    std::atomic<bool> active_{false};
    std::atomic<bool> exitThread_{false};
    std::vector<std::int32_t> samplesIn_;
    std::uint32_t bufferFrames_ = 4096;
    int mixRate_ = -1;
    std::uint32_t channels_ = 2;
    SpeakerMode speakerMode_ = SPEAKER_MODE_STEREO;
    bool useThreads_ = true;
};

// ----------------------------------------------------------------------------
// AudioDriverManager
// ----------------------------------------------------------------------------
class AudioDriverManager {
public:
    static constexpr int MAX_DRIVERS = 10;
    static constexpr int DEFAULT_MIX_RATE = AudioDriver::DEFAULT_MIX_RATE;

    AudioDriverManager() { drivers_.push_back(&dummy_); }

    // The dummy driver always stays last.
    bool addDriver(AudioDriver* d) {
        if ((int)drivers_.size() >= MAX_DRIVERS || !d) return false;
        drivers_.insert(drivers_.end() - 1, d);
        return true;
    }
    int getDriverCount() const { return (int)drivers_.size(); }
    AudioDriver* getDriver(int i) const {
        return (i >= 0 && i < (int)drivers_.size()) ? drivers_[i] : nullptr;
    }
    // Name lookup (Godot resolves --audio-driver <name> to an index).
    int findDriver(const std::string& name) const {
        for (int i = 0; i < (int)drivers_.size(); i++)
            if (name == drivers_[i]->getName()) return i;
        return -1;
    }
    AudioDriverDummy& dummy() { return dummy_; }

    // Returns the index of the driver that initialised, or -1.
    int initialize(int requested) {
        int failed = -1;
        current_ = nullptr;
        if (requested >= 0 && requested < (int)drivers_.size()) {
            if (drivers_[requested]->init() == AudioDriver::Error::OK) {
                drivers_[requested]->setSingleton();
                current_ = drivers_[requested];
                return requested;
            }
            failed = requested;
        }
        for (int i = 0; i < (int)drivers_.size(); i++) {
            if (i == failed) continue;
            if (drivers_[i]->init() == AudioDriver::Error::OK) {
                drivers_[i]->setSingleton();
                current_ = drivers_[i];
                if (drivers_.size() > 1 && i == (int)drivers_.size() - 1)
                    warnings_.push_back("All audio drivers failed, falling back to the dummy driver.");
                return i;
            }
        }
        errors_.push_back("AudioDriverManager: no audio driver could be initialized.");
        return -1;
    }

    AudioDriver* current() const { return current_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
    const std::vector<std::string>& errors() const { return errors_; }

private:
    AudioDriverDummy dummy_;
    std::vector<AudioDriver*> drivers_;
    AudioDriver* current_ = nullptr;
    std::vector<std::string> warnings_;
    std::vector<std::string> errors_;
};

// ----------------------------------------------------------------------------
// AudioOutputBackend — the device side of a stream driver (snd_pcm_*, pa_*,
// IAudioClient, AudioUnit). Implementations must not block for long in write().
// ----------------------------------------------------------------------------
class AudioOutputBackend {
public:
    static constexpr int AGAIN = -11;  // -EAGAIN

    struct OpenParams {
        int mixRate = 44100;
        int latencyMs = 15;
        int requestedChannels = 2;
    };

    virtual ~AudioOutputBackend() = default;
    virtual const char* name() const = 0;
    // Devices excluding "Default". Entries may be "name;description".
    virtual std::vector<std::string> listDevices() { return {}; }
    // Opens `device` ("Default" or a stripped list entry). Fills the device
    // format and the period size in frames. Returns 0 on success.
    virtual int open(const std::string& device, const OpenParams& p, AudioDeviceFormat& fmt,
                     int& periodFrames) = 0;
    virtual void close() = 0;
    // Returns frames written (>0), AGAIN, or another negative error.
    virtual int write(const std::uint8_t* data, int frames) = 0;
    // snd_pcm_recover: >= 0 recovered, < 0 fatal.
    virtual int recover(int err) { return err; }
    virtual float latency() const { return 0.0f; }
};

// ----------------------------------------------------------------------------
// AudioDriverStream — ALSA's thread_func generalised over a backend
// ----------------------------------------------------------------------------
class AudioDriverStream : public AudioDriver {
public:
    explicit AudioDriverStream(AudioOutputBackend* backend, const char* name = nullptr)
        : backend_(backend), name_(name ? name : (backend ? backend->name() : "Stream")) {}
    ~AudioDriverStream() override { finish(); }

    const char* getName() const override { return name_.c_str(); }

    Error init() override {
        if (!backend_) return Error::ERR_CANT_OPEN;
        active_.store(false);
        exitThread_.store(false);
        Error err = initOutputDevice();
        if (err != Error::OK) return err;
        initialized_ = true;
        if (useThreads_) thread_ = std::thread([this] { threadFunc(); });
        return Error::OK;
    }
    void start() override { active_.store(true); }
    int getMixRate() const override { return mixRate_; }
    SpeakerMode getSpeakerMode() const override { return speakerMode_; }
    float getLatency() override {
        float l = backend_ ? backend_->latency() : 0.0f;
        if (l > 0.0f) return l;
        return mixRate_ > 0 ? (float)periodFrames_ / (float)mixRate_ : 0.0f;
    }
    void lock() override { mutex_.lock(); }
    void unlock() override { mutex_.unlock(); }

    void finish() override {
        exitThread_.store(true);
        if (thread_.joinable()) thread_.join();
        if (initialized_) finishOutputDevice();
        initialized_ = false;
    }

    std::vector<std::string> getOutputDeviceList() override {
        std::vector<std::string> list{"Default"};
        if (backend_) for (auto& d : backend_->listDevices()) list.push_back(d);
        return list;
    }
    std::string getOutputDevice() override {
        lock();
        std::string n = outputDeviceName_;
        unlock();
        return n;
    }
    // Applied by the mix loop at the end of the next period, like ALSA.
    void setOutputDevice(const std::string& name) override {
        lock();
        newOutputDevice_ = name;
        unlock();
    }

    void setUseThreads(bool t) { useThreads_ = t; }
    bool isActive() const { return active_.load(); }
    bool threadExited() const { return exitThread_.load(); }
    int getChannels() const { return channels_; }
    int getPeriodFrames() const { return periodFrames_; }
    const AudioDeviceFormat& deviceFormat() const { return devFmt_; }
    std::uint64_t getAgainCount() const { return againCount_; }
    std::uint64_t getRecoverCount() const { return recoverCount_; }

    // One iteration of the mix loop; the thread calls this forever. Exposed so
    // drivers can be driven deterministically without a thread.
    void iterate() {
        lock();
        startCountingTicks();

        int samples = periodFrames_ * channels_;
        if (!active_.load()) {
            std::fill(samplesIn_.begin(), samplesIn_.begin() + samples, 0);
        } else {
            audioServerProcess(periodFrames_, samplesIn_.data(), channels_);
        }
        audio_convert::convertFrames(samplesIn_.data(), channels_, periodFrames_, devFmt_,
                                     samplesOut_.data());

        int todo = periodFrames_;
        int total = 0;
        int frameSize = devFmt_.frameSize();
        while (todo && !exitThread_.load()) {
            int wrote = backend_->write(samplesOut_.data() + (std::size_t)total * frameSize, todo);
            if (wrote > 0) {
                total += wrote;
                todo -= wrote;
            } else if (wrote == AudioOutputBackend::AGAIN) {
                againCount_++;
                stopCountingTicks();
                unlock();
                if (useThreads_) std::this_thread::sleep_for(std::chrono::microseconds(1000));
                lock();
                startCountingTicks();
            } else {
                recoverCount_++;
                wrote = backend_->recover(wrote);
                if (wrote < 0) {
                    errors_.push_back(std::string(name_) + ": Failed and can't recover: " + std::to_string(wrote));
                    active_.store(false);
                    exitThread_.store(true);
                }
            }
        }

        // User selected a new output device: finish the current one and init
        // the new device, falling back to "Default".
        if (outputDeviceName_ != newOutputDevice_) {
            outputDeviceName_ = newOutputDevice_;
            finishOutputDevice();
            Error err = initOutputDevice();
            if (err != Error::OK) {
                errors_.push_back(std::string(name_) + ": init_output_device error");
                outputDeviceName_ = "Default";
                newOutputDevice_ = "Default";
                err = initOutputDevice();
                if (err != Error::OK) {
                    active_.store(false);
                    exitThread_.store(true);
                }
            }
        }

        stopCountingTicks();
        unlock();
    }

private:
    Error initOutputDevice() {
        mixRate_ = getConfiguredMixRate();
        // A selected device that disappeared falls back to Default.
        if (outputDeviceName_ != "Default") {
            auto list = getOutputDeviceList();
            if (std::find(list.begin(), list.end(), outputDeviceName_) == list.end()) {
                outputDeviceName_ = "Default";
                newOutputDevice_ = "Default";
            }
        }
        AudioOutputBackend::OpenParams p;
        p.mixRate = mixRate_;
        p.latencyMs = getConfiguredOutputLatency();
        p.requestedChannels = 2;
        AudioDeviceFormat fmt;
        int period = (int)audio_math::bufferFramesForLatency(p.latencyMs, mixRate_);
        std::string dev = outputDeviceName_ == "Default" ? "Default"
                                                         : audio_convert::deviceOpenName(outputDeviceName_);
        if (backend_->open(dev, p, fmt, period) != 0) return Error::ERR_CANT_OPEN;
        if (period <= 0 || fmt.channels <= 0 || fmt.bitsPerSample <= 0 ||
            (fmt.format == AudioSampleFormat::Float && fmt.bitsPerSample != 32)) {
            backend_->close();
            return Error::ERR_CANT_OPEN;
        }
        bool supported = true;
        channels_ = audio_convert::engineChannelsForDevice(fmt.channels, &supported);
        if (!supported) {
            warnings_.push_back(std::string(name_) + ": Unsupported number of output channels: " +
                                std::to_string(fmt.channels));
        }
        speakerMode_ = getSpeakerModeByTotalChannels(channels_);
        devFmt_ = fmt;
        periodFrames_ = period;
        samplesIn_.assign((std::size_t)periodFrames_ * channels_, 0);
        samplesOut_.assign((std::size_t)periodFrames_ * fmt.frameSize(), 0);
        deviceOpen_ = true;
        return Error::OK;
    }

    void finishOutputDevice() {
        if (deviceOpen_) backend_->close();
        deviceOpen_ = false;
    }

    void threadFunc() {
        while (!exitThread_.load()) iterate();
    }

    AudioOutputBackend* backend_;
    std::string name_;
    std::recursive_mutex mutex_;
    std::thread thread_;
    std::atomic<bool> active_{false};
    std::atomic<bool> exitThread_{false};
    bool useThreads_ = true;
    bool initialized_ = false;
    bool deviceOpen_ = false;
    std::string outputDeviceName_ = "Default";
    std::string newOutputDevice_ = "Default";
    int mixRate_ = DEFAULT_MIX_RATE;
    int channels_ = 2;
    int periodFrames_ = 512;
    SpeakerMode speakerMode_ = SPEAKER_MODE_STEREO;
    AudioDeviceFormat devFmt_;
    std::vector<std::int32_t> samplesIn_;
    std::vector<std::uint8_t> samplesOut_;
    std::uint64_t againCount_ = 0;
    std::uint64_t recoverCount_ = 0;
};

// ----------------------------------------------------------------------------
// MemoryAudioBackend — scriptable fake device for tests and headless runs.
// ----------------------------------------------------------------------------
class MemoryAudioBackend : public AudioOutputBackend {
public:
    struct Device {
        std::string listName;  // as shown in the list ("hw0;Speakers")
        AudioDeviceFormat format;
        bool failOpen = false;
    };

    const char* name() const override { return "Memory"; }

    std::vector<std::string> listDevices() override {
        std::vector<std::string> out;
        for (auto& d : devices) out.push_back(d.listName);
        return out;
    }

    int open(const std::string& device, const OpenParams& p, AudioDeviceFormat& fmt,
             int& periodFrames) override {
        openLog.push_back(device);
        if (device == "Default") {
            if (failDefault) return -1;
            fmt = defaultFormat;
        } else {
            const Device* found = nullptr;
            for (auto& d : devices)
                if (audio_convert::deviceOpenName(d.listName) == device) found = &d;
            if (!found || found->failOpen) return -1;
            fmt = found->format;
        }
        if (periodOverride > 0) periodFrames = periodOverride;
        lastParams = p;
        current = device;
        isOpen = true;
        return 0;
    }
    void close() override {
        isOpen = false;
        closeCount++;
    }
    int write(const std::uint8_t* data, int frames) override {
        // Real devices block / pace; the fake can too (threaded tests).
        if (writeDelayUsec > 0) std::this_thread::sleep_for(std::chrono::microseconds(writeDelayUsec));
        if (!script.empty()) {
            int r = script.front();
            script.erase(script.begin());
            if (r <= 0) return r;
            frames = std::min(frames, r);
        }
        int fs = currentFormat().frameSize();
        bytes.insert(bytes.end(), data, data + (std::size_t)frames * fs);
        framesWritten += (std::uint64_t)frames;
        return frames;
    }
    int recover(int err) override {
        recoverCalls++;
        return recoverFails ? err : 0;
    }

    const AudioDeviceFormat& currentFormat() const {
        if (current != "Default")
            for (auto& d : devices)
                if (audio_convert::deviceOpenName(d.listName) == current) return d.format;
        return defaultFormat;
    }

    // Configuration
    AudioDeviceFormat defaultFormat;
    std::vector<Device> devices;
    bool failDefault = false;
    bool recoverFails = false;
    int periodOverride = 0;
    int writeDelayUsec = 0;
    // Per-write results: >0 = partial write of that many frames, AGAIN, or
    // another negative value for an error. Consumed front to back.
    std::vector<int> script;

    // Observations
    std::vector<std::uint8_t> bytes;
    std::uint64_t framesWritten = 0;
    std::vector<std::string> openLog;
    std::string current;
    OpenParams lastParams;
    bool isOpen = false;
    int closeCount = 0;
    int recoverCalls = 0;
};

// ----------------------------------------------------------------------------
// WavFileAudioBackend — streams the device output into a RIFF/WAVE file.
// ----------------------------------------------------------------------------
class WavFileAudioBackend : public AudioOutputBackend {
public:
    explicit WavFileAudioBackend(std::string path, AudioDeviceFormat fmt = {})
        : path_(std::move(path)), fmt_(fmt) {}
    ~WavFileAudioBackend() override { close(); }

    const char* name() const override { return "WavFile"; }

    int open(const std::string&, const OpenParams& p, AudioDeviceFormat& fmt, int&) override {
        close();
        file_ = std::fopen(path_.c_str(), "wb");
        if (!file_) return -1;
        rate_ = p.mixRate;
        fmt = fmt_;
        dataBytes_ = 0;
        writeHeader();
        return 0;
    }
    void close() override {
        if (!file_) return;
        std::fseek(file_, 0, SEEK_SET);
        writeHeader();
        std::fclose(file_);
        file_ = nullptr;
    }
    int write(const std::uint8_t* data, int frames) override {
        if (!file_) return -5;
        std::size_t n = (std::size_t)frames * fmt_.frameSize();
        if (std::fwrite(data, 1, n, file_) != n) return -5;
        dataBytes_ += (std::uint32_t)n;
        return frames;
    }
    std::uint32_t dataBytes() const { return dataBytes_; }

private:
    void put32(std::uint32_t v) {
        std::uint8_t b[4] = {(std::uint8_t)v, (std::uint8_t)(v >> 8), (std::uint8_t)(v >> 16), (std::uint8_t)(v >> 24)};
        std::fwrite(b, 1, 4, file_);
    }
    void put16(std::uint16_t v) {
        std::uint8_t b[2] = {(std::uint8_t)v, (std::uint8_t)(v >> 8)};
        std::fwrite(b, 1, 2, file_);
    }
    void writeHeader() {
        std::fwrite("RIFF", 1, 4, file_);
        put32(36 + dataBytes_);
        std::fwrite("WAVEfmt ", 1, 8, file_);
        put32(16);
        put16(fmt_.format == AudioSampleFormat::Float ? 3 : 1);
        put16((std::uint16_t)fmt_.channels);
        put32((std::uint32_t)rate_);
        put32((std::uint32_t)(rate_ * fmt_.frameSize()));
        put16((std::uint16_t)fmt_.frameSize());
        put16((std::uint16_t)fmt_.bitsPerSample);
        std::fwrite("data", 1, 4, file_);
        put32(dataBytes_);
    }

    std::string path_;
    AudioDeviceFormat fmt_;
    std::FILE* file_ = nullptr;
    int rate_ = 44100;
    std::uint32_t dataBytes_ = 0;
};

}  // namespace fm
