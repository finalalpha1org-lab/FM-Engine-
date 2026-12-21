// ============================================================================
// FM Engine — Tests: World Partition + Data Layers System (Step 31gg)
// ============================================================================

#include "../engine/world/WorldPartition.h"
#include <iostream>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { \
        ++g_failed; \
        std::cerr << "  [FAIL] " << __FILE__ << ":" << __LINE__ \
                  << ": " #cond << "\n"; \
    } \
} while(0)

static void resetWP() {
    fm::WorldPartition::instance().reset();
}

// ============================================================================
// Test: grid configuration
// ============================================================================

static void test_grid_config() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    CHECK(wp.cellSize() == 100.0f);
    CHECK(wp.isEnabled());

    wp.setGridOrigin(fm::Vec3(100, 0, 200));
    CHECK(wp.gridOrigin().x == 100.0f);
    CHECK(wp.gridOrigin().y == 0.0f);
    CHECK(wp.gridOrigin().z == 200.0f);

    wp.setCellSize(50.0f);
    CHECK(wp.cellSize() == 50.0f);

    // Negative size is rejected.
    wp.setCellSize(-10.0f);
    CHECK(wp.cellSize() == 50.0f);

    wp.setEnabled(false);
    CHECK(!wp.isEnabled());
    wp.setEnabled(true);
}

// ============================================================================
// Test: world-grid conversion
// ============================================================================

static void test_world_grid_conversion() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);

    // World position 250 -> grid cell 2.
    CHECK(wp.worldToGrid(250.0f) == 2);
    CHECK(wp.worldToGrid(0.0f) == 0);
    CHECK(wp.worldToGrid(-50.0f) == -1);  // floor(-0.5) = -1

    // Grid to world: cell 1,1,1 -> center (150, 150, 150).
    auto world = wp.gridToWorld(1, 1, 1);
    CHECK(world.x == 150.0f);
    CHECK(world.y == 150.0f);
    CHECK(world.z == 150.0f);
}

// ============================================================================
// Test: data layer management
// ============================================================================

static void test_data_layers() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.addDataLayer("Gameplay", "Core gameplay content");
    wp.addDataLayer("Environment", "World environment");

    CHECK(wp.dataLayerCount() == 2);
    CHECK(wp.hasDataLayer("Gameplay"));
    CHECK(wp.hasDataLayer("Environment"));
    CHECK(!wp.hasDataLayer("UI"));

    auto names = wp.dataLayerNames();
    CHECK(names.size() == 2);
    CHECK(names[0] == "Environment");
    CHECK(names[1] == "Gameplay");

    auto* gameplay = wp.getDataLayer("Gameplay");
    CHECK(gameplay != nullptr);
    CHECK(gameplay->name == "Gameplay");
    CHECK(gameplay->description == "Core gameplay content");

    // State management.
    CHECK(wp.setDataLayerState("Gameplay", fm::DataLayerState::Visible));
    CHECK(wp.getDataLayerState("Gameplay") == fm::DataLayerState::Visible);

    // Priority.
    CHECK(wp.setDataLayerPriority("Gameplay", 10.0f));
    CHECK(wp.getDataLayer("Gameplay")->priority == 10.0f);

    // Dynamic.
    CHECK(wp.setDataLayerDynamic("Gameplay", true));
    CHECK(wp.getDataLayer("Gameplay")->isDynamic);

    // Remove.
    CHECK(wp.removeDataLayer("UI") == false);
    CHECK(wp.removeDataLayer("Gameplay"));
    CHECK(!wp.hasDataLayer("Gameplay"));
}

// ============================================================================
// Test: streaming volumes
// ============================================================================

static void test_streaming_volumes() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.addDataLayer("Gameplay");

    fm::AABB vol1(fm::Vec3(0, 0, 0), fm::Vec3(200, 100, 200));
    fm::StreamingVolume sv1(vol1, "Gameplay");
    wp.addStreamingVolume(sv1);

    fm::AABB vol2(fm::Vec3(500, 0, 500), fm::Vec3(700, 100, 700));
    fm::StreamingVolume sv2(vol2, "Gameplay");
    wp.addStreamingVolume(sv2);

    CHECK(wp.streamingVolumeCount() == 2);

    auto vols = wp.streamingVolumes();
    CHECK(vols.size() == 2);
    CHECK(vols[0].dataLayer == "Gameplay");

    // Contains check.
    CHECK(vols[0].contains(fm::Vec3(50, 50, 50)));
    CHECK(!vols[0].contains(fm::Vec3(300, 50, 50)));

    // Remove.
    CHECK(wp.removeStreamingVolume(0));
    CHECK(wp.streamingVolumeCount() == 1);
    CHECK(!wp.removeStreamingVolume(99));
}

// ============================================================================
// Test: cell creation and content
// ============================================================================

static void test_cells() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.addDataLayer("Gameplay");

    // Create cell.
    auto* cell = wp.getOrCreateCell(0, 0, 0);
    CHECK(cell != nullptr);
    CHECK(cell->cx == 0 && cell->cy == 0 && cell->cz == 0);
    CHECK(cell->id() == "0:0:0");

    // Same cell returns same pointer.
    auto* cell2 = wp.getOrCreateCell(0, 0, 0);
    CHECK(cell == cell2);

    // Set content.
    wp.setCellContent(0, 0, 0, "Gameplay");
    cell = wp.getCell(0, 0, 0);
    CHECK(cell->hasContent);
    CHECK(cell->getLayerState("Gameplay") == fm::DataLayerState::NotLoaded);

    // Another cell.
    wp.setCellContent(1, 1, 1, "Gameplay");
    CHECK(wp.cellCount() == 2);
    CHECK(wp.hasCell(1, 1, 1));
    CHECK(!wp.hasCell(2, 2, 2));

    // Remove content.
    CHECK(wp.removeCellContent(0, 0, 0, "Gameplay"));
    cell = wp.getCell(0, 0, 0);
    CHECK(cell != nullptr);
    CHECK(!cell->hasContent);

    // Clear cell.
    wp.clearCell(1, 1, 1);
    CHECK(wp.hasCell(1, 1, 1));
}

// ============================================================================
// Test: cell bounds
// ============================================================================

static void test_cell_bounds() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);

    auto* cell = wp.getOrCreateCell(2, 2, 2);
    CHECK(cell != nullptr);
    // Cell center should be (250, 250, 250).
    CHECK(cell->worldPosition.x == 250.0f);
    CHECK(cell->worldPosition.y == 250.0f);
    CHECK(cell->worldPosition.z == 250.0f);
    // AABB should span (200,200,200) to (300,300,300).
    CHECK(cell->bounds.min.x == 150.0f);
    CHECK(cell->bounds.max.x == 250.0f);
}

// ============================================================================
// Test: relevance calculation
// ============================================================================

static void test_relevance() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);
    wp.addDataLayer("Gameplay");

    // Create cells.
    wp.setCellContent(0, 0, 0, "Gameplay");
    wp.setCellContent(1, 0, 0, "Gameplay");
    wp.setCellContent(5, 0, 0, "Gameplay");

    // Add a streaming volume covering cells 0-2.
    fm::AABB vol(fm::Vec3(-100, -50, -100), fm::Vec3(350, 50, 100));
    fm::StreamingVolume sv(vol, "Gameplay");
    wp.addStreamingVolume(sv);

    // Camera at origin.
    auto relevant = wp.calculateRelevance(fm::Vec3(0, 0, 0), 1000.0f);

    // Cell (0,0,0) and (1,0,0) are in the volume and relevant.
    // Cell (5,0,0) is outside the volume -> not relevant.
    CHECK(relevant == 2);

    CHECK(wp.isCellRelevant(0, 0, 0));
    CHECK(wp.isCellRelevant(1, 0, 0));
    CHECK(!wp.isCellRelevant(5, 0, 0));

    CHECK(wp.isCellInStreamingVolume(0, 0, 0));
    CHECK(wp.isCellInStreamingVolume(1, 0, 0));
    CHECK(!wp.isCellInStreamingVolume(5, 0, 0));

    CHECK(wp.cellRelevance(0, 0, 0) == 1.0f);
    CHECK(wp.cellRelevance(5, 0, 0) == 0.0f);
}

// ============================================================================
// Test: relevance with always-loaded layer
// ============================================================================

static void test_always_loaded() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);

    fm::DataLayer layer("Gameplay");
    layer.isAlwaysLoaded = true;
    wp.addDataLayer(layer);

    wp.setCellContent(0, 0, 0, "Gameplay");
    wp.setCellContent(5, 0, 0, "Gameplay");

    // No streaming volume, but always-loaded layer should make cells relevant.
    auto relevant = wp.calculateRelevance(fm::Vec3(0, 0, 0), 500.0f);
    CHECK(relevant == 2);

    CHECK(wp.isCellRelevant(0, 0, 0));
    CHECK(wp.isCellRelevant(5, 0, 0));
}

// ============================================================================
// Test: streaming state transitions
// ============================================================================

static void test_streaming_transitions() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);
    wp.addDataLayer("Gameplay");
    wp.setDataLayerState("Gameplay", fm::DataLayerState::Visible);

    wp.setCellContent(0, 0, 0, "Gameplay");

    // Add volume covering cell.
    fm::AABB vol(fm::Vec3(-100, -50, -100), fm::Vec3(150, 50, 100));
    fm::StreamingVolume sv(vol, "Gameplay");
    wp.addStreamingVolume(sv);

    // Calculate relevance.
    wp.calculateRelevance(fm::Vec3(0, 0, 0), 1000.0f);
    CHECK(wp.isCellRelevant(0, 0, 0));

    // Cell should be in NotLoaded state initially.
    auto* cell = wp.getCell(0, 0, 0);
    CHECK(cell->getLayerState("Gameplay") == fm::DataLayerState::NotLoaded);

    // First update: should transition to Loading and issue a request.
    wp.update(0.1f);
    cell = wp.getCell(0, 0, 0);
    CHECK(cell->getLayerState("Gameplay") == fm::DataLayerState::Loading);
    CHECK(!wp.pendingRequests().empty());

    // After enough updates, should transition to Loaded then Visible.
    wp.update(1.0f);
    cell = wp.getCell(0, 0, 0);
    CHECK(cell->getLayerState("Gameplay") == fm::DataLayerState::Visible);

    // Clear requests.
    wp.clearRequests();
    CHECK(wp.pendingRequests().empty());

    // Remove the volume and recalculate — cell should become not relevant.
    wp.removeStreamingVolume(0);
    wp.calculateRelevance(fm::Vec3(0, 0, 0), 1000.0f);
    CHECK(!wp.isCellRelevant(0, 0, 0));

    // Update should transition Visible -> Unloading -> NotLoaded.
    wp.update(0.1f);
    cell = wp.getCell(0, 0, 0);
    CHECK(cell->getLayerState("Gameplay") == fm::DataLayerState::Unloading);

    wp.update(1.0f);
    cell = wp.getCell(0, 0, 0);
    CHECK(cell->getLayerState("Gameplay") == fm::DataLayerState::NotLoaded);
}

// ============================================================================
// Test: cell state queries
// ============================================================================

static void test_cell_state_queries() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);
    wp.addDataLayer("Gameplay");
    wp.setDataLayerState("Gameplay", fm::DataLayerState::Visible);

    wp.setCellContent(0, 0, 0, "Gameplay");
    wp.setCellContent(1, 0, 0, "Gameplay");

    fm::AABB vol(fm::Vec3(-100, -50, -100), fm::Vec3(250, 50, 100));
    fm::StreamingVolume sv(vol, "Gameplay");
    wp.addStreamingVolume(sv);

    wp.calculateRelevance(fm::Vec3(0, 0, 0), 1000.0f);

    // Run enough updates to load cells.
    for (int i = 0; i < 5; ++i) {
        wp.update(1.0f);
    }

    // Both cells should be visible.
    auto visible = wp.getVisibleCells();
    CHECK(visible.size() == 2);

    auto loaded = wp.getRelevantLoadedCells();
    CHECK(loaded.size() == 2);

    auto byLayer = wp.getCellsByLayer("Gameplay");
    CHECK(byLayer.size() == 2);

    auto loadedByLayer = wp.getLoadedCellsByLayer("Gameplay");
    CHECK(loadedByLayer.size() == 2);

    CHECK(wp.loadedCellCount() == 2);
    CHECK(wp.visibleCellCount() == 2);
    CHECK(wp.relevantCellCount() == 2);
}

// ============================================================================
// Test: multiple data layers in one cell
// ============================================================================

static void test_multiple_layers_per_cell() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);
    wp.addDataLayer("Gameplay");
    wp.addDataLayer("Environment");
    wp.setDataLayerState("Gameplay", fm::DataLayerState::Visible);
    wp.setDataLayerState("Environment", fm::DataLayerState::Visible);

    wp.setCellContent(0, 0, 0, "Gameplay");
    wp.setCellContent(0, 0, 0, "Environment");

    auto* cell = wp.getCell(0, 0, 0);
    CHECK(cell->hasContent);
    CHECK(cell->getLayerState("Gameplay") == fm::DataLayerState::NotLoaded);
    CHECK(cell->getLayerState("Environment") == fm::DataLayerState::NotLoaded);

    // Active layers list.
    auto active = cell->activeLayers();
    CHECK(active.empty());  // Not loaded yet

    // Run updates.
    fm::AABB vol(fm::Vec3(-100, -50, -100), fm::Vec3(150, 50, 100));
    fm::StreamingVolume sv(vol, "Gameplay");
    wp.addStreamingVolume(sv);
    fm::StreamingVolume sv2(vol, "Environment");
    wp.addStreamingVolume(sv2);

    wp.calculateRelevance(fm::Vec3(0, 0, 0), 1000.0f);
    for (int i = 0; i < 5; ++i) {
        wp.update(1.0f);
    }

    cell = wp.getCell(0, 0, 0);
    CHECK(cell->isLoaded("Gameplay"));
    CHECK(cell->isLoaded("Environment"));

    active = cell->activeLayers();
    CHECK(active.size() == 2);
}

// ============================================================================
// Test: stats
// ============================================================================

static void test_stats() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);
    wp.addDataLayer("Gameplay", "Test layer");
    wp.setCellContent(0, 0, 0, "Gameplay");

    std::string s = wp.stats();
    CHECK(s.find("World Partition Stats") != std::string::npos);
    CHECK(s.find("Gameplay") != std::string::npos);
    CHECK(s.find("Cells:") != std::string::npos);
}

// ============================================================================
// Test: reset
// ============================================================================

static void test_reset() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.addDataLayer("Gameplay");
    wp.setCellContent(0, 0, 0, "Gameplay");
    wp.addStreamingVolume(fm::StreamingVolume(
        fm::AABB(fm::Vec3(), fm::Vec3(100, 100, 100)), "Gameplay"));

    CHECK(wp.cellCount() > 0);
    CHECK(wp.dataLayerCount() > 0);
    CHECK(wp.streamingVolumeCount() > 0);

    wp.reset();

    CHECK(wp.cellCount() == 0);
    CHECK(wp.dataLayerCount() == 0);
    CHECK(wp.streamingVolumeCount() == 0);
    CHECK(wp.cellSize() == 100.0f);
    CHECK(wp.isEnabled());
}

// ============================================================================
// Test: disabled partition
// ============================================================================

static void test_disabled() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setEnabled(false);

    // getOrCreateCell should return nullptr when disabled.
    auto* cell = wp.getOrCreateCell(0, 0, 0);
    CHECK(cell == nullptr);

    // Update should clear requests.
    wp.update(0.5f);
    CHECK(wp.pendingRequests().empty());

    wp.setEnabled(true);
}

// ============================================================================
// Test: remove data layer clears from cells
// ============================================================================

static void test_remove_layer_clears_cells() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.addDataLayer("Gameplay");
    wp.addDataLayer("Environment");
    wp.setCellContent(0, 0, 0, "Gameplay");
    wp.setCellContent(0, 0, 0, "Environment");

    auto* cell = wp.getCell(0, 0, 0);
    CHECK(cell->layerStates.size() == 2);

    wp.removeDataLayer("Gameplay");

    cell = wp.getCell(0, 0, 0);
    CHECK(cell->layerStates.size() == 1);
    CHECK(cell->layerStates.count("Gameplay") == 0);
    CHECK(cell->layerStates.count("Environment") > 0);
}

// ============================================================================
// Test: full pipeline
// ============================================================================

static void test_full_pipeline() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    // Setup grid.
    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);

    // Setup data layers.
    fm::DataLayer gameplay("Gameplay", "Core gameplay");
    gameplay.priority = 10.0f;
    gameplay.state = fm::DataLayerState::Visible;
    wp.addDataLayer(gameplay);

    fm::DataLayer env("Environment", "World environment");
    env.priority = 5.0f;
    env.state = fm::DataLayerState::Visible;
    wp.addDataLayer(env);

    // Create a 3x3 grid of cells.
    for (int x = 0; x < 3; ++x) {
        for (int z = 0; z < 3; ++z) {
            wp.setCellContent(x, 0, z, "Gameplay");
            wp.setCellContent(x, 0, z, "Environment");
        }
    }

    // Streaming volume covering the whole area.
    fm::AABB vol(fm::Vec3(-100, -50, -100), fm::Vec3(400, 50, 400));
    wp.addStreamingVolume(fm::StreamingVolume(vol, "Gameplay"));
    wp.addStreamingVolume(fm::StreamingVolume(vol, "Environment"));

    // Calculate relevance.
    auto relevant = wp.calculateRelevance(fm::Vec3(150, 0, 150), 1000.0f);
    CHECK(relevant == 9);  // 3x3 = 9 cells

    // Run updates to stream everything in.
    for (int i = 0; i < 10; ++i) {
        wp.update(1.0f);
    }

    CHECK(wp.loadedCellCount() == 9);
    CHECK(wp.visibleCellCount() == 9);

    auto visible = wp.getVisibleCells();
    CHECK(visible.size() == 9);

    // Move camera away — some cells should become not relevant.
    wp.calculateRelevance(fm::Vec3(1000, 0, 1000), 200.0f);
    CHECK(wp.relevantCellCount() < 9);

    // Run updates to unload irrelevant cells.
    for (int i = 0; i < 10; ++i) {
        wp.update(1.0f);
    }

    // Some cells should have been unloaded.
    CHECK(wp.visibleCellCount() < 9);

    // Stats.
    std::string s = wp.stats();
    CHECK(s.find("World Partition Stats") != std::string::npos);
}

// ============================================================================
// Test: thread safety
// ============================================================================

#include <thread>

static void test_thread_safety() {
    resetWP();
    auto& wp = fm::WorldPartition::instance();

    wp.setGridOrigin(fm::Vec3(0, 0, 0));
    wp.setCellSize(100.0f);
    wp.addDataLayer("Gameplay");

    std::vector<std::thread> threads;
    constexpr int kNumThreads = 8;

    for (int t = 0; t < kNumThreads; ++t) {
        threads.emplace_back([&wp, t]() {
            for (int i = 0; i < 50; ++i) {
                wp.setCellContent(t, 0, i, "Gameplay");
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // 8 threads * 50 cells = 400 cells.
    CHECK(wp.cellCount() == 400);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    test_grid_config();
    test_world_grid_conversion();
    test_data_layers();
    test_streaming_volumes();
    test_cells();
    test_cell_bounds();
    test_relevance();
    test_always_loaded();
    test_streaming_transitions();
    test_cell_state_queries();
    test_multiple_layers_per_cell();
    test_stats();
    test_reset();
    test_disabled();
    test_remove_layer_clears_cells();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
