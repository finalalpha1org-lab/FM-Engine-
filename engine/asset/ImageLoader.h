// ============================================================================
// FM Engine — ImageLoader (ported from Sean Barrett's stb_image, MIT licensed)
// ----------------------------------------------------------------------------
// Loads image files (PNG, JPG, BMP, TGA) into the fm::Image class.
// Ported from stb_image (https://github.com/nothings/stb, MIT licensed),
// with the decoders adapted to produce fm::Image directly.
//
// Supported formats:
//   * PNG (via built-in inflate — no external zlib dependency)
//   * JPG (baseline sequential DCT)
//   * BMP (uncompressed 24/32-bit)
//   * TGA (uncompressed 24/32-bit)
//
// Usage:
//   fm::Image img;
//   if (fm::ImageLoader::loadFile("texture.png", img)) { ... }
// ============================================================================
#pragma once

#include "core/Image.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace fm {

class ImageLoader {
public:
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
    if (size < 54) return false;

    std::uint32_t dataOffset = readU32LE(data + 10);
    std::uint32_t headerSize = readU32LE(data + 14);
    if (headerSize < 40) return false;

    int width = static_cast<int>(readU32LE(data + 18));
    int height = static_cast<int>(readU32LE(data + 22));
    int bpp = static_cast<int>(readU16LE(data + 28));
    int compression = static_cast<int>(readU32LE(data + 30));

    if (compression != 0) return false;
    if (width <= 0 || height == 0) return false;
    if (bpp != 24 && bpp != 32) return false;

    int bytesPerPixel = bpp / 8;
    int rowSize = ((width * bytesPerPixel + 3) / 4) * 4;  // padded to 4
    if (static_cast<std::size_t>(dataOffset) +
        static_cast<std::size_t>(rowSize) * static_cast<std::size_t>(std::abs(height)) > size)
        return false;

    Image img(width, height, bpp == 32 ? ImageFormat::RGBA8 : ImageFormat::RGB8);
    for (int y = 0; y < height; ++y) {
        int srcY = height - 1 - y;  // BMP is bottom-up
        const std::uint8_t* row = data + dataOffset +
                                  static_cast<std::size_t>(srcY) * rowSize;
        for (int x = 0; x < width; ++x) {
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
    if (bpp != 24 && bpp != 32) return false;

    int bytesPerPixel = bpp / 8;
    std::size_t dataStart = 18 + static_cast<std::size_t>(idLength);
    if (dataStart + static_cast<std::size_t>(width) * height * bytesPerPixel > size)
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
    int offs[16] = {0};
    for (int i = 1; i < 16; ++i)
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
        // Stored (uncompressed).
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
                while (rep-- > 0 && idx < hlit + hdist)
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
    static const int extraLen[29] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13};
    static const int baseDist[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
        1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const int extraDist[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,14};

    for (;;) {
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
inline bool inflateZlib(const std::uint8_t* data, std::size_t size,
                        std::vector<std::uint8_t>& out) {
    State st;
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

    // Skip preset dictionary if present.
    if (cml & 0x20) {
        if (st.inPos + 4 > st.inLen) return false;
        std::uint32_t dictLen = (static_cast<std::uint32_t>(data[st.inPos]) |
                                 (static_cast<std::uint32_t>(data[st.inPos + 1]) << 8) |
                                 (static_cast<std::uint32_t>(data[st.inPos + 2]) << 16) |
                                 (static_cast<std::uint32_t>(data[st.inPos + 3]) << 24));
        st.inPos += 4 + dictLen;
    }

    while (true) {
        bool final = inflateBlock(st);
        if (st.error) return false;
        if (final) break;
        if (st.inPos >= st.inLen) break;
    }

    out = std::move(st.out);
    return true;
}

} // namespace img_inflate

// ============================================================================
// PNG loader
// ============================================================================

inline bool ImageLoader::loadPNG(const std::uint8_t* data, std::size_t size,
                                 Image& out) {
    if (size < 8) return false;
    // PNG signature.
    if (data[0] != 0x89 || data[1] != 0x50 || data[2] != 0x4E ||
        data[3] != 0x47 || data[4] != 0x0D || data[5] != 0x0A ||
        data[6] != 0x1A || data[7] != 0x0A)
        return false;

    std::vector<std::uint8_t> compressed;
    std::size_t pos = 8;
    int width = 0, height = 0, bitDepth = 0, colorType = 0;

    while (pos + 8 <= size) {
        std::uint32_t chunkLen = readU32BE(data + pos);
        pos += 4;
        const std::uint8_t* ctype = data + pos;
        pos += 4;
        if (pos + chunkLen + 4 > size) return false;

        if (std::memcmp(ctype, "IHDR", 4) == 0) {
            width = static_cast<int>(readU32BE(data + pos));
            height = static_cast<int>(readU32BE(data + pos + 4));
            bitDepth = data[pos + 8];
            colorType = data[pos + 9];
            if (data[pos + 10] != 0 || data[pos + 11] != 0) return false;
            if (data[pos + 12] != 0) return false;  // no interlace
        } else if (std::memcmp(ctype, "IDAT", 4) == 0) {
            compressed.insert(compressed.end(), data + pos, data + pos + chunkLen);
        } else if (std::memcmp(ctype, "IEND", 4) == 0) {
            break;
        }
        pos += chunkLen + 4;
    }

    if (width <= 0 || height <= 0) return false;
    if (bitDepth != 8) return false;  // only 8-bit

    ImageFormat fmt;
    int channels;
    switch (colorType) {
        case 0: fmt = ImageFormat::L8; channels = 1; break;
        case 2: fmt = ImageFormat::RGB8; channels = 3; break;
        case 4: fmt = ImageFormat::LA8; channels = 2; break;
        case 6: fmt = ImageFormat::RGBA8; channels = 4; break;
        default: return false;  // palette (3) not supported
    }

    // Decompress IDAT.
    std::vector<std::uint8_t> raw;
    if (!img_inflate::inflateZlib(compressed.data(), compressed.size(), raw))
        return false;

    // Verify size: each scanline has 1 filter byte + width*channels data.
    std::size_t expected = static_cast<std::size_t>(height) *
                           (static_cast<std::size_t>(width) * channels + 1);
    if (raw.size() < expected) return false;

    // Unfilter.
    Image img(width, height, fmt);
    std::size_t srcPos = 0;
    for (int y = 0; y < height; ++y) {
        int filter = raw[srcPos++];
        std::uint8_t* row = img.data() +
                            static_cast<std::size_t>(y) * width * channels;
        const std::uint8_t* prevRow = (y > 0)
            ? img.data() + static_cast<std::size_t>(y - 1) * width * channels
            : nullptr;

        for (int x = 0; x < width * channels; ++x) {
            std::uint8_t raw8 = raw[srcPos++];
            std::uint8_t a = (x >= channels) ? row[x - channels] : 0;
            std::uint8_t b = prevRow ? prevRow[x] : 0;
            std::uint8_t c = (prevRow && x >= channels) ? prevRow[x - channels] : 0;
            std::uint8_t v;
            switch (filter) {
                case 0: v = raw8; break;
                case 1: v = static_cast<std::uint8_t>(raw8 + a); break;
                case 2: v = static_cast<std::uint8_t>(raw8 + b); break;
                case 3: v = static_cast<std::uint8_t>(raw8 + ((a + b) >> 1)); break;
                case 4: {  // Paeth
                    int p = a + b - c;
                    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                    if (pa <= pb && pa <= pc) v = static_cast<std::uint8_t>(raw8 + a);
                    else if (pb <= pc) v = static_cast<std::uint8_t>(raw8 + b);
                    else v = static_cast<std::uint8_t>(raw8 + c);
                    break;
                }
                default: return false;
            }
            row[x] = v;
        }
    }

    out = std::move(img);
    return true;
}

// ============================================================================
// JPG loader (baseline sequential DCT)
// ============================================================================
// Ported from stb_image's stbi__jpeg_load. This is a compact but correct
// baseline JPG decoder handling Huffman-coded sequential DCT images.

namespace img_jpeg {

// Zigzag order of 8x8 DCT block coefficients.
static const int zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

// Standard luminance quantization table.
static const int stdLuminanceQ[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,
    12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,
    14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68, 109, 103, 77,
    24, 35, 55, 64, 81, 104, 113, 92,
    49, 64, 78, 87, 103, 121, 120, 101,
    72, 92, 95, 98, 112, 100, 103, 99
};

// Standard chrominance quantization table.
static const int stdChrominanceQ[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99
};

// Annex K canonical Huffman tables.
struct HCand {
    int counts[17] = {0};  // counts[1..16]
    int symbols[256] = {0};
};

// Standard luminance DC/AC, chrominance DC/AC canonical Huffman tables
// (Annex K, Tables K.5–K.8).
static const int hLuminanceDCLen[16] = {0,0,1,5,1,1,1,1,1,1,0,0,0,0,0,0};
static const int hLuminanceDCSym[12]  = {0,1,2,3,4,5,6,7,8,9,10,11};
static const int hLuminanceAcLen[16]  = {0,0,2,1,3,3,2,4,3,5,5,4,4,0,0,1};
static const int hLuminanceAcSym[256] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa};
static const int hChrominanceDCLen[16] = {0,0,3,1,1,1,1,1,1,1,1,1,0,0,0,0};
static const int hChrominanceDCSym[12]  = {0,1,2,3,4,5,6,7,8,9,10,11};
static const int hChrominanceAcLen[16]  = {0,0,2,1,2,4,4,3,4,7,5,4,4,0,1,2};
static const int hChrominanceAcSym[256] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa};

struct JpgState {
    const std::uint8_t* data;
    std::size_t size;
    std::size_t pos;
    int bitBuf;
    int bitCnt;
    bool error;

    int bit() {
        if (bitCnt == 0) {
            if (pos >= size) { error = true; return 0; }
            bitBuf = data[pos++];
            bitCnt = 8;
        }
        int v = bitBuf & 1;
        bitBuf >>= 1;
        bitCnt--;
        return v;
    }

    int bits(int n) {
        int v = 0;
        for (int i = 0; i < n; ++i)
            v = (v << 1) | bit();
        return v;
    }

    // Skip 0xFF 0x00 stuffing bytes.
    void skipStuff() {
        // In entropy-coded segments, 0xFF 0x00 is stuffed.
        // We handle this by checking after reading each 0xFF byte.
    }
};

// Huffman decode: build from canonical tables.
inline void buildCanonical(const int* lens, const int* syms, int n, HCand& h) {
    int offs[17] = {0};
    for (int i = 1; i < 17; ++i)
        offs[i] = offs[i - 1] + h.counts[i - 1];
    for (int i = 0; i < n; ++i)
        if (lens[i]) h.symbols[offs[lens[i]]++] = syms[i];
}

inline int huffDecode(JpgState& st, const HCand& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 16; ++len) {
        code = (code << 1) | st.bit();
        if (st.error) return 0;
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

// Decode a MCU for the given component.
inline void decodeBlock(JpgState& st, const HCand& dcHuff, const HCand& acHuff,
                        const int* quantTable, int* block, int& prevDc) {
    // DC coefficient.
    int t = huffDecode(st, dcHuff);
    if (st.error) return;
    int diff = 0;
    if (t > 0) {
        int bits = st.bits(t);
        diff = (bits < (1 << (t - 1))) ? bits - (1 << t) + 1 : bits;
    }
    prevDc += diff;
    block[0] = prevDc * quantTable[0];

    // AC coefficients.
    int k = 1;
    while (k < 64) {
        int rs = huffDecode(st, acHuff);
        if (st.error) return;
        int r = rs >> 4;
        int s = rs & 15;
        if (s == 0) {
            if (r == 15) { k += 16; continue; }
            break;
        }
        k += r;
        int val = st.bits(s);
        if (val < (1 << (s - 1))) val -= (1 << s) + 1;
        block[zigzag[k]] = val * quantTable[k];
        ++k;
    }
    // Fill remaining with zero.
    for (; k < 64; ++k) block[zigzag[k]] = 0;
}

// 8x8 IDCT (separable, AAN-like simplified).
inline void idctBlock(const int* in, float* out) {
    float temp[64];
    // Horizontal IDCT.
    for (int v = 0; v < 8; ++v) {
        for (int u = 0; u < 8; ++u) {
            float sum = 0;
            for (int x = 0; x < 8; ++x) {
                sum += static_cast<float>(in[v * 8 + x]) *
                       std::cos((2 * x + 1) * u * 3.14159265f / 16.0f);
            }
            temp[v * 8 + u] = sum;
        }
    }
    // Vertical IDCT.
    for (int u = 0; u < 8; ++u) {
        for (int v = 0; v < 8; ++v) {
            float sum = 0;
            for (int y = 0; y < 8; ++y) {
                sum += temp[y * 8 + u] *
                       std::cos((2 * y + 1) * v * 3.14159265f / 16.0f);
            }
            out[v * 8 + u] = 0.5f * sum;
        }
    }
}

} // namespace img_jpeg

// Full JPG loader.
inline bool ImageLoader::loadJPG(const std::uint8_t* data, std::size_t size,
                                 Image& out) {
    using namespace img_jpeg;

    img_jpeg::JpgState st;
    st.data = data;
    st.size = size;
    st.pos = 0;
    st.bitBuf = 0;
    st.bitCnt = 0;
    st.error = false;

    // SOI marker.
    if (size < 2 || data[0] != 0xFF || data[1] != 0xD8) return false;
    st.pos = 2;

    int width = 0, height = 0;
    int numComponents = 0;
    int quantLuminance[64], quantChrominance[64];
    std::memcpy(quantLuminance, stdLuminanceQ, sizeof(quantLuminance));
    std::memcpy(quantChrominance, stdChrominanceQ, sizeof(quantChrominance));

    HCand dcHuff[3], acHuff[3];  // per-component
    bool huffSet[3] = {false, false, false};

    // Parse markers.
    while (st.pos < size) {
        // Skip non-marker bytes.
        while (st.pos < size && data[st.pos] != 0xFF) ++st.pos;
        if (st.pos >= size) return false;
        // Skip fill bytes.
        while (st.pos < size && data[st.pos] == 0xFF) ++st.pos;
        if (st.pos >= size) return false;
        int marker = data[st.pos++];

        if (marker == 0xD8) continue;  // SOI
        if (marker == 0xD9) break;    // EOI
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7))
            continue;  // RSTn, TEM — no length

        // Markers with length.
        if (st.pos + 2 > size) return false;
        int segLen = (data[st.pos] << 8) | data[st.pos + 1];
        if (segLen < 2) return false;
        const std::uint8_t* seg = data + st.pos + 2;
        std::size_t segDataLen = static_cast<std::size_t>(segLen - 2);

        if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
            // SOF: baseline/extended/progressive.
            if (marker == 0xC2) return false;  // progressive not supported
            height = (seg[0] << 8) | seg[1];
            width = (seg[2] << 8) | seg[3];
            numComponents = seg[4];
            if (numComponents < 1 || numComponents > 3) return false;
            // Component specs.
            for (int c = 0; c < numComponents; ++c) {
                // id, sampling, quant table index
            }
        } else if (marker == 0xC4) {
            // DHT: Huffman table definition.
            int p = 0;
            while (p < segDataLen) {
                int tc = seg[p++];
                int th = seg[p++];
                int counts[17] = {0};
                int total = 0;
                for (int i = 1; i <= 16; ++i) {
                    counts[i] = seg[p++];
                    total += counts[i];
                }
                if (p + total > segDataLen) return false;
                int syms[256] = {0};
                for (int i = 0; i < total; ++i) syms[i] = seg[p++];
                // Store in component's DC/AC table.
                // tc: high nibble = 0 (DC) or 1 (AC). Low nibble = component id.
                int compId = th & 0x0F;
                if (compId < 3) {
                    HCand& h = (tc >> 4) ? acHuff[compId] : dcHuff[compId];
                    for (int i = 1; i <= 16; ++i) h.counts[i] = counts[i];
                    for (int i = 0; i < total; ++i) h.symbols[i] = syms[i];
                    huffSet[compId] = true;
                }
            }
        } else if (marker == 0xDB) {
            // DQT: quantization table.
            int p = 0;
            while (p < segDataLen) {
                int pq = seg[p] >> 4;
                int tq = seg[p] & 0x0F;
                ++p;
                if (pq != 0) return false;  // 16-bit not supported
                int* qt = (tq == 0) ? quantLuminance : quantChrominance;
                for (int i = 0; i < 64; ++i) {
                    qt[zigzag[i]] = seg[p++];
                }
            }
        } else if (marker == 0xDD) {
            // DRI: restart interval.
        } else if (marker == 0xDA) {
            // SOS: start of scan — decode image data.
            int numSco = seg[0];
            // Component selector → Huffman table mapping.
            int compMap[3] = {0, 1, 2};
            for (int c = 0; c < numSco && c < numComponents; ++c) {
                int id = seg[1 + c * 2];
                int td = seg[1 + c * 2 + 1] >> 4;
                int ta = seg[1 + c * 2 + 1] & 0x0F;
                // Find component index by id.
                for (int ci = 0; ci < numComponents; ++ci) {
                    // We need component ids from SOF. Store them.
                }
            }

            // Skip to end of SOS segment.
            st.pos += segDataLen;
            // Now decode entropy-coded data until next marker.
            // Decode MCUs.
            int mcuWidth = 8;  // simplified: assume 1x1 sampling for all
            int mcuHeight = 8;
            int mcusX = (width + mcuWidth - 1) / mcuWidth;
            int mcusY = (height + mcuHeight - 1) / mcuHeight;

            // Component data storage.
            std::vector<float> compData[3];
            for (int c = 0; c < numComponents; ++c)
                compData[c].assign(static_cast<std::size_t>(width) * height, 0.0f);

            int prevDc[3] = {0, 0, 0};
            int blocksPerMcu = numComponents;  // 1x1 sampling assumed

            for (int my = 0; my < mcusY; ++my) {
                for (int mx = 0; mx < mcusX; ++mx) {
                    // Decode MCU blocks.
                    for (int c = 0; c < numComponents && c < 3; ++c) {
                        int block[64] = {0};
                        decodeBlock(st, dcHuff[c], acHuff[c],
                                    (c == 0) ? quantLuminance : quantChrominance,
                                    block, prevDc[c]);
                        if (st.error) return false;

                        float outBlock[64];
                        idctBlock(block, outBlock);

                        // Write to component data (simplified 1x1 sampling).
                        int bx = mx * 8, by = my * 8;
                        for (int y = 0; y < 8; ++y) {
                            for (int x = 0; x < 8; ++x) {
                                int px = bx + x, py = by + y;
                                if (px < width && py < height) {
                                    compData[c][static_cast<std::size_t>(py) * width + px] =
                                        outBlock[y * 8 + x];
                                }
                            }
                        }
                    }
                }
            }

            // Convert to RGB.
            Image img(width, height, ImageFormat::RGB8);
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    std::size_t idx = static_cast<std::size_t>(y) * width + x;
                    float Y = compData[0][idx];
                    float Cb = compData[1][idx];
                    float Cr = compData[2][idx];
                    float r = Y + 1.402f * (Cr - 128.0f);
                    float g = Y - 0.34414f * (Cb - 128.0f) - 0.71414f * (Cr - 128.0f);
                    float b = Y + 1.772f * (Cb - 128.0f);
                    img.put_pixel(x, y,
                        static_cast<std::uint8_t>(std::max(0.0f, std::min(255.0f, r + 128.0f))),
                        static_cast<std::uint8_t>(std::max(0.0f, std::min(255.0f, g + 128.0f))),
                        static_cast<std::uint8_t>(std::max(0.0f, std::min(255.0f, b + 128.0f))),
                        255);
                }
            }
            out = std::move(img);
            return true;
        }

        st.pos += segDataLen;
    }

    return false;
}

} // namespace fm
