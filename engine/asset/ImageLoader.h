// ============================================================================
// FM Engine — ImageLoader
// ----------------------------------------------------------------------------
// Loads image files (PNG, JPG, BMP, TGA) into the fm::Image class.
// JPEG decoding is stb_image v2.34 itself (third_party/stb, public domain /
// MIT, unmodified); BMP, TGA and the zlib inflater are FM's own code; PNG is
// asset/PNGDriver.h.
//
// Supported formats:
//   * PNG (all colour types / bit depths, Adam7, tRNS, CRC — asset/PNGDriver.h;
//     built-in inflate, no external zlib dependency)
//   * JPG (baseline + progressive, all chroma subsamplings — vendored
//     stb_image v2.34, third_party/stb; FM's previous hand-written decoder
//     had no bounds checks and is gone)
//   * BMP (uncompressed 24/32-bit, bottom-up and top-down)
//   * TGA (uncompressed 24/32-bit true colour, 8-bit grayscale)
//
// Untrusted input: every decoder validates sizes with 64-bit arithmetic
// (wasm32 has a 32-bit size_t) and rejects images over kMaxDimension /
// kMaxPixels *before* allocating, because the Wasm build has no exceptions —
// a failed allocation (std::bad_alloc) would abort the module.
//
// Usage:
//   fm::Image img;
//   if (fm::ImageLoader::loadFile("texture.png", img)) { ... }
// ============================================================================
#pragma once

#include "core/Image.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

// ---- stb_image (JPEG only), static so every translation unit gets a private copy ----
#ifndef FM_IMAGELOADER_STB_INCLUDED
#define FM_IMAGELOADER_STB_INCLUDED
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_MAX_DIMENSIONS 16384  // == ImageLoader::kMaxDimension
#if defined(_MSC_VER)
#pragma warning(push, 0)
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#endif
#include "../../third_party/stb/stb_image.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif
#undef STB_IMAGE_IMPLEMENTATION
#undef STB_IMAGE_STATIC
#undef STBI_ONLY_JPEG
#undef STBI_NO_STDIO
#undef STBI_NO_HDR
#undef STBI_NO_LINEAR
#endif

namespace fm {

class ImageLoader {
public:
    // Limits for untrusted images (all formats). 16384 matches the largest
    // texture size WebGL2 / WebGPU guarantee to support anywhere; the pixel
    // budget keeps a decoded RGBA8 image (plus decoder scratch) well inside
    // the 32-bit Wasm address space.
    static constexpr int kMaxDimension = 16384;
    static constexpr std::uint64_t kMaxPixels = sizeof(void*) >= 8 ? (1ull << 28) : (1ull << 26);
    static bool dimensionsOk(std::int64_t w, std::int64_t h) {
        return w > 0 && h > 0 && w <= kMaxDimension && h <= kMaxDimension &&
               static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h) <= kMaxPixels;
    }

    // Load an image file from disk. Returns true on success.
    static bool loadFile(const char* path, Image& out);

    // Load from memory. Returns true on success.
    static bool loadMemory(const std::uint8_t* data, std::size_t size,
                           Image& out);

private:
    static std::uint16_t readU16BE(const std::uint8_t* p);
    static std::uint32_t readU32BE(const std::uint8_t* p);
    static std::uint16_t readU16LE(const std::uint8_t* p);
    static std::uint32_t readU32LE(const std::uint8_t* p);

    static bool loadBMP(const std::uint8_t* data, std::size_t size, Image& out);
    static bool loadTGA(const std::uint8_t* data, std::size_t size, Image& out);
    static bool loadPNG(const std::uint8_t* data, std::size_t size, Image& out);
    static bool loadJPG(const std::uint8_t* data, std::size_t size, Image& out);
};

// ============================================================================
// Helper I/O
// ============================================================================

inline std::uint16_t ImageLoader::readU16BE(const std::uint8_t* p) {
    return (static_cast<std::uint16_t>(p[0]) << 8) | p[1];
}
inline std::uint32_t ImageLoader::readU32BE(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}
inline std::uint16_t ImageLoader::readU16LE(const std::uint8_t* p) {
    return (static_cast<std::uint16_t>(p[1]) << 8) | p[0];
}
inline std::uint32_t ImageLoader::readU32LE(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[3]) << 24) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           static_cast<std::uint32_t>(p[0]);
}

// ============================================================================
// Dispatch
// ============================================================================

inline bool ImageLoader::loadFile(const char* path, Image& out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) { std::fclose(f); return false; }

    std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz));
    std::size_t read = std::fread(buf.data(), 1, static_cast<std::size_t>(sz), f);
    std::fclose(f);
    if (read != static_cast<std::size_t>(sz)) return false;

    return loadMemory(buf.data(), buf.size(), out);
}

inline bool ImageLoader::loadMemory(const std::uint8_t* data, std::size_t size,
                                    Image& out) {
    if (!data || size < 4) return false;

    // Detect format by magic bytes.
    if (data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47)
        return loadPNG(data, size, out);
    if (data[0] == 0xFF && data[1] == 0xD8)
        return loadJPG(data, size, out);
    if (data[0] == 0x42 && data[1] == 0x4D)
        return loadBMP(data, size, out);
    // TGA footer: "TRUEVISION-XFILE."
    if (size >= 18) {
        const char* footer = "TRUEVISION-XFILE.";
        const char* tail = reinterpret_cast<const char*>(data + size - 18);
        if (std::strncmp(tail, footer, 18) == 0)
            return loadTGA(data, size, out);
    }
    return false;
}

// ============================================================================
// BMP loader
// ============================================================================

inline bool ImageLoader::loadBMP(const std::uint8_t* data, std::size_t size,
                                 Image& out) {
    if (!data || size < 54) return false;

    const std::uint32_t dataOffset = readU32LE(data + 10);
    const std::uint32_t headerSize = readU32LE(data + 14);
    if (headerSize < 40) return false;

    // BITMAPINFOHEADER: width is signed (must be > 0); a negative height means
    // the rows are stored top-down. All size math is 64-bit: on wasm32 a
    // 32-bit product could wrap and pass the bounds check below.
    const std::int64_t width = static_cast<std::int32_t>(readU32LE(data + 18));
    const std::int64_t rawHeight = static_cast<std::int32_t>(readU32LE(data + 22));
    const int bpp = static_cast<int>(readU16LE(data + 28));
    const std::uint32_t compression = readU32LE(data + 30);

    if (compression != 0) return false;
    if (bpp != 24 && bpp != 32) return false;
    const bool topDown = rawHeight < 0;
    const std::int64_t height = topDown ? -rawHeight : rawHeight;
    if (!dimensionsOk(width, height)) return false;

    const std::uint64_t bytesPerPixel = static_cast<std::uint64_t>(bpp / 8);
    const std::uint64_t rowSize = ((static_cast<std::uint64_t>(width) * bytesPerPixel + 3) / 4) * 4;  // padded to 4
    if (static_cast<std::uint64_t>(dataOffset) + rowSize * static_cast<std::uint64_t>(height) > size)
        return false;

    const int w = static_cast<int>(width), h = static_cast<int>(height);
    Image img(w, h, bpp == 32 ? ImageFormat::RGBA8 : ImageFormat::RGB8);
    for (int y = 0; y < h; ++y) {
        const int srcY = topDown ? y : h - 1 - y;  // BMP is bottom-up unless height < 0
        const std::uint8_t* row = data + dataOffset + static_cast<std::size_t>(srcY) * static_cast<std::size_t>(rowSize);
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* px = row + static_cast<std::size_t>(x) * bytesPerPixel;
            img.put_pixel(x, y, px[2], px[1], px[0],
                          bpp == 32 ? px[3] : 255);
        }
    }
    out = std::move(img);
    return true;
}

// ============================================================================
// TGA loader
// ============================================================================

inline bool ImageLoader::loadTGA(const std::uint8_t* data, std::size_t size,
                                 Image& out) {
    if (size < 18) return false;

    int idLength = data[0];
    int colorMapType = data[1];
    int imageType = data[2];
    (void)readU16LE(data + 8);  // xOrigin (unused)
    (void)readU16LE(data + 10); // yOrigin (unused)
    int width = readU16LE(data + 12);
    int height = readU16LE(data + 14);
    int bpp = data[16];
    int descriptor = data[17];

    if (colorMapType != 0) return false;
    if (imageType != 2 && imageType != 3) return false;  // uncompressed only
    if (width <= 0 || height <= 0) return false;
    // True colour: 24/32-bit. Grayscale (type 3): the standard 8-bit form, or
    // the 24/32-bit form this loader always accepted (first byte used).
    if (bpp != 24 && bpp != 32 && !(imageType == 3 && bpp == 8)) return false;
    if (!dimensionsOk(width, height)) return false;

    // 64-bit: 65535 * 65535 * 4 overflows wasm32's size_t.
    const std::uint64_t bytesPerPixel = static_cast<std::uint64_t>(bpp / 8);
    const std::uint64_t dataStart = 18 + static_cast<std::uint64_t>(idLength);
    if (dataStart + static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) * bytesPerPixel > size)
        return false;

    Image img(width, height, bpp == 32 ? ImageFormat::RGBA8 : ImageFormat::RGB8);
    bool topDown = (descriptor & 0x20) != 0;

    for (int y = 0; y < height; ++y) {
        int srcY = topDown ? y : height - 1 - y;
        const std::uint8_t* row = data + dataStart +
                                  static_cast<std::size_t>(srcY) * width * bytesPerPixel;
        for (int x = 0; x < width; ++x) {
            const std::uint8_t* px = row + static_cast<std::size_t>(x) * bytesPerPixel;
            if (imageType == 3) {
                std::uint8_t v = px[0];
                img.put_pixel(x, y, v, v, v, 255);
            } else {
                img.put_pixel(x, y, px[2], px[1], px[0],
                              bpp == 32 ? px[3] : 255);
            }
        }
    }
    out = std::move(img);
    return true;
}

// ============================================================================
// Deflate / Inflate (zlib-compatible, ported from stb_image)
// ============================================================================

namespace img_inflate {

struct State {
    const std::uint8_t* data;
    std::size_t inPos;
    std::size_t inLen;
    int bitBuf;
    int bitCnt;
    std::vector<std::uint8_t> out;
    bool error;
    std::size_t maxOut = 0;
};

inline int getBits(State& st, int need) {
    while (st.bitCnt < need) {
        if (st.inPos >= st.inLen) { st.error = true; return 0; }
        st.bitBuf |= st.data[st.inPos++] << st.bitCnt;
        st.bitCnt += 8;
    }
    int v = st.bitBuf & ((1 << need) - 1);
    st.bitBuf >>= need;
    st.bitCnt -= need;
    return v;
}

struct Huffman {
    int counts[16] = {0};
    int symbols[288] = {0};
};

inline void buildHuffman(const int* lengths, int n, Huffman& out) {
    // Symbols are laid out by code length starting at length 1; unused
    // symbols (length 0) must not take slots, or every dynamic-Huffman block
    // (i.e. nearly every real PNG/zlib stream) decodes to garbage.
    int offs[16] = {0};
    offs[1] = 0;
    for (int i = 2; i < 16; ++i)
        offs[i] = offs[i - 1] + out.counts[i - 1];
    for (int i = 0; i < n; ++i) {
        if (lengths[i])
            out.symbols[offs[lengths[i]]++] = i;
    }
}

inline int decode(State& st, const Huffman& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
        int bit = getBits(st, 1);
        if (st.error) return 0;
        code |= bit;
        int count = h.counts[len];
        if (code - first < count)
            return h.symbols[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    st.error = true;
    return 0;
}

inline bool inflateBlock(State& st) {
    int bfinal = getBits(st, 1);
    int btype = getBits(st, 2);
    if (st.error) return false;

    Huffman litHuff, distHuff;

    if (btype == 0) {
        // Stored (uncompressed). Drop the partial byte, but give back any
        // whole bytes already pulled into the bit buffer.
        st.inPos -= static_cast<std::size_t>(st.bitCnt / 8);
        st.bitBuf = 0;
        st.bitCnt = 0;
        if (st.inPos + 4 > st.inLen) { st.error = true; return false; }
        int len = st.data[st.inPos] | (st.data[st.inPos + 1] << 8);
        int nlen = st.data[st.inPos + 2] | (st.data[st.inPos + 3] << 8);
        st.inPos += 4;
        if ((len ^ 0xFFFF) != nlen) { st.error = true; return false; }
        if (st.inPos + static_cast<std::size_t>(len) > st.inLen) {
            st.error = true; return false;
        }
        if (st.maxOut && st.out.size() + static_cast<std::size_t>(len) > st.maxOut) { st.error = true; return false; }
        for (int i = 0; i < len; ++i)
            st.out.push_back(st.data[st.inPos++]);
        return bfinal != 0;
    } else if (btype == 1) {
        // Fixed Huffman.
        int litLen[288];
        for (int i = 0; i <= 143; ++i) litLen[i] = 8;
        for (int i = 144; i <= 255; ++i) litLen[i] = 9;
        for (int i = 256; i <= 279; ++i) litLen[i] = 7;
        for (int i = 280; i <= 287; ++i) litLen[i] = 8;
        for (int i = 0; i < 288; ++i) litHuff.counts[litLen[i]]++;
        buildHuffman(litLen, 288, litHuff);
        int distLen[30];
        for (int i = 0; i < 30; ++i) distLen[i] = 5;
        for (int i = 0; i < 30; ++i) distHuff.counts[5]++;
        buildHuffman(distLen, 30, distHuff);
    } else if (btype == 2) {
        // Dynamic Huffman.
        int hlit = getBits(st, 5) + 257;
        int hdist = getBits(st, 5) + 1;
        int hclen = getBits(st, 4) + 4;
        if (st.error) return false;

        int clLen[19] = {0};
        int order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        for (int i = 0; i < hclen; ++i)
            clLen[order[i]] = getBits(st, 3);
        if (st.error) return false;

        Huffman clHuff;
        for (int i = 0; i < 19; ++i) clHuff.counts[clLen[i]]++;
        buildHuffman(clLen, 19, clHuff);

        std::vector<int> ldLen(hlit + hdist, 0);
        int idx = 0;
        while (idx < hlit + hdist) {
            int sym = decode(st, clHuff);
            if (st.error) return false;
            if (sym < 16) {
                ldLen[idx++] = sym;
            } else {
                int rep, val = 0;
                if (sym == 16) {
                    if (idx == 0) { st.error = true; return false; }
                    rep = getBits(st, 2) + 3;
                    val = ldLen[idx - 1];
                } else if (sym == 17) {
                    rep = getBits(st, 3) + 3;
                } else {
                    rep = getBits(st, 7) + 11;
                }
                if (st.error) return false;
                if (idx + rep > hlit + hdist) { st.error = true; return false; }
                while (rep-- > 0)
                    ldLen[idx++] = val;
            }
        }

        for (int i = 0; i < hlit; ++i) litHuff.counts[ldLen[i]]++;
        buildHuffman(ldLen.data(), hlit, litHuff);
        for (int i = 0; i < hdist; ++i) distHuff.counts[ldLen[hlit + i]]++;
        buildHuffman(ldLen.data() + hlit, hdist, distHuff);
    } else {
        st.error = true;
        return false;
    }

    // Length/distance tables.
    static const int baseLen[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,
        67,83,99,115,131,163,195,227,258};
    // RFC 1951 3.2.5 (the previous table held the distance pattern here).
    static const int extraLen[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const int baseDist[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
        1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const int extraDist[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

    for (;;) {
        // Enforce the output bound inside the block: one fixed-Huffman block
        // can expand ~1000x, so checking only between blocks let a small
        // stream allocate gigabytes (std::bad_alloc aborts the Wasm build).
        if (st.maxOut && st.out.size() > st.maxOut) { st.error = true; return false; }
        int sym = decode(st, litHuff);
        if (st.error) return false;
        if (sym == 256) break;

        if (sym < 256) {
            st.out.push_back(static_cast<std::uint8_t>(sym));
            continue;
        }

        int li = sym - 257;
        if (li >= 29) { st.error = true; return false; }
        int length = baseLen[li];
        if (extraLen[li] > 0)
            length += getBits(st, extraLen[li]);
        if (st.error) return false;

        int dsym = decode(st, distHuff);
        if (st.error) return false;
        if (dsym >= 30) { st.error = true; return false; }
        int dist = baseDist[dsym];
        if (extraDist[dsym] > 0)
            dist += getBits(st, extraDist[dsym]);
        if (st.error) return false;

        std::size_t copyPos = st.out.size() - static_cast<std::size_t>(dist);
        if (copyPos > st.out.size()) { st.error = true; return false; }
        for (int i = 0; i < length; ++i)
            st.out.push_back(st.out[copyPos + static_cast<std::size_t>(i)]);
    }

    return bfinal != 0;  // true if this was the final block
}

// Decompress zlib data. Returns true on success.
inline std::uint32_t adler32(const std::uint8_t* d, std::size_t n, std::uint32_t start = 1) {
    std::uint32_t a = start & 0xFFFF, b = start >> 16;
    while (n) {
        std::size_t k = n < 5552 ? n : 5552;
        n -= k;
        while (k--) { a += *d++; b += a; }
        a %= 65521; b %= 65521;
    }
    return (b << 16) | a;
}

// `maxOut` (0 = unlimited) bounds the output size against decompression bombs.
inline bool inflateZlib(const std::uint8_t* data, std::size_t size,
                        std::vector<std::uint8_t>& out, std::size_t maxOut = 0,
                        bool verifyAdler = true) {
    State st;
    st.maxOut = maxOut;
    st.data = data;
    st.inPos = 0;
    st.inLen = size;
    st.bitBuf = 0;
    st.bitCnt = 0;
    st.error = false;

    // Skip zlib header (2 bytes).
    if (size < 2) return false;
    int cmf = data[0], cml = data[1];
    if ((cmf & 0x0F) != 8) return false;
    if (((cmf << 8) | cml) % 31 != 0) return false;
    st.inPos = 2;

    // FDICT: the stream needs a preset dictionary we do not have (PNG forbids
    // it). The old code "skipped" 4 + DICTID bytes — the 4-byte Adler-32 of
    // the dictionary, not a length — which on wasm32 could wrap inPos.
    if (cml & 0x20) return false;

    bool sawFinal = false;
    while (true) {
        bool final = inflateBlock(st);
        if (st.error) return false;
        if (st.maxOut && st.out.size() > st.maxOut) return false;
        if (final) { sawFinal = true; break; }
        if (st.inPos >= st.inLen) break;
    }
    if (!sawFinal) return false;  // truncated stream

    // Adler-32 trailer (big endian) after the byte-aligned end of the stream.
    if (verifyAdler) {
        st.inPos -= static_cast<std::size_t>(st.bitCnt / 8);  // give back whole unread bytes
        if (st.inPos + 4 <= st.inLen) {
            std::uint32_t want = (static_cast<std::uint32_t>(data[st.inPos]) << 24) |
                                 (static_cast<std::uint32_t>(data[st.inPos + 1]) << 16) |
                                 (static_cast<std::uint32_t>(data[st.inPos + 2]) << 8) |
                                 static_cast<std::uint32_t>(data[st.inPos + 3]);
            if (adler32(st.out.data(), st.out.size()) != want) return false;
        }
    }

    out = std::move(st.out);
    return true;
}

} // namespace img_inflate

// ============================================================================
// PNG loader
// ============================================================================

// loadPNG() is defined in asset/PNGDriver.h (full Godot drivers/png port).

// ============================================================================
// JPG loader — stb_image (third_party/stb, public domain / MIT)
// ============================================================================
// The previous in-tree decoder ("simplified 1x1 sampling") rejected every
// real-world JPEG (4:4:4, 4:2:0, grayscale and progressive files all failed)
// and read/wrote out of bounds on malformed segments. stb_image is fuzzed
// upstream; FM adds the dimension / pixel budget check before decoding so a
// tiny file cannot request a multi-gigabyte buffer.
// Output stays RGB8 (grayscale is expanded), as before.
inline bool ImageLoader::loadJPG(const std::uint8_t* data, std::size_t size,
                                 Image& out) {
    if (!data || size < 4 || size > static_cast<std::size_t>(std::numeric_limits<int>::max())) return false;
    int w = 0, h = 0, comp = 0;
    if (!stbi_info_from_memory(data, static_cast<int>(size), &w, &h, &comp)) return false;
    if (!dimensionsOk(w, h)) return false;
    int fileChannels = 0;
    stbi_uc* px = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &fileChannels, 3);
    if (!px) return false;
    if (!dimensionsOk(w, h)) { stbi_image_free(px); return false; }
    Image img(w, h, ImageFormat::RGB8);
    std::memcpy(img.data(), px, static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    stbi_image_free(px);
    out = std::move(img);
    return true;
}

} // namespace fm

// Full PNG decoder/encoder (defines ImageLoader::loadPNG).
#include "asset/PNGDriver.h"
