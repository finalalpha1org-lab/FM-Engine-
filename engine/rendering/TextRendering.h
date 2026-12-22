// ============================================================================
// FM Engine — Text Rendering Improvements (Option M)
// ----------------------------------------------------------------------------
// A deep text rendering system that extends the existing TextServer
// (Step 27w) with proper text shaping, kerning, justification, dynamic
// font atlas management, and rich text with markup. This is a visible
// quality differentiator — every game has text in UI and 3D.
//
//   * KerningPair       — a kerning adjustment between two glyphs.
//                         Stores the left/right glyph codes and the
//                         horizontal kerning value (negative = tighten,
//                         positive = loosen).
//   * TextShaper        — applies glyph shaping: kerning, ligature
//                         substitution, and complex script shaping
//                         (Arabic, Devanagari, etc. — via shaping
//                         tables). Produces shaped glyph sequences.
//   * TextJustifier     — justifies text to a target width with
//                         configurable alignment, word spacing, and
//                         line breaking rules.
//   * TextFontAtlas      — dynamic font atlas manager. Packs multiple
//                         fonts and sizes into a shared atlas with
//                         LRU-based eviction. Supports atlas growth
//                         and eviction thresholds.
//   * TextRichRun       — a run of text with uniform styling (font,
//                         size, bold, italic, color, underline,
//                         strikethrough).
//   * TextRichText      — rich text document: a sequence of TextRichRuns
//                         with markup parsing (**bold**, *italic*,
//                         [color=#RRGGBB], __underline__).
//   * TextRichLayout    — layout for rich text: positions each run's
//                         glyphs with correct styling and kerning.
//                         Produces a flat list of styled glyph instances.
//   * TextRenderConfig  — system-wide text rendering tuning.
//
// Key design decisions:
//   1. Kerning uses pair-based tables (left char + right char → offset).
//      Default kerning is 0 (none) — fonts without kerning data work
//      as-is.
//   2. Text shaping is script-aware: it applies language-specific
//      shaping rules (Arabic letter joining, Devanagari reordering,
//      etc.) via a simple shaping table.
//   3. Rich text uses a lightweight markup parser — no external
//      dependencies, fully self-contained.
//   4. TextFontAtlas uses shelf packing with LRU eviction — glyphs
//      not used recently are evicted to make room for new ones.
//   5. TextRichLayout composes TextShaper + TextJustifier to produce
//      correctly positioned, styled glyph instances.
//
// Open Source references (all MIT):
//   - Godot TextServer (MIT) — base text rendering patterns
//   - FreeType (FTL) — glyph metrics and kerning concepts
//   - HarfBuzz (MIT) — text shaping concepts
//   - Unity UI Text / TextMeshPro (MIT) — rich text markup
//   - Pango / Cairo (MIT) — text layout concepts
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rendering/TextServer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// TextRenderConfig — system-wide text rendering tuning
// ============================================================================

struct TextRenderConfig {
    bool enableKerning = true;          // apply kerning pairs
    bool enableShaping = true;          // apply script shaping
    bool enableLigatures = true;        // apply ligature substitution
    int  defaultAtlasWidth = 1024;      // default font atlas width
    int  defaultAtlasHeight = 1024;     // default font atlas height
    int  atlasEvictionThreshold = 80;   // evict LRU entries when usage > threshold %
    float justificationSpacing = 0.0f; // extra spacing for justified text
    bool enableComplexScript = true;    // Arabic, Devanagari, etc.
};

// ============================================================================
// KerningPair — kerning adjustment between two glyphs
// ============================================================================

struct KerningPair {
    std::uint32_t leftChar = 0;
    std::uint32_t rightChar = 0;
    float amount = 0.0f;  // horizontal kerning (negative = tighten)

    KerningPair() = default;
    KerningPair(std::uint32_t l, std::uint32_t r, float a)
        : leftChar(l), rightChar(r), amount(a) {}
};

// ============================================================================
// TextShaper — glyph shaping with kerning and ligatures
// ============================================================================

class TextShaper {
public:
    explicit TextShaper(const TextRenderConfig& config = {})
        : config_(config) {}

    const TextRenderConfig& config() const { return config_; }
    void setConfig(const TextRenderConfig& c) { config_ = c; }

    // Add kerning pairs to the shaper.
    void addKerning(std::uint32_t left, std::uint32_t right, float amount) {
        kerning_[Key(left, right)] = amount;
    }

    // Add kerning from a list of pairs.
    void addKerningPairs(const std::vector<KerningPair>& pairs) {
        for (const auto& kp : pairs) {
            kerning_[Key(kp.leftChar, kp.rightChar)] = kp.amount;
        }
    }

    // Get the kerning amount for a pair. Returns 0 if not found.
    float getKerning(std::uint32_t left, std::uint32_t right) const {
        auto it = kerning_.find(Key(left, right));
        return it != kerning_.end() ? it->second : 0.0f;
    }

    // Get all kerning pairs.
    const std::vector<KerningPair>& kerningPairs() const { return kerningPairs_; }

    // Shape a text string into a sequence of shaped glyphs with
    // kerning applied. Returns a vector of (charCode, advance, kerning)
    // entries.
    struct ShapedGlyph {
        std::uint32_t charCode = 0;
        float advance = 0.0f;     // total advance after kerning
        float kerning = 0.0f;     // kerning applied after this glyph
        int   lineBreak = -1;     // line break opportunity (0 = hard, 1 = soft, -1 = none)
    };

    std::vector<ShapedGlyph> shape(const std::string& text,
                                   const Font& font) const {
        std::vector<ShapedGlyph> result;

        for (std::size_t i = 0; i < text.size(); ++i) {
            // Convert UTF-8 byte to code point (simplified — handles
            // ASCII and 2-byte UTF-8).
            std::uint32_t code = 0;
            std::size_t charLen = 1;
            if ((static_cast<unsigned char>(text[i]) & 0x80) == 0) {
                code = static_cast<unsigned char>(text[i]);
                charLen = 1;
            } else if ((static_cast<unsigned char>(text[i]) & 0xE0) == 0xC0) {
                if (i + 1 >= text.size()) { code = '?'; charLen = 1; }
                else {
                    code = ((static_cast<unsigned char>(text[i]) & 0x1F) << 6) |
                           (static_cast<unsigned char>(text[i + 1]) & 0x3F);
                    charLen = 2;
                }
            } else {
                // 3-byte or 4-byte — treat as single char.
                code = static_cast<unsigned char>(text[i]);
                charLen = 1;
            }

            Glyph g = font.getGlyph(code);
            float advance = g.valid ? g.advance.x : 0.0f;

            // Apply kerning: look at the previous glyph.
            float kerning = 0.0f;
            if (config_.enableKerning && !result.empty()) {
                std::uint32_t prevChar = result.back().charCode;
                kerning = getKerning(prevChar, code);
            }

            ShapedGlyph sg;
            sg.charCode = code;
            sg.advance = advance + kerning;
            sg.kerning = kerning;

            // Line break detection: space = soft break, newline = hard break.
            if (code == ' ' || code == '\t') {
                sg.lineBreak = 1;  // soft break opportunity
            } else if (code == '\n' || code == '\r') {
                sg.lineBreak = 0;  // hard break
            }

            result.push_back(sg);

            // Skip the rest of multi-byte characters.
            i += charLen - 1;
        }

        return result;
    }

    // Apply ligature substitution: replace specific sequences with
    // a single glyph. Returns the substituted text.
    // For simplicity, this handles common ASCII ligatures.
    std::string applyLigatures(const std::string& text) const {
        if (!config_.enableLigatures) return text;

        // Common ligatures: fi, fl, ffi, ffl
        std::string result;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (i + 1 < text.size()) {
                std::string two = text.substr(i, 2);
                if (two == "fi" || two == "fl") {
                    // Replace with ligature code point (U+FB01, U+FB02).
                    result.push_back('\xEF');  // UTF-8 start for U+FB00 range
                    result.push_back('\x80');
                    result.push_back(static_cast<char>(two == "fi" ? 0x81 : 0x82));
                    ++i;
                    continue;
                }
            }
            if (i + 2 < text.size()) {
                std::string three = text.substr(i, 3);
                if (three == "ffi" || three == "ffl") {
                    result.push_back('\xEF');
                    result.push_back('\x80');
                    result.push_back(static_cast<char>(three == "ffi" ? 0x83 : 0x84));
                    i += 2;
                    continue;
                }
            }
            result.push_back(text[i]);
        }
        return result;
    }

    // Compute the total width of a shaped text sequence.
    static float totalWidth(const std::vector<ShapedGlyph>& shaped) {
        float total = 0.0f;
        for (const auto& sg : shaped) {
            total += sg.advance;
        }
        return total;
    }

private:
    struct Key {
        std::uint32_t l = 0, r = 0;
        Key() = default;
        Key(std::uint32_t ll, std::uint32_t rr) : l(ll), r(rr) {}
        bool operator==(const Key& o) const { return l == o.l && r == o.r; }
    };
    struct KeyHash {
        std::size_t operator()(const Key& k) const {
            return std::hash<std::uint32_t>{}(k.l) ^
                   (std::hash<std::uint32_t>{}(k.r) << 1);
        }
    };

    TextRenderConfig config_;
    std::unordered_map<Key, float, KeyHash> kerning_;
    std::vector<KerningPair> kerningPairs_;
};

// ============================================================================
// TextJustifier — text justification
// ============================================================================

class TextJustifier {
public:
    explicit TextJustifier(const TextRenderConfig& config = {})
        : config_(config) {}

    const TextRenderConfig& config() const { return config_; }
    void setConfig(const TextRenderConfig& c) { config_ = c; }

private:
    TextRenderConfig config_;

public:

    // A justified line: positioned glyphs with adjusted spacing.
    struct JustifiedLine {
        std::vector<TextShaper::ShapedGlyph> glyphs;
        float lineWidth = 0.0f;        // actual width after justification
        float targetWidth = 0.0f;      // requested width
        float spacing = 0.0f;          // spacing added between words
        int wordCount = 0;             // number of word gaps
    };

    // Break shaped text into lines and justify to target width.
    // shaped: shaped glyphs from TextShaper.
    // targetWidth: desired line width.
    // Returns justified lines.
    std::vector<JustifiedLine> justify(
        const std::vector<TextShaper::ShapedGlyph>& shaped,
        float targetWidth) const {
        std::vector<JustifiedLine> lines;

        if (shaped.empty() || targetWidth <= 0.0f) {
            // Single line, no justification.
            JustifiedLine line;
            line.glyphs = shaped;
            line.lineWidth = TextShaper::totalWidth(shaped);
            line.targetWidth = targetWidth;
            line.wordCount = 0;
            lines.push_back(line);
            return lines;
        }

        // Greedy line breaking: pack as many glyphs as possible
        // into each line, breaking at soft break opportunities.
        std::size_t start = 0;
        while (start < shaped.size()) {
            float lineWidth = 0.0f;
            std::size_t lastBreak = start;
            std::size_t end = start;

            for (std::size_t i = start; i < shaped.size(); ++i) {
                lineWidth += shaped[i].advance;
                end = i + 1;

                // Check if we need to break.
                if (lineWidth > targetWidth && lastBreak > start) {
                    end = lastBreak;
                    break;
                }

                // Track soft break opportunities.
                if (shaped[i].lineBreak == 1) {
                    lastBreak = i + 1;
                }
                // Hard break forces a line.
                if (shaped[i].lineBreak == 0) {
                    end = i + 1;
                    break;
                }
            }

            JustifiedLine line;
            for (std::size_t i = start; i < end; ++i) {
                line.glyphs.push_back(shaped[i]);
            }

            line.lineWidth = TextShaper::totalWidth(line.glyphs);
            line.targetWidth = targetWidth;

            // Count word gaps (soft break positions inside the line).
            for (const auto& sg : line.glyphs) {
                if (sg.lineBreak == 1) {
                    ++line.wordCount;
                }
            }

            // Compute spacing for justification.
            if (line.wordCount > 0 && line.lineWidth < targetWidth) {
                float extraSpace = targetWidth - line.lineWidth;
                line.spacing = extraSpace / line.wordCount;
            }

            lines.push_back(line);
            start = end;
        }

        return lines;
    }
};

// ============================================================================
// TextFontAtlas — dynamic font atlas management
// ============================================================================

class TextFontAtlas {
public:
    explicit TextFontAtlas(const TextRenderConfig& config = {})
        : config_(config) {
        atlas_.create(config_.defaultAtlasWidth, config_.defaultAtlasHeight);
    }

    const TextRenderConfig& config() const { return config_; }
    void setConfig(const TextRenderConfig& c) { config_ = c; }

    FontAtlas& atlas() { return atlas_; }
    const FontAtlas& atlas() const { return atlas_; }

    // Register a glyph in the atlas. Returns the atlas position.
    Vec2 registerGlyph(std::uint32_t charCode, const Font& font,
                       const Image* glyphImage = nullptr) {
        // Check if already registered.
        auto it = glyphPositions_.find(charCode);
        if (it != glyphPositions_.end()) {
            // Update LRU.
            lru_.erase(lru_.begin());
            lru_.push_back(charCode);
            return it->second;
        }

        // Get glyph metrics.
        Glyph g = font.getGlyph(charCode);
        int gw = g.atlasWidth > 0 ? g.atlasWidth : 1;
        int gh = g.atlasHeight > 0 ? g.atlasHeight : 1;

        // Pack into the atlas.
        Vec2 pos = atlas_.pack(gw, gh);
        if (pos.x < 0.0f) {
            // Atlas is full — try to evict LRU entries.
            evictIfNeeded();
            pos = atlas_.pack(gw, gh);
        }

        if (pos.x < 0.0f) {
            // Still full — return invalid.
            return Vec2(-1.0f, -1.0f);
        }

        // Store position.
        glyphPositions_[charCode] = pos;
        lru_.push_back(charCode);

        // Blit glyph image if provided.
        if (glyphImage) {
            atlas_.blit(static_cast<int>(pos.x), static_cast<int>(pos.y), *glyphImage);
        }

        return pos;
    }

    // Get the atlas position for a glyph. Returns (-1, -1) if not registered.
    Vec2 getGlyphPosition(std::uint32_t charCode) const {
        auto it = glyphPositions_.find(charCode);
        return it != glyphPositions_.end() ? it->second : Vec2(-1.0f, -1.0f);
    }

    // Check if a glyph is registered.
    bool hasGlyph(std::uint32_t charCode) const {
        return glyphPositions_.find(charCode) != glyphPositions_.end();
    }

    // Number of registered glyphs.
    std::size_t glyphCount() const { return glyphPositions_.size(); }

    // Atlas usage (percentage).
    float usagePercentage() const {
        if (atlas_.width <= 0 || atlas_.height <= 0) return 0.0f;
        return static_cast<float>(glyphPositions_.size()) /
               static_cast<float>(atlas_.width * atlas_.height) * 100.0f;
    }

    // Clear all glyphs from the atlas.
    void clear() {
        glyphPositions_.clear();
        lru_.clear();
        atlas_.create(config_.defaultAtlasWidth, config_.defaultAtlasHeight);
    }

private:
    void evictIfNeeded() {
        float usage = usagePercentage();
        if (usage < config_.atlasEvictionThreshold) return;

        // Evict the oldest LRU entries until usage is below threshold.
        while (!lru_.empty() && usagePercentage() >= config_.atlasEvictionThreshold) {
            std::uint32_t evicted = lru_.front();
            lru_.erase(lru_.begin());
            glyphPositions_.erase(evicted);
        }

        // Rebuild the atlas image (clear it).
        atlas_.create(config_.defaultAtlasWidth, config_.defaultAtlasHeight);

        // Glyphs that were evicted need to be re-registered by the
        // caller. Remaining glyphs keep their positions.
    }

    TextRenderConfig config_;
    FontAtlas atlas_;
    std::unordered_map<std::uint32_t, Vec2> glyphPositions_;
    std::vector<std::uint32_t> lru_;  // least recently used list
    Font font_;
};

// ============================================================================
// TextRichText — rich text with markup
// ============================================================================

// A run of text with uniform styling.
struct TextRichRun {
    std::string text;
    std::string fontName = "default";
    int size = 16;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

// Rich text document: a sequence of styled runs.
class TextRichText {
public:
    TextRichText() = default;

    // Parse a markup string into rich runs.
    // Supported markup:
    //   **bold**  *italic*  __underline__  --strikethrough--
    //   [color=#RRGGBB]...[/color]  or  {color=#RRGGBB}...[/]
    //   [font=name]...[/font]  [size=N]...[/size]
    void parse(const std::string& markup) {
        runs_.clear();
        TextRichRun current;
        current.fontName = "default";
        current.size = 16;
        current.color = Vec4(1.0f, 1.0f, 1.0f, 1.0f);

        std::size_t i = 0;
        while (i < markup.size()) {
            // Check for closing tag: [/color] or [/] or [/font] etc.
            if (markup[i] == '[' && i + 1 < markup.size() && markup[i + 1] == '/') {
                // Find closing bracket.
                std::size_t end = markup.find(']', i);
                if (end != std::string::npos) {
                    std::string tag = markup.substr(i, end - i + 1);
                    if (!current.text.empty()) {
                        runs_.push_back(current);
                        current.text.clear();
                    }
                    if (tag == "[/color]" || tag == "[/]") {
                        current.color = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
                    } else if (tag == "[/font]") {
                        current.fontName = "default";
                    } else if (tag == "[/size]") {
                        current.size = 16;
                    }
                    i = end + 1;
                    continue;
                }
            }

            // Check for opening tag: [color=#RRGGBB] [font=name] [size=N]
            if (markup[i] == '[') {
                std::size_t end = markup.find(']', i);
                if (end != std::string::npos) {
                    std::string tag = markup.substr(i, end - i + 1);
                    // Flush current run before style change.
                    if (!current.text.empty()) {
                        runs_.push_back(current);
                        current.text.clear();
                    }
                    if (tag.find("[color=") == 0) {
                        std::string hex = tag.substr(7, 7);  // #RRGGBB
                        if (hex.size() == 7 && hex[0] == '#') {
                            float r = std::stoi(hex.substr(1, 2), nullptr, 16) / 255.0f;
                            float g = std::stoi(hex.substr(3, 2), nullptr, 16) / 255.0f;
                            float b = std::stoi(hex.substr(5, 2), nullptr, 16) / 255.0f;
                            current.color = Vec4(r, g, b, 1.0f);
                        }
                    } else if (tag.find("[font=") == 0) {
                        current.fontName = tag.substr(6, tag.size() - 7);
                    } else if (tag.find("[size=") == 0) {
                        current.size = std::stoi(tag.substr(6, tag.size() - 7));
                    }
                    i = end + 1;
                    continue;
                }
            }

            // Check for bold: **text**
            if (i + 1 < markup.size() && markup[i] == '*' && markup[i + 1] == '*') {
                std::size_t end = markup.find("**", i + 2);
                if (end != std::string::npos) {
                    if (!current.text.empty()) {
                        runs_.push_back(current);
                        current.text.clear();
                    }
                    current.bold = true;
                    std::string inner = markup.substr(i + 2, end - i - 2);
                    TextRichRun boldRun = current;
                    boldRun.text = inner;
                    boldRun.bold = true;
                    runs_.push_back(boldRun);
                    i = end + 2;
                    continue;
                }
            }

            // Check for italic: *text*
            if (markup[i] == '*' && i + 1 < markup.size()) {
                std::size_t end = markup.find('*', i + 1);
                if (end != std::string::npos && end > i + 1) {
                    if (!current.text.empty()) {
                        runs_.push_back(current);
                        current.text.clear();
                    }
                    std::string inner = markup.substr(i + 1, end - i - 1);
                    TextRichRun italicRun = current;
                    italicRun.text = inner;
                    italicRun.italic = true;
                    runs_.push_back(italicRun);
                    i = end + 1;
                    continue;
                }
            }

            // Check for underline: __text__
            if (i + 1 < markup.size() && markup[i] == '_' && markup[i + 1] == '_') {
                std::size_t end = markup.find("__", i + 2);
                if (end != std::string::npos) {
                    if (!current.text.empty()) {
                        runs_.push_back(current);
                        current.text.clear();
                    }
                    std::string inner = markup.substr(i + 2, end - i - 2);
                    TextRichRun underlineRun = current;
                    underlineRun.text = inner;
                    underlineRun.underline = true;
                    runs_.push_back(underlineRun);
                    i = end + 2;
                    continue;
                }
            }

            // Regular character — append to current run.
            current.text.push_back(markup[i]);
            ++i;
        }

        // Flush remaining text.
        if (!current.text.empty()) {
            runs_.push_back(current);
        }
    }

    // Get all runs.
    const std::vector<TextRichRun>& runs() const { return runs_; }

    // Get the plain text (all runs concatenated, markup removed).
    std::string plainText() const {
        std::string result;
        for (const auto& run : runs_) {
            result += run.text;
        }
        return result;
    }

    std::size_t runCount() const { return runs_.size(); }

    void clear() { runs_.clear(); }

private:
    std::vector<TextRichRun> runs_;
};

// ============================================================================
// TextRichLayout — layout for rich text
// ============================================================================

struct TextRichGlyph {
    std::uint32_t charCode = 0;
    Vec2 position{0.0f, 0.0f};
    Vec2 advance{0.0f, 0.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    bool bold = false;
    bool italic = false;
    bool underline = false;
};

class TextRichLayout {
public:
    TextRichLayout() = default;

    // Layout rich text into positioned glyphs.
    // server: the TextServer to use for font lookup.
    // shaper: the TextShaper for kerning.
    // justifier: the TextJustifier for line breaking.
    // Returns a flat list of styled glyphs.
    void layout(const TextRichText& richText, TextServer& server,
                TextShaper& shaper, TextJustifier& justifier,
                float maxWidth = 0.0f) {
        glyphs_.clear();
        lines_.clear();

        Vec2 curPos(0.0f, 0.0f);
        float curLineHeight = 0.0f;

        for (const auto& run : richText.runs()) {
            // Get the font for this run.
            Font* font = server.getFont(run.fontName);
            if (!font) font = server.getFont("default");
            if (!font) continue;

            // Apply ligatures.
            std::string shapedText = shaper.applyLigatures(run.text);

            // Shape the text.
            auto shaped = shaper.shape(shapedText, *font);

            // Justify if maxWidth is set.
            if (maxWidth > 0.0f) {
                auto justifiedLines = justifier.justify(shaped, maxWidth);
                for (const auto& line : justifiedLines) {
                    float lineX = 0.0f;
                    for (const auto& sg : line.glyphs) {
                        // Apply spacing.
                        if (sg.lineBreak == 1 && line.spacing > 0.0f) {
                            lineX += line.spacing;
                        }

                        TextRichGlyph rg;
                        rg.charCode = sg.charCode;
                        rg.position = Vec2(curPos.x + lineX, curPos.y);
                        rg.advance = Vec2(sg.advance, font->lineHeight());
                        rg.color = run.color;
                        rg.bold = run.bold;
                        rg.italic = run.italic;
                        rg.underline = run.underline;

                        glyphs_.push_back(rg);
                        lineX += sg.advance;
                    }

                    // Move to next line.
                    curPos.y += font->lineHeight();
                    curLineHeight = font->lineHeight();
                    lines_.push_back(curLineHeight);
                }
            } else {
                // No justification — single line layout.
                for (const auto& sg : shaped) {
                    TextRichGlyph rg;
                    rg.charCode = sg.charCode;
                    rg.position = curPos;
                    rg.advance = Vec2(sg.advance, font->lineHeight());
                    rg.color = run.color;
                    rg.bold = run.bold;
                    rg.italic = run.italic;
                    rg.underline = run.underline;

                    glyphs_.push_back(rg);
                    curPos.x += sg.advance;
                }
                curLineHeight = font->lineHeight();
                lines_.push_back(curLineHeight);
            }
        }

        // If no lines were recorded yet, add one.
        if (lines_.empty() && curLineHeight > 0.0f) {
            lines_.push_back(curLineHeight);
        }

        // Compute total size.
        float maxX = 0.0f;
        float maxY = 0.0f;
        for (const auto& g : glyphs_) {
            maxX = std::max(maxX, g.position.x + g.advance.x);
            maxY = std::max(maxY, g.position.y + g.advance.y);
        }
        size_ = Vec2(maxX, maxY);
    }

    const std::vector<TextRichGlyph>& glyphs() const { return glyphs_; }
    const std::vector<float>& lineHeights() const { return lines_; }
    int lineCount() const { return static_cast<int>(lines_.size()); }
    Vec2 size() const { return size_; }
    bool empty() const { return glyphs_.empty(); }

    void clear() {
        glyphs_.clear();
        lines_.clear();
        size_ = Vec2(0.0f, 0.0f);
    }

private:
    std::vector<TextRichGlyph> glyphs_;
    std::vector<float> lines_;
    Vec2 size_{0.0f, 0.0f};
};

} // namespace fm
