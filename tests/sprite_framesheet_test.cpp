// ============================================================================
// FM Engine — Sprite Framesheet Test (Step 27u)
// ----------------------------------------------------------------------------
// Tests SheetFrame, SpriteSheet: grid layout, packed layout, frame
// access, region conversion, animation clip data, and serialization.
// ============================================================================

#include "rendering/SpriteFramesheet.h"
#include "rendering/SpriteAnimation.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;

// ---- SheetFrame ----

static void test_sheet_frame_defaults() {
    SECTION("SheetFrame: Defaults");
    fm::SheetFrame frame;
    CHECK(!frame.isValid(), "Default frame is invalid");
    CHECK(frame.duration == 0.0f, "Default duration = 0");
    CHECK(frame.index == 0, "Default index = 0");
}

static void test_sheet_frame_valid() {
    SECTION("SheetFrame: Valid");
    fm::SheetFrame frame;
    frame.region = fm::SpriteRegion::make(10, 20, 30, 40, 200, 200);
    frame.duration = 0.1f;
    frame.index = 3;

    CHECK(frame.isValid(), "Frame with region is valid");
    CHECK(std::fabs(frame.duration - 0.1f) < EPS, "Duration set");
    CHECK(frame.index == 3, "Index set");
    CHECK(frame.region.x == 10, "Region x = 10");
    CHECK(frame.region.y == 20, "Region y = 20");
    CHECK(frame.region.w == 30, "Region w = 30");
    CHECK(frame.region.h == 40, "Region h = 40");
}

static void test_sheet_frame_to_region() {
    SECTION("SheetFrame: To Region");
    fm::SheetFrame frame;
    frame.region = fm::SpriteRegion::make(10, 20, 30, 40, 100, 100);

    fm::SpriteRegion r = frame.toRegion(100, 100);
    CHECK(r.valid(), "Converted region is valid");
    CHECK(r.x == 10, "Region x preserved");
    CHECK(r.y == 20, "Region y preserved");
    CHECK(r.w == 30, "Region w preserved");
    CHECK(r.h == 40, "Region h preserved");
}

// ---- SpriteSheet: Grid layout ----

static void test_grid_layout() {
    SECTION("SpriteSheet: Grid Layout");
    fm::SpriteSheet sheet("grid");
    sheet.setGridLayout(4, 16, 16, 12);  // 4 columns, 12 frames

    CHECK(sheet.layout() == fm::FrameLayout::Grid, "Layout is Grid");
    CHECK(sheet.frameCount() == 12, "12 frames generated");
    CHECK(sheet.atlasWidth() == 64, "Atlas width = 4 * 16 = 64");
    CHECK(sheet.atlasHeight() == 48, "Atlas height = 3 * 16 = 48");
}

static void test_grid_frame_positions() {
    SECTION("SpriteSheet: Grid Frame Positions");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(4, 16, 16, 12);

    // Frame 0 → (0, 0)
    auto f0 = sheet.getFrame(0);
    CHECK(f0.region.x == 0, "Frame 0 x = 0");
    CHECK(f0.region.y == 0, "Frame 0 y = 0");

    // Frame 3 → (48, 0) (last in first row)
    auto f3 = sheet.getFrame(3);
    CHECK(f3.region.x == 48, "Frame 3 x = 48");
    CHECK(f3.region.y == 0, "Frame 3 y = 0");

    // Frame 4 → (0, 16) (first in second row)
    auto f4 = sheet.getFrame(4);
    CHECK(f4.region.x == 0, "Frame 4 x = 0");
    CHECK(f4.region.y == 16, "Frame 4 y = 16");

    // Frame 11 → (48, 32) (last in third row)
    auto f11 = sheet.getFrame(11);
    CHECK(f11.region.x == 48, "Frame 11 x = 48");
    CHECK(f11.region.y == 32, "Frame 11 y = 32");
}

static void test_grid_frame_indices() {
    SECTION("SpriteSheet: Grid Frame Indices");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(3, 16, 16, 9);

    for (int i = 0; i < 9; ++i) {
        auto f = sheet.getFrame(i);
        CHECK(f.index == i, "Frame index matches position");
    }
}

static void test_grid_auto_frame_count() {
    SECTION("SpriteSheet: Grid Auto Frame Count");
    fm::SpriteSheet sheet;
    sheet.setAtlasSize(64, 64);
    sheet.setGridLayout(4, 16, 16);  // No frame count → auto

    // 64/16 = 4 rows × 4 columns = 16 frames
    CHECK(sheet.frameCount() == 16, "16 frames auto-computed");
}

// ---- SpriteSheet: Packed layout ----

static void test_packed_layout() {
    SECTION("SpriteSheet: Packed Layout");
    fm::SpriteSheet sheet("packed");
    sheet.setAtlasSize(200, 200);

    sheet.addPackedFrame(0, 0, 30, 30, 0.1f);
    sheet.addPackedFrame(35, 0, 25, 25, 0.15f);
    sheet.addPackedFrame(65, 0, 40, 40, 0.08f);

    CHECK(sheet.layout() == fm::FrameLayout::Packed, "Layout is Packed");
    CHECK(sheet.frameCount() == 3, "3 packed frames");
}

static void test_packed_frame_data() {
    SECTION("SpriteSheet: Packed Frame Data");
    fm::SpriteSheet sheet;
    sheet.setAtlasSize(100, 100);
    sheet.addPackedFrame(10, 20, 30, 40, 0.2f);

    auto f = sheet.getFrame(0);
    CHECK(f.region.x == 10, "Packed frame x = 10");
    CHECK(f.region.y == 20, "Packed frame y = 20");
    CHECK(f.region.w == 30, "Packed frame w = 30");
    CHECK(f.region.h == 40, "Packed frame h = 40");
    CHECK(std::fabs(f.duration - 0.2f) < EPS, "Packed frame duration");
    CHECK(f.index == 0, "Packed frame index = 0");
}

static void test_add_frame_from_region() {
    SECTION("SpriteSheet: Add Frame from Region");
    fm::SpriteSheet sheet;
    sheet.setAtlasSize(100, 100);

    fm::SpriteRegion region = fm::SpriteRegion::make(5, 10, 15, 20, 100, 100);
    sheet.addFrame(region, 0.1f);

    CHECK(sheet.frameCount() == 1, "1 frame added");
    auto f = sheet.getFrame(0);
    CHECK(f.region.x == 5, "Frame x = 5");
    CHECK(f.region.y == 10, "Frame y = 10");
    CHECK(std::fabs(f.duration - 0.1f) < EPS, "Frame duration");
}

// ---- SpriteSheet: Frame access ----

static void test_get_frame_out_of_bounds() {
    SECTION("SpriteSheet: Get Frame Out of Bounds");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(2, 16, 16, 4);

    auto f = sheet.getFrame(-1);
    CHECK(!f.isValid(), "Negative index → invalid frame");

    f = sheet.getFrame(100);
    CHECK(!f.isValid(), "Large index → invalid frame");
}

static void test_empty_sheet() {
    SECTION("SpriteSheet: Empty");
    fm::SpriteSheet sheet;
    CHECK(sheet.isEmpty(), "Empty sheet");
    CHECK(sheet.frameCount() == 0, "0 frames");
}

// ---- SpriteSheet: Regions ----

static void test_get_regions() {
    SECTION("SpriteSheet: Get Regions");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(2, 16, 16, 4);

    auto regions = sheet.getRegions();
    CHECK(regions.size() == 4, "4 regions");

    CHECK(regions[0].x == 0, "Region 0 x = 0");
    CHECK(regions[1].x == 16, "Region 1 x = 16");
    CHECK(regions[2].x == 0, "Region 2 x = 0");
    CHECK(regions[2].y == 16, "Region 2 y = 16");
}

static void test_get_regions_uvs() {
    SECTION("SpriteSheet: Get Regions UVs");
    fm::SpriteSheet sheet;
    sheet.setAtlasSize(64, 64);
    sheet.setGridLayout(2, 32, 32, 4);

    auto regions = sheet.getRegions();
    // Region 0: (0, 0, 32, 32) in 64x64 atlas
    // UV0 = (0/64, 1 - (0+32)/64) = (0, 0.5)
    // UV1 = (32/64, 1 - 0/64) = (0.5, 1.0)
    CHECK(std::fabs(regions[0].uv0.x - 0.0f) < EPS, "Region 0 UV0 x = 0");
    CHECK(std::fabs(regions[0].uv0.y - 0.5f) < EPS, "Region 0 UV0 y = 0.5");
    CHECK(std::fabs(regions[0].uv1.x - 0.5f) < EPS, "Region 0 UV1 x = 0.5");
    CHECK(std::fabs(regions[0].uv1.y - 1.0f) < EPS, "Region 0 UV1 y = 1.0");
}

// ---- SpriteSheet: Settings ----

static void test_default_frame_rate() {
    SECTION("SpriteSheet: Default Frame Rate");
    fm::SpriteSheet sheet;
    CHECK(std::fabs(sheet.defaultFrameRate() - 12.0f) < EPS, "Default rate = 12");

    sheet.setDefaultFrameRate(24.0f);
    CHECK(std::fabs(sheet.defaultFrameRate() - 24.0f) < EPS, "Rate set to 24");
}

static void test_loop_setting() {
    SECTION("SpriteSheet: Loop Setting");
    fm::SpriteSheet sheet;
    CHECK(sheet.loop(), "Default loop = true");

    sheet.setLoop(false);
    CHECK(!sheet.loop(), "Loop set to false");

    sheet.setLoop(true);
    CHECK(sheet.loop(), "Loop set to true");
}

static void test_name() {
    SECTION("SpriteSheet: Name");
    fm::SpriteSheet sheet("my_sheet");
    CHECK(sheet.name() == "my_sheet", "Name set");

    sheet.setName("renamed");
    CHECK(sheet.name() == "renamed", "Name changed");
}

// ---- SpriteSheet: Animation clip integration ----

static void test_to_anim_clip_data() {
    SECTION("SpriteSheet: To Anim Clip Data");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(2, 16, 16, 4);
    sheet.setDefaultFrameRate(15.0f);
    sheet.setLoop(true);

    auto data = sheet.toAnimClipData();
    CHECK(data.regions.size() == 4, "4 regions in clip data");
    CHECK(std::fabs(data.frameRate - 15.0f) < EPS, "Frame rate = 15");
    CHECK(data.loop, "Loop = true");
}

static void test_to_anim_clip_data_loop_false() {
    SECTION("SpriteSheet: To Anim Clip Data No Loop");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(2, 16, 16, 4);
    sheet.setLoop(false);

    auto data = sheet.toAnimClipData();
    CHECK(!data.loop, "Loop = false");
}

static void test_to_anim_clip_integration() {
    SECTION("SpriteSheet: Integration with SpriteAnimator");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(3, 16, 16, 9);
    sheet.setDefaultFrameRate(10.0f);

    auto data = sheet.toAnimClipData();

    // Create an animation clip from the sheet data.
    fm::SpriteAnimationClip clip;
    clip.name = "from_sheet";
    clip.frames = data.regions;
    clip.frameRate = data.frameRate;
    clip.loop = data.loop ? fm::SpriteAnimLoop::Loop : fm::SpriteAnimLoop::None;

    CHECK(clip.isValid(), "Clip created from sheet data");
    CHECK(clip.frames.size() == 9, "9 frames in clip");
    CHECK(std::fabs(clip.frameRate - 10.0f) < EPS, "Clip frame rate = 10");

    // Use with SpriteAnimator.
    fm::SpriteAnimator animator;
    animator.setClip(&clip);
    animator.play();

    animator.update(0.1f);  // 0.1s at 10fps = 1 frame
    CHECK(animator.currentFrame() == 1, "Animator advances through sheet frames");
}

// ---- Serialization ----

static void test_serialize() {
    SECTION("SpriteSheet: Serialize");
    fm::SpriteSheet sheet("test");
    sheet.setGridLayout(2, 16, 16, 4);
    sheet.setDefaultFrameRate(20.0f);
    sheet.setLoop(true);

    std::string data = sheet.serialize();
    CHECK(!data.empty(), "Serialize produces output");
    CHECK(data.find("SHEET test") != std::string::npos, "Contains SHEET name");
    CHECK(data.find("LAYOUT") != std::string::npos, "Contains LAYOUT");
    CHECK(data.find("FRAMES 4") != std::string::npos, "Contains 4 frames");
    CHECK(data.find("RATE 20") != std::string::npos, "Contains frame rate");
    CHECK(data.find("END") != std::string::npos, "Contains END marker");
}

static void test_roundtrip_grid() {
    SECTION("SpriteSheet: Roundtrip Grid");
    fm::SpriteSheet original("grid_rt");
    original.setGridLayout(3, 16, 16, 9);
    original.setDefaultFrameRate(15.0f);
    original.setLoop(false);

    std::string data = original.serialize();

    fm::SpriteSheet restored;
    bool ok = restored.deserialize(data);
    CHECK(ok, "Deserialize succeeds");
    CHECK(restored.name() == "grid_rt", "Name restored");
    CHECK(restored.frameCount() == 9, "9 frames restored");
    CHECK(std::fabs(restored.defaultFrameRate() - 15.0f) < EPS, "Frame rate restored");
    CHECK(!restored.loop(), "Loop setting restored");

    // Check frame positions.
    auto f0 = restored.getFrame(0);
    CHECK(f0.region.x == 0, "Frame 0 x restored");
    auto f8 = restored.getFrame(8);
    CHECK(f8.region.x == 32, "Frame 8 x restored");
    CHECK(f8.region.y == 32, "Frame 8 y restored");
}

static void test_roundtrip_packed() {
    SECTION("SpriteSheet: Roundtrip Packed");
    fm::SpriteSheet original("packed_rt");
    original.setAtlasSize(200, 200);
    original.addPackedFrame(10, 20, 30, 40, 0.15f);
    original.addPackedFrame(50, 60, 25, 25, 0.10f);
    original.setDefaultFrameRate(24.0f);
    original.setLoop(true);

    std::string data = original.serialize();

    fm::SpriteSheet restored;
    bool ok = restored.deserialize(data);
    CHECK(ok, "Packed deserialize succeeds");
    CHECK(restored.name() == "packed_rt", "Packed name restored");
    CHECK(restored.frameCount() == 2, "2 packed frames restored");

    auto f0 = restored.getFrame(0);
    CHECK(f0.region.x == 10, "Packed frame 0 x restored");
    CHECK(f0.region.y == 20, "Packed frame 0 y restored");
    CHECK(f0.region.w == 30, "Packed frame 0 w restored");
    CHECK(f0.region.h == 40, "Packed frame 0 h restored");
    CHECK(std::fabs(f0.duration - 0.15f) < EPS, "Packed frame 0 duration restored");

    auto f1 = restored.getFrame(1);
    CHECK(f1.region.x == 50, "Packed frame 1 x restored");
    CHECK(f1.region.y == 60, "Packed frame 1 y restored");
    CHECK(std::fabs(f1.duration - 0.10f) < EPS, "Packed frame 1 duration restored");
}

static void test_deserialize_invalid() {
    SECTION("SpriteSheet: Deserialize Invalid");
    fm::SpriteSheet sheet;
    bool ok = sheet.deserialize("GARBAGE");
    CHECK(!ok, "Invalid data fails deserialize");

    ok = sheet.deserialize("");
    CHECK(!ok, "Empty data fails deserialize");
}

static void test_clear() {
    SECTION("SpriteSheet: Clear");
    fm::SpriteSheet sheet;
    sheet.setGridLayout(2, 16, 16, 4);
    sheet.setDefaultFrameRate(30.0f);

    sheet.clear();
    CHECK(sheet.isEmpty(), "Sheet cleared");
    CHECK(sheet.frameCount() == 0, "0 frames after clear");
    CHECK(std::fabs(sheet.defaultFrameRate() - 12.0f) < EPS, "Frame rate reset to default");
    CHECK(sheet.loop(), "Loop reset to true");
}

static void test_multiple_packed_frames() {
    SECTION("SpriteSheet: Multiple Packed Frames");
    fm::SpriteSheet sheet;
    sheet.setAtlasSize(300, 200);

    for (int i = 0; i < 20; ++i) {
        sheet.addPackedFrame(i * 15, 0, 12, 12, 0.1f);
    }

    CHECK(sheet.frameCount() == 20, "20 packed frames");
    for (int i = 0; i < 20; ++i) {
        auto f = sheet.getFrame(i);
        CHECK(f.region.x == i * 15, "Frame x position correct");
        CHECK(f.index == i, "Frame index correct");
    }
}

int main() {
    std::printf("=== Sprite Framesheet Step 27u ===\n");

    test_sheet_frame_defaults();
    test_sheet_frame_valid();
    test_sheet_frame_to_region();
    test_grid_layout();
    test_grid_frame_positions();
    test_grid_frame_indices();
    test_grid_auto_frame_count();
    test_packed_layout();
    test_packed_frame_data();
    test_add_frame_from_region();
    test_get_frame_out_of_bounds();
    test_empty_sheet();
    test_get_regions();
    test_get_regions_uvs();
    test_default_frame_rate();
    test_loop_setting();
    test_name();
    test_to_anim_clip_data();
    test_to_anim_clip_data_loop_false();
    test_to_anim_clip_integration();
    test_serialize();
    test_roundtrip_grid();
    test_roundtrip_packed();
    test_deserialize_invalid();
    test_clear();
    test_multiple_packed_frames();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
