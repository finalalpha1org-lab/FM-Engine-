// ============================================================================
// FM Engine — Rendering: Sprite Framesheet Parser (Step 27u)
// ----------------------------------------------------------------------------
// Parses sprite sheet metadata into structured frame data, ported from
// Godot's `SpriteFrames` resource (MIT licensed). Supports common
// sprite sheet layouts: grid-based (uniform tile size) and packed
// (individual frame rects). Frames can have per-frame durations for
// animation and loop settings.
//
//   FrameLayout  — how frames are laid out in the sheet (grid, packed)
//   SheetFrame    — a single frame: region + optional duration
//   SpriteSheet   — the parsed sprite sheet: tileset info, frames,
//                   lookup, and serialization
//
// No engine systems are modified — this is a new rendering-side
// facility building on SpriteAtlas and SpriteAnimation.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/Math.h"
#include "rendering/SpriteAtlas.h"

namespace fm {

// ============================================================================
// FrameLayout — how frames are arranged in the sprite sheet
// ============================================================================

enum class FrameLayout {
    Grid,     // Uniform grid: all frames are tileSize, arranged in rows
    Packed,   // Frames have individual rects (auto-packed or manual)
};

// ============================================================================
// SheetFrame — a single frame with region and optional duration
// ============================================================================

// A single frame in a sprite sheet. Stores the atlas region and
// optional per-frame duration for animation.
struct SheetFrame {
    SpriteRegion region;    // position in the atlas
    float duration = 0.0f;  // seconds (0 = use default frame rate)
    int index = 0;          // frame index in the sequence

    bool isValid() const { return region.valid(); }

    // Converts this frame's region to a SpriteRegion with UVs for
    // the given atlas dimensions.
    SpriteRegion toRegion(int atlasWidth, int atlasHeight) const {
        return SpriteRegion::make(region.x, region.y,
                                  region.w, region.h,
                                  atlasWidth, atlasHeight);
    }
};

// ============================================================================
// SpriteSheet — a parsed sprite sheet
// ============================================================================

// A sprite sheet with parsed frame data. Supports grid-based and
// packed layouts, per-frame durations, and serialization.
class SpriteSheet {
public:
    SpriteSheet() = default;

    explicit SpriteSheet(const std::string& name) : name_(name) {}

    // ---- Identity ----

    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    // ---- Layout ----

    void setLayout(FrameLayout layout) { layout_ = layout; }
    FrameLayout layout() const { return layout_; }

    void setAtlasSize(int w, int h) { atlasWidth_ = w; atlasHeight_ = h; }
    int atlasWidth() const { return atlasWidth_; }
    int atlasHeight() const { return atlasHeight_; }

    // ---- Grid layout ----

    // Sets grid layout parameters and auto-generates frames.
    // Frames are arranged left-to-right, top-to-bottom, each of
    // tileSize, with the given number of columns.
    void setGridLayout(int columns, int tileWidth, int tileHeight,
                       int frameCount = 0) {
        layout_ = FrameLayout::Grid;
        columns_ = columns;
        tileWidth_ = tileWidth;
        tileHeight_ = tileHeight;
        atlasWidth_ = columns * tileWidth;
        frames_.clear();

        if (frameCount <= 0) {
            // Auto-compute: fill the atlas width.
            frameCount = columns * (atlasHeight_ / tileHeight_);
            if (atlasHeight_ <= 0) frameCount = columns;
        }

        // Compute atlas height from frame count.
        int rows = (frameCount + columns - 1) / columns;
        atlasHeight_ = rows * tileHeight_;

        for (int i = 0; i < frameCount; ++i) {
            int col = i % columns;
            int row = i / columns;
            SheetFrame frame;
            frame.region = SpriteRegion::make(
                col * tileWidth, row * tileHeight,
                tileWidth, tileHeight,
                atlasWidth_, atlasHeight_ > 0 ? atlasHeight_ : tileHeight);
            frame.index = i;
            frames_.push_back(frame);
        }
    }

    // ---- Packed layout ----

    // Adds a frame with an explicit rect.
    void addPackedFrame(int x, int y, int w, int h, float duration = 0.0f) {
        layout_ = FrameLayout::Packed;
        SheetFrame frame;
        frame.region = SpriteRegion::make(x, y, w, h,
                                          atlasWidth_, atlasHeight_);
        frame.duration = duration;
        frame.index = static_cast<int>(frames_.size());
        frames_.push_back(frame);
    }

    // Adds a frame from an existing SpriteRegion.
    void addFrame(const SpriteRegion& region, float duration = 0.0f) {
        SheetFrame frame;
        frame.region = region;
        frame.duration = duration;
        frame.index = static_cast<int>(frames_.size());
        frames_.push_back(frame);
    }

    // ---- Frame access ----

    std::size_t frameCount() const { return frames_.size(); }
    bool isEmpty() const { return frames_.empty(); }

    const SheetFrame& getFrame(int index) const {
        static SheetFrame empty;
        if (index < 0 || index >= static_cast<int>(frames_.size())) {
            return empty;
        }
        return frames_[index];
    }

    const std::vector<SheetFrame>& frames() const { return frames_; }
    std::vector<SheetFrame>& frames() { return frames_; }

    // Returns the frame regions as SpriteRegions with UVs.
    std::vector<SpriteRegion> getRegions() const {
        std::vector<SpriteRegion> result;
        result.reserve(frames_.size());
        for (const auto& frame : frames_) {
            result.push_back(frame.toRegion(atlasWidth_, atlasHeight_));
        }
        return result;
    }

    // ---- Default frame rate ----

    void setDefaultFrameRate(float rate) { defaultFrameRate_ = rate; }
    float defaultFrameRate() const { return defaultFrameRate_; }

    // ---- Loop ----

    void setLoop(bool loop) { loop_ = loop; }
    bool loop() const { return loop_; }

    // ---- Animation clip integration ----

    // Converts the parsed frames to a SpriteAnimationClip for use
    // with SpriteAnimator.
    // (Forward-declared to avoid circular dependency; implemented
    //  in SpriteFramesheet.cpp.)
    struct AnimClipData {
        std::vector<SpriteRegion> regions;
        float frameRate = 12.0f;
        bool loop = true;
    };
    AnimClipData toAnimClipData() const;

    // ---- Serialization ----

    // Serializes the sheet to a simple string format.
    std::string serialize() const;

    // Deserializes from a string produced by serialize().
    bool deserialize(const std::string& data);

    // Clears all frames and resets layout.
    void clear() {
        frames_.clear();
        layout_ = FrameLayout::Grid;
        columns_ = 1;
        tileWidth_ = 1;
        tileHeight_ = 1;
        atlasWidth_ = 0;
        atlasHeight_ = 0;
        defaultFrameRate_ = 12.0f;
        loop_ = true;
    }

private:
    std::string name_;
    FrameLayout layout_ = FrameLayout::Grid;
    int atlasWidth_ = 0;
    int atlasHeight_ = 0;

    int columns_ = 1;
    int tileWidth_ = 1;
    int tileHeight_ = 1;

    float defaultFrameRate_ = 12.0f;
    bool loop_ = true;

    std::vector<SheetFrame> frames_;
};

} // namespace fm
