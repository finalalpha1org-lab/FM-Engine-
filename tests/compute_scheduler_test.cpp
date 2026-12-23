// ============================================================================
// FM Engine — Async Compute Scheduler tests
// ----------------------------------------------------------------------------
// Verifies the engine-side async compute scheduling pipeline (mirrors
// Unreal RDG / Unity Render Graph / Godot RenderingDeviceGraph):
//
//   - Pass registration + duplicate rejection
//   - RAW / WAR / WAW hazard edge resolution
//   - Cycle detection
//   - Topological execution order
//   - Barrier insertion count
//   - Wave computation (independent passes grouped for concurrency)
//   - Execute: dispatches all passes in order into a command list
// ============================================================================

#include "rhi/ComputeScheduler.h"
#include "rhi/null/NullBackend.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

using namespace fm;

static int g_checks = 0;
#define CHECK(cond) do { ++g_checks; assert(cond); } while (0)

static std::unique_ptr<RHIDevice> makeNullDevice() {
    return createBackend(BackendType::Null);
}

// ============================================================
// Test: add pass + duplicate rejection
// ============================================================
static void test_add_pass() {
    std::cout << "-- ComputeScheduler: add pass --\n";
    ComputeScheduler sched;
    CHECK(sched.passCount() == 0);
    CHECK(sched.addPass({"cull", nullptr, 8, 1, 1, {}, {}}));
    CHECK(sched.passCount() == 1);
    // duplicate name rejected
    CHECK(!sched.addPass({"cull", nullptr, 8, 1, 1, {}, {}}));
    CHECK(sched.passCount() == 1);
    // empty name rejected
    CHECK(!sched.addPass({"", nullptr, 8, 1, 1, {}, {}}));
    std::cout << "  ok: registration + duplicate rejection\n";
}

// ============================================================
// Test: independent passes — no edges, no barriers
// ============================================================
static void test_independent_passes() {
    std::cout << "-- ComputeScheduler: independent passes --\n";
    ComputeScheduler sched;
    sched.addPass({"a", nullptr, 4, 1, 1, {}, {"outA"}});
    sched.addPass({"b", nullptr, 4, 1, 1, {}, {"outB"}});
    CHECK(sched.build());
    CHECK(sched.isValid());
    CHECK(sched.barrierCount() == 0);
    CHECK(sched.executionOrder().size() == 2);
    std::cout << "  ok: no hazard edges for disjoint resources\n";
}

// ============================================================
// Test: RAW hazard — b reads what a writes
// ============================================================
static void test_raw_hazard() {
    std::cout << "-- ComputeScheduler: RAW hazard --\n";
    ComputeScheduler sched;
    sched.addPass({"a", nullptr, 4, 1, 1, {}, {"buffer"}});
    sched.addPass({"b", nullptr, 4, 1, 1, {"buffer"}, {}});
    CHECK(sched.build());
    CHECK(sched.isValid());
    CHECK(sched.barrierCount() == 1);
    const auto& e = sched.edges().at(0);
    CHECK(e.from == "a");
    CHECK(e.to == "b");
    CHECK(e.kind == ComputeEdge::Kind::ReadAfterWrite);
    // a must execute before b
    const auto& order = sched.executionOrder();
    CHECK(order[0] == "a");
    CHECK(order[1] == "b");
    std::cout << "  ok: RAW edge a->b\n";
}

// ============================================================
// Test: WAR hazard — b writes what a reads
// ============================================================
static void test_war_hazard() {
    std::cout << "-- ComputeScheduler: WAR hazard --\n";
    ComputeScheduler sched;
    sched.addPass({"a", nullptr, 4, 1, 1, {"buffer"}, {}});
    sched.addPass({"b", nullptr, 4, 1, 1, {}, {"buffer"}});
    CHECK(sched.build());
    CHECK(sched.isValid());
    CHECK(sched.barrierCount() == 1);
    const auto& e = sched.edges().at(0);
    CHECK(e.from == "a");
    CHECK(e.to == "b");
    CHECK(e.kind == ComputeEdge::Kind::WriteAfterRead);
    std::cout << "  ok: WAR edge a->b\n";
}

// ============================================================
// Test: WAW hazard — both write same resource
// ============================================================
static void test_waw_hazard() {
    std::cout << "-- ComputeScheduler: WAW hazard --\n";
    ComputeScheduler sched;
    sched.addPass({"a", nullptr, 4, 1, 1, {}, {"buffer"}});
    sched.addPass({"b", nullptr, 4, 1, 1, {}, {"buffer"}});
    CHECK(sched.build());
    CHECK(sched.isValid());
    CHECK(sched.barrierCount() == 1);
    const auto& e = sched.edges().at(0);
    CHECK(e.from == "a");
    CHECK(e.to == "b");
    CHECK(e.kind == ComputeEdge::Kind::WriteAfterWrite);
    std::cout << "  ok: WAW edge a->b\n";
}

// ============================================================
// Test: chain + cycle detection
// ============================================================
static void test_chain_and_cycle() {
    std::cout << "-- ComputeScheduler: chain + cycle detection --\n";
    // Chain: a -> b -> c
    {
        ComputeScheduler sched;
        sched.addPass({"a", nullptr, 4, 1, 1, {}, {"r1"}});
        sched.addPass({"b", nullptr, 4, 1, 1, {"r1"}, {"r2"}});
        sched.addPass({"c", nullptr, 4, 1, 1, {"r2"}, {}});
        CHECK(sched.build());
        CHECK(sched.isValid());
        CHECK(sched.barrierCount() == 2);
        const auto& order = sched.executionOrder();
        CHECK(order[0] == "a");
        CHECK(order[1] == "b");
        CHECK(order[2] == "c");
    }
    // Cycle via explicit dependency: hazards give a->b->c, then an
    // explicit c->a closes the cycle. build() must reject it.
    {
        ComputeScheduler sched;
        sched.addPass({"a", nullptr, 4, 1, 1, {}, {"r1"}});
        sched.addPass({"b", nullptr, 4, 1, 1, {"r1"}, {"r2"}});
        sched.addPass({"c", nullptr, 4, 1, 1, {"r2"}, {}});
        sched.addDependency("c", "a");  // closes cycle: a->b->c->a
        CHECK(!sched.build());
        CHECK(!sched.isValid());
    }
    std::cout << "  ok: chain ordering + cycle rejection\n";
}

// ============================================================
// Test: diamond dependency — parallel waves
// ============================================================
static void test_waves() {
    std::cout << "-- ComputeScheduler: waves --\n";
    // a writes r1, r2.  b reads r1, c reads r2.  d reads both b's and
    // c's outputs (r3, r4).  DAG: a -> {b, c} -> d.
    // Wave 0: a.  Wave 1: b, c (parallel).  Wave 2: d.
    ComputeScheduler sched;
    sched.addPass({"a", nullptr, 4, 1, 1, {}, {"r1", "r2"}});
    sched.addPass({"b", nullptr, 4, 1, 1, {"r1"}, {"r3"}});
    sched.addPass({"c", nullptr, 4, 1, 1, {"r2"}, {"r4"}});
    sched.addPass({"d", nullptr, 4, 1, 1, {"r3", "r4"}, {}});
    CHECK(sched.build());
    CHECK(sched.isValid());

    auto waves = sched.waves();
    CHECK(waves.size() == 3);
    CHECK(waves[0].size() == 1 && waves[0][0] == "a");
    CHECK(waves[1].size() == 2);
    // b and c in wave 1, order-insensitive membership check
    bool has_b = false, has_c = false;
    for (const auto& n : waves[1]) {
        if (n == "b") has_b = true;
        if (n == "c") has_c = true;
    }
    CHECK(has_b && has_c);
    CHECK(waves[2].size() == 1 && waves[2][0] == "d");
    std::cout << "  ok: diamond DAG -> 3 waves, b/c parallel\n";
}

// ============================================================
// Test: execute dispatches all passes in order
// ============================================================
static void test_execute() {
    std::cout << "-- ComputeScheduler: execute --\n";
    auto device = makeNullDevice();
    CHECK(device != nullptr);
    auto pipeline = device->createComputePipeline();
    CHECK(pipeline != nullptr);

    auto cmd = device->createCommandList();
    CHECK(cmd != nullptr);

    ComputeScheduler sched;
    sched.addPass({"a", pipeline.get(), 8, 2, 1, {}, {"r1"}});
    sched.addPass({"b", pipeline.get(), 8, 2, 1, {"r1"}, {}});
    CHECK(sched.build());
    CHECK(sched.isValid());

    std::size_t n = sched.execute(cmd.get());
    CHECK(n == 2);

    // NullCommandList records dispatches; verify both recorded in order.
    // (NullCommandList is defined in NullBackend.h and is the concrete
    // type returned by createCommandList for the Null backend.)
    auto* nullCmd = static_cast<nullrhi::NullCommandList*>(cmd.get());
    CHECK(nullCmd->dispatches.size() == 2);
    CHECK(nullCmd->dispatches[0].groupsX == 8);
    CHECK(nullCmd->dispatches[0].groupsY == 2);
    CHECK(nullCmd->dispatches[1].groupsX == 8);
    CHECK(nullCmd->dispatches[0].pipeline == pipeline.get());
    CHECK(nullCmd->dispatches[1].pipeline == pipeline.get());
    std::cout << "  ok: execute dispatches both passes in order\n";
}

// ============================================================
// Test: clear
// ============================================================
static void test_clear() {
    std::cout << "-- ComputeScheduler: clear --\n";
    ComputeScheduler sched;
    sched.addPass({"a", nullptr, 4, 1, 1, {}, {"r1"}});
    sched.addPass({"b", nullptr, 4, 1, 1, {"r1"}, {}});
    CHECK(sched.build());
    CHECK(sched.passCount() == 2);
    sched.clear();
    CHECK(sched.passCount() == 0);
    CHECK(!sched.isValid());
    CHECK(sched.executionOrder().empty());
    // rebuild empty is valid
    CHECK(sched.build());
    CHECK(sched.isValid());
    std::cout << "  ok: clear resets state\n";
}

// ============================================================
// Main
// ============================================================
int main() {
    std::cout << "== Compute Scheduler Tests ==\n";
    test_add_pass();
    test_independent_passes();
    test_raw_hazard();
    test_war_hazard();
    test_waw_hazard();
    test_chain_and_cycle();
    test_waves();
    test_execute();
    test_clear();

    std::cout << "\n--- Results: " << g_checks << " passed, 0 failed ---\n";
    return 0;
}
