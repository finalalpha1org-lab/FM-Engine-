// ============================================================================
// FM Engine — PNG driver (port of Godot drivers/png: png_driver_common,
// image_loader_png, resource_saver_png)
// ----------------------------------------------------------------------------
// Godot (MIT) wraps libpng's "simplified API":
//
//   png_to_image(data, size, force_linear, image)
//     * any PNG (gray 1/2/4/8/16, RGB 8/16, palette 1/2/4/8, GA, RGBA,
//       interlaced or not) becomes L8 / LA8 / RGB8 / RGBA8
//     * component order -> RGBA, 16 bit -> 8 bit, palette -> direct colour,
//       tRNS -> alpha channel
//     * 16-bit files without sRGB/gAMA are assumed sRGB unless force_linear
//     * libpng errors -> ERR_FILE_CORRUPT, warnings are printed
//   image_to_png(image, buffer, fast)
//     * L8/LA8/RGB8/RGBA8 written as-is, other formats converted to RGBA8 if the
//       image has alpha, RGB8 otherwise; appends to an existing buffer
//   ImageLoaderPNG::lossless_pack_png / unpack: Godot's "PNG " + PNG blob
//   ResourceSaverPNG::save_image / save_image_to_buffer
//
// FM has no libpng. ImageLoader.h carried a minimal stb-style decoder (8-bit,
// non-interlaced, no palette, no tRNS, no CRC check — and, before this batch,
// broken dynamic-Huffman inflate). This header is a self-contained
// implementation of the same contract, written from the PNG spec (W3C PNG 2nd
// ed. / RFC 2083) and libpng's documented simplified-API behaviour:
//
//   * all colour types and bit depths, Adam7 interlace, PLTE + tRNS
//   * CRC-32 verification (critical chunk -> error, ancillary -> warning and
//     the chunk is ignored, like libpng's default crc action)
//   * unknown critical chunks rejected, ancillary chunks (incl. APNG's
//     acTL/fcTL/fdAT) skipped, so APNGs decode to their default image
//   * gAMA / sRGB handling: sRGB data is scaled; a significant gAMA (or
//     linear 16-bit data) is converted to sRGB output like libpng does
//   * Adler-32 verification and a decompression-size cap (zip-bomb guard)
//   * encoder: adaptive per-row filters (sum of absolute differences, as in
//     libpng/stb), LZ77 + fixed-Huffman deflate (stb_image_write's scheme,
//     public domain / MIT) with a stored-block fallback, sRGB chunk, IDAT split
//     into 64 KiB chunks
// ============================================================================
#pragma once

#include "asset/ImageLoader.h"
#include "core/Image.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace fm {
namespace png {

enum class Error { OK = 0, ERR_FILE_CORRUPT, ERR_UNAVAILABLE, ERR_INVALID_PARAMETER, ERR_CANT_CREATE, ERR_FILE_CANT_OPEN };

inline const char* errorName(Error e) {
    switch (e) {
        case Error::OK: return "OK";
        case Error::ERR_FILE_CORRUPT: return "ERR_FILE_CORRUPT";
        case Error::ERR_UNAVAILABLE: return "ERR_UNAVAILABLE";
        case Error::ERR_INVALID_PARAMETER: return "ERR_INVALID_PARAMETER";
        case Error::ERR_CANT_CREATE: return "ERR_CANT_CREATE";
        case Error::ERR_FILE_CANT_OPEN: return "ERR_FILE_CANT_OPEN";
    }
    return "?";
}

// libpng's default user limits, and Godot Image::MAX_WIDTH / MAX_PIXELS.
constexpr std::uint32_t kMaxDimension = 1000000;
constexpr std::uint32_t kMaxImageWidth = 1u << 24;
// On 32-bit targets (wasm32) the budget is 2^26 pixels: a 2^28-pixel RGBA8
// image alone is 1 GiB, and with the inflated scanlines it cannot fit the
// Wasm address space — the allocation would fail and, with exceptions
// disabled, abort the module instead of returning an error.
constexpr std::uint64_t kMaxImagePixels = sizeof(void*) >= 8 ? (1ull << 28) : (1ull << 26);

struct Info {
    std::uint32_t width = 0, height = 0;
    int bitDepth = 0;
    int colorType = 0;
    int interlace = 0;
    int paletteSize = 0;
    bool hasTRNS = false;
    bool hasSRGB = false;
    std::uint32_t gamma = 0;  // gAMA * 100000, 0 = absent
    int idatChunks = 0;
    bool sawIEND = false;
};

struct DecodeOptions {
    bool forceLinear = false;   // FLAG_FORCE_LINEAR (only affects 16-bit data)
    bool verifyCrc = true;      // critical-chunk CRC mismatches are errors
    bool verifyAdler = true;
    bool applyGamma = true;     // gAMA -> sRGB conversion
};

struct Result {
    Error error = Error::OK;
    std::string message;
    std::vector<std::string> warnings;
    Info info;
    bool ok() const { return error == Error::OK; }
};

// ----------------------------------------------------------------------------
// CRC-32 (PNG / zlib polynomial 0xEDB88320)
// ----------------------------------------------------------------------------
inline std::uint32_t crc32(const std::uint8_t* d, std::size_t n, std::uint32_t crc = 0) {
    static std::uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (std::uint32_t i = 0; i < 256; i++) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    crc = ~crc;
    for (std::size_t i = 0; i < n; i++) crc = table[(crc ^ d[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

namespace detail {

inline std::uint32_t be32(const std::uint8_t* p) {
    return ((std::uint32_t)p[0] << 24) | ((std::uint32_t)p[1] << 16) | ((std::uint32_t)p[2] << 8) | p[3];
}
inline void put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    v.push_back((std::uint8_t)(x >> 24));
    v.push_back((std::uint8_t)(x >> 16));
    v.push_back((std::uint8_t)(x >> 8));
    v.push_back((std::uint8_t)x);
}

inline int channelsFor(int colorType) {
    switch (colorType) {
        case 0: return 1;
        case 2: return 3;
        case 3: return 1;
        case 4: return 2;
        case 6: return 4;
    }
    return 0;
}

inline bool validDepth(int colorType, int depth) {
    switch (colorType) {
        case 0: return depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
        case 3: return depth == 1 || depth == 2 || depth == 4 || depth == 8;
        case 2: case 4: case 6: return depth == 8 || depth == 16;
    }
    return false;
}

inline std::uint8_t paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return (std::uint8_t)a;
    if (pb <= pc) return (std::uint8_t)b;
    return (std::uint8_t)c;
}

// Unfilters `h` rows of `rowBytes` bytes (each preceded by a filter byte) from
// `src` into `dst`. Returns false on an invalid filter type.
inline bool unfilter(const std::uint8_t* src, std::uint8_t* dst, std::size_t rowBytes,
                     std::uint32_t h, int bpp) {
    std::vector<std::uint8_t> zero(rowBytes, 0);
    for (std::uint32_t y = 0; y < h; y++) {
        int f = *src++;
        std::uint8_t* row = dst + y * rowBytes;
        const std::uint8_t* prev = y ? dst + (y - 1) * rowBytes : zero.data();
        for (std::size_t x = 0; x < rowBytes; x++) {
            int a = x >= (std::size_t)bpp ? row[x - bpp] : 0;
            int b = prev[x];
            int c = x >= (std::size_t)bpp ? prev[x - bpp] : 0;
            std::uint8_t r = src[x];
            switch (f) {
                case 0: row[x] = r; break;
                case 1: row[x] = (std::uint8_t)(r + a); break;
                case 2: row[x] = (std::uint8_t)(r + b); break;
                case 3: row[x] = (std::uint8_t)(r + ((a + b) >> 1)); break;
                case 4: row[x] = (std::uint8_t)(r + paeth(a, b, c)); break;
                default: return false;
            }
        }
        src += rowBytes;
    }
    return true;
}

// Reads sample `i` of a packed row at bit depth `depth` (1..16).
inline std::uint32_t sampleAt(const std::uint8_t* row, std::size_t i, int depth) {
    switch (depth) {
        case 16: return ((std::uint32_t)row[i * 2] << 8) | row[i * 2 + 1];
        case 8: return row[i];
        default: {
            std::size_t bit = i * depth;
            int shift = 8 - depth - (int)(bit & 7);
            return (row[bit >> 3] >> shift) & ((1u << depth) - 1);
        }
    }
}

// libpng PNG_DIV257: 16-bit -> 8-bit with rounding.
inline std::uint8_t div257(std::uint32_t v) { return (std::uint8_t)((v * 255 + 32895) >> 16); }

}  // namespace detail

// ----------------------------------------------------------------------------
// Decoder (png_to_image)
// ----------------------------------------------------------------------------
inline Result decode(const std::uint8_t* data, std::size_t size, Image& out,
                     const DecodeOptions& opt = {}) {
    using namespace detail;
    Result res;
    auto fail = [&](Error e, const std::string& m) {
        res.error = e;
        res.message = m;
        return res;
    };
    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (!data || size < 8 || std::memcmp(data, sig, 8) != 0) return fail(Error::ERR_FILE_CORRUPT, "Not a PNG file");

    Info& info = res.info;
    std::vector<std::uint8_t> idat;
    std::uint8_t palette[256 * 3] = {0};
    std::uint8_t paletteAlpha[256];
    std::memset(paletteAlpha, 255, sizeof(paletteAlpha));
    std::uint16_t trnsKey[3] = {0, 0, 0};
    bool haveIHDR = false, havePLTE = false, idatDone = false;
    std::size_t pos = 8;

    while (pos + 12 <= size) {
        std::uint32_t len = be32(data + pos);
        const std::uint8_t* type = data + pos + 4;
        if (len > 0x7FFFFFFFu || pos + 12 + (std::size_t)len > size) return fail(Error::ERR_FILE_CORRUPT, "Truncated chunk");
        const std::uint8_t* body = data + pos + 8;
        std::uint32_t stored = be32(body + len);
        bool critical = !(type[0] & 0x20);
        std::string tname((const char*)type, 4);
        for (char c : tname)
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) return fail(Error::ERR_FILE_CORRUPT, "Invalid chunk type");
        pos += 12 + (std::size_t)len;
        if (tname != "IDAT" && info.idatChunks > 0) idatDone = true;

        if (crc32(type, 4 + (std::size_t)len) != stored) {
            if (critical && opt.verifyCrc) return fail(Error::ERR_FILE_CORRUPT, tname + ": CRC error");
            res.warnings.push_back(tname + ": CRC error");
            if (!critical) continue;  // ancillary chunk with bad CRC is discarded
        }

        if (!haveIHDR && tname != "IHDR") return fail(Error::ERR_FILE_CORRUPT, "Missing IHDR");

        if (tname == "IHDR") {
            if (haveIHDR) return fail(Error::ERR_FILE_CORRUPT, "IHDR: out of place");
            if (len != 13) return fail(Error::ERR_FILE_CORRUPT, "IHDR: invalid length");
            info.width = be32(body);
            info.height = be32(body + 4);
            info.bitDepth = body[8];
            info.colorType = body[9];
            info.interlace = body[12];
            if (info.width == 0 || info.height == 0) return fail(Error::ERR_FILE_CORRUPT, "IHDR: zero dimension");
            if (info.width > kMaxDimension || info.height > kMaxDimension)
                return fail(Error::ERR_FILE_CORRUPT, "IHDR: image size exceeds user limits");
            if ((std::uint64_t)info.width * info.height > kMaxImagePixels)
                return fail(Error::ERR_UNAVAILABLE, "IHDR: image exceeds Image::MAX_PIXELS");
            if (!validDepth(info.colorType, info.bitDepth)) return fail(Error::ERR_FILE_CORRUPT, "IHDR: invalid bit depth / color type");
            if (body[10] != 0) return fail(Error::ERR_FILE_CORRUPT, "IHDR: unknown compression method");
            if (body[11] != 0) return fail(Error::ERR_FILE_CORRUPT, "IHDR: unknown filter method");
            if (info.interlace > 1) return fail(Error::ERR_FILE_CORRUPT, "IHDR: unknown interlace method");
            haveIHDR = true;
        } else if (tname == "PLTE") {
            if (havePLTE || !idat.empty()) return fail(Error::ERR_FILE_CORRUPT, "PLTE: out of place");
            if (len % 3 != 0 || len == 0 || len > 768) return fail(Error::ERR_FILE_CORRUPT, "PLTE: invalid length");
            if (info.colorType == 0 || info.colorType == 4) {
                res.warnings.push_back("PLTE: ignored for grayscale image");
                continue;
            }
            info.paletteSize = (int)(len / 3);
            if (info.colorType == 3 && info.paletteSize > (1 << info.bitDepth))
                return fail(Error::ERR_FILE_CORRUPT, "PLTE: too many entries for bit depth");
            std::memcpy(palette, body, len);
            havePLTE = true;
        } else if (tname == "tRNS") {
            if (!idat.empty()) { res.warnings.push_back("tRNS: after IDAT, ignored"); continue; }
            if (info.colorType == 3) {
                if (!havePLTE) { res.warnings.push_back("tRNS: before PLTE, ignored"); continue; }
                if ((int)len > info.paletteSize) { res.warnings.push_back("tRNS: invalid length, ignored"); continue; }
                for (std::uint32_t i = 0; i < len; i++) paletteAlpha[i] = body[i];
            } else if (info.colorType == 0) {
                if (len != 2) { res.warnings.push_back("tRNS: invalid length, ignored"); continue; }
                trnsKey[0] = (std::uint16_t)((body[0] << 8) | body[1]);
            } else if (info.colorType == 2) {
                if (len != 6) { res.warnings.push_back("tRNS: invalid length, ignored"); continue; }
                for (int i = 0; i < 3; i++) trnsKey[i] = (std::uint16_t)((body[i * 2] << 8) | body[i * 2 + 1]);
            } else {
                res.warnings.push_back("tRNS: invalid with alpha channel, ignored");
                continue;
            }
            info.hasTRNS = true;
        } else if (tname == "gAMA") {
            if (len == 4 && idat.empty()) info.gamma = be32(body);
        } else if (tname == "sRGB") {
            if (len == 1 && idat.empty()) info.hasSRGB = true;
        } else if (tname == "IDAT") {
            if (idatDone) return fail(Error::ERR_FILE_CORRUPT, "IDAT: not consecutive");
            if (info.colorType == 3 && !havePLTE) return fail(Error::ERR_FILE_CORRUPT, "Missing PLTE before IDAT");
            idat.insert(idat.end(), body, body + len);
            info.idatChunks++;
        } else if (tname == "IEND") {
            info.sawIEND = true;
            break;
        } else if (critical) {
            return fail(Error::ERR_FILE_CORRUPT, tname + ": unknown critical chunk");
        }
    }

    if (!haveIHDR) return fail(Error::ERR_FILE_CORRUPT, "Missing IHDR");
    if (info.idatChunks == 0) return fail(Error::ERR_FILE_CORRUPT, "Missing IDAT");
    if (!info.sawIEND) res.warnings.push_back("Missing IEND");

    const int ch = channelsFor(info.colorType);
    const int depth = info.bitDepth;
    const int bitsPP = ch * depth;
    const int bpp = std::max(1, bitsPP / 8);
    const std::uint32_t W = info.width, H = info.height;

    // Adam7 pass geometry (or a single full pass).
    struct Pass { std::uint32_t xs, ys, dx, dy; };
    static const Pass adam7[7] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                  {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    static const Pass single[1] = {{0, 0, 1, 1}};
    const Pass* passes = info.interlace ? adam7 : single;
    const int passCount = info.interlace ? 7 : 1;

    std::uint64_t expected64 = 0;  // 64-bit: a 16-bit RGBA image can exceed wasm32's size_t
    for (int p = 0; p < passCount; p++) {
        std::uint64_t pw = (W > passes[p].xs) ? (W - passes[p].xs + passes[p].dx - 1) / passes[p].dx : 0;
        std::uint64_t ph = (H > passes[p].ys) ? (H - passes[p].ys + passes[p].dy - 1) / passes[p].dy : 0;
        if (!pw || !ph) continue;
        std::uint64_t rb = (pw * bitsPP + 7) / 8;
        expected64 += (rb + 1) * ph;
    }
    if (expected64 > (std::numeric_limits<std::size_t>::max() / 2))
        return fail(Error::ERR_UNAVAILABLE, "IHDR: image data exceeds addressable memory");
    const std::size_t expected = (std::size_t)expected64;

    std::vector<std::uint8_t> raw;
    if (!img_inflate::inflateZlib(idat.data(), idat.size(), raw, expected + 65536, opt.verifyAdler))
        return fail(Error::ERR_FILE_CORRUPT, "IDAT: invalid compressed data");
    if (raw.size() < expected) return fail(Error::ERR_FILE_CORRUPT, "Not enough image data");
    if (raw.size() > expected) res.warnings.push_back("Too much image data");

    // Output format (libpng simplified: drop colormap/16-bit/BGR flags).
    bool alpha = info.colorType == 4 || info.colorType == 6 || info.hasTRNS;
    bool color = info.colorType == 2 || info.colorType == 3 || info.colorType == 6;
    ImageFormat fmt = color ? (alpha ? ImageFormat::RGBA8 : ImageFormat::RGB8)
                            : (alpha ? ImageFormat::LA8 : ImageFormat::L8);
    const int outCh = format_channels(fmt);

    // Gamma: decide whether stored values need conversion to sRGB output.
    double exponent = 1.0;  // out = in ^ exponent (on [0,1])
    bool linearToSRGB = false;
    if (opt.applyGamma && !info.hasSRGB) {
        if (info.gamma) {
            double g = info.gamma / 100000.0 * 2.2;  // file gamma * sRGB screen gamma
            if (g < 0.95 || g > 1.05) {
                if (std::fabs(info.gamma - 100000.0) < 5000.0) linearToSRGB = true;
                else exponent = 1.0 / g;
            }
        } else if (depth == 16 && opt.forceLinear) {
            linearToSRGB = true;
        }
    }
    bool gammaPath = linearToSRGB || exponent != 1.0;
    auto toOut = [&](std::uint32_t v, std::uint32_t maxv) -> std::uint8_t {
        if (!gammaPath) {
            if (maxv == 65535) return div257(v);
            if (maxv == 255) return (std::uint8_t)v;
            return (std::uint8_t)(v * 255 / maxv);
        }
        double x = (double)v / maxv;
        if (linearToSRGB) x = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
        else x = std::pow(x, exponent);
        int r = (int)std::lround(x * 255.0);
        return (std::uint8_t)std::min(255, std::max(0, r));
    };
    auto alphaOut = [&](std::uint32_t v, std::uint32_t maxv) -> std::uint8_t {
        if (maxv == 65535) return div257(v);
        if (maxv == 255) return (std::uint8_t)v;
        return (std::uint8_t)(v * 255 / maxv);
    };
    const std::uint32_t maxv = (1u << depth) - 1;

    Image img((int)W, (int)H, fmt);
    std::uint8_t* dst = img.data();
    std::size_t off = 0;
    std::vector<std::uint8_t> rows;
    for (int p = 0; p < passCount; p++) {
        std::uint32_t pw = (W > passes[p].xs) ? (W - passes[p].xs + passes[p].dx - 1) / passes[p].dx : 0;
        std::uint32_t ph = (H > passes[p].ys) ? (H - passes[p].ys + passes[p].dy - 1) / passes[p].dy : 0;
        if (!pw || !ph) continue;
        std::size_t rb = ((std::size_t)pw * bitsPP + 7) / 8;
        rows.assign(rb * ph, 0);
        if (!unfilter(raw.data() + off, rows.data(), rb, ph, bpp))
            return fail(Error::ERR_FILE_CORRUPT, "Invalid filter type");
        off += (rb + 1) * ph;

        for (std::uint32_t y = 0; y < ph; y++) {
            const std::uint8_t* row = rows.data() + y * rb;
            std::uint32_t oy = passes[p].ys + y * passes[p].dy;
            for (std::uint32_t x = 0; x < pw; x++) {
                std::uint32_t ox = passes[p].xs + x * passes[p].dx;
                std::uint8_t* px = dst + ((std::size_t)oy * W + ox) * outCh;
                switch (info.colorType) {
                    case 0: {
                        std::uint32_t g = sampleAt(row, x, depth);
                        px[0] = toOut(g, maxv);
                        if (alpha) px[1] = (info.hasTRNS && g == trnsKey[0]) ? 0 : 255;
                    } break;
                    case 2: {
                        std::uint32_t r = sampleAt(row, x * 3, depth), g = sampleAt(row, x * 3 + 1, depth),
                                      b = sampleAt(row, x * 3 + 2, depth);
                        px[0] = toOut(r, maxv); px[1] = toOut(g, maxv); px[2] = toOut(b, maxv);
                        if (alpha) px[3] = (r == trnsKey[0] && g == trnsKey[1] && b == trnsKey[2]) ? 0 : 255;
                    } break;
                    case 3: {
                        std::uint32_t idx = sampleAt(row, x, depth);
                        if ((int)idx >= info.paletteSize) {
                            // libpng: out-of-range indices map to black (warning).
                            if (res.warnings.empty() || res.warnings.back() != "Palette index out of range")
                                res.warnings.push_back("Palette index out of range");
                            px[0] = px[1] = px[2] = 0;
                            if (alpha) px[3] = 255;
                            break;
                        }
                        px[0] = toOut(palette[idx * 3], 255);
                        px[1] = toOut(palette[idx * 3 + 1], 255);
                        px[2] = toOut(palette[idx * 3 + 2], 255);
                        if (alpha) px[3] = paletteAlpha[idx];
                    } break;
                    case 4: {
                        px[0] = toOut(sampleAt(row, x * 2, depth), maxv);
                        px[1] = alphaOut(sampleAt(row, x * 2 + 1, depth), maxv);
                    } break;
                    case 6: {
                        for (int c = 0; c < 3; c++) px[c] = toOut(sampleAt(row, x * 4 + c, depth), maxv);
                        px[3] = alphaOut(sampleAt(row, x * 4 + 3, depth), maxv);
                    } break;
                }
            }
        }
    }

    out = std::move(img);
    return res;
}

inline Result decode(const std::vector<std::uint8_t>& buf, Image& out, const DecodeOptions& opt = {}) {
    return decode(buf.data(), buf.size(), out, opt);
}

// ----------------------------------------------------------------------------
// Deflate encoder (zlib wrapper). LZ77 with hash chains + fixed Huffman, after
// stb_image_write's stbiw__zlib_compress (public domain / MIT). Falls back to
// stored blocks when that is smaller.
// ----------------------------------------------------------------------------
namespace detail {

struct BitWriter {
    std::vector<std::uint8_t>& out;
    std::uint32_t buf = 0;
    int count = 0;
    explicit BitWriter(std::vector<std::uint8_t>& o) : out(o) {}
    void add(std::uint32_t code, int bits) {
        buf |= code << count;
        count += bits;
        while (count >= 8) {
            out.push_back((std::uint8_t)buf);
            buf >>= 8;
            count -= 8;
        }
    }
    void flush() {
        if (count > 0) add(0, 8 - count);
    }
};

inline std::uint32_t bitrev(std::uint32_t code, int n) {
    std::uint32_t r = 0;
    while (n--) { r = (r << 1) | (code & 1); code >>= 1; }
    return r;
}

inline void huff(BitWriter& w, int n) {
    if (n <= 143) w.add(bitrev(0x30 + n, 8), 8);
    else if (n <= 255) w.add(bitrev(0x190 + n - 144, 9), 9);
    else if (n <= 279) w.add(bitrev(n - 256, 7), 7);
    else w.add(bitrev(0xc0 + n - 280, 8), 8);
}

inline std::uint32_t zhash(const std::uint8_t* d) {
    std::uint32_t h = d[0] + (d[1] << 8) + (d[2] << 16);
    h ^= h << 3; h += h >> 5; h ^= h << 4; h += h >> 17; h ^= h << 25; h += h >> 6;
    return h;
}

inline int countMatch(const std::uint8_t* a, const std::uint8_t* b, int limit) {
    int i = 0;
    if (limit > 258) limit = 258;
    while (i < limit && a[i] == b[i]) i++;
    return i;
}

}  // namespace detail

inline std::vector<std::uint8_t> zlibCompress(const std::uint8_t* data, std::size_t n, int quality = 8,
                                              bool lazy = true) {
    using namespace detail;
    static const unsigned short lengthc[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                             35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258, 259};
    static const unsigned char lengtheb[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                             2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const unsigned short distc[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                           257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
                                           12289, 16385, 24577, 32768};
    static const unsigned char disteb[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    if (quality < 5) quality = 5;
    const int ZHASH = 16384;
    const int len = (int)n;

    std::vector<std::uint8_t> out;
    out.push_back(0x78);
    out.push_back(0x5e);
    {
        BitWriter w(out);
        w.add(1, 1);  // BFINAL
        w.add(1, 2);  // BTYPE = fixed Huffman
        std::vector<std::vector<int>> table(ZHASH);
        int i = 0;
        while (i < len - 3) {
            int h = (int)(zhash(data + i) & (ZHASH - 1)), best = 3;
            int bestloc = -1;
            auto& hl = table[h];
            for (int p : hl) {
                if (p > i - 32768) {
                    int d = countMatch(data + p, data + i, len - i);
                    if (d >= best) { best = d; bestloc = p; }
                }
            }
            if ((int)hl.size() == 2 * quality) hl.erase(hl.begin(), hl.begin() + quality);
            hl.push_back(i);
            if (bestloc >= 0 && lazy) {
                // Lazy matching: if the next byte starts a longer match, emit a literal.
                int h2 = (int)(zhash(data + i + 1) & (ZHASH - 1));
                for (int p : table[h2]) {
                    if (p > i - 32767) {
                        int e = countMatch(data + p, data + i + 1, len - i - 1);
                        if (e > best) { bestloc = -1; break; }
                    }
                }
            }
            if (bestloc >= 0) {
                int d = i - bestloc;
                int j = 0;
                while (best > lengthc[j + 1] - 1) j++;
                huff(w, j + 257);
                if (lengtheb[j]) w.add((std::uint32_t)(best - lengthc[j]), lengtheb[j]);
                j = 0;
                while (d > distc[j + 1] - 1) j++;
                w.add(bitrev((std::uint32_t)j, 5), 5);
                if (disteb[j]) w.add((std::uint32_t)(d - distc[j]), disteb[j]);
                i += best;
            } else {
                huff(w, data[i]);
                i++;
            }
        }
        for (; i < len; i++) huff(w, data[i]);
        huff(w, 256);
        w.flush();
    }

    // Stored fallback (5 bytes overhead per 65535-byte block).
    std::size_t storedSize = 2 + n + 5 * (n / 65535 + 1);
    if (out.size() > storedSize) {
        out.clear();
        out.push_back(0x78);
        out.push_back(0x01);
        std::size_t p = 0;
        do {
            std::size_t blk = std::min<std::size_t>(n - p, 65535);
            bool final = p + blk >= n;
            out.push_back(final ? 1 : 0);
            out.push_back((std::uint8_t)blk);
            out.push_back((std::uint8_t)(blk >> 8));
            out.push_back((std::uint8_t)~blk);
            out.push_back((std::uint8_t)(~blk >> 8));
            out.insert(out.end(), data + p, data + p + blk);
            p += blk;
        } while (p < n);
    }
    put32(out, img_inflate::adler32(data, n));
    return out;
}

// ----------------------------------------------------------------------------
// Encoder (image_to_png). Appends to `buffer`.
// ----------------------------------------------------------------------------
inline Error encode(const Image& source, std::vector<std::uint8_t>& buffer, bool fast = false) {
    using namespace detail;
    if (source.width() <= 0 || source.height() <= 0) return Error::ERR_INVALID_PARAMETER;
    const int W = source.width(), H = source.height();

    // Godot: formats outside L8/LA8/RGB8/RGBA8 become RGBA8 when the image has
    // alpha, RGB8 otherwise. FM's premultiplied RGBAH8 is un-premultiplied.
    int colorType;
    int ch;
    std::vector<std::uint8_t> pixels;
    switch (source.format()) {
        case ImageFormat::L8: colorType = 0; ch = 1; break;
        case ImageFormat::LA8: colorType = 4; ch = 2; break;
        case ImageFormat::RGB8: colorType = 2; ch = 3; break;
        case ImageFormat::RGBA8: colorType = 6; ch = 4; break;
        default: {
            const std::uint8_t* s = source.data();
            std::size_t n = (std::size_t)W * H;
            bool hasAlpha = false;
            for (std::size_t i = 0; i < n; i++)
                if (s[i * 4 + 3] != 255) { hasAlpha = true; break; }
            ch = hasAlpha ? 4 : 3;
            colorType = hasAlpha ? 6 : 2;
            pixels.resize(n * ch);
            for (std::size_t i = 0; i < n; i++) {
                int a = s[i * 4 + 3];
                for (int c = 0; c < 3; c++) {
                    int v = s[i * 4 + c];
                    if (a > 0 && a < 255) v = std::min(255, (v * 255 + a / 2) / a);
                    pixels[i * ch + c] = (std::uint8_t)v;
                }
                if (hasAlpha) pixels[i * ch + 3] = (std::uint8_t)a;
            }
        }
    }
    const std::uint8_t* src = pixels.empty() ? source.data() : pixels.data();
    const std::size_t rowBytes = (std::size_t)W * ch;

    // Filtering. fast: Sub on every row. Otherwise the per-row minimum sum of
    // absolute (signed) residuals heuristic (libpng / stb) AND all-Sub are both
    // compressed and the smaller stream wins — the heuristic alone loses on
    // smooth gradients.
    auto filterRows = [&](int forced) {
        std::vector<std::uint8_t> filtered;
        filtered.reserve((rowBytes + 1) * H);
        std::vector<std::uint8_t> line(rowBytes), bestLine(rowBytes);
        for (int y = 0; y < H; y++) {
            const std::uint8_t* row = src + y * rowBytes;
            const std::uint8_t* prev = y ? src + (y - 1) * rowBytes : nullptr;
            auto apply = [&](int f, std::uint8_t* o) {
                for (std::size_t x = 0; x < rowBytes; x++) {
                    int a = x >= (std::size_t)ch ? row[x - ch] : 0;
                    int b = prev ? prev[x] : 0;
                    int c = (prev && x >= (std::size_t)ch) ? prev[x - ch] : 0;
                    int v = row[x];
                    switch (f) {
                        case 0: o[x] = (std::uint8_t)v; break;
                        case 1: o[x] = (std::uint8_t)(v - a); break;
                        case 2: o[x] = (std::uint8_t)(v - b); break;
                        case 3: o[x] = (std::uint8_t)(v - ((a + b) >> 1)); break;
                        case 4: o[x] = (std::uint8_t)(v - paeth(a, b, c)); break;
                    }
                }
            };
            int bestF = forced;
            if (forced >= 0) {
                apply(forced, bestLine.data());
            } else {
                long bestScore = -1;
                for (int f = 0; f < 5; f++) {
                    apply(f, line.data());
                    long score = 0;
                    for (std::size_t x = 0; x < rowBytes; x++) score += std::abs((int)(std::int8_t)line[x]);
                    if (bestScore < 0 || score < bestScore) {
                        bestScore = score;
                        bestF = f;
                        bestLine.swap(line);
                    }
                }
            }
            filtered.push_back((std::uint8_t)bestF);
            filtered.insert(filtered.end(), bestLine.begin(), bestLine.end());
        }
        return filtered;
    };

    std::vector<std::uint8_t> z;
    if (fast) {
        std::vector<std::uint8_t> f = filterRows(1);
        z = zlibCompress(f.data(), f.size(), 5, false);
    } else {
        std::vector<std::uint8_t> fa = filterRows(-1);
        z = zlibCompress(fa.data(), fa.size(), 8, true);
        std::vector<std::uint8_t> fs = filterRows(1);
        std::vector<std::uint8_t> zs = zlibCompress(fs.data(), fs.size(), 8, true);
        if (zs.size() < z.size()) z.swap(zs);
    }

    auto chunk = [&](const char* type, const std::uint8_t* d, std::size_t n) {
        put32(buffer, (std::uint32_t)n);
        std::size_t start = buffer.size();
        buffer.insert(buffer.end(), type, type + 4);
        if (n) buffer.insert(buffer.end(), d, d + n);
        put32(buffer, crc32(buffer.data() + start, 4 + n));
    };

    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    buffer.insert(buffer.end(), sig, sig + 8);
    std::vector<std::uint8_t> ihdr;
    put32(ihdr, (std::uint32_t)W);
    put32(ihdr, (std::uint32_t)H);
    ihdr.push_back(8);
    ihdr.push_back((std::uint8_t)colorType);
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    chunk("IHDR", ihdr.data(), ihdr.size());
    const std::uint8_t srgb = 0;  // perceptual intent, as libpng's simplified writer
    chunk("sRGB", &srgb, 1);
    const std::size_t kIdat = 65536;
    for (std::size_t p = 0; p < z.size(); p += kIdat)
        chunk("IDAT", z.data() + p, std::min(kIdat, z.size() - p));
    chunk("IEND", nullptr, 0);
    return Error::OK;
}

// ----------------------------------------------------------------------------
// ImageLoaderPNG / ResourceSaverPNG equivalents
// ----------------------------------------------------------------------------
inline bool loadMemPng(const std::uint8_t* d, std::size_t n, Image& out) {
    // force_linear doesn't matter for in-memory blobs (Godot comment).
    return decode(d, n, out).ok();
}

// Godot's lossless pack format: "PNG " + PNG file.
inline bool unpackMemPng(const std::uint8_t* d, std::size_t n, Image& out) {
    if (n < 4) return false;
    if (d[0] != 'P' || d[1] != 'N' || d[2] != 'G' || d[3] != ' ') return false;
    return loadMemPng(d + 4, n - 4, out);
}
inline bool losslessUnpackPng(const std::vector<std::uint8_t>& d, Image& out) {
    return unpackMemPng(d.data(), d.size(), out);
}
inline std::vector<std::uint8_t> losslessPackPng(const Image& img) {
    std::vector<std::uint8_t> out = {'P', 'N', 'G', ' '};
    if (encode(img, out) != Error::OK) return {};
    return out;
}

inline std::vector<std::uint8_t> saveImageToBuffer(const Image& img, bool fast = false) {
    std::vector<std::uint8_t> out;
    if (encode(img, out, fast) != Error::OK) return {};
    return out;
}

inline Error saveImage(const std::string& path, const Image& img) {
    std::vector<std::uint8_t> buf;
    Error e = encode(img, buf);
    if (e != Error::OK) return e;
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return Error::ERR_FILE_CANT_OPEN;
    std::size_t w = std::fwrite(buf.data(), 1, buf.size(), f);
    int closeErr = std::fclose(f);
    return (w == buf.size() && closeErr == 0) ? Error::OK : Error::ERR_CANT_CREATE;
}

inline Result loadFile(const std::string& path, Image& out, const DecodeOptions& opt = {}) {
    Result r;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        r.error = Error::ERR_FILE_CANT_OPEN;
        r.message = "Can't open " + path;
        return r;
    }
    std::vector<std::uint8_t> buf;
    std::uint8_t tmp[65536];
    std::size_t k;
    while ((k = std::fread(tmp, 1, sizeof(tmp), f)) > 0) buf.insert(buf.end(), tmp, tmp + k);
    std::fclose(f);
    return decode(buf, out, opt);
}

}  // namespace png
}  // namespace fm

// ImageLoader's PNG entry point now goes through the full driver.
inline bool fm::ImageLoader::loadPNG(const std::uint8_t* data, std::size_t size, Image& out) {
    return fm::png::decode(data, size, out).ok();
}
