#pragma once
// FM Engine — WAV audio loader (Step 21 audio gap-fill).
//
// Decodes a WAV file (RIFF/WAVE, PCM or IEEE-float) into an `AudioClip`
// holding normalized float PCM. Written from scratch — no external audio
// library — so it is dependency-free and works on every platform. The
// engine accepts decoded PCM via `AudioClip`; this loader is the bridge
// from real audio assets to that pipeline.
//
// Supported: PCM 8/16/24/32-bit and IEEE 32-bit float, mono or stereo,
// any sample rate. Output is always normalized float [-1, 1], interleaved.

#include "Audio.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace fm {

// Small little-endian readers (kept here to avoid pulling in extra headers).
inline std::uint16_t readU16LE(const std::vector<std::uint8_t>& d, std::size_t i) {
    return static_cast<std::uint16_t>(d[i]) |
           (static_cast<std::uint16_t>(d[i + 1]) << 8);
}
inline std::uint32_t readU32LE(const std::vector<std::uint8_t>& d, std::size_t i) {
    return static_cast<std::uint32_t>(d[i]) |
           (static_cast<std::uint32_t>(d[i + 1]) << 8) |
           (static_cast<std::uint32_t>(d[i + 2]) << 16) |
           (static_cast<std::uint32_t>(d[i + 3]) << 24);
}

// Decode WAV bytes into a clip. Returns true on success and fills `out`
// with name, format, and normalized interleaved PCM. On failure returns
// false and leaves `out` unchanged.
inline bool loadWav(const std::vector<std::uint8_t>& data, AudioClip& out) {
    constexpr std::size_t kHeader = 12; // RIFF + size + WAVE
    if (data.size() < kHeader) return false;

    // RIFF....WAVE
    if (std::memcmp(data.data(), "RIFF", 4) != 0) return false;
    if (std::memcmp(data.data() + 8, "WAVE", 4) != 0) return false;

    // Walk the chunks to find "fmt " and "data".
    std::size_t pos = kHeader;
    std::uint16_t audioFormat = 0;
    std::uint16_t channels = 0;
    std::uint32_t sampleRate = 0;
    std::uint16_t bitsPerSample = 0;
    const std::uint8_t* dataPtr = nullptr;
    std::uint32_t dataSize = 0;

    while (pos + 8 <= data.size()) {
        const char* id = reinterpret_cast<const char*>(data.data() + pos);
        std::uint32_t size = readU32LE(data, pos + 4);
        std::size_t body = pos + 8;

        if (std::memcmp(id, "fmt ", 4) == 0) {
            if (size < 16 || body + 16 > data.size()) return false;
            audioFormat   = readU16LE(data, body + 0);
            channels      = readU16LE(data, body + 2);
            sampleRate    = readU32LE(data, body + 4);
            // byteRate/blockAlign at +8/+12 are not needed for decoding.
            bitsPerSample = readU16LE(data, body + 14);
        } else if (std::memcmp(id, "data", 4) == 0) {
            dataPtr = data.data() + body;
            dataSize = size;
            if (body + dataSize > data.size())
                dataSize = static_cast<std::uint32_t>(data.size() - body);
        }

        // Chunks are word-aligned (pad to even).
        pos = body + size + (size & 1);
    }

    if (audioFormat == 0 || channels == 0 || sampleRate == 0 ||
        bitsPerSample == 0 || dataPtr == nullptr || dataSize == 0)
        return false;

    // Only PCM (1) and IEEE float (3) are supported.
    if (audioFormat != 1 && audioFormat != 3) return false;

    const std::uint32_t bytesPerSample = bitsPerSample / 8;
    if (bytesPerSample == 0) return false;

    // Number of complete frames (a frame = one sample per channel).
    const std::uint64_t totalFrames =
        static_cast<std::uint64_t>(dataSize) / bytesPerSample;
    const std::uint64_t frameCount = totalFrames / channels;
    if (frameCount == 0) return false;

    std::vector<float> samples(frameCount * channels, 0.0f);
    for (std::uint64_t f = 0; f < frameCount; ++f) {
        for (int c = 0; c < channels; ++c) {
            const std::uint8_t* p =
                dataPtr + static_cast<std::size_t>((f * channels + c) *
                                                   bytesPerSample);
            float v = 0.0f;
            if (audioFormat == 3) {
                // IEEE 32-bit float.
                if (bitsPerSample == 32) {
                    std::uint32_t u;
                    std::memcpy(&u, p, 4);
                    float fv;
                    std::memcpy(&fv, &u, 4);
                    v = fv;
                } else {
                    return false; // unsupported float width
                }
            } else {
                // Integer PCM: scale to [-1, 1] by the signed range.
                if (bitsPerSample == 8) {
                    v = (static_cast<int>(p[0]) - 128) / 128.0f;
                } else if (bitsPerSample == 16) {
                    std::int16_t s;
                    std::memcpy(&s, p, 2);
                    v = static_cast<float>(s) / 32768.0f;
                } else if (bitsPerSample == 24) {
                    std::int32_t s = (static_cast<std::int32_t>(p[0])) |
                                     (static_cast<std::int32_t>(p[1]) << 8) |
                                     (static_cast<std::int32_t>(p[2]) << 16);
                    if (s & 0x800000) s |= ~0xFFFFFF; // sign-extend
                    v = static_cast<float>(s) / 8388608.0f;
                } else if (bitsPerSample == 32) {
                    std::int32_t s;
                    std::memcpy(&s, p, 4);
                    v = static_cast<float>(s) / 2147483648.0f;
                } else {
                    return false; // unsupported PCM width
                }
            }
            // Clamp defensively (corrupt data can overshoot).
            if (v < -1.0f) v = -1.0f;
            if (v > 1.0f) v = 1.0f;
            samples[static_cast<std::size_t>(f * channels + c)] = v;
        }
    }

    AudioFormat fmt;
    fmt.sampleRate = static_cast<int>(sampleRate);
    fmt.channels = static_cast<int>(channels);

    AudioClip clip;
    clip.setName(out.getName().empty() ? "wav" : out.getName());
    clip.setFormat(fmt);
    clip.setSamples(std::move(samples));
    out = std::move(clip);
    return true;
}

// Convenience: read a file and decode it. Uses fopen (CRT), kept minimal
// so the loader stays dependency-free. Returns false if the file cannot
// be read or is not a valid WAV.
inline bool loadWavFromFile(const std::string& path, AudioClip& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0) { std::fclose(f); return false; }

    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    std::size_t read = std::fread(data.data(), 1, data.size(), f);
    std::fclose(f);
    if (read != data.size()) return false;

    return loadWav(data, out);
}

} // namespace fm
