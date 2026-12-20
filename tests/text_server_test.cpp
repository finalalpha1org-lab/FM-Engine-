// ============================================================================
// FM Engine — TextServer Test (Step 27w)
// ----------------------------------------------------------------------------
// Tests Glyph, Font, FontAtlas, TextLayout, and TextServer: glyph metrics,
// font management, measurement, layout creation with alignment and wrapping,
// and atlas packing.
// ============================================================================

#include "rendering/TextServer.h"

#include <cmath>
#include <cstdio>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;

// Helper: create a simple font with basic ASCII glyphs.
static fm::Font makeTestFont() {
    fm::Font font;
    font.name = "test";
    font.size = 16;
    font.ascent = 12.0f;
    font.descent = 4.0f;
    font.lineSpacing = 18.0f;

    // 'A' = advance 10, offset 0
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f);
    // 'B' = advance 10, offset 0
    font.addGlyph('B', 10.0f, 16.0f, 0.0f, 0.0f);
    // 'C' = advance 10, offset 0
    font.addGlyph('C', 10.0f, 16.0f, 0.0f, 0.0f);
    // 'D' = advance 12, offset 0
    font.addGlyph('D', 12.0f, 16.0f, 0.0f, 0.0f);
    // space = advance 4
    font.addGlyph(' ', 4.0f, 16.0f, 0.0f, 0.0f);
    // 'X' = advance 8, offset 1,2
    font.addGlyph('X', 8.0f, 16.0f, 1.0f, 2.0f);

    return font;
}

// ---- Glyph ----

static void test_glyph_defaults() {
    SECTION("Glyph: Defaults");
    fm::Glyph g;
    CHECK(g.charCode == 0, "Default char code = 0");
    CHECK(!g.valid, "Default valid = false");
    CHECK(g.advance == fm::Vec2(0.0f, 0.0f), "Default advance = 0");
    CHECK(g.offset == fm::Vec2(0.0f, 0.0f), "Default offset = 0");
    CHECK(g.atlasWidth == 0, "Default atlas width = 0");
    CHECK(g.atlasHeight == 0, "Default atlas height = 0");
}

static void test_glyph_equality() {
    SECTION("Glyph: Equality");
    fm::Glyph a, b;
    a.charCode = 65; a.advance = fm::Vec2(10.0f, 16.0f); a.valid = true;
    b.charCode = 65; b.advance = fm::Vec2(10.0f, 16.0f); b.valid = true;
    CHECK(a == b, "Equal glyphs");

    b.charCode = 66;
    CHECK(!(a == b), "Different char codes");
}

// ---- Font ----

static void test_font_defaults() {
    SECTION("Font: Defaults");
    fm::Font font;
    CHECK(font.name == "default", "Default name");
    CHECK(font.size == 16, "Default size = 16");
    CHECK(font.ascent == 14.0f, "Default ascent");
    CHECK(font.descent == 4.0f, "Default descent");
    CHECK(font.glyphCount() == 0, "No glyphs by default");
}

static void test_font_add_glyph() {
    SECTION("Font: Add Glyph");
    fm::Font font;
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f);

    CHECK(font.glyphCount() == 1, "1 glyph added");
    CHECK(font.hasGlyph('A'), "Has glyph A");
    CHECK(!font.hasGlyph('B'), "Does not have glyph B");

    fm::Glyph g = font.getGlyph('A');
    CHECK(g.charCode == 'A', "Glyph char code");
    CHECK(std::fabs(g.advance.x - 10.0f) < EPS, "Glyph advance x");
    CHECK(std::fabs(g.advance.y - 16.0f) < EPS, "Glyph advance y");
}

static void test_font_add_glyph_with_atlas() {
    SECTION("Font: Add Glyph With Atlas");
    fm::Font font;
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f, 0, 0, 8, 14);

    fm::Glyph g = font.getGlyph('A');
    CHECK(g.atlasX == 0, "Atlas X");
    CHECK(g.atlasY == 0, "Atlas Y");
    CHECK(g.atlasWidth == 8, "Atlas width");
    CHECK(g.atlasHeight == 14, "Atlas height");
    CHECK(g.valid, "Glyph valid");
}

static void test_font_remove_glyph() {
    SECTION("Font: Remove Glyph");
    fm::Font font;
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f);
    font.addGlyph('B', 10.0f, 16.0f, 0.0f, 0.0f);
    CHECK(font.glyphCount() == 2, "2 glyphs");

    font.removeGlyph('A');
    CHECK(font.glyphCount() == 1, "1 glyph after remove");
    CHECK(!font.hasGlyph('A'), "No glyph A after remove");
    CHECK(font.hasGlyph('B'), "Still has glyph B");
}

static void test_font_get_missing_glyph() {
    SECTION("Font: Get Missing Glyph");
    fm::Font font;
    fm::Glyph g = font.getGlyph('Z');
    CHECK(!g.valid, "Missing glyph is invalid");
    CHECK(g.charCode == 0, "Missing glyph char code = 0");
}

static void test_font_advance() {
    SECTION("Font: Get Advance");
    fm::Font font;
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f);
    CHECK(std::fabs(font.getAdvance('A') - 10.0f) < EPS, "Advance for A");
    CHECK(font.getAdvance('Z') == 0.0f, "Advance for missing = 0");
}

static void test_font_line_height() {
    SECTION("Font: Line Height");
    fm::Font font;
    font.ascent = 12.0f;
    font.descent = 4.0f;
    CHECK(std::fabs(font.lineHeight() - 16.0f) < EPS, "Line height = ascent + descent");
}

static void test_font_first_last_char() {
    SECTION("Font: First/Last Char");
    fm::Font font;
    font.addGlyph('C', 10.0f, 16.0f, 0.0f, 0.0f);
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f);
    font.addGlyph('Z', 10.0f, 16.0f, 0.0f, 0.0f);

    CHECK(font.firstChar() == 'A', "First char = A");
    CHECK(font.lastChar() == 'Z', "Last char = Z");
}

static void test_font_clear() {
    SECTION("Font: Clear");
    fm::Font font;
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f);
    font.addGlyph('B', 10.0f, 16.0f, 0.0f, 0.0f);
    font.clear();
    CHECK(font.glyphCount() == 0, "0 glyphs after clear");
}

// ---- FontAtlas ----

static void test_atlas_create() {
    SECTION("FontAtlas: Create");
    fm::FontAtlas atlas;
    CHECK(!atlas.isValid(), "Invalid before create");

    atlas.create(256, 256);
    CHECK(atlas.isValid(), "Valid after create");
    CHECK(atlas.width == 256, "Atlas width");
    CHECK(atlas.height == 256, "Atlas height");
    CHECK(atlas.cursorX == 0, "Cursor starts at 0");
    CHECK(atlas.cursorY == 0, "Cursor starts at 0");
}

static void test_atlas_pack() {
    SECTION("FontAtlas: Pack");
    fm::FontAtlas atlas;
    atlas.create(100, 100);

    fm::Vec2 p1 = atlas.pack(10, 10);
    CHECK(p1.x == 0.0f, "First pack at x=0");
    CHECK(p1.y == 0.0f, "First pack at y=0");

    fm::Vec2 p2 = atlas.pack(10, 10);
    CHECK(p2.x == 11.0f, "Second pack at x=11 (with gap)");
    CHECK(p2.y == 0.0f, "Second pack at y=0");
}

static void test_atlas_pack_row_wrap() {
    SECTION("FontAtlas: Pack Row Wrap");
    fm::FontAtlas atlas;
    atlas.create(30, 100);

    // Pack 3 items of width 10 (with 1px gap) = 3 * 11 = 33 > 30
    // First: (0, 0), Second: (11, 0), Third: wraps to (0, 11)
    fm::Vec2 p1 = atlas.pack(10, 10);
    fm::Vec2 p2 = atlas.pack(10, 10);
    fm::Vec2 p3 = atlas.pack(10, 10);

    CHECK(p1.x == 0.0f && p1.y == 0.0f, "First at (0,0)");
    CHECK(p2.x == 11.0f && p2.y == 0.0f, "Second at (11,0)");
    CHECK(p3.x == 0.0f && p3.y == 11.0f, "Third wraps to (0,11)");
}

static void test_atlas_pack_no_space() {
    SECTION("FontAtlas: Pack No Space");
    fm::FontAtlas atlas;
    atlas.create(10, 10);

    // Pack something that fits.
    fm::Vec2 p1 = atlas.pack(10, 10);
    CHECK(p1.x >= 0.0f, "First fits");

    // Pack something too big.
    fm::Vec2 p2 = atlas.pack(50, 50);
    CHECK(p2.x < 0.0f, "Oversized returns negative");
}

static void test_atlas_blit() {
    SECTION("FontAtlas: Blit");
    fm::FontAtlas atlas;
    atlas.create(16, 16);

    // Create a small source image.
    fm::Image src(4, 4, fm::ImageFormat::L8);
    src.fill(255, 255, 255, 255);

    atlas.blit(2, 2, src);

    // Check the pixel was copied.
    CHECK(atlas.image.get_pixel_r(2, 2) == 255, "Pixel copied");
    CHECK(atlas.image.get_pixel_r(5, 5) == 255, "Pixel copied at offset");
}

// ---- TextServer: Font Management ----

static void test_server_add_font() {
    SECTION("TextServer: Add Font");
    fm::TextServer server;
    fm::Font font = makeTestFont();

    CHECK(server.addFont("test", font), "Add font succeeds");
    CHECK(server.hasFont("test"), "Has font after add");
    CHECK(server.fontCount() == 1, "Font count = 1");
}

static void test_server_add_duplicate() {
    SECTION("TextServer: Add Duplicate");
    fm::TextServer server;
    fm::Font font = makeTestFont();

    server.addFont("test", font);
    CHECK(!server.addFont("test", font), "Duplicate add fails");
    CHECK(server.fontCount() == 1, "Still 1 font");
}

static void test_server_get_font() {
    SECTION("TextServer: Get Font");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::Font* f = server.getFont("test");
    CHECK(f != nullptr, "Get font returns pointer");
    CHECK(f != nullptr && f->name == "test", "Font name correct");

    fm::Font* missing = server.getFont("nonexistent");
    CHECK(missing == nullptr, "Get missing font returns nullptr");
}

static void test_server_remove_font() {
    SECTION("TextServer: Remove Font");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    CHECK(server.removeFont("test"), "Remove font succeeds");
    CHECK(!server.hasFont("test"), "No font after remove");
    CHECK(!server.removeFont("test"), "Remove again fails");
}

// ---- TextServer: Measurement ----

static void test_measure_text() {
    SECTION("TextServer: Measure Text");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    // "AB" = 10 + 10 = 20
    fm::Vec2 size = server.measureText("test", "AB");
    CHECK(std::fabs(size.x - 20.0f) < EPS, "Width of 'AB' = 20");
    CHECK(std::fabs(size.y - 18.0f) < EPS, "Height = line height");
}

static void test_measure_text_empty() {
    SECTION("TextServer: Measure Empty");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::Vec2 size = server.measureText("test", "");
    CHECK(std::fabs(size.x) < EPS, "Empty width = 0");
    CHECK(std::fabs(size.y - 18.0f) < EPS, "Empty height = line height");
}

static void test_measure_text_missing_font() {
    SECTION("TextServer: Measure Missing Font");
    fm::TextServer server;
    fm::Vec2 size = server.measureText("nonexistent", "AB");
    CHECK(std::fabs(size.x) < EPS && std::fabs(size.y) < EPS, "Missing font = 0,0");
}

static void test_measure_text_with_spaces() {
    SECTION("TextServer: Measure With Spaces");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    // "A B" = 10 + 4 + 10 = 24
    fm::Vec2 size = server.measureText("test", "A B");
    CHECK(std::fabs(size.x - 24.0f) < EPS, "Width of 'A B' = 24");
}

// ---- TextServer: Layout ----

static void test_create_layout_basic() {
    SECTION("TextServer: Create Layout Basic");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayout layout = server.createTextLayout("test", "AB");

    CHECK(layout.glyphCount() == 2, "2 glyphs in layout");
    CHECK(layout.lineCount() == 1, "1 line");
    CHECK(std::fabs(layout.size.x - 20.0f) < EPS, "Layout width = 20");
    CHECK(std::fabs(layout.size.y - 18.0f) < EPS, "Layout height = 18");
}

static void test_create_layout_empty() {
    SECTION("TextServer: Create Empty Layout");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayout layout = server.createTextLayout("test", "");
    CHECK(layout.empty(), "Empty layout");
    CHECK(layout.glyphCount() == 0, "0 glyphs");
}

static void test_create_layout_missing_font() {
    SECTION("TextServer: Create Layout Missing Font");
    fm::TextServer server;
    fm::TextLayout layout = server.createTextLayout("nonexistent", "AB");
    CHECK(layout.empty(), "Empty layout for missing font");
}

static void test_create_layout_glyph_positions() {
    SECTION("TextServer: Layout Glyph Positions");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayout layout = server.createTextLayout("test", "AB");

    // First glyph 'A' at position (0, ascent) = (0, 12)
    fm::GlyphInstance g0 = layout.glyphAt(0);
    CHECK(g0.charCode == 'A', "First glyph is A");
    CHECK(std::fabs(g0.position.x - 0.0f) < EPS, "First glyph x = 0");
    CHECK(std::fabs(g0.position.y - 12.0f) < EPS, "First glyph y = ascent");

    // Second glyph 'B' at position (10, 12)
    fm::GlyphInstance g1 = layout.glyphAt(1);
    CHECK(g1.charCode == 'B', "Second glyph is B");
    CHECK(std::fabs(g1.position.x - 10.0f) < EPS, "Second glyph x = 10");
    CHECK(std::fabs(g1.position.y - 12.0f) < EPS, "Second glyph y = ascent");
}

static void test_create_layout_with_offset() {
    SECTION("TextServer: Layout With Offset");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    // Add glyph with offset.
    font.addGlyph('X', 8.0f, 16.0f, 1.0f, 2.0f);
    server.addFont("test", font);

    fm::TextLayout layout = server.createTextLayout("test", "X");
    fm::GlyphInstance g = layout.glyphAt(0);
    CHECK(g.charCode == 'X', "Glyph is X");
    CHECK(std::fabs(g.position.x - 1.0f) < EPS, "X offset x = 1");
    CHECK(std::fabs(g.position.y - 10.0f) < EPS, "X offset y = ascent - 2 = 10");
}

static void test_create_layout_spacing() {
    SECTION("TextServer: Layout With Spacing");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayoutOptions opts;
    opts.spacing = 2.0f;
    fm::TextLayout layout = server.createTextLayout("test", "AB", opts);

    // B should be at 10 + 2 = 12
    fm::GlyphInstance g1 = layout.glyphAt(1);
    CHECK(std::fabs(g1.position.x - 12.0f) < EPS, "Spacing adds to advance");
}

static void test_create_layout_center_align() {
    SECTION("TextServer: Center Align");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayoutOptions opts;
    opts.hAlign = fm::TextHAlign::Center;
    fm::TextLayout layout = server.createTextLayout("test", "AB", opts);

    // Total width 20, line width 20, so center offset = 0
    fm::GlyphInstance g0 = layout.glyphAt(0);
    CHECK(std::fabs(g0.position.x - 0.0f) < EPS, "Center align: first glyph x = 0");
}

static void test_create_layout_right_align() {
    SECTION("TextServer: Right Align");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayoutOptions opts;
    opts.hAlign = fm::TextHAlign::Right;
    fm::TextLayout layout = server.createTextLayout("test", "AB", opts);

    // Total width 20, line width 20, so right offset = 0
    fm::GlyphInstance g0 = layout.glyphAt(0);
    CHECK(std::fabs(g0.position.x - 0.0f) < EPS, "Right align: first glyph x = 0");
}

static void test_create_layout_word_wrap() {
    SECTION("TextServer: Word Wrap");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayoutOptions opts;
    opts.wordWrap = true;
    opts.maxWidth = 15;  // "AB" = 20 > 15, so wraps

    fm::TextLayout layout = server.createTextLayout("test", "A B", opts);

    // "A B" = 10+4+10 = 24, maxWidth=15, should wrap.
    CHECK(layout.lineCount() == 2, "2 lines after wrap");
}

static void test_create_layout_word_wrap_no_wrap() {
    SECTION("TextServer: Word Wrap No Wrap Needed");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayoutOptions opts;
    opts.wordWrap = true;
    opts.maxWidth = 100;  // Wide enough

    fm::TextLayout layout = server.createTextLayout("test", "AB", opts);
    CHECK(layout.lineCount() == 1, "1 line when no wrap needed");
}

static void test_create_layout_multiline() {
    SECTION("TextServer: Multiline Layout");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    // Two lines with explicit newline-like wrapping.
    fm::TextLayoutOptions opts;
    opts.wordWrap = true;
    opts.maxWidth = 15;

    fm::TextLayout layout = server.createTextLayout("test", "A B C D", opts);
    // "A B C D" = 10+4+10+4+10+4+10 = 52, with maxWidth 15.
    // Line 1: "A B " = 28 > 15 → "A " = 14, then "B " = 14 → "B "
    // Actually let's just check it has multiple lines.
    CHECK(layout.lineCount() > 1, "Multiple lines");
    CHECK(layout.glyphCount() > 0, "Glyphs in multiline");
}

static void test_create_layout_valign() {
    SECTION("TextServer: Vertical Align");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    // Top align
    fm::TextLayoutOptions optsTop;
    optsTop.vAlign = fm::TextVAlign::Top;
    fm::TextLayout layoutTop = server.createTextLayout("test", "AB", optsTop);
    fm::GlyphInstance g0Top = layoutTop.glyphAt(0);
    CHECK(std::fabs(g0Top.position.y - 12.0f) < EPS, "Top align: y = ascent");

    // Bottom align
    fm::TextLayoutOptions optsBottom;
    optsBottom.vAlign = fm::TextVAlign::Bottom;
    fm::TextLayout layoutBottom = server.createTextLayout("test", "AB", optsBottom);
    fm::GlyphInstance g0Bottom = layoutBottom.glyphAt(0);
    // Bottom: yOffset = -18, penY = 0 + (-18) + 12 = -6
    CHECK(std::fabs(g0Bottom.position.y - (-6.0f)) < EPS, "Bottom align: y = -6");
}

static void test_create_layout_direct_font() {
    SECTION("TextServer: Layout Direct Font");
    fm::TextServer server;
    fm::Font font = makeTestFont();

    // Create layout with direct font reference (no registration).
    fm::TextLayout layout = server.createTextLayout(font, "AB");
    CHECK(layout.glyphCount() == 2, "2 glyphs with direct font");
    CHECK(layout.lineCount() == 1, "1 line with direct font");
}

// ---- Font Atlas Packing ----

static void test_pack_font_to_atlas() {
    SECTION("TextServer: Pack Font To Atlas");
    fm::TextServer server;
    fm::Font font;
    font.name = "test";
    font.size = 16;

    // Add glyphs with atlas dimensions.
    font.addGlyph('A', 10.0f, 16.0f, 0.0f, 0.0f, 0, 0, 8, 8);
    font.addGlyph('B', 10.0f, 16.0f, 0.0f, 0.0f, 0, 0, 8, 8);
    font.addGlyph('C', 10.0f, 16.0f, 0.0f, 0.0f, 0, 0, 8, 8);

    fm::FontAtlas atlas = server.createAtlas(256, 256);
    auto positions = server.packFontToAtlas(atlas, font);

    CHECK(positions.size() > 0, "Glyphs packed");
    CHECK(positions.size() == font.glyphCount(), "All glyphs packed");
}

// ---- TextLayout ----

static void test_text_layout_clear() {
    SECTION("TextLayout: Clear");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayout layout = server.createTextLayout("test", "AB");
    CHECK(!layout.empty(), "Not empty before clear");

    layout.clear();
    CHECK(layout.empty(), "Empty after clear");
    CHECK(layout.glyphCount() == 0, "0 glyphs after clear");
    CHECK(layout.lineCount() == 0, "0 lines after clear");
}

// ---- Edge cases ----

static void test_missing_glyph_layout() {
    SECTION("TextServer: Missing Glyph In Layout");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    // Only 'A' is defined. 'Z' is missing.
    server.addFont("test", font);

    fm::TextLayout layout = server.createTextLayout("test", "AZ");
    CHECK(layout.glyphCount() == 2, "2 glyph instances (one missing)");

    // Missing glyph should have default metrics.
    fm::GlyphInstance g1 = layout.glyphAt(1);
    CHECK(g1.charCode == 'Z', "Second glyph is Z");
    CHECK(!g1.glyph.valid, "Missing glyph is invalid");
}

static void test_measure_with_spacing() {
    SECTION("TextServer: Measure With Spacing");
    fm::TextServer server;
    fm::Font font = makeTestFont();
    server.addFont("test", font);

    fm::TextLayoutOptions opts;
    opts.spacing = 2.0f;
    fm::Vec2 size = server.measureText("test", "AB", opts);
    // "AB" = 20 + spacing (1 gap * 2) = 22
    CHECK(std::fabs(size.x - 22.0f) < EPS, "Width with spacing = 22");
}

int main() {
    std::printf("=== TextServer Step 27w ===\n");

    test_glyph_defaults();
    test_glyph_equality();
    test_font_defaults();
    test_font_add_glyph();
    test_font_add_glyph_with_atlas();
    test_font_remove_glyph();
    test_font_get_missing_glyph();
    test_font_advance();
    test_font_line_height();
    test_font_first_last_char();
    test_font_clear();
    test_atlas_create();
    test_atlas_pack();
    test_atlas_pack_row_wrap();
    test_atlas_pack_no_space();
    test_atlas_blit();
    test_server_add_font();
    test_server_add_duplicate();
    test_server_get_font();
    test_server_remove_font();
    test_measure_text();
    test_measure_text_empty();
    test_measure_text_missing_font();
    test_measure_text_with_spaces();
    test_create_layout_basic();
    test_create_layout_empty();
    test_create_layout_missing_font();
    test_create_layout_glyph_positions();
    test_create_layout_with_offset();
    test_create_layout_spacing();
    test_create_layout_center_align();
    test_create_layout_right_align();
    test_create_layout_word_wrap();
    test_create_layout_word_wrap_no_wrap();
    test_create_layout_multiline();
    test_create_layout_valign();
    test_create_layout_direct_font();
    test_pack_font_to_atlas();
    test_text_layout_clear();
    test_missing_glyph_layout();
    test_measure_with_spacing();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
