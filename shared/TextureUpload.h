// ============================================================================
// FM Engine — Texture Upload Helper (Step 26c)
// ----------------------------------------------------------------------------
// Bridges fm::Texture data to the RHI: maps the pixel format, creates
// an RHITexture on the GPU, and uploads the pixel data.
//
// This helper is backend-agnostic — it creates textures via the
// RHIDevice interface and uploads through RHITexture::upload().
//
// Format mapping (fm::TextureFormat → RHITextureFormat):
//   RGBA8 → RGBA8   (32-bit, direct)
//   RGB8  → RGBA8   (24-bit BGR → expanded to RGBA with A=255)
//   R8    → R8      (8-bit luminance, direct)
//
// ============================================================================
#pragma once

#include "rhi/RHI.h"
#include "Texture.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

namespace texupload {

// Maps an fm::TextureFormat to an RHITextureFormat.
// RGB8 is mapped to RGBA8 (with alpha = 255) because most GPU
// backends prefer 32-bit texture formats for sampling.
inline RHITextureFormat mapFormat(TextureFormat src) {
    switch (src) {
        case TextureFormat::RGBA8: return RHITextureFormat::RGBA8;
        case TextureFormat::RGB8:  return RHITextureFormat::RGBA8;
        case TextureFormat::R8:    return RHITextureFormat::R8;
    }
    return RHITextureFormat::RGBA8;
}

// Returns the number of bytes per pixel in the RHI texture format.
inline std::size_t rhiBytesPerPixel(RHITextureFormat fmt) {
    switch (fmt) {
        case RHITextureFormat::RGBA8: return 4;
        case RHITextureFormat::RGB8:  return 3;
        case RHITextureFormat::R8:    return 1;
        case RHITextureFormat::Depth24Plus: return 4;
    }
    return 4;
}

// Uploads a fm::Texture to the GPU via the RHIDevice.
// Creates an RHITexture with the mapped format, then uploads the
// pixel data. Returns the RHITexture (or nullptr on failure).
//
// Note: RGB8 source pixels are expanded to RGBA8 with alpha=255
// during upload, since the RHI texture is created as RGBA8.
inline RHITexture* uploadTexture(RHIDevice& device,
                                 const Texture& texture) {
    if (!texture.isValid())
        return nullptr;

    RHITextureFormat rhiFormat = mapFormat(texture.format);

    auto tex = device.createTexture(texture.width, texture.height, rhiFormat);
    if (!tex)
        return nullptr;

    // If the formats are identical, upload directly.
    if (texture.format == TextureFormat::RGBA8 &&
        rhiFormat == RHITextureFormat::RGBA8) {
        tex->upload(texture.pixels.data(), texture.pixels.size());
        return tex.release();
    }

    // RGB8 → RGBA8: expand each 3-byte BGR pixel to 4-byte RGBA.
    if (texture.format == TextureFormat::RGB8 &&
        rhiFormat == RHITextureFormat::RGBA8) {
        std::size_t pixelCount = static_cast<std::size_t>(texture.width) *
                                 static_cast<std::size_t>(texture.height);
        std::vector<std::uint8_t> rgba(pixelCount * 4);
        for (std::size_t i = 0; i < pixelCount; ++i) {
            std::uint8_t r = texture.pixels[i * 3 + 0];
            std::uint8_t g = texture.pixels[i * 3 + 1];
            std::uint8_t b = texture.pixels[i * 3 + 2];
            rgba[i * 4 + 0] = r;
            rgba[i * 4 + 1] = g;
            rgba[i * 4 + 2] = b;
            rgba[i * 4 + 3] = 255;
        }
        tex->upload(rgba.data(), rgba.size());
        return tex.release();
    }

    // R8 → R8: direct upload.
    if (texture.format == TextureFormat::R8 &&
        rhiFormat == RHITextureFormat::R8) {
        tex->upload(texture.pixels.data(), texture.pixels.size());
        return tex.release();
    }

    // Unsupported combination: release the texture and return nullptr.
    return nullptr;
}

// Convenience: creates a sampler from the device.
inline RHISampler* createSampler(RHIDevice& device) {
    auto samp = device.createSampler();
    if (samp)
        return samp.release();
    return nullptr;
}

} // namespace texupload

} // namespace fm
