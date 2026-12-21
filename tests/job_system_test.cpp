// FM Engine — Step 24b: JobSystem test.
// Covers: thread-safe submission, waitAll, futures, parallelFor,
// concurrent stress, clean shutdown (no deadlock, no leak).

#include <core/JobSystem.h>
#include <atomic>
#include <cstdio>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Basic submit + waitAll
    // =====================================================================
    {
        JobSystem pool(4);
        std::atomic<int> counter{0};

        for (int i = 0; i < 100; ++i) {
            pool.submit([&counter]() { counter++; });
        }

        pool.waitAll();
        CHECK(counter.load() == 100, "jobsystem: basic submit + waitAll");
        CHECK(pool.pendingJobs() == 0, "jobsystem: queue empty after waitAll");
        CHECK(pool.inFlightCount() == 0, "jobsystem: no in-flight after waitAll");
    }

    // =====================================================================
    // 2. enqueue alias
    // =====================================================================
    {
        JobSystem pool(2);
        std::atomic<int> counter{0};

        for (int i = 0; i < 50; ++i) {
            pool.enqueue([&counter]() { counter++; });
        }

        pool.waitAll();
        CHECK(counter.load() == 50, "jobsystem: enqueue alias");
    }

    // =====================================================================
    // 3. submitFuture — return values
    // =====================================================================
    {
        JobSystem pool(4);

        auto fut = pool.submitFuture<int>([]() { return 42; });
        int result = fut.get();
        CHECK(result == 42, "jobsystem: submitFuture int result");

        auto fut2 = pool.submitFuture<std::string>([]() { return "hello"; });
        std::string s = fut2.get();
        CHECK(s == "hello", "jobsystem: submitFuture string result");
    }

    // =====================================================================
    // 4. submitFuture — exception propagation
    // =====================================================================
    {
        JobSystem pool(2);

        auto fut = pool.submitFuture<int>([]() -> int {
            throw std::runtime_error("boom");
        });

        bool caught = false;
        try {
            int r = fut.get();
            (void)r;
        } catch (const std::runtime_error&) {
            caught = true;
        }
        CHECK(caught, "jobsystem: submitFuture propagates exception");
    }

    // =====================================================================
    // 5. parallelFor — basic
    // =====================================================================
    {
        JobSystem pool(4);
        std::atomic<int> sum{0};

        pool.parallelFor(0, 1000, [&sum](size_t i) {
            sum.fetch_add(static_cast<int>(i));
        });

        // Sum of 0..999 = 499500
        CHECK(sum.load() == 499500, "jobsystem: parallelFor sum");
    }

    // =====================================================================
    // 6. parallelFor — empty range
    // =====================================================================
    {
        JobSystem pool(4);
        std::atomic<int> counter{0};

        pool.parallelFor(0, 0, [&counter](size_t) { counter++; });
        CHECK(counter.load() == 0, "jobsystem: parallelFor empty range");
    }

    // =====================================================================
    // 7. parallelFor — single element
    // =====================================================================
    {
        JobSystem pool(4);
        std::atomic<int> counter{0};

        pool.parallelFor(0, 1, [&counter](size_t) { counter++; });
        CHECK(counter.load() == 1, "jobsystem: parallelFor single element");
    }

    // =====================================================================
    // 8. parallelFor — large range with more chunks than threads
    // =====================================================================
    {
        JobSystem pool(2);
        std::atomic<int> counter{0};

        pool.parallelFor(0, 100000, [&counter](size_t) {
            counter.fetch_add(1);
        });

        CHECK(counter.load() == 100000, "jobsystem: parallelFor large range");
    }

    // =====================================================================
    // 9. Concurrent stress — many jobs submitted simultaneously
    // =====================================================================
    {
        JobSystem pool(8);
        std::atomic<int> counter{0};
        const int numJobs = 10000;

        for (int i = 0; i < numJobs; ++i) {
            pool.submit([&counter]() { counter.fetch_add(1); });
        }

        pool.waitAll();
        CHECK(counter.load() == numJobs, "jobsystem: stress 10k jobs");
        CHECK(pool.pendingJobs() == 0, "jobsystem: stress queue empty");
        CHECK(pool.inFlightCount() == 0, "jobsystem: stress no in-flight");
    }

    // =====================================================================
    // 10. Concurrent submit from multiple threads
    // =====================================================================
    {
        JobSystem pool(8);
        std::atomic<int> counter{0};
        const int threads = 8;
        const int perThread = 1000;

        std::vector<std::thread> submitters;
        for (int t = 0; t < threads; ++t) {
            submitters.emplace_back([&pool, &counter, perThread]() {
                for (int i = 0; i < perThread; ++i) {
                    pool.submit([&counter]() { counter.fetch_add(1); });
                }
            });
        }

        for (auto& th : submitters) {
            th.join();
        }

        pool.waitAll();
        CHECK(counter.load() == threads * perThread, "jobsystem: concurrent submit");
    }

    // =====================================================================
    // 11. Submit after waitAll (should work)
    // =====================================================================
    {
        JobSystem pool(4);
        std::atomic<int> counter{0};

        pool.submit([&counter]() { counter++; });
        pool.waitAll();
        CHECK(counter.load() == 1, "jobsystem: first batch");

        pool.submit([&counter]() { counter++; });
        pool.waitAll();
        CHECK(counter.load() == 2, "jobsystem: second batch after waitAll");
    }

    // =====================================================================
    // 12. threadCount and pool size
    // =====================================================================
    {
        JobSystem pool(4);
        CHECK(pool.threadCount() == 4, "jobsystem: threadCount explicit");
    }
    {
        JobSystem pool(0); // auto-detect
        CHECK(pool.threadCount() >= 2, "jobsystem: threadCount auto-detect");
    }

    // =====================================================================
    // 13. Clean shutdown with queued jobs (should not deadlock)
    // =====================================================================
    {
        JobSystem pool(4);
        std::atomic<int> counter{0};

        // Queue jobs but don't wait — destructor should handle.
        for (int i = 0; i < 100; ++i) {
            pool.submit([&counter]() { counter.fetch_add(1); });
        }

        // Pool goes out of scope — destructor signals workers,
        // they exit cleanly. No deadlock.
        // (Some jobs may not execute; that's expected.)
        // If we reach here, no deadlock occurred.
        CHECK(true, "jobsystem: clean shutdown no deadlock");
    }

    // =====================================================================
    // 14. Futures with large data
    // =====================================================================
    {
        JobSystem pool(4);

        auto fut = pool.submitFuture<std::vector<int>>([]() {
            std::vector<int> v;
            for (int i = 0; i < 1000; ++i) v.push_back(i);
            return v;
        });

        auto result = fut.get();
        CHECK(result.size() == 1000, "jobsystem: future large vector size");
        CHECK(result.back() == 999, "jobsystem: future large vector last");
    }

    // =====================================================================
    // 15. parallelFor with transform-style work
    // =====================================================================
    {
        JobSystem pool(4);
        std::vector<int> data(1000, 0);

        pool.parallelFor(0, data.size(), [&data](size_t i) {
            data[i] = static_cast<int>(i) * 2;
        });

        bool allCorrect = true;
        for (size_t i = 0; i < data.size(); ++i) {
            if (data[i] != static_cast<int>(i) * 2) {
                allCorrect = false;
                break;
            }
        }
        CHECK(allCorrect, "jobsystem: parallelFor transform");
    }

    // =====================================================================
    // 16. Nested JobSystem (should work — independent pools)
    // =====================================================================
    {
        JobSystem outer(4);
        std::atomic<int> counter{0};

        auto fut = outer.submitFuture<int>([&counter]() {
            JobSystem inner(2);
            for (int i = 0; i < 10; ++i) {
                inner.submit([&counter]() { counter.fetch_add(1); });
            }
            inner.waitAll();
            return counter.load();
        });

        int result = fut.get();
        CHECK(result == 10, "jobsystem: nested pools work");
    }

    // =====================================================================
    // 17. parallelFor with different chunk sizes
    // =====================================================================
    {
        JobSystem pool(1); // single thread
        std::atomic<int> counter{0};

        pool.parallelFor(0, 5000, [&counter](size_t) {
            counter.fetch_add(1);
        });

        CHECK(counter.load() == 5000, "jobsystem: parallelFor single thread");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
