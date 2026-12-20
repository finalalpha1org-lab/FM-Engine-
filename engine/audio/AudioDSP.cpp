// ============================================================================
// FM Engine — Audio: DSP Effects Implementation (Step 27q)
// ============================================================================

#include "audio/AudioDSP.h"

namespace fm {

// ============================================================================
// BiquadFilter::computeCoefficients
// ============================================================================

void BiquadFilter::computeCoefficients() {
    const float pi = 3.14159265358979323846f;
    const float omega = 2.0f * pi * cutoff_ / sampleRate_;
    const float cosOmega = std::cos(omega);
    const float sinOmega = std::sin(omega);
    const float alpha = std::sin(omega) / (2.0f * q_);

    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f;
    float a0 = 1.0f, a1 = 0.0f, a2 = 0.0f;

    switch (type_) {
    case FilterType::Lowpass:
        b0 = (1.0f - cosOmega) / 2.0f;
        b1 = 1.0f - cosOmega;
        b2 = (1.0f - cosOmega) / 2.0f;
        a0 = 1.0f + alpha;
        a1 = -2.0f * cosOmega;
        a2 = 1.0f - alpha;
        break;

    case FilterType::Highpass:
        b0 = (1.0f + cosOmega) / 2.0f;
        b1 = -(1.0f + cosOmega);
        b2 = (1.0f + cosOmega) / 2.0f;
        a0 = 1.0f + alpha;
        a1 = -2.0f * cosOmega;
        a2 = 1.0f - alpha;
        break;

    case FilterType::Bandpass:
        b0 = alpha;
        b1 = 0.0f;
        b2 = -alpha;
        a0 = 1.0f + alpha;
        a1 = -2.0f * cosOmega;
        a2 = 1.0f - alpha;
        break;

    case FilterType::Peak:
        b0 = 1.0f + alpha * gain_;
        b1 = -2.0f * cosOmega;
        b2 = 1.0f - alpha * gain_;
        a0 = 1.0f + alpha / gain_;
        a1 = -2.0f * cosOmega;
        a2 = 1.0f - alpha / gain_;
        break;

    case FilterType::Notch:
        b0 = 1.0f;
        b1 = -2.0f * cosOmega;
        b2 = 1.0f;
        a0 = 1.0f + alpha;
        a1 = -2.0f * cosOmega;
        a2 = 1.0f - alpha;
        break;

    case FilterType::Lowshelf:
        {
            const float A = std::pow(10.0f, gain_ / 40.0f);
            const float sqrtA = std::sqrt(A);
            const float cosOmega2 = std::cos(omega);
            const float twoSinOmega = 2.0f * std::sin(omega);
            b0 =    A * ((A + 1.0f) - (A - 1.0f) * cosOmega2 + 2.0f * sqrtA * alpha);
            b1 =  2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosOmega2);
            b2 =    A * ((A + 1.0f) - (A - 1.0f) * cosOmega2 - 2.0f * sqrtA * alpha);
            a0 =          (A + 1.0f) + (A - 1.0f) * cosOmega2 + 2.0f * sqrtA * alpha;
            a1 =   -2.0f * ((A - 1.0f) + (A + 1.0f) * cosOmega2);
            a2 =          (A + 1.0f) + (A - 1.0f) * cosOmega2 - 2.0f * sqrtA * alpha;
        }
        break;

    case FilterType::Highshelf:
        {
            const float A = std::pow(10.0f, gain_ / 40.0f);
            const float sqrtA = std::sqrt(A);
            const float cosOmega2 = std::cos(omega);
            const float twoSinOmega = 2.0f * std::sin(omega);
            b0 =    A * ((A + 1.0f) + (A - 1.0f) * cosOmega2 + 2.0f * sqrtA * alpha);
            b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosOmega2);
            b2 =    A * ((A + 1.0f) + (A - 1.0f) * cosOmega2 - 2.0f * sqrtA * alpha);
            a0 =          (A + 1.0f) - (A - 1.0f) * cosOmega2 + 2.0f * sqrtA * alpha;
            a1 =   2.0f * ((A - 1.0f) - (A + 1.0f) * cosOmega2);
            a2 =          (A + 1.0f) - (A - 1.0f) * cosOmega2 - 2.0f * sqrtA * alpha;
        }
        break;
    }

    // Normalize by a0.
    b0_ = b0 / a0;
    b1_ = b1 / a0;
    b2_ = b2 / a0;
    a1_ = a1 / a0;
    a2_ = a2 / a0;
}

// ============================================================================
// Reverb
// ============================================================================

void Reverb::updateDelays() {
    // Comb delay lengths: fractions of a second scaled by decay.
    // These are the classic Schroeder comb lengths.
    const float baseCombs[] = { 29.7f, 37.1f, 41.1f, 43.7f };
    const float baseAllpass[] = { 5.0f, 1.7f };

    float scale = sampleRate_ * decay_;

    combDelays_.resize(numCombs);
    allpassDelays_.resize(numAllpass);

    for (int i = 0; i < numCombs; ++i) {
        combDelays_[i] = baseCombs[i] * scale / 44100.0f;
        if (combDelays_[i] < 1.0f) combDelays_[i] = 1.0f;
    }
    for (int i = 0; i < numAllpass; ++i) {
        allpassDelays_[i] = baseAllpass[i] * scale / 44100.0f;
        if (allpassDelays_[i] < 1.0f) allpassDelays_[i] = 1.0f;
    }

    // Resize buffers: each comb gets its own delay-length buffer.
    combBufferSizes_.resize(numCombs);
    combBuffers_.clear();
    for (int i = 0; i < numCombs; ++i) {
        combBufferSizes_[i] = static_cast<std::size_t>(combDelays_[i]);
        combBuffers_.insert(combBuffers_.end(),
                            combBufferSizes_[i], 0.0f);
    }

    allpassBufferSizes_.resize(numAllpass);
    allpassBuffers_.clear();
    for (int i = 0; i < numAllpass; ++i) {
        allpassBufferSizes_[i] = static_cast<std::size_t>(allpassDelays_[i]);
        allpassBuffers_.insert(allpassBuffers_.end(),
                               allpassBufferSizes_[i], 0.0f);
    }

    combFeedback_.assign(numCombs, 0.0f);

    // Initialize feedback.
    for (int i = 0; i < numCombs; ++i) {
        combFeedback_[i] = std::pow(decay_, 1.0f / (numCombs + 1.0f));
    }
}

void Reverb::reset() {
    for (auto& b : combBuffers_) b = 0.0f;
    for (auto& b : allpassBuffers_) b = 0.0f;
}

float Reverb::process(float input) {
    // --- 4 parallel comb filters ---
    // Each comb filter: output = buffer[pos] + input * feedback
    // The buffer holds the previous output shifted by the delay.
    float combOut = 0.0f;

    std::size_t combOffset = 0;
    for (int i = 0; i < numCombs; ++i) {
        std::size_t delayLen = combBufferSizes_[i];
        std::size_t baseIdx = combOffset;
        combOffset += delayLen;
        std::size_t pos = writeIdx_ % delayLen;

        // Read delayed sample.
        float delayed = combBuffers_[baseIdx + pos];
        // Damping: high-frequency content decays faster.
        float damped = delayed * (1.0f - damping_) * combFeedback_[i];
        // Comb output.
        float out = input + damped;
        // Store for next read.
        combBuffers_[baseIdx + pos] = out * combFeedback_[i];

        combOut += out;
    }
    combOut /= numCombs;

    // --- 2 series allpass filters ---
    float allpassOut = combOut;
    std::size_t allpassOffset = 0;
    for (int i = 0; i < numAllpass; ++i) {
        std::size_t delayLen = allpassBufferSizes_[i];
        std::size_t baseIdx = allpassOffset;
        allpassOffset += delayLen;
        std::size_t pos = writeIdx_ % delayLen;

        float delayed = allpassBuffers_[baseIdx + pos];
        float out = -0.5f * allpassOut + 0.5f * delayed;
        allpassBuffers_[baseIdx + pos] = allpassOut;
        allpassOut = delayed + out;
    }

    ++writeIdx_;

    // Output = dry + wet * mix.
    return input * (1.0f - mix_) + allpassOut * mix_;
}

// ============================================================================
// Echo
// ============================================================================

void Echo::updateDelayLength() {
    float samples = delayTime_ * sampleRate_;
    delayLength_ = static_cast<std::size_t>(samples);
    if (delayLength_ < 1) delayLength_ = 1;
    if (delayLength_ > maxDelayLength_) {
        maxDelayLength_ = delayLength_ + 1;
        buffer_.resize(maxDelayLength_, 0.0f);
    }
}

float Echo::process(float input) {
    // Read delayed sample.
    float delayed = buffer_[readPos_];

    // Write new sample.
    buffer_[writePos_] = input + feedbackSample_;

    // Advance pointers.
    ++writePos_;
    if (writePos_ >= delayLength_) writePos_ = 0;
    ++readPos_;
    if (readPos_ >= delayLength_) readPos_ = 0;

    // Feedback.
    feedbackSample_ = delayed * feedback_;

    // Mix.
    return input * (1.0f - mix_) + delayed * mix_;
}

// ============================================================================
// Compressor
// ============================================================================

float Compressor::process(float input) {
    // Detect envelope (absolute value).
    float envelope = std::fabs(input);

    // Convert threshold from dB to linear.
    float thresholdLinear = std::pow(10.0f, threshold_ / 20.0f);

    // Compute gain reduction target.
    float gainReduction = 1.0f;
    if (envelope > thresholdLinear) {
        // Over threshold: compress.
        float overDB = 20.0f * std::log10(envelope / thresholdLinear + 1e-10f);
        gainReduction = std::pow(10.0f, -overDB * (1.0f - 1.0f / ratio_) / 20.0f);
    }

    // Smooth gain with attack/release.
    float targetGain = gainReduction;
    if (gain_ > targetGain) {
        // Reduce gain (attack).
        gain_ = attackCoeff_ * gain_ + (1.0f - attackCoeff_) * targetGain;
    } else {
        // Increase gain (release).
        gain_ = releaseCoeff_ * gain_ + (1.0f - releaseCoeff_) * targetGain;
    }

    return input * gain_;
}

} // namespace fm
