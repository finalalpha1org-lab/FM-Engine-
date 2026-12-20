// ============================================================================
// FM Engine — Audio: DSP Effects System (Step 27q)
// ----------------------------------------------------------------------------
// Real-time audio DSP effects that process PCM sample buffers:
//   - LowpassFilter     — one-pole low-pass filter
//   - HighpassFilter    — one-pole high-pass filter
//   - BiquadFilter      — general biquad (low/high/band/peak/notch)
//   - Reverb            — Schroeder reverberator (comb + allpass)
//   - Echo              — delay line with feedback
//   - Compressor        — peak compressor with envelope
//   - AudioDSPChain     — chain of effects with wet/dry mix
//
// All effects operate on float samples in [-1, 1]. They are
// deterministic, stateful, and testable headless — no audio
// hardware required.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace fm {

// ============================================================================
// BiquadFilter — general biquad filter
// ============================================================================

enum class FilterType {
    Lowpass,
    Highpass,
    Bandpass,
    Peak,
    Notch,
    Lowshelf,
    Highshelf,
};

// A biquad filter (2nd-order IIR). Supports common filter types
// via coefficient computation from cutoff frequency, Q, and gain.
class BiquadFilter {
public:
    BiquadFilter() = default;
    explicit BiquadFilter(FilterType type, float sampleRate,
                          float cutoff, float q = 1.0f, float gain = 0.0f) {
        setType(type);
        setSampleRate(sampleRate);
        setCutoff(cutoff);
        setQ(q);
        setGain(gain);
    }

    void setType(FilterType t) { type_ = t; computeCoefficients(); }
    FilterType type() const { return type_; }

    void setSampleRate(float sr) { sampleRate_ = sr; computeCoefficients(); }
    float sampleRate() const { return sampleRate_; }

    void setCutoff(float fc) { cutoff_ = fc; computeCoefficients(); }
    float cutoff() const { return cutoff_; }

    void setQ(float q) { q_ = q; computeCoefficients(); }
    float q() const { return q_; }

    void setGain(float g) { gain_ = g; computeCoefficients(); }
    float gain() const { return gain_; }

    void reset() {
        x1_ = x2_ = 0.0f;
        y1_ = y2_ = 0.0f;
    }

    // Processes one sample.
    float process(float input) {
        float x0 = input;
        float y0 = b0_ * x0 + b1_ * x1_ + b2_ * x2_
                   - a1_ * y1_ - a2_ * y2_;
        x2_ = x1_;
        x1_ = x0;
        y2_ = y1_;
        y1_ = y0;
        return y0;
    }

    // Processes a buffer of samples in-place.
    void process(const float* input, float* output, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            output[i] = process(input[i]);
        }
    }

    // Processes a buffer in-place (input == output).
    void processInPlace(float* samples, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            samples[i] = process(samples[i]);
        }
    }

private:
    FilterType type_ = FilterType::Lowpass;
    float sampleRate_ = 44100.0f;
    float cutoff_ = 1000.0f;
    float q_ = 1.0f;
    float gain_ = 0.0f;

    float b0_ = 1.0f, b1_ = 0.0f, b2_ = 0.0f;
    float a1_ = 0.0f, a2_ = 0.0f;

    float x1_ = 0.0f, x2_ = 0.0f;
    float y1_ = 0.0f, y2_ = 0.0f;

    void computeCoefficients();
};

// ============================================================================
// Reverb — Schroeder reverberator
// ============================================================================

// A Schroeder reverberator: 4 parallel comb filters feeding into
// 2 series allpass filters. Produces a smooth, reverberant sound.
class Reverb {
public:
    Reverb() = default;

    explicit Reverb(float sampleRate, float decay = 0.5f,
                    float damping = 0.5f, float mix = 0.33f) {
        setSampleRate(sampleRate);
        setDecay(decay);
        setDamping(damping);
        setMix(mix);
    }

    void setSampleRate(float sr) {
        sampleRate_ = sr;
        updateDelays();
    }
    float sampleRate() const { return sampleRate_; }

    void setDecay(float decay) {
        decay_ = decay;
        updateDelays();
    }
    float decay() const { return decay_; }

    void setDamping(float damping) {
        damping_ = damping;
    }
    float damping() const { return damping_; }

    void setMix(float mix) { mix_ = mix; }
    float mix() const { return mix_; }

    void reset();

    // Processes one sample: returns wet + dry mix.
    float process(float input);

    // Processes a buffer: input in, output out, count samples.
    void process(const float* input, float* output, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            output[i] = process(input[i]);
        }
    }

private:
    static constexpr int numCombs = 4;
    static constexpr int numAllpass = 2;

    float sampleRate_ = 44100.0f;
    float decay_ = 0.5f;
    float damping_ = 0.5f;
    float mix_ = 0.33f;

    std::vector<float> combDelays_;
    std::vector<float> allpassDelays_;
    std::vector<float> combBuffers_;
    std::vector<std::size_t> combBufferSizes_;
    std::vector<float> allpassBuffers_;
    std::vector<std::size_t> allpassBufferSizes_;
    std::vector<float> combFeedback_;
    std::size_t writeIdx_ = 0;

    void updateDelays();
};

// ============================================================================
// Echo — delay line with feedback
// ============================================================================

// A delay line with adjustable delay time, feedback, and wet/dry
// mix. Produces classic echo and slapback effects.
class Echo {
public:
    Echo() = default;

    explicit Echo(float sampleRate, float delayTime = 0.25f,
                  float feedback = 0.5f, float mix = 0.33f) {
        setSampleRate(sampleRate);
        setDelayTime(delayTime);
        setFeedback(feedback);
        setMix(mix);
    }

    void setSampleRate(float sr) {
        sampleRate_ = sr;
        updateDelayLength();
    }
    float sampleRate() const { return sampleRate_; }

    void setDelayTime(float time) {
        delayTime_ = time;
        updateDelayLength();
    }
    float delayTime() const { return delayTime_; }

    void setFeedback(float fb) { feedback_ = fb; }
    float feedback() const { return feedback_; }

    void setMix(float mix) { mix_ = mix; }
    float mix() const { return mix_; }

    void reset() {
        buffer_.assign(maxDelayLength_, 0.0f);
        writePos_ = 0;
        readPos_ = 0;
        feedbackSample_ = 0.0f;
    }

    // Processes one sample.
    float process(float input);

    // Processes a buffer.
    void process(const float* input, float* output, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            output[i] = process(input[i]);
        }
    }

private:
    float sampleRate_ = 44100.0f;
    float delayTime_ = 0.25f;
    float feedback_ = 0.5f;
    float mix_ = 0.33f;

    std::size_t delayLength_ = 0;
    std::size_t maxDelayLength_ = 1;
    std::vector<float> buffer_;
    std::size_t writePos_ = 0;
    std::size_t readPos_ = 0;
    float feedbackSample_ = 0.0f;

    void updateDelayLength();
};

// ============================================================================
// Compressor — peak compressor with envelope
// ============================================================================

// A peak compressor that reduces the gain of signals above a
// threshold. Uses a simple attack/release envelope to avoid
// distortion.
class Compressor {
public:
    Compressor() : Compressor(-24.0f, 4.0f, 0.005f, 0.1f, 44100.0f) {}

    explicit Compressor(float threshold, float ratio,
                        float attack, float release,
                        float sampleRate) {
        setThreshold(threshold);
        setRatio(ratio);
        setAttack(attack);
        setRelease(release);
        setSampleRate(sampleRate);
    }

    void setThreshold(float t) { threshold_ = t; }
    float threshold() const { return threshold_; }

    void setRatio(float r) { ratio_ = r; }
    float ratio() const { return ratio_; }

    void setAttack(float a) { attack_ = a; }
    float attack() const { return attack_; }

    void setRelease(float r) { release_ = r; }
    float release() const { return release_; }

    void setSampleRate(float sr) {
        sampleRate_ = sr;
        attackCoeff_ = computeCoeff(attack_);
        releaseCoeff_ = computeCoeff(release_);
    }

    void reset() { gain_ = 1.0f; }

    // Processes one sample. Returns the compressed output.
    float process(float input);

    // Processes a buffer in-place.
    void processInPlace(float* samples, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            samples[i] = process(samples[i]);
        }
    }

private:
    float threshold_ = -24.0f;  // in dB
    float ratio_ = 4.0f;
    float attack_ = 0.005f;
    float release_ = 0.1f;
    float sampleRate_ = 44100.0f;
    float attackCoeff_ = 0.0f;
    float releaseCoeff_ = 0.0f;
    float gain_ = 1.0f;

    float computeCoeff(float time) const {
        if (time <= 0.0f) return 0.0f;
        return static_cast<float>(std::exp(-1.0 / (sampleRate_ * time)));
    }
};

// ============================================================================
// AudioDSPChain — chain of effects with wet/dry mix
// ============================================================================

// A chain of audio effects. Processes input through each effect in
// sequence, with an overall wet/dry mix control.
class AudioDSPChain {
public:
    // Adds an audio processor (std::function<float(float)>) to the chain.
    void addProcessor(std::function<float(float)> proc) {
        processors_.push_back(std::move(proc));
    }

    void clear() {
        processors_.clear();
    }

    void setMix(float mix) { mix_ = mix; }
    float mix() const { return mix_; }

    // Effects must be reset manually before processing.
    void reset() {}

    // Processes one sample through all effects.
    float process(float input) {
        float dry = input;
        float wet = input;
        for (auto& proc : processors_) {
            wet = proc(wet);
        }
        return dry * (1.0f - mix_) + wet * mix_;
    }

    // Processes a buffer.
    void process(const float* input, float* output, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            output[i] = process(input[i]);
        }
    }

private:
    std::vector<std::function<float(float)>> processors_;
    float mix_ = 1.0f;  // 1.0 = fully wet (all effects), 0.0 = dry
};

} // namespace fm
