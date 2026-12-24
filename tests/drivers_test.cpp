// ============================================================================
// FM Engine — Godot drivers/ phase test suite
// ----------------------------------------------------------------------------
// Covers the ports in this batch:
//   * engine/audio/AudioDriver.h   (servers/audio/audio_driver*, drivers/alsa,
//                                   drivers/pulseaudio, drivers/wasapi ideology)
//   * engine/platform/MIDIDriver.h (core/os/midi_driver, drivers/alsamidi)
//   * engine/asset/PNGDriver.h     (drivers/png) + the inflate fixes in
//                                   engine/asset/ImageLoader.h
// ============================================================================
#include "asset/ImageLoader.h"
#include "asset/PNGDriver.h"
#include "audio/AudioDriver.h"
#include "platform/MIDIDriver.h"

#include "drivers_png_fixtures.inc"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name)                                         \
    do {                                                          \
        if (cond) {                                               \
            ++g_pass;                                             \
        } else {                                                  \
            ++g_fail;                                             \
            std::printf("  FAIL: %s  (%s:%d)\n", name, __FILE__, __LINE__); \
        }                                                         \
    } while (0)
#define SECTION(n) std::printf("-- %s\n", n)

using namespace fm;

// ---------------------------------------------------------------------------
// Audio helpers
// ---------------------------------------------------------------------------
struct FakeClock {
    std::uint64_t now = 1000000;
    AudioDriver::TicksFunc fn() { return [this] { return now; }; }
};

// Exposes the protected input ring buffer API (what capture drivers call).
struct InputTestDriver : AudioDriverDummy {
    void init_(int frames) { inputBufferInit(frames); }
    void write_(std::int32_t s) { inputBufferWrite(s); }
    int configured() { return getConfiguredMixRate(); }
};

struct FakeDriver : AudioDriver {
    const char* n;
    bool ok;
    int inits = 0;
    FakeDriver(const char* name, bool succeed) : n(name), ok(succeed) {}
    const char* getName() const override { return n; }
    Error init() override { inits++; return ok ? Error::OK : Error::ERR_CANT_OPEN; }
    void start() override {}
    int getMixRate() const override { return 48000; }
    SpeakerMode getSpeakerMode() const override { return SPEAKER_MODE_STEREO; }
    void lock() override {}
    void unlock() override {}
    void finish() override {}
};

static std::int16_t rd16(const std::vector<std::uint8_t>& b, std::size_t sampleIndex) {
    std::int16_t v;
    std::memcpy(&v, b.data() + sampleIndex * 2, 2);
    return v;
}

static void testAudioMath() {
    SECTION("Audio: math + conversion helpers");
    using namespace audio_math;
    CHECK(nextPowerOf2(0) == 0 && nextPowerOf2(1) == 1 && nextPowerOf2(513) == 1024, "next_power_of_2");
    CHECK(previousPowerOf2(1000) == 512 && previousPowerOf2(1024) == 1024, "previous_power_of_2");
    CHECK(closestPowerOf2(661) == 512 && closestPowerOf2(800) == 1024 && closestPowerOf2(768) == 1024,
          "closest_power_of_2 (ties go up)");
    CHECK(bufferFramesForLatency(15, 44100) == 512, "15 ms @ 44.1 kHz -> 512 frames (ALSA/Pulse)");
    CHECK(bufferFramesForLatency(25, 44100) == 1024, "25 ms @ 44.1 kHz -> 1024 frames");
    CHECK(bufferFramesForLatency(0, 44100) == 1, "latency floor is 1 frame");

    CHECK(floatToInt32Sample(0.0f) == 0, "quantise 0");
    CHECK(floatToInt32Sample(1.0f) == ((1 << 20) - 1) << 11, "quantise +1 -> (2^20-1)<<11");
    CHECK(floatToInt32Sample(-1.0f) == -(((1 << 20) - 1) << 11), "quantise -1 symmetric");
    CHECK(floatToInt32Sample(3.0f) == floatToInt32Sample(1.0f), "quantise clamps");
    CHECK(floatToInt32Sample(std::nanf("")) == 0, "quantise NaN -> 0");
    CHECK((floatToInt32Sample(0.5f) >> 16) == 16383, "0.5 -> int16 16383");

    using namespace audio_convert;
    AudioDeviceFormat f16;
    std::uint8_t buf[64] = {0};
    writeSample(f16, buf, 1, 0x12345678);
    CHECK(rd16(std::vector<std::uint8_t>(buf, buf + 8), 1) == 0x1234, "PCM16 write = sample>>16");
    CHECK(readSample(f16, buf, 1) == 0x12340000, "PCM16 read = s<<16");
    AudioDeviceFormat f24{AudioSampleFormat::PCM, 24, 2};
    writeSample(f24, buf, 0, (std::int32_t)0x89ABCDEF);
    CHECK(buf[0] == 0xCD && buf[1] == 0xAB && buf[2] == 0x89, "PCM24 little-endian top 3 bytes");
    CHECK(readSample(f24, buf, 0) == (std::int32_t)0x89ABCD00, "PCM24 read back (sign kept)");
    AudioDeviceFormat f8{AudioSampleFormat::PCM, 8, 1};
    writeSample(f8, buf, 3, (std::int32_t)0x80000000);
    CHECK((std::int8_t)buf[3] == -128 && readSample(f8, buf, 3) == (std::int32_t)0x80000000, "PCM8 round trip");
    AudioDeviceFormat f32{AudioSampleFormat::PCM, 32, 1};
    writeSample(f32, buf, 2, -123456789);
    CHECK(readSample(f32, buf, 2) == -123456789, "PCM32 round trip");
    AudioDeviceFormat ff{AudioSampleFormat::Float, 32, 1};
    writeSample(ff, buf, 0, 16384 << 16);
    float fv;
    std::memcpy(&fv, buf, 4);
    CHECK(std::fabs(fv - 0.5f) < 1e-6f, "float write = (s>>16)/32768");
    CHECK((readSample(ff, buf, 0) >> 16) == 16383, "float read 0.5 -> 16383<<16");
    float one = 1.0f;
    std::memcpy(buf, &one, 4);
    CHECK(readSample(ff, buf, 0) == (std::int32_t)(32767u << 16), "float read +1.0 stays defined (FM fix)");

    bool sup = false;
    CHECK(engineChannelsForDevice(1, &sup) == 2 && sup, "mono device -> 2 engine channels");
    CHECK(engineChannelsForDevice(3) == 4 && engineChannelsForDevice(5) == 6 && engineChannelsForDevice(7) == 8,
          "odd device channels get +1");
    CHECK(engineChannelsForDevice(6) == 6 && engineChannelsForDevice(8) == 8, "even counts as-is");
    CHECK(engineChannelsForDevice(12, &sup) == 2 && !sup, "unsupported count -> stereo + flag");

    // Stereo -> mono down-mix.
    std::int32_t st[4] = {100 * 65536, 300 * 65536, -200 * 65536, 0};
    AudioDeviceFormat mono{AudioSampleFormat::PCM, 16, 1};
    std::vector<std::uint8_t> o(4);
    convertFrames(st, 2, 2, mono, o.data());
    CHECK(rd16(o, 0) == 200 && rd16(o, 1) == -100, "stereo -> mono averages L/R");
    // 3.1 (4ch) -> 2.1 (3ch): first two pass, last two averaged.
    std::int32_t q[4] = {1 << 16, 2 << 16, 10 << 16, 20 << 16};
    AudioDeviceFormat three{AudioSampleFormat::PCM, 16, 3};
    std::vector<std::uint8_t> o3(6);
    convertFrames(q, 4, 1, three, o3.data());
    CHECK(rd16(o3, 0) == 1 && rd16(o3, 1) == 2 && rd16(o3, 2) == 15, "4 -> 3 channels mixes the last two");
    // Stereo -> 6 channel device: zero-fill.
    AudioDeviceFormat six{AudioSampleFormat::PCM, 16, 6};
    std::vector<std::uint8_t> o6(12, 0xFF);
    std::int32_t s2[2] = {7 << 16, 9 << 16};
    convertFrames(s2, 2, 1, six, o6.data());
    CHECK(rd16(o6, 0) == 7 && rd16(o6, 1) == 9 && rd16(o6, 2) == 0 && rd16(o6, 5) == 0, "extra device channels zeroed");
    // Capture: mono duplicated into L/R.
    std::vector<std::uint8_t> cap(4);
    std::int16_t m0 = 1000, m1 = -5;
    std::memcpy(cap.data(), &m0, 2);
    std::memcpy(cap.data() + 2, &m1, 2);
    std::vector<std::int32_t> lr;
    captureToStereo(cap.data(), 2, mono, lr);
    CHECK(lr.size() == 4 && lr[0] == lr[1] && lr[0] == (1000 << 16) && lr[3] == (std::int32_t)(0xFFFBu << 16),
          "capture mono -> stereo");
    CHECK(deviceOpenName("plughw:CARD=PCH,DEV=0;HDA Intel PCH") == "plughw:CARD=PCH,DEV=0", "strip ';desc'");
    CHECK(deviceOpenName("hw0") == "hw0", "no ';' unchanged");
}

static void testAudioDummy() {
    SECTION("Audio: AudioDriverDummy");
    AudioDriverDummy d;
    d.setUseThreads(false);
    CHECK(std::string(d.getName()) == "Dummy", "name");
    CHECK(d.init() == AudioDriver::Error::OK, "init ok");
    CHECK(d.getMixRate() == 44100, "mix rate from configured default");
    CHECK(d.getSpeakerMode() == AudioDriver::SPEAKER_MODE_STEREO && d.getChannels() == 2, "stereo default");
    std::vector<std::int32_t> out(10000 * 2, -1);
    CHECK(!d.mixAudio(100, out.data()) && !d.errors().empty(), "mix_audio before start fails");

    std::vector<int> calls;
    int counter = 0;
    d.setProcessCallback([&](int frames, int channels, std::int32_t* b) {
        calls.push_back(frames);
        for (int i = 0; i < frames * channels; i++) b[i] = counter++;
    });
    d.start();
    CHECK(d.mixAudio(10000, out.data()), "mix_audio after start");
    CHECK(calls.size() == 3 && calls[0] == 4096 && calls[1] == 4096 && calls[2] == 1808,
          "manual mode chunks by buffer_frames (4096)");
    bool contiguous = true;
    for (int i = 0; i < 20000; i++) contiguous = contiguous && out[i] == i;
    CHECK(contiguous, "chunks land contiguously in the caller buffer");
    CHECK(d.getMixCount() == 3, "mix count");
    d.finish();

    AudioDriverDummy s;
    s.setUseThreads(false);
    s.setSpeakerMode(AudioDriver::SPEAKER_SURROUND_51);
    s.init();
    CHECK(s.getChannels() == 6, "5.1 -> 6 channels (Godot's dummy reports 8)");
    s.setSpeakerMode(AudioDriver::SPEAKER_SURROUND_71);
    CHECK(s.getChannels() == 8, "7.1 -> 8 channels");
    CHECK(AudioDriver::getTotalChannelsBySpeakerMode(AudioDriver::SPEAKER_SURROUND_31) == 4, "3.1 -> 4");
    CHECK(s.getSpeakerModeByTotalChannels(6) == AudioDriver::SPEAKER_SURROUND_51 &&
              s.getSpeakerModeByTotalChannels(3) == AudioDriver::SPEAKER_MODE_STEREO,
          "speaker mode by channels (unknown -> stereo)");
    s.finish();

    // Mix timing with an injected clock.
    FakeClock clk;
    AudioDriverDummy t;
    t.setUseThreads(false);
    t.setTicksFunction(clk.fn());
    t.init();
    t.start();
    std::vector<std::int32_t> tmp(4096 * 2);
    t.mixAudio(4096, tmp.data());
    clk.now += 50000;
    CHECK(std::fabs(t.getTimeSinceLastMix() - 0.05) < 1e-9, "time since last mix");
    CHECK(std::fabs(t.getTimeToNextMix() - (4096.0 / 44100.0 - 0.05)) < 1e-9, "time to next mix");
    t.finish();

    // Float mix callback goes through Godot's quantiser.
    AudioDriverDummy fl;
    fl.setUseThreads(false);
    fl.init();
    fl.setFloatMixCallback([](int frames, int channels, float* b) {
        for (int i = 0; i < frames * channels; i++) b[i] = (i % 2) ? -0.5f : 0.5f;
    });
    fl.start();
    std::vector<std::int32_t> fo(8);
    fl.mixAudio(4, fo.data());
    CHECK(fo[0] == audio_math::floatToInt32Sample(0.5f) && fo[1] == audio_math::floatToInt32Sample(-0.5f),
          "float callback quantised");
    fl.setProcessCallback(nullptr);
    fl.mixAudio(4, fo.data());
    CHECK(fo[0] == 0 && fo[7] == 0, "no callback -> silence");
    fl.finish();

    // Configured mix rate rules.
    InputTestDriver cfg;
    cfg.setConfiguredMixRate(0);
    CHECK(cfg.configured() == 44100 && !cfg.warnings().empty(), "mix rate <= 0 -> 44100 + warning");
    cfg.setConfiguredMixRate(0, true);
    CHECK(cfg.configured() == 0, "web: 0 allowed (browser default)");
    cfg.setConfiguredMixRate(-5, true);
    CHECK(cfg.configured() == 0, "web: negative clamps to 0");
    cfg.setConfiguredMixRate(48000);
    CHECK(cfg.configured() == 48000, "explicit rate kept");

    // Threaded dummy actually mixes and joins.
    AudioDriverDummy th;
    th.setBufferFrames(256);
    th.setMixRate(48000);
    std::atomic<int> n{0};
    th.setProcessCallback([&](int, int, std::int32_t*) { n++; });
    th.init();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(n.load() == 0, "thread idles until start()");
    th.start();
    for (int i = 0; i < 100 && n.load() < 3; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(n.load() >= 3, "thread mixes once started");
    CHECK(th.getProfilingTime() < 10000000ull, "profiling time accumulates sanely");
    th.finish();
    int after = n.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(n.load() == after, "finish() joins the thread");
}

static void testAudioInput() {
    SECTION("Audio: input ring buffer");
    InputTestDriver d;
    d.init_(2);  // 2 frames * 2 channels * 4 = 16 samples
    CHECK(d.getInputBuffer().size() == 16 && d.getInputPosition() == 0 && d.getInputSize() == 0, "init size");
    for (int i = 0; i < 10; i++) d.write_(i);
    CHECK(d.getInputPosition() == 10 && d.getInputSize() == 10, "write advances");
    std::int32_t lr[16];
    CHECK(d.readInput(lr, 2) == 2 && lr[0] == 0 && lr[3] == 3, "readInput oldest first");
    CHECK(d.getInputSize() == 6, "read consumes");
    for (int i = 10; i < 30; i++) d.write_(i);
    CHECK(d.getInputPosition() == 14 && d.getInputSize() == 16, "wraps and caps at buffer size");
    int got = d.readInput(lr, 100);
    CHECK(got == 8 && lr[0] == 14 && lr[15] == 29, "after overflow the oldest 16 survive");
    InputTestDriver empty;
    empty.write_(5);
    CHECK(!empty.warnings().empty(), "write without init warns (GH-26505 guard)");
}

static void testAudioManager() {
    SECTION("Audio: AudioDriverManager");
    AudioDriverManager m;
    CHECK(m.getDriverCount() == 1 && std::string(m.getDriver(0)->getName()) == "Dummy", "starts with dummy only");
    FakeDriver a("ALSA", false), p("PulseAudio", true);
    m.addDriver(&p);
    m.addDriver(&a);
    CHECK(m.getDriverCount() == 3 && std::string(m.getDriver(2)->getName()) == "Dummy", "dummy stays last");
    CHECK(m.findDriver("ALSA") == 1 && m.findDriver("nope") == -1, "find by name");
    m.dummy().setUseThreads(false);
    int idx = m.initialize(1);
    CHECK(idx == 0 && m.current() == &p && AudioDriver::getSingleton() == &p, "failed selection falls back in order");
    CHECK(a.inits == 1, "failed driver not retried");
    CHECK(m.warnings().empty(), "no dummy warning when a real driver works");
    idx = m.initialize(0);
    CHECK(idx == 0 && p.inits == 2, "selected driver used directly");

    AudioDriverManager m2;
    FakeDriver b1("A", false), b2("B", false);
    m2.addDriver(&b1);
    m2.addDriver(&b2);
    m2.dummy().setUseThreads(false);
    idx = m2.initialize(-1);
    CHECK(idx == 2 && m2.current() == &m2.dummy() && !m2.warnings().empty(), "all fail -> dummy + warning");
    m2.dummy().finish();
    m.dummy().finish();

    AudioDriverManager m3;
    FakeDriver many("X", true);
    int added = 0;
    for (int i = 0; i < 20; i++) added += m3.addDriver(&many) ? 1 : 0;
    CHECK(added == 9 && m3.getDriverCount() == AudioDriverManager::MAX_DRIVERS, "MAX_DRIVERS = 10");
    CHECK(!m3.addDriver(nullptr), "null driver rejected");
}

static MemoryAudioBackend::Device dev(const char* name, int channels, int bits = 16,
                                      AudioSampleFormat f = AudioSampleFormat::PCM, bool fail = false) {
    MemoryAudioBackend::Device d;
    d.listName = name;
    d.format.format = f;
    d.format.bitsPerSample = bits;
    d.format.channels = channels;
    d.failOpen = fail;
    return d;
}

static void testAudioStream() {
    SECTION("Audio: AudioDriverStream (ALSA thread_func port)");
    MemoryAudioBackend be;
    be.devices = {dev("hw0;Speakers", 2), dev("hw1;USB Mono", 1), dev("hw2;Surround 5.0", 5),
                  dev("hw3;Broken", 2, 16, AudioSampleFormat::PCM, true), dev("hw4;Float", 2, 32, AudioSampleFormat::Float)};
    AudioDriverStream d(&be);
    d.setUseThreads(false);
    CHECK(std::string(d.getName()) == "Memory", "name from backend");
    CHECK(d.init() == AudioDriver::Error::OK && be.isOpen, "init opens Default");
    CHECK(be.openLog.size() == 1 && be.openLog[0] == "Default", "opened 'Default'");
    CHECK(d.getPeriodFrames() == 512 && be.lastParams.latencyMs == 15, "period = closest_pow2(15ms * 44100)");
    CHECK(std::fabs(d.getLatency() - 512.0f / 44100.0f) < 1e-6f, "latency = period / rate");
    auto list = d.getOutputDeviceList();
    CHECK(list.size() == 6 && list[0] == "Default" && list[1] == "hw0;Speakers", "device list Default + backend");

    d.iterate();
    bool silent = be.bytes.size() == 512 * 4;
    for (auto b : be.bytes) silent = silent && b == 0;
    CHECK(silent, "inactive driver writes a silent period");
    CHECK(d.getMixCount() == 0, "no mix while inactive");

    d.setProcessCallback([](int frames, int channels, std::int32_t* b) {
        for (int i = 0; i < frames * channels; i++) b[i] = (i % 2 ? -1000 : 1000) * 65536;
    });
    d.start();
    be.bytes.clear();
    d.iterate();
    CHECK(be.bytes.size() == 2048 && rd16(be.bytes, 0) == 1000 && rd16(be.bytes, 1) == -1000 &&
              rd16(be.bytes, 1023) == -1000,
          "active period: int32 >> 16 into S16 interleaved");

    // EAGAIN + partial writes.
    be.bytes.clear();
    be.script = {AudioOutputBackend::AGAIN, 100, AudioOutputBackend::AGAIN, 50};
    d.iterate();
    CHECK(be.bytes.size() == 2048 && d.getAgainCount() == 2, "EAGAIN retried, partial writes resume");
    // Recoverable xrun.
    be.bytes.clear();
    be.script = {-32};
    d.iterate();
    CHECK(be.recoverCalls == 1 && be.bytes.size() == 2048 && d.isActive(), "recoverable error -> snd_pcm_recover");

    // Device switch to mono: odd channel rule + down-mix.
    d.setOutputDevice("hw1;USB Mono");
    CHECK(d.getOutputDevice() == "Default", "switch applies at end of the period");
    d.iterate();
    CHECK(d.getOutputDevice() == "hw1;USB Mono" && be.current == "hw1", "opened stripped device name");
    CHECK(d.getChannels() == 2 && d.deviceFormat().channels == 1, "mono device: engine stays stereo");
    be.bytes.clear();
    d.iterate();
    CHECK(be.bytes.size() == 512 * 2 && rd16(be.bytes, 0) == 0, "mono output = (L+R)/2");

    // 5.0 device -> engine 5.1 (6 ch), last two mixed.
    d.setProcessCallback([](int frames, int channels, std::int32_t* b) {
        for (int f = 0; f < frames; f++)
            for (int c = 0; c < channels; c++) b[f * channels + c] = (c * 10) << 16;
    });
    d.setOutputDevice("hw2;Surround 5.0");
    d.iterate();
    CHECK(d.getChannels() == 6 && d.getSpeakerMode() == AudioDriver::SPEAKER_SURROUND_51, "5 ch device -> 5.1 engine");
    be.bytes.clear();
    d.iterate();
    CHECK(be.bytes.size() == 512 * 10 && rd16(be.bytes, 0) == 0 && rd16(be.bytes, 3) == 30 && rd16(be.bytes, 4) == 45,
          "5.1 -> 5.0: channels 0-3 pass, 4/5 averaged");

    // Failing device falls back to Default.
    std::size_t errs = d.errors().size();
    d.setOutputDevice("hw3;Broken");
    d.iterate();
    CHECK(d.getOutputDevice() == "Default" && be.current == "Default" && d.errors().size() == errs + 1,
          "failing device -> error + fallback to Default");
    // Device that is not in the list -> Default without an open attempt on it.
    std::size_t opens = be.openLog.size();
    d.setOutputDevice("ghost");
    d.iterate();
    CHECK(d.getOutputDevice() == "Default" && be.openLog.size() == opens + 1 && be.openLog.back() == "Default",
          "vanished device -> Default");

    // Float device.
    d.setProcessCallback([](int frames, int channels, std::int32_t* b) {
        for (int i = 0; i < frames * channels; i++) b[i] = 16384 << 16;
    });
    d.setOutputDevice("hw4;Float");
    d.iterate();
    be.bytes.clear();
    d.iterate();
    float f0;
    std::memcpy(&f0, be.bytes.data(), 4);
    CHECK(be.bytes.size() == 512 * 8 && std::fabs(f0 - 0.5f) < 1e-6f, "float32 device output");

    // Fatal error: thread would exit, driver goes inactive.
    be.recoverFails = true;
    be.script = {-5};
    d.iterate();
    CHECK(!d.isActive() && d.threadExited() && !d.errors().empty(), "unrecoverable error stops the driver");
    d.finish();
    CHECK(!be.isOpen, "finish closes the device");

    // Default fails and switching fails -> driver stops.
    MemoryAudioBackend be2;
    be2.failDefault = true;
    AudioDriverStream d2(&be2);
    d2.setUseThreads(false);
    CHECK(d2.init() == AudioDriver::Error::ERR_CANT_OPEN, "init fails when Default can't open");
    AudioDriverStream d3(nullptr, "None");
    CHECK(d3.init() == AudioDriver::Error::ERR_CANT_OPEN, "no backend -> ERR_CANT_OPEN");

    // Unsupported channel count -> warning + stereo engine.
    MemoryAudioBackend be3;
    be3.defaultFormat.channels = 12;
    AudioDriverStream d4(&be3);
    d4.setUseThreads(false);
    d4.init();
    CHECK(d4.getChannels() == 2 && !d4.warnings().empty(), "12-channel device -> warning, stereo engine");
    d4.finish();

    // Threaded stream with a paced device.
    MemoryAudioBackend be4;
    be4.writeDelayUsec = 2000;
    be4.periodOverride = 64;
    AudioDriverStream d5(&be4);
    std::atomic<int> mixes{0};
    d5.setProcessCallback([&](int, int, std::int32_t*) { mixes++; });
    CHECK(d5.init() == AudioDriver::Error::OK, "threaded init");
    d5.start();
    for (int i = 0; i < 100 && mixes.load() < 3; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    d5.setOutputDevice("Default");
    CHECK(mixes.load() >= 3, "thread mixes");
    d5.finish();
    CHECK(be4.framesWritten >= 64 * 2, "thread wrote periods to the device");  // read after join
    CHECK(!be4.isOpen, "threaded finish joins + closes");
}

static void testWavBackend() {
    SECTION("Audio: WavFileAudioBackend");
    const char* path = "/tmp/fm_drivers_test.wav";
    {
        WavFileAudioBackend wav(path);
        AudioDriverStream d(&wav, "Wav");
        d.setUseThreads(false);
        d.setConfiguredMixRate(48000);
        d.init();
        d.start();
        for (int i = 0; i < 3; i++) d.iterate();
        d.finish();
    }
    std::FILE* f = std::fopen(path, "rb");
    std::vector<std::uint8_t> b;
    if (f) {
        std::uint8_t tmp[4096];
        std::size_t k;
        while ((k = std::fread(tmp, 1, sizeof(tmp), f)) > 0) b.insert(b.end(), tmp, tmp + k);
        std::fclose(f);
    }
    auto le32 = [&](std::size_t o) { return (std::uint32_t)b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | ((std::uint32_t)b[o + 3] << 24); };
    std::uint32_t period = audio_math::bufferFramesForLatency(15, 48000);
    CHECK(b.size() == 44 + 3 * period * 4, "wav size = header + 3 periods");
    CHECK(b.size() >= 44 && std::memcmp(b.data(), "RIFF", 4) == 0 && std::memcmp(b.data() + 8, "WAVE", 4) == 0, "RIFF/WAVE");
    CHECK(b.size() >= 44 && le32(24) == 48000 && le32(40) == 3 * period * 4 && le32(4) == 36 + 3 * period * 4,
          "header patched on close (rate, data size)");
    std::remove(path);
}

// ---------------------------------------------------------------------------
// MIDI
// ---------------------------------------------------------------------------
struct MidiCollector {
    std::vector<MIDIEvent> ev;
    MIDIDriver::Parser parser;
    struct Drv : MIDIDriverMemory {} drv;
    MidiCollector() {
        drv.setQueueEnabled(false);
        drv.setListener([this](const MIDIEvent& e) { ev.push_back(e); });
        parser = MIDIDriver::Parser(3, [this](int d, std::uint8_t s, const std::uint8_t* p, std::size_t n) {
            drv.sendEvent(d, s, p, n);
        });
    }
    void feed(std::initializer_list<int> bytes) {
        for (int b : bytes) parser.parseFragment((std::uint8_t)b);
    }
};

static void testMidi() {
    SECTION("MIDI: Parser (core/os/midi_driver port)");
    using P = MIDIDriver::Parser;
    using C = MIDIDriver::MessageCategory;
    CHECK(P::category(0x00) == C::Data && P::category(0x7F) == C::Data, "data bytes");
    CHECK(P::category(0x80) == C::Voice && P::category(0xEF) == C::Voice, "voice range");
    CHECK(P::category(0xF0) == C::SysExBegin && P::category(0xF7) == C::SysExEnd, "sysex begin/end");
    CHECK(P::category(0xF1) == C::SystemCommon && P::category(0xF6) == C::SystemCommon, "system common");
    CHECK(P::category(0xF8) == C::RealTime && P::category(0xFF) == C::RealTime, "real-time");
    CHECK(P::statusToMsgEnum(0x93) == MIDIMessage::NOTE_ON && P::statusToMsgEnum(0xE0) == MIDIMessage::PITCH_BEND,
          "voice status -> high nibble");
    CHECK(P::statusToMsgEnum(0xF8) == MIDIMessage::TIMING_CLOCK && P::statusToMsgEnum(0x40) == MIDIMessage::NONE,
          "system status -> byte, data -> NONE");
    CHECK(P::expectedData(0x90) == 2 && P::expectedData(0xC0) == 1 && P::expectedData(0xF2) == 2 &&
              P::expectedData(0xF1) == 1 && P::expectedData(0xF6) == 0 && P::expectedData(0xF8) == 0,
          "expected data lengths");
    CHECK(P::channel(0x9F) == 15 && P::channel(0xF2) == 0, "channel only for voice");

    {
        MidiCollector m;
        m.feed({0x90, 60, 100});
        CHECK(m.ev.size() == 1 && m.ev[0].message == MIDIMessage::NOTE_ON && m.ev[0].pitch == 60 &&
                  m.ev[0].velocity == 100 && m.ev[0].channel == 0 && m.ev[0].device == 3,
              "note on");
        m.feed({62, 101, 64, 0});
        CHECK(m.ev.size() == 3 && m.ev[2].pitch == 64 && m.ev[2].velocity == 0, "running status");
        m.feed({0x91, 60, 0xF8, 90});
        CHECK(m.ev.size() == 5 && m.ev[3].message == MIDIMessage::TIMING_CLOCK && m.ev[4].pitch == 60 &&
                  m.ev[4].velocity == 90 && m.ev[4].channel == 1,
              "real-time byte inside a message doesn't break it");
        m.feed({0xF0, 1, 2, 3, 0xF7, 0xC5, 7});
        CHECK(m.ev.size() == 6 && m.ev[5].message == MIDIMessage::PROGRAM_CHANGE && m.ev[5].instrument == 7 &&
                  m.ev[5].channel == 5,
              "sysex skipped, program change after it");
        m.feed({0xF0, 1, 0x92, 0x3C, 0x40});
        CHECK(m.ev.size() == 7 && m.ev[6].channel == 2 && m.ev[6].velocity == 0x40, "status aborts sysex");
        m.feed({0xF2, 0x10, 0x20, 5, 6});
        CHECK(m.ev.size() == 8 && m.ev[7].message == MIDIMessage::SONG_POSITION_POINTER &&
                  m.ev[7].songPosition == ((0x20 << 7) | 0x10),
              "song position decoded (FM extension); system common clears running status");
        m.feed({0xE1, 0x00, 0x40});
        CHECK(m.ev.size() == 9 && m.ev[8].pitch == 8192 && m.ev[8].channel == 1, "pitch bend 14-bit");
        m.feed({0xA4, 61, 33, 0xB0, 7, 127, 0xD9, 55});
        CHECK(m.ev.size() == 12 && m.ev[9].pressure == 33 && m.ev[9].pitch == 61 && m.ev[10].controllerNumber == 7 &&
                  m.ev[10].controllerValue == 127 && m.ev[11].pressure == 55 && m.ev[11].channel == 9,
              "aftertouch / CC / channel pressure");
        m.feed({0xF6, 1, 2});
        CHECK(m.ev.size() == 13 && m.ev[12].message == MIDIMessage::TUNE_REQUEST, "tune request, stray data ignored");
        m.feed({0xF1, 0x35, 0xF3, 9});
        CHECK(m.ev.size() == 15 && m.ev[13].quarterFrame == 0x35 && m.ev[14].song == 9, "quarter frame + song select");
        m.feed({0xFA, 0xFC, 0xFF});
        CHECK(m.ev.size() == 18 && m.ev[15].message == MIDIMessage::START && m.ev[17].message == MIDIMessage::SYSTEM_RESET,
              "start / stop / reset");
    }
    {
        MidiCollector m;
        m.feed({10, 20, 30});
        CHECK(m.ev.empty(), "data without status ignored");
        std::uint8_t one = 60;
        CHECK(!m.drv.sendEvent(0, 0x90, &one, 1), "send_event rejects short data");
        CHECK(m.drv.sendEvent(0, 0xF8), "send_event real-time without data");
    }

    MIDIEvent e;
    e.channel = 2;
    e.message = MIDIMessage::NOTE_ON;
    e.pitch = 60;
    e.velocity = 99;
    CHECK(e.toString() == "InputEventMIDI: Note On: channel=2, pitch=60, velocity=99", "to_string note on");
    CHECK(e.asText() == "MIDI Input on Channel=2 Message=9", "as_text");
    e.message = MIDIMessage::CONTROL_CHANGE;
    e.controllerNumber = 1;
    e.controllerValue = 2;
    CHECK(e.toString() == "InputEventMIDI: Control Change: channel=2, controller_number=1, controller_value=2",
          "to_string CC");
    e.message = MIDIMessage::STOP;
    CHECK(e.toString().find("message=252") != std::string::npos, "to_string default branch");
    CHECK(std::string(midiMessageName(MIDIMessage::PITCH_BEND)) == "PITCH_BEND", "message names");

    SECTION("MIDI: driver connections + queue");
    MIDIDriverMemory drv;
    drv.ports = {{"Keys", false}, {"Broken", true}, {"Pads", false}};
    CHECK(drv.open() && drv.isOpen(), "open");
    auto ins = drv.getConnectedInputs();
    CHECK(ins.size() == 2 && ins[0] == "Keys" && ins[1] == "Pads", "only opened inputs listed");
    CHECK(drv.feed(1, {0x99, 36, 127}), "feed device 1");
    CHECK(!drv.feed(5, {0x90, 1, 1}), "unknown device rejected");
    auto evs = drv.pollEvents();
    CHECK(evs.size() == 1 && evs[0].device == 1 && evs[0].channel == 9 && evs[0].pitch == 36, "dense device index");
    CHECK(drv.pollEvents().empty(), "poll drains");
    drv.feed(0, {0x90, 60});
    drv.feed(1, {0x90, 61, 1});
    drv.feed(0, {100});
    evs = drv.pollEvents();
    CHECK(evs.size() == 2 && evs[0].device == 1 && evs[1].device == 0 && evs[1].velocity == 100,
          "per-device parser state is independent");
    drv.setMaxQueue(2);
    drv.feed(0, {0xF8, 0xF8, 0xF8});
    CHECK(drv.pendingEvents() == 2 && drv.droppedEvents() == 1, "bounded queue drops oldest");
    drv.setSingleton();
    CHECK(MIDIDriver::getSingleton() == &drv, "singleton");
    drv.close();
    CHECK(drv.getConnectedInputs().empty() && !drv.feed(0, {0xF8}), "close clears inputs");
    MIDIDriver::singletonRef() = nullptr;

    // Threaded feeding (platform callback threads) is serialised.
    MIDIDriverMemory td;
    td.ports = {{"A", false}, {"B", false}};
    td.open();
    td.setQueueEnabled(false);
    std::atomic<int> count{0};
    td.setListener([&](const MIDIEvent&) { count++; });
    std::thread t1([&] { for (int i = 0; i < 500; i++) td.feed(0, {0x90, 60, 64}); });
    std::thread t2([&] { for (int i = 0; i < 500; i++) td.feed(1, {0x80, 60, 0}); });
    t1.join();
    t2.join();
    CHECK(count.load() == 1000, "concurrent feeds lose nothing");
}

// ---------------------------------------------------------------------------
// PNG
// ---------------------------------------------------------------------------
static std::vector<std::uint8_t> makePng(int w, int h, int depth, int colorType, const std::vector<std::uint8_t>& raw,
                                         const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>& before = {},
                                         bool iend = true) {
    std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    auto chunk = [&](const std::string& t, const std::vector<std::uint8_t>& d) {
        auto p32 = [&](std::uint32_t v) {
            out.push_back((std::uint8_t)(v >> 24)); out.push_back((std::uint8_t)(v >> 16));
            out.push_back((std::uint8_t)(v >> 8)); out.push_back((std::uint8_t)v);
        };
        p32((std::uint32_t)d.size());
        std::size_t s = out.size();
        out.insert(out.end(), t.begin(), t.end());
        out.insert(out.end(), d.begin(), d.end());
        p32(png::crc32(out.data() + s, 4 + d.size()));
    };
    std::vector<std::uint8_t> ihdr = {(std::uint8_t)(w >> 24), (std::uint8_t)(w >> 16), (std::uint8_t)(w >> 8), (std::uint8_t)w,
                                      (std::uint8_t)(h >> 24), (std::uint8_t)(h >> 16), (std::uint8_t)(h >> 8), (std::uint8_t)h,
                                      (std::uint8_t)depth, (std::uint8_t)colorType, 0, 0, 0};
    chunk("IHDR", ihdr);
    for (auto& c : before) chunk(c.first, c.second);
    chunk("IDAT", png::zlibCompress(raw.data(), raw.size()));
    if (iend) chunk("IEND", {});
    return out;
}

static bool fixture(const std::uint8_t* p, std::size_t pn, const std::uint8_t* e, std::size_t en, int w, int h,
                    ImageFormat f) {
    Image img;
    auto r = png::decode(p, pn, img);
    return r.ok() && img.width() == w && img.height() == h && img.format() == f &&
           (std::size_t)w * h * img.channels() == en && std::memcmp(img.data(), e, en) == 0;
}
#define FIXTURE(n, w, h, f) fixture(kPng_##n, sizeof(kPng_##n), kExp_##n, sizeof(kExp_##n), w, h, f)

static void testInflate() {
    SECTION("PNG: inflate fixes (ImageLoader.h)");
    std::vector<std::uint8_t> out;
    bool ok = img_inflate::inflateZlib(kZlibDyn, sizeof(kZlibDyn), out);
    CHECK(ok && out.size() == sizeof(kZlibDynRaw) && std::memcmp(out.data(), kZlibDynRaw, out.size()) == 0,
          "dynamic-Huffman zlib stream (was broken: code-length offsets + length table)");
    std::vector<std::uint8_t> bad(kZlibDyn, kZlibDyn + sizeof(kZlibDyn));
    bad.back() ^= 1;
    CHECK(!img_inflate::inflateZlib(bad.data(), bad.size(), out), "Adler-32 mismatch rejected");
    CHECK(img_inflate::inflateZlib(bad.data(), bad.size(), out, 0, false), "Adler check can be disabled");
    CHECK(!img_inflate::inflateZlib(kZlibDyn, sizeof(kZlibDyn), out, 100), "output cap (zip-bomb guard)");
    CHECK(!img_inflate::inflateZlib(kZlibDyn, sizeof(kZlibDyn) / 2, out), "truncated stream rejected");
    CHECK(img_inflate::adler32((const std::uint8_t*)"Wikipedia", 9) == 0x11E60398u, "adler32 reference value");

    // FM's own compressor: random data takes the stored fallback, text compresses.
    std::vector<std::uint8_t> rnd(70000);
    std::uint32_t s = 12345;
    for (auto& b : rnd) { s = s * 1103515245u + 12345u; b = (std::uint8_t)(s >> 16); }
    auto z = png::zlibCompress(rnd.data(), rnd.size());
    CHECK(z.size() <= rnd.size() + 2 + 4 + 10 && img_inflate::inflateZlib(z.data(), z.size(), out) && out == rnd,
          "incompressible data -> stored blocks (multi-block), round trips");
    auto zt = png::zlibCompress(kZlibDynRaw, sizeof(kZlibDynRaw));
    CHECK(zt.size() <= sizeof(kZlibDynRaw) + 11 && img_inflate::inflateZlib(zt.data(), zt.size(), out) &&
              out.size() == sizeof(kZlibDynRaw) && std::memcmp(out.data(), kZlibDynRaw, out.size()) == 0,
          "skewed random text: never worse than stored, round trips");
    std::string rep;
    for (int i = 0; i < 200; i++) rep += "FM Engine drivers batch " + std::to_string(i % 7) + "; ";
    auto zr = png::zlibCompress((const std::uint8_t*)rep.data(), rep.size());
    CHECK(zr.size() < rep.size() / 10 && img_inflate::inflateZlib(zr.data(), zr.size(), out) &&
              std::string(out.begin(), out.end()) == rep,
          "repetitive text compresses >10x (LZ77 matches) and round trips");
    auto z0 = png::zlibCompress(nullptr, 0);
    CHECK(img_inflate::inflateZlib(z0.data(), z0.size(), out) && out.empty(), "empty input");
}

static void testPng() {
    SECTION("PNG: decoder (drivers/png png_to_image contract)");
    CHECK(png::crc32((const std::uint8_t*)"IEND", 4) == 0xAE426082u, "crc32('IEND')");
    CHECK(FIXTURE(g2t_3x5_i1, 3, 5, ImageFormat::LA8), "pypng: 2-bit gray + tRNS, Adam7 -> LA8");
    CHECK(FIXTURE(p4a_9x7_i1, 9, 7, ImageFormat::RGBA8), "pypng: 4-bit palette + alpha, Adam7 -> RGBA8");
    CHECK(FIXTURE(rgba16_3x5_i1, 3, 5, ImageFormat::RGBA8), "pypng: 16-bit RGBA, Adam7 -> RGBA8 (div257)");
    CHECK(FIXTURE(g1_9x7_i1, 9, 7, ImageFormat::L8), "pypng: 1-bit gray, Adam7 -> L8");
    CHECK(FIXTURE(rgb16t_3x5_i0, 3, 5, ImageFormat::RGBA8), "pypng: 16-bit RGB + tRNS -> RGBA8");
    CHECK(FIXTURE(dyn_g8_40x32_i1, 40, 32, ImageFormat::L8), "pypng: dynamic-Huffman interlaced gray");
    Image legacy;
    CHECK(ImageLoader::loadMemory(kPng_p4a_9x7_i1, sizeof(kPng_p4a_9x7_i1), legacy) &&
              legacy.format() == ImageFormat::RGBA8,
          "ImageLoader::loadMemory now handles palette + interlace");

    // Corruption handling.
    std::vector<std::uint8_t> raw = {0, 10, 20, 30, 0, 40, 50, 60};  // 3x2 L8, filter 0
    auto good = makePng(3, 2, 8, 0, raw);
    Image img;
    auto r = png::decode(good, img);
    CHECK(r.ok() && img.format() == ImageFormat::L8 && img.data()[4] == 50 && r.warnings.empty(), "hand-built PNG");
    auto bad = good;
    bad[8 + 8 + 13 + 4 + 8 + 2] ^= 0x40;  // inside IDAT data
    r = png::decode(bad, img);
    CHECK(r.error == png::Error::ERR_FILE_CORRUPT && r.message.find("IDAT: CRC") != std::string::npos,
          "critical chunk CRC -> ERR_FILE_CORRUPT");
    auto anc = makePng(3, 2, 8, 0, raw, {{"tEXt", {'a', 0, 'b'}}});
    anc[8 + 25 + 8 + 3] ^= 1;  // corrupt the tEXt CRC
    r = png::decode(anc, img);
    CHECK(r.ok() && !r.warnings.empty(), "ancillary CRC -> warning, chunk ignored");
    r = png::decode(makePng(3, 2, 8, 0, raw, {{"ABCD", {1}}}), img);
    CHECK(!r.ok() && r.message.find("unknown critical") != std::string::npos, "unknown critical chunk rejected");
    r = png::decode(makePng(3, 2, 8, 0, raw, {{"abcD", {1}}, {"acTL", {0, 0, 0, 1, 0, 0, 0, 0}}}), img);
    CHECK(r.ok(), "unknown ancillary / APNG chunks skipped");
    r = png::decode(makePng(3, 2, 8, 0, raw, {}, false), img);
    CHECK(r.ok() && !r.warnings.empty() && !r.info.sawIEND, "missing IEND -> warning");
    r = png::decode(std::vector<std::uint8_t>(good.begin(), good.begin() + 40), img);
    CHECK(!r.ok(), "truncated file rejected");
    CHECK(!png::decode(makePng(0, 2, 8, 0, raw), img).ok(), "zero width rejected");
    CHECK(!png::decode(makePng(3, 2, 4, 2, raw), img).ok(), "4-bit RGB is invalid");
    CHECK(!png::decode(makePng(2000000, 1, 8, 0, raw), img).ok(), "dimension above user limit rejected");
    r = png::decode(makePng(20000, 20000, 8, 0, raw), img);
    CHECK(r.error == png::Error::ERR_UNAVAILABLE, "above Image::MAX_PIXELS -> ERR_UNAVAILABLE");
    r = png::decode(makePng(3, 2, 8, 0, {0, 1, 2, 3, 0, 4, 5}), img);
    CHECK(!r.ok() && r.message == "Not enough image data", "short image data");
    std::vector<std::uint8_t> extra = raw;
    extra.insert(extra.end(), 10, 0);
    r = png::decode(makePng(3, 2, 8, 0, extra), img);
    CHECK(r.ok() && !r.warnings.empty(), "too much image data -> warning");
    std::vector<std::uint8_t> bomb(200000, 0);
    CHECK(!png::decode(makePng(3, 2, 8, 0, bomb), img).ok(), "decompression bomb capped");
    std::vector<std::uint8_t> badFilter = {7, 1, 2, 3, 0, 4, 5, 6};
    CHECK(png::decode(makePng(3, 2, 8, 0, badFilter), img).message == "Invalid filter type", "invalid filter");
    CHECK(!png::decode(makePng(3, 2, 8, 3, raw), img).ok(), "palette image without PLTE rejected");
    // Palette index out of range -> black + warning.
    r = png::decode(makePng(2, 1, 8, 3, {0, 0, 5}, {{"PLTE", {255, 0, 0}}}), img);
    CHECK(r.ok() && img.format() == ImageFormat::RGB8 && img.data()[0] == 255 && img.data()[3] == 0 && !r.warnings.empty(),
          "out-of-range palette index -> black + warning");
    r = png::decode(makePng(1, 1, 1, 3, {0, 0}, {{"PLTE", {1, 2, 3, 4, 5, 6, 7, 8, 9}}}), img);
    CHECK(!r.ok(), "PLTE larger than 2^bitdepth rejected");
    // Two IDAT runs separated by another chunk are invalid:
    auto split = makePng(3, 2, 8, 0, raw, {});
    {
        // insert a tEXt chunk after IDAT and then a second IDAT
        std::vector<std::uint8_t> t = makePng(1, 1, 8, 0, {0, 0}, {{"tEXt", {'k', 0, 'v'}}});
        std::size_t textAt = 8 + 25;
        std::vector<std::uint8_t> textChunk(t.begin() + textAt, t.begin() + textAt + 12 + 3);
        std::size_t iendAt = split.size() - 12;
        std::vector<std::uint8_t> idatChunk(split.begin() + 8 + 25, split.begin() + iendAt);
        split.insert(split.begin() + iendAt, idatChunk.begin(), idatChunk.end());
        split.insert(split.begin() + iendAt, textChunk.begin(), textChunk.end());
    }
    r = png::decode(split, img);
    CHECK(!r.ok() && r.message == "IDAT: not consecutive", "non-consecutive IDAT rejected");

    SECTION("PNG: gamma / 16-bit handling");
    std::vector<std::uint8_t> g128 = {0, 128};
    std::vector<std::uint8_t> gLinear = {0, 0x01, 0x86, 0xA0};  // gAMA 1.0
    std::vector<std::uint8_t> gSrgb = {0, 0, 0xB1, 0x8F};       // gAMA 0.45455
    png::decode(makePng(1, 1, 8, 0, g128, {{"gAMA", gLinear}}), img);
    CHECK(img.data()[0] == 188, "8-bit linear gAMA -> sRGB encoded (128 -> 188)");
    png::decode(makePng(1, 1, 8, 0, g128, {{"gAMA", gSrgb}}), img);
    CHECK(img.data()[0] == 128, "sRGB-ish gAMA -> unchanged");
    png::decode(makePng(1, 1, 8, 0, g128, {{"sRGB", {0}}, {"gAMA", gLinear}}), img);
    CHECK(img.data()[0] == 128, "sRGB chunk overrides gAMA");
    png::DecodeOptions noGamma;
    noGamma.applyGamma = false;
    png::decode(makePng(1, 1, 8, 0, g128, {{"gAMA", gLinear}}), img, noGamma);
    CHECK(img.data()[0] == 128, "applyGamma=false keeps raw values");
    png::decode(makePng(1, 1, 8, 0, g128, {{"gAMA", {0, 0, 0x27, 0x10}}}), img);  // gamma 0.1
    // stored = linear^0.1 -> sRGB out = stored^(1/(0.1*2.2)) = 0.502^4.545 * 255 ~= 11
    CHECK(img.data()[0] >= 10 && img.data()[0] <= 12, "other gAMA: libpng exponent 1/(file*2.2)");
    std::vector<std::uint8_t> g16 = {0, 0x80, 0x00};
    png::decode(makePng(1, 1, 16, 0, g16), img);
    CHECK(img.data()[0] == 128, "16-bit default: assumed sRGB, div257");
    png::DecodeOptions lin;
    lin.forceLinear = true;
    png::decode(makePng(1, 1, 16, 0, g16), img, lin);
    CHECK(img.data()[0] == 188, "16-bit force_linear: linear -> sRGB");
    png::decode(makePng(1, 1, 16, 4, {0, 0x80, 0x00, 0x80, 0x00}), img, lin);
    CHECK(img.data()[0] == 188 && img.data()[1] == 128, "alpha never gamma-converted");

    SECTION("PNG: encoder (image_to_png contract)");
    const ImageFormat fmts[4] = {ImageFormat::L8, ImageFormat::LA8, ImageFormat::RGB8, ImageFormat::RGBA8};
    bool allOk = true;
    for (auto f : fmts) {
        for (int fast = 0; fast < 2; fast++) {
            Image src(37, 23, f);
            for (std::size_t i = 0; i < (std::size_t)37 * 23 * src.channels(); i++)
                src.data()[i] = (std::uint8_t)((i * 7 + (i / 37) * 3) ^ (i >> 5));
            std::vector<std::uint8_t> buf = {1, 2, 3};
            allOk = allOk && png::encode(src, buf, fast) == png::Error::OK;
            allOk = allOk && buf[0] == 1 && buf[3] == 0x89;
            Image back;
            auto rr = png::decode(buf.data() + 3, buf.size() - 3, back);
            allOk = allOk && rr.ok() && rr.warnings.empty() && back.format() == f &&
                    std::memcmp(back.data(), src.data(), (std::size_t)37 * 23 * src.channels()) == 0 &&
                    rr.info.hasSRGB;
        }
    }
    CHECK(allOk, "L8/LA8/RGB8/RGBA8 x fast/normal round trip; appends to buffer; sRGB chunk");
    Image empty;
    std::vector<std::uint8_t> eb;
    CHECK(png::encode(empty, eb) == png::Error::ERR_INVALID_PARAMETER, "empty image rejected");

    Image pm(2, 1, ImageFormat::RGBAH8);
    std::uint8_t pmData[8] = {50, 25, 0, 100, 10, 20, 30, 255};
    std::memcpy(pm.data(), pmData, 8);
    Image pmBack;
    png::decode(png::saveImageToBuffer(pm), pmBack);
    CHECK(pmBack.format() == ImageFormat::RGBA8 && pmBack.data()[0] == 128 && pmBack.data()[1] == 64 &&
              pmBack.data()[3] == 100 && pmBack.data()[4] == 10,
          "premultiplied RGBAH8 -> un-premultiplied RGBA8");
    Image op(1, 1, ImageFormat::RGBAH8);
    std::uint8_t opData[4] = {1, 2, 3, 255};
    std::memcpy(op.data(), opData, 4);
    png::decode(png::saveImageToBuffer(op), pmBack);
    CHECK(pmBack.format() == ImageFormat::RGB8 && pmBack.data()[2] == 3, "opaque RGBAH8 -> RGB8 (detect_alpha)");

    // Big multi-IDAT image.
    Image big(300, 300, ImageFormat::RGBA8);
    std::uint32_t s = 99;
    for (std::size_t i = 0; i < (std::size_t)300 * 300 * 4; i++) { s = s * 1664525u + 1013904223u; big.data()[i] = (std::uint8_t)(s >> 24); }
    auto bb = png::saveImageToBuffer(big);
    Image bigBack;
    r = png::decode(bb, bigBack);
    CHECK(r.ok() && r.info.idatChunks >= 5 && std::memcmp(bigBack.data(), big.data(), 300 * 300 * 4) == 0,
          "noise image: IDAT split into 64 KiB chunks, lossless");

    SECTION("PNG: lossless pack / save / load");
    Image small(4, 3, ImageFormat::RGB8);
    for (int i = 0; i < 36; i++) small.data()[i] = (std::uint8_t)(i * 7);
    auto packed = png::losslessPackPng(small);
    CHECK(packed.size() > 12 && std::memcmp(packed.data(), "PNG ", 4) == 0 && packed[4] == 0x89, "'PNG ' prefix");
    Image un;
    CHECK(png::losslessUnpackPng(packed, un) && std::memcmp(un.data(), small.data(), 36) == 0, "unpack round trip");
    packed[0] = 'X';
    CHECK(!png::losslessUnpackPng(packed, un), "wrong prefix rejected");
    CHECK(!png::unpackMemPng(packed.data(), 3, un), "too short rejected");
    const char* path = "/tmp/fm_drivers_test.png";
    CHECK(png::saveImage(path, small) == png::Error::OK, "save_image");
    Image fileImg;
    CHECK(png::loadFile(path, fileImg).ok() && std::memcmp(fileImg.data(), small.data(), 36) == 0, "load back from disk");
    Image viaLoader;
    CHECK(ImageLoader::loadFile(path, viaLoader) && viaLoader.width() == 4, "ImageLoader::loadFile reads it");
    std::remove(path);
    CHECK(png::saveImage("/nonexistent-dir/x.png", small) == png::Error::ERR_FILE_CANT_OPEN, "unwritable path");
    CHECK(png::loadFile("/nonexistent-dir/x.png", fileImg).error == png::Error::ERR_FILE_CANT_OPEN, "missing file");
}

int main() {
    std::printf("=== Godot drivers/ phase: AudioDriver, MIDIDriver, PNG driver ===\n");
    testAudioMath();
    testAudioDummy();
    testAudioInput();
    testAudioManager();
    testAudioStream();
    testWavBackend();
    testMidi();
    testInflate();
    testPng();
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
