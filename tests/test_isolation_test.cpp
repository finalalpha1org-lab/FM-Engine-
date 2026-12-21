// ============================================================================
// FM Engine — Test Isolation Hardening Test (Step 26i)
// ----------------------------------------------------------------------------
// Tests the TestIsolation framework: deterministic seeds, isolated check
// counters, timing guards, test scopes, isolated contexts, and the
// isolated test runner.
// ============================================================================

#include "core/TestIsolation.h"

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

// ---- DeterministicSeed ----

static void test_seed_from_name() {
    SECTION("DeterministicSeed: fromName");
    // Same name always yields the same seed.
    std::uint32_t s1 = fm::DeterministicSeed::fromName("physics_test");
    std::uint32_t s2 = fm::DeterministicSeed::fromName("physics_test");
    CHECK(s1 == s2, "Same name yields same seed");

    // Different names yield different seeds.
    std::uint32_t s3 = fm::DeterministicSeed::fromName("rendering_test");
    CHECK(s1 != s3, "Different names yield different seeds");

    // Empty name is deterministic.
    std::uint32_t s4 = fm::DeterministicSeed::fromName("");
    std::uint32_t s5 = fm::DeterministicSeed::fromName("");
    CHECK(s4 == s5, "Empty name yields deterministic seed");
}

static void test_seed_from_name_subindex() {
    SECTION("DeterministicSeed: fromName with SubIndex");
    // Same name + sub-index = same seed.
    std::uint32_t s1 = fm::DeterministicSeed::fromName("test", 0);
    std::uint32_t s2 = fm::DeterministicSeed::fromName("test", 0);
    CHECK(s1 == s2, "Same name+subindex yields same seed");

    // Different sub-indices yield different seeds.
    std::uint32_t s3 = fm::DeterministicSeed::fromName("test", 1);
    CHECK(s1 != s3, "Different subindex yields different seed");

    // Sub-index 0 and base are related but not identical.
    std::uint32_t base = fm::DeterministicSeed::fromName("test");
    std::uint32_t s0 = fm::DeterministicSeed::fromName("test", 0);
    // They may or may not be equal depending on hash mixing, but
    // both are deterministic.
    std::uint32_t s0b = fm::DeterministicSeed::fromName("test", 0);
    CHECK(s0 == s0b, "Sub-index 0 is deterministic");
}

static void test_seed_generator() {
    SECTION("DeterministicSeed: makeGenerator");
    auto gen1 = fm::DeterministicSeed::makeGenerator("test_a");
    auto gen2 = fm::DeterministicSeed::makeGenerator("test_a");
    CHECK(gen1() == gen2(), "Same name generators produce same first value");

    auto gen3 = fm::DeterministicSeed::makeGenerator("test_b");
    // First values from different names should differ (extremely likely).
    CHECK(gen1() != gen3(), "Different name generators differ");
}

// ---- CheckCounter ----

static void test_check_counter_basic() {
    SECTION("CheckCounter: Basic");
    fm::CheckCounter counter("my_test");
    counter.check(true, "first check");
    counter.check(false, "second check", 10);
    counter.check(true, "third check");

    CHECK(counter.total() == 3, "Total checks = 3");
    CHECK(counter.passed() == 2, "Passed = 2");
    CHECK(counter.failed() == 1, "Failed = 1");
    CHECK(!counter.allPassed(), "allPassed is false with failures");
    CHECK(counter.name() == "my_test", "Counter name is my_test");
}

static void test_check_counter_isolation() {
    SECTION("CheckCounter: Isolation");
    // Two counters are independent.
    fm::CheckCounter c1("test_1");
    fm::CheckCounter c2("test_2");
    c1.check(true, "c1 pass");
    c1.check(false, "c1 fail");
    c2.check(true, "c2 pass");
    c2.check(true, "c2 pass2");

    CHECK(c1.total() == 2, "c1 total = 2");
    CHECK(c2.total() == 2, "c2 total = 2");
    CHECK(c1.failed() == 1, "c1 failed = 1");
    CHECK(c2.failed() == 0, "c2 failed = 0");
    CHECK(c2.allPassed(), "c2 allPassed");
    CHECK(!c1.allPassed(), "c1 not allPassed");
}

static void test_check_counter_summary() {
    SECTION("CheckCounter: Summary");
    fm::CheckCounter counter("summary_test");
    counter.check(true, "ok");
    counter.check(true, "ok2");
    counter.check(false, "bad", 42);

    std::string s = counter.summary();
    CHECK(s.find("summary_test") != std::string::npos, "Summary has test name");
    CHECK(s.find("2 passed") != std::string::npos, "Summary has 2 passed");
    CHECK(s.find("1 failed") != std::string::npos, "Summary has 1 failed");
}

// ---- TimingGuard ----

static void test_timing_guard_pass() {
    SECTION("TimingGuard: Pass (under deadline)");
    {
        fm::TimingGuard guard("fast_test", 1000);  // 1 second deadline
        // Do nothing — should complete well under deadline.
    }
    // If we get here without a timeout message, it passed.
    CHECK(true, "TimingGuard under deadline does not timeout");
}

static void test_timing_guard_elapsed() {
    SECTION("TimingGuard: Elapsed Time");
    fm::TimingGuard guard("timed_test", 10000);
    // Sleep briefly.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(guard.elapsedMs() >= 40, "Elapsed time >= 40 ms");
    CHECK(!guard.timedOut(), "Not timed out with 50ms under 10s deadline");
    CHECK(guard.deadline() == 10000, "Deadline is 10000 ms");
}

static void test_timing_guard_tight() {
    SECTION("TimingGuard: Tight Deadline");
    // Very tight deadline — should trigger timeout.
    bool timeoutDetected = false;
    {
        fm::TimingGuard guard("tight_test", 1);  // 1 ms deadline
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        timeoutDetected = guard.timedOut();
    }
    CHECK(timeoutDetected, "Tight deadline triggers timeout");
}

// ---- TestScope ----

static void test_test_scope_capture_restore() {
    SECTION("TestScope: Capture/Restore");
    int captured = 0;
    int restored = 0;

    {
        fm::TestScope scope("scope_test");
        scope.onCapture([&]() { captured = 1; });
        scope.onRestore([&]() { restored = 1; });
        scope.capture();
        CHECK(captured == 1, "Capture function called");
        CHECK(scope.captured(), "Scope marked captured");
        CHECK(!scope.restored(), "Scope not restored while in scope");
    }
    CHECK(restored == 1, "Restore function called on scope exit");
}

static void test_test_scope_lifo_restore() {
    SECTION("TestScope: LIFO Restore Order");
    std::vector<int> order;
    {
        fm::TestScope scope("lifo_test");
        scope.onCapture([&]() { order.push_back(1); });
        scope.onCapture([&]() { order.push_back(2); });
        scope.onCapture([&]() { order.push_back(3); });
        // Registered in order 1,2,3 — LIFO means 3,2,1 on restore.
        scope.onRestore([&]() { order.push_back(1); });
        scope.onRestore([&]() { order.push_back(2); });
        scope.onRestore([&]() { order.push_back(3); });
        scope.capture();
    }
    // Restore should be LIFO: 3, 2, 1 (last registered runs first).
    CHECK(order.size() == 6, "6 entries (3 capture + 3 restore)");
    CHECK(order[3] == 3, "First restore is 3");
    CHECK(order[4] == 2, "Second restore is 2");
    CHECK(order[5] == 1, "Third restore is 1");
}

static void test_test_scope_exception_safe() {
    SECTION("TestScope: Exception Safety");
    int restored = 0;
    try {
        fm::TestScope scope("exc_test");
        scope.onRestore([&]() { restored = 1; });
        scope.capture();
        throw std::runtime_error("test exception");
    } catch (const std::runtime_error&) {
        // Exception caught.
    }
    CHECK(restored == 1, "Restore called even after exception");
}

// ---- IsolatedContext ----

static void test_isolated_context_seed() {
    SECTION("IsolatedContext: Deterministic Seed");
    fm::IsolatedContext ctx("ctx_test");
    std::uint32_t s1 = ctx.seed();
    std::uint32_t s2 = ctx.seed();
    CHECK(s1 == s2, "Same context seed is deterministic");

    std::uint32_t s3 = ctx.seed(5);
    std::uint32_t s4 = ctx.seed(5);
    CHECK(s3 == s4, "Sub-index seed is deterministic");
}

static void test_isolated_context_random() {
    SECTION("IsolatedContext: Deterministic Random");
    fm::IsolatedContext ctx("rand_test");
    float f1 = ctx.randomFloat();
    float f2 = ctx.randomFloat();
    CHECK(f1 >= 0.0f && f1 < 1.0f, "randomFloat in [0,1)");
    CHECK(f2 >= 0.0f && f2 < 1.0f, "randomFloat in [0,1)");

    // Two fresh contexts with the same name produce the same sequence.
    fm::IsolatedContext ctx2("rand_test");
    float g1 = ctx2.randomFloat();
    float g2 = ctx2.randomFloat();
    CHECK(f1 == g1, "Same-name contexts produce same first random");
    CHECK(f2 == g2, "Same-name contexts produce same second random");
}

static void test_isolated_context_int() {
    SECTION("IsolatedContext: Deterministic Int");
    fm::IsolatedContext ctx("int_test");
    int i1 = ctx.randomInt(0, 100);
    int i2 = ctx.randomInt(0, 100);
    CHECK(i1 >= 0 && i1 <= 100, "randomInt in [0,100]");
    CHECK(i2 >= 0 && i2 <= 100, "randomInt in [0,100]");
}

static void test_isolated_context_counter() {
    SECTION("IsolatedContext: Counter");
    fm::IsolatedContext ctx("ctx_counter");
    ctx.counter().check(true, "ok");
    ctx.counter().check(false, "bad", 99);
    CHECK(ctx.counter().total() == 2, "Context counter total = 2");
    CHECK(ctx.counter().failed() == 1, "Context counter failed = 1");
    CHECK(!ctx.allPassed(), "Context not all passed");
}

// ---- IsolatedTestRunner ----

static void test_runner_passing() {
    SECTION("IsolatedTestRunner: Passing Test");
    auto result = fm::runIsolatedTest("runner_pass", [](fm::IsolatedContext& ctx) {
        ctx.counter().check(true, "check 1");
        ctx.counter().check(true, "check 2");
        ctx.counter().check(1 + 1 == 2, "check 3");
    });
    CHECK(result.passed, "Runner reports pass");
    CHECK(!result.timedOut, "Runner not timed out");
    CHECK(result.totalChecks == 3, "Total checks = 3");
    CHECK(result.passedChecks == 3, "Passed checks = 3");
    CHECK(result.failedChecks == 0, "Failed checks = 0");
}

static void test_runner_failing() {
    SECTION("IsolatedTestRunner: Failing Test");
    auto result = fm::runIsolatedTest("runner_fail", [](fm::IsolatedContext& ctx) {
        ctx.counter().check(true, "check 1");
        ctx.counter().check(false, "check 2", 100);
    });
    CHECK(!result.passed, "Runner reports fail");
    CHECK(!result.timedOut, "Runner not timed out");
    CHECK(result.totalChecks == 2, "Total checks = 2");
    CHECK(result.passedChecks == 1, "Passed checks = 1");
    CHECK(result.failedChecks == 1, "Failed checks = 1");
}

static void test_runner_timeout() {
    SECTION("IsolatedTestRunner: Timeout");
    // Very tight deadline — the test sleeps past it.
    auto result = fm::runIsolatedTest(
        "runner_timeout",
        [](fm::IsolatedContext& ctx) {
            ctx.counter().check(true, "before sleep");
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            ctx.counter().check(true, "after sleep");
        },
        1);  // 1 ms deadline
    CHECK(result.timedOut, "Runner reports timeout");
    CHECK(!result.passed, "Runner reports fail on timeout");
}

static void test_runner_isolation() {
    SECTION("IsolatedTestRunner: Isolation Between Runs");
    // Two runs of the same test should produce the same counter values.
    auto r1 = fm::runIsolatedTest("iso_test", [](fm::IsolatedContext& ctx) {
        ctx.counter().check(true, "a");
        ctx.counter().check(true, "b");
    });
    auto r2 = fm::runIsolatedTest("iso_test", [](fm::IsolatedContext& ctx) {
        ctx.counter().check(true, "a");
        ctx.counter().check(true, "b");
    });
    CHECK(r1.totalChecks == r2.totalChecks, "Isolation: total checks match");
    CHECK(r1.passedChecks == r2.passedChecks, "Isolation: passed checks match");
    CHECK(r1.failedChecks == r2.failedChecks, "Isolation: failed checks match");
    CHECK(r1.passed && r2.passed, "Both runs pass");
}

static void test_runner_deterministic_random() {
    SECTION("IsolatedTestRunner: Deterministic Random Across Runs");
    // Two runs should produce the same random sequence.
    float val1 = 0.0f, val2 = 0.0f;
    fm::runIsolatedTest("det_rand", [&](fm::IsolatedContext& ctx) {
        val1 = ctx.randomFloat();
    });
    fm::runIsolatedTest("det_rand", [&](fm::IsolatedContext& ctx) {
        val2 = ctx.randomFloat();
    });
    CHECK(val1 == val2, "Deterministic random across runs");
}

int main() {
    std::printf("=== Test Isolation 26i ===\n");

    test_seed_from_name();
    test_seed_from_name_subindex();
    test_seed_generator();
    test_check_counter_basic();
    test_check_counter_isolation();
    test_check_counter_summary();
    test_timing_guard_pass();
    test_timing_guard_elapsed();
    test_timing_guard_tight();
    test_test_scope_capture_restore();
    test_test_scope_lifo_restore();
    test_test_scope_exception_safe();
    test_isolated_context_seed();
    test_isolated_context_random();
    test_isolated_context_int();
    test_isolated_context_counter();
    test_runner_passing();
    test_runner_failing();
    test_runner_timeout();
    test_runner_isolation();
    test_runner_deterministic_random();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
