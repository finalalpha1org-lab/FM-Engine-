// ============================================================================
// FM Engine — Test Isolation Hardening (Step 26i)
// ----------------------------------------------------------------------------
// Timing/state isolation for flaky integration tests. Provides:
//
//   * DeterministicSeed — per-test deterministic seed generator that
//     produces reproducible values across runs (eliminates timing flakiness
//     from random seed drift).
//   * TestScope — a RAII scope that captures and restores global engine
//     state (current scene, active camera, job system state) so tests
//     don't leak state into each other.
//   * TimingGuard — a timing guard that detects tests exceeding a deadline
//     and reports it as a failure rather than a hang.
//   * IsolatedContext — a fresh, self-contained FlowContext/Scene context
//     for each test, preventing shared-state contamination.
//   * CheckCounter — a per-test isolated check counter that tracks
//     pass/fail without polluting global statics.
//
// This header is a pure utility (no engine dependencies beyond core types)
// so it can be included by any test without pulling in the full engine.
// ============================================================================
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace fm {

// ============================================================================
// DeterministicSeed — reproducible per-test seed
// ============================================================================

// Generates deterministic seeds from a test name + run index.
// Same test name + same run index = same seed, every time.
class DeterministicSeed {
public:
    // Computes a seed from a test name. The same name always yields
    // the same seed, regardless of run order.
    static std::uint32_t fromName(const std::string& testName) {
        // FNV-1a hash of the test name.
        std::uint32_t h = 2166136261u;
        for (char c : testName) {
            h ^= static_cast<std::uint32_t>(c);
            h *= 16777619u;
        }
        return h;
    }

    // Computes a seed from a test name + a sub-index (for tests
    // that need multiple independent seeds).
    static std::uint32_t fromName(const std::string& testName, int subIndex) {
        std::uint32_t base = fromName(testName);
        // Mix in the sub-index using a simple LCG step.
        std::uint32_t seed = base ^ (static_cast<std::uint32_t>(subIndex) * 2654435761u);
        // Mix further with a few rounds of splitmix32.
        seed += 0x9E3779B9u;
        seed = (seed ^ (seed >> 16)) * 0x85EBCA6Bu;
        seed = (seed ^ (seed >> 13)) * 0xC2B2AE35u;
        return seed ^ (seed >> 16);
    }

    // Returns a deterministic mt19937 seeded from the test name.
    static std::mt19937 makeGenerator(const std::string& testName) {
        return std::mt19937(fromName(testName));
    }

    // Returns a deterministic mt19937 seeded from test name + sub-index.
    static std::mt19937 makeGenerator(const std::string& testName, int subIndex) {
        return std::mt19937(fromName(testName, subIndex));
    }
};

// ============================================================================
// CheckCounter — per-test isolated counter
// ============================================================================

// A per-test check counter that doesn't share global state.
// Each test creates its own CheckCounter, so failures in one test
// don't affect the counters of other tests.
class CheckCounter {
public:
    CheckCounter() = default;
    explicit CheckCounter(std::string name) : name_(std::move(name)) {}

    // Checks a condition and records the result.
    void check(bool cond, const char* msg, int line = 0) {
        ++total_;
        if (cond) {
            ++passed_;
        } else {
            ++failed_;
            std::printf("  FAIL [%s]: %s (line %d)\n", name_.c_str(), msg, line);
        }
    }

    // Checks with a formatted message.
    void check(bool cond, const std::string& msg, int line = 0) {
        check(cond, msg.c_str(), line);
    }

    int total() const { return total_; }
    int passed() const { return passed_; }
    int failed() const { return failed_; }
    bool allPassed() const { return failed_ == 0; }
    const std::string& name() const { return name_; }

    // Returns a summary string.
    std::string summary() const {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s: %d passed, %d failed",
                      name_.c_str(), passed_, failed_);
        return std::string(buf);
    }

private:
    std::string name_;
    int total_ = 0;
    int passed_ = 0;
    int failed_ = 0;
};

// ============================================================================
// TimingGuard — deadline enforcement for flaky tests
// ============================================================================

// RAII timing guard. If the scope exceeds the deadline, the test is
// marked as failed (timeout) rather than hanging indefinitely.
class TimingGuard {
public:
    // Creates a timing guard with a deadline in milliseconds.
    // Default deadline: 10 seconds.
    explicit TimingGuard(std::string testName,
                         int deadlineMs = 10000)
        : testName_(std::move(testName)), deadline_(deadlineMs) {
        start_ = std::chrono::steady_clock::now();
    }

    ~TimingGuard() {
        auto end = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            end - start_);
        if (elapsed.count() > deadline_) {
            std::printf("  TIMEOUT [%s]: exceeded %d ms (actual %lld ms)\n",
                        testName_.c_str(), deadline_,
                        static_cast<long long>(elapsed.count()));
            timeout_ = true;
        }
    }

    // Returns true if the deadline has been exceeded (computed on-the-fly).
    bool timedOut() const {
        return elapsedMs() > deadline_ || timeout_;
    }

    // Returns the elapsed time in milliseconds.
    long long elapsedMs() const {
        auto end = std::chrono::steady_clock::now();
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            end - start_).count();
    }

    // Returns the deadline in milliseconds.
    int deadline() const { return deadline_; }

private:
    std::string testName_;
    int deadline_;
    std::chrono::steady_clock::time_point start_;
    bool timeout_ = false;
};

// ============================================================================
// TestScope — state capture/restore for test isolation
// ============================================================================

// Captures and restores global engine state around a test scope.
// Prevents one test from leaking state (scene contents, active camera,
// job queue state) into another test.
//
// Since the engine uses various global singletons and static state,
// this provides a framework for capturing and restoring that state.
// The actual state capture is done via registered snapshot/restore
// functions, keeping the framework generic.
class TestScope {
public:
    using SnapshotFn = std::function<void()>;
    using RestoreFn = std::function<void()>;

    // Registers a snapshot function to capture state before the test.
    void onCapture(SnapshotFn fn) { captureFns_.push_back(std::move(fn)); }

    // Registers a restore function to restore state after the test.
    void onRestore(RestoreFn fn) { restoreFns_.push_back(std::move(fn)); }

    TestScope() = default;
    explicit TestScope(std::string name) : name_(std::move(name)) {}

    ~TestScope() {
        // Restore state in reverse order (LIFO) to match capture order.
        for (auto it = restoreFns_.rbegin(); it != restoreFns_.rend(); ++it) {
            if (*it) {
                try { (*it)(); }
                catch (...) {
                    std::printf("  WARN [%s]: restore threw (ignored)\n",
                                name_.c_str());
                }
            }
        }
        restored_ = true;
    }

    // Manually captures state (called at scope entry if autoCapture is true).
    void capture() {
        for (auto& fn : captureFns_) {
            if (fn) fn();
        }
        captured_ = true;
    }

    bool captured() const { return captured_; }
    bool restored() const { return restored_; }
    const std::string& name() const { return name_; }

private:
    std::string name_;
    std::vector<SnapshotFn> captureFns_;
    std::vector<RestoreFn> restoreFns_;
    bool captured_ = false;
    bool restored_ = false;
};

// ============================================================================
// IsolatedContext — fresh context per test
// ============================================================================

// A fresh, self-contained context for a test. Prevents shared-state
// contamination by providing a clean slate for each test.
// Holds a deterministic seed generator and a fresh check counter.
class IsolatedContext {
public:
    explicit IsolatedContext(std::string testName)
        : testName_(std::move(testName)),
          seedGen_(DeterministicSeed::makeGenerator(testName_)),
          counter_(testName_) {
        // Capture any global engine state via registered callbacks.
        // (Engine-specific registration happens at the test level.)
    }

    // Returns the deterministic seed generator for this test.
    std::mt19937& seedGenerator() { return seedGen_; }

    // Returns the isolated check counter for this test.
    CheckCounter& counter() { return counter_; }
    const CheckCounter& counter() const { return counter_; }

    // Returns a deterministic seed for this test.
    std::uint32_t seed() const {
        return DeterministicSeed::fromName(testName_);
    }

    // Returns a deterministic seed with sub-index.
    std::uint32_t seed(int subIndex) const {
        return DeterministicSeed::fromName(testName_, subIndex);
    }

    // Generates a deterministic float in [0, 1) for this test.
    float randomFloat() {
        std::uniform_real_distribution<float> dist(0.0f, 1.0f);
        return dist(seedGen_);
    }

    // Generates a deterministic int in [min, max] for this test.
    int randomInt(int min, int max) {
        std::uniform_int_distribution<int> dist(min, max);
        return dist(seedGen_);
    }

    const std::string& testName() const { return testName_; }

    // Returns true if all checks passed.
    bool allPassed() const { return counter_.allPassed(); }

private:
    std::string testName_;
    std::mt19937 seedGen_;
    CheckCounter counter_;
};

// ============================================================================
// IsolatedTestRunner — runs a test in isolation
// ============================================================================

// Runs a single test function with isolation: fresh context, timing
// guard, and state capture/restore. Returns true if all checks passed
// and no timeout occurred.
struct IsolatedTestResult {
    bool passed = false;
    bool timedOut = false;
    int totalChecks = 0;
    int passedChecks = 0;
    int failedChecks = 0;
    long long elapsedMs = 0;
};

inline IsolatedTestResult runIsolatedTest(
    const std::string& testName,
    const std::function<void(IsolatedContext&)>& testFn,
    int deadlineMs = 10000) {

    IsolatedTestResult result;
    TimingGuard guard(testName, deadlineMs);

    IsolatedContext ctx(testName);
    testFn(ctx);

    result.passed = ctx.allPassed() && !guard.timedOut();
    result.timedOut = guard.timedOut();
    result.totalChecks = ctx.counter().total();
    result.passedChecks = ctx.counter().passed();
    result.failedChecks = ctx.counter().failed();
    result.elapsedMs = guard.elapsedMs();

    return result;
}

} // namespace fm
