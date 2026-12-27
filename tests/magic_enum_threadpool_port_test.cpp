// magic_enum_threadpool_port_test.cpp — Tests for open-source ports:
// magic_enum (enum reflection, MIT) + BS::thread_pool (C++ thread pool, MIT).

#include "core/MagicEnum.h"
#include "core/ThreadPool.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

// ============================================================================
// Test enum types
// ============================================================================

enum class Color { Red = 0, Green = 1, Blue = 2, Yellow = 3 };

enum class Shape { Circle = 0, Square = 1, Triangle = 2, Hexagon = 3, Octagon = 4 };

enum class Priority { Low = 0, Normal = 1, High = 2, Critical = 3 };

enum class Direction { Up = 0, Down = 1, Left = 2, Right = 3, Forward = 4, Back = 5 };

// ============================================================================
// MagicEnum tests
// ============================================================================

int main() {
    std::printf("=== MagicEnum + ThreadPool Port Tests ===\n");

    // ===== Register Color =====
    std::printf("\n-- MagicEnum: Registration --\n");
    {
        fm::registerEnum<Color>({
            {Color::Red, "Red"},
            {Color::Green, "Green"},
            {Color::Blue, "Blue"},
            {Color::Yellow, "Yellow"},
        });

        CHECK(fm::enumCount<Color>() == 4);

        std::vector<fm::EnumEntry> entries = fm::enumEntries<Color>();
        CHECK(entries.size() == 4);

        std::vector<std::string> names = fm::enumNames<Color>();
        CHECK(names.size() == 4);
        CHECK(names[0] == "Red");
        CHECK(names[1] == "Green");
        CHECK(names[2] == "Blue");
        CHECK(names[3] == "Yellow");

        std::vector<Color> values = fm::enumValues<Color>();
        CHECK(values.size() == 4);
        CHECK(values[0] == Color::Red);
        CHECK(values[1] == Color::Green);
        CHECK(values[2] == Color::Blue);
        CHECK(values[3] == Color::Yellow);
    }

    // ===== enumName =====
    std::printf("\n-- MagicEnum: enumName --\n");
    {
        CHECK(fm::enumName(Color::Red) == "Red");
        CHECK(fm::enumName(Color::Green) == "Green");
        CHECK(fm::enumName(Color::Blue) == "Blue");
        CHECK(fm::enumName(Color::Yellow) == "Yellow");

        // Invalid value
        CHECK(fm::enumName(static_cast<Color>(99)).empty());
    }

    // ===== enumFromName =====
    std::printf("\n-- MagicEnum: enumFromName --\n");
    {
        Color c;
        CHECK(fm::enumFromName("Red", c));
        CHECK(c == Color::Red);

        CHECK(fm::enumFromName("Green", c));
        CHECK(c == Color::Green);

        CHECK(fm::enumFromName("Blue", c));
        CHECK(c == Color::Blue);

        CHECK(fm::enumFromName("Yellow", c));
        CHECK(c == Color::Yellow);

        // Invalid name
        CHECK(!fm::enumFromName("Purple", c));

        // Empty name
        CHECK(!fm::enumFromName("", c));
    }

    // ===== Multiple enum types =====
    std::printf("\n-- MagicEnum: Multiple Types --\n");
    {
        fm::registerEnum<Shape>({
            {Shape::Circle, "Circle"},
            {Shape::Square, "Square"},
            {Shape::Triangle, "Triangle"},
            {Shape::Hexagon, "Hexagon"},
            {Shape::Octagon, "Octagon"},
        });

        fm::registerEnum<Priority>({
            {Priority::Low, "Low"},
            {Priority::Normal, "Normal"},
            {Priority::High, "High"},
            {Priority::Critical, "Critical"},
        });

        fm::registerEnum<Direction>({
            {Direction::Up, "Up"},
            {Direction::Down, "Down"},
            {Direction::Left, "Left"},
            {Direction::Right, "Right"},
            {Direction::Forward, "Forward"},
            {Direction::Back, "Back"},
        });

        CHECK(fm::enumCount<Shape>() == 5);
        CHECK(fm::enumCount<Priority>() == 4);
        CHECK(fm::enumCount<Direction>() == 6);

        // Different enums have different counts
        CHECK(fm::enumCount<Shape>() != fm::enumCount<Color>());
        CHECK(fm::enumCount<Shape>() != fm::enumCount<Color>());

        // Name lookups on different types
        CHECK(fm::enumName(Shape::Circle) == "Circle");
        CHECK(fm::enumName(Shape::Octagon) == "Octagon");
        CHECK(fm::enumName(Priority::Critical) == "Critical");
        CHECK(fm::enumName(Direction::Forward) == "Forward");

        // Value lookups on different types
        Shape s;
        CHECK(fm::enumFromName("Hexagon", s));
        CHECK(s == Shape::Hexagon);

        Priority p;
        CHECK(fm::enumFromName("High", p));
        CHECK(p == Priority::High);

        Direction d;
        CHECK(fm::enumFromName("Back", d));
        CHECK(d == Direction::Back);
    }

    // ===== Re-registration =====
    std::printf("\n-- MagicEnum: Re-registration --\n");
    {
        fm::registerEnum<Color>({
            {Color::Red, "RED"},
            {Color::Green, "GREEN"},
            {Color::Blue, "BLUE"},
        });

        CHECK(fm::enumCount<Color>() == 3);
        CHECK(fm::enumName(Color::Red) == "RED");
        CHECK(fm::enumName(Color::Green) == "GREEN");
        CHECK(fm::enumName(Color::Blue) == "BLUE");

        Color c;
        CHECK(!fm::enumFromName("Yellow", c));  // Yellow was removed
        CHECK(fm::enumFromName("BLUE", c));
        CHECK(c == Color::Blue);
    }

    // ===== ThreadPool: basic task execution =====
    std::printf("\n-- ThreadPool: Basic Execution --\n");
    {
        fm::ThreadPool pool(4);
        CHECK(pool.isRunning());
        CHECK(pool.threadCount() == 4);

        std::atomic<int> counter{0};
        for (int i = 0; i < 100; ++i) {
            pool.push([&counter]() {
                counter.fetch_add(1);
            });
        }

        pool.wait();
        CHECK(counter.load() == 100);
        CHECK(pool.tasksExecuted() == 100);
        CHECK(pool.queuedTasks() == 0);
    }

    // ===== ThreadPool: with arguments =====
    std::printf("\n-- ThreadPool: Tasks with Arguments --\n");
    {
        fm::ThreadPool pool(2);

        std::atomic<int> sum{0};
        for (int i = 1; i <= 50; ++i) {
            pool.push([&sum](int val) {
                sum.fetch_add(val);
            }, i);
        }

        pool.wait();
        CHECK(sum.load() == 1275);  // 1+2+...+50
    }

    // ===== ThreadPool: lambda with captures =====
    std::printf("\n-- ThreadPool: Lambda with Captures --\n");
    {
        fm::ThreadPool pool(3);

        std::vector<int> results;
        std::mutex resultsMutex;

        for (int i = 0; i < 20; ++i) {
            pool.push([&results, &resultsMutex, i]() {
                std::lock_guard<std::mutex> lock(resultsMutex);
                results.push_back(i * i);
            });
        }

        pool.wait();
        CHECK(results.size() == 20);

        int total = 0;
        for (int v : results) total += v;
        // Sum of squares 0..19 = 19*20*39/6 = 2470
        CHECK(total == 2470);
    }

    // ===== ThreadPool: parallel work =====
    std::printf("\n-- ThreadPool: Parallel Work --\n");
    {
        fm::ThreadPool pool(4);

        std::atomic<int> completed{0};
        for (int i = 0; i < 1000; ++i) {
            pool.push([&completed]() {
                // Simulate some work
                volatile double x = 0.0;
                for (int j = 0; j < 1000; ++j) x = x + j;
                completed.fetch_add(1);
            });
        }

        pool.wait();
        CHECK(completed.load() == 1000);
        CHECK(pool.tasksExecuted() == 1000);
    }

    // ===== ThreadPool: default constructor (hardware concurrency) =====
    std::printf("\n-- ThreadPool: Default Constructor --\n");
    {
        fm::ThreadPool pool;
        CHECK(pool.isRunning());
        CHECK(pool.threadCount() > 0);

        std::atomic<int> counter{0};
        for (int i = 0; i < 10; ++i) {
            pool.push([&counter]() { counter.fetch_add(1); });
        }
        pool.wait();
        CHECK(counter.load() == 10);
    }

    // ===== JobSystem: submit and wait =====
    std::printf("\n-- JobSystem: Submit & Wait --\n");
    {
        fm::JobSystem jsystem(4);
        CHECK(jsystem.threadCount() == 4);

        std::atomic<int> counter{0};
        for (int i = 0; i < 50; ++i) {
            jsystem.submit([&counter]() {
                counter.fetch_add(1);
            });
        }

        jsystem.wait();
        CHECK(counter.load() == 50);
        CHECK(jsystem.tasksExecuted() == 50);
    }

    // ===== JobSystem: job completion callback =====
    std::printf("\n-- JobSystem: Job Completion --\n");
    {
        fm::JobSystem jsystem(2);

        std::atomic<int> completed{0};
        auto job = jsystem.submit([&completed]() {
            completed.fetch_add(1);
        });
        job->setOnComplete([&completed]() {
            completed.fetch_add(100);
        });

        jsystem.wait();
        CHECK(completed.load() == 101);
        CHECK(job->isCompleted());
    }

    // ===== JobSystem: multiple jobs =====
    std::printf("\n-- JobSystem: Multiple Jobs --\n");
    {
        fm::JobSystem jsystem(3);

        std::atomic<int> results{0};
        std::vector<std::shared_ptr<fm::Job>> jobs;

        for (int i = 1; i <= 10; ++i) {
            auto job = jsystem.submit([&results, i]() {
                results.fetch_add(i);
            });
            jobs.push_back(job);
        }

        jsystem.wait();
        // Sum 1..10 = 55
        CHECK(results.load() == 55);

        // All jobs completed
        for (auto& j : jobs) {
            CHECK(j->isCompleted());
        }
    }

    // ===== ThreadPool: destructor cleans up =====
    std::printf("\n-- ThreadPool: Destructor Cleanup --\n");
    {
        {
            fm::ThreadPool pool(2);
            std::atomic<int> counter{0};
            for (int i = 0; i < 10; ++i) {
                pool.push([&counter]() { counter.fetch_add(1); });
            }
            pool.wait();
            CHECK(counter.load() == 10);
        }
        // Pool destroyed — should not crash
        CHECK(true);
    }

    // ===== ThreadPool: rapid push/wait cycle =====
    std::printf("\n-- ThreadPool: Rapid Push/Wait --\n");
    {
        fm::ThreadPool pool(4);

        std::atomic<int> counter{0};
        for (int batch = 0; batch < 5; ++batch) {
            for (int i = 0; i < 20; ++i) {
                pool.push([&counter]() { counter.fetch_add(1); });
            }
            pool.wait();
        }
        CHECK(counter.load() == 100);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
