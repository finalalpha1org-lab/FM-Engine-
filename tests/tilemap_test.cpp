// ============================================================================
// FM Engine — Tilemap Test (Step 27t)
// ----------------------------------------------------------------------------
// Tests TilemapCell, Tileset, TilemapLayer, and Tilemap: cell access,
// painting, erasing, layer management, queries, serialization, and
// rectangular operations.
// ============================================================================

#include "rendering/Tilemap.h"

#include <cmath>
#include <cstdio>
#include <sstream>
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

// ---- TilemapCell ----

static void test_cell_defaults() {
    SECTION("TilemapCell: Defaults");
    fm::TilemapCell cell;
    CHECK(cell.isEmpty(), "Default cell is empty");
    CHECK(!cell.isValid(), "Default cell is not valid");
    CHECK(cell.tileIndex == -1, "Default tile index = -1");
    CHECK(cell.offset == fm::Vec2(0.0f, 0.0f), "Default offset = 0");
    CHECK(cell.rotation == 0.0f, "Default rotation = 0");
    CHECK(!cell.flipX && !cell.flipY, "Default no flips");
    CHECK(cell.frame == 0, "Default frame = 0");
}

static void test_cell_valid() {
    SECTION("TilemapCell: Valid");
    fm::TilemapCell cell;
    cell.tileIndex = 5;
    cell.offset = fm::Vec2(2.0f, 3.0f);
    cell.rotation = 0.5f;
    cell.flipX = true;
    cell.frame = 2;

    CHECK(!cell.isEmpty(), "Valid cell not empty");
    CHECK(cell.isValid(), "Valid cell is valid");
    CHECK(cell.tileIndex == 5, "Tile index = 5");
    CHECK(cell.offset == fm::Vec2(2.0f, 3.0f), "Offset set");
    CHECK(std::fabs(cell.rotation - 0.5f) < EPS, "Rotation set");
    CHECK(cell.flipX, "Flip X set");
    CHECK(cell.frame == 2, "Frame set");
}

// ---- Tileset ----

static void test_tileset_defaults() {
    SECTION("Tileset: Defaults");
    fm::Tileset ts;
    CHECK(ts.tileCount == 0, "Default tile count = 0");
    CHECK(ts.tileSize == fm::Vec2(16.0f, 16.0f), "Default tile size 16x16");
    CHECK(ts.columns == 1, "Default columns = 1");
}

static void test_tileset_valid_tile() {
    SECTION("Tileset: Valid Tile");
    fm::Tileset ts;
    ts.tileCount = 10;
    ts.columns = 5;

    CHECK(ts.isValidTile(0), "Tile 0 is valid");
    CHECK(ts.isValidTile(9), "Tile 9 is valid");
    CHECK(!ts.isValidTile(-1), "Tile -1 is invalid");
    CHECK(!ts.isValidTile(10), "Tile 10 is invalid");
}

static void test_tileset_tile_position() {
    SECTION("Tileset: Tile Position");
    fm::Tileset ts;
    ts.tileCount = 12;
    ts.tileSize = fm::Vec2(16.0f, 16.0f);
    ts.columns = 4;

    // Tile 0 → (0, 0)
    fm::Vec2 p0 = ts.tilePosition(0);
    CHECK(p0 == fm::Vec2(0.0f, 0.0f), "Tile 0 at (0, 0)");

    // Tile 3 → (3*16, 0) = (48, 0)
    fm::Vec2 p3 = ts.tilePosition(3);
    CHECK(p3 == fm::Vec2(48.0f, 0.0f), "Tile 3 at (48, 0)");

    // Tile 4 → (0, 16) (next row)
    fm::Vec2 p4 = ts.tilePosition(4);
    CHECK(p4 == fm::Vec2(0.0f, 16.0f), "Tile 4 at (0, 16)");

    // Tile 7 → (48, 16)
    fm::Vec2 p7 = ts.tilePosition(7);
    CHECK(p7 == fm::Vec2(48.0f, 16.0f), "Tile 7 at (48, 16)");
}

static void test_tileset_invalid_position() {
    SECTION("Tileset: Invalid Position");
    fm::Tileset ts;
    ts.tileCount = 4;
    ts.columns = 2;

    fm::Vec2 p = ts.tilePosition(-1);
    CHECK(p == fm::Vec2(0.0f, 0.0f), "Invalid tile → (0, 0)");

    p = ts.tilePosition(100);
    CHECK(p == fm::Vec2(0.0f, 0.0f), "Out-of-range tile → (0, 0)");
}

// ---- TilemapLayer ----

static void test_layer_resize() {
    SECTION("TilemapLayer: Resize");
    fm::TilemapLayer layer(10, 10);
    CHECK(layer.width() == 10, "Width 10");
    CHECK(layer.height() == 10, "Height 10");

    layer.resize(20, 20);
    CHECK(layer.width() == 20, "Width resized to 20");
    CHECK(layer.height() == 20, "Height resized to 20");
}

static void test_layer_paint_and_get() {
    SECTION("TilemapLayer: Paint and Get");
    fm::TilemapLayer layer(10, 10);

    layer.paint(5, 5, 3);
    auto cell = layer.getCell(5, 5);
    CHECK(cell.tileIndex == 3, "Painted cell has tile 3");
    CHECK(cell.isValid(), "Cell is valid");
    CHECK(layer.isPainted(5, 5), "Cell is painted");
}

static void test_layer_erase() {
    SECTION("TilemapLayer: Erase");
    fm::TilemapLayer layer(10, 10);
    layer.paint(3, 3, 5);
    CHECK(layer.isPainted(3, 3), "Painted before erase");

    layer.erase(3, 3);
    CHECK(!layer.isPainted(3, 3), "Not painted after erase");
    auto cell = layer.getCell(3, 3);
    CHECK(cell.isEmpty(), "Cell is empty after erase");
}

static void test_layer_out_of_bounds() {
    SECTION("TilemapLayer: Out of Bounds");
    fm::TilemapLayer layer(5, 5);

    auto cell = layer.getCell(-1, 0);
    CHECK(cell.isEmpty(), "Negative x → empty cell");

    cell = layer.getCell(10, 0);
    CHECK(cell.isEmpty(), "Out-of-range x → empty cell");

    cell = layer.getCell(0, 10);
    CHECK(cell.isEmpty(), "Out-of-range y → empty cell");
}

static void test_layer_set_cell() {
    SECTION("TilemapLayer: Set Cell");
    fm::TilemapLayer layer(5, 5);

    fm::TilemapCell cell;
    cell.tileIndex = 7;
    cell.offset = fm::Vec2(1.0f, 2.0f);
    cell.flipX = true;

    layer.setCell(2, 3, cell);
    auto retrieved = layer.getCell(2, 3);
    CHECK(retrieved.tileIndex == 7, "Tile index set");
    CHECK(retrieved.offset == fm::Vec2(1.0f, 2.0f), "Offset set");
    CHECK(retrieved.flipX, "Flip X set");
}

static void test_layer_painted_count() {
    SECTION("TilemapLayer: Painted Count");
    fm::TilemapLayer layer(5, 5);
    CHECK(layer.paintedCellCount() == 0, "No painted cells initially");

    layer.paint(0, 0, 1);
    layer.paint(1, 0, 2);
    layer.paint(2, 0, 3);
    CHECK(layer.paintedCellCount() == 3, "3 painted cells");

    layer.erase(1, 0);
    CHECK(layer.paintedCellCount() == 2, "2 painted after erase");
}

static void test_layer_clear() {
    SECTION("TilemapLayer: Clear");
    fm::TilemapLayer layer(5, 5);
    layer.paint(0, 0, 1);
    layer.paint(1, 1, 2);

    layer.clear();
    CHECK(layer.paintedCellCount() == 0, "All cells cleared");
    CHECK(layer.width() == 5, "Size preserved after clear");
    CHECK(layer.height() == 5, "Size preserved after clear");
}

static void test_layer_resize_preserves() {
    SECTION("TilemapLayer: Resize Preserves");
    fm::TilemapLayer layer(5, 5);
    layer.paint(2, 2, 10);

    layer.resize(10, 10);
    auto cell = layer.getCell(2, 2);
    CHECK(cell.tileIndex == 10, "Cell preserved after resize");
}

// ---- Tilemap ----

static void test_tilemap_defaults() {
    SECTION("Tilemap: Defaults");
    fm::Tilemap tilemap;
    CHECK(!tilemap.hasTileset(), "No tileset by default");
    CHECK(tilemap.layerCount() == 0, "No layers by default");
}

static void test_tilemap_set_tileset() {
    SECTION("Tilemap: Set Tileset");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 20;
    ts.tileSize = fm::Vec2(32.0f, 32.0f);
    ts.columns = 5;
    ts.name = "ground";

    tilemap.setTileset(ts);
    CHECK(tilemap.hasTileset(), "Has tileset");
    CHECK(tilemap.tileset().tileCount == 20, "Tile count = 20");
    CHECK(tilemap.tileset().name == "ground", "Tileset name = ground");
}

static void test_tilemap_add_layer() {
    SECTION("Tilemap: Add Layer");
    fm::Tilemap tilemap;
    auto* layer = tilemap.addLayer(10, 10);

    CHECK(tilemap.layerCount() == 1, "1 layer added");
    CHECK(layer != nullptr, "Layer pointer valid");
    CHECK(layer->width() == 10, "Layer width 10");
    CHECK(layer->height() == 10, "Layer height 10");
}

static void test_tilemap_remove_layer() {
    SECTION("Tilemap: Remove Layer");
    fm::Tilemap tilemap;
    tilemap.addLayer(5, 5);
    tilemap.addLayer(5, 5);
    tilemap.addLayer(5, 5);
    CHECK(tilemap.layerCount() == 3, "3 layers");

    tilemap.removeLayer(1);
    CHECK(tilemap.layerCount() == 2, "2 layers after remove");

    tilemap.removeLayer(10);
    CHECK(tilemap.layerCount() == 2, "Invalid index doesn't change count");
}

static void test_tilemap_get_layer() {
    SECTION("Tilemap: Get Layer");
    fm::Tilemap tilemap;
    tilemap.addLayer(5, 5);

    auto* layer = tilemap.getLayer(0);
    CHECK(layer != nullptr, "Layer 0 retrieved");

    auto* invalid = tilemap.getLayer(5);
    CHECK(invalid == nullptr, "Invalid layer index returns nullptr");

    auto* neg = tilemap.getLayer(-1);
    CHECK(neg == nullptr, "Negative layer index returns nullptr");
}

static void test_tilemap_paint() {
    SECTION("Tilemap: Paint");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    ts.tileSize = fm::Vec2(16.0f, 16.0f);
    ts.columns = 5;
    tilemap.setTileset(ts);
    tilemap.addLayer(10, 10);

    bool result = tilemap.paintTile(0, 3, 4, 5);
    CHECK(result, "Paint succeeded");

    auto cell = tilemap.getCell(0, 3, 4);
    CHECK(cell.tileIndex == 5, "Painted cell has tile 5");
    CHECK(tilemap.isPainted(0, 3, 4), "Cell is painted");
}

static void test_tilemap_paint_invalid() {
    SECTION("Tilemap: Paint Invalid");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 5;
    tilemap.setTileset(ts);
    tilemap.addLayer(5, 5);

    // Invalid tile index.
    bool result = tilemap.paintTile(0, 2, 2, 10);
    CHECK(!result, "Paint with invalid tile index fails");

    // Invalid layer.
    result = tilemap.paintTile(5, 2, 2, 1);
    CHECK(!result, "Paint with invalid layer fails");
}

static void test_tilemap_erase() {
    SECTION("Tilemap: Erase");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    tilemap.setTileset(ts);
    tilemap.addLayer(5, 5);
    tilemap.paintTile(0, 1, 1, 3);

    CHECK(tilemap.isPainted(0, 1, 1), "Painted before erase");
    tilemap.eraseTile(0, 1, 1);
    CHECK(!tilemap.isPainted(0, 1, 1), "Erased");
}

static void test_tilemap_paint_cell() {
    SECTION("Tilemap: Paint Cell");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    tilemap.setTileset(ts);
    tilemap.addLayer(5, 5);

    fm::TilemapCell cell;
    cell.tileIndex = 5;
    cell.offset = fm::Vec2(1.0f, 2.0f);
    cell.rotation = 0.5f;
    cell.flipX = true;
    cell.frame = 2;

    tilemap.paintCell(0, 2, 2, cell);
    auto retrieved = tilemap.getCell(0, 2, 2);
    CHECK(retrieved.tileIndex == 5, "Tile index set");
    CHECK(retrieved.offset == fm::Vec2(1.0f, 2.0f), "Offset set");
    CHECK(std::fabs(retrieved.rotation - 0.5f) < EPS, "Rotation set");
    CHECK(retrieved.flipX, "Flip X set");
    CHECK(retrieved.frame == 2, "Frame set");
}

static void test_tilemap_paint_rect() {
    SECTION("Tilemap: Paint Rect");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    tilemap.setTileset(ts);
    tilemap.addLayer(10, 10);

    // Paint a 3x2 rect at (1, 1) with tile 5.
    tilemap.paintRect(0, 1, 1, 3, 2, 5);

    for (int y = 1; y < 3; ++y) {
        for (int x = 1; x < 4; ++x) {
            auto cell = tilemap.getCell(0, x, y);
            CHECK(cell.tileIndex == 5, "Rect cell painted");
        }
    }

    // Outside the rect should not be painted.
    CHECK(!tilemap.isPainted(0, 0, 0), "Outside rect not painted");
    CHECK(!tilemap.isPainted(0, 4, 1), "Outside rect not painted");
}

static void test_tilemap_erase_rect() {
    SECTION("Tilemap: Erase Rect");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    tilemap.setTileset(ts);
    tilemap.addLayer(10, 10);

    // Paint a full row, then erase a rect.
    tilemap.paintRect(0, 0, 0, 10, 1, 1);
    CHECK(tilemap.isPainted(0, 0, 0), "Painted before erase rect");

    tilemap.eraseRect(0, 2, 0, 3, 1);
    CHECK(!tilemap.isPainted(0, 2, 0), "Erased from rect");
    CHECK(!tilemap.isPainted(0, 3, 0), "Erased from rect");
    CHECK(!tilemap.isPainted(0, 4, 0), "Erased from rect");
    CHECK(tilemap.isPainted(0, 0, 0), "Outside erase rect still painted");
    CHECK(tilemap.isPainted(0, 5, 0), "Outside erase rect still painted");
}

static void test_tilemap_get_painted_cells() {
    SECTION("Tilemap: Get Painted Cells");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    tilemap.setTileset(ts);
    tilemap.addLayer(5, 5);

    tilemap.paintTile(0, 0, 0, 1);
    tilemap.paintTile(0, 2, 3, 2);
    tilemap.paintTile(0, 4, 4, 3);

    auto cells = tilemap.getPaintedCells(0);
    CHECK(cells.size() == 3, "3 painted cells");
}

static void test_tilemap_world_position() {
    SECTION("Tilemap: World Position");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    ts.tileSize = fm::Vec2(16.0f, 16.0f);
    tilemap.setTileset(ts);
    tilemap.addLayer(10, 10);

    fm::Vec2 pos = tilemap.tileWorldPosition(0, 3, 2);
    CHECK(pos == fm::Vec2(48.0f, 32.0f), "World position (48, 32) for (3, 2)");

    pos = tilemap.tileWorldPosition(0, 0, 0);
    CHECK(pos == fm::Vec2(0.0f, 0.0f), "World position (0, 0) for (0, 0)");
}

static void test_tilemap_tile_uv() {
    SECTION("Tilemap: Tile UV");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 12;
    ts.tileSize = fm::Vec2(16.0f, 16.0f);
    ts.columns = 4;
    tilemap.setTileset(ts);

    fm::Vec2 uv = tilemap.tileUV(5);
    CHECK(uv == fm::Vec2(16.0f, 16.0f), "Tile 5 UV at (16, 16)");
}

// ---- Serialization ----

static void test_tilemap_serialize() {
    SECTION("Tilemap: Serialize");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    ts.tileSize = fm::Vec2(16.0f, 16.0f);
    ts.columns = 5;
    ts.name = "test";
    tilemap.setTileset(ts);
    tilemap.addLayer(5, 5);
    tilemap.paintTile(0, 1, 2, 3);

    std::string data = tilemap.serialize();
    CHECK(!data.empty(), "Serialize produces output");
    CHECK(data.find("TILESET") != std::string::npos, "Contains TILESET");
    CHECK(data.find("LAYERS") != std::string::npos, "Contains LAYERS");
    CHECK(data.find("CELL") != std::string::npos, "Contains CELL");
}

static void test_tilemap_roundtrip() {
    SECTION("Tilemap: Roundtrip");
    fm::Tilemap original;
    fm::Tileset ts;
    ts.tileCount = 20;
    ts.tileSize = fm::Vec2(32.0f, 32.0f);
    ts.columns = 5;
    ts.name = "roundtrip";
    original.setTileset(ts);
    original.addLayer(10, 10);

    // Paint some tiles.
    original.paintTile(0, 0, 0, 1);
    original.paintTile(0, 3, 5, 2);
    original.paintTile(0, 7, 9, 3);

    // Paint with transformations.
    fm::TilemapCell cell;
    cell.tileIndex = 10;
    cell.offset = fm::Vec2(2.0f, 4.0f);
    cell.flipX = true;
    original.paintCell(0, 4, 4, cell);

    std::string data = original.serialize();

    fm::Tilemap restored;
    bool ok = restored.deserialize(data);
    CHECK(ok, "Deserialize succeeds");
    CHECK(restored.hasTileset(), "Restored has tileset");
    CHECK(restored.tileset().name == "roundtrip", "Restored tileset name");
    CHECK(restored.layerCount() == 1, "Restored 1 layer");

    // Check painted cells.
    CHECK(restored.isPainted(0, 0, 0), "Cell (0,0) restored");
    CHECK(restored.getCell(0, 0, 0).tileIndex == 1, "Tile 1 restored");
    CHECK(restored.isPainted(0, 3, 5), "Cell (3,5) restored");
    CHECK(restored.isPainted(0, 7, 9), "Cell (7,9) restored");
    CHECK(restored.isPainted(0, 4, 4), "Cell (4,4) restored");

    auto restoredCell = restored.getCell(0, 4, 4);
    CHECK(restoredCell.tileIndex == 10, "Transformed cell tile index");
    CHECK(restoredCell.flipX, "Transformed cell flip X");
    CHECK(restoredCell.offset == fm::Vec2(2.0f, 4.0f), "Transformed cell offset");
}

static void test_tilemap_deserialize_invalid() {
    SECTION("Tilemap: Deserialize Invalid");
    fm::Tilemap tilemap;
    bool ok = tilemap.deserialize("GARBAGE");
    CHECK(!ok, "Invalid data fails deserialize");
}

static void test_tilemap_clear() {
    SECTION("Tilemap: Clear");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    tilemap.setTileset(ts);
    tilemap.addLayer(5, 5);
    tilemap.paintTile(0, 0, 0, 1);

    tilemap.clear();
    CHECK(!tilemap.hasTileset(), "Tileset cleared");
    CHECK(tilemap.layerCount() == 0, "Layers cleared");
}

static void test_tilemap_multi_layer() {
    SECTION("Tilemap: Multi Layer");
    fm::Tilemap tilemap;
    fm::Tileset ts;
    ts.tileCount = 10;
    tilemap.setTileset(ts);
    tilemap.addLayer(5, 5);  // Layer 0
    tilemap.addLayer(5, 5);  // Layer 1

    // Paint different tiles on different layers.
    tilemap.paintTile(0, 1, 1, 2);
    tilemap.paintTile(1, 1, 1, 3);

    // Layer 0 has tile 2, Layer 1 has tile 3.
    CHECK(tilemap.getCell(0, 1, 1).tileIndex == 2, "Layer 0 has tile 2");
    CHECK(tilemap.getCell(1, 1, 1).tileIndex == 3, "Layer 1 has tile 3");
    CHECK(!tilemap.isPainted(1, 1, 1) ||
          tilemap.getCell(1, 1, 1).tileIndex == 3, "Layer 1 painted");
}

int main() {
    std::printf("=== Tilemap Step 27t ===\n");

    test_cell_defaults();
    test_cell_valid();
    test_tileset_defaults();
    test_tileset_valid_tile();
    test_tileset_tile_position();
    test_tileset_invalid_position();
    test_layer_resize();
    test_layer_paint_and_get();
    test_layer_erase();
    test_layer_out_of_bounds();
    test_layer_set_cell();
    test_layer_painted_count();
    test_layer_clear();
    test_layer_resize_preserves();
    test_tilemap_defaults();
    test_tilemap_set_tileset();
    test_tilemap_add_layer();
    test_tilemap_remove_layer();
    test_tilemap_get_layer();
    test_tilemap_paint();
    test_tilemap_paint_invalid();
    test_tilemap_erase();
    test_tilemap_paint_cell();
    test_tilemap_paint_rect();
    test_tilemap_erase_rect();
    test_tilemap_get_painted_cells();
    test_tilemap_world_position();
    test_tilemap_tile_uv();
    test_tilemap_serialize();
    test_tilemap_roundtrip();
    test_tilemap_deserialize_invalid();
    test_tilemap_clear();
    test_tilemap_multi_layer();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
