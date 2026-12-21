// ============================================================================
// FM Engine — Sprite Atlas (Step 18m)
// ----------------------------------------------------------------------------
// Packs many small sprites into a single texture ("atlas") so a 2D
// renderer can draw them with one bound texture. Each sprite gets a
// pixel rect and a normalized UV rect:
//
//     rect:  (x, y, w, h) in atlas texels
//     uvs:   u0 = x / atlasW,  v0 = 1 - (y + h) / atlasH  (V flipped,
//            image row 0 is the top of the texture)
//            u1 = (x+w) / atlasW, v1 = 1 - y / atlasH
//
// Packing is shelf (row) packing: sprites are placed left-to-right in
// the current row; when a sprite doesn't fit, a new row starts.
// A one-texel padding separates sprites so texture filtering never
// bleeds across sprite borders. The atlas owns the GPU texture and
// uploads pixel data per sprite region.
// ============================================================================
#pragma once

#include "../rhi/RHI.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// A sprite's rect in the atlas, in texels and normalized UVs.
struct SpriteRegion {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    Vec2 uv0{0.0f, 0.0f};  // bottom-left of the sprite in UV space
    Vec2 uv1{0.0f, 0.0f};  // top-right of the sprite in UV space

    bool valid() const { return w > 0 && h > 0; }

    // Normalized UV rect for a region in a texture of the given size
    // (V flipped: image row 0 is the top of the texture).
    static SpriteRegion make(int x, int y, int w, int h,
                             int textureWidth, int textureHeight) {
        SpriteRegion r;
        r.x = x;
        r.y = y;
        r.w = w;
        r.h = h;
        r.uv0 = Vec2(static_cast<float>(x) / textureWidth,
                     1.0f - static_cast<float>(y + h) / textureHeight);
        r.uv1 = Vec2(static_cast<float>(x + w) / textureWidth,
                     1.0f - static_cast<float>(y) / textureHeight);
        return r;
    }
};

// A texture atlas with shelf packing.
class SpriteAtlas {
public:
    // Creates an empty atlas texture of the given size (RGBA8).
    SpriteAtlas(RHIDevice& device, int width, int height,
                int padding = 1)
        : device_(device),
          width_(width),
          height_(height),
          padding_(padding < 0 ? 0 : padding) {
        texture_ = device_.createTexture(width_, height_,
                                         RHITextureFormat::RGBA8);
    }

    bool valid() const {
        return texture_ != nullptr && width_ > 0 && height_ > 0;
    }

    int width() const { return width_; }
    int height() const { return height_; }
    int padding() const { return padding_; }
    std::size_t spriteCount() const { return regions_.size(); }

    RHITexture* texture() const {
        return texture_ ? texture_.get() : nullptr;
    }

    // Packs a sprite of the given texel size into the atlas. Returns
    // the region (invalid if the sprite does not fit or the name is
    // already used).
    SpriteRegion addSprite(const std::string& name, int w, int h) {
        if (w <= 0 || h <= 0)
            return SpriteRegion{};
        if (!valid())
            return SpriteRegion{};
        if (regions_.find(name) != regions_.end())
            return SpriteRegion{};  // duplicate name

        // Advance to a new row if the sprite doesn't fit in the
        // current shelf row (only wrap once the row has content).
        if (cursorX_ > 0 && cursorX_ + w > width_) {
            cursorY_ += rowHeight_ + padding_;
            cursorX_ = 0;
            rowHeight_ = 0;
        }
        if (cursorY_ + h > height_)
            return SpriteRegion{};  // does not fit

        SpriteRegion r =
            SpriteRegion::make(cursorX_, cursorY_, w, h, width_, height_);
        regions_[name] = r;

        cursorX_ += w + padding_;
        rowHeight_ = std::max(rowHeight_, h);
        return r;
    }

    // Looks up a sprite's region. Returns nullptr if unknown.
    const SpriteRegion* region(const std::string& name) const {
        auto it = regions_.find(name);
        return it != regions_.end() ? &it->second : nullptr;
    }

    // Uploads RGBA8 pixel data for a named sprite into its atlas
    // rect. Returns false if the sprite is unknown or the byte count
    // does not match w*h*4.
    bool uploadSprite(const std::string& name, const std::uint8_t* pixels,
                      std::size_t bytes) {
        const SpriteRegion* r = region(name);
        if (!r || !texture_)
            return false;
        if (bytes != static_cast<std::size_t>(r->w * r->h * 4))
            return false;
        // Row-by-row upload into the texture's pixel buffer. Each
        // sprite row goes at byte offset
        // (y + rowIndex) * atlasWidth * 4 + x * 4.
        const std::uint8_t* row = pixels;
        for (int rowIndex = 0; rowIndex < r->h; ++rowIndex) {
            std::size_t offset =
                static_cast<std::size_t>(r->y + rowIndex) * width_ * 4 +
                static_cast<std::size_t>(r->x) * 4;
            texture_->upload(row, static_cast<std::size_t>(r->w) * 4,
                             offset);
            row += static_cast<std::size_t>(r->w) * 4;
        }
        return true;
    }

private:
    RHIDevice& device_;
    int width_;
    int height_;
    int padding_;
    std::unique_ptr<RHITexture> texture_;

    // Shelf packing cursor.
    int cursorX_ = 0;
    int cursorY_ = 0;
    int rowHeight_ = 0;

    std::unordered_map<std::string, SpriteRegion> regions_;
};

} // namespace fm
