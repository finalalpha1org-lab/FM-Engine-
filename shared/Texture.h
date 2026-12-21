// ============================================================================
// FM Engine — Texture Data Model + BMP Loader (Step 26a)
// ----------------------------------------------------------------------------
// Core texture data structure and a minimal BMP (bitmap) loader.
//
//   Texture — holds raw pixel data (RGBA8), dimensions, and metadata.
//             Ready to be uploaded to an RHITexture via the RHI.
//
// The BMP loader supports the common 24-bit and 32-bit uncompressed
// BMP formats (BI_RGB, no RLE). PNG/JPG decoding requires zlib /
// external image libraries and is a future step (see roadmap).
//
// Future: PNG (zlib), JPG (libjpeg), DDS (DXT compression), KTX2.
// ============================================================================
#pragma once

#include "core/Math.h"
#include "platform/FileSystem.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fm {

// Pixel format for texture data.
enum class TextureFormat {
    RGBA8,   // 32-bit: 4 bytes per pixel (R, G, B, A)
    RGB8,    // 24-bit: 3 bytes per pixel (R, G, B)
    R8,      // 8-bit: 1 byte per pixel (luminance / mask)
};

// A texture: raw pixel data + dimensions + metadata.
struct Texture {
    int width = 0;
    int height = 0;
    TextureFormat format = TextureFormat::RGBA8;
    std::vector<std::uint8_t> pixels;  // row-major, bottom-up for BMP

    std::string name;
    std::string sourcePath;

    // Bytes per pixel for this format.
    std::size_t bytesPerPixel() const {
        switch (format) {
            case TextureFormat::RGBA8: return 4;
            case TextureFormat::RGB8:  return 3;
            case TextureFormat::R8:    return 1;
        }
        return 4;
    }

    // Total pixel count.
    std::size_t pixelCount() const {
        return static_cast<std::size_t>(width) *
               static_cast<std::size_t>(height);
    }

    // Whether the texture has valid pixel data.
    bool isValid() const {
        return width > 0 && height > 0 &&
               pixels.size() >= pixelCount() * bytesPerPixel();
    }

    void setName(const std::string& n) { name = n; }
    void setSourcePath(const std::string& p) { sourcePath = p; }
};

// ----------------------------------------------------------------------
// BMP Loader
// ----------------------------------------------------------------------
// Parses uncompressed BMP files (24-bit and 32-bit BI_RGB).
// BMP stores pixels bottom-up, left-to-right, with row padding to
// 4-byte boundaries. This loader flips rows to top-down for GPU upload.

namespace tex {

// Reads a little-endian uint16/uint32 from a byte buffer.
inline std::uint16_t readU16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0]) |
           (static_cast<std::uint16_t>(p[1]) << 8);
}

inline std::uint32_t readU32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

// Parses BMP data from a byte vector. Returns true on success.
inline bool parseBmp(const std::vector<std::uint8_t>& data, Texture& out) {
    out = Texture{};

    if (data.size() < 54) return false;  // minimum BMP header size

    // BMP file header (14 bytes).
    // Offset 0: "BM" signature
    if (data[0] != 'B' || data[1] != 'M') return false;

    // Offset 2: file size (uint32, ignored)
    // Offset 6: reserved (uint16 × 2, ignored)
    // Offset 10: pixel data offset (uint32)
    std::uint32_t pixelOffset = readU32(&data[10]);

    // BMP DIB header (40 bytes for BITMAPINFOHEADER).
    // Offset 14: header size (uint32, should be 40)
    std::uint32_t headerSize = readU32(&data[14]);
    if (headerSize < 40) return false;  // too small for BITMAPINFOHEADER

    // Offset 18: width (int32)
    int32_t width = static_cast<int32_t>(readU32(&data[18]));
    // Offset 22: height (int32, positive = bottom-up)
    int32_t height = static_cast<int32_t>(readU32(&data[22]));

    if (width <= 0 || height == 0) return false;

    // Offset 26: number of planes (uint16, should be 1)
    // Offset 28: bits per pixel (uint16)
    std::uint16_t bitsPerPixel = readU16(&data[28]);

    // Offset 30: compression (uint32, 0 = BI_RGB = uncompressed)
    std::uint32_t compression = readU32(&data[30]);
    if (compression != 0) return false;  // only uncompressed supported

    // Determine format from bits per pixel.
    TextureFormat format;
    std::size_t bytesPerPixel;
    switch (bitsPerPixel) {
        case 32:
            format = TextureFormat::RGBA8;
            bytesPerPixel = 4;
            break;
        case 24:
            format = TextureFormat::RGB8;
            bytesPerPixel = 3;
            break;
        default:
            return false;  // only 24-bit and 32-bit supported
    }

    // Bottom-up BMP: rows are stored from bottom to top.
    // Each row is padded to 4-byte boundary.
    std::size_t rowSize = static_cast<std::size_t>(width) * bytesPerPixel;
    std::size_t paddedRowSize = (rowSize + 3) & ~static_cast<std::size_t>(3);

    out.width = width;
    out.height = height;
    out.format = format;
    out.pixels.resize(static_cast<std::size_t>(width) * height * bytesPerPixel);

    // Read pixel data, flipping rows to top-down.
    for (int y = 0; y < height; ++y) {
        int srcRow = height - 1 - y;  // bottom-up → top-down
        std::size_t srcOffset = pixelOffset +
                                static_cast<std::size_t>(srcRow) * paddedRowSize;
        std::size_t dstOffset = static_cast<std::size_t>(y) * rowSize;

        if (srcOffset + rowSize > data.size()) return false;

        std::memcpy(&out.pixels[dstOffset], &data[srcOffset], rowSize);

        // For 24-bit BMP, pixels are stored BGR (not RGB). Convert to RGB.
        if (bytesPerPixel == 3) {
            for (int x = 0; x < width; ++x) {
                std::size_t idx = dstOffset + static_cast<std::size_t>(x) * 3;
                std::uint8_t b = out.pixels[idx];
                std::uint8_t g = out.pixels[idx + 1];
                std::uint8_t r = out.pixels[idx + 2];
                out.pixels[idx] = r;
                out.pixels[idx + 1] = g;
                out.pixels[idx + 2] = b;
            }
        }
    }

    return out.isValid();
}

// Loads a BMP file from disk. Returns true on success.
inline bool loadBmpFile(const std::string& path, Texture& out) {
    std::string content = fm::FileSystem::readFile(path);
    if (content.empty()) return false;

    const std::uint8_t* data =
        reinterpret_cast<const std::uint8_t*>(content.data());
    std::vector<std::uint8_t> bytes(data, data + content.size());

    if (!parseBmp(bytes, out)) return false;

    out.setSourcePath(path);
    std::string stem = fm::FileSystem::getFileName(path);
    out.setName(stem);
    return true;
}

} // namespace tex

} // namespace fm
