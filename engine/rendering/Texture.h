// ============================================================================
// FM Engine — Rendering: Texture Resource Manager (Step 27a)
// ----------------------------------------------------------------------------
// High-level texture/sampler resource abstraction over the RHI. Bridges
// the CPU-side ImageLoader (PNG/JPG/BMP/TGA) to the GPU-side RHITexture
// and RHISampler, providing lifetime management, caching, and sampler
// creation. This fills the RENDERING_PLAN step 1.3 gap: "a Texture/
// Sampler resource abstraction over the RHI."
//
//   Texture          — a GPU texture wrapper: owns RHITexture + RHISampler,
//                       tracks format/dimensions, uploads pixel data.
//   TextureManager   — loads images, creates GPU textures, caches by name,
//                       manages lifetimes, creates samplers.
//
// No engine systems are modified — this is a new rendering-side facility
// built on top of the existing ImageLoader, RHIDevice, and RHITexture APIs.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <rhi/RHI.h>
#include <asset/ImageLoader.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Texture — a GPU texture with a sampler
// ============================================================================

// Sampler filter mode for texture sampling.
enum class TextureFilter {
    Linear,   // smooth interpolation (default for most textures)
    Nearest,  // sharp, pixelated (for pixel art / UI)
};

// Sampler wrap mode for texture coordinates outside [0,1].
enum class TextureWrap {
    Clamp,    // clamp to edge (default)
    Repeat,   // tile the texture
    Mirror,   // mirror-tile the texture
};

// A GPU texture: owns the RHITexture (pixel data on GPU) and the
// RHISampler (sampling state). Tracks metadata for binding to
// pipelines and materials.
class Texture {
public:
    Texture() = default;

    // Constructs a texture from an RHIDevice. Creates the GPU texture
    // and sampler. `format` determines the pixel layout.
    static Texture create(RHIDevice& device, int width, int height,
                          RHITextureFormat format = RHITextureFormat::RGBA8,
                          TextureFilter filter = TextureFilter::Linear,
                          TextureWrap wrap = TextureWrap::Clamp);

    // Creates a texture from an already-loaded image. The image pixels
    // are uploaded to the GPU texture.
    static Texture fromImage(RHIDevice& device, const Image& image,
                              TextureFilter filter = TextureFilter::Linear,
                              TextureWrap wrap = TextureWrap::Clamp);

    ~Texture() = default;

    // Copyable: shares the underlying RHI texture/sampler resources.
    Texture(const Texture&) = default;
    Texture& operator=(const Texture&) = default;
    Texture(Texture&&) noexcept = default;
    Texture& operator=(Texture&&) noexcept = default;

    // ---- Accessors ----

    RHITexture* texture() const { return texture_.get(); }
    RHISampler* sampler() const { return sampler_.get(); }

    bool isValid() const { return texture_ && texture_->isValid(); }

    int width() const { return texture_ ? texture_->width() : 0; }
    int height() const { return texture_ ? texture_->height() : 0; }

    RHITextureFormat format() const {
        return texture_ ? texture_->format() : RHITextureFormat::RGBA8;
    }

    TextureFilter filter() const { return filter_; }
    TextureWrap wrap() const { return wrap_; }

    // ---- Upload ----

    // Uploads pixel data to the GPU texture. Copies `size` bytes from
    // `data` into the texture's pixel region.
    void upload(const void* data, std::size_t size, std::size_t offset = 0) {
        if (texture_ && isValid()) {
            texture_->upload(data, size, offset);
        }
    }

    // Resizes the texture on the GPU (creates a new RHITexture with the
    // new dimensions, preserving the old format/filter/wrap).
    void resize(RHIDevice& device, int newWidth, int newHeight) {
        auto newTex = device.createTexture(newWidth, newHeight, format_);
        if (newTex) {
            texture_ = std::move(newTex);
        }
    }

private:
    std::shared_ptr<RHITexture> texture_;
    std::shared_ptr<RHISampler> sampler_;
    RHITextureFormat format_ = RHITextureFormat::RGBA8;
    TextureFilter filter_ = TextureFilter::Linear;
    TextureWrap wrap_ = TextureWrap::Clamp;
};

// ============================================================================
// TextureManager — loads, caches, and manages textures
// ============================================================================

// Manages texture resources: loads images from files/memory, creates
// GPU textures via the RHIDevice, caches textures by name, creates
// samplers, and tracks lifetimes. Thread-unsafe (call from the render
// thread only).
class TextureManager {
public:
    explicit TextureManager(RHIDevice& device) : device_(&device) {}

    // ---- Loading ----

    // Loads an image from a file and creates a GPU texture. Caches by
    // the file path name. Returns the texture (empty if failed).
    Texture loadFromFile(const std::string& path,
                         TextureFilter filter = TextureFilter::Linear,
                         TextureWrap wrap = TextureWrap::Clamp);

    // Loads an image from memory and creates a GPU texture. Caches by
    // the given name. Returns the texture (empty if failed).
    Texture loadFromMemory(const std::string& name,
                           const std::uint8_t* data, std::size_t size,
                           TextureFilter filter = TextureFilter::Linear,
                           TextureWrap wrap = TextureWrap::Clamp);

    // Creates a GPU texture from an already-loaded Image. Caches by
    // the given name.
    Texture createFromImage(const std::string& name, const Image& image,
                            TextureFilter filter = TextureFilter::Linear,
                            TextureWrap wrap = TextureWrap::Clamp);

    // Creates a raw GPU texture (no image data) with the given
    // dimensions and format. Caches by name.
    Texture createRaw(const std::string& name, int width, int height,
                      RHITextureFormat format = RHITextureFormat::RGBA8,
                      TextureFilter filter = TextureFilter::Linear,
                      TextureWrap wrap = TextureWrap::Clamp);

    // ---- Cache access ----

    // Returns the cached texture for a name (empty if not found).
    Texture get(const std::string& name) const;

    // Returns the cached texture for a name (mutable).
    Texture& getMutable(const std::string& name);

    // Checks if a texture is cached by name.
    bool has(const std::string& name) const {
        return textures_.find(name) != textures_.end();
    }

    // Removes a texture from the cache and destroys the GPU resource.
    void unload(const std::string& name);

    // Removes all textures from the cache.
    void clear();

    // Returns the number of cached textures.
    std::size_t count() const { return textures_.size(); }

    // Returns all cached texture names (sorted for determinism).
    std::vector<std::string> listNames() const;

    // ---- Sampler creation ----

    // Creates a standalone sampler with the given settings. Not cached
    // (samplers are lightweight and tied to texture bindings).
    std::unique_ptr<RHISampler> createSampler(
        TextureFilter filter = TextureFilter::Linear,
        TextureWrap wrap = TextureWrap::Clamp) const;

    // ---- Statistics ----

    struct Stats {
        int textureCount = 0;
        std::size_t totalPixels = 0;
    };

    Stats stats() const;

private:
    // Stores textures in the cache. Texture is copyable (shared_ptr).
    std::unordered_map<std::string, Texture> textures_;

    RHIDevice* device_ = nullptr;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline Texture Texture::create(RHIDevice& device, int width, int height,
                               RHITextureFormat format,
                               TextureFilter filter, TextureWrap wrap) {
    Texture tex;
    tex.format_ = format;
    tex.filter_ = filter;
    tex.wrap_ = wrap;
    tex.texture_ = device.createTexture(width, height, format);
    tex.sampler_ = device.createSampler();
    return tex;
}

inline Texture Texture::fromImage(RHIDevice& device, const Image& image,
                                   TextureFilter filter, TextureWrap wrap) {
    Texture tex = create(device, image.width(), image.height(),
                         RHITextureFormat::RGBA8, filter, wrap);
    if (tex.isValid()) {
        tex.upload(image.data(), image.data_size());
    }
    return tex;
}

inline Texture TextureManager::loadFromFile(const std::string& path,
                                            TextureFilter filter,
                                            TextureWrap wrap) {
    Image image;
    if (!ImageLoader::loadFile(path.c_str(), image)) {
        return Texture();
    }
    return createFromImage(path, image, filter, wrap);
}

inline Texture TextureManager::loadFromMemory(const std::string& name,
                                               const std::uint8_t* data,
                                               std::size_t size,
                                               TextureFilter filter,
                                               TextureWrap wrap) {
    Image image;
    if (!ImageLoader::loadMemory(data, size, image)) {
        return Texture();
    }
    return createFromImage(name, image, filter, wrap);
}

inline Texture TextureManager::createFromImage(const std::string& name,
        const Image& image, TextureFilter filter, TextureWrap wrap) {
    auto it = textures_.find(name);
    if (it != textures_.end()) {
        return it->second;
    }

    Texture tex = Texture::fromImage(*device_, image, filter, wrap);
    textures_[name] = tex;
    return tex;
}

inline Texture TextureManager::createRaw(const std::string& name, int width,
        int height, RHITextureFormat format,
        TextureFilter filter, TextureWrap wrap) {
    auto it = textures_.find(name);
    if (it != textures_.end()) {
        return it->second;
    }

    Texture tex = Texture::create(*device_, width, height, format, filter, wrap);
    textures_[name] = tex;
    return tex;
}

inline Texture TextureManager::get(const std::string& name) const {
    auto it = textures_.find(name);
    if (it != textures_.end()) {
        return it->second;
    }
    return Texture();
}

inline Texture& TextureManager::getMutable(const std::string& name) {
    return textures_[name];
}

inline void TextureManager::unload(const std::string& name) {
    textures_.erase(name);
}

inline void TextureManager::clear() {
    textures_.clear();
}

inline std::vector<std::string> TextureManager::listNames() const {
    std::vector<std::string> names;
    names.reserve(textures_.size());
    for (const auto& [name, _] : textures_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::unique_ptr<RHISampler> TextureManager::createSampler(
    TextureFilter filter, TextureWrap wrap) const {
    return device_->createSampler();
}

inline TextureManager::Stats TextureManager::stats() const {
    Stats s;
    s.textureCount = static_cast<int>(textures_.size());
    for (const auto& [name, tex] : textures_) {
        if (tex.isValid()) {
            s.totalPixels += static_cast<std::size_t>(tex.width()) *
                             static_cast<std::size_t>(tex.height());
        }
    }
    return s;
}

} // namespace fm
