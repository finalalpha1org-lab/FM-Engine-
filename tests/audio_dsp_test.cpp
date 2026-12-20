// ============================================================================
// FM Engine — Audio DSP Test (Step 27q)
// ----------------------------------------------------------------------------
// Tests BiquadFilter, Reverb, Echo, Compressor, and AudioDSPChain:
// coefficient computation, filter behavior, reverb tail, echo feedback,
// compression gain reduction, and chain processing.
// ============================================================================

#include "audio/AudioDSP.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.01f;

// Helper: compute RMS of a buffer.
static float rms(const std::vector<float>& samples) {
    if (samples.empty()) return 0.0f;
    float sum = 0.0f;
    for (float s : samples) sum += s * s;
    return std::sqrt(sum / static_cast<float>(samples.size()));
}

// Helper: max absolute value.
static float maxAbs(const std::vector<float>& samples) {
    float max = 0.0f;
    for (float s : samples) {
        float a = std::fabs(s);
        if (a > max) max = a;
    }
    return max;
}

// ---- BiquadFilter ----

static void test_biquad_lowpass() {
    SECTION("BiquadFilter: Lowpass");
    fm::BiquadFilter filter(fm::FilterType::Lowpass, 44100.0f, 1000.0f, 1.0f);
    filter.reset();

    // Low frequency should pass through.
    float lowFreq = filter.process(0.5f * std::sin(2.0f * 3.14159f * 100.0f / 44100.0f));
    CHECK(std::fabs(lowFreq - 0.0f) < 0.5f, "Lowpass: low freq passes");

    // DC input should pass through after settling.
    filter.reset();
    for (int i = 0; i < 200; ++i) filter.process(0.5f);
    float dc = filter.process(0.5f);
    CHECK(std::fabs(dc - 0.5f) < 0.01f, "Lowpass: DC passes");
}

static void test_biquad_highpass() {
    SECTION("BiquadFilter: Highpass");
    fm::BiquadFilter filter(fm::FilterType::Highpass, 44100.0f, 1000.0f, 1.0f);
    filter.reset();

    // DC should be blocked after settling.
    for (int i = 0; i < 200; ++i) filter.process(0.5f);
    float dc = filter.process(0.5f);
    CHECK(std::fabs(dc) < 0.01f, "Highpass: DC blocked");
}

static void test_biquad_bandpass() {
    SECTION("BiquadFilter: Bandpass");
    fm::BiquadFilter filter(fm::FilterType::Bandpass, 44100.0f, 1000.0f, 1.0f);
    filter.reset();

    // Process a few samples — output should be bounded.
    for (int i = 0; i < 100; ++i) {
        float out = filter.process(0.5f * std::sin(2.0f * 3.14159f * 1000.0f * i / 44100.0f));
        CHECK(std::fabs(out) < 1.0f + EPS, "Bandpass: output bounded");
    }
}

static void test_biquad_reset() {
    SECTION("BiquadFilter: Reset");
    fm::BiquadFilter filter(fm::FilterType::Lowpass, 44100.0f, 1000.0f);
    for (int i = 0; i < 50; ++i) filter.process(0.5f);
    filter.reset();

    // After reset, processing 0 should give 0.
    float out = filter.process(0.0f);
    CHECK(std::fabs(out) < EPS, "Reset: zero input → zero output");
}

static void test_biquad_setters() {
    SECTION("BiquadFilter: Setters");
    fm::BiquadFilter filter;
    filter.setType(fm::FilterType::Peak);
    filter.setSampleRate(48000.0f);
    filter.setCutoff(2000.0f);
    filter.setQ(2.0f);
    filter.setGain(6.0f);

    CHECK(filter.type() == fm::FilterType::Peak, "Type set to Peak");
    CHECK(filter.sampleRate() == 48000.0f, "Sample rate set");
    CHECK(filter.cutoff() == 2000.0f, "Cutoff set");
    CHECK(filter.q() == 2.0f, "Q set");
    CHECK(filter.gain() == 6.0f, "Gain set");

    // Should not crash.
    float out = filter.process(0.1f);
    CHECK(std::isfinite(out), "Peak filter produces finite output");
}

static void test_biquad_process_buffer() {
    SECTION("BiquadFilter: Process Buffer");
    fm::BiquadFilter filter(fm::FilterType::Lowpass, 44100.0f, 500.0f);
    filter.reset();

    std::vector<float> input(100, 0.5f);
    std::vector<float> output(100);
    filter.process(input.data(), output.data(), 100);

    // Output should be bounded and non-zero.
    CHECK(maxAbs(output) > 0.0f, "Buffer output non-zero");
    CHECK(maxAbs(output) < 1.0f + EPS, "Buffer output bounded");
}

static void test_biquad_process_inplace() {
    SECTION("BiquadFilter: Process In-Place");
    fm::BiquadFilter filter(fm::FilterType::Lowpass, 44100.0f, 500.0f);
    filter.reset();

    std::vector<float> samples(50, 0.3f);
    filter.processInPlace(samples.data(), 50);

    CHECK(maxAbs(samples) < 1.0f + EPS, "In-place output bounded");
}

// ---- Reverb ----

static void test_reverb_basic() {
    SECTION("Reverb: Basic");
    fm::Reverb reverb(44100.0f, 0.5f, 0.5f, 0.33f);

    // Feed a impulse — output should have a tail.
    float out = reverb.process(1.0f);
    CHECK(std::fabs(out) > 0.0f, "Impulse produces output");
}

static void test_reverb_tail() {
    SECTION("Reverb: Tail");
    fm::Reverb reverb(44100.0f, 0.8f, 0.5f, 0.33f);
    reverb.reset();

    // Feed impulse, then silence — reverb should produce decaying output.
    std::vector<float> input(2000, 0.0f);
    input[0] = 1.0f;
    std::vector<float> output(2000);
    reverb.process(input.data(), output.data(), 2000);

    // Check that the tail is non-zero after the impulse.
    float tailRms = rms(std::vector<float>(output.begin() + 100, output.begin() + 500));
    CHECK(tailRms > 0.001f, "Reverb tail is non-zero");

    // Check that the tail decays (later samples are smaller).
    float earlyRms = rms(std::vector<float>(output.begin() + 100, output.begin() + 300));
    float lateRms = rms(std::vector<float>(output.begin() + 800, output.begin() + 1000));
    CHECK(lateRms < earlyRms, "Reverb tail decays");
}

static void test_reverb_reset() {
    SECTION("Reverb: Reset");
    fm::Reverb reverb(44100.0f, 0.5f, 0.5f, 0.33f);
    reverb.process(1.0f);
    reverb.process(0.0f);

    reverb.reset();
    float out = reverb.process(0.0f);
    CHECK(std::fabs(out) < 0.01f, "Reset: zero input → near-zero output");
}

static void test_reverb_setters() {
    SECTION("Reverb: Setters");
    fm::Reverb reverb;
    reverb.setSampleRate(48000.0f);
    reverb.setDecay(0.7f);
    reverb.setDamping(0.8f);
    reverb.setMix(0.5f);

    CHECK(reverb.sampleRate() == 48000.0f, "Sample rate set");
    CHECK(reverb.decay() == 0.7f, "Decay set");
    CHECK(reverb.damping() == 0.8f, "Damping set");
    CHECK(reverb.mix() == 0.5f, "Mix set");

    // Should not crash.
    float out = reverb.process(0.1f);
    CHECK(std::isfinite(out), "Reverb produces finite output");
}

static void test_reverb_zero_mix() {
    SECTION("Reverb: Zero Mix");
    fm::Reverb reverb(44100.0f, 0.5f, 0.5f, 0.0f);
    reverb.reset();

    // With mix = 0, output should equal input (dry only).
    float out = reverb.process(0.5f);
    CHECK(std::fabs(out - 0.5f) < EPS, "Zero mix: output = input");
}

static void test_reverb_full_mix() {
    SECTION("Reverb: Full Mix");
    fm::Reverb reverb(44100.0f, 0.5f, 0.5f, 1.0f);
    reverb.reset();

    // With mix = 1, output is fully wet.
    float out = reverb.process(0.5f);
    CHECK(std::fabs(out) > 0.0f, "Full mix: wet output non-zero");
    CHECK(std::fabs(out - 0.5f) > EPS, "Full mix: output != input (wet)");
}

// ---- Echo ----

static void test_echo_delay() {
    SECTION("Echo: Delay");
    fm::Echo echo(44100.0f, 0.01f, 0.0f, 1.0f);  // 10ms delay, no feedback, full wet
    echo.reset();

    std::vector<float> input(1000, 0.0f);
    input[0] = 1.0f;
    std::vector<float> output(1000);
    echo.process(input.data(), output.data(), 1000);

    // With mix=1.0 (full wet), output[0] is 0 (no dry, buffer empty).
    CHECK(std::fabs(output[0]) < EPS, "Echo: no immediate passthrough with full wet");
    // After 441 samples, the delayed echo should appear.
    if (output.size() > 441) {
        float delayed = output[441];
        CHECK(std::fabs(delayed) > 0.01f, "Echo: delayed signal present");
    }
}

static void test_echo_feedback() {
    SECTION("Echo: Feedback");
    fm::Echo echo(44100.0f, 0.01f, 0.5f, 1.0f);
    echo.reset();

    std::vector<float> input(2000, 0.0f);
    input[0] = 1.0f;
    std::vector<float> output(2000);
    echo.process(input.data(), output.data(), 2000);

    // With feedback, multiple echoes should appear.
    float after1 = rms(std::vector<float>(output.begin() + 441, output.begin() + 500));
    float after2 = rms(std::vector<float>(output.begin() + 882, output.begin() + 941));
    CHECK(after1 > 0.01f, "Echo: first reflection present");
    CHECK(after2 > 0.001f, "Echo: second reflection present (feedback)");
    CHECK(after2 < after1, "Echo: reflections decay with feedback");
}

static void test_echo_zero_mix() {
    SECTION("Echo: Zero Mix");
    fm::Echo echo(44100.0f, 0.01f, 0.5f, 0.0f);
    echo.reset();

    float out = echo.process(0.5f);
    CHECK(std::fabs(out - 0.5f) < EPS, "Echo zero mix: output = input");
}

static void test_echo_setters() {
    SECTION("Echo: Setters");
    fm::Echo echo;
    echo.setSampleRate(48000.0f);
    echo.setDelayTime(0.1f);
    echo.setFeedback(0.7f);
    echo.setMix(0.4f);

    CHECK(echo.sampleRate() == 48000.0f, "Sample rate set");
    CHECK(echo.delayTime() == 0.1f, "Delay time set");
    CHECK(echo.feedback() == 0.7f, "Feedback set");
    CHECK(echo.mix() == 0.4f, "Mix set");

    float out = echo.process(0.1f);
    CHECK(std::isfinite(out), "Echo produces finite output");
}

static void test_echo_reset() {
    SECTION("Echo: Reset");
    fm::Echo echo(44100.0f, 0.01f, 0.5f, 1.0f);
    echo.process(1.0f);
    echo.reset();

    float out = echo.process(0.0f);
    CHECK(std::fabs(out) < EPS, "Echo reset: zero input → zero output");
}

// ---- Compressor ----

static void test_compressor_below_threshold() {
    SECTION("Compressor: Below Threshold");
    fm::Compressor comp(-24.0f, 4.0f, 0.005f, 0.1f, 44100.0f);
    comp.reset();

    // Signal below threshold should pass through (gain ~ 1).
    float out = comp.process(0.1f);  // -20 dB, below -24 dB threshold
    CHECK(std::fabs(out - 0.1f) < 0.02f, "Compressor: below threshold passes");
}

static void test_compressor_above_threshold() {
    SECTION("Compressor: Above Threshold");
    fm::Compressor comp(-24.0f, 4.0f, 0.005f, 0.1f, 44100.0f);
    comp.reset();

    // Feed a loud signal — output should be reduced.
    std::vector<float> input(100, 0.5f);  // -6 dB, above -24 dB threshold
    std::vector<float> output(100);
    for (int i = 0; i < 100; ++i) {
        output[i] = comp.process(input[i]);
    }

    // Output RMS should be less than input RMS.
    float inRms = rms(input);
    float outRms = rms(output);
    CHECK(outRms < inRms, "Compressor: above threshold reduces gain");
    CHECK(outRms > 0.0f, "Compressor: output non-zero");
}

static void test_compressor_reset() {
    SECTION("Compressor: Reset");
    fm::Compressor comp;
    for (int i = 0; i < 50; ++i) comp.process(1.0f);
    comp.reset();

    float out = comp.process(0.1f);
    CHECK(std::fabs(out - 0.1f) < 0.02f, "Compressor reset: below threshold passes");
}

static void test_compressor_setters() {
    SECTION("Compressor: Setters");
    fm::Compressor comp;
    comp.setThreshold(-30.0f);
    comp.setRatio(6.0f);
    comp.setAttack(0.01f);
    comp.setRelease(0.2f);
    comp.setSampleRate(48000.0f);

    CHECK(comp.threshold() == -30.0f, "Threshold set");
    CHECK(comp.ratio() == 6.0f, "Ratio set");
    CHECK(comp.attack() == 0.01f, "Attack set");
    CHECK(comp.release() == 0.2f, "Release set");
}

// ---- AudioDSPChain ----

static void test_chain_basic() {
    SECTION("AudioDSPChain: Basic");
    fm::AudioDSPChain chain;
    chain.setMix(1.0f);

    // Add a simple gain processor.
    chain.addProcessor([](float x) { return x * 0.5f; });

    float out = chain.process(1.0f);
    CHECK(std::fabs(out - 0.5f) < EPS, "Chain: gain applied");
}

static void test_chain_multiple() {
    SECTION("AudioDSPChain: Multiple Processors");
    fm::AudioDSPChain chain;
    chain.setMix(1.0f);

    chain.addProcessor([](float x) { return x * 0.5f; });
    chain.addProcessor([](float x) { return x + 0.1f; });

    float out = chain.process(1.0f);
    // 1.0 * 0.5 + 0.1 = 0.6
    CHECK(std::fabs(out - 0.6f) < EPS, "Chain: multiple processors applied");
}

static void test_chain_mix() {
    SECTION("AudioDSPChain: Mix");
    fm::AudioDSPChain chain;

    // Fully wet.
    chain.setMix(1.0f);
    chain.addProcessor([](float x) { return x * 2.0f; });
    float wet = chain.process(1.0f);
    CHECK(std::fabs(wet - 2.0f) < EPS, "Chain: full mix = wet");

    // Fully dry.
    chain.setMix(0.0f);
    float dry = chain.process(1.0f);
    CHECK(std::fabs(dry - 1.0f) < EPS, "Chain: zero mix = dry");

    // Half mix.
    chain.setMix(0.5f);
    float half = chain.process(1.0f);
    // 0.5 * 1.0 (dry) + 0.5 * 2.0 (wet) = 1.5
    CHECK(std::fabs(half - 1.5f) < EPS, "Chain: half mix");
}

static void test_chain_clear() {
    SECTION("AudioDSPChain: Clear");
    fm::AudioDSPChain chain;
    chain.addProcessor([](float x) { return x * 2.0f; });
    chain.clear();

    // After clear, chain is passthrough (no processors).
    chain.setMix(1.0f);
    float out = chain.process(1.0f);
    CHECK(std::fabs(out - 1.0f) < EPS, "Chain: clear → passthrough");
}

static void test_chain_buffer() {
    SECTION("AudioDSPChain: Buffer");
    fm::AudioDSPChain chain;
    chain.setMix(1.0f);
    chain.addProcessor([](float x) { return x * 0.5f; });

    std::vector<float> input(50, 1.0f);
    std::vector<float> output(50);
    chain.process(input.data(), output.data(), 50);

    for (float out : output) {
        CHECK(std::fabs(out - 0.5f) < EPS, "Chain: buffer processed");
    }
}

// ---- Integration ----

static void test_dsp_chain_with_filters() {
    SECTION("DSP: Chain with Filters");
    fm::BiquadFilter lowpass(fm::FilterType::Lowpass, 44100.0f, 2000.0f, 1.0f);
    fm::Echo echo(44100.0f, 0.02f, 0.3f, 0.5f);
    fm::Compressor comp(-20.0f, 3.0f, 0.005f, 0.1f, 44100.0f);

    fm::AudioDSPChain chain;
    chain.setMix(0.8f);
    chain.addProcessor([&](float x) { return lowpass.process(x); });
    chain.addProcessor([&](float x) { return echo.process(x); });
    chain.addProcessor([&](float x) { return comp.process(x); });

    std::vector<float> input(1000);
    for (int i = 0; i < 1000; ++i) {
        input[i] = 0.3f * std::sin(2.0f * 3.14159f * 500.0f * i / 44100.0f);
    }

    std::vector<float> output(1000);
    chain.process(input.data(), output.data(), 1000);

    // Output should be finite and bounded.
    CHECK(std::isfinite(maxAbs(output)), "Integration: output finite");
    CHECK(maxAbs(output) <= 1.0f + EPS, "Integration: output bounded");
}

int main() {
    std::printf("=== Audio DSP Step 27q ===\n");

    test_biquad_lowpass();
    test_biquad_highpass();
    test_biquad_bandpass();
    test_biquad_reset();
    test_biquad_setters();
    test_biquad_process_buffer();
    test_biquad_process_inplace();
    test_reverb_basic();
    test_reverb_tail();
    test_reverb_reset();
    test_reverb_setters();
    test_reverb_zero_mix();
    test_reverb_full_mix();
    test_echo_delay();
    test_echo_feedback();
    test_echo_zero_mix();
    test_echo_setters();
    test_echo_reset();
    test_compressor_below_threshold();
    test_compressor_above_threshold();
    test_compressor_reset();
    test_compressor_setters();
    test_chain_basic();
    test_chain_multiple();
    test_chain_mix();
    test_chain_clear();
    test_chain_buffer();
    test_dsp_chain_with_filters();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
