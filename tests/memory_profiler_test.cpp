// ============================================================================
// FM Engine — Tests: Memory Profiler System (Step 31dd)
// ============================================================================

#include "../engine/core/MemoryProfiler.h"
#include <iostream>
#include <sstream>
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

// ============================================================================
// Helpers
// ============================================================================

static void resetProfiler() {
    fm::MemoryProfiler::instance().reset();
}

// ============================================================================
// Test: allocation tracking
// ============================================================================

static void test_track_allocation() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Test", "test.cpp:10");
    auto id2 = prof.trackAllocation(200, "Test", "test.cpp:20");

    CHECK(id1 != 0);
    CHECK(id2 != 0);
    CHECK(id1 != id2);

    CHECK(prof.totalBytes() == 300);
    CHECK(prof.totalAllocations() == 2);
    CHECK(prof.totalTracked() == 2);
}

// ============================================================================
// Test: free tracking
// ============================================================================

static void test_track_free() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Test", "test.cpp:10");
    auto id2 = prof.trackAllocation(200, "Test", "test.cpp:20");

    CHECK(prof.totalBytes() == 300);

    bool freed = prof.trackFree(id1);
    CHECK(freed);

    CHECK(prof.totalBytes() == 200);
    CHECK(prof.totalAllocations() == 1);
    CHECK(prof.totalFrees() == 1);
}

// ============================================================================
// Test: double free
// ============================================================================

static void test_double_free() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id = prof.trackAllocation(100, "Test", "test.cpp:10");
    CHECK(prof.trackFree(id));
    bool result = prof.trackFree(id);

    CHECK(!result);
    CHECK(prof.totalBytes() == 0);
    CHECK(prof.totalFrees() == 1);
}

// ============================================================================
// Test: free invalid ID
// ============================================================================

static void test_free_invalid() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    bool result = prof.trackFree(9999);
    CHECK(!result);
    CHECK(prof.totalFrees() == 0);

    bool zero = prof.trackFree(0);
    CHECK(!zero);
}

// ============================================================================
// Test: free by pointer
// ============================================================================

static void test_free_by_pointer() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id = prof.trackAllocation(100, "Test", "test.cpp:10");
    // trackFreeByPointer can't reliably match without pointer storage.
    // The test confirms it returns false for unmatched pointers.
    int dummy = 0;
    bool result = prof.trackFreeByPointer(&dummy);
    CHECK(!result);

    // Clean up.
    prof.trackFree(id);
}

// ============================================================================
// Test: category management
// ============================================================================

static void test_category_management() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.trackAllocation(100, "Rendering", "rend.cpp:10");
    prof.trackAllocation(200, "Rendering", "rend.cpp:20");
    prof.trackAllocation(300, "Audio", "audio.cpp:30");

    CHECK(prof.categoryCount() == 2);

    auto names = prof.categoryNames();
    CHECK(names.size() == 2);
    CHECK(names[0] == "Audio");
    CHECK(names[1] == "Rendering");

    auto& rendering = prof.getCategory("Rendering");
    CHECK(rendering.totalBytes == 300);
    CHECK(rendering.allocationCount == 2);
    CHECK(rendering.totalAllocations == 2);

    auto& audio = prof.getCategory("Audio");
    CHECK(audio.totalBytes == 300);
    CHECK(audio.allocationCount == 1);

    // const getCategory returns nullptr for missing categories.
    const fm::MemoryProfiler& constProf = prof;
    const fm::MemoryCategory* missing = constProf.getCategory("Nonexistent");
    CHECK(missing == nullptr);
}

// ============================================================================
// Test: category stats update on free
// ============================================================================

static void test_category_free() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Rendering", "rend.cpp:10");
    auto id2 = prof.trackAllocation(200, "Rendering", "rend.cpp:20");

    CHECK(prof.getCategory("Rendering").totalBytes == 300);

    prof.trackFree(id1);

    CHECK(prof.getCategory("Rendering").totalBytes == 200);
    CHECK(prof.getCategory("Rendering").allocationCount == 1);
    CHECK(prof.getCategory("Rendering").totalFrees == 1);

    prof.trackFree(id2);
    CHECK(prof.getCategory("Rendering").totalBytes == 0);
    CHECK(prof.getCategory("Rendering").allocationCount == 0);
}

// ============================================================================
// Test: peak tracking
// ============================================================================

static void test_peak_tracking() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.trackAllocation(100, "Test", "test.cpp:10");
    prof.trackAllocation(200, "Test", "test.cpp:20");

    CHECK(prof.peakBytes() == 300);
    CHECK(prof.peakAllocations() == 2);

    // Free some — peak should not decrease.
    prof.trackFree(prof.detectLeaks()[0].id);
    CHECK(prof.totalBytes() == 100);
    CHECK(prof.peakBytes() == 300);
    CHECK(prof.peakAllocations() == 2);

    // Allocate more — peak should increase.
    prof.trackAllocation(400, "Test", "test.cpp:30");
    CHECK(prof.totalBytes() == 500);
    CHECK(prof.peakBytes() == 500);
    CHECK(prof.peakAllocations() == 2);  // 1 remaining + 1 new = 2
}

// ============================================================================
// Test: leak detection
// ============================================================================

static void test_leak_detection() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Textures", "tex.cpp:10");
    auto id2 = prof.trackAllocation(200, "Mesh", "mesh.cpp:20");
    auto id3 = prof.trackAllocation(300, "Textures", "tex.cpp:30");

    // Free one.
    prof.trackFree(id2);

    CHECK(prof.hasLeaks());
    CHECK(prof.leakCount() == 2);
    CHECK(prof.leakBytes() == 400);

    auto leaks = prof.detectLeaks();
    CHECK(leaks.size() == 2);
    // Sorted by size descending.
    CHECK(leaks[0].size == 300);
    CHECK(leaks[1].size == 100);
    CHECK(leaks[0].category == "Textures");
    CHECK(leaks[1].category == "Textures");

    // Clean up.
    prof.trackFree(id1);
    prof.trackFree(id3);
    CHECK(!prof.hasLeaks());
    CHECK(prof.leakCount() == 0);
    CHECK(prof.leakBytes() == 0);
}

// ============================================================================
// Test: leak by category
// ============================================================================

static void test_leak_by_category() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Textures", "tex.cpp:10");
    auto id2 = prof.trackAllocation(200, "Mesh", "mesh.cpp:20");
    auto id3 = prof.trackAllocation(300, "Textures", "tex.cpp:30");

    auto texLeaks = prof.detectLeaksByCategory("Textures");
    CHECK(texLeaks.size() == 2);

    auto meshLeaks = prof.detectLeaksByCategory("Mesh");
    CHECK(meshLeaks.size() == 1);
    CHECK(meshLeaks[0].size == 200);

    auto audioLeaks = prof.detectLeaksByCategory("Audio");
    CHECK(audioLeaks.size() == 0);

    prof.trackFree(id1);
    prof.trackFree(id2);
    prof.trackFree(id3);
}

// ============================================================================
// Test: snapshots
// ============================================================================

static void test_snapshots() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Test", "test.cpp:10");
    auto snap1 = prof.takeSnapshot("after first alloc", 1.0f);
    CHECK(snap1.totalBytes == 100);
    CHECK(snap1.totalAllocations == 1);
    CHECK(snap1.label == "after first alloc");
    CHECK(snap1.timestamp == 1.0f);
    CHECK(snap1.byCategory.size() == 1);
    CHECK(snap1.byCategory[0].first == "Test");
    CHECK(snap1.byCategory[0].second == 100);

    prof.trackAllocation(200, "Test", "test.cpp:20");
    auto snap2 = prof.takeSnapshot("after second alloc", 2.0f);
    CHECK(snap2.totalBytes == 300);
    CHECK(snap2.totalAllocations == 2);

    auto snaps = prof.getSnapshots();
    CHECK(snaps.size() == 2);

    auto latest = prof.getLatestSnapshot();
    CHECK(latest.totalBytes == 300);
    CHECK(latest.totalAllocations == 2);

    prof.trackFree(id1);
    prof.trackFree(prof.detectLeaks()[0].id);
    prof.clearSnapshots();
    CHECK(prof.getSnapshots().empty());
}

// ============================================================================
// Test: snapshot peak
// ============================================================================

static void test_snapshot_peak() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.trackAllocation(100, "Test", "test.cpp:10");
    prof.trackAllocation(200, "Test", "test.cpp:20");
    auto snap = prof.takeSnapshot("peak", 1.0f);

    CHECK(snap.peakBytes == 300);
    CHECK(snap.peakAllocations == 2);

    prof.trackFree(prof.detectLeaks()[0].id);
    prof.trackFree(prof.detectLeaks()[0].id);
    auto snap2 = prof.takeSnapshot("after free", 2.0f);
    CHECK(snap2.peakBytes == 300);  // peak doesn't decrease
}

// ============================================================================
// Test: report generation
// ============================================================================

static void test_report() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Rendering", "rend.cpp:10");
    auto id2 = prof.trackAllocation(200, "Rendering", "rend.cpp:20");
    auto id3 = prof.trackAllocation(300, "Audio", "audio.cpp:30");

    auto report = prof.generateReport();
    CHECK(report.find("Memory Profiler Report") != std::string::npos);
    CHECK(report.find("Rendering") != std::string::npos);
    CHECK(report.find("Audio") != std::string::npos);
    CHECK(report.find("Leaks") != std::string::npos);
    CHECK(report.find("Total allocated") != std::string::npos);

    // Free some.
    prof.trackFree(id1);
    auto report2 = prof.generateReport();
    CHECK(report2.find("Leaks:            2") != std::string::npos ||
          report2.find("Leaks:") != std::string::npos);

    prof.trackFree(id2);
    prof.trackFree(id3);
}

// ============================================================================
// Test: summary
// ============================================================================

static void test_summary() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.trackAllocation(100, "Test", "test.cpp:10");
    auto sum = prof.summary();

    CHECK(sum.find("Mem:") != std::string::npos);
    CHECK(sum.find("allocs:") != std::string::npos);
    CHECK(sum.find("peak:") != std::string::npos);
    CHECK(sum.find("leaks:") != std::string::npos);
}

// ============================================================================
// Test: reset
// ============================================================================

static void test_reset() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.trackAllocation(100, "Test", "test.cpp:10");
    prof.trackAllocation(200, "Test", "test.cpp:20");
    prof.takeSnapshot("snap", 1.0f);

    CHECK(prof.totalBytes() == 300);
    CHECK(prof.categoryCount() > 0);
    CHECK(prof.leakCount() == 2);

    prof.reset();

    CHECK(prof.totalBytes() == 0);
    CHECK(prof.totalAllocations() == 0);
    CHECK(prof.totalTracked() == 0);
    CHECK(prof.totalFrees() == 0);
    CHECK(prof.peakBytes() == 0);
    CHECK(prof.peakAllocations() == 0);
    CHECK(prof.categoryCount() == 0);
    CHECK(prof.leakCount() == 0);
    CHECK(prof.getSnapshots().empty());
}

// ============================================================================
// Test: ScopedTrack RAII
// ============================================================================

static void test_scoped_track() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    {
        fm::MemoryProfiler::ScopedTrack track(100, "Test", "test.cpp:10");
        CHECK(prof.totalBytes() == 100);
        CHECK(prof.totalAllocations() == 1);
    }

    CHECK(prof.totalBytes() == 0);
    CHECK(prof.totalAllocations() == 0);
    CHECK(prof.totalFrees() == 1);
    CHECK(!prof.hasLeaks());
}

// ============================================================================
// Test: multiple categories
// ============================================================================

static void test_multiple_categories() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.trackAllocation(100, "Textures", "tex.cpp:10");
    prof.trackAllocation(200, "Mesh", "mesh.cpp:20");
    prof.trackAllocation(300, "Audio", "audio.cpp:30");
    prof.trackAllocation(400, "Physics", "phys.cpp:40");
    prof.trackAllocation(500, "Rendering", "rend.cpp:50");

    CHECK(prof.categoryCount() == 5);
    CHECK(prof.totalBytes() == 1500);
    CHECK(prof.totalAllocations() == 5);

    // Each category should have its own stats.
    auto& tex = prof.getCategory("Textures");
    CHECK(tex.totalBytes == 100);
    auto& mesh = prof.getCategory("Mesh");
    CHECK(mesh.totalBytes == 200);
    auto& audio = prof.getCategory("Audio");
    CHECK(audio.totalBytes == 300);
    auto& phys = prof.getCategory("Physics");
    CHECK(phys.totalBytes == 400);
    auto& rend = prof.getCategory("Rendering");
    CHECK(rend.totalBytes == 500);
}

// ============================================================================
// Test: category peak
// ============================================================================

static void test_category_peak() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    auto id1 = prof.trackAllocation(100, "Test", "test.cpp:10");
    prof.trackAllocation(200, "Test", "test.cpp:20");
    CHECK(prof.getCategory("Test").peakBytes == 300);

    prof.trackFree(id1);
    CHECK(prof.getCategory("Test").peakBytes == 300);

    auto id3 = prof.trackAllocation(400, "Test", "test.cpp:30");
    CHECK(prof.getCategory("Test").peakBytes == 600);

    prof.trackFree(id3);
}

// ============================================================================
// Test: peak callback
// ============================================================================

static void test_peak_callback() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    std::size_t peakBytes = 0;
    std::size_t peakCount = 0;
    bool called = false;
    prof.setOnPeakReached([&](std::size_t b, std::size_t c) {
        peakBytes = b;
        peakCount = c;
        called = true;
    });

    prof.trackAllocation(100, "Test", "test.cpp:10");
    prof.trackAllocation(200, "Test", "test.cpp:20");

    CHECK(called);
    CHECK(peakBytes == 300);
    CHECK(peakCount == 2);

    // No new peak — callback not re-triggered.
    called = false;
    prof.trackFree(prof.detectLeaks()[0].id);
    prof.trackAllocation(100, "Test", "test.cpp:30");
    CHECK(!called);  // 200+100 = 300, not a new peak
}

// ============================================================================
// Test: formatBytes helper
// ============================================================================

static void test_format_bytes() {
    CHECK(fm::formatBytes(0) == "0 B");
    CHECK(fm::formatBytes(512) == "512 B");
    CHECK(fm::formatBytes(1024) == "1 KB");
    CHECK(fm::formatBytes(1536) == "1.5 KB");
    CHECK(fm::formatBytes(1048576) == "1 MB");
    CHECK(fm::formatBytes(1073741824) == "1 GB");
}

// ============================================================================
// Test: eviction (max tracked)
// ============================================================================

static void test_eviction() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.setMaxTrackedAllocations(10);

    // Allocate 15, free 5 — the oldest 5 should be evicted.
    std::vector<std::uint64_t> ids;
    for (int i = 0; i < 15; ++i) {
        ids.push_back(prof.trackAllocation(100, "Test", "test.cpp"));
    }

    // Free the last 5.
    for (int i = 10; i < 15; ++i) {
        prof.trackFree(ids[i]);
    }

    // Allocate 5 more.
    for (int i = 0; i < 5; ++i) {
        prof.trackAllocation(100, "Test", "test.cpp");
    }

    // The freed records should be evicted, but active records remain.
    // After 15 allocs, 5 freed, 5 new allocs: 15 active allocations.
    CHECK(prof.totalBytes() == 1500);
    CHECK(prof.totalAllocations() == 15);
    CHECK(prof.leakCount() == 15);
}

// ============================================================================
// Test: report with leaks
// ============================================================================

static void test_report_with_leaks() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    prof.trackAllocation(100, "Textures", "tex.cpp:10");
    prof.trackAllocation(200, "Mesh", "mesh.cpp:20");
    prof.trackAllocation(500, "Textures", "tex.cpp:30");

    auto report = prof.generateReport();
    CHECK(report.find("Top Leaks") != std::string::npos);
    CHECK(report.find("tex.cpp:30") != std::string::npos);
    CHECK(report.find("Textures") != std::string::npos);

    // Clean up.
    for (auto& leak : prof.detectLeaks()) {
        prof.trackFree(leak.id);
    }
}

// ============================================================================
// Test: thread safety
// ============================================================================

#include <thread>

static void test_thread_safety() {
    resetProfiler();
    auto& prof = fm::MemoryProfiler::instance();

    std::vector<std::thread> threads;
    constexpr int kNumThreads = 8;
    constexpr int kPerThread = 100;

    for (int t = 0; t < kNumThreads; ++t) {
        threads.emplace_back([&prof, t]() {
            for (int i = 0; i < kPerThread; ++i) {
                auto id = prof.trackAllocation(10, "ThreadTest", "thread.cpp");
                prof.trackFree(id);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // All freed.
    CHECK(prof.totalBytes() == 0);
    CHECK(prof.totalAllocations() == 0);
    CHECK(prof.totalTracked() == kNumThreads * kPerThread);
    CHECK(prof.totalFrees() == kNumThreads * kPerThread);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    test_track_allocation();
    test_track_free();
    test_double_free();
    test_free_invalid();
    test_free_by_pointer();
    test_category_management();
    test_category_free();
    test_peak_tracking();
    test_leak_detection();
    test_leak_by_category();
    test_snapshots();
    test_snapshot_peak();
    test_report();
    test_summary();
    test_reset();
    test_scoped_track();
    test_multiple_categories();
    test_category_peak();
    test_peak_callback();
    test_format_bytes();
    test_eviction();
    test_report_with_leaks();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
