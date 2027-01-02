// ============================================================================
// FM Engine — compressed audio decoding for AudioDecoder (MP3, Ogg Vorbis, FLAC)
// ----------------------------------------------------------------------------
// The only translation unit that compiles the vendored decoders:
//   * MP3        — dr_mp3 v0.7.4  (third_party/dr_libs, David Reid; Unlicense OR MIT-0)
//   * FLAC       — dr_flac v0.13.4 (third_party/dr_libs, David Reid; Unlicense OR MIT-0)
//   * Ogg Vorbis — stb_vorbis v1.25 (third_party/stb, Sean Barrett; Unlicense OR MIT)
// Upstream files are unmodified except dr_flac.h, which carries the LPC-prediction
// signed-overflow fix from mackron/dr_libs PR #360 (see third_party/dr_libs/README.md).
//
// Every decoder runs from memory (no stdio) under AudioDecodeLimits:
//   - the input size, channel count and sample rate are validated;
//   - the decoded output is capped (maxOutputSamples), checked before decoding when
//     the stream declares its length and again while decoding;
//   - decoder memory is capped (maxCodecMemoryBytes): dr_libs allocate through
//     counting callbacks, stb_vorbis only from an arena of at most that size, and
//     the drmp3 state object is counted too;
//   - a stream that declares its length (FLAC STREAMINFO, MP3 Xing/Info/VBRI, Ogg
//     end-of-stream page) and decodes to fewer frames is rejected as truncated.
// On failure `out` is left untouched and `error` says why. Nothing is fabricated.
// ============================================================================
#include "AudioDecoder.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

// ---- dr_mp3 / dr_flac: memory only ------------------------------------------
#define DR_MP3_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#include "../../third_party/dr_libs/dr_mp3.h"

#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG  // Ogg is dispatched to the Vorbis path; FLAC-in-Ogg is reported as unsupported
#define DR_FLAC_IMPLEMENTATION
#include "../../third_party/dr_libs/dr_flac.h"

// ---- stb_vorbis: memory only, int16 conversion kept ---------------------------
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4244 4245 4456 4457 4701 4702)
#endif
#include "../../third_party/stb/stb_vorbis.c"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
// stb_vorbis.c leaves these single-letter macros defined; keep them out of FM code.
#undef L
#undef C
#undef R

namespace fm {
namespace audio_codecs {
namespace {

// Allocation callbacks for dr_libs that refuse to exceed a byte budget. Each block
// carries its size in a header so realloc/free keep the running total exact.
struct CappedHeap {
    std::size_t used = 0;
    std::size_t cap = 0;
    bool exceeded = false;
};
constexpr std::size_t kHdr = 16;  // keeps the returned pointer 16-byte aligned

void* cappedMalloc(std::size_t sz, void* ud) {
    auto* h = static_cast<CappedHeap*>(ud);
    if (sz > h->cap || h->used > h->cap - sz) { h->exceeded = true; return nullptr; }
    auto* p = static_cast<unsigned char*>(std::malloc(sz + kHdr));
    if (!p) return nullptr;
    std::memcpy(p, &sz, sizeof sz);
    h->used += sz;
    return p + kHdr;
}
void cappedFree(void* ptr, void* ud) {
    if (!ptr) return;
    auto* h = static_cast<CappedHeap*>(ud);
    auto* p = static_cast<unsigned char*>(ptr) - kHdr;
    std::size_t sz;
    std::memcpy(&sz, p, sizeof sz);
    h->used -= sz;
    std::free(p);
}
void* cappedRealloc(void* ptr, std::size_t sz, void* ud) {
    if (!ptr) return cappedMalloc(sz, ud);
    if (sz == 0) { cappedFree(ptr, ud); return nullptr; }
    auto* h = static_cast<CappedHeap*>(ud);
    auto* p = static_cast<unsigned char*>(ptr) - kHdr;
    std::size_t old;
    std::memcpy(&old, p, sizeof old);
    const std::size_t others = h->used - old;
    if (sz > h->cap || others > h->cap - sz) { h->exceeded = true; return nullptr; }
    auto* np = static_cast<unsigned char*>(std::realloc(p, sz + kHdr));
    if (!np) return nullptr;
    std::memcpy(np, &sz, sizeof sz);
    h->used = others + sz;
    return np + kHdr;
}

bool validateFormat(unsigned channels, unsigned rate, const AudioDecodeLimits& lim, const char* codec, std::string& error) {
    if (channels < 1 || channels > static_cast<unsigned>(lim.maxChannels)) {
        error = std::string(codec) + ": unsupported channel count " + std::to_string(channels) +
                " (allowed 1.." + std::to_string(lim.maxChannels) + ")";
        return false;
    }
    if (rate < static_cast<unsigned>(lim.minSampleRate) || rate > static_cast<unsigned>(lim.maxSampleRate)) {
        error = std::string(codec) + ": unsupported sample rate " + std::to_string(rate) + " Hz";
        return false;
    }
    return true;
}

bool fitsOutput(std::uint64_t frames, unsigned channels, const AudioDecodeLimits& lim) {
    return channels != 0 && frames <= lim.maxOutputSamples / channels;
}

void commit(AudioData& out, std::vector<std::int16_t>&& pcm, unsigned rate, unsigned channels) {
    out.samples = std::move(pcm);
    out.sampleRate = static_cast<int>(rate);
    out.channels = static_cast<int>(channels);
    out.duration = static_cast<float>(static_cast<double>(out.samples.size() / channels) / rate);
}

std::string tooLong(const char* codec, const AudioDecodeLimits& lim) {
    return std::string(codec) + ": decoded audio exceeds the limit of " + std::to_string(lim.maxOutputSamples) + " samples";
}

// Ogg framing check without decoding: returns false (with error) if the stream is not
// Vorbis, or if its last page is incomplete or lacks the end-of-stream flag
// (a file cut short). Page layout: "OggS", version, flags, granule(8), serial(4),
// seq(4), crc(4), nsegs, segment table, payload.
bool checkOggFraming(const std::uint8_t* d, std::size_t n, std::string& error) {
    std::size_t pos = 0;
    bool first = true, sawEos = false;
    while (pos < n) {
        if (n - pos < 27 || std::memcmp(d + pos, "OggS", 4) != 0) {
            error = "Ogg: truncated or corrupt page at byte " + std::to_string(pos);
            return false;
        }
        const std::uint8_t flags = d[pos + 5];
        const std::size_t nsegs = d[pos + 26];
        if (n - pos < 27 + nsegs) { error = "Ogg: truncated page header at byte " + std::to_string(pos); return false; }
        std::size_t body = 0;
        for (std::size_t i = 0; i < nsegs; ++i) body += d[pos + 27 + i];
        const std::size_t pageLen = 27 + nsegs + body;
        if (n - pos < pageLen) { error = "Ogg: stream is truncated (last page incomplete)"; return false; }
        if (first) {
            const std::uint8_t* pkt = d + pos + 27 + nsegs;
            if (body >= 7 && pkt[0] == 0x01 && std::memcmp(pkt + 1, "vorbis", 6) == 0) {
                // Vorbis: supported.
            } else if (body >= 8 && std::memcmp(pkt, "OpusHead", 8) == 0) {
                error = "Ogg: Opus streams are not supported (only Vorbis)";
                return false;
            } else if (body >= 5 && pkt[0] == 0x7F && std::memcmp(pkt + 1, "FLAC", 4) == 0) {
                error = "Ogg: FLAC-in-Ogg is not supported (only Vorbis)";
                return false;
            } else {
                error = "Ogg: first stream is not Vorbis";
                return false;
            }
            first = false;
        }
        sawEos = (flags & 0x04) != 0;
        pos += pageLen;
    }
    if (!sawEos) { error = "Ogg: stream is truncated (no end-of-stream page)"; return false; }
    return true;
}

}  // namespace

// ---------------------------------------------------------------------------- MP3
bool decodeMP3(const std::uint8_t* data, std::size_t size, const AudioDecodeLimits& lim,
               AudioData& out, std::string& error) {
    // The drmp3 state (~16 KB: decoder tables and a frame of PCM, allocated here,
    // off the stack) counts against the codec memory budget like any decoder
    // allocation; in memory mode dr_mp3 itself allocates nothing else.
    if (sizeof(drmp3) > lim.maxCodecMemoryBytes) { error = "MP3: decoder memory limit exceeded"; return false; }
    CappedHeap heap{sizeof(drmp3), lim.maxCodecMemoryBytes, false};
    drmp3_allocation_callbacks cb{&heap, cappedMalloc, cappedRealloc, cappedFree};
    std::unique_ptr<drmp3> mp3(new (std::nothrow) drmp3());
    if (!mp3) { error = "MP3: out of memory"; return false; }
    if (!drmp3_init_memory(mp3.get(), data, size, &cb)) {
        error = heap.exceeded ? "MP3: decoder memory limit exceeded" : "MP3: no valid MPEG audio frame found";
        return false;
    }
    struct Closer { drmp3* p; ~Closer() { drmp3_uninit(p); } } closer{mp3.get()};
    const unsigned ch = mp3->channels, rate = mp3->sampleRate;
    if (!validateFormat(ch, rate, lim, "MP3", error)) return false;

    // Xing/Info/VBRI headers declare the length (including encoder delay/padding).
    std::uint64_t expected = 0;
    if (mp3->totalPCMFrameCount != DRMP3_UINT64_MAX) {
        const std::uint64_t trim = std::uint64_t(mp3->delayInPCMFrames) + mp3->paddingInPCMFrames;
        expected = mp3->totalPCMFrameCount > trim ? mp3->totalPCMFrameCount - trim : 0;
        if (!fitsOutput(expected, ch, lim)) { error = tooLong("MP3", lim); return false; }
    }

    std::vector<std::int16_t> pcm;
    if (expected) pcm.reserve(static_cast<std::size_t>(expected * ch));
    std::int16_t buf[4096];
    const drmp3_uint64 chunk = sizeof buf / sizeof buf[0] / ch;
    std::uint64_t frames = 0;
    for (;;) {
        const drmp3_uint64 got = drmp3_read_pcm_frames_s16(mp3.get(), chunk, buf);
        if (got == 0) break;
        if (!fitsOutput(frames + got, ch, lim)) { error = tooLong("MP3", lim); return false; }
        pcm.insert(pcm.end(), buf, buf + got * ch);
        frames += got;
    }
    if (heap.exceeded) { error = "MP3: decoder memory limit exceeded"; return false; }
    if (frames == 0) { error = "MP3: stream contains no decodable audio frames"; return false; }
    if (expected && frames < expected) {
        error = "MP3: stream is truncated (decoded " + std::to_string(frames) + " of " +
                std::to_string(expected) + " frames declared by its Xing/Info header)";
        return false;
    }
    commit(out, std::move(pcm), rate, ch);
    return true;
}

// ---------------------------------------------------------------------------- FLAC
bool decodeFLAC(const std::uint8_t* data, std::size_t size, const AudioDecodeLimits& lim,
                AudioData& out, std::string& error) {
    CappedHeap heap{0, lim.maxCodecMemoryBytes, false};
    drflac_allocation_callbacks cb{&heap, cappedMalloc, cappedRealloc, cappedFree};
    drflac* flac = drflac_open_memory(data, size, &cb);
    if (!flac) {
        error = heap.exceeded ? "FLAC: decoder memory limit exceeded" : "FLAC: invalid stream (no usable STREAMINFO)";
        return false;
    }
    struct Closer { drflac* p; ~Closer() { drflac_close(p); } } closer{flac};
    const unsigned ch = flac->channels, rate = flac->sampleRate;
    if (!validateFormat(ch, rate, lim, "FLAC", error)) return false;
    const std::uint64_t expected = flac->totalPCMFrameCount;  // 0 = unknown
    if (expected && !fitsOutput(expected, ch, lim)) { error = tooLong("FLAC", lim); return false; }

    std::vector<std::int16_t> pcm;
    if (expected) pcm.reserve(static_cast<std::size_t>(expected * ch));
    std::int16_t buf[4096];
    const drflac_uint64 chunk = sizeof buf / sizeof buf[0] / ch;
    std::uint64_t frames = 0;
    for (;;) {
        const drflac_uint64 got = drflac_read_pcm_frames_s16(flac, chunk, buf);
        if (got == 0) break;
        if (!fitsOutput(frames + got, ch, lim)) { error = tooLong("FLAC", lim); return false; }
        pcm.insert(pcm.end(), buf, buf + got * ch);
        frames += got;
    }
    if (heap.exceeded) { error = "FLAC: decoder memory limit exceeded"; return false; }
    if (frames == 0) { error = "FLAC: stream contains no decodable audio frames"; return false; }
    if (expected && frames != expected) {
        error = "FLAC: stream is truncated or corrupt (decoded " + std::to_string(frames) + " of " +
                std::to_string(expected) + " frames declared in STREAMINFO)";
        return false;
    }
    commit(out, std::move(pcm), rate, ch);
    return true;
}

// ---------------------------------------------------------------------------- Ogg Vorbis
bool decodeVorbis(const std::uint8_t* data, std::size_t size, const AudioDecodeLimits& lim,
                  AudioData& out, std::string& error) {
    if (size > static_cast<std::size_t>(INT_MAX)) { error = "Ogg: input larger than 2 GiB"; return false; }
    if (!checkOggFraming(data, size, error)) return false;

    // stb_vorbis allocates only from the arena we give it: start small and grow up to
    // the codec memory limit if the stream's setup needs more.
    std::vector<char> arena;
    stb_vorbis* v = nullptr;
    int err = 0;
    for (std::size_t bytes = std::min<std::size_t>(256u << 10, lim.maxCodecMemoryBytes);;) {
        arena.assign(bytes, 0);
        stb_vorbis_alloc a{arena.data(), static_cast<int>(bytes)};
        v = stb_vorbis_open_memory(data, static_cast<int>(size), &err, &a);
        if (v || err != VORBIS_outofmem || bytes >= lim.maxCodecMemoryBytes) break;
        bytes = std::min(bytes * 2, lim.maxCodecMemoryBytes);
    }
    if (!v) {
        error = err == VORBIS_outofmem ? "Ogg: Vorbis decoder memory limit exceeded"
                                       : "Ogg: invalid Vorbis stream (stb_vorbis error " + std::to_string(err) + ")";
        return false;
    }
    struct Closer { stb_vorbis* p; ~Closer() { stb_vorbis_close(p); } } closer{v};
    const stb_vorbis_info info = stb_vorbis_get_info(v);
    const unsigned ch = info.channels > 0 ? static_cast<unsigned>(info.channels) : 0u;
    if (!validateFormat(ch, info.sample_rate, lim, "Ogg", error)) return false;
    // Length from the granule position of the last page (the EOS page, checked above).
    const std::uint64_t expected = stb_vorbis_stream_length_in_samples(v);
    if (expected && !fitsOutput(expected, ch, lim)) { error = tooLong("Ogg", lim); return false; }

    std::vector<std::int16_t> pcm;
    if (expected) pcm.reserve(static_cast<std::size_t>(expected * ch));
    short buf[4096];
    std::uint64_t frames = 0;
    for (;;) {
        const int got = stb_vorbis_get_frame_short_interleaved(v, static_cast<int>(ch), buf, static_cast<int>(sizeof buf / sizeof buf[0]));
        if (got <= 0) break;
        if (!fitsOutput(frames + static_cast<std::uint64_t>(got), ch, lim)) { error = tooLong("Ogg", lim); return false; }
        pcm.insert(pcm.end(), buf, buf + static_cast<std::size_t>(got) * ch);
        frames += static_cast<std::uint64_t>(got);
    }
    const int e = stb_vorbis_get_error(v);
    if (e != VORBIS__no_error && e != VORBIS_need_more_data) {
        error = "Ogg: Vorbis decode error " + std::to_string(e);
        return false;
    }
    if (frames == 0) { error = "Ogg: stream contains no decodable audio"; return false; }
    if (expected && frames != expected) {
        error = "Ogg: stream is truncated or corrupt (decoded " + std::to_string(frames) + " of " +
                std::to_string(expected) + " frames declared by its last page)";
        return false;
    }
    commit(out, std::move(pcm), info.sample_rate, ch);
    return true;
}

}  // namespace audio_codecs
}  // namespace fm
