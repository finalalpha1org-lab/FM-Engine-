// audio_gltf_port_test.cpp — Tests for open-source ports:
// AudioDecoder (WAV/AIFF: FM; MP3: dr_mp3, FLAC: dr_flac, Ogg Vorbis: stb_vorbis —
// engine/audio/AudioCodecs.cpp) + GLTFLoader (tinygltf, MIT).

#include "audio/AudioDecoder.h"
#include "asset/GLTFLoader.h"
#include "core/JSON.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(a, b, eps) \
    do { \
        float _a = (a), _b = (b); \
        if (std::fabs(_a - _b) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #a, #b, _a, _b, __LINE__); } \
    } while (0)

#include "audio_codec_fixtures.inc"
#include "audio_codec_fixtures_stereo.inc"
#include "audio_pcm_fixtures.inc"

struct Fixture { const char* name; const std::uint8_t* data; std::size_t size; };
static const Fixture kCompressed[] = {
    {"MP3 mono", k_audioMp3, sizeof k_audioMp3},     {"Ogg mono", k_audioOgg, sizeof k_audioOgg},
    {"FLAC mono", k_audioFlac, sizeof k_audioFlac},  {"MP3 stereo", k_audioMp3St, sizeof k_audioMp3St},
    {"Ogg stereo", k_audioOggSt, sizeof k_audioOggSt}, {"FLAC stereo", k_audioFlacSt, sizeof k_audioFlacSt},
};

// Zero-crossing frequency and peak (0..1) of one channel over the middle half.
static void channelTone(const fm::AudioData& a, int ch, float& hz, float& peak) {
    const int n = a.frames(), lo = n / 4, hi = 3 * n / 4;
    int crossings = 0, pk = 0;
    for (int i = lo; i < hi; ++i) {
        const int v = a.samples[std::size_t(i) * a.channels + ch];
        pk = std::max(pk, v < 0 ? -v : v);
        if (i > lo && ((a.samples[std::size_t(i - 1) * a.channels + ch] < 0) != (v < 0))) ++crossings;
    }
    hz = crossings / (2.0f * float(hi - lo) / float(a.sampleRate));
    peak = pk / 32767.0f;
}

static bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// Decodes one genuine fixture and checks the PCM is the 440 Hz tone it encodes:
// 22050 Hz, mono, 4410 frames (MP3 may add encoder delay/padding frames), and in
// the middle half of the signal a zero-crossing rate of 440 Hz and a peak near 0.5.
// On failure decodeMemory's output is unspecified, so only `ok` is checked then.
static void checkGenuineTone(const std::uint8_t* data, std::size_t size, int format, bool lossyPadding) {
    CHECK(fm::AudioDecoder::detectFormat(data, size) == format);
    fm::AudioData audio;
    const bool ok = fm::AudioDecoder::decodeMemory(data, size, audio);
    CHECK(ok);
    if (!ok) return;
    CHECK(audio.sampleRate == 22050);
    CHECK(audio.channels == 1);
    CHECK(lossyPadding ? audio.frames() >= 4410 : audio.frames() == 4410);
    if (audio.channels != 1 || audio.frames() < 400) return;
    const int n = audio.frames(), lo = n / 4, hi = 3 * n / 4;
    int crossings = 0, peak = 0;
    for (int i = lo; i < hi; ++i) {
        const int v = audio.samples[std::size_t(i)];
        peak = std::max(peak, v < 0 ? -v : v);
        if (i > lo && ((audio.samples[std::size_t(i - 1)] < 0) != (v < 0))) ++crossings;
    }
    const float hz = crossings / (2.0f * float(hi - lo) / float(audio.sampleRate));
    std::printf("  decoded: %d Hz, %d ch, %d frames, tone %.1f Hz, peak %.3f\n",
                audio.sampleRate, audio.channels, n, hz, peak / 32767.0f);
    CHECK_NEAR(hz, 440.0f, 15.0f);
    CHECK_NEAR(peak / 32767.0f, 0.5f, 0.08f);
}

// ---- Helper: build a minimal WAV file in memory ----
static std::vector<std::uint8_t> makeWAV(int sampleRate, int channels,
                                         int bitsPerSample, int numSamples) {
    int bytesPerSample = bitsPerSample / 8;
    int dataSize = numSamples * channels * bytesPerSample;
    int fileSize = 36 + dataSize;  // 44-byte header - 8 (no LIST chunk)

    std::vector<std::uint8_t> wav(fileSize + 8, 0);  // +8 for "RIFF" + size

    // RIFF header.
    wav[0] = 'R'; wav[1] = 'I'; wav[2] = 'F'; wav[3] = 'F';
    wav[4] = fileSize & 0xFF; wav[5] = (fileSize >> 8) & 0xFF;
    wav[6] = (fileSize >> 16) & 0xFF; wav[7] = (fileSize >> 24) & 0xFF;
    wav[8] = 'W'; wav[9] = 'A'; wav[10] = 'V'; wav[11] = 'E';

    // fmt chunk.
    wav[12] = 'f'; wav[13] = 'm'; wav[14] = 't'; wav[15] = ' ';
    wav[16] = 16;  // chunk size
    wav[17] = 0; wav[18] = 0; wav[19] = 0;
    wav[20] = 1;  // PCM
    wav[21] = 0;
    wav[22] = channels & 0xFF; wav[23] = (channels >> 8) & 0xFF;
    wav[24] = sampleRate & 0xFF; wav[25] = (sampleRate >> 8) & 0xFF;
    wav[26] = (sampleRate >> 16) & 0xFF; wav[27] = (sampleRate >> 24) & 0xFF;
    // byte rate
    int byteRate = sampleRate * channels * bytesPerSample;
    wav[28] = byteRate & 0xFF; wav[29] = (byteRate >> 8) & 0xFF;
    wav[30] = (byteRate >> 16) & 0xFF; wav[31] = (byteRate >> 24) & 0xFF;
    // block align
    wav[32] = channels * bytesPerSample;
    wav[33] = 0;
    wav[34] = bitsPerSample & 0xFF; wav[35] = (bitsPerSample >> 8) & 0xFF;

    // data chunk.
    wav[36] = 'd'; wav[37] = 'a'; wav[38] = 't'; wav[39] = 'a';
    wav[40] = dataSize & 0xFF; wav[41] = (dataSize >> 8) & 0xFF;
    wav[42] = (dataSize >> 16) & 0xFF; wav[43] = (dataSize >> 24) & 0xFF;

    // Fill with a sine wave.
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / sampleRate;
        short sample = static_cast<short>(10000 * std::sin(2.0f * 3.14159265f * 440.0f * t));
        for (int c = 0; c < channels; ++c) {
            std::size_t px = 44 + (static_cast<std::size_t>(i) * channels + c) * bytesPerSample;
            if (bitsPerSample == 16) {
                wav[px] = sample & 0xFF;
                wav[px + 1] = (sample >> 8) & 0xFF;
            } else if (bitsPerSample == 8) {
                wav[px] = static_cast<std::uint8_t>((sample >> 8) + 128);
            }
        }
    }
    return wav;
}

// ---- Helper: build a minimal GLB file in memory ----
static std::vector<std::uint8_t> makeGLB() {
    // Build a glTF JSON with one triangle.
    std::string json = R"({
        "asset": {"generator": "test", "version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": "Triangle"}],
        "meshes": [{"name": "Tri", "primitives": [{
            "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
            "indices": 3,
            "material": 0
        }]}],
        "materials": [{"name": "Mat", "pbrMetallicRoughness": {
            "baseColorFactor": [1.0, 0.5, 0.0, 1.0],
            "metallicFactor": 0.5,
            "roughnessFactor": 0.8
        }}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
            {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC2"},
            {"bufferView": 3, "componentType": 5123, "count": 3, "type": "SCALAR"}
        ],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": 36},
            {"buffer": 0, "byteOffset": 36, "byteLength": 36},
            {"buffer": 0, "byteOffset": 72, "byteLength": 24},
            {"buffer": 0, "byteOffset": 96, "byteLength": 6}
        ],
        "buffers": [{"byteLength": 102}]
    })";

    // Build binary buffer.
    std::vector<std::uint8_t> bin(102, 0);
    // Positions: triangle vertices.
    float positions[9] = {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        0.5f, 1.0f, 0.0f
    };
    std::memcpy(bin.data(), positions, sizeof(positions));
    // Normals.
    float normals[9] = {
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f
    };
    std::memcpy(bin.data() + 36, normals, sizeof(normals));
    // UVs.
    float uvs[6] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.5f, 1.0f
    };
    std::memcpy(bin.data() + 72, uvs, sizeof(uvs));
    // Indices.
    std::uint16_t indices[3] = {0, 1, 2};
    std::memcpy(bin.data() + 96, indices, sizeof(indices));

    // Build GLB.
    std::vector<std::uint8_t> glb;
    // Header.
    const std::uint8_t header[12] = {
        0x67, 0x6C, 0x54, 0x46,  // "glTF"
        0x00, 0x00, 0x00, 0x02,  // version 2
    };
    glb.insert(glb.end(), header, header + 12);

    // JSON chunk.
    std::uint32_t jsonLen = static_cast<std::uint32_t>(json.size());
    const std::uint8_t jsonType[4] = {'J', 'S', 'O', 'N'};
    glb.push_back((jsonLen >> 24) & 0xFF);
    glb.push_back((jsonLen >> 16) & 0xFF);
    glb.push_back((jsonLen >> 8) & 0xFF);
    glb.push_back(jsonLen & 0xFF);
    glb.insert(glb.end(), jsonType, jsonType + 4);
    glb.insert(glb.end(), json.begin(), json.end());
    // Pad JSON to 4-byte boundary.
    while (glb.size() % 4 != 0) glb.push_back(0x20);

    // BIN chunk.
    std::uint32_t binLen = static_cast<std::uint32_t>(bin.size());
    const std::uint8_t binType[4] = {'B', 'I', 'N', '\0'};
    glb.push_back((binLen >> 24) & 0xFF);
    glb.push_back((binLen >> 16) & 0xFF);
    glb.push_back((binLen >> 8) & 0xFF);
    glb.push_back(binLen & 0xFF);
    glb.insert(glb.end(), binType, binType + 4);
    glb.insert(glb.end(), bin.begin(), bin.end());

    // Update total length in header.
    std::uint32_t totalLen = static_cast<std::uint32_t>(glb.size());
    glb[8] = (totalLen >> 24) & 0xFF;
    glb[9] = (totalLen >> 16) & 0xFF;
    glb[10] = (totalLen >> 8) & 0xFF;
    glb[11] = totalLen & 0xFF;

    return glb;
}

int main() {
    std::printf("=== Audio + GLTF Port Tests ===\n");

    // ===== AudioDecoder — format detection =====
    std::printf("\n-- AudioDecoder: Format Detection --\n");
    {
        // WAV: "RIFF....WAVE"
        std::vector<std::uint8_t> wav = makeWAV(44100, 1, 16, 100);
        CHECK(fm::AudioDecoder::detectFormat(wav.data(), wav.size()) ==
              fm::AudioDecoder::WAV);
    }
    {
        // MP3: ID3 tag.
        std::vector<std::uint8_t> mp3 = {'I', 'D', '3', 0, 0, 0, 0, 0, 0, 0};
        CHECK(fm::AudioDecoder::detectFormat(mp3.data(), mp3.size()) ==
              fm::AudioDecoder::MP3);
    }
    {
        // MP3: frame sync.
        std::vector<std::uint8_t> mp3 = {0xFF, 0xFB, 0x90, 0x00};
        CHECK(fm::AudioDecoder::detectFormat(mp3.data(), mp3.size()) ==
              fm::AudioDecoder::MP3);
    }
    {
        // OGG: "OggS".
        std::vector<std::uint8_t> ogg = {'O', 'g', 'g', 'S', 0, 0, 0, 0};
        CHECK(fm::AudioDecoder::detectFormat(ogg.data(), ogg.size()) ==
              fm::AudioDecoder::OGG);
    }
    {
        // FLAC: "fLaC".
        std::vector<std::uint8_t> flac = {'f', 'L', 'a', 'C', 0, 0, 0, 0};
        CHECK(fm::AudioDecoder::detectFormat(flac.data(), flac.size()) ==
              fm::AudioDecoder::FLAC);
    }
    {
        // AIFF: "FORM....AIFF".
        std::vector<std::uint8_t> aiff(16, 0);
        aiff[0] = 'F'; aiff[1] = 'O'; aiff[2] = 'R'; aiff[3] = 'M';
        aiff[8] = 'A'; aiff[9] = 'I'; aiff[10] = 'F'; aiff[11] = 'F';
        CHECK(fm::AudioDecoder::detectFormat(aiff.data(), aiff.size()) ==
              fm::AudioDecoder::AIFF);
    }
    {
        // Unknown.
        std::vector<std::uint8_t> unknown = {0x00, 0x01, 0x02, 0x03};
        CHECK(fm::AudioDecoder::detectFormat(unknown.data(), unknown.size()) ==
              fm::AudioDecoder::Unknown);
    }
    {
        // Null.
        CHECK(fm::AudioDecoder::detectFormat(nullptr, 0) ==
              fm::AudioDecoder::Unknown);
    }

    // ===== AudioDecoder — WAV =====
    std::printf("\n-- AudioDecoder: WAV --\n");
    {
        auto wav = makeWAV(44100, 1, 16, 4410);  // 0.1 seconds
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(wav.data(), wav.size(), audio);
        CHECK(ok);
        CHECK(audio.sampleRate == 44100);
        CHECK(audio.channels == 1);
        CHECK_NEAR(audio.duration, 0.1f, 0.001f);
        CHECK(audio.frames() == 4410);
        // Verify samples are non-zero (sine wave).
        bool hasSignal = false;
        for (std::size_t i = 0; i < audio.samples.size(); ++i) {
            if (audio.samples[i] != 0) { hasSignal = true; break; }
        }
        CHECK(hasSignal);
    }
    {
        // 16-bit stereo.
        auto wav = makeWAV(48000, 2, 16, 9600);  // 0.1 seconds
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(wav.data(), wav.size(), audio);
        CHECK(ok);
        CHECK(audio.sampleRate == 48000);
        CHECK(audio.channels == 2);
        CHECK(audio.frames() == 9600);
    }
    {
        // 8-bit.
        auto wav = makeWAV(22050, 1, 8, 2205);
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(wav.data(), wav.size(), audio);
        CHECK(ok);
        CHECK(audio.sampleRate == 22050);
        CHECK(audio.channels == 1);
    }

    // ===== AudioDecoder — MP3 / Ogg Vorbis / FLAC (genuine files) =====
    // The same 440 Hz, 22050 Hz mono, 4410-frame tone from real encoders
    // (tests/audio_codec_fixtures.inc, tools/gen_audio_fixtures.py). A decoder
    // passes only if it returns the real signal; silence or garbage fails.
    std::printf("\n-- AudioDecoder: MP3 (genuine MPEG-2 Layer III) --\n");
    checkGenuineTone(k_audioMp3, sizeof k_audioMp3, fm::AudioDecoder::MP3, true);
    std::printf("\n-- AudioDecoder: OGG (genuine Ogg Vorbis) --\n");
    checkGenuineTone(k_audioOgg, sizeof k_audioOgg, fm::AudioDecoder::OGG, false);
    std::printf("\n-- AudioDecoder: FLAC (genuine FLAC) --\n");
    checkGenuineTone(k_audioFlac, sizeof k_audioFlac, fm::AudioDecoder::FLAC, false);

    // ===== Compressed audio: stereo 44100 Hz (left 440 Hz @0.5, right 660 Hz @0.3) =====
    std::printf("\n-- AudioDecoder: stereo 44100 Hz (MP3 / Ogg Vorbis / FLAC) --\n");
    for (int k = 3; k < 6; ++k) {
        const Fixture& f = kCompressed[k];
        fm::AudioData a;
        std::string why;
        const bool ok = fm::AudioDecoder::decodeMemory(f.data, f.size, a, {}, &why);
        CHECK(ok);
        if (!ok) { std::printf("  %s: %s\n", f.name, why.c_str()); continue; }
        CHECK(a.sampleRate == 44100);
        CHECK(a.channels == 2);
        CHECK(a.frames() == 4410);
        CHECK(a.samples.size() == std::size_t(a.frames()) * 2);
        CHECK_NEAR(a.duration, 0.1f, 0.001f);
        float lhz, lpk, rhz, rpk;
        channelTone(a, 0, lhz, lpk);
        channelTone(a, 1, rhz, rpk);
        std::printf("  %s: %d Hz, %d ch, %d frames, L %.1f Hz peak %.3f, R %.1f Hz peak %.3f\n",
                    f.name, a.sampleRate, a.channels, a.frames(), lhz, lpk, rhz, rpk);
        CHECK_NEAR(lhz, 440.0f, 15.0f);
        CHECK_NEAR(lpk, 0.5f, 0.08f);
        CHECK_NEAR(rhz, 660.0f, 15.0f);
        CHECK_NEAR(rpk, 0.3f, 0.08f);
    }

    // ===== Unsupported: genuine Ogg Opus is detected as Ogg and rejected with a reason =====
    std::printf("\n-- AudioDecoder: Ogg Opus (unsupported, must fail honestly) --\n");
    {
        fm::AudioData a;
        std::string why;
        CHECK(fm::AudioDecoder::detectFormat(k_audioOpus, sizeof k_audioOpus) == fm::AudioDecoder::OGG);
        CHECK(!fm::AudioDecoder::decodeMemory(k_audioOpus, sizeof k_audioOpus, a, {}, &why));
        CHECK(contains(why, "Opus"));
        CHECK(a.samples.empty() && a.channels == 0 && a.sampleRate == 0);
        std::printf("  rejected: %s\n", why.c_str());
    }

    // ===== Truncated files are rejected (and leave the output untouched) =====
    std::printf("\n-- AudioDecoder: truncated MP3 / Ogg / FLAC --\n");
    for (const Fixture& f : kCompressed) {
        for (std::size_t cut : {f.size / 2, f.size * 9 / 10, f.size - 1}) {
            fm::AudioData a;
            std::string why;
            const bool ok = fm::AudioDecoder::decodeMemory(f.data, cut, a, {}, &why);
            CHECK(!ok);
            CHECK(!why.empty());
            CHECK(a.samples.empty() && a.channels == 0 && a.sampleRate == 0);
            if (ok) std::printf("  FAIL: %s cut to %zu of %zu bytes decoded %d frames\n", f.name, cut, f.size, a.frames());
            if (cut == f.size - 1) std::printf("  %s, last byte removed: %s\n", f.name, why.c_str());
        }
    }
    {
        // Ogg cut exactly at a page boundary: every page is complete, but the
        // end-of-stream page is missing.
        std::size_t lastPage = 0;
        for (std::size_t i = 4; i + 4 <= sizeof k_audioOgg; ++i)
            if (std::memcmp(k_audioOgg + i, "OggS", 4) == 0) lastPage = i;
        CHECK(lastPage > 0);
        fm::AudioData a;
        std::string why;
        CHECK(!fm::AudioDecoder::decodeMemory(k_audioOgg, lastPage, a, {}, &why));
        CHECK(contains(why, "end-of-stream"));
        std::printf("  Ogg cut at the last page boundary (%zu bytes): %s\n", lastPage, why.c_str());
    }

    // ===== Malformed headers =====
    std::printf("\n-- AudioDecoder: malformed headers --\n");
    {
        const std::vector<std::vector<std::uint8_t>> bad = {
            {'f', 'L', 'a', 'C', 0, 0, 0, 34, 1, 2, 3},                 // STREAMINFO cut short
            {'f', 'L', 'a', 'C', 0x7F, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0},    // bogus metadata block
            {'O', 'g', 'g', 'S', 0, 2, 0, 0, 0, 0, 0, 0, 0, 0},          // page header cut short
            {0xFF, 0xFB, 0x90, 0x00, 0, 0, 0, 0, 0, 0, 0, 0},            // lone MP3 header, no frame
            {'I', 'D', '3', 4, 0, 0, 0x7F, 0x7F, 0x7F, 0x7F, 0, 0},      // ID3 tag larger than the file
        };
        for (const auto& b : bad) {
            fm::AudioData a;
            std::string why;
            CHECK(!fm::AudioDecoder::decodeMemory(b.data(), b.size(), a, {}, &why));
            CHECK(!why.empty());
            std::printf("  rejected: %s\n", why.c_str());
        }
    }

    // ===== Limits =====
    std::printf("\n-- AudioDecoder: limits --\n");
    {
        fm::AudioData a;
        std::string why;
        fm::AudioDecodeLimits lim;
        lim.maxOutputSamples = 4409;  // the mono files decode to exactly 4410 samples
        for (int k = 0; k < 3; ++k) {
            why.clear();
            CHECK(!fm::AudioDecoder::decodeMemory(kCompressed[k].data, kCompressed[k].size, a, lim, &why));
            CHECK(contains(why, "exceeds the limit"));
        }
        std::printf("  output cap 4409 samples: %s\n", why.c_str());
        lim.maxOutputSamples = 4410;
        for (int k = 0; k < 3; ++k)
            CHECK(fm::AudioDecoder::decodeMemory(kCompressed[k].data, kCompressed[k].size, a, lim, nullptr));

        fm::AudioDecodeLimits mem;
        mem.maxCodecMemoryBytes = 2048;
        for (int k = 0; k < 3; ++k) {
            why.clear();
            CHECK(!fm::AudioDecoder::decodeMemory(kCompressed[k].data, kCompressed[k].size, a, mem, &why));
            CHECK(contains(why, "memory limit"));
            std::printf("  codec memory 2048 B, %s: %s\n", kCompressed[k].name, why.c_str());
        }

        fm::AudioDecodeLimits mono;
        mono.maxChannels = 1;
        for (int k = 3; k < 6; ++k) {
            why.clear();
            CHECK(!fm::AudioDecoder::decodeMemory(kCompressed[k].data, kCompressed[k].size, a, mono, &why));
            CHECK(contains(why, "channel count 2"));
        }
        std::printf("  maxChannels 1 on stereo: %s\n", why.c_str());

        fm::AudioDecodeLimits rate;
        rate.maxSampleRate = 22049;
        why.clear();
        CHECK(!fm::AudioDecoder::decodeMemory(k_audioFlac, sizeof k_audioFlac, a, rate, &why));
        CHECK(contains(why, "sample rate 22050"));

        fm::AudioDecodeLimits in;
        in.maxInputBytes = 100;
        why.clear();
        CHECK(!fm::AudioDecoder::decodeMemory(k_audioMp3, sizeof k_audioMp3, a, in, &why));
        CHECK(contains(why, "limit"));
        std::printf("  input cap 100 B: %s\n", why.c_str());
    }

    // ===== Mutation fuzz (run under ASan/UBSan in CMake): never crash, and any
    // accepted output is self-consistent. The first 4 bytes (the magic) are kept so
    // the input reaches the codec. FM_FUZZ_ITERS / FM_FUZZ_SEED override the
    // iteration count / seed.
    std::printf("\n-- AudioDecoder: mutation fuzz --\n");
    {
        int iters = 3000;
        if (const char* e = std::getenv("FM_FUZZ_ITERS")) iters = std::max(1, std::atoi(e));
        std::uint32_t rng = 0x1234567u;
        if (const char* e = std::getenv("FM_FUZZ_SEED")) rng = std::uint32_t(std::strtoul(e, nullptr, 10));
        auto next = [&rng]() { rng = rng * 1664525u + 1013904223u; return rng >> 8; };
        int accepted = 0, rejected = 0, inconsistent = 0;
        for (int it = 0; it < iters; ++it) {
            const Fixture& f = kCompressed[next() % 6];
            std::vector<std::uint8_t> buf(f.data, f.data + f.size);
            switch (next() % 3) {
                case 0: {  // flip 1..16 bytes
                    const int n = 1 + int(next() % 16);
                    for (int i = 0; i < n; ++i) buf[4 + next() % (buf.size() - 4)] ^= std::uint8_t(1 + next() % 255);
                    break;
                }
                case 1:  // truncate
                    buf.resize(4 + next() % (buf.size() - 4));
                    break;
                default: {  // overwrite a run with random bytes
                    const std::size_t at = 4 + next() % (buf.size() - 4);
                    const std::size_t len = std::min<std::size_t>(1 + next() % 64, buf.size() - at);
                    for (std::size_t i = 0; i < len; ++i) buf[at + i] = std::uint8_t(next());
                    break;
                }
            }
            fm::AudioData a;
            std::string why;
            if (fm::AudioDecoder::decodeMemory(buf.data(), buf.size(), a, {}, &why)) {
                ++accepted;
                const bool sane = a.channels >= 1 && a.channels <= 8 && a.sampleRate >= 1000 &&
                                  a.sampleRate <= 384000 && !a.samples.empty() &&
                                  a.samples.size() % std::size_t(a.channels) == 0;
                if (!sane) ++inconsistent;
            } else {
                ++rejected;
                if (why.empty()) ++inconsistent;
            }
        }
        std::printf("  %d mutated inputs: %d rejected, %d accepted, %d inconsistent\n", iters, rejected, accepted, inconsistent);
        CHECK(inconsistent == 0);
        CHECK(rejected > 0);
    }

    // ===== AudioDecoder — AIFF, built by hand (COMM: channels, numSampleFrames, sampleSize, rate) =====
    std::printf("\n-- AudioDecoder: AIFF (hand-built) --\n");
    {
        std::vector<std::uint8_t> aiff = {'F', 'O', 'R', 'M', 0, 0, 0, 0, 'A', 'I', 'F', 'F',
                                          'C', 'O', 'M', 'M', 0, 0, 0, 18,
                                          0, 1,              // channels
                                          0, 0, 0, 100,      // numSampleFrames
                                          0, 16,             // sampleSize
                                          // 44100 as 80-bit extended: exponent 16383+15, mantissa 0xAC44 << 48
                                          0x40, 0x0E, 0xAC, 0x44, 0, 0, 0, 0, 0, 0,
                                          'S', 'S', 'N', 'D', 0, 0, 0, 208, 0, 0, 0, 0, 0, 0, 0, 0};
        for (int i = 0; i < 100; ++i) { const std::int16_t v = std::int16_t(i * 300 - 15000); aiff.push_back(std::uint8_t(v >> 8)); aiff.push_back(std::uint8_t(v)); }
        fm::AudioData audio;
        std::string why;
        CHECK(fm::AudioDecoder::decodeMemory(aiff.data(), aiff.size(), audio, {}, &why));
        CHECK(audio.channels == 1 && audio.sampleRate == 44100 && audio.frames() == 100);
        CHECK(audio.samples.size() == 100 && audio.samples[0] == -15000 && audio.samples[99] == 99 * 300 - 15000);
        std::printf("  44100 Hz, 1 ch, 100 frames, big-endian samples read correctly\n");
    }

    // ===== AudioDecoder — genuine WAV / AIFF / AIFF-C / CAF / VOC (libsndfile) =====
    // Each decodable file must match libsndfile's int16 read-back bit for bit; each
    // file in an encoding FM does not implement must be rejected with a reason.
    std::printf("\n-- AudioDecoder: genuine PCM containers vs libsndfile --\n");
    {
        auto fnv = [](const std::vector<std::int16_t>& v) {
            std::uint64_t h = 0xCBF29CE484222325ull;
            for (std::int16_t s : v)
                for (int b = 0; b < 2; ++b) { h ^= std::uint8_t(std::uint16_t(s) >> (8 * b)); h *= 0x100000001B3ull; }
            return h;
        };
        for (const PcmFixture& f : kPcmFixtures) {
            fm::AudioData a;
            std::string why;
            const bool ok = fm::AudioDecoder::decodeMemory(f.data, f.size, a, {}, &why);
            if (f.decodable) {
                CHECK(ok);
                CHECK(a.sampleRate == f.sampleRate && a.channels == f.channels && a.frames() == f.frames);
                const bool exact = ok && fnv(a.samples) == f.int16Fnv1a64;
                CHECK(exact);
                std::printf("  %-15s %d Hz, %d ch, %d frames, %s\n", f.name, a.sampleRate, a.channels, a.frames(),
                            exact ? "bit-exact vs libsndfile" : why.empty() ? "MISMATCH" : why.c_str());
            } else {
                CHECK(!ok);
                CHECK(contains(why, "unsupported"));
                std::printf("  %-15s rejected: %s\n", f.name, why.c_str());
            }
        }
    }

    std::printf("\n-- AudioDecoder: truncated / malformed PCM containers --\n");
    {
        auto reject = [](const std::vector<std::uint8_t>& v, const char* label, const char* expect) {
            fm::AudioData a;
            a.sampleRate = 12345;
            std::string why;
            const bool ok = fm::AudioDecoder::decodeMemory(v.data(), v.size(), a, {}, &why);
            CHECK(!ok);
            CHECK(contains(why, expect));
            CHECK(a.sampleRate == 12345 && a.samples.empty());  // untouched on failure
            std::printf("  %-34s %s\n", label, why.c_str());
        };
        auto bytes = [](const std::uint8_t* d, std::size_t n) { return std::vector<std::uint8_t>(d, d + n); };

        // Cut 10 bytes from the end: inside the audio of every fixture.
        for (const PcmFixture& f : kPcmFixtures) {
            if (!f.decodable) continue;
            auto v = bytes(f.data, f.size - 10);
            std::string label = std::string(f.name) + ", 10 bytes cut";
            reject(v, label.c_str(), "truncated");
        }

        auto w = bytes(k_pcmWav24, sizeof k_pcmWav24);          // fmt at 12, data chunk at 36
        auto t = w; t[32] = 5;                                  reject(t, "WAV block align 5 (6 expected)", "block align");
        t = w; t[16] = 12;                                      reject(t, "WAV fmt chunk size 12", "fmt chunk");
        t = w; t[22] = 0;                                       reject(t, "WAV 0 channels", "channel count 0");
        t = w; t[34] = 12;                                      reject(t, "WAV 12-bit PCM", "bit depth 12");
        t = w; t[20] = 0xFE; t[21] = 0xFF;                      reject(t, "WAV EXTENSIBLE in a 16-byte fmt", "EXTENSIBLE");
        t = w; t[24] = 0; t[25] = 0; t[26] = 0; t[27] = 0;     reject(t, "WAV sample rate 0", "sample rate 0");
        t = w; t[40] = 0xFF; t[41] = 0xFF;                      reject(t, "WAV data size > file", "data chunk is truncated");
        t = w; t[36] = 'x';                                     reject(t, "WAV without data chunk", "no data chunk");

        auto f8 = bytes(k_pcmAiff16, sizeof k_pcmAiff16);       // COMM at 12 (body 20), SSND at 38 (body 46)
        t = f8; t[19] = 10;                                     reject(t, "AIFF COMM size 10", "COMM");
        t = f8; t[26] = 0; t[27] = 0;                           reject(t, "AIFF sample size 0", "sample size 0");
        t = f8; t[26] = 0; t[27] = 40;                          reject(t, "AIFF sample size 40", "sample size 40");
        t = f8; t[28] = 0x7F; t[29] = 0xFF;                     reject(t, "AIFF sample rate NaN/Inf", "sample rate");
        t = f8; t[46] = 0x7F;                                   reject(t, "AIFF SSND offset past the chunk", "offset");
        t = f8; t[24] = 0x10;                                   reject(t, "AIFF frames > SSND data", "truncated");
        t = f8; t[20] = 0; t[21] = 9;                           reject(t, "AIFF 9 channels", "channel count 9");

        auto c = bytes(k_pcmCaf16, sizeof k_pcmCaf16);          // desc chunk body at 20
        t = c; t[5] = 2;                                        reject(t, "CAF version 2", "version 2");
        t = c; t[19] = 16;                                      reject(t, "CAF desc size 16", "desc");
        t = c; t[39] = 5;                                       reject(t, "CAF bytesPerPacket 5 (4 expected)", "packet layout");
        t = c; t[12] = 0xFF; t[19] = 0xFE;                      reject(t, "CAF negative chunk size", "chunk size");
        t = c; std::memcpy(&t[28], "aac ", 4);                  reject(t, "CAF AAC", "unsupported format 'aac '");

        auto o = bytes(k_pcmVoc16, sizeof k_pcmVoc16);          // header 26 bytes, type-9 block at 26
        t = o; t[24] ^= 1;                                      reject(t, "VOC header checksum", "checksum");
        t = o; t[20] = 10;                                      reject(t, "VOC header size 10", "header size");
        t = o; t[26] = 0x42;                                    reject(t, "VOC block type 0x42", "unknown block type 66");
        t = o; t[29] = 0x7F;                                    reject(t, "VOC block size > file", "truncated");
        t = o; t.pop_back();                                    // drop the terminator, append a 44100 Hz block
        for (std::uint8_t b : {9, 16, 0, 0, 0x44, 0xAC, 0, 0, 16, 2, 4, 0, 0, 0, 0, 0, 1, 0, 2, 0, 0}) t.push_back(b);
        reject(t, "VOC rate change 22050 -> 44100", "changes mid-file");
        // The pre-2027 detector expected 0x1A before the text; such bytes are not VOC.
        std::vector<std::uint8_t> old = {0x1A, 0, 0, 0};
        for (char ch : std::string("Creative Voice File")) old.push_back(std::uint8_t(ch));
        old.resize(64, 0);
        CHECK(fm::AudioDecoder::detectFormat(old.data(), old.size()) == fm::AudioDecoder::Unknown);
        CHECK(fm::AudioDecoder::detectFormat(o.data(), o.size()) == fm::AudioDecoder::VOC);

        fm::AudioDecodeLimits mono;
        mono.maxChannels = 1;
        for (const unsigned char* d : {k_pcmWav24, k_pcmAiff16, k_pcmCaf16, k_pcmVoc16}) {
            const PcmFixture* f = nullptr;
            for (const PcmFixture& x : kPcmFixtures) if (x.data == d) f = &x;
            fm::AudioData a;
            std::string why;
            CHECK(!fm::AudioDecoder::decodeMemory(f->data, f->size, a, mono, &why));
            CHECK(contains(why, "channel count 2"));
        }
        fm::AudioDecodeLimits small;
        small.maxOutputSamples = 441;
        for (const PcmFixture& f : kPcmFixtures) {
            if (!f.decodable || f.channels != 2) continue;
            fm::AudioData a;
            std::string why;
            CHECK(!fm::AudioDecoder::decodeMemory(f.data, f.size, a, small, &why));
            CHECK(contains(why, "exceeds the limit of 441"));
        }
        std::printf("  maxChannels 1 and maxOutputSamples 441 enforced for WAV / AIFF / CAF / VOC\n");
    }

    std::printf("\n-- AudioDecoder: PCM container mutation fuzz --\n");
    {
        int iters = 3000;
        if (const char* e = std::getenv("FM_FUZZ_ITERS")) iters = std::max(1, std::atoi(e));
        std::uint32_t rng = 0x7654321u;
        if (const char* e = std::getenv("FM_FUZZ_SEED")) rng = std::uint32_t(std::strtoul(e, nullptr, 10)) ^ 0x5A5A5A5Au;
        auto next = [&rng]() { rng = rng * 1664525u + 1013904223u; return rng >> 8; };
        const std::size_t n = sizeof kPcmFixtures / sizeof kPcmFixtures[0];
        int accepted = 0, rejected = 0, inconsistent = 0;
        for (int it = 0; it < iters; ++it) {
            const PcmFixture& f = kPcmFixtures[next() % n];
            const std::size_t keep = f.data[0] == 'C' && f.data[1] == 'r' ? 20 : f.data[0] == 'c' ? 4 : 12;  // magic
            std::vector<std::uint8_t> buf(f.data, f.data + f.size);
            switch (next() % 3) {
                case 0: { const int k = 1 + int(next() % 16); for (int i = 0; i < k; ++i) buf[keep + next() % (buf.size() - keep)] ^= std::uint8_t(1 + next() % 255); break; }
                case 1: buf.resize(keep + next() % (buf.size() - keep)); break;
                default: {
                    const std::size_t at = keep + next() % (buf.size() - keep);
                    const std::size_t len = std::min<std::size_t>(1 + next() % 64, buf.size() - at);
                    for (std::size_t i = 0; i < len; ++i) buf[at + i] = std::uint8_t(next());
                    break;
                }
            }
            fm::AudioData a;
            std::string why;
            if (fm::AudioDecoder::decodeMemory(buf.data(), buf.size(), a, {}, &why)) {
                ++accepted;
                const bool sane = a.channels >= 1 && a.channels <= 8 && a.sampleRate >= 1000 && a.sampleRate <= 384000 &&
                                  !a.samples.empty() && a.samples.size() % std::size_t(a.channels) == 0 &&
                                  a.samples.size() <= buf.size() + std::size_t(65536) * 8 * 4;  // no audio beyond the input (+ VOC silence blocks)
                if (!sane) ++inconsistent;
            } else {
                ++rejected;
                if (why.empty()) ++inconsistent;
            }
        }
        std::printf("  %d mutated inputs: %d rejected, %d accepted, %d inconsistent\n", iters, rejected, accepted, inconsistent);
        CHECK(inconsistent == 0);
        CHECK(rejected > 0 && accepted > 0);
    }

    // ===== GLTFLoader — GLB =====
    std::printf("\n-- GLTFLoader: GLB --\n");
    {
        auto glb = makeGLB();
        fm::GLTFModel model;
        bool ok = fm::GLTFLoader::loadMemory(glb.data(), glb.size(), "", model);
        CHECK(ok);
        CHECK(!model.meshes.empty());
        CHECK(model.meshes.size() == 1);

        const auto& mesh = model.meshes[0];
        CHECK(mesh.vertices.size() == 3);
        CHECK(mesh.indices.size() == 3);

        // Check positions.
        CHECK_NEAR(mesh.vertices[0].position[0], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[0].position[1], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[0].position[2], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].position[0], 1.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].position[1], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].position[2], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].position[0], 0.5f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].position[1], 1.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].position[2], 0.0f, 0.001f);

        // Check normals.
        CHECK_NEAR(mesh.vertices[0].normal[2], 1.0f, 0.001f);

        // Check UVs.
        CHECK_NEAR(mesh.vertices[0].uv[0], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].uv[0], 1.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].uv[1], 1.0f, 0.001f);

        // Check indices.
        CHECK(mesh.indices[0] == 0);
        CHECK(mesh.indices[1] == 1);
        CHECK(mesh.indices[2] == 2);

        // Check nodes.
        CHECK(model.nodes.size() == 1);
        CHECK(model.nodes[0].mesh == 0);
        CHECK(model.nodes[0].name == "Triangle");

        // Check material.
        CHECK(model.materials.size() == 1);
        CHECK_NEAR(model.materials[0].baseColor[0], 1.0f, 0.001f);
        CHECK_NEAR(model.materials[0].baseColor[1], 0.5f, 0.001f);
        CHECK_NEAR(model.materials[0].metallic, 0.5f, 0.001f);
        CHECK_NEAR(model.materials[0].roughness, 0.8f, 0.001f);

        // Check AABB.
        CHECK_NEAR(model.aabbMin[0], 0.0f, 0.001f);
        CHECK_NEAR(model.aabbMin[1], 0.0f, 0.001f);
        CHECK_NEAR(model.aabbMax[0], 1.0f, 0.001f);
        CHECK_NEAR(model.aabbMax[1], 1.0f, 0.001f);
    }

    // ===== GLTFLoader — base64 decode =====
    std::printf("\n-- GLTFLoader: Base64 --\n");
    {
        std::vector<std::uint8_t> out;
        // "Hello" = 48 65 6C 6C 6F
        bool ok = fm::GLTFLoader::decodeBase64("SGVsbG8=", out);
        CHECK(ok);
        CHECK(out.size() == 5);
        CHECK(out[0] == 0x48);
        CHECK(out[1] == 0x65);
        CHECK(out[2] == 0x6C);
        CHECK(out[3] == 0x6C);
        CHECK(out[4] == 0x6F);
    }
    {
        std::vector<std::uint8_t> out;
        // "FM" = 46 4D
        bool ok = fm::GLTFLoader::decodeBase64("Rk0=", out);
        CHECK(ok);
        CHECK(out.size() == 2);
        CHECK(out[0] == 0x46);
        CHECK(out[1] == 0x4D);
    }
    {
        std::vector<std::uint8_t> out;
        // Empty.
        bool ok = fm::GLTFLoader::decodeBase64("", out);
        CHECK(ok);
        CHECK(out.empty());
    }

    // ===== GLTFLoader — invalid input =====
    std::printf("\n-- GLTFLoader: Error Handling --\n");
    {
        std::vector<std::uint8_t> notGLB = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05};
        fm::GLTFModel model;
        CHECK(!fm::GLTFLoader::loadMemory(notGLB.data(), notGLB.size(), "", model));
    }
    {
        // GLB with wrong magic.
        std::vector<std::uint8_t> badGLB(20, 0);
        fm::GLTFModel model;
        CHECK(!fm::GLTFLoader::loadMemory(badGLB.data(), badGLB.size(), "", model));
    }
    {
        // Null.
        fm::GLTFModel model;
        CHECK(!fm::GLTFLoader::loadMemory(nullptr, 0, "", model));
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
