// ============================================================================
// FM Engine — Asset Browser UI Test (Step 26h)
// ----------------------------------------------------------------------------
// Tests the AssetBrowser, AssetPreview, and AssetImportPipeline:
// drag-drop, preview rendering, import pipeline, filtering, sorting,
// and ImGui rendering.
// ============================================================================

#include "editor/AssetBrowser.h"
#include "editor/ImGui.h"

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

static void setupWindow(fm::ImGuiContext& imgui, const std::string& name,
                        float w = 400, float h = 400) {
    imgui.windows[name].open = true;
    imgui.windows[name].posX = 10.0f;
    imgui.windows[name].posY = 10.0f;
    imgui.windows[name].sizeX = w;
    imgui.windows[name].sizeY = h;
}

// ---- AssetPreview ----

static void test_preview_colors() {
    SECTION("AssetPreview: Colors");
    unsigned char r, g, b;
    fm::AssetPreview::previewColor(fm::AssetType::Texture, &r, &g, &b);
    CHECK(r != 0 || g != 0 || b != 0, "Texture preview has non-zero color");

    fm::AssetPreview::previewColor(fm::AssetType::AudioClip, &r, &g, &b);
    CHECK(r != 0 || g != 0 || b != 0, "Audio preview has non-zero color");

    fm::AssetPreview::previewColor(fm::AssetType::Unknown, &r, &g, &b);
    CHECK(r == 100 && g == 100 && b == 100, "Unknown preview uses default gray");
}

static void test_preview_draw() {
    SECTION("AssetPreview: Draw");
    fm::AssetMeta asset;
    asset.name = "TestTex";
    asset.type = fm::AssetType::Texture;

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    fm::AssetPreview::draw(imgui, asset, 10, 10, 100, 80);

    // Should produce: 1 bg rect + 4 border lines + 1 text = 6 commands.
    CHECK(imgui.drawCommands.size() == 6, "Preview draw produces 6 commands");

    // Text should contain the asset name.
    bool hasName = false;
    for (const auto& cmd : imgui.drawCommands) {
        if (cmd.type == fm::DrawType::Text &&
            cmd.text == "TestTex") {
            hasName = true;
            break;
        }
    }
    CHECK(hasName, "Preview draws asset name");

    imgui.endFrame();
}

// ---- AssetImportPipeline ----

static void test_import_pipeline() {
    SECTION("AssetImportPipeline: Basic Import");
    fm::AssetRegistry registry;
    fm::AssetImportPipeline pipeline(registry);

    uint32_t id = pipeline.import("texture01", fm::AssetType::Texture,
                                  1024, "textures/tex01.png");
    CHECK(id != 0, "Import returns valid asset ID");
    CHECK(registry.count() == 1, "Registry has 1 asset after import");
    CHECK(pipeline.importCount() == 1, "Import count = 1");
    CHECK(pipeline.lastError().empty(), "No error on successful import");
}

static void test_import_validation() {
    SECTION("AssetImportPipeline: Validation");
    fm::AssetRegistry registry;
    fm::AssetImportPipeline pipeline(registry);

    // Empty name should fail.
    uint32_t id = pipeline.import("", fm::AssetType::Texture);
    CHECK(id == 0, "Empty name import returns 0");
    CHECK(!pipeline.lastError().empty(), "Error message set for empty name");
    CHECK(pipeline.importCount() == 0, "Import count not incremented on failure");

    // Valid import after failure.
    id = pipeline.import("valid", fm::AssetType::Material);
    CHECK(id != 0, "Valid import after failure works");
    CHECK(pipeline.importCount() == 1, "Import count = 1 after recovery");
}

static void test_batch_import() {
    SECTION("AssetImportPipeline: Batch Import");
    fm::AssetRegistry registry;
    fm::AssetImportPipeline pipeline(registry);

    fm::AssetImport imp1;
    imp1.name = "asset1";
    imp1.type = fm::AssetType::Texture;
    imp1.validate();

    fm::AssetImport imp2;
    imp2.name = "asset2";
    imp2.type = fm::AssetType::AudioClip;
    imp2.validate();

    fm::AssetImport bad;
    bad.name = "";  // invalid
    bad.validate();

    std::vector<fm::AssetImport> imports = {imp1, imp2, bad};
    std::size_t count = pipeline.batchImport(imports);

    CHECK(count == 2, "Batch import returns 2 successful imports");
    CHECK(registry.count() == 2, "Registry has 2 assets after batch");
    CHECK(pipeline.importCount() == 2, "Import count = 2");
}

static void test_pipeline_reset() {
    SECTION("AssetImportPipeline: Reset");
    fm::AssetRegistry registry;
    fm::AssetImportPipeline pipeline(registry);

    pipeline.import("a", fm::AssetType::Texture);
    pipeline.import("", fm::AssetType::Texture);  // error
    CHECK(pipeline.importCount() == 1, "Import count = 1 before reset");

    pipeline.reset();
    CHECK(pipeline.importCount() == 0, "Import count = 0 after reset");
    CHECK(pipeline.lastError().empty(), "Error cleared after reset");
}

// ---- AssetBrowser ----

static void test_browser_grid_view() {
    SECTION("AssetBrowser: Grid View");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    CHECK(browser.viewMode() == fm::AssetBrowser::ViewMode::Grid,
          "Default view mode is Grid");

    browser.setViewMode(fm::AssetBrowser::ViewMode::List);
    CHECK(browser.viewMode() == fm::AssetBrowser::ViewMode::List,
          "View mode can be switched to List");

    browser.setViewMode(fm::AssetBrowser::ViewMode::Grid);
    CHECK(browser.viewMode() == fm::AssetBrowser::ViewMode::Grid,
          "View mode can be switched back to Grid");
}

static void test_browser_sorting() {
    SECTION("AssetBrowser: Sorting");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    // Add assets with different names/sizes.
    registry.registerAsset("delta", fm::AssetType::Texture, 100);
    registry.registerAsset("alpha", fm::AssetType::Texture, 300);
    registry.registerAsset("charlie", fm::AssetType::Texture, 200);

    // Sort by name.
    browser.setSortMode(fm::AssetBrowser::SortMode::Name);
    auto sorted = browser.getDisplayAssets();
    CHECK(sorted.size() == 3, "Sort by name: 3 assets");
    CHECK(sorted[0].name == "alpha", "Sort by name: first is alpha");

    // Sort by size (descending).
    browser.setSortMode(fm::AssetBrowser::SortMode::Size);
    sorted = browser.getDisplayAssets();
    CHECK(sorted[0].name == "alpha", "Sort by size: largest first");

    // Sort by type.
    browser.setSortMode(fm::AssetBrowser::SortMode::Type);
    sorted = browser.getDisplayAssets();
    CHECK(sorted.size() == 3, "Sort by type: 3 assets");

    // Sort by ID.
    browser.setSortMode(fm::AssetBrowser::SortMode::Id);
    sorted = browser.getDisplayAssets();
    CHECK(sorted[0].id < sorted[1].id, "Sort by ID: ascending order");
}

static void test_browser_filtering() {
    SECTION("AssetBrowser: Filtering");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    registry.registerAsset("tex1", fm::AssetType::Texture, 100);
    registry.registerAsset("mat1", fm::AssetType::Material, 200);
    registry.registerAsset("tex2", fm::AssetType::Texture, 300);

    // No filter.
    browser.setFilterType(fm::AssetType::Unknown);
    CHECK(browser.getDisplayAssets().size() == 3, "No filter: all 3 assets");

    // Filter by Texture.
    browser.setFilterType(fm::AssetType::Texture);
    auto filtered = browser.getDisplayAssets();
    CHECK(filtered.size() == 2, "Filter Texture: 2 assets");
    CHECK(filtered[0].type == fm::AssetType::Texture, "Filtered assets are Texture");

    // Filter by Material.
    browser.setFilterType(fm::AssetType::Material);
    filtered = browser.getDisplayAssets();
    CHECK(filtered.size() == 1, "Filter Material: 1 asset");
}

static void test_browser_drag_drop() {
    SECTION("AssetBrowser: Drag-Drop");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    // Drop an asset.
    uint32_t id = browser.handleDrop("dropped_tex", fm::AssetType::Texture,
                                     512, "dropped.png");
    CHECK(id != 0, "Drop creates an asset");
    CHECK(registry.count() == 1, "Registry has 1 asset after drop");

    // Drag start on the dropped asset.
    bool canDrag = browser.handleDragStart(id);
    CHECK(canDrag, "handleDragStart returns true for valid asset");
    CHECK(browser.dragId() == id, "dragId set to the asset ID");

    // Drag start on invalid asset.
    bool canDragBad = browser.handleDragStart(99999);
    CHECK(!canDragBad, "handleDragStart returns false for invalid asset");

    // End drag.
    browser.endDrag();
    CHECK(browser.dragId() == 0, "dragId cleared after endDrag");
}

static void test_browser_import() {
    SECTION("AssetBrowser: Import");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    uint32_t id = browser.importAsset("imported", fm::AssetType::Shader);
    CHECK(id != 0, "importAsset creates an asset");
    CHECK(browser.pipeline().importCount() == 1, "Pipeline import count = 1");
}

static void test_browser_render_grid() {
    SECTION("AssetBrowser: Render Grid");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    registry.registerAsset("tex1", fm::AssetType::Texture, 100);
    registry.registerAsset("mat1", fm::AssetType::Material, 200);
    registry.registerAsset("aud1", fm::AssetType::AudioClip, 300);

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Asset Browser", 500, 500);

    bool drawn = browser.render(imgui);
    CHECK(drawn, "render returns true when window is open");
    CHECK(imgui.drawCommands.size() > 0, "Browser produces draw commands");

    // Should have a summary with asset count.
    bool hasSummary = false;
    for (const auto& cmd : imgui.drawCommands) {
        if (cmd.type == fm::DrawType::Text &&
            cmd.text.find("Assets:") != std::string::npos) {
            hasSummary = true;
            break;
        }
    }
    CHECK(hasSummary, "Browser draws asset count summary");

    imgui.endFrame();
}

static void test_browser_render_list() {
    SECTION("AssetBrowser: Render List");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    registry.registerAsset("tex1", fm::AssetType::Texture, 100);
    registry.registerAsset("mat1", fm::AssetType::Material, 200);

    browser.setViewMode(fm::AssetBrowser::ViewMode::List);

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Asset Browser", 500, 500);

    bool drawn = browser.render(imgui);
    CHECK(drawn, "List view render returns true");
    CHECK(imgui.drawCommands.size() > 0, "List view produces draw commands");

    imgui.endFrame();
}

static void test_browser_render_closed() {
    SECTION("AssetBrowser: Render Closed");
    fm::AssetRegistry registry;
    fm::AssetBrowser browser(registry);

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    imgui.windows["ClosedBrowser"].open = false;

    bool drawn = browser.render(imgui, "ClosedBrowser");
    CHECK(!drawn, "render returns false when window is closed");

    imgui.endFrame();
}

static void test_type_name() {
    SECTION("AssetBrowser: Type Names");
    CHECK(std::string(fm::AssetBrowser::typeName(fm::AssetType::Texture)) == "Texture",
          "Texture type name correct");
    CHECK(std::string(fm::AssetBrowser::typeName(fm::AssetType::Material)) == "Material",
          "Material type name correct");
    CHECK(std::string(fm::AssetBrowser::typeName(fm::AssetType::AudioClip)) == "Audio",
          "AudioClip type name correct");
    CHECK(std::string(fm::AssetBrowser::typeName(fm::AssetType::Unknown)) == "Unknown",
          "Unknown type name correct");
}

int main() {
    std::printf("=== Asset Browser UI Step 26h ===\n");

    test_preview_colors();
    test_preview_draw();
    test_import_pipeline();
    test_import_validation();
    test_batch_import();
    test_pipeline_reset();
    test_browser_grid_view();
    test_browser_sorting();
    test_browser_filtering();
    test_browser_drag_drop();
    test_browser_import();
    test_browser_render_grid();
    test_browser_render_list();
    test_browser_render_closed();
    test_type_name();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
