// ============================================================================
// FM Engine — AudioDecoder
// ----------------------------------------------------------------------------
// Decodes audio files in memory to interleaved int16 PCM (fm::AudioData).
//
// Status (verified against genuine files, tests/audio_gltf_port_test.cpp):
//   * MP3 (MPEG-1/2/2.5 Layer III): dr_mp3 v0.7.4     } compiled only in
//   * FLAC:                         dr_flac v0.13.4   } engine/audio/AudioCodecs.cpp,
//   * Ogg Vorbis:                   stb_vorbis v1.25  } which every target that calls
//                                                       decodeMemory() must link.
//     Opus and FLAC-in-Ogg are detected as Ogg and rejected with an error.
//   * Uncompressed containers, FM's own parsers here (bit-exact against
//     libsndfile's int16 read-back of genuine files, tests/audio_pcm_fixtures.inc;
//     float files against libsndfile's float read-back x 32767, rounded):
//       WAV   integer PCM 8/16/24/32-bit, IEEE float 32/64 (also EXTENSIBLE)
//       AIFF  integer PCM 1..32-bit; AIFF-C 'NONE'/'twos'/'sowt'/'fl32'/'fl64'
//       CAF   linear PCM, integer 1..32-bit or float 32/64, either byte order
//       VOC   8-bit unsigned / 16-bit signed PCM (blocks 1, 2, 3, 8, 9)
//     A-law, u-law, ADPCM, AAC, ALAC and other codecs inside them are rejected by name.
//   * RAW (headerless) is never auto-detected.
//   * Works headless (no audio device required for decoding).
// Limits (AudioDecodeLimits) cap input size, channels, sample rate, decoded
// output and decoder memory; truncated/corrupt compressed streams are rejected.
// On failure decodeMemory() returns false; nothing is fabricated.
//
// Provenance: this header previously described itself as a port of "David
// Hoskins' miniaudio (drwpow/miniaudio)". That was wrong: miniaudio is by David
// Reid (mackron/miniaudio) and no miniaudio code is in this file. The compressed
// codecs are the vendored third_party/dr_libs and third_party/stb files (see
// THIRD_PARTY_NOTICES.md).
//
// Usage:
//   fm::AudioData audio;
//   std::string why;
//   if (!fm::AudioDecoder::decodeMemory(bytes, size, audio, {}, &why)) log(why);
// ============================================================================
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace fm {

// Audio data container.
struct AudioData {
    std::vector<std::int16_t> samples;  // interleaved PCM samples (int16)
    int sampleRate = 0;
    int channels = 0;
    float duration = 0.0f;  // seconds

    // Number of frames (samples per channel).
    int frames() const {
        return channels > 0 ? static_cast<int>(samples.size()) / channels : 0;
    }
};

// Resource limits for one decode. The defaults accept any ordinary game audio
// (e.g. 64 Mi samples = 12.7 minutes of 44.1 kHz stereo) and reject hostile files.
struct AudioDecodeLimits {
    std::size_t maxInputBytes = std::size_t(512) << 20;          // compressed input
    std::uint64_t maxOutputSamples = std::uint64_t(1) << 26;     // decoded int16 samples (all channels)
    std::size_t maxCodecMemoryBytes = std::size_t(32) << 20;     // decoder-internal allocations
    int maxChannels = 8;
    int minSampleRate = 1000;
    int maxSampleRate = 384000;
};

// Compressed-format decoders, defined in engine/audio/AudioCodecs.cpp.
// On success they fill `out`; on failure `out` is untouched and `error` is set.
namespace audio_codecs {
bool decodeMP3(const std::uint8_t* data, std::size_t size, const AudioDecodeLimits& limits,
               AudioData& out, std::string& error);
bool decodeVorbis(const std::uint8_t* data, std::size_t size, const AudioDecodeLimits& limits,
                  AudioData& out, std::string& error);
bool decodeFLAC(const std::uint8_t* data, std::size_t size, const AudioDecodeLimits& limits,
                AudioData& out, std::string& error);
}  // namespace audio_codecs

class AudioDecoder {
public:
    // Decode an audio file from disk. Returns true on success.
    static bool decodeFile(const char* path, AudioData& out);

    // Decode from memory. Returns true on success.
    static bool decodeMemory(const std::uint8_t* data, std::size_t size,
                             AudioData& out);
    // Same, with explicit limits; on failure `*error` (if given) says why.
    static bool decodeMemory(const std::uint8_t* data, std::size_t size,
                             AudioData& out, const AudioDecodeLimits& limits,
                             std::string* error);

    // Format detection by magic bytes.
    static int detectFormat(const std::uint8_t* data, std::size_t size);

    enum Format {
        Unknown = 0,
        WAV,
        MP3,
        OGG,
        FLAC,
        AIFF,
        CAF,
        WMA,
        Opus,
        VOC,
        RAW,
        MOD,
    };

private:
    // On failure these leave `out` untouched and set `why`.
    static bool decodeWAV(const std::uint8_t* data, std::size_t size,
                          const AudioDecodeLimits& limits, AudioData& out, std::string& why);
    static bool decodeAIFF(const std::uint8_t* data, std::size_t size,
                           const AudioDecodeLimits& limits, AudioData& out, std::string& why);
    static bool decodeCAF(const std::uint8_t* data, std::size_t size,
                          const AudioDecodeLimits& limits, AudioData& out, std::string& why);
    static bool decodeVOC(const std::uint8_t* data, std::size_t size,
                          const AudioDecodeLimits& limits, AudioData& out, std::string& why);
    static bool decodeRAW(const std::uint8_t* data, std::size_t size,
                          AudioData& out);
};

// ============================================================================
// Format detection
// ============================================================================

inline int AudioDecoder::detectFormat(const std::uint8_t* data,
                                      std::size_t size) {
    if (!data || size < 4) return Unknown;

    // WAV: "RIFF"...."WAVE"
    if (size >= 12 && data[0] == 'R' && data[1] == 'I' &&
        data[2] == 'F' && data[3] == 'F' &&
        data[8] == 'W' && data[9] == 'A' && data[10] == 'V' &&
        data[11] == 'E')
        return WAV;

    // MP3: ID3 tag or 0xFF 0xEx/0xFx sync
    if (size >= 3 && data[0] == 'I' && data[1] == 'D' && data[2] == '3')
        return MP3;
    if (data[0] == 0xFF && (data[1] & 0xE0) == 0xE0)
        return MP3;

    // OGG: "OggS"
    if (size >= 4 && data[0] == 'O' && data[1] == 'g' &&
        data[2] == 'g' && data[3] == 'S')
        return OGG;

    // FLAC: "fLaC"
    if (size >= 4 && data[0] == 'f' && data[1] == 'L' &&
        data[2] == 'a' && data[3] == 'C')
        return FLAC;

    // AIFF / AIFF-C: "FORM"...."AIFF" or "AIFC"
    if (size >= 12 && data[0] == 'F' && data[1] == 'O' &&
        data[2] == 'R' && data[3] == 'M' &&
        data[8] == 'A' && data[9] == 'I' && data[10] == 'F' &&
        (data[11] == 'F' || data[11] == 'C'))
        return AIFF;

    // CAF: "caff"
    if (size >= 4 && data[0] == 'c' && data[1] == 'a' &&
        data[2] == 'f' && data[3] == 'f')
        return CAF;

    // VOC: "Creative Voice File" followed by 0x1A (20 bytes)
    if (size >= 20 && std::memcmp(data, "Creative Voice File\x1A", 20) == 0)
        return VOC;

    // WMA/ASF: 0x30 0x26 0xB2 0x75
    if (size >= 4 && data[0] == 0x30 && data[1] == 0x26 &&
        data[2] == 0xB2 && data[3] == 0x75)
        return WMA;

    // Opus in OGG container already detected above.
    // RAW: no header — can't detect.

    return Unknown;
}

// ============================================================================
// Dispatch
// ============================================================================

inline bool AudioDecoder::decodeFile(const char* path, AudioData& out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0 || static_cast<unsigned long>(sz) > AudioDecodeLimits{}.maxInputBytes) { std::fclose(f); return false; }

    std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz));
    std::size_t read = std::fread(buf.data(), 1, static_cast<std::size_t>(sz), f);
    std::fclose(f);
    if (read != static_cast<std::size_t>(sz)) return false;

    return decodeMemory(buf.data(), buf.size(), out);
}

inline bool AudioDecoder::decodeMemory(const std::uint8_t* data,
                                       std::size_t size, AudioData& out) {
    return decodeMemory(data, size, out, AudioDecodeLimits{}, nullptr);
}

inline bool AudioDecoder::decodeMemory(const std::uint8_t* data, std::size_t size,
                                       AudioData& out, const AudioDecodeLimits& limits,
                                       std::string* error) {
    std::string why;
    bool ok = false;
    if (!data || size < 4) {
        why = "input is empty or shorter than 4 bytes";
    } else if (size > limits.maxInputBytes) {
        why = "input is " + std::to_string(size) + " bytes, over the " +
              std::to_string(limits.maxInputBytes) + "-byte limit";
    } else {
        switch (detectFormat(data, size)) {
            case MP3:  ok = audio_codecs::decodeMP3(data, size, limits, out, why); break;
            case OGG:  ok = audio_codecs::decodeVorbis(data, size, limits, out, why); break;
            case FLAC: ok = audio_codecs::decodeFLAC(data, size, limits, out, why); break;
            case WAV:  ok = decodeWAV(data, size, limits, out, why); break;
            case AIFF: ok = decodeAIFF(data, size, limits, out, why); break;
            case CAF:  ok = decodeCAF(data, size, limits, out, why); break;
            case VOC:  ok = decodeVOC(data, size, limits, out, why); break;
            case WMA:  why = "WMA/ASF is not supported"; break;
            // RAW has no header and is never detected: decodeRAW() is only for callers
            // that already know the data is 16-bit 44.1 kHz mono PCM.
            default:   why = "unknown or unsupported audio format"; break;
        }
    }
    if (!ok && error) *error = why;
    return ok;
}

// ============================================================================
// Uncompressed containers: WAV, AIFF / AIFF-C, CAF, VOC
// ----------------------------------------------------------------------------
// Every chunk/block is checked against the input size before it is read. The
// declared layout is checked against AudioDecodeLimits, and the declared audio
// must be present: a cut-off file is rejected, not padded with silence.
// Samples are converted to int16 the way libsndfile converts them:
//   8-bit: << 8; 24-bit: >> 8; 32-bit: >> 16; float: lrint(x * 32767), clamped.
// So genuine files decode bit-identically to libsndfile's int16 read-back
// (tests/audio_pcm_fixtures.inc; for float files libsndfile's float read-back
// is the reference, because its int16 read of float data is unscaled).
// Encodings FM does not implement (A-law,
// u-law, ADPCM, ...) are rejected with their name; nothing is faked.
// ============================================================================

namespace audio_pcm {

enum class Enc { Int, UInt8, Float };

struct Layout {
    Enc enc = Enc::Int;
    int bytes = 0;            // container bytes per sample: 1..4 (Int), 1 (UInt8), 4/8 (Float)
    bool bigEndian = false;
    long long channels = 0;
    double sampleRate = 0;
    std::uint64_t frames = 0;
};

inline std::uint16_t be16(const std::uint8_t* p) { return static_cast<std::uint16_t>((p[0] << 8) | p[1]); }
inline std::uint32_t be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
}
inline std::uint64_t be64(const std::uint8_t* p) { return (static_cast<std::uint64_t>(be32(p)) << 32) | be32(p + 4); }
inline std::uint16_t le16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
inline std::uint32_t le24(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16);
}
inline std::uint32_t le32(const std::uint8_t* p) { return le24(p) | (static_cast<std::uint32_t>(p[3]) << 24); }

// "'abcd'" for a printable four-character code, otherwise "0x61626364".
inline std::string fourcc(const std::uint8_t* p) {
    bool printable = true;
    for (int i = 0; i < 4; ++i) printable = printable && p[i] >= 0x20 && p[i] < 0x7F;
    if (printable) return "'" + std::string(reinterpret_cast<const char*>(p), 4) + "'";
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%08X", static_cast<unsigned>(be32(p)));
    return buf;
}

// 80-bit IEEE 754 extended (AIFF sample rate). Returns -1 for NaN/Inf.
inline double ext80(const std::uint8_t* p) {
    const int exp = ((p[0] & 0x7F) << 8) | p[1];
    const std::uint64_t mant = be64(p + 2);
    if (exp == 0x7FFF) return -1.0;
    const double v = std::ldexp(static_cast<double>(mant), exp - 16383 - 63);
    return (p[0] & 0x80) ? -v : v;
}

inline std::int16_t floatToI16(double scaled) {
    if (!(scaled == scaled)) return 0;  // NaN
    if (scaled >= 32767.0) return 32767;
    if (scaled <= -32768.0) return -32768;
    return static_cast<std::int16_t>(std::lrint(scaled));
}

// Converts `count` interleaved samples.
inline void toInt16(const Layout& L, const std::uint8_t* p, std::size_t count, std::int16_t* dst) {
    const int n = L.bytes;
    for (std::size_t i = 0; i < count; ++i, p += n) {
        if (L.enc == Enc::UInt8) { dst[i] = static_cast<std::int16_t>((p[0] - 128) * 256); continue; }
        std::uint64_t raw = 0;  // the sample's bytes, most significant first
        for (int b = 0; b < n; ++b) raw = (raw << 8) | p[L.bigEndian ? b : n - 1 - b];
        if (L.enc == Enc::Float) {
            if (n == 4) {
                const std::uint32_t bits = static_cast<std::uint32_t>(raw);
                float f;
                std::memcpy(&f, &bits, 4);
                dst[i] = floatToI16(static_cast<double>(f * 32767.0f));  // float multiply, as libsndfile
            } else {
                double d;
                std::memcpy(&d, &raw, 8);
                dst[i] = floatToI16(d * 32767.0);
            }
            continue;
        }
        // Integer: keep the top 16 bits of the (left-justified) sample, sign-preserving.
        const int shift = (n - 2) * 8;
        const std::uint32_t top = shift >= 0 ? static_cast<std::uint32_t>(raw >> shift)
                                             : static_cast<std::uint32_t>(raw << -shift);
        dst[i] = static_cast<std::int16_t>(static_cast<std::uint16_t>(top & 0xFFFF));
    }
}

inline bool checkFormat(const char* fmt, long long channels, double rate, const AudioDecodeLimits& lim,
                        std::string& why) {
    if (channels < 1 || channels > lim.maxChannels) {
        why = std::string(fmt) + ": unsupported channel count " + std::to_string(channels) +
              " (allowed 1.." + std::to_string(lim.maxChannels) + ")";
        return false;
    }
    if (!(rate >= lim.minSampleRate - 0.5 && rate < lim.maxSampleRate + 0.5)) {
        why = std::string(fmt) + ": unsupported sample rate " +
              (rate == rate ? std::to_string(std::llround(rate < 0 ? 0 : rate > 1e12 ? 1e12 : rate)) : "NaN") + " Hz";
        return false;
    }
    return true;
}

inline std::string tooLong(const char* fmt, const AudioDecodeLimits& lim) {
    return std::string(fmt) + ": decoded audio exceeds the limit of " + std::to_string(lim.maxOutputSamples) + " samples";
}

// Validates `L` and converts its frames from `p` (`avail` bytes present) into `out`.
inline bool decode(const char* fmt, const Layout& L, const std::uint8_t* p, std::size_t avail,
                   const AudioDecodeLimits& lim, AudioData& out, std::string& why) {
    if (!checkFormat(fmt, L.channels, L.sampleRate, lim, why)) return false;
    if (L.frames == 0) { why = std::string(fmt) + ": file contains no audio frames"; return false; }
    const std::uint64_t ch = static_cast<std::uint64_t>(L.channels);
    if (L.frames > lim.maxOutputSamples / ch) { why = tooLong(fmt, lim); return false; }
    const std::uint64_t samples = L.frames * ch;
    const std::uint64_t need = samples * static_cast<std::uint64_t>(L.bytes);
    if (need > avail) {
        why = std::string(fmt) + ": file is truncated (declares " + std::to_string(L.frames) + " frames = " +
              std::to_string(need) + " bytes of audio, " + std::to_string(avail) + " present)";
        return false;
    }
    AudioData a;
    a.samples.resize(static_cast<std::size_t>(samples));
    toInt16(L, p, a.samples.size(), a.samples.data());
    a.channels = static_cast<int>(L.channels);
    a.sampleRate = static_cast<int>(std::llround(L.sampleRate));
    a.duration = static_cast<float>(static_cast<double>(L.frames) / a.sampleRate);
    out = std::move(a);
    return true;
}

}  // namespace audio_pcm

// ============================================================================
// WAV (RIFF/WAVE): integer PCM 8/16/24/32-bit and IEEE float 32/64-bit,
// plain or WAVE_FORMAT_EXTENSIBLE.
// ============================================================================

inline bool AudioDecoder::decodeWAV(const std::uint8_t* data, std::size_t size,
                                    const AudioDecodeLimits& limits, AudioData& out, std::string& why) {
    using namespace audio_pcm;
    const std::uint8_t* fmt = nullptr;
    std::uint32_t fmtSize = 0;
    const std::uint8_t* pcm = nullptr;
    std::size_t pcmSize = 0;
    std::size_t pos = 12;  // "RIFF" size "WAVE"
    while (size - pos >= 8) {
        const std::uint8_t* id = data + pos;
        const std::uint32_t csz = le32(data + pos + 4);
        pos += 8;
        const std::size_t avail = size - pos;
        if (std::memcmp(id, "fmt ", 4) == 0) {
            if (csz < 16 || csz > avail) { why = "WAV: truncated or invalid fmt chunk"; return false; }
            fmt = data + pos;
            fmtSize = csz;
        } else if (std::memcmp(id, "data", 4) == 0) {
            if (csz > avail) {
                why = "WAV: data chunk is truncated (declares " + std::to_string(csz) + " bytes, " +
                      std::to_string(avail) + " present)";
                return false;
            }
            pcm = data + pos;
            pcmSize = csz;
            if (fmt) break;
        }
        if (csz > avail) break;  // a cut-off chunk that is neither fmt nor data
        pos += csz;
        if ((csz & 1) && pos < size) ++pos;  // pad byte
    }
    if (!fmt) { why = "WAV: no fmt chunk"; return false; }
    if (!pcm) { why = "WAV: no data chunk"; return false; }

    std::uint16_t tag = le16(fmt);
    const std::uint16_t channels = le16(fmt + 2);
    const std::uint32_t rate = le32(fmt + 4);
    const std::uint16_t blockAlign = le16(fmt + 12);
    const std::uint16_t bits = le16(fmt + 14);
    if (tag == 0xFFFE) {  // WAVE_FORMAT_EXTENSIBLE: the real tag is in the sub-format GUID
        static const std::uint8_t kGuidTail[14] = {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80,
                                                   0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
        if (fmtSize < 40) { why = "WAV: truncated WAVE_FORMAT_EXTENSIBLE fmt chunk"; return false; }
        if (std::memcmp(fmt + 26, kGuidTail, 14) != 0) { why = "WAV: unsupported WAVE_FORMAT_EXTENSIBLE sub-format"; return false; }
        tag = le16(fmt + 24);
    }
    Layout L;
    if (tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) {
        L.enc = bits == 8 ? Enc::UInt8 : Enc::Int;
        L.bytes = bits / 8;
    } else if (tag == 3 && (bits == 32 || bits == 64)) {
        L.enc = Enc::Float;
        L.bytes = bits / 8;
    } else if (tag == 1 || tag == 3) {
        why = "WAV: unsupported " + std::string(tag == 1 ? "PCM" : "float") + " bit depth " + std::to_string(bits);
        return false;
    } else {
        const char* name = tag == 0x0002 ? " (MS ADPCM)" : tag == 0x0006 ? " (A-law)" : tag == 0x0007 ? " (u-law)"
                         : tag == 0x0011 ? " (IMA ADPCM)" : tag == 0x0055 ? " (MPEG Layer III)" : "";
        char hex[8];
        std::snprintf(hex, sizeof hex, "0x%04X", static_cast<unsigned>(tag));
        why = std::string("WAV: unsupported format tag ") + hex + name + " (only PCM and IEEE float are decoded)";
        return false;
    }
    L.channels = channels;
    L.sampleRate = rate;
    if (!checkFormat("WAV", L.channels, L.sampleRate, limits, why)) return false;
    if (blockAlign != channels * L.bytes) {
        why = "WAV: block align " + std::to_string(blockAlign) + " does not match " + std::to_string(channels) +
              " channels x " + std::to_string(L.bytes) + " bytes";
        return false;
    }
    L.frames = pcmSize / blockAlign;  // a trailing partial frame is not audio
    return decode("WAV", L, pcm, pcmSize, limits, out, why);
}

// ============================================================================
// AIFF (integer PCM, 1..32 bits) and AIFF-C ('NONE'/'twos' big-endian,
// 'sowt' little-endian, 'fl32'/'fl64' float). Other AIFF-C codecs are rejected.
// ============================================================================

inline bool AudioDecoder::decodeAIFF(const std::uint8_t* data, std::size_t size,
                                     const AudioDecodeLimits& limits, AudioData& out, std::string& why) {
    using namespace audio_pcm;
    const bool aifc = data[11] == 'C';
    const char* name = aifc ? "AIFF-C" : "AIFF";
    const std::uint8_t* comm = nullptr;
    const std::uint8_t* ssnd = nullptr;
    std::uint32_t ssndSize = 0;
    std::size_t pos = 12;  // "FORM" size "AIFF"/"AIFC"
    while (size - pos >= 8) {
        const std::uint8_t* id = data + pos;
        const std::uint32_t csz = be32(data + pos + 4);
        pos += 8;
        const std::size_t avail = size - pos;
        if (std::memcmp(id, "COMM", 4) == 0) {
            if (csz < (aifc ? 22u : 18u) || csz > avail) { why = std::string(name) + ": truncated or invalid COMM chunk"; return false; }
            comm = data + pos;
        } else if (std::memcmp(id, "SSND", 4) == 0) {
            if (csz < 8 || csz > avail) {
                why = std::string(name) + ": SSND chunk is truncated (declares " + std::to_string(csz) + " bytes, " +
                      std::to_string(avail) + " present)";
                return false;
            }
            ssnd = data + pos;
            ssndSize = csz;
        }
        if (comm && ssnd) break;
        if (csz > avail) break;
        pos += csz;
        if ((csz & 1) && pos < size) ++pos;
    }
    if (!comm) { why = std::string(name) + ": no COMM chunk"; return false; }
    if (!ssnd) { why = std::string(name) + ": no SSND chunk"; return false; }

    // COMM: channels(2) numSampleFrames(4) sampleSize(2) sampleRate(80-bit) [AIFF-C: compressionType(4) name]
    Layout L;
    L.channels = be16(comm);
    L.frames = be32(comm + 2);
    const int bits = be16(comm + 6);
    L.sampleRate = ext80(comm + 8);
    L.enc = Enc::Int;
    L.bigEndian = true;
    L.bytes = (bits + 7) / 8;
    bool intBits = true;
    if (aifc) {
        const std::uint8_t* cc = comm + 18;
        if (std::memcmp(cc, "NONE", 4) == 0 || std::memcmp(cc, "twos", 4) == 0) {
        } else if (std::memcmp(cc, "sowt", 4) == 0) {
            L.bigEndian = false;
        } else if (std::memcmp(cc, "fl32", 4) == 0 || std::memcmp(cc, "FL32", 4) == 0) {
            L.enc = Enc::Float; L.bytes = 4; intBits = false;
        } else if (std::memcmp(cc, "fl64", 4) == 0 || std::memcmp(cc, "FL64", 4) == 0) {
            L.enc = Enc::Float; L.bytes = 8; intBits = false;
        } else {
            why = "AIFF-C: unsupported compression " + fourcc(cc) + " (only uncompressed PCM and float are decoded)";
            return false;
        }
    }
    if (intBits && (bits < 1 || bits > 32)) { why = std::string(name) + ": unsupported sample size " + std::to_string(bits) + " bits"; return false; }

    // SSND: offset(4) blockSize(4) then audio starting `offset` bytes later.
    const std::uint32_t offset = be32(ssnd);
    if (offset > ssndSize - 8) { why = std::string(name) + ": invalid SSND data offset"; return false; }
    return decode(name, L, ssnd + 8 + offset, ssndSize - 8 - offset, limits, out, why);
}

// ============================================================================
// CAF (Core Audio Format): linear PCM ('lpcm'), integer 1..32-bit or float
// 32/64-bit, either byte order. Other formats (AAC, ALAC, A-law, ...) are rejected.
// ============================================================================

inline bool AudioDecoder::decodeCAF(const std::uint8_t* data, std::size_t size,
                                    const AudioDecodeLimits& limits, AudioData& out, std::string& why) {
    using namespace audio_pcm;
    if (size < 8) { why = "CAF: file too short"; return false; }
    if (be16(data + 4) != 1) { why = "CAF: unsupported file version " + std::to_string(be16(data + 4)); return false; }
    const std::uint8_t* desc = nullptr;
    const std::uint8_t* audio = nullptr;
    std::size_t audioSize = 0;
    std::size_t pos = 8;  // "caff" version(2) flags(2)
    while (size - pos >= 12) {
        const std::uint8_t* id = data + pos;
        const std::int64_t declared = static_cast<std::int64_t>(be64(data + pos + 4));
        pos += 12;
        const std::size_t avail = size - pos;
        const bool isData = std::memcmp(id, "data", 4) == 0;
        std::uint64_t csz;
        if (declared == -1 && isData) csz = avail;  // size -1: the data chunk runs to the end of the file
        else if (declared < 0) { why = "CAF: invalid chunk size"; return false; }
        else csz = static_cast<std::uint64_t>(declared);
        if (std::memcmp(id, "desc", 4) == 0) {
            if (csz < 32 || csz > avail) { why = "CAF: truncated or invalid desc chunk"; return false; }
            desc = data + pos;
        } else if (isData) {
            if (csz < 4 || csz > avail) {
                why = "CAF: data chunk is truncated (declares " + std::to_string(csz) + " bytes, " +
                      std::to_string(avail) + " present)";
                return false;
            }
            audio = data + pos + 4;  // after mEditCount
            audioSize = static_cast<std::size_t>(csz - 4);
        }
        if (desc && audio) break;
        if (csz > avail) break;
        pos += static_cast<std::size_t>(csz);
    }
    if (!desc) { why = "CAF: no desc chunk"; return false; }
    if (!audio) { why = "CAF: no data chunk"; return false; }

    // desc: mSampleRate(f64) mFormatID(4) mFormatFlags(4) mBytesPerPacket(4)
    //       mFramesPerPacket(4) mChannelsPerFrame(4) mBitsPerChannel(4), all big-endian.
    if (std::memcmp(desc + 8, "lpcm", 4) != 0) {
        why = "CAF: unsupported format " + fourcc(desc + 8) + " (only linear PCM is decoded)";
        return false;
    }
    const std::uint64_t rateBits = be64(desc);
    double rate;
    std::memcpy(&rate, &rateBits, 8);
    const std::uint32_t flags = be32(desc + 12), bytesPerPacket = be32(desc + 16);
    const std::uint32_t framesPerPacket = be32(desc + 20), channels = be32(desc + 24), bits = be32(desc + 28);
    Layout L;
    L.sampleRate = rate;
    L.channels = channels > 0x7FFFFFFFu ? 0x7FFFFFFFLL : static_cast<long long>(channels);
    L.bigEndian = (flags & 2u) == 0;  // kCAFLinearPCMFormatFlagIsLittleEndian
    if (flags & 1u) {                 // kCAFLinearPCMFormatFlagIsFloat
        if (bits != 32 && bits != 64) { why = "CAF: unsupported float bit depth " + std::to_string(bits); return false; }
        L.enc = Enc::Float;
    } else {
        if (bits < 1 || bits > 32) { why = "CAF: unsupported bit depth " + std::to_string(bits); return false; }
        L.enc = Enc::Int;
    }
    L.bytes = static_cast<int>((bits + 7) / 8);
    if (!checkFormat("CAF", L.channels, L.sampleRate, limits, why)) return false;
    if (framesPerPacket != 1 || bytesPerPacket != channels * static_cast<std::uint32_t>(L.bytes)) {
        why = "CAF: inconsistent packet layout (" + std::to_string(bytesPerPacket) + " bytes / " +
              std::to_string(framesPerPacket) + " frames per packet)";
        return false;
    }
    L.frames = audioSize / bytesPerPacket;
    return decode("CAF", L, audio, audioSize, limits, out, why);
}

// ============================================================================
// VOC (Creative Voice File): block types 1 (8-bit unsigned PCM), 2
// (continuation), 3 (silence), 8 (extended: stereo / exact rate for block 1),
// 9 (8-bit unsigned or 16-bit signed PCM, any rate and channel count);
// 4-7 (marker, text, repeat loop markers) carry no audio and are skipped, so a
// repeat loop is decoded once. Compressed codecs are rejected, and so is a file
// whose sample rate or channel count changes between blocks.
// ============================================================================

inline bool AudioDecoder::decodeVOC(const std::uint8_t* data, std::size_t size,
                                    const AudioDecodeLimits& limits, AudioData& out, std::string& why) {
    using namespace audio_pcm;
    if (size < 26) { why = "VOC: file too short"; return false; }
    const std::uint16_t headerSize = le16(data + 20), version = le16(data + 22);
    if (headerSize < 26 || headerSize > size) { why = "VOC: invalid header size"; return false; }
    if (le16(data + 24) != static_cast<std::uint16_t>(~version + 0x1234)) { why = "VOC: header checksum mismatch"; return false; }

    std::vector<std::int16_t> samples;
    bool have = false;                    // format of the audio so far
    long long curCh = 0;
    double curRate = 0;
    Layout cur;                           // encoding of the last sound block (for type 2)
    bool extPending = false;              // a type-8 block describes the next type-1 block
    long long extCh = 0;
    double extRate = 0;

    auto setFormat = [&](long long ch, double rate) -> bool {
        if (!checkFormat("VOC", ch, rate, limits, why)) return false;
        if (have && (ch != curCh || std::llround(rate) != std::llround(curRate))) {
            why = "VOC: sample rate or channel count changes mid-file (" + std::to_string(std::llround(curRate)) +
                  " Hz x " + std::to_string(curCh) + " -> " + std::to_string(std::llround(rate)) + " Hz x " +
                  std::to_string(ch) + "), not supported";
            return false;
        }
        have = true; curCh = ch; curRate = rate;
        return true;
    };
    auto append = [&](const Layout& L, const std::uint8_t* p, std::size_t bytes) -> bool {
        const std::size_t frameBytes = static_cast<std::size_t>(curCh) * static_cast<std::size_t>(L.bytes);
        const std::size_t n = bytes / frameBytes * static_cast<std::size_t>(curCh);
        if (samples.size() + n > limits.maxOutputSamples) { why = tooLong("VOC", limits); return false; }
        const std::size_t at = samples.size();
        samples.resize(at + n);
        toInt16(L, p, n, samples.data() + at);
        return true;
    };

    std::size_t pos = headerSize;
    while (pos < size) {
        const std::uint8_t type = data[pos];
        if (type == 0) break;  // terminator
        if (size - pos < 4) { why = "VOC: truncated block header at byte " + std::to_string(pos); return false; }
        const std::size_t bsz = le24(data + pos + 1);
        const std::size_t at = pos;
        pos += 4;
        if (bsz > size - pos) {
            why = "VOC: block at byte " + std::to_string(at) + " is truncated (declares " + std::to_string(bsz) +
                  " bytes, " + std::to_string(size - pos) + " present)";
            return false;
        }
        const std::uint8_t* b = data + pos;
        pos += bsz;
        switch (type) {
            case 1: {  // sound data: freq divisor, codec, samples
                if (bsz < 2) { why = "VOC: invalid sound block"; return false; }
                if (b[1] != 0) { why = "VOC: unsupported codec " + std::to_string(b[1]) + " (only 8-bit unsigned and 16-bit signed PCM are decoded)"; return false; }
                const long long ch = extPending ? extCh : 1;
                const double rate = extPending ? extRate : 1000000.0 / (256 - b[0]);
                extPending = false;
                if (!setFormat(ch, rate)) return false;
                cur = Layout{}; cur.enc = Enc::UInt8; cur.bytes = 1;
                if (!append(cur, b + 2, bsz - 2)) return false;
                break;
            }
            case 2:  // continuation of the previous sound block
                if (!have || cur.bytes == 0) { why = "VOC: continuation block without a sound block"; return false; }
                if (!append(cur, b, bsz)) return false;
                break;
            case 3: {  // silence: length-1 (2), freq divisor (1)
                if (bsz < 3) { why = "VOC: invalid silence block"; return false; }
                const std::size_t frames = static_cast<std::size_t>(le16(b)) + 1;
                if (!setFormat(have ? curCh : 1, 1000000.0 / (256 - b[2]))) return false;
                if (samples.size() + frames * static_cast<std::size_t>(curCh) > limits.maxOutputSamples) { why = tooLong("VOC", limits); return false; }
                samples.resize(samples.size() + frames * static_cast<std::size_t>(curCh), 0);
                break;
            }
            case 4: case 5: case 6: case 7:  // marker, text, repeat start/end: no audio
                break;
            case 8: {  // extended: time constant (2), pack (1), mode (1)
                if (bsz < 4) { why = "VOC: invalid extended block"; return false; }
                if (b[2] != 0) { why = "VOC: unsupported codec " + std::to_string(b[2]) + " (only 8-bit unsigned and 16-bit signed PCM are decoded)"; return false; }
                if (b[3] > 1) { why = "VOC: invalid extended block mode " + std::to_string(b[3]); return false; }
                extCh = b[3] + 1;
                extRate = 256000000.0 / (static_cast<double>(extCh) * (65536 - le16(b)));
                extPending = true;
                break;
            }
            case 9: {  // sound data (new format): rate(4) bits(1) channels(1) codec(2) reserved(4)
                if (bsz < 12) { why = "VOC: invalid sound block"; return false; }
                const std::uint16_t codec = le16(b + 6);
                Layout L;
                if (codec == 0 && b[4] == 8) { L.enc = Enc::UInt8; L.bytes = 1; }
                else if (codec == 4 && b[4] == 16) { L.enc = Enc::Int; L.bytes = 2; L.bigEndian = false; }
                else {
                    why = "VOC: unsupported codec " + std::to_string(codec) + " with " + std::to_string(b[4]) +
                          " bits (only 8-bit unsigned and 16-bit signed PCM are decoded)";
                    return false;
                }
                if (!setFormat(b[5], static_cast<double>(le32(b)))) return false;
                cur = L;
                if (!append(cur, b + 12, bsz - 12)) return false;
                break;
            }
            default:
                why = "VOC: unknown block type " + std::to_string(type) + " at byte " + std::to_string(at);
                return false;
        }
    }
    if (samples.empty()) { why = "VOC: file contains no audio frames"; return false; }
    AudioData a;
    a.samples = std::move(samples);
    a.channels = static_cast<int>(curCh);
    a.sampleRate = static_cast<int>(std::llround(curRate));
    a.duration = static_cast<float>(static_cast<double>(a.frames()) / a.sampleRate);
    out = std::move(a);
    return true;
}

// ============================================================================
// RAW decoder (raw PCM)
// ============================================================================

inline bool AudioDecoder::decodeRAW(const std::uint8_t* data, std::size_t size,
                                    AudioData& out) {
    // Assume 16-bit signed PCM, 44100 Hz, mono.
    out.sampleRate = 44100;
    out.channels = 1;
    out.samples.resize(size / 2);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        out.samples[i] = static_cast<std::int16_t>(
            static_cast<std::uint16_t>(data[i * 2]) |
            (static_cast<std::uint16_t>(data[i * 2 + 1]) << 8));
    }
    out.duration = static_cast<float>(out.samples.size()) / out.sampleRate;
    return true;
}

} // namespace fm
