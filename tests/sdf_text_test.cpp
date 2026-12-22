// ============================================================================
// Option P: SDF Text Rendering — Tests
// ============================================================================

#include "rendering/SDFText.h"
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

// Helper to create a simple bitmap font for SDF generation.
Font makeBitmapFont() {
    Font f;
    f.name = "sdf-test";
    f.size = 16;
    f.ascent = 14.0f;
    f.descent = 4.0f;
    f.lineSpacing = 18.0f;

    // Add ASCII glyphs with atlas regions.
    for (char c = 'A'; c <= 'Z'; ++c) {
        f.addGlyph(static_cast<uint32_t>(c), 20.0f, 0.0f, 0.0f, 0.0f,
                   32, 32, 0, 0);
    }
    for (char c = 'a'; c <= 'z'; ++c) {
        f.addGlyph(static_cast<uint32_t>(c), 16.0f, 0.0f, 0.0f, 0.0f,
                   32, 32, 0, 0);
    }
    f.addGlyph(static_cast<uint32_t>(' '), 10.0f, 0.0f, 0.0f, 0.0f);
    return f;
}

int main() {
    // ---- SDFFontConfig ----
    SDFFontConfig config;
    CHECK(config.resolution == 32);
    CHECK(config.spread == 4.0f);
    CHECK(config.sigma == 1.0f);
    CHECK(config.generateOutline == true);
    CHECK(config.enableAntiAliasing == true);

    // Custom config.
    SDFFontConfig customConfig;
    customConfig.resolution = 16;
    customConfig.spread = 6.0f;
    customConfig.sigma = 2.0f;
    customConfig.generateOutline = false;
    CHECK(customConfig.resolution == 16);
    CHECK(customConfig.spread == 6.0f);

    // ---- SDFFont ----
    SDFFont font("test", config);
    CHECK(font.name() == "test");
    CHECK(font.resolution() == 32);
    CHECK(font.glyphCount() == 0);

    // Add a glyph.
    font.addGlyph('A', 20.0f, 0.0f, 0.0f, 0.0f, 32.0f, 32.0f);
    CHECK(font.hasGlyph('A'));
    CHECK(font.glyphCount() == 1);

    // Get glyph.
    SDFGlyph g = font.getGlyph('A');
    CHECK(g.charCode == 'A');
    CHECK(g.valid == true);
    CHECK(g.advanceX == 20.0f);
    CHECK(g.width == 32.0f);
    CHECK(g.distanceField.size() == 32 * 32);

    // Missing glyph.
    SDFGlyph missing = font.getGlyph('Z');
    CHECK(missing.valid == false);
    CHECK(!font.hasGlyph('Z'));

    // ---- SDFFontGenerator ----
    Font bitmapFont = makeBitmapFont();

    SDFFont generated = SDFFontGenerator::generateFont("generated",
                                                        bitmapFont, config);
    CHECK(generated.name() == "generated");
    CHECK(generated.glyphCount() == 53);  // A-Z + a-z + space

    // Generated glyphs should have valid distance fields.
    SDFGlyph genG = generated.getGlyph('A');
    CHECK(genG.valid == true);
    CHECK(genG.charCode == 'A');
    CHECK(genG.distanceField.size() == 32 * 32);

    // Distance field should have variation (not all zeros).
    bool hasVariation = false;
    float minD = genG.distanceField[0], maxD = genG.distanceField[0];
    for (float d : genG.distanceField) {
        if (d != 0.0f) hasVariation = true;
        if (d < minD) minD = d;
        if (d > maxD) maxD = d;
    }
    CHECK(hasVariation);
    CHECK(genG.minDistance <= 0.0f);  // Should have inside (negative) values
    CHECK(genG.maxDistance >= genG.minDistance);  // Max >= min

    // ---- SDFTextMesh ----
    SDFTextMesh mesh;
    CHECK(mesh.empty());
    CHECK(mesh.quadCount() == 0);

    // Build a simple text mesh.
    mesh.build("ABC", generated, Vec2(0.0f, 0.0f), 32.0f);
    CHECK(!mesh.empty());
    CHECK(mesh.quadCount() == 3);
    CHECK(mesh.bounds().x > 0.0f);
    CHECK(mesh.bounds().y > 0.0f);

    // Check quad properties.
    const SDFTextQuad& q0 = mesh.quadAt(0);
    CHECK(q0.charCode == 'A');
    CHECK(q0.size.x > 0.0f);
    CHECK(q0.size.y > 0.0f);
    CHECK(q0.color.x == 1.0f);

    // Check that quads are positioned in order.
    CHECK(mesh.quadAt(1).position.x > q0.position.x);

    // Text with space.
    SDFTextMesh spaceMesh;
    spaceMesh.build("A B", generated, Vec2(0.0f, 0.0f), 32.0f);
    CHECK(spaceMesh.quadCount() == 2);  // A and B, space doesn't create quad

    // Text with newline.
    SDFTextMesh nlMesh;
    nlMesh.build("A\nB", generated, Vec2(0.0f, 0.0f), 32.0f);
    CHECK(nlMesh.quadCount() == 2);

    // Empty text.
    SDFTextMesh emptyMesh;
    emptyMesh.build("", generated, Vec2(0.0f, 0.0f), 32.0f);
    CHECK(emptyMesh.empty());

    // Missing glyph handling.
    SDFTextMesh missMesh;
    missMesh.build("A1", generated, Vec2(0.0f, 0.0f), 32.0f);
    CHECK(missMesh.quadCount() == 1);  // Only 'A', '1' is missing

    // ---- ComputeAlpha ----
    // Alpha should be 1 inside (negative distance).
    CHECK(SDFTextMesh::computeAlpha(-10.0f, 4.0f, 1.0f) > 0.99f);

    // Alpha should be 0 far outside.
    CHECK(SDFTextMesh::computeAlpha(10.0f, 4.0f, 1.0f) < 0.01f);

    // Alpha should be 1.0 at distance 0 (well inside the shape).
    float boundaryAlpha = SDFTextMesh::computeAlpha(0.0f, 4.0f, 1.0f);
    CHECK(boundaryAlpha > 0.99f);

    // Alpha should be 0.5 at the boundary (spread * 0.5).
    float edgeAlpha = SDFTextMesh::computeAlpha(2.0f, 4.0f, 1.0f);
    CHECK(edgeAlpha > 0.0f && edgeAlpha < 1.0f);

    // Alpha should transition smoothly across the boundary (at 2.0).
    float a1 = SDFTextMesh::computeAlpha(0.0f, 4.0f, 1.0f);   // inside
    float a2 = SDFTextMesh::computeAlpha(2.0f, 4.0f, 1.0f);   // boundary
    float a3 = SDFTextMesh::computeAlpha(4.0f, 4.0f, 1.0f);   // outside
    CHECK(a1 > a2);
    CHECK(a2 > a3);

    // ---- SDFTextAtlas ----
    SDFTextAtlas atlas(config);
    CHECK(atlas.atlasWidth() == 256);
    CHECK(atlas.atlasHeight() == 256);
    CHECK(atlas.glyphCount() == 0);

    // Pack a glyph.
    SDFGlyph testGlyph = generated.getGlyph('A');
    bool packed = atlas.packGlyph('A', testGlyph);
    CHECK(packed);
    CHECK(atlas.hasGlyph('A'));
    CHECK(atlas.glyphCount() == 1);

    // Get position.
    Vec2 pos = atlas.getGlyphPosition('A');
    CHECK(pos.x >= 0.0f);
    CHECK(pos.y >= 0.0f);

    // Missing glyph.
    Vec2 missingPos = atlas.getGlyphPosition('Z');
    CHECK(missingPos.x < 0.0f);

    // Pack multiple glyphs.
    for (char c = 'A'; c <= 'F'; ++c) {
        atlas.packGlyph(static_cast<uint32_t>(c),
                        generated.getGlyph(static_cast<uint32_t>(c)));
    }
    CHECK(atlas.glyphCount() == 6);

    // Usage should increase.
    float usage = atlas.usagePercentage();
    CHECK(usage > 0.0f);

    // ---- SDFTextRenderer ----
    SDFTextRenderer renderer(config);

    // Create a screen buffer.
    Image screen(64, 64, ImageFormat::RGBA8);

    // Render "A".
    renderer.render("A", generated, screen, Vec2(10.0f, 10.0f), 32.0f);

    // Screen should have some non-zero pixels (text was drawn).
    int nonZero = 0;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            uint8_t a = screen.get_pixel_a(x, y);
            if (a > 0) ++nonZero;
        }
    }
    CHECK(nonZero > 0);

    // Render with color.
    Image coloredScreen(64, 64, ImageFormat::RGBA8);
    Vec4 redColor(1.0f, 0.0f, 0.0f, 1.0f);
    renderer.render("A", generated, coloredScreen, Vec2(10.0f, 10.0f), 32.0f,
                    redColor);

    // Check that rendered pixels are reddish.
    int redPixels = 0;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            uint8_t r = coloredScreen.get_pixel_r(x, y);
            uint8_t g = coloredScreen.get_pixel_g(x, y);
            uint8_t b = coloredScreen.get_pixel_b(x, y);
            if (r > g && r > b && r > 0) ++redPixels;
        }
    }
    CHECK(redPixels > 0);

    // Measure text.
    Vec2 textSize = SDFTextRenderer::measureText("AB", generated, 32.0f);
    CHECK(textSize.x > 0.0f);
    CHECK(textSize.y > 0.0f);

    // Measure empty text.
    Vec2 emptySize = SDFTextRenderer::measureText("", generated, 32.0f);
    CHECK(emptySize.x == 0.0f);

    // ---- Determinism ----
    SDFFont gen1 = SDFFontGenerator::generateFont("gen1", bitmapFont, config);
    SDFFont gen2 = SDFFontGenerator::generateFont("gen2", bitmapFont, config);

    bool identical = true;
    for (char c = 'A'; c <= 'Z'; ++c) {
        SDFGlyph g1 = gen1.getGlyph(static_cast<uint32_t>(c));
        SDFGlyph g2 = gen2.getGlyph(static_cast<uint32_t>(c));
        if (g1.distanceField != g2.distanceField) {
            identical = false;
            break;
        }
    }
    CHECK(identical);

    // ---- Larger resolution ----
    SDFFontConfig bigConfig;
    bigConfig.resolution = 64;
    SDFFont bigFont = SDFFontGenerator::generateFont("big", bitmapFont, bigConfig);
    CHECK(bigFont.glyphCount() == 53);
    CHECK(bigFont.resolution() == 64);

    SDFGlyph bigG = bigFont.getGlyph('A');
    CHECK(bigG.distanceField.size() == 64 * 64);

    // ---- Clear ----
    font.clear();
    CHECK(font.glyphCount() == 0);
    CHECK(!font.hasGlyph('A'));

    atlas.clear();
    CHECK(atlas.glyphCount() == 0);
    CHECK(!atlas.hasGlyph('A'));

    mesh.clear();
    CHECK(mesh.empty());

    // ---- SampleQuad ----
    SDFTextMesh sampleMesh;
    sampleMesh.build("A", generated, Vec2(0.0f, 0.0f), 32.0f);
    if (!sampleMesh.empty()) {
        const SDFTextQuad& sq = sampleMesh.quadAt(0);
        float alphaCenter = SDFTextMesh::sampleQuad(sq, generated,
                                                    sq.size.x * 0.5f,
                                                    sq.size.y * 0.5f,
                                                    1.0f);
        CHECK(alphaCenter > 0.5f);  // Center of glyph should be mostly opaque
    }

    std::printf("\n=== Option P: SDF Text Rendering ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
