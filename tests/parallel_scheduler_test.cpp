// FM Engine test: ParallelScheduler (Bevy schedule pattern).
#include <ecs/ParallelScheduler.h>

#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testScheduler() {
    fm::ParallelScheduler scheduler;

    // Dependency chain: a -> b -> c, plus independent d.
    std::mutex orderMutex;
    std::vector<std::string> order;

    CHECK(scheduler.addTask("a", [&]() {
        std::lock_guard<std::mutex> lock(orderMutex);
        order.push_back("a");
    }), "add task a");
    CHECK(scheduler.addTask("b", [&]() {
        std::lock_guard<std::mutex> lock(orderMutex);
        order.push_back("b");
    }, {"a"}), "add task b (dep a)");
    CHECK(scheduler.addTask("c", [&]() {
        std::lock_guard<std::mutex> lock(orderMutex);
        order.push_back("c");
    }, {"b"}), "add task c (dep b)");
    CHECK(scheduler.addTask("d", [&]() {
        std::lock_guard<std::mutex> lock(orderMutex);
        order.push_back("d");
    }), "add task d (no deps)");

    CHECK(scheduler.validate(), "valid graph");
    CHECK(scheduler.taskCount() == 4, "four tasks");

    scheduler.run();
    CHECK(order.size() == 4, "all tasks ran");

    // a must run before b, b before c.
    auto indexOf = [&](const std::string& name) -> int {
        for (size_t i = 0; i < order.size(); ++i) {
            if (order[i] == name) return static_cast<int>(i);
        }
        return -1;
    };
    CHECK(indexOf("a") < indexOf("b"), "a before b");
    CHECK(indexOf("b") < indexOf("c"), "b before c");

    // Duplicate task rejected. Forward references are allowed at add
    // time; validate() rejects unknown dependencies.
    CHECK(!scheduler.addTask("a", []() {}), "duplicate rejected");
    fm::ParallelScheduler unknownDep;
    CHECK(unknownDep.addTask("e", []() {}, {"missing"}), "forward dep allowed");
    std::string unknown;
    CHECK(!unknownDep.validate(nullptr, &unknown), "unknown dep invalid graph");
    CHECK(unknown == "missing", "unknown dep reported");

    // Cycle detection.
    fm::ParallelScheduler cyclic;
    cyclic.addTask("x", []() {}, {"y"});
    cyclic.addTask("y", []() {}, {"x"});
    std::string cycle;
    CHECK(!cyclic.validate(&cycle), "cycle rejected");
    CHECK(!cycle.empty(), "cycle reported");

    // Parallel execution: two independent 50ms tasks should overlap.
    fm::ParallelScheduler parallel;
    parallel.addTask("slow1", []() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    });
    parallel.addTask("slow2", []() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    });
    auto start = std::chrono::steady_clock::now();
    parallel.run();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    CHECK(elapsed < 90, "parallel tasks overlapped (ran in parallel)");
}

int main() {
    testScheduler();
    std::printf("\nParallelScheduler test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
