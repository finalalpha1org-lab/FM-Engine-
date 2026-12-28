// ============================================================================
// FM Engine — Profiling System Test (Step 24)
// ----------------------------------------------------------------------------
// Tests the Profiler, ScopeProfiler, MemoryBudget, and GPUBudget.
// ============================================================================

#include "core/Profiling.h"

#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

int main() {
    std::printf("=== Profiling System 24 ===\n");

    // ---- Frame timing ----
    SECTION("Frame Timing");

    auto& prof = fm::Profiler::instance();
    prof.reset();

    for (int i = 0; i < 10; ++i) {
        prof.beginFrame();
        // Simulate some work.
        volatile double x = 0;
        for (int j = 0; j < 1000; ++j) x = x + j * 0.5;
        prof.addDrawCalls(5);
        prof.addTriangles(1000);
        prof.endFrame();
    }

    auto fs = prof.getFrameStats();
    CHECK(fs.frameCount == 10, "Frame count is 10");
    CHECK(fs.drawCalls == 5, "Draw calls per frame is 5");
    CHECK(fs.triangles == 1000, "Triangles per frame is 1000");
    CHECK(fs.fps > 0.0, "FPS is positive");
    CHECK(fs.frameTime > 0.0, "Frame time is positive");
    CHECK(fs.minFrameTime > 0.0, "Min frame time is positive");
    CHECK(fs.maxFrameTime >= fs.minFrameTime, "Max frame time >= min");
    CHECK(fs.avgFrameTime > 0.0, "Avg frame time is positive");

    // ---- Scoped regions ----
    SECTION("Scoped Regions");

    prof.reset();

    for (int i = 0; i < 5; ++i) {
        prof.beginFrame();

        {
            fm::ScopeProfiler s1("physics");
            volatile double x = 0;
            for (int j = 0; j < 100; ++j) x = x + j;
        }
        {
            fm::ScopeProfiler s2("render");
            volatile double x = 0;
            for (int j = 0; j < 500; ++j) x = x + j;
        }
        {
            fm::ScopeProfiler s3("physics");
            volatile double x = 0;
            for (int j = 0; j < 50; ++j) x = x + j;
        }

        prof.endFrame();
    }

    auto scopes = prof.getScopeStats();
    CHECK(scopes.size() == 2, "Two scoped regions recorded");

    // "physics" should be the hottest (2 calls, more total time than render
    // in the first frame... actually render has more work per call).
    // Let's just verify the names exist and stats are valid.
    bool hasPhysics = false, hasRender = false;
    for (const auto& s : scopes) {
        if (s.name == "physics") {
            hasPhysics = true;
            CHECK(s.callCount == 10, "Physics region called 10 times (2 per frame × 5 frames)");
            CHECK(s.minTime > 0.0, "Physics min time > 0");
            CHECK(s.maxTime >= s.minTime, "Physics max >= min");
            CHECK(s.totalTime >= s.minTime, "Physics total >= min");
            CHECK(s.avgTime() > 0.0, "Physics avg time > 0");
        }
        if (s.name == "render") {
            hasRender = true;
            CHECK(s.callCount == 5, "Render region called 5 times");
            CHECK(s.minTime > 0.0, "Render min time > 0");
            CHECK(s.maxTime >= s.minTime, "Render max >= min");
        }
    }
    CHECK(hasPhysics, "Physics region found in stats");
    CHECK(hasRender, "Render region found in stats");

    // ---- printReport ----
    SECTION("Report");
    prof.printReport();
    CHECK(true, "printReport completes without error");

    // ---- Reset ----
    SECTION("Reset");
    prof.reset();
    fs = prof.getFrameStats();
    CHECK(fs.frameCount == 0, "Frame count reset to 0");
    CHECK(fs.fps == 0.0, "FPS reset to 0");
    scopes = prof.getScopeStats();
    CHECK(scopes.empty(), "Scope stats cleared after reset");

    // ---- MemoryBudget ----
    SECTION("MemoryBudget");

    fm::MemoryBudget mem(10000);  // 10KB budget
    CHECK(mem.budget() == 10000, "Memory budget is 10000");
    CHECK(!mem.isOverBudget(), "Not over budget initially");

    mem.recordAllocation(4000);
    mem.recordAllocation(3000);
    CHECK(mem.currentBytes() == 7000, "Current bytes is 7000");
    CHECK(!mem.isOverBudget(), "Not over budget at 7000");
    CHECK(mem.budgetUsage() == 70, "Budget usage is 70%");

    mem.recordAllocation(4000);
    CHECK(mem.currentBytes() == 11000, "Current bytes is 11000");
    CHECK(mem.isOverBudget(), "Over budget at 11000");
    CHECK(mem.peakBytes() == 11000, "Peak bytes is 11000");

    mem.recordDeallocation(4000);
    CHECK(mem.currentBytes() == 7000, "Current bytes back to 7000");
    CHECK(!mem.isOverBudget(), "Not over budget after free");

    auto ms = mem.getStats();
    CHECK(ms.current == 7000, "Memory stats current is 7000");
    CHECK(ms.peak == 11000, "Memory stats peak is 11000");
    CHECK(ms.allocCount == 3, "Memory stats alloc count is 3");
    CHECK(ms.freeCount == 1, "Memory stats free count is 1");
    CHECK(ms.overBudget == false, "Memory stats overBudget is false");

    mem.reset();
    CHECK(mem.currentBytes() == 0, "Memory budget reset to 0");
    CHECK(mem.peakBytes() == 0, "Memory budget peak reset to 0");

    // ---- GPUBudget ----
    SECTION("GPUBudget");

    fm::GPUBudget gpu(5000, 2000, 100);  // 5KB texture, 2KB buffer, 100 draw calls
    CHECK(!gpu.isTextureOverBudget(), "Not over texture budget initially");
    CHECK(!gpu.isBufferOverBudget(), "Not over buffer budget initially");
    CHECK(!gpu.isDrawCallOverBudget(), "Not over draw call budget initially");

    gpu.recordTexture(3000);
    gpu.recordTexture(2500);
    CHECK(gpu.textureBytes() == 5500, "Texture bytes is 5500");
    CHECK(gpu.isTextureOverBudget(), "Over texture budget at 5500");

    gpu.recordBuffer(1000);
    gpu.recordBuffer(1200);
    CHECK(gpu.bufferBytes() == 2200, "Buffer bytes is 2200");
    CHECK(gpu.isBufferOverBudget(), "Over buffer budget at 2200");

    for (int i = 0; i < 105; ++i)
        gpu.recordDrawCall();
    CHECK(gpu.drawCalls() == 105, "Draw calls is 105");
    CHECK(gpu.isDrawCallOverBudget(), "Over draw call budget at 105");

    auto gs = gpu.getStats();
    CHECK(gs.textureBytes == 5500, "GPU stats texture bytes is 5500");
    CHECK(gs.bufferBytes == 2200, "GPU stats buffer bytes is 2200");
    CHECK(gs.drawCalls == 105, "GPU stats draw calls is 105");
    CHECK(gs.peakTextureBytes == 5500, "GPU stats peak texture is 5500");
    CHECK(gs.peakBufferBytes == 2200, "GPU stats peak buffer is 2200");
    CHECK(gs.peakDrawCalls == 105, "GPU stats peak draw calls is 105");
    CHECK(gs.textureOver, "GPU stats textureOver is true");
    CHECK(gs.bufferOver, "GPU stats bufferOver is true");
    CHECK(gs.drawCallOver, "GPU stats drawCallOver is true");

    // ---- resetFrame ----
    gpu.resetFrame();
    CHECK(gpu.drawCalls() == 0, "Draw calls reset to 0 after resetFrame");
    CHECK(gpu.textureBytes() == 5500, "Texture bytes preserved after resetFrame");

    // ---- GPU reset ----
    gpu.reset();
    CHECK(gpu.textureBytes() == 0, "GPU texture bytes reset to 0");
    CHECK(gpu.bufferBytes() == 0, "GPU buffer bytes reset to 0");
    CHECK(gpu.drawCalls() == 0, "GPU draw calls reset to 0");

    // ---- Thread safety ----
    SECTION("Thread Safety");

    fm::MemoryBudget threadMem(1000000);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&threadMem]() {
            for (int i = 0; i < 250; ++i) {
                threadMem.recordAllocation(100);
                threadMem.recordDeallocation(100);
            }
        });
    }
    for (auto& th : threads) th.join();
    CHECK(threadMem.currentBytes() == 0, "Thread-safe memory budget balanced");

    // ---- Summary ----
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
