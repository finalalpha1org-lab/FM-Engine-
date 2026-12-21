// ============================================================================
// FM Engine — TextServer: Font & Glyph Rendering System (Step 27w)
// ----------------------------------------------------------------------------
// A text rendering system that manages fonts, glyph atlases, and text
// layout. Ported from Godot's TextServer (MIT licensed).
//
//   Glyph         — a single character's metrics (advance, bearing, atlas UV)
//   Font          — collection of glyphs with metadata (name, size, ascent, descent)
//   FontAtlas     — bitmap atlas storing glyph images, with packing
//   TextLayout    — positioned glyph instances for rendering
//   TextServer    — manages fonts, creates layouts, measures text
//
// The system is pure CPU-side: fonts can be built programmatically or
// from bitmap data, and layouts produce positioned glyph data ready for
// the renderer. No GPU dependency for the core logic.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include "core/Image.h"
#include "core/Math.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Glyph — metrics for a single character
// ============================================================================

// A glyph describes one character's rendering metrics: where it sits
// relative to the pen position, how much space it consumes, and where
// its pixel data lives in the font atlas.
struct Glyph {
    uint32_t charCode = 0;          // Unicode code point
    Vec2     offset{0.0f, 0.0f};    // bearing from pen to glyph top-left
    Vec2     advance{0.0f, 0.0f};   // advance to next pen position
    int      atlasX = 0;            // atlas pixel X
    int      atlasY = 0;            // atlas pixel Y
    int      atlasWidth = 0;        // atlas region width
    int      atlasHeight = 0;       // atlas region height
    bool     valid = false;         // false if glyph is missing

    bool operator==(const Glyph& o) const {
        return charCode == o.charCode && advance == o.advance &&
               offset == o.offset && valid == o.valid;
    }
};

// ============================================================================
// Font — collection of glyphs with metadata
// ============================================================================

// A font holds glyph metrics for a range of characters, along with
// font metadata (name, size, ascent, descent). Glyphs can be added
// programmatically or loaded from a bitmap font atlas.
class Font {
public:
    Font() = default;

    // ---- Metadata ----

    std::string name = "default";
    int size = 16;                 // pixel size
    float ascent = 14.0f;          // height above baseline
    float descent = 4.0f;          // height below baseline
    float lineSpacing = 18.0f;     // default line height

    // ---- Glyph management ----

    // Adds a glyph for a character. Replaces existing if present.
    void addGlyph(const Glyph& g) { glyphs_[g.charCode] = g; }

    // Adds a glyph with simplified metrics (common case).
    void addGlyph(uint32_t charCode, float advanceX, float advanceY,
                  float offsetX, float offsetY,
                  int atlasX = 0, int atlasY = 0,
                  int atlasWidth = 0, int atlasHeight = 0) {
        Glyph g;
        g.charCode = charCode;
        g.advance = Vec2(advanceX, advanceY);
        g.offset = Vec2(offsetX, offsetY);
        g.atlasX = atlasX;
        g.atlasY = atlasY;
        g.atlasWidth = atlasWidth;
        g.atlasHeight = atlasHeight;
        g.valid = true;
        glyphs_[charCode] = g;
    }

    // Removes a glyph.
    void removeGlyph(uint32_t charCode) { glyphs_.erase(charCode); }

    // Gets a glyph. Returns a default invalid glyph if not found.
    Glyph getGlyph(uint32_t charCode) const {
        auto it = glyphs_.find(charCode);
        if (it == glyphs_.end()) return Glyph{};
        return it->second;
    }

    bool hasGlyph(uint32_t charCode) const {
        return glyphs_.find(charCode) != glyphs_.end();
    }

    // Iterates over all glyphs.
    const std::unordered_map<uint32_t, Glyph>& glyphs() const { return glyphs_; }

    size_t glyphCount() const { return glyphs_.size(); }

    // ---- Metrics ----

    // Returns the horizontal advance for a character (0 if not found).
    float getAdvance(uint32_t charCode) const {
        auto it = glyphs_.find(charCode);
        return it != glyphs_.end() ? it->second.advance.x : 0.0f;
    }

    // Total height of a line of text (ascent + descent).
    float lineHeight() const { return ascent + descent; }

    // Minimum char code in the font.
    uint32_t firstChar() const {
        if (glyphs_.empty()) return 0;
        uint32_t min = glyphs_.begin()->first;
        for (const auto& [code, _] : glyphs_) {
            if (code < min) min = code;
        }
        return min;
    }

    // Maximum char code in the font.
    uint32_t lastChar() const {
        if (glyphs_.empty()) return 0;
        uint32_t max = glyphs_.begin()->first;
        for (const auto& [code, _] : glyphs_) {
            if (code > max) max = code;
        }
        return max;
    }

    void clear() { glyphs_.clear(); }

private:
    std::unordered_map<uint32_t, Glyph> glyphs_;
};

// ============================================================================
// FontAtlas — bitmap atlas for glyph storage
// ============================================================================

// A font atlas is a single bitmap image where glyph pixel data is
// packed. The atlas tracks its dimensions and a simple shelf-packer
// for placing new glyph regions.
struct FontAtlas {
    Image     image;              // atlas pixel data (grayscale alpha)
    int       width = 0;          // atlas width in pixels
    int       height = 0;         // atlas height in pixels
    int       cursorX = 0;        // next free X position
    int       cursorY = 0;        // next free Y position
    int       rowHeight = 0;      // current row height

    FontAtlas() = default;

    // Creates an atlas of the given size.
    void create(int w, int h) {
        width = w;
        height = h;
        image = Image(w, h, ImageFormat::L8);
        cursorX = 0;
        cursorY = 0;
        rowHeight = 0;
    }

    // Packs a region for a glyph. Returns (x, y) or (-1, -1) if no space.
    Vec2 pack(int gw, int gh) {
        if (cursorX + gw > width) {
            cursorX = 0;
            cursorY += rowHeight + 1;
            rowHeight = 0;
        }
        if (cursorY + gh > height) return Vec2(-1.0f, -1.0f);

        Vec2 pos(static_cast<float>(cursorX), static_cast<float>(cursorY));
        cursorX += gw + 1;
        if (gh > rowHeight) rowHeight = gh;
        return pos;
    }

    // Copies pixel data from a source image into the atlas at (x, y).
    void blit(int x, int y, const Image& src) {
        for (int sy = 0; sy < src.height(); ++sy) {
            for (int sx = 0; sx < src.width(); ++sx) {
                int tx = x + sx;
                int ty = y + sy;
                if (tx >= 0 && tx < width && ty >= 0 && ty < height) {
                    uint8_t r = src.get_pixel_r(sx, sy);
                    image.put_pixel(tx, ty, r, r, r, 255);
                }
            }
        }
    }

    bool isValid() const { return width > 0 && height > 0; }
};

// ============================================================================
// TextLayout — positioned glyph instances for rendering
// ============================================================================

// A glyph instance in a text layout: which glyph, where it's drawn,
// and its atlas coordinates.
struct GlyphInstance {
    Glyph  glyph;              // glyph metrics
    Vec2   position;           // world-space draw position
    uint32_t charCode = 0;     // character code
};

// Text alignment options.
enum class TextHAlign {
    Left,
    Center,
    Right,
};

enum class TextVAlign {
    Top,
    Center,
    Bottom,
    Baseline,
};

// Options for creating a text layout.
struct TextLayoutOptions {
    float spacing = 0.0f;          // extra spacing between glyphs
    float lineSpacing = 0.0f;      // extra line spacing (0 = font default)
    bool  wordWrap = false;        // wrap at word boundaries
    int   maxWidth = 0;            // max width for wrapping (0 = no wrap)
    TextHAlign hAlign = TextHAlign::Left;
    TextVAlign vAlign = TextVAlign::Top;
};

// A text layout holds positioned glyph instances and the total
// bounding box, ready for rendering.
class TextLayout {
public:
    TextLayout() = default;

    // ---- Glyph instances ----

    const std::vector<GlyphInstance>& glyphs() const { return glyphs_; }
    const GlyphInstance& glyphAt(size_t i) const { return glyphs_.at(i); }
    size_t glyphCount() const { return glyphs_.size(); }

    // ---- Bounding box ----

    Vec2 size{0.0f, 0.0f};          // total bounding box
    Vec2 position{0.0f, 0.0f};      // top-left position

    // Number of lines in the layout.
    int lineCount() const { return lineCount_; }

    // Gets the line height for a given line index.
    float lineHeightAt(int line) const {
        return line < 0 || line >= lineHeights_.size()
            ? 0.0f : lineHeights_[line];
    }

    const std::vector<float>& lineHeights() const { return lineHeights_; }

    // ---- Accessors ----

    bool empty() const { return glyphs_.empty(); }

    void clear() {
        glyphs_.clear();
        lineHeights_.clear();
        lineCount_ = 0;
    }

private:
    std::vector<GlyphInstance> glyphs_;
    std::vector<float> lineHeights_;
    int lineCount_ = 0;

    // Build internal line data — called by TextServer.
    friend class TextServer;
    void addLine(float height) {
        lineHeights_.push_back(height);
        lineCount_ = static_cast<int>(lineHeights_.size());
    }
    void addGlyphInstance(GlyphInstance gi) { glyphs_.push_back(std::move(gi)); }
};

// ============================================================================
// TextServer — manages fonts and creates text layouts
// ============================================================================

// TextServer manages a collection of fonts and produces text layouts
// from strings. It handles glyph lookup, measurement, alignment, and
// word wrapping.
class TextServer {
public:
    TextServer() = default;

    // ---- Font management ----

    // Registers a font. Returns true on success, false if a font with
    // the same name already exists.
    bool addFont(const std::string& name, const Font& font) {
        if (fonts_.find(name) != fonts_.end()) return false;
        fonts_[name] = font;
        return true;
    }

    // Registers a font (takes ownership).
    Font& addFont(const std::string& name, Font&& font) {
        auto it = fonts_.find(name);
        if (it != fonts_.end()) return it->second;
        auto [newIt, _] = fonts_.emplace(name, std::move(font));
        return newIt->second;
    }

    // Removes a font. Returns true if removed.
    bool removeFont(const std::string& name) {
        return fonts_.erase(name) > 0;
    }

    // Gets a font. Returns nullptr if not found.
    Font* getFont(const std::string& name) {
        auto it = fonts_.find(name);
        return it != fonts_.end() ? &it->second : nullptr;
    }

    const Font* getFont(const std::string& name) const {
        auto it = fonts_.find(name);
        return it != fonts_.end() ? &it->second : nullptr;
    }

    bool hasFont(const std::string& name) const {
        return fonts_.find(name) != fonts_.end();
    }

    size_t fontCount() const { return fonts_.size(); }

    // ---- Measurement ----

    // Measures the total size of a text string using the given font.
    Vec2 measureText(const std::string& fontName, const std::string& text) const {
        const Font* font = getFont(fontName);
        if (!font) return Vec2(0, 0);
        return measureText(*font, text);
    }

    // Measures the total size of a text string using a given font.
    Vec2 measureText(const Font& font, const std::string& text) const {
        float totalWidth = 0.0f;
        float maxLineHeight = (font.lineSpacing > 0.0f) ? font.lineSpacing
                                                         : font.lineHeight();
        int lines = 1;

        for (size_t i = 0; i < text.size(); ++i) {
            uint32_t code = static_cast<uint32_t>(
                static_cast<unsigned char>(text[i]));
            Glyph g = font.getGlyph(code);
            if (g.valid) {
                totalWidth += g.advance.x;
            } else {
                // Missing glyph — use a default width.
                totalWidth += font.size * 0.5f;
            }
        }

        return Vec2(totalWidth, static_cast<float>(lines) * maxLineHeight);
    }

    // Measures text with wrapping options.
    Vec2 measureText(const std::string& fontName, const std::string& text,
                     const TextLayoutOptions& opts) const {
        const Font* font = getFont(fontName);
        if (!font) return Vec2(0, 0);
        return measureText(*font, text, opts);
    }

    Vec2 measureText(const Font& font, const std::string& text,
                     const TextLayoutOptions& opts) const {
        float maxWidth = 0.0f;
        float totalHeight = 0.0f;
        float lineHeight = (opts.lineSpacing > 0.0f)
            ? font.lineHeight() + opts.lineSpacing
            : (font.lineSpacing > 0.0f ? font.lineSpacing : font.lineHeight());

        if (opts.wordWrap && opts.maxWidth > 0) {
            // Split into words and wrap.
            size_t start = 0;
            int lines = 1;
            float currentWidth = 0.0f;
            float lineWidth = 0.0f;

            for (size_t i = 0; i <= text.size(); ++i) {
                if (i == text.size() || text[i] == ' ') {
                    float wordWidth = 0.0f;
                    for (size_t j = start; j < i; ++j) {
                        wordWidth += font.getAdvance(
                            static_cast<uint32_t>(
                                static_cast<unsigned char>(text[j])));
                    }

                    if (currentWidth + wordWidth > opts.maxWidth && currentWidth > 0) {
                        if (lineWidth > maxWidth) maxWidth = lineWidth;
                        lines++;
                        currentWidth = wordWidth;
                        lineWidth = wordWidth;
                    } else {
                        currentWidth += wordWidth;
                        lineWidth += wordWidth;
                    }

                    if (i < text.size()) {
                        float spaceW = font.getAdvance(' ');
                        currentWidth += spaceW + opts.spacing;
                        lineWidth += spaceW + opts.spacing;
                    }
                    start = i + 1;
                }
            }
            if (lineWidth > maxWidth) maxWidth = lineWidth;
            totalHeight = static_cast<float>(lines) * lineHeight;
        } else {
            float currentWidth = 0.0f;
            for (size_t i = 0; i < text.size(); ++i) {
                currentWidth += font.getAdvance(
                    static_cast<uint32_t>(
                        static_cast<unsigned char>(text[i])));
                if (i + 1 < text.size()) {
                    currentWidth += opts.spacing;
                }
            }
            maxWidth = currentWidth;
            totalHeight = lineHeight;
        }

        return Vec2(maxWidth, totalHeight);
    }

    // ---- Layout creation ----

    // Creates a text layout from a string. Returns an empty layout if
    // the font is not found.
    TextLayout createTextLayout(const std::string& fontName,
                                const std::string& text,
                                const TextLayoutOptions& opts = {}) const;

    // Creates a text layout from a string with a direct font reference.
    TextLayout createTextLayout(const Font& font,
                                const std::string& text,
                                const TextLayoutOptions& opts = {}) const;

    // ---- Font atlas ----

    // Creates a font atlas of the given size.
    FontAtlas createAtlas(int width, int height) {
        FontAtlas atlas;
        atlas.create(width, height);
        return atlas;
    }

    // Packs glyphs from a font into an atlas. Returns the positions
    // map (charCode → (x, y)). Glyphs that don't fit are skipped.
    std::unordered_map<uint32_t, Vec2> packFontToAtlas(FontAtlas& atlas,
                                                        const Font& font) {
        std::unordered_map<uint32_t, Vec2> positions;
        for (const auto& [code, glyph] : font.glyphs()) {
            Vec2 pos = atlas.pack(glyph.atlasWidth, glyph.atlasHeight);
            if (pos.x < 0.0f) break; // no more space
            positions[code] = pos;
        }
        return positions;
    }

private:
    std::unordered_map<std::string, Font> fonts_;
};

// ============================================================================
// Inline implementation: TextLayout creation
// ============================================================================

inline TextLayout TextServer::createTextLayout(const Font& font,
                                               const std::string& text,
                                               const TextLayoutOptions& opts) const {
    TextLayout layout;
    float lineHeight = (opts.lineSpacing > 0.0f)
        ? font.lineHeight() + opts.lineSpacing
        : (font.lineSpacing > 0.0f ? font.lineSpacing : font.lineHeight());

    // Measure the full text to determine layout dimensions.
    Vec2 measured = measureText(font, text, opts);
    layout.size = measured;

    // Compute vertical offset based on alignment.
    float yOffset = 0.0f;
    switch (opts.vAlign) {
        case TextVAlign::Top:    yOffset = 0.0f; break;
        case TextVAlign::Center: yOffset = -measured.y * 0.5f; break;
        case TextVAlign::Bottom: yOffset = -measured.y; break;
        case TextVAlign::Baseline: yOffset = -font.ascent; break;
    }

    // Split into lines if wrapping.
    std::vector<std::string> lines;
    if (opts.wordWrap && opts.maxWidth > 0) {
        size_t start = 0;
        float currentWidth = 0.0f;
        std::string currentLine;
        for (size_t i = 0; i <= text.size(); ++i) {
            if (i == text.size() || text[i] == ' ') {
                uint32_t code = (i < text.size())
                    ? static_cast<uint32_t>(static_cast<unsigned char>(text[i])) : 0;
                float wordWidth = 0.0f;
                for (size_t j = start; j < i; ++j) {
                    wordWidth += font.getAdvance(
                        static_cast<uint32_t>(
                            static_cast<unsigned char>(text[j])));
                }

                if (currentWidth + wordWidth > opts.maxWidth && !currentLine.empty()) {
                    lines.push_back(currentLine);
                    currentLine.clear();
                    currentWidth = 0.0f;
                }

                for (size_t j = start; j < i; ++j) {
                    currentLine += text[j];
                    currentWidth += font.getAdvance(
                        static_cast<uint32_t>(
                            static_cast<unsigned char>(text[j])));
                }

                if (i < text.size()) {
                    currentLine += ' ';
                    currentWidth += font.getAdvance(' ');
                }
                start = i + 1;
            }
        }
        if (!currentLine.empty()) lines.push_back(currentLine);
    } else {
        lines.push_back(text);
    }

    // Position glyphs in each line.
    float penY = layout.position.y + yOffset + font.ascent;
    for (const auto& line : lines) {
        // Measure line width for horizontal alignment.
        float lineWidth = 0.0f;
        for (char c : line) {
            lineWidth += font.getAdvance(
                static_cast<uint32_t>(static_cast<unsigned char>(c)));
        }

        float penX = layout.position.x;
        switch (opts.hAlign) {
            case TextHAlign::Left:   penX += 0.0f; break;
            case TextHAlign::Center: penX += (measured.x - lineWidth) * 0.5f; break;
            case TextHAlign::Right:  penX += measured.x - lineWidth; break;
        }

        layout.addLine(lineHeight);

        for (char c : line) {
            uint32_t code = static_cast<uint32_t>(
                static_cast<unsigned char>(c));
            Glyph g = font.getGlyph(code);

            GlyphInstance gi;
            gi.glyph = g;
            gi.charCode = code;
            gi.position = Vec2(penX + g.offset.x, penY - g.offset.y);

            layout.addGlyphInstance(std::move(gi));

            penX += g.advance.x + opts.spacing;
        }

        penY += lineHeight + opts.spacing;
    }

    return layout;
}

inline TextLayout TextServer::createTextLayout(const std::string& fontName,
                                               const std::string& text,
                                               const TextLayoutOptions& opts) const {
    const Font* font = getFont(fontName);
    if (!font) return TextLayout{};
    return createTextLayout(*font, text, opts);
}

} // namespace fm
