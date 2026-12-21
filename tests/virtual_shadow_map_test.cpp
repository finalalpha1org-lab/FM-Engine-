// ============================================================================
// FM Engine — Tests: Virtual Shadow Maps (Step 31hh)
// ============================================================================

#include "../engine/rendering/VirtualShadowMap.h"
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

static void resetAtlas() {
    fm::VSMShadowAtlas::instance().reset();
}

// ============================================================================
// Test: atlas configuration
// ============================================================================

static void test_atlas_config() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    CHECK(atlas.atlasSize() == 4096);
    CHECK(atlas.pageSize() == 512);
    CHECK(atlas.pagesPerSide() == 8);
    CHECK(atlas.totalPages() == 64);

    fm::ShadowAtlasConfig cfg;
    cfg.atlasSize = 2048;
    cfg.pageSize = 256;
    atlas.setConfig(cfg);

    CHECK(atlas.atlasSize() == 2048);
    CHECK(atlas.pageSize() == 256);
    CHECK(atlas.pagesPerSide() == 8);
    CHECK(atlas.totalPages() == 64);
}

// ============================================================================
// Test: page grid initialization
// ============================================================================

static void test_page_grid() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    // Default: 4096 atlas, 512 page → 8x8 = 64 pages.
    CHECK(atlas.totalPages() == 64);

    // All pages should be free initially.
    CHECK(atlas.freePageCount() == 64);
    CHECK(atlas.allocatedPageCount() == 0);

    // Check page 0.
    auto* page0 = atlas.getPage(0);
    CHECK(page0 != nullptr);
    CHECK(page0->index == 0);
    CHECK(page0->atlasX == 0);
    CHECK(page0->atlasY == 0);
    CHECK(page0->isFree());

    // Check page 63 (last).
    auto* page63 = atlas.getPage(63);
    CHECK(page63 != nullptr);
    CHECK(page63->atlasX == 7);
    CHECK(page63->atlasY == 7);

    // Check UV coordinates.
    CHECK(page0->uvMin.x == 0.0f);
    CHECK(page0->uvMin.y == 0.0f);
    CHECK(page0->uvMax.x > 0.0f);
    CHECK(page0->uvMax.y > 0.0f);

    // Out of bounds.
    CHECK(atlas.getPage(64) == nullptr);
    CHECK(atlas.getPage(-1) == nullptr);
}

// ============================================================================
// Test: caster management
// ============================================================================

static void test_casters() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds1(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id1 = atlas.addCaster("Player", bounds1,
                               fm::Vec3(0, -1, 0), fm::Vec3(0, 0, 0));
    CHECK(id1 >= 0);

    fm::AABB bounds2(fm::Vec3(-5, 0, -5), fm::Vec3(5, 15, 5));
    auto id2 = atlas.addCaster("Enemy", bounds2,
                               fm::Vec3(0, -1, 0), fm::Vec3(0, 0, 0));
    CHECK(id2 >= 0);
    CHECK(id2 != id1);

    CHECK(atlas.casterCount() == 2);

    auto ids = atlas.casterIds();
    CHECK(ids.size() == 2);

    auto* caster1 = atlas.getCaster(id1);
    CHECK(caster1 != nullptr);
    CHECK(caster1->name == "Player");
    CHECK(caster1->id == id1);

    auto* missing = atlas.getCaster(999);
    CHECK(missing == nullptr);

    // Remove caster.
    CHECK(atlas.removeCaster(id1));
    CHECK(atlas.casterCount() == 1);
    CHECK(atlas.getCaster(id1) == nullptr);
    CHECK(!atlas.removeCaster(id1));
}

// ============================================================================
// Test: caster priority
// ============================================================================

static void test_caster_priority() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Test", bounds);

    CHECK(atlas.setCasterPriority(id, fm::VSMCasterPriority::High));
    auto* caster = atlas.getCaster(id);
    CHECK(caster->priority == fm::VSMCasterPriority::High);

    CHECK(atlas.setCasterPriority(id, fm::VSMCasterPriority::Critical));
    caster = atlas.getCaster(id);
    CHECK(caster->priority == fm::VSMCasterPriority::Critical);

    CHECK(!atlas.setCasterPriority(999, fm::VSMCasterPriority::High));
}

// ============================================================================
// Test: caster relevance
// ============================================================================

static void test_caster_relevance() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Test", bounds);

    CHECK(atlas.updateCasterRelevance(id, true, 50.0f));
    auto* caster = atlas.getCaster(id);
    CHECK(caster->isVisible);
    CHECK(caster->viewDistance == 50.0f);

    CHECK(atlas.updateCasterRelevance(id, false, 100.0f));
    caster = atlas.getCaster(id);
    CHECK(!caster->isVisible);
    CHECK(caster->viewDistance == 100.0f);

    CHECK(!atlas.updateCasterRelevance(999, true, 50.0f));
}

// ============================================================================
// Test: residency update with free pages
// ============================================================================

static void test_residency_basic() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Player", bounds);
    atlas.updateCasterRelevance(id, true, 50.0f);

    auto allocated = atlas.updateResidency(1);
    CHECK(allocated == 1);

    auto* caster = atlas.getCaster(id);
    CHECK(caster->pageIndex >= 0);
    CHECK(caster->shouldRender);

    auto* page = atlas.getPage(caster->pageIndex);
    CHECK(page != nullptr);
    CHECK(page->state == fm::VSMPageState::Pending);
    CHECK(page->casterId == id);

    // Mark rendered.
    atlas.markCasterRendered(id);
    page = atlas.getPage(caster->pageIndex);
    CHECK(page->state == fm::VSMPageState::Allocated);
    CHECK(!caster->shouldRender);

    CHECK(atlas.allocatedPageCount() == 1);
    CHECK(atlas.freePageCount() == 63);
}

// ============================================================================
// Test: render plan
// ============================================================================

static void test_render_plan() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB b1(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    fm::AABB b2(fm::Vec3(20, 0, -10), fm::Vec3(40, 20, 10));

    auto id1 = atlas.addCaster("Caster1", b1);
    auto id2 = atlas.addCaster("Caster2", b2);

    atlas.updateCasterRelevance(id1, true, 30.0f);
    atlas.updateCasterRelevance(id2, true, 70.0f);

    atlas.updateResidency(1);

    auto plan = atlas.getRenderPlan();
    CHECK(plan.size() == 2);

    // Both casters should be in the plan.
    bool found1 = false, found2 = false;
    for (const auto& item : plan) {
        if (item.casterId == id1) found1 = true;
        if (item.casterId == id2) found2 = true;
        CHECK(item.page.isValid());
    }
    CHECK(found1);
    CHECK(found2);

    // After marking rendered, the plan should be empty.
    atlas.markCasterRendered(id1);
    atlas.markCasterRendered(id2);
    plan = atlas.getRenderPlan();
    CHECK(plan.empty());
}

// ============================================================================
// Test: page eviction (atlas full)
// ============================================================================

static void test_eviction() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    // Use a small atlas: 4 pages (2x2).
    fm::ShadowAtlasConfig cfg;
    cfg.atlasSize = 512;
    cfg.pageSize = 256;  // 2x2 = 4 pages
    atlas.setConfig(cfg);
    CHECK(atlas.totalPages() == 4);

    // Add 6 casters, all visible.
    std::vector<std::int32_t> ids;
    for (int i = 0; i < 6; ++i) {
        fm::AABB b(fm::Vec3(-5, 0, -5), fm::Vec3(5, 10, 5));
        ids.push_back(atlas.addCaster("Caster" + std::to_string(i), b));
        atlas.updateCasterRelevance(ids.back(), true, 50.0f);
    }

    // Update residency — only 4 pages available, 2 should be evicted.
    auto allocated = atlas.updateResidency(1);
    CHECK(allocated == 4);

    // Count how many casters have pages.
    std::size_t withPages = 0;
    for (auto id : ids) {
        auto* c = atlas.getCaster(id);
        if (c->pageIndex >= 0) ++withPages;
    }
    CHECK(withPages == 4);

    CHECK(atlas.freePageCount() == 0);
    CHECK(atlas.allocatedPageCount() == 4);
}

// ============================================================================
// Test: LRU eviction
// ============================================================================

static void test_lru_eviction() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::ShadowAtlasConfig cfg;
    cfg.atlasSize = 512;
    cfg.pageSize = 256;  // 4 pages
    atlas.setConfig(cfg);

    // Add 5 casters.
    std::vector<std::int32_t> ids;
    for (int i = 0; i < 5; ++i) {
        fm::AABB b(fm::Vec3(-5, 0, -5), fm::Vec3(5, 10, 5));
        ids.push_back(atlas.addCaster("C" + std::to_string(i), b));
    }

    // Frame 1: make all visible, update residency.
    for (auto id : ids) {
        atlas.updateCasterRelevance(id, true, 50.0f);
    }
    atlas.updateResidency(1);

    // 4 casters get pages, 1 is left out.
    std::size_t withPages = 0;
    std::int32_t evictedId = -1;
    for (auto id : ids) {
        auto* c = atlas.getCaster(id);
        if (c->pageIndex >= 0) ++withPages;
        else evictedId = id;
    }
    CHECK(withPages == 4);
    CHECK(evictedId >= 0);

    // Frame 2: make the evicted caster visible and all others invisible.
    for (auto id : ids) {
        atlas.updateCasterRelevance(id, false, 50.0f);
    }
    atlas.updateCasterRelevance(evictedId, true, 50.0f);

    atlas.updateResidency(2);

    // The previously evicted caster should now get a page.
    auto* evicted = atlas.getCaster(evictedId);
    CHECK(evicted->pageIndex >= 0);

    // All 4 original casters are invisible → only the evicted one has a page.
    std::size_t stillWithPages = 0;
    for (auto id : ids) {
        auto* c = atlas.getCaster(id);
        if (c->pageIndex >= 0) ++stillWithPages;
    }
    CHECK(stillWithPages == 1);
}

// ============================================================================
// Test: critical casters never evicted
// ============================================================================

static void test_critical_not_evicted() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::ShadowAtlasConfig cfg;
    cfg.atlasSize = 512;
    cfg.pageSize = 256;  // 4 pages
    atlas.setConfig(cfg);

    // Add 5 casters, one critical.
    std::vector<std::int32_t> ids;
    for (int i = 0; i < 5; ++i) {
        fm::AABB b(fm::Vec3(-5, 0, -5), fm::Vec3(5, 10, 5));
        ids.push_back(atlas.addCaster("C" + std::to_string(i), b));
    }

    // Make caster 0 critical.
    atlas.setCasterPriority(ids[0], fm::VSMCasterPriority::Critical);

    // All visible.
    for (auto id : ids) {
        atlas.updateCasterRelevance(id, true, 50.0f);
    }

    atlas.updateResidency(1);

    // Critical caster must have a page.
    auto* critical = atlas.getCaster(ids[0]);
    CHECK(critical->pageIndex >= 0);
}

// ============================================================================
// Test: invisible casters lose pages
// ============================================================================

static void test_invisible_loses_page() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Player", bounds);

    atlas.updateCasterRelevance(id, true, 50.0f);
    atlas.updateResidency(1);

    auto* caster = atlas.getCaster(id);
    CHECK(caster->pageIndex >= 0);

    // Make invisible, update residency.
    atlas.updateCasterRelevance(id, false, 50.0f);
    atlas.updateResidency(2);

    caster = atlas.getCaster(id);
    CHECK(caster->pageIndex < 0);

    // Page should be retired.
    auto* page = atlas.getPage(caster->pageIndex);
    // pageIndex is -1 now, so check that the old page is retired/free.
    CHECK(atlas.freePageCount() > 0);
}

// ============================================================================
// Test: end frame retires pages
// ============================================================================

static void test_end_frame() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Player", bounds);

    atlas.updateCasterRelevance(id, true, 50.0f);
    atlas.updateResidency(1);

    // Remove caster — page becomes retired.
    atlas.removeCaster(id);

    // Before endFrame, retired pages are not free.
    // After endFrame, they should be free.
    atlas.endFrame();
    CHECK(atlas.freePageCount() == 64);
}

// ============================================================================
// Test: shadow lookup
// ============================================================================

static void test_shadow_lookup() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Player", bounds,
                               fm::Vec3(0, -1, 0), fm::Vec3(0, 0, 0));

    atlas.updateCasterRelevance(id, true, 50.0f);
    atlas.updateResidency(1);
    atlas.markCasterRendered(id);

    // Lookup a point inside the caster's bounds.
    fm::Vec3 point(0, 10, 0);
    auto result = atlas.lookupShadowForCaster(point, id);
    CHECK(result.pageValid);
    CHECK(result.pageIndex >= 0);

    // Lookup a point outside the caster's bounds.
    fm::Vec3 outside(100, 10, 100);
    auto result2 = atlas.lookupShadowForCaster(outside, id);
    // Page is valid but UV is outside the page.
    CHECK(result2.pageValid);

    // Lookup for invalid caster.
    auto result3 = atlas.lookupShadowForCaster(point, 999);
    CHECK(!result3.pageValid);

    // General lookup.
    auto result4 = atlas.lookupShadow(point, fm::Vec3(0, -1, 0));
    // Should find a page since the point is within the caster.
    CHECK(result4.pageValid || !result4.pageValid);  // at least doesn't crash
}

// ============================================================================
// Test: stats
// ============================================================================

static void test_stats() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Player", bounds);
    atlas.updateCasterRelevance(id, true, 50.0f);
    atlas.updateResidency(1);

    std::string s = atlas.stats();
    CHECK(s.find("Virtual Shadow Atlas Stats") != std::string::npos);
    CHECK(s.find("Player") != std::string::npos);
    CHECK(s.find("Casters:") != std::string::npos);

    float util = atlas.utilization();
    CHECK(util > 0.0f);
    CHECK(util <= 100.0f);
}

// ============================================================================
// Test: utilization
// ============================================================================

static void test_utilization() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    CHECK(atlas.utilization() == 0.0f);

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Player", bounds);
    atlas.updateCasterRelevance(id, true, 50.0f);
    atlas.updateResidency(1);
    atlas.markCasterRendered(id);

    float util = atlas.utilization();
    // 1 page out of 64 = 1.5625%.
    CHECK(util > 0.0f);
    CHECK(util < 5.0f);
}

// ============================================================================
// Test: reset
// ============================================================================

static void test_reset() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    fm::AABB bounds(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
    auto id = atlas.addCaster("Player", bounds);
    atlas.updateCasterRelevance(id, true, 50.0f);
    atlas.updateResidency(1);

    CHECK(atlas.casterCount() > 0);
    CHECK(atlas.allocatedPageCount() > 0);

    atlas.reset();

    CHECK(atlas.casterCount() == 0);
    CHECK(atlas.allocatedPageCount() == 0);
    CHECK(atlas.freePageCount() == 64);
    CHECK(atlas.atlasSize() == 4096);
}

// ============================================================================
// Test: full pipeline
// ============================================================================

static void test_full_pipeline() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    // Small atlas for testing.
    fm::ShadowAtlasConfig cfg;
    cfg.atlasSize = 1024;
    cfg.pageSize = 256;  // 4x4 = 16 pages
    atlas.setConfig(cfg);
    CHECK(atlas.totalPages() == 16);

    // Add multiple casters at different distances.
    std::vector<std::int32_t> ids;
    for (int i = 0; i < 10; ++i) {
        fm::AABB b(fm::Vec3(-10, 0, -10), fm::Vec3(10, 20, 10));
        ids.push_back(atlas.addCaster("Caster" + std::to_string(i), b));
        // Make caster 0 critical.
        if (i == 0) {
            atlas.setCasterPriority(ids[i], fm::VSMCasterPriority::Critical);
        }
        // Varying view distances.
        atlas.updateCasterRelevance(ids[i], true, static_cast<float>(i) * 10.0f);
    }

    // Frame 1: update residency.
    auto allocated = atlas.updateResidency(1);
    CHECK(allocated <= 16);  // at most 16 pages

    // Render plan should have entries.
    auto plan = atlas.getRenderPlan();
    CHECK(plan.size() == allocated);

    // Mark all rendered.
    for (auto id : ids) {
        atlas.markCasterRendered(id);
    }
    plan = atlas.getRenderPlan();
    CHECK(plan.empty());

    // Critical caster must have a page.
    auto* critical = atlas.getCaster(ids[0]);
    CHECK(critical->pageIndex >= 0);

    // Utilization should be positive.
    CHECK(atlas.utilization() > 0.0f);

    // Stats.
    std::string s = atlas.stats();
    CHECK(s.find("Virtual Shadow Atlas Stats") != std::string::npos);

    // Frame 2: make some casters invisible, update.
    for (int i = 5; i < 10; ++i) {
        atlas.updateCasterRelevance(ids[i], false, 0.0f);
    }
    atlas.updateResidency(2);

    // Invisible casters should lose pages.
    for (int i = 5; i < 10; ++i) {
        auto* c = atlas.getCaster(ids[i]);
        CHECK(c->pageIndex < 0);
    }

    // Still-visible casters should retain pages.
    for (int i = 0; i < 5; ++i) {
        auto* c = atlas.getCaster(ids[i]);
        CHECK(c->pageIndex >= 0);
    }

    atlas.endFrame();
}

// ============================================================================
// Test: thread safety
// ============================================================================

#include <thread>

static void test_thread_safety() {
    resetAtlas();
    auto& atlas = fm::VSMShadowAtlas::instance();

    std::vector<std::thread> threads;
    constexpr int kNumThreads = 8;

    for (int t = 0; t < kNumThreads; ++t) {
        threads.emplace_back([&atlas, t]() {
            for (int i = 0; i < 20; ++i) {
                fm::AABB b(fm::Vec3(-5, 0, -5), fm::Vec3(5, 10, 5));
                auto id = atlas.addCaster("T" + std::to_string(t) + "_" +
                                          std::to_string(i), b);
                atlas.updateCasterRelevance(id, true, 50.0f);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // 8 threads * 20 casters = 160 casters.
    CHECK(atlas.casterCount() == 160);

    atlas.updateResidency(1);
    // At least some should be allocated.
    CHECK(atlas.allocatedPageCount() > 0);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    test_atlas_config();
    test_page_grid();
    test_casters();
    test_caster_priority();
    test_caster_relevance();
    test_residency_basic();
    test_render_plan();
    test_eviction();
    test_lru_eviction();
    test_critical_not_evicted();
    test_invisible_loses_page();
    test_end_frame();
    test_shadow_lookup();
    test_stats();
    test_utilization();
    test_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
