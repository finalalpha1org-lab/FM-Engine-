// ============================================================================
// Option M: Text Rendering Improvements — Tests
// ============================================================================

#include "rendering/TextRendering.h"
#include "core/Assert.h"

#include <cstdio>
#include <cmath>

using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

// Helper to create a simple font with basic glyphs.
Font makeTestFont(const std::string& name = "default", int size = 16) {
    Font f;
    f.name = name;
    f.size = size;
    f.ascent = 14.0f;
    f.descent = 4.0f;
    f.lineSpacing = 18.0f;

    // Add ASCII glyphs with uniform advance of 10px.
    for (char c = ' '; c <= '~'; ++c) {
        f.addGlyph(static_cast<uint32_t>(c), 10.0f, 0.0f, 0.0f, 0.0f);
    }
    return f;
}

int main() {
    // ---- Kerning ----
    TextShaper shaper;
    shaper.addKerning('A', 'V', -2.0f);   // AV kerned tighter
    shaper.addKerning('T', 'o', -1.5f);   // To kerned tighter
    shaper.addKerning('W', 'o', -3.0f);   // Wo kerned tighter

    CHECK(shaper.getKerning('A', 'V') == -2.0f);
    CHECK(shaper.getKerning('T', 'o') == -1.5f);
    CHECK(shaper.getKerning('W', 'o') == -3.0f);
    CHECK(shaper.getKerning('A', 'B') == 0.0f);  // No kerning for unregistered pair

    Font font = makeTestFont();

    // Shape "AV" — second glyph should have kerning applied.
    auto shapedAV = shaper.shape("AV", font);
    CHECK(shapedAV.size() == 2);
    CHECK(shapedAV[0].charCode == 'A');
    CHECK(shapedAV[1].charCode == 'V');
    CHECK(std::abs(shapedAV[1].kerning - (-2.0f)) < 1e-5f);
    CHECK(std::abs(shapedAV[1].advance - 8.0f) < 1e-5f);  // 10 - 2 = 8

    // Shape "AB" — no kerning.
    auto shapedAB = shaper.shape("AB", font);
    CHECK(std::abs(shapedAB[1].kerning) < 1e-5f);
    CHECK(std::abs(shapedAB[1].advance - 10.0f) < 1e-5f);

    // ---- Total width ----
    float totalW = TextShaper::totalWidth(shapedAV);
    CHECK(std::abs(totalW - 18.0f) < 1e-5f);  // 10 + 8 = 18

    // ---- Ligatures ----
    std::string ligText = "office";
    std::string ligResult = shaper.applyLigatures(ligText);
    // "fi" in "office" should be replaced with a ligature.
    CHECK(ligResult != ligText);

    // No ligatures when disabled.
    TextRenderConfig noLigCfg;
    noLigCfg.enableLigatures = false;
    TextShaper noLigShaper(noLigCfg);
    CHECK(noLigShaper.applyLigatures("office") == "office");

    // ---- Line breaking ----
    // Shape a string with spaces.
    auto shapedSpaces = shaper.shape("Hello World Test", font);
    CHECK(shapedSpaces.size() == 16);

    // Check soft break opportunities at spaces.
    int softBreaks = 0;
    for (const auto& sg : shapedSpaces) {
        if (sg.lineBreak == 1) ++softBreaks;
    }
    CHECK(softBreaks == 2);  // 2 spaces in "Hello World Test"

    // Hard break.
    auto shapedNewline = shaper.shape("Line1\nLine2", font);
    int hardBreaks = 0;
    for (const auto& sg : shapedNewline) {
        if (sg.lineBreak == 0) ++hardBreaks;
    }
    CHECK(hardBreaks == 1);

    // ---- Justification ----
    TextJustifier justifier;

    // Justify a short line to a wider target.
    auto justified = justifier.justify(shapedSpaces, 200.0f);
    CHECK(justified.size() >= 1);

    // First line should have word gaps.
    CHECK(justified[0].wordCount > 0);
    // If the line is narrower than target, spacing should be positive.
    if (justified[0].lineWidth < 200.0f && justified[0].wordCount > 0) {
        CHECK(justified[0].spacing > 0.0f);
    }

    // Justify to a narrow target — should break into multiple lines.
    auto justifiedNarrow = justifier.justify(shapedSpaces, 30.0f);
    CHECK(justifiedNarrow.size() > 1);  // Multiple lines needed.

    // Justify empty text.
    std::vector<TextShaper::ShapedGlyph> empty;
    auto justifiedEmpty = justifier.justify(empty, 100.0f);
    CHECK(justifiedEmpty.size() == 1);
    CHECK(justifiedEmpty[0].wordCount == 0);

    // ---- TextFontAtlas ----
    TextRenderConfig atlasCfg;
    TextFontAtlas atlas(atlasCfg);

    CHECK(atlas.glyphCount() == 0);
    CHECK(atlas.usagePercentage() == 0.0f);

    // Register a glyph.
    Vec2 pos1 = atlas.registerGlyph('A', font);
    CHECK(pos1.x >= 0.0f);
    CHECK(atlas.hasGlyph('A'));
    CHECK(atlas.glyphCount() == 1);

    // Register another.
    Vec2 pos2 = atlas.registerGlyph('B', font);
    CHECK(pos2.x >= 0.0f);
    CHECK(atlas.glyphCount() == 2);

    // Get position.
    Vec2 lookup = atlas.getGlyphPosition('A');
    CHECK(lookup.x == pos1.x);
    CHECK(lookup.y == pos1.y);

    // Non-existent glyph.
    Vec2 missing = atlas.getGlyphPosition('Z');
    CHECK(missing.x < 0.0f);

    // Usage should increase.
    float usage1 = atlas.usagePercentage();
    CHECK(usage1 > 0.0f);

    // Register more glyphs.
    for (char c = 'A'; c <= 'Z'; ++c) {
        atlas.registerGlyph(static_cast<uint32_t>(c), font);
    }
    CHECK(atlas.glyphCount() == 26);

    // Usage should be higher.
    float usage2 = atlas.usagePercentage();
    CHECK(usage2 > usage1);

    // Clear.
    atlas.clear();
    CHECK(atlas.glyphCount() == 0);

    // ---- Rich Text parsing ----
    TextRichText richText;

    // Basic text.
    richText.parse("Hello World");
    CHECK(richText.runCount() == 1);
    CHECK(richText.plainText() == "Hello World");

    // Bold.
    richText.parse("Hello **World**");
    CHECK(richText.runCount() == 2);
    CHECK(richText.runs()[0].text == "Hello ");
    CHECK(richText.runs()[1].text == "World");
    CHECK(richText.runs()[1].bold == true);
    CHECK(richText.runs()[0].bold == false);

    // Italic.
    richText.parse("Hello *World*");
    CHECK(richText.runCount() == 2);
    CHECK(richText.runs()[1].italic == true);

    // Underline.
    richText.parse("Hello __World__");
    CHECK(richText.runCount() == 2);
    CHECK(richText.runs()[1].underline == true);

    // Color.
    richText.parse("[color=#FF0000]Red[/color]");
    CHECK(richText.runCount() == 1);
    CHECK(richText.runs()[0].text == "Red");
    CHECK(std::abs(richText.runs()[0].color.x - 1.0f) < 1e-5f);  // R
    CHECK(std::abs(richText.runs()[0].color.y - 0.0f) < 1e-5f);  // G
    CHECK(std::abs(richText.runs()[0].color.z - 0.0f) < 1e-5f);  // B

    // Font.
    richText.parse("[font=bold]Bold[/font]");
    CHECK(richText.runCount() == 1);
    CHECK(richText.runs()[0].fontName == "bold");

    // Size.
    richText.parse("[size=24]Big[/size]");
    CHECK(richText.runs()[0].size == 24);

    // Multiple markup in one string.
    richText.parse("**Bold** and *italic* and [color=#00FF00]green[/color]");
    CHECK(richText.runCount() >= 3);

    // Plain text from markup.
    richText.parse("Hello **World** [color=#FF0000]Red[/color]");
    CHECK(richText.plainText() == "Hello World Red");

    // ---- TextRichLayout ----
    // Set up a TextServer with a font.
    TextServer server;
    Font defaultFont = makeTestFont();
    server.addFont("default", defaultFont);
    Font boldFont = makeTestFont("bold");
    server.addFont("bold", boldFont);

    TextShaper layoutShaper;
    TextJustifier layoutJustifier;
    TextRichLayout richLayout;

    // Layout simple rich text.
    TextRichText simpleRich;
    simpleRich.parse("Hello World");
    richLayout.layout(simpleRich, server, layoutShaper, layoutJustifier);
    CHECK(richLayout.glyphs().size() == 11);
    CHECK(!richLayout.empty());
    CHECK(richLayout.lineCount() >= 1);

    // Check glyph positions.
    float expectedX = 0.0f;
    for (const auto& g : richLayout.glyphs()) {
        CHECK(std::abs(g.position.x - expectedX) < 1e-5f);
        expectedX += g.advance.x;
    }

    // Layout with bold.
    TextRichText boldRich;
    boldRich.parse("Hello **World**");
    richLayout.layout(boldRich, server, layoutShaper, layoutJustifier);
    CHECK(richLayout.glyphs().size() == 11);

    // Check that "World" glyphs are bold.
    bool foundBold = false;
    for (const auto& g : richLayout.glyphs()) {
        if (g.bold) {
            foundBold = true;
            break;
        }
    }
    CHECK(foundBold);

    // Layout with color.
    TextRichText colorRich;
    colorRich.parse("[color=#FF0000]Red[/color]");
    richLayout.layout(colorRich, server, layoutShaper, layoutJustifier);
    CHECK(richLayout.glyphs().size() == 3);
    CHECK(std::abs(richLayout.glyphs()[0].color.x - 1.0f) < 1e-5f);

    // Layout with font.
    TextRichText fontRich;
    fontRich.parse("[font=bold]Bold Text[/font]");
    richLayout.layout(fontRich, server, layoutShaper, layoutJustifier);
    CHECK(richLayout.glyphs().size() == 9);

    // Layout with max width (justification).
    TextRichText wrapRich;
    wrapRich.parse("Hello World Test Example");
    richLayout.layout(wrapRich, server, layoutShaper, layoutJustifier, 50.0f);
    CHECK(richLayout.lineCount() >= 2);  // Should wrap.

    // Clear layout.
    richLayout.clear();
    CHECK(richLayout.empty());

    // ---- Determinism ----
    // Same input → same output.
    TextRichText d1, d2;
    d1.parse("Hello **World** [color=#FF0000]Red[/color]");
    d2.parse("Hello **World** [color=#FF0000]Red[/color]");
    CHECK(d1.runCount() == d2.runCount());
    for (std::size_t i = 0; i < d1.runs().size() && i < d2.runs().size(); ++i) {
        CHECK(d1.runs()[i].text == d2.runs()[i].text);
        CHECK(d1.runs()[i].bold == d2.runs()[i].bold);
        CHECK(std::abs(d1.runs()[i].color.x - d2.runs()[i].color.x) < 1e-5f);
    }

    std::printf("\n=== Option M: Text Rendering Improvements ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
