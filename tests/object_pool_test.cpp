// ============================================================================
// FM Engine — Object Pool Test (Step 27p)
// ----------------------------------------------------------------------------
// Tests ObjectPool<T> and ObjectPool2<T>: acquire/release, free-list reuse,
// capacity limits, RAII guards, factory construction, stats, and
// destruction.
// ============================================================================

#include "core/ObjectPool.h"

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

// ---- Simple test type ----

struct TestObject {
    int value = 42;
    std::string name = "default";
    TestObject() = default;
    TestObject(int v, std::string n) : value(v), name(std::move(n)) {}
};

// ---- ObjectPool: Basic ----

static void test_pool_acquire() {
    SECTION("ObjectPool: Acquire");
    fm::ObjectPool<TestObject> pool;
    TestObject* obj = pool.acquire();
    CHECK(obj != nullptr, "Acquire returns non-null");
    CHECK(obj->value == 42, "Default constructed object");
    CHECK(obj->name == "default", "Default name");
    pool.release(obj);
}

static void test_pool_release_and_reuse() {
    SECTION("ObjectPool: Release and Reuse");
    fm::ObjectPool<TestObject> pool;
    TestObject* obj1 = pool.acquire();
    obj1->value = 100;
    obj1->name = "modified";
    pool.release(obj1);

    TestObject* obj2 = pool.acquire();
    CHECK(obj2 == obj1, "Acquired same object from free list");
    CHECK(obj2->value == 100, "Values preserved through release");
    CHECK(obj2->name == "modified", "Name preserved through release");
    pool.release(obj2);
}

static void test_pool_stats() {
    SECTION("ObjectPool: Stats");
    fm::ObjectPool<TestObject> pool;
    auto stats = pool.getStats();
    CHECK(stats.totalCreated == 0, "No objects created initially");
    CHECK(stats.liveCount == 0, "No live objects");
    CHECK(stats.freeCount == 0, "No free objects");

    TestObject* obj = pool.acquire();
    stats = pool.getStats();
    CHECK(stats.totalCreated == 1, "1 object created");
    CHECK(stats.liveCount == 1, "1 live object");

    pool.release(obj);
    stats = pool.getStats();
    CHECK(stats.liveCount == 0, "0 live after release");
    CHECK(stats.freeCount == 1, "1 free after release");
    CHECK(stats.peakLive == 1, "Peak live = 1");
}

static void test_pool_multiple_objects() {
    SECTION("ObjectPool: Multiple Objects");
    fm::ObjectPool<TestObject> pool;
    TestObject* a = pool.acquire();
    TestObject* b = pool.acquire();
    TestObject* c = pool.acquire();

    CHECK(a != nullptr && b != nullptr && c != nullptr, "3 objects acquired");
    CHECK(a != b && b != c && a != c, "All distinct");

    auto stats = pool.getStats();
    CHECK(stats.liveCount == 3, "3 live objects");
    CHECK(stats.peakLive == 3, "Peak live = 3");

    pool.release(a);
    pool.release(b);
    pool.release(c);
    stats = pool.getStats();
    CHECK(stats.liveCount == 0, "All released");
    CHECK(stats.freeCount == 3, "3 in free list");
}

static void test_pool_capacity() {
    SECTION("ObjectPool: Capacity Limit");
    fm::ObjectPool<TestObject> pool;
    pool.setMaxCapacity(3);

    TestObject* a = pool.acquire();
    TestObject* b = pool.acquire();
    TestObject* c = pool.acquire();
    CHECK(a != nullptr && b != nullptr && c != nullptr, "3 objects acquired within capacity");

    TestObject* d = pool.acquire();
    CHECK(d == nullptr, "4th acquire returns nullptr (at capacity)");

    pool.release(a);
    // Now should be able to acquire again.
    TestObject* e = pool.acquire();
    CHECK(e != nullptr, "Acquire after release succeeds");
    CHECK(e == a, "Reuses the freed object");
}

static void test_pool_unlimited_capacity() {
    SECTION("ObjectPool: Unlimited Capacity");
    fm::ObjectPool<TestObject> pool;
    // maxCapacity = 0 (unlimited).
    std::vector<TestObject*> objs;
    for (int i = 0; i < 100; ++i) {
        TestObject* obj = pool.acquire();
        CHECK(obj != nullptr, "Acquire succeeds with unlimited capacity");
        objs.push_back(obj);
    }
    for (auto* obj : objs) {
        pool.release(obj);
    }
}

// ---- ObjectPool: RAII Guard ----

static void test_pool_guard() {
    SECTION("ObjectPool: RAII Guard");
    fm::ObjectPool<TestObject> pool;
    auto guard = pool.acquireGuard();
    CHECK(guard.get() != nullptr, "Guard has object");

    auto stats = pool.getStats();
    CHECK(stats.liveCount == 1, "1 live while guard active");

    guard.release();
    stats = pool.getStats();
    CHECK(stats.liveCount == 0, "0 live after guard.release()");
}

static void test_pool_guard_scope() {
    SECTION("ObjectPool: RAII Guard Scope");
    fm::ObjectPool<TestObject> pool;
    TestObject* obj = nullptr;

    {
        auto guard = pool.acquireGuard();
        obj = guard.get();
        CHECK(obj != nullptr, "Guard active in scope");
        auto stats = pool.getStats();
        CHECK(stats.liveCount == 1, "1 live in scope");
    }

    // Guard destroyed, object returned.
    auto stats = pool.getStats();
    CHECK(stats.liveCount == 0, "0 live after scope exit");
    CHECK(stats.freeCount == 1, "1 free after scope exit");
}

static void test_pool_guard_operator() {
    SECTION("ObjectPool: RAII Guard Operators");
    fm::ObjectPool<TestObject> pool;
    auto guard = pool.acquireGuard();

    CHECK(guard->value == 42, "Guard-> access");
    guard->value = 99;
    CHECK(guard->value == 99, "Guard-> modification");

    (*guard).value = 100;
    CHECK((*guard).value == 100, "Guard* modification");
}

// ---- ObjectPool: Factory ----

static void test_pool_factory() {
    SECTION("ObjectPool: Factory");
    fm::ObjectPool<TestObject> pool([]() {
        return TestObject(123, "factory");
    });

    TestObject* obj = pool.acquire();
    CHECK(obj != nullptr, "Factory-constructed object");
    CHECK(obj->value == 123, "Factory value");
    CHECK(obj->name == "factory", "Factory name");
    pool.release(obj);
}

static void test_pool_set_factory() {
    SECTION("ObjectPool: Set Factory");
    fm::ObjectPool<TestObject> pool;
    pool.setFactory([]() {
        return TestObject(456, "set");
    });

    TestObject* obj = pool.acquire();
    CHECK(obj->value == 456, "Set factory value");
    CHECK(obj->name == "set", "Set factory name");
    pool.release(obj);
}

static void test_pool_custom_constructor() {
    SECTION("ObjectPool: Custom Constructor");
    struct CustomPool {
        int id = 0;
    };
    fm::ObjectPool<CustomPool> pool;
    CustomPool* obj = pool.acquire();
    CHECK(obj != nullptr, "Custom type acquired");
    CHECK(obj->id == 0, "Custom type default value");
    pool.release(obj);
}

// ---- ObjectPool: Clear and Destroy ----

static void test_pool_clear_free_list() {
    SECTION("ObjectPool: Clear Free List");
    fm::ObjectPool<TestObject> pool;
    TestObject* obj = pool.acquire();
    pool.release(obj);

    auto stats = pool.getStats();
    CHECK(stats.freeCount == 1, "1 free before clear");

    pool.clearFreeList();
    stats = pool.getStats();
    CHECK(stats.freeCount == 0, "0 free after clear");
}

static void test_pool_destroy_all() {
    SECTION("ObjectPool: Destroy All");
    fm::ObjectPool<TestObject> pool;
    TestObject* obj = pool.acquire();
    pool.release(obj);

    pool.destroyAll();
    auto stats = pool.getStats();
    CHECK(stats.totalCreated == 0, "Total created reset");
    CHECK(stats.liveCount == 0, "Live reset");
    CHECK(stats.freeCount == 0, "Free reset");
}

static void test_pool_reuse_after_destroy() {
    SECTION("ObjectPool: Reuse After Destroy");
    fm::ObjectPool<TestObject> pool;
    TestObject* obj = pool.acquire();
    pool.release(obj);
    pool.destroyAll();

    // After destroyAll, pool should be empty but still usable.
    TestObject* obj2 = pool.acquire();
    CHECK(obj2 != nullptr, "Pool usable after destroyAll");
    pool.release(obj2);
}

// ---- ObjectPool2: Pre-allocated ----

static void test_pool2_reserve() {
    SECTION("ObjectPool2: Reserve");
    fm::ObjectPool2<TestObject> pool(5);
    auto stats = pool.getStats();
    CHECK(stats.totalCreated == 5, "5 objects pre-allocated");
    CHECK(stats.freeCount == 5, "5 free after reserve");
    CHECK(stats.poolCapacity == 5, "Capacity = 5");
}

static void test_pool2_acquire() {
    SECTION("ObjectPool2: Acquire from Reserved");
    fm::ObjectPool2<TestObject> pool(5);
    TestObject* obj = pool.acquire();
    CHECK(obj != nullptr, "Acquire from reserved pool");
    auto stats = pool.getStats();
    CHECK(stats.liveCount == 1, "1 live");
    CHECK(stats.freeCount == 4, "4 free after acquire");
    pool.release(obj);
}

static void test_pool2_release_and_reuse() {
    SECTION("ObjectPool2: Release and Reuse");
    fm::ObjectPool2<TestObject> pool(3);
    TestObject* a = pool.acquire();
    TestObject* b = pool.acquire();
    TestObject* c = pool.acquire();

    CHECK(a != nullptr && b != nullptr && c != nullptr, "3 acquired");

    pool.release(a);
    TestObject* d = pool.acquire();
    CHECK(d == a, "Reuses freed object");

    pool.release(b);
    pool.release(c);
    pool.release(d);
}

static void test_pool2_capacity() {
    SECTION("ObjectPool2: Capacity Limit");
    fm::ObjectPool2<TestObject> pool(3);
    pool.setMaxCapacity(5);

    // 3 reserved + 2 more = 5.
    TestObject* a = pool.acquire();
    TestObject* b = pool.acquire();
    TestObject* c = pool.acquire();
    CHECK(a && b && c, "3 from reserved");

    TestObject* d = pool.acquire();
    TestObject* e = pool.acquire();
    CHECK(d && e, "2 more created");

    TestObject* f = pool.acquire();
    CHECK(f == nullptr, "6th returns nullptr (at capacity)");
}

static void test_pool2_clear() {
    SECTION("ObjectPool2: Clear Free List");
    fm::ObjectPool2<TestObject> pool(3);
    TestObject* a = pool.acquire();
    pool.release(a);

    auto stats = pool.getStats();
    CHECK(stats.freeCount == 3, "3 free");

    pool.clearFreeList();
    stats = pool.getStats();
    CHECK(stats.freeCount == 0, "0 free after clear");
    CHECK(stats.totalCreated == 3, "Total still 3");
}

static void test_pool2_destroy() {
    SECTION("ObjectPool2: Destroy All");
    fm::ObjectPool2<TestObject> pool(3);
    TestObject* a = pool.acquire();
    pool.release(a);

    pool.destroyAll();
    auto stats = pool.getStats();
    CHECK(stats.totalCreated == 0, "Total reset");
    CHECK(stats.freeCount == 0, "Free reset");
}

// ---- Stress test ----

static void test_pool_stress() {
    SECTION("ObjectPool: Stress");
    fm::ObjectPool<TestObject> pool;
    pool.setMaxCapacity(100);

    // Acquire and release many objects rapidly.
    std::vector<TestObject*> live;
    for (int i = 0; i < 50; ++i) {
        TestObject* obj = pool.acquire();
        if (obj) {
            obj->value = i;
            live.push_back(obj);
        }
    }

    auto stats = pool.getStats();
    CHECK(stats.liveCount == 50, "50 live");
    CHECK(stats.totalCreated == 50, "50 created");

    // Release all.
    for (auto* obj : live) {
        pool.release(obj);
    }
    stats = pool.getStats();
    CHECK(stats.liveCount == 0, "0 live after mass release");
    CHECK(stats.freeCount == 50, "50 free after mass release");

    // Re-acquire — should reuse from free list.
    for (int i = 0; i < 50; ++i) {
        TestObject* obj = pool.acquire();
        CHECK(obj != nullptr, "Re-acquire succeeds");
        pool.release(obj);
    }

    stats = pool.getStats();
    CHECK(stats.totalCreated == 50, "No new objects created on reuse");
}

static void test_pool_concurrent_stress() {
    SECTION("ObjectPool: Concurrent Stress");
    // Test rapid acquire/release cycles to verify pool stability.
    fm::ObjectPool<TestObject> pool;
    pool.setMaxCapacity(100);

    std::vector<TestObject*> acquired;
    for (int i = 0; i < 100; ++i) {
        TestObject* obj = pool.acquire();
        if (obj) {
            obj->value = i;
            acquired.push_back(obj);
        }
    }

    auto stats = pool.getStats();
    CHECK(stats.liveCount == 100, "100 live after rapid acquire");
    CHECK(stats.totalCreated == 100, "100 created");

    // Capacity exhausted.
    TestObject* extra = pool.acquire();
    CHECK(extra == nullptr, "Capacity exhausted at 100");

    // Release all.
    for (auto* obj : acquired) {
        pool.release(obj);
    }

    stats = pool.getStats();
    CHECK(stats.liveCount == 0, "0 live after mass release");
    CHECK(stats.freeCount == 100, "100 free after mass release");
}

int main() {
    std::printf("=== Object Pool Step 27p ===\n");

    test_pool_acquire();
    test_pool_release_and_reuse();
    test_pool_stats();
    test_pool_multiple_objects();
    test_pool_capacity();
    test_pool_unlimited_capacity();
    test_pool_guard();
    test_pool_guard_scope();
    test_pool_guard_operator();
    test_pool_factory();
    test_pool_set_factory();
    test_pool_custom_constructor();
    test_pool_clear_free_list();
    test_pool_destroy_all();
    test_pool_reuse_after_destroy();
    test_pool2_reserve();
    test_pool2_acquire();
    test_pool2_release_and_reuse();
    test_pool2_capacity();
    test_pool2_clear();
    test_pool2_destroy();
    test_pool_stress();
    test_pool_concurrent_stress();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
